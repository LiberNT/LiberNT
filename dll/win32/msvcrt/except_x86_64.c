/*
 * msvcrt C++ exception handling
 *
 * Copyright 2011 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#if defined(__x86_64__) && !defined(__arm64ec__)

#include <stdarg.h>
#include <intrin.h>
#include <xmmintrin.h>
#include <emmintrin.h>
#include <smmintrin.h>
#include "include/fpieee.h"
#define longjmp ms_longjmp  /* avoid prototype mismatch */
#include <setjmp.h>
#undef longjmp

#include "ntstatus.h"
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "msvcrt.h"
#include "wine/exception.h"
#include "excpt.h"
#include "wine/debug.h"

#include "cppexcept.h"

WINE_DEFAULT_DEBUG_CHANNEL(seh);

static ULONG fpieee_get_mxcsr( void )
{
    return (ULONG)_mm_getcsr();
}

static void fpieee_set_mxcsr( ULONG value )
{
    _mm_setcsr(value);
}

static __m128 fpieee_fp32_vector32( ULONG bits )
{
    return _mm_castsi128_ps(_mm_cvtsi32_si128((int)bits));
}

static __m128 fpieee_fp32_vector64( ULONG64 bits )
{
    return _mm_castsi128_ps(_mm_cvtsi64_si128((long long)bits));
}

static __m128d fpieee_fp64_vector( ULONG64 bits )
{
    return _mm_castsi128_pd(_mm_cvtsi64_si128((long long)bits));
}

static ULONG fpieee_fp32_low32( __m128 value )
{
    return (ULONG)_mm_cvtsi128_si32(_mm_castps_si128(value));
}

static ULONG64 fpieee_fp32_low64( __m128 value )
{
    return (ULONG64)_mm_cvtsi128_si64(_mm_castps_si128(value));
}

static ULONG64 fpieee_fp64_low64( __m128d value )
{
    return (ULONG64)_mm_cvtsi128_si64(_mm_castpd_si128(value));
}

#if defined(__clang__)
#define FPIEEE_SSE41_TARGET __attribute__((target("sse4.1")))
#else
#define FPIEEE_SSE41_TARGET
#endif

typedef struct
{
    ULONG64 low;
    ULONG64 high;
} FP64_PRODUCT128;

static FP64_PRODUCT128 multiply_u64_wide( ULONG64 left, ULONG64 right )
{
    FP64_PRODUCT128 product;

#if defined(_MSC_VER)
    product.low = (ULONG64)_umul128((unsigned long long)left, (unsigned long long)right,
                                    (unsigned long long *)&product.high);
#else
    unsigned __int128 value = (unsigned __int128)left * right;

    product.low = (ULONG64)value;
    product.high = (ULONG64)(value >> 64);
#endif
    return product;
}

static ULONG64 shift_product128_low( FP64_PRODUCT128 product, unsigned shift )
{
    if (!shift)
        return product.low;
    if (shift < 64)
        return (product.low >> shift) | (product.high << (64 - shift));
    if (shift == 64)
        return product.high;
    return product.high >> (shift - 64);
}

extern void *call_exc_handler( void *handler, ULONG_PTR frame, UINT flags );
__ASM_GLOBAL_FUNC( call_exc_handler,
                   "subq $0x28,%rsp\n\t"
                   __ASM_CFI(".cfi_adjust_cfa_offset 0x28\n\t")
                   __ASM_SEH(".seh_stackalloc 0x28\n\t")
                   __ASM_SEH(".seh_endprologue\n\t")
                   "movq %rcx, 0x0(%rsp)\n\t"
                   "movl %r8d, 0x8(%rsp)\n\t"
                   "movq %rdx, 0x10(%rsp)\n\t"
                   "callq *%rcx\n\t"
                   "addq $0x28,%rsp\n\t"
                   __ASM_CFI(".cfi_adjust_cfa_offset -0x28\n\t")
                   "ret" )


/*******************************************************************
 *		call_catch_handler
 */
void *call_catch_handler( EXCEPTION_RECORD *rec )
{
    ULONG_PTR frame = rec->ExceptionInformation[1];
    void *handler = (void *)rec->ExceptionInformation[5];

    TRACE( "calling %p frame %Ix\n", handler, frame );
    return call_exc_handler( handler, frame, 0x100 );
}


/*******************************************************************
 *		call_unwind_handler
 */
void *call_unwind_handler( void *handler, ULONG_PTR frame, DISPATCHER_CONTEXT *dispatch )
{
    TRACE( "calling %p frame %Ix\n", handler, frame );
    return call_exc_handler( handler, frame, 0x100 );
}


/*******************************************************************
 *		get_exception_pc
 */
ULONG_PTR get_exception_pc( DISPATCHER_CONTEXT *dispatch )
{
    return dispatch->ControlPc;
}


#ifndef __LIBERNT__
/*******************************************************************
 *		longjmp (MSVCRT.@)
 */
#ifndef __WINE_PE_BUILD
void __cdecl longjmp( _JUMP_BUFFER *jmp, int retval )
{
    EXCEPTION_RECORD rec;

    if (!retval) retval = 1;
    if (jmp->Frame)
    {
        rec.ExceptionCode = STATUS_LONGJUMP;
        rec.ExceptionFlags = 0;
        rec.ExceptionRecord = NULL;
        rec.ExceptionAddress = NULL;
        rec.NumberParameters = 1;
        rec.ExceptionInformation[0] = (DWORD_PTR)jmp;
        RtlUnwind( (void *)jmp->Frame, (void *)jmp->Rip, &rec, IntToPtr(retval) );
    }
    __wine_longjmp( (__wine_jmp_buf *)jmp, retval );
}
#endif
#endif // __LIBERNT__

/*******************************************************************
 *		_local_unwind (MSVCRT.@)
 */
void __cdecl _local_unwind( void *frame, void *target )
{
    RtlUnwind( frame, target, NULL, 0 );
}

#define FPIEEE_RECORD64_SIZE 112
#define FPIEEE_XSTATE_AVX 2

#define FPIEEE_OPERAND1_OFFSET 16
#define FPIEEE_OPERAND2_OFFSET 48
#define FPIEEE_RESULT_OFFSET 80

typedef union
{
    ULONG64 bits;
    double value;
} FP64_BITS;

typedef union DECLSPEC_ALIGN(16) _FPIEEE_RECORD64_BYTES
{
    ULONG64 Alignment;
    unsigned char Bytes[FPIEEE_RECORD64_SIZE];
} FPIEEE_RECORD64_BYTES;

static void write_record32( unsigned char *record, ULONG offset, ULONG value )
{
    memcpy(record + offset, &value, sizeof(value));
}

static void write_record64( unsigned char *record, ULONG offset, ULONG64 value )
{
    memcpy(record + offset, &value, sizeof(value));
}

static ULONG read_record32( const unsigned char *record, ULONG offset )
{
    ULONG value;

    memcpy(&value, record + offset, sizeof(value));
    return value;
}

static void write_fpieee_value( unsigned char *record, ULONG offset, ULONG64 bits,
                                BOOL valid, ULONG format )
{
    write_record64(record, offset, bits);
    write_record32(record, offset + 16, (valid ? 1 : 0) | (format << 1));
}

static ULONG fpieee_status_flags( ULONG mxcsr )
{
    return ((mxcsr & 0x0020) ? 1 : 0) |
           ((mxcsr & 0x0010) ? 2 : 0) |
           ((mxcsr & 0x0008) ? 4 : 0) |
           ((mxcsr & 0x0004) ? 8 : 0) |
           ((mxcsr & 0x0001) ? 16 : 0);
}

static ULONG fpieee_enable_flags( ULONG mxcsr )
{
    return ((mxcsr & 0x1000) ? 0 : 1) |
           ((mxcsr & 0x0800) ? 0 : 2) |
           ((mxcsr & 0x0400) ? 0 : 4) |
           ((mxcsr & 0x0200) ? 0 : 8) |
           ((mxcsr & 0x0080) ? 0 : 16);
}

static ULONG fpieee_x87_enable_flags( USHORT control )
{
    return ((control & 0x0020) ? 0 : 1) |
           ((control & 0x0010) ? 0 : 2) |
           ((control & 0x0008) ? 0 : 4) |
           ((control & 0x0004) ? 0 : 8) |
           ((control & 0x0001) ? 0 : 16);
}

static unsigned highest_bit64( ULONG64 value )
{
    unsigned bit = 0;

    while (value >>= 1)
        bit++;
    return bit;
}

static void decompose_fp64( ULONG64 bits, ULONG64 *significand, int *exponent );

static ULONG64 multiply_result( ULONG64 left_bits, ULONG64 right_bits, ULONG rounding,
                                int exponent_reduction )
{
    const ULONG64 significand_mask = (1ULL << 52) - 1;
    ULONG64 left_significand;
    ULONG64 right_significand;
    int left_exponent;
    int right_exponent;
    ULONG sign = ((left_bits ^ right_bits) >> 63) & 1;
    FP64_PRODUCT128 product;
    ULONG64 remainder;
    unsigned highest;
    int unbiased_exponent;
    int shift;
    ULONG64 significand;
    ULONG64 halfway;
    BOOL round_up = FALSE;

    decompose_fp64(left_bits, &left_significand, &left_exponent);
    decompose_fp64(right_bits, &right_significand, &right_exponent);
    product = multiply_u64_wide(left_significand, right_significand);

    if (product.high)
        highest = 64 + highest_bit64(product.high);
    else
        highest = highest_bit64(product.low);

    unbiased_exponent = left_exponent + right_exponent + (int)highest - 104 -
                        exponent_reduction;
    shift = (int)highest - 52;
    significand = shift_product128_low(product, shift);
    remainder = product.low & ((1ULL << shift) - 1);
    halfway = 1ULL << (shift - 1);

    if (rounding == _FpRoundNearest)
        round_up = remainder > halfway || (remainder == halfway && (significand & 1));
    else if (rounding == _FpRoundMinusInfinity)
        round_up = sign && remainder != 0;
    else if (rounding == _FpRoundPlusInfinity)
        round_up = !sign && remainder != 0;

    if (round_up)
        significand++;
    if (significand == (1ULL << 53))
    {
        significand >>= 1;
        unbiased_exponent++;
    }

    return ((ULONG64)sign << 63) |
           ((ULONG64)(unbiased_exponent + 1023) << 52) |
           (significand & significand_mask);
}

static void decompose_fp64( ULONG64 bits, ULONG64 *significand, int *exponent )
{
    const ULONG64 significand_mask = (1ULL << 52) - 1;
    ULONG64 fraction = bits & significand_mask;
    ULONG field = (bits >> 52) & 0x7ff;

    if (field == 0)
    {
        unsigned highest = highest_bit64(fraction);

        *significand = fraction << (52 - highest);
        *exponent = (int)highest - 1074;
    }
    else
    {
        *significand = (1ULL << 52) | fraction;
        *exponent = (int)field - 1023;
    }
}

static ULONG64 add_result( ULONG64 left_bits, ULONG64 right_bits, ULONG rounding,
                           int exponent_reduction )
{
    ULONG64 left_significand;
    ULONG64 right_significand;
    ULONG64 ordered_significand;
    ULONG64 whole;
    ULONG64 integer_part;
    ULONG64 remainder;
    ULONG64 significand;
    ULONG sign = (left_bits >> 63) & 1;
    int left_exponent;
    int right_exponent;
    int ordered_exponent;
    int result_exponent;
    int diff;
    BOOL round_up = FALSE;
    BOOL round_direction = (rounding == _FpRoundMinusInfinity && sign) ||
                           (rounding == _FpRoundPlusInfinity && !sign);

    decompose_fp64(left_bits, &left_significand, &left_exponent);
    decompose_fp64(right_bits, &right_significand, &right_exponent);
    if (left_exponent < right_exponent)
    {
        ordered_significand = left_significand;
        ordered_exponent = left_exponent;
        left_significand = right_significand;
        left_exponent = right_exponent;
        right_significand = ordered_significand;
        right_exponent = ordered_exponent;
    }

    diff = left_exponent - right_exponent;
    if (diff == 0)
    {
        integer_part = right_significand;
        remainder = 0;
    }
    else if (diff < 53)
    {
        integer_part = right_significand >> diff;
        remainder = right_significand & ((1ULL << diff) - 1);
    }
    else
    {
        integer_part = 0;
        remainder = right_significand;
    }
    whole = left_significand + integer_part;

    if (whole < (1ULL << 53))
    {
        int fraction_compare = -1;

        result_exponent = left_exponent;
        significand = whole;
        if (remainder != 0 && diff > 0 && diff < 54)
        {
            ULONG64 halfway = 1ULL << (diff - 1);

            fraction_compare = remainder > halfway ? 1 : remainder == halfway ? 0 : -1;
        }
        if (rounding == _FpRoundNearest)
            round_up = fraction_compare > 0 || (fraction_compare == 0 && (significand & 1));
        else if (round_direction)
            round_up = remainder != 0;
        if (round_up)
            significand++;
        if (significand == (1ULL << 53))
        {
            significand >>= 1;
            result_exponent++;
        }
    }
    else
    {
        ULONG64 low_bit;

        result_exponent = left_exponent + 1;
        significand = whole >> 1;
        low_bit = whole & 1;
        if (rounding == _FpRoundNearest)
            round_up = low_bit && (remainder != 0 || (significand & 1));
        else if (round_direction)
            round_up = (low_bit || remainder != 0);
        if (round_up)
            significand++;
        if (significand == (1ULL << 53))
        {
            significand >>= 1;
            result_exponent++;
        }
    }

    result_exponent -= exponent_reduction;
    return ((ULONG64)sign << 63) |
           ((ULONG64)(result_exponent + 1023) << 52) |
           (significand & ((1ULL << 52) - 1));
}

static ULONG64 divide_result( ULONG64 left_bits, ULONG64 right_bits, ULONG rounding,
                              int exponent_reduction )
{
    ULONG64 left_significand;
    ULONG64 right_significand;
    ULONG64 numerator;
    ULONG64 significand;
    ULONG64 remainder;
    ULONG sign = ((left_bits ^ right_bits) >> 63) & 1;
    int left_exponent;
    int right_exponent;
    int result_exponent;
    int bit;
    BOOL round_up = FALSE;
    BOOL round_direction = (rounding == _FpRoundMinusInfinity && sign) ||
                           (rounding == _FpRoundPlusInfinity && !sign);

    decompose_fp64(left_bits, &left_significand, &left_exponent);
    decompose_fp64(right_bits, &right_significand, &right_exponent);
    numerator = left_significand;
    result_exponent = left_exponent - right_exponent;
    if (numerator < right_significand)
    {
        numerator <<= 1;
        result_exponent--;
    }

    significand = 1ULL << 52;
    remainder = numerator - right_significand;
    for (bit = 51; bit >= 0; bit--)
    {
        remainder <<= 1;
        if (remainder >= right_significand)
        {
            remainder -= right_significand;
            significand |= 1ULL << bit;
        }
    }

    if (rounding == _FpRoundNearest)
    {
        ULONG64 twice_remainder = remainder << 1;

        round_up = twice_remainder > right_significand ||
                   (twice_remainder == right_significand && (significand & 1));
    }
    else if (round_direction)
    {
        round_up = remainder != 0;
    }
    if (round_up)
        significand++;
    if (significand == (1ULL << 53))
    {
        significand >>= 1;
        result_exponent++;
    }

    result_exponent -= exponent_reduction;
    return ((ULONG64)sign << 63) |
           ((ULONG64)(result_exponent + 1023) << 52) |
           (significand & ((1ULL << 52) - 1));
}

static void decompose_fp32( ULONG bits, ULONG *significand, int *exponent )
{
    const ULONG significand_mask = (1UL << 23) - 1;
    ULONG fraction = bits & significand_mask;
    ULONG field = (bits >> 23) & 0xff;

    if (field == 0)
    {
        unsigned highest = highest_bit64(fraction);

        *significand = fraction << (23 - highest);
        *exponent = (int)highest - 149;
    }
    else
    {
        *significand = (1UL << 23) | fraction;
        *exponent = (int)field - 127;
    }
}

static ULONG multiply_single_result( ULONG64 left_bits, ULONG64 right_bits, ULONG rounding,
                                     int exponent_reduction )
{
    const ULONG significand_mask = (1UL << 23) - 1;
    ULONG left_significand;
    ULONG right_significand;
    int left_exponent;
    int right_exponent;
    ULONG sign = ((((ULONG)left_bits) ^ ((ULONG)right_bits)) >> 31) & 1;
    ULONG64 product;
    ULONG64 remainder;
    unsigned highest;
    int unbiased_exponent;
    int shift;
    ULONG64 significand;
    ULONG64 halfway;
    BOOL round_up = FALSE;

    decompose_fp32((ULONG)left_bits, &left_significand, &left_exponent);
    decompose_fp32((ULONG)right_bits, &right_significand, &right_exponent);
    product = (ULONG64)left_significand * right_significand;
    highest = highest_bit64(product);

    unbiased_exponent = left_exponent + right_exponent + (int)highest - 46 -
                        exponent_reduction;
    shift = (int)highest - 23;
    significand = product >> shift;
    remainder = product - (significand << shift);
    halfway = 1ULL << (shift - 1);

    if (rounding == _FpRoundNearest)
        round_up = remainder > halfway || (remainder == halfway && (significand & 1));
    else if (rounding == _FpRoundMinusInfinity)
        round_up = sign && remainder != 0;
    else if (rounding == _FpRoundPlusInfinity)
        round_up = !sign && remainder != 0;

    if (round_up)
        significand++;
    if (significand == (1ULL << 24))
    {
        significand >>= 1;
        unbiased_exponent++;
    }

    return (sign << 31) |
           ((ULONG)(unbiased_exponent + 127) << 23) |
           ((ULONG)significand & significand_mask);
}

static ULONG add_single_result( ULONG64 left_bits, ULONG64 right_bits, ULONG rounding,
                                int exponent_reduction )
{
    ULONG left_significand;
    ULONG right_significand;
    ULONG ordered_significand;
    ULONG64 whole;
    ULONG integer_part;
    ULONG remainder;
    ULONG significand;
    ULONG sign = (((ULONG)left_bits) >> 31) & 1;
    int left_exponent;
    int right_exponent;
    int ordered_exponent;
    int result_exponent;
    int diff;
    BOOL round_up = FALSE;
    BOOL round_direction = (rounding == _FpRoundMinusInfinity && sign) ||
                           (rounding == _FpRoundPlusInfinity && !sign);

    decompose_fp32((ULONG)left_bits, &left_significand, &left_exponent);
    decompose_fp32((ULONG)right_bits, &right_significand, &right_exponent);
    if (left_exponent < right_exponent)
    {
        ordered_significand = left_significand;
        ordered_exponent = left_exponent;
        left_significand = right_significand;
        left_exponent = right_exponent;
        right_significand = ordered_significand;
        right_exponent = ordered_exponent;
    }

    diff = left_exponent - right_exponent;
    if (diff == 0)
    {
        integer_part = right_significand;
        remainder = 0;
    }
    else if (diff < 24)
    {
        integer_part = right_significand >> diff;
        remainder = right_significand & ((1UL << diff) - 1);
    }
    else
    {
        integer_part = 0;
        remainder = right_significand;
    }
    whole = left_significand + integer_part;

    if (whole < (1ULL << 24))
    {
        int fraction_compare = -1;

        result_exponent = left_exponent;
        significand = (ULONG)whole;
        if (remainder != 0 && diff > 0 && diff < 25)
        {
            ULONG halfway = 1UL << (diff - 1);

            fraction_compare = remainder > halfway ? 1 : remainder == halfway ? 0 : -1;
        }
        if (rounding == _FpRoundNearest)
            round_up = fraction_compare > 0 || (fraction_compare == 0 && (significand & 1));
        else if (round_direction)
            round_up = remainder != 0;
        if (round_up)
            significand++;
        if (significand == (1UL << 24))
        {
            significand >>= 1;
            result_exponent++;
        }
    }
    else
    {
        ULONG64 low_bit;

        result_exponent = left_exponent + 1;
        significand = (ULONG)(whole >> 1);
        low_bit = whole & 1;
        if (rounding == _FpRoundNearest)
            round_up = low_bit && (remainder != 0 || (significand & 1));
        else if (round_direction)
            round_up = (low_bit || remainder != 0);
        if (round_up)
            significand++;
        if (significand == (1UL << 24))
        {
            significand >>= 1;
            result_exponent++;
        }
    }

    result_exponent -= exponent_reduction;
    return (sign << 31) |
           ((ULONG)(result_exponent + 127) << 23) |
           (significand & ((1UL << 23) - 1));
}

static ULONG divide_single_result( ULONG64 left_bits, ULONG64 right_bits, ULONG rounding,
                                   int exponent_reduction )
{
    ULONG left_significand;
    ULONG right_significand;
    ULONG numerator;
    ULONG significand;
    ULONG remainder;
    ULONG sign = ((((ULONG)left_bits) ^ ((ULONG)right_bits)) >> 31) & 1;
    int left_exponent;
    int right_exponent;
    int result_exponent;
    int bit;
    BOOL round_up = FALSE;
    BOOL round_direction = (rounding == _FpRoundMinusInfinity && sign) ||
                           (rounding == _FpRoundPlusInfinity && !sign);

    decompose_fp32((ULONG)left_bits, &left_significand, &left_exponent);
    decompose_fp32((ULONG)right_bits, &right_significand, &right_exponent);
    numerator = left_significand;
    result_exponent = left_exponent - right_exponent;
    if (numerator < right_significand)
    {
        numerator <<= 1;
        result_exponent--;
    }

    significand = 1UL << 23;
    remainder = numerator - right_significand;
    for (bit = 22; bit >= 0; bit--)
    {
        remainder <<= 1;
        if (remainder >= right_significand)
        {
            remainder -= right_significand;
            significand |= 1UL << bit;
        }
    }

    if (rounding == _FpRoundNearest)
    {
        ULONG twice_remainder = remainder << 1;

        round_up = twice_remainder > right_significand ||
                   (twice_remainder == right_significand && (significand & 1));
    }
    else if (round_direction)
    {
        round_up = remainder != 0;
    }
    if (round_up)
        significand++;
    if (significand == (1UL << 24))
    {
        significand >>= 1;
        result_exponent++;
    }

    result_exponent -= exponent_reduction;
    return (sign << 31) |
           ((ULONG)(result_exponent + 127) << 23) |
           (significand & ((1UL << 23) - 1));
}

static ULONG64 evaluate_addsub_result( ULONG64 left_bits, ULONG64 right_bits, BOOL add )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128d left = fpieee_fp64_vector(left_bits);
    __m128d right = fpieee_fp64_vector(right_bits);
    __m128d result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (add)
        result = _mm_add_sd(left, right);
    else
        result = _mm_sub_sd(left, right);
    fpieee_set_mxcsr(saved_mxcsr);
    return fpieee_fp64_low64(result);
}

static ULONG64 evaluate_addsub_single_result( ULONG64 left_bits, ULONG64 right_bits, BOOL add )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128 left = fpieee_fp32_vector64(left_bits);
    __m128 right = fpieee_fp32_vector32((ULONG)right_bits);
    __m128 result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (add)
        result = _mm_add_ss(left, right);
    else
        result = _mm_sub_ss(left, right);
    fpieee_set_mxcsr(saved_mxcsr);
    return fpieee_fp32_low32(result);
}

static ULONG scale_single_exact_result( ULONG result_bits, ULONG exponent_shift )
{
    ULONG sign = (result_bits >> 31) & 1;
    ULONG significand;
    int exponent;

    if (!(result_bits & 0x7fffffff))
        return result_bits;

    decompose_fp32(result_bits, &significand, &exponent);
    exponent += (int)exponent_shift;
    return (sign << 31) |
           ((ULONG)(exponent + 127) << 23) |
           (significand & ((1UL << 23) - 1));
}

static ULONG addsub_single_underflow_result( ULONG64 left_bits, ULONG64 right_bits,
                                             BOOL add, ULONG rounding )
{
    ULONG64 effective_right = add ? right_bits : (right_bits ^ (1ULL << 31));

    if (!((left_bits ^ effective_right) & (1ULL << 31)))
        return add_single_result(left_bits, effective_right, rounding, -192);

    return scale_single_exact_result((ULONG)evaluate_addsub_single_result(left_bits, right_bits, add),
                                     192);
}

static ULONG64 scale_double_exact_result( ULONG64 result_bits, ULONG exponent_shift )
{
    ULONG64 sign = (result_bits >> 63) & 1;
    ULONG64 significand;
    int exponent;

    if (!(result_bits & 0x7fffffffffffffffULL))
        return result_bits;

    decompose_fp64(result_bits, &significand, &exponent);
    exponent += (int)exponent_shift;
    return (sign << 63) |
           ((ULONG64)(exponent + 1023) << 52) |
           (significand & ((1ULL << 52) - 1));
}

static ULONG64 addsub_double_underflow_result( ULONG64 left_bits, ULONG64 right_bits,
                                               BOOL add, ULONG rounding )
{
    ULONG64 effective_right = add ? right_bits : (right_bits ^ (1ULL << 63));

    if (!((left_bits ^ effective_right) & (1ULL << 63)))
        return add_result(left_bits, effective_right, rounding, -1536);

    return scale_double_exact_result(evaluate_addsub_result(left_bits, right_bits, add),
                                     1536);
}

static ULONG64 evaluate_muldiv_single_result( ULONG64 left_bits, ULONG64 right_bits, BOOL multiply )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128 left = fpieee_fp32_vector64(left_bits);
    __m128 right = fpieee_fp32_vector32((ULONG)right_bits);
    __m128 result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (multiply)
        result = _mm_mul_ss(left, right);
    else
        result = _mm_div_ss(left, right);
    fpieee_set_mxcsr(saved_mxcsr);
    return fpieee_fp32_low32(result);
}

static ULONG64 evaluate_sqrt_single_result( ULONG64 operand_bits )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128 operand = fpieee_fp32_vector32((ULONG)operand_bits);
    __m128 result;

    fpieee_set_mxcsr(masked_mxcsr);
    result = _mm_sqrt_ss(operand);
    fpieee_set_mxcsr(saved_mxcsr);
    return fpieee_fp32_low32(result);
}

static ULONG64 evaluate_sqrt_result( ULONG64 operand_bits )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128d operand = fpieee_fp64_vector(operand_bits);
    __m128d result;

    fpieee_set_mxcsr(masked_mxcsr);
    result = _mm_sqrt_sd(operand, operand);
    fpieee_set_mxcsr(saved_mxcsr);
    return fpieee_fp64_low64(result);
}

static ULONG64 evaluate_convert_result( ULONG64 operand_bits, BOOL truncate )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128d operand = fpieee_fp64_vector(operand_bits);
    ULONG result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (truncate)
        result = (ULONG)_mm_cvttsd_si32(operand);
    else
        result = (ULONG)_mm_cvtsd_si32(operand);
    fpieee_set_mxcsr(saved_mxcsr);
    return result;
}

static long long evaluate_convert_result64( ULONG64 operand_bits, BOOL truncate )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128d operand = fpieee_fp64_vector(operand_bits);
    long long result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (truncate)
        result = _mm_cvttsd_si64(operand);
    else
        result = _mm_cvtsd_si64(operand);
    fpieee_set_mxcsr(saved_mxcsr);
    return result;
}

static BOOL convert_result_outside_i32( ULONG64 operand_bits, BOOL truncate )
{
    long long result = evaluate_convert_result64(operand_bits, truncate);

    return result < -2147483647LL - 1 || result > 2147483647LL;
}

static ULONG64 evaluate_convert_single_result( ULONG operand_bits, BOOL truncate )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = saved_mxcsr | 0x1f80;
    __m128 operand = fpieee_fp32_vector32(operand_bits);
    ULONG result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (truncate)
        result = (ULONG)_mm_cvttss_si32(operand);
    else
        result = (ULONG)_mm_cvtss_si32(operand);
    fpieee_set_mxcsr(saved_mxcsr);
    return result;
}

static ULONG64 evaluate_double_to_single_result( ULONG64 operand_bits,
                                                  ULONG64 destination_bits,
                                                  ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG after_mxcsr;
    __m128 destination = fpieee_fp32_vector64(destination_bits);
    __m128d operand = fpieee_fp64_vector(operand_bits);
    __m128 result;

    fpieee_set_mxcsr(masked_mxcsr);
    result = _mm_cvtsd_ss(destination, operand);
    after_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = after_mxcsr & 0x3f;
    return fpieee_fp32_low64(result);
}

static ULONG evaluate_convert_to_single_result( ULONG64 integer_bits, ULONG *exception_flags )
{
    ULONG input = (ULONG)integer_bits;
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG after_mxcsr;
    __m128 result;

    fpieee_set_mxcsr(masked_mxcsr);
    result = _mm_cvtsi32_ss(_mm_setzero_ps(), (int)input);
    after_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = after_mxcsr & 0x3f;
    return fpieee_fp32_low32(result);
}

static BOOL evaluate_cmp_invalid( ULONG predicate, BOOL left_nan, BOOL right_nan,
                                  BOOL left_signaling, BOOL right_signaling )
{
    if (left_signaling || right_signaling)
        return TRUE;
    return (left_nan || right_nan) &&
           ((0x99996666U >> (predicate & 31)) & 1);
}

static BOOL evaluate_cmp_relation( ULONG predicate, BOOL unordered, BOOL equal,
                                   BOOL less, BOOL greater )
{
    switch (predicate & 31)
    {
    case 0:
    case 16:
        return equal;
    case 1:
    case 17:
        return less;
    case 2:
    case 18:
        return less || equal;
    case 3:
    case 19:
        return unordered;
    case 4:
    case 20:
        return unordered || !equal;
    case 5:
    case 21:
        return unordered || !less;
    case 6:
    case 22:
        return unordered || !(less || equal);
    case 7:
    case 23:
        return !unordered;
    case 8:
    case 24:
        return unordered || equal;
    case 9:
    case 25:
        return unordered || less;
    case 10:
    case 26:
        return unordered || less || equal;
    case 11:
    case 27:
        return FALSE;
    case 12:
    case 28:
        return !unordered && !equal;
    case 13:
    case 29:
        return greater || equal;
    case 14:
    case 30:
        return greater;
    default:
        return TRUE;
    }
}

static BOOL evaluate_cmp_relation_single( ULONG predicate, ULONG64 left_bits, ULONG64 right_bits )
{
    ULONG left32 = (ULONG)left_bits;
    ULONG right32 = (ULONG)right_bits;
    BOOL left_nan = (left32 & 0x7f800000U) == 0x7f800000U && (left32 & 0x007fffffU) != 0;
    BOOL right_nan = (right32 & 0x7f800000U) == 0x7f800000U && (right32 & 0x007fffffU) != 0;
    BOOL unordered = left_nan || right_nan;
    float left;
    float right;

    memcpy(&left, &left32, sizeof(left));
    memcpy(&right, &right32, sizeof(right));
    return evaluate_cmp_relation(predicate, unordered,
                                 !unordered && left == right,
                                 !unordered && left < right,
                                 !unordered && left > right);
}

static BOOL evaluate_cmp_relation_double( ULONG predicate, ULONG64 left_bits, ULONG64 right_bits )
{
    BOOL left_nan = (left_bits & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
                    (left_bits & 0x000fffffffffffffULL) != 0;
    BOOL right_nan = (right_bits & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
                     (right_bits & 0x000fffffffffffffULL) != 0;
    BOOL unordered = left_nan || right_nan;
    double left;
    double right;

    memcpy(&left, &left_bits, sizeof(left));
    memcpy(&right, &right_bits, sizeof(right));
    return evaluate_cmp_relation(predicate, unordered,
                                 !unordered && left == right,
                                 !unordered && left < right,
                                 !unordered && left > right);
}

static BOOL cmp_packed_single_legacy_quiet_invalid( ULONG predicate, const unsigned char *left,
                                                    const unsigned char *right,
                                                    const ULONG *lane_flags, ULONG lane_count )
{
    BOOL spurious_invalid = FALSE;
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;
        ULONG left32;
        ULONG right32;
        BOOL left_nan;
        BOOL right_nan;
        BOOL left_signaling;
        BOOL right_signaling;

        if (!(lane_flags[lane] & 16))
            continue;
        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        left32 = (ULONG)left_lane;
        right32 = (ULONG)right_lane;
        left_nan = (left32 & 0x7f800000U) == 0x7f800000U && (left32 & 0x007fffffU) != 0;
        right_nan = (right32 & 0x7f800000U) == 0x7f800000U && (right32 & 0x007fffffU) != 0;
        left_signaling = left_nan && !(left32 & 0x00400000U);
        right_signaling = right_nan && !(right32 & 0x00400000U);
        if (evaluate_cmp_invalid(predicate & 7, left_nan, right_nan,
                                 left_signaling, right_signaling))
            return FALSE;
        spurious_invalid = TRUE;
    }
    return spurious_invalid;
}

static BOOL cmp_packed_double_legacy_quiet_invalid( ULONG predicate, const unsigned char *left,
                                                    const unsigned char *right,
                                                    const ULONG *lane_flags, ULONG lane_count )
{
    BOOL spurious_invalid = FALSE;
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;
        BOOL left_nan;
        BOOL right_nan;
        BOOL left_signaling;
        BOOL right_signaling;

        if (!(lane_flags[lane] & 16))
            continue;
        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        left_nan = (left_lane & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
                   (left_lane & 0x000fffffffffffffULL) != 0;
        right_nan = (right_lane & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
                    (right_lane & 0x000fffffffffffffULL) != 0;
        left_signaling = left_nan && !(left_lane & 0x0008000000000000ULL);
        right_signaling = right_nan && !(right_lane & 0x0008000000000000ULL);
        if (evaluate_cmp_invalid(predicate & 7, left_nan, right_nan,
                                 left_signaling, right_signaling))
            return FALSE;
        spurious_invalid = TRUE;
    }
    return spurious_invalid;
}

static void evaluate_cmp_packed_single_exact_result( ULONG predicate, const unsigned char *left,
                                                     const unsigned char *right,
                                                     unsigned char *result, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;
        ULONG result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        result_lane = evaluate_cmp_relation_single(predicate, left_lane, right_lane) ?
                      0xffffffffU : 0;
        memcpy(result + lane * sizeof(ULONG), &result_lane, sizeof(result_lane));
    }
}

static void evaluate_cmp_packed_double_exact_result( ULONG predicate, const unsigned char *left,
                                                     const unsigned char *right,
                                                     unsigned char *result, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;
        ULONG64 result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        result_lane = evaluate_cmp_relation_double(predicate, left_lane, right_lane) ?
                      0xffffffffffffffffULL : 0;
        memcpy(result + lane * sizeof(ULONG64), &result_lane, sizeof(result_lane));
    }
}

static ULONG evaluate_cmp_single_lane( ULONG predicate, ULONG64 left_bits, ULONG64 right_bits,
                                       ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG evaluated_mxcsr;
    __m128 left = fpieee_fp32_vector32((ULONG)left_bits);
    __m128 right = fpieee_fp32_vector32((ULONG)right_bits);
    __m128 result;

    if (predicate > 7)
    {
        ULONG left32 = (ULONG)left_bits;
        ULONG right32 = (ULONG)right_bits;
        BOOL left_nan = (left32 & 0x7f800000U) == 0x7f800000U && (left32 & 0x007fffffU) != 0;
        BOOL right_nan = (right32 & 0x7f800000U) == 0x7f800000U && (right32 & 0x007fffffU) != 0;
        BOOL left_signaling = left_nan && !(left32 & 0x00400000U);
        BOOL right_signaling = right_nan && !(right32 & 0x00400000U);
        BOOL invalid = evaluate_cmp_invalid(predicate, left_nan, right_nan,
                                            left_signaling, right_signaling);

        *exception_flags = fpieee_status_flags(invalid ? 1 : 0);
        return 0xffffffffU;
    }

    fpieee_set_mxcsr(masked_mxcsr);
    switch (predicate)
    {
    case 0:
        result = _mm_cmpeq_ss(left, right);
        break;
    case 1:
        result = _mm_cmplt_ss(left, right);
        break;
    case 2:
        result = _mm_cmple_ss(left, right);
        break;
    case 3:
        result = _mm_cmpunord_ss(left, right);
        break;
    case 4:
        result = _mm_cmpneq_ss(left, right);
        break;
    case 5:
        result = _mm_cmpnlt_ss(left, right);
        break;
    case 6:
        result = _mm_cmpnle_ss(left, right);
        break;
    default:
        result = _mm_cmpord_ss(left, right);
        break;
    }
    evaluated_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(evaluated_mxcsr);
    return fpieee_fp32_low32(result);
}

static ULONG64 evaluate_cmp_double_lane( ULONG predicate, ULONG64 left_bits, ULONG64 right_bits,
                                         ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG evaluated_mxcsr;
    __m128d left = fpieee_fp64_vector(left_bits);
    __m128d right = fpieee_fp64_vector(right_bits);
    __m128d result;

    if (predicate > 7)
    {
        BOOL left_nan = (left_bits & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
                        (left_bits & 0x000fffffffffffffULL) != 0;
        BOOL right_nan = (right_bits & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
                         (right_bits & 0x000fffffffffffffULL) != 0;
        BOOL left_signaling = left_nan && !(left_bits & 0x0008000000000000ULL);
        BOOL right_signaling = right_nan && !(right_bits & 0x0008000000000000ULL);
        BOOL invalid = evaluate_cmp_invalid(predicate, left_nan, right_nan,
                                            left_signaling, right_signaling);

        *exception_flags = fpieee_status_flags(invalid ? 1 : 0);
        return 0xffffffffffffffffULL;
    }

    fpieee_set_mxcsr(masked_mxcsr);
    switch (predicate)
    {
    case 0:
        result = _mm_cmpeq_sd(left, right);
        break;
    case 1:
        result = _mm_cmplt_sd(left, right);
        break;
    case 2:
        result = _mm_cmple_sd(left, right);
        break;
    case 3:
        result = _mm_cmpunord_sd(left, right);
        break;
    case 4:
        result = _mm_cmpneq_sd(left, right);
        break;
    case 5:
        result = _mm_cmpnlt_sd(left, right);
        break;
    case 6:
        result = _mm_cmpnle_sd(left, right);
        break;
    default:
        result = _mm_cmpord_sd(left, right);
        break;
    }
    evaluated_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(evaluated_mxcsr);
    return fpieee_fp64_low64(result);
}

static void evaluate_cmp_packed_single_result( ULONG predicate, const unsigned char *left,
                                               const unsigned char *right, unsigned char *result,
                                               ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;
        ULONG lane_flags = 0;
        ULONG result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        result_lane = evaluate_cmp_single_lane(predicate, left_lane, right_lane, &lane_flags);
        memcpy(result + lane * sizeof(ULONG), &result_lane, sizeof(result_lane));
    }
}

static void collect_cmp_packed_single_lane_flags( ULONG predicate, const unsigned char *left,
                                                  const unsigned char *right, ULONG *lane_flags,
                                                  ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;

        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        evaluate_cmp_single_lane(predicate, left_lane, right_lane, &lane_flags[lane]);
    }
}

static ULONG select_cmp_packed_single_lane( ULONG predicate, const unsigned char *left,
                                            const unsigned char *right, ULONG cause_flags,
                                            ULONG lane_count )
{
    ULONG lane_flags[8];
    ULONG lane;

    collect_cmp_packed_single_lane_flags(predicate, left, right, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static void evaluate_cmp_packed_double_result( ULONG predicate, const unsigned char *left,
                                               const unsigned char *right, unsigned char *result,
                                               ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;
        ULONG lane_flags = 0;
        ULONG64 result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        result_lane = evaluate_cmp_double_lane(predicate, left_lane, right_lane, &lane_flags);
        memcpy(result + lane * sizeof(ULONG64), &result_lane, sizeof(result_lane));
    }
}

static void collect_cmp_packed_double_lane_flags( ULONG predicate, const unsigned char *left,
                                                  const unsigned char *right, ULONG *lane_flags,
                                                  ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        evaluate_cmp_double_lane(predicate, left_lane, right_lane, &lane_flags[lane]);
    }
}

static ULONG select_cmp_packed_double_lane( ULONG predicate, const unsigned char *left,
                                            const unsigned char *right, ULONG cause_flags,
                                            ULONG lane_count )
{
    ULONG lane_flags[4];
    ULONG lane;

    collect_cmp_packed_double_lane_flags(predicate, left, right, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static ULONG evaluate_packed_single_lane( ULONG operation, ULONG64 left_bits, ULONG64 right_bits,
                                          ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG evaluated_mxcsr;
    __m128 left = fpieee_fp32_vector64(left_bits);
    __m128 right = fpieee_fp32_vector32((ULONG)right_bits);
    __m128 result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (operation == _FpCodeSquareRoot)
        result = _mm_sqrt_ss(right);
    else if (operation == _FpCodeAdd)
        result = _mm_add_ss(left, right);
    else if (operation == _FpCodeSubtract)
        result = _mm_sub_ss(left, right);
    else if (operation == _FpCodeMultiply)
        result = _mm_mul_ss(left, right);
    else if (operation == _FpCodeFmin)
        result = _mm_min_ss(left, right);
    else if (operation == _FpCodeFmax)
        result = _mm_max_ss(left, right);
    else
        result = _mm_div_ss(left, right);
    evaluated_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(evaluated_mxcsr);
    {
        ULONG result_lane = fpieee_fp32_low32(result);

        if (operation != _FpCodeFmin && operation != _FpCodeFmax &&
            (result_lane & 0x7f800000U) == 0 && (result_lane & 0x007fffffU) != 0)
            *exception_flags |= 2;
        return result_lane;
    }
}

static void evaluate_packed_single_result( ULONG operation, const unsigned char *left,
                                           const unsigned char *right, unsigned char *result,
                                           ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;
        ULONG lane_flags = 0;
        ULONG result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        result_lane = evaluate_packed_single_lane(operation, left_lane, right_lane, &lane_flags);
        memcpy(result + lane * sizeof(ULONG), &result_lane, sizeof(result_lane));
    }
}

static void collect_packed_single_lane_flags( ULONG operation, const unsigned char *left,
                                               const unsigned char *right, ULONG *lane_flags,
                                               ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;

        lane_flags[lane] = 0;
        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        evaluate_packed_single_lane(operation, left_lane, right_lane, &lane_flags[lane]);
    }
}

static ULONG select_packed_single_lane( ULONG operation, const unsigned char *left,
                                        const unsigned char *right, ULONG cause_flags,
                                        ULONG lane_count )
{
    ULONG lane_flags[8];
    ULONG lane;

    collect_packed_single_lane_flags(operation, left, right, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static ULONG64 evaluate_packed_double_lane( ULONG operation, ULONG64 left_bits, ULONG64 right_bits,
                                            ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG evaluated_mxcsr;
    __m128d left = fpieee_fp64_vector(left_bits);
    __m128d right = fpieee_fp64_vector(right_bits);
    __m128d result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (operation == _FpCodeSquareRoot)
        result = _mm_sqrt_sd(right, right);
    else if (operation == _FpCodeAdd)
        result = _mm_add_sd(left, right);
    else if (operation == _FpCodeSubtract)
        result = _mm_sub_sd(left, right);
    else if (operation == _FpCodeMultiply)
        result = _mm_mul_sd(left, right);
    else if (operation == _FpCodeFmin)
        result = _mm_min_sd(left, right);
    else if (operation == _FpCodeFmax)
        result = _mm_max_sd(left, right);
    else
        result = _mm_div_sd(left, right);
    evaluated_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(evaluated_mxcsr);
    {
        ULONG64 result_lane = fpieee_fp64_low64(result);

        if (operation != _FpCodeFmin && operation != _FpCodeFmax &&
            (result_lane & 0x7ff0000000000000ULL) == 0 && (result_lane & 0x000fffffffffffffULL) != 0)
            *exception_flags |= 2;
        return result_lane;
    }
}

static void evaluate_packed_double_result( ULONG operation, const unsigned char *left,
                                           const unsigned char *right, unsigned char *result,
                                           ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;
        ULONG lane_flags = 0;
        ULONG64 result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        result_lane = evaluate_packed_double_lane(operation, left_lane, right_lane, &lane_flags);
        memcpy(result + lane * sizeof(ULONG64), &result_lane, sizeof(result_lane));
    }
}

static void collect_packed_double_lane_flags( ULONG operation, const unsigned char *left,
                                               const unsigned char *right, ULONG *lane_flags,
                                               ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;

        lane_flags[lane] = 0;
        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        evaluate_packed_double_lane(operation, left_lane, right_lane, &lane_flags[lane]);
    }
}

static ULONG select_packed_double_lane( ULONG operation, const unsigned char *left,
                                        const unsigned char *right, ULONG cause_flags,
                                        ULONG lane_count )
{
    ULONG lane_flags[4];
    ULONG lane;

    collect_packed_double_lane_flags(operation, left, right, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static ULONG addsub_single_lane_operation( ULONG lane )
{
    return (lane & 1) ? _FpCodeAdd : _FpCodeSubtract;
}

static ULONG addsub_double_lane_operation( ULONG lane )
{
    return (lane & 1) ? _FpCodeAdd : _FpCodeSubtract;
}

static void evaluate_addsub_packed_single_result( const unsigned char *left, const unsigned char *right,
                                                  unsigned char *result, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;
        ULONG lane_flags = 0;
        ULONG result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        result_lane = evaluate_packed_single_lane(addsub_single_lane_operation(lane),
                                                  left_lane, right_lane, &lane_flags);
        memcpy(result + lane * sizeof(ULONG), &result_lane, sizeof(result_lane));
    }
}

static void collect_addsub_packed_single_lane_flags( const unsigned char *left,
                                                     const unsigned char *right, ULONG *lane_flags,
                                                     ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane = 0;
        ULONG64 right_lane = 0;

        lane_flags[lane] = 0;
        memcpy(&left_lane, left + lane * sizeof(ULONG), sizeof(ULONG));
        memcpy(&right_lane, right + lane * sizeof(ULONG), sizeof(ULONG));
        evaluate_packed_single_lane(addsub_single_lane_operation(lane),
                                    left_lane, right_lane, &lane_flags[lane]);
    }
}

static ULONG select_addsub_packed_single_lane( const unsigned char *left,
                                               const unsigned char *right, ULONG cause_flags,
                                               ULONG lane_count )
{
    ULONG lane_flags[8];
    ULONG lane;

    collect_addsub_packed_single_lane_flags(left, right, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static void evaluate_addsub_packed_double_result( const unsigned char *left, const unsigned char *right,
                                                  unsigned char *result, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;
        ULONG lane_flags = 0;
        ULONG64 result_lane;

        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        result_lane = evaluate_packed_double_lane(addsub_double_lane_operation(lane),
                                                  left_lane, right_lane, &lane_flags);
        memcpy(result + lane * sizeof(ULONG64), &result_lane, sizeof(result_lane));
    }
}

static void collect_addsub_packed_double_lane_flags( const unsigned char *left,
                                                     const unsigned char *right, ULONG *lane_flags,
                                                     ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 left_lane;
        ULONG64 right_lane;

        lane_flags[lane] = 0;
        memcpy(&left_lane, left + lane * sizeof(ULONG64), sizeof(left_lane));
        memcpy(&right_lane, right + lane * sizeof(ULONG64), sizeof(right_lane));
        evaluate_packed_double_lane(addsub_double_lane_operation(lane),
                                    left_lane, right_lane, &lane_flags[lane]);
    }
}

static ULONG select_addsub_packed_double_lane( const unsigned char *left,
                                               const unsigned char *right, ULONG cause_flags,
                                               ULONG lane_count )
{
    ULONG lane_flags[4];
    ULONG lane;

    collect_addsub_packed_double_lane_flags(left, right, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static void horizontal_single_operands( ULONG lane, const unsigned char *left,
                                        const unsigned char *right,
                                        ULONG64 *operand1, ULONG64 *operand2 )
{
    ULONG half = (lane / 4) * 16;
    ULONG within_half = lane & 3;
    const unsigned char *source = (within_half < 2 ? left : right) + half;
    ULONG first;
    ULONG second;
    ULONG offset = (within_half & 1) * 2 * sizeof(ULONG);

    memcpy(&first, source + offset, sizeof(first));
    memcpy(&second, source + offset + sizeof(ULONG), sizeof(second));
    *operand1 = first;
    *operand2 = second;
}

static void horizontal_double_operands( ULONG lane, const unsigned char *left,
                                        const unsigned char *right,
                                        ULONG64 *operand1, ULONG64 *operand2 )
{
    ULONG half = (lane / 2) * 16;
    const unsigned char *source = ((lane & 1) ? right : left) + half;

    memcpy(operand1, source, sizeof(*operand1));
    memcpy(operand2, source + sizeof(ULONG64), sizeof(*operand2));
}

static void evaluate_horizontal_packed_single_result( const unsigned char *left,
                                                      const unsigned char *right,
                                                      ULONG operation,
                                                      unsigned char *result,
                                                      ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 operand1;
        ULONG64 operand2;
        ULONG lane_flags = 0;
        ULONG result_lane;

        horizontal_single_operands(lane, left, right, &operand1, &operand2);
        result_lane = evaluate_packed_single_lane(operation, operand1, operand2, &lane_flags);
        memcpy(result + lane * sizeof(ULONG), &result_lane, sizeof(result_lane));
    }
}

static void collect_horizontal_packed_single_lane_flags( const unsigned char *left,
                                                         const unsigned char *right,
                                                         ULONG operation, ULONG *lane_flags,
                                                         ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 operand1;
        ULONG64 operand2;

        lane_flags[lane] = 0;
        horizontal_single_operands(lane, left, right, &operand1, &operand2);
        evaluate_packed_single_lane(operation, operand1, operand2, &lane_flags[lane]);
    }
}

static ULONG select_horizontal_packed_single_lane( const unsigned char *left,
                                                   const unsigned char *right, ULONG operation,
                                                   ULONG cause_flags, ULONG lane_count )
{
    ULONG lane_flags[8];
    ULONG lane;

    collect_horizontal_packed_single_lane_flags(left, right, operation, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static void evaluate_horizontal_packed_double_result( const unsigned char *left,
                                                      const unsigned char *right,
                                                      ULONG operation,
                                                      unsigned char *result,
                                                      ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 operand1;
        ULONG64 operand2;
        ULONG lane_flags = 0;
        ULONG64 result_lane;

        horizontal_double_operands(lane, left, right, &operand1, &operand2);
        result_lane = evaluate_packed_double_lane(operation, operand1, operand2, &lane_flags);
        memcpy(result + lane * sizeof(ULONG64), &result_lane, sizeof(result_lane));
    }
}

static void collect_horizontal_packed_double_lane_flags( const unsigned char *left,
                                                         const unsigned char *right,
                                                         ULONG operation, ULONG *lane_flags,
                                                         ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 operand1;
        ULONG64 operand2;

        lane_flags[lane] = 0;
        horizontal_double_operands(lane, left, right, &operand1, &operand2);
        evaluate_packed_double_lane(operation, operand1, operand2, &lane_flags[lane]);
    }
}

static ULONG select_horizontal_packed_double_lane( const unsigned char *left,
                                                   const unsigned char *right, ULONG operation,
                                                   ULONG cause_flags, ULONG lane_count )
{
    ULONG lane_flags[4];
    ULONG lane;

    collect_horizontal_packed_double_lane_flags(left, right, operation, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

FPIEEE_SSE41_TARGET static ULONG64 evaluate_round_single_lane( ULONG source_bits, ULONG round_mode,
                                           ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG after_mxcsr;
    __m128 source = fpieee_fp32_vector32(source_bits);
    __m128 result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (round_mode == 0)
        result = _mm_round_ss(source, source, 0);
    else if (round_mode == 1)
        result = _mm_round_ss(source, source, 1);
    else if (round_mode == 2)
        result = _mm_round_ss(source, source, 2);
    else
        result = _mm_round_ss(source, source, 3);
    after_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(after_mxcsr & 0x3f);
    return fpieee_fp32_low64(result);
}

FPIEEE_SSE41_TARGET static ULONG64 evaluate_round_double_lane( ULONG64 source_bits, ULONG round_mode,
                                           ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG after_mxcsr;
    __m128d source = fpieee_fp64_vector(source_bits);
    __m128d result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (round_mode == 0)
        result = _mm_round_sd(source, source, 0);
    else if (round_mode == 1)
        result = _mm_round_sd(source, source, 1);
    else if (round_mode == 2)
        result = _mm_round_sd(source, source, 2);
    else
        result = _mm_round_sd(source, source, 3);
    after_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(after_mxcsr & 0x3f);
    return fpieee_fp64_low64(result);
}

static void evaluate_round_packed_single_result( const unsigned char *source, ULONG round_mode,
                                                 unsigned char *result, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG source_lane;
        ULONG lane_flags = 0;
        ULONG64 result_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG), sizeof(source_lane));
        result_lane = evaluate_round_single_lane(source_lane, round_mode, &lane_flags);
        memcpy(result + lane * sizeof(ULONG), &result_lane, sizeof(ULONG));
    }
}

static void collect_round_packed_single_lane_flags( const unsigned char *source, ULONG round_mode,
                                                    ULONG *lane_flags, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG source_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG), sizeof(source_lane));
        lane_flags[lane] = 0;
        evaluate_round_single_lane(source_lane, round_mode, &lane_flags[lane]);
    }
}

static ULONG select_round_packed_single_lane( const unsigned char *source, ULONG round_mode,
                                              ULONG cause_flags, ULONG lane_count )
{
    ULONG lane_flags[8];
    ULONG lane;

    collect_round_packed_single_lane_flags(source, round_mode, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static void evaluate_round_packed_double_result( const unsigned char *source, ULONG round_mode,
                                                 unsigned char *result, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 source_lane;
        ULONG lane_flags = 0;
        ULONG64 result_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG64), sizeof(source_lane));
        result_lane = evaluate_round_double_lane(source_lane, round_mode, &lane_flags);
        memcpy(result + lane * sizeof(ULONG64), &result_lane, sizeof(result_lane));
    }
}

static void collect_round_packed_double_lane_flags( const unsigned char *source, ULONG round_mode,
                                                    ULONG *lane_flags, ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 source_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG64), sizeof(source_lane));
        lane_flags[lane] = 0;
        evaluate_round_double_lane(source_lane, round_mode, &lane_flags[lane]);
    }
}

static ULONG select_round_packed_double_lane( const unsigned char *source, ULONG round_mode,
                                              ULONG cause_flags, ULONG lane_count )
{
    ULONG lane_flags[4];
    ULONG lane;

    collect_round_packed_double_lane_flags(source, round_mode, lane_flags, lane_count);
    for (lane = 0; lane < lane_count; lane++)
    {
        if (lane_flags[lane] & cause_flags)
            return lane;
    }
    return 0;
}

static ULONG64 evaluate_cvtps2pd_lane( ULONG source_bits, ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG after_mxcsr;
    __m128 source = fpieee_fp32_vector32(source_bits);
    __m128d result;

    fpieee_set_mxcsr(masked_mxcsr);
    result = _mm_cvtss_sd(_mm_setzero_pd(), source);
    after_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(after_mxcsr & 0x3f);
    return fpieee_fp64_low64(result);
}

static void evaluate_cvtps2pd_result( const unsigned char *source, unsigned char *result )
{
    ULONG lane;

    memset(result, 0, 16);
    for (lane = 0; lane < 2; lane++)
    {
        ULONG source_lane;
        ULONG lane_flags = 0;
        ULONG64 result_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG), sizeof(source_lane));
        result_lane = evaluate_cvtps2pd_lane(source_lane, &lane_flags);
        memcpy(result + lane * sizeof(ULONG64), &result_lane, sizeof(result_lane));
    }
}

static void collect_cvtps2pd_lane_flags( const unsigned char *source, ULONG *lane_flags )
{
    ULONG lane;

    for (lane = 0; lane < 2; lane++)
    {
        ULONG source_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG), sizeof(source_lane));
        lane_flags[lane] = 0;
        evaluate_cvtps2pd_lane(source_lane, &lane_flags[lane]);
    }
}

static void write_cvtps2pd_record( unsigned char *record, ULONG rounding, ULONG cause_flags,
                                   ULONG enable_flags, ULONG status_flags, ULONG source )
{
    write_record32(record, 0, rounding | (_FpPrecisionFull << 2) | (_FpCodeConvert << 5));
    write_record32(record, 4, cause_flags);
    write_record32(record, 8, enable_flags);
    write_record32(record, 12, status_flags);
    write_fpieee_value(record, FPIEEE_OPERAND1_OFFSET, source, TRUE, _FpFormatFp32);
    write_fpieee_value(record, FPIEEE_OPERAND2_OFFSET, 0, FALSE, 0);
    write_fpieee_value(record, FPIEEE_RESULT_OFFSET, 0, FALSE, _FpFormatFp64);
}

static ULONG evaluate_cvtdq2ps_lane( ULONG source_bits, ULONG *exception_flags )
{
    ULONG raw_flags;
    ULONG result = evaluate_convert_to_single_result(source_bits, &raw_flags);

    *exception_flags = fpieee_status_flags(raw_flags);
    return result;
}

static void write_cvtdq2ps_record( unsigned char *record, ULONG rounding, ULONG cause_flags,
                                   ULONG enable_flags, ULONG status_flags, ULONG source,
                                   ULONG result )
{
    write_record32(record, 0, rounding | (_FpPrecisionFull << 2) | (_FpCodeConvert << 5));
    write_record32(record, 4, cause_flags);
    write_record32(record, 8, enable_flags);
    write_record32(record, 12, status_flags);
    write_fpieee_value(record, FPIEEE_OPERAND1_OFFSET, source, TRUE, _FpFormatI32);
    write_fpieee_value(record, FPIEEE_OPERAND2_OFFSET, 0, FALSE, 0);
    write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp32);
}

static ULONG evaluate_cvtps2dq_lane( ULONG source_bits, BOOL truncate, ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG after_mxcsr;
    __m128i source = _mm_cvtsi32_si128((int)source_bits);
    __m128i result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (truncate)
        result = _mm_cvttps_epi32(_mm_castsi128_ps(source));
    else
        result = _mm_cvtps_epi32(_mm_castsi128_ps(source));
    after_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(after_mxcsr & 0x3f);
    return (ULONG)_mm_cvtsi128_si32(result);
}

static void write_cvtps2dq_record( unsigned char *record, ULONG rounding, ULONG operation,
                                   ULONG cause_flags, ULONG enable_flags, ULONG status_flags,
                                   ULONG source, ULONG result )
{
    write_record32(record, 0, rounding | (_FpPrecisionFull << 2) | (operation << 5));
    write_record32(record, 4, cause_flags);
    write_record32(record, 8, enable_flags);
    write_record32(record, 12, status_flags);
    write_fpieee_value(record, FPIEEE_OPERAND1_OFFSET, source, TRUE, _FpFormatFp32);
    write_fpieee_value(record, FPIEEE_OPERAND2_OFFSET, 0, FALSE, 0);
    write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, !(cause_flags & 16), _FpFormatI32);
}

static ULONG evaluate_cvtpd2dq_lane( ULONG64 source_bits, BOOL truncate, ULONG *exception_flags )
{
    ULONG saved_mxcsr = fpieee_get_mxcsr();
    ULONG masked_mxcsr = (saved_mxcsr | 0x1f80) & ~0x3f;
    ULONG after_mxcsr;
    __m128d source = fpieee_fp64_vector(source_bits);
    __m128i result;

    fpieee_set_mxcsr(masked_mxcsr);
    if (truncate)
        result = _mm_cvttpd_epi32(source);
    else
        result = _mm_cvtpd_epi32(source);
    after_mxcsr = fpieee_get_mxcsr();
    fpieee_set_mxcsr(saved_mxcsr);
    *exception_flags = fpieee_status_flags(after_mxcsr & 0x3f);
    return (ULONG)_mm_cvtsi128_si32(result);
}

static void write_cvtpd2dq_record( unsigned char *record, ULONG rounding, ULONG operation,
                                   ULONG cause_flags, ULONG enable_flags, ULONG status_flags,
                                   ULONG64 source, ULONG64 result )
{
    write_record32(record, 0, rounding | (_FpPrecisionFull << 2) | (operation << 5));
    write_record32(record, 4, cause_flags);
    write_record32(record, 8, enable_flags);
    write_record32(record, 12, status_flags);
    write_fpieee_value(record, FPIEEE_OPERAND1_OFFSET, source, TRUE, _FpFormatFp64);
    write_fpieee_value(record, FPIEEE_OPERAND2_OFFSET, 0, FALSE, 0);
    write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, !(cause_flags & 16), _FpFormatI32);
}

static ULONG evaluate_cvtpd2ps_lane( ULONG64 source_bits, ULONG *exception_flags )
{
    ULONG64 result;
    ULONG raw_flags;

    result = evaluate_double_to_single_result(source_bits, 0, &raw_flags);
    *exception_flags = fpieee_status_flags(raw_flags);
    if (((ULONG)result & 0x7f800000U) == 0 && ((ULONG)result & 0x007fffffU) != 0)
        *exception_flags |= 2;
    return (ULONG)result;
}

static ULONG64 round_double_to_single_precision_result( ULONG64 source_bits, ULONG rounding )
{
    ULONG64 sign = source_bits & (1ULL << 63);
    ULONG64 discarded = source_bits & ((1ULL << 29) - 1);
    ULONG64 result = source_bits & ~((1ULL << 29) - 1);
    ULONG64 half = 1ULL << 28;

    if (!discarded)
        return result;
    if (rounding == 0)
    {
        if (discarded > half || (discarded == half && (result & (1ULL << 29))))
            result += 1ULL << 29;
    }
    else if (rounding == 1)
    {
        if (sign)
            result += 1ULL << 29;
    }
    else if (rounding == 2)
    {
        if (!sign)
            result += 1ULL << 29;
    }
    return result;
}

static ULONG cvtpd2ps_output_offset( ULONG lane, BOOL vex_256 )
{
    return vex_256 && lane >= 2 ? 16 + (lane - 2) * sizeof(ULONG) : lane * sizeof(ULONG);
}

static void evaluate_cvtpd2ps_result( const unsigned char *source, unsigned char *result,
                                      ULONG lane_count, BOOL vex_256 )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 source_lane;
        ULONG lane_flags = 0;
        ULONG result_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG64), sizeof(source_lane));
        result_lane = evaluate_cvtpd2ps_lane(source_lane, &lane_flags);
        memcpy(result + cvtpd2ps_output_offset(lane, vex_256), &result_lane, sizeof(result_lane));
    }
}

static void collect_cvtpd2ps_lane_flags( const unsigned char *source, ULONG *lane_flags,
                                         ULONG lane_count )
{
    ULONG lane;

    for (lane = 0; lane < lane_count; lane++)
    {
        ULONG64 source_lane;

        memcpy(&source_lane, source + lane * sizeof(ULONG64), sizeof(source_lane));
        lane_flags[lane] = 0;
        evaluate_cvtpd2ps_lane(source_lane, &lane_flags[lane]);
    }
}

static void write_cvtpd2ps_record( unsigned char *record, ULONG rounding, ULONG cause_flags,
                                   ULONG enable_flags, ULONG status_flags, ULONG64 source,
                                   ULONG64 result )
{
    ULONG reported_cause_flags = cause_flags;

    if (reported_cause_flags & 6)
        reported_cause_flags &= ~1;
    write_record32(record, 0, rounding | (_FpPrecisionFull << 2) | (_FpCodeConvert << 5));
    write_record32(record, 4, reported_cause_flags);
    write_record32(record, 8, enable_flags);
    write_record32(record, 12, status_flags);
    write_fpieee_value(record, FPIEEE_OPERAND1_OFFSET, source, TRUE, _FpFormatFp64);
    write_fpieee_value(record, FPIEEE_OPERAND2_OFFSET, 0, FALSE, 0);
    write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, !(cause_flags & 16),
                       (cause_flags & 6) ? _FpFormatFp64 : _FpFormatFp32);
}

static void write_packed_double_record( unsigned char *record, ULONG rounding, ULONG operation,
                                        ULONG cause_flags, ULONG enable_flags, ULONG status_flags,
                                        ULONG64 operand1, ULONG64 operand2,
                                        ULONG64 original_destination, BOOL vex_round )
{
    ULONG reported_cause_flags = cause_flags;
    ULONG64 result;
    ULONG64 destination_operand = original_destination;

    if (reported_cause_flags & 2)
        reported_cause_flags &= ~1;
    write_record32(record, 0, rounding | (_FpPrecisionFull << 2) | (operation << 5));
    write_record32(record, 4, reported_cause_flags);
    write_record32(record, 8, enable_flags);
    write_record32(record, 12, status_flags);
    if (operation == _FpCodeSquareRoot || operation == _FpCodeRound)
        operand1 = operand2;
    write_fpieee_value(record, FPIEEE_OPERAND1_OFFSET, operand1, TRUE, _FpFormatFp64);
    write_fpieee_value(record, FPIEEE_OPERAND2_OFFSET,
                       operation == _FpCodeSquareRoot || operation == _FpCodeRound ? 0 : operand2,
                       operation != _FpCodeSquareRoot && operation != _FpCodeRound,
                       operation == _FpCodeSquareRoot || operation == _FpCodeRound ? 0 : _FpFormatFp64);

    result = operation == _FpCodeRound && !vex_round ? operand2 : destination_operand;
    write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, FALSE, _FpFormatFp64);
    if ((operation == _FpCodeAdd || operation == _FpCodeSubtract ||
         operation == _FpCodeMultiply || operation == _FpCodeDivide) &&
        (cause_flags & 4))
    {
        if (operation == _FpCodeAdd)
            result = add_result(operand1, operand2, rounding, 1536);
        else if (operation == _FpCodeSubtract)
            result = add_result(operand1, operand2 ^ (1ULL << 63), rounding, 1536);
        else if (operation == _FpCodeDivide)
            result = divide_result(operand1, operand2, rounding, 1536);
        else
            result = multiply_result(operand1, operand2, rounding, 1536);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp64);
    }
    else if (operation == _FpCodeSquareRoot && (cause_flags & 1))
    {
        result = evaluate_sqrt_result(operand2);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp64);
    }
    else if (operation == _FpCodeMultiply && (cause_flags & 3))
    {
        result = multiply_result(operand1, operand2, rounding, (cause_flags & 2) ? -1536 : 0);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp64);
    }
    else if (operation == _FpCodeAdd && ((cause_flags & 1) || (cause_flags & 2)))
    {
        result = cause_flags == 1 ? evaluate_addsub_result(operand1, operand2, TRUE) :
                 addsub_double_underflow_result(operand1, operand2, TRUE, rounding);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp64);
    }
    else if (operation == _FpCodeSubtract && ((cause_flags & 1) || (cause_flags & 2)))
    {
        result = cause_flags == 1 ? evaluate_addsub_result(operand1, operand2, FALSE) :
                 addsub_double_underflow_result(operand1, operand2, FALSE, rounding);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp64);
    }
    else if (operation == _FpCodeDivide && (cause_flags & 3))
    {
        result = divide_result(operand1, operand2, rounding, (cause_flags & 2) ? -1536 : 0);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp64);
    }
}

static void write_packed_single_record( unsigned char *record, ULONG rounding, ULONG operation,
                                        ULONG cause_flags, ULONG enable_flags, ULONG status_flags,
                                        ULONG64 operand1, ULONG64 operand2,
                                        ULONG64 original_destination, BOOL vex_round )
{
    ULONG reported_cause_flags = cause_flags;
    ULONG64 result;
    ULONG64 destination_operand = original_destination;

    if (reported_cause_flags & 2)
        reported_cause_flags &= ~1;
    write_record32(record, 0, rounding | (_FpPrecisionFull << 2) | (operation << 5));
    write_record32(record, 4, reported_cause_flags);
    write_record32(record, 8, enable_flags);
    write_record32(record, 12, status_flags);
    if (operation == _FpCodeSquareRoot || operation == _FpCodeRound)
        operand1 = operand2;
    write_fpieee_value(record, FPIEEE_OPERAND1_OFFSET, operand1, TRUE, _FpFormatFp32);
    write_fpieee_value(record, FPIEEE_OPERAND2_OFFSET,
                       operation == _FpCodeSquareRoot || operation == _FpCodeRound ? 0 : operand2,
                       operation != _FpCodeSquareRoot && operation != _FpCodeRound,
                       operation == _FpCodeSquareRoot || operation == _FpCodeRound ? 0 : _FpFormatFp32);

    result = operation == _FpCodeRound && !vex_round ? operand2 : destination_operand;
    write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, FALSE, _FpFormatFp32);
    if ((operation == _FpCodeAdd || operation == _FpCodeSubtract ||
         operation == _FpCodeMultiply || operation == _FpCodeDivide) &&
        (cause_flags & 4))
    {
        if (operation == _FpCodeAdd)
            result = add_single_result(operand1, operand2, rounding, 192);
        else if (operation == _FpCodeSubtract)
            result = add_single_result(operand1, operand2 ^ (1ULL << 31), rounding, 192);
        else if (operation == _FpCodeDivide)
            result = divide_single_result(operand1, operand2, rounding, 192);
        else
            result = multiply_single_result(operand1, operand2, rounding, 192);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp32);
    }
    else if (operation == _FpCodeSquareRoot && (cause_flags & 1))
    {
        result = evaluate_sqrt_single_result(operand2);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp32);
    }
    else if (operation == _FpCodeMultiply && (cause_flags & 3))
    {
        result = cause_flags == 1 ? evaluate_muldiv_single_result(operand1, operand2, TRUE) :
                 multiply_single_result(operand1, operand2, rounding, (cause_flags & 2) ? -192 : 0);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp32);
    }
    else if (operation == _FpCodeAdd && ((cause_flags & 1) || (cause_flags & 2)))
    {
        result = cause_flags == 1 ? evaluate_addsub_single_result(operand1, operand2, TRUE) :
                 addsub_single_underflow_result(operand1, operand2, TRUE, rounding);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp32);
    }
    else if (operation == _FpCodeSubtract && ((cause_flags & 1) || (cause_flags & 2)))
    {
        result = cause_flags == 1 ? evaluate_addsub_single_result(operand1, operand2, FALSE) :
                 addsub_single_underflow_result(operand1, operand2, FALSE, rounding);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp32);
    }
    else if (operation == _FpCodeDivide && (cause_flags & 3))
    {
        result = cause_flags == 1 ? evaluate_muldiv_single_result(operand1, operand2, FALSE) :
                 divide_single_result(operand1, operand2, rounding, (cause_flags & 2) ? -192 : 0);
        write_fpieee_value(record, FPIEEE_RESULT_OFFSET, result, TRUE, _FpFormatFp32);
    }
}

static ULONG decode_modrm_operand_length( const unsigned char *ip, ULONG pos, ULONG modrm )
{
    ULONG length = pos + 3;
    ULONG mode = modrm >> 6;
    ULONG rm = modrm & 7;

    if (mode == 3)
        return length;
    if (rm == 4)
    {
        ULONG sib = ip[length];

        length++;
        if (mode == 0 && (sib & 7) == 5)
            return length + 4;
    }
    if (mode == 0)
    {
        if (rm == 5)
            return length + 4;
        return length;
    }
    if (mode == 1)
        return length + 1;
    return length + 4;
}

static ULONG64 context_gp_register( const CONTEXT *context, ULONG index )
{
    switch (index & 15)
    {
    case 0: return context->Rax;
    case 1: return context->Rcx;
    case 2: return context->Rdx;
    case 3: return context->Rbx;
    case 4: return context->Rsp;
    case 5: return context->Rbp;
    case 6: return context->Rsi;
    case 7: return context->Rdi;
    case 8: return context->R8;
    case 9: return context->R9;
    case 10: return context->R10;
    case 11: return context->R11;
    case 12: return context->R12;
    case 13: return context->R13;
    case 14: return context->R14;
    default: return context->R15;
    }
}

static void write_context_gp_register( CONTEXT *context, ULONG index, ULONG64 value )
{
    value = (ULONG)value;
    switch (index & 15)
    {
    case 0: context->Rax = value; break;
    case 1: context->Rcx = value; break;
    case 2: context->Rdx = value; break;
    case 3: context->Rbx = value; break;
    case 4: context->Rsp = value; break;
    case 5: context->Rbp = value; break;
    case 6: context->Rsi = value; break;
    case 7: context->Rdi = value; break;
    case 8: context->R8 = value; break;
    case 9: context->R9 = value; break;
    case 10: context->R10 = value; break;
    case 11: context->R11 = value; break;
    case 12: context->R12 = value; break;
    case 13: context->R13 = value; break;
    case 14: context->R14 = value; break;
    default: context->R15 = value; break;
    }
}

static BOOL read_vex256_xmm( CONTEXT *context, ULONG xmm, unsigned char *bytes )
{
    DWORD length = 0;
    unsigned char *upper;

    memcpy(bytes, &context->FltSave.XmmRegisters[xmm].Low, 16);
    upper = LocateXStateFeature(context, FPIEEE_XSTATE_AVX, &length);
    if (!upper || length < (xmm + 1) * 16)
        return FALSE;
    memcpy(bytes + 16, upper + xmm * 16, 16);
    return TRUE;
}

static BOOL write_vex256_upper_xmm( CONTEXT *context, ULONG xmm, const unsigned char *bytes )
{
    DWORD length = 0;
    unsigned char *upper = LocateXStateFeature(context, FPIEEE_XSTATE_AVX, &length);

    if (!upper || length < (xmm + 1) * 16)
        return FALSE;
    memcpy(upper + xmm * 16, bytes, 16);
    return TRUE;
}

static BOOL decode_scalar_sse_sd( CONTEXT *context, ULONG *operation, ULONG *destination,
                                  ULONG64 *operand2, ULONG *instruction_length,
                                  BOOL *integer_destination, BOOL *integer_source,
                                  ULONG64 *integer_destination_initial_bits,
                                  BOOL *single_integer_source, BOOL *single_float_source,
                                  BOOL *single_to_double_source, BOOL *single_float_integer_source,
                                  BOOL *single_float_operands, BOOL *packed_dword_source,
                                  BOOL *packed_integer_destination, BOOL *packed_integer_truncate,
                                  BOOL *packed_mmx_integer_destination, BOOL *packed_mmx_double_source,
                                  BOOL *packed_double_integer_source, BOOL *packed_mmx_integer_source,
                                  BOOL *packed_double_operands, BOOL *packed_single_operands,
                                  unsigned char *packed_operand2,
                                  BOOL *source_memory, ULONG *prefix_length,
                                  ULONG *compare_predicate, BOOL *addsub_operands,
                                  BOOL *horizontal_operands, ULONG *round_mode,
                                  ULONG *operand1_source, BOOL *vex_operands,
                                  BOOL *vex_256 )
{
    const unsigned char *ip = (const unsigned char *)context->Rip;
    unsigned int pos = 0;
    unsigned int rex = 0;
    BOOL have_f2_prefix = FALSE;
    BOOL have_f3_prefix = FALSE;
    BOOL have_66_prefix = FALSE;
    unsigned int modrm;
    unsigned int mode;
    unsigned int rm;
    unsigned int opcode;
    unsigned int modrm_pos;
    BOOL three_byte_opcode;
    BOOL round_operands;
    BOOL have_vex = FALSE;
    ULONG vex_map = 1;
    ULONG vex_vvvv = 0;
    ULONG opcode_pos;

    *integer_destination = FALSE;
    *integer_source = FALSE;
    *integer_destination_initial_bits = 0;
    *single_integer_source = FALSE;
    *single_float_source = FALSE;
    *single_to_double_source = FALSE;
    *single_float_integer_source = FALSE;
    *single_float_operands = FALSE;
    *packed_dword_source = FALSE;
    *packed_integer_destination = FALSE;
    *packed_integer_truncate = FALSE;
    *packed_mmx_integer_destination = FALSE;
    *packed_mmx_double_source = FALSE;
    *packed_double_integer_source = FALSE;
    *packed_mmx_integer_source = FALSE;
    *packed_double_operands = FALSE;
    *packed_single_operands = FALSE;
    *compare_predicate = ~0ul;
    *round_mode = 0;
    *addsub_operands = FALSE;
    *horizontal_operands = FALSE;
    *operand1_source = 0;
    *vex_operands = FALSE;
    *vex_256 = FALSE;
    memset(packed_operand2, 0, 32);
    *source_memory = FALSE;
    if (ip[0] == 0xc5 || ip[0] == 0xc4)
    {
        ULONG vex1 = ip[1];
        ULONG vex2 = ip[0] == 0xc4 ? ip[2] : vex1;
        ULONG pp = vex2 & 3;

        have_vex = TRUE;
        *vex_256 = (vex2 & 4) != 0;
        *vex_operands = TRUE;
        vex_vvvv = ((~vex2) >> 3) & 15;
        if (ip[0] == 0xc4)
        {
            vex_map = vex1 & 31;
            if (!(vex1 & 0x80))
                rex |= 4;
            if (!(vex1 & 0x40))
                rex |= 2;
            if (!(vex1 & 0x20))
                rex |= 1;
            if (vex2 & 0x80)
                rex |= 8;
            pos = 3;
        }
        else
        {
            if (!(vex1 & 0x80))
                rex |= 4;
            pos = 2;
        }
        have_66_prefix = pp == 1;
        have_f3_prefix = pp == 2;
        have_f2_prefix = pp == 3;
    }
    else
    {
        for (;;)
        {
            if (ip[pos] == 0xf2)
            {
                have_f2_prefix = TRUE;
                pos++;
                continue;
            }
            if (ip[pos] == 0xf3)
            {
                have_f3_prefix = TRUE;
                pos++;
                continue;
            }
            if (ip[pos] == 0x66)
            {
                have_66_prefix = TRUE;
                pos++;
                continue;
            }
            if (ip[pos] >= 0x40 && ip[pos] <= 0x4f)
            {
                rex = ip[pos];
                pos++;
                continue;
            }
            break;
        }

        if (ip[pos] != 0x0f)
            return FALSE;
    }

    *prefix_length = pos;
    if (have_vex)
    {
        if (vex_map != 1 && vex_map != 3)
            return FALSE;
        three_byte_opcode = vex_map == 3;
        opcode_pos = pos;
    }
    else
    {
        three_byte_opcode = ip[pos + 1] == 0x3a;
        opcode_pos = three_byte_opcode ? pos + 2 : pos + 1;
    }
    opcode = ip[opcode_pos];
    if (three_byte_opcode)
    {
        if (!have_66_prefix || have_f2_prefix || have_f3_prefix)
            return FALSE;
    }
    round_operands = three_byte_opcode && opcode >= 0x08 && opcode <= 0x0b;
    if (!have_f2_prefix && !have_f3_prefix && opcode != 0x2e && opcode != 0x2f &&
        opcode != 0x2a && opcode != 0x2c && opcode != 0x2d && opcode != 0x51 && opcode != 0x58 &&
        opcode != 0xc2 &&
        opcode != 0xd0 && opcode != 0x7c && opcode != 0x7d &&
        opcode != 0x59 && opcode != 0x5a && opcode != 0x5b && opcode != 0x5c && opcode != 0x5d &&
        opcode != 0x5e && opcode != 0x5f && opcode != 0xe6 && !round_operands)
        return FALSE;
    if (opcode == 0x2a)
    {
        if (!have_f2_prefix && !have_f3_prefix && have_66_prefix)
            return FALSE;
        *operation = _FpCodeConvert;
        if (have_f2_prefix || have_f3_prefix)
        {
            *integer_source = TRUE;
            *single_integer_source = have_f3_prefix;
        }
        else
            *packed_mmx_integer_source = TRUE;
    }
    else if (opcode == 0x2c)
    {
        *operation = _FpCodeConvertTrunc;
        if (have_f2_prefix || have_f3_prefix)
        {
            *integer_destination = TRUE;
            *single_float_integer_source = have_f3_prefix;
        }
        else
        {
            *packed_mmx_integer_destination = TRUE;
            *packed_mmx_double_source = have_66_prefix;
        }
    }
    else if (opcode == 0x2d)
    {
        *operation = _FpCodeConvert;
        if (have_f2_prefix || have_f3_prefix)
        {
            *integer_destination = TRUE;
            *single_float_integer_source = have_f3_prefix;
        }
        else
        {
            *packed_mmx_integer_destination = TRUE;
            *packed_mmx_double_source = have_66_prefix;
        }
    }
    else if (!have_f2_prefix && opcode != 0x2e && opcode != 0x2f &&
             opcode != 0x51 && opcode != 0x58 && opcode != 0xc2 &&
             opcode != 0xd0 && opcode != 0x7c && opcode != 0x7d &&
             opcode != 0x59 && opcode != 0x5a && opcode != 0x5b && opcode != 0x5c && opcode != 0x5d &&
             opcode != 0x5e && opcode != 0x5f && opcode != 0xe6 && !round_operands)
        return FALSE;
    else if (round_operands)
    {
        *operation = _FpCodeRound;
        if (opcode == 0x08)
            *packed_single_operands = TRUE;
        else if (opcode == 0x09)
            *packed_double_operands = TRUE;
        else if (opcode == 0x0a)
            *single_float_operands = TRUE;
    }
    else if (opcode == 0x2e || opcode == 0x2f)
    {
        if (have_f2_prefix || have_f3_prefix)
            return FALSE;
        if (have_66_prefix)
            *operation = _FpCodeCompare;
        else
        {
            *operation = _FpCodeCompare;
            *single_float_operands = TRUE;
        }
    }
    else if (opcode == 0xc2)
    {
        if (have_f2_prefix && have_f3_prefix)
            return FALSE;
        *operation = _FpCodeCompare;
        if (have_f2_prefix || have_f3_prefix)
            *single_float_operands = have_f3_prefix;
        else if (have_66_prefix)
            *packed_double_operands = TRUE;
        else
            *packed_single_operands = TRUE;
    }
    else if (opcode == 0xe6)
    {
        if (have_f3_prefix || (have_f2_prefix && have_66_prefix) ||
            (!have_f2_prefix && !have_66_prefix))
            return FALSE;
        *operation = have_66_prefix ? _FpCodeConvertTrunc : _FpCodeConvert;
        *packed_double_integer_source = TRUE;
    }
    else if (opcode == 0x5b)
    {
        if (have_f2_prefix || (have_f3_prefix && have_66_prefix))
            return FALSE;
        *operation = have_f3_prefix ? _FpCodeConvertTrunc : _FpCodeConvert;
        if (have_f3_prefix)
        {
            *packed_integer_destination = TRUE;
            *packed_integer_truncate = TRUE;
            *packed_single_operands = TRUE;
        }
        else if (have_66_prefix)
            *packed_integer_destination = TRUE;
        else
            *packed_dword_source = TRUE;
    }
    else if (opcode == 0x5a)
    {
        *operation = _FpCodeConvert;
        if (have_f3_prefix)
            *single_to_double_source = TRUE;
        else
            *single_float_source = TRUE;
    }
    else if (opcode == 0x7c)
    {
        if (have_f3_prefix || (!have_f2_prefix && !have_66_prefix) ||
            (have_f2_prefix && have_66_prefix))
            return FALSE;
        *operation = _FpCodeAdd;
        *horizontal_operands = TRUE;
        if (have_f2_prefix)
            *packed_single_operands = TRUE;
        else
            *packed_double_operands = TRUE;
    }
    else if (opcode == 0x7d)
    {
        if (have_f3_prefix || (!have_f2_prefix && !have_66_prefix) ||
            (have_f2_prefix && have_66_prefix))
            return FALSE;
        *operation = _FpCodeSubtract;
        *horizontal_operands = TRUE;
        if (have_f2_prefix)
            *packed_single_operands = TRUE;
        else
            *packed_double_operands = TRUE;
    }
    else if (opcode == 0xd0)
    {
        if (have_f3_prefix || (!have_f2_prefix && !have_66_prefix) ||
            (have_f2_prefix && have_66_prefix))
            return FALSE;
        *operation = _FpCodeAdd;
        *addsub_operands = TRUE;
        if (have_f2_prefix)
            *packed_single_operands = TRUE;
        else
            *packed_double_operands = TRUE;
    }
    else if (opcode == 0x51)
    {
        *operation = _FpCodeSquareRoot;
        *single_float_operands = !have_f2_prefix && !have_66_prefix;
    }
    else if (opcode == 0x58)
    {
        *operation = _FpCodeAdd;
        *single_float_operands = !have_f2_prefix && !have_66_prefix;
    }
    else if (opcode == 0x59)
    {
        *operation = _FpCodeMultiply;
        *single_float_operands = !have_f2_prefix && !have_66_prefix;
    }
    else if (opcode == 0x5c)
    {
        *operation = _FpCodeSubtract;
        *single_float_operands = !have_f2_prefix && !have_66_prefix;
    }
    else if (opcode == 0x5d)
    {
        *operation = _FpCodeFmin;
        *single_float_operands = !have_f2_prefix && !have_66_prefix;
    }
    else if (opcode == 0x5e)
    {
        *operation = _FpCodeDivide;
        *single_float_operands = !have_f2_prefix && !have_66_prefix;
    }
    else if (opcode == 0x5f)
    {
        *operation = _FpCodeFmax;
        *single_float_operands = !have_f2_prefix && !have_66_prefix;
    }
    else
        return FALSE;

    if (!three_byte_opcode && !have_f2_prefix && !have_f3_prefix &&
        opcode != 0x2a && opcode != 0x2c && opcode != 0x2d && opcode != 0x2e && opcode != 0x2f &&
        opcode != 0xc2 && opcode != 0xe6)
    {
        if (have_66_prefix)
            *packed_double_operands = TRUE;
        else
            *packed_single_operands = TRUE;
    }

    if (have_vex && *operation != _FpCodeSquareRoot && *operation != _FpCodeAdd &&
        *operation != _FpCodeMultiply && *operation != _FpCodeSubtract &&
        *operation != _FpCodeFmin && *operation != _FpCodeDivide &&
        *operation != _FpCodeFmax && *operation != _FpCodeCompare &&
        *operation != _FpCodeRound && *operation != _FpCodeConvert &&
        *operation != _FpCodeConvertTrunc)
        return FALSE;
    if (have_vex && *operation == _FpCodeConvert &&
        opcode != 0x2a &&
        opcode != 0x5a &&
        !(opcode == 0x5b && !have_f3_prefix) &&
        !(opcode == 0x2d && (have_f2_prefix || have_f3_prefix)) &&
        !(opcode == 0xe6 && have_f2_prefix))
        return FALSE;
    if (have_vex && *operation == _FpCodeConvertTrunc &&
        !(opcode == 0x2c && (have_f2_prefix || have_f3_prefix)) &&
        !(opcode == 0x5b && have_f3_prefix) &&
        !(opcode == 0xe6 && have_66_prefix))
        return FALSE;
    if (have_vex && *operation == _FpCodeCompare &&
        !(*packed_double_operands || *packed_single_operands) && opcode != 0xc2 &&
        opcode != 0x2e && opcode != 0x2f)
        return FALSE;
    if (*vex_256 && !(*packed_double_operands || *packed_single_operands ||
                      *packed_double_integer_source))
        return FALSE;
    modrm_pos = opcode_pos + 1;
    modrm = ip[modrm_pos];
    mode = modrm >> 6;
    rm = modrm & 7;
    *destination = ((modrm >> 3) & 7) | ((rex & 4) ? 8 : 0);
    if (*integer_destination)
        *integer_destination_initial_bits = *single_float_integer_source ?
                                            (ULONG)(have_vex ? context->Rax :
                                                    context_gp_register(context, *destination)) :
                                            context_gp_register(context, *destination);
    *operand1_source = have_vex &&
                       ((*operation != _FpCodeRound && *operation != _FpCodeConvert &&
                         *operation != _FpCodeConvertTrunc) ||
                        (!*packed_double_operands && !*packed_single_operands &&
                         !*packed_double_integer_source)) ?
                       vex_vvvv : *destination;
    if (have_vex && *operation == _FpCodeCompare &&
        !(*packed_double_operands || *packed_single_operands) &&
        (opcode == 0x2e || opcode == 0x2f))
        *operand1_source = *destination;
    *instruction_length = decode_modrm_operand_length(ip, opcode_pos - 1, modrm);
    if (opcode == 0xc2)
    {
        *compare_predicate = ip[*instruction_length];
        (*instruction_length)++;
    }
    else if (round_operands)
    {
        *round_mode = ip[*instruction_length] & 3;
        (*instruction_length)++;
    }

    if (mode == 3)
    {
        ULONG source = rm | ((rex & 1) ? 8 : 0);

        if (*integer_source)
            *operand2 = context_gp_register(context, source);
        else if (*single_to_double_source || *single_float_integer_source || *single_float_operands)
        {
            ULONG value32;

            memcpy(&value32, &context->FltSave.XmmRegisters[source].Low, sizeof(value32));
            *operand2 = value32;
        }
        else if (*packed_mmx_integer_source)
            memcpy(operand2, &context->FltSave.FloatRegisters[source].Low, sizeof(*operand2));
        else
            memcpy(operand2, &context->FltSave.XmmRegisters[source].Low, sizeof(*operand2));
        if (*packed_double_operands || *packed_single_operands || *packed_double_integer_source ||
            *packed_mmx_double_source)
        {
            if (*vex_256)
            {
                if (!read_vex256_xmm(context, source, packed_operand2))
                    return FALSE;
            }
            else
                memcpy(packed_operand2, &context->FltSave.XmmRegisters[source].Low, 16);
        }
        return TRUE;
    }

    {
        ULONG displacement_pos = modrm_pos + 1;
        ULONG64 address = 0;
        LONG displacement = 0;
        BOOL rip_relative = FALSE;

        *source_memory = TRUE;

        if (rm == 4)
        {
            ULONG sib = ip[modrm_pos + 1];
            ULONG scale = sib >> 6;
            ULONG index = (sib >> 3) & 7;
            ULONG base = sib & 7;

            displacement_pos++;
            if (index != 4 || (rex & 2))
                address += context_gp_register(context, index | ((rex & 2) ? 8 : 0)) << scale;
            if (mode == 0 && base == 5)
            {
                memcpy(&displacement, ip + displacement_pos, sizeof(displacement));
                address += displacement;
            }
            else
            {
                address += context_gp_register(context, base | ((rex & 1) ? 8 : 0));
            }
        }
        else if (mode == 0 && rm == 5)
        {
            memcpy(&displacement, ip + displacement_pos, sizeof(displacement));
            rip_relative = TRUE;
        }
        else
        {
            address += context_gp_register(context, rm | ((rex & 1) ? 8 : 0));
        }

        if (mode == 1)
        {
            signed char displacement8;

            memcpy(&displacement8, ip + displacement_pos, sizeof(displacement8));
            address += displacement8;
        }
        else if (mode == 2)
        {
            memcpy(&displacement, ip + displacement_pos, sizeof(displacement));
            address += displacement;
        }

        if (rip_relative)
            address = context->Rip + *instruction_length + displacement;

        if ((*integer_source && !(rex & 8)) || *single_to_double_source ||
            *single_float_integer_source || *single_float_operands)
        {
            ULONG value32;

            memcpy(&value32, (const void *)(ULONG_PTR)address, sizeof(value32));
            *operand2 = value32;
        }
        else
            memcpy(operand2, (const void *)(ULONG_PTR)address, sizeof(*operand2));
        if (*vex_256 &&
            !(*operation == _FpCodeConvert && *packed_single_operands &&
              !*packed_dword_source && !*packed_integer_destination))
            memcpy(packed_operand2, (const void *)(ULONG_PTR)address, 32);
        else if (*packed_double_operands || *packed_double_integer_source || *packed_mmx_double_source)
            memcpy(packed_operand2, (const void *)(ULONG_PTR)address, 16);
        else if (*packed_single_operands)
            memcpy(packed_operand2, (const void *)(ULONG_PTR)address,
                   *operation == _FpCodeConvert && !*packed_dword_source &&
                   !*packed_integer_destination ? (*vex_256 ? 16 : 8) : 16);
    }
    return TRUE;
}

static void merge_vex_scalar_upper( CONTEXT *context, ULONG destination,
                                    ULONG operand1_source, ULONG scalar_size )
{
    unsigned char *destination_bytes = (unsigned char *)&context->FltSave.XmmRegisters[destination];
    const unsigned char *source_bytes = (const unsigned char *)&context->FltSave.XmmRegisters[operand1_source];

    memmove(destination_bytes + scalar_size, source_bytes + scalar_size,
            sizeof(context->FltSave.XmmRegisters[destination]) - scalar_size);
}

/*********************************************************************
 *              handle_fpieee_flt
 */
int handle_fpieee_flt( __msvcrt_ulong exception_code, EXCEPTION_POINTERS *ep,
                       int (__cdecl *handler)(_FPIEEE_RECORD*) )
{
    CONTEXT *context = ep->ContextRecord;
    ULONG mxcsr = context->FltSave.MxCsr;
    ULONG operation;
    ULONG destination;
    ULONG instruction_length;
    BOOL integer_destination;
    BOOL integer_source;
    ULONG64 integer_destination_initial_bits;
    BOOL single_integer_source;
    BOOL single_float_source;
    BOOL single_to_double_source;
    BOOL single_float_integer_source;
    BOOL single_float_operands;
    BOOL packed_dword_source;
    BOOL packed_integer_destination;
    BOOL packed_integer_truncate;
    BOOL packed_mmx_integer_destination;
    BOOL packed_mmx_double_source;
    BOOL packed_double_integer_source;
    BOOL packed_mmx_integer_source;
    BOOL packed_double_operands;
    BOOL packed_single_operands;
    unsigned char packed_operand1[32];
    unsigned char packed_operand2[32];
    ULONG packed_lane = 0;
    BOOL source_memory;
    ULONG prefix_length;
    ULONG result_format;
    ULONG64 operand1;
    ULONG64 operand2;
    ULONG64 result;
    ULONG64 destination_operand;
    ULONG64 original_destination_operand;
    ULONG single_flags = 0;
    ULONG single_result = 0;
    ULONG64 single_float_result = 0;
    ULONG status_flags = fpieee_status_flags(mxcsr);
    ULONG enable_flags = fpieee_enable_flags(mxcsr);
    ULONG x87_cause_flags = fpieee_status_flags(context->FltSave.StatusWord) &
                            fpieee_x87_enable_flags(context->FltSave.ControlWord);
    ULONG cause_flags = status_flags & enable_flags;
    ULONG reported_cause_flags = cause_flags;
    ULONG rounding = (mxcsr >> 13) & 3;
    BOOL compare_flags_operation;
    ULONG compare_predicate;
    BOOL addsub_operands;
    BOOL horizontal_operands;
    ULONG round_mode;
    ULONG operand1_source;
    BOOL vex_operands;
    BOOL vex_256;
    BOOL scalar_result_written = FALSE;
    FPIEEE_RECORD64_BYTES rec;
    int ret;

    if (x87_cause_flags)
        return EXCEPTION_CONTINUE_EXECUTION;

    if (!decode_scalar_sse_sd(context, &operation, &destination, &operand2, &instruction_length,
                              &integer_destination, &integer_source, &integer_destination_initial_bits,
                              &single_integer_source, &single_float_source, &single_to_double_source, &single_float_integer_source,
                              &single_float_operands, &packed_dword_source, &packed_integer_destination,
                              &packed_integer_truncate, &packed_mmx_integer_destination,
                              &packed_mmx_double_source, &packed_double_integer_source, &packed_mmx_integer_source,
                              &packed_double_operands, &packed_single_operands,
                              packed_operand2, &source_memory, &prefix_length,
                              &compare_predicate, &addsub_operands,
                              &horizontal_operands, &round_mode,
                              &operand1_source, &vex_operands, &vex_256))
    {
        FIXME("unsupported opcode at %p\n", (void *)context->Rip);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (integer_source && !single_integer_source) /* Windows resumes cvtsi2sd after its prefixes. */
    {
        context->Rip += prefix_length;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (integer_destination && !single_float_integer_source &&
        (cause_flags & 1) && convert_result_outside_i32(operand2, operation == _FpCodeConvertTrunc))
    {
        write_context_gp_register(context, destination, 0x80000000);
        context->Rip += instruction_length;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    compare_flags_operation = operation == _FpCodeCompare && compare_predicate == ~0ul;
    memcpy(&original_destination_operand, &context->FltSave.XmmRegisters[destination].Low,
           sizeof(original_destination_operand));
    if (single_float_operands)
        original_destination_operand = (ULONG)original_destination_operand;
    if (vex_256)
    {
        if (!read_vex256_xmm(context, operand1_source, packed_operand1))
            return EXCEPTION_CONTINUE_SEARCH;
    }
    else
        memcpy(packed_operand1, &context->FltSave.XmmRegisters[operand1_source].Low, 16);
    memcpy(&operand1, &context->FltSave.XmmRegisters[operand1_source].Low, sizeof(operand1));
    if (packed_double_operands && operation != _FpCodeConvert)
    {
        packed_lane = operation == _FpCodeCompare ?
                      select_cmp_packed_double_lane(compare_predicate, packed_operand1, packed_operand2,
                                                    cause_flags, vex_256 ? 4 : 2) :
                      addsub_operands ?
                      select_addsub_packed_double_lane(packed_operand1, packed_operand2, cause_flags,
                                                          vex_256 ? 4 : 2) :
                      horizontal_operands ?
                      select_horizontal_packed_double_lane(packed_operand1, packed_operand2,
                                                           operation, cause_flags,
                                                           vex_256 ? 4 : 2) :
                      operation == _FpCodeRound ?
                      select_round_packed_double_lane(packed_operand2, round_mode, cause_flags,
                                                      vex_256 ? 4 : 2) :
                      vex_256 ?
                      select_packed_double_lane(operation, packed_operand1, packed_operand2,
                                                cause_flags, 4) :
                      select_packed_double_lane(operation, packed_operand1, packed_operand2,
                                                cause_flags, 2);
        memcpy(&operand1, packed_operand1 + packed_lane * sizeof(ULONG64), sizeof(operand1));
        memcpy(&operand2, packed_operand2 + packed_lane * sizeof(ULONG64), sizeof(operand2));
    }
    else if (packed_single_operands)
    {
        ULONG lane_operand1;
        ULONG lane_operand2;

        packed_lane = operation == _FpCodeCompare ?
                      select_cmp_packed_single_lane(compare_predicate, packed_operand1, packed_operand2,
                                                    cause_flags, vex_256 ? 8 : 4) :
                      addsub_operands ?
                      select_addsub_packed_single_lane(packed_operand1, packed_operand2, cause_flags,
                                                          vex_256 ? 8 : 4) :
                      horizontal_operands ?
                      select_horizontal_packed_single_lane(packed_operand1, packed_operand2,
                                                           operation, cause_flags,
                                                           vex_256 ? 8 : 4) :
                      operation == _FpCodeRound ?
                      select_round_packed_single_lane(packed_operand2, round_mode, cause_flags,
                                                      vex_256 ? 8 : 4) :
                      vex_256 ?
                      select_packed_single_lane(operation, packed_operand1, packed_operand2,
                                                cause_flags, 8) :
                      select_packed_single_lane(operation, packed_operand1, packed_operand2,
                                                cause_flags, 4);
        memcpy(&lane_operand1, packed_operand1 + packed_lane * sizeof(ULONG), sizeof(lane_operand1));
        memcpy(&lane_operand2, packed_operand2 + packed_lane * sizeof(ULONG), sizeof(lane_operand2));
        operand1 = lane_operand1;
        operand2 = lane_operand2;
    }
    if (single_float_operands)
        operand1 = (ULONG)operand1;
    destination_operand = operand1;
    if (packed_double_integer_source)
    {
        ULONG lane_exception_flags[4] = { 0, 0, 0, 0 };
        ULONG lane_results[4];
        ULONG lane_count = vex_256 ? 4 : 2;
        ULONG lane;
        unsigned char packed_result[32];

        memset(packed_result, 0, sizeof(packed_result));
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG64 source_lane;

            memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG64), sizeof(source_lane));
            lane_results[lane] = evaluate_cvtpd2dq_lane(source_lane, operation == _FpCodeConvertTrunc,
                                                        &lane_exception_flags[lane]);
        }

        for (lane = 0; lane < lane_count; lane++)
            memcpy(packed_result + lane * sizeof(ULONG64), &lane_results[lane], sizeof(ULONG));
        ret = EXCEPTION_CONTINUE_EXECUTION;
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG64 source_lane;
            ULONG invalid_result = 0;
            ULONG lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            ULONG result_flags;

            if (!lane_cause_flags)
                continue;
            memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG64), sizeof(source_lane));
            if ((lane_cause_flags & 16) && (lane == 0 || lane == 2))
                memcpy(&invalid_result, packed_operand1 + lane * sizeof(ULONG64), sizeof(invalid_result));
            if (lane_cause_flags & 16)
                memcpy(packed_result + lane * sizeof(ULONG64), &invalid_result, sizeof(ULONG));
            memset(&rec, 0, sizeof(rec));
            write_cvtpd2dq_record(rec.Bytes, rounding, operation, lane_cause_flags,
                                  enable_flags, lane_exception_flags[lane], source_lane,
                                  (lane_cause_flags & 16) ? invalid_result : lane_results[lane]);
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if (result_flags & 1)
            {
                ULONG replacement_format = (result_flags >> 1) & 15;

                memcpy(packed_result + lane * sizeof(ULONG64), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       replacement_format == _FpFormatFp64 ? sizeof(ULONG64) : sizeof(ULONG));
            }
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
        if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
            return EXCEPTION_CONTINUE_SEARCH;
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_mmx_integer_destination)
    {
        ULONG lane_exception_flags[2] = { 0, 0 };
        ULONG lane_results[2];
        ULONG initial_results[2];
        ULONG single_result_residue = 0;
        ULONG lane;
        unsigned char packed_result[sizeof(ULONG64)];
        unsigned char packed_source[sizeof(operand2)];

        memcpy(packed_source, &operand2, sizeof(packed_source));
        memcpy(packed_result, &context->FltSave.FloatRegisters[destination].Low,
               sizeof(packed_result));
        memcpy(initial_results, packed_result, sizeof(initial_results));
        for (lane = 0; lane < 2; lane++)
        {
            if (packed_mmx_double_source)
            {
                ULONG64 source_lane;

                memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG64), sizeof(source_lane));
                lane_results[lane] = evaluate_cvtpd2dq_lane(source_lane, operation == _FpCodeConvertTrunc,
                                                            &lane_exception_flags[lane]);
            }
            else
            {
                ULONG source_lane;

                memcpy(&source_lane, packed_source + lane * sizeof(ULONG), sizeof(source_lane));
                lane_results[lane] = evaluate_cvtps2dq_lane(source_lane, operation == _FpCodeConvertTrunc,
                                                            &lane_exception_flags[lane]);
            }
            if (!packed_mmx_double_source || lane == 0)
                memcpy(packed_result + lane * sizeof(ULONG), &lane_results[lane], sizeof(ULONG));
        }
        ret = EXCEPTION_CONTINUE_EXECUTION;
        for (lane = 0; lane < 2; lane++)
        {
            ULONG source_lane;
            ULONG invalid_result = 0;
            ULONG lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            ULONG result_flags;

            if (!lane_cause_flags)
                continue;
            if (lane_cause_flags & 16)
            {
                invalid_result = initial_results[lane];
                if (!packed_mmx_double_source || lane == 0)
                    memcpy(packed_result + lane * sizeof(ULONG), &invalid_result, sizeof(ULONG));
            }
            memset(&rec, 0, sizeof(rec));
            if (packed_mmx_double_source)
            {
                ULONG64 source_lane64;
                ULONG64 record_result;

                memcpy(&source_lane64, packed_operand2 + lane * sizeof(ULONG64), sizeof(source_lane64));
                if (lane == 1)
                {
                    record_result = (lane_cause_flags & 16) ? 0 : lane_results[lane];
                }
                else
                {
                    memcpy(&record_result, packed_result, sizeof(record_result));
                    if (!(lane_cause_flags & 16))
                        memcpy((unsigned char *)&record_result + lane * sizeof(ULONG),
                               &lane_results[lane], sizeof(ULONG));
                }
                write_cvtpd2dq_record(rec.Bytes, rounding, operation, lane_cause_flags,
                                      enable_flags, lane_exception_flags[lane], source_lane64, record_result);
            }
            else
            {
                memcpy(&source_lane, packed_source + lane * sizeof(ULONG), sizeof(source_lane));
                write_cvtps2dq_record(rec.Bytes, rounding, operation, lane_cause_flags,
                                      enable_flags, lane_exception_flags[lane], source_lane,
                                      (lane_cause_flags & 16) ? invalid_result : lane_results[lane]);
                write_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + sizeof(ULONG),
                               single_result_residue);
            }
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (!packed_mmx_double_source)
                single_result_residue = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + sizeof(ULONG));
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if ((result_flags & 1) && !(packed_mmx_double_source && lane == 1))
            {
                ULONG replacement_size = sizeof(ULONG);

                if (packed_mmx_double_source && lane == 0 &&
                    ((result_flags >> 1) & 15) == _FpFormatFp64)
                {
                    replacement_size = sizeof(ULONG64);
                }
                memcpy(packed_result + lane * sizeof(ULONG), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       replacement_size);
            }
        }
        memcpy(&context->FltSave.FloatRegisters[destination].Low, packed_result,
               sizeof(packed_result));
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_integer_destination)
    {
        ULONG lane_exception_flags[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        ULONG lane_results[8];
        ULONG lane_count = vex_256 ? 8 : 4;
        ULONG single_result_residue = 0;
        ULONG lane;
        unsigned char packed_result[32];

        memset(packed_result, 0, sizeof(packed_result));
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG source_lane;

            memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG), sizeof(source_lane));
            lane_results[lane] = evaluate_cvtps2dq_lane(source_lane, packed_integer_truncate,
                                                        &lane_exception_flags[lane]);
            memcpy(packed_result + lane * sizeof(ULONG), &lane_results[lane], sizeof(ULONG));
        }

        ret = EXCEPTION_CONTINUE_EXECUTION;
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG source_lane;
            ULONG invalid_result = 0;
            ULONG lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            ULONG result_flags;

            if (!lane_cause_flags)
                continue;
            memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG), sizeof(source_lane));
            if ((lane_cause_flags & 16) && (lane == 0 || lane == 4))
                memcpy(&invalid_result, packed_operand1 + lane * sizeof(ULONG), sizeof(invalid_result));
            if (lane_cause_flags & 16)
                memcpy(packed_result + lane * sizeof(ULONG), &invalid_result, sizeof(ULONG));
            memset(&rec, 0, sizeof(rec));
            write_cvtps2dq_record(rec.Bytes, rounding, operation, lane_cause_flags,
                                  enable_flags, lane_exception_flags[lane], source_lane,
                                  (lane_cause_flags & 16) ? invalid_result : lane_results[lane]);
            write_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + sizeof(ULONG),
                           single_result_residue);
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            single_result_residue = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + sizeof(ULONG));
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if (result_flags & 1)
                memcpy(packed_result + lane * sizeof(ULONG), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       sizeof(ULONG));
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
        if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
            return EXCEPTION_CONTINUE_SEARCH;
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_mmx_integer_source)
    {
        ULONG lane_exception_flags[2] = { 0, 0 };
        ULONG lane_results[2];
        ULONG lane;
        unsigned char packed_result[16];
        unsigned char packed_source[sizeof(operand2)];

        memcpy(packed_source, &operand2, sizeof(packed_source));
        memcpy(packed_result, &context->FltSave.XmmRegisters[destination].Low,
               sizeof(packed_result));
        for (lane = 0; lane < 2; lane++)
        {
            ULONG source_lane;

            memcpy(&source_lane, packed_source + lane * sizeof(ULONG), sizeof(source_lane));
            lane_results[lane] = evaluate_cvtdq2ps_lane(source_lane, &lane_exception_flags[lane]);
            memcpy(packed_result + lane * sizeof(ULONG), &lane_results[lane], sizeof(ULONG));
        }
        ret = EXCEPTION_CONTINUE_EXECUTION;
        for (lane = 0; lane < 2; lane++)
        {
            ULONG source_lane;
            ULONG lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            ULONG result_flags;

            if (!lane_cause_flags)
                continue;
            memcpy(&source_lane, packed_source + lane * sizeof(ULONG), sizeof(source_lane));
            memset(&rec, 0, sizeof(rec));
            write_cvtdq2ps_record(rec.Bytes, rounding, lane_cause_flags, enable_flags,
                                  status_flags, source_lane, lane_results[lane]);
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if (result_flags & 1)
                memcpy(packed_result + lane * sizeof(ULONG), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       sizeof(ULONG));
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result,
               sizeof(packed_result));
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_dword_source)
    {
        ULONG lane_exception_flags[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        ULONG lane_results[8];
        ULONG lane_count = vex_256 ? 8 : 4;
        ULONG lane;
        unsigned char packed_result[32];

        memset(packed_result, 0, sizeof(packed_result));
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG source_lane;

            memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG), sizeof(source_lane));
            lane_results[lane] = evaluate_cvtdq2ps_lane(source_lane, &lane_exception_flags[lane]);
        }

        if (!source_memory)
        {
            ULONG half_count = vex_256 ? 2 : 1;
            ULONG half;

            ret = EXCEPTION_CONTINUE_EXECUTION;
            for (half = 0; half < half_count; half++)
            {
                ULONG source_lane;
                ULONG result;

                lane = half * 4;
                result = lane_results[lane];
                memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG), sizeof(source_lane));
                if (lane_exception_flags[lane] & enable_flags)
                {
                    ULONG lane_cause_flags = lane_exception_flags[lane] & enable_flags;
                    ULONG result_flags;

                    memset(&rec, 0, sizeof(rec));
                    write_cvtdq2ps_record(rec.Bytes, rounding, lane_cause_flags, enable_flags,
                                          status_flags, source_lane, result);
                    ret = handler((_FPIEEE_RECORD *)rec.Bytes);
                    if (ret != EXCEPTION_CONTINUE_EXECUTION)
                        return ret;
                    result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
                    if (result_flags & 1)
                        memcpy(&result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(result));
                }
                memcpy(packed_result + lane * sizeof(ULONG), &result, sizeof(result));
            }
            memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
            if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
                return EXCEPTION_CONTINUE_SEARCH;
            context->Rip += instruction_length;
            return ret;
        }

        for (lane = 0; lane < lane_count; lane++)
            memcpy(packed_result + lane * sizeof(ULONG), &lane_results[lane], sizeof(ULONG));
        ret = EXCEPTION_CONTINUE_EXECUTION;
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG source_lane;
            ULONG lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            ULONG result_flags;

            if (!lane_cause_flags)
                continue;
            memcpy(&source_lane, packed_operand2 + lane * sizeof(ULONG), sizeof(source_lane));
            memset(&rec, 0, sizeof(rec));
            write_cvtdq2ps_record(rec.Bytes, rounding, lane_cause_flags, enable_flags,
                                  status_flags, source_lane, lane_results[lane]);
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if (result_flags & 1)
                memcpy(packed_result + lane * sizeof(ULONG), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       sizeof(ULONG));
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
        if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
            return EXCEPTION_CONTINUE_SEARCH;
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_single_operands && operation == _FpCodeConvert)
    {
        ULONG lane_exception_flags[2];
        ULONG lane_mask = 0;
        ULONG lane;
        unsigned char packed_result[32] = { 0 };

        collect_cvtps2pd_lane_flags(packed_operand2, lane_exception_flags);
        for (lane = 0; lane < 2; lane++)
        {
            if (lane_exception_flags[lane] & enable_flags)
                lane_mask |= 1U << lane;
        }
        evaluate_cvtps2pd_result(packed_operand2, packed_result);
        ret = EXCEPTION_CONTINUE_EXECUTION;
        for (lane = 0; lane < 2; lane++)
        {
            ULONG lane_source;
            ULONG lane_cause_flags;
            ULONG result_flags;

            if (!(lane_mask & (1U << lane)))
                continue;
            memcpy(&lane_source, packed_operand2 + lane * sizeof(ULONG), sizeof(lane_source));
            lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            if (!lane_cause_flags)
                lane_cause_flags = lane_exception_flags[lane];
            memcpy(packed_result + lane * sizeof(ULONG64), packed_operand1 + lane * sizeof(ULONG64),
                   sizeof(ULONG64));
            memset(&rec, 0, sizeof(rec));
            write_cvtps2pd_record(rec.Bytes, rounding, lane_cause_flags, enable_flags, status_flags,
                                  lane_source);
            if (lane == 1 && (lane_mask & 1))
                memcpy(rec.Bytes + FPIEEE_RESULT_OFFSET, packed_result + sizeof(ULONG),
                       sizeof(ULONG));
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp32 ||
                 ((result_flags >> 1) & 15) == _FpFormatFp64))
            {
                memset(packed_result + lane * sizeof(ULONG64) + sizeof(ULONG), 0, sizeof(ULONG));
                memcpy(packed_result + lane * sizeof(ULONG64), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       sizeof(ULONG));
            }
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
        if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
            return EXCEPTION_CONTINUE_SEARCH;
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_double_operands && operation == _FpCodeConvert)
    {
        ULONG lane_exception_flags[4] = { 0 };
        ULONG lane_count = vex_256 ? 4 : 2;
        ULONG lane_mask = 0;
        ULONG lane;
        unsigned char packed_result[32];

        collect_cvtpd2ps_lane_flags(packed_operand2, lane_exception_flags, lane_count);
        for (lane = 0; lane < lane_count; lane++)
        {
            if (lane_exception_flags[lane] & enable_flags)
                lane_mask |= 1U << lane;
        }
        memset(packed_result, 0, sizeof(packed_result));
        memcpy(packed_result, packed_operand1, vex_256 ? 32 : 16);
        evaluate_cvtpd2ps_result(packed_operand2, packed_result, lane_count, vex_256);
        ret = EXCEPTION_CONTINUE_EXECUTION;
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG64 lane_source;
            ULONG64 lane_destination;
            ULONG64 lane_result;
            ULONG lane_result32;
            ULONG lane_cause_flags;
            ULONG result_flags;
            ULONG output_offset = cvtpd2ps_output_offset(lane, vex_256);

            if (!(lane_mask & (1U << lane)))
                continue;
            memcpy(&lane_source, packed_operand2 + lane * sizeof(ULONG64), sizeof(lane_source));
            memcpy(&lane_destination, packed_operand1 + lane * sizeof(ULONG64), sizeof(lane_destination));
            memcpy(&lane_result32, packed_result + output_offset, sizeof(lane_result32));
            lane_result = lane_result32 | (lane_destination & 0xffffffff00000000ULL);
            lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            if (!lane_cause_flags)
                lane_cause_flags = lane_exception_flags[lane];
            if (lane_cause_flags & 6)
                lane_result = round_double_to_single_precision_result(lane_source, rounding);
            else if (lane_cause_flags & 16)
                lane_result = lane_destination;
            memset(&rec, 0, sizeof(rec));
            write_cvtpd2ps_record(rec.Bytes, rounding, lane_cause_flags, enable_flags,
                                  lane_exception_flags[lane],
                                  lane_source, lane_result);
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp32 ||
                 ((result_flags >> 1) & 15) == _FpFormatFp64))
                memcpy(packed_result + output_offset, rec.Bytes + FPIEEE_RESULT_OFFSET,
                       sizeof(ULONG));
            else if (lane_cause_flags & 16)
                memcpy(packed_result + output_offset, packed_operand1 + output_offset,
                       sizeof(ULONG));
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
        if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
            return EXCEPTION_CONTINUE_SEARCH;
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_double_operands)
    {
        ULONG lane_exception_flags[4];
        ULONG lane_count = vex_256 ? 4 : 2;
        ULONG lane_mask = 0;
        ULONG lane;
        unsigned char packed_result[32];

        if (operation == _FpCodeCompare)
            collect_cmp_packed_double_lane_flags(compare_predicate, packed_operand1, packed_operand2,
                                                 lane_exception_flags, lane_count);
        else if (addsub_operands)
            collect_addsub_packed_double_lane_flags(packed_operand1, packed_operand2,
                                                    lane_exception_flags, lane_count);
        else if (horizontal_operands)
            collect_horizontal_packed_double_lane_flags(packed_operand1, packed_operand2,
                                                        operation, lane_exception_flags,
                                                        lane_count);
        else if (operation == _FpCodeRound)
            collect_round_packed_double_lane_flags(packed_operand2, round_mode,
                                                   lane_exception_flags, lane_count);
        else if (vex_256)
            collect_packed_double_lane_flags(operation, packed_operand1, packed_operand2,
                                             lane_exception_flags, lane_count);
        else
            collect_packed_double_lane_flags(operation, packed_operand1, packed_operand2,
                                             lane_exception_flags, 2);
        for (lane = 0; lane < lane_count; lane++)
        {
            if (lane_exception_flags[lane] & enable_flags)
                lane_mask |= 1U << lane;
        }
        if (!lane_mask)
            lane_mask = 1U << packed_lane;
        if (operation == _FpCodeCompare)
        {
            evaluate_cmp_packed_double_result(compare_predicate, packed_operand1, packed_operand2,
                                              packed_result, lane_count);
            if (source_memory)
            {
                if (compare_predicate > 7 &&
                    cmp_packed_double_legacy_quiet_invalid(compare_predicate, packed_operand1,
                                                           packed_operand2, lane_exception_flags,
                                                           lane_count))
                {
                    evaluate_cmp_packed_double_exact_result(compare_predicate & 7, packed_operand1,
                                                            packed_operand2, packed_result,
                                                            lane_count);
                    memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
                    if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
                        return EXCEPTION_CONTINUE_SEARCH;
                    context->Rip += instruction_length;
                    return EXCEPTION_CONTINUE_EXECUTION;
                }
                evaluate_cmp_packed_double_exact_result(compare_predicate, packed_operand1,
                                                        packed_operand2, packed_result,
                                                        lane_count);
            }
        }
        else if (addsub_operands)
            evaluate_addsub_packed_double_result(packed_operand1, packed_operand2, packed_result,
                                                      lane_count);
        else if (horizontal_operands)
            evaluate_horizontal_packed_double_result(packed_operand1, packed_operand2,
                                                     operation, packed_result,
                                                     lane_count);
        else if (operation == _FpCodeRound)
            evaluate_round_packed_double_result(packed_operand2, _FpRoundNearest, packed_result,
                                                     lane_count);
        else if (vex_256)
            evaluate_packed_double_result(operation, packed_operand1, packed_operand2,
                                           packed_result, lane_count);
        else
            evaluate_packed_double_result(operation, packed_operand1, packed_operand2, packed_result, 2);
        memset(&rec, 0, sizeof(rec));
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG64 lane_operand1;
            ULONG64 lane_operand2;
            ULONG lane_cause_flags;
            ULONG result_flags;

            if (!(lane_mask & (1U << lane)))
                continue;
            if (horizontal_operands)
                horizontal_double_operands(lane, packed_operand1, packed_operand2,
                                           &lane_operand1, &lane_operand2);
            else
            {
                memcpy(&lane_operand1, packed_operand1 + lane * sizeof(ULONG64), sizeof(lane_operand1));
                memcpy(&lane_operand2, packed_operand2 + lane * sizeof(ULONG64), sizeof(lane_operand2));
            }
            lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            if (!lane_cause_flags)
                lane_cause_flags = cause_flags;
            if (lane_cause_flags & 4)
                lane_cause_flags &= ~1;
            {
                ULONG64 original_destination;

                memcpy(&original_destination, packed_operand1 + lane * sizeof(ULONG64),
                       sizeof(original_destination));
                write_packed_double_record(rec.Bytes, rounding,
                                           addsub_operands ? addsub_double_lane_operation(lane) : operation,
                                           lane_cause_flags, enable_flags, lane_cause_flags,
                                           lane_operand1, lane_operand2, original_destination,
                                           vex_operands && operation == _FpCodeRound);
            }
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if (!(result_flags & 1))
                memcpy(packed_result + lane * sizeof(ULONG64),
                       operation == _FpCodeRound ? rec.Bytes + FPIEEE_RESULT_OFFSET :
                       packed_operand1 + lane * sizeof(ULONG64), sizeof(ULONG64));
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp64 ||
                 ((operation == _FpCodeFmin || operation == _FpCodeFmax) &&
                  ((result_flags >> 1) & 15) == _FpFormatFp32) ||
                 (operation == _FpCodeCompare &&
                  ((result_flags >> 1) & 15) == _FpFormatCompare)))
            {
                ULONG copy_size = ((result_flags >> 1) & 15) == _FpFormatFp64 ?
                                  sizeof(ULONG64) : sizeof(ULONG);

                memcpy(packed_result + lane * sizeof(ULONG64), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       copy_size);
            }
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
        if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
            return EXCEPTION_CONTINUE_SEARCH;
        context->Rip += instruction_length;
        return ret;
    }
    if (packed_single_operands)
    {
        ULONG lane_exception_flags[8];
        ULONG lane_count = vex_256 ? 8 : 4;
        ULONG lane_mask = 0;
        ULONG lane;
        unsigned char packed_result[32];

        if (operation == _FpCodeCompare)
            collect_cmp_packed_single_lane_flags(compare_predicate, packed_operand1, packed_operand2,
                                                 lane_exception_flags, lane_count);
        else if (addsub_operands)
            collect_addsub_packed_single_lane_flags(packed_operand1, packed_operand2,
                                                    lane_exception_flags, lane_count);
        else if (horizontal_operands)
            collect_horizontal_packed_single_lane_flags(packed_operand1, packed_operand2,
                                                        operation, lane_exception_flags,
                                                        lane_count);
        else if (operation == _FpCodeRound)
            collect_round_packed_single_lane_flags(packed_operand2, round_mode,
                                                   lane_exception_flags, lane_count);
        else
            collect_packed_single_lane_flags(operation, packed_operand1, packed_operand2,
                                             lane_exception_flags, lane_count);
        for (lane = 0; lane < lane_count; lane++)
        {
            if (lane_exception_flags[lane] & enable_flags)
                lane_mask |= 1U << lane;
        }
        if (!lane_mask)
            lane_mask = 1U << packed_lane;
        if (operation == _FpCodeCompare)
        {
            evaluate_cmp_packed_single_result(compare_predicate, packed_operand1, packed_operand2,
                                              packed_result, lane_count);
            if (source_memory)
            {
                if (compare_predicate > 7 &&
                    cmp_packed_single_legacy_quiet_invalid(compare_predicate, packed_operand1,
                                                           packed_operand2, lane_exception_flags,
                                                           lane_count))
                {
                    evaluate_cmp_packed_single_exact_result(compare_predicate & 7, packed_operand1,
                                                            packed_operand2, packed_result,
                                                            lane_count);
                    memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
                    if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
                        return EXCEPTION_CONTINUE_SEARCH;
                    context->Rip += instruction_length;
                    return EXCEPTION_CONTINUE_EXECUTION;
                }
                evaluate_cmp_packed_single_exact_result(compare_predicate, packed_operand1,
                                                        packed_operand2, packed_result,
                                                        lane_count);
            }
        }
        else if (addsub_operands)
            evaluate_addsub_packed_single_result(packed_operand1, packed_operand2, packed_result,
                                                      lane_count);
        else if (horizontal_operands)
            evaluate_horizontal_packed_single_result(packed_operand1, packed_operand2,
                                                     operation, packed_result,
                                                     lane_count);
        else if (operation == _FpCodeRound)
            evaluate_round_packed_single_result(packed_operand2, _FpRoundNearest, packed_result,
                                                     lane_count);
        else
            evaluate_packed_single_result(operation, packed_operand1, packed_operand2, packed_result,
                                          lane_count);
        memset(&rec, 0, sizeof(rec));
        for (lane = 0; lane < lane_count; lane++)
        {
            ULONG64 lane_operand1;
            ULONG64 lane_operand2;
            ULONG lane_cause_flags;
            ULONG result_flags;

            if (!(lane_mask & (1U << lane)))
                continue;
            if (horizontal_operands)
                horizontal_single_operands(lane, packed_operand1, packed_operand2,
                                           &lane_operand1, &lane_operand2);
            else
            {
                memcpy(&lane_operand1, packed_operand1 + lane * sizeof(ULONG), sizeof(ULONG));
                memcpy(&lane_operand2, packed_operand2 + lane * sizeof(ULONG), sizeof(ULONG));
                lane_operand1 = (ULONG)lane_operand1;
                lane_operand2 = (ULONG)lane_operand2;
            }
            lane_cause_flags = lane_exception_flags[lane] & enable_flags;
            if (!lane_cause_flags)
                lane_cause_flags = cause_flags;
            if (lane_cause_flags & 4)
                lane_cause_flags &= ~1;
            {
                ULONG64 original_destination = 0;

                memcpy(&original_destination, packed_operand1 + lane * sizeof(ULONG), sizeof(ULONG));
                write_packed_single_record(rec.Bytes, rounding,
                                           addsub_operands ? addsub_single_lane_operation(lane) : operation,
                                           lane_cause_flags, enable_flags, lane_cause_flags,
                                           lane_operand1, lane_operand2, original_destination,
                                           vex_operands && operation == _FpCodeRound);
            }
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if (!(result_flags & 1))
                memcpy(packed_result + lane * sizeof(ULONG),
                       operation == _FpCodeRound ? rec.Bytes + FPIEEE_RESULT_OFFSET :
                       packed_operand1 + lane * sizeof(ULONG), sizeof(ULONG));
            ret = handler((_FPIEEE_RECORD *)rec.Bytes);
            if (ret != EXCEPTION_CONTINUE_EXECUTION)
                return ret;
            result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp32 ||
                 ((operation == _FpCodeFmin || operation == _FpCodeFmax) &&
                  ((result_flags >> 1) & 15) == _FpFormatFp64) ||
                 (operation == _FpCodeCompare &&
                  ((result_flags >> 1) & 15) == _FpFormatCompare)))
                memcpy(packed_result + lane * sizeof(ULONG), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       sizeof(ULONG));
        }
        memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result, 16);
        if (vex_256 && !write_vex256_upper_xmm(context, destination, packed_result + 16))
            return EXCEPTION_CONTINUE_SEARCH;
        context->Rip += instruction_length;
        return ret;
    }
    if (single_to_double_source)
    {
        ULONG source = (ULONG)operand2;
        ULONG conversion_flags = 0;
        ULONG64 converted_result = evaluate_cvtps2pd_lane(source, &conversion_flags);

        if (!(conversion_flags & enable_flags))
        {
            memcpy(&context->FltSave.XmmRegisters[destination].Low, &converted_result,
                   sizeof(converted_result));
            context->Rip += instruction_length;
            return EXCEPTION_CONTINUE_EXECUTION;
        }

        memset(&rec, 0, sizeof(rec));
        write_cvtps2pd_record(rec.Bytes, rounding, conversion_flags & enable_flags,
                              enable_flags, status_flags, source);
        ret = handler((_FPIEEE_RECORD *)rec.Bytes);
        if (ret == EXCEPTION_CONTINUE_EXECUTION)
        {
            ULONG result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);
            ULONG64 continued_result = operand1;

            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp32 ||
                 ((result_flags >> 1) & 15) == _FpFormatFp64))
            {
                continued_result = 0;
                memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(ULONG));
            }
            memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                   sizeof(continued_result));
            if (vex_operands)
                merge_vex_scalar_upper(context, destination, operand1_source, sizeof(continued_result));
            context->Rip += instruction_length;
        }
        return ret;
    }
    if (single_float_source)
    {
        single_float_result = evaluate_double_to_single_result(operand2, operand1, &single_flags);
        if (cause_flags & 4)
            single_float_result = round_double_to_single_precision_result(operand2, rounding);
        else if (cause_flags & 2)
            single_float_result = round_double_to_single_precision_result(operand2, rounding);
        else if (cause_flags & 16)
            single_float_result = destination_operand;
    }
    if (single_integer_source)
    {
        single_result = evaluate_convert_to_single_result(operand2, &single_flags);

        if (!(single_flags & 0x20))
        {
            memcpy(&context->FltSave.XmmRegisters[destination].Low, &single_result,
                   sizeof(single_result));
            if (vex_operands)
                merge_vex_scalar_upper(context, destination, operand1_source, sizeof(single_result));
            context->Rip += instruction_length;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }

    if (operation == _FpCodeSquareRoot || operation == _FpCodeRound || integer_destination || single_float_source)
        operand1 = operand2;
    else if (single_integer_source)
        operand1 = (ULONG)operand2;
    if (reported_cause_flags & 6)
        reported_cause_flags &= ~1;

    memset(&rec, 0, sizeof(rec));
    write_record32(rec.Bytes, 0, rounding | (_FpPrecisionFull << 2) | (operation << 5));
    write_record32(rec.Bytes, 4, reported_cause_flags);
    write_record32(rec.Bytes, 8, enable_flags);
    write_record32(rec.Bytes, 12, status_flags);
    if (single_integer_source || single_float_source)
    {
        write_fpieee_value(rec.Bytes, FPIEEE_OPERAND1_OFFSET, operand1, TRUE,
                           single_integer_source ? _FpFormatI32 :
                           source_memory ? _FpFormatFp32 : _FpFormatFp64);
        write_fpieee_value(rec.Bytes, FPIEEE_OPERAND2_OFFSET, 0, FALSE, 0);
        result_format = single_float_source && (cause_flags & 6) ? _FpFormatFp64 : _FpFormatFp32;
        result = single_integer_source ? single_result : single_float_result;
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result,
                           !single_float_source || !(cause_flags & 16), result_format);
    }
    else
    {
        write_fpieee_value(rec.Bytes, FPIEEE_OPERAND1_OFFSET, operand1, TRUE,
                           (single_float_integer_source || single_float_operands) ?
                           _FpFormatFp32 : _FpFormatFp64);
        write_fpieee_value(rec.Bytes, FPIEEE_OPERAND2_OFFSET,
                           (operation == _FpCodeSquareRoot || operation == _FpCodeRound || integer_destination) ? 0 : operand2,
                           operation != _FpCodeSquareRoot && operation != _FpCodeRound && !integer_destination,
                           (operation == _FpCodeSquareRoot || operation == _FpCodeRound || integer_destination) ? 0 :
                           single_float_operands ? _FpFormatFp32 : _FpFormatFp64);

        result_format = integer_destination ? _FpFormatI32 :
                        single_float_operands ? _FpFormatFp32 : _FpFormatFp64;
        result = integer_destination && (cause_flags & 16) ? integer_destination_initial_bits :
                 integer_destination ? 0 :
                 operation == _FpCodeSquareRoot && (cause_flags & 16) ? original_destination_operand :
                 operation == _FpCodeRound && vex_operands && (cause_flags & 16) ? destination_operand :
                 operand1;
        if (compare_flags_operation)
        {
            result = source_memory ? operand1 : 0;
            write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, FALSE,
                               source_memory ? result_format : 0);
        }
        else
            write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, FALSE, result_format);
    }
    if ((operation == _FpCodeAdd || operation == _FpCodeSubtract ||
         operation == _FpCodeMultiply || operation == _FpCodeDivide) &&
        (cause_flags & 4))
    {
        if (single_float_operands)
        {
            if (operation == _FpCodeAdd)
                result = add_single_result(operand1, operand2, rounding, 192);
            else if (operation == _FpCodeSubtract)
                result = add_single_result(operand1, operand2 ^ (1ULL << 31), rounding, 192);
            else if (operation == _FpCodeDivide)
                result = divide_single_result(operand1, operand2, rounding, 192);
            else
                result = multiply_single_result(operand1, operand2, rounding, 192);
        }
        else if (operation == _FpCodeAdd)
            result = add_result(operand1, operand2, rounding, 1536);
        else if (operation == _FpCodeSubtract)
            result = add_result(operand1, operand2 ^ (1ULL << 63), rounding, 1536);
        else if (operation == _FpCodeDivide)
            result = divide_result(operand1, operand2, rounding, 1536);
        else
            result = multiply_result(operand1, operand2, rounding, 1536);
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, TRUE,
                           single_float_operands ? result_format : _FpFormatFp64);
    }
    else if (operation == _FpCodeSquareRoot && (cause_flags & 1))
    {
        result = single_float_operands ? evaluate_sqrt_single_result(operand2) :
                 evaluate_sqrt_result(operand2);
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, TRUE, result_format);
    }
    else if (integer_destination && (cause_flags & 1))
    {
        result = single_float_integer_source ? evaluate_convert_single_result((ULONG)operand2, operation == _FpCodeConvertTrunc) :
                 evaluate_convert_result(operand2, operation == _FpCodeConvertTrunc);
        if (!single_float_integer_source)
            result |= integer_destination_initial_bits & 0xffffffff00000000ULL;
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, TRUE, result_format);
    }
    else if (operation == _FpCodeMultiply && (cause_flags & 3))
    {
        if (single_float_operands)
        {
            result = cause_flags == 1 ? evaluate_muldiv_single_result(operand1, operand2, TRUE) :
                     multiply_single_result(operand1, operand2, rounding, (cause_flags & 2) ? -192 : 0);
        }
        else
        {
            result = multiply_result(operand1, operand2, rounding, (cause_flags & 2) ? -1536 : 0);
        }
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, TRUE,
                           single_float_operands ? result_format : _FpFormatFp64);
    }
    else if (operation == _FpCodeAdd &&
             ((cause_flags & 1) || (cause_flags & 2)))
    {
        if (single_float_operands)
        {
            result = cause_flags == 1 ? evaluate_addsub_single_result(operand1, operand2, TRUE) :
                     addsub_single_underflow_result(operand1, operand2, TRUE, rounding);
        }
        else
        {
            result = cause_flags == 1 ? evaluate_addsub_result(operand1, operand2, TRUE) :
                     addsub_double_underflow_result(operand1, operand2, TRUE, rounding);
        }
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, TRUE, result_format);
    }
    else if (operation == _FpCodeSubtract &&
             ((cause_flags & 1) || (cause_flags & 2)))
    {
        if (single_float_operands)
        {
            result = cause_flags == 1 ? evaluate_addsub_single_result(operand1, operand2, FALSE) :
                     addsub_single_underflow_result(operand1, operand2, FALSE, rounding);
        }
        else
        {
            result = cause_flags == 1 ? evaluate_addsub_result(operand1, operand2, FALSE) :
                     addsub_double_underflow_result(operand1, operand2, FALSE, rounding);
        }
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, TRUE, result_format);
    }
    else if (operation == _FpCodeDivide && (cause_flags & 3))
    {
        if (single_float_operands)
        {
            result = cause_flags == 1 ? evaluate_muldiv_single_result(operand1, operand2, FALSE) :
                     divide_single_result(operand1, operand2, rounding, (cause_flags & 2) ? -192 : 0);
        }
        else
        {
            result = divide_result(operand1, operand2, rounding, (cause_flags & 2) ? -1536 : 0);
        }
        write_fpieee_value(rec.Bytes, FPIEEE_RESULT_OFFSET, result, TRUE,
                           single_float_operands ? result_format : _FpFormatFp64);
    }

    ret = handler((_FPIEEE_RECORD *)rec.Bytes);
    if (ret == EXCEPTION_CONTINUE_EXECUTION)
    {
        ULONG result_flags = read_record32(rec.Bytes, FPIEEE_RESULT_OFFSET + 16);

        if (operation == _FpCodeRound)
        {
            if (single_float_operands)
            {
                ULONG64 continued_result = 0;

                memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(ULONG));
                memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                       sizeof(continued_result));
                scalar_result_written = TRUE;
            }
            else
            {
                memcpy(&context->FltSave.XmmRegisters[destination].Low,
                       rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(result));
                scalar_result_written = TRUE;
            }
        }
        else if (operation == _FpCodeCompare && vex_operands && !compare_flags_operation &&
                 !(result_flags & 1))
        {
            if (single_float_operands)
            {
                ULONG64 continued_result = 0;

                memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(ULONG));
                memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                       sizeof(continued_result));
            }
            else
            {
                memcpy(&context->FltSave.XmmRegisters[destination].Low,
                       rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(result));
            }
            scalar_result_written = TRUE;
        }
        else if (vex_operands && !(result_flags & 1) &&
                 (operation == _FpCodeAdd || operation == _FpCodeSubtract ||
                  operation == _FpCodeMultiply || operation == _FpCodeDivide ||
                  operation == _FpCodeFmin || operation == _FpCodeFmax))
        {
            if (single_float_operands)
            {
                ULONG continued_result;

                memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(continued_result));
                memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                       sizeof(continued_result));
            }
            else
            {
                memcpy(&context->FltSave.XmmRegisters[destination].Low,
                       rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(result));
            }
            scalar_result_written = TRUE;
        }
        else if (integer_destination)
        {
            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp32 ||
                 ((result_flags >> 1) & 15) == _FpFormatFp64 ||
                 ((result_flags >> 1) & 15) == _FpFormatI32))
            {
                ULONG continued_result;

                memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(continued_result));
                write_context_gp_register(context, destination, continued_result);
            }
            else if (!(result_flags & 1) && (cause_flags & 16))
                write_context_gp_register(context, destination, (ULONG)integer_destination_initial_bits);
        }
        else if (single_integer_source)
        {
            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp32 ||
                 ((result_flags >> 1) & 15) == _FpFormatFp64 ||
                 ((result_flags >> 1) & 15) == _FpFormatI32))
            {
                ULONG continued_result;

                memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(continued_result));
                memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                       sizeof(continued_result));
                scalar_result_written = TRUE;
            }
        }
        else if (single_float_source)
        {
            ULONG continued_result;

            memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(continued_result));
            result = continued_result;
            memcpy(&context->FltSave.XmmRegisters[destination].Low, &result, sizeof(result));
        }
        else if (packed_single_operands)
        {
            if ((result_flags & 1) && ((result_flags >> 1) & 15) == _FpFormatFp32)
            {
                unsigned char packed_result[16];

                evaluate_packed_single_result(operation, packed_operand1, packed_operand2, packed_result, 4);
                memcpy(packed_result + packed_lane * sizeof(ULONG), rec.Bytes + FPIEEE_RESULT_OFFSET,
                       sizeof(ULONG));
                memcpy(&context->FltSave.XmmRegisters[destination].Low, packed_result,
                       sizeof(packed_result));
            }
        }
        else if (single_float_operands && !compare_flags_operation)
        {
            if ((result_flags & 1) &&
                (((result_flags >> 1) & 15) == _FpFormatFp32 ||
                 ((operation == _FpCodeFmin || operation == _FpCodeFmax) &&
                  ((result_flags >> 1) & 15) == _FpFormatFp64) ||
                 (operation == _FpCodeCompare &&
                  ((result_flags >> 1) & 15) == _FpFormatCompare)))
            {
                ULONG continued_result;

                memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(continued_result));
                memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                       sizeof(continued_result));
                scalar_result_written = TRUE;
            }
        }
        else if (!compare_flags_operation && (result_flags & 1) &&
                 operation == _FpCodeCompare &&
                 ((result_flags >> 1) & 15) == _FpFormatCompare)
        {
            ULONG continued_result;

            memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(continued_result));
            memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                   sizeof(continued_result));
            scalar_result_written = TRUE;
        }
        else if ((result_flags & 1) && ((result_flags >> 1) & 15) == _FpFormatFp32 &&
                 (operation == _FpCodeFmin || operation == _FpCodeFmax))
        {
            ULONG continued_result;

            memcpy(&continued_result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(continued_result));
            memcpy(&context->FltSave.XmmRegisters[destination].Low, &continued_result,
                   sizeof(continued_result));
            scalar_result_written = TRUE;
        }
        else if (!compare_flags_operation && (result_flags & 1) &&
                 ((result_flags >> 1) & 15) == _FpFormatFp64)
        {
            memcpy(&result, rec.Bytes + FPIEEE_RESULT_OFFSET, sizeof(result));
            memcpy(&context->FltSave.XmmRegisters[destination].Low, &result, sizeof(result));
            scalar_result_written = TRUE;
        }
        if (vex_operands && scalar_result_written && operation != _FpCodeSquareRoot)
        {
            ULONG scalar_size = single_float_operands || single_integer_source || single_float_source ?
                                sizeof(ULONG) : sizeof(ULONG64);

            merge_vex_scalar_upper(context, destination, operand1_source, scalar_size);
        }
        context->Rip += instruction_length;
    }
    return ret;
}

#if _MSVCR_VER>=110 && _MSVCR_VER<=120
/* FIXME: winnt.h does not declare RtlVirtualUnwind2 */
NTSYSAPI NTSTATUS WINAPI RtlVirtualUnwind2(ULONG,ULONG_PTR,ULONG_PTR,RUNTIME_FUNCTION*,CONTEXT*,BOOLEAN*,void**,ULONG_PTR*,KNONVOLATILE_CONTEXT_POINTERS*,ULONG_PTR*,ULONG_PTR*,PEXCEPTION_ROUTINE*,ULONG);

/*********************************************************************
 *  __crtCapturePreviousContext (MSVCR110.@)
 */
void __cdecl __crtCapturePreviousContext( CONTEXT *ctx )
{
    UNWIND_HISTORY_TABLE table;
    RUNTIME_FUNCTION *func;
    PEXCEPTION_ROUTINE handler;
    ULONG_PTR frame, base;
    void *data;
    ULONG i;

    RtlCaptureContext( ctx );
    for (i = 0; i < 2; i++)
    {
        if (!(func = RtlLookupFunctionEntry( ctx->Rip, &base, &table ))) break;
        if (RtlVirtualUnwind2( UNW_FLAG_NHANDLER, base, ctx->Rip, func, ctx, NULL,
                               &data, &frame, NULL, NULL, NULL, &handler, 0 )) break;
        if (!ctx->Rip) break;
        if (!frame) break;
    }
}
#endif

#endif  /* __x86_64__ */
