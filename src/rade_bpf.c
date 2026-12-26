/*---------------------------------------------------------------------------*\

  rade_bpf.c

  Complex bandpass filter for RADE.

\*---------------------------------------------------------------------------*/

/*
  Copyright (C) 2024 David Rowe

  Redistribution and use in source and binary forms, with or without
  modification, are permitted provided that the following conditions
  are met:

  - Redistributions of source code must retain the above copyright
  notice, this list of conditions and the following disclaimer.

  - Redistributions in binary form must reproduce the above copyright
  notice, this list of conditions and the following disclaimer in the
  documentation and/or other materials provided with the distribution.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
  ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
  A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION OR
  CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
  EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
  PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
  PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
  LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
  NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
  SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#include "rade_bpf.h"
#include <string.h>
#include <assert.h>

/*---------------------------------------------------------------------------*\
                           INITIALIZATION
\*---------------------------------------------------------------------------*/

void rade_bpf_init(rade_bpf *bpf, int ntap, float Fs_Hz, float bandwidth_Hz,
                   float centre_freq_Hz, int max_len) {
    assert(ntap <= RADE_BPF_NTAP);
    assert(ntap % 2 == 1);  /* ntap should be odd for symmetric filter */

    bpf->ntap = ntap;
    bpf->alpha = 2.0f * M_PI * centre_freq_Hz / Fs_Hz;
    bpf->max_len = max_len;

    /* Generate lowpass filter coefficients using sinc function
       Bandwidth B = bandwidth_Hz / Fs_Hz (normalized)
       h[n] = B * sinc(n * B) where n is centered at (ntap-1)/2 */
    float B = bandwidth_Hz / Fs_Hz;
    for (int i = 0; i < ntap; i++) {
        int n = i - (ntap - 1)/2;
        bpf->h[i] = B * rade_sinc(n * B);
    }

    /* Initialize state */
    rade_bpf_reset(bpf);

    /* Pre-compute phase increment */
    bpf->phase_inc = rade_cexp(-bpf->alpha);
}

void rade_bpf_reset(rade_bpf *bpf) {
    /* Clear filter memory */
    memset(bpf->mem_re, 0, sizeof(float) * (bpf->ntap - 1));
    memset(bpf->mem_im, 0, sizeof(float) * (bpf->ntap - 1));

    /* Reset mixer phase */
    bpf->phase = rade_cone();
}

/*---------------------------------------------------------------------------*\
                              PROCESSING
\*---------------------------------------------------------------------------*/

/* Input is filtered in blocks this large, so the delay line can be a contiguous
   window instead of being shifted one sample at a time.  ~4 kB of stack. */
#define RADE_BPF_CHUNK 128

void rade_bpf_process(rade_bpf *bpf, RADE_COMP *y, const RADE_COMP *x, int n) {
    assert(n <= bpf->max_len);

    const int ntap = bpf->ntap;
    RADE_COMP phase = bpf->phase;
    const RADE_COMP phase_inc = bpf->phase_inc;

    for (int off = 0; off < n; off += RADE_BPF_CHUNK) {
        const int len = (n - off < RADE_BPF_CHUNK) ? n - off : RADE_BPF_CHUNK;

        /* win[] holds the ntap-1 carried-over samples followed by the len being
           filtered now, so tap k of output i is win[ntap-1+i-k]: no shifting. */
        float win_re[RADE_BPF_NTAP - 1 + RADE_BPF_CHUNK];
        float win_im[RADE_BPF_NTAP - 1 + RADE_BPF_CHUNK];
        float ph_re[RADE_BPF_CHUNK], ph_im[RADE_BPF_CHUNK];
        float yb_re[RADE_BPF_CHUNK], yb_im[RADE_BPF_CHUNK];

        memcpy(win_re, bpf->mem_re, sizeof(float) * (ntap - 1));
        memcpy(win_im, bpf->mem_im, sizeof(float) * (ntap - 1));

        /* Mix down to baseband using incremental phase (avoids per-sample sinf/cosf) */
        for (int i = 0; i < len; i++) {
            phase = rade_cmul(phase, phase_inc);
            ph_re[i] = phase.real;
            ph_im[i] = phase.imag;
            win_re[ntap - 1 + i] = x[off + i].real * phase.real - x[off + i].imag * phase.imag;
            win_im[ntap - 1 + i] = x[off + i].real * phase.imag + x[off + i].imag * phase.real;
        }

        /* FIR filter: y_bb[i] = sum(h[k] * win[ntap-1+i-k]).  Taps stay in the
           original order, and the loop over i is contiguous in every array, so
           it vectorizes on its own. */
        for (int i = 0; i < len; i++) { yb_re[i] = 0.0f; yb_im[i] = 0.0f; }
        for (int k = 0; k < ntap; k++) {
            const float hk = bpf->h[k];
            const float *in_re = &win_re[ntap - 1 - k];
            const float *in_im = &win_im[ntap - 1 - k];
            for (int i = 0; i < len; i++) {
                yb_re[i] += hk * in_re[i];
                yb_im[i] += hk * in_im[i];
            }
        }

        /* Mix back up to centre frequency: y = y_bb * conj(phase) */
        for (int i = 0; i < len; i++) {
            y[off + i].real = yb_re[i] * ph_re[i] + yb_im[i] * ph_im[i];
            y[off + i].imag = yb_im[i] * ph_re[i] - yb_re[i] * ph_im[i];
        }

        /* Carry the last ntap-1 baseband samples over to the next block */
        memcpy(bpf->mem_re, &win_re[len], sizeof(float) * (ntap - 1));
        memcpy(bpf->mem_im, &win_im[len], sizeof(float) * (ntap - 1));
    }

    /* Save phase state for next call */
    float phase_mag = rade_cabs(phase);
    phase = rade_cscale(phase, 1.0/phase_mag);
    bpf->phase = phase;
}
