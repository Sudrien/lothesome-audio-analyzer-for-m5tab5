/*
 * audio_capture.cpp -- see audio_capture.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "audio_capture.h"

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

namespace platform {
namespace {

/* src: chosen. How often the worker looks for a USB microphone coming or
 * going -- the Tab5's capture task asks every 250 ms (SOURCE_POLL_US), but
 * enumerating ALSA's devices costs more than asking a register. */
constexpr auto kPoll = std::chrono::seconds(2);

/* src: analyzer.c CAPTURE_CHUNK, the signal's chunk: 2.5 ms at 48 kHz. */
constexpr size_t kChunk = 120;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

/* A USB device: ALSA says so in the card's name ("USB PnP Sound Device,
 * USB Audio"), and the kernel gives a USB card a usbid file. */
bool is_usb(const ma_device_info& d) {
    if (lower(d.name).find("usb") != std::string::npos) {
        return true;
    }
    int card = -1;
    if (std::sscanf(d.id.alsa, "hw:%d", &card) == 1 || std::sscanf(d.id.alsa, "plughw:%d", &card) == 1) {
        std::error_code ec;
        return std::filesystem::exists("/proc/asound/card" + std::to_string(card) + "/usbid", ec);
    }
    return false;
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

    static void data_cb(ma_device* device, void* out, const void* in, ma_uint32 count) {
        (void)out;
        auto* self = static_cast<Impl*>(device->pUserData);
        const auto* x = static_cast<const float*>(in);
        while (count) {
            const ma_uint32 n = std::min<ma_uint32>(count, static_cast<ma_uint32>(self->scaled.size()));
            /* -1..1 to the 24-bit scale spectrum.h measures against: a
             * full-scale sample is SPECTRUM_SAMPLE_FULL_SCALE, as the Tab5's
             * 16-bit sources are scaled by 256 (analyzer.c, 0007). */
            for (ma_uint32 i = 0; i < n; i++) {
                self->scaled[i] = x[i] * SPECTRUM_SAMPLE_FULL_SCALE;
            }
            ae_feed(self->engine, self->scaled.data(), n);
            self->frames->fetch_add(n, std::memory_order_relaxed);
            x += n;
            count -= n;
        }
    }

    void close() {
        if (device_open) {
            ma_device_uninit(&device);  /* stops it: the callback has returned */
            device_open = false;
        }
        id.clear();
        kind = SourceKind::None;
    }

    /* Open `which` (nullptr: the default), mono f32 at its own rate. */
    bool open(const ma_device_info* which, SourceKind k, SourceInfo& info) {
        ma_device_config config = ma_device_config_init(ma_device_type_capture);
        config.capture.pDeviceID = which ? &which->id : nullptr;
        config.capture.format = ma_format_f32;
        config.capture.channels = 1;            /* miniaudio averages a stereo device to mono */
        config.sampleRate = 0;                  /* the device's own */
        config.dataCallback = data_cb;
        config.pUserData = this;
        if (ma_device_init(&context, &config, &device) != MA_SUCCESS) {
            info.error = "could not open";
            return false;
        }
        device_open = true;
        /* Stopped, so no writer: the engine starts over at this rate. */
        ae_begin(engine, device.sampleRate);
        if (ma_device_start(&device) != MA_SUCCESS) {
            ma_device_uninit(&device);
            device_open = false;
            info.error = "could not start";
            return false;
        }
        id = which ? which->id.alsa : "";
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

    while (!stop_) {
        ma_device_info* captures = nullptr;
        ma_uint32 count = 0;
        const bool listed = ma_context_get_devices(&m.context, nullptr, nullptr, &captures, &count) == MA_SUCCESS;
        const ma_device_info* usb = nullptr;
        bool open_listed = m.kind != SourceKind::Usb;
        bool refused_listed = false;
        for (ma_uint32 i = 0; listed && i < count; i++) {
            if (m.refused == captures[i].id.alsa) {
                refused_listed = true;
                continue;
            }
            if (!usb && is_usb(captures[i])) {
                usb = &captures[i];
            }
            if (m.kind == SourceKind::Usb && m.id == captures[i].id.alsa) {
                open_listed = true;
            }
        }
        if (!refused_listed) {
            m.refused.clear();
        }
        const bool stopped = m.device_open && ma_device_get_state(&m.device) != ma_device_state_started;

        SourceInfo next;
        bool changed = false;
        if (usb && (m.kind != SourceKind::Usb || m.id != usb->id.alsa || stopped)) {
            m.close();
            LOG_INFO("audio: USB microphone \"{}\" ({})", usb->name, usb->id.alsa);
            changed = m.open(usb, SourceKind::Usb, next);
            if (!changed) {
                LOG_WARN("audio: USB microphone refused: {}", next.error);
                m.refused = usb->id.alsa;
            }
        }
        if (!changed && (!m.device_open || stopped || (m.kind == SourceKind::Usb && !open_listed))) {
            if (m.device_open) {
                LOG_INFO("audio: {} gone", m.kind == SourceKind::Usb ? "USB microphone" : "capture device");
            }
            m.close();
            if (listed && count == 0) {
                next.error = "no capture device";
            } else if (m.open(nullptr, SourceKind::Default, next)) {
                LOG_INFO("audio: default capture \"{}\", {} Hz", next.name.empty() ? "default" : next.name, next.rate);
            }
            changed = true;
        }
        if (changed) {
            /* A device that will not open is tried every kPoll; said once. */
            if (m.device_open) {
                LOG_INFO("audio: {} Hz, {} channel(s) to mono", next.rate, next.channels);
            } else if (next.error != info().error) {
                LOG_WARN("audio: no source: {}", next.error);
            }
            std::lock_guard<std::mutex> lock(mutex_);
            info_ = next;
        }

        std::unique_lock<std::mutex> lock(wake_mutex_);
        wake_.wait_for(lock, kPoll, [this] { return stop_.load(); });
    }
    m.close();
    ma_context_uninit(&m.context);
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
