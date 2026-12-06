/*
 * glyphs.h -- every glyph the analyzer draws, in its ELF
 * (u-lothesome-0013): printable ASCII and the characters of its words in
 * every language, cut from feckless-libs' Fusion Pixel files by
 * tools/gen_glyphs.py into glyphs_tab.c. analyzer.c's land_text() draws
 * from this and nothing else, so what it draws does not depend on how
 * the launcher it runs under was built (its fonts, or ark12's sizes).
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t cp;
    uint8_t w;          /* pixels drawn */
    uint8_t adv;        /* pixels advanced */
    uint16_t rows[12];  /* bit 0 leftmost, as ark12_glyph()'s */
} glyph_t;

#define GLYPH_H (12)

extern const glyph_t glyphs[];        /* by cp, ascending */
extern const unsigned glyphs_count;

static inline const glyph_t *glyph_find(uint32_t cp)
{
    unsigned lo = 0, hi = glyphs_count;
    while (lo < hi) {
        const unsigned mid = (lo + hi) / 2;
        if (glyphs[mid].cp < cp) lo = mid + 1;
        else hi = mid;
    }
    return lo < glyphs_count && glyphs[lo].cp == cp ? &glyphs[lo] : NULL;
}

/* One UTF-8 character from *s, which moves past it; a malformed byte is
 * itself, as Latin-1, so a stray byte costs a cell and nothing else. */
static inline uint32_t glyph_utf8(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t cp = p[0];
    int n = 0;
    if (cp >= 0xF0 && cp < 0xF8) { cp &= 0x07; n = 3; }
    else if (cp >= 0xE0)         { cp &= 0x0F; n = 2; }
    else if (cp >= 0xC0)         { cp &= 0x1F; n = 1; }
    int i = 1;
    for (; i <= n; i++) {
        if ((p[i] & 0xC0) != 0x80) { cp = p[0]; n = 0; i = 1; break; }
        cp = (cp << 6) | (p[i] & 0x3F);
    }
    *s += n ? n + 1 : 1;
    return cp;
}
