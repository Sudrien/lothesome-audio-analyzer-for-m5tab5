/*
 * meter_screen.h -- key 7: the sound level meter's readings large, and
 * under them what the analyzer is listening to -- the source, its rate
 * and channels, the Host/Slave switch, the FFT's resolution. The Tab5
 * has the readings on one line over its graph; at 320 x 170 the graph
 * keeps that line and this page has the room. F and X scroll.
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"

namespace screen {

class MeterScreen : public BaseScreen {
public:
    MeterScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

private:
    void build_content(lv_obj_t* content) override;
    void apply_colours();

    static void state_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void scroll_cb(lv_observer_t* observer, lv_subject_t* subject);

    lv_obj_t* content_{nullptr};
    lv_obj_t* caption_{nullptr};
    lv_obj_t* clip_{nullptr};
};

} // namespace screen
