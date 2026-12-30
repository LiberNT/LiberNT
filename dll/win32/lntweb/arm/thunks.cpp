/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forwarding thunks of wrapped ActiveX interfaces
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../lntwebp.h"

extern "C" const unsigned LntWebWrapThunkStride = 16;

asm(".text\n"
    ".syntax unified\n"
    ".thumb\n"
    ".p2align 4\n"
    ".globl LntWebWrapThunks\n"
    ".thumb_func\n"
    "LntWebWrapThunks:\n"
    ".set lnt_index, 0\n"
    ".rept 100\n"
    ".p2align 4\n"
    "ldr r0, [r0, #4]\n"
    "ldr r12, [r0]\n"
    "ldr.w pc, [r12, #(4 * lnt_index)]\n"
    ".set lnt_index, lnt_index + 1\n"
    ".endr\n");
