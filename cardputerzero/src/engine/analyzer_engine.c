/*
 * analyzer_engine.c -- see analyzer_engine.h. Each step names the part
 * of m5tab5/main/analyzer.c it is.
 *
 * SPDX-License-Identifier: MIT
 */
#include "analyzer_engine.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "monoring.h"
#include "spectrum.h"

#define HALF  (SPECTRUM_FFT_SIZE / 2)

struct ae {
    /* ---- written by the capture side ---- */
    monoring_t       ring[SPECTRUM_STAGES];     /* 0032: stage k at rate / 2^k */
    spectrum_hb_t    hb[SPECTRUM_STAGES];       /* [1..4] */
    float            hb_buf[2][AE_FRAME_HOP * 8];
    spectrum_meter_t meter;                     /* 0014 */
    volatile float   pub_laeq, pub_lafmax, pub_lcpeak, pub_secs;
    volatile bool    pub_clip;
    volatile bool    reset_req;

    /* ---- set by ae_begin(), with the capture stopped ---- */
    uint32_t rate;
    float    hb_taps[SPECTRUM_HB_TAPS];

    /* ---- the drawing side's ---- */
    float  window[SPECTRUM_FFT_SIZE];
    float  mono[SPECTRUM_FFT_SIZE];
    float  fft[SPECTRUM_FFT_SIZE * 2];          /* re, im */
    float  mag[SPECTRUM_STAGES][HALF];
    float  twr[HALF], twi[HALF];                /* the FFT's twiddles */
    uint32_t last;                              /* stage 0's count at the last frame */
    uint32_t frames;

    int    bars;
    int    built_bars;
    uint32_t built_rate;
    spectrum_band_t band[AE_MAX_BARS];
    float  level[AE_MAX_BARS], peak[AE_MAX_BARS], raw[AE_MAX_BARS];

    spectrum_oct_t oct[SPECTRUM_OCT_BANDS];     /* 0016 */
    float  oct_e[SPECTRUM_OCT_BANDS];
    float  oct_level[SPECTRUM_OCT_BANDS], oct_peak[SPECTRUM_OCT_BANDS];
    bool   slow;

    uint8_t wf[AE_WF_ROWS][AE_MAX_BARS];        /* 0015, a ring of rows */
    int    wf_head;                              /* the next row to write */
    float  wf_acc, wf_rate;
};

/* ---- the FFT ----
 * esp-dsp's dsps_fft2r_fc32() and dsps_bit_rev_fc32() on the Tab5: an
 * unnormalised radix-2 over interleaved re, im, in order -- what
 * SPECTRUM_FULL_SCALE_MAG is computed for. test/render's stub is the same
 * arithmetic; this one keeps its twiddles. */
static void fft_init(ae_t *e)
{
    for (int k = 0; k < HALF; k++) {
        const double a = -2.0 * 3.14159265358979323846 * k / SPECTRUM_FFT_SIZE;
        e->twr[k] = (float)cos(a);
        e->twi[k] = (float)sin(a);
    }
}

static void fft_run(ae_t *e, float *x)
{
    const int n = SPECTRUM_FFT_SIZE;
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = x[2 * i]; x[2 * i] = x[2 * j]; x[2 * j] = t;
            t = x[2 * i + 1]; x[2 * i + 1] = x[2 * j + 1]; x[2 * j + 1] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < len / 2; k++) {
                const float wr = e->twr[k * step], wi = e->twi[k * step];
                float *u = &x[2 * (i + k)], *v = &x[2 * (i + k + len / 2)];
                const float vr = v[0] * wr - v[1] * wi, vi = v[0] * wi + v[1] * wr;
                v[0] = u[0] - vr; v[1] = u[1] - vi;
                u[0] += vr;       u[1] += vi;
            }
    }
}

ae_t *ae_create(void)
{
    ae_t *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    for (int i = 0; i < SPECTRUM_FFT_SIZE; i++) e->window[i] = spectrum_hamming(i, SPECTRUM_FFT_SIZE);
    spectrum_hb_filter(e->hb_taps);
    fft_init(e);
    e->wf_rate = 7.0f;
    ae_begin(e, SPECTRUM_SAMPLE_RATE);
    return e;
}

void ae_destroy(ae_t *e) { free(e); }

/* analyzer.c: stages_reset(), spectrum_meter_init() on a source change. */
void ae_begin(ae_t *e, uint32_t rate)
{
    if (!rate) rate = SPECTRUM_SAMPLE_RATE;
    memset(e->ring, 0, sizeof(e->ring));
    memset(e->hb, 0, sizeof(e->hb));
    memset(e->mag, 0, sizeof(e->mag));
    spectrum_meter_init(&e->meter, (double)rate);
    e->pub_laeq = e->pub_lafmax = e->pub_lcpeak = -180.0f;
    e->pub_secs = 0.0f;
    e->pub_clip = false;
    e->reset_req = false;
    e->last = 0;
    __atomic_store_n(&e->rate, rate, __ATOMIC_RELEASE);
}

uint32_t ae_rate(const ae_t *e) { return __atomic_load_n(&e->rate, __ATOMIC_ACQUIRE); }

/* analyzer.c: feed(). One chunk to stage 0's ring, halved four times into
 * the others, and through the meter. */
void ae_feed(ae_t *e, const float *mono, size_t n)
{
    while (n) {
        /* In pieces the halving buffers hold (a callback can bring more). */
        const size_t take = n > AE_FRAME_HOP * 8 ? AE_FRAME_HOP * 8 : n;
        monoring_write(&e->ring[0], mono, take);
        const float *src = mono;
        int m = (int)take;
        for (int k = 1; k < SPECTRUM_STAGES && m > 0; k++) {
            float *dst = e->hb_buf[k & 1];
            m = spectrum_hb(&e->hb[k], e->hb_taps, src, m, dst);
            if (m) monoring_write(&e->ring[k], dst, (size_t)m);
            src = dst;
        }

        if (__atomic_load_n(&e->reset_req, __ATOMIC_ACQUIRE)) {
            spectrum_meter_reset(&e->meter);
            __atomic_store_n(&e->reset_req, false, __ATOMIC_RELEASE);
        }
        spectrum_meter_push(&e->meter, mono, (int)take);
        e->pub_laeq   = spectrum_laeq(&e->meter);
        e->pub_lafmax = spectrum_lafmax(&e->meter);
        e->pub_lcpeak = spectrum_lcpeak(&e->meter);
        e->pub_secs   = (float)((double)e->meter.n / e->meter.rate);
        e->pub_clip   = e->meter.clipped;
        mono += take;
        n -= take;
    }
}

void ae_request_reset(ae_t *e) { __atomic_store_n(&e->reset_req, true, __ATOMIC_RELEASE); }

ae_meter_t ae_meter(const ae_t *e)
{
    ae_meter_t m = { e->pub_laeq, e->pub_lafmax, e->pub_lcpeak, e->pub_secs, e->pub_clip };
    return m;
}

void ae_set_bars(ae_t *e, int bars)
{
    if (bars < 1) bars = 1;
    if (bars > AE_MAX_BARS) bars = AE_MAX_BARS;
    e->bars = bars;
}

int  ae_bars(const ae_t *e) { return e->bars; }
void ae_set_slow(ae_t *e, bool slow) { e->slow = slow; }
bool ae_slow(const ae_t *e) { return e->slow; }
void ae_set_wf_rate(ae_t *e, float r) { e->wf_rate = r > 0.0f ? r : 1.0f; }
float ae_max_hz(const ae_t *e) { return (float)ae_rate(e) / 2.0f; }
uint32_t ae_frames(const ae_t *e) { return e->frames; }

/* analyzer.c: layout_for() -- the bands for this rate and width, and every
 * level from the floor. */
static void build(ae_t *e, uint32_t rate)
{
    for (int b = 0; b < e->bars; b++) e->band[b] = spectrum_band_n(b, e->bars, (float)rate);
    for (int b = 0; b < SPECTRUM_OCT_BANDS; b++) e->oct[b] = spectrum_oct_band(b, (float)rate);
    memset(e->level, 0, sizeof(e->level));
    memset(e->peak, 0, sizeof(e->peak));
    memset(e->raw, 0, sizeof(e->raw));
    memset(e->oct_e, 0, sizeof(e->oct_e));
    memset(e->oct_level, 0, sizeof(e->oct_level));
    memset(e->oct_peak, 0, sizeof(e->oct_peak));
    memset(e->wf, 0, sizeof(e->wf));
    e->wf_head = 0;
    e->built_bars = e->bars;
    e->built_rate = rate;
}

/* analyzer.c: fft_into(), from the stage's newest window. */
static bool stage_fft(ae_t *e, int k)
{
    const uint32_t end = monoring_count(&e->ring[k]);
    if (end < SPECTRUM_FFT_SIZE) {
        memset(e->mag[k], 0, sizeof(e->mag[k]));
        return false;
    }
    monoring_newest(&e->ring[k], end, e->mono, SPECTRUM_FFT_SIZE);
    for (int i = 0; i < SPECTRUM_FFT_SIZE; i++) {
        e->fft[2 * i]     = e->mono[i] * e->window[i];
        e->fft[2 * i + 1] = 0.0f;
    }
    fft_run(e, e->fft);
    for (int i = 0; i < HALF; i++) {
        const float re = e->fft[2 * i], im = e->fft[2 * i + 1];
        e->mag[k][i] = sqrtf(re * re + im * im);
    }
    return true;
}

bool ae_frame(ae_t *e, float dt)
{
    const uint32_t rate = ae_rate(e);
    if (!e->bars) ae_set_bars(e, 300);
    if (rate != e->built_rate || e->bars != e->built_bars) build(e, rate);

    /* analyzer.c: capture() -- only when a hop's worth is new. */
    const uint32_t end = monoring_count(&e->ring[0]);
    if (end < SPECTRUM_FFT_SIZE || end - e->last < AE_FRAME_HOP) return false;
    e->last = end;
    for (int k = 0; k < SPECTRUM_STAGES; k++) stage_fft(e, k);
    e->frames++;

    /* analyzer.c: render(), the bars. */
    for (int b = 0; b < e->bars; b++) {
        const float mag = spectrum_band_mag(&e->band[b], e->mag[e->band[b].stage]);
        const float target = spectrum_frac(spectrum_dbfs(mag));
        e->raw[b] = target;
        spectrum_ballistics(target, dt, &e->level[b], &e->peak[b]);
    }

    /* analyzer.c: render_oct(). */
    const double tau = e->slow ? SPECTRUM_SLOW_TAU : SPECTRUM_FAST_TAU;
    for (int b = 0; b < SPECTRUM_OCT_BANDS; b++) {
        const float ms = spectrum_oct_ms(&e->oct[b], e->mag[e->oct[b].stage]);
        spectrum_oct_weight(&e->oct_e[b], ms, dt, tau);
        e->oct_level[b] = spectrum_oct_frac(e->oct_e[b]);
        e->oct_peak[b]  = fmaxf(e->oct_level[b], e->oct_peak[b] - SPECTRUM_PEAK_FALL_PER_SEC * dt);
    }

    /* analyzer.c: waterfall_push() -- rows by the clock, each the frame's
     * unsmoothed levels. */
    for (int n = spectrum_wf_rows(&e->wf_acc, dt, e->wf_rate); n > 0; n--) {
        uint8_t *row = e->wf[e->wf_head];
        for (int b = 0; b < e->bars; b++) row[b] = (uint8_t)(e->raw[b] * 255.0f + 0.5f);
        e->wf_head = (e->wf_head + 1) % AE_WF_ROWS;
    }
    return true;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

float ae_bar_level(const ae_t *e, int b) { return e->level[clampi(b, 0, AE_MAX_BARS - 1)]; }
float ae_bar_peak(const ae_t *e, int b)  { return e->peak[clampi(b, 0, AE_MAX_BARS - 1)]; }
float ae_oct_level(const ae_t *e, int b) { return e->oct_level[clampi(b, 0, SPECTRUM_OCT_BANDS - 1)]; }
float ae_oct_peak(const ae_t *e, int b)  { return e->oct_peak[clampi(b, 0, SPECTRUM_OCT_BANDS - 1)]; }
bool  ae_oct_partial(const ae_t *e, int b) { return e->oct[clampi(b, 0, SPECTRUM_OCT_BANDS - 1)].partial; }

uint8_t ae_wf(const ae_t *e, int age, int bar)
{
    if (age < 0 || age >= AE_WF_ROWS || bar < 0 || bar >= AE_MAX_BARS) return 0;
    return e->wf[(e->wf_head - 1 - age + 2 * AE_WF_ROWS) % AE_WF_ROWS][bar];
}
