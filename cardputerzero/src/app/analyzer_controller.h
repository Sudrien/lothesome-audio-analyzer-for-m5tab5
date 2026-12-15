/*
 * analyzer_controller.h -- the analyzer: the engine, where its samples
 * come from, and what the screen says about both. analyzer.c's app_main()
 * loop, less the drawing, which is analyzer_draw.c's.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "analyzer_engine.h"
#include "analyzer_source.h"
#include "audio_capture.h"
#include "jack.h"
#include "base_viewmodel.h"
#include "usb_switch.h"

#include "lvgl.h"

#include <chrono>
#include <memory>
#include <string>

namespace app {

struct AnalyzerOptions {
    std::string signal;         /* LOTHESOME_SIGNAL: a made-up source instead of the devices */
    bool check_usb_switch;      /* look at the Host/Slave switch (the device; a PC has none) */
    std::string usb_sysfs;      /* where to look: /sys/bus/usb/devices, or a made-up tree */
    int jack_gpio = 17;         /* HP_DET (0060) */
    int jack_level = 1;         /* its level with a plug in */
};

class AnalyzerController : public view::AnalyzerSource {
public:
    AnalyzerController(viewmodel::BaseViewModel& view_model, const AnalyzerOptions& options);
    ~AnalyzerController() override;

    AnalyzerController(const AnalyzerController&) = delete;
    AnalyzerController& operator=(const AnalyzerController&) = delete;

    bool compose(uint16_t* px, int w, int h, int view, bool dark, bool force) override;

private:
    void refresh_lines();

    static void timer_cb(lv_timer_t* timer);
    static void reset_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void slow_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void next_input_cb(lv_observer_t* observer, lv_subject_t* subject);

    viewmodel::BaseViewModel& view_model_;
    AnalyzerOptions options_;
    ae_t* engine_{nullptr};
    std::unique_ptr<platform::AudioCapture> capture_;
    std::unique_ptr<platform::Jack> jack_;
    lv_observer_t* next_input_observer_{nullptr};
    lv_timer_t* timer_{nullptr};
    lv_observer_t* reset_observer_{nullptr};
    lv_observer_t* slow_observer_{nullptr};
    std::chrono::steady_clock::time_point last_frame_;
    bool have_last_frame_{false};

    platform::UsbSwitch usb_switch_{platform::UsbSwitch::Unknown};
    int ticks_{0};
    uint64_t last_frames_{0};
    int quiet_ticks_{0};
    uint32_t fps_frames_{0};
};

} // namespace app
