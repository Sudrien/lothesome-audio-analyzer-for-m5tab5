/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

namespace model {

/* One page: the analyzer. The help popup is over it, not a page. */
enum class AppPage {
    Analyzer = 0,
};

/* The three views, in the Tab5's order (analyzer_engine.h ae_view_t). */
enum class View {
    Bars = 0,
    Oct = 1,
    Fall = 2,
};

class BaseModel {
public:
    const char* app_title() const;

    bool dark_mode() const;
    void set_dark_mode(bool enabled);
    void toggle_dark_mode();

    AppPage current_page() const;
    void set_current_page(AppPage page);

    View view() const;
    void set_view(View view);

    /* 1/3 octave time weighting: Slow (1 s) rather than Fast (125 ms). */
    bool slow() const;
    void set_slow(bool slow);
    void toggle_slow();

private:
    bool dark_mode_ = true;
    AppPage current_page_ = AppPage::Analyzer;
    View view_ = View::Bars;
    bool slow_ = false;
};

} // namespace model
