/*
 * settings_screen.h -- the settings: a row each, the chosen one lit, and
 * a line under them saying what it does. app/settings_page.cpp runs it;
 * this only shows the view model's st_* subjects. Errant Moving Map's.
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_screen.h"

#include <array>

namespace screen {

class SettingsScreen : public BaseScreen {
public:
    SettingsScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

private:
    void build_content(lv_obj_t* content) override;
    void update_rows();

    static void rows_cb(lv_observer_t* observer, lv_subject_t* subject);

    std::array<lv_obj_t*, 5> rows_{};    /* app/settings_page.h kRowCount, and room */
    lv_obj_t* status_{nullptr};
};

} // namespace screen
