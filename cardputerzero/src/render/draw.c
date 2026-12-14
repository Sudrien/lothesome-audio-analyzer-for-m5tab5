/*
 * draw.c -- see draw.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "draw.h"

#include <math.h>
#include <stdbool.h>

#include "font5x7.h"

static inline void put(canvas_t *c, int x, int y, uint16_t col)
{
    if ((unsigned)x < (unsigned)c->w && (unsigned)y < (unsigned)c->h)
        c->px[y * c->w + x] = col;
}

void draw_rect(canvas_t *c, int x, int y, int w, int h, uint16_t col)
{
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > c->w ? c->w : x + w, y1 = y + h > c->h ? c->h : y + h;
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) c->px[j * c->w + i] = col;
}

void draw_disc(canvas_t *c, int cx, int cy, int r, uint16_t col)
{
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r) put(c, cx + dx, cy + dy, col);
}

/* Every pixel within `half` of the segment: slow, and the needle and
 * the guide are a few hundred pixels. */
void draw_line(canvas_t *c, double x0, double y0, double x1, double y1, double half, uint16_t col)
{
    const double dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
    const int bx0 = (int)floor(fmin(x0, x1) - half), bx1 = (int)ceil(fmax(x0, x1) + half);
    const int by0 = (int)floor(fmin(y0, y1) - half), by1 = (int)ceil(fmax(y0, y1) + half);
    for (int y = by0; y <= by1; y++)
        for (int x = bx0; x <= bx1; x++) {
            double t = l2 > 0 ? ((x - x0) * dx + (y - y0) * dy) / l2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const double ex = x0 + t * dx - x, ey = y0 + t * dy - y;
            if (ex * ex + ey * ey <= half * half) put(c, x, y, col);
        }
}

/* The next character: ASCII as itself, anything else '?', and the
 * pointer past it. */
static int next_char(const char **s)
{
    const unsigned char b = (unsigned char)**s;
    (*s)++;
    if (b < 0x80) return b >= 0x20 && b <= 0x7e ? b : '?';
    while ((**s & 0xc0) == 0x80) (*s)++;
    return '?';
}

int text_w(const char *s, int scale)
{
    int n = 0;
    while (*s) { next_char(&s); n++; }
    return n ? (n * FONT_ADV - 1) * scale : 0;
}

void draw_text(canvas_t *c, int x, int y, const char *s, int scale, uint16_t col)
{
    while (*s) {
        const uint8_t *g = FONT5X7[next_char(&s) - 0x20];
        for (int cx = 0; cx < FONT_W; cx++)
            for (int cy = 0; cy < FONT_H; cy++)
                if (g[cx] >> cy & 1)
                    draw_rect(c, x + cx * scale, y + cy * scale, scale, scale, col);
        x += FONT_ADV * scale;
    }
}

void draw_text_halo(canvas_t *c, int x, int y, const char *s, int scale,
                    uint16_t ink, uint16_t halo)
{
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy) draw_text(c, x + dx, y + dy, s, scale, halo);
    draw_text(c, x, y, s, scale, ink);
}
