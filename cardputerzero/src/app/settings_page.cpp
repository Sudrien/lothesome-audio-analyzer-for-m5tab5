/*
 * settings_page.cpp -- see settings_page.h.
 *
 * SPDX-License-Identifier: MIT
 */

#include "settings_page.h"

#include "logger.h"
#include "tr.h"

#include <array>
#include <cstdlib>
#include <string>

namespace app {

SettingsPage::SettingsPage(viewmodel::BaseViewModel& view_model) : view_model_(view_model) {
    /* The keys and the page change rows from outside. */
    lv_subject_t* const watched[] = {view_model_.current_page_subject(), view_model_.view_subject(),
                                     view_model_.slow_subject(), view_model_.dark_mode_subject(),
                                     view_model_.language_subject()};
    for (size_t i = 0; i < 5; ++i) {
        observers_[i] = lv_subject_add_observer(watched[i], changed_cb, this);
    }
    publish();
}

SettingsPage::~SettingsPage() {
    for (auto* o : observers_) {
        if (o) {
            lv_observer_remove(o);
        }
    }
}

void SettingsPage::apply_language(int choice) {
    i18n_set_lang(choice == viewmodel::kLanguageAuto ? tr::from_lang_env(std::getenv("LANG"))
                                                     : static_cast<i18n_lang_t>(choice));
}

bool SettingsPage::handle_key(uint32_t key) {
    switch (key) {
        case LV_KEY_UP:
        case 'f':
        case 'F':
            selected_ = (selected_ + kRowCount - 1) % kRowCount;
            break;
        case LV_KEY_DOWN:
        case 'x':
        case 'X':
            selected_ = (selected_ + 1) % kRowCount;
            break;
        case LV_KEY_ENTER:
            change();
            return true;    /* change() publishes, through the subjects */
        default:
            return false;
    }
    reset_done_ = false;
    publish();
    return true;
}

void SettingsPage::change() {
    switch (selected_) {
        case kView:
            view_model_.cycle_view();
            break;
        case kWeighting:
            view_model_.toggle_slow();
            break;
        case kTheme:
            view_model_.toggle_dark_mode();
            break;
        case kLanguage: {
            /* LANG's, then each of the seven in the Tab5's order. */
            const int next = view_model_.language() + 1;
            const int choice = next >= I18N_LANG_COUNT ? viewmodel::kLanguageAuto : next;
            apply_language(choice);
            LOG_INFO("language: {}", choice == viewmodel::kLanguageAuto ? "LANG's" : i18n_lang_code(i18n_lang()));
            view_model_.set_language(choice);
            break;
        }
        case kMeter:
            view_model_.request_reset();
            reset_done_ = true;
            publish();
            break;
        default:
            break;
    }
}

void SettingsPage::publish() {
    const auto view = view_model_.view();
    const char* view_word = view == model::View::Oct ? _("1/3 oct") : view == model::View::Fall ? _("fall") : _("bars");
    const int lang = view_model_.language();
    const std::string language = lang == viewmodel::kLanguageAuto
                                     ? tr::format(_("system (%s)"), i18n_lang_name(i18n_lang()))
                                     : std::string(i18n_lang_name(static_cast<i18n_lang_t>(lang)));
    const std::array<std::string, kRowCount> rows = {
        tr::format("%s: %s", _("View"), view_word),
        tr::format("%s: %s", _("1/3 oct"), view_model_.slow() ? _("slow") : _("fast")),
        tr::format("%s: %s", _("Theme"), view_model_.is_dark_mode() ? _("night") : _("day")),
        tr::format("%s: %s", _("Language"), language.c_str()),
        _("Reset the meter"),
    };
    std::string text;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (i) {
            text += '\n';
        }
        text += rows[i];
    }
    const char* status = "";
    switch (selected_) {
        case kView: status = _("4 on the analyzer as well."); break;
        case kWeighting: status = _("Fast 125 ms, slow 1 s. 5 as well."); break;
        case kTheme: status = _("6 as well."); break;
        case kLanguage: status = _("System: the language LANG names."); break;
        case kMeter: status = reset_done_ ? _("Meter reset") : _("Enter held 3 s on the analyzer as well."); break;
        default: break;
    }
    view_model_.set_settings(text.c_str(), selected_, status);
}

void SettingsPage::changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    if (auto* self = static_cast<SettingsPage*>(lv_observer_get_user_data(observer))) {
        self->publish();
    }
}

} // namespace app
