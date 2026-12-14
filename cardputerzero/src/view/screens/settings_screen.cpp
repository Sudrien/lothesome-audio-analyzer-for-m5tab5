/*
 * settings_screen.cpp -- see settings_screen.h.
 *
 * SPDX-License-Identifier: MIT
 */

#include "settings_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"

#include <string>

namespace screen {
namespace {

/* src: Errant's points and settings pages' 17 px rows, and a status line
 * under them. */
constexpr int kRowH = 17;
constexpr int kTopPad = 3;

} // namespace

SettingsScreen::SettingsScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void SettingsScreen::build_content(lv_obj_t* content) {
    auto* font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    const lv_font_t* f12 = font ? font : &lv_font_montserrat_12;

    for (size_t i = 0; i < rows_.size(); ++i) {
        auto* row = lv_label_create(content);
        lv_obj_set_size(row, LV_PCT(100), kRowH);
        lv_obj_set_pos(row, 0, kTopPad + static_cast<int>(i) * kRowH);
        lv_obj_set_style_pad_left(row, 6, 0);
        lv_label_set_long_mode(row, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(row, f12, 0);
        lv_label_set_text(row, "");
        rows_[i] = row;
    }

    status_ = lv_label_create(content);
    lv_obj_set_width(status_, LV_PCT(100));
    lv_obj_set_pos(status_, 0, kTopPad + static_cast<int>(rows_.size()) * kRowH + 3);
    lv_obj_set_style_pad_hor(status_, 6, 0);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_font(status_, f12, 0);
    lv_label_bind_text(status_, view_model().st_status_subject(), nullptr);
    reactive::bind_theme(status_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    reactive::observe_obj(content, view_model().st_rows_subject(), rows_cb, this);
    reactive::observe_obj(content, view_model().st_selected_subject(), rows_cb, this);
    reactive::observe_obj(content, view_model().dark_mode_subject(), rows_cb, this);
    update_rows();
}

void SettingsScreen::update_rows() {
    const std::string text = lv_subject_get_string(view_model().st_rows_subject());
    const int selected = lv_subject_get_int(view_model().st_selected_subject());
    const auto colors = view::palette(view_model().is_dark_mode());
    size_t start = 0;
    for (size_t i = 0; i < rows_.size(); ++i) {
        std::string line;
        if (start <= text.size()) {
            const auto end = text.find('\n', start);
            line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            start = end == std::string::npos ? text.size() + 1 : end + 1;
        }
        lv_label_set_text(rows_[i], line.c_str());
        const bool lit = static_cast<int>(i) == selected;
        lv_obj_set_style_bg_color(rows_[i], colors.primary, 0);
        lv_obj_set_style_bg_opa(rows_[i], lit ? LV_OPA_20 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rows_[i], lit ? colors.primary : colors.text, 0);
    }
}

void SettingsScreen::rows_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    if (auto* self = static_cast<SettingsScreen*>(lv_observer_get_user_data(observer))) self->update_rows();
}

} // namespace screen
