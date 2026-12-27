/*
  rade_weight_align_test.c

  Checks that every neural network weight array is aligned to
  RADE_WEIGHT_ALIGNMENT bytes (see rade_weight_align.h). Fails, naming the
  arrays, if a regenerated rade_*_data.c lost its RADE_WEIGHT_ALIGN
  declarations: run script/align_weights.py on it.

  Copyright (c) 2026 The FreeDV Project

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
  A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
  OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
  EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
  PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
  PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
  LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
  NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
  SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#include <stdint.h>
#include <stdio.h>

#include "rade_core.h"
#include "rade_v2_core.h"
#include "rade_weight_align.h"

static int check(const char *table_name, const WeightArray *arrays, int *total) {
    int misaligned = 0;
    for (const WeightArray *a = arrays; a->name != NULL; a++) {
        uintptr_t offset = (uintptr_t)a->data % RADE_WEIGHT_ALIGNMENT;
        if (offset != 0) {
            fprintf(stderr, "%s: %s is %u bytes past a %d byte boundary\n",
                    table_name, a->name, (unsigned)offset, RADE_WEIGHT_ALIGNMENT);
            misaligned++;
        }
        (*total)++;
    }
    return misaligned;
}

int main(void) {
    int total = 0, misaligned = 0;

    misaligned += check("radeenc_arrays", radeenc_arrays, &total);
    misaligned += check("radedec_arrays", radedec_arrays, &total);
    misaligned += check("radeencv2_arrays", radeencv2_arrays, &total);
    misaligned += check("radedecv2_arrays", radedecv2_arrays, &total);
    misaligned += check("radesync_arrays", radesync_arrays, &total);

    if (misaligned != 0) {
        fprintf(stderr, "FAIL: %d of %d weight arrays aren't aligned; "
                        "run script/align_weights.py on the rade_*_data.c files\n",
                misaligned, total);
        return 1;
    }
    printf("PASS: all %d weight arrays are aligned to %d bytes\n", total, RADE_WEIGHT_ALIGNMENT);
    return 0;
}
