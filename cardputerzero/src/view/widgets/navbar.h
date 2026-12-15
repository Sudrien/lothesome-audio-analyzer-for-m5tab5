/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_widget.h"
#include "base_viewmodel.h"
#include "icon_button.h"

#include <array>
#include <memory>

namespace app {
class AssetManager;
}

namespace view::widgets {

class NavBar : public BaseWidgets {
public:
    NavBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    ~NavBar() override;

    void build() override;

private:
    void create_icon_buttons();
    void update_icon_buttons();

    static void view_cb(lv_event_t* event);
    static void toggle_slow_cb(lv_event_t* event);
    static void input_cb(lv_event_t* event);
    static void meter_cb(lv_event_t* event);
    static void settings_cb(lv_event_t* event);
    static void update_icons_cb(lv_observer_t* observer, lv_subject_t* subject);

    viewmodel::BaseViewModel& view_model_;
    app::AssetManager& assets_;
    std::array<std::unique_ptr<IconButton>, 5> icon_buttons_;
    lv_font_t* icon_font_{nullptr};
    lv_observer_t* page_observer_{nullptr};
    lv_observer_t* theme_observer_{nullptr};
    lv_observer_t* view_observer_{nullptr};
    lv_observer_t* slow_observer_{nullptr};
    lv_observer_t* input_observer_{nullptr};     /* key 6's word */
    lv_observer_t* inputs_observer_{nullptr};    /* and whether it does anything */
};

} // namespace view::widgets
