/*
 * draw.h -- rectangles, discs, thick lines and 5 x 7 text into an RGB565
 * canvas in memory: Errant Moving Map's, unchanged, for the analyzer's
 * graph and its labels. What feckless_graphics_handler's gfx_* calls do
 * on the Tab5; free of LVGL, so lothesome_check draws the same.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RGB(r, g, b) ((uint16_t)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3)))

typedef struct {
    uint16_t *px;
    int w, h;           /* stride is w */
} canvas_t;

void draw_rect(canvas_t *c, int x, int y, int w, int h, uint16_t col);
void draw_disc(canvas_t *c, int cx, int cy, int r, uint16_t col);
void draw_line(canvas_t *c, double x0, double y0, double x1, double y1, double half, uint16_t col);

/* Text at (x, y), top-left, `scale` times the 5 x 7 cell. UTF-8: each
 * character outside ASCII is one '?'. */
void draw_text(canvas_t *c, int x, int y, const char *s, int scale, uint16_t col);

/* Its width in pixels, as maplabel_width_fn wants. */
int  text_w(const char *s, int scale);

/* Text with a one-pixel halo all round. */
void draw_text_halo(canvas_t *c, int x, int y, const char *s, int scale,
                    uint16_t ink, uint16_t halo);

#ifdef __cplusplus
}
#endif
