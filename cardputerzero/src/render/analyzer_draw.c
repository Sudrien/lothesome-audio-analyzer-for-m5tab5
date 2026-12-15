/*
 * analyzer_draw.c -- see analyzer_draw.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "analyzer_draw.h"

#include <stdio.h>

#include "font5x7.h"
#include "spectrum.h"

/* src: chosen for 320 px. The dB labels are three 5 x 7 characters
 * ("-90") and a gap; the frequency labels one line under the graph; the
 * FALL view's bar strip a quarter of the height, as the Tab5's 140 px is
 * of its 600. */
#define LEFT        (20)
#define RIGHT       (2)
#define TOP         (3)
#define BOTTOM      (FONT_LINE + 1)
#define OCT_GAP     (2)                 /* src: analyzer.c OCT_GAP's share of a 9 px slot */
#define STRIP_DIV   (4)

ad_palette_t ad_palette(bool dark)
{
    ad_palette_t p;
    if (dark) {
        p.bg = RGB(0, 0, 0);
        p.grid = RGB(48, 48, 48);
        p.text = RGB(170, 170, 170);
        p.peak = RGB(230, 230, 230);
        p.partial = RGB(80, 80, 80);
    } else {
        /* ui_const.h's light kBody, the paper the rest of day is on. */
        p.bg = RGB(0xe6, 0xe2, 0xd8);
        p.grid = RGB(0xc8, 0xc2, 0xb5);
        p.text = RGB(70, 70, 66);
        p.peak = RGB(30, 30, 30);
        p.partial = RGB(0xb0, 0xaa, 0x9e);
    }
    return p;
}

int ad_graph_w(int w) { return w - LEFT - RIGHT; }

static int graph_h(int h) { return h - TOP - BOTTOM; }

int ad_fall_rows(int h)
{
    const int gh = graph_h(h);
    return gh - gh / STRIP_DIV - 1;
}

/* The colour of a row `frac` up the graph: spectrum_row_rg(), by row and
 * never by level, as the Tab5's bars. */
static uint16_t row_colour(float frac)
{
    int r, g;
    spectrum_row_rg(frac, &r, &g);
    return RGB(r, g, 0);
}

/* dB gridlines every 30 dB, the Tab5's step since 0016, and their labels. */
static void db_scale(canvas_t *c, int top, int h, const ad_palette_t *p)
{
    for (int db = (int)SPECTRUM_MAX_DBFS; db >= (int)SPECTRUM_MIN_DBFS; db -= 30) {
        const float f = spectrum_frac((float)db);
        int y = top + h - 1 - (int)(f * (float)(h - 1) + 0.5f);
        draw_rect(c, LEFT, y, c->w - LEFT - RIGHT, 1, p->grid);
        char s[16];             /* room for any int, as 0017 */
        snprintf(s, sizeof(s), "%d", db);
        int ty = y - FONT_H / 2;
        if (ty < 0) ty = 0;
        if (ty > top + h - FONT_H) ty = top + h - FONT_H;
        draw_text(c, LEFT - 2 - text_w(s, 1), ty, s, 1, p->text);
    }
}

/* One bar at level and peak, w px wide from x, over a graph h high. */
static void bar(canvas_t *c, int x, int w, int top, int h, float level, float peak,
                bool partial, const ad_palette_t *p)
{
    const int bh = (int)(level * (float)h);
    for (int i = 0; i < bh; i++) {
        const int y = top + h - 1 - i;
        draw_rect(c, x, y, w, 1, partial ? p->partial : row_colour((float)i / (float)h));
    }
    int py = top + h - 1 - (int)(peak * (float)(h - 1));
    if (peak > 0.02f) draw_rect(c, x, py, w, 1, p->peak);   /* not on the floor */
}

static void freq_labels(canvas_t *c, int gw, float max_hz, const ad_palette_t *p)
{
    static const float hz[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    const int y = c->h - FONT_LINE;
    int last_right = -100;
    for (unsigned i = 0; i < sizeof(hz) / sizeof(hz[0]); i++) {
        if (hz[i] > max_hz) break;
        char s[16];             /* room for any int, as 0017 */
        if (hz[i] >= 1000.0f) snprintf(s, sizeof(s), "%dk", (int)(hz[i] / 1000.0f));
        else                  snprintf(s, sizeof(s), "%d", (int)hz[i]);
        const int x = LEFT + spectrum_freq_x_at(hz[i], gw, max_hz);
        int tx = x - text_w(s, 1) / 2;
        if (tx + text_w(s, 1) > c->w) tx = c->w - text_w(s, 1);
        if (tx < last_right + 3) continue;
        draw_rect(c, x, y - 2, 1, 2, p->text);
        draw_text(c, tx, y, s, 1, p->text);
        last_right = tx + text_w(s, 1);
    }
}

static void draw_bars(canvas_t *c, const ae_t *e, int top, int h, const ad_palette_t *p)
{
    const int n = ae_bars(e);
    for (int b = 0; b < n; b++)
        bar(c, LEFT + b, 1, top, h, ae_bar_level(e, b), ae_bar_peak(e, b), false, p);
}

/* 0016: 31 bands, evenly spaced; the octave centres labelled, every third
 * band from 31.5 Hz -- 10 labels, which fit 9 px slots three apart. */
static void draw_oct(canvas_t *c, const ae_t *e, int gw, int top, int h, const ad_palette_t *p)
{
    const int slot = gw / SPECTRUM_OCT_BANDS;
    const int x0 = LEFT + (gw - slot * SPECTRUM_OCT_BANDS) / 2;
    for (int b = 0; b < SPECTRUM_OCT_BANDS; b++)
        bar(c, x0 + b * slot + OCT_GAP / 2, slot - OCT_GAP, top, h,
            ae_oct_level(e, b), ae_oct_peak(e, b), ae_oct_partial(e, b), p);
    static const char *const k[] = { "31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
    const int y = c->h - FONT_LINE;
    for (int i = 0; i < 10; i++) {
        const int b = 2 + 3 * i;                /* 31.5 Hz is band 2 */
        const int cx = x0 + b * slot + slot / 2;
        draw_text(c, cx - text_w(k[i], 1) / 2, y, k[i], 1, p->text);
    }
}

/* 0015: the bars as a strip, and under it the waterfall, newest at the
 * top, one column per bar column. */
/* By night the Tab5's inferno, black for quiet. By day (0058) the same
 * colours the other way up, as ink on the paper: quiet is the
 * background, louder is yellow, then orange and red to the deep purple of
 * the loudest; the quietest twentieth fades in from the paper, so there
 * is no edge. */
static void heat_map(uint16_t heat[256], const ad_palette_t *p, bool day)
{
    const int pr = (p->bg >> 8) & 0xf8, pg = (p->bg >> 3) & 0xfc, pb = (p->bg << 3) & 0xf8;
    for (int i = 0; i < 256; i++) {
        const float v = (float)i / 255.0f;
        int r, g, b;
        if (!day) {
            spectrum_heat_rgb(v, &r, &g, &b);
        } else {
            spectrum_heat_rgb(1.0f - 0.92f * v, &r, &g, &b);
            const float t = v < 0.05f ? v / 0.05f : 1.0f;
            r = (int)((float)pr + (float)(r - pr) * t);
            g = (int)((float)pg + (float)(g - pg) * t);
            b = (int)((float)pb + (float)(b - pb) * t);
        }
        heat[i] = RGB(r, g, b);
    }
}

static void draw_fall(canvas_t *c, const ae_t *e, int top, int h, const ad_palette_t *p)
{
    static uint16_t heat[256];
    static int heat_bg = -1;                /* the background it was made for */
    if (heat_bg != p->bg) {
        heat_map(heat, p, p->bg != RGB(0, 0, 0));
        heat_bg = p->bg;
    }
    const int sh = h / STRIP_DIV;
    draw_bars(c, e, top, sh, p);
    const int wt = top + sh + 1, rows = h - sh - 1, n = ae_bars(e);
    for (int r = 0; r < rows; r++) {
        uint16_t *row = c->px + (size_t)(wt + r) * (size_t)c->w + LEFT;
        for (int b = 0; b < n; b++) row[b] = heat[ae_wf(e, r, b)];
    }
}

void ad_draw(canvas_t *c, const ae_t *e, ae_view_t view, const ad_palette_t *p)
{
    draw_rect(c, 0, 0, c->w, c->h, p->bg);
    const int gw = ad_graph_w(c->w), gh = graph_h(c->h);
    switch (view) {
        case AE_VIEW_OCT:
            db_scale(c, TOP, gh, p);
            draw_oct(c, e, gw, TOP, gh, p);
            break;
        case AE_VIEW_FALL:
            draw_fall(c, e, TOP, gh, p);    /* the strip too short for gridlines */
            freq_labels(c, gw, ae_max_hz(e), p);
            break;
        default:
            db_scale(c, TOP, gh, p);
            draw_bars(c, e, TOP, gh, p);
            freq_labels(c, gw, ae_max_hz(e), p);
            break;
    }
}
