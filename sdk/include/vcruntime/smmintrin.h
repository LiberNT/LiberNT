/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Intrinsics for the SSE4.1 rounding instructions
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once
#ifndef _INCLUDED_SMM
#define _INCLUDED_SMM

#include "intrin_target.h"

#if _VCRT_USE_CLANG_X86_INTRINSICS
#include_next <smmintrin.h>
#elif _VCRT_ARM64_CODEGEN
#else

#include <tmmintrin.h>

#define _MM_FROUND_TO_NEAREST_INT 0x00
#define _MM_FROUND_TO_NEG_INF     0x01
#define _MM_FROUND_TO_POS_INF     0x02
#define _MM_FROUND_TO_ZERO        0x03
#define _MM_FROUND_CUR_DIRECTION  0x04

#define _MM_FROUND_RAISE_EXC      0x00
#define _MM_FROUND_NO_EXC         0x08

#define _MM_FROUND_NINT           (_MM_FROUND_TO_NEAREST_INT | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_FLOOR          (_MM_FROUND_TO_NEG_INF | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_CEIL           (_MM_FROUND_TO_POS_INF | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_TRUNC          (_MM_FROUND_TO_ZERO | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_RINT           (_MM_FROUND_CUR_DIRECTION | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_NEARBYINT      (_MM_FROUND_CUR_DIRECTION | _MM_FROUND_NO_EXC)

#ifdef __cplusplus
extern "C" {
#endif

extern __m128d __cdecl _mm_round_pd(__m128d val, const int iRoundMode);
extern __m128d __cdecl _mm_round_sd(__m128d dst, __m128d val, const int iRoundMode);
extern __m128 __cdecl _mm_round_ps(__m128 val, const int iRoundMode);
extern __m128 __cdecl _mm_round_ss(__m128 dst, __m128 val, const int iRoundMode);

#if defined(_MSC_VER) && !defined(__clang__)

#pragma intrinsic(_mm_round_pd)
#pragma intrinsic(_mm_round_sd)
#pragma intrinsic(_mm_round_ps)
#pragma intrinsic(_mm_round_ss)

#else

#define _mm_round_pd(V, M) \
    ((__m128d)__builtin_ia32_roundpd((__v2df)(__m128d)(V), (int)(M)))
#define _mm_round_sd(D, V, M) \
    ((__m128d)__builtin_ia32_roundsd((__v2df)(__m128d)(D), (__v2df)(__m128d)(V), (int)(M)))
#define _mm_round_ps(V, M) \
    ((__m128)__builtin_ia32_roundps((__v4sf)(__m128)(V), (int)(M)))
#define _mm_round_ss(D, V, M) \
    ((__m128)__builtin_ia32_roundss((__v4sf)(__m128)(D), (__v4sf)(__m128)(V), (int)(M)))

#endif

#define _mm_ceil_pd(V)       _mm_round_pd((V), _MM_FROUND_CEIL)
#define _mm_ceil_sd(D, V)    _mm_round_sd((D), (V), _MM_FROUND_CEIL)
#define _mm_floor_pd(V)      _mm_round_pd((V), _MM_FROUND_FLOOR)
#define _mm_floor_sd(D, V)   _mm_round_sd((D), (V), _MM_FROUND_FLOOR)
#define _mm_ceil_ps(V)       _mm_round_ps((V), _MM_FROUND_CEIL)
#define _mm_ceil_ss(D, V)    _mm_round_ss((D), (V), _MM_FROUND_CEIL)
#define _mm_floor_ps(V)      _mm_round_ps((V), _MM_FROUND_FLOOR)
#define _mm_floor_ss(D, V)   _mm_round_ss((D), (V), _MM_FROUND_FLOOR)

#ifdef __cplusplus
}
#endif

#endif
#endif
