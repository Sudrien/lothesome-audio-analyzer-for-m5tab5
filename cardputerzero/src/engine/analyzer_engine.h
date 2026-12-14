/*
 * analyzer_engine.h -- the analyzer's arithmetic on the CardputerZero:
 * the Tab5's main/spectrum.h and main/monoring.h, unchanged, driven the
 * way main/analyzer.c drives them, with none of its hardware.
 *
 * Two threads, as on the Tab5. The capture side -- miniaudio's callback
 * on the device, a generated signal in the simulator -- calls ae_feed()
 * with mono samples at 24-bit scale (SPECTRUM_SAMPLE_FULL_SCALE), and
 * nothing else while it runs. The drawing side calls ae_frame() and reads
 * the levels. ae_begin() is called with the capture stopped, so there is
 * one writer at a time and, as monoring.h asks, no lock.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The three views, in the Tab5's order (analyzer.c view_mode_t). */
typedef enum { AE_VIEW_BARS = 0, AE_VIEW_OCT = 1, AE_VIEW_FALL = 2 } ae_view_t;

/* src: analyzer.c FRAME_HOP. Fresh samples a frame waits for, so a fast
 * draw does not repaint the same audio: 5.3 ms at 48 kHz. */
#define AE_FRAME_HOP     (256)

/* Bars: one per pixel column of the graph, as the Tab5's (0012). */
#define AE_MAX_BARS      (512)

/* The waterfall's history: rows of AE_MAX_BARS levels, newest last. */
#define AE_WF_ROWS       (256)

typedef struct {
    float laeq, lafmax, lcpeak;     /* dB re a full-scale sine */
    float secs;                     /* since the last reset */
    bool  clip;
} ae_meter_t;

typedef struct ae ae_t;

ae_t *ae_create(void);
void  ae_destroy(ae_t *e);

/* A new source at `rate` Hz: the rings, the stages and the meter from
 * nothing (analyzer.c: switch_source() and spectrum_meter_init()). Only
 * with no ae_feed() running. */
void  ae_begin(ae_t *e, uint32_t rate);
uint32_t ae_rate(const ae_t *e);

/* Capture side: n mono samples at 24-bit scale. */
void  ae_feed(ae_t *e, const float *mono, size_t n);

/* Drawing side. */
void  ae_request_reset(ae_t *e);        /* the meter, at the next ae_feed() */
ae_meter_t ae_meter(const ae_t *e);

/* How many bars, the graph's width in pixels (<= AE_MAX_BARS). */
void  ae_set_bars(ae_t *e, int bars);
int   ae_bars(const ae_t *e);

/* 1/3 octave time weighting: Slow (1 s) or Fast (125 ms). */
void  ae_set_slow(ae_t *e, bool slow);
bool  ae_slow(const ae_t *e);

/* Waterfall rows a second (the Tab5 has 40; a short graph wants fewer
 * to show the same ten seconds). */
void  ae_set_wf_rate(ae_t *e, float rows_per_sec);

/* One frame of `dt` seconds: if AE_FRAME_HOP new samples have come, the
 * FFTs, then every view's levels -- the bars' ballistics, the bands'
 * time weighting, the waterfall's rows by the clock. Returns false when
 * nothing new had arrived, and changes nothing. */
bool  ae_frame(ae_t *e, float dt);

/* The levels, 0..1 of the graph's dB range (spectrum_frac()). */
float ae_bar_level(const ae_t *e, int bar);
float ae_bar_peak(const ae_t *e, int bar);
float ae_oct_level(const ae_t *e, int band);
float ae_oct_peak(const ae_t *e, int band);
bool  ae_oct_partial(const ae_t *e, int band);   /* past the source's Nyquist */

/* The waterfall: row `age` rows ago (0 the newest), column `bar`, as
 * 0..255; rows not yet written are 0. */
uint8_t ae_wf(const ae_t *e, int age, int bar);

/* The top of the axis: the source's Nyquist. */
float ae_max_hz(const ae_t *e);

/* Frames that had new audio, since ae_create() -- for the fps line. */
uint32_t ae_frames(const ae_t *e);

#ifdef __cplusplus
}
#endif
