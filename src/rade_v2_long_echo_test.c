/*---------------------------------------------------------------------------*\

  rade_v2_long_echo_test.c

  Regression test for RADE V2 sync stability under >4 ms multipath echoes and
  clean station handover on the same frequency.

  Verifies:
    1. Long-echo stability: two alternating paths separated by 5.5 ms and
       7.0 ms (fading smoothly at 0.5 Hz so the late echo repeatedly exceeds
       the first arrival for >0.3 s) stay locked in sync without repeated
       false new-station drops.
    2. Station handover (timing-only jump): when Station A stops and Station B
       starts immediately with a 6 ms or 10 ms timing offset at the same
       frequency, the receiver drops the vanished timing and re-acquires on
       Station B within 2.5 s.
    3. Station handover (frequency jump): a 6 ms timing jump + 10 Hz frequency
       offset still triggers fast re-acquisition (<1.0 s).

  No external files or Python are required.
  Returns 0 on PASS, 1 on FAIL.

\*---------------------------------------------------------------------------*/

/*
  SPDX-License-Identifier: BSD-2-Clause
*/

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rade_api.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define FS 8000.0f

/* Simple deterministic xorshift32 PRNG + Box-Muller Gaussian for portable tests */
static uint32_t rng_state = 0x12345678u;

static float rng_uniform(void) {
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return (float)(x & 0x00ffffffu) / 16777216.0f;
}

static void add_awgn(RADE_COMP *buf, int n, float sig_pow, float snr_3k_db, uint32_t seed) {
    rng_state = seed;
    float snr_lin = powf(10.0f, snr_3k_db / 10.0f);
    float sigma   = sqrtf(sig_pow * (FS / 3000.0f) / snr_lin / 2.0f);
    for (int i = 0; i < n; i++) {
        float u1 = rng_uniform();
        float u2 = rng_uniform();
        if (u1 < 1e-6f) u1 = 1e-6f;
        float r  = sqrtf(-2.0f * logf(u1));
        buf[i].real += sigma * r * cosf(2.0f * (float)M_PI * u2);
        buf[i].imag += sigma * r * sinf(2.0f * (float)M_PI * u2);
    }
}

/* Generate n_frames of varied speech-like RADE V2 TX IQ, optionally followed by EOO */
static RADE_COMP *generate_v2_tx(int n_frames, int include_eoo, int *out_samples, float *out_sig_pow) {
    struct rade *tx = rade_open("dummy", RADE_MODE_V2 | RADE_VERBOSE_0);
    assert(tx != NULL);

    int n_feat    = rade_n_features_in_out(tx);
    int n_tx_out  = rade_n_tx_out(tx);
    int n_eoo_out = include_eoo ? rade_n_tx_eoo_out(tx) : 0;
    int total     = n_frames * n_tx_out + n_eoo_out;

    RADE_COMP *iq   = (RADE_COMP *)malloc(sizeof(RADE_COMP) * total);
    float     *feat = (float *)calloc(n_feat, sizeof(float));
    assert(iq && feat);

    /* Smooth per-dimension AR(1) features so the OFDM spectrum is broadband
       and frame-to-frame correlated like real speech (avoids sparse-spectrum
       false EOO triggers). */
    rng_state = 0x2468ACE1u;
    float state[20];
    memset(state, 0, sizeof(state));
    double pow_acc = 0.0;
    for (int f = 0; f < n_frames; f++) {
        for (int sub = 0; sub < 4; sub++) {
            float *dst = &feat[sub * 36];
            for (int j = 0; j < 20; j++) {
                float u = rng_uniform() * 2.0f - 1.0f;
                state[j] = 0.45f * state[j] + 0.80f * u;
                dst[j] = state[j];
            }
            for (int j = 20; j < 36; j++)
                dst[j] = 0.0f;
        }
        rade_tx_set_data_symbol(tx, (f % 2) ? 1.0f : -1.0f);
        rade_tx(tx, &iq[f * n_tx_out], feat);
        for (int n = 0; n < n_tx_out; n++) {
            RADE_COMP s = iq[f * n_tx_out + n];
            pow_acc += (double)s.real * s.real + (double)s.imag * s.imag;
        }
    }
    if (include_eoo)
        rade_tx_eoo(tx, &iq[n_frames * n_tx_out]);

    free(feat);
    rade_close(tx);
    *out_samples = total;
    *out_sig_pow = (float)(pow_acc / (double)(n_frames * n_tx_out));
    return iq;
}

typedef struct {
    int n_acq;
    int n_sync_syms;
    int acq_sym[16];
} rx_run_result;

static rx_run_result run_rx(const RADE_COMP *iq, int n_samples) {
    struct rade *rx = rade_open("dummy", RADE_MODE_V2 | RADE_VERBOSE_0);
    assert(rx != NULL);

    int    n_feat = rade_n_features_in_out(rx);
    float *f_out  = (float *)malloc(sizeof(float) * n_feat);
    assert(f_out);

    rx_run_result res;
    memset(&res, 0, sizeof(res));

    int pos       = 0;
    int sym       = 0;
    int prev_sync = 0;
    while (pos + rade_nin(rx) <= n_samples) {
        int nin     = rade_nin(rx);
        int has_eoo = 0;
        rade_rx(rx, f_out, &has_eoo, NULL, (RADE_COMP *)&iq[pos]);
        pos += nin;

        struct rade_stats st;
        rade_get_stats(rx, &st);
        if (st.sync) {
            res.n_sync_syms++;
            if (!prev_sync) {
                if (res.n_acq < 16)
                    res.acq_sym[res.n_acq] = sym;
                res.n_acq++;
            }
        }
        prev_sync = st.sync;
        sym++;
    }

    free(f_out);
    rade_close(rx);
    return res;
}

/* Test 1: alternating 2-path fading channel with delay > 4 ms */
static int test_long_echo(const RADE_COMP *tx, int tx_len, float sig_pow, float delay_ms) {
    int pre   = (int)FS;       /* 1.0 s pre-silence */
    int post  = (int)FS;       /* 1.0 s post-silence */
    int total = pre + tx_len + post;
    int d     = (int)lroundf(delay_ms * 1e-3f * FS);

    RADE_COMP *rx = (RADE_COMP *)calloc(total, sizeof(RADE_COMP));
    assert(rx);

    /* Two arrivals alternating smoothly at 0.5 Hz (period 2 s): each arrival
       dominates the other by up to +12 dB for ~0.8 s every cycle -- well over
       the old 0.1 s (5-symbol) re-acquire limit, while keeping realistic
       continuous carrier phase without artificial 180-deg sign flips. */
    for (int i = 0; i < tx_len; i++) {
        float t  = (float)i / FS;
        float c  = 0.5f * (1.0f + cosf(2.0f * (float)M_PI * 0.5f * t));
        float g1 = 0.25f + 0.75f * c;
        float g2 = 0.25f + 0.75f * (1.0f - c);
        RADE_COMP s1 = tx[i];
        RADE_COMP s2 = (i >= d) ? tx[i - d] : (RADE_COMP){0.0f, 0.0f};
        /* Rotate echo by +90 deg */
        rx[pre + i].real = g1 * s1.real - g2 * s2.imag;
        rx[pre + i].imag = g1 * s1.imag + g2 * s2.real;
    }
    add_awgn(rx, total, sig_pow, 10.0f, 0xA1B2C3D4u + (uint32_t)d);

    rx_run_result r = run_rx(rx, total);
    free(rx);

    float tx_syms  = (float)tx_len / 160.0f;
    float sync_pct = 100.0f * (float)r.n_sync_syms / tx_syms;
    printf("long_echo %.1f ms: n_acq=%d sync=%.1f%%\n", delay_ms, r.n_acq, sync_pct);

    if (r.n_acq < 1 || r.n_acq > 2 || sync_pct < 85.0f) {
        fprintf(stderr, "FAIL: long_echo %.1f ms (expected n_acq<=2, sync>=85%%)\n", delay_ms);
        return 1;
    }
    return 0;
}

/* Test 2/3: Station A stops and Station B starts immediately with timing/freq shift */
static int test_handover(const RADE_COMP *tx, int seg_len, float sig_pow,
                         float delay_ms, float freq_hz, float max_handover_s) {
    int pre   = (int)FS;
    int post  = (int)FS;
    int d     = (int)lroundf(delay_ms * 1e-3f * FS);
    int total = pre + seg_len + d + seg_len + post;

    RADE_COMP *rx = (RADE_COMP *)calloc(total, sizeof(RADE_COMP));
    assert(rx);

    memcpy(&rx[pre], tx, sizeof(RADE_COMP) * seg_len);
    int b_start = pre + seg_len + d;
    for (int i = 0; i < seg_len; i++) {
        float ang = 2.0f * (float)M_PI * freq_hz * (float)i / FS;
        float c = cosf(ang), s = sinf(ang);
        rx[b_start + i].real = tx[i].real * c - tx[i].imag * s;
        rx[b_start + i].imag = tx[i].real * s + tx[i].imag * c;
    }
    add_awgn(rx, total, sig_pow, 10.0f, 0x55667788u + (uint32_t)d + (uint32_t)fabsf(freq_hz));

    rx_run_result r = run_rx(rx, total);
    free(rx);

    float b_start_sym = (float)b_start / 160.0f;
    float delay_s     = (r.n_acq >= 2) ? ((float)r.acq_sym[1] - b_start_sym) * 0.02f : -1.0f;
    printf("handover %.1f ms, %+.1f Hz: n_acq=%d handover_delay=%.2f s\n",
           delay_ms, freq_hz, r.n_acq, delay_s);

    if (r.n_acq != 2 || delay_s < 0.0f || delay_s > max_handover_s) {
        fprintf(stderr, "FAIL: handover %.1f ms, %+.1f Hz (expected n_acq=2, delay<=%.2f s)\n",
                delay_ms, freq_hz, max_handover_s);
        return 1;
    }
    return 0;
}

/* Test 4: normal QSO turnover where Station A sends EOO and Station B starts
   immediately at a 6 ms timing offset and 0 Hz frequency offset */
static int test_eoo_turnover(const RADE_COMP *tx_a_eoo, int a_len,
                             const RADE_COMP *tx_b, int b_len, float sig_pow) {
    int pre   = (int)FS;
    int post  = (int)FS;
    int d     = (int)lroundf(6.0f * 1e-3f * FS);
    int total = pre + a_len + d + b_len + post;

    RADE_COMP *rx = (RADE_COMP *)calloc(total, sizeof(RADE_COMP));
    assert(rx);

    memcpy(&rx[pre], tx_a_eoo, sizeof(RADE_COMP) * a_len);
    int b_start = pre + a_len + d;
    memcpy(&rx[b_start], tx_b, sizeof(RADE_COMP) * b_len);
    add_awgn(rx, total, sig_pow, 10.0f, 0x99AABBCCu);

    rx_run_result r = run_rx(rx, total);
    free(rx);

    float b_start_sym = (float)b_start / 160.0f;
    float delay_s     = (r.n_acq >= 2) ? ((float)r.acq_sym[1] - b_start_sym) * 0.02f : -1.0f;
    printf("eoo_turnover 6.0 ms, +0.0 Hz: n_acq=%d reacquire_delay=%.2f s\n",
           r.n_acq, delay_s);

    if (r.n_acq != 2 || delay_s < 0.0f || delay_s > 0.6f) {
        fprintf(stderr, "FAIL: eoo_turnover (expected n_acq=2, delay<=0.60 s)\n");
        return 1;
    }
    return 0;
}

int main(void) {
    rade_initialize();

    /* 300 frames = 12.0 s of RADE V2 TX IQ */
    int tx_len = 0, tx_eoo_len = 0;
    float sig_pow = 0.0f, sig_pow_eoo = 0.0f;
    RADE_COMP *tx     = generate_v2_tx(300, 0, &tx_len, &sig_pow);
    RADE_COMP *tx_eoo = generate_v2_tx(100, 1, &tx_eoo_len, &sig_pow_eoo);
    int seg_len = 100 * 320; /* 4.0 s segment for handover tests */

    int fail = 0;
    fail |= test_long_echo(tx, tx_len, sig_pow, 5.5f);
    fail |= test_long_echo(tx, tx_len, sig_pow, 7.0f);
    fail |= test_eoo_turnover(tx_eoo, tx_eoo_len, tx, seg_len, sig_pow);
    fail |= test_handover(tx, seg_len, sig_pow,  6.0f,  0.0f, 2.5f);
    fail |= test_handover(tx, seg_len, sig_pow, 10.0f,  0.0f, 2.5f);
    fail |= test_handover(tx, seg_len, sig_pow,  6.0f, 10.0f, 1.0f);

    free(tx);
    free(tx_eoo);
    if (!fail)
        printf("PASS\n");
    return fail ? 1 : 0;
}
