/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_widget.h"
#include "base_viewmodel.h"

#include <array>

namespace app {
class AssetManager;
}

namespace view::widgets {

/*
 * The title and status line, as the CardputerZero Store draws it
 * (CardputerZero/launcher's cp0_lvgl UIAppTopBar, 0058): 20 px, black in
 * both themes; the title in the Store's gold, then the arrows that work
 * on this page; Ethernet and Wi-Fi only when connected; the clock and the
 * battery on the Store's own coloured tabs.
 */
class TitleBar : public BaseWidgets {
public:
    TitleBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    ~TitleBar() override;

    void build() override;

private:
    void refresh_time();
    void refresh_arrows();
    static void page_cb(lv_observer_t* observer, lv_subject_t* subject);
    void refresh_device_status();
    static void refresh_timer_cb(lv_timer_t* timer);
    static void blink_cb(void* object, int32_t opacity);

    viewmodel::BaseViewModel& view_model_;
    app::AssetManager& assets_;
    lv_obj_t* title_label_{nullptr};
    lv_obj_t* arrows_label_{nullptr};
    lv_observer_t* page_observer_{nullptr};
    lv_obj_t* ethernet_image_{nullptr};
    lv_obj_t* wifi_panel_{nullptr};
    std::array<lv_obj_t*, 4> wifi_bars_{};
    lv_obj_t* time_tab_{nullptr};
    lv_obj_t* time_label_{nullptr};
    lv_obj_t* battery_tab_{nullptr};
    lv_obj_t* battery_label_{nullptr};
    bool low_battery_blink_{false};
    lv_timer_t* refresh_timer_{nullptr};
    uint32_t refresh_tick_{0};
};

} // namespace view::widgets
