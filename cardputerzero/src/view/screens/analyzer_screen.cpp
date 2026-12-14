/*
 * analyzer_screen.cpp -- see analyzer_screen.h.
 *
 * SPDX-License-Identifier: MIT
 */

#include "analyzer_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include "tr.h"

#include "src/misc/cache/instance/lv_image_cache.h"

namespace screen {
namespace {

/* src: chosen. A frame is asked for this often; the controller answers
 * only when a hop of new audio has come (AE_FRAME_HOP, 5.3 ms at 48 kHz),
 * so this is the framerate's ceiling: 50 fps, the Tab5's ~47 at most. */
constexpr uint32_t kRefreshMs = 20;

/* Two lines of 12 px text over the graph: Noto Sans CJK's line is about
 * 1.45 its size (Errant's 0069), so 16, not 14, or the second is cut. */
constexpr int kLineH = 16;
constexpr int kGraphY = 2 * kLineH;
constexpr int kGraphH = view::kScreenHeight - view::kTitleBarHeight - view::kNavBarHeight - kGraphY;

} // namespace

AnalyzerScreen::AnalyzerScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets,
                               view::AnalyzerSource& source)
    : BaseScreen(view_model, assets), source_(source) {
    pixels_.assign(static_cast<size_t>(view::kScreenWidth) * kGraphH, 0);
    init();
}

AnalyzerScreen::~AnalyzerScreen() {
    if (timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
    lv_image_cache_drop(&dsc_);
}

void AnalyzerScreen::build_content(lv_obj_t* content) {
    auto* font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    const lv_font_t* f = font ? font : &lv_font_montserrat_12;

    source_label_ = lv_label_create(content);
    lv_obj_set_size(source_label_, view::kScreenWidth - 6, kLineH);
    lv_obj_set_pos(source_label_, 3, 0);
    lv_label_set_long_mode(source_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(source_label_, f, 0);
    lv_label_bind_text(source_label_, view_model().source_subject(), nullptr);

    meter_label_ = lv_label_create(content);
    lv_obj_set_size(meter_label_, view::kScreenWidth - 6, kLineH);
    lv_obj_set_pos(meter_label_, 3, kLineH);
    lv_label_set_long_mode(meter_label_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(meter_label_, f, 0);
    lv_label_bind_text(meter_label_, view_model().meter_subject(), nullptr);
    reactive::bind_theme(meter_label_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    /* CLIP over the right of the meter line, as the Tab5 puts it beside
     * the readings: the input hit full scale, so they read low. */
    clip_label_ = lv_label_create(content);
    lv_label_set_text(clip_label_, same("CLIP"));
    lv_obj_set_style_text_font(clip_label_, f, 0);
    lv_obj_align(clip_label_, LV_ALIGN_TOP_RIGHT, -3, kLineH);
    lv_obj_set_style_bg_opa(clip_label_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(clip_label_, 3, 0);

    image_ = lv_image_create(content);
    lv_obj_set_pos(image_, 0, kGraphY);

    reactive::observe_obj(source_label_, view_model().source_state_subject(), state_cb, this);
    reactive::observe_obj(clip_label_, view_model().clip_subject(), state_cb, this);
    reactive::observe_obj(image_, view_model().dark_mode_subject(), force_cb, this);
    reactive::observe_obj(image_, view_model().view_subject(), force_cb, this);
    timer_ = lv_timer_create(refresh_timer_cb, kRefreshMs, this);
    apply_colours();
    refresh(true);
}

void AnalyzerScreen::refresh(bool force) {
    if (!source_.compose(pixels_.data(), view::kScreenWidth, kGraphH, static_cast<int>(view_model().view()),
                         view_model().is_dark_mode(), force)) {
        return;
    }
    lv_image_cache_drop(&dsc_);
    dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
    dsc_.header.w = static_cast<uint32_t>(view::kScreenWidth);
    dsc_.header.h = static_cast<uint32_t>(kGraphH);
    dsc_.header.stride = static_cast<uint32_t>(view::kScreenWidth * 2);
    dsc_.data_size = static_cast<uint32_t>(view::kScreenWidth * kGraphH * 2);
    dsc_.data = reinterpret_cast<const uint8_t*>(pixels_.data());
    lv_image_set_src(image_, &dsc_);
    lv_obj_invalidate(image_);
}

void AnalyzerScreen::apply_colours() {
    const auto colors = view::palette(view_model().is_dark_mode());
    lv_color_t c = colors.text;
    switch (static_cast<viewmodel::SourceState>(lv_subject_get_int(view_model().source_state_subject()))) {
        case viewmodel::SourceState::Warning: c = colors.warning; break;
        case viewmodel::SourceState::None: c = colors.error; break;
        default: break;
    }
    lv_obj_set_style_text_color(source_label_, c, 0);

    const bool clip = lv_subject_get_int(view_model().clip_subject()) != 0;
    lv_obj_set_style_text_color(clip_label_, lv_color_white(), 0);
    lv_obj_set_style_bg_color(clip_label_, colors.error, 0);
    if (clip) {
        lv_obj_remove_flag(clip_label_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(clip_label_, LV_OBJ_FLAG_HIDDEN);
    }
}

void AnalyzerScreen::refresh_timer_cb(lv_timer_t* timer) {
    auto* self = static_cast<AnalyzerScreen*>(lv_timer_get_user_data(timer));
    if (self) {
        self->refresh(false);
    }
}

void AnalyzerScreen::state_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* self = static_cast<AnalyzerScreen*>(lv_observer_get_user_data(observer));
    if (self) {
        self->apply_colours();
    }
}

void AnalyzerScreen::force_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* self = static_cast<AnalyzerScreen*>(lv_observer_get_user_data(observer));
    if (self && self->source_label_) {
        self->apply_colours();
        self->refresh(true);
    }
}

} // namespace screen
