/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Lazy SSE4.1 feature detection for the x64 CRT math routines
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#ifndef CRT_AMD64_SSE41CHECK_H
#define CRT_AMD64_SSE41CHECK_H

/* 0 = not determined yet, 1 = SSE4.1 present, -1 = absent.
 * The first check runs CPUID leaf 1; SSE4.1 is ECX bit 19.
 * The write is idempotent, so the benign cross-thread race stores
 * the same value and needs no locking. */
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

static int __crt_sse41_state;

static int __crt_have_sse41(void)
{
    int state = __crt_sse41_state;
    if (state == 0)
    {
#if defined(_MSC_VER) && !defined(__clang__)
        int cpuid[4];
        __cpuid(cpuid, 1);
        state = ((unsigned int)cpuid[2] & (1u << 19)) ? 1 : -1;
#else
        unsigned int eax, ebx, ecx, edx;
        __asm__ volatile("cpuid"
                         : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                         : "a"(1));
        state = (ecx & (1u << 19)) ? 1 : -1;
#endif
        __crt_sse41_state = state;
    }
    return state > 0;
}

#endif /* CRT_AMD64_SSE41CHECK_H */
