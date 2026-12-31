/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The vector intrinsics of the compiler, or only their types on a host that is not x86
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#if defined(__x86_64__)
#include_next <immintrin.h>
#else
/* The amd64 sources of the kernel, checked on another host: the vector types of the headers, without their instructions */
typedef long long __m64 __attribute__((__vector_size__(8)));
typedef float __m128 __attribute__((__vector_size__(16)));
typedef double __m128d __attribute__((__vector_size__(16)));
typedef long long __m128i __attribute__((__vector_size__(16)));
#ifdef __cplusplus
extern "C" {
#endif
/* A test that reaches one of these defines it */
void _fxsave64(void *Buffer);
void _fxrstor64(void *Buffer);
void _xsave64(void *Buffer, unsigned long long Mask);
void _xsaveopt64(void *Buffer, unsigned long long Mask);
void _xsaves64(void *Buffer, unsigned long long Mask);
void _xrstor64(void *Buffer, unsigned long long Mask);
void _xrstors64(void *Buffer, unsigned long long Mask);
unsigned int _mm_getcsr(void);
void _mm_setcsr(unsigned int Value);
#ifdef __cplusplus
}
#endif
/* An instruction of the amd64 sources stops the test here instead of running */
#define __volatile__(...) ("brk #0xf0e")
#endif
