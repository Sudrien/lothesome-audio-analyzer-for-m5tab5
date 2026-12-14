/*
 * analyzer_source.h -- what the analyzer screen draws from: one frame of
 * the chosen view into its RGB565 pixels. app/analyzer_controller.cpp is
 * the one there is; the screen knows nothing of audio.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstdint>

namespace view {

class AnalyzerSource {
public:
    virtual ~AnalyzerSource() = default;

    /* The graph for view `view` (model::View), w x h, stride w. False:
     * nothing new since the last call and not `force`d, and px untouched. */
    virtual bool compose(uint16_t* px, int w, int h, int view, bool dark, bool force) = 0;
};

} // namespace view
