/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "subjects.h"
#include "base_model.h"

#include "lvgl.h"

namespace viewmodel {

/* What the source line says, for its colour. */
enum class SourceState {
    Ok = 0,         /* a source, delivering */
    Warning = 1,    /* a source, but something to say: USB off, no sound */
    None = 2,       /* no source at all */
};

/* The settings page's keys, as intents for app/settings_page (Errant's). */
enum class SettingsKey {
    None = 0,
    Up = 1,
    Down = 2,
    Change = 3,
};

/* The language: LANG's, or one chosen on the settings page. */
constexpr int kLanguageAuto = -1;

class BaseViewModel {
public:
    BaseViewModel();
    ~BaseViewModel();

    BaseViewModel(const BaseViewModel&) = delete;
    BaseViewModel& operator=(const BaseViewModel&) = delete;

    lv_subject_t* title_subject();
    lv_subject_t* dark_mode_subject();
    lv_subject_t* current_page_subject();
    lv_subject_t* view_subject();           /* model::View */
    lv_subject_t* slow_subject();
    lv_subject_t* source_subject();         /* the source line */
    lv_subject_t* source_state_subject();   /* SourceState */
    lv_subject_t* clip_subject();
    /* The meter page: LAeq large, the other readings, and what the
     * analyzer is listening to, a line each. */
    lv_subject_t* big_subject();
    /* Key 6 (0060): the input in use -- uac, bt, mic, built-in -- how many
     * there are to choose between, and a bump per press. */
    lv_subject_t* input_subject();
    lv_subject_t* inputs_subject();
    lv_subject_t* next_input_subject();
    lv_subject_t* readings_subject();
    lv_subject_t* details_subject();
    lv_subject_t* scroll_subject();         /* +1 down, -1 up, set per key press */
    /* The settings page (app/settings_page.cpp fills them). */
    lv_subject_t* st_rows_subject();        /* every row, '\n' between */
    lv_subject_t* st_selected_subject();    /* the lit row */
    lv_subject_t* st_status_subject();      /* the line under them */
    lv_subject_t* st_key_subject();         /* SettingsKey, set per press, then None */
    /* kLanguageAuto or an i18n_lang_t; bumped also when only LANG's
     * language is applied, so the screen is drawn again in it. */
    lv_subject_t* language_subject();
    lv_subject_t* quit_requested_subject();

    bool is_dark_mode() const;
    void set_dark_mode(bool enabled);

    model::AppPage current_page() const;
    void show_page(model::AppPage page);
    /* 7 and 8: that page, or from it back to the analyzer. */
    void toggle_page(model::AppPage page);

    model::View view() const;
    void set_view(model::View view);
    void cycle_view();

    bool slow() const;
    void set_slow(bool slow);
    void toggle_slow();

    /* From the analyzer controller. */
    void set_source(const char* text, SourceState state);
    void set_clip(bool clip);
    void set_meter_page(const char* big, const char* readings, const char* details);
    void set_input(const char* word, int inputs);
    void request_next_input();
    void scroll(int direction);
    void settings_key(SettingsKey key);
    void set_settings(const char* rows, int selected, const char* status);

    int language() const;
    void set_language(int language);

    /* Enter held: the meter's readings from nothing. The controller
     * watches for it, as the Tab5's capture task does s_meter_reset_req. */
    lv_subject_t* reset_subject();          /* bumped on every request */
    void request_reset();

    void request_quit();

private:
    void publish_all();

    model::BaseModel model_;
    reactive::StringSubject<32> title_subject_;
    reactive::BoolSubject dark_mode_subject_;
    reactive::IntSubject current_page_subject_;
    reactive::IntSubject view_subject_;
    reactive::BoolSubject slow_subject_;
    reactive::StringSubject<192> source_subject_;
    reactive::IntSubject source_state_subject_;
    reactive::BoolSubject clip_subject_;
    reactive::StringSubject<32> big_subject_;
    reactive::StringSubject<24> input_subject_;
    reactive::IntSubject inputs_subject_;
    reactive::IntSubject next_input_subject_;
    reactive::StringSubject<96> readings_subject_;
    reactive::StringSubject<512> details_subject_;
    reactive::IntSubject scroll_subject_;
    reactive::StringSubject<512> st_rows_subject_;
    reactive::IntSubject st_selected_subject_;
    reactive::StringSubject<256> st_status_subject_;
    reactive::IntSubject st_key_subject_;
    reactive::IntSubject language_subject_;
    int language_ = kLanguageAuto;
    reactive::IntSubject reset_subject_;
    reactive::BoolSubject quit_requested_subject_;
};

} // namespace viewmodel
