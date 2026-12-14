/*
 * test_signal.h -- made-up audio, for the simulator (LOTHESOME_SIGNAL)
 * and the check in tools/: mono samples at 24-bit scale, as ae_feed()
 * takes them.
 *
 *   sine:1000          a 1 kHz sine at -20 dBFS
 *   sine:1000@-6       ... at -6 dBFS (re a full-scale sine)
 *   pink, white        noise, -20 dBFS RMS
 *   sweep              20 Hz to 20 kHz, log, every 10 s, -20 dBFS
 *   chord              A2 E3 A3 C#4 E4 and their harmonics, over pink noise
 *   silence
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

typedef struct {
    int      kind;
    double   hz, amp, rate, phase, t;
    uint32_t rng;
    double   pink[7];           /* Paul Kellet's filter state */
} test_signal_t;

/* false: `spec` is not one of the above. */
bool test_signal_init(test_signal_t *s, const char *spec, double rate);
void test_signal_fill(test_signal_t *s, float *out, size_t n);

#ifdef __cplusplus
}
#endif
