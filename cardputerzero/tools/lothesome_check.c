/*
 * lothesome_check.c -- the engine and the drawing with no LVGL, audio
 * device or keyboard: made-up signals through ae_feed() and ae_frame() as
 * the app drives them, the levels held to what m5tab5/test/spectrumtest.c
 * holds the Tab5's to, and each view written as a PPM.
 *
 *   lothesome_check [out_dir]
 *
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "analyzer_draw.h"
#include "analyzer_engine.h"
#include "spectrum.h"
#include "test_signal.h"

static int failed, checks;

static void check(int ok, const char *what, double got, double want)
{
    checks++;
    if (!ok) failed++;
    printf("%s %-46s got %8.2f want %8.2f\n", ok ? "ok  " : "FAIL", what, got, want);
}

/* frac back to dBFS: spectrum_frac()'s inverse over the graph's range. */
static double frac_db(float f)
{
    return SPECTRUM_MIN_DBFS + (double)f * (SPECTRUM_MAX_DBFS - SPECTRUM_MIN_DBFS);
}

/* `secs` of `spec` at `rate`, in 120-sample chunks (analyzer.c's
 * CAPTURE_CHUNK) with a frame every hop, as the app's loop. */
static void run_from(ae_t *e, const char *spec, double rate, double secs, double reset_at)
{
    test_signal_t s;
    if (!test_signal_init(&s, spec, rate)) { fprintf(stderr, "bad signal %s\n", spec); exit(2); }
    ae_begin(e, (uint32_t)rate);
    const long reset = (long)(reset_at * rate);
    float buf[120];
    const long total = (long)(secs * rate);
    long since = 0;
    for (long done = 0; done < total; done += 120) {
        test_signal_fill(&s, buf, 120);
        if (reset && done >= reset && done < reset + 120) ae_request_reset(e);
        ae_feed(e, buf, 120);
        since += 120;
        if (since >= AE_FRAME_HOP) {
            ae_frame(e, (float)since / (float)rate);
            since = 0;
        }
    }
}

static void run(ae_t *e, const char *spec, double rate, double secs)
{
    run_from(e, spec, rate, secs, 0.0);
}

static void ppm(const char *dir, const char *name, const canvas_t *c)
{
    if (!dir) return;
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); failed++; return; }
    fprintf(f, "P6\n%d %d\n255\n", c->w, c->h);
    for (int i = 0; i < c->w * c->h; i++) {
        const uint16_t p = c->px[i];
        const unsigned char rgb[3] = { (unsigned char)((p >> 8) & 0xf8), (unsigned char)((p >> 3) & 0xfc),
                                       (unsigned char)((p << 3) & 0xf8) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : NULL;
    ae_t *e = ae_create();
    if (!e) return 1;

    /* The screen's graph: 320 wide, the content area less two text lines. */
    static uint16_t px[320 * 82];
    canvas_t c = { px, 320, 82 };
    ae_set_bars(e, ad_graph_w(c.w));
    ae_set_wf_rate(e, (float)ad_fall_rows(c.h) / 10.0f);
    const ad_palette_t dark = ad_palette(true);

    /* A 1 kHz sine at -20 dBFS: the meter as spectrumtest's, the bars and
     * the 1 kHz band at its level. */
    run_from(e, "sine:1000@-20", 48000.0, 3.0, 0.5);   /* past the filters' start, as spectrumtest */
    ae_meter_t m = ae_meter(e);
    check(fabs(m.laeq + 20.0) < 0.2, "1 kHz -20: LAeq", m.laeq, -20.0);
    check(fabs(m.lafmax + 20.0) < 0.2, "1 kHz -20: LAFmax", m.lafmax, -20.0);
    check(fabs(m.lcpeak + 20.0) < 0.2, "1 kHz -20: LCpeak", m.lcpeak, -20.0);
    check(!m.clip, "1 kHz -20: no CLIP", m.clip, 0);
    check(fabs(frac_db(ae_oct_level(e, 17)) + 20.0) < 0.5, "1 kHz -20: the 1 kHz band", frac_db(ae_oct_level(e, 17)), -20.0);
    int top = 0;
    for (int b = 1; b < ae_bars(e); b++) if (ae_bar_level(e, b) > ae_bar_level(e, top)) top = b;
    const double top_hz = 20.0 * pow(24000.0 / 20.0, (top + 0.5) / ae_bars(e));
    check(fabs(top_hz / 1000.0 - 1.0) < 0.03, "1 kHz -20: the tallest bar, Hz", top_hz, 1000.0);
    check(fabs(frac_db(ae_bar_level(e, top)) + 20.0) < 1.0, "1 kHz -20: its level", frac_db(ae_bar_level(e, top)), -20.0);
    ad_draw(&c, e, AE_VIEW_BARS, &dark);
    ppm(dir, "sine-bars", &c);

    /* A reset empties the readings: a second of silence after it reads as
     * silence, whatever came before. */
    run_from(e, "sine:1000@-20", 48000.0, 1.0, 0.0);
    ae_request_reset(e);
    static float quiet[48000];
    ae_feed(e, quiet, 48000);
    m = ae_meter(e);
    check(fabs(m.secs - 1.0) < 0.01, "reset: seconds since", m.secs, 1.0);
    check(m.laeq < -50.0, "reset: LAeq of the silence after (filters ring)", m.laeq, -180.0);

    /* Full scale sets CLIP. */
    run(e, "sine:997@0.1", 48000.0, 0.5);
    check(ae_meter(e).clip, "a sine past full scale: CLIP", ae_meter(e).clip, 1);

    /* Pink noise reads flat on the 1/3 octaves, Slow (0016). spectrumtest
     * checks white noise rises 1 dB a band; here the whole path, with the
     * stages, from 50 Hz to 16 kHz. */
    ae_set_slow(e, true);
    run(e, "pink", 48000.0, 20.0);
    double lo = 1e9, hi = -1e9;
    for (int b = 4; b <= 29; b++) {
        const double d = frac_db(ae_oct_level(e, b));
        if (d < lo) lo = d;
        if (d > hi) hi = d;
    }
    check(hi - lo < 3.0, "pink, Slow: 50 Hz - 16 kHz spread, dB", hi - lo, 0.0);
    ad_draw(&c, e, AE_VIEW_OCT, &dark);
    ppm(dir, "pink-oct", &c);
    ae_set_slow(e, false);

    /* 44.1 kHz: the 20 kHz band is past Nyquist, drawn grey (0016). */
    run(e, "pink", 44100.0, 2.0);
    check(ae_oct_partial(e, 30) && !ae_oct_partial(e, 29), "44.1 kHz: only 20 kHz is partial", ae_oct_partial(e, 30), 1);
    check(fabs(ae_max_hz(e) - 22050.0) < 1.0, "44.1 kHz: the axis ends at Nyquist", ae_max_hz(e), 22050.0);

    /* The waterfall: a sweep's ten seconds, and the others for the eye. */
    run(e, "sweep", 48000.0, 10.0);
    ad_draw(&c, e, AE_VIEW_FALL, &dark);
    ppm(dir, "sweep-fall", &c);
    int lit = 0;
    for (int r = 0; r < ad_fall_rows(c.h); r++)
        for (int b = 0; b < ae_bars(e); b++) if (ae_wf(e, r, b) > 128) { lit++; break; }
    check(lit > ad_fall_rows(c.h) * 3 / 4, "sweep: rows with a tone in them", lit, ad_fall_rows(c.h));

    run(e, "chord", 48000.0, 3.0);
    ad_draw(&c, e, AE_VIEW_BARS, &dark);
    ppm(dir, "chord-bars", &c);
    const ad_palette_t light = ad_palette(false);
    ad_draw(&c, e, AE_VIEW_OCT, &light);
    ppm(dir, "chord-oct-light", &c);

    ae_destroy(e);
    printf("lothesome_check: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
