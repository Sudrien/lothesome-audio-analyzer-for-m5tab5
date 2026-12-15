/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_viewmodel.h"

#include <string_view>

namespace viewmodel {

BaseViewModel::BaseViewModel()
    : title_subject_(model_.app_title()),
      dark_mode_subject_(model_.dark_mode()),
      current_page_subject_(static_cast<int>(model_.current_page())),
      view_subject_(static_cast<int>(model_.view())),
      slow_subject_(model_.slow()),
      source_subject_(""),
      source_state_subject_(static_cast<int>(SourceState::None)),
      clip_subject_(false),
      big_subject_(""),
      input_subject_("--"),
      inputs_subject_(0),
      next_input_subject_(0),
      readings_subject_(""),
      details_subject_(""),
      scroll_subject_(0),
      st_rows_subject_(""),
      st_selected_subject_(0),
      st_status_subject_(""),
      st_key_subject_(0),
      language_subject_(kLanguageAuto),
      reset_subject_(0),
      quit_requested_subject_(false) {}

BaseViewModel::~BaseViewModel() = default;

lv_subject_t* BaseViewModel::title_subject() { return title_subject_.native(); }
lv_subject_t* BaseViewModel::dark_mode_subject() { return dark_mode_subject_.native(); }
lv_subject_t* BaseViewModel::current_page_subject() { return current_page_subject_.native(); }
lv_subject_t* BaseViewModel::view_subject() { return view_subject_.native(); }
lv_subject_t* BaseViewModel::slow_subject() { return slow_subject_.native(); }
lv_subject_t* BaseViewModel::source_subject() { return source_subject_.native(); }
lv_subject_t* BaseViewModel::source_state_subject() { return source_state_subject_.native(); }
lv_subject_t* BaseViewModel::clip_subject() { return clip_subject_.native(); }
lv_subject_t* BaseViewModel::big_subject() { return big_subject_.native(); }
lv_subject_t* BaseViewModel::input_subject() { return input_subject_.native(); }
lv_subject_t* BaseViewModel::inputs_subject() { return inputs_subject_.native(); }
lv_subject_t* BaseViewModel::next_input_subject() { return next_input_subject_.native(); }
lv_subject_t* BaseViewModel::readings_subject() { return readings_subject_.native(); }
lv_subject_t* BaseViewModel::details_subject() { return details_subject_.native(); }
lv_subject_t* BaseViewModel::scroll_subject() { return scroll_subject_.native(); }
lv_subject_t* BaseViewModel::st_rows_subject() { return st_rows_subject_.native(); }
lv_subject_t* BaseViewModel::st_selected_subject() { return st_selected_subject_.native(); }
lv_subject_t* BaseViewModel::st_status_subject() { return st_status_subject_.native(); }
lv_subject_t* BaseViewModel::st_key_subject() { return st_key_subject_.native(); }
lv_subject_t* BaseViewModel::language_subject() { return language_subject_.native(); }
lv_subject_t* BaseViewModel::reset_subject() { return reset_subject_.native(); }
lv_subject_t* BaseViewModel::quit_requested_subject() { return quit_requested_subject_.native(); }

bool BaseViewModel::is_dark_mode() const { return model_.dark_mode(); }

void BaseViewModel::set_dark_mode(bool enabled) {
    model_.set_dark_mode(enabled);
    publish_all();
}

model::AppPage BaseViewModel::current_page() const { return model_.current_page(); }

void BaseViewModel::show_page(model::AppPage page) {
    model_.set_current_page(page);
    publish_all();
}

void BaseViewModel::toggle_page(model::AppPage page) {
    show_page(model_.current_page() == page ? model::AppPage::Analyzer : page);
}

model::View BaseViewModel::view() const { return model_.view(); }

void BaseViewModel::set_view(model::View view) {
    model_.set_view(view);
    publish_all();
}

void BaseViewModel::cycle_view() {
    model_.cycle_view();
    publish_all();
}

bool BaseViewModel::slow() const { return model_.slow(); }

void BaseViewModel::set_slow(bool slow) {
    model_.set_slow(slow);
    publish_all();
}

void BaseViewModel::toggle_slow() {
    model_.toggle_slow();
    publish_all();
}

void BaseViewModel::set_source(const char* text, SourceState state) {
    if (std::string_view(source_subject_.value()) != text) {
        source_subject_.set(text);
    }
    if (lv_subject_get_int(source_state_subject_.native()) != static_cast<int>(state)) {
        source_state_subject_.set(static_cast<int>(state));
    }
}

void BaseViewModel::set_clip(bool clip) {
    if (lv_subject_get_int(clip_subject_.native()) != (clip ? 1 : 0)) {
        clip_subject_.set(clip);
    }
}

void BaseViewModel::set_meter_page(const char* big, const char* readings, const char* details) {
    if (std::string_view(big_subject_.value()) != big) {
        big_subject_.set(big);
    }
    if (std::string_view(readings_subject_.value()) != readings) {
        readings_subject_.set(readings);
    }
    if (std::string_view(details_subject_.value()) != details) {
        details_subject_.set(details);
    }
}

void BaseViewModel::set_input(const char* word, int inputs) {
    if (std::string_view(input_subject_.value()) != word) {
        input_subject_.set(word);
    }
    if (lv_subject_get_int(inputs_subject_.native()) != inputs) {
        inputs_subject_.set(inputs);
    }
}

void BaseViewModel::request_next_input() {
    next_input_subject_.set(lv_subject_get_int(next_input_subject_.native()) + 1);
}

void BaseViewModel::scroll(int direction) {
    scroll_subject_.set(direction);
    scroll_subject_.set(0);
}

void BaseViewModel::settings_key(SettingsKey key) {
    st_key_subject_.set(static_cast<int>(key));
    st_key_subject_.set(static_cast<int>(SettingsKey::None));
}

void BaseViewModel::set_settings(const char* rows, int selected, const char* status) {
    st_rows_subject_.set(rows);
    st_selected_subject_.set(selected);
    st_status_subject_.set(status);
}

int BaseViewModel::language() const { return language_; }

void BaseViewModel::set_language(int language) {
    const bool same = language_ == language;
    language_ = language;
    language_subject_.set(language);
    if (same) {
        lv_subject_notify(language_subject_.native());  /* LANG's applied: drawn again all the same */
    }
}

void BaseViewModel::request_reset() {
    reset_subject_.set(lv_subject_get_int(reset_subject_.native()) + 1);
}

void BaseViewModel::request_quit() { quit_requested_subject_.set(true); }

void BaseViewModel::publish_all() {
    dark_mode_subject_.set(model_.dark_mode());
    current_page_subject_.set(static_cast<int>(model_.current_page()));
    view_subject_.set(static_cast<int>(model_.view()));
    slow_subject_.set(model_.slow());
}

} // namespace viewmodel
