/*
 * meter_screen.cpp -- see meter_screen.h.
 *
 * SPDX-License-Identifier: MIT
 */

#include "meter_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include "tr.h"

namespace screen {
namespace {

/* src: chosen for 110 px of content: LAeq at 26 px, the other readings
 * at 14, then the details at 12, which scroll. */
constexpr int kBigY = 0;
constexpr int kReadingsY = 36;
constexpr int kDetailsY = 58;

} // namespace

MeterScreen::MeterScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void MeterScreen::build_content(lv_obj_t* content) {
    content_ = content;
    auto* f26 = assets().load_standard_font(26);
    auto* f14 = assets().load_standard_font(14, app::StandardFontWeight::Regular);
    auto* f12 = assets().load_standard_font(12, app::StandardFontWeight::Regular);

    caption_ = lv_label_create(content);
    lv_label_set_text(caption_, same("LAeq"));
    lv_obj_set_style_text_font(caption_, f14 ? f14 : &lv_font_montserrat_14, 0);
    lv_obj_set_pos(caption_, 8, kBigY + 12);

    auto* big = lv_label_create(content);
    lv_obj_set_style_text_font(big, f26 ? f26 : &lv_font_montserrat_24, 0);
    lv_obj_set_pos(big, 52, kBigY);
    lv_label_bind_text(big, view_model().big_subject(), nullptr);
    reactive::bind_theme(big, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    /* CLIP at the top right, as on the analyzer's source line. */
    clip_ = lv_label_create(content);
    lv_label_set_text(clip_, same("CLIP"));
    lv_obj_set_style_text_font(clip_, f14 ? f14 : &lv_font_montserrat_14, 0);
    lv_obj_align(clip_, LV_ALIGN_TOP_RIGHT, -8, kBigY + 10);
    lv_obj_set_style_bg_opa(clip_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(clip_, 3, 0);

    auto* readings = lv_label_create(content);
    lv_obj_set_width(readings, view::kScreenWidth - 16);
    lv_obj_set_pos(readings, 8, kReadingsY);
    lv_label_set_long_mode(readings, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(readings, f14 ? f14 : &lv_font_montserrat_14, 0);
    lv_label_bind_text(readings, view_model().readings_subject(), nullptr);
    reactive::bind_theme(readings, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    auto* details = lv_label_create(content);
    lv_obj_set_width(details, view::kScreenWidth - 16);
    lv_obj_set_pos(details, 8, kDetailsY);
    lv_label_set_long_mode(details, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(details, f12 ? f12 : &lv_font_montserrat_12, 0);
    lv_obj_set_style_pad_bottom(details, 4, 0);
    lv_label_bind_text(details, view_model().details_subject(), nullptr);
    reactive::bind_theme(details, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    lv_obj_add_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(content, LV_SCROLLBAR_MODE_AUTO);

    reactive::observe_obj(clip_, view_model().clip_subject(), state_cb, this);
    reactive::observe_obj(caption_, view_model().dark_mode_subject(), state_cb, this);
    reactive::observe_obj(content, view_model().scroll_subject(), scroll_cb, this);
    apply_colours();
}

void MeterScreen::apply_colours() {
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_obj_set_style_text_color(caption_, colors.primary, 0);
    lv_obj_set_style_text_color(clip_, lv_color_white(), 0);
    lv_obj_set_style_bg_color(clip_, colors.error, 0);
    if (lv_subject_get_int(view_model().clip_subject())) {
        lv_obj_remove_flag(clip_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(clip_, LV_OBJ_FLAG_HIDDEN);
    }
}

void MeterScreen::state_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    if (auto* self = static_cast<MeterScreen*>(lv_observer_get_user_data(observer))) {
        self->apply_colours();
    }
}

void MeterScreen::scroll_cb(lv_observer_t* observer, lv_subject_t* subject) {
    auto* self = static_cast<MeterScreen*>(lv_observer_get_user_data(observer));
    const int step = lv_subject_get_int(subject);
    if (!self || !self->content_ || step == 0) {
        return;
    }
    /* src: Errant's info page, about two lines a press. */
    lv_obj_scroll_by_bounded(self->content_, 0, step > 0 ? -32 : 32, LV_ANIM_ON);
}

} // namespace screen
