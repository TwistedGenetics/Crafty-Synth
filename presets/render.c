/* SPDX-License-Identifier: GPL-3.0-only
 * Renders patches with the engine for presets/make_library.py: render NOTE ON_BLOCKS OFF_BLOCKS < patches (128 B each)
 * > mono float audio, 128 frames a block. Copyright (C) 2026 Jamie (TwistedGenetics). */
#include <stdio.h>
#include <stdlib.h>
#include "cr_inst.h"
int main(int c, char **v)
{
    static cr_inst_t in;
    cr_patch_t p;
    int note = atoi(v[1]), on = atoi(v[2]), off = atoi(v[3]), i, k;
    float lr[256], m[128];
    if (c < 4) return 2;
    while (fread(&p, 1, sizeof p, stdin) == sizeof p) {
        if (cr_patch_check(&p)) { fprintf(stderr, "bad patch\n"); return 1; }
        cr_inst_init(&in);
        cr_inst_use(&in, &p);
        for (i = 0; i < on + off; i++) {
            if (i == 4) cr_inst_note(&in, (uint32_t)note, 105);
            if (i == on) cr_inst_note(&in, (uint32_t)note, 0);
            cr_inst_transport(&in, i * 128 / 44100.0 * 172 / 60, 172.f, 1);
            cr_inst_render(&in, lr, 128);
            for (k = 0; k < 128; k++) m[k] = 0.5f * (lr[2 * k] + lr[2 * k + 1]);
            fwrite(m, sizeof m, 1, stdout);
        }
    }
    return 0;
}
