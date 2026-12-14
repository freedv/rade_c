/* Copyright (C) 2026 Mooneer Salem
   SPDX-License-Identifier: BSD-2-Clause -- see LICENSE */

/* Compiled with only the installed headers on the include path: rade_speech.h
   must stand on its own, without Opus or rade_api.h. */
#include <rade_speech.h>

void rade_public_headers_check_speech(rade_speech_dec *dec, rade_bwe *bwe)
{
    float features[RADE_SPEECH_NB_FEATURES] = {0};
    float pcm[RADE_SPEECH_FRAME_SAMPLES];
    int16_t in[RADE_BWE_MAX_FRAME_SAMPLES] = {0};
    int16_t out[RADE_BWE_MAX_FRAME_SAMPLES * RADE_BWE_OUTPUT_PER_INPUT];

    rade_speech_dec_frame(dec, features, pcm);
    rade_bwe_process(bwe, in, RADE_BWE_MAX_FRAME_SAMPLES, out);
}
