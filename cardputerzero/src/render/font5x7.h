/*
 * font5x7.h -- printable ASCII as 5 x 7 cells, one byte per column, bit 0
 * the top row. The classic HD44780-style shapes, typed in here; a 6 x 8
 * advance with the gap. Anything outside 0x20-0x7e draws as '?'.
 *
 * Errant Moving Map's. The Tab5 draws with feckless_graphics_handler's
 * Ark12; here the template's FreeType fonts draw the UI, and this the
 * graph's dB and frequency labels, numbers only, into its buffer.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FONT_W      (5)
#define FONT_H      (7)
#define FONT_ADV    (6)     /* src: FONT_W + one column of gap */
#define FONT_LINE   (8)     /* src: FONT_H + one row of gap */

extern const uint8_t FONT5X7[95][5];

#ifdef __cplusplus
}
#endif
