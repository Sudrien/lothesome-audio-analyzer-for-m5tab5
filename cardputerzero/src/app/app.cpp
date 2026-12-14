/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "analyzer_controller.h"
#include "application_config.h"
#include "asset_manager.h"
#include "base_viewmodel.h"
#include "help_popup.h"
#include "linux_input.h"
#include "logger.h"
#include "screen_manager.h"
#include "screenshot_service.h"
#include "settings_page.h"
#include "theme.h"
#include "toast.h"
#include "tr.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "lothesome-analyzer.conf"
#endif

namespace app {
namespace {

/* A translated "... %s ..." as the text before and after the %s, for a
 * toast that draws the middle highlighted: the word order is the
 * language's, not English's. Errant Moving Map's. */
std::pair<std::string, std::string> split_at_s(const char* text) {
    const std::string t = text;
    const auto at = t.find("%s");
    if (at == std::string::npos) {
        return {t, ""};
    }
    return {t.substr(0, at), t.substr(at + 2)};
}

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

/* $XDG_CONFIG_HOME/lothesome-analyzer, else ~/.config/lothesome-analyzer:
 * the user's copy, laid over the installed one (Errant's 0073). */
std::string writable_config_path() {
#if USE_DESKTOP
    return APP_CONFIG_FILE;
#else
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg_config_home);
        if (!root.empty() && root.is_absolute()) {
            return (root / "lothesome-analyzer" / "lothesome-analyzer.conf").string();
        }
    }
    if (const char* home = std::getenv("HOME")) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / "lothesome-analyzer" / "lothesome-analyzer.conf").string();
        }
    }
    return APP_CONFIG_FILE;
#endif
}

/* The theme, the view and Fast/Slow, written to the user's copy as they
 * change, as the Tab5 keeps its language across a power-off. */
struct Persistence {
    std::string path;
    viewmodel::BaseViewModel* view_model;
    ApplicationConfig last;
};

void persist_observer(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* p = static_cast<Persistence*>(lv_observer_get_user_data(observer));
    if (!p) {
        return;
    }
    ApplicationConfig now;
    now.dark_mode = p->view_model->is_dark_mode();
    now.view = static_cast<int>(p->view_model->view());
    now.slow = p->view_model->slow();
    now.language = p->view_model->language();
    if (now.dark_mode == p->last.dark_mode && now.view == p->last.view && now.slow == p->last.slow &&
        now.language == p->last.language) {
        return;
    }
    p->last = now;
    std::string error;
    if (save_application_config(p->path, now, error)) {
        LOG_INFO("saved config: {}", p->path);
    } else {
        LOG_WARN("failed to save config {}: {}", p->path, error);
    }
}

class ShortcutController {
public:
    ShortcutController(viewmodel::BaseViewModel& view_model, AssetManager& assets, SettingsPage& settings)
        : view_model_(view_model),
          settings_(settings),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)),
          help_popup_(std::make_unique<view::widgets::HelpPopup>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        help_popup_->build();
        platform::set_global_key_listener(global_key_listener, this);
        platform::set_key_release_listener(key_release_listener, this);
    }

    ~ShortcutController() {
        platform::clear_key_release_listener(key_release_listener, this);
        platform::clear_global_key_listener(global_key_listener, this);
    }

    /* A key as if pressed and let go: the simulator's LOTHESOME_KEYS. A
     * `held` key is pressed long, as Enter to reset. */
    void inject(uint32_t key, bool held) {
        if (!handle_key(key, false)) {
            platform::press_nav_key(key);
        }
        if (held) {
            handle_key(key, true);
        }
        handle_release(key);
    }

private:
    bool handle_key(uint32_t key, bool long_pressed) {
        if (key == platform::kKeyPrintScreen) {
            if (!long_pressed) {
                const auto result = platform::screenshot::capture_active_screen();
                if (result.success) {
                    LOG_INFO("screenshot saved: {}", result.path);
                    const auto parts = split_at_s(_("Saved to %s"));
                    toast_->show_highlighted(parts.first, result.path, parts.second,
                                             view::widgets::ToastTone::Success, 5200, true);
                } else {
                    LOG_WARN("screenshot failed: {}", result.error);
                    toast_->show(tr::format(_("Screenshot failed: %s"), result.error.c_str()),
                                 view::widgets::ToastTone::Error, 3200);
                }
            }
            return true;
        }

        if (key == platform::kKeyHelp) {
            if (!long_pressed) {
                toast_->hide();
                if (help_popup_->visible()) {
                    help_popup_->hide();
                } else {
                    help_popup_->show(view_model_.current_page());
                }
            }
            return true;
        }

        if (help_popup_->visible()) {
            if (key == LV_KEY_ESC && !long_pressed) {
                help_popup_->hide();
            }
            return true;
        }

        const auto page = view_model_.current_page();
        if (key >= '4' && key <= '8') {
            return false;   /* the nav bar's, on every page */
        }

        /* Off the analyzer, ESC goes back to it, at once. */
        if (page != model::AppPage::Analyzer && key == LV_KEY_ESC) {
            if (!long_pressed) {
                view_model_.show_page(model::AppPage::Analyzer);
            }
            return true;
        }

        /* The settings: up and down choose, Enter changes. */
        if (page == model::AppPage::Settings) {
            if (!long_pressed) {
                settings_.handle_key(key);
            }
            return true;
        }

        /* The meter page: up and down scroll; Enter held resets, below. */
        if (page == model::AppPage::Meter && !long_pressed &&
            (key == LV_KEY_UP || key == LV_KEY_DOWN || key == 'f' || key == 'F' || key == 'x' || key == 'X')) {
            view_model_.scroll(key == LV_KEY_DOWN || key == 'x' || key == 'X' ? 1 : -1);
            return true;
        }

        /* ESC held 3 s exits; Enter held 3 s resets the meter -- a hold,
         * not a press, as the Tab5's half-second touch, so no stray key
         * wipes a measurement. Each says so while it is held. */
        if (key != LV_KEY_ESC && key != LV_KEY_ENTER) {
            return true;    /* no other key does anything here */
        }
        if (long_pressed) {
            if (held_key_ == key) {
                toast_->hide();
                if (key == LV_KEY_ESC) {
                    view_model_.request_quit();
                } else {
                    view_model_.request_reset();
                    toast_->show(_("Meter reset"), view::widgets::ToastTone::Success, 1600);
                }
                held_done_ = true;
            }
            return true;
        }
        held_key_ = key;
        held_done_ = false;
        const auto parts = split_at_s(key == LV_KEY_ESC ? _("Hold %s to exit") : _("Hold %s to reset the meter"));
        toast_->show_persistent_highlighted(parts.first, key == LV_KEY_ESC ? "ESC" : "ENTER", parts.second,
                                            view::widgets::ToastTone::Warning);
        return true;
    }

    void handle_release(uint32_t key) {
        if (key != held_key_) {
            return;
        }
        if (!held_done_) {
            toast_->hide();
        }
        held_key_ = 0;
        held_done_ = false;
    }

    static bool global_key_listener(uint32_t key, const char*, bool long_pressed, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        return controller && controller->handle_key(key, long_pressed);
    }

    static void key_release_listener(uint32_t key, const char*, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        if (controller) {
            controller->handle_release(key);
        }
    }

    viewmodel::BaseViewModel& view_model_;
    SettingsPage& settings_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::HelpPopup> help_popup_;
    uint32_t held_key_{0};
    bool held_done_{false};
};

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }
    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }
    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("lothesome");

    /* The screen's language: LANG as the app was started with it. */
    i18n_init();
    i18n_set_lang(tr::from_lang_env(std::getenv("LANG")));
    LOG_INFO("language: {} (LANG={})", i18n_lang_code(i18n_lang()),
             std::getenv("LANG") ? std::getenv("LANG") : "");

    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    viewmodel::BaseViewModel view_model;
    /* The installed file first, then the user's over it (Errant's 0073). */
    std::string base_config_path = APP_CONFIG_FILE;
    std::string user_config_path = writable_config_path();
#if USE_DESKTOP
    /* LOTHESOME_CONFIG (simulator only): this file instead of the
     * repository's, read and written, so the screenshot script's runs
     * leave config/ as it is. */
    if (const char* c = std::getenv("LOTHESOME_CONFIG")) {
        base_config_path = user_config_path = c;
    }
#endif
    ApplicationConfig config;
    std::string config_error;
    if (load_application_config(base_config_path, config, config_error)) {
        LOG_INFO("loaded config: {}", base_config_path);
    } else {
        LOG_WARN("failed to load config {}: {}; using defaults", base_config_path, config_error);
    }
    if (user_config_path != base_config_path) {
        std::error_code filesystem_error;
        if (std::filesystem::is_regular_file(user_config_path, filesystem_error)) {
            if (load_application_config(user_config_path, config, config_error)) {
                LOG_INFO("loaded config: {} over it", user_config_path);
            } else {
                LOG_WARN("failed to load config {}: {}", user_config_path, config_error);
            }
        }
    }
    view_model.set_dark_mode(config.dark_mode);
    view_model.set_view(static_cast<model::View>(config.view));
    view_model.set_slow(config.slow);
    /* A language chosen on the settings page, over LANG's. */
    SettingsPage::apply_language(config.language);
    view_model.set_language(config.language);
    LOG_INFO("language: {} ({})", i18n_lang_code(i18n_lang()), config.language < 0 ? "LANG's" : "chosen");

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    view::apply_lvgl_theme(display, view_model.is_dark_mode(), standard_font ? standard_font : LV_FONT_DEFAULT);

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    /* The source: the devices, or LOTHESOME_SIGNAL's made-up audio
     * (test_signal.h). The Host/Slave switch is looked at on the device;
     * on a PC only when LOTHESOME_USB_SYSFS names a tree to look in. */
    AnalyzerOptions options;
    if (const char* sig = std::getenv("LOTHESOME_SIGNAL")) {
        options.signal = sig;
    }
    options.usb_sysfs = "/sys/bus/usb/devices";
    options.check_usb_switch = !USE_DESKTOP;
    if (const char* sysfs = std::getenv("LOTHESOME_USB_SYSFS")) {
        options.usb_sysfs = sysfs;
        options.check_usb_switch = true;
    }
    AnalyzerController analyzer(view_model, options);

    ScreenManager screen_manager(view_model, assets, analyzer);
    screen_manager.start();
    SettingsPage settings(view_model);
    ShortcutController shortcuts(view_model, assets, settings);

    Persistence persistence{user_config_path, &view_model, config};
    auto* dark_observer = lv_subject_add_observer(view_model.dark_mode_subject(), persist_observer, &persistence);
    auto* view_observer = lv_subject_add_observer(view_model.view_subject(), persist_observer, &persistence);
    auto* slow_observer = lv_subject_add_observer(view_model.slow_subject(), persist_observer, &persistence);
    auto* language_observer = lv_subject_add_observer(view_model.language_subject(), persist_observer, &persistence);

#if USE_DESKTOP
    /* LOTHESOME_KEYS (simulator only): keys typed one every 400 ms from
     * the start. Plain characters as themselves; \n Enter, \N Enter held,
     * \e ESC, \h HELP, \d down, \u up, \w a pause. */
    std::string keys = std::getenv("LOTHESOME_KEYS") ? std::getenv("LOTHESOME_KEYS") : "";
    size_t key_at = 0;
    uint32_t next_key = lv_tick_get() + 1000;
#endif

    /* LOTHESOME_SCREENSHOT_AFTER_MS: a screenshot that long after start,
     * then quit -- for the store's 320 x 170 screenshots. */
    const char* shot_after = std::getenv("LOTHESOME_SCREENSHOT_AFTER_MS");
    const uint32_t shot_at = shot_after ? static_cast<uint32_t>(std::strtoul(shot_after, nullptr, 10)) : 0;
    const uint32_t started = lv_tick_get();

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(), quit_requested_observer,
                                                  &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    while (running
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        lv_timer_handler();
        lv_delay_ms(5);
#if USE_DESKTOP
        if (key_at < keys.size() && static_cast<int32_t>(lv_tick_get() - next_key) >= 0) {
            uint32_t k = static_cast<unsigned char>(keys[key_at++]);
            bool held = false;
            if (k == '\\' && key_at < keys.size()) {
                switch (keys[key_at++]) {
                    case 'n': k = LV_KEY_ENTER; break;
                    case 'N': k = LV_KEY_ENTER; held = true; break;
                    case 'e': k = LV_KEY_ESC; break;
                    case 'h': k = platform::kKeyHelp; break;
                    case 'd': k = LV_KEY_DOWN; break;
                    case 'u': k = LV_KEY_UP; break;
                    default: k = 0; break;
                }
            }
            if (k) {
                shortcuts.inject(k, held);
            }
            next_key = lv_tick_get() + 400;
        }
#endif
        if (shot_after && lv_tick_elaps(started) >= shot_at) {
            const auto shot = platform::screenshot::capture_active_screen();
            LOG_INFO("screenshot: {}", shot.success ? shot.path : shot.error);
            running = false;
        }
    }

    for (auto* o : {quit_observer, dark_observer, view_observer, slow_observer, language_observer}) {
        if (o) {
            lv_observer_remove(o);
        }
    }
    return 0;
}

} // namespace app
