/*
 * audio_capture.cpp -- see audio_capture.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "audio_capture.h"

#include "alsa_ctl.h"

#include "logger.h"
#include "test_signal.h"

#include "spectrum.h"

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>
#include <cstdio>

#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

namespace platform {
namespace {

/* src: chosen. How often the worker looks for a USB microphone coming or
 * going -- the Tab5's capture task asks every 250 ms (SOURCE_POLL_US), but
 * enumerating ALSA's devices costs more than asking a register. */
constexpr auto kPoll = std::chrono::seconds(2);

/* src: chosen (0062). An open device that has given nothing for this long
 * is taken for gone and opened again, or given up: an unplugged card can
 * stay "started" in miniaudio while no frame comes. A period is 10 ms or
 * so; a device just opened gets the same grace. */
constexpr auto kStall = std::chrono::milliseconds(1500);

/* src: analyzer.c CAPTURE_CHUNK, the signal's chunk: 2.5 ms at 48 kHz. */
constexpr size_t kChunk = 120;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

/* A device's id as text: ALSA's ("hw:1,0") or, where miniaudio found
 * PulseAudio or PipeWire's pulse server first, the source's name
 * ("alsa_input.usb-..."). Both are the char array at the start of
 * ma_device_id's union. */
const char* id_of(const ma_device_info& d) {
    return d.id.alsa;
}

/* The board's codec (0061): ALSA calls its card "ES8389-Audio". */
bool is_codec(const ma_device_info& d) {
    return lower(d.name).find("es8389") != std::string::npos;
}

/* The ES8389's left PGA select, and its items for each microphone:
 * from the schematic (V0.6.1), LIN1 is ES_MIC1, the LMA3729 MEMS
 * microphone, and LIN2 ES_MIC2, the jack's, through the CTIA/OMTP
 * switch; both single-ended on their P side, the N side of MIC1 tied to
 * ground. The driver's names (sound/soc/codecs/es8389.c). */
constexpr const char* kPgaL = "PGAL Select";
constexpr const char* kBuiltinItem = "Line 1P";
constexpr const char* kJackItem = "Line 2P";

/* A pulse monitor -- what a sink plays, offered as a capture device --
 * is not a microphone. */
bool is_monitor(const ma_device_info& d) {
    return lower(id_of(d)).find(".monitor") != std::string::npos;
}

/* A Bluetooth headset's microphone (0060): BlueZ's pulse source
 * ("bluez_input...", "bluez_source..."), or bluez-alsa's PCM. */
bool is_bluetooth(const ma_device_info& d) {
    const std::string id = lower(id_of(d));
    return id.find("bluez") != std::string::npos || id.find("bluealsa") != std::string::npos ||
           lower(d.name).find("bluetooth") != std::string::npos;
}

/* The card an ALSA id names. miniaudio's simplified ids are ":1,0" (the
 * plugin left for it to choose, 0060); "hw:1,0" and "plughw:1,0" are card
 * 1 too, and "dsnoop:CARD=Audio,DEV=0" is card Audio, by its id. Anything
 * else is its own. */
std::string card_of(const char* id) {
    int card = -1;
    if (std::sscanf(id, ":%d", &card) == 1 || std::sscanf(id, "hw:%d", &card) == 1 ||
        std::sscanf(id, "plughw:%d", &card) == 1) {
        return std::to_string(card);
    }
    const char* at = std::strstr(id, "CARD=");
    if (at) {
        std::string name = at + 5;
        return name.substr(0, name.find(','));
    }
    return id;
}

/* A USB device: ALSA says so in the card's name ("USB PnP Sound Device,
 * USB Audio"), pulse in the source's ("alsa_input.usb-..."), and the
 * kernel gives a USB card a usbid file. */
bool is_usb(const ma_device_info& d) {
    if (lower(d.name).find("usb") != std::string::npos || lower(id_of(d)).find("usb") != std::string::npos) {
        return true;
    }
    /* /proc/asound/cardN, and /proc/asound/<id>, a link to it: a USB card
     * has a usbid there ("0572:1b08", a Synaptics dongle, whose ALSA name
     * is "Hi-Res Audio"). */
    const std::string card = card_of(id_of(d));
    if (card.empty() || card.find('/') != std::string::npos) {
        return false;
    }
    const bool number = card.find_first_not_of("0123456789") == std::string::npos;
    std::error_code ec;
    return std::filesystem::exists("/proc/asound/" + (number ? "card" + card : card) + "/usbid", ec);
}

} // namespace

struct AudioCapture::Impl {
    ae_t* engine = nullptr;
    std::atomic<uint64_t>* frames = nullptr;
    ma_context context{};
    bool context_ok = false;
    ma_device device{};
    bool device_open = false;
    std::string id;             /* the open device's ALSA id; "" the default */
    SourceKind kind = SourceKind::None;
    /* A USB microphone that would not open: not tried again until it has
     * been unplugged, as the Tab5 waits for uac_generation() to move. */
    std::string refused;
    std::vector<float> scaled = std::vector<float>(4096);
    /* The codec's left channel alone (0061): its right is PGAR's, on the
     * grounded MIC1 N, and averaging the two read 6 dB low. Stepped over
     * in data_cb by this many; 1 for miniaudio's mono. */
    ma_uint32 channels = 1;
    /* PGAL Select as found, put back when the capture ends. */
    std::unique_ptr<AlsaEnum> pgal;
    std::string pgal_found;

    static void data_cb(ma_device* device, void* out, const void* in, ma_uint32 count) {
        (void)out;
        auto* self = static_cast<Impl*>(device->pUserData);
        const auto* x = static_cast<const float*>(in);
        const ma_uint32 ch = self->channels;
        while (count) {
            const ma_uint32 n = std::min<ma_uint32>(count, static_cast<ma_uint32>(self->scaled.size()));
            /* -1..1 to the 24-bit scale spectrum.h measures against: a
             * full-scale sample is SPECTRUM_SAMPLE_FULL_SCALE, as the Tab5's
             * 16-bit sources are scaled by 256 (analyzer.c, 0007). The
             * codec's left channel, or miniaudio's mono. */
            for (ma_uint32 i = 0; i < n; i++) {
                self->scaled[i] = x[i * ch] * SPECTRUM_SAMPLE_FULL_SCALE;
            }
            ae_feed(self->engine, self->scaled.data(), n);
            self->frames->fetch_add(n, std::memory_order_relaxed);
            x += n * ch;
            count -= n;
        }
    }

    void close() {
        if (device_open) {
            /* Stopped first (0062): miniaudio 0.11.25's uninit no longer
             * stops a device, only joins its thread, and that thread, its
             * ALSA card unplugged, loops in poll() on POLLERR without end
             * (ma_device_wait__alsa). Stopping writes its wakeup eventfd,
             * which ends the loop; then the callback has returned. */
            ma_device_stop(&device);
            ma_device_uninit(&device);
            device_open = false;
        }
        id.clear();
        kind = SourceKind::None;
    }

    /* The codec's left PGA on a microphone; its card from the device's
     * id, ":1,0" card 1. Found once, so the exit can put it back. */
    void select_codec_mic(const ma_device_info& codec, SourceKind k) {
        if (!pgal) {
            pgal = std::make_unique<AlsaEnum>("hw:" + card_of(id_of(codec)), kPgaL);
            pgal_found = pgal->get();
            LOG_INFO("audio: {} '{}' was '{}'", pgal->card(), kPgaL, pgal_found);
        }
        const char* item = k == SourceKind::Mic ? kJackItem : kBuiltinItem;
        if (pgal->get() != item && pgal->set(item)) {
            LOG_INFO("audio: {} '{}' = '{}'", pgal->card(), kPgaL, item);
        }
    }

    /* 0064: PGAL Select as the open input wants it, looked at every
     * pass. On a board, with the built-in microphone open, a headset
     * plugged in was heard: something -- the driver, on the jack's
     * event, is the guess -- had moved PGAL to the jack. Put back, and
     * said, so the log tells who. */
    void keep_codec_mic(SourceKind k) {
        if (!pgal || (k != SourceKind::Builtin && k != SourceKind::Mic)) {
            return;
        }
        const char* item = k == SourceKind::Mic ? kJackItem : kBuiltinItem;
        const std::string now = pgal->get();
        if (!now.empty() && now != item) {
            LOG_WARN("audio: {} '{}' is '{}', set elsewhere; back to '{}'", pgal->card(), kPgaL, now, item);
            pgal->set(item);
        }
    }

    void restore_codec() {
        if (pgal && !pgal_found.empty() && pgal->get() != pgal_found && pgal->set(pgal_found)) {
            LOG_INFO("audio: {} '{}' back to '{}'", pgal->card(), kPgaL, pgal_found);
        }
    }

    /* Open `which` (nullptr: the default), f32 at its own rate: mono by
     * miniaudio's average, or the codec in stereo for its left channel. */
    bool open(const ma_device_info* which, SourceKind k, SourceInfo& info) {
        const bool codec = k == SourceKind::Builtin || k == SourceKind::Mic;
        if (codec && which) {
            select_codec_mic(*which, k);
        }
        ma_device_config config = ma_device_config_init(ma_device_type_capture);
        config.capture.pDeviceID = which ? &which->id : nullptr;
        config.capture.format = ma_format_f32;
        config.capture.channels = codec ? 2 : 1;     /* otherwise miniaudio averages to mono */
        config.sampleRate = 0;                  /* the device's own */
        config.dataCallback = data_cb;
        config.pUserData = this;
        if (ma_device_init(&context, &config, &device) != MA_SUCCESS) {
            info.error = "could not open";
            return false;
        }
        device_open = true;
        channels = codec ? device.capture.channels : 1;
        /* Stopped, so no writer: the engine starts over at this rate. */
        ae_begin(engine, device.sampleRate);
        if (ma_device_start(&device) != MA_SUCCESS) {
            ma_device_uninit(&device);
            device_open = false;
            info.error = "could not start";
            return false;
        }
        id = which ? id_of(*which) : "";
        kind = k;
        info.kind = k;
        info.name = which ? which->name : device.capture.name;
        info.rate = device.sampleRate;
        info.channels = device.capture.internalChannels;
        info.error.clear();
        return true;
    }
};

AudioCapture::AudioCapture(ae_t* engine, std::string signal)
    : engine_(engine), signal_(std::move(signal)), impl_(std::make_unique<Impl>()) {
    impl_->engine = engine_;
    impl_->frames = &frames_;
    worker_ = std::thread([this] { signal_.empty() ? run() : run_signal(); });
}

AudioCapture::~AudioCapture() {
    stop_ = true;
    wake_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

SourceInfo AudioCapture::info() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return info_;
}

/* The devices: USB if there is one, else the default; looked at again
 * every kPoll. */
/* An input key 6 can choose (0060): the default device -- the codec's
 * microphone, built in or on the jack -- one USB card, its first capture
 * device, or a Bluetooth headset's microphone. ALSA lists a card several
 * times over (hw, plughw, dsnoop, sysdefault...); one entry a card. */
struct Candidate {
    std::string key;            /* "default", or "usb:" and the card */
    SourceKind kind;
    const ma_device_info* device;
};

void AudioCapture::next_input() {
    next_requested_ = true;
    wake_.notify_all();
}

/* The devices: the default and each USB card, looked at again every
 * kPoll. A USB microphone is taken over the default unless key 6 has
 * chosen otherwise; a chosen input that goes away gives the choice up. */
void AudioCapture::run() {
    Impl& m = *impl_;
    if (ma_context_init(nullptr, 0, nullptr, &m.context) != MA_SUCCESS) {
        LOG_ERROR("audio: no backend");
        std::lock_guard<std::mutex> lock(mutex_);
        info_ = SourceInfo{};
        info_.error = "no audio backend";
        return;
    }
    m.context_ok = true;
    LOG_INFO("audio: backend {}", ma_get_backend_name(m.context.backend));

    std::thread watcher = std::thread([this] { watch_devices(); });
    std::string current;        /* the open input's key; "" none */
    uint64_t frames_seen = 0;   /* frames_ when last looked at */
    auto progressed = std::chrono::steady_clock::now();     /* when it last moved */
    std::string chosen;         /* key 6's choice; "" automatic */
    while (!stop_) {
        ma_device_info* captures = nullptr;
        ma_uint32 count = 0;
        const bool listed = ma_context_get_devices(&m.context, nullptr, nullptr, &captures, &count) == MA_SUCCESS;

        /* The codec, as two inputs: its MEMS microphone, and the jack's
         * while something is plugged in (0061). Without it (a PC), the
         * system's default device. */
        std::vector<Candidate> inputs;
        const ma_device_info* codec = nullptr;
        for (ma_uint32 i = 0; listed && i < count && !codec; i++) {
            if (is_codec(captures[i])) {
                codec = &captures[i];
            }
        }
        if (codec) {
            inputs.push_back({"codec:builtin", SourceKind::Builtin, codec});
            if (jack_in_) {
                inputs.push_back({"codec:mic", SourceKind::Mic, codec});
            }
        } else if (listed && count > 0) {
            inputs.push_back({"default", SourceKind::Default, nullptr});
        }
        bool refused_listed = false;
        for (ma_uint32 i = 0; listed && i < count; i++) {
            if (m.refused == id_of(captures[i])) {
                refused_listed = true;
                continue;
            }
            if (is_monitor(captures[i]) || is_codec(captures[i])) {
                continue;
            }
            const bool bt = is_bluetooth(captures[i]);
            if (!bt && !is_usb(captures[i])) {
                continue;
            }
            const std::string key = bt ? std::string("bt:") + id_of(captures[i])
                                       : "usb:" + card_of(id_of(captures[i]));
            bool seen = false;
            for (const auto& c : inputs) {
                seen = seen || c.key == key;
            }
            if (!seen) {
                inputs.push_back({key, bt ? SourceKind::Bluetooth : SourceKind::Usb, &captures[i]});
            }
        }
        if (!refused_listed) {
            m.refused.clear();
        }

        const auto find = [&inputs](const std::string& key) -> int {
            for (size_t i = 0; i < inputs.size(); ++i) {
                if (inputs[i].key == key) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        if (!chosen.empty() && find(chosen) < 0) {
            LOG_INFO("audio: {} gone, the choice with it", chosen);
            chosen.clear();
        }
        if (next_requested_.exchange(false) && inputs.size() > 1) {
            const int at = find(current);
            chosen = inputs[static_cast<size_t>(at < 0 ? 0 : (at + 1) % static_cast<int>(inputs.size()))].key;
            LOG_INFO("audio: key 6 chose {}", chosen);
        }

        /* What should be open: the choice, else the first USB card, else a
         * Bluetooth headset, else the jack's microphone while something is
         * plugged in, else the board's microphone or the default -- one
         * someone plugged in or paired before the one always there. The
         * jack's as the Tab5 has it (0064): plain headphones give an
         * empty spectrum, named for the jack, which is the honest answer;
         * key 6 has the built-in one. */
        int want = chosen.empty() ? -1 : find(chosen);
        for (const SourceKind kind : {SourceKind::Usb, SourceKind::Bluetooth, SourceKind::Mic}) {
            for (size_t i = 0; want < 0 && i < inputs.size(); ++i) {
                if (inputs[i].kind == kind) {
                    want = static_cast<int>(i);
                }
            }
        }
        if (want < 0 && !inputs.empty()) {
            want = 0;
        }

        const auto now = std::chrono::steady_clock::now();
        const uint64_t frames = frames_.load(std::memory_order_relaxed);
        if (frames != frames_seen) {
            frames_seen = frames;
            progressed = now;
        }
        const bool stalled = m.device_open && now - progressed > kStall;
        if (stalled) {
            LOG_WARN("audio: {} gave nothing for {} ms", current,
                     std::chrono::duration_cast<std::chrono::milliseconds>(now - progressed).count());
        }
        const bool stopped = m.device_open && (stalled || ma_device_get_state(&m.device) != ma_device_state_started);
        SourceInfo next;
        bool changed = false;
        if (want < 0) {
            if (m.device_open || current != "none") {
                m.close();
                next.error = "no capture device";
                current = "none";
                changed = true;
            }
        } else if (inputs[static_cast<size_t>(want)].key != current || stopped || !m.device_open) {
            const Candidate c = inputs[static_cast<size_t>(want)];
            if (m.device_open) {
                LOG_INFO("audio: from {} to {}", current, c.key);
            }
            m.close();
            progressed = std::chrono::steady_clock::now();
            if (m.open(c.device, c.kind, next)) {
                LOG_INFO("audio: {} \"{}\" ({}), {} Hz", c.key, next.name.empty() ? "default" : next.name,
                         c.device ? id_of(*c.device) : "default", next.rate);
                current = c.key;
            } else {
                LOG_WARN("audio: {} refused: {}", c.key, next.error);
                if (c.device) {
                    m.refused = id_of(*c.device);      /* not again until it is unplugged */
                }
                if (chosen == c.key) {
                    chosen.clear();
                }
                current.clear();
            }
            changed = true;
        }
        if (m.device_open) {
            m.keep_codec_mic(m.kind);
        }
        const int n_inputs = static_cast<int>(inputs.size());
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (changed) {
                if (!m.device_open && next.error != info_.error) {
                    LOG_WARN("audio: no source: {}", next.error);
                }
                info_ = next;
            }
            info_.inputs = n_inputs;
        }

        std::unique_lock<std::mutex> lock(wake_mutex_);
        const bool jack_was = jack_in_;
        wake_.wait_for(lock, kPoll, [this, jack_was] {
            return stop_.load() || next_requested_.load() || jack_in_.load() != jack_was ||
                   devices_changed_.exchange(false);
        });
    }
    if (watcher.joinable()) {
        watcher.join();
    }
    m.close();
    m.restore_codec();
    ma_context_uninit(&m.context);
}

/* 0064: /dev/snd watched, so a card unplugged or plugged in is acted on
 * at once rather than at the next kPoll. Its nodes come and go a few at a
 * time; a card plugged in is opened only once udev has had a second to
 * give its nodes their group, or it would be refused until unplugged.
 * LOTHESOME_SND_DIR watches another directory (tools/unplug-test.sh).
 * Bluetooth's sources have no node there, and keep the poll. */
void AudioCapture::watch_devices() {
    const char* env = std::getenv("LOTHESOME_SND_DIR");
    const std::string dir = env && *env ? env : "/dev/snd";
    const int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd < 0 || inotify_add_watch(fd, dir.c_str(), IN_CREATE | IN_DELETE) < 0) {
        LOG_INFO("audio: {} not watched; looked at every {} s", dir,
                 std::chrono::duration_cast<std::chrono::seconds>(kPoll).count());
        if (fd >= 0) {
            ::close(fd);
        }
        return;
    }
    alignas(inotify_event) char buf[4096];
    while (!stop_) {
        pollfd p{fd, POLLIN, 0};
        if (poll(&p, 1, 250) <= 0) {
            continue;
        }
        bool created = false;
        /* the burst: read until it has been quiet for 100 ms */
        do {
            for (ssize_t n; (n = read(fd, buf, sizeof buf)) > 0;) {
                for (char* at = buf; at < buf + n;) {
                    const auto* e = reinterpret_cast<const inotify_event*>(at);
                    created = created || (e->mask & IN_CREATE);
                    at += sizeof(inotify_event) + e->len;
                }
            }
        } while (!stop_ && poll(&p, 1, 100) > 0);
        if (created) {
            for (int i = 0; i < 10 && !stop_; i++) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        devices_changed_ = true;
        wake_.notify_all();
    }
    ::close(fd);
}

void AudioCapture::set_jack(bool in) {
    if (jack_in_.exchange(in) != in) {
        wake_.notify_all();     /* the jack's microphone comes or goes now */
    }
}

/* The simulator's signal, in real time, a chunk at a time. */
void AudioCapture::run_signal() {
    test_signal_t s;
    const double rate = SPECTRUM_SAMPLE_RATE;
    if (!test_signal_init(&s, signal_.c_str(), rate)) {
        LOG_ERROR("audio: LOTHESOME_SIGNAL={} is not a signal (test_signal.h)", signal_);
        std::lock_guard<std::mutex> lock(mutex_);
        info_.error = "bad LOTHESOME_SIGNAL";
        return;
    }
    ae_begin(engine_, static_cast<uint32_t>(rate));
    {
        std::lock_guard<std::mutex> lock(mutex_);
        info_.kind = SourceKind::Signal;
        info_.name = signal_;
        info_.rate = static_cast<uint32_t>(rate);
        info_.channels = 1;
        info_.inputs = 1;
    }
    float buf[kChunk];
    const auto chunk = std::chrono::duration<double>(kChunk / rate);
    auto next = std::chrono::steady_clock::now();
    while (!stop_) {
        test_signal_fill(&s, buf, kChunk);
        ae_feed(engine_, buf, kChunk);
        frames_.fetch_add(kChunk, std::memory_order_relaxed);
        next += std::chrono::duration_cast<std::chrono::steady_clock::duration>(chunk);
        std::this_thread::sleep_until(next);
    }
}

} // namespace platform
