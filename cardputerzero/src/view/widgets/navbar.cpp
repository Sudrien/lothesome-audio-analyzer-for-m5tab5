/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "navbar.h"

#include "asset_manager.h"
#include "bindings.h"
#include "linux_input.h"
#include "theme.h"
#include "tr.h"
#include "ui_const.h"

namespace view::widgets {
namespace {

struct IconSpec {
    const char* text;
    lv_event_cb_t click_cb;
    bool enabled = true;    /* shown dimmed when false: a state, not a key */
};

/* Each word centred over its key, 4 to 8: the keys' centres in screen
 * pixels (the template's, for its icons), placed absolutely, not by the
 * flex row, so a word's width cannot move it. */
constexpr int32_t kNavButtonW = 54;
constexpr std::array<int32_t, 5> kNavKeyCentreX = {54, 109, 162, 213, 266};

} // namespace

NavBar::NavBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

NavBar::~NavBar() {
    for (size_t i = 0; i < icon_buttons_.size(); ++i) {
        if (icon_buttons_[i]) {
            platform::unregister_nav_button(i, icon_buttons_[i]->root());
        }
    }

    if (page_observer_) {
        lv_observer_remove(page_observer_);
        page_observer_ = nullptr;
    }
    if (theme_observer_) {
        lv_observer_remove(theme_observer_);
        theme_observer_ = nullptr;
    }
    if (view_observer_) {
        lv_observer_remove(view_observer_);
        view_observer_ = nullptr;
    }
    if (slow_observer_) {
        lv_observer_remove(slow_observer_);
        slow_observer_ = nullptr;
    }
    for (auto** o : {&input_observer_, &inputs_observer_}) {
        if (*o) {
            lv_observer_remove(*o);
            *o = nullptr;
        }
    }
}

void NavBar::build() {
    if (core_obj_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), kNavBarHeight);
    lv_obj_align(core_obj_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(core_obj_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(core_obj_, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(core_obj_, 0, 0);
    lv_obj_set_style_pad_right(core_obj_, 0, 0);
    reactive::bind_theme(core_obj_, view_model_.dark_mode_subject(), reactive::ThemeRole::Bar);

    create_icon_buttons();
    page_observer_ = reactive::observe_obj(core_obj_, view_model_.current_page_subject(), update_icons_cb, this);
    theme_observer_ = reactive::observe_obj(core_obj_, view_model_.dark_mode_subject(), update_icons_cb, this);
    view_observer_ = reactive::observe_obj(core_obj_, view_model_.view_subject(), update_icons_cb, this);
    slow_observer_ = reactive::observe_obj(core_obj_, view_model_.slow_subject(), update_icons_cb, this);
    input_observer_ = reactive::observe_obj(core_obj_, view_model_.input_subject(), update_icons_cb, this);
    inputs_observer_ = reactive::observe_obj(core_obj_, view_model_.inputs_subject(), update_icons_cb, this);
    update_icon_buttons();
}

void NavBar::create_icon_buttons() {
    const auto light_color = view::palette(false).text;
    const auto dark_color = view::palette(true).text;
    /* Short words, in the screen's language, not icons. */
    icon_font_ = assets_.load_standard_font(12, app::StandardFontWeight::Regular);

    for (size_t i = 0; i < icon_buttons_.size(); ++i) {
        icon_buttons_[i] = std::make_unique<IconButton>(core_obj_,
                                                        view_model_,
                                                        kNavButtonW,
                                                        24,
                                                        "",
                                                        icon_font_ ? icon_font_ : &lv_font_montserrat_12,
                                                        light_color,
                                                        dark_color,
                                                        nullptr,
                                                        &view_model_,
                                                        true);
        icon_buttons_[i]->build();
        icon_buttons_[i]->fit_label();
        lv_obj_add_flag(icon_buttons_[i]->root(), LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_align(icon_buttons_[i]->root(), LV_ALIGN_LEFT_MID, kNavKeyCentreX[i] - kNavButtonW / 2, 0);
        platform::register_nav_button(i, icon_buttons_[i]->root());
    }
}

/* A word over each of keys 4 to 8, in the screen's language; no key
 * names. The same five on every page, the page's own lit:
 *
 *   4  the view: BARS, 1/3 OCT, FALL -- the word says which is shown,
 *      a press shows the next (from another page, the analyzer again)
 *   5  Fast or Slow, the 1/3 octaves' weighting -- says which it is
 *   6  the input in use: uac, bt, mic or built-in (0060); a press takes
 *      the next, when there is more than one -- dimmed when there is not
 *   7  LAeq: the meter's readings large, and what is being listened to
 *   8  the settings
 *
 * 7 and 8 from their own page go back to the analyzer, as ESC does.
 * ESC held 3 s exits, with no word of its own. */
void NavBar::update_icon_buttons() {
    const auto page = view_model_.current_page();
    const auto view = view_model_.view();
    const char* view_word = view == model::View::Oct ? _("1/3 oct") : view == model::View::Fall ? _("fall") : _("bars");
    const std::array<IconSpec, 5> keys = {{
        {view_word, view_cb},
        {view_model_.slow() ? _("slow") : _("fast"), toggle_slow_cb},
        {lv_subject_get_string(view_model_.input_subject()), input_cb,
         lv_subject_get_int(view_model_.inputs_subject()) > 1},
        {same("LAeq"), meter_cb},
        {_("settings"), settings_cb},
    }};
    const std::array<bool, 5> lit = {page == model::AppPage::Analyzer, false, false,
                                     page == model::AppPage::Meter, page == model::AppPage::Settings};

    platform::set_nav_shortcut_mode(false);

    static const lv_event_cb_t kAll[] = {view_cb, toggle_slow_cb, input_cb, meter_cb, settings_cb};
    for (size_t i = 0; i < icon_buttons_.size(); ++i) {
        auto& button = icon_buttons_[i];
        if (!button || !button->root()) {
            continue;
        }
        button->set_text(keys[i].text);
        for (auto cb : kAll) {
            lv_obj_remove_event_cb(button->root(), cb);
        }
        if (!keys[i].click_cb) {
            lv_obj_add_flag(button->root(), LV_OBJ_FLAG_HIDDEN);   /* a key with nothing to do */
            continue;
        }
        lv_obj_remove_flag(button->root(), LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_event_cb(button->root(), keys[i].click_cb, LV_EVENT_CLICKED, &view_model_);
        button->set_enabled(keys[i].enabled);
        button->set_lit(lit[i]);
    }
}

namespace {
viewmodel::BaseViewModel* vm_of(lv_event_t* event) {
    return static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
}
} // namespace

void NavBar::view_cb(lv_event_t* event) {
    auto* vm = vm_of(event);
    if (!vm) {
        return;
    }
    if (vm->current_page() != model::AppPage::Analyzer) {
        vm->show_page(model::AppPage::Analyzer);
    } else {
        vm->cycle_view();
    }
}

void NavBar::toggle_slow_cb(lv_event_t* event) {
    if (auto* vm = vm_of(event)) vm->toggle_slow();
}

void NavBar::input_cb(lv_event_t* event) {
    auto* vm = vm_of(event);
    if (vm && lv_subject_get_int(vm->inputs_subject()) > 1) {
        vm->request_next_input();
    }
}

void NavBar::meter_cb(lv_event_t* event) {
    if (auto* vm = vm_of(event)) vm->toggle_page(model::AppPage::Meter);
}

void NavBar::settings_cb(lv_event_t* event) {
    if (auto* vm = vm_of(event)) vm->toggle_page(model::AppPage::Settings);
}

void NavBar::update_icons_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);

    auto* nav_bar = static_cast<NavBar*>(lv_observer_get_user_data(observer));
    if (nav_bar) {
        nav_bar->update_icon_buttons();
    }
}

} // namespace view::widgets
