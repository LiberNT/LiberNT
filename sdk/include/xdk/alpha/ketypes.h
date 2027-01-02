/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define CONTEXT_ALPHA 0x00020000u
#define CONTEXT_CONTROL (CONTEXT_ALPHA | 1u)
#define CONTEXT_FLOATING_POINT (CONTEXT_ALPHA | 2u)
#define CONTEXT_INTEGER (CONTEXT_ALPHA | 4u)
#define CONTEXT_FULL (CONTEXT_ALPHA | 7u)
#define CONTEXT_ALL CONTEXT_FULL
#ifdef __cplusplus
#define ALPHA_STATIC_ASSERT static_assert
#define ALPHA_ALIGNOF alignof
#else
#define ALPHA_STATIC_ASSERT _Static_assert
#define ALPHA_ALIGNOF _Alignof
#endif
#if defined(_MSC_VER)
#define ALPHA_ALIGN16 __declspec(align(16))
#else
#define ALPHA_ALIGN16 __attribute__((aligned(16)))
#endif

/* Register payload/offsets match the archived 1999 SDK. Psr is an OSF-PAL
 * status in this native port; matching layout does not establish NT PAL ABI. */
typedef struct ALPHA_ALIGN16 _CONTEXT
{
    union {
        uint64_t F[32];
        struct {
            uint64_t FltF0,FltF1,FltF2,FltF3,FltF4,FltF5,FltF6,FltF7;
            uint64_t FltF8,FltF9,FltF10,FltF11,FltF12,FltF13,FltF14,FltF15;
            uint64_t FltF16,FltF17,FltF18,FltF19,FltF20,FltF21,FltF22,FltF23;
            uint64_t FltF24,FltF25,FltF26,FltF27,FltF28,FltF29,FltF30,FltF31;
        };
    };
    union {
        uint64_t R[32];
        struct {
            uint64_t IntV0,IntT0,IntT1,IntT2,IntT3,IntT4,IntT5,IntT6,IntT7;
            uint64_t IntS0,IntS1,IntS2,IntS3,IntS4,IntS5,IntFp;
            uint64_t IntA0,IntA1,IntA2,IntA3,IntA4,IntA5;
            uint64_t IntT8,IntT9,IntT10,IntT11,IntRa,IntT12,IntAt,IntGp,IntSp,IntZero;
        };
    };
    uint64_t Fpcr, SoftFpcr, Fir;
    uint32_t Psr, ContextFlags, Fill[4];
} CONTEXT, *PCONTEXT;
ALPHA_STATIC_ASSERT(sizeof(CONTEXT)==560 && ALPHA_ALIGNOF(CONTEXT)==16, "Alpha context size/alignment");
ALPHA_STATIC_ASSERT(offsetof(CONTEXT, IntV0)==256 && offsetof(CONTEXT,Fpcr)==512 &&
               offsetof(CONTEXT,Fir)==528 && offsetof(CONTEXT,Psr)==536 &&
               offsetof(CONTEXT,ContextFlags)==540, "SDK Alpha context offsets");
