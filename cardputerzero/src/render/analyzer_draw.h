/*
 * analyzer_draw.h -- one view of the analyzer into an RGB565 canvas:
 * the graph, its dB scale down the left and its frequencies along the
 * bottom. Free of LVGL, so the check in tools/ draws exactly what the
 * screen shows. analyzer.c's draw_static(), paint_bar() and
 * waterfall_push(), redrawn whole each frame: at 320 x 82 that is less
 * than the Tab5's delta painting saves.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>

#include "analyzer_engine.h"
#include "draw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t bg, grid, text, peak, partial;
} ad_palette_t;

ad_palette_t ad_palette(bool dark);

/* The graph's width for a canvas `w` wide: the bar count (ae_set_bars). */
int  ad_graph_w(int w);

/* The waterfall's height in rows for a canvas `h` high, so that
 * ae_set_wf_rate(e, ad_fall_rows(h) / 10.0f) shows ten seconds. */
int  ad_fall_rows(int h);

void ad_draw(canvas_t *c, const ae_t *e, ae_view_t view, const ad_palette_t *p);

#ifdef __cplusplus
}
#endif
