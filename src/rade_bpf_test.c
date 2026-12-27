/* SPDX-License-Identifier: BSD-2-Clause -- see LICENSE, and "Licence" in README.md */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <math.h>

#include "rade_bpf.h"
#include "rade_dsp.h"
#include "_kiss_fft_guts.h"

#define FS 8000
#define BANDWIDTH_HZ 1500
#define CENTER_FREQ_HZ 1500

/* Block-size test for the chunked filter: random block sizes -- including 0,
   blocks shorter than the 100 sample history, and sizes that are not multiples
   of RADE_BPF_CHUNK -- plus in-place calls (input and output the same buffer),
   all checked against a single-pass run.

   Not bit exact: the mixer phase is renormalised at the end of every call, so
   each extra call moves the output by a rounding step.  Block bookkeeping bugs
   are O(1) errors, orders of magnitude above that, so a tolerance still pins
   down what matters. */
static int blocks_test(void) {
    const int TOTAL = 8000;
    const int ntaps[] = { 1, 3, 31, 101 };
    const int sizes[] = { 0, 1, 7, 99, 100, 101, 127, 128, 129, 255, 320, 960 };
    int fails = 0;

    RADE_COMP *x = malloc(sizeof(RADE_COMP) * TOTAL);
    RADE_COMP *ref = malloc(sizeof(RADE_COMP) * TOTAL);
    RADE_COMP *y = malloc(sizeof(RADE_COMP) * TOTAL);
    assert(x != NULL && ref != NULL && y != NULL);

    srand(1234);
    for (int i = 0; i < TOTAL; i++) {
        x[i].real = 2000.0f * (rand() / (float)RAND_MAX - 0.5f);
        x[i].imag = 2000.0f * (rand() / (float)RAND_MAX - 0.5f);
    }

    /* one random sequence of block sizes summing to TOTAL, shared by all lengths */
    int blocks[1024], nb = 0, sum = 0;
    while (sum < TOTAL && nb < (int)(sizeof blocks / sizeof blocks[0])) {
        int n = sizes[rand() % (int)(sizeof sizes / sizeof sizes[0])];
        if (sum + n > TOTAL) n = TOTAL - sum;
        blocks[nb++] = n;
        sum += n;
    }
    assert(sum == TOTAL);

    for (int t = 0; t < (int)(sizeof ntaps / sizeof ntaps[0]); t++) {
        rade_bpf one, blk;
        rade_bpf_init(&one, ntaps[t], FS, BANDWIDTH_HZ, CENTER_FREQ_HZ, TOTAL);
        rade_bpf_init(&blk, ntaps[t], FS, BANDWIDTH_HZ, CENTER_FREQ_HZ, TOTAL);
        rade_bpf_process(&one, ref, x, TOTAL);

        memcpy(y, x, sizeof(RADE_COMP) * TOTAL);
        int off = 0, inplace = 0;
        for (int i = 0; i < nb; i++) {
            if (i % 4 == 3) { rade_bpf_process(&blk, &y[off], &y[off], blocks[i]); inplace++; }
            else            { rade_bpf_process(&blk, &y[off], &x[off], blocks[i]); }
            off += blocks[i];
        }

        double err = 0.0, sig = 0.0;
        for (int i = 0; i < TOTAL; i++) {
            double dr = y[i].real - ref[i].real, di = y[i].imag - ref[i].imag;
            err += dr * dr + di * di;
            sig  += (double)ref[i].real * ref[i].real + (double)ref[i].imag * ref[i].imag;
        }
        double rel = sqrt(err / sig);
        printf("ntap %3d: %d calls, %d in place, rel diff vs single pass %.2e\n",
               ntaps[t], nb, inplace, rel);
        /* 1.9e-05 observed here; 1e-03 still catches a single wrong output sample
           (that measures ~1e-02 over the run) by an order of magnitude. */
        if (!(rel < 1e-3)) fails++;
    }

    free(x); free(ref); free(y);
    if (fails) { printf("FAIL: %d block-size cases differ from single pass\n", fails); return 1; }
    printf("PASS\n");
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 2 && strcmp(argv[1], "--blocks") == 0) return blocks_test();

    if (argc < 3 || argc > 4)
    {
        fprintf(stderr, "Usage: %s [iterations] [samples/iteration] [output.f32]\n", argv[0]);
        return -1;
    }

    int iterations = atoi(argv[1]);
    int samplesPerIteration = atoi(argv[2]);

    FILE* outfp = NULL;
    if (argc == 4)
    {
        outfp = fopen(argv[3], "wb");
        if (!outfp)
        {
            fprintf(stderr, "Warning: could not open %s for writing\n", argv[3]);
        }
    }

    int totalSamples = iterations * samplesPerIteration;

    // Initialize items needed for test
    rade_bpf bpf;
    rade_bpf_init(&bpf, 101, FS, BANDWIDTH_HZ, CENTER_FREQ_HZ, samplesPerIteration);

    RADE_COMP* input = calloc(sizeof(RADE_COMP), totalSamples);
    assert(input != NULL);

    RADE_COMP* output = calloc(sizeof(RADE_COMP), totalSamples);
    assert(output != NULL);
   
    RADE_COMP* fftoutput = calloc(sizeof(RADE_COMP), totalSamples);
    assert(fftoutput != NULL);
   
    kiss_fft_cfg fftcfg = kiss_fft_alloc(totalSamples, 0, NULL, NULL);
    assert(fftcfg != NULL);
 
    // Generate sine wave at the center frequency
    for (int i = 0; i < (totalSamples); i++)
    {
        input[i].real = cos(2 * M_PI * CENTER_FREQ_HZ * i / FS);
    }

    // Execute BPF
    for (int i = 0; i < iterations; i++)
    {
        rade_bpf_process(&bpf, &output[i * samplesPerIteration], &input[i * samplesPerIteration], samplesPerIteration);
    }

    if (outfp)
    {
        fwrite(output, sizeof(RADE_COMP), totalSamples, outfp);
        fclose(outfp);
    }

    // Analyze result:
    //   1. Multiply each element of output by the Hanning window.
    //   2. Execute FFT on result of (1).
    //   3. Take square of the magnitude of each element of (2).
    //   4. Add positive and negative powers and ensure positive is > 40dB above negative.
    for (int i = 0; i < totalSamples; i++)
    {
        float hanning = 0.5f - 0.5f * cosf((2.0f * M_PI * i) / (totalSamples - 1));
        output[i] = rade_cscale(output[i], hanning);
    }

    kiss_fft(fftcfg, (kiss_fft_cpx*)output, (kiss_fft_cpx*)fftoutput);

    float positivePower = 0.0f;
    float negativePower = 0.0f;
    for (int i = 0; i < totalSamples; i++)
    {
        float magnitudeSquared  = rade_cabs2(fftoutput[i]);
        if (i < (totalSamples / 2))
        {
            positivePower += magnitudeSquared;
        }
        else
        {
            negativePower += magnitudeSquared;
        }
    }
    
    kiss_fft_free(fftcfg); 
    free(input);
    free(output);
    free(fftoutput);

    if (10.0f*log10f(positivePower/negativePower) > 40.0f)
    {
        printf("PASS\n");
        return 0;
    }
    else
    {
        printf("FAIL (pos = %f, neg = %f)\n", positivePower, negativePower);
        return -1;
    }
}
