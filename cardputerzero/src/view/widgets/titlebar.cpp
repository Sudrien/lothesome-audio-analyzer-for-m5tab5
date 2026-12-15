/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "titlebar.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <string>

#include "asset_manager.h"
#include "bindings.h"
#include "device_status.h"
#include "store_status_assets.h"
#include "theme.h"
#include "ui_const.h"

namespace view::widgets {
namespace {

constexpr uint32_t kDeviceRefreshTicks = 5;

/* src: CardputerZero/launcher ext_components/cp0_lvgl/src/ui_app_page.cpp
 * (ca86b12), the Store's top bar: its height, padding and gaps, the
 * title's gold, the Wi-Fi bars and their thresholds, and the battery's
 * charging and low colours. */
constexpr int kBarHeight = 20;
constexpr uint32_t kTitleGold = 0xCCAA00;
constexpr uint32_t kWifiOn = 0x33CC33;
constexpr uint32_t kWifiOff = 0x4D4D4D;
constexpr uint32_t kCharging = 0xFFF2A8;
constexpr std::array<int, 4> kWifiHeights = {6, 9, 12, 15};
constexpr std::array<int, 4> kWifiThresholds = {1, 30, 60, 80};
constexpr int kLowBattery = 3;    /* below this, the battery blinks */
constexpr lv_opa_t kTabOpacity = 140;   /* src: chosen, 55 %: the tabs' brightness (0059) */

static_assert(kBarHeight == view::kTitleBarHeight, "theme.h's title bar is the Store's 20 px");

/* A coloured tab under a centred white label, as the Store's time and
 * battery components. */
lv_obj_t* status_tab(lv_obj_t* parent, const lv_image_dsc_t* background, int width, lv_obj_t** label) {
    auto* tab = lv_obj_create(parent);
    lv_obj_remove_style_all(tab);
    lv_obj_set_size(tab, width, kBarHeight);
    lv_obj_set_style_bg_image_src(tab, background, 0);
    /* The Store's art at full strength reads bright beside the analyzer's
     * black (0059): at 55 % over the black bar, as dark as the gold. */
    lv_obj_set_style_bg_image_opa(tab, kTabOpacity, 0);
    lv_obj_clear_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
    *label = lv_label_create(tab);
    lv_obj_center(*label);
    lv_obj_set_style_text_color(*label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(*label, &lv_font_montserrat_14, 0);
    lv_label_set_text(*label, "--");
    return tab;
}

void set_visible(lv_obj_t* obj, bool visible) {
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

} // namespace

TitleBar::TitleBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

TitleBar::~TitleBar() {
    if (page_observer_) {
        lv_observer_remove(page_observer_);
        page_observer_ = nullptr;
    }
    if (refresh_timer_) {
        lv_timer_delete(refresh_timer_);
        refresh_timer_ = nullptr;
    }
    if (battery_tab_) {
        lv_anim_delete(battery_tab_, blink_cb);
    }
}

void TitleBar::build() {
    if (core_obj_) {
        return;
    }

    /* Black in both themes, as the Store's screen is under its bar. */
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), kBarHeight);
    lv_obj_align(core_obj_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(core_obj_, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(core_obj_, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(core_obj_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(core_obj_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(core_obj_, 5, 0);
    lv_obj_set_style_pad_column(core_obj_, 4, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);

    /* The title, and after it the arrows that do something on this page
     * without Fn (refresh_arrows()): all the room the status leaves. */
    auto* left = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(left);
    lv_obj_set_height(left, kBarHeight);
    lv_obj_set_width(left, 0);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(left, 6, 0);
    lv_obj_clear_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    title_label_ = lv_label_create(left);
    lv_label_bind_text(title_label_, view_model_.title_subject(), nullptr);
    lv_label_set_long_mode(title_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(title_label_, LV_SIZE_CONTENT);
    const lv_font_t* title_font = assets_.load_standard_font(14);
    lv_obj_set_style_text_font(title_label_, title_font ? title_font : &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(title_label_, lv_color_hex(kTitleGold), 0);

    arrows_label_ = lv_label_create(left);
    const lv_font_t* arrow_font = assets_.load_font("Phosphor-Fill.ttf", 12);
    if (arrow_font) {
        lv_obj_set_style_text_font(arrows_label_, arrow_font, 0);
    }
    lv_obj_set_style_text_color(arrows_label_, lv_color_hex(kTitleGold), 0);
    page_observer_ = reactive::observe_obj(core_obj_, view_model_.current_page_subject(), page_cb, this);

    /* Ethernet, then Wi-Fi's four bars, each shown only when connected. */
    ethernet_image_ = lv_image_create(core_obj_);
    lv_image_set_src(ethernet_image_, &cp0_status_ethernet);
    wifi_panel_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(wifi_panel_);
    lv_obj_set_size(wifi_panel_, 22, 15);
    lv_obj_clear_flag(wifi_panel_, LV_OBJ_FLAG_SCROLLABLE);
    for (size_t i = 0; i < wifi_bars_.size(); ++i) {
        auto* bar = lv_obj_create(wifi_panel_);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 4, kWifiHeights[i]);
        lv_obj_set_pos(bar, static_cast<int32_t>(i) * 6, 15 - kWifiHeights[i]);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(kWifiOff), 0);
        wifi_bars_[i] = bar;
    }

    time_tab_ = status_tab(core_obj_, &cp0_status_time_background, 40, &time_label_);
    battery_tab_ = status_tab(core_obj_, &cp0_status_battery_background, 36, &battery_label_);

    refresh_arrows();
    refresh_time();
    refresh_device_status();
    refresh_timer_ = lv_timer_create(refresh_timer_cb, 1000, this);
}

/*
 * The arrows that work here without Fn, F X Z C, shown after the title
 * where a page has them (Errant Moving Map's): up and down on the meter
 * page (scroll) and the settings (choose). The analyzer has none.
 */
void TitleBar::refresh_arrows() {
    if (!arrows_label_) {
        return;
    }
    std::string text;
    if (view_model_.current_page() != model::AppPage::Analyzer) {
        text = std::string(ICON_CARET_UP) + ICON_CARET_DOWN;
    }
    lv_label_set_text(arrows_label_, text.c_str());
    set_visible(arrows_label_, !text.empty());
    /* The title gives way to the arrows, not the other way round. */
    lv_obj_update_layout(core_obj_);
    const int32_t room = lv_obj_get_content_width(lv_obj_get_parent(title_label_)) -
                         (text.empty() ? 0 : lv_obj_get_width(arrows_label_) + 6);
    lv_obj_set_style_max_width(title_label_, room > 0 ? room : 0, 0);
}

void TitleBar::page_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* title_bar = static_cast<TitleBar*>(lv_observer_get_user_data(observer));
    if (title_bar) {
        title_bar->refresh_arrows();
    }
}

void TitleBar::refresh_time() {
    const std::time_t now = std::time(nullptr);
    std::tm local_time{};
#if defined(_WIN32)
    localtime_s(&local_time, &now);
#else
    localtime_r(&now, &local_time);
#endif
    std::array<char, 6> text{};
    std::strftime(text.data(), text.size(), "%H:%M", &local_time);
    lv_label_set_text(time_label_, text.data());
}

void TitleBar::refresh_device_status() {
    const auto status = platform::read_device_status();

    set_visible(ethernet_image_, status.ethernet_connected);
    set_visible(wifi_panel_, status.wifi_connected);
    for (size_t i = 0; i < wifi_bars_.size(); ++i) {
        const bool on = status.wifi_connected && status.wifi_strength_percent >= kWifiThresholds[i];
        lv_obj_set_style_bg_color(wifi_bars_[i], lv_color_hex(on ? kWifiOn : kWifiOff), 0);
    }

    /* "--" with no battery to read, as the Store's; pale yellow while
     * charging; blinking under 3 %. */
    if (!status.battery_present) {
        lv_label_set_text(battery_label_, "--");
        lv_obj_set_style_text_color(battery_label_, lv_color_hex(0xFFFFFF), 0);
        return;
    }
    const int charge = std::clamp(status.battery_percent, 0, 100);
    std::array<char, 8> percent{};
    std::snprintf(percent.data(), percent.size(), "%d%%", charge);
    lv_label_set_text(battery_label_, percent.data());
    lv_obj_set_style_text_color(battery_label_, lv_color_hex(status.battery_charging ? kCharging : 0xFFFFFF), 0);

    const bool blink = charge < kLowBattery && !status.battery_charging;
    if (blink != low_battery_blink_) {
        low_battery_blink_ = blink;
        lv_anim_delete(battery_tab_, blink_cb);
        lv_obj_set_style_opa(battery_tab_, LV_OPA_COVER, 0);
        if (blink) {
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, battery_tab_);
            lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_20);
            lv_anim_set_duration(&a, 450);
            lv_anim_set_playback_duration(&a, 450);
            lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
            lv_anim_set_exec_cb(&a, blink_cb);
            lv_anim_start(&a);
        }
    }
}

void TitleBar::blink_cb(void* object, int32_t opacity) {
    lv_obj_set_style_opa(static_cast<lv_obj_t*>(object), static_cast<lv_opa_t>(opacity), 0);
}

void TitleBar::refresh_timer_cb(lv_timer_t* timer) {
    auto* title_bar = static_cast<TitleBar*>(lv_timer_get_user_data(timer));
    if (!title_bar) {
        return;
    }
    title_bar->refresh_time();
    if (++title_bar->refresh_tick_ >= kDeviceRefreshTicks) {
        title_bar->refresh_tick_ = 0;
        title_bar->refresh_device_status();
    }
}

} // namespace view::widgets
