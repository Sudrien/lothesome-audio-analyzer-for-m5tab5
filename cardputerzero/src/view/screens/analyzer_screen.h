/*
 * analyzer_screen.h -- the analyzer: a line naming the source, a line of
 * the meter's readings, and under them the graph -- the controller's
 * RGB565 frame in an lv_image. The Tab5's screen, from the top down.
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "analyzer_source.h"
#include "base_screen.h"

#include <vector>

namespace screen {

class AnalyzerScreen : public BaseScreen {
public:
    AnalyzerScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets, view::AnalyzerSource& source);
    ~AnalyzerScreen() override;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(bool force);
    void apply_colours();

    static void refresh_timer_cb(lv_timer_t* timer);
    static void state_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void force_cb(lv_observer_t* observer, lv_subject_t* subject);

    view::AnalyzerSource& source_;
    std::vector<uint16_t> pixels_;
    lv_image_dsc_t dsc_{};
    lv_obj_t* image_{nullptr};
    lv_obj_t* source_label_{nullptr};
    lv_obj_t* meter_label_{nullptr};
    lv_obj_t* clip_label_{nullptr};
    lv_timer_t* timer_{nullptr};
};

} // namespace screen
