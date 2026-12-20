/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forwarding thunks of wrapped ActiveX interfaces
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../lntwebp.h"

/* A vtable slot holds a {code, TOC} descriptor, so the table the wrapper indexes is one of descriptors */
extern "C" const unsigned LntWebWrapThunkStride = 8;

asm(".text\n"
    ".p2align 2\n"
    "..LntWebWrapThunks:\n"
    ".set lnt_index, 0\n"
    ".rept 100\n"
    "lwz 3, 4(3)\n"
    "lwz 11, 0(3)\n"
    "lwz 11, (4 * lnt_index)(11)\n"
    "lwz 0, 0(11)\n"
    "lwz 2, 4(11)\n"
    "mtctr 0\n"
    "bctr\n"
    ".set lnt_index, lnt_index + 1\n"
    ".endr\n"
    ".globl LntWebWrapThunks\n"
    "LntWebWrapThunks:\n"
    ".set lnt_index, 0\n"
    ".rept 100\n"
    ".long ..LntWebWrapThunks + 28 * lnt_index\n"
    ".long .toc\n"
    ".set lnt_index, lnt_index + 1\n"
    ".endr\n");
