/*
 * settings_page.h -- key 8: the settings page's running part, Errant
 * Moving Map's settings page with the analyzer's rows -- the Tab5's
 * settings, less MON and the libraries:
 *
 *   view            bars / 1/3 oct / fall        (4 as well)
 *   1/3 oct         fast / slow                  (5 as well)
 *   theme           day / night                  (6 as well)
 *   language        LANG's / each of the seven   (the Tab5's row)
 *   meter           Enter resets it              (Enter held elsewhere)
 *
 *   ESC, 8                     back to the analyzer
 *   up / down, F / X           choose a row
 *   Enter                      the row's next value
 *
 * What changes is written to the user's config as it changes (app.cpp's
 * persistence), so it holds across restarts, as the Tab5 keeps its
 * language.
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_viewmodel.h"

#include <cstdint>
#include <string>

namespace app {

class SettingsPage {
public:
    explicit SettingsPage(viewmodel::BaseViewModel& view_model);
    ~SettingsPage();

    SettingsPage(const SettingsPage&) = delete;
    SettingsPage& operator=(const SettingsPage&) = delete;

    /* A key while the page is up. True if it was used; false hands it
     * on (ESC leaves the page, 4 to 8 are the nav bar's). */
    bool handle_key(uint32_t key);

    /* The language a choice means: LANG's for kLanguageAuto. */
    static void apply_language(int choice);

private:
    enum Row { kView = 0, kWeighting, kTheme, kLanguage, kMeter, kRowCount };

    void change();
    void publish();

    static void changed_cb(lv_observer_t* observer, lv_subject_t* subject);

    viewmodel::BaseViewModel& view_model_;
    int selected_{0};
    bool reset_done_{false};
    lv_observer_t* observers_[5]{};
};

} // namespace app
