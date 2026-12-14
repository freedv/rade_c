/* Copyright (C) 2026 Mooneer Salem
   SPDX-License-Identifier: BSD-2-Clause -- see LICENSE */

/* Compiled with only the installed headers on the include path: rade_api.h
   must stand on its own, without Opus or rade's internal headers. */
#include <rade_api.h>

int rade_public_headers_check_api(struct rade *r)
{
    RADE_COMP c = {0.f, 0.f};
    (void)c;
    return rade_n_features_in_out(r) + RADE_MODEM_SAMPLE_RATE;
}
