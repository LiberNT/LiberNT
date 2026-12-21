/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forward wrapped ActiveX interface calls on LoongArch64
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static_assert(sizeof(void *) == 8);

extern "C" const unsigned LntWebWrapThunkStride = 16;

asm(".text\n"
    ".p2align 4\n"
    ".globl LntWebWrapThunks\n"
    "LntWebWrapThunks:\n"
    ".set lnt_index, 0\n"
    ".rept 100\n"
    "ld.d $a0, $a0, 8\n"
    "ld.d $t0, $a0, 0\n"
    "ld.d $t0, $t0, (8 * lnt_index)\n"
    "jr $t0\n"
    ".set lnt_index, lnt_index + 1\n"
    ".endr\n");
