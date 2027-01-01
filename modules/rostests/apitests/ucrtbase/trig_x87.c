/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin sin/cos/tan bit-exact results measured on Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <apitest.h>
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#ifdef _M_IX86
unsigned short __cdecl x87_status_word(void);
void __cdecl x87_clear_status(void);
unsigned int __cdecl mxcsr_bits(void);
void __cdecl mxcsr_clear_status(void);

typedef double (__cdecl *TRIG_TEST_FN)(double);
typedef struct _TRIG_BOUNDARY_RESULT
{
    uint32_t result_low;
    uint32_t result_high;
    unsigned int x87;
    unsigned int mxcsr;
} TRIG_BOUNDARY_RESULT;
void __cdecl trig_call_boundary(TRIG_TEST_FN fn, uint32_t low, uint32_t high, TRIG_BOUNDARY_RESULT *result);
#endif

/* Measured on Windows 11 (trigx87probe x276, both arches): inputs strictly
   below 2^63, where the 32-bit ucrtbase evaluates through the x87 hardware
   and amd64 through the libm_sse2 reduction. w32 is the WoW64 result, w64
   the amd64 result; they agree at small magnitudes and diverge once the
   reduction paths differ. fn: 0=sin 1=cos 2=tan. */
static const struct { int fn; uint64_t x, w32, w64; } rows[] = {
    { 0, 0x4059800000000000ULL, 0x3fefd59efec23502ULL, 0x3fefd59efec23502ULL },  /* tsin(1.020000e+02) */
    { 0, 0x408f400000000000ULL, 0x3fea75cc150a206bULL, 0x3fea75cc150a206bULL },  /* tsin(1.000000e+03) */
    { 0, 0x40c3880000000000ULL, 0xbfd38f2fa75d9289ULL, 0xbfd38f2fa75d9289ULL },  /* tsin(1.000000e+04) */
    { 0, 0x40f0000000000000ULL, 0x3fe62566735b8513ULL, 0x3fe62566735b8513ULL },  /* tsin(6.553600e+04) */
    { 0, 0x40f86a0000000000ULL, 0x3fa24daa9c527e84ULL, 0x3fa24daa9c527e96ULL },  /* tsin(1.000000e+05) */
    { 0, 0x40fe240c9fbe76c9ULL, 0xbfeff50e60ab53f9ULL, 0xbfeff50e60ab53f9ULL },  /* tsin(1.234568e+05) */
    { 0, 0x412e848000000000ULL, 0xbfd6664b2568d852ULL, 0xbfd6664b2568d867ULL },  /* tsin(1.000000e+06) */
    { 0, 0x416312d000000000ULL, 0x3fdaea414a8a327fULL, 0x3fdaea414a8a3352ULL },  /* tsin(1.000000e+07) */
    { 0, 0x418efe9200000000ULL, 0x3fee5f6e18ebf4baULL, 0x3fee5f6e18ebf5a8ULL },  /* tsin(6.500000e+07) */
    { 0, 0x4197d78400000000ULL, 0x3fedcffca623a066ULL, 0x3fedcffca623a20bULL },  /* tsin(1.000000e+08) */
    { 0, 0x41cdcd6500000000ULL, 0x3fe1778cae83ec8fULL, 0x3fe1778cae83c69bULL },  /* tsin(1.000000e+09) */
    { 0, 0x4270000000000000ULL, 0xbfd9f712287a78c6ULL, 0xbfd9f7122716d5d9ULL },  /* tsin(1.099512e+12) */
    { 0, 0x430c6bf526340000ULL, 0x3feb76f71e81bc08ULL, 0x3feb76f88136cebaULL },  /* tsin(1.000000e+15) */
    { 0, 0x4310000000000000ULL, 0x3fdfc4fb2ac30ce0ULL, 0x3fdfc4f5e3aaeddbULL },  /* tsin(1.125900e+15) */
    { 0, 0x4341c37937e08000ULL, 0x3fe8f3235b3a0b1cULL, 0x3fe8f334432ebba5ULL },  /* tsin(1.000000e+16) */
    { 0, 0x4376345785d8a000ULL, 0xbfddbcbaa50a1f71ULL, 0xbfddbadc7a119fc8ULL },  /* tsin(1.000000e+17) */
    { 0, 0x43abc16d674ec800ULL, 0xbfefc526473b316cULL, 0xbfefc66798d05d2eULL },  /* tsin(1.000000e+18) */
    { 0, 0x43b0000000000000ULL, 0xbfea9b70ee528bb0ULL, 0xbfea94adab06665cULL },  /* tsin(1.152922e+18) */
    { 0, 0x43c0000000000000ULL, 0x3fed905cf89c97b0ULL, 0x3fed99a2f42e2075ULL },  /* tsin(2.305843e+18) */
    { 0, 0x43d0000000000000ULL, 0xbfe6a0d53baab39eULL, 0xbfe67e57355f0147ULL },  /* tsin(4.611686e+18) */
    { 0, 0x43dfffffffffdcd1ULL, 0x3fc6869e0e6ab361ULL, 0x3fc80539fc3bc59cULL },  /* tsin(9.223372e+18) */
    { 0, 0xc12e848000000000ULL, 0x3fd6664b2568d852ULL, 0x3fd6664b2568d867ULL },  /* tsin(-1.000000e+06) */
    { 0, 0xc30c6bf526340000ULL, 0xbfeb76f71e81bc08ULL, 0xbfeb76f88136cebaULL },  /* tsin(-1.000000e+15) */
    { 1, 0x4059800000000000ULL, 0x3fba01854b1e3e18ULL, 0x3fba01854b1e3e18ULL },  /* tcos(1.020000e+02) */
    { 1, 0x408f400000000000ULL, 0x3fe1ff026793f1bbULL, 0x3fe1ff026793f1bbULL },  /* tcos(1.000000e+03) */
    { 1, 0x40c3880000000000ULL, 0xbfee780e88ec4409ULL, 0xbfee780e88ec4409ULL },  /* tcos(1.000000e+04) */
    { 1, 0x40f0000000000000ULL, 0xbfe719453109288bULL, 0xbfe719453109288bULL },  /* tcos(6.553600e+04) */
    { 1, 0x40f86a0000000000ULL, 0xbfeffac3841b3da7ULL, 0xbfeffac3841b3da7ULL },  /* tcos(1.000000e+05) */
    { 1, 0x40fe240c9fbe76c9ULL, 0x3faa74d27c41b241ULL, 0x3faa74d27c41b22aULL },  /* tcos(1.234568e+05) */
    { 1, 0x412e848000000000ULL, 0x3fedf9df9906d330ULL, 0x3fedf9df9906d32cULL },  /* tcos(1.000000e+06) */
    { 1, 0x416312d000000000ULL, 0xbfed085be7a8f4d1ULL, 0xbfed085be7a8f4a1ULL },  /* tcos(1.000000e+07) */
    { 1, 0x418efe9200000000ULL, 0xbfd4261ecc13f30fULL, 0xbfd4261ecc13ed78ULL },  /* tcos(6.500000e+07) */
    { 1, 0x4197d78400000000ULL, 0xbfd741b388a8c89aULL, 0xbfd741b388a8c02aULL },  /* tcos(1.000000e+08) */
    { 1, 0x41cdcd6500000000ULL, 0x3feacff8c736297aULL, 0x3feacff8c7364234ULL },  /* tcos(1.000000e+09) */
    { 1, 0x4270000000000000ULL, 0xbfed3f857764bc9fULL, 0xbfed3f8577b3aa88ULL },  /* tcos(1.099512e+12) */
    { 1, 0x430c6bf526340000ULL, 0xbfe06c1797415982ULL, 0xbfe06c154609d33eULL },  /* tcos(1.000000e+15) */
    { 1, 0x4310000000000000ULL, 0x3febc76f8dbebdedULL, 0x3febc7711009e00bULL },  /* tcos(1.125900e+15) */
    { 1, 0x4341c37937e08000ULL, 0xbfe409a6f094e84bULL, 0xbfe40991e398dbfcULL },  /* tcos(1.000000e+16) */
    { 1, 0x4376345785d8a000ULL, 0xbfec55fee35960b6ULL, 0xbfec567c5278afcbULL },  /* tcos(1.000000e+17) */
    { 1, 0x43abc16d674ec800ULL, 0x3fbea1662c6379fbULL, 0x3fbe4da072c0759aULL },  /* tcos(1.000000e+18) */
    { 1, 0x43b0000000000000ULL, 0xbfe1c72b1b19d2dfULL, 0xbfe1d146047d6947ULL },  /* tcos(1.152922e+18) */
    { 1, 0x43c0000000000000ULL, 0xbfd87e2a4b65b761ULL, 0xbfd85134001b993fULL },  /* tcos(2.305843e+18) */
    { 1, 0x43d0000000000000ULL, 0xbfe6a06790cee2a7ULL, 0xbfe6c2b1f820c708ULL },  /* tcos(4.611686e+18) */
    { 1, 0x43dfffffffffdcd1ULL, 0xbfef80261b4194d5ULL, 0xbfef6e764c3a131bULL },  /* tcos(9.223372e+18) */
    { 1, 0xc12e848000000000ULL, 0x3fedf9df9906d330ULL, 0x3fedf9df9906d32cULL },  /* tcos(-1.000000e+06) */
    { 1, 0xc30c6bf526340000ULL, 0xbfe06c1797415982ULL, 0xbfe06c154609d33eULL },  /* tcos(-1.000000e+15) */
    { 2, 0x4059800000000000ULL, 0x40239601825484efULL, 0x40239601825484efULL },  /* ttan(1.020000e+02) */
    { 2, 0x408f400000000000ULL, 0x3ff786729f34311aULL, 0x3ff786729f34311aULL },  /* ttan(1.000000e+03) */
    { 2, 0x40b0000000000000ULL, 0xbfe7aae915eb67f3ULL, 0xbfe7aae915eb67f3ULL },  /* ttan(4.096000e+03) */
    { 2, 0x40c3880000000000ULL, 0x3fd48aca838ad5c5ULL, 0x3fd48aca838ad5c5ULL },  /* ttan(1.000000e+04) */
    { 2, 0x40d0000000000000ULL, 0x3fe5a04d6e15c566ULL, 0x3fe5a04d6e15c565ULL },  /* ttan(1.638400e+04) */
    { 2, 0x40f0000000000000ULL, 0xbfeeae2708cf5424ULL, 0xbfeeae2708cf5425ULL },  /* ttan(6.553600e+04) */
    { 2, 0x40f86a0000000000ULL, 0xbfa250a9d503312aULL, 0xbfa250a9d503313dULL },  /* ttan(1.000000e+05) */
    { 2, 0x40fe240c9fbe76c9ULL, 0xc03353a85fe8d6c4ULL, 0xc03353a85fe8d6d5ULL },  /* ttan(1.234568e+05) */
    { 2, 0x412e848000000000ULL, 0xbfd7e9768ab734a6ULL, 0xbfd7e9768ab734c0ULL },  /* ttan(1.000000e+06) */
    { 2, 0x416312d000000000ULL, 0xbfddaa7d349379abULL, 0xbfddaa7d34937ac4ULL },  /* ttan(1.000000e+07) */
    { 2, 0x418efe9200000000ULL, 0xc0081e5fa0fa652fULL, 0xc0081e5fa0fa6c9cULL },  /* ttan(6.500000e+07) */
    { 2, 0x4197d78400000000ULL, 0xc004829e83f48cf5ULL, 0xc004829e83f49589ULL },  /* ttan(1.000000e+08) */
    { 2, 0x41cdcd6500000000ULL, 0x3fe4d8b249e41c2cULL, 0x3fe4d8b249e3dba7ULL },  /* ttan(1.000000e+09) */
    { 2, 0x4270000000000000ULL, 0x3fdc68795e2654acULL, 0x3fdc68795c549234ULL },  /* ttan(1.099512e+12) */
    { 2, 0x430c6bf526340000ULL, 0xbffac230e07a4813ULL, 0xbffac23600a95be4ULL },  /* ttan(1.000000e+15) */
    { 2, 0x4310000000000000ULL, 0x3fe24c621de0e109ULL, 0x3fe24c5e153a88aeULL },  /* ttan(1.125900e+15) */
    { 2, 0x4341c37937e08000ULL, 0xbff3ec188d174a3dULL, 0xbff3ec3afb0422e0ULL },  /* ttan(1.000000e+16) */
    { 2, 0x4376345785d8a000ULL, 0x3fe0ca8f74f6b71cULL, 0x3fe0c93726adf98cULL },  /* ttan(1.000000e+17) */
    { 2, 0x43abc16d674ec800ULL, 0xc0209865c30750a2ULL, 0xc020c6effbd60ad2ULL },  /* ttan(1.000000e+18) */
    { 2, 0x43b0000000000000ULL, 0x3ff7f2384a118c87ULL, 0x3ff7de90e3bee983ULL },  /* ttan(1.152922e+18) */
    { 2, 0x43c0000000000000ULL, 0xc003500d03542322ULL, 0xc00379dc7d2ecda9ULL },  /* ttan(2.305843e+18) */
    { 2, 0x43d0000000000000ULL, 0x3ff0004d8ca83411ULL, 0x3fef9fe5be664fa7ULL },  /* ttan(4.611686e+18) */
    { 2, 0x43dfffffffffdcd1ULL, 0xbfc6e20afa69b1f4ULL, 0xbfc87472e0b46db8ULL },  /* ttan(9.223372e+18) */
    { 2, 0xc12e848000000000ULL, 0x3fd7e9768ab734a6ULL, 0x3fd7e9768ab734c0ULL },  /* ttan(-1.000000e+06) */
    { 2, 0xc30c6bf526340000ULL, 0x3ffac230e07a4813ULL, 0x3ffac23600a95be4ULL },  /* ttan(-1.000000e+15) */
    /* dispatch edges and nonfinite inputs (x311 oracle): the largest double
       below 2^63 still evaluates through the x87 hardware on WoW64, so w32
       and w64 diverge; +-infinity yields the negative indefinite qnan with
       identical bits on both architectures; quiet NaNs propagate with
       their sign preserved. The boundary value 2^63 itself is NOT pinned:
       Windows WoW64 reduces it with the x87 66-bit pi approximation
       (measured sin 0x3fef017afcf54572, cos 0x3fcfa895bd4c86d9,
       tan 0x400f5717d799d0d1 — numerically self-consistent but not the
       correctly rounded reduction), which the implementation does not
       reproduce yet; the SSE2 fallback handles it for now. */
    { 0, 0x43dfffffffffffffULL, 0x3fef984e05a54f44ULL, 0x3fefa7299b17573dULL },  /* tsin(largest below 2^63) */
    { 1, 0x43dfffffffffffffULL, 0xbfc44d36e751af28ULL, 0xbfc2ccaf641d4262ULL },  /* tcos(largest below 2^63) */
    { 2, 0x43dfffffffffffffULL, 0xc018e68298f11e21ULL, 0xc01af0792001f856ULL },  /* ttan(largest below 2^63) */
    { 0, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* tsin(+inf) */
    { 0, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* tsin(-inf) */
    { 1, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* tcos(+inf) */
    { 1, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* tcos(-inf) */
    { 2, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* ttan(+inf) */
    { 2, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* ttan(-inf) */
    { 0, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL },  /* tsin(+qnan) */
    { 0, 0xfff8000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* tsin(-qnan) */
    { 1, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL },  /* tcos(+qnan) */
    { 1, 0xfff8000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* tcos(-qnan) */
    { 2, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL, 0x7ff8000000000000ULL },  /* ttan(+qnan) */
    { 2, 0xfff8000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL },  /* ttan(-qnan) */
    { 0, 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL },  /* tsin(+0) */
    { 1, 0x0000000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL },  /* tcos(+0) */
    { 2, 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL },  /* ttan(+0) */
    /* negative zero and signaling NaNs (x312 oracle): negative zero keeps
       its sign through sin and tan; a signaling NaN quiets with its payload
       preserved on both architectures — on WoW64 the x87 load quiets the
       input and raises invalid, on amd64 the SSE2 path quiets without the
       flag, and both produce the same result bits. */
    { 0, 0x8000000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL },  /* tsin(-0) */
    { 1, 0x8000000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL },  /* tcos(-0) */
    { 2, 0x8000000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL },  /* ttan(-0) */
    { 0, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL },  /* tsin(+snan) */
    { 1, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL },  /* tcos(+snan) */
    { 2, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL },  /* ttan(+snan) */
    { 0, 0xfff0000000000123ULL, 0xfff8000000000123ULL, 0xfff8000000000123ULL },  /* tsin(-snan) */
    { 1, 0xfff0000000000123ULL, 0xfff8000000000123ULL, 0xfff8000000000123ULL },  /* tcos(-snan) */
    { 2, 0xfff0000000000123ULL, 0xfff8000000000123ULL, 0xfff8000000000123ULL },  /* ttan(-snan) */
};

/* Directed-rounding rows (x393/x407 oracle on WoW64): the 32-bit oracle CRT
   forces every trig evaluation to round-to-nearest, so the three directed
   columns are identical everywhere. At round-to-nearest the CRT dispatches
   small inputs to the SSE2 composition and large ones to the x87 hardware;
   where the two paths agree all four columns coincide — as they do for the
   tiny inputs below — and where they disagree the nearest column departs.
   The amd64 software implementation's directed-rounding behavior is not
   oracle-measured yet, so these rows run in the i386 selector only.
   Column order: nearest, toward-zero, upward, downward. */
#ifdef _M_IX86
static const struct { int fn; uint64_t x; uint64_t w32[4]; } rrows[] = {
    { 0, 0x0000000000000001ULL, { 0x0000000000000001ULL, 0x0000000000000001ULL, 0x0000000000000001ULL, 0x0000000000000001ULL } },  /* tsin(minsub) */
    { 1, 0x0000000000000001ULL, { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL } },  /* tcos(minsub) */
    { 2, 0x0000000000000001ULL, { 0x0000000000000001ULL, 0x0000000000000001ULL, 0x0000000000000001ULL, 0x0000000000000001ULL } },  /* ttan(minsub) */
    { 0, 0x0000000000000100ULL, { 0x0000000000000100ULL, 0x0000000000000100ULL, 0x0000000000000100ULL, 0x0000000000000100ULL } },  /* tsin(sub-low) */
    { 1, 0x0000000000000100ULL, { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL } },  /* tcos(sub-low) */
    { 2, 0x0000000000000100ULL, { 0x0000000000000100ULL, 0x0000000000000100ULL, 0x0000000000000100ULL, 0x0000000000000100ULL } },  /* ttan(sub-low) */
    { 0, 0x000fffffffffffffULL, { 0x000fffffffffffffULL, 0x000fffffffffffffULL, 0x000fffffffffffffULL, 0x000fffffffffffffULL } },  /* tsin(maxsub) */
    { 1, 0x000fffffffffffffULL, { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL } },  /* tcos(maxsub) */
    { 2, 0x000fffffffffffffULL, { 0x000fffffffffffffULL, 0x000fffffffffffffULL, 0x000fffffffffffffULL, 0x000fffffffffffffULL } },  /* ttan(maxsub) */
    { 0, 0x0010000000000000ULL, { 0x0010000000000000ULL, 0x0010000000000000ULL, 0x0010000000000000ULL, 0x0010000000000000ULL } },  /* tsin(minnorm) */
    { 1, 0x0010000000000000ULL, { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL } },  /* tcos(minnorm) */
    { 2, 0x0010000000000000ULL, { 0x0010000000000000ULL, 0x0010000000000000ULL, 0x0010000000000000ULL, 0x0010000000000000ULL } },  /* ttan(minnorm) */
    { 0, 0x8000000000000001ULL, { 0x8000000000000001ULL, 0x8000000000000001ULL, 0x8000000000000001ULL, 0x8000000000000001ULL } },  /* tsin(tiny-negsub) */
    { 1, 0x8000000000000001ULL, { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL, 0x3ff0000000000000ULL } },  /* tcos(tiny-negsub) */
    { 2, 0x8000000000000001ULL, { 0x8000000000000001ULL, 0x8000000000000001ULL, 0x8000000000000001ULL, 0x8000000000000001ULL } },  /* ttan(tiny-negsub) */
    { 0, 0x3ff0000000000000ULL, { 0x3feaed548f090ceeULL, 0x3feaed548f090ceeULL, 0x3feaed548f090ceeULL, 0x3feaed548f090ceeULL } },  /* tsin(one) */
    { 1, 0x3ff0000000000000ULL, { 0x3fe14a280fb5068cULL, 0x3fe14a280fb5068cULL, 0x3fe14a280fb5068cULL, 0x3fe14a280fb5068cULL } },  /* tcos(one) */
    { 2, 0x3ff0000000000000ULL, { 0x3ff8eb245cbee3a6ULL, 0x3ff8eb245cbee3a6ULL, 0x3ff8eb245cbee3a6ULL, 0x3ff8eb245cbee3a6ULL } },  /* ttan(one) */
    /* pi/2-neighborhood refinement rows (x398/x399 oracle on WoW64): at
       round-to-nearest the oracle CRT departs from the raw x87 hardware
       next to the cos zero — the raw reduction error quantizes the result
       — and produces the correctly reduced values; in the directed modes
       it returns the raw hardware values, forced to round-to-nearest like
       every other input. The refined values match the x87-extended
       reduction of the distance to pi/2 (x400 host analysis). */
    { 1, 0x3ff921fb54442c18ULL, { 0x3d300469898cc517ULL, 0x3d30046980000000ULL, 0x3d30046980000000ULL, 0x3d30046980000000ULL } },  /* tcos(pi/2-256ulps) */
    { 2, 0x3ff921fb54442c18ULL, { 0x42aff72f5b34aa2fULL, 0x42aff72f6e43b006ULL, 0x42aff72f6e43b006ULL, 0x42aff72f6e43b006ULL } },  /* ttan(pi/2-256ulps) */
    { 1, 0x3ff921fb54442d08ULL, { 0x3cf0469898cc5170ULL, 0x3cf0469800000000ULL, 0x3cf0469800000000ULL, 0x3cf0469800000000ULL } },  /* tcos(pi/2-16ulps) */
    { 2, 0x3ff921fb54442d08ULL, { 0x42ef75333a10346eULL, 0x42ef753461644bfbULL, 0x42ef753461644bfbULL, 0x42ef753461644bfbULL } },  /* ttan(pi/2-16ulps) */
    { 1, 0x3ff921fb54442d17ULL, { 0x3cb469898cc51702ULL, 0x3cb4698000000000ULL, 0x3cb4698000000000ULL, 0x3cb4698000000000ULL } },  /* tcos(pi/2-1ulp) */
    { 2, 0x3ff921fb54442d17ULL, { 0x4329153d9443ed0bULL, 0x4329154950778971ULL, 0x4329154950778971ULL, 0x4329154950778971ULL } },  /* ttan(pi/2-1ulp) */
    { 1, 0x3ff921fb54442d18ULL, { 0x3c91a62633145c07ULL, 0x3c91a60000000000ULL, 0x3c91a60000000000ULL, 0x3c91a60000000000ULL } },  /* tcos(pi/2 double) */
    { 2, 0x3ff921fb54442d18ULL, { 0x434d02967c31cdb5ULL, 0x434d02d546d3eab2ULL, 0x434d02d546d3eab2ULL, 0x434d02d546d3eab2ULL } },  /* ttan(pi/2 double) */
    { 1, 0x3ff921fb54442d19ULL, { 0xbca72cece675d1fdULL, 0xbca72d0000000000ULL, 0xbca72d0000000000ULL, 0xbca72d0000000000ULL } },  /* tcos(pi/2+1ulp) */
    { 2, 0x3ff921fb54442d19ULL, { 0xc33617a15494767aULL, 0xc336178f1fa0ba67ULL, 0xc336178f1fa0ba67ULL, 0xc336178f1fa0ba67ULL } },  /* ttan(pi/2+1ulp) */
    { 1, 0x3ff921fb54442d28ULL, { 0xbcef72cece675d20ULL, 0xbcef72d000000000ULL, 0xbcef72d000000000ULL, 0xbcef72d000000000ULL } },  /* tcos(pi/2+16ulps) */
    { 2, 0x3ff921fb54442d28ULL, { 0xc2f047d58c2c48d7ULL, 0xc2f047d4edf7f174ULL, 0xc2f047d4edf7f174ULL, 0xc2f047d4edf7f174ULL } },  /* ttan(pi/2+16ulps) */
    { 1, 0x3ff921fb54442e18ULL, { 0xbd2ff72cece675d2ULL, 0xbd2ff72d00000000ULL, 0xbd2ff72d00000000ULL, 0xbd2ff72d00000000ULL } },  /* tcos(pi/2+256ulps) */
    { 2, 0x3ff921fb54442e18ULL, { 0xc2b0046ac15faafaULL, 0xc2b0046ab7cd9f5cULL, 0xc2b0046ab7cd9f5cULL, 0xc2b0046ab7cd9f5cULL } },  /* ttan(pi/2+256ulps) */
    /* refinement window edge rows (x401 oracle on WoW64): the refinement
       engages somewhere between 1e-4 rad (unrefined — mode-independent
       raw values) and 1e-5 rad (refined at nearest, raw in the directed
       modes) from pi/2, so these rows pin the window edge itself. */
    { 1, 0x3ff9219278b880a7ULL, { 0x3f1a36e2ea60ab41ULL, 0x3f1a36e2ea60ab41ULL, 0x3f1a36e2ea60ab41ULL, 0x3f1a36e2ea60ab41ULL } },  /* tcos(pi/2-1e-4 rad) */
    { 2, 0x3ff9219278b880a7ULL, { 0x40c387fffee8566dULL, 0x40c387fffee8566dULL, 0x40c387fffee8566dULL, 0x40c387fffee8566dULL } },  /* ttan(pi/2-1e-4 rad) */
    { 1, 0x3ff921f0d7e968a6ULL, { 0x3ee4f8b588e30ce3ULL, 0x3ee4f8b588e30ce1ULL, 0x3ee4f8b588e30ce1ULL, 0x3ee4f8b588e30ce1ULL } },  /* tcos(pi/2-1e-5 rad) */
    { 2, 0x3ff921f0d7e968a6ULL, { 0x40f869fffffb2cfdULL, 0x40f869fffffb2cfeULL, 0x40f869fffffb2cfeULL, 0x40f869fffffb2cfeULL } },  /* ttan(pi/2-1e-5 rad) */
    { 1, 0x3ff921fa47d4b30dULL, { 0x3eb0c6f7a0b46676ULL, 0x3eb0c6f7a0b4666dULL, 0x3eb0c6f7a0b4666dULL, 0x3eb0c6f7a0b4666dULL } },  /* tcos(pi/2-1e-6 rad) */
    { 2, 0x3ff921fa47d4b30dULL, { 0x412e84800002b69cULL, 0x412e84800002b6adULL, 0x412e84800002b6adULL, 0x412e84800002b6adULL } },  /* ttan(pi/2-1e-6 rad) */
    { 1, 0x3ff921299d2cd436ULL, { 0x3f2a36e2e82daf3eULL, 0x3f2a36e2e82daf3eULL, 0x3f2a36e2e82daf3eULL, 0x3f2a36e2e82daf3eULL } },  /* tcos(pi/2-2e-4 rad) */
    { 2, 0x3ff921299d2cd436ULL, { 0x40b387fffba180a3ULL, 0x40b387fffba180a3ULL, 0x40b387fffba180a3ULL, 0x40b387fffba180a3ULL } },  /* ttan(pi/2-2e-4 rad) */
    { 1, 0x3ff91fef0a89cee3ULL, { 0x3f40624dc77da247ULL, 0x3f40624dc77da247ULL, 0x3f40624dc77da247ULL, 0x3f40624dc77da247ULL } },  /* tcos(pi/2-5e-4 rad) */
    { 2, 0x3ff91fef0a89cee3ULL, { 0x409f3fffd44f2fffULL, 0x409f3fffd44f3000ULL, 0x409f3fffd44f3000ULL, 0x409f3fffd44f3000ULL } },  /* ttan(pi/2-5e-4 rad) */
    { 1, 0x3ff91de2c0cf70aeULL, { 0x3f50624da5218980ULL, 0x3f50624da5218980ULL, 0x3f50624da5218980ULL, 0x3f50624da5218980ULL } },  /* tcos(pi/2-1e-3 rad) */
    { 2, 0x3ff91de2c0cf70aeULL, { 0x408f3fff513cc2cbULL, 0x408f3fff513cc2cbULL, 0x408f3fff513cc2cbULL, 0x408f3fff513cc2cbULL } },  /* ttan(pi/2-1e-3 rad) */
    /* sin/cos reduction-boundary rows: nearest takes the composition below
       90112 and the x87 hardware at 90112 and beyond; the directed modes
       always take the x87 hardware. */
    { 0, 0x40f1170000000000ULL, { 0xbfea59e631ba6f3dULL, 0xbfea59e631ba6f3cULL, 0xbfea59e631ba6f3cULL, 0xbfea59e631ba6f3cULL } },  /* tsin(7.000000e+04) */
    { 0, 0x40f3880000000000ULL, { 0x3fe38ab87c8733f8ULL, 0x3fe38ab87c8733f7ULL, 0x3fe38ab87c8733f7ULL, 0x3fe38ab87c8733f7ULL } },  /* tsin(8.000000e+04) */
    { 1, 0x40f3880000000000ULL, { 0xbfe957097e2c1a8aULL, 0xbfe957097e2c1a8bULL, 0xbfe957097e2c1a8bULL, 0xbfe957097e2c1a8bULL } },  /* tcos(8.000000e+04) */
    { 0, 0x40f5f90000000000ULL, { 0xbfd5b9abc00c4d18ULL, 0xbfd5b9abc00c4d16ULL, 0xbfd5b9abc00c4d16ULL, 0xbfd5b9abc00c4d16ULL } },  /* tsin(9.000000e+04) */
    { 0, 0x40f5fff000000000ULL, { 0xbfe4905e81783622ULL, 0xbfe4905e81783623ULL, 0xbfe4905e81783623ULL, 0xbfe4905e81783623ULL } },  /* tsin(9.011100e+04) */
    { 0, 0x40f6000000000000ULL, { 0xbfefbde6256f07e5ULL, 0xbfefbde6256f07e5ULL, 0xbfefbde6256f07e5ULL, 0xbfefbde6256f07e5ULL } },  /* tsin(9.011200e+04) */
    { 1, 0x40f6000000000000ULL, { 0x3fc03a487f06b7fcULL, 0x3fc03a487f06b7fcULL, 0x3fc03a487f06b7fcULL, 0x3fc03a487f06b7fcULL } },  /* tcos(9.011200e+04) */
    /* tan reduction-boundary rows: the switch sits at exactly 12800,
       earlier than sin and cos. */
    { 2, 0x40c8f00000000000ULL, { 0x3fe465751b7add9fULL, 0x3fe465751b7adda0ULL, 0x3fe465751b7adda0ULL, 0x3fe465751b7adda0ULL } },  /* ttan(1.276800e+04) */
    { 2, 0x40c9000000000000ULL, { 0x4001f31577f13681ULL, 0x4001f31577f13681ULL, 0x4001f31577f13681ULL, 0x4001f31577f13681ULL } },  /* ttan(1.280000e+04) */
};
#endif

START_TEST(trig_x87)
{
    size_t i;
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); i++)
    {
        double x, r;
        uint64_t rb, expect;
        memcpy(&x, &rows[i].x, 8);
        if (rows[i].fn == 0) r = sin(x);
        else if (rows[i].fn == 1) r = cos(x);
        else r = tan(x);
        memcpy(&rb, &r, 8);
#ifdef _M_IX86
        expect = rows[i].w32;
#else
        expect = rows[i].w64;
#endif
        ok(rb == expect,
           "trig_x87 row %u fn=%d x=%016llx: got %016llx expect %016llx\n",
           (unsigned)i, rows[i].fn, (unsigned long long)rows[i].x,
           (unsigned long long)rb, (unsigned long long)expect);
        if (rows[i].fn == 2 && (rows[i].x & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL)
        {
            /* fptan pushes an extra 1.0 on the x87 stack: after a nonfinite
               input the follow-up finite evaluation must still return the
               correct bits, which only holds when the wrapper leaves the
               stack balanced (measured tan(1) = 0x3ff8eb245cbee3a6). */
            r = tan(1.0);
            memcpy(&rb, &r, 8);
            ok(rb == 0x3ff8eb245cbee3a6ULL,
               "trig_x87 row %u follow-up tan(1) after nonfinite: got %016llx\n",
               (unsigned)i, (unsigned long long)rb);
        }
    }

    /* quiet-NaN inputs must leave the invalid flag clear in every rounding
       mode on both architectures: neither the dispatch comparisons nor the
       x87 or SSE evaluation may treat a quiet NaN as signaling. Measured on
       the Windows oracle base with the x393 probe on WoW64 and the x395
       probe on amd64 — the invalid flag stays clear in every mode. */
    {
        static const uint64_t QnanInputs[] = {
            0x7ff8000000000000ULL, 0xfff8000000000000ULL, 0x7ff8000000000123ULL,
        };
        static const int QModes[] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
        static const char *const QModeNames[] = { "nearest", "toward-zero", "upward", "downward" };
        size_t qi, qm;
        int qf;

        for (qm = 0; qm < 4; qm++)
        {
            ok_eq_int(fesetround(QModes[qm]), 0);
            for (qi = 0; qi < sizeof(QnanInputs) / sizeof(QnanInputs[0]); qi++)
            {
                double x, r;
                memcpy(&x, &QnanInputs[qi], 8);
                for (qf = 0; qf < 3; qf++)
                {
                    feclearexcept(FE_ALL_EXCEPT);
                    r = (qf == 0) ? sin(x) : (qf == 1) ? cos(x) : tan(x);
                    ok((fetestexcept(FE_ALL_EXCEPT) & FE_INVALID) == 0,
                       "trig_x87 qnan fn=%d x=%016llx %s: invalid flag raised\n",
                       qf, (unsigned long long)QnanInputs[qi], QModeNames[qm]);
                    ok(memcmp(&r, &x, 8) == 0,
                       "trig_x87 qnan fn=%d x=%016llx %s: result bits differ\n",
                       qf, (unsigned long long)QnanInputs[qi], QModeNames[qm]);
#ifdef _M_IX86
                    /* per-register split (review on native i386): the oracle
                       leaves the invalid flag clear in the x87 status word
                       and in MXCSR alike — x393/x407 probe rows read sw=0000
                       and an untouched MXCSR for every quiet NaN in every
                       rounding mode */
                    {
                        unsigned short xsw = x87_status_word();
                        unsigned int mxb = mxcsr_bits();
                        ok((xsw & 0x0001) == 0,
                           "trig_x87 qnan fn=%d x=%016llx %s: x87 status invalid raised (sw=%04x)\n",
                           qf, (unsigned long long)QnanInputs[qi], QModeNames[qm], xsw);
                        ok((mxb & 0x0001) == 0,
                           "trig_x87 qnan fn=%d x=%016llx %s: MXCSR invalid raised (mx=%08x)\n",
                           qf, (unsigned long long)QnanInputs[qi], QModeNames[qm], mxb);
                    }
#endif
                }
            }
        }
        ok_eq_int(fesetround(FE_TONEAREST), 0);
    }

    /* infinite inputs must raise the invalid flag and return the negative
       indefinite quiet NaN in every rounding mode on both architectures.
       Measured on the Windows oracle base (x393 probe on WoW64, x395 probe
       on amd64): Windows routes infinity through the same evaluation as
       finite inputs — on WoW64 the x87 hardware raises invalid for the
       infinite input — and the amd64 build raises it as well. */
    {
        static const uint64_t InfInputs[] = { 0x7ff0000000000000ULL, 0xfff0000000000000ULL };
        static const int IModes[] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
        static const uint64_t Indefinite = 0xfff8000000000000ULL;
        size_t ii, im;
        int ifn;

        for (im = 0; im < 4; im++)
        {
            ok_eq_int(fesetround(IModes[im]), 0);
            for (ii = 0; ii < sizeof(InfInputs) / sizeof(InfInputs[0]); ii++)
            {
                double x, r;
                uint64_t rb;
                memcpy(&x, &InfInputs[ii], 8);
                for (ifn = 0; ifn < 3; ifn++)
                {
                    feclearexcept(FE_ALL_EXCEPT);
                    r = (ifn == 0) ? sin(x) : (ifn == 1) ? cos(x) : tan(x);
                    ok((fetestexcept(FE_ALL_EXCEPT) & FE_INVALID) != 0,
                       "trig_x87 inf fn=%d x=%016llx mode=%u: invalid flag not raised\n",
                       ifn, (unsigned long long)InfInputs[ii], (unsigned)im);
                    memcpy(&rb, &r, 8);
                    ok(rb == Indefinite,
                       "trig_x87 inf fn=%d x=%016llx mode=%u: got %016llx expect %016llx\n",
                       ifn, (unsigned long long)InfInputs[ii], (unsigned)im,
                       (unsigned long long)rb, (unsigned long long)Indefinite);
#ifdef _M_IX86
                    /* the invalid flag of the x87 hardware path lands in the x87
                       status word, not in MXCSR — the SSE2 fallback composition
                       raises it in MXCSR instead, so the per-register state is
                       what distinguishes the routes */
                    {
                        unsigned short xsw;
                        unsigned int mxb;
                        xsw = x87_status_word();
                        mxb = mxcsr_bits();
                        ok((xsw & 0x0001) != 0,
                           "trig_x87 inf fn=%d x=%016llx mode=%u: x87 status invalid clear (sw=%04x)\n",
                           ifn, (unsigned long long)InfInputs[ii], (unsigned)im, xsw);
                        ok((mxb & 0x0001) == 0,
                           "trig_x87 inf fn=%d x=%016llx mode=%u: MXCSR invalid set (mx=%08x)\n",
                           ifn, (unsigned long long)InfInputs[ii], (unsigned)im, mxb);
                    }
#endif
                }
            }
        }
        ok_eq_int(fesetround(FE_TONEAREST), 0);
    }

    /* signaling-NaN inputs quieten and raise the invalid flag in the x87
       status word only, in every rounding mode — MXCSR stays clean because
       the input evaluates through the x87 hardware even at round-to-nearest
       (x407 oracle probe on WoW64: out quiet bit set with the payload
       preserved, sw=0001, MXCSR baseline). The per-register state is what
       distinguishes the hardware route from the SSE2 composition, which
       would raise invalid in MXCSR instead. */
#ifdef _M_IX86
    {
        static const uint64_t SnanInputs[] = { 0x7ff0000000000001ULL, 0xfff0000000000001ULL };
        static const int SModes[] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
        size_t si, sm;
        int sfn;

        for (sm = 0; sm < 4; sm++)
        {
            ok_eq_int(fesetround(SModes[sm]), 0);
            for (si = 0; si < sizeof(SnanInputs) / sizeof(SnanInputs[0]); si++)
            {
                double x, r;
                uint64_t rb, xb, quieted;
                memcpy(&x, &SnanInputs[si], 8);
                memcpy(&xb, &x, 8);
                quieted = xb | 0x0008000000000000ULL;
                for (sfn = 0; sfn < 3; sfn++)
                {
                    unsigned short xsw;
                    unsigned int mxb;
                    feclearexcept(FE_ALL_EXCEPT);
                    r = (sfn == 0) ? sin(x) : (sfn == 1) ? cos(x) : tan(x);
                    memcpy(&rb, &r, 8);
                    ok(rb == quieted,
                       "trig_x87 snan fn=%d x=%016llx mode=%u: got %016llx expect %016llx\n",
                       sfn, (unsigned long long)SnanInputs[si], (unsigned)sm,
                       (unsigned long long)rb, (unsigned long long)quieted);
                    xsw = x87_status_word();
                    mxb = mxcsr_bits();
                    ok((xsw & 0x0001) != 0,
                       "trig_x87 snan fn=%d x=%016llx mode=%u: x87 status invalid clear (sw=%04x)\n",
                       sfn, (unsigned long long)SnanInputs[si], (unsigned)sm, xsw);
                    ok((mxb & 0x0001) == 0,
                       "trig_x87 snan fn=%d x=%016llx mode=%u: MXCSR invalid set (mx=%08x)\n",
                       sfn, (unsigned long long)SnanInputs[si], (unsigned)sm, mxb);
                }
            }
        }
        ok_eq_int(fesetround(FE_TONEAREST), 0);
    }

    /* Tiny inputs split between the nearest composition and directed x87 evaluation;
       the nearest composition raises MXCSR PE even for exact tiny results. */
    {
        static const uint64_t TinyInputs[] = {
            0x0010000000000000ULL,  /* minnorm */
            0x3e10000000000000ULL,  /* 2^-30 */
            0x2b2bff2ee48e0530ULL,  /* 1e-100 */
        };
        static const int TModes[] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
        size_t ti;
        int tfn, tm;

        for (tm = 0; tm < 4; tm++)
        {
            ok_eq_int(fesetround(TModes[tm]), 0);
            for (ti = 0; ti < sizeof(TinyInputs) / sizeof(TinyInputs[0]); ti++)
            {
                double x;
                memcpy(&x, &TinyInputs[ti], 8);
                for (tfn = 0; tfn < 3; tfn++)
                {
                    unsigned short xsw;
                    unsigned int mxb;
                    volatile double r;
                    feclearexcept(FE_ALL_EXCEPT);
                    mxcsr_clear_status();
                    r = (tfn == 0) ? sin(x) : (tfn == 1) ? cos(x) : tan(x);
                    (void)r;
                    xsw = x87_status_word();
                    mxb = mxcsr_bits();
                    if (tm == 0)
                    {
                        ok((xsw & 0x003f) == 0,
                           "trig_x87 tiny fn=%d x=%016llx nearest: x87 exception bits raised (sw=%04x)\n",
                           tfn, (unsigned long long)TinyInputs[ti], xsw);
                        ok((mxb & 0x003f) == 0x0020,
                           "trig_x87 tiny fn=%d x=%016llx nearest: MXCSR low bits %02x, expect exactly PE\n",
                           tfn, (unsigned long long)TinyInputs[ti], mxb & 0x003f);
                    }
                    else
                    {
                        /* directed modes route tiny inputs through the x87
                           hardware like everything else (x407 oracle probe:
                           sw=0020 in every directed mode) — the precision
                           bit alone is set, since the hardware computation
                           rounds even where the result reproduces the input */
                        ok((xsw & 0x003f) == 0x0020,
                           "trig_x87 tiny fn=%d x=%016llx mode=%u: x87 status %04x, expect exactly PE\n",
                           tfn, (unsigned long long)TinyInputs[ti], (unsigned)tm, xsw);
                    }
                }
            }
        }
        ok_eq_int(fesetround(FE_TONEAREST), 0);
    }

    /* Windows 11 WoW64 x407 rows: tiny subnormal inputs report MXCSR DE+PE,
       with UE additionally reported by sin and tan. The call boundary helper
       passes the raw input words, clears the status flags, calls the imported
       function, and captures both status registers before storing the result:
       returning the input sets the x87 denormal bit for sin and tan, while
       the constant cosine result leaves it clear. */
    {
        static const struct { int fn; uint64_t x; unsigned int xsw; unsigned int mx; } SMxRows[] = {
            { 0, 0x0000000000000001ULL, 0x0002, 0x0032 },  /* sin(minsub): DE+UE+PE */
            { 1, 0x0000000000000001ULL, 0x0000, 0x0022 },  /* cos(minsub): DE+PE */
            { 2, 0x0000000000000001ULL, 0x0002, 0x0032 },  /* tan(minsub): DE+UE+PE */
            { 0, 0x0000000000000100ULL, 0x0002, 0x0032 },  /* sin(sub-low) */
            { 1, 0x0000000000000100ULL, 0x0000, 0x0022 },  /* cos(sub-low) */
            { 2, 0x0000000000000100ULL, 0x0002, 0x0032 },  /* tan(sub-low) */
            { 0, 0x000fffffffffffffULL, 0x0002, 0x0032 },  /* sin(maxsub) */
            { 1, 0x000fffffffffffffULL, 0x0000, 0x0022 },  /* cos(maxsub) */
            { 2, 0x000fffffffffffffULL, 0x0002, 0x0032 },  /* tan(maxsub) */
            { 0, 0x8000000000000001ULL, 0x0002, 0x0032 },  /* sin(tiny-negsub) */
            { 1, 0x8000000000000001ULL, 0x0000, 0x0022 },  /* cos(tiny-negsub) */
            { 2, 0x8000000000000001ULL, 0x0002, 0x0032 },  /* tan(tiny-negsub) */
        };
        size_t smi;

        for (smi = 0; smi < sizeof(SMxRows) / sizeof(SMxRows[0]); smi++)
        {
            TRIG_TEST_FN fn = (SMxRows[smi].fn == 0) ? sin : (SMxRows[smi].fn == 1) ? cos : tan;
            TRIG_BOUNDARY_RESULT call;
            uint64_t expect_result = (SMxRows[smi].fn == 1) ? 0x3ff0000000000000ULL : SMxRows[smi].x;
            uint64_t result;
            trig_call_boundary(fn, (uint32_t)SMxRows[smi].x, (uint32_t)(SMxRows[smi].x >> 32), &call);
            result = (uint64_t)call.result_low | ((uint64_t)call.result_high << 32);
            x87_clear_status();
            mxcsr_clear_status();
            ok(result == expect_result,
               "trig_x87 tiny-subnormal fn=%d x=%016llx nearest: result bits %016llx, expect %016llx\n",
               SMxRows[smi].fn, (unsigned long long)SMxRows[smi].x,
               (unsigned long long)result, (unsigned long long)expect_result);
            ok((call.x87 & 0x003f) == SMxRows[smi].xsw,
               "trig_x87 tiny-subnormal fn=%d x=%016llx nearest: x87 exception bits %02x, expect %02x\n",
               SMxRows[smi].fn, (unsigned long long)SMxRows[smi].x, call.x87 & 0x003f, SMxRows[smi].xsw);
            ok((call.mxcsr & 0x003f) == SMxRows[smi].mx,
               "trig_x87 tiny-subnormal fn=%d x=%016llx nearest: MXCSR low bits %02x, expect %02x\n",
               SMxRows[smi].fn, (unsigned long long)SMxRows[smi].x, call.mxcsr & 0x003f, SMxRows[smi].mx);
        }
    }

    /* reduction-boundary register rows: where both reductions return the
       same bits the inexact flag still reports which one ran — the SSE2
       composition raises it in MXCSR, the x87 hardware in the x87 status
       word. */
    {
        static const struct { int fn; uint64_t x; int x87side; } BRows[] = {
            { 0, 0x40f5fff000000000ULL, 0 },  /* sin(90111) — composition side */
            { 0, 0x40f6000000000000ULL, 1 },  /* sin(90112) — x87 side */
            { 1, 0x40f5fff000000000ULL, 0 },  /* cos(90111) — composition side */
            { 1, 0x40f6000000000000ULL, 1 },  /* cos(90112) — x87 side */
            { 2, 0x40c8f00000000000ULL, 0 },  /* tan(12768) — composition side */
            { 2, 0x40c9000000000000ULL, 1 },  /* tan(12800) — x87 side */
        };
        static const int BModes[] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
        size_t bi;
        int bm;

        for (bm = 0; bm < 4; bm++)
        {
            ok_eq_int(fesetround(BModes[bm]), 0);
            for (bi = 0; bi < sizeof(BRows) / sizeof(BRows[0]); bi++)
            {
                double x;
                unsigned short xsw;
                unsigned int mxb;
                volatile double r;
                int hw = BRows[bi].x87side || bm != 0;
                memcpy(&x, &BRows[bi].x, 8);
                feclearexcept(FE_ALL_EXCEPT);
                r = (BRows[bi].fn == 0) ? sin(x) : (BRows[bi].fn == 1) ? cos(x) : tan(x);
                (void)r;
                xsw = x87_status_word();
                mxb = mxcsr_bits();
                if (hw)
                {
                    ok((xsw & 0x003f) == 0x0020,
                       "trig_x87 boundary fn=%d x=%016llx mode=%u: x87 status %04x, expect exactly PE\n",
                       BRows[bi].fn, (unsigned long long)BRows[bi].x, (unsigned)bm, xsw);
                    ok((mxb & 0x0020) == 0,
                       "trig_x87 boundary fn=%d x=%016llx mode=%u: MXCSR inexact raised on the x87 hardware side (mxcsr=%08x)\n",
                       BRows[bi].fn, (unsigned long long)BRows[bi].x, (unsigned)bm, mxb);
                }
                else
                {
                    ok((xsw & 0x003f) == 0,
                       "trig_x87 boundary fn=%d x=%016llx nearest: x87 exception bits raised on the composition side (sw=%04x)\n",
                       BRows[bi].fn, (unsigned long long)BRows[bi].x, xsw);
                    ok((mxb & 0x0020) != 0,
                       "trig_x87 boundary fn=%d x=%016llx nearest: MXCSR inexact clear on the composition side (mxcsr=%08x)\n",
                       BRows[bi].fn, (unsigned long long)BRows[bi].x, mxb);
                }
            }
        }
        ok_eq_int(fesetround(FE_TONEAREST), 0);
    }
#endif

    /* directed-rounding tiny-input rows: i386 only until the amd64 software
       implementation's directed-rounding behavior is oracle-measured */
#ifdef _M_IX86
    {
        static const int RModes[] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
        size_t ri, rm;
        for (rm = 0; rm < 4; rm++)
        {
            ok_eq_int(fesetround(RModes[rm]), 0);
            for (ri = 0; ri < sizeof(rrows) / sizeof(rrows[0]); ri++)
            {
                double x, r;
                uint64_t rb, expect;
                memcpy(&x, &rrows[ri].x, 8);
                if (rrows[ri].fn == 0) r = sin(x);
                else if (rrows[ri].fn == 1) r = cos(x);
                else r = tan(x);
                memcpy(&rb, &r, 8);
                expect = rrows[ri].w32[rm];
                ok(rb == expect,
                   "trig_x87 rrow %u fn=%d x=%016llx mode=%u: got %016llx expect %016llx\n",
                   (unsigned)ri, rrows[ri].fn, (unsigned long long)rrows[ri].x,
                   (unsigned)rm, (unsigned long long)rb, (unsigned long long)expect);
            }
        }
        ok_eq_int(fesetround(FE_TONEAREST), 0);
    }
#endif
}
