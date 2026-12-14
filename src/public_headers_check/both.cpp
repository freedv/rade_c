// Copyright (C) 2026 Mooneer Salem
// SPDX-License-Identifier: BSD-2-Clause -- see LICENSE

// Both public headers from C++, in the other order from rade_api.h first:
// either order must work, with only the installed headers on the include path.
#include <rade_speech.h>
#include <rade_api.h>

int rade_public_headers_check_cxx(rade *r, rade_speech_enc *enc)
{
    int16_t pcm[RADE_SPEECH_FRAME_SAMPLES] = {};
    float features[RADE_SPEECH_NB_FEATURES];
    rade_speech_enc_frame(enc, pcm, features);
    return rade_n_features_in_out(r) / RADE_SPEECH_NB_FEATURES;
}
