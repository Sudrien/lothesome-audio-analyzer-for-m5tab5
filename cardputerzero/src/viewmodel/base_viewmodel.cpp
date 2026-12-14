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
      meter_subject_(""),
      clip_subject_(false),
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
lv_subject_t* BaseViewModel::meter_subject() { return meter_subject_.native(); }
lv_subject_t* BaseViewModel::clip_subject() { return clip_subject_.native(); }
lv_subject_t* BaseViewModel::reset_subject() { return reset_subject_.native(); }
lv_subject_t* BaseViewModel::quit_requested_subject() { return quit_requested_subject_.native(); }

bool BaseViewModel::is_dark_mode() const { return model_.dark_mode(); }

void BaseViewModel::set_dark_mode(bool enabled) {
    model_.set_dark_mode(enabled);
    publish_all();
}

void BaseViewModel::toggle_dark_mode() {
    model_.toggle_dark_mode();
    publish_all();
}

model::AppPage BaseViewModel::current_page() const { return model_.current_page(); }

model::View BaseViewModel::view() const { return model_.view(); }

void BaseViewModel::set_view(model::View view) {
    model_.set_view(view);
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

void BaseViewModel::set_meter(const char* text, bool clip) {
    if (std::string_view(meter_subject_.value()) != text) {
        meter_subject_.set(text);
    }
    if (lv_subject_get_int(clip_subject_.native()) != (clip ? 1 : 0)) {
        clip_subject_.set(clip);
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
