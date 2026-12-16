/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forwarding thunks of wrapped ActiveX interfaces
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "../lntwebp.h"

extern "C" const unsigned LntWebWrapThunkStride = 32;

asm(".text\n"
    ".p2align 5\n"
    ".globl _LntWebWrapThunks\n"
    "_LntWebWrapThunks:\n"
    ".set lnt_index, 0\n"
    ".rept 100\n"
    ".p2align 5\n"
    "movl 4(%esp), %eax\n"
    "movl 4(%eax), %eax\n"
    "movl %eax, 4(%esp)\n"
    "movl (%eax), %eax\n"
    "jmpl *(4 * lnt_index)(%eax)\n"
    ".set lnt_index, lnt_index + 1\n"
    ".endr\n");
