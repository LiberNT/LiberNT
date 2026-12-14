/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forwarding thunks of wrapped ActiveX interfaces
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "../lntwebp.h"

extern "C" const unsigned LntWebWrapThunkStride = 16;

asm(".text\n"
    ".p2align 4\n"
    ".globl LntWebWrapThunks\n"
    "LntWebWrapThunks:\n"
    ".set lnt_index, 0\n"
    ".rept 100\n"
    ".p2align 4\n"
    ".option push\n"
    ".option norvc\n"
    "ld a0, 8(a0)\n"
    "ld t0, 0(a0)\n"
    "ld t0, (8 * lnt_index)(t0)\n"
    "jr t0\n"
    ".option pop\n"
    ".set lnt_index, lnt_index + 1\n"
    ".endr\n");
