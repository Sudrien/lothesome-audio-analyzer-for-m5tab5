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
    lv_subject_t* meter_subject();          /* LAeq, LAFmax, LCpeak */
    lv_subject_t* clip_subject();
    lv_subject_t* quit_requested_subject();

    bool is_dark_mode() const;
    void set_dark_mode(bool enabled);
    void toggle_dark_mode();

    model::AppPage current_page() const;

    model::View view() const;
    void set_view(model::View view);

    bool slow() const;
    void set_slow(bool slow);
    void toggle_slow();

    /* From the analyzer controller. */
    void set_source(const char* text, SourceState state);
    void set_meter(const char* text, bool clip);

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
    reactive::StringSubject<128> meter_subject_;
    reactive::BoolSubject clip_subject_;
    reactive::IntSubject reset_subject_;
    reactive::BoolSubject quit_requested_subject_;
};

} // namespace viewmodel
