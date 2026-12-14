/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_model.h"

namespace model {

const char* BaseModel::app_title() const {
    return "Lothesome";
}

bool BaseModel::dark_mode() const { return dark_mode_; }
void BaseModel::set_dark_mode(bool enabled) { dark_mode_ = enabled; }
void BaseModel::toggle_dark_mode() { dark_mode_ = !dark_mode_; }

AppPage BaseModel::current_page() const { return current_page_; }
void BaseModel::set_current_page(AppPage page) { current_page_ = page; }

View BaseModel::view() const { return view_; }
void BaseModel::set_view(View view) { view_ = view; }
void BaseModel::cycle_view() { view_ = static_cast<View>((static_cast<int>(view_) + 1) % 3); }

bool BaseModel::slow() const { return slow_; }
void BaseModel::set_slow(bool slow) { slow_ = slow; }
void BaseModel::toggle_slow() { slow_ = !slow_; }

} // namespace model
