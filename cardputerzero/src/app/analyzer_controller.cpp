/*
 * analyzer_controller.cpp -- see analyzer_controller.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "analyzer_controller.h"

#include "analyzer_draw.h"
#include "logger.h"
#include "tr.h"

#include <cctype>
#include <cstdio>

#include "spectrum.h"

namespace app {
namespace {

/* src: analyzer.c METER_DRAW_US, the readout's refresh: 250 ms. The
 * source line and the switch are looked at on the same tick. */
constexpr uint32_t kTickMs = 250;

/* src: chosen. Ticks between looks at the Host/Slave switch (2 s), and
 * ticks without a sample before the source line says so (2 s -- the
 * Tab5's capture() gives up on a frame after ~100 ms, but a frame is
 * not a line of text that should flicker). */
constexpr int kSwitchTicks = 8;
constexpr int kQuietTicks = 8;

/* src: chosen. The waterfall shows ten seconds, as the Tab5's 10.5. */
constexpr float kFallSeconds = 10.0f;

/* A frame's dt is held to this, so a stall (a source change, the app in
 * the background) does not leap the ballistics. */
constexpr float kMaxDt = 0.1f;

bool lower_has(std::string s, const char* what) {
    for (auto& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s.find(what) != std::string::npos;
}

} // namespace

AnalyzerController::AnalyzerController(viewmodel::BaseViewModel& view_model, const AnalyzerOptions& options)
    : view_model_(view_model), options_(options) {
    engine_ = ae_create();
    ae_set_slow(engine_, view_model_.slow());
    capture_ = std::make_unique<platform::AudioCapture>(engine_, options_.signal);
    if (options_.check_usb_switch) {
        usb_switch_ = platform::usb_switch_state(options_.usb_sysfs);
    }
    if (options_.signal.empty()) {
        jack_ = std::make_unique<platform::Jack>(options_.jack_gpio, options_.jack_level);
    }
    reset_observer_ = lv_subject_add_observer(view_model_.reset_subject(), reset_cb, this);
    next_input_observer_ = lv_subject_add_observer(view_model_.next_input_subject(), next_input_cb, this);
    slow_observer_ = lv_subject_add_observer(view_model_.slow_subject(), slow_cb, this);
    timer_ = lv_timer_create(timer_cb, kTickMs, this);
    refresh_lines();
}

AnalyzerController::~AnalyzerController() {
    if (timer_) {
        lv_timer_delete(timer_);
    }
    if (reset_observer_) {
        lv_observer_remove(reset_observer_);
    }
    if (slow_observer_) {
        lv_observer_remove(slow_observer_);
    }
    if (next_input_observer_) {
        lv_observer_remove(next_input_observer_);
    }
    capture_.reset();       /* the writer stopped before the engine goes */
    ae_destroy(engine_);
}

bool AnalyzerController::compose(uint16_t* px, int w, int h, int view, bool dark, bool force) {
    ae_set_bars(engine_, ad_graph_w(w));
    ae_set_wf_rate(engine_, static_cast<float>(ad_fall_rows(h)) / kFallSeconds);

    const auto now = std::chrono::steady_clock::now();
    float dt = have_last_frame_ ? std::chrono::duration<float>(now - last_frame_).count() : 0.0f;
    if (dt > kMaxDt) {
        dt = kMaxDt;
    }
    const bool fresh = ae_frame(engine_, dt);
    if (fresh) {
        last_frame_ = now;
        have_last_frame_ = true;
        fps_frames_++;
    }
    if (!fresh && !force) {
        return false;
    }
    canvas_t c{px, w, h};
    const ad_palette_t palette = ad_palette();
    (void)dark;    /* night only (0059) */
    ad_draw(&c, engine_, static_cast<ae_view_t>(view), &palette);
    return true;
}

/* The source line, as the Tab5's draw_source(), CLIP, and on key 7's
 * page the meter's readings, as its draw_meters(). */
void AnalyzerController::refresh_lines() {
    /* The jack, for the capture: its microphone is an input only with a
     * plug in (0061). */
    if (jack_) {
        capture_->set_jack(jack_->read() == platform::JackState::In);
    }
    const auto info = capture_->info();
    std::string text;
    auto state = viewmodel::SourceState::Ok;
    switch (info.kind) {
        case platform::SourceKind::Usb: {
            /* "USB <product>", as the Tab5's label (0008). ALSA's name is
             * the card's and then what it is ("USB PnP Sound Device, USB
             * Audio"): the card's alone, and no second "USB". */
            std::string name = info.name.substr(0, info.name.find(", "));
            if (name.find("USB") == std::string::npos) {
                name = "USB " + name;
            }
            /* The rate when it is not 48 kHz, as the Tab5's (0008). */
            text = info.rate == 48000 ? name : tr::format("%s, %.1f kHz", name.c_str(), info.rate / 1000.0);
            break;
        }
        case platform::SourceKind::Builtin:
            text = _("built-in mic");
            break;
        case platform::SourceKind::Mic:
            text = _("headset mic");
            break;
        case platform::SourceKind::Default:
            text = info.name.empty() ? std::string(_("built-in mic")) : info.name;
            break;
        case platform::SourceKind::Bluetooth:
            text = lower_has(info.name, "bluetooth") ? info.name : tr::format("Bluetooth %s", info.name.c_str());
            break;
        case platform::SourceKind::Signal:
            text = tr::format(_("test signal: %s"), info.name.c_str());
            break;
        default:
            text = _("no microphone");
            state = viewmodel::SourceState::None;
            break;
    }

    /* Key 6's word: what is in use. "uac" a USB Audio Class device, "bt"
     * a Bluetooth headset, "mic" the jack's, "built-in" the board's --
     * the codec's PGA on each, 0061. */
    const char* word = "--";
    switch (info.kind) {
        case platform::SourceKind::Usb: word = same("uac"); break;
        case platform::SourceKind::Bluetooth: word = same("bt"); break;
        case platform::SourceKind::Signal: word = _("test"); break;
        case platform::SourceKind::Mic: word = _("mic"); break;
        case platform::SourceKind::Builtin:
        case platform::SourceKind::Default: word = _("built-in"); break;
        default: break;
    }
    view_model_.set_input(word, info.inputs);

    /* Samples stopped: said, not drawn as silence. */
    const uint64_t frames = capture_->frames();
    quiet_ticks_ = frames == last_frames_ ? quiet_ticks_ + 1 : 0;
    last_frames_ = frames;
    if (info.kind != platform::SourceKind::None && quiet_ticks_ >= kQuietTicks) {
        text = tr::format(_("no sound from %s"), text.c_str());
        state = viewmodel::SourceState::Warning;
    }

    /* The Host/Slave switch: a USB microphone cannot be heard at Slave. */
    if (info.kind != platform::SourceKind::Usb && usb_switch_ == platform::UsbSwitch::NotHost) {
        text += std::string(" \xc2\xb7 ") + _("USB off: switch to Host");
        if (state == viewmodel::SourceState::Ok) {
            state = viewmodel::SourceState::Warning;
        }
    }
    view_model_.set_source(text.c_str(), state);

    /* Nothing measured yet -- no source, or a reset with no samples since
     * -- reads as dashes, not spectrum.h's -180 for log10 of nothing. */
    const ae_meter_t m = ae_meter(engine_);
    const unsigned t = static_cast<unsigned>(m.secs);
    char laeq[16], lafmax[16], lcpeak[16];
    const auto level = [](char* out, size_t n, float db) {
        if (db < -150.0f) {
            std::snprintf(out, n, "--");
        } else {
            std::snprintf(out, n, "%.1f", static_cast<double>(db));
        }
    };
    level(laeq, sizeof(laeq), m.laeq);
    level(lafmax, sizeof(lafmax), m.lafmax);
    level(lcpeak, sizeof(lcpeak), m.lcpeak);
    char elapsed[24];
    std::snprintf(elapsed, sizeof(elapsed), "%u:%02u:%02u", t / 3600, t / 60 % 60, t % 60);
    view_model_.set_clip(m.clip);

    /* The meter page (7): LAeq large, the rest under it, then a line each
     * of what is being listened to and how it is measured. */
    if (view_model_.current_page() != model::AppPage::Meter) {
        return;
    }
    const std::string big = std::string(laeq) + " dB";
    char buf[96];
    std::snprintf(buf, sizeof(buf), "LAFmax %s   LCpeak %s   %s", lafmax, lcpeak, elapsed);
    std::string details = text;
    if (info.rate) {
        const float rate = static_cast<float>(info.rate);
        details += tr::format("\n%.1f kHz, %u ch \u2192 mono", rate / 1000.0f, info.channels);
        /* spectrum.h's stages: the slowest's bins at the bottom, stage 0's
         * at the top -- 2.9 and 46.9 Hz at 48 kHz. */
        details += "\n" + tr::format(_("FFT bins %.1f Hz (bass) to %.1f Hz (top)"),
                                     spectrum_stage_hz_per_bin(rate, SPECTRUM_STAGES - 1),
                                     spectrum_stage_hz_per_bin(rate, 0));
    }
    const char* sw = usb_switch_ == platform::UsbSwitch::Host      ? "Host"
                     : usb_switch_ == platform::UsbSwitch::NotHost ? "Slave"
                     : options_.check_usb_switch                    ? _("unknown")
                                                                    : _("not looked at");
    details += "\n" + tr::format("%s: %s", _("USB switch"), sw);
    details += "\n";
    details += _("dB re a full-scale sine, not dB SPL.");
    view_model_.set_meter_page(big.c_str(), buf, details.c_str());
}

void AnalyzerController::timer_cb(lv_timer_t* timer) {
    auto* self = static_cast<AnalyzerController*>(lv_timer_get_user_data(timer));
    if (!self) {
        return;
    }
    if (++self->ticks_ % kSwitchTicks == 0) {
        if (self->options_.check_usb_switch) {
            const auto now = platform::usb_switch_state(self->options_.usb_sysfs);
            if (now != self->usb_switch_) {
                LOG_INFO("USB switch: {}", now == platform::UsbSwitch::Host      ? "Host"
                                           : now == platform::UsbSwitch::NotHost ? "not Host"
                                                                                  : "unknown");
            }
            self->usb_switch_ = now;
        }
    }
    /* The log's fps, every 10 s, as the Tab5 logs its frame times. */
    if (self->ticks_ % 40 == 0) {
        LOG_INFO("{:.1f} fps", self->fps_frames_ / 10.0);
        self->fps_frames_ = 0;
    }
    self->refresh_lines();
}

void AnalyzerController::reset_cb(lv_observer_t* observer, lv_subject_t* subject) {
    auto* self = static_cast<AnalyzerController*>(lv_observer_get_user_data(observer));
    if (self && lv_subject_get_int(subject) > 0) {
        LOG_INFO("meter reset");
        ae_request_reset(self->engine_);
    }
}

void AnalyzerController::next_input_cb(lv_observer_t* observer, lv_subject_t* subject) {
    auto* self = static_cast<AnalyzerController*>(lv_observer_get_user_data(observer));
    if (self && lv_subject_get_int(subject) > 0) {
        self->capture_->next_input();
    }
}

void AnalyzerController::slow_cb(lv_observer_t* observer, lv_subject_t* subject) {
    auto* self = static_cast<AnalyzerController*>(lv_observer_get_user_data(observer));
    if (self) {
        ae_set_slow(self->engine_, lv_subject_get_int(subject) != 0);
    }
}

} // namespace app
