/*
 * test_signal.c -- see test_signal.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "test_signal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"

enum { SIG_SILENCE, SIG_SINE, SIG_PINK, SIG_WHITE, SIG_SWEEP, SIG_CHORD };

#define TWO_PI      (6.283185307179586)
#define DEFAULT_DB  (-20.0)
#define SWEEP_S     (10.0)

/* A full-scale sine's peak is SPECTRUM_SAMPLE_FULL_SCALE (spectrum.h). */
static double db_amp(double db) { return SPECTRUM_SAMPLE_FULL_SCALE * pow(10.0, db / 20.0); }

bool test_signal_init(test_signal_t *s, const char *spec, double rate)
{
    memset(s, 0, sizeof(*s));
    s->rate = rate;
    s->rng = 0x12345678u;
    s->amp = db_amp(DEFAULT_DB);
    if (!spec || !*spec || !strcmp(spec, "silence")) { s->kind = SIG_SILENCE; return true; }
    if (!strncmp(spec, "sine:", 5)) {
        char *end;
        s->kind = SIG_SINE;
        s->hz = strtod(spec + 5, &end);
        if (*end == '@') s->amp = db_amp(strtod(end + 1, NULL));
        return s->hz > 0.0;
    }
    if (!strcmp(spec, "pink"))  { s->kind = SIG_PINK;  return true; }
    if (!strcmp(spec, "white")) { s->kind = SIG_WHITE; return true; }
    if (!strcmp(spec, "sweep")) { s->kind = SIG_SWEEP; return true; }
    if (!strcmp(spec, "chord")) { s->kind = SIG_CHORD; return true; }
    return false;
}

/* Uniform in [-1, 1): xorshift32. */
static double uni(test_signal_t *s)
{
    uint32_t x = s->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    s->rng = x;
    return (double)x / 2147483648.0 - 1.0;
}

/* src: Paul Kellet's "refined" pink filter (music-dsp, 1999); 0.11 brings
 * its output near unit variance for unit-variance white. */
static double pink(test_signal_t *s)
{
    const double w = uni(s) * 1.7320508;     /* unit variance */
    double *b = s->pink;
    b[0] = 0.99886 * b[0] + w * 0.0555179;
    b[1] = 0.99332 * b[1] + w * 0.0750759;
    b[2] = 0.96900 * b[2] + w * 0.1538520;
    b[3] = 0.86650 * b[3] + w * 0.3104856;
    b[4] = 0.55000 * b[4] + w * 0.5329522;
    b[5] = -0.7616 * b[5] - w * 0.0168980;
    const double y = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362;
    b[6] = w * 0.115926;
    return y * 0.11;
}

void test_signal_fill(test_signal_t *s, float *out, size_t n)
{
    /* RMS of a sine at amp is amp / sqrt 2: noise at the same RMS. */
    const double rms = s->amp / sqrt(2.0);
    for (size_t i = 0; i < n; i++) {
        double v = 0.0;
        switch (s->kind) {
            case SIG_SINE:
                v = s->amp * sin(s->phase);
                s->phase += TWO_PI * s->hz / s->rate;
                break;
            case SIG_WHITE:
                v = rms * uni(s) * 1.7320508;
                break;
            case SIG_PINK:
                v = rms * pink(s);
                break;
            case SIG_SWEEP: {
                const double u = fmod(s->t, SWEEP_S) / SWEEP_S;
                const double hz = 20.0 * pow(1000.0, u);
                v = s->amp * sin(s->phase);
                s->phase += TWO_PI * hz / s->rate;
                break;
            }
            case SIG_CHORD: {
                static const double notes[] = { 110.0, 164.81, 220.0, 277.18, 329.63 };
                for (int k = 0; k < 5; k++)
                    for (int h = 1; h <= 4; h++)
                        v += s->amp * 0.25 / h * sin(TWO_PI * notes[k] * h * s->t);
                v += 0.05 * rms * pink(s);
                break;
            }
            default:
                break;
        }
        if (s->phase > TWO_PI) s->phase -= TWO_PI;
        s->t += 1.0 / s->rate;
        out[i] = (float)v;
    }
}
