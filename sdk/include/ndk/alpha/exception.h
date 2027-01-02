/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <xdk/alpha/ketypes.h>

typedef struct ALPHA_ALIGN16 _KUSER_EXCEPTION_STACK
{
    CONTEXT Context;
    EXCEPTION_RECORD ExceptionRecord;
    uint64_t Reserved;
} KUSER_EXCEPTION_STACK, *PKUSER_EXCEPTION_STACK;

ALPHA_STATIC_ASSERT(sizeof(KUSER_EXCEPTION_STACK) == 720 &&
                    offsetof(KUSER_EXCEPTION_STACK, Context) == 0 &&
                    offsetof(KUSER_EXCEPTION_STACK, ExceptionRecord) == 560,
                    "Alpha64 user exception stack layout");
