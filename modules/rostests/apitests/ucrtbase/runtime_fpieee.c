/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate IEEE floating-point exception filtering
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <winternl.h>
#include <ntstatus.h>
#include <excpt.h>
#include <errno.h>
#include <fcntl.h>
#include <float.h>
#include <fpieee.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef int (__cdecl *FPIEEE_FLT_FN)(unsigned long, EXCEPTION_POINTERS *, _FpieeFltHandlerType);

static const char TraceName[] = "ucrtbase-fpieee.trace";
static volatile double DivideSink;

static void StoreDivideSinkBits( unsigned long long Output )
{
    double Value;

    memcpy(&Value, &Output, sizeof(Value));
    DivideSink = Value;
}
static unsigned int HandlerCount;
static unsigned int HandlerRounding;
static unsigned int HandlerPrecision;
static unsigned int HandlerOperation;
static unsigned int HandlerCause;
static unsigned int HandlerEnable;
static unsigned int HandlerStatus;
static unsigned int HandlerOperand1Valid;
static unsigned int HandlerOperand1Format;
static unsigned long long HandlerOperand1Bits;
static unsigned int HandlerOperand2Valid;
static unsigned int HandlerOperand2Format;
static unsigned long long HandlerOperand2Bits;
static unsigned int HandlerResultValid;
static unsigned int HandlerResultFormat;
static unsigned long long HandlerResultBits;
static unsigned int NonfloatCount;
static int NonfloatResult;
static int FloatResult;
static unsigned long FilterExceptionCode;
static int ResumeMode;
static int MemoryMode;
static int MemoryRoundMode;
static int CanonicalResultMode;
static int MultiplyMode;
static int AddMode;
static int SubtractMode;
static int DivideOverflowMode;
static int InvalidMode;
static int InexactMode;
static int UnderflowMode;
static int KeepResultMode;
static int ConvertMode;
static int SingleFixResultMode;
static int DoubleFixResultMode;
static int DoubleFractionFixResultMode;
static int ConvertFixResultMode;
static int CompareFixResultMode;
static int RawRecordMode;
static int FirstRecordMode;
static int SecondRecordMode;
static unsigned char HandlerRecordBytes[112];
static unsigned char FirstHandlerRecordBytes[112];
static unsigned char SecondHandlerRecordBytes[112];

#define FPIEEE_RESULT_VALUE_OFFSET 80
#define FPIEEE_RESULT_FLAGS_OFFSET 96

#if defined(_M_AMD64)
static void SetMxcsrRoundingMode(unsigned int RoundingMode);
#endif

static void WriteTrace(const char *Text)
{
    int fd = _open(TraceName, _O_WRONLY | _O_CREAT | _O_APPEND, _S_IREAD | _S_IWRITE);
    if (fd >= 0)
    {
        _write(fd, Text, (unsigned int)strlen(Text));
        _close(fd);
    }
}

static FPIEEE_FLT_FN ResolveFpieeeFlt(void)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");

    if (Ucrtbase == NULL)
        return NULL;
    return (FPIEEE_FLT_FN)GetProcAddress(Ucrtbase, "_fpieee_flt");
}

static unsigned int ExceptionFlags(_FPIEEE_EXCEPTION_FLAGS Flags)
{
    return (Flags.Inexact ? 1u : 0u) |
           (Flags.Underflow ? 2u : 0u) |
           (Flags.Overflow ? 4u : 0u) |
           (Flags.ZeroDivide ? 8u : 0u) |
           (Flags.InvalidOperation ? 16u : 0u);
}

static int __cdecl FpieeeHandler(_FPIEEE_RECORD *Record)
{
    HandlerCount++;
    if (Record == NULL)
        return EXCEPTION_EXECUTE_HANDLER;

    HandlerRounding = Record->RoundingMode;
    HandlerPrecision = Record->Precision;
    HandlerOperation = Record->Operation;
    HandlerCause = ExceptionFlags(Record->Cause);
    HandlerEnable = ExceptionFlags(Record->Enable);
    HandlerStatus = ExceptionFlags(Record->Status);
    HandlerOperand1Valid = Record->Operand1.OperandValid;
    HandlerOperand1Format = Record->Operand1.Format;
    HandlerOperand1Bits = Record->Operand1.OperandValid ? (unsigned long long)Record->Operand1.Value.Q64Value : 0;
    HandlerOperand2Valid = Record->Operand2.OperandValid;
    HandlerOperand2Format = Record->Operand2.Format;
    HandlerOperand2Bits = Record->Operand2.OperandValid ? (unsigned long long)Record->Operand2.Value.Q64Value : 0;
    HandlerResultValid = Record->Result.OperandValid;
    HandlerResultFormat = Record->Result.Format;
    HandlerResultBits = Record->Result.OperandValid ? (unsigned long long)Record->Result.Value.Q64Value : 0;
    memcpy(HandlerRecordBytes, Record, sizeof(HandlerRecordBytes));
    if (MemoryRoundMode || CanonicalResultMode)
    {
        HandlerResultValid = 0;
        HandlerResultFormat = 0;
        HandlerResultBits = 0;
        memset(HandlerRecordBytes + FPIEEE_RESULT_VALUE_OFFSET, 0,
               sizeof(HandlerRecordBytes) - FPIEEE_RESULT_VALUE_OFFSET);
    }
    if (HandlerCount == 1)
        memcpy(FirstHandlerRecordBytes, HandlerRecordBytes, sizeof(FirstHandlerRecordBytes));
    else if (HandlerCount == 2)
        memcpy(SecondHandlerRecordBytes, HandlerRecordBytes, sizeof(SecondHandlerRecordBytes));
    if (ResumeMode)
    {
        if (!KeepResultMode)
        {
            Record->Result.OperandValid = 1;
            if (SingleFixResultMode)
            {
                float FixedResult = 3.5f;
                unsigned int ResultFlags = 1 | (_FpFormatFp32 << 1);

                memcpy((unsigned char *)Record + FPIEEE_RESULT_VALUE_OFFSET, &FixedResult, sizeof(FixedResult));
                memcpy((unsigned char *)Record + FPIEEE_RESULT_FLAGS_OFFSET, &ResultFlags, sizeof(ResultFlags));
            }
            else if (DoubleFractionFixResultMode)
            {
                double FixedResult = 2.5000000001;
                unsigned int ResultFlags = 1 | (_FpFormatFp64 << 1);

                memcpy((unsigned char *)Record + FPIEEE_RESULT_VALUE_OFFSET, &FixedResult, sizeof(FixedResult));
                memcpy((unsigned char *)Record + FPIEEE_RESULT_FLAGS_OFFSET, &ResultFlags, sizeof(ResultFlags));
            }
            else if (DoubleFixResultMode)
            {
                double FixedResult = 2.5;
                unsigned int ResultFlags = 1 | (_FpFormatFp64 << 1);

                memcpy((unsigned char *)Record + FPIEEE_RESULT_VALUE_OFFSET, &FixedResult, sizeof(FixedResult));
                memcpy((unsigned char *)Record + FPIEEE_RESULT_FLAGS_OFFSET, &ResultFlags, sizeof(ResultFlags));
            }
            else if (ConvertFixResultMode)
            {
                int FixedResult = (int)0x92345678u;
                unsigned int ResultFlags = 1 | (_FpFormatI32 << 1);

                memcpy((unsigned char *)Record + FPIEEE_RESULT_VALUE_OFFSET, &FixedResult, sizeof(FixedResult));
                memcpy((unsigned char *)Record + FPIEEE_RESULT_FLAGS_OFFSET, &ResultFlags, sizeof(ResultFlags));
            }
            else if (CompareFixResultMode)
            {
                unsigned int FixedResult = (unsigned int)(CompareFixResultMode - 1);
                unsigned int ResultFlags = 1 | (_FpFormatCompare << 1);

                memcpy((unsigned char *)Record + FPIEEE_RESULT_VALUE_OFFSET, &FixedResult, sizeof(FixedResult));
                memcpy((unsigned char *)Record + FPIEEE_RESULT_FLAGS_OFFSET, &ResultFlags, sizeof(ResultFlags));
            }
            else if (ConvertMode)
            {
                Record->Result.Format = _FpFormatI32;
                Record->Result.Value.Q64Value = 0x12345678;
            }
            else
            {
                Record->Result.Format = _FpFormatFp64;
                Record->Result.Value.Fp64Value = 2.5;
            }
        }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

static int FpieeeFilter(FPIEEE_FLT_FN FpieeeFlt, unsigned long ExceptionCode, EXCEPTION_POINTERS *ExceptionInfo)
{
    FilterExceptionCode = ExceptionCode;
    HandlerCount = 0;
    NonfloatResult = FpieeeFlt(STATUS_ACCESS_VIOLATION, ExceptionInfo, FpieeeHandler);
    NonfloatCount = HandlerCount;
    HandlerCount = 0;
    FloatResult = FpieeeFlt(ExceptionCode, ExceptionInfo, FpieeeHandler);
    if (ResumeMode && FloatResult != EXCEPTION_CONTINUE_SEARCH)
        return FloatResult;
    return EXCEPTION_EXECUTE_HANDLER;
}

DECLSPEC_NOINLINE
static void TriggerX87AddInexact(int Unmask)
{
#if defined(_M_AMD64)
    static volatile double Left = 1.1;
    static volatile double Right = 0.2;
    unsigned short Control = 0;

    if (Unmask)
    {
        __asm__ __volatile__("fstcw %0" : "=m" (Control) :: "memory");
        Control &= ~0x20;
        __asm__ __volatile__("fldcw %0" :: "m" (Control) : "memory");
    }
    __asm__ __volatile__("fldl %[left]\n\t"
                         "faddl %[right]\n\t"
                         "fstpl %[sink]\n\t"
                         "fwait"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerX87DivideByZero(void)
{
#if defined(_M_AMD64)
    static volatile double Left = 1.1;
    static volatile double Right = 0.0;
    unsigned short Control = 0;

    __asm__ __volatile__("fstcw %0" : "=m" (Control) :: "memory");
    Control &= ~0x4;
    __asm__ __volatile__("fldcw %0" :: "m" (Control) : "memory");
    __asm__ __volatile__("fldl %[left]\n\t"
                         "fdivl %[right]\n\t"
                         "fstpl %[sink]\n\t"
                         "fwait"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerScalarCompareSingleInvalid(int Unordered, int QuietNan, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x111111113fc00000ULL;
    static volatile unsigned int SignalingNanSource = 0x7f800001U;
    static volatile unsigned int QuietNanSource = 0x7fc00001U;
    const volatile unsigned int *Source = QuietNan ? &QuietNanSource : &SignalingNanSource;

    if (Memory)
    {
        if (Unordered)
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "xorl %%eax, %%eax\n\t"
                                 "incl %%eax\n\t"
                                 "ucomiss %[source], %%xmm0\n\t"
                                 "pushfq\n\t"
                                 "popq %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination), [source] "m" (*Source)
                                 : "rax", "xmm0", "memory", "cc");
        else
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "xorl %%eax, %%eax\n\t"
                                 "incl %%eax\n\t"
                                 "comiss %[source], %%xmm0\n\t"
                                 "pushfq\n\t"
                                 "popq %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination), [source] "m" (*Source)
                                 : "rax", "xmm0", "memory", "cc");
    }
    else if (Unordered)
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movss %[source], %%xmm1\n\t"
                             "xorl %%eax, %%eax\n\t"
                             "incl %%eax\n\t"
                             "ucomiss %%xmm1, %%xmm0\n\t"
                             "pushfq\n\t"
                             "popq %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination), [source] "m" (*Source)
                             : "rax", "xmm0", "xmm1", "memory", "cc");
    else
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movss %[source], %%xmm1\n\t"
                             "xorl %%eax, %%eax\n\t"
                             "incl %%eax\n\t"
                             "comiss %%xmm1, %%xmm0\n\t"
                             "pushfq\n\t"
                             "popq %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination), [source] "m" (*Source)
                             : "rax", "xmm0", "xmm1", "memory", "cc");
#else
    (void)Unordered;
    (void)QuietNan;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerScalarCompareDoubleInvalid(int Unordered, int QuietNan, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x3ff8000000000000ULL;
    static volatile unsigned long long SignalingNanSource = 0x7ff0000000000001ULL;
    static volatile unsigned long long QuietNanSource = 0x7ff8000000000001ULL;
    const volatile unsigned long long *Source = QuietNan ? &QuietNanSource : &SignalingNanSource;

    if (Memory)
    {
        if (Unordered)
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "xorl %%eax, %%eax\n\t"
                                 "incl %%eax\n\t"
                                 "ucomisd %[source], %%xmm0\n\t"
                                 "pushfq\n\t"
                                 "popq %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination), [source] "m" (*Source)
                                 : "rax", "xmm0", "memory", "cc");
        else
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "xorl %%eax, %%eax\n\t"
                                 "incl %%eax\n\t"
                                 "comisd %[source], %%xmm0\n\t"
                                 "pushfq\n\t"
                                 "popq %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination), [source] "m" (*Source)
                                 : "rax", "xmm0", "memory", "cc");
    }
    else if (Unordered)
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movsd %[source], %%xmm1\n\t"
                             "xorl %%eax, %%eax\n\t"
                             "incl %%eax\n\t"
                             "ucomisd %%xmm1, %%xmm0\n\t"
                             "pushfq\n\t"
                             "popq %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination), [source] "m" (*Source)
                             : "rax", "xmm0", "xmm1", "memory", "cc");
    else
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movsd %[source], %%xmm1\n\t"
                             "xorl %%eax, %%eax\n\t"
                             "incl %%eax\n\t"
                             "comisd %%xmm1, %%xmm0\n\t"
                             "pushfq\n\t"
                             "popq %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination), [source] "m" (*Source)
                             : "rax", "xmm0", "xmm1", "memory", "cc");
#else
    (void)Unordered;
    (void)QuietNan;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCompareSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x111111113fc00000ULL;
    static volatile unsigned int Source = 0x7f800001U;

    __asm__ __volatile__("movsd %[destination], %%xmm3\n\t"
                         "movss %[source], %%xmm4\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "incl %%eax\n\t"
                         "vcomiss %%xmm4, %%xmm3\n\t"
                         "pushfq\n\t"
                         "popq %%rax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination), [source] "m" (Source)
                         : "rax", "xmm3", "xmm4", "memory", "cc");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCompareDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x3ff8000000000000ULL;
    static volatile unsigned long long Source = 0x7ff0000000000001ULL;

    __asm__ __volatile__("movsd %[destination], %%xmm3\n\t"
                         "movsd %[source], %%xmm4\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "incl %%eax\n\t"
                         "vucomisd %%xmm4, %%xmm3\n\t"
                         "pushfq\n\t"
                         "popq %%rax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination), [source] "m" (Source)
                         : "rax", "xmm3", "xmm4", "memory", "cc");
#else
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_CMP_SINGLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                                 #instruction " %[source], %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (Destination), [source] "m" (*Source) \
                                 : "xmm0", "memory"); \
        else \
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                                 "movss %[source], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (Destination), [source] "m" (*Source) \
                                 : "xmm0", "xmm1", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerScalarCmpSingleInvalid(int Predicate, int QuietNan, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x111111113fc00000ULL;
    static volatile unsigned int SignalingNanSource = 0x7f800001U;
    static volatile unsigned int QuietNanSource = 0x7fc00001U;
    const volatile unsigned int *Source = QuietNan ? &QuietNanSource : &SignalingNanSource;

    if (Predicate == 0)
        TRIGGER_CMP_SINGLE(cmpeqss);
    else if (Predicate == 3)
        TRIGGER_CMP_SINGLE(cmpunordss);
    else
        TRIGGER_CMP_SINGLE(cmpltss);
#else
    (void)Predicate;
    (void)QuietNan;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_CMP_DOUBLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                                 #instruction " %[source], %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (Destination), [source] "m" (*Source) \
                                 : "xmm0", "memory"); \
        else \
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                                 "movsd %[source], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (Destination), [source] "m" (*Source) \
                                 : "xmm0", "xmm1", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerScalarCmpDoubleInvalid(int Predicate, int QuietNan, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x3ff8000000000000ULL;
    static volatile unsigned long long SignalingNanSource = 0x7ff0000000000001ULL;
    static volatile unsigned long long QuietNanSource = 0x7ff8000000000001ULL;
    const volatile unsigned long long *Source = QuietNan ? &QuietNanSource : &SignalingNanSource;

    if (Predicate == 0)
        TRIGGER_CMP_DOUBLE(cmpeqsd);
    else if (Predicate == 3)
        TRIGGER_CMP_DOUBLE(cmpunordsd);
    else
        TRIGGER_CMP_DOUBLE(cmpltsd);
#else
    (void)Predicate;
    (void)QuietNan;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_PACKED_CMP_SINGLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 #instruction " %[source], %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "memory"); \
        else \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 "movdqa %[source], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm1", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerPackedCmpSingleInvalid(int Predicate, int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0NanSource[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1NanSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x7f800001U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int BothNanSource[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x7f800001U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0QuietNanSource[4] __attribute__((aligned(16))) =
        { 0x7fc00001U, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int QuietNanSource[4] __attribute__((aligned(16))) =
        { 0x7fc00001U, 0x7fc00001U, 0x3f800000U, 0x3f800000U };
    const volatile unsigned int *D = Destination;
    const volatile unsigned int *S = Kind == 1 ? Lane1NanSource :
                                     Kind == 2 ? BothNanSource :
                                     Kind == 3 ? QuietNanSource :
                                     Kind == 4 ? Lane0QuietNanSource : Lane0NanSource;

    if (Predicate == 0)
        TRIGGER_PACKED_CMP_SINGLE(cmpeqps);
    else if (Predicate == 3)
        TRIGGER_PACKED_CMP_SINGLE(cmpunordps);
    else
        TRIGGER_PACKED_CMP_SINGLE(cmpltps);
#else
    (void)Predicate;
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_PACKED_CMP_DOUBLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 #instruction " %[source], %%xmm0\n\t" \
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "memory"); \
        else \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 "movdqa %[source], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0\n\t" \
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm1", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerPackedCmpDoubleInvalid(int Predicate, int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane0NanSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Lane1NanSource[2] __attribute__((aligned(16))) =
        { 0x4008000000000000ULL, 0x7ff0000000000001ULL };
    static volatile unsigned long long BothNanSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x7ff0000000000001ULL };
    static volatile unsigned long long Lane0QuietNanSource[2] __attribute__((aligned(16))) =
        { 0x7ff8000000000001ULL, 0x4008000000000000ULL };
    static volatile unsigned long long QuietNanSource[2] __attribute__((aligned(16))) =
        { 0x7ff8000000000001ULL, 0x7ff8000000000001ULL };
    const volatile unsigned long long *D = Destination;
    const volatile unsigned long long *S = Kind == 1 ? Lane1NanSource :
                                           Kind == 2 ? BothNanSource :
                                           Kind == 3 ? QuietNanSource :
                                           Kind == 4 ? Lane0QuietNanSource : Lane0NanSource;

    if (Predicate == 0)
        TRIGGER_PACKED_CMP_DOUBLE(cmpeqpd);
    else if (Predicate == 3)
        TRIGGER_PACKED_CMP_DOUBLE(cmpunordpd);
    else
        TRIGGER_PACKED_CMP_DOUBLE(cmpltpd);
#else
    (void)Predicate;
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}


DECLSPEC_NOINLINE
static void TriggerVexConvertSingleToDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    static volatile unsigned long long First[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x1122334455667788ULL };
    static volatile unsigned int Source = 0x7f800001U;

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[first], %%xmm1\n\t"
                         "movss %[source], %%xmm2\n\t"
                         "vcvtss2sd %%xmm2, %%xmm1, %%xmm0\n\t"
                         "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [first] "m" (First[0]), [source] "m" (Source)
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexConvertDoubleToSingleInvalid(int Invalid)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned int First[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long Source = Invalid ? 0x7ff0000000000001ULL :
                                           0x3ff199999999999aULL;

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[first], %%xmm1\n\t"
                         "movsd %[source], %%xmm2\n\t"
                         "vcvtsd2ss %%xmm2, %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [first] "m" (First[0]), [source] "m" (Source)
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Invalid;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexSqrtScalar(int Single, int Invalid, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleInexact = 0x40000000U;
    static volatile unsigned int SingleInvalid = 0xc0000000U;
    static volatile unsigned long long DoubleInexact = 0x4000000000000000ULL;
    static volatile unsigned long long DoubleInvalid = 0xc000000000000000ULL;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x11223344U, 0x55667788U, 0x99aabbccU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    static volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x1122334455667788ULL };
    const volatile void *Input = Single ? (Invalid ? (const volatile void *)&SingleInvalid :
                                                     (const volatile void *)&SingleInexact) :
                                          (Invalid ? (const volatile void *)&DoubleInvalid :
                                                     (const volatile void *)&DoubleInexact);

    if (Single)
    {
        if (Memory)
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "vsqrtss %[value], %%xmm1, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D32[0]), [first] "m" (First32[0]),
                                   [value] "m" (*(const volatile unsigned int *)Input)
                                 : "xmm0", "xmm1", "memory");
        else
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "movss %[value], %%xmm2\n\t"
                                 "vsqrtss %%xmm2, %%xmm1, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D32[0]), [first] "m" (First32[0]),
                                   [value] "m" (*(const volatile unsigned int *)Input)
                                 : "xmm0", "xmm1", "xmm2", "memory");
    }
    else
    {
        if (Memory)
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "vsqrtsd %[value], %%xmm1, %%xmm0\n\t"
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D64[0]), [first] "m" (First64[0]),
                                   [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "xmm0", "xmm1", "memory");
        else
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "movsd %[value], %%xmm2\n\t"
                                 "vsqrtsd %%xmm2, %%xmm1, %%xmm0\n\t"
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D64[0]), [first] "m" (First64[0]),
                                   [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "xmm0", "xmm1", "xmm2", "memory");
    }
#else
    (void)Single;
    (void)Invalid;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCmpScalarSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned int First[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x11223344U, 0x55667788U, 0x99aabbccU };
    static volatile unsigned int Source = 0x7f800001U;

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[first], %%xmm1\n\t"
                         "movss %[source], %%xmm2\n\t"
                         "vcmpltss %%xmm2, %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [first] "m" (First[0]), [source] "m" (Source)
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCmpScalarDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    static volatile unsigned long long First[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x1122334455667788ULL };
    static volatile unsigned long long Source = 0x7ff0000000000001ULL;

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[first], %%xmm1\n\t"
                         "movsd %[source], %%xmm2\n\t"
                         "vcmpltsd %%xmm2, %%xmm1, %%xmm0\n\t"
                         "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [first] "m" (First[0]), [source] "m" (Source)
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCmpSingle128Invalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x40400000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[source], %%xmm1\n\t"
                         "vcmpltps %%xmm1, %%xmm0, %%xmm2\n\t"
                         "movq %%xmm2, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCmpDouble128Invalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4008000000000000ULL };

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[source], %%xmm1\n\t"
                         "vcmpltpd %%xmm1, %%xmm0, %%xmm2\n\t"
                         "pshufd $0xd, %%xmm2, %%xmm2\n\t"
                         "movq %%xmm2, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCmpSingle256UpperInvalid(int Lane45)
{
#if defined(_M_AMD64)
    unsigned int D[8] __attribute__((aligned(32))) =
        { 0x3fc00000U, 0x40000000U, 0x3f800000U, 0x3f800000U,
          0x3fc00000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    unsigned int S[8] __attribute__((aligned(32))) =
        { 0x40400000U, 0x40400000U, 0x3f800000U, 0x3f800000U,
          0x40400000U, 0x40400000U, 0x3f800000U, 0x3f800000U };

    S[Lane45 ? 5 : 4] = 0x7f800001U;
    __asm__ __volatile__("vmovdqu %[destination], %%ymm0\n\t"
                         "vmovdqu %[source], %%ymm1\n\t"
                         "vcmpltps %%ymm1, %%ymm0, %%ymm2\n\t"
                         "vextractf128 $1, %%ymm2, %%xmm4\n\t"
                         "movq %%xmm4, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "xmm2", "xmm4", "memory");
#else
    (void)Lane45;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCmpDouble256UpperInvalid(int Lane23)
{
#if defined(_M_AMD64)
    unsigned long long D[4] __attribute__((aligned(32))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL,
          0x3ff8000000000000ULL, 0x4000000000000000ULL };
    unsigned long long S[4] __attribute__((aligned(32))) =
        { 0x4008000000000000ULL, 0x4008000000000000ULL,
          0x4008000000000000ULL, 0x4008000000000000ULL };

    S[Lane23 == 3 ? 3 : 2] = 0x7ff0000000000001ULL;
    __asm__ __volatile__("vmovdqu %[destination], %%ymm0\n\t"
                         "vmovdqu %[source], %%ymm1\n\t"
                         "vcmpltpd %%ymm1, %%ymm0, %%ymm2\n\t"
                         "vextractf128 $1, %%ymm2, %%xmm4\n\t"
                         "pshufd $0xd, %%xmm4, %%xmm4\n\t"
                         "movq %%xmm4, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "xmm2", "xmm4", "memory");
#else
    (void)Lane23;
    StoreDivideSinkBits(0);
#endif
}


DECLSPEC_NOINLINE
static void TriggerVexCmpSingle128ExtendedInvalid(int Predicate, int Kind)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0S[4] __attribute__((aligned(16))) =
        { 0x7fc00001U, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1S[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x7fc00001U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0SignalingS[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Tag[4] __attribute__((aligned(16))) =
        { 0x11223344U, 0x55667788U, 0x99aabbccU, 0xddeeff00U };
    const volatile unsigned int *S = Kind == 2 ? Lane0SignalingS :
                                     Kind == 1 ? Lane1S : Lane0S;

    if (Predicate == 0x10)
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vmovdqa %[source], %%xmm1\n\t"
                             "vmovdqa %[tag], %%xmm2\n\t"
                             "vcmpps $0x10, %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0]), [tag] "m" (Tag[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
    else if (Predicate == 0x13)
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vmovdqa %[source], %%xmm1\n\t"
                             "vmovdqa %[tag], %%xmm2\n\t"
                             "vcmpps $0x13, %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0]), [tag] "m" (Tag[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
    else if (Predicate == 0x08)
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vmovdqa %[source], %%xmm1\n\t"
                             "vmovdqa %[tag], %%xmm2\n\t"
                             "vcmpps $0x08, %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0]), [tag] "m" (Tag[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vmovdqa %[source], %%xmm1\n\t"
                             "vmovdqa %[tag], %%xmm2\n\t"
                             "vcmpps $0x1f, %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0]), [tag] "m" (Tag[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Predicate;
    (void)Kind;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexCmpDouble128ExtendedInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x7ff8000000000001ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Tag[2] __attribute__((aligned(16))) =
        { 0x1122334455667788ULL, 0x99aabbccddeeff00ULL };

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[source], %%xmm1\n\t"
                         "vmovdqa %[tag], %%xmm2\n\t"
                         "vcmppd $0x10, %%xmm1, %%xmm0, %%xmm2\n\t"
                         "pshufd $0xd, %%xmm2, %%xmm2\n\t"
                         "movq %%xmm2, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0]), [tag] "m" (Tag[0])
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}


#define TRIGGER_PACKED_SSE_SINGLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 #instruction " %[source], %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "memory"); \
        else \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 "movdqa %[source], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm1", "memory"); \
    } while (0)

#define TRIGGER_ROUND_SCALAR_SINGLE(immediate) \
    __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                         "movss %[source], %%xmm1\n\t" \
                         "roundss $" #immediate ", %%xmm1, %%xmm0\n\t" \
                         "movsd %%xmm0, %[sink]" \
                         : [sink] "=m" (DivideSink) \
                         : [destination] "m" (Destination), [source] "m" (Source) \
                         : "xmm0", "xmm1", "memory")

#define TRIGGER_ROUND_SCALAR_DOUBLE(immediate) \
    __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                         "movsd %[source], %%xmm1\n\t" \
                         "roundsd $" #immediate ", %%xmm1, %%xmm0\n\t" \
                         "movsd %%xmm0, %[sink]" \
                         : [sink] "=m" (DivideSink) \
                         : [destination] "m" (Destination), [source] "m" (Source) \
                         : "xmm0", "xmm1", "memory")

DECLSPEC_NOINLINE
static void TriggerScalarRoundSingleInvalid(int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x111111113f800000ULL;
    static volatile unsigned int Source = 0x7f800001U;

    if (RoundingMode == 0)
        TRIGGER_ROUND_SCALAR_SINGLE(0);
    else if (RoundingMode == 1)
        TRIGGER_ROUND_SCALAR_SINGLE(1);
    else if (RoundingMode == 2)
        TRIGGER_ROUND_SCALAR_SINGLE(2);
    else
        TRIGGER_ROUND_SCALAR_SINGLE(3);
#else
    (void)RoundingMode;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerScalarRoundDoubleInvalid(int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x3ff0000000000000ULL;
    static volatile unsigned long long Source = 0x7ff0000000000001ULL;

    if (RoundingMode == 0)
        TRIGGER_ROUND_SCALAR_DOUBLE(0);
    else if (RoundingMode == 1)
        TRIGGER_ROUND_SCALAR_DOUBLE(1);
    else if (RoundingMode == 2)
        TRIGGER_ROUND_SCALAR_DOUBLE(2);
    else
        TRIGGER_ROUND_SCALAR_DOUBLE(3);
#else
    (void)RoundingMode;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_ROUND_SCALAR_SINGLE_MEMORY(immediate) \
    __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                         "roundss $" #immediate ", %[source], %%xmm0\n\t" \
                         "movd %%xmm0, %[sink]" \
                         : [sink] "=m" (DivideSink) \
                         : [destination] "m" (Destination), [source] "m" (Source) \
                         : "xmm0", "memory")

#define TRIGGER_ROUND_SCALAR_DOUBLE_MEMORY(immediate) \
    __asm__ __volatile__("movsd %[destination], %%xmm0\n\t" \
                         "roundsd $" #immediate ", %[source], %%xmm0\n\t" \
                         "movsd %%xmm0, %[sink]" \
                         : [sink] "=m" (DivideSink) \
                         : [destination] "m" (Destination), [source] "m" (Source) \
                         : "xmm0", "memory")

DECLSPEC_NOINLINE
static void TriggerMemoryScalarRoundSingleInvalid(int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x111111113f800000ULL;
    static volatile unsigned int Source __attribute__((aligned(4))) = 0x7f800001U;

    if (RoundingMode == 0)
        TRIGGER_ROUND_SCALAR_SINGLE_MEMORY(0);
    else if (RoundingMode == 1)
        TRIGGER_ROUND_SCALAR_SINGLE_MEMORY(1);
    else if (RoundingMode == 2)
        TRIGGER_ROUND_SCALAR_SINGLE_MEMORY(2);
    else
        TRIGGER_ROUND_SCALAR_SINGLE_MEMORY(3);
#else
    (void)RoundingMode;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryScalarRoundDoubleInvalid(int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination = 0x3ff0000000000000ULL;
    static volatile unsigned long long Source __attribute__((aligned(8))) = 0x7ff0000000000001ULL;

    if (RoundingMode == 0)
        TRIGGER_ROUND_SCALAR_DOUBLE_MEMORY(0);
    else if (RoundingMode == 1)
        TRIGGER_ROUND_SCALAR_DOUBLE_MEMORY(1);
    else if (RoundingMode == 2)
        TRIGGER_ROUND_SCALAR_DOUBLE_MEMORY(2);
    else
        TRIGGER_ROUND_SCALAR_DOUBLE_MEMORY(3);
#else
    (void)RoundingMode;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRoundSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "roundps $0, %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRoundDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    static volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "roundpd $0, %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedRoundSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x40200000U, 0x40400000U, 0x40600000U };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "roundps $0, %[source], %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedRoundDoubleInvalid(int Compact)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    static volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4004000000000000ULL };

    if (Compact)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "roundpd $0, %[source], %%xmm0\n\t"
                             "psrldq $8, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "roundpd $0, %[source], %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "memory");
#else
    (void)Compact;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRoundSingleLaneExactInvalid(int Lane, int Compact)
{
#if defined(_M_AMD64)
    unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    S[Lane] = 0x7f800001U;
    if (Compact)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "roundps $0, %%xmm1, %%xmm0\n\t"
                             "psrldq $8, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "roundps $0, %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane;
    (void)Compact;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRoundSingleLane2UpInvalid(void)
{
#if defined(_M_AMD64)
    unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x7f800001U, 0x40200000U };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "roundps $3, %%xmm1, %%xmm0\n\t"
                         "psrldq $8, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRoundSingleLane1ControlRoundingInvalid(void)
{
#if defined(_M_AMD64)
    unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x7f800001U, 0x40266666U, 0x40200000U };

    SetMxcsrRoundingMode(1);
    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "roundps $3, %%xmm1, %%xmm0\n\t"
                         "psrldq $8, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRoundDoubleLane0UpInvalid(void)
{
#if defined(_M_AMD64)
    unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4004000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "roundpd $3, %%xmm1, %%xmm0\n\t"
                         "psrldq $8, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRoundDoubleLane1ExactInvalid(void)
{
#if defined(_M_AMD64)
    unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x7ff0000000000001ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "roundpd $0, %%xmm1, %%xmm0\n\t"
                         "psrldq $8, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexRoundScalarSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned int First[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x11223344U, 0x55667788U, 0x99aabbccU };
    static volatile unsigned int Source = 0x7f800001U;

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[first], %%xmm1\n\t"
                         "movss %[source], %%xmm2\n\t"
                         "vroundss $0, %%xmm2, %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [first] "m" (First[0]), [source] "m" (Source)
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexRoundScalarDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    static volatile unsigned long long First[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x1122334455667788ULL };
    static volatile unsigned long long Source = 0x7ff0000000000001ULL;

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[first], %%xmm1\n\t"
                         "movsd %[source], %%xmm2\n\t"
                         "vroundsd $0, %%xmm2, %%xmm1, %%xmm0\n\t"
                         "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [first] "m" (First[0]), [source] "m" (Source)
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexRoundSingle128Invalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x40000000U, 0x40400000U, 0x40800000U };
    static volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x41a00000U, 0x41f00000U, 0x42200000U };

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[source], %%xmm1\n\t"
                         "vroundps $0, %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexRoundDouble128Invalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4034000000000000ULL };

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[source], %%xmm1\n\t"
                         "vroundpd $0, %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexRoundSingle256UpperInvalid(int Lane45)
{
#if defined(_M_AMD64)
    unsigned int D[8] __attribute__((aligned(32))) =
        { 0x3f800000U, 0x40000000U, 0x40400000U, 0x40800000U,
          0x40a00000U, 0x40c00000U, 0x40e00000U, 0x41000000U };
    unsigned int S[8] __attribute__((aligned(32))) =
        { 0x41200000U, 0x41a00000U, 0x41f00000U, 0x42200000U,
          0x42480000U, 0x42700000U, 0x428c0000U, 0x42a00000U };

    S[Lane45 ? 5 : 4] = 0x7f800001U;
    __asm__ __volatile__("vmovdqu %[destination], %%ymm0\n\t"
                         "vmovdqu %[source], %%ymm1\n\t"
                         "vroundps $0, %%ymm1, %%ymm0\n\t"
                         "vextractf128 $1, %%ymm0, %%xmm4\n\t"
                         "movq %%xmm4, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (D[0]), [source] "m" (S[0])
                         : "xmm0", "xmm1", "xmm4", "memory");
#else
    (void)Lane45;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexRoundDouble256UpperInvalid(int Lane23)
{
#if defined(_M_AMD64)
    unsigned long long D[4] __attribute__((aligned(32))) =
        { 0x3ff0000000000000ULL, 0x4000000000000000ULL,
          0x4008000000000000ULL, 0x4010000000000000ULL };
    unsigned long long S[4] __attribute__((aligned(32))) =
        { 0x4024000000000000ULL, 0x4034000000000000ULL,
          0x403e000000000000ULL, 0x4044000000000000ULL };

    S[Lane23 == 3 ? 3 : 2] = 0x7ff0000000000001ULL;
    if (Lane23 == 3)
        __asm__ __volatile__("vmovdqu %[destination], %%ymm0\n\t"
                             "vmovdqu %[source], %%ymm1\n\t"
                             "vroundpd $0, %%ymm1, %%ymm0\n\t"
                             "vextractf128 $1, %%ymm0, %%xmm4\n\t"
                             "psrldq $8, %%xmm4\n\t"
                             "movq %%xmm4, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "xmm4", "memory");
    else
        __asm__ __volatile__("vmovdqu %[destination], %%ymm0\n\t"
                             "vmovdqu %[source], %%ymm1\n\t"
                             "vroundpd $0, %%ymm1, %%ymm0\n\t"
                             "vextractf128 $1, %%ymm0, %%xmm4\n\t"
                             "movq %%xmm4, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "xmm4", "memory");
#else
    (void)Lane23;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddsubSingleInvalid(int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int Lane0InvalidDestination[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0InvalidSource[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1InvalidDestination[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x7f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1InvalidSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0xff800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int BothInvalidDestination[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0x7f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int BothInvalidSource[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0xff800000U, 0x3f800000U, 0x3f800000U };
    const volatile unsigned int *D = Kind == 1 ? Lane1InvalidDestination :
                                     Kind == 2 ? BothInvalidDestination : Lane0InvalidDestination;
    const volatile unsigned int *S = Kind == 1 ? Lane1InvalidSource :
                                     Kind == 2 ? BothInvalidSource : Lane0InvalidSource;

    TRIGGER_PACKED_SSE_SINGLE(addsubps);
#else
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_PACKED_SSE_DOUBLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 #instruction " %[source], %%xmm0\n\t" \
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "memory"); \
        else \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 "movdqa %[source], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0\n\t" \
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm1", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerPackedAddsubDoubleInvalid(int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0InvalidDestination[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane0InvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Lane1InvalidDestination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x7ff0000000000000ULL };
    static volatile unsigned long long Lane1InvalidSource[2] __attribute__((aligned(16))) =
        { 0x4008000000000000ULL, 0xfff0000000000000ULL };
    static volatile unsigned long long BothInvalidDestination[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL };
    static volatile unsigned long long BothInvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0xfff0000000000000ULL };
    const volatile unsigned long long *D = Kind == 1 ? Lane1InvalidDestination :
                                           Kind == 2 ? BothInvalidDestination : Lane0InvalidDestination;
    const volatile unsigned long long *S = Kind == 1 ? Lane1InvalidSource :
                                           Kind == 2 ? BothInvalidSource : Lane0InvalidSource;

    TRIGGER_PACKED_SSE_DOUBLE(addsubpd);
#else
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddsubSingleInexact(int Lane1, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    D[Lane1 ? 1 : 0] = 0x3f8ccccdU;
    S[Lane1 ? 1 : 0] = 0x3e4ccccdU;
    TRIGGER_PACKED_SSE_SINGLE(addsubps);
#else
    (void)Lane1;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHaddSingleInvalid(int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int Lane0InvalidDestination[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0xff800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0InvalidSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x40800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1InvalidDestination[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x7f800000U, 0xff800000U };
    static volatile unsigned int Lane1InvalidSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x40800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int BothInvalidDestination[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0xff800000U, 0x7f800000U, 0xff800000U };
    static volatile unsigned int BothInvalidSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x40800000U, 0x3f800000U, 0x3f800000U };
    const volatile unsigned int *D = Kind == 1 ? Lane1InvalidDestination :
                                     Kind == 2 ? BothInvalidDestination : Lane0InvalidDestination;
    const volatile unsigned int *S = Kind == 1 ? Lane1InvalidSource :
                                     Kind == 2 ? BothInvalidSource : Lane0InvalidSource;

    TRIGGER_PACKED_SSE_SINGLE(haddps);
#else
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddsubDoubleInexact(int Lane1, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    D[Lane1 ? 1 : 0] = 0x3ff199999999999aULL;
    S[Lane1 ? 1 : 0] = 0x3fc999999999999aULL;
    TRIGGER_PACKED_SSE_DOUBLE(addsubpd);
#else
    (void)Lane1;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHaddDoubleInvalid(int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0InvalidDestination[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0xfff0000000000000ULL };
    static volatile unsigned long long Lane0InvalidSource[2] __attribute__((aligned(16))) =
        { 0x4008000000000000ULL, 0x4010000000000000ULL };
    static volatile unsigned long long Lane1InvalidDestination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1InvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0xfff0000000000000ULL };
    static volatile unsigned long long BothInvalidDestination[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0xfff0000000000000ULL };
    static volatile unsigned long long BothInvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0xfff0000000000000ULL };
    const volatile unsigned long long *D = Kind == 1 ? Lane1InvalidDestination :
                                           Kind == 2 ? BothInvalidDestination : Lane0InvalidDestination;
    const volatile unsigned long long *S = Kind == 1 ? Lane1InvalidSource :
                                           Kind == 2 ? BothInvalidSource : Lane0InvalidSource;

    TRIGGER_PACKED_SSE_DOUBLE(haddpd);
#else
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHaddSingleInexact(int Lane1, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    D[Lane1 ? 2 : 0] = 0x3f8ccccdU;
    D[Lane1 ? 3 : 1] = 0x3e4ccccdU;
    TRIGGER_PACKED_SSE_SINGLE(haddps);
#else
    (void)Lane1;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_PACKED_SSE_SINGLE_HIGH_PAIR(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 #instruction " %[source], %%xmm0\n\t" \
                                 "psrldq $8, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "memory"); \
        else \
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t" \
                                 "movdqa %[source], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0\n\t" \
                                 "psrldq $8, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm1", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerPackedHaddSingleLane23Inexact(int Lane, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    S[Lane == 3 ? 2 : 0] = 0x3f8ccccdU;
    S[Lane == 3 ? 3 : 1] = 0x3e4ccccdU;
    TRIGGER_PACKED_SSE_SINGLE_HIGH_PAIR(haddps);
#else
    (void)Lane;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHaddDoubleInexact(int Lane1, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long *Pair = Lane1 ? S : D;

    Pair[0] = 0x3ff199999999999aULL;
    Pair[1] = 0x3fc999999999999aULL;
    TRIGGER_PACKED_SSE_DOUBLE(haddpd);
#else
    (void)Lane1;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHsubSingleInexact(int Lane1, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    D[Lane1 ? 2 : 0] = 0x3f8ccccdU;
    D[Lane1 ? 3 : 1] = 0x3e4ccccdU;
    TRIGGER_PACKED_SSE_SINGLE(hsubps);
#else
    (void)Lane1;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHsubSingleLane23Inexact(int Lane, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    S[Lane == 3 ? 2 : 0] = 0x3f8ccccdU;
    S[Lane == 3 ? 3 : 1] = 0x3e4ccccdU;
    TRIGGER_PACKED_SSE_SINGLE_HIGH_PAIR(hsubps);
#else
    (void)Lane;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHsubDoubleInexact(int Lane1, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long *Pair = Lane1 ? S : D;

    Pair[0] = 0x3ff199999999999aULL;
    Pair[1] = 0x3fc999999999999aULL;
    TRIGGER_PACKED_SSE_DOUBLE(hsubpd);
#else
    (void)Lane1;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddsubSingleScaled(int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    if (UnderflowMode)
    {
        D[0] = 0x00200000U;
        S[0] = 0x80200000U;
    }
    else
    {
        D[0] = 0x7f7fffffU;
        S[0] = 0xff7fffffU;
    }
    TRIGGER_PACKED_SSE_SINGLE(addsubps);
#else
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddsubDoubleScaled(int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    if (UnderflowMode)
    {
        D[0] = 0x0004000000000000ULL;
        S[0] = 0x8004000000000000ULL;
    }
    else
    {
        D[0] = 0x7fefffffffffffffULL;
        S[0] = 0xffefffffffffffffULL;
    }
    TRIGGER_PACKED_SSE_DOUBLE(addsubpd);
#else
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHaddSingleScaled(int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    if (UnderflowMode)
    {
        D[0] = 0x00200000U;
        D[1] = 0x00200000U;
    }
    else
    {
        D[0] = 0x7f7fffffU;
        D[1] = 0x7f7fffffU;
    }
    TRIGGER_PACKED_SSE_SINGLE(haddps);
#else
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHaddDoubleScaled(int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    if (UnderflowMode)
    {
        D[0] = 0x0004000000000000ULL;
        D[1] = 0x0004000000000000ULL;
    }
    else
    {
        D[0] = 0x7fefffffffffffffULL;
        D[1] = 0x7fefffffffffffffULL;
    }
    TRIGGER_PACKED_SSE_DOUBLE(haddpd);
#else
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHsubSingleScaled(int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    if (UnderflowMode)
    {
        D[0] = 0x00200000U;
        D[1] = 0x80200000U;
    }
    else
    {
        D[0] = 0x7f7fffffU;
        D[1] = 0xff7fffffU;
    }
    TRIGGER_PACKED_SSE_SINGLE(hsubps);
#else
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHsubDoubleScaled(int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    if (UnderflowMode)
    {
        D[0] = 0x0004000000000000ULL;
        D[1] = 0x8004000000000000ULL;
    }
    else
    {
        D[0] = 0x7fefffffffffffffULL;
        D[1] = 0xffefffffffffffffULL;
    }
    TRIGGER_PACKED_SSE_DOUBLE(hsubpd);
#else
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHsubSingleInvalid(int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int Lane0InvalidDestination[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0x7f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0InvalidSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x40800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1InvalidDestination[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x7f800000U, 0x7f800000U };
    static volatile unsigned int Lane1InvalidSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x40800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int BothInvalidDestination[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0x7f800000U, 0x7f800000U, 0x7f800000U };
    static volatile unsigned int BothInvalidSource[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x40800000U, 0x3f800000U, 0x3f800000U };
    const volatile unsigned int *D = Kind == 1 ? Lane1InvalidDestination :
                                     Kind == 2 ? BothInvalidDestination : Lane0InvalidDestination;
    const volatile unsigned int *S = Kind == 1 ? Lane1InvalidSource :
                                     Kind == 2 ? BothInvalidSource : Lane0InvalidSource;

    TRIGGER_PACKED_SSE_SINGLE(hsubps);
#else
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedHsubDoubleInvalid(int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0InvalidDestination[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL };
    static volatile unsigned long long Lane0InvalidSource[2] __attribute__((aligned(16))) =
        { 0x4008000000000000ULL, 0x4010000000000000ULL };
    static volatile unsigned long long Lane1InvalidDestination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1InvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL };
    static volatile unsigned long long BothInvalidDestination[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL };
    static volatile unsigned long long BothInvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL };
    const volatile unsigned long long *D = Kind == 1 ? Lane1InvalidDestination :
                                           Kind == 2 ? BothInvalidDestination : Lane0InvalidDestination;
    const volatile unsigned long long *S = Kind == 1 ? Lane1InvalidSource :
                                           Kind == 2 ? BothInvalidSource : Lane0InvalidSource;

    TRIGGER_PACKED_SSE_DOUBLE(hsubpd);
#else
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMinMaxSingleInvalid(int Max, int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NanDestination[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane0NanSource[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1NanSource[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x7f800001U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int BothNanSource[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x7f800001U, 0x3f800000U, 0x3f800000U };
    const volatile unsigned int *D = Kind == 2 ? NanDestination : Destination;
    const volatile unsigned int *S = Kind == 1 ? Lane1NanSource :
                                     Kind == 3 ? BothNanSource : Lane0NanSource;

    if (Memory)
    {
        if (Max)
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                                 "maxps %[source], %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D[0]), [source] "m" (S[0])
                                 : "xmm0", "memory");
        else
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                                 "minps %[source], %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D[0]), [source] "m" (S[0])
                                 : "xmm0", "memory");
    }
    else if (Max)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "maxps %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "minps %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Max;
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMinMaxDoubleInvalid(int Max, int Kind, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long NanDestination[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane0NanSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x3ff0000000000000ULL };
    static volatile unsigned long long Lane1NanSource[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x7ff0000000000001ULL };
    static volatile unsigned long long BothNanSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x7ff0000000000001ULL };
    const volatile unsigned long long *D = Kind == 2 ? NanDestination : Destination;
    const volatile unsigned long long *S = Kind == 1 ? Lane1NanSource :
                                             Kind == 3 ? BothNanSource : Lane0NanSource;

    if (Memory)
    {
        if (Max)
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                                 "maxpd %[source], %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D[0]), [source] "m" (S[0])
                                 : "xmm0", "memory");
        else
            __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                                 "minpd %[source], %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D[0]), [source] "m" (S[0])
                                 : "xmm0", "memory");
    }
    else if (Max)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "maxpd %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "minpd %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Max;
    (void)Kind;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerScalarMinMaxSingleInvalid(int Max, int DestinationNan, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long FiniteDestination = 0x111111113fc00000ULL;
    static volatile unsigned long long NanDestination = 0x111111117f800001ULL;
    static volatile unsigned int FiniteSource = 0x3fc00000U;
    static volatile unsigned int NanSource = 0x7f800001U;
    const volatile unsigned long long *Destination = DestinationNan ? &NanDestination : &FiniteDestination;
    const volatile unsigned int *Source = DestinationNan ? &FiniteSource : &NanSource;

    if (Memory)
    {
        if (Max)
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "maxss %[source], %%xmm0\n\t"
                                 "movsd %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (*Destination), [source] "m" (*Source)
                                 : "xmm0", "memory");
        else
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "minss %[source], %%xmm0\n\t"
                                 "movsd %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (*Destination), [source] "m" (*Source)
                                 : "xmm0", "memory");
    }
    else if (Max)
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movss %[source], %%xmm1\n\t"
                             "maxss %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (*Destination), [source] "m" (*Source)
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movss %[source], %%xmm1\n\t"
                             "minss %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (*Destination), [source] "m" (*Source)
                             : "xmm0", "xmm1", "memory");
#else
    (void)Max;
    (void)DestinationNan;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerScalarMinMaxDoubleInvalid(int Max, int DestinationNan, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long FiniteDestination = 0x3ff8000000000000ULL;
    static volatile unsigned long long NanDestination = 0x7ff0000000000001ULL;
    static volatile unsigned long long FiniteSource = 0x3ff8000000000000ULL;
    static volatile unsigned long long NanSource = 0x7ff0000000000001ULL;
    const volatile unsigned long long *Destination = DestinationNan ? &NanDestination : &FiniteDestination;
    const volatile unsigned long long *Source = DestinationNan ? &FiniteSource : &NanSource;

    if (Memory)
    {
        if (Max)
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "maxsd %[source], %%xmm0\n\t"
                                 "movsd %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (*Destination), [source] "m" (*Source)
                                 : "xmm0", "memory");
        else
            __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                                 "minsd %[source], %%xmm0\n\t"
                                 "movsd %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (*Destination), [source] "m" (*Source)
                                 : "xmm0", "memory");
    }
    else if (Max)
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movsd %[source], %%xmm1\n\t"
                             "maxsd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (*Destination), [source] "m" (*Source)
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movsd %[destination], %%xmm0\n\t"
                             "movsd %[source], %%xmm1\n\t"
                             "minsd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (*Destination), [source] "m" (*Source)
                             : "xmm0", "xmm1", "memory");
#else
    (void)Max;
    (void)DestinationNan;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_VEX_ARITHMETIC_SINGLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t" \
                                 "vmovdqa %[first], %%xmm1\n\t" \
                                 #instruction " %[value], %%xmm1, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D32[0]), [first] "m" (First32[0]), \
                                   [value] "m" (*(const volatile unsigned int *)Input) \
                                 : "xmm0", "xmm1", "memory"); \
        else \
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t" \
                                 "vmovdqa %[first], %%xmm1\n\t" \
                                 "movss %[value], %%xmm2\n\t" \
                                 #instruction " %%xmm2, %%xmm1, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D32[0]), [first] "m" (First32[0]), \
                                   [value] "m" (*(const volatile unsigned int *)Input) \
                                 : "xmm0", "xmm1", "xmm2", "memory"); \
    } while (0)

#define TRIGGER_VEX_ARITHMETIC_DOUBLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t" \
                                 "vmovdqa %[first], %%xmm1\n\t" \
                                 #instruction " %[value], %%xmm1, %%xmm0\n\t" \
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D64[0]), [first] "m" (First64[0]), \
                                   [value] "m" (*(const volatile unsigned long long *)Input) \
                                 : "xmm0", "xmm1", "memory"); \
        else \
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t" \
                                 "vmovdqa %[first], %%xmm1\n\t" \
                                 "movsd %[value], %%xmm2\n\t" \
                                 #instruction " %%xmm2, %%xmm1, %%xmm0\n\t" \
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t" \
                                 "movq %%xmm0, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D64[0]), [first] "m" (First64[0]), \
                                   [value] "m" (*(const volatile unsigned long long *)Input) \
                                 : "xmm0", "xmm1", "xmm2", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerVexArithmeticInvalid(int Single, int Operation, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SinglePositiveInfinity = 0x7f800000U;
    static volatile unsigned int SingleNegativeInfinity = 0xff800000U;
    static volatile unsigned int SingleZero = 0;
    static volatile unsigned long long DoublePositiveInfinity = 0x7ff0000000000000ULL;
    static volatile unsigned long long DoubleNegativeInfinity = 0xfff0000000000000ULL;
    static volatile unsigned long long DoubleZero = 0;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    unsigned int FirstScalar32 = Operation == 0 || Operation == 1 ? 0x7f800000U : 0;
    unsigned long long FirstScalar64 = Operation == 0 || Operation == 1 ?
                                       0x7ff0000000000000ULL : 0;
    volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { FirstScalar32, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { FirstScalar64, 0x1122334455667788ULL };
    const volatile void *Input;

    if (Single)
    {
        Input = Operation == 0 ? (const volatile void *)&SingleNegativeInfinity :
                Operation == 1 ? (const volatile void *)&SinglePositiveInfinity :
                Operation == 2 ? (const volatile void *)&SinglePositiveInfinity :
                                 (const volatile void *)&SingleZero;
    }
    else
    {
        Input = Operation == 0 ? (const volatile void *)&DoubleNegativeInfinity :
                Operation == 1 ? (const volatile void *)&DoublePositiveInfinity :
                Operation == 2 ? (const volatile void *)&DoublePositiveInfinity :
                                 (const volatile void *)&DoubleZero;
    }

    if (Single)
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vaddss);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vsubss);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vmulss);
        else
            TRIGGER_VEX_ARITHMETIC_SINGLE(vdivss);
    }
    else
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vaddsd);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vsubsd);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vmulsd);
        else
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vdivsd);
    }
#else
    (void)Single;
    (void)Operation;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexArithmeticInexact(int Single, int Operation, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleSubtract = 0x3e4ccccdU;
    static volatile unsigned int SingleMultiply = 0x3f8ccccdU;
    static volatile unsigned int SingleDivide = 0x3e99999aU;
    static volatile unsigned long long DoubleSubtract = 0x3fc999999999999aULL;
    static volatile unsigned long long DoubleMultiply = 0x3ff199999999999aULL;
    static volatile unsigned long long DoubleDivide = 0x3fd3333333333333ULL;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x1122334455667788ULL };
    const volatile void *Input;

    if (Single)
    {
        Input = Operation == 1 ? (const volatile void *)&SingleSubtract :
                Operation == 2 ? (const volatile void *)&SingleMultiply :
                                 (const volatile void *)&SingleDivide;
    }
    else
    {
        Input = Operation == 1 ? (const volatile void *)&DoubleSubtract :
                Operation == 2 ? (const volatile void *)&DoubleMultiply :
                                 (const volatile void *)&DoubleDivide;
    }
    if (Single)
    {
        if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vsubss);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vmulss);
        else
            TRIGGER_VEX_ARITHMETIC_SINGLE(vdivss);
    }
    else
    {
        if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vsubsd);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vmulsd);
        else
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vdivsd);
    }
#else
    (void)Single;
    (void)Operation;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexArithmeticOverflow(int Single, int Operation, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleMax = 0x7f7fffffU;
    static volatile unsigned int SingleNegativeMax = 0xff7fffffU;
    static volatile unsigned int SingleTwo = 0x40000000U;
    static volatile unsigned int SingleHalf = 0x3f000000U;
    static volatile unsigned long long DoubleMax = 0x7fefffffffffffffULL;
    static volatile unsigned long long DoubleNegativeMax = 0xffefffffffffffffULL;
    static volatile unsigned long long DoubleTwo = 0x4000000000000000ULL;
    static volatile unsigned long long DoubleHalf = 0x3fe0000000000000ULL;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { 0x7f7fffffU, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { 0x7fefffffffffffffULL, 0x1122334455667788ULL };
    const volatile void *Input;

    if (Single)
    {
        Input = Operation == 0 ? (const volatile void *)&SingleMax :
                Operation == 1 ? (const volatile void *)&SingleNegativeMax :
                Operation == 2 ? (const volatile void *)&SingleTwo :
                                 (const volatile void *)&SingleHalf;
    }
    else
    {
        Input = Operation == 0 ? (const volatile void *)&DoubleMax :
                Operation == 1 ? (const volatile void *)&DoubleNegativeMax :
                Operation == 2 ? (const volatile void *)&DoubleTwo :
                                 (const volatile void *)&DoubleHalf;
    }
    if (Single)
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vaddss);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vsubss);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vmulss);
        else
            TRIGGER_VEX_ARITHMETIC_SINGLE(vdivss);
    }
    else
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vaddsd);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vsubsd);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vmulsd);
        else
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vdivsd);
    }
#else
    (void)Single;
    (void)Operation;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexArithmeticDirectedOverflow(int Single, int Operation, unsigned int RoundingMode,
                                                 int Negative, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SinglePositiveMax = 0x7f7fffffU;
    static volatile unsigned int SingleNegativeMax = 0xff7fffffU;
    static volatile unsigned int SinglePositiveRoundInput = 0x74200000U;
    static volatile unsigned int SingleNegativeRoundInput = 0xf4200000U;
    static volatile unsigned int SingleMultiplyInput = 0x3f8ccccdU;
    static volatile unsigned int SingleDivideInput = 0x3f19999aU;
    static volatile unsigned long long DoublePositiveMax = 0x7fefffffffffffffULL;
    static volatile unsigned long long DoubleNegativeMax = 0xffefffffffffffffULL;
    static volatile unsigned long long DoublePositiveRoundInput = 0x7cb4000000000000ULL;
    static volatile unsigned long long DoubleNegativeRoundInput = 0xfcb4000000000000ULL;
    static volatile unsigned long long DoubleMultiplyInput = 0x3ff199999999999aULL;
    static volatile unsigned long long DoubleDivideInput = 0x3fe8000000000000ULL;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    unsigned int FirstScalar32 = Negative ? SingleNegativeMax : SinglePositiveMax;
    unsigned long long FirstScalar64 = Negative ? DoubleNegativeMax : DoublePositiveMax;
    volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { FirstScalar32, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { FirstScalar64, 0x1122334455667788ULL };
    const volatile void *Input;

    if (Single)
    {
        Input = Operation == 0 ? (Negative ? (const volatile void *)&SingleNegativeRoundInput :
                                            (const volatile void *)&SinglePositiveRoundInput) :
                Operation == 1 ? (Negative ? (const volatile void *)&SinglePositiveRoundInput :
                                            (const volatile void *)&SingleNegativeRoundInput) :
                Operation == 2 ? (const volatile void *)&SingleMultiplyInput :
                                 (const volatile void *)&SingleDivideInput;
    }
    else
    {
        Input = Operation == 0 ? (Negative ? (const volatile void *)&DoubleNegativeRoundInput :
                                            (const volatile void *)&DoublePositiveRoundInput) :
                Operation == 1 ? (Negative ? (const volatile void *)&DoublePositiveRoundInput :
                                            (const volatile void *)&DoubleNegativeRoundInput) :
                Operation == 2 ? (const volatile void *)&DoubleMultiplyInput :
                                 (const volatile void *)&DoubleDivideInput;
    }

    SetMxcsrRoundingMode(RoundingMode);
    if (Single)
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vaddss);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vsubss);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vmulss);
        else
            TRIGGER_VEX_ARITHMETIC_SINGLE(vdivss);
    }
    else
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vaddsd);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vsubsd);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vmulsd);
        else
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vdivsd);
    }
#else
    (void)Single;
    (void)Operation;
    (void)RoundingMode;
    (void)Negative;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexArithmeticUnderflow(int Single, int Operation, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleTiny = 0x00200000U;
    static volatile unsigned int SingleNegativeTiny = 0x80200000U;
    static volatile unsigned int SingleMultiplyInput = 0x2edbe6ffU;
    static volatile unsigned int SingleDivideInput = 0x501502f9U;
    static volatile unsigned long long DoubleTiny = 0x0004000000000000ULL;
    static volatile unsigned long long DoubleNegativeTiny = 0x8004000000000000ULL;
    static volatile unsigned long long DoubleMultiplyInput = 0x3ddb7cdfd9d7bdbbULL;
    static volatile unsigned long long DoubleDivideInput = 0x4415af1d78b58c40ULL;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    unsigned int FirstScalar32 = Operation == 0 || Operation == 1 ? 0x00200000U : 0x0da24260U;
    unsigned long long FirstScalar64 = Operation == 0 || Operation == 1 ?
                                       0x0004000000000000ULL : 0x01a56e1fc2f8f359ULL;
    volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { FirstScalar32, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { FirstScalar64, 0x1122334455667788ULL };
    const volatile void *Input;

    if (Single)
    {
        Input = Operation == 0 ? (const volatile void *)&SingleTiny :
                Operation == 1 ? (const volatile void *)&SingleNegativeTiny :
                Operation == 2 ? (const volatile void *)&SingleMultiplyInput :
                                 (const volatile void *)&SingleDivideInput;
    }
    else
    {
        Input = Operation == 0 ? (const volatile void *)&DoubleTiny :
                Operation == 1 ? (const volatile void *)&DoubleNegativeTiny :
                Operation == 2 ? (const volatile void *)&DoubleMultiplyInput :
                                 (const volatile void *)&DoubleDivideInput;
    }
    if (Single)
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vaddss);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vsubss);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vmulss);
        else
            TRIGGER_VEX_ARITHMETIC_SINGLE(vdivss);
    }
    else
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vaddsd);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vsubsd);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vmulsd);
        else
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vdivsd);
    }
#else
    (void)Single;
    (void)Operation;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexArithmeticDivideZero(int Single, int Negative, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleZero = 0;
    static volatile unsigned long long DoubleZero = 0;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    unsigned int FirstScalar32 = Negative ? 0xbf800000U : 0x3f800000U;
    unsigned long long FirstScalar64 = Negative ? 0xbff0000000000000ULL : 0x3ff0000000000000ULL;
    volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { FirstScalar32, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { FirstScalar64, 0x1122334455667788ULL };
    const volatile void *Input = Single ? (const volatile void *)&SingleZero :
                                        (const volatile void *)&DoubleZero;

    if (Single)
        TRIGGER_VEX_ARITHMETIC_SINGLE(vdivss);
    else
        TRIGGER_VEX_ARITHMETIC_DOUBLE(vdivsd);
#else
    (void)Single;
    (void)Negative;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexArithmeticDirectedInexact(int Single, int Operation, unsigned int RoundingMode,
                                                int Negative, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleAddSubtract = 0x3e4ccccdU;
    static volatile unsigned int SingleMultiply = 0x3f8ccccdU;
    static volatile unsigned int SingleDivide = 0x3e99999aU;
    static volatile unsigned long long DoubleAddSubtract = 0x3fc999999999999aULL;
    static volatile unsigned long long DoubleMultiply = 0x3ff199999999999aULL;
    static volatile unsigned long long DoubleDivide = 0x3fd3333333333333ULL;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    unsigned int FirstScalar32 = Negative ? 0xbf8ccccdU : 0x3f8ccccdU;
    unsigned long long FirstScalar64 = Negative ? 0xbff199999999999aULL : 0x3ff199999999999aULL;
    volatile unsigned int First32[4] __attribute__((aligned(16))) =
        { FirstScalar32, 0x11223344U, 0x55667788U, 0x99aabbccU };
    volatile unsigned long long First64[2] __attribute__((aligned(16))) =
        { FirstScalar64, 0x1122334455667788ULL };
    const volatile void *Input;

    if (Single)
    {
        Input = Operation == 2 ? (const volatile void *)&SingleMultiply :
                Operation == 3 ? (const volatile void *)&SingleDivide :
                                 (const volatile void *)&SingleAddSubtract;
    }
    else
    {
        Input = Operation == 2 ? (const volatile void *)&DoubleMultiply :
                Operation == 3 ? (const volatile void *)&DoubleDivide :
                                 (const volatile void *)&DoubleAddSubtract;
    }

    SetMxcsrRoundingMode(RoundingMode);
    if (Single)
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vaddss);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vsubss);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_SINGLE(vmulss);
        else
            TRIGGER_VEX_ARITHMETIC_SINGLE(vdivss);
    }
    else
    {
        if (Operation == 0)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vaddsd);
        else if (Operation == 1)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vsubsd);
        else if (Operation == 2)
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vmulsd);
        else
            TRIGGER_VEX_ARITHMETIC_DOUBLE(vdivsd);
    }
#else
    (void)Single;
    (void)Operation;
    (void)RoundingMode;
    (void)Negative;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexMinMaxScalar(int Single, int Max, int FirstNan, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleFinite = 0x40000000U;
    static volatile unsigned int SingleNan = 0x7f800001U;
    static volatile unsigned long long DoubleFinite = 0x4000000000000000ULL;
    static volatile unsigned long long DoubleNan = 0x7ff0000000000001ULL;
    static volatile unsigned int D32[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0xdeadbeefU, 0xdeadbeefU, 0xdeadbeefU };
    static volatile unsigned int First32Finite[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x11223344U, 0x55667788U, 0x99aabbccU };
    static volatile unsigned int First32Nan[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x11223344U, 0x55667788U, 0x99aabbccU };
    static volatile unsigned long long D64[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0xdeadbeefdeadbeefULL };
    static volatile unsigned long long First64Finite[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x1122334455667788ULL };
    static volatile unsigned long long First64Nan[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x1122334455667788ULL };
    const volatile unsigned int (*First32)[4] = FirstNan ? &First32Nan : &First32Finite;
    const volatile unsigned long long (*First64)[2] = FirstNan ? &First64Nan : &First64Finite;
    const volatile void *Input = Single ? (FirstNan ? (const volatile void *)&SingleFinite :
                                                      (const volatile void *)&SingleNan) :
                                          (FirstNan ? (const volatile void *)&DoubleFinite :
                                                      (const volatile void *)&DoubleNan);

    if (Single)
    {
        if (Memory)
        {
            if (Max)
                __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                     "vmovdqa %[first], %%xmm1\n\t"
                                     "vmaxss %[value], %%xmm1, %%xmm0\n\t"
                                     "movq %%xmm0, %[sink]"
                                     : [sink] "=m" (DivideSink)
                                     : [destination] "m" (D32[0]), [first] "m" (*First32),
                                       [value] "m" (*(const volatile unsigned int *)Input)
                                     : "xmm0", "xmm1", "memory");
            else
                __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                     "vmovdqa %[first], %%xmm1\n\t"
                                     "vminss %[value], %%xmm1, %%xmm0\n\t"
                                     "movq %%xmm0, %[sink]"
                                     : [sink] "=m" (DivideSink)
                                     : [destination] "m" (D32[0]), [first] "m" (*First32),
                                       [value] "m" (*(const volatile unsigned int *)Input)
                                     : "xmm0", "xmm1", "memory");
        }
        else if (Max)
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "movss %[value], %%xmm2\n\t"
                                 "vmaxss %%xmm2, %%xmm1, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D32[0]), [first] "m" (*First32),
                                   [value] "m" (*(const volatile unsigned int *)Input)
                                 : "xmm0", "xmm1", "xmm2", "memory");
        else
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "movss %[value], %%xmm2\n\t"
                                 "vminss %%xmm2, %%xmm1, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D32[0]), [first] "m" (*First32),
                                   [value] "m" (*(const volatile unsigned int *)Input)
                                 : "xmm0", "xmm1", "xmm2", "memory");
    }
    else
    {
        if (Memory)
        {
            if (Max)
                __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                     "vmovdqa %[first], %%xmm1\n\t"
                                     "vmaxsd %[value], %%xmm1, %%xmm0\n\t"
                                     "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                                     "movq %%xmm0, %[sink]"
                                     : [sink] "=m" (DivideSink)
                                     : [destination] "m" (D64[0]), [first] "m" (*First64),
                                       [value] "m" (*(const volatile unsigned long long *)Input)
                                     : "xmm0", "xmm1", "memory");
            else
                __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                     "vmovdqa %[first], %%xmm1\n\t"
                                     "vminsd %[value], %%xmm1, %%xmm0\n\t"
                                     "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                                     "movq %%xmm0, %[sink]"
                                     : [sink] "=m" (DivideSink)
                                     : [destination] "m" (D64[0]), [first] "m" (*First64),
                                       [value] "m" (*(const volatile unsigned long long *)Input)
                                     : "xmm0", "xmm1", "memory");
        }
        else if (Max)
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "movsd %[value], %%xmm2\n\t"
                                 "vmaxsd %%xmm2, %%xmm1, %%xmm0\n\t"
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D64[0]), [first] "m" (*First64),
                                   [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "xmm0", "xmm1", "xmm2", "memory");
        else
            __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                                 "vmovdqa %[first], %%xmm1\n\t"
                                 "movsd %[value], %%xmm2\n\t"
                                 "vminsd %%xmm2, %%xmm1, %%xmm0\n\t"
                                 "pshufd $0xd, %%xmm0, %%xmm0\n\t"
                                 "movq %%xmm0, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (D64[0]), [first] "m" (*First64),
                                   [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "xmm0", "xmm1", "xmm2", "memory");
    }
#else
    (void)Single;
    (void)Max;
    (void)FirstNan;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int PositiveLeft[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NegativeLeft[4] __attribute__((aligned(16))) =
        { 0xbf8ccccdU, 0xbf800000U, 0xbf800000U, 0xbf800000U };
    static volatile unsigned int PositiveRight[4] __attribute__((aligned(16))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NegativeRight[4] __attribute__((aligned(16))) =
        { 0xbe4ccccdU, 0xbf800000U, 0xbf800000U, 0xbf800000U };
    const volatile unsigned int *Left = Negative ? NegativeLeft : PositiveLeft;
    const volatile unsigned int *Right = Negative ? NegativeRight : PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int PositiveLeft[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x40000000U, 0x40000000U, 0x40000000U };
    static volatile unsigned int NegativeLeft[4] __attribute__((aligned(16))) =
        { 0xbf8ccccdU, 0xc0000000U, 0xc0000000U, 0xc0000000U };
    static volatile unsigned int PositiveRight[4] __attribute__((aligned(16))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NegativeRight[4] __attribute__((aligned(16))) =
        { 0xbe4ccccdU, 0xbf800000U, 0xbf800000U, 0xbf800000U };
    const volatile unsigned int *Left = Negative ? NegativeLeft : PositiveLeft;
    const volatile unsigned int *Right = Negative ? NegativeRight : PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplySingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int PositiveLeft[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NegativeLeft[4] __attribute__((aligned(16))) =
        { 0xbf8ccccdU, 0xbf800000U, 0xbf800000U, 0xbf800000U };
    static volatile unsigned int PositiveRight[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NegativeRight[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    const volatile unsigned int *Left = Negative ? NegativeLeft : PositiveLeft;
    const volatile unsigned int *Right = Negative ? NegativeRight : PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int PositiveLeft[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NegativeLeft[4] __attribute__((aligned(16))) =
        { 0xbf8ccccdU, 0xbf800000U, 0xbf800000U, 0xbf800000U };
    static volatile unsigned int PositiveRight[4] __attribute__((aligned(16))) =
        { 0x3e99999aU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int NegativeRight[4] __attribute__((aligned(16))) =
        { 0x3e99999aU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    const volatile unsigned int *Left = Negative ? NegativeLeft : PositiveLeft;
    const volatile unsigned int *Right = Negative ? NegativeRight : PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSqrtSingleDirectedInexact(unsigned int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x3fc00000U, 0x3fc00000U, 0x3fc00000U };
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x40800000U, 0x40800000U, 0x40800000U };

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "sqrtps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddSingleLane1Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f8ccccdU, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3e4ccccdU, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddDoubleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3fc999999999999aULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddDoubleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long NegativeLeft[2] __attribute__((aligned(16))) =
        { 0xbff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long PositiveRight[2] __attribute__((aligned(16))) =
        { 0x3fc999999999999aULL, 0x4010000000000000ULL };
    static volatile unsigned long long NegativeRight[2] __attribute__((aligned(16))) =
        { 0xbfc999999999999aULL, 0x4010000000000000ULL };
    const volatile unsigned long long *Left = Negative ? NegativeLeft : PositiveLeft;
    const volatile unsigned long long *Right = Negative ? NegativeRight : PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddDoubleLane1Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x3ff199999999999aULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x4010000000000000ULL, 0x3fc999999999999aULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addpd %%xmm1, %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "movhlps %%xmm0, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractDoubleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3fc999999999999aULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractDoubleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long NegativeLeft[2] __attribute__((aligned(16))) =
        { 0xbff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long PositiveRight[2] __attribute__((aligned(16))) =
        { 0x3fc999999999999aULL, 0x4010000000000000ULL };
    static volatile unsigned long long NegativeRight[2] __attribute__((aligned(16))) =
        { 0xbfc999999999999aULL, 0x4010000000000000ULL };
    const volatile unsigned long long *Left = Negative ? NegativeLeft : PositiveLeft;
    const volatile unsigned long long *Right = Negative ? NegativeRight : PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplyDoubleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long NegativeLeft[2] __attribute__((aligned(16))) =
        { 0xbff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4010000000000000ULL };
    const volatile unsigned long long *Left = Negative ? NegativeLeft : PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplyDoubleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedMultiplyDoubleInexact(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane0Right[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4010000000000000ULL };
    static volatile unsigned long long Lane1Left[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x3ff199999999999aULL };
    static volatile unsigned long long Lane1Right[2] __attribute__((aligned(16))) =
        { 0x4010000000000000ULL, 0x3ff199999999999aULL };
    const volatile unsigned long long *Left = Lane1 ? Lane1Left : Lane0Left;
    const volatile unsigned long long *Right = Lane1 ? Lane1Right : Lane0Right;

    if (Lane1)
        __asm__ __volatile__("lea %[right], %%r8\n\t"
                             "movdqa %[left], %%xmm0\n\t"
                             "mulpd (%%r8), %%xmm0\n\t"
                             "movdqa %%xmm0, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movsd %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "r8", "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("lea %[right], %%r8\n\t"
                             "movdqa %[left], %%xmm0\n\t"
                             "mulpd (%%r8), %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "r8", "xmm0", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexRegisterPackedMultiplyDoubleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm8\n\t"
                         "movdqa %[right], %%xmm9\n\t"
                         "mulpd %%xmm9, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm8", "xmm9", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemoryPackedMultiplyDoubleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4010000000000000ULL };

    __asm__ __volatile__("lea %[right], %%r8\n\t"
                         "movdqa %[left], %%xmm8\n\t"
                         "mulpd (%%r8), %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "r8", "xmm8", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideDoubleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3fd3333333333333ULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideDoubleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long NegativeLeft[2] __attribute__((aligned(16))) =
        { 0xbff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3fd3333333333333ULL, 0x4010000000000000ULL };
    const volatile unsigned long long *Left = Negative ? NegativeLeft : PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractDoubleLane1Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x3ff199999999999aULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x4010000000000000ULL, 0x3fc999999999999aULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subpd %%xmm1, %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "movhlps %%xmm0, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplyDoubleLane1Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x3ff199999999999aULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x4010000000000000ULL, 0x3ff199999999999aULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulpd %%xmm1, %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "movhlps %%xmm0, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideDoubleLane1Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x3ff199999999999aULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x4010000000000000ULL, 0x3fd3333333333333ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divpd %%xmm1, %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "movhlps %%xmm0, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddSingleLane23Inexact(int Lane)
{
#if defined(_M_AMD64)
    volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    Left[Lane] = 0x3f8ccccdU;
    Right[Lane] = 0x3e4ccccdU;
    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addps %%xmm1, %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "psrldq $8, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedAddSingleLane2Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f8ccccdU, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3e4ccccdU, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "addps %[right], %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "psrldq $8, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddSingleMulti12Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f8ccccdU, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3e4ccccdU, 0x30800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addps %%xmm1, %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "psrldq $4, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedAddSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x40000000U, 0x40000000U, 0x40000000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "addps %[right], %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x40000000U, 0x40000000U, 0x40000000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplySingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplySingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x00000000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplySingleInvalidOther(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x00000000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x7f800000U, 0x40800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplySingleInvalidMulti12(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x00000000U, 0x80000000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x40800000U, 0x7f800000U, 0xff800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3e99999aU, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideSingleZero(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x00000000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideSingleZeroOther(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x00000000U, 0x40000000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideSingleZeroMulti12(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x40400000U, 0x3f8ccccdU, 0xbf8ccccdU, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x00000000U, 0x80000000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplySingleUnderflowInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x0da24260U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x2edbe6ffU, 0x40800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideSingleUnderflowInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x0da24260U, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x501502f9U, 0x40000000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddSingleUnderflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x00200000U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x00200000U, 0x40800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractSingleUnderflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x00200000U, 0x40a00000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x80200000U, 0x40000000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplySingleOverflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x7f7fffffU, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x40800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddSingleOverflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x7f7fffffU, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x7f7fffffU, 0x40800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractSingleOverflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x7f7fffffU, 0x40a00000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0xff7fffffU, 0x40000000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideSingleOverflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x7f7fffffU, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Right[4] __attribute__((aligned(16))) =
        { 0x3f000000U, 0x40000000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplyDoubleOverflow(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0Left[2] __attribute__((aligned(16))) =
        { 0x7fefffffffffffffULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane0Right[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x4010000000000000ULL };
    static volatile unsigned long long Lane1Left[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x7fefffffffffffffULL };
    static volatile unsigned long long Lane1Right[2] __attribute__((aligned(16))) =
        { 0x4010000000000000ULL, 0x4000000000000000ULL };
    const volatile unsigned long long *Left = Lane1 ? Lane1Left : Lane0Left;
    const volatile unsigned long long *Right = Lane1 ? Lane1Right : Lane0Right;

    if (Lane1)
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "mulpd %%xmm1, %%xmm0\n\t"
                             "movdqa %%xmm0, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movsd %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "mulpd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddDoubleOverflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x7fefffffffffffffULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x7fefffffffffffffULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractDoubleOverflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x7fefffffffffffffULL, 0x4014000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0xffefffffffffffffULL, 0x4000000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideDoubleOverflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x7fefffffffffffffULL, 0x4008000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3fe0000000000000ULL, 0x4000000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplyDoubleUnderflowInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x01a56e1fc2f8f359ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x3ddb7cdfd9d7bdbbULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "mulpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideDoubleUnderflowInexact(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0Left[2] __attribute__((aligned(16))) =
        { 0x01a56e1fc2f8f359ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Lane0Right[2] __attribute__((aligned(16))) =
        { 0x4415af1d78b58c40ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1Left[2] __attribute__((aligned(16))) =
        { 0x4008000000000000ULL, 0x01a56e1fc2f8f359ULL };
    static volatile unsigned long long Lane1Right[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x4415af1d78b58c40ULL };
    const volatile unsigned long long *Left = Lane1 ? Lane1Left : Lane0Left;
    const volatile unsigned long long *Right = Lane1 ? Lane1Right : Lane0Right;

    if (Lane1)
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "divpd %%xmm1, %%xmm0\n\t"
                             "movdqa %%xmm0, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movsd %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "divpd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddDoubleUnderflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x0004000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x0004000000000000ULL, 0x4010000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractDoubleUnderflow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x0004000000000000ULL, 0x4014000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x8004000000000000ULL, 0x4000000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedMultiplyDoubleInvalid(int Lane1, int Both)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0Left[2] __attribute__((aligned(16))) =
        { 0x8000000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane0Right[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Lane1Left[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x0000000000000000ULL };
    static volatile unsigned long long Lane1Right[2] __attribute__((aligned(16))) =
        { 0x4008000000000000ULL, 0xfff0000000000000ULL };
    static volatile unsigned long long BothLeft[2] __attribute__((aligned(16))) =
        { 0x0000000000000000ULL, 0x8000000000000000ULL };
    static volatile unsigned long long BothRight[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0xfff0000000000000ULL };
    const volatile unsigned long long *Left = Both ? BothLeft : (Lane1 ? Lane1Left : Lane0Left);
    const volatile unsigned long long *Right = Both ? BothRight : (Lane1 ? Lane1Right : Lane0Right);

    if (Lane1 && !Both)
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "mulpd %%xmm1, %%xmm0\n\t"
                             "movdqa %%xmm0, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movsd %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "mulpd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    (void)Both;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedAddDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0xfff0000000000000ULL, 0x4008000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "addpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSubtractDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x4014000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000000ULL, 0x4000000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "subpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x8000000000000000ULL, 0x4018000000000000ULL };
    static volatile unsigned long long Right[2] __attribute__((aligned(16))) =
        { 0x0000000000000000ULL, 0x4008000000000000ULL };

    __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                         "movdqa %[right], %%xmm1\n\t"
                         "divpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedDivideDoubleZero(int Lane1, int Both)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0Left[2] __attribute__((aligned(16))) =
        { 0xbff8000000000000ULL, 0x4010000000000000ULL };
    static volatile unsigned long long Lane0Right[2] __attribute__((aligned(16))) =
        { 0x0000000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1Left[2] __attribute__((aligned(16))) =
        { 0x4010000000000000ULL, 0x4004000000000000ULL };
    static volatile unsigned long long Lane1Right[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x8000000000000000ULL };
    static volatile unsigned long long BothLeft[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0xc004000000000000ULL };
    static volatile unsigned long long BothRight[2] __attribute__((aligned(16))) =
        { 0x0000000000000000ULL, 0x8000000000000000ULL };
    const volatile unsigned long long *Left = Both ? BothLeft : (Lane1 ? Lane1Left : Lane0Left);
    const volatile unsigned long long *Right = Both ? BothRight : (Lane1 ? Lane1Right : Lane0Right);

    if (Lane1 && !Both)
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "divpd %%xmm1, %%xmm0\n\t"
                             "movdqa %%xmm0, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movsd %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[left], %%xmm0\n\t"
                             "movdqa %[right], %%xmm1\n\t"
                             "divpd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    (void)Both;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSqrtSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40400000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0xbf800000U, 0x40800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "sqrtps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSqrtSingleLane2Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x40000000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "sqrtps %%xmm1, %%xmm0\n\t"
                         "movdqa %%xmm0, %%xmm1\n\t"
                         "psrldq $8, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSqrtSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "sqrtps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedSqrtDoubleInvalid(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0Destination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1Destination[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Lane0Source[2] __attribute__((aligned(16))) =
        { 0xbff0000000000000ULL, 0x4002000000000000ULL };
    static volatile unsigned long long Lane1Source[2] __attribute__((aligned(16))) =
        { 0x4002000000000000ULL, 0xbff0000000000000ULL };
    const volatile unsigned long long *Destination = Lane1 ? Lane1Destination : Lane0Destination;
    const volatile unsigned long long *Source = Lane1 ? Lane1Source : Lane0Source;

    if (Lane1)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "sqrtpd %%xmm1, %%xmm0\n\t"
                             "movdqa %%xmm0, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movsd %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "sqrtpd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDirectedPackedSqrtDoubleInexact(unsigned int Rounding)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x4002000000000000ULL };

    SetMxcsrRoundingMode(Rounding);
    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "sqrtpd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)Rounding;
    StoreDivideSinkBits(0);
#endif
}

static void TriggerPackedSqrtDoubleInexact(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x4008000000000000ULL };
    static volatile unsigned long long Lane0Source[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x4002000000000000ULL };
    static volatile unsigned long long Lane1Source[2] __attribute__((aligned(16))) =
        { 0x4002000000000000ULL, 0x4000000000000000ULL };
    const volatile unsigned long long *Source = Lane1 ? Lane1Source : Lane0Source;

    if (Lane1)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "sqrtpd %%xmm1, %%xmm0\n\t"
                             "movdqa %%xmm0, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movsd %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "sqrtpd %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleRoundOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile unsigned int FactorBits = 0x3f8ccccdU;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (FactorBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleRoundOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile unsigned int DivisorBits = 0x3f19999aU;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (DivisorBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddSingleRoundOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile unsigned int PositiveRoundBits = 0x74200000U;
    static volatile unsigned int NegativeRoundBits = 0xf4200000U;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &NegativeRoundBits : &PositiveRoundBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "addss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSingleRoundOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile unsigned int PositiveRoundBits = 0x74200000U;
    static volatile unsigned int NegativeRoundBits = 0xf4200000U;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &PositiveRoundBits : &NegativeRoundBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "subss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddSingleUnderflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x1111111100200000ULL;
    static volatile unsigned long long NegativeLeft = 0x1111111180200000ULL;
    static volatile unsigned int PositiveSmallBits = 0x00200000U;
    static volatile unsigned int NegativeSmallBits = 0x80200000U;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &NegativeSmallBits : &PositiveSmallBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "addss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x1111111180200000ULL : 0x1111111100200000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSingleUnderflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x1111111100200000ULL;
    static volatile unsigned long long NegativeLeft = 0x1111111180200000ULL;
    static volatile unsigned int PositiveSmallBits = 0x00200000U;
    static volatile unsigned int NegativeSmallBits = 0x80200000U;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &PositiveSmallBits : &NegativeSmallBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "subss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x1111111180200000ULL : 0x1111111100200000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddSingleUnderflowCancel(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x1111111100400000ULL;
    static volatile unsigned long long NegativeLeft = 0x1111111180400000ULL;
    static volatile unsigned int PositiveSmallBits = 0x00100000U;
    static volatile unsigned int NegativeSmallBits = 0x80100000U;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &PositiveSmallBits : &NegativeSmallBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "addss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x1111111180400000ULL : 0x1111111100400000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSingleUnderflowCancel(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x1111111100400000ULL;
    static volatile unsigned long long NegativeLeft = 0x1111111180400000ULL;
    static volatile unsigned int PositiveSmallBits = 0x00100000U;
    static volatile unsigned int NegativeSmallBits = 0x80100000U;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &NegativeSmallBits : &PositiveSmallBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "subss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x1111111180400000ULL : 0x1111111100400000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleSubnormalUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x1111111100000001ULL;
    static volatile unsigned long long NegativeLeft = 0x1111111180000001ULL;
    static volatile unsigned int RightBits = 0x3f19999aU;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (RightBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x1111111180000001ULL : 0x1111111100000001ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleSubnormalUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x1111111100000002ULL;
    static volatile unsigned long long NegativeLeft = 0x1111111180000002ULL;
    static volatile float Two = 2.0f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Two)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x1111111180000002ULL : 0x1111111100000002ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleSubnormalRoundedUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x1111111100000005ULL;
    static volatile unsigned long long NegativeLeft = 0x1111111180000005ULL;
    static volatile float Right = 1.1f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x1111111180000005ULL : 0x1111111100000005ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile float Two = 2.0f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Two)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile float Half = 0.5f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Half)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddSingleOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile unsigned int PositiveLargeBits = 0x7f7fffffU;
    static volatile unsigned int NegativeLargeBits = 0xff7fffffU;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &NegativeLargeBits : &PositiveLargeBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "addss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSingleOverflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111117f7fffffULL;
    static volatile unsigned long long NegativeLeft = 0x11111111ff7fffffULL;
    static volatile unsigned int PositiveLargeBits = 0x7f7fffffU;
    static volatile unsigned int NegativeLargeBits = 0xff7fffffU;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned int *Right = Negative ? &PositiveLargeBits : &NegativeLargeBits;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "subss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111ff7fffffULL : 0x111111117f7fffffULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111110da24260ULL;
    static volatile unsigned long long NegativeLeft = 0x111111118da24260ULL;
    static volatile unsigned int RightBits = 0x2edbe6ffU;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (RightBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x111111118da24260ULL : 0x111111110da24260ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111110da24260ULL;
    static volatile unsigned long long NegativeLeft = 0x111111118da24260ULL;
    static volatile unsigned int RightBits = 0x501502f9U;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (RightBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x111111118da24260ULL : 0x111111110da24260ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile unsigned int InfinityBits = 0x7f800000U;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[infinity], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [infinity] "m" (InfinityBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x1111111100000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111117f800000ULL;
    static volatile unsigned int NegativeInfinityBits = 0xff800000U;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[negative], %%xmm1\n\t"
                         "addss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [negative] "m" (NegativeInfinityBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x111111117f800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111117f800000ULL;
    static volatile unsigned int PositiveInfinityBits = 0x7f800000U;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[positive], %%xmm1\n\t"
                         "subss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [positive] "m" (PositiveInfinityBits)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x111111117f800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Zero = 0.0f;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[zero], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [zero] "m" (Zero)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x1111111100000000ULL);
#endif
}

static unsigned int ApproximateSingleSourceBits(const char *Mode)
{
    if (strstr(Mode, "negzero") != NULL)
        return 0x80000000U;
    if (strstr(Mode, "zero") != NULL)
        return 0x00000000U;
    if (strstr(Mode, "neg") != NULL)
        return 0xc0000000U;
    return 0x7f800001U;
}

DECLSPEC_NOINLINE
static void TriggerRcpSingle(unsigned int SourceBits)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f800000ULL;
    volatile unsigned int Source = SourceBits;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[source], %%xmm1\n\t"
                         "rcpss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [source] "m" (Source)
                         : "xmm0", "xmm1", "memory");
#else
    (void)SourceBits;
    StoreDivideSinkBits(0x111111113f800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRsqrtSingle(unsigned int SourceBits)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f800000ULL;
    volatile unsigned int Source = SourceBits;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[source], %%xmm1\n\t"
                         "rsqrtss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [source] "m" (Source)
                         : "xmm0", "xmm1", "memory");
#else
    (void)SourceBits;
    StoreDivideSinkBits(0x111111113f800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRcpSingle(int Lane, unsigned int SourceBits)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x00000000U, 0x00000000U, 0x00000000U, 0x00000000U };

    S[Lane] = SourceBits;
    if (Lane == 2)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "rcpps %%xmm1, %%xmm0\n\t"
                             "psrldq $8, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "rcpps %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane;
    (void)SourceBits;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedRsqrtSingle(int Lane, unsigned int SourceBits)
{
#if defined(_M_AMD64)
    static volatile unsigned int D[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[4] __attribute__((aligned(16))) =
        { 0x00000000U, 0x00000000U, 0x00000000U, 0x00000000U };

    S[Lane] = SourceBits;
    if (Lane == 2)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "rsqrtps %%xmm1, %%xmm0\n\t"
                             "psrldq $8, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "rsqrtps %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (D[0]), [source] "m" (S[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane;
    (void)SourceBits;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float NegativeTwo = -2.0f;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[input], %%xmm1\n\t"
                         "sqrtss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (NegativeTwo)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x1111111100000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtSingleInvalidNonzeroDestination(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113fc00000ULL;
    static volatile float NegativeTwo = -2.0f;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[input], %%xmm1\n\t"
                         "sqrtss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (NegativeTwo)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x111111113fc00000ULL);
#endif
}

enum SingleNanOperation
{
    SingleNanAdd,
    SingleNanSubtract,
    SingleNanMultiply,
    SingleNanDivide
};

DECLSPEC_NOINLINE
static void TriggerBinarySingleNan(int Operation, int Negative, int Signaling)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f800000ULL;
    static volatile unsigned int PositiveQnanBits = 0x7fc00001U;
    static volatile unsigned int NegativeQnanBits = 0xffc00001U;
    static volatile unsigned int PositiveSnanBits = 0x7f800001U;
    static volatile unsigned int NegativeSnanBits = 0xff800001U;
    const volatile unsigned int *Right;

    if (Signaling)
        Right = Negative ? &NegativeSnanBits : &PositiveSnanBits;
    else
        Right = Negative ? &NegativeQnanBits : &PositiveQnanBits;
    if (Operation == SingleNanAdd)
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "movss (%[right]), %%xmm1\n\t"
                             "addss %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "xmm1", "memory");
    else if (Operation == SingleNanSubtract)
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "movss (%[right]), %%xmm1\n\t"
                             "subss %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "xmm1", "memory");
    else if (Operation == SingleNanMultiply)
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "movss (%[right]), %%xmm1\n\t"
                             "mulss %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "movss (%[right]), %%xmm1\n\t"
                             "divss %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x111111113f800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryMultiplySingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile unsigned int InfinityBits = 0x7f800000U;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "mulss %[infinity], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [infinity] "m" (InfinityBits)
                         : "xmm0", "memory");
#else
    TriggerMultiplySingleInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryAddSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111117f800000ULL;
    static volatile unsigned int NegativeInfinityBits = 0xff800000U;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "addss %[negative], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [negative] "m" (NegativeInfinityBits)
                         : "xmm0", "memory");
#else
    TriggerAddSingleInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemorySubtractSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111117f800000ULL;
    static volatile unsigned int PositiveInfinityBits = 0x7f800000U;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "subss %[positive], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [positive] "m" (PositiveInfinityBits)
                         : "xmm0", "memory");
#else
    TriggerSubtractSingleInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryDivideSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Zero = 0.0f;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "divss %[zero], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [zero] "m" (Zero)
                         : "xmm0", "memory");
#else
    TriggerDivideSingleInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryBinarySingleNan(int Operation, int Negative, int Signaling)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f800000ULL;
    static volatile unsigned int PositiveQnanBits = 0x7fc00001U;
    static volatile unsigned int NegativeQnanBits = 0xffc00001U;
    static volatile unsigned int PositiveSnanBits = 0x7f800001U;
    static volatile unsigned int NegativeSnanBits = 0xff800001U;
    const volatile unsigned int *Right;

    if (Signaling)
        Right = Negative ? &NegativeSnanBits : &PositiveSnanBits;
    else
        Right = Negative ? &NegativeQnanBits : &PositiveQnanBits;
    if (Operation == SingleNanAdd)
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "addss (%[right]), %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "memory");
    else if (Operation == SingleNanSubtract)
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "subss (%[right]), %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "memory");
    else if (Operation == SingleNanMultiply)
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "mulss (%[right]), %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "memory");
    else
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "divss (%[right]), %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "r" (Right)
                             : "xmm0", "memory");
#else
    TriggerBinarySingleNan(Operation, Negative, Signaling);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtSingleNan(int Negative, int Signaling)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile unsigned int PositiveQnanBits = 0x7fc00001U;
    static volatile unsigned int NegativeQnanBits = 0xffc00001U;
    static volatile unsigned int PositiveSnanBits = 0x7f800001U;
    static volatile unsigned int NegativeSnanBits = 0xff800001U;
    const volatile unsigned int *Input;

    if (Signaling)
        Input = Negative ? &NegativeSnanBits : &PositiveSnanBits;
    else
        Input = Negative ? &NegativeQnanBits : &PositiveQnanBits;
    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss (%[input]), %%xmm1\n\t"
                         "sqrtss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "r" (Input)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x1111111100000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleByZero(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f800000ULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf800000ULL;
    static volatile float Zero = 0.0f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[zero], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [zero] "m" (Zero)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111bf800000ULL : 0x111111113f800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryDivideSingleByZero(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f800000ULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf800000ULL;
    static volatile float Zero = 0.0f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "divss %[zero], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [zero] "m" (Zero)
                         : "xmm0", "memory");
#else
    TriggerDivideSingleByZero(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideByZero(void)
{
    volatile double One = 1.0;
    volatile double Zero = 0.0;

    DivideSink = One / Zero;
}

DECLSPEC_NOINLINE
static void TriggerMemoryDivideByZero(void)
{
#if defined(_M_AMD64)
    static volatile double One = 1.0;
    static volatile double Zero = 0.0;

    __asm__ __volatile__("movsd %[one], %%xmm0\n\t"
                         "divsd %[zero], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "m" (One), [zero] "m" (Zero)
                         : "xmm0", "memory");
#else
    TriggerDivideByZero();
#endif
}

DECLSPEC_NOINLINE
static void TriggerSignedDivideByZero(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveOne = 1.0;
    static volatile double NegativeOne = -1.0;
    static volatile double Zero = 0.0;
    const volatile double *One = Negative ? &NegativeOne : &PositiveOne;

    __asm__ __volatile__("movsd (%[one]), %%xmm0\n\t"
                         "movsd %[zero], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "r" (One), [zero] "m" (Zero)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double One = Negative ? -1.0 : 1.0;
    volatile double Zero = 0.0;

    DivideSink = One / Zero;
#endif
}

DECLSPEC_NOINLINE
static void TriggerSignedMemoryDivideByZero(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveOne = 1.0;
    static volatile double NegativeOne = -1.0;
    static volatile double Zero = 0.0;
    const volatile double *One = Negative ? &NegativeOne : &PositiveOne;

    __asm__ __volatile__("movsd (%[one]), %%xmm0\n\t"
                         "divsd %[zero], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "r" (One), [zero] "m" (Zero)
                         : "xmm0", "memory");
#else
    TriggerSignedDivideByZero(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtSingleDirectedInexact(unsigned int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Input = 2.0f;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[input], %%xmm1\n\t"
                         "sqrtss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x111111113fb504f3ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Input = 2.0f;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movss %[input], %%xmm1\n\t"
                         "sqrtss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0x111111113fb504f3ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemorySqrtSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Input = 2.0f;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "sqrtss %[input], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "xmm0", "memory");
#else
    TriggerSqrtSingleInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexRegisterSqrtSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Input = 2.0f;

    __asm__ __volatile__("movsd %[left], %%xmm8\n\t"
                         "movss %[input], %%xmm9\n\t"
                         "sqrtss %%xmm9, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "xmm8", "xmm9", "memory");
#else
    TriggerSqrtSingleInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemorySqrtSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Input = 2.0f;

    __asm__ __volatile__("lea %[input], %%r8\n\t"
                         "movsd %[left], %%xmm8\n\t"
                         "sqrtss (%%r8), %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "r8", "xmm8", "memory");
#else
    TriggerSqrtSingleInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexRegisterSqrtSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Input = -2.0f;

    __asm__ __volatile__("movsd %[left], %%xmm8\n\t"
                         "movss %[input], %%xmm9\n\t"
                         "sqrtss %%xmm9, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "xmm8", "xmm9", "memory");
#else
    TriggerSqrtSingleInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemorySqrtSingleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile float Input = -2.0f;

    __asm__ __volatile__("lea %[input], %%r8\n\t"
                         "movsd %[left], %%xmm8\n\t"
                         "sqrtss (%%r8), %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "r8", "xmm8", "memory");
#else
    TriggerSqrtSingleInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexRegisterSqrtSingleNan(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile unsigned int Input = 0x7f800001U;

    __asm__ __volatile__("movsd %[left], %%xmm8\n\t"
                         "movss %[input], %%xmm9\n\t"
                         "sqrtss %%xmm9, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "xmm8", "xmm9", "memory");
#else
    TriggerSqrtSingleNan(0, 1);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemorySqrtSingleNan(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x1111111100000000ULL;
    static volatile unsigned int Input = 0x7f800001U;

    __asm__ __volatile__("lea %[input], %%r8\n\t"
                         "movsd %[left], %%xmm8\n\t"
                         "sqrtss (%%r8), %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [input] "m" (Input)
                         : "r8", "xmm8", "memory");
#else
    TriggerSqrtSingleNan(0, 1);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[two], %%xmm0\n\t"
                         "sqrtsd %%xmm0, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [two] "m" (Two)
                         : "xmm0", "memory");
#else
    volatile double Two = 2.0;

    DivideSink = __builtin_sqrt(Two);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemorySqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double One = 1.0;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[one], %%xmm0\n\t"
                         "sqrtsd %[two], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "m" (One), [two] "m" (Two)
                         : "xmm0", "memory");
#else
    TriggerSqrtInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexRegisterSqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[two], %%xmm8\n\t"
                         "sqrtsd %%xmm8, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [two] "m" (Two)
                         : "xmm8", "memory");
#else
    TriggerSqrtInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemorySqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double One = 1.0;
    static volatile double Two = 2.0;

    __asm__ __volatile__("lea %[two], %%r8\n\t"
                         "movsd %[one], %%xmm8\n\t"
                         "sqrtsd (%%r8), %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "m" (One), [two] "m" (Two)
                         : "r8", "xmm8", "memory");
#else
    TriggerSqrtInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerBaseMemorySqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double One = 1.0;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[one], %%xmm0\n\t"
                         "sqrtsd (%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "m" (One), [base] "a" (&Two)
                         : "xmm0", "memory");
#else
    TriggerSqrtInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerSibMemorySqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double One = 1.0;
    static volatile double Operands[2] = { 0.0, 2.0 };
    size_t Index = 1;

    __asm__ __volatile__("movsd %[one], %%xmm0\n\t"
                         "sqrtsd (%[base],%[index],8), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "m" (One), [base] "a" (Operands), [index] "c" (Index)
                         : "xmm0", "memory");
#else
    TriggerSqrtInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerDisp8MemorySqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double One = 1.0;
    static volatile double Operands[2] = { 0.0, 2.0 };

    __asm__ __volatile__("movsd %[one], %%xmm0\n\t"
                         "sqrtsd 8(%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "m" (One), [base] "a" (Operands)
                         : "xmm0", "memory");
#else
    TriggerSqrtInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerDisp32MemorySqrtInexact(void)
{
#if defined(_M_AMD64)
    static volatile double One = 1.0;
    static volatile double Operands[257] = { [256] = 2.0 };

    __asm__ __volatile__("movsd %[one], %%xmm0\n\t"
                         "sqrtsd 2048(%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [one] "m" (One), [base] "a" (Operands)
                         : "xmm0", "memory");
#else
    TriggerSqrtInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertInexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtsd2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 2;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertTruncInexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvttsd2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 1;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertNegativeInexact(void)
{
#if defined(_M_AMD64)
    static volatile double NegativeOneAndHalf = -1.5;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtsd2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (NegativeOneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 0xfffffffeULL;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertTruncNegativeInexact(void)
{
#if defined(_M_AMD64)
    static volatile double NegativeOneAndHalf = -1.5;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvttsd2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (NegativeOneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 0xffffffffULL;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertInexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvtsd2si %[value], %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "memory");
#else
    TriggerConvertInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertTruncInexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvttsd2si %[value], %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "memory");
#else
    TriggerConvertTruncInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvert64Inexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtsd2si %%xmm0, %%rax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 2;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvert64Inexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvtsd2si %[value], %%rax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "memory");
#else
    TriggerConvert64Inexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvert64TruncNegativeInexact(void)
{
#if defined(_M_AMD64)
    static volatile double NegativeOneAndHalf = -1.5;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvttsd2si %%xmm0, %%rax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (NegativeOneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 0xffffffffffffffffULL;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvert64Invalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long QuietNaNBits = 0x7ff8000000000000ULL;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtsd2si %%xmm0, %%rax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (QuietNaNBits)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 0x8000000000000000ULL;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveValue = 1.2;
    static volatile double NegativeValue = -1.2;
    const volatile double *Input = Negative ? &NegativeValue : &PositiveValue;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[input]), %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtsd2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input)
                         : "rax", "xmm0", "memory");
#else
    volatile double Input = Negative ? -1.2 : 1.2;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = (double)(int)Input;
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexConvertInexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtsd2si %%xmm0, %%r8d\n\t"
                         "movq %%r8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "r8", "xmm0", "memory");
#else
    TriggerConvertInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemoryConvertInexact(void)
{
#if defined(_M_AMD64)
    static volatile double OneAndHalf = 1.5;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvtsd2si %[value], %%r8d\n\t"
                         "movq %%r8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "r8", "memory");
#else
    TriggerConvertInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertFromInt64Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x20000000000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movq %[value], %%rax\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsi2sd %%rax, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 0x4330000000000000ULL;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertFromInt64Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x20000000000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movsd %[initial], %%xmm0\n\t"
                         "cvtsi2sdq %[value], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "xmm0", "memory");
#else
    TriggerConvertFromInt64Inexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertToSingleFromInt64Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000101000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movq %[value], %%rax\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ss %%rax, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "rax", "xmm0", "memory");
#else
    StoreDivideSinkBits(0x3ff000004b800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertToSingleFromInt64Inexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000101000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ssq %[value], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "xmm0", "memory");
#else
    TriggerConvertToSingleFromInt64Inexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertToSingleFromInt64ExactLow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000100000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movq %[value], %%rax\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ss %%rax, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "rax", "xmm0", "memory");
#else
    StoreDivideSinkBits(0x3ff000003f800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertToSingleFromInt64ExactLow(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000100000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ssq %[value], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "xmm0", "memory");
#else
    TriggerConvertToSingleFromInt64ExactLow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertToSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveInteger = 0x0000000101000001ULL;
    static volatile unsigned long long NegativeInteger = 0x00000001feffffffULL;
    static volatile double InitialDestination = 1.0;
    const volatile unsigned long long *Input = Negative ? &NegativeInteger : &PositiveInteger;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movq (%[input]), %%rax\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ss %%rax, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input), [initial] "m" (InitialDestination)
                         : "rax", "xmm0", "memory");
#else
    (void)RoundingMode;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertToSingleFromInt32Inexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int PositiveInteger = 16777217;
    static volatile unsigned int NegativeInteger = 0xfeffffffU;
    static volatile double InitialDestination = 1.0;
    const volatile unsigned int *Input = Negative ? &NegativeInteger : &PositiveInteger;

    __asm__ __volatile__("movl (%[input]), %%eax\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ss %%eax, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input), [initial] "m" (InitialDestination)
                         : "rax", "xmm0", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x3ff00000cb800000ULL : 0x3ff000004b800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertToSingleFromInt32Inexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int PositiveInteger = 16777217;
    static volatile unsigned int NegativeInteger = 0xfeffffffU;
    static volatile double InitialDestination = 1.0;
    const volatile unsigned int *Input = Negative ? &NegativeInteger : &PositiveInteger;

    __asm__ __volatile__("movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ssl (%[input]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input), [initial] "m" (InitialDestination)
                         : "xmm0", "memory");
#else
    TriggerConvertToSingleFromInt32Inexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertToSingleRexDestinationInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000101000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movq %[value], %%rax\n\t"
                         "movsd %[initial], %%xmm8\n\t"
                         "cvtsi2ss %%rax, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "rax", "xmm8", "memory");
#else
    StoreDivideSinkBits(0x3ff000004b800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertToSingleRexSourceInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000101000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movq %[value], %%r8\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ss %%r8, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "r8", "xmm0", "memory");
#else
    StoreDivideSinkBits(0x3ff000004b800000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertToSingleRexDestinationInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000101000001ULL;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movsd %[initial], %%xmm8\n\t"
                         "cvtsi2ssq %[value], %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (InexactInteger), [initial] "m" (InitialDestination)
                         : "xmm8", "memory");
#else
    TriggerConvertToSingleRexDestinationInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertToSingleRexSourceInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long InexactInteger = 0x0000000101000001ULL;
    static volatile double InitialDestination = 1.0;
    const volatile unsigned long long *Input = &InexactInteger;

    __asm__ __volatile__("movq %[input], %%r8\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsi2ssq (%%r8), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input), [initial] "m" (InitialDestination)
                         : "r8", "xmm0", "memory");
#else
    TriggerMemoryConvertToSingleFromInt64Inexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToIntNegativeInexact(void)
{
#if defined(_M_AMD64)
    static volatile float NegativeOneAndHalf = -1.5f;

    __asm__ __volatile__("movss %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtss2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (NegativeOneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    StoreDivideSinkBits(0xfffffffeULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertSingleToIntNegativeInexact(void)
{
#if defined(_M_AMD64)
    static volatile float NegativeOneAndHalf = -1.5f;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvtss2si %[value], %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (NegativeOneAndHalf)
                         : "rax", "memory");
#else
    TriggerConvertSingleToIntNegativeInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToIntDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile float PositiveInput = 1.5f;
    static volatile float NegativeInput = -1.5f;
    const volatile float *Input = Negative ? &NegativeInput : &PositiveInput;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movss (%[input]), %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtss2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input)
                         : "rax", "xmm0", "memory");
#else
    if (Negative)
        TriggerConvertSingleToIntNegativeInexact();
    else
        StoreDivideSinkBits(2);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertTruncSingleToIntInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile float PositiveInput = 1.5f;
    static volatile float NegativeInput = -1.5f;
    const volatile float *Input = Negative ? &NegativeInput : &PositiveInput;

    __asm__ __volatile__("movss (%[input]), %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvttss2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input)
                         : "rax", "xmm0", "memory");
#else
    StoreDivideSinkBits(Negative ? 0xffffffffULL : 1);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertTruncSingleToIntInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile float PositiveInput = 1.5f;
    static volatile float NegativeInput = -1.5f;
    const volatile float *Input = Negative ? &NegativeInput : &PositiveInput;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvttss2si (%[input]), %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input)
                         : "rax", "memory");
#else
    TriggerConvertTruncSingleToIntInexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertSingleToDoubleInvalid(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned int Lane0Source[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned int Lane1Source[4] __attribute__((aligned(16))) =
        { 0x40000000U, 0x7f800001U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    const volatile unsigned int *Source = Lane1 ? Lane1Source : Lane0Source;

    if (Lane1)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtps2pd %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtps2pd %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedConvertSingleToDoubleInvalid(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned int Lane0Source[2] __attribute__((aligned(8))) =
        { 0x7f800001U, 0x40000000U };
    static volatile unsigned int Lane1Source[2] __attribute__((aligned(8))) =
        { 0x40000000U, 0x7f800001U };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    const volatile unsigned int *Source = Lane1 ? Lane1Source : Lane0Source;

    if (Lane1)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "cvtps2pd %[source], %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "cvtps2pd %[source], %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexPackedConvertSingleToDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x40000000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                         "movdqa %[source], %%xmm9\n\t"
                         "cvtps2pd %%xmm9, %%xmm8\n\t"
                         "movq %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm8", "xmm9", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertSingleToDoubleBothInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x7f800001U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtps2pd %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertSingleToDoubleBothInvalidState(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x7f800002U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x4008000000000000ULL };

    if (Lane1)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtps2pd %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtps2pd %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleInexact(int Lane1)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1Source[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x3ff199999999999aULL };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    const volatile unsigned long long *Source = Lane1 ? Lane1Source : Lane0Source;

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtpd2ps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void RunPackedConvertDoubleToSingle(const volatile unsigned long long *Source)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtpd2ps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)Source;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleBothInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x3ff199999999999aULL };

    RunPackedConvertDoubleToSingle(Source);
#else
    RunPackedConvertDoubleToSingle(NULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleDirectedInexact(unsigned int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };

    SetMxcsrRoundingMode(RoundingMode);
    RunPackedConvertDoubleToSingle(Source);
#else
    (void)RoundingMode;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleDistinctInvalid(int Lane)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Lane0InvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1InvalidSource[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x7ff0000000000001ULL };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x4008000000000000ULL, 0x4010000000000000ULL };
    const volatile unsigned long long *Source = Lane ? Lane1InvalidSource : Lane0InvalidSource;

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtpd2ps %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)Lane;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleSpecial(int Kind)
{
#if defined(_M_AMD64)
    static volatile unsigned long long OverflowSource[2] __attribute__((aligned(16))) =
        { 0x483d6329f1c35ca5ULL, 0x4000000000000000ULL };
    static volatile unsigned long long SubnormalSource[2] __attribute__((aligned(16))) =
        { 0x37a16c262777579cULL, 0x4000000000000000ULL };
    static volatile unsigned long long TinySource[2] __attribute__((aligned(16))) =
        { 0x0000000000000001ULL, 0x4000000000000000ULL };
    static volatile unsigned long long BigOverflowSource[2] __attribute__((aligned(16))) =
        { 0x7e37e43c8800759cULL, 0x4000000000000000ULL };
    static volatile unsigned long long NormalTinySource[2] __attribute__((aligned(16))) =
        { 0x01a56e1fc2f8f359ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1BigOverflowSource[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x7e37e43c8800759cULL };
    static volatile unsigned long long Lane1NormalTinySource[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x01a56e1fc2f8f359ULL };
    static volatile unsigned long long InvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x4000000000000000ULL };
    static volatile unsigned long long Lane1InvalidSource[2] __attribute__((aligned(16))) =
        { 0x4000000000000000ULL, 0x7ff0000000000001ULL };
    static volatile unsigned long long BothInvalidSource[2] __attribute__((aligned(16))) =
        { 0x7ff0000000000001ULL, 0x7ff0000000000001ULL };
    const volatile unsigned long long *Source = Kind == 0 ? OverflowSource :
                                                Kind == 1 ? SubnormalSource :
                                                Kind == 2 ? TinySource :
                                                Kind == 3 ? BigOverflowSource :
                                                Kind == 4 ? NormalTinySource :
                                                Kind == 5 ? Lane1BigOverflowSource :
                                                Kind == 6 ? Lane1NormalTinySource :
                                                Kind == 7 ? InvalidSource :
                                                Kind == 8 ? Lane1InvalidSource : BothInvalidSource;

    RunPackedConvertDoubleToSingle(Source);
#else
    (void)Kind;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedConvertDoubleToSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "cvtpd2ps %[source], %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleRexDestinationInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtpd2ps %%xmm1, %%xmm8\n\t"
                         "movq %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm1", "xmm8", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleRexSourceInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm8\n\t"
                         "cvtpd2ps %%xmm8, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm8", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryPackedConvertDoubleToSingleRexBaseInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    const volatile unsigned long long *SourcePointer = Source;

    __asm__ __volatile__("movq %[input], %%r8\n\t"
                         "movdqa %[destination], %%xmm0\n\t"
                         "cvtpd2ps (%%r8), %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (SourcePointer), [destination] "m" (Destination[0])
                         : "r8", "xmm0", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedConvertDoubleToSingleHighInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtpd2ps %%xmm1, %%xmm0\n\t"
                         "pxor %%xmm1, %%xmm1\n\t"
                         "movhlps %%xmm0, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToDoubleInvalid(int High)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x4000000000000000ULL };

    if (High)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movss %[source], %%xmm1\n\t"
                             "cvtss2sd %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movss %[source], %%xmm1\n\t"
                             "cvtss2sd %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)High;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDwordToSingleInexact(int LaneMask, int High)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16)));
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    unsigned int Lane;

    for (Lane = 0; Lane < 4; Lane++)
        Source[Lane] = (LaneMask & (1U << Lane)) ? 0x01000001U : Lane + 2;
    if (High)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtdq2ps %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtdq2ps %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)LaneMask;
    (void)High;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertDwordToSingleInexact(int LaneMask, int High)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16)));
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    unsigned int Lane;

    for (Lane = 0; Lane < 4; Lane++)
        Source[Lane] = (LaneMask & (1U << Lane)) ? 0x01000001U : Lane + 2;
    if (High)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "cvtdq2ps %[source], %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "cvtdq2ps %[source], %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "memory");
#else
    (void)LaneMask;
    (void)High;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexConvertDwordToSingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x01000001U, 2U, 3U, 4U };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                         "movdqa %[source], %%xmm9\n\t"
                         "cvtdq2ps %%xmm9, %%xmm8\n\t"
                         "movq %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm8", "xmm9", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToDwordInexact(int LaneMask, int Invalid, int High)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16)));
    static volatile const unsigned int Exact[4] =
        { 0x40000000U, 0x40400000U, 0x40800000U, 0x40a00000U };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };
    unsigned int Lane;

    for (Lane = 0; Lane < 4; Lane++)
    {
        Source[Lane] = Exact[Lane];
        if (LaneMask & (1U << Lane))
            Source[Lane] = Invalid ? 0x7f800001U : 0x3fc00000U;
    }
    if (High)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtps2dq %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtps2dq %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)LaneMask;
    (void)Invalid;
    (void)High;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertSingleToDwordInexact(int LaneMask, int Invalid, int High)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16)));
    static volatile const unsigned int Exact[4] =
        { 0x40000000U, 0x40400000U, 0x40800000U, 0x40a00000U };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };
    unsigned int Lane;

    for (Lane = 0; Lane < 4; Lane++)
    {
        Source[Lane] = Exact[Lane];
        if (LaneMask & (1U << Lane))
            Source[Lane] = Invalid ? 0x7f800001U : 0x3fc00000U;
    }
    if (High)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "cvtps2dq %[source], %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "cvtps2dq %[source], %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "memory");
#else
    (void)LaneMask;
    (void)Invalid;
    (void)High;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexConvertSingleToDwordInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x40400000U, 0x40800000U };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };

    __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                         "movdqa %[source], %%xmm9\n\t"
                         "cvtps2dq %%xmm9, %%xmm8\n\t"
                         "movq %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm8", "xmm9", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDoubleToDwordInexact(int LaneMask, int Invalid, int Truncate)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16)));
    static volatile const unsigned long long Exact[2] =
        { 0x4014000000000000ULL, 0x401c000000000000ULL };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };
    unsigned int Lane;

    for (Lane = 0; Lane < 2; Lane++)
    {
        Source[Lane] = Exact[Lane];
        if (LaneMask & (1U << Lane))
            Source[Lane] = Invalid ? 0x7ff0000000000001ULL : 0x3ff8000000000000ULL;
    }
    if (Truncate)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvttpd2dq %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtpd2dq %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)LaneMask;
    (void)Invalid;
    (void)Truncate;
    StoreDivideSinkBits(0);
#endif
}

#if defined(_M_AMD64)
DECLSPEC_NOINLINE
static void RunMemoryConvertDoubleToDword(const volatile unsigned long long *Source, int Truncate)
{
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };

    if (Truncate)
        __asm__ __volatile__("movq %[input], %%rax\n\t"
                             "movdqa %[destination], %%xmm0\n\t"
                             "cvttpd2dq (%%rax), %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [input] "r" (Source), [destination] "m" (Destination[0])
                             : "rax", "xmm0", "memory");
    else
        __asm__ __volatile__("movq %[input], %%rax\n\t"
                             "movdqa %[destination], %%xmm0\n\t"
                             "cvtpd2dq (%%rax), %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [input] "r" (Source), [destination] "m" (Destination[0])
                             : "rax", "xmm0", "memory");
}
#endif

DECLSPEC_NOINLINE
static void TriggerDirectedConvertDoubleToDwordInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x401c000000000000ULL };
    static volatile unsigned long long NegativeSource[2] __attribute__((aligned(16))) =
        { 0xbff8000000000000ULL, 0xc01c000000000000ULL };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };
    const volatile unsigned long long *Input = Negative ? NegativeSource : Source;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtpd2dq %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Input[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerHighConvertDoubleToDwordInexact(int LaneMask, int Invalid, int Truncate)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16)));
    static volatile const unsigned long long Exact[2] =
        { 0x4014000000000000ULL, 0x401c000000000000ULL };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };
    unsigned int Lane;

    for (Lane = 0; Lane < 2; Lane++)
    {
        Source[Lane] = Exact[Lane];
        if (LaneMask & (1U << Lane))
            Source[Lane] = Invalid ? 0x7ff0000000000001ULL : 0x3ff8000000000000ULL;
    }
    if (Truncate)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvttpd2dq %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvtpd2dq %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)LaneMask;
    (void)Invalid;
    (void)Truncate;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertDoubleToDwordInexact(int Invalid, int Truncate)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x401c000000000000ULL };

    if (Invalid)
        Source[0] = 0x7ff0000000000001ULL;
    RunMemoryConvertDoubleToDword(Source, Truncate);
#else
    (void)Invalid;
    (void)Truncate;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexConvertDoubleToDwordInexact(int Truncate)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3ff8000000000000ULL, 0x401c000000000000ULL };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };

    if (Truncate)
        __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                             "movdqa %[source], %%xmm9\n\t"
                             "cvttpd2dq %%xmm9, %%xmm8\n\t"
                             "movq %%xmm8, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm8", "xmm9", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                             "movdqa %[source], %%xmm9\n\t"
                             "cvtpd2dq %%xmm9, %%xmm8\n\t"
                             "movq %%xmm8, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm8", "xmm9", "memory");
#else
    (void)Truncate;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDirectedConvertDwordToSingleInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x01000001U, 2U, 3U, 4U };
    static volatile unsigned int NegativeSource[4] __attribute__((aligned(16))) =
        { 0xfeffffffU, 0xfffffffeU, 0xfffffffdU, 0xfffffffcU };
    const volatile unsigned int *Input = Negative ? NegativeSource : Source;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[source], %%xmm1\n\t"
                         "cvtdq2ps %%xmm1, %%xmm1\n\t"
                         "movq %%xmm1, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [source] "m" (Input[0])
                         : "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDirectedConvertSingleToDwordInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40000000U, 0x40400000U, 0x40800000U };
    static volatile unsigned int NegativeSource[4] __attribute__((aligned(16))) =
        { 0xbfc00000U, 0xc0000000U, 0xc0400000U, 0xc0800000U };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };
    const volatile unsigned int *Input = Negative ? NegativeSource : Source;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movdqa %[source], %%xmm1\n\t"
                         "cvtps2dq %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Input[0])
                         : "xmm0", "xmm1", "memory");
#else
    (void)RoundingMode;
    (void)Negative;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertTruncSingleToDwordInexact(int LaneMask, int Invalid, int High)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16)));
    static volatile const unsigned int Exact[4] =
        { 0x40000000U, 0x40400000U, 0x40800000U, 0x40a00000U };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };
    unsigned int Lane;

    for (Lane = 0; Lane < 4; Lane++)
    {
        Source[Lane] = Exact[Lane];
        if (LaneMask & (1U << Lane))
            Source[Lane] = Invalid ? 0x7f800001U : 0x3fc00000U;
    }
    if (High)
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvttps2dq %%xmm1, %%xmm0\n\t"
                             "pxor %%xmm1, %%xmm1\n\t"
                             "movhlps %%xmm0, %%xmm1\n\t"
                             "movq %%xmm1, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
    else
        __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                             "movdqa %[source], %%xmm1\n\t"
                             "cvttps2dq %%xmm1, %%xmm0\n\t"
                             "movq %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "memory");
#else
    (void)LaneMask;
    (void)Invalid;
    (void)High;
    StoreDivideSinkBits(0);
#endif
}

#if defined(_M_AMD64)
DECLSPEC_NOINLINE
static void RunMemoryConvertTruncSingleToDword(const volatile unsigned int *Source)
{
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };

    __asm__ __volatile__("movq %[input], %%rax\n\t"
                         "movdqa %[destination], %%xmm0\n\t"
                         "cvttps2dq (%%rax), %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Source), [destination] "m" (Destination[0])
                         : "rax", "xmm0", "memory");
}
#endif

DECLSPEC_NOINLINE
static void TriggerMemoryConvertTruncSingleToDwordInexact(int Invalid)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40400000U, 0x40800000U, 0x40a00000U };

    if (Invalid)
        Source[0] = 0x7f800001U;
    RunMemoryConvertTruncSingleToDword(Source);
#else
    (void)Invalid;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexConvertTruncSingleToDwordInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x3fc00000U, 0x40400000U, 0x40800000U, 0x40a00000U };
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U };

    __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                         "movdqa %[source], %%xmm9\n\t"
                         "cvttps2dq %%xmm9, %%xmm8\n\t"
                         "movq %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm8", "xmm9", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToDoubleDenormal(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source = 0x00000001U;
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x4000000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "movss %[source], %%xmm1\n\t"
                         "cvtss2sd %%xmm1, %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexConvertSingleToDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x7f800001U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x4000000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm8\n\t"
                         "movss %[source], %%xmm9\n\t"
                         "cvtss2sd %%xmm9, %%xmm8\n\t"
                         "movq %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm8", "xmm9", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertSingleToDoubleInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Source = 0x7f800001U;
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff0000000000000ULL, 0x4000000000000000ULL };

    __asm__ __volatile__("movdqa %[destination], %%xmm0\n\t"
                         "cvtss2sd %[source], %%xmm0\n\t"
                         "movq %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source)
                         : "xmm0", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDoubleToSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveInput = 1.1;
    static volatile double NegativeInput = -1.1;
    static volatile double InitialDestination = 1.0;
    const volatile double *Input = Negative ? &NegativeInput : &PositiveInput;

    __asm__ __volatile__("movsd (%[input]), %%xmm1\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsd2ss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input), [initial] "m" (InitialDestination)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x3ff00000bf8ccccdULL : 0x3ff000003f8ccccdULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertDoubleToSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveInput = 1.1;
    static volatile double NegativeInput = -1.1;
    static volatile double InitialDestination = 1.0;
    const volatile double *Input = Negative ? &NegativeInput : &PositiveInput;

    __asm__ __volatile__("movsd %[initial], %%xmm0\n\t"
                         "cvtsd2ss (%[input]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input), [initial] "m" (InitialDestination)
                         : "xmm0", "memory");
#else
    TriggerConvertDoubleToSingleInexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDoubleToSingleSpecial(int Kind, int Negative, int MemorySource)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveOverflowInput = 0x7e37e43c8800759cULL;
    static volatile unsigned long long NegativeOverflowInput = 0xfe37e43c8800759cULL;
    static volatile unsigned long long PositiveUnderflowInput = 0x37a16c262777579cULL;
    static volatile unsigned long long NegativeUnderflowInput = 0xb7a16c262777579cULL;
    static volatile unsigned long long PositiveTinyUnderflowInput = 0x01a56e1fc2f8f359ULL;
    static volatile unsigned long long NegativeTinyUnderflowInput = 0x81a56e1fc2f8f359ULL;
    static volatile unsigned long long SignalingNanInput = 0x7ff0000000000001ULL;
    static volatile double InitialDestination = 1.0;
    const volatile unsigned long long *Input = &PositiveOverflowInput;

    if (Kind == 1)
        Input = Negative ? &NegativeUnderflowInput : &PositiveUnderflowInput;
    else if (Kind == 2)
        Input = Negative ? &NegativeTinyUnderflowInput : &PositiveTinyUnderflowInput;
    else if (Kind == 3)
        Input = &SignalingNanInput;
    else if (Negative)
        Input = &NegativeOverflowInput;
    if (MemorySource)
        __asm__ __volatile__("movsd %[initial], %%xmm0\n\t"
                             "cvtsd2ss (%[input]), %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [input] "r" (Input), [initial] "m" (InitialDestination)
                             : "xmm0", "memory");
    else
        __asm__ __volatile__("movsd (%[input]), %%xmm1\n\t"
                             "movsd %[initial], %%xmm0\n\t"
                             "cvtsd2ss %%xmm1, %%xmm0\n\t"
                             "movsd %%xmm0, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [input] "r" (Input), [initial] "m" (InitialDestination)
                             : "xmm0", "xmm1", "memory");
#else
    (void)Kind;
    (void)Negative;
    (void)MemorySource;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDirectedConvertDoubleToSingleSpecial(int Kind, int Negative, int MemorySource,
                                                        unsigned int RoundingMode)
{
#if defined(_M_AMD64)
    SetMxcsrRoundingMode(RoundingMode);
#endif
    TriggerConvertDoubleToSingleSpecial(Kind, Negative, MemorySource);
}

DECLSPEC_NOINLINE
static void TriggerConvertDoubleToSingleInvalidDest(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long SignalingNanInput = 0x7ff0000000000001ULL;
    static volatile unsigned long long InitialDestination = 0x3ff0000012345678ULL;

    __asm__ __volatile__("movsd (%[input]), %%xmm1\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsd2ss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (&SignalingNanInput), [initial] "m" (InitialDestination)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDoubleToSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveInput = 1.1;
    static volatile double NegativeInput = -1.1;
    static volatile double InitialDestination = 1.0;
    const volatile double *Input = Negative ? &NegativeInput : &PositiveInput;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[input]), %%xmm1\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsd2ss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input), [initial] "m" (InitialDestination)
                         : "xmm0", "xmm1", "memory");
#else
    TriggerConvertDoubleToSingleInexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDoubleToSingleRexDestinationInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Input = 1.1;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movsd %[value], %%xmm1\n\t"
                         "movsd %[initial], %%xmm8\n\t"
                         "cvtsd2ss %%xmm1, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (Input), [initial] "m" (InitialDestination)
                         : "xmm1", "xmm8", "memory");
#else
    StoreDivideSinkBits(0x000000003f8ccccdULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertDoubleToSingleRexXmmSourceInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Input = 1.1;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movsd %[value], %%xmm8\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsd2ss %%xmm8, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (Input), [initial] "m" (InitialDestination)
                         : "xmm0", "xmm8", "memory");
#else
    StoreDivideSinkBits(0x000000003f8ccccdULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertDoubleToSingleRexDestinationInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Input = 1.1;
    static volatile double InitialDestination = 1.0;

    __asm__ __volatile__("movsd %[initial], %%xmm8\n\t"
                         "cvtsd2ss %[value], %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (Input), [initial] "m" (InitialDestination)
                         : "xmm8", "memory");
#else
    TriggerConvertDoubleToSingleRexDestinationInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertDoubleToSingleRexBaseInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Input = 1.1;
    static volatile double InitialDestination = 1.0;
    const volatile double *InputPointer = &Input;

    __asm__ __volatile__("movq %[input], %%r8\n\t"
                         "movsd %[initial], %%xmm0\n\t"
                         "cvtsd2ss (%%r8), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (InputPointer), [initial] "m" (InitialDestination)
                         : "r8", "xmm0", "memory");
#else
    TriggerConvertDoubleToSingleInexact(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexConvertFloatToInt32(int Single, int Truncate, int Invalid, int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int SingleInexact = 0x3fc00000U;
    static volatile unsigned int SingleInvalid = 0x7fc00000U;
    static volatile unsigned long long DoubleInexact = 0x3ff8000000000000ULL;
    static volatile unsigned long long DoubleInvalid = 0x7ff8000000000000ULL;
    const volatile void *Input = Single ? (Invalid ? (const volatile void *)&SingleInvalid :
                                                     (const volatile void *)&SingleInexact) :
                                          (Invalid ? (const volatile void *)&DoubleInvalid :
                                                     (const volatile void *)&DoubleInexact);

    if (Memory)
    {
        if (Single && Truncate)
            __asm__ __volatile__("xorl %%ebx, %%ebx\n\t"
                                 "vcvttss2si %[value], %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned int *)Input)
                                 : "rbx", "memory");
        else if (Single)
            __asm__ __volatile__("xorl %%ebx, %%ebx\n\t"
                                 "vcvtss2si %[value], %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned int *)Input)
                                 : "rbx", "memory");
        else if (Truncate)
            __asm__ __volatile__("xorl %%ebx, %%ebx\n\t"
                                 "vcvttsd2si %[value], %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "rbx", "memory");
        else
            __asm__ __volatile__("xorl %%ebx, %%ebx\n\t"
                                 "vcvtsd2si %[value], %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "rbx", "memory");
    }
    else
    {
        if (Single && Truncate)
            __asm__ __volatile__("movss %[value], %%xmm4\n\t"
                                 "xorl %%ebx, %%ebx\n\t"
                                 "vcvttss2si %%xmm4, %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned int *)Input)
                                 : "rbx", "xmm4", "memory");
        else if (Single)
            __asm__ __volatile__("movss %[value], %%xmm4\n\t"
                                 "xorl %%ebx, %%ebx\n\t"
                                 "vcvtss2si %%xmm4, %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned int *)Input)
                                 : "rbx", "xmm4", "memory");
        else if (Truncate)
            __asm__ __volatile__("movsd %[value], %%xmm4\n\t"
                                 "xorl %%ebx, %%ebx\n\t"
                                 "vcvttsd2si %%xmm4, %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "rbx", "xmm4", "memory");
        else
            __asm__ __volatile__("movsd %[value], %%xmm4\n\t"
                                 "xorl %%ebx, %%ebx\n\t"
                                 "vcvtsd2si %%xmm4, %%ebx\n\t"
                                 "movq %%rbx, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [value] "m" (*(const volatile unsigned long long *)Input)
                                 : "rbx", "xmm4", "memory");
    }
#else
    (void)Single;
    (void)Truncate;
    (void)Invalid;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToIntInvalid(int Truncate)
{
#if defined(_M_AMD64)
    static volatile unsigned int QuietNaN = 0x7fc00000;

    if (Truncate)
        __asm__ __volatile__("movss %[value], %%xmm0\n\t"
                             "xorl %%eax, %%eax\n\t"
                             "cvttss2si %%xmm0, %%eax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [value] "m" (QuietNaN)
                             : "rax", "xmm0", "memory");
    else
        __asm__ __volatile__("movss %[value], %%xmm0\n\t"
                             "xorl %%eax, %%eax\n\t"
                             "cvtss2si %%xmm0, %%eax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [value] "m" (QuietNaN)
                             : "rax", "xmm0", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertSingleToIntInvalid(int Truncate)
{
#if defined(_M_AMD64)
    static volatile unsigned int QuietNaN = 0x7fc00000;

    if (Truncate)
        __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                             "cvttss2si %[value], %%eax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [value] "m" (QuietNaN)
                             : "rax", "memory");
    else
        __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                             "cvtss2si %[value], %%eax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [value] "m" (QuietNaN)
                             : "rax", "memory");
#else
    TriggerConvertSingleToIntInvalid(Truncate);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToInt64Inexact(int Truncate, int Negative)
{
#if defined(_M_AMD64)
    static volatile float PositiveInput = 1.5f;
    static volatile float NegativeInput = -1.5f;
    const volatile float *Input = Negative ? &NegativeInput : &PositiveInput;

    if (Truncate)
        __asm__ __volatile__("movss (%[input]), %%xmm0\n\t"
                             "xorq %%rax, %%rax\n\t"
                             "cvttss2si %%xmm0, %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [input] "r" (Input)
                             : "rax", "xmm0", "memory");
    else
        __asm__ __volatile__("movss (%[input]), %%xmm0\n\t"
                             "xorq %%rax, %%rax\n\t"
                             "cvtss2si %%xmm0, %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [input] "r" (Input)
                             : "rax", "xmm0", "memory");
#else
    if (Negative)
        StoreDivideSinkBits(Truncate ? 0xffffffffULL : 0xfffffffeULL);
    else
        StoreDivideSinkBits(Truncate ? 1 : 2);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToIntRexDestinationInexact(void)
{
#if defined(_M_AMD64)
    static volatile float PositiveInput = 1.5f;

    __asm__ __volatile__("movss %[value], %%xmm0\n\t"
                         "xorq %%r8, %%r8\n\t"
                         "cvtss2si %%xmm0, %%r8\n\t"
                         "movq %%r8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (PositiveInput)
                         : "r8", "xmm0", "memory");
#else
    StoreDivideSinkBits(2);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToIntRexXmmSourceInexact(void)
{
#if defined(_M_AMD64)
    static volatile float PositiveInput = 1.5f;

    __asm__ __volatile__("movss %[value], %%xmm8\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtss2si %%xmm8, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (PositiveInput)
                         : "rax", "xmm8", "memory");
#else
    StoreDivideSinkBits(2);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertSingleToIntRexBaseInexact(void)
{
#if defined(_M_AMD64)
    static volatile float PositiveInput = 1.5f;
    const volatile float *Input = &PositiveInput;

    __asm__ __volatile__("movq %[input], %%r8\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtss2si (%%r8), %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [input] "r" (Input)
                         : "rax", "r8", "memory");
#else
    StoreDivideSinkBits(2);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertSingleToIntInexact(void)
{
#if defined(_M_AMD64)
    static volatile float OneAndHalf = 1.5f;

    __asm__ __volatile__("movss %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtss2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "xmm0", "memory");
#else
    StoreDivideSinkBits(2);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertSingleToIntInexact(void)
{
#if defined(_M_AMD64)
    static volatile float OneAndHalf = 1.5f;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvtss2si %[value], %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (OneAndHalf)
                         : "rax", "memory");
#else
    TriggerConvertSingleToIntInexact();
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long QuietNaNBits = 0x7ff8000000000000ULL;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvtsd2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (QuietNaNBits)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 0x80000000ULL;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerConvertTruncInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long QuietNaNBits = 0x7ff8000000000000ULL;

    __asm__ __volatile__("movsd %[value], %%xmm0\n\t"
                         "xorl %%eax, %%eax\n\t"
                         "cvttsd2si %%xmm0, %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (QuietNaNBits)
                         : "rax", "xmm0", "memory");
#else
    unsigned long long Output = 0x80000000ULL;
    StoreDivideSinkBits(Output);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryConvertInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long QuietNaNBits = 0x7ff8000000000000ULL;

    __asm__ __volatile__("xorl %%eax, %%eax\n\t"
                         "cvtsd2si %[value], %%eax\n\t"
                         "movq %%rax, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [value] "m" (QuietNaNBits)
                         : "rax", "memory");
#else
    TriggerConvertInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtInvalid(void)
{
#if defined(_M_AMD64)
    static volatile double NegativeTwo = -2.0;

    __asm__ __volatile__("movsd %[two], %%xmm0\n\t"
                         "sqrtsd %%xmm0, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [two] "m" (NegativeTwo)
                         : "xmm0", "memory");
#else
    volatile double NegativeTwo = -2.0;

    DivideSink = __builtin_sqrt(NegativeTwo);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSqrtDirectedInexact(unsigned int RoundingMode)
{
#if defined(_M_AMD64)
    static volatile double Two = 2.0;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd %[two], %%xmm0\n\t"
                         "sqrtsd %%xmm0, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [two] "m" (Two)
                         : "xmm0", "memory");
#else
    volatile double Two = 2.0;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = __builtin_sqrt(Two);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[two], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [two] "m" (Two)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double Two = 2.0;

    DivideSink = Large * Two;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "mulsd %[two], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [two] "m" (Two)
                         : "xmm0", "memory");
#else
    TriggerMultiplyOverflow();
#endif
}


DECLSPEC_NOINLINE
static void TriggerRexRegisterMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[large], %%xmm8\n\t"
                         "movsd %[two], %%xmm9\n\t"
                         "mulsd %%xmm9, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [two] "m" (Two)
                         : "xmm8", "xmm9", "memory");
#else
    TriggerMultiplyOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemoryMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Two = 2.0;

    __asm__ __volatile__("lea %[two], %%r8\n\t"
                         "movsd %[large], %%xmm8\n\t"
                         "mulsd (%%r8), %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [two] "m" (Two)
                         : "r8", "xmm8", "memory");
#else
    TriggerMultiplyOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 1.1f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111bf9ae148ULL : 0x111111113f9ae148ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 1.1f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "mulss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111bf9ae148ULL : 0x111111113f9ae148ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerBaseMemoryMultiplySingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f8ccccdULL;
    static volatile float Right = 1.1f;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "mulss (%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [base] "a" (&Right)
                         : "xmm0", "memory");
#else
    TriggerMultiplySingleInexact(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSibMemoryMultiplySingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f8ccccdULL;
    static volatile float Operands[2] = { 0.0f, 1.1f };
    size_t Index = 1;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "mulss (%[base],%[index],4), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [base] "a" (Operands), [index] "c" (Index)
                         : "xmm0", "memory");
#else
    TriggerMultiplySingleInexact(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDisp8MemoryMultiplySingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f8ccccdULL;
    static volatile float Operands[2] = { 0.0f, 1.1f };

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "mulss 4(%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [base] "a" (Operands)
                         : "xmm0", "memory");
#else
    TriggerMultiplySingleInexact(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDisp32MemoryMultiplySingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f8ccccdULL;
    static volatile float Operands[129] = { [128] = 1.1f };

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "mulss 512(%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [base] "a" (Operands)
                         : "xmm0", "memory");
#else
    TriggerMultiplySingleInexact(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexRegisterMultiplySingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f8ccccdULL;
    static volatile float Right = 1.1f;

    __asm__ __volatile__("movsd %[left], %%xmm8\n\t"
                         "movss %[right], %%xmm9\n\t"
                         "mulss %%xmm9, %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "xmm8", "xmm9", "memory");
#else
    TriggerMultiplySingleInexact(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerRexMemoryMultiplySingleInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left = 0x111111113f8ccccdULL;
    static volatile float Right = 1.1f;

    __asm__ __volatile__("lea %[right], %%r8\n\t"
                         "movsd %[left], %%xmm8\n\t"
                         "mulss (%%r8), %%xmm8\n\t"
                         "movsd %%xmm8, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "r8", "xmm8", "memory");
#else
    TriggerMultiplySingleInexact(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryMultiplySingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 1.1f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "mulss %[right], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "memory");
#else
    TriggerMultiplySingleInexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplyInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Left = 1.1;
    static volatile double Right = 1.1;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = 1.1;
    volatile double Right = 1.1;

    DivideSink = Left * Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplyInvalid(void)
{
#if defined(_M_AMD64)
    static volatile double Zero = 0.0;
    static volatile unsigned long long PositiveInfinityBits = 0x7ff0000000000000ULL;

    __asm__ __volatile__("movsd %[zero], %%xmm0\n\t"
                         "movsd %[infinity], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [zero] "m" (Zero), [infinity] "m" (PositiveInfinityBits)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Zero = 0.0;
    unsigned long long InfinityBits = 0x7ff0000000000000ULL;
    double Infinity;

    memcpy(&Infinity, &InfinityBits, sizeof(Infinity));
    DivideSink = Zero * Infinity;
#endif
}

DECLSPEC_NOINLINE
static void TriggerBaseMemoryMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "mulsd (%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [base] "a" (&Two)
                         : "xmm0", "memory");
#else
    TriggerMultiplyOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerSibMemoryMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Operands[2] = { 0.0, 2.0 };
    size_t Index = 1;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "mulsd (%[base],%[index],8), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [base] "a" (Operands), [index] "c" (Index)
                         : "xmm0", "memory");
#else
    TriggerMultiplyOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerDisp8MemoryMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Operands[2] = { 0.0, 2.0 };

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "mulsd 8(%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [base] "a" (Operands)
                         : "xmm0", "memory");
#else
    TriggerMultiplyOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerDisp32MemoryMultiplyOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Operands[257] = { [256] = 2.0 };

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "mulsd 2048(%[base]), %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [base] "a" (Operands)
                         : "xmm0", "memory");
#else
    TriggerMultiplyOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplyRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Factor = 1.1;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[factor], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [factor] "m" (Factor)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double Factor = 1.1;

    DivideSink = Large * Factor;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryMultiplyRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Factor = 1.1;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "mulsd %[factor], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [factor] "m" (Factor)
                         : "xmm0", "memory");
#else
    TriggerMultiplyRoundOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplyNegativeOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double NegativeLarge = -DBL_MAX;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[two], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (NegativeLarge), [two] "m" (Two)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double NegativeLarge = -DBL_MAX;
    volatile double Two = 2.0;

    DivideSink = NegativeLarge * Two;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryMultiplyNegativeOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double NegativeLarge = -DBL_MAX;
    static volatile double Two = 2.0;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "mulsd %[two], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (NegativeLarge), [two] "m" (Two)
                         : "xmm0", "memory");
#else
    TriggerMultiplyNegativeOverflow();
#endif
}

#if defined(_M_AMD64)
static void SetMxcsrRoundingMode(unsigned int RoundingMode)
{
    unsigned int Mxcsr = 0;

    __asm__ __volatile__("stmxcsr %[mxcsr]\n\t"
                         "andl $0xffff9fff, %[mxcsr]\n\t"
                         "orl %[roundbits], %[mxcsr]\n\t"
                         "ldmxcsr %[mxcsr]"
                         : [mxcsr] "+m" (Mxcsr)
                         : [roundbits] "r" ((RoundingMode & 3) << 13)
                         : "memory");
}
#else
static void SetMxcsrRoundingMode(unsigned int RoundingMode)
{
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
}
#endif

DECLSPEC_NOINLINE
static void TriggerMultiplyDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1.1;
    static volatile double NegativeLeft = -1.1;
    static volatile double Right = 1.1;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1.1 : 1.1;
    volatile double Right = 1.1;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left * Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplyUnderflowInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1e-300;
    static volatile double NegativeLeft = -1e-300;
    static volatile double Right = 1e-10;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1e-300 : 1e-300;
    volatile double Right = 1e-10;
    unsigned int Control = _RC_NEAR;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    else if (RoundingMode == 3)
        Control = _RC_CHOP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left * Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySubnormalUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = DBL_TRUE_MIN;
    static volatile double NegativeLeft = -DBL_TRUE_MIN;
    static volatile double Right = 0.6;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -DBL_TRUE_MIN : DBL_TRUE_MIN;
    volatile double Right = 0.6;

    DivideSink = Left * Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySubnormalRoundedUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1e-310;
    static volatile double NegativeLeft = -1e-310;
    static volatile double Right = 0.6;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1e-310 : 1e-310;
    volatile double Right = 0.6;

    DivideSink = Left * Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplySubnormalDirectedUnderflowInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1e-310;
    static volatile double NegativeLeft = -1e-310;
    static volatile double Right = 0.6;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1e-310 : 1e-310;
    volatile double Right = 0.6;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left * Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMultiplyDirectedOverflow(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLarge = DBL_MAX;
    static volatile double NegativeLarge = -DBL_MAX;
    static volatile double Factor = 1.1;
    const volatile double *Large = Negative ? &NegativeLarge : &PositiveLarge;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[large]), %%xmm0\n\t"
                         "movsd %[factor], %%xmm1\n\t"
                         "mulsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "r" (Large), [factor] "m" (Factor)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = Negative ? -DBL_MAX : DBL_MAX;
    volatile double Factor = 1.1;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Large * Factor;
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "addss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111bf666667ULL : 0x111111113fa66667ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryAddSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "addss %[right], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "memory");
#else
    TriggerAddSingleInexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float PositiveRight = 0.2f;
    static volatile float NegativeRight = -0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile float *Right = Negative ? &NegativeRight : &PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "addss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111bfa66667ULL : 0x111111113fa66667ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexAddDoubleInexact(int Memory)
{
#if defined(_M_AMD64)
    static volatile double Left = 1.1;
    static volatile double Right = 0.2;

    if (Memory)
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "vaddsd %[right], %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "m" (Right)
                             : "xmm0", "xmm2", "memory");
    else
        __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                             "movsd %[right], %%xmm1\n\t"
                             "vaddsd %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left), [right] "m" (Right)
                             : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Memory;
    StoreDivideSinkBits(0x3ff4cccccccccccdULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddDoubleInexact(int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3fc999999999999aULL, 0x4000000000000000ULL };

    if (Memory)
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vaddpd %[source], %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vmovdqa %[source], %%xmm1\n\t"
                             "vaddpd %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Memory;
    StoreDivideSinkBits(0x3ff4cccccccccccdULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexAddDoubleMergeInexact(int CaptureHigh)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Left[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x1122334455667788ULL };
    static volatile double Right = 0.2;

    if (CaptureHigh)
        __asm__ __volatile__("vmovdqa %[left], %%xmm0\n\t"
                             "movsd %[right], %%xmm1\n\t"
                             "vaddsd %%xmm1, %%xmm0, %%xmm2\n\t"
                             "psrldq $8, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right)
                             : "xmm0", "xmm1", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovdqa %[left], %%xmm0\n\t"
                             "movsd %[right], %%xmm1\n\t"
                             "vaddsd %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [left] "m" (Left[0]), [right] "m" (Right)
                             : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)CaptureHigh;
    StoreDivideSinkBits(0x1122334455667788ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexAddSingleMergeInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Left[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x11223344U, 0x55667788U, 0x99aabbccU };
    static volatile float Right = 0.2f;

    __asm__ __volatile__("vmovdqa %[left], %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "vaddss %%xmm1, %%xmm0, %%xmm2\n\t"
                         "psrldq $4, %%xmm2\n\t"
                         "movq %%xmm2, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left[0]), [right] "m" (Right)
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0x5566778811223344ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddDoubleHighInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Destination[2] __attribute__((aligned(16))) =
        { 0x3ff199999999999aULL, 0x4000000000000000ULL };
    static volatile unsigned long long Source[2] __attribute__((aligned(16))) =
        { 0x3fc999999999999aULL, 0x4000000000000000ULL };

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[source], %%xmm1\n\t"
                         "vaddpd %%xmm1, %%xmm0, %%xmm2\n\t"
                         "psrldq $8, %%xmm2\n\t"
                         "movq %%xmm2, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0x4010000000000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddDouble256UpperInexact(int Lane)
{
#if defined(_M_AMD64)
    unsigned long long LaneOffset = Lane * sizeof(unsigned long long);

    __asm__ __volatile__("subq $64, %%rsp\n\t"
                         "movq $0x5152535455565758, %%rax\n\t"
                         "movq %%rax, 32(%%rsp)\n\t"
                         "movq $0x6162636465666768, %%rax\n\t"
                         "movq %%rax, 40(%%rsp)\n\t"
                         "movq $0x7172737475767778, %%rax\n\t"
                         "movq %%rax, 48(%%rsp)\n\t"
                         "movq $0x8182838485868788, %%rax\n\t"
                         "movq %%rax, 56(%%rsp)\n\t"
                         "vmovupd 32(%%rsp), %%ymm2\n\t"
                         "movq $0x3ff199999999999a, %%rax\n\t"
                         "movq %%rax, (%%rsp)\n\t"
                         "movq $0x4000000000000000, %%rax\n\t"
                         "movq %%rax, 8(%%rsp)\n\t"
                         "movq $0x4008000000000000, %%rax\n\t"
                         "movq %%rax, 16(%%rsp)\n\t"
                         "movq $0x4010000000000000, %%rax\n\t"
                         "movq %%rax, 24(%%rsp)\n\t"
                         "vmovupd (%%rsp), %%ymm0\n\t"
                         "movq $0x3fc999999999999a, %%rax\n\t"
                         "movq %%rax, (%%rsp)\n\t"
                         "movq $0x3ff0000000000000, %%rax\n\t"
                         "movq %%rax, 8(%%rsp)\n\t"
                         "movq $0x4008000000000000, %%rax\n\t"
                         "movq %%rax, 16(%%rsp)\n\t"
                         "movq $0x4010000000000000, %%rax\n\t"
                         "movq %%rax, 24(%%rsp)\n\t"
                         "vmovupd (%%rsp), %%ymm1\n\t"
                         "vaddpd %%ymm1, %%ymm0, %%ymm2\n\t"
                         "vmovupd %%ymm2, (%%rsp)\n\t"
                         "movq %[laneoffset], %%rax\n\t"
                         "movq (%%rsp,%%rax), %%rax\n\t"
                         "movq %%rax, %[sink]\n\t"
                         "addq $64, %%rsp\n\t"
                         : [sink] "=m" (DivideSink), [laneoffset] "+r" (LaneOffset)
                         :
                         : "rax", "xmm0", "xmm1", "xmm2", "memory");
#else
    if (Lane == 3)
        StoreDivideSinkBits(0x4020000000000000ULL);
    else if (Lane == 2)
        StoreDivideSinkBits(0x4018000000000000ULL);
    else
        StoreDivideSinkBits(0x4008000000000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddDouble256Inexact(int Memory)
{
#if defined(_M_AMD64)
    static volatile double Operands[4] = { 0.2, 2.0, 3.0, 4.0 };

    if (Memory)
    {
        __asm__ __volatile__("subq $32, %%rsp\n\t"
                             "movq $0x3ff199999999999a, %%rax\n\t"
                             "movq %%rax, (%%rsp)\n\t"
                             "movq $0x4000000000000000, %%rax\n\t"
                             "movq %%rax, 8(%%rsp)\n\t"
                             "movq $0x4008000000000000, %%rax\n\t"
                             "movq %%rax, 16(%%rsp)\n\t"
                             "movq $0x4010000000000000, %%rax\n\t"
                             "movq %%rax, 24(%%rsp)\n\t"
                             "vmovupd (%%rsp), %%ymm0\n\t"
                             "vaddpd %[right], %%ymm0, %%ymm2\n\t"
                             "movq %%xmm2, %%rax\n\t"
                             "movq %%rax, %[sink]\n\t"
                             "addq $32, %%rsp\n\t"
                             : [sink] "=m" (DivideSink)
                             : [right] "m" (Operands[0])
                             : "rax", "xmm0", "xmm2", "memory");
    }
    else
    {
        __asm__ __volatile__("subq $32, %%rsp\n\t"
                             "movq $0x3ff199999999999a, %%rax\n\t"
                             "movq %%rax, (%%rsp)\n\t"
                             "movq $0x4000000000000000, %%rax\n\t"
                             "movq %%rax, 8(%%rsp)\n\t"
                             "movq $0x4008000000000000, %%rax\n\t"
                             "movq %%rax, 16(%%rsp)\n\t"
                             "movq $0x4010000000000000, %%rax\n\t"
                             "movq %%rax, 24(%%rsp)\n\t"
                             "vmovupd (%%rsp), %%ymm0\n\t"
                             "movq $0x3fc999999999999a, %%rax\n\t"
                             "movq %%rax, (%%rsp)\n\t"
                             "movq $0x3ff0000000000000, %%rax\n\t"
                             "movq %%rax, 8(%%rsp)\n\t"
                             "movq $0x4008000000000000, %%rax\n\t"
                             "movq %%rax, 16(%%rsp)\n\t"
                             "movq $0x4010000000000000, %%rax\n\t"
                             "movq %%rax, 24(%%rsp)\n\t"
                             "vmovupd (%%rsp), %%ymm1\n\t"
                             "vaddpd %%ymm1, %%ymm0, %%ymm2\n\t"
                             "movq %%xmm2, %%rax\n\t"
                             "movq %%rax, %[sink]\n\t"
                             "addq $32, %%rsp\n\t"
                             : [sink] "=m" (DivideSink)
                             :
                             : "rax", "xmm0", "xmm1", "xmm2", "memory");
    }
#else
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddSingleInexact(int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x40000000U, 0x40400000U, 0x40800000U };
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x40000000U, 0x40400000U };

    if (Memory)
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vaddps %[source], %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                             "vmovdqa %[source], %%xmm1\n\t"
                             "vaddps %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Memory;
    StoreDivideSinkBits(0x400000003fa66667ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddSingleHighInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[4] __attribute__((aligned(16))) =
        { 0x3f8ccccdU, 0x40000000U, 0x40400000U, 0x40800000U };
    static volatile unsigned int Source[4] __attribute__((aligned(16))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x40000000U, 0x40400000U };

    __asm__ __volatile__("vmovdqa %[destination], %%xmm0\n\t"
                         "vmovdqa %[source], %%xmm1\n\t"
                         "vaddps %%xmm1, %%xmm0, %%xmm2\n\t"
                         "psrldq $8, %%xmm2\n\t"
                         "movq %%xmm2, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "xmm2", "memory");
#else
    StoreDivideSinkBits(0x40e0000040a00000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddSingle256Inexact(int Memory)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[8] __attribute__((aligned(32))) =
        { 0x3f8ccccdU, 0x40000000U, 0x40400000U, 0x40800000U,
          0x40a00000U, 0x40c00000U, 0x40e00000U, 0x41000000U };
    static volatile unsigned int Source[8] __attribute__((aligned(32))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x40000000U, 0x40400000U,
          0x40800000U, 0x40a00000U, 0x40c00000U, 0x40e00000U };

    if (Memory)
        __asm__ __volatile__("vmovups %[destination], %%ymm0\n\t"
                             "vaddps %[source], %%ymm0, %%ymm2\n\t"
                             "movq %%xmm2, %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "rax", "xmm0", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovups %[destination], %%ymm0\n\t"
                             "vmovups %[source], %%ymm1\n\t"
                             "vaddps %%ymm1, %%ymm0, %%ymm2\n\t"
                             "movq %%xmm2, %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                             : "rax", "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Memory;
    StoreDivideSinkBits(0x400000003fa66667ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddSingle256UpperInexact(int Lane)
{
#if defined(_M_AMD64)
    static volatile unsigned int Destination[8] __attribute__((aligned(32))) =
        { 0x3f8ccccdU, 0x40000000U, 0x40400000U, 0x40800000U,
          0x40a00000U, 0x40c00000U, 0x40e00000U, 0x41000000U };
    static volatile unsigned int Source[8] __attribute__((aligned(32))) =
        { 0x3e4ccccdU, 0x3f800000U, 0x40000000U, 0x40400000U,
          0x40800000U, 0x40a00000U, 0x40c00000U, 0x40e00000U };
    static volatile unsigned int Result[8] __attribute__((aligned(32)));

    __asm__ __volatile__("vmovups %[destination], %%ymm0\n\t"
                         "vmovups %[source], %%ymm1\n\t"
                         "vaddps %%ymm1, %%ymm0, %%ymm2\n\t"
                         "vmovups %%ymm2, %[result]"
                         : [result] "=m" (Result)
                         : [destination] "m" (Destination[0]), [source] "m" (Source[0])
                         : "xmm0", "xmm1", "xmm2", "memory");
    StoreDivideSinkBits(Result[Lane]);
#else
    if (Lane == 7)
        StoreDivideSinkBits(0x41700000ULL);
    else if (Lane == 6)
        StoreDivideSinkBits(0x41500000ULL);
    else if (Lane == 5)
        StoreDivideSinkBits(0x41300000ULL);
    else
        StoreDivideSinkBits(0x41100000ULL);
#endif
}


#define TRIGGER_VEX_PACKED_SINGLE_ARITHMETIC(instruction) \
    do \
    { \
        if (Wide) \
            __asm__ __volatile__("vmovups %[left], %%ymm0\n\t" \
                                 "vmovups %[right], %%ymm1\n\t" \
                                 #instruction " %%ymm1, %%ymm0, %%ymm2\n\t" \
                                 "movq %%xmm2, %%rax\n\t" \
                                 "movq %%rax, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [left] "m" (Left[0]), [right] "m" (Right[0]) \
                                 : "rax", "xmm0", "xmm1", "xmm2", "memory"); \
        else \
            __asm__ __volatile__("vmovups %[left], %%xmm0\n\t" \
                                 "vmovups %[right], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0, %%xmm2\n\t" \
                                 "movq %%xmm2, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [left] "m" (Left[0]), [right] "m" (Right[0]) \
                                 : "xmm0", "xmm1", "xmm2", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerVexPackedSingleArithmeticInexact(int Operation, int Wide)
{
#if defined(_M_AMD64)
    unsigned int Left[8];
    unsigned int Right[8];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Left); ++Index)
    {
        Left[Index] = Operation == 0 ? 0x40000000U : 0x3f800000U;
        Right[Index] = 0x3f800000U;
    }
    if (Operation == 0)
    {
        Left[0] = 0x3f8ccccdU;
        Right[0] = 0x3e4ccccdU;
        TRIGGER_VEX_PACKED_SINGLE_ARITHMETIC(vsubps);
    }
    else if (Operation == 1)
    {
        Left[0] = 0x3f8ccccdU;
        Right[0] = 0x3f8ccccdU;
        TRIGGER_VEX_PACKED_SINGLE_ARITHMETIC(vmulps);
    }
    else
    {
        Left[0] = 0x3f8ccccdU;
        Right[0] = 0x3e99999aU;
        TRIGGER_VEX_PACKED_SINGLE_ARITHMETIC(vdivps);
    }
#else
    (void)Wide;
    if (Operation == 0)
        StoreDivideSinkBits(0x3f8000003f666667ULL);
    else if (Operation == 1)
        StoreDivideSinkBits(0x3f8000003f9ae148ULL);
    else
        StoreDivideSinkBits(0x3f800000406aaaaaULL);
#endif
}

#define TRIGGER_VEX_PACKED_DOUBLE_ARITHMETIC(instruction) \
    do \
    { \
        if (Wide) \
            __asm__ __volatile__("vmovupd %[left], %%ymm0\n\t" \
                                 "vmovupd %[right], %%ymm1\n\t" \
                                 #instruction " %%ymm1, %%ymm0, %%ymm2\n\t" \
                                 "movq %%xmm2, %%rax\n\t" \
                                 "movq %%rax, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [left] "m" (Left[0]), [right] "m" (Right[0]) \
                                 : "rax", "xmm0", "xmm1", "xmm2", "memory"); \
        else \
            __asm__ __volatile__("vmovupd %[left], %%xmm0\n\t" \
                                 "vmovupd %[right], %%xmm1\n\t" \
                                 #instruction " %%xmm1, %%xmm0, %%xmm2\n\t" \
                                 "movq %%xmm2, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [left] "m" (Left[0]), [right] "m" (Right[0]) \
                                 : "xmm0", "xmm1", "xmm2", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerVexPackedDoubleArithmeticInexact(int Operation, int Wide)
{
#if defined(_M_AMD64)
    unsigned long long Left[4];
    unsigned long long Right[4];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Left); ++Index)
    {
        Left[Index] = 0x4000000000000000ULL;
        Right[Index] = 0x4010000000000000ULL;
    }
    if (Operation == 0)
    {
        Left[0] = 0x3ff199999999999aULL;
        Right[0] = 0x3fc999999999999aULL;
        TRIGGER_VEX_PACKED_DOUBLE_ARITHMETIC(vsubpd);
    }
    else if (Operation == 1)
    {
        Left[0] = 0x3ff199999999999aULL;
        Right[0] = 0x3ff199999999999aULL;
        TRIGGER_VEX_PACKED_DOUBLE_ARITHMETIC(vmulpd);
    }
    else
    {
        Left[0] = 0x3ff199999999999aULL;
        Right[0] = 0x3fd3333333333333ULL;
        TRIGGER_VEX_PACKED_DOUBLE_ARITHMETIC(vdivpd);
    }
#else
    (void)Wide;
    if (Operation == 0)
        StoreDivideSinkBits(0x3fecccccccccccceULL);
    else if (Operation == 1)
        StoreDivideSinkBits(0x3ff35c28f5c28f5dULL);
    else
        StoreDivideSinkBits(0x400d555555555556ULL);
#endif
}


DECLSPEC_NOINLINE
static void TriggerVexPackedSqrtSingleInexact(int Wide)
{
#if defined(_M_AMD64)
    unsigned int Source[8];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Source); ++Index)
        Source[Index] = 0x3f800000U;
    Source[0] = 0x40000000U;
    if (Wide)
        __asm__ __volatile__("vmovups %[source], %%ymm1\n\t"
                             "vsqrtps %%ymm1, %%ymm2\n\t"
                             "movq %%xmm2, %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [source] "m" (Source[0])
                             : "rax", "xmm1", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovups %[source], %%xmm1\n\t"
                             "vsqrtps %%xmm1, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [source] "m" (Source[0])
                             : "xmm1", "xmm2", "memory");
#else
    (void)Wide;
    StoreDivideSinkBits(0x3f8000003fb504f3ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedSqrtDoubleInexact(int Wide)
{
#if defined(_M_AMD64)
    unsigned long long Source[4];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Source); ++Index)
        Source[Index] = 0x3ff0000000000000ULL;
    Source[0] = 0x4000000000000000ULL;
    if (Wide)
        __asm__ __volatile__("vmovupd %[source], %%ymm1\n\t"
                             "vsqrtpd %%ymm1, %%ymm2\n\t"
                             "movq %%xmm2, %%rax\n\t"
                             "movq %%rax, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [source] "m" (Source[0])
                             : "rax", "xmm1", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovupd %[source], %%xmm1\n\t"
                             "vsqrtpd %%xmm1, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [source] "m" (Source[0])
                             : "xmm1", "xmm2", "memory");
#else
    (void)Wide;
    StoreDivideSinkBits(0x3ff6a09e667f3bcdULL);
#endif
}


DECLSPEC_NOINLINE
static void TriggerVexPackedMinMaxSingleInvalid(int Max, int Wide)
{
#if defined(_M_AMD64)
    unsigned int Destination[8];
    unsigned int Left[8];
    unsigned int Right[8];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Left); ++Index)
    {
        Destination[Index] = 0x3f800000U;
        Left[Index] = 0x3f800000U;
        Right[Index] = 0x3f800000U;
    }
    Destination[0] = 0x40800000U;
    Destination[1] = 0x41000000U;
    Left[0] = 0x3fc00000U;
    Left[1] = 0x40000000U;
    Right[0] = 0x7f800001U;
    if (Wide)
    {
        if (Max)
            __asm__ __volatile__("vmovups %[destination], %%ymm2\n\t"
                                 "vmovups %[left], %%ymm0\n\t"
                                 "vmovups %[right], %%ymm1\n\t"
                                 "vmaxps %%ymm1, %%ymm0, %%ymm2\n\t"
                                 "movq %%xmm2, %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                                 : "rax", "xmm0", "xmm1", "xmm2", "memory");
        else
            __asm__ __volatile__("vmovups %[destination], %%ymm2\n\t"
                                 "vmovups %[left], %%ymm0\n\t"
                                 "vmovups %[right], %%ymm1\n\t"
                                 "vminps %%ymm1, %%ymm0, %%ymm2\n\t"
                                 "movq %%xmm2, %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                                 : "rax", "xmm0", "xmm1", "xmm2", "memory");
    }
    else if (Max)
        __asm__ __volatile__("vmovups %[destination], %%xmm2\n\t"
                             "vmovups %[left], %%xmm0\n\t"
                             "vmovups %[right], %%xmm1\n\t"
                             "vmaxps %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovups %[destination], %%xmm2\n\t"
                             "vmovups %[left], %%xmm0\n\t"
                             "vmovups %[right], %%xmm1\n\t"
                             "vminps %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Wide;
    StoreDivideSinkBits(Max ? 0x400000003fc00000ULL : 0x3f8000003fc00000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedMinMaxDoubleInvalid(int Max, int Wide)
{
#if defined(_M_AMD64)
    unsigned long long Destination[4];
    unsigned long long Left[4];
    unsigned long long Right[4];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Left); ++Index)
    {
        Destination[Index] = 0x3ff0000000000000ULL;
        Left[Index] = 0x3ff0000000000000ULL;
        Right[Index] = 0x3ff0000000000000ULL;
    }
    Destination[0] = 0x4010000000000000ULL;
    Destination[1] = 0x4020000000000000ULL;
    Left[0] = 0x3ff8000000000000ULL;
    Left[1] = 0x4000000000000000ULL;
    Right[0] = 0x7ff0000000000001ULL;
    if (Wide)
    {
        if (Max)
            __asm__ __volatile__("vmovupd %[destination], %%ymm2\n\t"
                                 "vmovupd %[left], %%ymm0\n\t"
                                 "vmovupd %[right], %%ymm1\n\t"
                                 "vmaxpd %%ymm1, %%ymm0, %%ymm2\n\t"
                                 "movq %%xmm2, %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                                 : "rax", "xmm0", "xmm1", "xmm2", "memory");
        else
            __asm__ __volatile__("vmovupd %[destination], %%ymm2\n\t"
                                 "vmovupd %[left], %%ymm0\n\t"
                                 "vmovupd %[right], %%ymm1\n\t"
                                 "vminpd %%ymm1, %%ymm0, %%ymm2\n\t"
                                 "movq %%xmm2, %%rax\n\t"
                                 "movq %%rax, %[sink]"
                                 : [sink] "=m" (DivideSink)
                                 : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                                 : "rax", "xmm0", "xmm1", "xmm2", "memory");
    }
    else if (Max)
        __asm__ __volatile__("vmovupd %[destination], %%xmm2\n\t"
                             "vmovupd %[left], %%xmm0\n\t"
                             "vmovupd %[right], %%xmm1\n\t"
                             "vmaxpd %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
    else
        __asm__ __volatile__("vmovupd %[destination], %%xmm2\n\t"
                             "vmovupd %[left], %%xmm0\n\t"
                             "vmovupd %[right], %%xmm1\n\t"
                             "vminpd %%xmm1, %%xmm0, %%xmm2\n\t"
                             "movq %%xmm2, %[sink]"
                             : [sink] "=m" (DivideSink)
                             : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                             : "xmm0", "xmm1", "xmm2", "memory");
#else
    (void)Max;
    (void)Wide;
    StoreDivideSinkBits(0x3ff8000000000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddsubSingle256UpperInexact(int Lane1)
{
#if defined(_M_AMD64)
    unsigned int Destination[8];
    unsigned int Left[8];
    unsigned int Right[8];
    size_t Index;
    size_t Lane = Lane1 ? 5 : 4;

    for (Index = 0; Index < ARRAYSIZE(Left); ++Index)
    {
        Destination[Index] = 0x3f800000U;
        Left[Index] = 0x3f800000U;
        Right[Index] = 0x3f800000U;
    }
    Left[Lane] = 0x3f8ccccdU;
    Right[Lane] = 0x3e4ccccdU;
    __asm__ __volatile__("vmovups %[destination], %%ymm2\n\t"
                         "vmovups %[left], %%ymm0\n\t"
                         "vmovups %[right], %%ymm1\n\t"
                         "vaddsubps %%ymm1, %%ymm0, %%ymm2\n\t"
                         "vextractf128 $1, %%ymm2, %%xmm4\n\t"
                         "movq %%xmm4, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "xmm2", "xmm4", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexPackedAddsubDouble256UpperInexact(int Lane1)
{
#if defined(_M_AMD64)
    unsigned long long Destination[4];
    unsigned long long Left[4];
    unsigned long long Right[4];
    size_t Index;
    size_t Lane = Lane1 ? 3 : 2;

    for (Index = 0; Index < ARRAYSIZE(Left); ++Index)
    {
        Destination[Index] = 0x3ff0000000000000ULL;
        Left[Index] = 0x3ff0000000000000ULL;
        Right[Index] = 0x3ff0000000000000ULL;
    }
    Left[Lane] = 0x3ff199999999999aULL;
    Right[Lane] = 0x3fc999999999999aULL;
    __asm__ __volatile__("vmovupd %[destination], %%ymm2\n\t"
                         "vmovupd %[left], %%ymm0\n\t"
                         "vmovupd %[right], %%ymm1\n\t"
                         "vaddsubpd %%ymm1, %%ymm0, %%ymm2\n\t"
                         "vextractf128 $1, %%ymm2, %%xmm4\n\t"
                         "pshufd $0xd, %%xmm4, %%xmm4\n\t"
                         "movq %%xmm4, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [destination] "m" (Destination[0]), [left] "m" (Left[0]), [right] "m" (Right[0])
                         : "xmm0", "xmm1", "xmm2", "xmm4", "memory");
#else
    (void)Lane1;
    StoreDivideSinkBits(0);
#endif
}

#define TRIGGER_PACKED_VEX256_HORIZONTAL_SINGLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("vmovups %[destination], %%ymm0\n\t" \
                                 #instruction " %[source], %%ymm0, %%ymm2\n\t" \
                                 "vextractf128 $1, %%ymm2, %%xmm4\n\t" \
                                 "movq %%xmm4, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm2", "xmm4", "memory"); \
        else \
            __asm__ __volatile__("vmovups %[destination], %%ymm0\n\t" \
                                 "vmovups %[source], %%ymm1\n\t" \
                                 #instruction " %%ymm1, %%ymm0, %%ymm2\n\t" \
                                 "vextractf128 $1, %%ymm2, %%xmm4\n\t" \
                                 "movq %%xmm4, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm1", "xmm2", "xmm4", "memory"); \
    } while (0)

#define TRIGGER_PACKED_VEX256_HORIZONTAL_DOUBLE(instruction) \
    do \
    { \
        if (Memory) \
            __asm__ __volatile__("vmovupd %[destination], %%ymm0\n\t" \
                                 #instruction " %[source], %%ymm0, %%ymm2\n\t" \
                                 "vextractf128 $1, %%ymm2, %%xmm4\n\t" \
                                 "pshufd $0xd, %%xmm4, %%xmm4\n\t" \
                                 "movq %%xmm4, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm2", "xmm4", "memory"); \
        else \
            __asm__ __volatile__("vmovupd %[destination], %%ymm0\n\t" \
                                 "vmovupd %[source], %%ymm1\n\t" \
                                 #instruction " %%ymm1, %%ymm0, %%ymm2\n\t" \
                                 "vextractf128 $1, %%ymm2, %%xmm4\n\t" \
                                 "pshufd $0xd, %%xmm4, %%xmm4\n\t" \
                                 "movq %%xmm4, %[sink]" \
                                 : [sink] "=m" (DivideSink) \
                                 : [destination] "m" (D[0]), [source] "m" (S[0]) \
                                 : "xmm0", "xmm1", "xmm2", "xmm4", "memory"); \
    } while (0)

DECLSPEC_NOINLINE
static void TriggerPackedVex256HaddSingleInexact(int Lane45, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[8] __attribute__((aligned(32))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U,
          0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[8] __attribute__((aligned(32))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U,
          0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    D[Lane45 ? 6 : 4] = 0x3f8ccccdU;
    D[Lane45 ? 7 : 5] = 0x3e4ccccdU;
    TRIGGER_PACKED_VEX256_HORIZONTAL_SINGLE(vhaddps);
#else
    (void)Lane45;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedVex256HaddDoubleInexact(int Lane23, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[4] __attribute__((aligned(32))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL,
          0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[4] __attribute__((aligned(32))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL,
          0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long *Pair = Lane23 == 3 ? S : D;

    Pair[2] = 0x3ff199999999999aULL;
    Pair[3] = 0x3fc999999999999aULL;
    TRIGGER_PACKED_VEX256_HORIZONTAL_DOUBLE(vhaddpd);
#else
    (void)Lane23;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedVex256HsubSingleInexact(int Lane45, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned int D[8] __attribute__((aligned(32))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U,
          0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };
    volatile unsigned int S[8] __attribute__((aligned(32))) =
        { 0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U,
          0x3f800000U, 0x3f800000U, 0x3f800000U, 0x3f800000U };

    D[Lane45 ? 6 : 4] = 0x3f8ccccdU;
    D[Lane45 ? 7 : 5] = 0x3e4ccccdU;
    TRIGGER_PACKED_VEX256_HORIZONTAL_SINGLE(vhsubps);
#else
    (void)Lane45;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerPackedVex256HsubDoubleInexact(int Lane23, int Memory)
{
#if defined(_M_AMD64)
    volatile unsigned long long D[4] __attribute__((aligned(32))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL,
          0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long S[4] __attribute__((aligned(32))) =
        { 0x3ff0000000000000ULL, 0x3ff0000000000000ULL,
          0x3ff0000000000000ULL, 0x3ff0000000000000ULL };
    volatile unsigned long long *Pair = Lane23 == 3 ? S : D;

    Pair[2] = 0x3ff199999999999aULL;
    Pair[3] = 0x3fc999999999999aULL;
    TRIGGER_PACKED_VEX256_HORIZONTAL_DOUBLE(vhsubpd);
#else
    (void)Lane23;
    (void)Memory;
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerVexAddDoubleYmmUpperInexact(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long Upper[2] __attribute__((aligned(16))) =
        { 0xa1a2a3a4a5a6a7a8ULL, 0xb1b2b3b4b5b6b7b8ULL };
    static volatile double Left = 1.1;
    static volatile double Right = 0.2;

    __asm__ __volatile__("vpxor %%xmm2, %%xmm2, %%xmm2\n\t"
                         "vinsertf128 $1, %[upper], %%ymm2, %%ymm2\n\t"
                         "movsd %[left], %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "vaddsd %%xmm1, %%xmm0, %%xmm2\n\t"
                         "vextractf128 $1, %%ymm2, %%xmm4\n\t"
                         "movq %%xmm4, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [upper] "m" (Upper[0]), [left] "m" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "xmm2", "xmm4", "memory");
#else
    StoreDivideSinkBits(0);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Left = 1.1;
    static volatile double Right = 0.2;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = 1.1;
    volatile double Right = 0.2;

    DivideSink = Left + Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddOppositeSignInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1.1;
    static volatile double NegativeLeft = -1.1;
    static volatile double PositiveRight = 0.2;
    static volatile double NegativeRight = -0.2;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile double *Right = Negative ? &PositiveRight : &NegativeRight;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd (%[right]), %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1.1 : 1.1;
    volatile double Right = Negative ? 0.2 : -0.2;

    DivideSink = Left + Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1.1;
    static volatile double NegativeLeft = -1.1;
    static volatile double PositiveRight = 0.2;
    static volatile double NegativeRight = -0.2;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile double *Right = Negative ? &PositiveRight : &NegativeRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd (%[right]), %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1.1 : 1.1;
    volatile double Right = Negative ? 0.2 : -0.2;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left + Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveInfinityBits = 0x7ff0000000000000ULL;
    static volatile unsigned long long NegativeInfinityBits = 0xfff0000000000000ULL;

    __asm__ __volatile__("movsd %[positive], %%xmm0\n\t"
                         "movsd %[negative], %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [positive] "m" (PositiveInfinityBits), [negative] "m" (NegativeInfinityBits)
                         : "xmm0", "xmm1", "memory");
#else
    unsigned long long PositiveInfinityBits = 0x7ff0000000000000ULL;
    unsigned long long NegativeInfinityBits = 0xfff0000000000000ULL;
    double PositiveInfinity;
    double NegativeInfinity;

    memcpy(&PositiveInfinity, &PositiveInfinityBits, sizeof(PositiveInfinity));
    memcpy(&NegativeInfinity, &NegativeInfinityBits, sizeof(NegativeInfinity));
    DivideSink = PositiveInfinity + NegativeInfinity;
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddUnderflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x0004000000000000ULL;
    static volatile unsigned long long NegativeLeft = 0x8004000000000000ULL;
    static volatile unsigned long long PositiveRight = 0x0004000000000000ULL;
    static volatile unsigned long long NegativeRight = 0x8004000000000000ULL;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned long long *Right = Negative ? &NegativeRight : &PositiveRight;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd (%[right]), %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x8008000000000000ULL : 0x0008000000000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[large], %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;

    DivideSink = Large + Large;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryAddOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "addsd %[large], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large)
                         : "xmm0", "memory");
#else
    TriggerAddOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddTieOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double HalfUlp = 0x1p971;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[half], %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [half] "m" (HalfUlp)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double HalfUlp = 0x1p971;

    DivideSink = Large + HalfUlp;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryAddTieOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double HalfUlp = 0x1p971;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "addsd %[half], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [half] "m" (HalfUlp)
                         : "xmm0", "memory");
#else
    TriggerAddTieOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerAddRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double RoundUlp = 0x1.4p972;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[round], %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [round] "m" (RoundUlp)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double RoundUlp = 0x1.4p972;

    DivideSink = Large + RoundUlp;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryAddRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double RoundUlp = 0x1.4p972;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "addsd %[round], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [round] "m" (RoundUlp)
                         : "xmm0", "memory");
#else
    TriggerAddRoundOverflow();
#endif
}


DECLSPEC_NOINLINE
static void TriggerAddDirectedOverflow(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLarge = DBL_MAX;
    static volatile double NegativeLarge = -DBL_MAX;
    static volatile double PositiveRoundUlp = 0x1.4p972;
    static volatile double NegativeRoundUlp = -0x1.4p972;
    const volatile double *Large = Negative ? &NegativeLarge : &PositiveLarge;
    const volatile double *RoundUlp = Negative ? &NegativeRoundUlp : &PositiveRoundUlp;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[large]), %%xmm0\n\t"
                         "movsd (%[round]), %%xmm1\n\t"
                         "addsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "r" (Large), [round] "r" (RoundUlp)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = Negative ? -DBL_MAX : DBL_MAX;
    volatile double RoundUlp = Negative ? -0x1.4p972 : 0x1.4p972;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Large + RoundUlp;
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "subss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111bfa66667ULL : 0x111111113f666667ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemorySubtractSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "subss %[right], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "memory");
#else
    TriggerSubtractSingleInexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float PositiveRight = 0.2f;
    static volatile float NegativeRight = -0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile float *Right = Negative ? &NegativeRight : &PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss (%[right]), %%xmm1\n\t"
                         "subss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111bf666667ULL : 0x111111113f666667ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Left = 1.1;
    static volatile double Right = -0.2;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = 1.1;
    volatile double Right = -0.2;

    DivideSink = Left - Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractSameSignInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1.1;
    static volatile double NegativeLeft = -1.1;
    static volatile double PositiveRight = 0.2;
    static volatile double NegativeRight = -0.2;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile double *Right = Negative ? &NegativeRight : &PositiveRight;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd (%[right]), %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1.1 : 1.1;
    volatile double Right = Negative ? -0.2 : 0.2;

    DivideSink = Left - Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1.1;
    static volatile double NegativeLeft = -1.1;
    static volatile double PositiveRight = 0.2;
    static volatile double NegativeRight = -0.2;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile double *Right = Negative ? &NegativeRight : &PositiveRight;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd (%[right]), %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1.1 : 1.1;
    volatile double Right = Negative ? -0.2 : 0.2;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left - Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractInvalid(void)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveInfinityBits = 0x7ff0000000000000ULL;

    __asm__ __volatile__("movsd %[positive], %%xmm0\n\t"
                         "movsd %[positive], %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [positive] "m" (PositiveInfinityBits)
                         : "xmm0", "xmm1", "memory");
#else
    unsigned long long PositiveInfinityBits = 0x7ff0000000000000ULL;
    double PositiveInfinity;

    memcpy(&PositiveInfinity, &PositiveInfinityBits, sizeof(PositiveInfinity));
    DivideSink = PositiveInfinity - PositiveInfinity;
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractUnderflow(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x0004000000000000ULL;
    static volatile unsigned long long NegativeLeft = 0x8004000000000000ULL;
    static volatile unsigned long long PositiveRight = 0x0004000000000000ULL;
    static volatile unsigned long long NegativeRight = 0x8004000000000000ULL;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;
    const volatile unsigned long long *Right = Negative ? &PositiveRight : &NegativeRight;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd (%[right]), %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "r" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x8008000000000000ULL : 0x0008000000000000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double NegativeLarge = -DBL_MAX;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[negative], %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [negative] "m" (NegativeLarge)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double NegativeLarge = -DBL_MAX;

    DivideSink = Large - NegativeLarge;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemorySubtractOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double NegativeLarge = -DBL_MAX;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "subsd %[negative], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [negative] "m" (NegativeLarge)
                         : "xmm0", "memory");
#else
    TriggerSubtractOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractTieOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double NegativeHalfUlp = -0x1p971;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[half], %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [half] "m" (NegativeHalfUlp)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double NegativeHalfUlp = -0x1p971;

    DivideSink = Large - NegativeHalfUlp;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemorySubtractTieOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double NegativeHalfUlp = -0x1p971;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "subsd %[half], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [half] "m" (NegativeHalfUlp)
                         : "xmm0", "memory");
#else
    TriggerSubtractTieOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerSubtractRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double NegativeRoundUlp = -0x1.4p972;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[round], %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [round] "m" (NegativeRoundUlp)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double NegativeRoundUlp = -0x1.4p972;

    DivideSink = Large - NegativeRoundUlp;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemorySubtractRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double NegativeRoundUlp = -0x1.4p972;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "subsd %[round], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [round] "m" (NegativeRoundUlp)
                         : "xmm0", "memory");
#else
    TriggerSubtractRoundOverflow();
#endif
}


DECLSPEC_NOINLINE
static void TriggerSubtractDirectedOverflow(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLarge = DBL_MAX;
    static volatile double NegativeLarge = -DBL_MAX;
    static volatile double PositiveRoundUlp = 0x1.4p972;
    static volatile double NegativeRoundUlp = -0x1.4p972;
    const volatile double *Large = Negative ? &NegativeLarge : &PositiveLarge;
    const volatile double *RoundUlp = Negative ? &PositiveRoundUlp : &NegativeRoundUlp;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[large]), %%xmm0\n\t"
                         "movsd (%[round]), %%xmm1\n\t"
                         "subsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "r" (Large), [round] "r" (RoundUlp)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = Negative ? -DBL_MAX : DBL_MAX;
    volatile double RoundUlp = Negative ? 0x1.4p972 : -0x1.4p972;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Large - RoundUlp;
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Half = 0.5;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[half], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [half] "m" (Half)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double Half = 0.5;

    DivideSink = Large / Half;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryDivideOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double Half = 0.5;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "divsd %[half], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [half] "m" (Half)
                         : "xmm0", "memory");
#else
    TriggerDivideOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double ThreeQuarters = 0.75;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "movsd %[divisor], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [divisor] "m" (ThreeQuarters)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = DBL_MAX;
    volatile double ThreeQuarters = 0.75;

    DivideSink = Large / ThreeQuarters;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryDivideRoundOverflow(void)
{
#if defined(_M_AMD64)
    static volatile double Large = DBL_MAX;
    static volatile double ThreeQuarters = 0.75;

    __asm__ __volatile__("movsd %[large], %%xmm0\n\t"
                         "divsd %[divisor], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "m" (Large), [divisor] "m" (ThreeQuarters)
                         : "xmm0", "memory");
#else
    TriggerDivideRoundOverflow();
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 0.3f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111c06aaaaaULL : 0x11111111406aaaaaULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movss %[right], %%xmm1\n\t"
                         "divss %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    StoreDivideSinkBits(Negative ? 0x11111111c0b00000ULL : 0x1111111140b00000ULL);
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryDivideSingleInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile unsigned long long PositiveLeft = 0x111111113f8ccccdULL;
    static volatile unsigned long long NegativeLeft = 0x11111111bf8ccccdULL;
    static volatile float Right = 0.2f;
    const volatile unsigned long long *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "divss %[right], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "memory");
#else
    TriggerDivideSingleInexact(Negative);
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideInexact(void)
{
#if defined(_M_AMD64)
    static volatile double Left = 1.1;
    static volatile double Right = 0.3;

    __asm__ __volatile__("movsd %[left], %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "m" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = 1.1;
    volatile double Right = 0.3;

    DivideSink = Left / Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideUnderflowInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1e-300;
    static volatile double NegativeLeft = -1e-300;
    static volatile double Right = 1e20;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1e-300 : 1e-300;
    volatile double Right = 1e20;
    unsigned int Control = _RC_NEAR;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    else if (RoundingMode == 3)
        Control = _RC_CHOP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left / Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSubnormalUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1e-310;
    static volatile double NegativeLeft = -1e-310;
    static volatile double Right = 2.0;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1e-310 : 1e-310;
    volatile double Right = 2.0;

    DivideSink = Left / Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSubnormalRoundedUnderflowInexact(int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1e-310;
    static volatile double NegativeLeft = -1e-310;
    static volatile double Right = 0.6;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1e-310 : 1e-310;
    volatile double Right = 0.6;

    DivideSink = Left / Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideSubnormalDirectedUnderflowInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1e-310;
    static volatile double NegativeLeft = -1e-310;
    static volatile double Right = 0.6;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1e-310 : 1e-310;
    volatile double Right = 0.6;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left / Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideDirectedInexact(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLeft = 1.1;
    static volatile double NegativeLeft = -1.1;
    static volatile double Right = 0.3;
    const volatile double *Left = Negative ? &NegativeLeft : &PositiveLeft;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[left]), %%xmm0\n\t"
                         "movsd %[right], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [left] "r" (Left), [right] "m" (Right)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Left = Negative ? -1.1 : 1.1;
    volatile double Right = 0.3;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Left / Right;
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideInvalid(void)
{
#if defined(_M_AMD64)
    static volatile double Zero = 0.0;

    __asm__ __volatile__("movsd %[zero], %%xmm0\n\t"
                         "movsd %[zero], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [zero] "m" (Zero)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Zero = 0.0;

    DivideSink = Zero / Zero;
#endif
}

DECLSPEC_NOINLINE
static void TriggerMemoryDivideInvalid(void)
{
#if defined(_M_AMD64)
    static volatile double Zero = 0.0;

    __asm__ __volatile__("movsd %[zero], %%xmm0\n\t"
                         "divsd %[zero], %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [zero] "m" (Zero)
                         : "xmm0", "memory");
#else
    TriggerDivideInvalid();
#endif
}

DECLSPEC_NOINLINE
static void TriggerDivideDirectedOverflow(unsigned int RoundingMode, int Negative)
{
#if defined(_M_AMD64)
    static volatile double PositiveLarge = DBL_MAX;
    static volatile double NegativeLarge = -DBL_MAX;
    static volatile double ThreeQuarters = 0.75;
    const volatile double *Large = Negative ? &NegativeLarge : &PositiveLarge;

    SetMxcsrRoundingMode(RoundingMode);
    __asm__ __volatile__("movsd (%[large]), %%xmm0\n\t"
                         "movsd %[divisor], %%xmm1\n\t"
                         "divsd %%xmm1, %%xmm0\n\t"
                         "movsd %%xmm0, %[sink]"
                         : [sink] "=m" (DivideSink)
                         : [large] "r" (Large), [divisor] "m" (ThreeQuarters)
                         : "xmm0", "xmm1", "memory");
#else
    volatile double Large = Negative ? -DBL_MAX : DBL_MAX;
    volatile double ThreeQuarters = 0.75;
    unsigned int Control = _RC_CHOP;

    if (RoundingMode == 1)
        Control = _RC_DOWN;
    else if (RoundingMode == 2)
        Control = _RC_UP;
    _controlfp_s(NULL, Control, _MCW_RC);
    DivideSink = Large / ThreeQuarters;
#endif
}

START_TEST(runtime_fpieee_child)
{
    const char *Mode = getenv("UCRTBASE_FPIEEE_MODE");
    FPIEEE_FLT_FN FpieeeFlt = ResolveFpieeeFlt();
    int Caught = 0;
    unsigned long long SinkBits = 0;
    char Result[512];

    ResumeMode = Mode != NULL && strstr(Mode, "resume") != NULL;
    MemoryMode = Mode != NULL && strstr(Mode, "mem") != NULL;
    MemoryRoundMode = Mode != NULL && strstr(Mode, "memround") != NULL;
    CanonicalResultMode = Mode != NULL && strstr(Mode, "canonresult") != NULL;
    MultiplyMode = Mode != NULL && !strncmp(Mode, "mul", 3);
    AddMode = Mode != NULL && !strncmp(Mode, "add", 3);
    SubtractMode = Mode != NULL && !strncmp(Mode, "sub", 3);
    DivideOverflowMode = Mode != NULL && (strstr(Mode, "divovf") != NULL ||
        ((strstr(Mode, "divss") != NULL || strstr(Mode, "divps") != NULL || strstr(Mode, "divpd") != NULL) && strstr(Mode, "ovf") != NULL));
    InvalidMode = Mode != NULL && strstr(Mode, "invalid") != NULL;
    InexactMode = Mode != NULL && strstr(Mode, "inexact") != NULL;
    UnderflowMode = Mode != NULL && strstr(Mode, "underflow") != NULL;
    KeepResultMode = Mode != NULL && strstr(Mode, "keep") != NULL;
    ConvertMode = Mode != NULL && strstr(Mode, "cvt") != NULL;
    SingleFixResultMode = Mode != NULL && (strstr(Mode, "ssfix") != NULL || strstr(Mode, "psfix") != NULL);
    DoubleFixResultMode = Mode != NULL && strstr(Mode, "sdfix") != NULL;
    DoubleFractionFixResultMode = Mode != NULL && strstr(Mode, "sdfracfix") != NULL;
    ConvertFixResultMode = Mode != NULL && ConvertMode && strstr(Mode, "fix") != NULL;
    CompareFixResultMode = Mode != NULL && strstr(Mode, "cmpfixun") != NULL ? 4 :
                           Mode != NULL && strstr(Mode, "cmpfixlt") != NULL ? 3 :
                           Mode != NULL && strstr(Mode, "cmpfixgt") != NULL ? 2 :
                           Mode != NULL && strstr(Mode, "cmpfixeq") != NULL ? 1 : 0;
    RawRecordMode = Mode != NULL && strstr(Mode, "raw") != NULL;
    FirstRecordMode = Mode != NULL && strstr(Mode, "firstrec") != NULL;
    SecondRecordMode = Mode != NULL && strstr(Mode, "secondrec") != NULL;
    if (Mode == NULL)
        _exit(2);
    if (FpieeeFlt == NULL)
    {
        WriteTrace("noexport;");
        _exit(2);
    }

    _clearfp();
    _controlfp_s(NULL, _EM_UNDERFLOW | _EM_OVERFLOW | _EM_INVALID | _EM_INEXACT, _MCW_EM);
    if (((MultiplyMode || AddMode || SubtractMode || DivideOverflowMode) && !InexactMode) ||
        (Mode != NULL && (strstr(Mode, "overflow") != NULL || strstr(Mode, "ovf") != NULL)))
        _controlfp_s(NULL, 0, _EM_OVERFLOW);
    if (InexactMode)
        _controlfp_s(NULL, 0, _EM_INEXACT);
    if (UnderflowMode)
        _controlfp_s(NULL, 0, _EM_UNDERFLOW);
    if (InvalidMode)
        _controlfp_s(NULL, 0, _EM_INVALID);

    __try
    {
        if (strstr(Mode, "x87div") != NULL)
        {
            TriggerX87DivideByZero();
        }
        else if (strstr(Mode, "x87") != NULL)
        {
            TriggerX87AddInexact(strstr(Mode, "unmask") != NULL);
        }
        else if ((strstr(Mode, "vaddss") != NULL || strstr(Mode, "vaddsd") != NULL ||
                  strstr(Mode, "vsubss") != NULL || strstr(Mode, "vsubsd") != NULL ||
                  strstr(Mode, "vmulss") != NULL || strstr(Mode, "vmulsd") != NULL ||
                  strstr(Mode, "vdivss") != NULL || strstr(Mode, "vdivsd") != NULL) && InvalidMode)
        {
            int Single = strstr(Mode, "ss") != NULL;
            int Operation = strstr(Mode, "vadds") != NULL ? 0 :
                            strstr(Mode, "vsubs") != NULL ? 1 :
                            strstr(Mode, "vmuls") != NULL ? 2 : 3;

            TriggerVexArithmeticInvalid(Single, Operation, MemoryMode);
        }
        else if ((strstr(Mode, "vaddss") != NULL || strstr(Mode, "vaddsd") != NULL ||
                  strstr(Mode, "vsubss") != NULL || strstr(Mode, "vsubsd") != NULL ||
                  strstr(Mode, "vmulss") != NULL || strstr(Mode, "vmulsd") != NULL ||
                  strstr(Mode, "vdivss") != NULL || strstr(Mode, "vdivsd") != NULL) &&
                 InexactMode && strstr(Mode, "dir") != NULL)
        {
            int Single = strstr(Mode, "ss") != NULL;
            int Operation = strstr(Mode, "vadds") != NULL ? 0 :
                            strstr(Mode, "vsubs") != NULL ? 1 :
                            strstr(Mode, "vmuls") != NULL ? 2 : 3;
            unsigned int RoundingMode = strstr(Mode, "down") != NULL ? 1 :
                                        strstr(Mode, "up") != NULL ? 2 : 3;

            TriggerVexArithmeticDirectedInexact(Single, Operation, RoundingMode,
                                                strstr(Mode, "neg") != NULL, MemoryMode);
        }
        else if ((strstr(Mode, "vsubss") != NULL || strstr(Mode, "vsubsd") != NULL ||
                  strstr(Mode, "vmulss") != NULL || strstr(Mode, "vmulsd") != NULL ||
                  strstr(Mode, "vdivss") != NULL || strstr(Mode, "vdivsd") != NULL) && InexactMode)
        {
            int Single = strstr(Mode, "ss") != NULL;
            int Operation = strstr(Mode, "vsubs") != NULL ? 1 :
                            strstr(Mode, "vmuls") != NULL ? 2 : 3;

            TriggerVexArithmeticInexact(Single, Operation, MemoryMode);
        }
        else if ((strstr(Mode, "vaddss") != NULL || strstr(Mode, "vaddsd") != NULL ||
                  strstr(Mode, "vsubss") != NULL || strstr(Mode, "vsubsd") != NULL ||
                  strstr(Mode, "vmulss") != NULL || strstr(Mode, "vmulsd") != NULL ||
                  strstr(Mode, "vdivss") != NULL || strstr(Mode, "vdivsd") != NULL) &&
                 strstr(Mode, "ovf") != NULL && strstr(Mode, "dir") != NULL)
        {
            int Single = strstr(Mode, "ss") != NULL;
            int Operation = strstr(Mode, "vadds") != NULL ? 0 :
                            strstr(Mode, "vsubs") != NULL ? 1 :
                            strstr(Mode, "vmuls") != NULL ? 2 : 3;
            unsigned int RoundingMode = strstr(Mode, "down") != NULL ? 1 :
                                        strstr(Mode, "up") != NULL ? 2 : 3;

            TriggerVexArithmeticDirectedOverflow(Single, Operation, RoundingMode,
                                                 strstr(Mode, "neg") != NULL, MemoryMode);
        }
        else if ((strstr(Mode, "vaddss") != NULL || strstr(Mode, "vaddsd") != NULL ||
                  strstr(Mode, "vsubss") != NULL || strstr(Mode, "vsubsd") != NULL ||
                  strstr(Mode, "vmulss") != NULL || strstr(Mode, "vmulsd") != NULL ||
                  strstr(Mode, "vdivss") != NULL || strstr(Mode, "vdivsd") != NULL) &&
                 strstr(Mode, "ovf") != NULL)
        {
            int Single = strstr(Mode, "ss") != NULL;
            int Operation = strstr(Mode, "vadds") != NULL ? 0 :
                            strstr(Mode, "vsubs") != NULL ? 1 :
                            strstr(Mode, "vmuls") != NULL ? 2 : 3;

            TriggerVexArithmeticOverflow(Single, Operation, MemoryMode);
        }
        else if ((strstr(Mode, "vaddss") != NULL || strstr(Mode, "vaddsd") != NULL ||
                  strstr(Mode, "vsubss") != NULL || strstr(Mode, "vsubsd") != NULL ||
                  strstr(Mode, "vmulss") != NULL || strstr(Mode, "vmulsd") != NULL ||
                  strstr(Mode, "vdivss") != NULL || strstr(Mode, "vdivsd") != NULL) && UnderflowMode)
        {
            int Single = strstr(Mode, "ss") != NULL;
            int Operation = strstr(Mode, "vadds") != NULL ? 0 :
                            strstr(Mode, "vsubs") != NULL ? 1 :
                            strstr(Mode, "vmuls") != NULL ? 2 : 3;

            TriggerVexArithmeticUnderflow(Single, Operation, MemoryMode);
        }
        else if ((strstr(Mode, "vdivss") != NULL || strstr(Mode, "vdivsd") != NULL) &&
                 strstr(Mode, "zero") != NULL)
        {
            TriggerVexArithmeticDivideZero(strstr(Mode, "ss") != NULL,
                                           strstr(Mode, "neg") != NULL,
                                           MemoryMode);
        }
        else if (strstr(Mode, "vsubps") != NULL || strstr(Mode, "vmulps") != NULL ||
                 strstr(Mode, "vdivps") != NULL)
        {
            int Operation = strstr(Mode, "vsubps") != NULL ? 0 :
                            strstr(Mode, "vmulps") != NULL ? 1 : 2;

            TriggerVexPackedSingleArithmeticInexact(Operation, strstr(Mode, "256") != NULL);
        }
        else if (strstr(Mode, "vsubpd") != NULL || strstr(Mode, "vmulpd") != NULL ||
                 strstr(Mode, "vdivpd") != NULL)
        {
            int Operation = strstr(Mode, "vsubpd") != NULL ? 0 :
                            strstr(Mode, "vmulpd") != NULL ? 1 : 2;

            TriggerVexPackedDoubleArithmeticInexact(Operation, strstr(Mode, "256") != NULL);
        }
        else if (strstr(Mode, "vaddsd") != NULL || strstr(Mode, "vaddpd") != NULL ||
                 strstr(Mode, "vaddss") != NULL || strstr(Mode, "vaddps") != NULL)
        {
            if (strstr(Mode, "vaddss") != NULL)
                TriggerVexAddSingleMergeInexact();
            else if (strstr(Mode, "vaddps") != NULL)
            {
                if (strstr(Mode, "256lane7") != NULL)
                    TriggerVexPackedAddSingle256UpperInexact(7);
                else if (strstr(Mode, "256lane6") != NULL)
                    TriggerVexPackedAddSingle256UpperInexact(6);
                else if (strstr(Mode, "256lane5") != NULL)
                    TriggerVexPackedAddSingle256UpperInexact(5);
                else if (strstr(Mode, "256lane4") != NULL)
                    TriggerVexPackedAddSingle256UpperInexact(4);
                else if (strstr(Mode, "256") != NULL)
                    TriggerVexPackedAddSingle256Inexact(MemoryMode);
                else if (strstr(Mode, "high") != NULL)
                    TriggerVexPackedAddSingleHighInexact();
                else
                    TriggerVexPackedAddSingleInexact(MemoryMode);
            }
            else if (strstr(Mode, "256lane3") != NULL)
                TriggerVexPackedAddDouble256UpperInexact(3);
            else if (strstr(Mode, "256lane2") != NULL)
                TriggerVexPackedAddDouble256UpperInexact(2);
            else if (strstr(Mode, "256lane1") != NULL)
                TriggerVexPackedAddDouble256UpperInexact(1);
            else if (strstr(Mode, "256") != NULL)
                TriggerVexPackedAddDouble256Inexact(MemoryMode);
            else if (strstr(Mode, "vaddpdhigh") != NULL)
                TriggerVexPackedAddDoubleHighInexact();
            else if (strstr(Mode, "ymmupper") != NULL)
                TriggerVexAddDoubleYmmUpperInexact();
            else if (strstr(Mode, "merge") != NULL || strstr(Mode, "high") != NULL)
                TriggerVexAddDoubleMergeInexact(strstr(Mode, "high") != NULL);
            else if (strstr(Mode, "vaddpd") != NULL)
                TriggerVexPackedAddDoubleInexact(MemoryMode);
            else
                TriggerVexAddDoubleInexact(MemoryMode);
        }
        else if (strstr(Mode, "roundss") != NULL || strstr(Mode, "roundsd") != NULL ||
                 strstr(Mode, "roundps") != NULL || strstr(Mode, "roundpd") != NULL)
        {
            int RoundingMode = strstr(Mode, "nearest") != NULL ? 0 :
                               strstr(Mode, "down") != NULL ? 1 :
                               strstr(Mode, "up") != NULL ? 2 : 3;

            if (strstr(Mode, "roundss") != NULL)
            {
                if (strstr(Mode, "vroundss") != NULL)
                    TriggerVexRoundScalarSingleInvalid();
                else if (MemoryMode)
                    TriggerMemoryScalarRoundSingleInvalid(RoundingMode);
                else
                    TriggerScalarRoundSingleInvalid(RoundingMode);
            }
            else if (strstr(Mode, "roundsd") != NULL)
            {
                if (strstr(Mode, "vroundsd") != NULL)
                    TriggerVexRoundScalarDoubleInvalid();
                else if (MemoryMode)
                    TriggerMemoryScalarRoundDoubleInvalid(RoundingMode);
                else
                    TriggerScalarRoundDoubleInvalid(RoundingMode);
            }
            else if (strstr(Mode, "roundps") != NULL)
            {
                if (strstr(Mode, "vroundps256lane") != NULL)
                    TriggerVexRoundSingle256UpperInvalid(strstr(Mode, "lane5") != NULL);
                else if (strstr(Mode, "vroundps128") != NULL)
                    TriggerVexRoundSingle128Invalid();
                else if (MemoryMode)
                    TriggerMemoryPackedRoundSingleInvalid();
                else if (strstr(Mode, "lane2up") != NULL)
                    TriggerPackedRoundSingleLane2UpInvalid();
                else if (strstr(Mode, "lane1control") != NULL)
                    TriggerPackedRoundSingleLane1ControlRoundingInvalid();
                else if (strstr(Mode, "lane1") != NULL || strstr(Mode, "lane2") != NULL ||
                         strstr(Mode, "lane3") != NULL)
                {
                    int Lane = strstr(Mode, "lane1") != NULL ? 1 :
                               strstr(Mode, "lane2") != NULL ? 2 : 3;

                    TriggerPackedRoundSingleLaneExactInvalid(Lane, Lane >= 2);
                }
                else
                    TriggerPackedRoundSingleInvalid();
            }
            else
            {
                if (strstr(Mode, "vroundpd256lane") != NULL)
                    TriggerVexRoundDouble256UpperInvalid(strstr(Mode, "lane3") != NULL ? 3 : 2);
                else if (strstr(Mode, "vroundpd128") != NULL)
                    TriggerVexRoundDouble128Invalid();
                else if (MemoryMode)
                    TriggerMemoryPackedRoundDoubleInvalid(strstr(Mode, "compact") != NULL);
                else if (strstr(Mode, "lane0up") != NULL)
                    TriggerPackedRoundDoubleLane0UpInvalid();
                else if (strstr(Mode, "lane1") != NULL)
                    TriggerPackedRoundDoubleLane1ExactInvalid();
                else
                    TriggerPackedRoundDoubleInvalid();
            }
        }
        else if (strstr(Mode, "comis") != NULL)
        {
            int Unordered = strstr(Mode, "ucomis") != NULL;
            int QuietNan = strstr(Mode, "qnan") != NULL;

            if (strstr(Mode, "vcomiss") != NULL)
                TriggerVexCompareSingleInvalid();
            else if (strstr(Mode, "vucomisd") != NULL)
                TriggerVexCompareDoubleInvalid();
            else if (strstr(Mode, "comiss") != NULL || strstr(Mode, "ucomiss") != NULL)
                TriggerScalarCompareSingleInvalid(Unordered, QuietNan, MemoryMode);
            else
                TriggerScalarCompareDoubleInvalid(Unordered, QuietNan, MemoryMode);
        }
        else if (strstr(Mode, "cmpps") != NULL || strstr(Mode, "cmppd") != NULL)
        {
            int Predicate = strstr(Mode, "unord") != NULL ? 3 :
                            strstr(Mode, "eq") != NULL ? 0 : 1;
            int Kind = strstr(Mode, "lane1") != NULL ? 1 :
                       strstr(Mode, "both") != NULL ? 2 :
                       strstr(Mode, "ltqnan") != NULL ? 4 :
                       strstr(Mode, "qnan") != NULL ? 3 : 0;

            if (strstr(Mode, "cmpps") != NULL)
            {
                if (strstr(Mode, "vcmpps256lane") != NULL)
                    TriggerVexCmpSingle256UpperInvalid(strstr(Mode, "lane5") != NULL);
                else if (strstr(Mode, "vcmpps128imm") != NULL)
                    TriggerVexCmpSingle128ExtendedInvalid(strstr(Mode, "imm10") != NULL ? 0x10 :
                                                          strstr(Mode, "imm13") != NULL ? 0x13 :
                                                          strstr(Mode, "imm08") != NULL ? 0x08 : 0x1f,
                                                          strstr(Mode, "lane1") != NULL ? 1 :
                                                          strstr(Mode, "snan") != NULL ? 2 : 0);
                else if (strstr(Mode, "vcmpps128") != NULL)
                    TriggerVexCmpSingle128Invalid();
                else
                    TriggerPackedCmpSingleInvalid(Predicate, Kind, MemoryMode);
            }
            else
            {
                if (strstr(Mode, "vcmppd256lane") != NULL)
                    TriggerVexCmpDouble256UpperInvalid(strstr(Mode, "lane3") != NULL ? 3 : 2);
                else if (strstr(Mode, "vcmppd128imm") != NULL)
                    TriggerVexCmpDouble128ExtendedInvalid();
                else if (strstr(Mode, "vcmppd128") != NULL)
                    TriggerVexCmpDouble128Invalid();
                else
                    TriggerPackedCmpDoubleInvalid(Predicate, Kind, MemoryMode);
            }
        }
        else if (strstr(Mode, "cmpss") != NULL || strstr(Mode, "cmpsd") != NULL)
        {
            int Predicate = strstr(Mode, "unord") != NULL ? 3 :
                            strstr(Mode, "eq") != NULL ? 0 : 1;
            int QuietNan = strstr(Mode, "qnan") != NULL;

            if (strstr(Mode, "cmpss") != NULL)
            {
                if (strstr(Mode, "vcmpss") != NULL)
                    TriggerVexCmpScalarSingleInvalid();
                else
                    TriggerScalarCmpSingleInvalid(Predicate, QuietNan, MemoryMode);
            }
            else
            {
                if (strstr(Mode, "vcmpsd") != NULL)
                    TriggerVexCmpScalarDoubleInvalid();
                else
                    TriggerScalarCmpDoubleInvalid(Predicate, QuietNan, MemoryMode);
            }
        }
        else if (strstr(Mode, "vaddsubps256") != NULL || strstr(Mode, "vaddsubpd256") != NULL)
        {
            int Lane1 = strstr(Mode, "lane5") != NULL || strstr(Mode, "lane3") != NULL;

            if (strstr(Mode, "vaddsubps256") != NULL)
                TriggerVexPackedAddsubSingle256UpperInexact(Lane1);
            else
                TriggerVexPackedAddsubDouble256UpperInexact(Lane1);
        }
        else if (strstr(Mode, "addsubps") != NULL || strstr(Mode, "addsubpd") != NULL)
        {
            int Kind = strstr(Mode, "lane1") != NULL ? 1 :
                       strstr(Mode, "both") != NULL ? 2 : 0;

            if (strstr(Mode, "addsubps") != NULL)
            {
                if (strstr(Mode, "inexact") != NULL)
                    TriggerPackedAddsubSingleInexact(Kind, MemoryMode);
                else if (strstr(Mode, "overflow") != NULL || strstr(Mode, "underflow") != NULL)
                    TriggerPackedAddsubSingleScaled(MemoryMode);
                else
                    TriggerPackedAddsubSingleInvalid(Kind, MemoryMode);
            }
            else
            {
                if (strstr(Mode, "inexact") != NULL)
                    TriggerPackedAddsubDoubleInexact(Kind, MemoryMode);
                else if (strstr(Mode, "overflow") != NULL || strstr(Mode, "underflow") != NULL)
                    TriggerPackedAddsubDoubleScaled(MemoryMode);
                else
                    TriggerPackedAddsubDoubleInvalid(Kind, MemoryMode);
            }
        }
        else if (strstr(Mode, "haddps") != NULL || strstr(Mode, "haddpd") != NULL ||
                 strstr(Mode, "hsubps") != NULL || strstr(Mode, "hsubpd") != NULL)
        {
            int Kind = strstr(Mode, "lane1") != NULL ? 1 :
                       strstr(Mode, "both") != NULL ? 2 : 0;
            int Lane23 = strstr(Mode, "lane3") != NULL ? 3 :
                         strstr(Mode, "lane2") != NULL ? 2 : -1;
            int Lane45 = strstr(Mode, "lane5") != NULL ? 1 : 0;

            if (strstr(Mode, "haddps") != NULL)
            {
                if (strstr(Mode, "vhaddps256") != NULL && strstr(Mode, "inexact") != NULL)
                    TriggerPackedVex256HaddSingleInexact(Lane45, MemoryMode);
                else if (strstr(Mode, "inexact") != NULL && Lane23 >= 0)
                    TriggerPackedHaddSingleLane23Inexact(Lane23, MemoryMode);
                else if (strstr(Mode, "inexact") != NULL)
                    TriggerPackedHaddSingleInexact(Kind, MemoryMode);
                else if (strstr(Mode, "overflow") != NULL || strstr(Mode, "underflow") != NULL)
                    TriggerPackedHaddSingleScaled(MemoryMode);
                else
                    TriggerPackedHaddSingleInvalid(Kind, MemoryMode);
            }
            else if (strstr(Mode, "haddpd") != NULL)
            {
                if (strstr(Mode, "vhaddpd256") != NULL && strstr(Mode, "inexact") != NULL)
                    TriggerPackedVex256HaddDoubleInexact(Lane23, MemoryMode);
                else if (strstr(Mode, "inexact") != NULL)
                    TriggerPackedHaddDoubleInexact(Kind, MemoryMode);
                else if (strstr(Mode, "overflow") != NULL || strstr(Mode, "underflow") != NULL)
                    TriggerPackedHaddDoubleScaled(MemoryMode);
                else
                    TriggerPackedHaddDoubleInvalid(Kind, MemoryMode);
            }
            else if (strstr(Mode, "hsubps") != NULL)
            {
                if (strstr(Mode, "vhsubps256") != NULL && strstr(Mode, "inexact") != NULL)
                    TriggerPackedVex256HsubSingleInexact(Lane45, MemoryMode);
                else if (strstr(Mode, "inexact") != NULL && Lane23 >= 0)
                    TriggerPackedHsubSingleLane23Inexact(Lane23, MemoryMode);
                else if (strstr(Mode, "inexact") != NULL)
                    TriggerPackedHsubSingleInexact(Kind, MemoryMode);
                else if (strstr(Mode, "overflow") != NULL || strstr(Mode, "underflow") != NULL)
                    TriggerPackedHsubSingleScaled(MemoryMode);
                else
                    TriggerPackedHsubSingleInvalid(Kind, MemoryMode);
            }
            else
            {
                if (strstr(Mode, "vhsubpd256") != NULL && strstr(Mode, "inexact") != NULL)
                    TriggerPackedVex256HsubDoubleInexact(Lane23, MemoryMode);
                else if (strstr(Mode, "inexact") != NULL)
                    TriggerPackedHsubDoubleInexact(Kind, MemoryMode);
                else if (strstr(Mode, "overflow") != NULL || strstr(Mode, "underflow") != NULL)
                    TriggerPackedHsubDoubleScaled(MemoryMode);
                else
                    TriggerPackedHsubDoubleInvalid(Kind, MemoryMode);
            }
        }
        else if (ConvertMode)
        {
            int TruncMode = strstr(Mode, "trunc") != NULL;

            if (strstr(Mode, "cvtpd2dq") != NULL || strstr(Mode, "cvttpd2dq") != NULL)
            {
                int LaneMask = 1;
                int Invalid = strstr(Mode, "invalid") != NULL;
                int Truncate = strstr(Mode, "cvttpd2dq") != NULL;

                if (strstr(Mode, "both") != NULL)
                    LaneMask = 3;
                else if (strstr(Mode, "lane1") != NULL)
                    LaneMask = 2;
                if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerDirectedConvertDoubleToDwordInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "high") != NULL)
                    TriggerHighConvertDoubleToDwordInexact(LaneMask, Invalid, Truncate);
                else if (MemoryMode)
                    TriggerMemoryConvertDoubleToDwordInexact(Invalid, Truncate);
                else if (strstr(Mode, "rex") != NULL)
                    TriggerRexConvertDoubleToDwordInexact(Truncate);
                else
                    TriggerConvertDoubleToDwordInexact(LaneMask, Invalid, Truncate);
            }
            else if (strstr(Mode, "cvttps2dq") != NULL)
            {
                int LaneMask = 1;
                int Invalid = strstr(Mode, "invalid") != NULL;

                if (strstr(Mode, "both") != NULL)
                    LaneMask = 3;
                else if (strstr(Mode, "lane2") != NULL)
                    LaneMask = 4;
                else if (strstr(Mode, "lane1") != NULL)
                    LaneMask = 2;
                if (MemoryMode)
                    TriggerMemoryConvertTruncSingleToDwordInexact(Invalid);
                else if (strstr(Mode, "rex") != NULL)
                    TriggerRexConvertTruncSingleToDwordInexact();
                else
                    TriggerConvertTruncSingleToDwordInexact(LaneMask, Invalid, strstr(Mode, "high") != NULL);
            }
            else if (strstr(Mode, "cvtps2dq") != NULL)
            {
                int LaneMask = 1;
                int Invalid = strstr(Mode, "invalid") != NULL;

                if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerDirectedConvertSingleToDwordInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else
                {
                if (strstr(Mode, "both") != NULL)
                    LaneMask = 3;
                else if (strstr(Mode, "lane3") != NULL)
                    LaneMask = 8;
                else if (strstr(Mode, "lane2") != NULL)
                    LaneMask = 4;
                else if (strstr(Mode, "lane1") != NULL)
                    LaneMask = 2;
                if (MemoryMode)
                    TriggerMemoryConvertSingleToDwordInexact(LaneMask, Invalid, strstr(Mode, "high") != NULL);
                else if (strstr(Mode, "rex") != NULL)
                    TriggerRexConvertSingleToDwordInexact();
                else
                    TriggerConvertSingleToDwordInexact(LaneMask, Invalid, strstr(Mode, "high") != NULL);
                }
            }
            else if (strstr(Mode, "cvtdq2ps") != NULL)
            {
                int LaneMask = 1;

                if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerDirectedConvertDwordToSingleInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else
                {
                if (strstr(Mode, "both") != NULL)
                    LaneMask = 3;
                else if (strstr(Mode, "lane3") != NULL)
                    LaneMask = 8;
                else if (strstr(Mode, "lane2") != NULL)
                    LaneMask = 4;
                else if (strstr(Mode, "lane1") != NULL)
                    LaneMask = 2;
                if (MemoryMode)
                    TriggerMemoryConvertDwordToSingleInexact(LaneMask, strstr(Mode, "high") != NULL);
                else if (strstr(Mode, "rex") != NULL)
                    TriggerRexConvertDwordToSingleInexact();
                else
                    TriggerConvertDwordToSingleInexact(LaneMask, strstr(Mode, "high") != NULL);
                }
            }
            else if (strstr(Mode, "cvtss2sd") != NULL)
            {
                if (strstr(Mode, "vcvtss2sd") != NULL)
                    TriggerVexConvertSingleToDoubleInvalid();
                else if (MemoryMode)
                    TriggerMemoryConvertSingleToDoubleInvalid();
                else if (strstr(Mode, "rex") != NULL)
                    TriggerRexConvertSingleToDoubleInvalid();
                else if (strstr(Mode, "denormal") != NULL)
                    TriggerConvertSingleToDoubleDenormal();
                else
                    TriggerConvertSingleToDoubleInvalid(strstr(Mode, "high") != NULL);
            }
            else if (strstr(Mode, "cvtps2pd") != NULL)
            {
                if (strstr(Mode, "mem") != NULL)
                    TriggerMemoryPackedConvertSingleToDoubleInvalid(strstr(Mode, "lane1") != NULL);
                else if (strstr(Mode, "rex") != NULL)
                    TriggerRexPackedConvertSingleToDoubleInvalid();
                else if (strstr(Mode, "stateboth") != NULL)
                    TriggerPackedConvertSingleToDoubleBothInvalidState(strstr(Mode, "lane1") != NULL);
                else if (strstr(Mode, "both") != NULL)
                    TriggerPackedConvertSingleToDoubleBothInvalid();
                else
                    TriggerPackedConvertSingleToDoubleInvalid(strstr(Mode, "lane1") != NULL);
            }
            else if (strstr(Mode, "cvtpd2ps") != NULL)
            {
                if (strstr(Mode, "high") != NULL)
                    TriggerPackedConvertDoubleToSingleHighInexact();
                else if (strstr(Mode, "lane1bigoverflow") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(5);
                else if (strstr(Mode, "bigoverflow") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(3);
                else if (strstr(Mode, "overflow") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(0);
                else if (strstr(Mode, "lane1normaltiny") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(6);
                else if (strstr(Mode, "normaltiny") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(4);
                else if (strstr(Mode, "subnormal") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(1);
                else if (strstr(Mode, "tiny") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(2);
                else if (strstr(Mode, "distinctlane1invalid") != NULL)
                    TriggerPackedConvertDoubleToSingleDistinctInvalid(1);
                else if (strstr(Mode, "distinctinvalid") != NULL)
                    TriggerPackedConvertDoubleToSingleDistinctInvalid(0);
                else if (strstr(Mode, "lane1invalid") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(8);
                else if (strstr(Mode, "bothinvalid") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(9);
                else if (strstr(Mode, "invalid") != NULL)
                    TriggerPackedConvertDoubleToSingleSpecial(7);
                else if (strstr(Mode, "rexdest") != NULL)
                    TriggerPackedConvertDoubleToSingleRexDestinationInexact();
                else if (strstr(Mode, "rexsrc") != NULL)
                    TriggerPackedConvertDoubleToSingleRexSourceInexact();
                else if (strstr(Mode, "rexbase") != NULL)
                    TriggerMemoryPackedConvertDoubleToSingleRexBaseInexact();
                else if (MemoryMode)
                    TriggerMemoryPackedConvertDoubleToSingleInexact();
                else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                         strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerPackedConvertDoubleToSingleDirectedInexact(RoundingMode);
                }
                else if (strstr(Mode, "both") != NULL)
                    TriggerPackedConvertDoubleToSingleBothInexact();
                else
                    TriggerPackedConvertDoubleToSingleInexact(strstr(Mode, "lane1") != NULL);
            }
            else if (strstr(Mode, "cvtsi") != NULL)
            {
                if (strstr(Mode, "cvtsi2ss") != NULL)
                {
                    if (strstr(Mode, "exactlow") != NULL)
                    {
                        if (MemoryMode)
                            TriggerMemoryConvertToSingleFromInt64ExactLow();
                        else
                            TriggerConvertToSingleFromInt64ExactLow();
                    }
                    else if (strstr(Mode, "rexdest") != NULL || strstr(Mode, "rexsrc") != NULL)
                    {
                        if (strstr(Mode, "rexdest") != NULL)
                        {
                            if (MemoryMode)
                                TriggerMemoryConvertToSingleRexDestinationInexact();
                            else
                                TriggerConvertToSingleRexDestinationInexact();
                        }
                        else if (MemoryMode)
                            TriggerMemoryConvertToSingleRexSourceInexact();
                        else
                            TriggerConvertToSingleRexSourceInexact();
                    }
                    else if (strstr(Mode, "32") != NULL)
                    {
                        int Negative = strstr(Mode, "neg") != NULL;

                        if (MemoryMode)
                            TriggerMemoryConvertToSingleFromInt32Inexact(Negative);
                        else
                            TriggerConvertToSingleFromInt32Inexact(Negative);
                    }
                    else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                             strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerConvertToSingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (MemoryMode)
                        TriggerMemoryConvertToSingleFromInt64Inexact();
                    else
                        TriggerConvertToSingleFromInt64Inexact();
                }
                else if (MemoryMode)
                    TriggerMemoryConvertFromInt64Inexact();
                else
                    TriggerConvertFromInt64Inexact();
            }
            else if (strstr(Mode, "cvttss2si") != NULL)
            {
                int Negative = strstr(Mode, "neg") != NULL;

                if (strstr(Mode, "vcvttss2si") != NULL)
                    TriggerVexConvertFloatToInt32(1, 1, InvalidMode, MemoryMode);
                else if (strstr(Mode, "64") != NULL)
                    TriggerConvertSingleToInt64Inexact(1, Negative);
                else if (InvalidMode)
                {
                    if (MemoryMode)
                        TriggerMemoryConvertSingleToIntInvalid(1);
                    else
                        TriggerConvertSingleToIntInvalid(1);
                }
                else if (MemoryMode)
                    TriggerMemoryConvertTruncSingleToIntInexact(Negative);
                else
                    TriggerConvertTruncSingleToIntInexact(Negative);
            }
            else if (strstr(Mode, "cvtss2si") != NULL)
            {
                if (strstr(Mode, "vcvtss2si") != NULL)
                    TriggerVexConvertFloatToInt32(1, 0, InvalidMode, MemoryMode);
                else if (strstr(Mode, "rexdest") != NULL)
                    TriggerConvertSingleToIntRexDestinationInexact();
                else if (strstr(Mode, "rexxmmsrc") != NULL)
                    TriggerConvertSingleToIntRexXmmSourceInexact();
                else if (strstr(Mode, "rexmembase") != NULL)
                    TriggerMemoryConvertSingleToIntRexBaseInexact();
                else if (strstr(Mode, "64") != NULL)
                    TriggerConvertSingleToInt64Inexact(0, strstr(Mode, "neg") != NULL);
                else if (InvalidMode)
                {
                    if (MemoryMode)
                        TriggerMemoryConvertSingleToIntInvalid(0);
                    else
                        TriggerConvertSingleToIntInvalid(0);
                }
                else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                         strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerConvertSingleToIntDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "neg") != NULL)
                {
                    if (MemoryMode)
                        TriggerMemoryConvertSingleToIntNegativeInexact();
                    else
                        TriggerConvertSingleToIntNegativeInexact();
                }
                else if (MemoryMode)
                    TriggerMemoryConvertSingleToIntInexact();
                else
                    TriggerConvertSingleToIntInexact();
            }
            else if (strstr(Mode, "cvtsd2ss") != NULL)
            {
                int Negative = strstr(Mode, "neg") != NULL;

                if (strstr(Mode, "overflow") != NULL || strstr(Mode, "underflow") != NULL)
                {
                    int Kind = strstr(Mode, "tinyunderflow") != NULL ? 2 :
                               strstr(Mode, "underflow") != NULL ? 1 : 0;

                    if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                        strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerDirectedConvertDoubleToSingleSpecial(Kind, Negative, MemoryMode, RoundingMode);
                    }
                    else
                        TriggerConvertDoubleToSingleSpecial(Kind, Negative, MemoryMode);
                }
                else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerConvertDoubleToSingleDirectedInexact(RoundingMode, Negative);
                }
                else if (strstr(Mode, "vcvtsd2ss") != NULL)
                    TriggerVexConvertDoubleToSingleInvalid(strstr(Mode, "inexact") == NULL);
                else if (strstr(Mode, "destinvalid") != NULL)
                    TriggerConvertDoubleToSingleInvalidDest();
                else if (strstr(Mode, "invalid") != NULL)
                    TriggerConvertDoubleToSingleSpecial(3, Negative, MemoryMode);
                else if (strstr(Mode, "rexdest") != NULL)
                {
                    if (MemoryMode)
                        TriggerMemoryConvertDoubleToSingleRexDestinationInexact();
                    else
                        TriggerConvertDoubleToSingleRexDestinationInexact();
                }
                else if (strstr(Mode, "rexxmmsrc") != NULL)
                    TriggerConvertDoubleToSingleRexXmmSourceInexact();
                else if (strstr(Mode, "rexbase") != NULL)
                    TriggerMemoryConvertDoubleToSingleRexBaseInexact();
                else if (MemoryMode)
                    TriggerMemoryConvertDoubleToSingleInexact(Negative);
                else
                    TriggerConvertDoubleToSingleInexact(Negative);
            }
            else if (strstr(Mode, "vcvttsd2si") != NULL)
                TriggerVexConvertFloatToInt32(0, 1, InvalidMode, MemoryMode);
            else if (strstr(Mode, "vcvtsd2si") != NULL)
                TriggerVexConvertFloatToInt32(0, 0, InvalidMode, MemoryMode);
            else if (InvalidMode)
            {
                if (strstr(Mode, "64") != NULL)
                    TriggerConvert64Invalid();
                else if (MemoryMode)
                    TriggerMemoryConvertInvalid();
                else if (TruncMode)
                    TriggerConvertTruncInvalid();
                else
                    TriggerConvertInvalid();
            }
            else if (MemoryMode)
            {
                if (strstr(Mode, "rex") != NULL)
                    TriggerRexMemoryConvertInexact();
                else if (strstr(Mode, "64") != NULL)
                    TriggerMemoryConvert64Inexact();
                else if (TruncMode)
                    TriggerMemoryConvertTruncInexact();
                else
                    TriggerMemoryConvertInexact();
            }
            else if (strstr(Mode, "rex") != NULL)
                TriggerRexConvertInexact();
            else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                     strstr(Mode, "chop") != NULL)
            {
                unsigned int RoundingMode = 3;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                TriggerConvertDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "64") != NULL)
            {
                if (TruncMode)
                    TriggerConvert64TruncNegativeInexact();
                else
                    TriggerConvert64Inexact();
            }
            else if (TruncMode)
            {
                if (strstr(Mode, "neg") != NULL)
                    TriggerConvertTruncNegativeInexact();
                else
                    TriggerConvertTruncInexact();
            }
            else if (strstr(Mode, "neg") != NULL)
                TriggerConvertNegativeInexact();
            else
                TriggerConvertInexact();
        }
        else if (strstr(Mode, "rcp") != NULL || strstr(Mode, "rsqrt") != NULL)
        {
            int Lane = strstr(Mode, "lane2") != NULL ? 2 : 0;
            unsigned int SourceBits = ApproximateSingleSourceBits(Mode);

            if (strstr(Mode, "rcpps") != NULL)
                TriggerPackedRcpSingle(Lane, SourceBits);
            else if (strstr(Mode, "rsqrtps") != NULL)
                TriggerPackedRsqrtSingle(Lane, SourceBits);
            else if (strstr(Mode, "rsqrtss") != NULL)
                TriggerRsqrtSingle(SourceBits);
            else
                TriggerRcpSingle(SourceBits);
        }
        else if (strstr(Mode, "vsqrtps") != NULL)
        {
            TriggerVexPackedSqrtSingleInexact(strstr(Mode, "256") != NULL);
        }
        else if (strstr(Mode, "vsqrtpd") != NULL)
        {
            TriggerVexPackedSqrtDoubleInexact(strstr(Mode, "256") != NULL);
        }
        else if (strstr(Mode, "sqrt") != NULL)
        {
            if (strstr(Mode, "sqrtpd") != NULL)
            {
                if (InvalidMode)
                    TriggerPackedSqrtDoubleInvalid(strstr(Mode, "lane1") != NULL);
                else if (strstr(Mode, "down") != NULL)
                    TriggerDirectedPackedSqrtDoubleInexact(1);
                else if (strstr(Mode, "up") != NULL)
                    TriggerDirectedPackedSqrtDoubleInexact(2);
                else if (strstr(Mode, "chop") != NULL)
                    TriggerDirectedPackedSqrtDoubleInexact(3);
                else
                    TriggerPackedSqrtDoubleInexact(strstr(Mode, "lane1") != NULL);
            }
            else if (strstr(Mode, "sqrtps") != NULL)
            {
                if (InvalidMode)
                    TriggerPackedSqrtSingleInvalid();
                else if (strstr(Mode, "dir") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerPackedSqrtSingleDirectedInexact(RoundingMode);
                }
                else if (strstr(Mode, "lane2") != NULL)
                    TriggerPackedSqrtSingleLane2Inexact();
                else
                    TriggerPackedSqrtSingleInexact();
            }
            else if (strstr(Mode, "sqrtss") != NULL)
            {
                if (strstr(Mode, "vsqrtss") != NULL)
                    TriggerVexSqrtScalar(1, InvalidMode, MemoryMode);
                else if (strstr(Mode, "nan") != NULL)
                {
                    if (strstr(Mode, "rexreg") != NULL)
                        TriggerRexRegisterSqrtSingleNan();
                    else if (strstr(Mode, "rexmem") != NULL)
                        TriggerRexMemorySqrtSingleNan();
                    else
                        TriggerSqrtSingleNan(strstr(Mode, "neg") != NULL, strstr(Mode, "snan") != NULL);
                }
                else if (InvalidMode)
                {
                    if (strstr(Mode, "dest") != NULL)
                        TriggerSqrtSingleInvalidNonzeroDestination();
                    else if (strstr(Mode, "rexreg") != NULL)
                        TriggerRexRegisterSqrtSingleInvalid();
                    else if (strstr(Mode, "rexmem") != NULL)
                        TriggerRexMemorySqrtSingleInvalid();
                    else
                        TriggerSqrtSingleInvalid();
                }
                else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerSqrtSingleDirectedInexact(RoundingMode);
                }
                else if (strstr(Mode, "rexreg") != NULL)
                    TriggerRexRegisterSqrtSingleInexact();
                else if (strstr(Mode, "rexmem") != NULL)
                    TriggerRexMemorySqrtSingleInexact();
                else if (MemoryMode)
                    TriggerMemorySqrtSingleInexact();
                else
                    TriggerSqrtSingleInexact();
            }
            else if (strstr(Mode, "vsqrtsd") != NULL)
                TriggerVexSqrtScalar(0, InvalidMode, MemoryMode);
            else if (InvalidMode)
                TriggerSqrtInvalid();
            else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                strstr(Mode, "chop") != NULL)
            {
                unsigned int RoundingMode = 3;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                TriggerSqrtDirectedInexact(RoundingMode);
            }
            else if (strstr(Mode, "rexreg") != NULL)
                TriggerRexRegisterSqrtInexact();
            else if (strstr(Mode, "rexmem") != NULL)
                TriggerRexMemorySqrtInexact();
            else if (strstr(Mode, "base") != NULL)
                TriggerBaseMemorySqrtInexact();
            else if (strstr(Mode, "sib") != NULL)
                TriggerSibMemorySqrtInexact();
            else if (strstr(Mode, "disp8") != NULL)
                TriggerDisp8MemorySqrtInexact();
            else if (strstr(Mode, "disp32") != NULL)
                TriggerDisp32MemorySqrtInexact();
            else if (MemoryMode)
                TriggerMemorySqrtInexact();
            else
                TriggerSqrtInexact();
        }
        else if (strstr(Mode, "vminps") != NULL || strstr(Mode, "vmaxps") != NULL)
        {
            TriggerVexPackedMinMaxSingleInvalid(strstr(Mode, "vmaxps") != NULL,
                                                strstr(Mode, "256") != NULL);
        }
        else if (strstr(Mode, "vminpd") != NULL || strstr(Mode, "vmaxpd") != NULL)
        {
            TriggerVexPackedMinMaxDoubleInvalid(strstr(Mode, "vmaxpd") != NULL,
                                                strstr(Mode, "256") != NULL);
        }
        else if (strstr(Mode, "minps") != NULL || strstr(Mode, "maxps") != NULL)
        {
            int Max = strstr(Mode, "maxps") != NULL;
            int Kind = 0;

            if (strstr(Mode, "lane1") != NULL)
                Kind = 1;
            else if (strstr(Mode, "dest") != NULL)
                Kind = 2;
            else if (strstr(Mode, "both") != NULL)
                Kind = 3;
            TriggerPackedMinMaxSingleInvalid(Max, Kind, MemoryMode);
        }
        else if (strstr(Mode, "minpd") != NULL || strstr(Mode, "maxpd") != NULL)
        {
            int Max = strstr(Mode, "maxpd") != NULL;
            int Kind = 0;

            if (strstr(Mode, "lane1") != NULL)
                Kind = 1;
            else if (strstr(Mode, "dest") != NULL)
                Kind = 2;
            else if (strstr(Mode, "both") != NULL)
                Kind = 3;
            TriggerPackedMinMaxDoubleInvalid(Max, Kind, MemoryMode);
        }
        else if (strstr(Mode, "vminss") != NULL || strstr(Mode, "vmaxss") != NULL)
        {
            int Max = strstr(Mode, "vmaxss") != NULL;

            TriggerVexMinMaxScalar(1, Max, strstr(Mode, "dest") != NULL, MemoryMode);
        }
        else if (strstr(Mode, "vminsd") != NULL || strstr(Mode, "vmaxsd") != NULL)
        {
            int Max = strstr(Mode, "vmaxsd") != NULL;

            TriggerVexMinMaxScalar(0, Max, strstr(Mode, "dest") != NULL, MemoryMode);
        }
        else if (strstr(Mode, "minss") != NULL || strstr(Mode, "maxss") != NULL)
        {
            int Max = strstr(Mode, "maxss") != NULL;

            TriggerScalarMinMaxSingleInvalid(Max, strstr(Mode, "dest") != NULL, MemoryMode);
        }
        else if (strstr(Mode, "minsd") != NULL || strstr(Mode, "maxsd") != NULL)
        {
            int Max = strstr(Mode, "maxsd") != NULL;

            TriggerScalarMinMaxDoubleInvalid(Max, strstr(Mode, "dest") != NULL, MemoryMode);
        }
        else if (strstr(Mode, "nan") != NULL)
        {
            int NegativeNan = strstr(Mode, "neg") != NULL;
            int SignalingNan = strstr(Mode, "snan") != NULL;

            if (strstr(Mode, "addss") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryBinarySingleNan(SingleNanAdd, NegativeNan, SignalingNan);
                else
                    TriggerBinarySingleNan(SingleNanAdd, NegativeNan, SignalingNan);
            }
            else if (strstr(Mode, "subss") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryBinarySingleNan(SingleNanSubtract, NegativeNan, SignalingNan);
                else
                    TriggerBinarySingleNan(SingleNanSubtract, NegativeNan, SignalingNan);
            }
            else if (strstr(Mode, "mulss") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryBinarySingleNan(SingleNanMultiply, NegativeNan, SignalingNan);
                else
                    TriggerBinarySingleNan(SingleNanMultiply, NegativeNan, SignalingNan);
            }
            else if (MemoryMode)
                TriggerMemoryBinarySingleNan(SingleNanDivide, NegativeNan, SignalingNan);
            else
                TriggerBinarySingleNan(SingleNanDivide, NegativeNan, SignalingNan);
        }
        else if (MultiplyMode)
        {
            if (InexactMode)
            {
                if (strstr(Mode, "mulpd") != NULL)
                {
                    if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                        strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerPackedMultiplyDoubleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (strstr(Mode, "underflow") != NULL)
                        TriggerPackedMultiplyDoubleUnderflowInexact();
                    else if (strstr(Mode, "rexreg") != NULL)
                        TriggerRexRegisterPackedMultiplyDoubleInexact();
                    else if (strstr(Mode, "rexmem") != NULL)
                        TriggerRexMemoryPackedMultiplyDoubleInexact();
                    else if (MemoryMode)
                        TriggerMemoryPackedMultiplyDoubleInexact(strstr(Mode, "lane1") != NULL);
                    else if (strstr(Mode, "lane1") != NULL)
                        TriggerPackedMultiplyDoubleLane1Inexact();
                    else
                        TriggerPackedMultiplyDoubleInexact();
                }
                else if (strstr(Mode, "mulps") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerPackedMultiplySingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (strstr(Mode, "underflow") != NULL)
                        TriggerPackedMultiplySingleUnderflowInexact();
                    else
                        TriggerPackedMultiplySingleInexact();
                }
                else if (strstr(Mode, "mulss") != NULL)
                {
                    if (strstr(Mode, "underflow") != NULL)
                    {
                        if (strstr(Mode, "dir") != NULL)
                        {
                            unsigned int RoundingMode = 3;

                            if (strstr(Mode, "down") != NULL)
                                RoundingMode = 1;
                            else if (strstr(Mode, "up") != NULL)
                                RoundingMode = 2;
                            SetMxcsrRoundingMode(RoundingMode);
                        }
                        if (strstr(Mode, "subnormal") != NULL)
                        {
                            if (strstr(Mode, "rounded") != NULL)
                                TriggerMultiplySingleSubnormalRoundedUnderflowInexact(strstr(Mode, "neg") != NULL);
                            else
                                TriggerMultiplySingleSubnormalUnderflowInexact(strstr(Mode, "neg") != NULL);
                        }
                        else
                            TriggerMultiplySingleUnderflowInexact(strstr(Mode, "neg") != NULL);
                    }
                    else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                        strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerMultiplySingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (strstr(Mode, "rexreg") != NULL)
                        TriggerRexRegisterMultiplySingleInexact();
                    else if (strstr(Mode, "rexmem") != NULL)
                        TriggerRexMemoryMultiplySingleInexact();
                    else if (strstr(Mode, "basemem") != NULL)
                        TriggerBaseMemoryMultiplySingleInexact();
                    else if (strstr(Mode, "sibmem") != NULL)
                        TriggerSibMemoryMultiplySingleInexact();
                    else if (strstr(Mode, "disp8mem") != NULL)
                        TriggerDisp8MemoryMultiplySingleInexact();
                    else if (strstr(Mode, "disp32mem") != NULL)
                        TriggerDisp32MemoryMultiplySingleInexact();
                    else if (MemoryMode)
                        TriggerMemoryMultiplySingleInexact(strstr(Mode, "neg") != NULL);
                    else
                        TriggerMultiplySingleInexact(strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "underflow") != NULL)
                {
                    unsigned int RoundingMode = 0;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    else if (strstr(Mode, "chop") != NULL)
                        RoundingMode = 3;
                    if (strstr(Mode, "subnormal") != NULL)
                    {
                        if (strstr(Mode, "dir") != NULL)
                            TriggerMultiplySubnormalDirectedUnderflowInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                        else if (strstr(Mode, "rounded") != NULL)
                            TriggerMultiplySubnormalRoundedUnderflowInexact(strstr(Mode, "neg") != NULL);
                        else
                            TriggerMultiplySubnormalUnderflowInexact(strstr(Mode, "neg") != NULL);
                    }
                    else
                    {
                        TriggerMultiplyUnderflowInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                }
                else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerMultiplyDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else
                {
                    TriggerMultiplyInexact();
                }
            }
            else if (InvalidMode)
            {
                if (strstr(Mode, "mulpd") != NULL)
                    TriggerPackedMultiplyDoubleInvalid(strstr(Mode, "lane1") != NULL,
                                                       strstr(Mode, "multi") != NULL);
                else if (strstr(Mode, "mulps") != NULL)
                {
                    if (strstr(Mode, "multi12") != NULL)
                        TriggerPackedMultiplySingleInvalidMulti12();
                    else if (strstr(Mode, "other") != NULL)
                        TriggerPackedMultiplySingleInvalidOther();
                    else
                        TriggerPackedMultiplySingleInvalid();
                }
                else if (strstr(Mode, "mulss") != NULL)
                {
                    if (MemoryMode)
                        TriggerMemoryMultiplySingleInvalid();
                    else
                        TriggerMultiplySingleInvalid();
                }
                else
                    TriggerMultiplyInvalid();
            }
            else if (strstr(Mode, "mulpd") != NULL && strstr(Mode, "ovf") != NULL)
                TriggerPackedMultiplyDoubleOverflow(strstr(Mode, "lane1") != NULL);
            else if (strstr(Mode, "mulps") != NULL && strstr(Mode, "ovf") != NULL)
                TriggerPackedMultiplySingleOverflow();
            else if (strstr(Mode, "mulss") != NULL && strstr(Mode, "ovf") != NULL)
            {
                if (strstr(Mode, "round") != NULL || strstr(Mode, "dir") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        SetMxcsrRoundingMode(RoundingMode);
                    }
                    TriggerMultiplySingleRoundOverflow(strstr(Mode, "neg") != NULL);
                }
                else
                    TriggerMultiplySingleOverflow(strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "rexreg") != NULL)
                TriggerRexRegisterMultiplyOverflow();
            else if (strstr(Mode, "rexmem") != NULL)
                TriggerRexMemoryMultiplyOverflow();
            else if (strstr(Mode, "base") != NULL)
                TriggerBaseMemoryMultiplyOverflow();
            else if (strstr(Mode, "sib") != NULL)
                TriggerSibMemoryMultiplyOverflow();
            else if (strstr(Mode, "disp8") != NULL)
                TriggerDisp8MemoryMultiplyOverflow();
            else if (strstr(Mode, "disp32") != NULL)
                TriggerDisp32MemoryMultiplyOverflow();
            else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                strstr(Mode, "chop") != NULL)
            {
                unsigned int RoundingMode = 3;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                TriggerMultiplyDirectedOverflow(RoundingMode, strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "round") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryMultiplyRoundOverflow();
                else
                    TriggerMultiplyRoundOverflow();
            }
            else if (strstr(Mode, "neg") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryMultiplyNegativeOverflow();
                else
                    TriggerMultiplyNegativeOverflow();
            }
            else if (MemoryMode)
            {
                TriggerMemoryMultiplyOverflow();
            }
            else
            {
                TriggerMultiplyOverflow();
            }
        }
        else if (AddMode)
        {
            if (InexactMode)
            {
                if (strstr(Mode, "addpd") != NULL)
                {
                    if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                        strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerPackedAddDoubleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (strstr(Mode, "lane1") != NULL)
                        TriggerPackedAddDoubleLane1Inexact();
                    else
                        TriggerPackedAddDoubleInexact();
                }
                else if (strstr(Mode, "addps") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerPackedAddSingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (strstr(Mode, "lane1") != NULL)
                        TriggerPackedAddSingleLane1Inexact();
                    else if (strstr(Mode, "memlane2") != NULL)
                        TriggerMemoryPackedAddSingleLane2Inexact();
                    else if (strstr(Mode, "multi12") != NULL)
                        TriggerPackedAddSingleMulti12Inexact();
                    else if (strstr(Mode, "lane2") != NULL)
                        TriggerPackedAddSingleLane23Inexact(2);
                    else if (strstr(Mode, "lane3") != NULL)
                        TriggerPackedAddSingleLane23Inexact(3);
                    else if (MemoryMode)
                        TriggerMemoryPackedAddSingleInexact();
                    else
                        TriggerPackedAddSingleInexact();
                }
                else if (strstr(Mode, "addss") != NULL)
                {
                    if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                        strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerAddSingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (MemoryMode)
                        TriggerMemoryAddSingleInexact(strstr(Mode, "neg") != NULL);
                    else
                        TriggerAddSingleInexact(strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                         strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerAddDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "oppsign") != NULL)
                {
                    TriggerAddOppositeSignInexact(strstr(Mode, "neg") != NULL);
                }
                else
                {
                    TriggerAddInexact();
                }
            }
            else if (InvalidMode)
            {
                if (strstr(Mode, "addpd") != NULL)
                    TriggerPackedAddDoubleInvalid();
                else if (strstr(Mode, "addss") != NULL)
                {
                    if (MemoryMode)
                        TriggerMemoryAddSingleInvalid();
                    else
                        TriggerAddSingleInvalid();
                }
                else
                    TriggerAddInvalid();
            }
            else if (strstr(Mode, "addpd") != NULL && strstr(Mode, "underflow") != NULL)
                TriggerPackedAddDoubleUnderflow();
            else if (strstr(Mode, "addps") != NULL && strstr(Mode, "underflow") != NULL)
                TriggerPackedAddSingleUnderflow();
            else if (strstr(Mode, "addss") != NULL && strstr(Mode, "underflow") != NULL)
            {
                if (strstr(Mode, "cancel") != NULL)
                    TriggerAddSingleUnderflowCancel(strstr(Mode, "neg") != NULL);
                else
                    TriggerAddSingleUnderflow(strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "underflow") != NULL)
                TriggerAddUnderflow(strstr(Mode, "neg") != NULL);
            else if (strstr(Mode, "addpd") != NULL && strstr(Mode, "ovf") != NULL)
                TriggerPackedAddDoubleOverflow();
            else if (strstr(Mode, "addps") != NULL && strstr(Mode, "ovf") != NULL)
                TriggerPackedAddSingleOverflow();
            else if (strstr(Mode, "addss") != NULL && strstr(Mode, "ovf") != NULL)
            {
                if (strstr(Mode, "round") != NULL || strstr(Mode, "dir") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        SetMxcsrRoundingMode(RoundingMode);
                    }
                    TriggerAddSingleRoundOverflow(strstr(Mode, "neg") != NULL);
                }
                else
                    TriggerAddSingleOverflow(strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                strstr(Mode, "chop") != NULL)
            {
                unsigned int RoundingMode = 3;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                TriggerAddDirectedOverflow(RoundingMode, strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "tie") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryAddTieOverflow();
                else
                    TriggerAddTieOverflow();
            }
            else if (strstr(Mode, "round") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryAddRoundOverflow();
                else
                    TriggerAddRoundOverflow();
            }
            else if (MemoryMode)
            {
                TriggerMemoryAddOverflow();
            }
            else
            {
                TriggerAddOverflow();
            }
        }
        else if (SubtractMode)
        {
            if (InexactMode)
            {
                if (strstr(Mode, "subpd") != NULL)
                {
                    if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                        strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerPackedSubtractDoubleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (strstr(Mode, "lane1") != NULL)
                    {
                        TriggerPackedSubtractDoubleLane1Inexact();
                    }
                    else
                    {
                        TriggerPackedSubtractDoubleInexact();
                    }
                }
                else if (strstr(Mode, "subps") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerPackedSubtractSingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else
                        TriggerPackedSubtractSingleInexact();
                }
                else if (strstr(Mode, "subss") != NULL)
                {
                    if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                        strstr(Mode, "chop") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        TriggerSubtractSingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    }
                    else if (MemoryMode)
                        TriggerMemorySubtractSingleInexact(strstr(Mode, "neg") != NULL);
                    else
                        TriggerSubtractSingleInexact(strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                         strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerSubtractDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "samesign") != NULL)
                {
                    TriggerSubtractSameSignInexact(strstr(Mode, "neg") != NULL);
                }
                else
                {
                    TriggerSubtractInexact();
                }
            }
            else if (InvalidMode)
            {
                if (strstr(Mode, "subpd") != NULL)
                    TriggerPackedSubtractDoubleInvalid();
                else if (strstr(Mode, "subss") != NULL)
                {
                    if (MemoryMode)
                        TriggerMemorySubtractSingleInvalid();
                    else
                        TriggerSubtractSingleInvalid();
                }
                else
                    TriggerSubtractInvalid();
            }
            else if (strstr(Mode, "subpd") != NULL && strstr(Mode, "underflow") != NULL)
                TriggerPackedSubtractDoubleUnderflow();
            else if (strstr(Mode, "subps") != NULL && strstr(Mode, "underflow") != NULL)
                TriggerPackedSubtractSingleUnderflow();
            else if (strstr(Mode, "subss") != NULL && strstr(Mode, "underflow") != NULL)
            {
                if (strstr(Mode, "cancel") != NULL)
                    TriggerSubtractSingleUnderflowCancel(strstr(Mode, "neg") != NULL);
                else
                    TriggerSubtractSingleUnderflow(strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "underflow") != NULL)
                TriggerSubtractUnderflow(strstr(Mode, "neg") != NULL);
            else if (strstr(Mode, "subpd") != NULL && strstr(Mode, "ovf") != NULL)
                TriggerPackedSubtractDoubleOverflow();
            else if (strstr(Mode, "subps") != NULL && strstr(Mode, "ovf") != NULL)
                TriggerPackedSubtractSingleOverflow();
            else if (strstr(Mode, "subss") != NULL && strstr(Mode, "ovf") != NULL)
            {
                if (strstr(Mode, "round") != NULL || strstr(Mode, "dir") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        SetMxcsrRoundingMode(RoundingMode);
                    }
                    TriggerSubtractSingleRoundOverflow(strstr(Mode, "neg") != NULL);
                }
                else
                    TriggerSubtractSingleOverflow(strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                strstr(Mode, "chop") != NULL)
            {
                unsigned int RoundingMode = 3;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                TriggerSubtractDirectedOverflow(RoundingMode, strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "tie") != NULL)
            {
                if (MemoryMode)
                    TriggerMemorySubtractTieOverflow();
                else
                    TriggerSubtractTieOverflow();
            }
            else if (strstr(Mode, "round") != NULL)
            {
                if (MemoryMode)
                    TriggerMemorySubtractRoundOverflow();
                else
                    TriggerSubtractRoundOverflow();
            }
            else if (MemoryMode)
            {
                TriggerMemorySubtractOverflow();
            }
            else
            {
                TriggerSubtractOverflow();
            }
        }
        else if (InexactMode)
        {
            if (strstr(Mode, "underflow") != NULL)
            {
                unsigned int RoundingMode = 0;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                else if (strstr(Mode, "chop") != NULL)
                    RoundingMode = 3;
                if (strstr(Mode, "divpd") != NULL)
                    TriggerPackedDivideDoubleUnderflowInexact(strstr(Mode, "lane1") != NULL);
                else if (strstr(Mode, "divps") != NULL)
                    TriggerPackedDivideSingleUnderflowInexact();
                else if (strstr(Mode, "divss") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int DirectedRoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            DirectedRoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            DirectedRoundingMode = 2;
                        SetMxcsrRoundingMode(DirectedRoundingMode);
                    }
                    if (strstr(Mode, "subnormal") != NULL)
                        TriggerDivideSingleSubnormalUnderflowInexact(strstr(Mode, "neg") != NULL);
                    else
                        TriggerDivideSingleUnderflowInexact(strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "subnormal") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                        TriggerDivideSubnormalDirectedUnderflowInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                    else if (strstr(Mode, "rounded") != NULL)
                        TriggerDivideSubnormalRoundedUnderflowInexact(strstr(Mode, "neg") != NULL);
                    else
                        TriggerDivideSubnormalUnderflowInexact(strstr(Mode, "neg") != NULL);
                }
                else
                {
                    TriggerDivideUnderflowInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
            }
            else if (strstr(Mode, "divpd") != NULL)
            {
                if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerPackedDivideDoubleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "zero") != NULL)
                    TriggerPackedDivideDoubleZero(strstr(Mode, "lane1") != NULL,
                                                  strstr(Mode, "multi") != NULL);
                else if (strstr(Mode, "lane1") != NULL)
                    TriggerPackedDivideDoubleLane1Inexact();
                else
                    TriggerPackedDivideDoubleInexact();
            }
            else if (strstr(Mode, "divps") != NULL)
            {
                if (strstr(Mode, "dir") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerPackedDivideSingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else if (strstr(Mode, "zero") != NULL)
                {
                    if (strstr(Mode, "multi12") != NULL)
                        TriggerPackedDivideSingleZeroMulti12();
                    else if (strstr(Mode, "other") != NULL)
                        TriggerPackedDivideSingleZeroOther();
                    else
                        TriggerPackedDivideSingleZero();
                }
                else
                    TriggerPackedDivideSingleInexact();
            }
            else if (strstr(Mode, "divss") != NULL)
            {
                if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                    strstr(Mode, "chop") != NULL)
                {
                    unsigned int RoundingMode = 3;

                    if (strstr(Mode, "down") != NULL)
                        RoundingMode = 1;
                    else if (strstr(Mode, "up") != NULL)
                        RoundingMode = 2;
                    TriggerDivideSingleDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
                }
                else if (MemoryMode)
                    TriggerMemoryDivideSingleInexact(strstr(Mode, "neg") != NULL);
                else
                    TriggerDivideSingleInexact(strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                strstr(Mode, "chop") != NULL)
            {
                unsigned int RoundingMode = 3;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                TriggerDivideDirectedInexact(RoundingMode, strstr(Mode, "neg") != NULL);
            }
            else
            {
                TriggerDivideInexact();
            }
        }
        else if (InvalidMode)
        {
            if (strstr(Mode, "divpd") != NULL)
                TriggerPackedDivideDoubleInvalid();
            else if (strstr(Mode, "divss") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryDivideSingleInvalid();
                else
                    TriggerDivideSingleInvalid();
            }
            else if (MemoryMode)
                TriggerMemoryDivideInvalid();
            else
                TriggerDivideInvalid();
        }
        else if (DivideOverflowMode)
        {
            if (strstr(Mode, "divpd") != NULL)
                TriggerPackedDivideDoubleOverflow();
            else if (strstr(Mode, "divps") != NULL)
                TriggerPackedDivideSingleOverflow();
            else if (strstr(Mode, "divss") != NULL)
            {
                if (strstr(Mode, "round") != NULL || strstr(Mode, "dir") != NULL)
                {
                    if (strstr(Mode, "dir") != NULL)
                    {
                        unsigned int RoundingMode = 3;

                        if (strstr(Mode, "down") != NULL)
                            RoundingMode = 1;
                        else if (strstr(Mode, "up") != NULL)
                            RoundingMode = 2;
                        SetMxcsrRoundingMode(RoundingMode);
                    }
                    TriggerDivideSingleRoundOverflow(strstr(Mode, "neg") != NULL);
                }
                else
                    TriggerDivideSingleOverflow(strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "down") != NULL || strstr(Mode, "up") != NULL ||
                strstr(Mode, "chop") != NULL)
            {
                unsigned int RoundingMode = 3;

                if (strstr(Mode, "down") != NULL)
                    RoundingMode = 1;
                else if (strstr(Mode, "up") != NULL)
                    RoundingMode = 2;
                TriggerDivideDirectedOverflow(RoundingMode, strstr(Mode, "neg") != NULL);
            }
            else if (strstr(Mode, "round") != NULL)
            {
                if (MemoryMode)
                    TriggerMemoryDivideRoundOverflow();
                else
                    TriggerDivideRoundOverflow();
            }
            else if (MemoryMode)
            {
                TriggerMemoryDivideOverflow();
            }
            else
            {
                TriggerDivideOverflow();
            }
        }
        else if (MemoryMode)
        {
            if (strstr(Mode, "divss") != NULL)
                TriggerMemoryDivideSingleByZero(strstr(Mode, "neg") != NULL);
            else if (strstr(Mode, "neg") != NULL)
                TriggerSignedMemoryDivideByZero(1);
            else
                TriggerMemoryDivideByZero();
        }
        else
        {
            if (strstr(Mode, "divss") != NULL)
                TriggerDivideSingleByZero(strstr(Mode, "neg") != NULL);
            else if (strstr(Mode, "neg") != NULL)
                TriggerSignedDivideByZero(1);
            else
                TriggerDivideByZero();
        }
    }
    __except(FpieeeFilter(FpieeeFlt, GetExceptionCode(), GetExceptionInformation()))
    {
        Caught = 1;
    }
    __endtry

    {
        double Sink = DivideSink;
        memcpy(&SinkBits, &Sink, sizeof(SinkBits));
    }
    if (RawRecordMode)
    {
        char *Out = Result;

        Out += sprintf(Out, "raw:%lx:%d:%u:%d:%u:", FilterExceptionCode, NonfloatResult,
                       NonfloatCount, FloatResult, HandlerCount);
        {
            const unsigned char *RecordBytes = HandlerRecordBytes;
            unsigned int Index;

            if (FirstRecordMode)
                RecordBytes = FirstHandlerRecordBytes;
            else if (SecondRecordMode)
                RecordBytes = SecondHandlerRecordBytes;
            for (Index = 0; Index < sizeof(HandlerRecordBytes); Index++)
                Out += sprintf(Out, "%02x", RecordBytes[Index]);
        }
        sprintf(Out, ":%I64x:%d;", SinkBits, Caught);
    }
    else
    {
        sprintf(Result, "fp:%lx:%d:%u:%d:%u:%u:%u:%u:%x:%x:%x:%u:%u:%I64x:%u:%u:%I64x:%u:%u:%I64x:%I64x:%d;",
                FilterExceptionCode, NonfloatResult, NonfloatCount, FloatResult, HandlerCount,
                HandlerRounding, HandlerPrecision, HandlerOperation, HandlerCause, HandlerEnable, HandlerStatus,
                HandlerOperand1Valid, HandlerOperand1Format, HandlerOperand1Bits,
                HandlerOperand2Valid, HandlerOperand2Format, HandlerOperand2Bits,
                HandlerResultValid, HandlerResultFormat, HandlerResultBits, SinkBits, Caught);
    }
    WriteTrace(Result);
    _exit(84);
}

static void RunFpieeeCase(const char *ExePath, const char *Mode, const char *ExpectedTrace)
{
    char CommandLine[MAX_PATH + 80];
    STARTUPINFOA StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD WaitResult;
    DWORD ExitCode = 0;
    int fd;
    char Trace[512];
    int TraceLength;
    BOOL Created;

    remove(TraceName);
    ok_bool_true(SetEnvironmentVariableA("UCRTBASE_FPIEEE_MODE", Mode), "SetEnvironmentVariableA");
    sprintf(CommandLine, "\"%s\" runtime_fpieee_child", ExePath);
    memset(&StartupInfo, 0, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    memset(&ProcessInfo, 0, sizeof(ProcessInfo));
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo);
    SetEnvironmentVariableA("UCRTBASE_FPIEEE_MODE", NULL);
    ok_bool_true(Created, "CreateProcessA");
    if (!Created)
        return;

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, 10000);
    ok_int(WaitResult, WAIT_OBJECT_0);
    ok_bool_true(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess");
    ok_int(ExitCode, 84);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

    fd = _open(TraceName, _O_RDONLY | _O_BINARY);
    ok(fd >= 0, "trace open returned %d, errno %d\n", fd, errno);
    if (fd < 0)
    {
        remove(TraceName);
        return;
    }
    memset(Trace, 0, sizeof(Trace));
    TraceLength = _read(fd, Trace, sizeof(Trace) - 1);
    ok_int(TraceLength, (int)strlen(ExpectedTrace));
    ok_str(Trace, ExpectedTrace);
    _close(fd);
    ok_int(remove(TraceName), 0);
}

START_TEST(runtime_fpieee)
{
    char ExePath[MAX_PATH];
    DWORD Length = GetModuleFileNameA(NULL, ExePath, ARRAYSIZE(ExePath));

    ok(Length != 0 && Length < ARRAYSIZE(ExePath), "GetModuleFileNameA returned %lu\n", Length);
    if (Length == 0 || Length >= ARRAYSIZE(ExePath))
        return;

    RunFpieeeCase(ExePath, "execute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:1:3ff0000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "resume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:1:3ff0000000000000:0:0:0:0:0:0:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "memexecute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:1:3ff0000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memresume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:1:3ff0000000000000:0:0:0:0:0:0:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "negexecute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:1:bff0000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "negresume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:1:bff0000000000000:0:0:0:0:0:0:bff0000000000000:0;");
    RunFpieeeCase(ExePath, "memnegexecute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:1:bff0000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memnegresume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:1:bff0000000000000:0:0:0:0:0:0:bff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "cvtinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "vcvtsd2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvttruncinexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvttruncinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "vcvttsd2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "memcvtinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "memcvttruncinexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvttruncinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "cvtinvalidexecute", "fp:c0000090:0:0:1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtinvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "vcvtsd2siinvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvtinvalidexecute", "fp:c0000090:0:0:1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtinvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "cvtinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:b:0;");
    RunFpieeeCase(ExePath, "cvttruncinexactresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:b:0;");
    RunFpieeeCase(ExePath, "memcvtinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:b:0;");
    RunFpieeeCase(ExePath, "memcvttruncinexactresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:b:0;");
    RunFpieeeCase(ExePath, "cvtinvalidresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvtinvalidresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "cvtneginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:bff8000000000000:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvtneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:bff8000000000000:0:0:0:0:15:0:fffffffe:0;");
    RunFpieeeCase(ExePath, "cvttruncneginexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:1:bff8000000000000:0:0:0:1:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvttruncneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:bff8000000000000:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "rawcvtinexactexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rawcvttruncinexactexecute", "raw:c000008f:0:0:1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rawcvtinvalidexecute", "raw:c0000090:0:0:1:1:00010000100000001800000010000000000000000000f87f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvt64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "cvt64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "memcvt64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "memcvt64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvt64truncneginexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:1:bff8000000000000:0:0:0:1:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvt64truncneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:bff8000000000000:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "cvt64invalidexecute", "fp:c0000090:0:0:1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvt64invalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "rawcvt64inexactexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rawcvt64invalidexecute", "raw:c0000090:0:0:1:1:00010000100000001800000010000000000000000000f87f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtdowninexactexecute", "fp:c000008f:0:0:1:1:1:0:8:1:9:1:1:1:3ff3333333333333:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtdowninexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:1:3ff3333333333333:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "cvtupinexactexecute", "fp:c000008f:0:0:1:1:2:0:8:1:9:1:1:1:3ff3333333333333:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "cvtupinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:1:3ff3333333333333:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvtchopinexactexecute", "fp:c000008f:0:0:1:1:3:0:8:1:9:1:1:1:3ff3333333333333:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtchopinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:1:3ff3333333333333:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "cvtnegdowninexactexecute", "fp:c000008f:0:0:1:1:1:0:8:1:9:1:1:1:bff3333333333333:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvtnegdowninexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:1:bff3333333333333:0:0:0:0:15:0:fffffffe:0;");
    RunFpieeeCase(ExePath, "cvtnegupinexactexecute", "fp:c000008f:0:0:1:1:2:0:8:1:9:1:1:1:bff3333333333333:0:0:0:1:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvtnegupinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:1:bff3333333333333:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "cvtnegchopinexactexecute", "fp:c000008f:0:0:1:1:3:0:8:1:9:1:1:1:bff3333333333333:0:0:0:1:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvtnegchopinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:1:bff3333333333333:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "cvtrexreginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "cvtrexreginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvtrexmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "cvtrexmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:2:0;");

    RunFpieeeCase(ExePath, "cvtpd2psrawinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psrawinexactkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtpd2pslane1rawinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2pslane1rawinexactkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:3f8ccccd40000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psbothrawinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psbothrawinexactkeepresume", "raw:c000008f:0:0:-1:2:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:3f8ccccd3f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtpd2psdownrawinexactexecute", "raw:c000008f:0:0:1:1:010100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cccc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psdownrawinexactkeepresume", "raw:c000008f:0:0:-1:1:010100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cccc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccc:0;");
    RunFpieeeCase(ExePath, "cvtpd2psuprawinexactexecute", "raw:c000008f:0:0:1:1:020100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psuprawinexactkeepresume", "raw:c000008f:0:0:-1:1:020100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtpd2pschoprawinexactexecute", "raw:c000008f:0:0:1:1:030100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cccc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2pschoprawinexactkeepresume", "raw:c000008f:0:0:-1:1:030100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cccc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccc:0;");
    RunFpieeeCase(ExePath, "cvtpd2psbigoverflowrawkeepresume", "raw:c0000091:0:0:-1:1:00010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:4000000080000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psnormaltinyunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a0000000300000059f3f8c21f6ea5010000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c01f6ea501000000000000000003000000000000000000000000000000:40000000c0000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2pslane1bigoverflowrawkeepresume", "raw:c0000091:0:0:-1:1:00010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:8000000040000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2pslane1normaltinyunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a0000000300000059f3f8c21f6ea5010000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c01f6ea501000000000000000003000000000000000000000000000000:c000000040000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psinvalidrawexecute", "raw:c0000090:0:0:1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2pslane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:3ff0000040000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psdistinctinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000840000000000000000000000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psdistinctlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001040000000000000000000000000000000000000000000000000:4008000040000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psdistinctlane1invalidssfixrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001040000000000000000000000000000000000000000000000000:4060000040000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psdistinctlane1invalidsdfixrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001040000000000000000000000000000000000000000000000000:40000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:4000000040600000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psoverflowssfixrawresume", "raw:c0000091:0:0:-1:1:00010000040000000c00000005000000a55cc3f129633d480000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002a633d48000000000000000003000000000000000000000000000000:4000000040600000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psoverflowsdfixrawresume", "raw:c0000091:0:0:-1:1:00010000040000000c00000005000000a55cc3f129633d480000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002a633d48000000000000000003000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psnormaltinyunderflowssfixrawresume", "raw:c0000093:0:0:-1:1:00010000020000000a0000000300000059f3f8c21f6ea5010000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c01f6ea501000000000000000003000000000000000000000000000000:4000000040600000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psnormaltinyunderflowsdfixrawresume", "raw:c0000093:0:0:-1:1:00010000020000000a0000000300000059f3f8c21f6ea5010000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c01f6ea501000000000000000003000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psoverflowrawexecute", "raw:c0000091:0:0:1:1:00010000040000000c00000005000000a55cc3f129633d480000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002a633d48000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psoverflowrawkeepresume", "raw:c0000091:0:0:-1:1:00010000040000000c00000005000000a55cc3f129633d480000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002a633d48000000000000000003000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psunderflowsubnormalrawexecute", "raw:c0000093:0:0:1:1:00010000020000000a000000030000009c577727266ca137000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca137000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psunderflowsubnormalrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a000000030000009c577727266ca137000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca137000000000000000003000000000000000000000000000000:4000000020000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2psunderflowtinyrawexecute", "raw:c0000093:0:0:1:1:00010000020000000a00000003000000010000000000000000000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psunderflowtinyrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a00000003000000010000000000000000000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "memcvtpd2psrawinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memcvtpd2psrawinexactkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtpd2psrexdestrawinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psrexdestrawinexactkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtpd2psrexsrcrawinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2psrexsrcrawinexactkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "memcvtpd2psrexbaserawinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memcvtpd2psrexbaserawinexactkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:400000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtpd2pshighrawinexactkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2pssdfixrawinexactresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2pspsfixrawinexactresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:4000000040600000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdinvalidrawexecute", "raw:c0000090:0:0:1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtps2pdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdlane1invalidrawexecute", "raw:c0000090:0:0:1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtps2pdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "memcvtps2pdinvalidrawexecute", "raw:c0000090:0:0:1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memcvtps2pdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "memcvtps2pdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "rexcvtps2pdinvalidrawexecute", "raw:c0000090:0:0:1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rexcvtps2pdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f00000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdbothfirstrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdbothsecondrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f00000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtps2pdssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdstatebothfirstrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdstatebothsecondrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000200807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000004000000000000000000000000002000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdstatebothlane1firstrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:4008000000000000:0;");
    RunFpieeeCase(ExePath, "cvtps2pdstatebothlane1secondrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000200807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000004000000000000000000000000002000000000000000000000000000000:4008000000000000:0;");
    RunFpieeeCase(ExePath, "cvtss2sdinvalidrawexecute", "raw:c0000090:0:0:1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtss2sdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtss2sdhighinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "memcvtss2sdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtss2sdsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtss2sdssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "cvtss2sdhighsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "cvtss2sdhighssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "vcvtss2sdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:1122334440000000:0;");
    RunFpieeeCase(ExePath, "rexcvtss2sdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtss2sddenormalrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:36a0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtss2sddenormalrawkeepresume", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:36a0000000000000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane0inexactrawexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtdq2pslane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane1inexactrawexecute", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtdq2pslane1inexactrawkeepresume", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:40000000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2psinexactrawexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memcvtdq2psinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:404000004b800000:0;");
    RunFpieeeCase(ExePath, "rexcvtdq2psinexactrawexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rexcvtdq2psinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2psbothinexactrawexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtdq2psbothinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2psbothfirstrecinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2psbothsecondrecinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:4b800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane2inexactrawkeepresume", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:40000000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane2highinexactrawkeepresume", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane3inexactrawkeepresume", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:40000000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane3highinexactrawkeepresume", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b80000040000000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane0ssfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane0highssfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane0sdfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane0fixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:92345678:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane0ssfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4040000040600000:0;");
    RunFpieeeCase(ExePath, "cvtdq2pslane0highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane0highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:40a0000040800000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane1highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:40a0000040800000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane2inexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4040000040000000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane2highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:40a000004b800000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane3inexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4040000040000000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane3highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b80000040800000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2psbothinexactrawexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memcvtdq2psbothinexactrawkeepresume", "raw:c000008f:0:0:-1:2:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b8000004b800000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2psbothfirstrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b8000004b800000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2psbothsecondrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b8000004b800000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane1ssfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4060000040000000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane2ssfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4040000040000000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane0sdfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4040000000000000:0;");
    RunFpieeeCase(ExePath, "memcvtdq2pslane0fixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4040000092345678:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0inexactrawexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:300000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane1inexactrawexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtps2dqlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:200000002:0;");
    RunFpieeeCase(ExePath, "memcvtps2dqinexactrawexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memcvtps2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:300000002:0;");
    RunFpieeeCase(ExePath, "rexcvtps2dqinexactrawexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rexcvtps2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:200000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0invalidrawexecute", "raw:c0000090:0:0:1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:311111111:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "memcvtps2dqlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:311111111:0;");
    RunFpieeeCase(ExePath, "cvtps2dqbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "cvtps2dqbothfirstrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "cvtps2dqbothsecondrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "cvtps2dqbothinexactrawkeepresume", "raw:c000008f:0:0:-1:2:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:200000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqbothfirstrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:200000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqbothsecondrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:200000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane2inexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:300000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane2highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:500000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane3inexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:300000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane3highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:200000004:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0fixinexactrawresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:392345678:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0ssfixinexactrawresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:340600000:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0sdfixinexactrawresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:300000000:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane1fixinexactrawresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:9234567800000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0fixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:392345678:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane0ssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:340600000:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane2invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:300000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane2highinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:500000000:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane3invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:300000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqlane3highinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:4:0;");
    RunFpieeeCase(ExePath, "memcvtps2dqlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000100001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0inexactrawexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:5:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqbothinexactrawkeepresume", "raw:c000008f:0:0:-1:2:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqbothfirstrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqbothsecondrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0invalidrawexecute", "raw:c0000090:0:0:1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:5:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqbothfirstrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqbothsecondrecinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "memcvtpd2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "memcvtpd2dqinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "rexcvtpd2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0fixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:92345678:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0fixinvalidrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:92345678:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1fixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:5:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1fixinvalidrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:5:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqdowninexactrawkeepresume", "raw:c000008f:0:0:-1:1:01010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqupinexactrawkeepresume", "raw:c000008f:0:0:-1:1:02010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqchopinexactrawkeepresume", "raw:c000008f:0:0:-1:1:03010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqnegdowninexactrawkeepresume", "raw:c000008f:0:0:-1:1:01010000010000000900000001000000000000000000f8bf0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000feffffff0000000000000000000000000b000000000000000000000000000000:fffffffe:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqnegupinexactrawkeepresume", "raw:c000008f:0:0:-1:1:02010000010000000900000001000000000000000000f8bf0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000ffffffff0000000000000000000000000b000000000000000000000000000000:ffffffff:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqnegchopinexactrawkeepresume", "raw:c000008f:0:0:-1:1:03010000010000000900000001000000000000000000f8bf0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000ffffffff0000000000000000000000000b000000000000000000000000000000:ffffffff:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqhighinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:7:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqhighinexactrawkeepresume", "raw:c000008f:0:0:-1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:7:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1highfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:92345678:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1highfixinvalidrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:92345678:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane1highsdfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqbothhighinexactrawkeepresume", "raw:c000008f:0:0:-1:2:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqlane1highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0ssfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0sdfixinexactrawresume", "raw:c000008f:0:0:-1:1:00010000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0ssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "cvtpd2dqlane0sdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqlane0inexactrawexecute", "raw:c000008f:0:0:1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvttpd2dqlane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:5:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:40050000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:11111111:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqbothinexactrawkeepresume", "raw:c000008f:0:0:-1:2:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqbothfirstrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqbothsecondrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "memcvttpd2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "rexcvttpd2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:40050000010000000900000001000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:1:0;");
    RunFpieeeCase(ExePath, "cvttpd2dqlane0fixinvalidrawresume", "raw:c0000090:0:0:-1:1:40050000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:92345678:0;");
    RunFpieeeCase(ExePath, "cvtdq2psdowninexactrawkeepresume", "raw:c000008f:0:0:-1:1:01010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2psupinexactrawkeepresume", "raw:c000008f:0:0:-1:1:02010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100804b00000000000000000000000001000000000000000000000000000000:4b800001:0;");
    RunFpieeeCase(ExePath, "cvtdq2pschopinexactrawkeepresume", "raw:c000008f:0:0:-1:1:03010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:4b800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2psnegdowninexactrawkeepresume", "raw:c000008f:0:0:-1:1:01010000010000000900000001000000fffffffe0000000000000000000000000b0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010080cb00000000000000000000000001000000000000000000000000000000:cb800001:0;");
    RunFpieeeCase(ExePath, "cvtdq2psnegupinexactrawkeepresume", "raw:c000008f:0:0:-1:1:02010000010000000900000001000000fffffffe0000000000000000000000000b0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000080cb00000000000000000000000001000000000000000000000000000000:cb800000:0;");
    RunFpieeeCase(ExePath, "cvtdq2psnegchopinexactrawkeepresume", "raw:c000008f:0:0:-1:1:03010000010000000900000001000000fffffffe0000000000000000000000000b0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000080cb00000000000000000000000001000000000000000000000000000000:cb800000:0;");
    RunFpieeeCase(ExePath, "cvtps2dqdowninexactrawkeepresume", "raw:c000008f:0:0:-1:1:010100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:200000001:0;");
    RunFpieeeCase(ExePath, "cvtps2dqupinexactrawkeepresume", "raw:c000008f:0:0:-1:1:020100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:200000002:0;");
    RunFpieeeCase(ExePath, "cvtps2dqchopinexactrawkeepresume", "raw:c000008f:0:0:-1:1:030100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:200000001:0;");
    RunFpieeeCase(ExePath, "cvtps2dqnegdowninexactrawkeepresume", "raw:c000008f:0:0:-1:1:010100000100000009000000010000000000c0bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000feffffff0000000000000000000000000b000000000000000000000000000000:fffffffefffffffe:0;");
    RunFpieeeCase(ExePath, "cvtps2dqnegupinexactrawkeepresume", "raw:c000008f:0:0:-1:1:020100000100000009000000010000000000c0bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000ffffffff0000000000000000000000000b000000000000000000000000000000:fffffffeffffffff:0;");
    RunFpieeeCase(ExePath, "cvtps2dqnegchopinexactrawkeepresume", "raw:c000008f:0:0:-1:1:030100000100000009000000010000000000c0bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000ffffffff0000000000000000000000000b000000000000000000000000000000:fffffffeffffffff:0;");
    RunFpieeeCase(ExePath, "cvttps2dqlane0inexactrawexecute", "raw:c000008f:0:0:1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvttps2dqlane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:300000001:0;");
    RunFpieeeCase(ExePath, "cvttps2dqlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:100000002:0;");
    RunFpieeeCase(ExePath, "cvttps2dqlane2highinexactrawkeepresume", "raw:c000008f:0:0:-1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:500000001:0;");
    RunFpieeeCase(ExePath, "cvttps2dqbothinexactrawkeepresume", "raw:c000008f:0:0:-1:2:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:100000001:0;");
    RunFpieeeCase(ExePath, "cvttps2dqbothfirstrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:100000001:0;");
    RunFpieeeCase(ExePath, "cvttps2dqbothsecondrecinexactrawkeepresume", "raw:c000008f:0:0:-1:2:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:100000001:0;");
    RunFpieeeCase(ExePath, "cvttps2dqlane0invalidrawexecute", "raw:c0000090:0:0:1:1:400500001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvttps2dqlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:400500001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:311111111:0;");
    RunFpieeeCase(ExePath, "cvttps2dqlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:400500001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:2:0;");
    RunFpieeeCase(ExePath, "memcvttps2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:300000001:0;");
    RunFpieeeCase(ExePath, "memcvttps2dqinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:400500001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:311111111:0;");
    RunFpieeeCase(ExePath, "rexcvttps2dqinexactrawkeepresume", "raw:c000008f:0:0:-1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:300000001:0;");
    RunFpieeeCase(ExePath, "cvttps2dqlane0fixinexactrawresume", "raw:c000008f:0:0:-1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:392345678:0;");
    RunFpieeeCase(ExePath, "cvttps2dqlane0fixinvalidrawresume", "raw:c0000090:0:0:-1:1:400500001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000111111110000000000000000000000000a000000000000000000000000000000:392345678:0;");
    RunFpieeeCase(ExePath, "cvtsi64inexactexecute", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi64inexactkeepresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvtsi64inexactexecute", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtsi64inexactkeepresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:4a0000003f800000:0;");
    RunFpieeeCase(ExePath, "cvtsi64inexactresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvtsi64inexactresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:4a0000003f800000:0;");
    RunFpieeeCase(ExePath, "rawcvtsi64inexactexecute", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ss64exactlowinexactexecute", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ss64exactlowinexactkeepresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:3ff000003f800000:0;");
    RunFpieeeCase(ExePath, "memcvtsi2ss64exactlowinexactexecute", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtsi2ss64exactlowinexactkeepresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:3ff000003f800000:0;");
    RunFpieeeCase(ExePath, "cvtsi2ss64exactlowinexactresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:3ff000003f800000:0;");
    RunFpieeeCase(ExePath, "memcvtsi2ss64exactlowinexactresume", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:3ff000003f800000:0;");
    RunFpieeeCase(ExePath, "rawcvtsi2ss64exactlowinexactexecute", "raw:c000008f:0:0:-1:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ss64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ss64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "memcvtsi2ss64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtsi2ss64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "cvtsi2ss64inexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b80000b:0;");
    RunFpieeeCase(ExePath, "memcvtsi2ss64inexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b80000b:0;");
    RunFpieeeCase(ExePath, "rawcvtsi2ss64inexactexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ssdowninexactexecute", "fp:c000008f:0:0:1:1:1:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ssdowninexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "cvtsi2ssupinexactexecute", "fp:c000008f:0:0:1:1:2:0:8:1:9:1:1:5:1000001:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ssupinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:5:1000001:0:0:0:1:0:0:3ff000004b800001:0;");
    RunFpieeeCase(ExePath, "cvtsi2sschopinexactexecute", "fp:c000008f:0:0:1:1:3:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2sschopinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "cvtsi2ssnegdowninexactexecute", "fp:c000008f:0:0:1:1:1:0:8:1:9:1:1:5:feffffff:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ssnegdowninexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:5:feffffff:0:0:0:1:0:0:3ff00000cb800001:0;");
    RunFpieeeCase(ExePath, "cvtsi2ssnegupinexactexecute", "fp:c000008f:0:0:1:1:2:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ssnegupinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:3ff00000cb800000:0;");
    RunFpieeeCase(ExePath, "cvtsi2ssnegchopinexactexecute", "fp:c000008f:0:0:1:1:3:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ssnegchopinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:3ff00000cb800000:0;");
    RunFpieeeCase(ExePath, "rawcvtsi2ssupinexactexecute", "raw:c000008f:0:0:1:1:02010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ss32inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ss32inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "memcvtsi2ss32inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtsi2ss32inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "cvtsi2ss32neginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsi2ss32neginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:3ff00000cb800000:0;");
    RunFpieeeCase(ExePath, "memcvtsi2ss32neginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtsi2ss32neginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:feffffff:0:0:0:0:0:0:3ff00000cb800000:0;");
    RunFpieeeCase(ExePath, "rawcvtsi2ss32neginexactexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000fffffffe0000000000000000000000000b0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000080cb00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rexdestcvtsi2ss64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "rexdestcvtsi2ss64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "rexsrccvtsi2ss64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "rexsrccvtsi2ss64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "memrexdestcvtsi2ss64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memrexdestcvtsi2ss64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "memrexsrccvtsi2ss64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memrexsrccvtsi2ss64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:5:1000001:0:0:0:0:0:0:3ff000004b800000:0;");
    RunFpieeeCase(ExePath, "rawrexdestcvtsi2ss64inexactexecute", "raw:c000008f:0:0:1:1:00010000010000000900000001000000010000010000000000000000000000000b00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000804b00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsd2ssinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:3f8ccccb:0;");
    RunFpieeeCase(ExePath, "memcvtsd2ssinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:3ff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3ff199999999999a:0:0:0:1:6:0:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "memcvtsd2ssinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3ff199999999999a:0:0:0:1:6:0:3f8ccccb:0;");
    RunFpieeeCase(ExePath, "rawcvtsd2ssinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "rawmemcvtsd2ssinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowrawexecute", "raw:c0000091:0:0:1:1:00010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowrawkeepresume", "raw:c0000091:0:0:-1:1:00010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:80000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegoverflowrawkeepresume", "raw:c0000091:0:0:-1:1:00010000040000000c000000050000009c7500883ce437fe0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce437fe000000000000000003000000000000000000000000000000:80000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowdownrawkeepresume", "raw:c0000091:0:0:-1:1:01010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:80000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowuprawkeepresume", "raw:c0000091:0:0:-1:1:02010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a03ce4377e000000000000000003000000000000000000000000000000:a0000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowchoprawkeepresume", "raw:c0000091:0:0:-1:1:03010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:80000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegoverflowdownrawkeepresume", "raw:c0000091:0:0:-1:1:01010000040000000c000000050000009c7500883ce437fe0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a03ce437fe000000000000000003000000000000000000000000000000:a0000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegoverflowuprawkeepresume", "raw:c0000091:0:0:-1:1:02010000040000000c000000050000009c7500883ce437fe0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce437fe000000000000000003000000000000000000000000000000:80000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegoverflowchoprawkeepresume", "raw:c0000091:0:0:-1:1:03010000040000000c000000050000009c7500883ce437fe0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce437fe000000000000000003000000000000000000000000000000:80000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssunderflowdownrawkeepresume", "raw:c0000093:0:0:-1:1:01010000020000000a000000030000009c577727266ca137000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca137000000000000000003000000000000000000000000000000:20000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssunderflowuprawkeepresume", "raw:c0000093:0:0:-1:1:02010000020000000a000000030000009c577727266ca137000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000040266ca137000000000000000003000000000000000000000000000000:40000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssunderflowchoprawkeepresume", "raw:c0000093:0:0:-1:1:03010000020000000a000000030000009c577727266ca137000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca137000000000000000003000000000000000000000000000000:20000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegunderflowdownrawkeepresume", "raw:c0000093:0:0:-1:1:01010000020000000a000000030000009c577727266ca1b7000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000040266ca1b7000000000000000003000000000000000000000000000000:40000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegunderflowuprawkeepresume", "raw:c0000093:0:0:-1:1:02010000020000000a000000030000009c577727266ca1b7000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca1b7000000000000000003000000000000000000000000000000:20000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegunderflowchoprawkeepresume", "raw:c0000093:0:0:-1:1:03010000020000000a000000030000009c577727266ca1b7000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca1b7000000000000000003000000000000000000000000000000:20000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssunderflowrawexecute", "raw:c0000093:0:0:1:1:00010000020000000a000000030000009c577727266ca137000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca137000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsd2ssunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a000000030000009c577727266ca137000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca137000000000000000003000000000000000000000000000000:20000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a000000030000009c577727266ca1b7000000000000000003000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020266ca1b7000000000000000003000000000000000000000000000000:20000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2sstinyunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a0000000300000059f3f8c21f6ea5010000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c01f6ea501000000000000000003000000000000000000000000000000:c0000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssnegtinyunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:00010000020000000a0000000300000059f3f8c21f6ea5810000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c01f6ea581000000000000000003000000000000000000000000000000:c0000000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssinvalidrawexecute", "raw:c0000090:0:0:1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtsd2ssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssdestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000785634120000f03f000000000000000000000000000000000000000000000000:12345678:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowsdfracfixrawresume", "raw:c0000091:0:0:-1:1:00010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:36f9c:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssinvalidsdfracfixrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:36f9c:0;");
    RunFpieeeCase(ExePath, "memcvtsd2ssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowssfixrawresume", "raw:c0000091:0:0:-1:1:00010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssoverflowsdfixrawresume", "raw:c0000091:0:0:-1:1:00010000040000000c000000050000009c7500883ce4377e0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803ce4377e000000000000000003000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "vcvtsd2ssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000004044332211000000000000000000000000000000000000000000000000:40000000:0;");
    RunFpieeeCase(ExePath, "vcvtsd2ssinexactrawkeepresume", "raw:c000008f:0:0:-1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f44332211000000000000000001000000000000000000000000000000:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "cvtsd2ssneginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:bff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "cvtsd2ssneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:bff199999999999a:0:0:0:1:6:0:bf8ccccd:0;");
    RunFpieeeCase(ExePath, "memcvtsd2ssneginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:bff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtsd2ssneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:bff199999999999a:0:0:0:1:6:0:bf8ccccd:0;");
    RunFpieeeCase(ExePath, "downcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:0:6:0:3f8ccccc:0;");
    RunFpieeeCase(ExePath, "upcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "chopcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:0:6:0:3f8ccccc:0;");
    RunFpieeeCase(ExePath, "negdowncvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:1:bff199999999999a:0:0:0:1:6:0:bf8ccccd:0;");
    RunFpieeeCase(ExePath, "negupcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:1:bff199999999999a:0:0:0:0:6:0:bf8ccccc:0;");
    RunFpieeeCase(ExePath, "negchopcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:1:bff199999999999a:0:0:0:0:6:0:bf8ccccc:0;");
    RunFpieeeCase(ExePath, "rexdestcvtsd2ssinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "rexdestcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "rexxmmsrccvtsd2ssinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "rexxmmsrccvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:0:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "memrexdestcvtsd2ssinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:3ff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "memrexdestcvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3ff199999999999a:0:0:0:1:6:0:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "memrexbasecvtsd2ssinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:3ff199999999999a:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "memrexbasecvtsd2ssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3ff199999999999a:0:0:0:1:6:0:3f8ccccd:0;");
    RunFpieeeCase(ExePath, "rawrexdestcvtsd2ssinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cdcc8c3f0000f03f000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtss2siinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "cvtss2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "vcvtss2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "memvcvtss2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvtss2siinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:b:0;");
    RunFpieeeCase(ExePath, "memcvtss2siinexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtss2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "memcvtss2siinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:b:0;");
    RunFpieeeCase(ExePath, "rawcvtss2siinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvttss2siinexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvttss2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "vcvttss2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "cvttss2siinexactresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:b:0;");
    RunFpieeeCase(ExePath, "memcvttss2siinexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvttss2siinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "memcvttss2siinexactresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:b:0;");
    RunFpieeeCase(ExePath, "rawcvttss2siinexactexecute", "raw:c000008f:0:0:1:1:400500000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvttss2sineginexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:0:bfc00000:0:0:0:1:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvttss2sineginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:bfc00000:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "memcvttss2sineginexactexecute", "fp:c000008f:0:0:1:1:0:0:42:1:9:1:1:0:bfc00000:0:0:0:1:15:0:0:1;");
    RunFpieeeCase(ExePath, "memcvttss2sineginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:bfc00000:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "cvtss2sineginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvtss2sineginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:fffffffe:0;");
    RunFpieeeCase(ExePath, "cvtss2sineginexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:ffffffeb:0;");
    RunFpieeeCase(ExePath, "memcvtss2sineginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtss2sineginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:fffffffe:0;");
    RunFpieeeCase(ExePath, "memcvtss2sineginexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:ffffffeb:0;");
    RunFpieeeCase(ExePath, "rawcvtss2sineginexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c0bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000feffffff0000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtss2sidowninexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:0:3fc00000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "cvtss2siupinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvtss2sichopinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:0:3fc00000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "cvtss2sinegdowninexactkeepresume", "fp:c000008f:0:0:-1:1:1:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:fffffffe:0;");
    RunFpieeeCase(ExePath, "cvtss2sinegupinexactkeepresume", "fp:c000008f:0:0:-1:1:2:0:8:1:9:1:1:0:bfc00000:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "cvtss2sinegchopinexactkeepresume", "fp:c000008f:0:0:-1:1:3:0:8:1:9:1:1:0:bfc00000:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "rawcvtss2siupinexactexecute", "raw:c000008f:0:0:1:1:020100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtss2siinvalidexecute", "fp:c0000090:0:0:1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvtss2siinvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "vcvtss2sicanonresultinvalidexecute", "fp:c0000090:0:0:1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "vcvtss2sicanonresultfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvtss2siinvalidresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvtss2siinvalidexecute", "fp:c0000090:0:0:1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvtss2siinvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvtss2siinvalidresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "rawcvtss2siinvalidexecute", "raw:c0000090:0:0:1:1:000100001000000018000000100000000000c07f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvttss2siinvalidexecute", "fp:c0000090:0:0:1:1:0:0:42:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "cvttss2siinvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:42:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "cvttss2siinvalidresume", "fp:c0000090:0:0:-1:1:0:0:42:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvttss2siinvalidexecute", "fp:c0000090:0:0:1:1:0:0:42:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memcvttss2siinvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:42:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "memcvttss2siinvalidresume", "fp:c0000090:0:0:-1:1:0:0:42:10:18:10:1:0:7fc00000:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "rawcvttss2siinvalidexecute", "raw:c0000090:0:0:1:1:400500001000000018000000100000000000c07f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtss2si64inexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:0:1;");
    RunFpieeeCase(ExePath, "cvtss2si64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvtss2si64inexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:b:0;");
    RunFpieeeCase(ExePath, "cvtss2si64neginexactexecute", "fp:c000008f:0:0:1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "cvtss2si64neginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:fffffffe:0;");
    RunFpieeeCase(ExePath, "cvtss2si64neginexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:bfc00000:0:0:0:0:15:0:ffffffeb:0;");
    RunFpieeeCase(ExePath, "rawcvtss2si64neginexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c0bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000feffffff0000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvttss2si64inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:1:0;");
    RunFpieeeCase(ExePath, "cvttss2si64neginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:bfc00000:0:0:0:1:15:0:ffffffff:0;");
    RunFpieeeCase(ExePath, "rawcvttss2si64neginexactexecute", "raw:c000008f:0:0:1:1:400500000100000009000000010000000000c0bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000ffffffff0000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cvtss2sirexdestinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "cvtss2sirexxmmsrcinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "memcvtss2sirexmembaseinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:2:0;");
    RunFpieeeCase(ExePath, "rawcvtss2sirexdestinexactexecute", "raw:c000008f:0:0:1:1:000100000100000009000000010000000000c03f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000020000000000000000000000000000000b000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssinexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113fa66667:0;");
    RunFpieeeCase(ExePath, "addssinexactresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113fa66663:0;");
    RunFpieeeCase(ExePath, "addssmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addssmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113fa66667:0;");
    RunFpieeeCase(ExePath, "addssmeminexactresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113fa66663:0;");
    RunFpieeeCase(ExePath, "addssneginexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addssneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bf666667:0;");
    RunFpieeeCase(ExePath, "addssneginexactresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bf666663:0;");
    RunFpieeeCase(ExePath, "addssmemneginexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addssmemneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bf666667:0;");
    RunFpieeeCase(ExePath, "addssmemneginexactresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bf666663:0;");
    RunFpieeeCase(ExePath, "addssrawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:111111113fa66666:0;");
    RunFpieeeCase(ExePath, "addssdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addssdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bfa66667:0;");
    RunFpieeeCase(ExePath, "addssdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addssdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113fa66667:0;");
    RunFpieeeCase(ExePath, "addssdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:11111111bfa66666:0;");
    RunFpieeeCase(ExePath, "addssdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:111111113fa66666:0;");
    RunFpieeeCase(ExePath, "addssdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:11111111bfa66666:0;");
    RunFpieeeCase(ExePath, "subssinexactexecute", "fp:c000008f:0:0:1:1:0:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113f666667:0;");
    RunFpieeeCase(ExePath, "subssinexactresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113f666663:0;");
    RunFpieeeCase(ExePath, "subssmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subssmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113f666667:0;");
    RunFpieeeCase(ExePath, "subssmeminexactresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113f666663:0;");
    RunFpieeeCase(ExePath, "subssneginexactexecute", "fp:c000008f:0:0:1:1:0:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subssneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bfa66667:0;");
    RunFpieeeCase(ExePath, "subssneginexactresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bfa66663:0;");
    RunFpieeeCase(ExePath, "subssmemneginexactexecute", "fp:c000008f:0:0:1:1:0:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subssmemneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bfa66667:0;");
    RunFpieeeCase(ExePath, "subssmemneginexactresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bfa66663:0;");
    RunFpieeeCase(ExePath, "subssrawinexactexecute", "raw:c000008f:0:0:1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subssdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:111111113f666666:0;");
    RunFpieeeCase(ExePath, "subssdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subssdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:11111111bf666667:0;");
    RunFpieeeCase(ExePath, "subssdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subssdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:111111113f666667:0;");
    RunFpieeeCase(ExePath, "subssdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:11111111bf666666:0;");
    RunFpieeeCase(ExePath, "subssdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:111111113f666666:0;");
    RunFpieeeCase(ExePath, "subssdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:11111111bf666666:0;");
    RunFpieeeCase(ExePath, "mulssbasememinexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssbasememinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulsssibmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulsssibmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssdisp8meminexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdisp8meminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssdisp32meminexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdisp32meminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssrexreginexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssrexreginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssrexmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssrexmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssinexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssinexactresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae143:0;");
    RunFpieeeCase(ExePath, "mulssmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssmeminexactresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae143:0;");
    RunFpieeeCase(ExePath, "mulssneginexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:11111111bf9ae148:0;");
    RunFpieeeCase(ExePath, "mulssneginexactresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:11111111bf9ae143:0;");
    RunFpieeeCase(ExePath, "mulssmemneginexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssmemneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:11111111bf9ae148:0;");
    RunFpieeeCase(ExePath, "mulssmemneginexactresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:11111111bf9ae143:0;");
    RunFpieeeCase(ExePath, "mulssrawinexactexecute", "raw:c000008f:0:0:1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:0:bf8ccccd:0:0:0:1:4:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:0:bf8ccccd:0:0:0:1:4:1:11111111bf9ae149:0;");
    RunFpieeeCase(ExePath, "mulssdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:0:3f8ccccd:0:0:0:1:4:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:0:3f8ccccd:0:0:0:1:4:1:111111113f9ae149:0;");
    RunFpieeeCase(ExePath, "mulssdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:11111111bf9ae148:0;");
    RunFpieeeCase(ExePath, "mulssdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:111111113f9ae148:0;");
    RunFpieeeCase(ExePath, "mulssdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:11111111bf9ae148:0;");
    RunFpieeeCase(ExePath, "divssinexactexecute", "fp:c000008f:0:0:1:1:0:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:0:0:1111111140b00000:0;");
    RunFpieeeCase(ExePath, "divssinexactresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:0:0:1111111140b00003:0;");
    RunFpieeeCase(ExePath, "divssmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divssmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:0:0:1111111140b00000:0;");
    RunFpieeeCase(ExePath, "divssmeminexactresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:0:0:1111111140b00003:0;");
    RunFpieeeCase(ExePath, "divssneginexactexecute", "fp:c000008f:0:0:1:1:0:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divssneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:0:0:11111111c0b00000:0;");
    RunFpieeeCase(ExePath, "divssneginexactresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:0:0:11111111c0b00003:0;");
    RunFpieeeCase(ExePath, "divssmemneginexactexecute", "fp:c000008f:0:0:1:1:0:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divssmemneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:0:0:11111111c0b00000:0;");
    RunFpieeeCase(ExePath, "divssmemneginexactresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:0:0:11111111c0b00003:0;");
    RunFpieeeCase(ExePath, "divssrawinexactexecute", "raw:c000008f:0:0:1:1:80000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000000000b04000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divssdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:11111111406aaaaa:0;");
    RunFpieeeCase(ExePath, "divssdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:0:bf8ccccd:0:0:0:1:5:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:0:bf8ccccd:0:0:0:1:5:1:11111111c06aaaab:0;");
    RunFpieeeCase(ExePath, "divssdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:0:3f8ccccd:0:0:0:1:5:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:0:3f8ccccd:0:0:0:1:5:1:11111111406aaaab:0;");
    RunFpieeeCase(ExePath, "divssdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:11111111c06aaaaa:0;");
    RunFpieeeCase(ExePath, "divssdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:11111111406aaaaa:0;");
    RunFpieeeCase(ExePath, "divssdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:11111111c06aaaaa:0;");
    RunFpieeeCase(ExePath, "sqrtssinexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtssinexactresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504e3:0;");
    RunFpieeeCase(ExePath, "sqrtssmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtssmeminexactresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504e3:0;");
    RunFpieeeCase(ExePath, "mulpdovfrawexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdovfrawkeepresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1fffffffffffffff:0;");
    RunFpieeeCase(ExePath, "mulpdlane1ovfrawexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdlane1ovfrawkeepresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1fffffffffffffff:0;");
    RunFpieeeCase(ExePath, "addpdovfrawexecute", "raw:c0000091:0:0:1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpdovfrawkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1fffffffffffffff:0;");
    RunFpieeeCase(ExePath, "subpdovfrawexecute", "raw:c0000091:0:0:1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpdovfrawkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1fffffffffffffff:0;");
    RunFpieeeCase(ExePath, "divpdovfrawexecute", "raw:c0000091:0:0:1:1:80000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e03f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdovfrawkeepresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e03f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1fffffffffffffff:0;");
    RunFpieeeCase(ExePath, "mulpdunderflowinexactrawexecute", "raw:c0000093:0:0:1:1:60000000020000000b0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000bbbdd7d9df7cdb3d000000000000000003000000000000000000000000000000102be6708b68925f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdunderflowinexactrawkeepresume", "raw:c0000093:0:0:-1:1:60000000020000000b0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000bbbdd7d9df7cdb3d000000000000000003000000000000000000000000000000102be6708b68925f000000000000000003000000000000000000000000000000:5f92688b70e62b10:0;");
    RunFpieeeCase(ExePath, "divpdunderflowinexactrawexecute", "raw:c0000093:0:0:1:1:80000000020000000b0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdunderflowinexactrawkeepresume", "raw:c0000093:0:0:-1:1:80000000020000000b0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:5d7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "divpdlane1underflowinexactrawexecute", "raw:c0000093:0:0:1:1:80000000020000000b0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdlane1underflowinexactrawkeepresume", "raw:c0000093:0:0:-1:1:80000000020000000b0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:5d7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "addpdunderflowrawexecute", "raw:c0000093:0:0:1:1:20000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpdunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:6000000000000000:0;");
    RunFpieeeCase(ExePath, "subpdunderflowrawexecute", "raw:c0000093:0:0:1:1:40000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpdunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:6000000000000000:0;");

    RunFpieeeCase(ExePath, "addunderflowrawexecute", "raw:c0000093:0:0:1:1:20000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:6000000000000000:0;");
    RunFpieeeCase(ExePath, "addunderflownegrawexecute", "raw:c0000093:0:0:1:1:20000000020000000e000000020000000000000000000480000000000000000003000000000000000000000000000000000000000000048000000000000000000300000000000000000000000000000000000000000000e0000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addunderflownegrawkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000e000000020000000000000000000480000000000000000003000000000000000000000000000000000000000000048000000000000000000300000000000000000000000000000000000000000000e0000000000000000003000000000000000000000000000000:e000000000000000:0;");
    RunFpieeeCase(ExePath, "subunderflowrawexecute", "raw:c0000093:0:0:1:1:40000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:6000000000000000:0;");
    RunFpieeeCase(ExePath, "subunderflownegrawexecute", "raw:c0000093:0:0:1:1:40000000020000000e000000020000000000000000000480000000000000000003000000000000000000000000000000000000000000040000000000000000000300000000000000000000000000000000000000000000e0000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subunderflownegrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000e000000020000000000000000000480000000000000000003000000000000000000000000000000000000000000040000000000000000000300000000000000000000000000000000000000000000e0000000000000000003000000000000000000000000000000:e000000000000000:0;");
    RunFpieeeCase(ExePath, "sqrtpdinexactrawexecute", "raw:c000008f:0:0:1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtpdinexactrawkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtpdlane1inexactrawexecute", "raw:c000008f:0:0:1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtpdinvalidrawexecute", "raw:c0000090:0:0:1:1:a0000000100000001800000010000000000000000000f0bf0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000000000000f0bf0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");

    RunFpieeeCase(ExePath, "mulpdinvalidrawexecute", "raw:c0000090:0:0:1:1:60000000100000001c000000100000000000000000000080000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000080000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000000000000080000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000080000000000000000002000000000000000000000000000000:8000000000000000:0;");
    RunFpieeeCase(ExePath, "mulpdlane1invalidrawexecute", "raw:c0000090:0:0:1:1:60000000100000001c000000100000000000000000000000000000000000000003000000000000000000000000000000000000000000f0ff0000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000000000000000000000000000000003000000000000000000000000000000000000000000f0ff0000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "mulpdmultiinvalidrawexecute", "raw:c0000090:0:0:1:1:60000000100000001c000000100000000000000000000000000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdmultiinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:60000000100000001c000000100000000000000000000080000000000000000003000000000000000000000000000000000000000000f0ff0000000000000000030000000000000000000000000000000000000000000080000000000000000002000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "addpdinvalidrawexecute", "raw:c0000090:0:0:1:1:20000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:7ff0000000000000:0;");
    RunFpieeeCase(ExePath, "subpdinvalidrawexecute", "raw:c0000090:0:0:1:1:40000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:7ff0000000000000:0;");
    RunFpieeeCase(ExePath, "divpdinvalidrawexecute", "raw:c0000090:0:0:1:1:80000000100000001800000010000000000000000000008000000000000000000300000000000000000000000000000000000000000000000000000000000000030000000000000000000000000000000000000000000080000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000008000000000000000000300000000000000000000000000000000000000000000000000000000000000030000000000000000000000000000000000000000000080000000000000000002000000000000000000000000000000:8000000000000000:0;");

    RunFpieeeCase(ExePath, "divpdzeroinexactrawexecute", "raw:c000008e:0:0:1:1:80000000080000000900000008000000000000000000f8bf0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f8bf000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdzeroinexactrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000900000008000000000000000000f8bf0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f8bf000000000000000002000000000000000000000000000000:bff8000000000000:0;");
    RunFpieeeCase(ExePath, "divpdlane1zeroinexactrawexecute", "raw:c000008e:0:0:1:1:80000000080000000900000008000000000000000000044000000000000000000300000000000000000000000000000000000000000000800000000000000000030000000000000000000000000000000000000000000440000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdlane1zeroinexactrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000900000008000000000000000000044000000000000000000300000000000000000000000000000000000000000000800000000000000000030000000000000000000000000000000000000000000440000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "divpdmultizeroinexactrawexecute", "raw:c000008e:0:0:1:1:80000000080000000900000008000000000000000000f83f0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdmultizeroinexactrawkeepresume", "raw:c000008e:0:0:-1:2:8000000008000000090000000800000000000000000004c0000000000000000003000000000000000000000000000000000000000000008000000000000000000300000000000000000000000000000000000000000004c0000000000000000002000000000000000000000000000000:3ff8000000000000:0;");

    RunFpieeeCase(ExePath, "mulpdsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000000000000080000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000080000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "mulpdlane1sdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000000000000000000000000000000003000000000000000000000000000000000000000000f0ff0000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "mulpdmultisdfixinvalidrawresume", "raw:c0000090:0:0:-1:2:60000000100000001c000000100000000000000000000080000000000000000003000000000000000000000000000000000000000000f0ff0000000000000000030000000000000000000000000000000000000000000080000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "mulpdsdfixinexactrawresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:4004000000000000:0;");

    RunFpieeeCase(ExePath, "mulpdmeminexactrawexecute", "raw:c000008f:0:0:1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdmeminexactrawkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "mulpdmemlane1inexactrawexecute", "raw:c000008f:0:0:1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdmemlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "mulpdrexreginexactrawexecute", "raw:c000008f:0:0:1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdrexreginexactrawkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "mulpdrexmeminexactrawexecute", "raw:c000008f:0:0:1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdrexmeminexactrawkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");

    RunFpieeeCase(ExePath, "addpddirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "addpddirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "addpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "addpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bff4ccccccccccce:0;");
    RunFpieeeCase(ExePath, "addpddirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "addpddirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:3ff4ccccccccccce:0;");
    RunFpieeeCase(ExePath, "addpddirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "addpddirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3ff4cccccccccccd:0;");

    RunFpieeeCase(ExePath, "subpddirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subpddirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3feccccccccccccd:0;");
    RunFpieeeCase(ExePath, "subpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "subpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bfecccccccccccce:0;");
    RunFpieeeCase(ExePath, "subpddirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "subpddirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "subpddirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subpddirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3feccccccccccccd:0;");

    RunFpieeeCase(ExePath, "mulpddirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "mulpddirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "mulpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:1:bff199999999999a:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "mulpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:1:bff199999999999a:0:0:0:0:15:0:bff35c28f5c28f5e:0;");
    RunFpieeeCase(ExePath, "mulpddirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "mulpddirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:0:15:0:3ff35c28f5c28f5e:0;");
    RunFpieeeCase(ExePath, "mulpddirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "mulpddirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:3ff35c28f5c28f5d:0;");

    RunFpieeeCase(ExePath, "divpddirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divpddirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:400d555555555556:0;");
    RunFpieeeCase(ExePath, "divpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:1:bff199999999999a:0:0:0:1:11:3:0:1;");
    RunFpieeeCase(ExePath, "divpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:1:bff199999999999a:0:0:0:1:11:3:c00d555555555557:0;");
    RunFpieeeCase(ExePath, "divpddirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:1:11:3:0:1;");
    RunFpieeeCase(ExePath, "divpddirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:1:11:3:400d555555555557:0;");
    RunFpieeeCase(ExePath, "divpddirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divpddirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:400d555555555556:0;");

    RunFpieeeCase(ExePath, "subpdlane1inexactrawexecute", "raw:c000008f:0:0:1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "mulpdlane1inexactrawexecute", "raw:c000008f:0:0:1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "divpdlane1inexactrawexecute", "raw:c000008f:0:0:1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:400d555555555556:0;");

    RunFpieeeCase(ExePath, "sqrtpddirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtpddirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:3ff6a09e667f3bcc:0;");
    RunFpieeeCase(ExePath, "sqrtpddirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtpddirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtpddirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtpddirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:3ff6a09e667f3bcc:0;");
    RunFpieeeCase(ExePath, "addpsdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addpsdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:400000003fa66666:0;");
    RunFpieeeCase(ExePath, "addpsdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addpsdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:400000003fa66667:0;");
    RunFpieeeCase(ExePath, "addpsdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addpsdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:400000003fa66666:0;");
    RunFpieeeCase(ExePath, "subpsdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subpsdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:3f8000003f666666:0;");
    RunFpieeeCase(ExePath, "subpsdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subpsdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:3f8000003f666667:0;");
    RunFpieeeCase(ExePath, "subpsdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subpsdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:0:3f8ccccd:0:0:0:0:3:0:3f8000003f666666:0;");
    RunFpieeeCase(ExePath, "mulpsdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulpsdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:3f8000003f9ae148:0;");
    RunFpieeeCase(ExePath, "mulpsdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:0:3f8ccccd:0:0:0:1:4:1:0:1;");
    RunFpieeeCase(ExePath, "mulpsdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:0:3f8ccccd:0:0:0:1:4:1:3f8000003f9ae149:0;");
    RunFpieeeCase(ExePath, "mulpsdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulpsdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:3f8000003f9ae148:0;");
    RunFpieeeCase(ExePath, "divpsdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divpsdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:3f800000406aaaaa:0;");
    RunFpieeeCase(ExePath, "divpsdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:0:3f8ccccd:0:0:0:1:5:1:0:1;");
    RunFpieeeCase(ExePath, "divpsdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:0:3f8ccccd:0:0:0:1:5:1:3f800000406aaaab:0;");
    RunFpieeeCase(ExePath, "divpsdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divpsdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:5:0:3f800000406aaaaa:0;");
    RunFpieeeCase(ExePath, "sqrtpsdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtpsdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:400000003fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtpsdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:5:1:9:1:1:0:40000000:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtpsdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:5:1:9:1:1:0:40000000:0:0:0:0:10:0:400000003fb504f4:0;");
    RunFpieeeCase(ExePath, "sqrtpsdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtpsdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:400000003fb504f3:0;");
    RunFpieeeCase(ExePath, "addpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "addpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bff4ccccccccccce:0;");
    RunFpieeeCase(ExePath, "addpddirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "addpddirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "addpddirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "addpddirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "subpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "subpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bfecccccccccccce:0;");
    RunFpieeeCase(ExePath, "subpddirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subpddirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bfeccccccccccccd:0;");
    RunFpieeeCase(ExePath, "subpddirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subpddirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bfeccccccccccccd:0;");
    RunFpieeeCase(ExePath, "mulpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:1:bff199999999999a:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "mulpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:1:bff199999999999a:0:0:0:0:15:0:bff35c28f5c28f5e:0;");
    RunFpieeeCase(ExePath, "mulpddirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "mulpddirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:bff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "mulpddirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "mulpddirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:bff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "divpddirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:1:bff199999999999a:0:0:0:1:11:3:0:1;");
    RunFpieeeCase(ExePath, "divpddirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:1:bff199999999999a:0:0:0:1:11:3:c00d555555555557:0;");
    RunFpieeeCase(ExePath, "divpddirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divpddirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:c00d555555555556:0;");
    RunFpieeeCase(ExePath, "divpddirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divpddirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:c00d555555555556:0;");
    RunFpieeeCase(ExePath, "addpsdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addpsdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:c0000000bfa66667:0;");
    RunFpieeeCase(ExePath, "addpsdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addpsdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:c0000000bfa66666:0;");
    RunFpieeeCase(ExePath, "addpsdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "addpsdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:c0000000bfa66666:0;");
    RunFpieeeCase(ExePath, "subpsdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "subpsdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:0:bf8ccccd:0:0:0:1:3:1:bf800000bf666667:0;");
    RunFpieeeCase(ExePath, "subpsdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subpsdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:bf800000bf666666:0;");
    RunFpieeeCase(ExePath, "subpsdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:0:1;");
    RunFpieeeCase(ExePath, "subpsdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:0:bf8ccccd:0:0:0:0:3:0:bf800000bf666666:0;");
    RunFpieeeCase(ExePath, "mulpsdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:0:bf8ccccd:0:0:0:1:4:1:0:1;");
    RunFpieeeCase(ExePath, "mulpsdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:0:bf8ccccd:0:0:0:1:4:1:bf800000bf9ae149:0;");
    RunFpieeeCase(ExePath, "mulpsdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulpsdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:bf800000bf9ae148:0;");
    RunFpieeeCase(ExePath, "mulpsdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "mulpsdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:0:bf8ccccd:0:0:0:0:4:0:bf800000bf9ae148:0;");
    RunFpieeeCase(ExePath, "divpsdirneginexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:0:bf8ccccd:0:0:0:1:5:1:0:1;");
    RunFpieeeCase(ExePath, "divpsdirneginexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:0:bf8ccccd:0:0:0:1:5:1:bf800000c06aaaab:0;");
    RunFpieeeCase(ExePath, "divpsdirneginexactupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divpsdirneginexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:bf800000c06aaaaa:0;");
    RunFpieeeCase(ExePath, "divpsdirneginexactchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divpsdirneginexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:0:bf8ccccd:0:0:0:0:5:0:bf800000c06aaaaa:0;");
    RunFpieeeCase(ExePath, "sqrtpdlane1invalidrawexecute", "raw:c0000090:0:0:1:1:a0000000100000001800000010000000000000000000f0bf00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000840000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtpdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000000000000f0bf00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000840000000000000000002000000000000000000000000000000:4008000000000000:0;");
    RunFpieeeCase(ExePath, "sqrtssrawinexactexecute", "raw:c000008f:0:0:1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrexreginexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrexreginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtssrexreginexactresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504e3:0;");
    RunFpieeeCase(ExePath, "sqrtssrexreginvalidexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:0:c0000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrexreginvalidresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:c0000000:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "sqrtssrexregsnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:0:7f800001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrexregsnaninvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:7f800001:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "sqrtssrexmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrexmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtssrexmeminexactresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504e3:0;");
    RunFpieeeCase(ExePath, "sqrtssrexmeminvalidexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:0:c0000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrexmeminvalidresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:c0000000:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "sqrtssrexmemsnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:0:7f800001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrexmemsnaninvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:7f800001:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "comissinvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "comissinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "comissqnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100c07f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "ucomissqnaninvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:247:0;");
    RunFpieeeCase(ExePath, "ucomissinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "memcomissinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "comissinvalidcmpfixeqrawresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "comissinvalidcmpfixunrawresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "vcomissinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "comisdinvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "comisdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "comisdqnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f87f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "ucomisdqnaninvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:247:0;");
    RunFpieeeCase(ExePath, "ucomisdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "vucomisdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "memcomisdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "comisdinvalidcmpfixeqrawresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "comisdinvalidcmpfixunrawresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:202:0;");
    RunFpieeeCase(ExePath, "cmppsltinvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmppsltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "cmppsltqnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100c07f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmppslane1ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e000000010000000180000001000000000000040000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:40000000ffffffff:0;");
    RunFpieeeCase(ExePath, "cmppsbothltinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:e000000010000000180000001000000000000040000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:400000003fc00000:0;");
    RunFpieeeCase(ExePath, "cmppseqsnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmppseqqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cmppsunordqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:ffffffffffffffff:0;");
    RunFpieeeCase(ExePath, "memcmppsltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "cmppsltinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff40600000:0;");
    RunFpieeeCase(ExePath, "cmppdltinvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmppdltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:ffffffff3ff80000:0;");
    RunFpieeeCase(ExePath, "cmppdltqnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f87f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmppdlane1ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000000000000040000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:40000000ffffffff:0;");
    RunFpieeeCase(ExePath, "cmppdbothltinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:e00000001000000018000000100000000000000000000040000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:400000003ff80000:0;");
    RunFpieeeCase(ExePath, "cmppdeqsnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmppdeqqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cmppdunordqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:ffffffffffffffff:0;");
    RunFpieeeCase(ExePath, "memcmppdltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:ffffffff3ff80000:0;");
    RunFpieeeCase(ExePath, "vcmpps128ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "vcmppd128ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:ffffffff3ff80000:0;");
    RunFpieeeCase(ExePath, "vcmpps256lane4ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "vcmpps256lane5ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e000000010000000180000001000000000000040000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:40000000ffffffff:0;");
    RunFpieeeCase(ExePath, "vcmppd256lane2ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:ffffffff3ff80000:0;");
    RunFpieeeCase(ExePath, "vcmppd256lane3ltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000000000000040000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:40000000ffffffff:0;");
    RunFpieeeCase(ExePath, "vcmpps128imm10qnaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100c07f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "vcmpps128imm13qnaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100c07f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "vcmpps128imm1fqnaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100c07f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "vcmpps128imm08snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff3fc00000:0;");
    RunFpieeeCase(ExePath, "vcmpps128imm10lane1qnaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e000000010000000180000001000000000000040000000000000000000000000010000000000000000000000000000000100c07f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:40000000ffffffff:0;");
    RunFpieeeCase(ExePath, "vcmppd128imm10qnaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f87f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:ffffffff3ff80000:0;");
    RunFpieeeCase(ExePath, "cmppdltinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:ffffffff40040000:0;");
    RunFpieeeCase(ExePath, "cmpssltinvalidcmpfixunrawresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:1111111100000003:0;");
    RunFpieeeCase(ExePath, "cmpsdltinvalidcmpfixunrawresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000003:0;");
    RunFpieeeCase(ExePath, "cmppsltinvalidcmpfixunrawresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:ffffffff00000003:0;");
    RunFpieeeCase(ExePath, "cmppdltinvalidcmpfixunrawresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:ffffffff3ff80000:0;");
    RunFpieeeCase(ExePath, "addsubpslane0invalidrawexecute", "raw:c0000090:0:0:1:1:40000000100000001c000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addsubpslane1invalidrawexecute", "raw:c0000090:0:0:1:1:20000000100000001c000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addsubpsbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:20000000100000001c000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:7f8000007f800000:0;");
    RunFpieeeCase(ExePath, "memaddsubpslane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:40a000007f800000:0;");
    RunFpieeeCase(ExePath, "addsubpslane0invalidssfixrawresume", "raw:c0000090:0:0:-1:1:40000000100000001c000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:40a0000040600000:0;");
    RunFpieeeCase(ExePath, "addsubpdlane0invalidrawexecute", "raw:c0000090:0:0:1:1:40000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addsubpdlane1invalidrawexecute", "raw:c0000090:0:0:1:1:20000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addsubpdbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:20000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:7ff000007ff00000:0;");
    RunFpieeeCase(ExePath, "memaddsubpdlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:401400007ff00000:0;");
    RunFpieeeCase(ExePath, "addsubpdlane0invalidsdfixrawresume", "raw:c0000090:0:0:-1:1:40000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:4014000040040000:0;");

    RunFpieeeCase(ExePath, "haddpslane0invalidrawexecute", "raw:c0000090:0:0:1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "haddpslane1invalidrawexecute", "raw:c0000090:0:0:1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "haddpsbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff00000000000000000000000001000000000000000000000000000000000080ff00000000000000000000000000000000000000000000000000000000:ff8000007f800000:0;");
    RunFpieeeCase(ExePath, "memhaddpslane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:400000007f800000:0;");
    RunFpieeeCase(ExePath, "haddpslane0invalidssfixrawresume", "raw:c0000090:0:0:-1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:4000000040600000:0;");
    RunFpieeeCase(ExePath, "haddpdlane0invalidrawexecute", "raw:c0000090:0:0:1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "haddpdlane1invalidrawexecute", "raw:c0000090:0:0:1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "haddpdbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f0ff000000000000000002000000000000000000000000000000:fff000007ff00000:0;");
    RunFpieeeCase(ExePath, "memhaddpdlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:401c00007ff00000:0;");
    RunFpieeeCase(ExePath, "haddpdlane0invalidsdfixrawresume", "raw:c0000090:0:0:-1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:401c000040040000:0;");    RunFpieeeCase(ExePath, "cmpssltinvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "hsubpslane0invalidrawexecute", "raw:c0000090:0:0:1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "hsubpslane1invalidrawexecute", "raw:c0000090:0:0:1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "hsubpsbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:7f8000007f800000:0;");
    RunFpieeeCase(ExePath, "memhsubpslane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:7f800000:0;");
    RunFpieeeCase(ExePath, "hsubpslane0invalidssfixrawresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "hsubpdlane0invalidrawexecute", "raw:c0000090:0:0:1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "hsubpdlane1invalidrawexecute", "raw:c0000090:0:0:1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "hsubpdbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:7ff000007ff00000:0;");
    RunFpieeeCase(ExePath, "memhsubpdlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:bff000007ff00000:0;");
    RunFpieeeCase(ExePath, "hsubpdlane0invalidsdfixrawresume", "raw:c0000090:0:0:-1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:bff0000040040000:0;");
    RunFpieeeCase(ExePath, "addsubpslane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001c000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:7f800000bfc00000:0;");
    RunFpieeeCase(ExePath, "addsubpdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:7ff00000bff80000:0;");
    RunFpieeeCase(ExePath, "haddpslane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:4000000040600000:0;");
    RunFpieeeCase(ExePath, "haddpdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:40000000400c0000:0;");
    RunFpieeeCase(ExePath, "hsubpslane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:40000000bf000000:0;");
    RunFpieeeCase(ExePath, "hsubpdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:40000000bfe00000:0;");
    RunFpieeeCase(ExePath, "addsubpdlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001c00000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:401400007ff00000:0;");
    RunFpieeeCase(ExePath, "haddpdlane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:401c00007ff00000:0;");
    RunFpieeeCase(ExePath, "hsubpslane0invalidrawkeepresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:7f800000:0;");
    RunFpieeeCase(ExePath, "addsubpslane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:400000003f666667:0;");
    RunFpieeeCase(ExePath, "addsubpslane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666700000000:0;");
    RunFpieeeCase(ExePath, "addsubpdlane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:400000003feccccc:0;");
    RunFpieeeCase(ExePath, "addsubpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccc00000000:0;");
    RunFpieeeCase(ExePath, "haddpslane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:400000003fa66667:0;");
    RunFpieeeCase(ExePath, "haddpslane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666740000000:0;");
    RunFpieeeCase(ExePath, "haddpdlane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:400000003ff4cccc:0;");
    RunFpieeeCase(ExePath, "haddpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccc40000000:0;");
    RunFpieeeCase(ExePath, "hsubpslane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f666667:0;");
    RunFpieeeCase(ExePath, "hsubpslane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f66666700000000:0;");
    RunFpieeeCase(ExePath, "hsubpdlane0inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3feccccc:0;");
    RunFpieeeCase(ExePath, "hsubpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3feccccc00000000:0;");
    RunFpieeeCase(ExePath, "haddpslane2inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:400000003fa66667:0;");
    RunFpieeeCase(ExePath, "haddpslane3inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666740000000:0;");
    RunFpieeeCase(ExePath, "hsubpslane2inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f666667:0;");
    RunFpieeeCase(ExePath, "hsubpslane3inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f66666700000000:0;");
    RunFpieeeCase(ExePath, "addsubpslane0overflowrawkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:400000001fffffff:0;");
    RunFpieeeCase(ExePath, "addsubpslane0underflowrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000e00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:4000000060000000:0;");
    RunFpieeeCase(ExePath, "addsubpdlane0overflowrawkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:400000001fffffff:0;");
    RunFpieeeCase(ExePath, "addsubpdlane0underflowrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000e00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:4000000060000000:0;");
    RunFpieeeCase(ExePath, "haddpslane0overflowrawkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:400000001fffffff:0;");
    RunFpieeeCase(ExePath, "haddpslane0underflowrawkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:4000000060000000:0;");
    RunFpieeeCase(ExePath, "haddpdlane0overflowrawkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:400000001fffffff:0;");
    RunFpieeeCase(ExePath, "haddpdlane0underflowrawkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:4000000060000000:0;");
    RunFpieeeCase(ExePath, "hsubpslane0overflowrawkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:1fffffff:0;");
    RunFpieeeCase(ExePath, "hsubpslane0underflowrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:60000000:0;");
    RunFpieeeCase(ExePath, "hsubpdlane0overflowrawkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1fffffff:0;");
    RunFpieeeCase(ExePath, "hsubpdlane0underflowrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:60000000:0;");
    RunFpieeeCase(ExePath, "roundsssnannearestinvalidrawexecute", "raw:c0000090:0:0:1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "roundsssnannearestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:7f800001:0;");
    RunFpieeeCase(ExePath, "roundsssnandowninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:7f800001:0;");
    RunFpieeeCase(ExePath, "roundsssnanupinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:7f800001:0;");
    RunFpieeeCase(ExePath, "roundsssnantruncinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:7f800001:0;");
    RunFpieeeCase(ExePath, "roundsdsnandowninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:7ff0000000000001:0;");
    RunFpieeeCase(ExePath, "vsqrtssinexactrawkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:deadbeef3fb504f3:0;");
    RunFpieeeCase(ExePath, "memvsqrtssinexactrawkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:deadbeef3fb504f3:0;");
    RunFpieeeCase(ExePath, "vsqrtssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000000c00000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:deadbeef3f800000:0;");
    RunFpieeeCase(ExePath, "memvsqrtssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000000c00000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:deadbeef3f800000:0;");
    RunFpieeeCase(ExePath, "vsqrtssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000000c00000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:deadbeef40600000:0;");
    RunFpieeeCase(ExePath, "vsqrtsdinexactrawkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:deadbeef3ff6a09e:0;");
    RunFpieeeCase(ExePath, "memvsqrtsdinexactrawkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:deadbeef3ff6a09e:0;");
    RunFpieeeCase(ExePath, "vsqrtsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:a000000010000000180000001000000000000000000000c00000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:deadbeef3ff00000:0;");
    RunFpieeeCase(ExePath, "memvsqrtsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:a000000010000000180000001000000000000000000000c00000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:deadbeef3ff00000:0;");
    RunFpieeeCase(ExePath, "vsqrtsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:a000000010000000180000001000000000000000000000c00000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:deadbeef40040000:0;");
    RunFpieeeCase(ExePath, "vroundsssnaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:1122334440000000:0;");
    RunFpieeeCase(ExePath, "vroundsdsnaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:1122334440000000:0;");
    RunFpieeeCase(ExePath, "roundpslane0snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:3f8000007f800001:0;");
    RunFpieeeCase(ExePath, "roundpdlane0snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:7ff0000000000001:0;");
    RunFpieeeCase(ExePath, "roundsssnanssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:40600000:0;");
    RunFpieeeCase(ExePath, "roundsdsnansdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "roundpslane0snanssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:3f80000040600000:0;");
    RunFpieeeCase(ExePath, "roundpdlane0snansdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "roundpslane1exactinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:7f8000013f800000:0;");
    RunFpieeeCase(ExePath, "roundpslane2exactinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:3f8000007f800001:0;");
    RunFpieeeCase(ExePath, "roundpslane3exactinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:7f8000013f800000:0;");
    RunFpieeeCase(ExePath, "roundpslane2upinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:400000007f800001:0;");
    RunFpieeeCase(ExePath, "roundpslane1controlupinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:210100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:4000000040400000:0;");
    RunFpieeeCase(ExePath, "roundpdlane1exactinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:7ff0000000000001:0;");
    RunFpieeeCase(ExePath, "roundpdlane0upinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:4000000000000000:0;");
    RunFpieeeCase(ExePath, "vroundps128lane0snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:41a000003f800000:0;");
    RunFpieeeCase(ExePath, "vroundpd128lane0snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "vroundps256lane4snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000a04000000000000000000000000000000000000000000000000000000000:4270000040a00000:0;");
    RunFpieeeCase(ExePath, "vroundps256lane5snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200100001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c04000000000000000000000000000000000000000000000000000000000:40c0000042480000:0;");
    RunFpieeeCase(ExePath, "vroundpd256lane2snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000840000000000000000002000000000000000000000000000000:4008000000000000:0;");
    RunFpieeeCase(ExePath, "vroundpd256lane3snaninvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20010000100000001800000010000000010000000000f07f00000000000000000300000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001040000000000000000002000000000000000000000000000000:4010000000000000:0;");
    RunFpieeeCase(ExePath, "memroundsssnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:9:10:18:10:1:0:7f800001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memroundsssnanssfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:9:10:18:10:1:0:7f800001:0:0:0:0:0:0:40600000:0;");
    RunFpieeeCase(ExePath, "memroundsdsnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:9:10:18:10:1:1:7ff0000000000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memroundsdsnansdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:9:10:18:10:1:1:7ff0000000000001:0:0:0:0:0:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "memroundpslane0snaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:9:10:18:10:1:0:7f800001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memroundpslane0snanssfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:9:10:18:10:1:0:7f800001:0:0:0:0:0:0:4000000040600000:0;");
    RunFpieeeCase(ExePath, "memroundpdlane0snaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:9:10:18:10:1:1:7ff0000000000001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memroundpdlane0snansdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:9:10:18:10:1:1:7ff0000000000001:0:0:0:0:0:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "memroundpdlane0snansdfixcompactinvalidresume", "fp:c0000090:0:0:-1:1:0:0:9:10:18:10:1:1:7ff0000000000001:0:0:0:0:0:0:4000000000000000:0;");
    RunFpieeeCase(ExePath, "rcpsssnaninvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:111111117fc00001:0;");
    RunFpieeeCase(ExePath, "rcpsszeroinvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:111111117f800000:0;");
    RunFpieeeCase(ExePath, "rcpssnegzeroinvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:11111111ff800000:0;");
    RunFpieeeCase(ExePath, "rcppslane0snaninvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:7f8000007fc00001:0;");
    RunFpieeeCase(ExePath, "rcppslane2snaninvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:7f8000007fc00001:0;");
    RunFpieeeCase(ExePath, "rsqrtsssnaninvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:111111117fc00001:0;");
    RunFpieeeCase(ExePath, "rsqrtssneginvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:11111111ffc00000:0;");
    RunFpieeeCase(ExePath, "rsqrtsszeroinvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:111111117f800000:0;");
    RunFpieeeCase(ExePath, "rsqrtssnegzeroinvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:11111111ff800000:0;");
    RunFpieeeCase(ExePath, "rsqrtpslane0neginvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:7f800000ffc00000:0;");
    RunFpieeeCase(ExePath, "rsqrtpslane2neginvalidrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:7f800000ffc00000:0;");
    RunFpieeeCase(ExePath, "cmpssltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:111111113fc00000:0;");
    RunFpieeeCase(ExePath, "cmpssltqnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100c07f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmpsseqsnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmpsseqqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1111111100000000:0;");
    RunFpieeeCase(ExePath, "cmpssunordqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:11111111ffffffff:0;");
    RunFpieeeCase(ExePath, "memcmpssltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:111111113fc00000:0;");
    RunFpieeeCase(ExePath, "cmpssltinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:1111111140600000:0;");
    RunFpieeeCase(ExePath, "cmpsdltinvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmpsdltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "cmpsdltqnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f87f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmpsdeqsnaninvalidrawexecute", "raw:c0000090:0:0:1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "cmpsdeqqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:0;");
    RunFpieeeCase(ExePath, "cmpsdunordqnanrawexecute", "raw:0:0:0:0:0:00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:ffffffffffffffff:0;");
    RunFpieeeCase(ExePath, "memcmpsdltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "cmpsdltinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:e0000000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "vcmpssltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e000000010000000180000001000000000000040000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:1122334440000000:0;");
    RunFpieeeCase(ExePath, "vcmpsdltinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:e00000001000000018000000100000000000000000000040000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:1122334440000000:0;");
    RunFpieeeCase(ExePath, "vminssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:112233443fc00000:0;");
    RunFpieeeCase(ExePath, "vmaxssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:112233443fc00000:0;");
    RunFpieeeCase(ExePath, "memvminssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:112233443fc00000:0;");
    RunFpieeeCase(ExePath, "vminssdestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000040000000000000000000000000010000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:112233447f800001:0;");
    RunFpieeeCase(ExePath, "vminssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vminsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:112233443ff80000:0;");
    RunFpieeeCase(ExePath, "vmaxsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:112233443ff80000:0;");
    RunFpieeeCase(ExePath, "memvminsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:112233443ff80000:0;");
    RunFpieeeCase(ExePath, "vminsddestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:112233447ff00000:0;");
    RunFpieeeCase(ExePath, "vminsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "minssinvalidrawexecute", "raw:c0000090:0:0:1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "minssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:111111113fc00000:0;");
    RunFpieeeCase(ExePath, "maxssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:111111113fc00000:0;");
    RunFpieeeCase(ExePath, "minssdestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000000c03f000000000000000000000000010000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:111111117f800001:0;");
    RunFpieeeCase(ExePath, "memminssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:111111113fc00000:0;");
    RunFpieeeCase(ExePath, "minssinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:1111111140600000:0;");
    RunFpieeeCase(ExePath, "minssinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:1111111100000000:0;");
    RunFpieeeCase(ExePath, "minsdinvalidrawexecute", "raw:c0000090:0:0:1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "minsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "maxsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "minsddestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:7ff0000000000001:0;");
    RunFpieeeCase(ExePath, "memminsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "minsdinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000040600000:0;");
    RunFpieeeCase(ExePath, "minsdinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "minpsinvalidrawexecute", "raw:c0000090:0:0:1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "minpsinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:3f8000003fc00000:0;");
    RunFpieeeCase(ExePath, "maxpsinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:400000003fc00000:0;");
    RunFpieeeCase(ExePath, "minpslane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:0005000010000000180000001000000000000040000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:400000003f800000:0;");
    RunFpieeeCase(ExePath, "minpsdestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000100807f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000100807f00000000000000000000000000000000000000000000000000000000:3f8000007f800001:0;");
    RunFpieeeCase(ExePath, "minpsbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:0005000010000000180000001000000000000040000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000000000000000000000000000000000000:400000003fc00000:0;");
    RunFpieeeCase(ExePath, "memminpsinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:3f8000003fc00000:0;");
    RunFpieeeCase(ExePath, "minpsinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:3f80000040600000:0;");
    RunFpieeeCase(ExePath, "minpsinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:3f80000000000000:0;");
    RunFpieeeCase(ExePath, "minpdinvalidrawexecute", "raw:c0000090:0:0:1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "minpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "maxpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "minpdlane1invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000000000000040000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:3ff0000000000000:0;");
    RunFpieeeCase(ExePath, "minpddestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000010000000000f07f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000010000000000f07f000000000000000002000000000000000000000000000000:7ff0000000000001:0;");
    RunFpieeeCase(ExePath, "minpdbothinvalidrawkeepresume", "raw:c0000090:0:0:-1:2:000500001000000018000000100000000000000000000040000000000000000003000000000000000000000000000000010000000000f07f0000000000000000030000000000000000000000000000000000000000000040000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "memminpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "minpdinvalidssfixrawresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000040600000:0;");
    RunFpieeeCase(ExePath, "minpdinvalidsdfixrawresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:4004000000000000:0;");
    RunFpieeeCase(ExePath, "addssfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:1111111140600000:0;");
    RunFpieeeCase(ExePath, "subssfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:1111111140600000:0;");
    RunFpieeeCase(ExePath, "mulssfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:0:3f8ccccd:0:0:0:0:4:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "divssfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:0:3f8ccccd:0:0:0:0:0:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "sqrtssfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "addssfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:1:10:1c:10:1:0:7f800000:0:0:0:0:0:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "subssfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:2:10:1c:10:1:0:7f800000:0:0:0:0:0:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "mulssfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:3:10:1c:10:1:0:0:0:0:0:0:0:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "divssfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:4:10:18:10:1:0:0:0:0:0:0:0:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "sqrtssfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:c0000000:0:0:0:0:0:0:1111111140600000:0;");
    RunFpieeeCase(ExePath, "addsdfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:4004000000000000:0;");
    RunFpieeeCase(ExePath, "subsdfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:4004000000000000:0;");
    RunFpieeeCase(ExePath, "mulsdfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:4004000000000000:0;");
    RunFpieeeCase(ExePath, "divsdfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "sqrtsdfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "addsdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:1:10:1c:10:1:1:7ff0000000000000:0:0:0:0:0:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "subsdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:2:10:1c:10:1:1:7ff0000000000000:0:0:0:0:0:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "mulsdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:3:10:1c:10:1:1:0:0:0:0:0:0:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "divsdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:4:10:18:10:1:1:0:0:0:0:0:0:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "sqrtsdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:1:c000000000000000:0:0:0:0:0:0:4004000000000000:0;");
    RunFpieeeCase(ExePath, "cvtdfixinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvtdfixtruncinexactresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:1:3ff8000000000000:0:0:0:1:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvtss2sifixinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvttss2sifixinexactresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvtdfixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvtdfixtruncinvalidresume", "fp:c0000090:0:0:-1:1:0:0:42:10:18:10:1:1:7ff8000000000000:0:0:0:0:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvtss2sifixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:8:10:18:10:1:0:7fc00000:0:0:0:0:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvttss2sifixinvalidresume", "fp:c0000090:0:0:-1:1:0:0:42:10:18:10:1:0:7fc00000:0:0:0:0:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvt64fixinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:1:3ff8000000000000:0:0:0:0:1:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvtss2si64fixinexactresume", "fp:c000008f:0:0:-1:1:0:0:8:1:9:1:1:0:3fc00000:0:0:0:0:1:0:92345678:0;");
    RunFpieeeCase(ExePath, "cvttss2si64fixinexactresume", "fp:c000008f:0:0:-1:1:0:0:42:1:9:1:1:0:3fc00000:0:0:0:1:0:0:92345678:0;");
    RunFpieeeCase(ExePath, "x87ctladdinexactexecute", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "x87unmaskaddinexactexecute", "fp:c000008f:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "x87divunmaskzeroexecute", "fp:c000008e:0:0:-1:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addpsinexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:0:1;");
    RunFpieeeCase(ExePath, "addpsrawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpsinexactresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:400000003fa66663:0;");
    RunFpieeeCase(ExePath, "addpsrawinexactresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:400000003fa66663:0;");
    RunFpieeeCase(ExePath, "addpsmemrawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpsmemrawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:404000003fa66667:0;");
    RunFpieeeCase(ExePath, "addpsinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:0:3f8ccccd:0:0:0:1:3:1:400000003fa66667:0;");
    RunFpieeeCase(ExePath, "addpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:400000003fa66667:0;");
    RunFpieeeCase(ExePath, "addpslane1rawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpslane1rawinexactresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666340000000:0;");
    RunFpieeeCase(ExePath, "addpslane1rawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666740000000:0;");
    RunFpieeeCase(ExePath, "addpslane2rawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpslane2rawinexactresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:400000003fa66663:0;");
    RunFpieeeCase(ExePath, "addpslane3rawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpslane3rawinexactresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666340000000:0;");
    RunFpieeeCase(ExePath, "addpsmulti12rawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpsmulti12rawinexactresume", "raw:c000008f:0:0:-1:2:200000000100000009000000010000000000803f0000000000000000000000000100000000000000000000000000000000008030000000000000000000000000010000000000044000000000000000000000803f00000000000000000000000001000000000000000000000000000000:3f8000033fa66663:0;");
    RunFpieeeCase(ExePath, "addpsmulti12rawinexactkeepresume", "raw:c000008f:0:0:-1:2:200000000100000009000000010000000000803f0000000000000000000000000100000000000000000000000000000000008030000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000001000000000000000000000000000000:3f8000003fa66667:0;");
    RunFpieeeCase(ExePath, "addpsmemlane2rawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpsmemlane2rawinexactresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:400000003fa66663:0;");
    RunFpieeeCase(ExePath, "sqrtpslane2rawinexactexecute", "raw:c000008f:0:0:1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtpslane2rawinexactresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:3f8000003fb504e3:0;");
    RunFpieeeCase(ExePath, "subpsrawinexactexecute", "raw:c000008f:0:0:1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f8000003f666667:0;");
    RunFpieeeCase(ExePath, "mulpsrawinexactexecute", "raw:c000008f:0:0:1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:3f8000003f9ae148:0;");
    RunFpieeeCase(ExePath, "addpdinexactrawexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpdinexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "addpdlane1inexactrawexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpdlane1inexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "subpdinexactrawexecute", "raw:c000008f:0:0:1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpdinexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "mulpdinexactrawexecute", "raw:c000008f:0:0:1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpdinexactrawkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "divpdinexactrawexecute", "raw:c000008f:0:0:1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpdinexactrawkeepresume", "raw:c000008f:0:0:-1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:400d555555555556:0;");
    RunFpieeeCase(ExePath, "sqrtssdestinvalidrawexecute", "raw:c0000090:0:0:1:1:a0000000100000001800000010000000000000c00000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtssdestinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000000c00000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:111111113fc00000:0;");
    RunFpieeeCase(ExePath, "mulpsfixotherinvalidrawresume", "raw:c0000090:0:0:-1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:4100000040600000:0;");
    RunFpieeeCase(ExePath, "mulpsfixmulti12invalidrawresume", "raw:c0000090:0:0:-1:2:60000000100000001c000000100000000000008000000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000008000000000000000000000000000000000000000000000000000000000:4060000041000000:0;");
    RunFpieeeCase(ExePath, "sqrtpsinvalidrawexecute", "raw:c0000090:0:0:1:1:a0000000100000001800000010000000000080bf0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtpsinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000080bf0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:400000003fc00000:0;");
    RunFpieeeCase(ExePath, "mulpsunderflowinexactrawexecute", "raw:c0000093:0:0:1:1:60000000020000000b000000030000006042a20d00000000000000000000000001000000000000000000000000000000ffe6db2e0000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpsunderflowinexactrawkeepresume", "raw:c0000093:0:0:-1:1:60000000020000000b000000030000006042a20d00000000000000000000000001000000000000000000000000000000ffe6db2e0000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:410000005d0b6131:0;");
    RunFpieeeCase(ExePath, "divpsunderflowinexactrawexecute", "raw:c0000093:0:0:1:1:80000000020000000b000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpsunderflowinexactrawkeepresume", "raw:c0000093:0:0:-1:1:80000000020000000b000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:3fc000005d0b6131:0;");
    RunFpieeeCase(ExePath, "addpsunderflowrawexecute", "raw:c0000093:0:0:1:1:20000000020000000e00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpsunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000e00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:40c0000060000000:0;");
    RunFpieeeCase(ExePath, "subpsunderflowrawexecute", "raw:c0000093:0:0:1:1:40000000020000000e00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpsunderflowrawkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000e00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:4040000060000000:0;");
    RunFpieeeCase(ExePath, "mulpsovfrawexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpsovfrawkeepresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:410000001fffffff:0;");
    RunFpieeeCase(ExePath, "addpsovfrawexecute", "raw:c0000091:0:0:1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addpsovfrawkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:40c000001fffffff:0;");
    RunFpieeeCase(ExePath, "subpsovfrawexecute", "raw:c0000091:0:0:1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subpsovfrawkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:404000001fffffff:0;");
    RunFpieeeCase(ExePath, "divpsovfrawexecute", "raw:c0000091:0:0:1:1:80000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000003f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpsovfrawkeepresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000003f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:3fc000001fffffff:0;");
    RunFpieeeCase(ExePath, "mulpsmulti12invalidrawexecute", "raw:c0000090:0:0:1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpsmulti12invalidrawkeepresume", "raw:c0000090:0:0:-1:2:60000000100000001c000000100000000000008000000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000008000000000000000000000000000000000000000000000000000000000:41000000:0;");
    RunFpieeeCase(ExePath, "divpsmulti12zeroinexactrawexecute", "raw:c000008e:0:0:1:1:80000000080000000900000008000000cdcc8c3f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpsmulti12zeroinexactrawkeepresume", "raw:c000008e:0:0:-1:2:80000000080000000900000008000000cdcc8cbf000000000000000000000000010000000000000000000000000000000000008000000000000000000000000001000000000000000000000000000000cdcc8cbf00000000000000000000000000000000000000000000000000000000:3f8ccccd3fc00000:0;");
    RunFpieeeCase(ExePath, "mulpsotherinvalidrawexecute", "raw:c0000090:0:0:1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpsotherinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:4100000000000000:0;");
    RunFpieeeCase(ExePath, "divpsotherzeroinexactrawexecute", "raw:c000008e:0:0:1:1:80000000080000000900000008000000cdcc8c3f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpsotherzeroinexactrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000900000008000000cdcc8c3f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000000000000000000000000000000000000:3fc000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "mulpsinvalidrawexecute", "raw:c0000090:0:0:1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulpsinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:3f80000000000000:0;");
    RunFpieeeCase(ExePath, "divpszeroinexactrawexecute", "raw:c000008e:0:0:1:1:80000000080000000900000008000000cdcc8c3f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpszeroinexactrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000900000008000000cdcc8c3f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000000000000000000000000000000000000:3f8000003f8ccccd:0;");
    RunFpieeeCase(ExePath, "divpsrawinexactexecute", "raw:c000008f:0:0:1:1:80000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:80000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:3f800000406aaaaa:0;");
    RunFpieeeCase(ExePath, "sqrtpsrawinexactexecute", "raw:c000008f:0:0:1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:3f8000003fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtssdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtssdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:5:1:9:1:1:0:40000000:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:5:1:9:1:1:0:40000000:0:0:0:0:10:0:111111113fb504f4:0;");
    RunFpieeeCase(ExePath, "sqrtssdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:5:1:9:1:1:0:40000000:0:0:0:1:9:0:111111113fb504f3:0;");
    RunFpieeeCase(ExePath, "sqrtinexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtinexactresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bc3:0;");
    RunFpieeeCase(ExePath, "memsqrtinexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "memsqrtinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtrexreginexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtrexreginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtrexmeminexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtrexmeminexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtbaseinexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtbaseinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtsibinexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtsibinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtdisp8inexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtdisp8inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtdisp32inexactexecute", "fp:c000008f:0:0:1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtdisp32inexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtinvalidexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:1:c000000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtinvalidresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:1:c000000000000000:0:0:0:0:0:0:c000000000000000:0;");
    RunFpieeeCase(ExePath, "sqrtdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:3ff6a09e667f3bcc:0;");
    RunFpieeeCase(ExePath, "sqrtdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:5:1:9:1:1:1:4000000000000000:0:0:0:1:6:0:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "sqrtdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:5:1:9:1:1:1:4000000000000000:0:0:0:0:6:0:3ff6a09e667f3bcc:0;");
    RunFpieeeCase(ExePath, "mulinexactexecute", "fp:c000008f:0:0:1:1:0:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "mulinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "addinexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "addinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "subinexactexecute", "fp:c000008f:0:0:1:1:0:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "divinexactexecute", "fp:c000008f:0:0:1:1:0:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divinexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:400d555555555556:0;");
    RunFpieeeCase(ExePath, "divinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:400d555555555556:0;");
    RunFpieeeCase(ExePath, "divinexactupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:1:11:3:0:1;");
    RunFpieeeCase(ExePath, "divinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:1:11:3:400d555555555557:0;");
    RunFpieeeCase(ExePath, "divinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:1:3ff199999999999a:0:0:0:0:11:0:400d555555555556:0;");
    RunFpieeeCase(ExePath, "divinexactnegdownexecute", "fp:c000008f:0:0:1:1:1:0:4:1:9:1:1:1:bff199999999999a:0:0:0:1:11:3:0:1;");
    RunFpieeeCase(ExePath, "divinexactnegdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:4:1:9:1:1:1:bff199999999999a:0:0:0:1:11:3:c00d555555555557:0;");
    RunFpieeeCase(ExePath, "divinexactnegupexecute", "fp:c000008f:0:0:1:1:2:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divinexactnegupkeepresume", "fp:c000008f:0:0:-1:1:2:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:c00d555555555556:0;");
    RunFpieeeCase(ExePath, "divinexactnegchopexecute", "fp:c000008f:0:0:1:1:3:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:0:1;");
    RunFpieeeCase(ExePath, "divinexactnegchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:4:1:9:1:1:1:bff199999999999a:0:0:0:0:11:0:c00d555555555556:0;");
    RunFpieeeCase(ExePath, "subsamesigninexactexecute", "fp:c000008f:0:0:1:1:0:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "subsamesigninexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "subsamesignneginexactexecute", "fp:c000008f:0:0:1:1:0:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "subsamesignneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bfecccccccccccce:0;");
    RunFpieeeCase(ExePath, "addoppsigninexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "addoppsigninexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "addoppsignneginexactexecute", "fp:c000008f:0:0:1:1:0:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "addoppsignneginexactkeepresume", "fp:c000008f:0:0:-1:1:0:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bfecccccccccccce:0;");
    RunFpieeeCase(ExePath, "mulunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:8:0:0:1;");
    RunFpieeeCase(ExePath, "mulunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:8:0:5f92688b70e62b10:0;");
    RunFpieeeCase(ExePath, "mulunderflowneginexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:8:0:0:1;");
    RunFpieeeCase(ExePath, "mulunderflowneginexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:8:0:df92688b70e62b10:0;");
    RunFpieeeCase(ExePath, "divunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:3:3:0:1;");
    RunFpieeeCase(ExePath, "divunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:3:3:5d7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "divunderflowneginexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:3:3:0:1;");
    RunFpieeeCase(ExePath, "divunderflowneginexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:3:3:dd7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "mulsubnormalunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:2:1:1:1:0:0:0:1:9:3:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormalunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:2:1:1:1:0:0:0:1:9:3:5cc3333333333333:0;");
    RunFpieeeCase(ExePath, "mulsubnormalunderflowneginexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:2:1:1:8000000000000001:0:0:0:1:9:3:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormalunderflowneginexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:2:1:1:8000000000000001:0:0:0:1:9:3:dcc3333333333333:0;");
    RunFpieeeCase(ExePath, "mulsubnormalroundedunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:1:12688b70e62b:0:0:0:1:9:3:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormalroundedunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:1:12688b70e62b:0:0:0:1:9:3:5f86170dbaadcd33:0;");
    RunFpieeeCase(ExePath, "mulsubnormalroundedunderflowneginexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:1:9:3:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormalroundedunderflowneginexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:1:9:3:df86170dbaadcd33:0;");
    RunFpieeeCase(ExePath, "divsubnormalunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:2:1:1:12688b70e62b:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsubnormalunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:2:1:1:12688b70e62b:0:0:0:0:0:0:5f82688b70e62b00:0;");
    RunFpieeeCase(ExePath, "divsubnormalunderflowneginexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:2:1:1:800012688b70e62b:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsubnormalunderflowneginexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:2:1:1:800012688b70e62b:0:0:0:0:0:0:df82688b70e62b00:0;");
    RunFpieeeCase(ExePath, "divsubnormalroundedunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:3:1:1:12688b70e62b:0:0:0:1:5:3:0:1;");
    RunFpieeeCase(ExePath, "divsubnormalroundedunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:3:1:1:12688b70e62b:0:0:0:1:5:3:5f9eae3dbc2a47ab:0;");
    RunFpieeeCase(ExePath, "divsubnormalroundedunderflowneginexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:1:5:3:0:1;");
    RunFpieeeCase(ExePath, "divsubnormalroundedunderflowneginexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:1:5:3:df9eae3dbc2a47ab:0;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactdownexecute", "fp:c0000093:0:0:1:1:1:0:3:2:b:3:1:1:12688b70e62b:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:3:2:b:3:1:1:12688b70e62b:0:0:0:0:9:0:5f86170dbaadcd32:0;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactupexecute", "fp:c0000093:0:0:1:1:2:0:3:2:b:3:1:1:12688b70e62b:0:0:0:1:9:3:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactupkeepresume", "fp:c0000093:0:0:-1:1:2:0:3:2:b:3:1:1:12688b70e62b:0:0:0:1:9:3:5f86170dbaadcd33:0;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactchopexecute", "fp:c0000093:0:0:1:1:3:0:3:2:b:3:1:1:12688b70e62b:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:3:2:b:3:1:1:12688b70e62b:0:0:0:0:9:0:5f86170dbaadcd32:0;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactnegdownexecute", "fp:c0000093:0:0:1:1:1:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:1:9:3:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactnegdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:1:9:3:df86170dbaadcd33:0;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactnegupexecute", "fp:c0000093:0:0:1:1:2:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactnegupkeepresume", "fp:c0000093:0:0:-1:1:2:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:0:9:0:df86170dbaadcd32:0;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactnegchopexecute", "fp:c0000093:0:0:1:1:3:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "mulsubnormaldirunderflowinexactnegchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:3:2:b:3:1:1:800012688b70e62b:0:0:0:0:9:0:df86170dbaadcd32:0;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactdownexecute", "fp:c0000093:0:0:1:1:1:0:4:2:b:3:1:1:12688b70e62b:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:4:2:b:3:1:1:12688b70e62b:0:0:0:0:5:0:5f9eae3dbc2a47aa:0;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactupexecute", "fp:c0000093:0:0:1:1:2:0:4:2:b:3:1:1:12688b70e62b:0:0:0:1:5:3:0:1;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactupkeepresume", "fp:c0000093:0:0:-1:1:2:0:4:2:b:3:1:1:12688b70e62b:0:0:0:1:5:3:5f9eae3dbc2a47ab:0;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactchopexecute", "fp:c0000093:0:0:1:1:3:0:4:2:b:3:1:1:12688b70e62b:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:4:2:b:3:1:1:12688b70e62b:0:0:0:0:5:0:5f9eae3dbc2a47aa:0;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactnegdownexecute", "fp:c0000093:0:0:1:1:1:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:1:5:3:0:1;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactnegdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:1:5:3:df9eae3dbc2a47ab:0;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactnegupexecute", "fp:c0000093:0:0:1:1:2:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactnegupkeepresume", "fp:c0000093:0:0:-1:1:2:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:0:5:0:df9eae3dbc2a47aa:0;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactnegchopexecute", "fp:c0000093:0:0:1:1:3:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:0:5:0:0:1;");
    RunFpieeeCase(ExePath, "divsubnormaldirunderflowinexactnegchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:4:2:b:3:1:1:800012688b70e62b:0:0:0:0:5:0:df9eae3dbc2a47aa:0;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactdownexecute", "fp:c0000093:0:0:1:1:1:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:8:0:0:1;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:8:0:5f92688b70e62b10:0;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactupexecute", "fp:c0000093:0:0:1:1:2:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:8:3:0:1;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactupkeepresume", "fp:c0000093:0:0:-1:1:2:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:8:3:5f92688b70e62b11:0;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactchopexecute", "fp:c0000093:0:0:1:1:3:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:8:0:0:1;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:3:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:8:0:5f92688b70e62b10:0;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactnegdownexecute", "fp:c0000093:0:0:1:1:1:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:8:3:0:1;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactnegdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:8:3:df92688b70e62b11:0;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactnegupexecute", "fp:c0000093:0:0:1:1:2:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:8:0:0:1;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactnegupkeepresume", "fp:c0000093:0:0:-1:1:2:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:8:0:df92688b70e62b10:0;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactnegchopexecute", "fp:c0000093:0:0:1:1:3:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:8:0:0:1;");
    RunFpieeeCase(ExePath, "muldirunderflowinexactnegchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:3:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:8:0:df92688b70e62b10:0;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactdownexecute", "fp:c0000093:0:0:1:1:1:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:3:3:0:1;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:3:3:5d7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactupexecute", "fp:c0000093:0:0:1:1:2:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactupkeepresume", "fp:c0000093:0:0:-1:1:2:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:0:4:0:5d7fa01712e8f048:0;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactchopexecute", "fp:c0000093:0:0:1:1:3:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:3:3:0:1;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:4:2:b:3:1:1:1a56e1fc2f8f359:0:0:0:1:3:3:5d7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactnegdownexecute", "fp:c0000093:0:0:1:1:1:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:4:0:0:1;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactnegdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:0:4:0:dd7fa01712e8f048:0;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactnegupexecute", "fp:c0000093:0:0:1:1:2:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:3:3:0:1;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactnegupkeepresume", "fp:c0000093:0:0:-1:1:2:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:3:3:dd7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactnegchopexecute", "fp:c0000093:0:0:1:1:3:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:3:3:0:1;");
    RunFpieeeCase(ExePath, "divdirunderflowinexactnegchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:4:2:b:3:1:1:81a56e1fc2f8f359:0:0:0:1:3:3:dd7fa01712e8f047:0;");
    RunFpieeeCase(ExePath, "muldirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "muldirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "muldirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "muldirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:0:15:0:3ff35c28f5c28f5e:0;");
    RunFpieeeCase(ExePath, "muldirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "muldirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:1:3ff199999999999a:0:0:0:1:14:3:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "muldirinexactnegdownexecute", "fp:c000008f:0:0:1:1:1:0:3:1:9:1:1:1:bff199999999999a:0:0:0:0:15:0:0:1;");
    RunFpieeeCase(ExePath, "muldirinexactnegdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:3:1:9:1:1:1:bff199999999999a:0:0:0:0:15:0:bff35c28f5c28f5e:0;");
    RunFpieeeCase(ExePath, "muldirinexactnegupexecute", "fp:c000008f:0:0:1:1:2:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "muldirinexactnegupkeepresume", "fp:c000008f:0:0:-1:1:2:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:bff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "muldirinexactnegchopexecute", "fp:c000008f:0:0:1:1:3:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:0:1;");
    RunFpieeeCase(ExePath, "muldirinexactnegchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:3:1:9:1:1:1:bff199999999999a:0:0:0:1:14:3:bff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "adddirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "adddirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3feccccccccccccd:0;");
    RunFpieeeCase(ExePath, "adddirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "adddirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "adddirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "adddirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3feccccccccccccd:0;");
    RunFpieeeCase(ExePath, "adddirinexactnegdownexecute", "fp:c000008f:0:0:1:1:1:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "adddirinexactnegdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:1:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bfecccccccccccce:0;");
    RunFpieeeCase(ExePath, "adddirinexactnegupexecute", "fp:c000008f:0:0:1:1:2:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "adddirinexactnegupkeepresume", "fp:c000008f:0:0:-1:1:2:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bfeccccccccccccd:0;");
    RunFpieeeCase(ExePath, "adddirinexactnegchopexecute", "fp:c000008f:0:0:1:1:3:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "adddirinexactnegchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:1:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bfeccccccccccccd:0;");
    RunFpieeeCase(ExePath, "subdirinexactdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subdirinexactdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3feccccccccccccd:0;");
    RunFpieeeCase(ExePath, "subdirinexactupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "subdirinexactupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:0:7:0:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "subdirinexactchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subdirinexactchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:1:3ff199999999999a:0:0:0:1:6:3:3feccccccccccccd:0;");
    RunFpieeeCase(ExePath, "subdirinexactnegdownexecute", "fp:c000008f:0:0:1:1:1:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:0:1;");
    RunFpieeeCase(ExePath, "subdirinexactnegdownkeepresume", "fp:c000008f:0:0:-1:1:1:0:2:1:9:1:1:1:bff199999999999a:0:0:0:0:7:0:bfecccccccccccce:0;");
    RunFpieeeCase(ExePath, "subdirinexactnegupexecute", "fp:c000008f:0:0:1:1:2:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subdirinexactnegupkeepresume", "fp:c000008f:0:0:-1:1:2:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bfeccccccccccccd:0;");
    RunFpieeeCase(ExePath, "subdirinexactnegchopexecute", "fp:c000008f:0:0:1:1:3:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:0:1;");
    RunFpieeeCase(ExePath, "subdirinexactnegchopkeepresume", "fp:c000008f:0:0:-1:1:3:0:2:1:9:1:1:1:bff199999999999a:0:0:0:1:6:3:bfeccccccccccccd:0;");
    RunFpieeeCase(ExePath, "mulexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "mulmemexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulmemresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "mulbaseexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulbaseresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "mulsibexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulsibresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "muldisp8execute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "muldisp8resume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "muldisp32execute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "muldisp32resume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "mulrexregexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulrexregresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "mulrexmemexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulrexmemresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "mulroundexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:0:1;");
    RunFpieeeCase(ExePath, "mulroundresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:1ff1999999999983:0;");
    RunFpieeeCase(ExePath, "mulroundmemexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:0:1;");
    RunFpieeeCase(ExePath, "mulroundmemresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:1ff1999999999983:0;");
    RunFpieeeCase(ExePath, "mulnegexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:ffefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulnegresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:ffefffffffffffff:0:0:0:1:15:3:9fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "mulnegmemexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:1:ffefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "mulnegmemresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:1:ffefffffffffffff:0:0:0:1:15:3:9fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "muldownexecute", "fp:c0000091:0:0:1:1:1:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:0:1;");
    RunFpieeeCase(ExePath, "muldownresume", "fp:c0000091:0:0:-1:1:1:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:1ff1999999999983:0;");
    RunFpieeeCase(ExePath, "mulupexecute", "fp:c0000091:0:0:1:1:2:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:0:13:0:0:1;");
    RunFpieeeCase(ExePath, "mulupresume", "fp:c0000091:0:0:-1:1:2:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:0:13:0:1ff1999999999983:0;");
    RunFpieeeCase(ExePath, "mulchopexecute", "fp:c0000091:0:0:1:1:3:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:0:1;");
    RunFpieeeCase(ExePath, "mulchopresume", "fp:c0000091:0:0:-1:1:3:0:3:4:c:5:1:1:7fefffffffffffff:0:0:0:1:12:3:1ff1999999999983:0;");
    RunFpieeeCase(ExePath, "mulnegdownexecute", "fp:c0000091:0:0:1:1:1:0:3:4:c:5:1:1:ffefffffffffffff:0:0:0:0:13:0:0:1;");
    RunFpieeeCase(ExePath, "mulnegdownresume", "fp:c0000091:0:0:-1:1:1:0:3:4:c:5:1:1:ffefffffffffffff:0:0:0:0:13:0:9ff1999999999983:0;");
    RunFpieeeCase(ExePath, "mulnegupexecute", "fp:c0000091:0:0:1:1:2:0:3:4:c:5:1:1:ffefffffffffffff:0:0:0:1:12:3:0:1;");
    RunFpieeeCase(ExePath, "mulnegupresume", "fp:c0000091:0:0:-1:1:2:0:3:4:c:5:1:1:ffefffffffffffff:0:0:0:1:12:3:9ff1999999999983:0;");
    RunFpieeeCase(ExePath, "mulnegchopexecute", "fp:c0000091:0:0:1:1:3:0:3:4:c:5:1:1:ffefffffffffffff:0:0:0:1:12:3:0:1;");
    RunFpieeeCase(ExePath, "mulnegchopresume", "fp:c0000091:0:0:-1:1:3:0:3:4:c:5:1:1:ffefffffffffffff:0:0:0:1:12:3:9ff1999999999983:0;");
    RunFpieeeCase(ExePath, "addexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "addresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "addmemexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "addmemresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "addtieexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addtieresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addtiememexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addtiememresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addroundexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "addroundresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addroundmemexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "addroundmemresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "adddownexecute", "fp:c0000091:0:0:1:1:1:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "adddownresume", "fp:c0000091:0:0:-1:1:1:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addupexecute", "fp:c0000091:0:0:1:1:2:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "addupresume", "fp:c0000091:0:0:-1:1:2:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addchopexecute", "fp:c0000091:0:0:1:1:3:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addchopresume", "fp:c0000091:0:0:-1:1:3:0:1:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addnegdownexecute", "fp:c0000091:0:0:1:1:1:0:1:4:c:5:1:1:ffefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "addnegdownresume", "fp:c0000091:0:0:-1:1:1:0:1:4:c:5:1:1:ffefffffffffffff:0:0:0:1:0:3:9ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addnegupexecute", "fp:c0000091:0:0:1:1:2:0:1:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addnegupresume", "fp:c0000091:0:0:-1:1:2:0:1:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:9ff0000000000003:0;");
    RunFpieeeCase(ExePath, "addnegchopexecute", "fp:c0000091:0:0:1:1:3:0:1:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addnegchopresume", "fp:c0000091:0:0:-1:1:3:0:1:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:9ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "subresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "submemexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "submemresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "subtieexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subtieresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subtiememexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subtiememresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:4:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subroundexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "subroundresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subroundmemexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "subroundmemresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subdownexecute", "fp:c0000091:0:0:1:1:1:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subdownresume", "fp:c0000091:0:0:-1:1:1:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subupexecute", "fp:c0000091:0:0:1:1:2:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "subupresume", "fp:c0000091:0:0:-1:1:2:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:1:0:3:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subchopexecute", "fp:c0000091:0:0:1:1:3:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subchopresume", "fp:c0000091:0:0:-1:1:3:0:2:4:c:5:1:1:7fefffffffffffff:0:0:0:0:0:0:1ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subnegdownexecute", "fp:c0000091:0:0:1:1:1:0:2:4:c:5:1:1:ffefffffffffffff:0:0:0:1:0:3:0:1;");
    RunFpieeeCase(ExePath, "subnegdownresume", "fp:c0000091:0:0:-1:1:1:0:2:4:c:5:1:1:ffefffffffffffff:0:0:0:1:0:3:9ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subnegupexecute", "fp:c0000091:0:0:1:1:2:0:2:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subnegupresume", "fp:c0000091:0:0:-1:1:2:0:2:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:9ff0000000000003:0;");
    RunFpieeeCase(ExePath, "subnegchopexecute", "fp:c0000091:0:0:1:1:3:0:2:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subnegchopresume", "fp:c0000091:0:0:-1:1:3:0:2:4:c:5:1:1:ffefffffffffffff:0:0:0:0:0:0:9ff0000000000003:0;");
    RunFpieeeCase(ExePath, "mulinvalidexecute", "fp:c0000090:0:0:1:1:0:0:3:10:1c:10:1:1:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "mulinvalidresume", "fp:c0000090:0:0:-1:1:0:0:3:10:1c:10:1:1:0:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "addinvalidexecute", "fp:c0000090:0:0:1:1:0:0:1:10:1c:10:1:1:7ff0000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addinvalidresume", "fp:c0000090:0:0:-1:1:0:0:1:10:1c:10:1:1:7ff0000000000000:0:0:0:0:0:0:7ff0000000000000:0;");
    RunFpieeeCase(ExePath, "subinvalidexecute", "fp:c0000090:0:0:1:1:0:0:2:10:1c:10:1:1:7ff0000000000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subinvalidresume", "fp:c0000090:0:0:-1:1:0:0:2:10:1c:10:1:1:7ff0000000000000:0:0:0:0:0:0:7ff0000000000000:0;");
    RunFpieeeCase(ExePath, "divinvalidexecute", "fp:c0000090:0:0:1:1:0:0:4:10:18:10:1:1:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divinvalidresume", "fp:c0000090:0:0:-1:1:0:0:4:10:18:10:1:1:0:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "divinvalidmemexecute", "fp:c0000090:0:0:1:1:0:0:4:10:18:10:1:1:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divinvalidmemresume", "fp:c0000090:0:0:-1:1:0:0:4:10:18:10:1:1:0:0:0:0:0:0:0:0:0;");
    RunFpieeeCase(ExePath, "addssunderflowexecute", "fp:c0000093:0:0:1:1:0:0:1:2:e:2:1:0:200000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssunderflowkeepresume", "fp:c0000093:0:0:-1:1:0:0:1:2:e:2:1:0:200000:0:0:0:0:0:0:1111111160000000:0;");
    RunFpieeeCase(ExePath, "addssunderflownegexecute", "fp:c0000093:0:0:1:1:0:0:1:2:e:2:1:0:80200000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssunderflownegkeepresume", "fp:c0000093:0:0:-1:1:0:0:1:2:e:2:1:0:80200000:0:0:0:0:0:0:11111111e0000000:0;");
    RunFpieeeCase(ExePath, "subssunderflowexecute", "fp:c0000093:0:0:1:1:0:0:2:2:e:2:1:0:200000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssunderflowkeepresume", "fp:c0000093:0:0:-1:1:0:0:2:2:e:2:1:0:200000:0:0:0:0:0:0:1111111160000000:0;");
    RunFpieeeCase(ExePath, "subssunderflownegexecute", "fp:c0000093:0:0:1:1:0:0:2:2:e:2:1:0:80200000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssunderflownegkeepresume", "fp:c0000093:0:0:-1:1:0:0:2:2:e:2:1:0:80200000:0:0:0:0:0:0:11111111e0000000:0;");
    RunFpieeeCase(ExePath, "addssunderflowcancelexecute", "fp:c0000093:0:0:1:1:0:0:1:2:e:2:1:0:400000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssunderflowcancelkeepresume", "fp:c0000093:0:0:-1:1:0:0:1:2:e:2:1:0:400000:0:0:0:0:0:0:111111115fc00000:0;");
    RunFpieeeCase(ExePath, "addssunderflowcancelnegexecute", "fp:c0000093:0:0:1:1:0:0:1:2:e:2:1:0:80400000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssunderflowcancelnegkeepresume", "fp:c0000093:0:0:-1:1:0:0:1:2:e:2:1:0:80400000:0:0:0:0:0:0:11111111dfc00000:0;");
    RunFpieeeCase(ExePath, "subssunderflowcancelexecute", "fp:c0000093:0:0:1:1:0:0:2:2:e:2:1:0:400000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssunderflowcancelkeepresume", "fp:c0000093:0:0:-1:1:0:0:2:2:e:2:1:0:400000:0:0:0:0:0:0:111111115fc00000:0;");
    RunFpieeeCase(ExePath, "subssunderflowcancelnegexecute", "fp:c0000093:0:0:1:1:0:0:2:2:e:2:1:0:80400000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssunderflowcancelnegkeepresume", "fp:c0000093:0:0:-1:1:0:0:2:2:e:2:1:0:80400000:0:0:0:0:0:0:11111111dfc00000:0;");
    RunFpieeeCase(ExePath, "mulssdirovfdownexecute", "fp:c0000091:0:0:1:1:1:0:3:4:c:5:1:0:7f7fffff:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirovfdownkeepresume", "fp:c0000091:0:0:-1:1:1:0:3:4:c:5:1:0:7f7fffff:0:0:0:0:6:0:111111111f8ccccc:0;");
    RunFpieeeCase(ExePath, "mulssdirovfdownnegexecute", "fp:c0000091:0:0:1:1:1:0:3:4:c:5:1:0:ff7fffff:0:0:0:1:6:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirovfdownnegkeepresume", "fp:c0000091:0:0:-1:1:1:0:3:4:c:5:1:0:ff7fffff:0:0:0:1:6:1:111111119f8ccccd:0;");
    RunFpieeeCase(ExePath, "mulssdirovfupexecute", "fp:c0000091:0:0:1:1:2:0:3:4:c:5:1:0:7f7fffff:0:0:0:1:6:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirovfupkeepresume", "fp:c0000091:0:0:-1:1:2:0:3:4:c:5:1:0:7f7fffff:0:0:0:1:6:1:111111111f8ccccd:0;");
    RunFpieeeCase(ExePath, "mulssdirovfupnegexecute", "fp:c0000091:0:0:1:1:2:0:3:4:c:5:1:0:ff7fffff:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirovfupnegkeepresume", "fp:c0000091:0:0:-1:1:2:0:3:4:c:5:1:0:ff7fffff:0:0:0:0:6:0:111111119f8ccccc:0;");
    RunFpieeeCase(ExePath, "mulssdirovfchopexecute", "fp:c0000091:0:0:1:1:3:0:3:4:c:5:1:0:7f7fffff:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirovfchopkeepresume", "fp:c0000091:0:0:-1:1:3:0:3:4:c:5:1:0:7f7fffff:0:0:0:0:6:0:111111111f8ccccc:0;");
    RunFpieeeCase(ExePath, "mulssdirovfchopnegexecute", "fp:c0000091:0:0:1:1:3:0:3:4:c:5:1:0:ff7fffff:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirovfchopnegkeepresume", "fp:c0000091:0:0:-1:1:3:0:3:4:c:5:1:0:ff7fffff:0:0:0:0:6:0:111111119f8ccccc:0;");
    RunFpieeeCase(ExePath, "divssdirovfdownexecute", "fp:c0000091:0:0:1:1:1:0:4:4:c:5:1:0:7f7fffff:0:0:0:1:9:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirovfdownkeepresume", "fp:c0000091:0:0:-1:1:1:0:4:4:c:5:1:0:7f7fffff:0:0:0:1:9:1:111111111fd55553:0;");
    RunFpieeeCase(ExePath, "divssdirovfdownnegexecute", "fp:c0000091:0:0:1:1:1:0:4:4:c:5:1:0:ff7fffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirovfdownnegkeepresume", "fp:c0000091:0:0:-1:1:1:0:4:4:c:5:1:0:ff7fffff:0:0:0:0:10:0:111111119fd55554:0;");
    RunFpieeeCase(ExePath, "divssdirovfupexecute", "fp:c0000091:0:0:1:1:2:0:4:4:c:5:1:0:7f7fffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirovfupkeepresume", "fp:c0000091:0:0:-1:1:2:0:4:4:c:5:1:0:7f7fffff:0:0:0:0:10:0:111111111fd55554:0;");
    RunFpieeeCase(ExePath, "divssdirovfupnegexecute", "fp:c0000091:0:0:1:1:2:0:4:4:c:5:1:0:ff7fffff:0:0:0:1:9:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirovfupnegkeepresume", "fp:c0000091:0:0:-1:1:2:0:4:4:c:5:1:0:ff7fffff:0:0:0:1:9:1:111111119fd55553:0;");
    RunFpieeeCase(ExePath, "divssdirovfchopexecute", "fp:c0000091:0:0:1:1:3:0:4:4:c:5:1:0:7f7fffff:0:0:0:1:9:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirovfchopkeepresume", "fp:c0000091:0:0:-1:1:3:0:4:4:c:5:1:0:7f7fffff:0:0:0:1:9:1:111111111fd55553:0;");
    RunFpieeeCase(ExePath, "divssdirovfchopnegexecute", "fp:c0000091:0:0:1:1:3:0:4:4:c:5:1:0:ff7fffff:0:0:0:1:9:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirovfchopnegkeepresume", "fp:c0000091:0:0:-1:1:3:0:4:4:c:5:1:0:ff7fffff:0:0:0:1:9:1:111111119fd55553:0;");
    RunFpieeeCase(ExePath, "addssdirovfdownexecute", "fp:c0000091:0:0:1:1:1:0:1:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirovfdownkeepresume", "fp:c0000091:0:0:-1:1:1:0:1:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:111111111f800000:0;");
    RunFpieeeCase(ExePath, "addssdirovfdownnegexecute", "fp:c0000091:0:0:1:1:1:0:1:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "addssdirovfdownnegkeepresume", "fp:c0000091:0:0:-1:1:1:0:1:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:111111119f800001:0;");
    RunFpieeeCase(ExePath, "addssdirovfupexecute", "fp:c0000091:0:0:1:1:2:0:1:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "addssdirovfupkeepresume", "fp:c0000091:0:0:-1:1:2:0:1:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:111111111f800001:0;");
    RunFpieeeCase(ExePath, "addssdirovfupnegexecute", "fp:c0000091:0:0:1:1:2:0:1:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirovfupnegkeepresume", "fp:c0000091:0:0:-1:1:2:0:1:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:111111119f800000:0;");
    RunFpieeeCase(ExePath, "addssdirovfchopexecute", "fp:c0000091:0:0:1:1:3:0:1:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirovfchopkeepresume", "fp:c0000091:0:0:-1:1:3:0:1:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:111111111f800000:0;");
    RunFpieeeCase(ExePath, "addssdirovfchopnegexecute", "fp:c0000091:0:0:1:1:3:0:1:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssdirovfchopnegkeepresume", "fp:c0000091:0:0:-1:1:3:0:1:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:111111119f800000:0;");
    RunFpieeeCase(ExePath, "subssdirovfdownexecute", "fp:c0000091:0:0:1:1:1:0:2:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirovfdownkeepresume", "fp:c0000091:0:0:-1:1:1:0:2:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:111111111f800000:0;");
    RunFpieeeCase(ExePath, "subssdirovfdownnegexecute", "fp:c0000091:0:0:1:1:1:0:2:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "subssdirovfdownnegkeepresume", "fp:c0000091:0:0:-1:1:1:0:2:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:111111119f800001:0;");
    RunFpieeeCase(ExePath, "subssdirovfupexecute", "fp:c0000091:0:0:1:1:2:0:2:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "subssdirovfupkeepresume", "fp:c0000091:0:0:-1:1:2:0:2:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:111111111f800001:0;");
    RunFpieeeCase(ExePath, "subssdirovfupnegexecute", "fp:c0000091:0:0:1:1:2:0:2:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirovfupnegkeepresume", "fp:c0000091:0:0:-1:1:2:0:2:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:111111119f800000:0;");
    RunFpieeeCase(ExePath, "subssdirovfchopexecute", "fp:c0000091:0:0:1:1:3:0:2:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirovfchopkeepresume", "fp:c0000091:0:0:-1:1:3:0:2:4:c:5:1:0:7f7fffff:0:0:0:0:0:0:111111111f800000:0;");
    RunFpieeeCase(ExePath, "subssdirovfchopnegexecute", "fp:c0000091:0:0:1:1:3:0:2:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssdirovfchopnegkeepresume", "fp:c0000091:0:0:-1:1:3:0:2:4:c:5:1:0:ff7fffff:0:0:0:0:0:0:111111119f800000:0;");
    RunFpieeeCase(ExePath, "mulssroundovfexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:5:1:0:7f7fffff:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "mulssroundovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:5:1:0:7f7fffff:0:0:0:0:6:0:111111111f8ccccc:0;");
    RunFpieeeCase(ExePath, "mulssroundovfnegexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:5:1:0:ff7fffff:0:0:0:0:6:0:0:1;");
    RunFpieeeCase(ExePath, "mulssroundovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:5:1:0:ff7fffff:0:0:0:0:6:0:111111119f8ccccc:0;");
    RunFpieeeCase(ExePath, "divssroundovfexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:5:1:0:7f7fffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divssroundovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:5:1:0:7f7fffff:0:0:0:0:10:0:111111111fd55554:0;");
    RunFpieeeCase(ExePath, "divssroundovfnegexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:5:1:0:ff7fffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divssroundovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:5:1:0:ff7fffff:0:0:0:0:10:0:111111119fd55554:0;");
    RunFpieeeCase(ExePath, "addssroundovfexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "addssroundovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:111111111f800001:0;");
    RunFpieeeCase(ExePath, "addssroundovfnegexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "addssroundovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:111111119f800001:0;");
    RunFpieeeCase(ExePath, "subssroundovfexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "subssroundovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:5:1:0:7f7fffff:0:0:0:1:0:1:111111111f800001:0;");
    RunFpieeeCase(ExePath, "subssroundovfnegexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:0:1;");
    RunFpieeeCase(ExePath, "subssroundovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:5:1:0:ff7fffff:0:0:0:1:0:1:111111119f800001:0;");
    RunFpieeeCase(ExePath, "mulssrawroundovfexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssovfexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "mulssovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:111111111fffffff:0;");
    RunFpieeeCase(ExePath, "mulssovfnegexecute", "fp:c0000091:0:0:1:1:0:0:3:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "mulssovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:3:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:111111119fffffff:0;");
    RunFpieeeCase(ExePath, "divssovfexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "divssovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:111111111fffffff:0;");
    RunFpieeeCase(ExePath, "divssovfnegexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "divssovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:111111119fffffff:0;");
    RunFpieeeCase(ExePath, "addssovfexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "addssovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:111111111fffffff:0;");
    RunFpieeeCase(ExePath, "addssovfnegexecute", "fp:c0000091:0:0:1:1:0:0:1:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "addssovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:1:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:111111119fffffff:0;");
    RunFpieeeCase(ExePath, "subssovfexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "subssovfkeepresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:4:1:0:7f7fffff:0:0:0:1:15:1:111111111fffffff:0;");
    RunFpieeeCase(ExePath, "subssovfnegexecute", "fp:c0000091:0:0:1:1:0:0:2:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:0:1;");
    RunFpieeeCase(ExePath, "subssovfnegkeepresume", "fp:c0000091:0:0:-1:1:0:0:2:4:c:4:1:0:ff7fffff:0:0:0:1:15:1:111111119fffffff:0;");
    RunFpieeeCase(ExePath, "mulssrawovfexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactdownexecute", "fp:c0000093:0:0:1:1:1:0:3:2:b:3:1:0:da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:3:2:b:3:1:0:da24260:0:0:0:1:8:1:111111115d0b6131:0;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactdownnegexecute", "fp:c0000093:0:0:1:1:1:0:3:2:b:3:1:0:8da24260:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactdownnegkeepresume", "fp:c0000093:0:0:-1:1:1:0:3:2:b:3:1:0:8da24260:0:0:0:0:9:0:11111111dd0b6132:0;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactupexecute", "fp:c0000093:0:0:1:1:2:0:3:2:b:3:1:0:da24260:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactupkeepresume", "fp:c0000093:0:0:-1:1:2:0:3:2:b:3:1:0:da24260:0:0:0:0:9:0:111111115d0b6132:0;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactupnegexecute", "fp:c0000093:0:0:1:1:2:0:3:2:b:3:1:0:8da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactupnegkeepresume", "fp:c0000093:0:0:-1:1:2:0:3:2:b:3:1:0:8da24260:0:0:0:1:8:1:11111111dd0b6131:0;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactchopexecute", "fp:c0000093:0:0:1:1:3:0:3:2:b:3:1:0:da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:3:2:b:3:1:0:da24260:0:0:0:1:8:1:111111115d0b6131:0;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactchopnegexecute", "fp:c0000093:0:0:1:1:3:0:3:2:b:3:1:0:8da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "mulssdirunderflowinexactchopnegkeepresume", "fp:c0000093:0:0:-1:1:3:0:3:2:b:3:1:0:8da24260:0:0:0:1:8:1:11111111dd0b6131:0;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactdownexecute", "fp:c0000093:0:0:1:1:1:0:4:2:b:3:1:0:da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactdownkeepresume", "fp:c0000093:0:0:-1:1:1:0:4:2:b:3:1:0:da24260:0:0:0:1:8:1:111111115d0b6131:0;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactdownnegexecute", "fp:c0000093:0:0:1:1:1:0:4:2:b:3:1:0:8da24260:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactdownnegkeepresume", "fp:c0000093:0:0:-1:1:1:0:4:2:b:3:1:0:8da24260:0:0:0:0:9:0:11111111dd0b6132:0;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactupexecute", "fp:c0000093:0:0:1:1:2:0:4:2:b:3:1:0:da24260:0:0:0:0:9:0:0:1;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactupkeepresume", "fp:c0000093:0:0:-1:1:2:0:4:2:b:3:1:0:da24260:0:0:0:0:9:0:111111115d0b6132:0;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactupnegexecute", "fp:c0000093:0:0:1:1:2:0:4:2:b:3:1:0:8da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactupnegkeepresume", "fp:c0000093:0:0:-1:1:2:0:4:2:b:3:1:0:8da24260:0:0:0:1:8:1:11111111dd0b6131:0;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactchopexecute", "fp:c0000093:0:0:1:1:3:0:4:2:b:3:1:0:da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactchopkeepresume", "fp:c0000093:0:0:-1:1:3:0:4:2:b:3:1:0:da24260:0:0:0:1:8:1:111111115d0b6131:0;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactchopnegexecute", "fp:c0000093:0:0:1:1:3:0:4:2:b:3:1:0:8da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "divssdirunderflowinexactchopnegkeepresume", "fp:c0000093:0:0:-1:1:3:0:4:2:b:3:1:0:8da24260:0:0:0:1:8:1:11111111dd0b6131:0;");
    RunFpieeeCase(ExePath, "mulsssubnormalunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:2:1:0:1:0:0:0:0:13:0:0:1;");
    RunFpieeeCase(ExePath, "mulsssubnormalunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:2:1:0:1:0:0:0:0:13:0:111111115499999a:0;");
    RunFpieeeCase(ExePath, "mulsssubnormalunderflowinexactnegexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:2:1:0:80000001:0:0:0:0:13:0:0:1;");
    RunFpieeeCase(ExePath, "mulsssubnormalunderflowinexactnegkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:2:1:0:80000001:0:0:0:0:13:0:11111111d499999a:0;");
    RunFpieeeCase(ExePath, "divsssubnormalunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:2:1:0:2:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsssubnormalunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:2:1:0:2:0:0:0:0:0:0:1111111155000000:0;");
    RunFpieeeCase(ExePath, "divsssubnormalunderflowinexactnegexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:2:1:0:80000002:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsssubnormalunderflowinexactnegkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:2:1:0:80000002:0:0:0:0:0:0:11111111d5000000:0;");
    RunFpieeeCase(ExePath, "mulsssubnormalroundedunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:0:5:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "mulsssubnormalroundedunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:0:5:0:0:0:0:0:0:1111111156300000:0;");
    RunFpieeeCase(ExePath, "mulsssubnormalroundedunderflowinexactnegexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:0:80000005:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "mulsssubnormalroundedunderflowinexactnegkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:0:80000005:0:0:0:0:0:0:11111111d6300000:0;");
    RunFpieeeCase(ExePath, "mulssunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:0:da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "mulssunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:0:da24260:0:0:0:1:8:1:111111115d0b6131:0;");
    RunFpieeeCase(ExePath, "mulssunderflowinexactnegexecute", "fp:c0000093:0:0:1:1:0:0:3:2:b:3:1:0:8da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "mulssunderflowinexactnegkeepresume", "fp:c0000093:0:0:-1:1:0:0:3:2:b:3:1:0:8da24260:0:0:0:1:8:1:11111111dd0b6131:0;");
    RunFpieeeCase(ExePath, "divssunderflowinexactexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:3:1:0:da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "divssunderflowinexactkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:3:1:0:da24260:0:0:0:1:8:1:111111115d0b6131:0;");
    RunFpieeeCase(ExePath, "divssunderflowinexactnegexecute", "fp:c0000093:0:0:1:1:0:0:4:2:b:3:1:0:8da24260:0:0:0:1:8:1:0:1;");
    RunFpieeeCase(ExePath, "divssunderflowinexactnegkeepresume", "fp:c0000093:0:0:-1:1:0:0:4:2:b:3:1:0:8da24260:0:0:0:1:8:1:11111111dd0b6131:0;");
    RunFpieeeCase(ExePath, "divssrawunderflowinexactexecute", "raw:c0000093:0:0:1:1:80000000020000000b000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssinvalidexecute", "fp:c0000090:0:0:1:1:0:0:3:10:1c:10:1:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "mulssinvalidresume", "fp:c0000090:0:0:-1:1:0:0:3:10:1c:10:1:0:0:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "addssinvalidexecute", "fp:c0000090:0:0:1:1:0:0:1:10:1c:10:1:0:7f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addssinvalidresume", "fp:c0000090:0:0:-1:1:0:0:1:10:1c:10:1:0:7f800000:0:0:0:0:0:0:111111117f800000:0;");
    RunFpieeeCase(ExePath, "subssinvalidexecute", "fp:c0000090:0:0:1:1:0:0:2:10:1c:10:1:0:7f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subssinvalidresume", "fp:c0000090:0:0:-1:1:0:0:2:10:1c:10:1:0:7f800000:0:0:0:0:0:0:111111117f800000:0;");
    RunFpieeeCase(ExePath, "addssrawinvalidexecute", "raw:c0000090:0:0:1:1:20000000100000001c000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssrawinvalidresume", "raw:c0000090:0:0:-1:1:20000000100000001c000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:111111117f800000:0;");
    RunFpieeeCase(ExePath, "subssrawinvalidexecute", "raw:c0000090:0:0:1:1:40000000100000001c000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subssrawinvalidresume", "raw:c0000090:0:0:-1:1:40000000100000001c000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:111111117f800000:0;");
    RunFpieeeCase(ExePath, "divssrawinvalidexecute", "raw:c0000090:0:0:1:1:80000000100000001800000010000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divssrawinvalidresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1111111100000000:0;");
    RunFpieeeCase(ExePath, "mulssrawinvalidresume", "raw:c0000090:0:0:-1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1111111100000000:0;");
    RunFpieeeCase(ExePath, "sqrtssinvalidexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:0:c0000000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtssinvalidresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:c0000000:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "sqrtssrawinvalidexecute", "raw:c0000090:0:0:1:1:a0000000100000001800000010000000000000c00000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrawinvalidresume", "raw:c0000090:0:0:-1:1:a0000000100000001800000010000000000000c00000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1111111100000000:0;");
    RunFpieeeCase(ExePath, "divssinvalidexecute", "fp:c0000090:0:0:1:1:0:0:4:10:18:10:1:0:0:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divssinvalidresume", "fp:c0000090:0:0:-1:1:0:0:4:10:18:10:1:0:0:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "addssqnanprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:111111117fc00001:0;");
    RunFpieeeCase(ExePath, "addssqnannegprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:11111111ffc00001:0;");
    RunFpieeeCase(ExePath, "addsssnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:1:10:1c:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addsssnaninvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:1:10:1c:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "addsssnaninvalidnegexecute", "fp:c0000090:0:0:1:1:0:0:1:10:1c:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "addsssnaninvalidnegkeepresume", "fp:c0000090:0:0:-1:1:0:0:1:10:1c:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "subssqnanprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:111111117fc00001:0;");
    RunFpieeeCase(ExePath, "subssqnannegprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:11111111ffc00001:0;");
    RunFpieeeCase(ExePath, "subsssnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:2:10:1c:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subsssnaninvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:2:10:1c:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "subsssnaninvalidnegexecute", "fp:c0000090:0:0:1:1:0:0:2:10:1c:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "subsssnaninvalidnegkeepresume", "fp:c0000090:0:0:-1:1:0:0:2:10:1c:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "mulssqnanprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:111111117fc00001:0;");
    RunFpieeeCase(ExePath, "mulssqnannegprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:11111111ffc00001:0;");
    RunFpieeeCase(ExePath, "mulsssnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:3:10:1c:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "mulsssnaninvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:3:10:1c:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "mulsssnaninvalidnegexecute", "fp:c0000090:0:0:1:1:0:0:3:10:1c:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "mulsssnaninvalidnegkeepresume", "fp:c0000090:0:0:-1:1:0:0:3:10:1c:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "divssqnanprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:111111117fc00001:0;");
    RunFpieeeCase(ExePath, "divssqnannegprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:11111111ffc00001:0;");
    RunFpieeeCase(ExePath, "divsssnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:4:10:18:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsssnaninvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:4:10:18:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "divsssnaninvalidnegexecute", "fp:c0000090:0:0:1:1:0:0:4:10:18:10:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsssnaninvalidnegkeepresume", "fp:c0000090:0:0:-1:1:0:0:4:10:18:10:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidexecute", "raw:c0000090:0:0:1:1:20000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidnegexecute", "raw:c0000090:0:0:1:1:20000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidnegkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidexecute", "raw:c0000090:0:0:1:1:40000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidnegexecute", "raw:c0000090:0:0:1:1:40000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidnegkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidexecute", "raw:c0000090:0:0:1:1:60000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidnegexecute", "raw:c0000090:0:0:1:1:60000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidnegkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidexecute", "raw:c0000090:0:0:1:1:800000001000000018000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidkeepresume", "raw:c0000090:0:0:-1:1:800000001000000018000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidnegexecute", "raw:c0000090:0:0:1:1:800000001000000018000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidnegkeepresume", "raw:c0000090:0:0:-1:1:800000001000000018000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "addssrawinvalidmemexecute", "raw:c0000090:0:0:1:1:20000000100000001c000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssrawinvalidmemresume", "raw:c0000090:0:0:-1:1:20000000100000001c000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:111111117f800000:0;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidmemexecute", "raw:c0000090:0:0:1:1:20000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidmemkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidmemnegexecute", "raw:c0000090:0:0:1:1:20000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "addssrawsnaninvalidmemnegkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "subssrawinvalidmemexecute", "raw:c0000090:0:0:1:1:40000000100000001c000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subssrawinvalidmemresume", "raw:c0000090:0:0:-1:1:40000000100000001c000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:111111117f800000:0;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidmemexecute", "raw:c0000090:0:0:1:1:40000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidmemkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidmemnegexecute", "raw:c0000090:0:0:1:1:40000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "subssrawsnaninvalidmemnegkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "mulssrawinvalidmemexecute", "raw:c0000090:0:0:1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssrawinvalidmemresume", "raw:c0000090:0:0:-1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1111111100000000:0;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidmemexecute", "raw:c0000090:0:0:1:1:60000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidmemkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidmemnegexecute", "raw:c0000090:0:0:1:1:60000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssrawsnaninvalidmemnegkeepresume", "raw:c0000090:0:0:-1:1:60000000100000001c000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "divssrawinvalidmemexecute", "raw:c0000090:0:0:1:1:80000000100000001800000010000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divssrawinvalidmemresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1111111100000000:0;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidmemexecute", "raw:c0000090:0:0:1:1:800000001000000018000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidmemkeepresume", "raw:c0000090:0:0:-1:1:800000001000000018000000100000000000803f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidmemnegexecute", "raw:c0000090:0:0:1:1:800000001000000018000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divssrawsnaninvalidmemnegkeepresume", "raw:c0000090:0:0:-1:1:800000001000000018000000100000000000803f00000000000000000000000001000000000000000000000000000000010080ff000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:111111113f800000:0;");
    RunFpieeeCase(ExePath, "sqrtssqnanprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:111111117fc00001:0;");
    RunFpieeeCase(ExePath, "sqrtssqnannegprobe", "fp:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:0:11111111ffc00001:0;");
    RunFpieeeCase(ExePath, "sqrtsssnaninvalidexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:0:7f800001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtsssnaninvalidkeepresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:7f800001:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "sqrtsssnaninvalidnegexecute", "fp:c0000090:0:0:1:1:0:0:5:10:18:10:1:0:ff800001:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "sqrtsssnaninvalidnegkeepresume", "fp:c0000090:0:0:-1:1:0:0:5:10:18:10:1:0:ff800001:0:0:0:0:0:0:1111111100000000:0;");
    RunFpieeeCase(ExePath, "sqrtssrawsnaninvalidexecute", "raw:c0000090:0:0:1:1:a00000001000000018000000100000000100807f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "sqrtssrawsnaninvalidnegexecute", "raw:c0000090:0:0:1:1:a0000000100000001800000010000000010080ff0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "mulssrawinvalidexecute", "raw:c0000090:0:0:1:1:60000000100000001c0000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divsszeroexecute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsszeroresume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "divsszeronegexecute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:0:bf800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "divsszeronegresume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:0:bf800000:0:0:0:0:0:0:11111111bf800000:0;");
    RunFpieeeCase(ExePath, "memdivsszeroexecute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:0:3f800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memdivsszeroresume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:0:3f800000:0:0:0:0:0:0:111111113f800000:0;");
    RunFpieeeCase(ExePath, "memdivsszeronegexecute", "fp:c000008e:0:0:1:1:0:0:4:8:8:8:1:0:bf800000:0:0:0:0:0:0:0:1;");
    RunFpieeeCase(ExePath, "memdivsszeronegresume", "fp:c000008e:0:0:-1:1:0:0:4:8:8:8:1:0:bf800000:0:0:0:0:0:0:11111111bf800000:0;");
    RunFpieeeCase(ExePath, "divssrawzeroexecute", "raw:c000008e:0:0:1:1:800000000800000008000000080000000000803f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "divovfexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "divovfresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "divovfmemexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:0:1;");
    RunFpieeeCase(ExePath, "divovfmemresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:4:1:1:7fefffffffffffff:0:0:0:1:15:3:1fffffffffffffe3:0;");
    RunFpieeeCase(ExePath, "divovfroundexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:1:10:3:0:1;");
    RunFpieeeCase(ExePath, "divovfroundresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:1:10:3:1ff5555555555543:0;");
    RunFpieeeCase(ExePath, "divovfroundmemexecute", "fp:c0000091:0:0:1:1:0:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:1:10:3:0:1;");
    RunFpieeeCase(ExePath, "divovfroundmemresume", "fp:c0000091:0:0:-1:1:0:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:1:10:3:1ff5555555555543:0;");
    RunFpieeeCase(ExePath, "divovfdownexecute", "fp:c0000091:0:0:1:1:1:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divovfdownresume", "fp:c0000091:0:0:-1:1:1:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:0:10:0:1ff5555555555543:0;");
    RunFpieeeCase(ExePath, "divovfupexecute", "fp:c0000091:0:0:1:1:2:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:1:10:3:0:1;");
    RunFpieeeCase(ExePath, "divovfupresume", "fp:c0000091:0:0:-1:1:2:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:1:10:3:1ff5555555555543:0;");
    RunFpieeeCase(ExePath, "divovfchopexecute", "fp:c0000091:0:0:1:1:3:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divovfchopresume", "fp:c0000091:0:0:-1:1:3:0:4:4:c:5:1:1:7fefffffffffffff:0:0:0:0:10:0:1ff5555555555543:0;");
    RunFpieeeCase(ExePath, "divovfnegdownexecute", "fp:c0000091:0:0:1:1:1:0:4:4:c:5:1:1:ffefffffffffffff:0:0:0:1:10:3:0:1;");
    RunFpieeeCase(ExePath, "divovfnegdownresume", "fp:c0000091:0:0:-1:1:1:0:4:4:c:5:1:1:ffefffffffffffff:0:0:0:1:10:3:9ff5555555555543:0;");
    RunFpieeeCase(ExePath, "divovfnegupexecute", "fp:c0000091:0:0:1:1:2:0:4:4:c:5:1:1:ffefffffffffffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divovfnegupresume", "fp:c0000091:0:0:-1:1:2:0:4:4:c:5:1:1:ffefffffffffffff:0:0:0:0:10:0:9ff5555555555543:0;");
    RunFpieeeCase(ExePath, "divovfnegchopexecute", "fp:c0000091:0:0:1:1:3:0:4:4:c:5:1:1:ffefffffffffffff:0:0:0:0:10:0:0:1;");
    RunFpieeeCase(ExePath, "divovfnegchopresume", "fp:c0000091:0:0:-1:1:3:0:4:4:c:5:1:1:ffefffffffffffff:0:0:0:0:10:0:9ff5555555555543:0;");
    RunFpieeeCase(ExePath, "vaddssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:112233447f800000:0;");
    RunFpieeeCase(ExePath, "memvaddssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:112233447f800000:0;");
    RunFpieeeCase(ExePath, "vaddssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:200000001000000018000000100000000000807f00000000000000000000000001000000000000000000000000000000000080ff000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vsubssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:112233447f800000:0;");
    RunFpieeeCase(ExePath, "memvsubssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:112233447f800000:0;");
    RunFpieeeCase(ExePath, "vsubssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:400000001000000018000000100000000000807f000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000807f00000000000000000000000000000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vmulssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:6000000010000000180000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "memvmulssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:6000000010000000180000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "vmulssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:6000000010000000180000001000000000000000000000000000000000000000010000000000000000000000000000000000807f000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vdivssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "memvdivssinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "vdivssfixinvalidrawresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vaddsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:112233447ff00000:0;");
    RunFpieeeCase(ExePath, "memvaddsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:112233447ff00000:0;");
    RunFpieeeCase(ExePath, "vaddsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:20000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f0ff000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vsubsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:112233447ff00000:0;");
    RunFpieeeCase(ExePath, "memvsubsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:112233447ff00000:0;");
    RunFpieeeCase(ExePath, "vsubsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:40000000100000001800000010000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000003000000000000000000000000000000000000000000f07f000000000000000002000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vmulsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:600000001000000018000000100000000000000000000000000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "memvmulsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:600000001000000018000000100000000000000000000000000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "vmulsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:600000001000000018000000100000000000000000000000000000000000000003000000000000000000000000000000000000000000f07f0000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vdivsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000300000000000000000000000000000000000000000000000000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "memvdivsdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000300000000000000000000000000000000000000000000000000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:1122334400000000:0;");
    RunFpieeeCase(ExePath, "vdivsdfixinvalidrawresume", "raw:c0000090:0:0:-1:1:80000000100000001800000010000000000000000000000000000000000000000300000000000000000000000000000000000000000000000000000000000000030000000000000000000000000000000000000000000000000000000000000002000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vsubssrawinexactkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:112233443f666667:0;");
    RunFpieeeCase(ExePath, "memvsubssrawinexactkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:112233443f666667:0;");
    RunFpieeeCase(ExePath, "vsubssfixinexactrawresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vmulssrawinexactkeepresume", "raw:c000008f:0:0:-1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae148:0;");
    RunFpieeeCase(ExePath, "memvmulssrawinexactkeepresume", "raw:c000008f:0:0:-1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae148:0;");
    RunFpieeeCase(ExePath, "vmulssfixinexactrawresume", "raw:c000008f:0:0:-1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vdivssrawinexactkeepresume", "raw:c000008f:0:0:-1:1:80000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaaa:0;");
    RunFpieeeCase(ExePath, "memvdivssrawinexactkeepresume", "raw:c000008f:0:0:-1:1:80000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaaa:0;");
    RunFpieeeCase(ExePath, "vdivssfixinexactrawresume", "raw:c000008f:0:0:-1:1:80000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vsubsdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "memvsubsdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "vsubsdfixinexactrawresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vmulsdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "memvmulsdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "vmulsdfixinexactrawresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vdivsdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "memvdivsdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "vdivsdfixinexactrawresume", "raw:c000008f:0:0:-1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vdivssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:81000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaaa:0;");
    RunFpieeeCase(ExePath, "memvdivssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:81000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaaa:0;");
    RunFpieeeCase(ExePath, "vdivssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:82000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000abaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaab:0;");
    RunFpieeeCase(ExePath, "memvdivssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:82000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000abaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaab:0;");
    RunFpieeeCase(ExePath, "vdivssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:83000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaaa:0;");
    RunFpieeeCase(ExePath, "memvdivssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:83000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:11223344406aaaaa:0;");
    RunFpieeeCase(ExePath, "vdivssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:81000000010000000900000001000000cdcc8cbf000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000abaa6ac000000000000000000000000001000000000000000000000000000000:11223344c06aaaab:0;");
    RunFpieeeCase(ExePath, "memvdivssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:81000000010000000900000001000000cdcc8cbf000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000abaa6ac000000000000000000000000001000000000000000000000000000000:11223344c06aaaab:0;");
    RunFpieeeCase(ExePath, "vdivssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:82000000010000000900000001000000cdcc8cbf000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6ac000000000000000000000000001000000000000000000000000000000:11223344c06aaaaa:0;");
    RunFpieeeCase(ExePath, "memvdivssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:82000000010000000900000001000000cdcc8cbf000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6ac000000000000000000000000001000000000000000000000000000000:11223344c06aaaaa:0;");
    RunFpieeeCase(ExePath, "vdivssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:83000000010000000900000001000000cdcc8cbf000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6ac000000000000000000000000001000000000000000000000000000000:11223344c06aaaaa:0;");
    RunFpieeeCase(ExePath, "memvdivssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:83000000010000000900000001000000cdcc8cbf000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6ac000000000000000000000000001000000000000000000000000000000:11223344c06aaaaa:0;");
    RunFpieeeCase(ExePath, "vdivsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:810000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:810000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "vdivsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:820000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005755555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:820000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005755555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "vdivsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:830000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:830000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:11223344400d5555:0;");
    RunFpieeeCase(ExePath, "vdivsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:810000000100000009000000010000009a9999999999f1bf000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005755555555550dc0000000000000000003000000000000000000000000000000:11223344c00d5555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:810000000100000009000000010000009a9999999999f1bf000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005755555555550dc0000000000000000003000000000000000000000000000000:11223344c00d5555:0;");
    RunFpieeeCase(ExePath, "vdivsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:820000000100000009000000010000009a9999999999f1bf000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550dc0000000000000000003000000000000000000000000000000:11223344c00d5555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:820000000100000009000000010000009a9999999999f1bf000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550dc0000000000000000003000000000000000000000000000000:11223344c00d5555:0;");
    RunFpieeeCase(ExePath, "vdivsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:830000000100000009000000010000009a9999999999f1bf000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550dc0000000000000000003000000000000000000000000000000:11223344c00d5555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:830000000100000009000000010000009a9999999999f1bf000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550dc0000000000000000003000000000000000000000000000000:11223344c00d5555:0;");
    RunFpieeeCase(ExePath, "vaddssrawovfexecute", "raw:c0000091:0:0:1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddssrawovfexecute", "raw:c0000091:0:0:1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddssrawovfkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvaddssrawovfkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vaddssfixovfrawresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vsubssrawovfexecute", "raw:c0000091:0:0:1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvsubssrawovfexecute", "raw:c0000091:0:0:1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vsubssrawovfkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvsubssrawovfkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vsubssfixovfrawresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffff7f7f00000000000000000000000001000000000000000000000000000000ffff7fff00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vmulssrawovfexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvmulssrawovfexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vmulssrawovfkeepresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvmulssrawovfkeepresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vmulssfixovfrawresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000004000000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vdivssrawovfexecute", "raw:c0000091:0:0:1:1:80000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000003f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivssrawovfexecute", "raw:c0000091:0:0:1:1:80000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000003f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivssrawovfkeepresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000003f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvdivssrawovfkeepresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000003f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vdivssfixovfrawresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffff7f7f000000000000000000000000010000000000000000000000000000000000003f00000000000000000000000001000000000000000000000000000000ffffff1f00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vaddsdrawovfexecute", "raw:c0000091:0:0:1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddsdrawovfexecute", "raw:c0000091:0:0:1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvaddsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vaddsdfixovfrawresume", "raw:c0000091:0:0:-1:1:20000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vsubsdrawovfexecute", "raw:c0000091:0:0:1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvsubsdrawovfexecute", "raw:c0000091:0:0:1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vsubsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvsubsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vsubsdfixovfrawresume", "raw:c0000091:0:0:-1:1:40000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000ffffffffffffefff000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vmulsdrawovfexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvmulsdrawovfexecute", "raw:c0000091:0:0:1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vmulsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvmulsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vmulsdfixovfrawresume", "raw:c0000091:0:0:-1:1:60000000040000000c00000004000000ffffffffffffef7f0000000000000000030000000000000000000000000000000000000000000040000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vdivsdrawovfexecute", "raw:c0000091:0:0:1:1:80000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e03f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivsdrawovfexecute", "raw:c0000091:0:0:1:1:80000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e03f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e03f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "memvdivsdrawovfkeepresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e03f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:112233441fffffff:0;");
    RunFpieeeCase(ExePath, "vdivsdfixovfrawresume", "raw:c0000091:0:0:-1:1:80000000040000000c00000004000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e03f000000000000000003000000000000000000000000000000ffffffffffffff1f000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vmulssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c1f00000000000000000000000001000000000000000000000000000000:112233441f8ccccc:0;");
    RunFpieeeCase(ExePath, "memvmulssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c1f00000000000000000000000001000000000000000000000000000000:112233441f8ccccc:0;");
    RunFpieeeCase(ExePath, "vmulssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c9f00000000000000000000000001000000000000000000000000000000:112233449f8ccccd:0;");
    RunFpieeeCase(ExePath, "memvmulssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c9f00000000000000000000000001000000000000000000000000000000:112233449f8ccccd:0;");
    RunFpieeeCase(ExePath, "vmulssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c1f00000000000000000000000001000000000000000000000000000000:112233441f8ccccd:0;");
    RunFpieeeCase(ExePath, "memvmulssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c1f00000000000000000000000001000000000000000000000000000000:112233441f8ccccd:0;");
    RunFpieeeCase(ExePath, "vmulssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c9f00000000000000000000000001000000000000000000000000000000:112233449f8ccccc:0;");
    RunFpieeeCase(ExePath, "memvmulssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c9f00000000000000000000000001000000000000000000000000000000:112233449f8ccccc:0;");
    RunFpieeeCase(ExePath, "vmulssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c1f00000000000000000000000001000000000000000000000000000000:112233441f8ccccc:0;");
    RunFpieeeCase(ExePath, "memvmulssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c1f00000000000000000000000001000000000000000000000000000000:112233441f8ccccc:0;");
    RunFpieeeCase(ExePath, "vmulssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c9f00000000000000000000000001000000000000000000000000000000:112233449f8ccccc:0;");
    RunFpieeeCase(ExePath, "memvmulssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cccc8c9f00000000000000000000000001000000000000000000000000000000:112233449f8ccccc:0;");
    RunFpieeeCase(ExePath, "vdivssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffff7f7f000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d51f00000000000000000000000001000000000000000000000000000000:112233441fd55553:0;");
    RunFpieeeCase(ExePath, "memvdivssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffff7f7f000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d51f00000000000000000000000001000000000000000000000000000000:112233441fd55553:0;");
    RunFpieeeCase(ExePath, "vdivssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffff7fff000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005455d59f00000000000000000000000001000000000000000000000000000000:112233449fd55554:0;");
    RunFpieeeCase(ExePath, "memvdivssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffff7fff000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005455d59f00000000000000000000000001000000000000000000000000000000:112233449fd55554:0;");
    RunFpieeeCase(ExePath, "vdivssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffff7f7f000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005455d51f00000000000000000000000001000000000000000000000000000000:112233441fd55554:0;");
    RunFpieeeCase(ExePath, "memvdivssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffff7f7f000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005455d51f00000000000000000000000001000000000000000000000000000000:112233441fd55554:0;");
    RunFpieeeCase(ExePath, "vdivssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffff7fff000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d59f00000000000000000000000001000000000000000000000000000000:112233449fd55553:0;");
    RunFpieeeCase(ExePath, "memvdivssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffff7fff000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d59f00000000000000000000000001000000000000000000000000000000:112233449fd55553:0;");
    RunFpieeeCase(ExePath, "vdivssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffff7f7f000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d51f00000000000000000000000001000000000000000000000000000000:112233441fd55553:0;");
    RunFpieeeCase(ExePath, "memvdivssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffff7f7f000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d51f00000000000000000000000001000000000000000000000000000000:112233441fd55553:0;");
    RunFpieeeCase(ExePath, "vdivssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffff7fff000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d59f00000000000000000000000001000000000000000000000000000000:112233449fd55553:0;");
    RunFpieeeCase(ExePath, "memvdivssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffff7fff000000000000000000000000010000000000000000000000000000009a99193f000000000000000000000000010000000000000000000000000000005355d59f00000000000000000000000001000000000000000000000000000000:112233449fd55553:0;");
    RunFpieeeCase(ExePath, "vmulsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffffffffffffef7f0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f11f000000000000000003000000000000000000000000000000:112233441ff19999:0;");
    RunFpieeeCase(ExePath, "memvmulsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffffffffffffef7f0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f11f000000000000000003000000000000000000000000000000:112233441ff19999:0;");
    RunFpieeeCase(ExePath, "vmulsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffffffffffffefff0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f19f000000000000000003000000000000000000000000000000:112233449ff19999:0;");
    RunFpieeeCase(ExePath, "memvmulsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:61000000040000000c00000005000000ffffffffffffefff0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f19f000000000000000003000000000000000000000000000000:112233449ff19999:0;");
    RunFpieeeCase(ExePath, "vmulsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffffffffffffef7f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f11f000000000000000003000000000000000000000000000000:112233441ff19999:0;");
    RunFpieeeCase(ExePath, "memvmulsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffffffffffffef7f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f11f000000000000000003000000000000000000000000000000:112233441ff19999:0;");
    RunFpieeeCase(ExePath, "vmulsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffffffffffffefff0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f19f000000000000000003000000000000000000000000000000:112233449ff19999:0;");
    RunFpieeeCase(ExePath, "memvmulsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:62000000040000000c00000005000000ffffffffffffefff0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f19f000000000000000003000000000000000000000000000000:112233449ff19999:0;");
    RunFpieeeCase(ExePath, "vmulsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffffffffffffef7f0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f11f000000000000000003000000000000000000000000000000:112233441ff19999:0;");
    RunFpieeeCase(ExePath, "memvmulsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffffffffffffef7f0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f11f000000000000000003000000000000000000000000000000:112233441ff19999:0;");
    RunFpieeeCase(ExePath, "vmulsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffffffffffffefff0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f19f000000000000000003000000000000000000000000000000:112233449ff19999:0;");
    RunFpieeeCase(ExePath, "memvmulsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:63000000040000000c00000005000000ffffffffffffefff0000000000000000030000000000000000000000000000009a9999999999f13f000000000000000003000000000000000000000000000000999999999999f19f000000000000000003000000000000000000000000000000:112233449ff19999:0;");
    RunFpieeeCase(ExePath, "vdivsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f51f000000000000000003000000000000000000000000000000:112233441ff55555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f51f000000000000000003000000000000000000000000000000:112233441ff55555:0;");
    RunFpieeeCase(ExePath, "vdivsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000555555555555f59f000000000000000003000000000000000000000000000000:112233449ff55555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:81000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000555555555555f59f000000000000000003000000000000000000000000000000:112233449ff55555:0;");
    RunFpieeeCase(ExePath, "vdivsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000555555555555f51f000000000000000003000000000000000000000000000000:112233441ff55555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000555555555555f51f000000000000000003000000000000000000000000000000:112233441ff55555:0;");
    RunFpieeeCase(ExePath, "vdivsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f59f000000000000000003000000000000000000000000000000:112233449ff55555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:82000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f59f000000000000000003000000000000000000000000000000:112233449ff55555:0;");
    RunFpieeeCase(ExePath, "vdivsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f51f000000000000000003000000000000000000000000000000:112233441ff55555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f51f000000000000000003000000000000000000000000000000:112233441ff55555:0;");
    RunFpieeeCase(ExePath, "vdivsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f59f000000000000000003000000000000000000000000000000:112233449ff55555:0;");
    RunFpieeeCase(ExePath, "memvdivsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:83000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000e83f000000000000000003000000000000000000000000000000545555555555f59f000000000000000003000000000000000000000000000000:112233449ff55555:0;");
    RunFpieeeCase(ExePath, "vaddssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffff7f7f0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "memvaddssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffff7f7f0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "vaddssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000100809f00000000000000000000000001000000000000000000000000000000:112233449f800001:0;");
    RunFpieeeCase(ExePath, "memvaddssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000100809f00000000000000000000000001000000000000000000000000000000:112233449f800001:0;");
    RunFpieeeCase(ExePath, "vaddssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffff7f7f0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000100801f00000000000000000000000001000000000000000000000000000000:112233441f800001:0;");
    RunFpieeeCase(ExePath, "memvaddssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffff7f7f0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000100801f00000000000000000000000001000000000000000000000000000000:112233441f800001:0;");
    RunFpieeeCase(ExePath, "vaddssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "memvaddssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "vaddssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffff7f7f0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "memvaddssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffff7f7f0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "vaddssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "memvaddssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffff7fff00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "vsubssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "memvsubssdirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "vsubssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffff7fff0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000100809f00000000000000000000000001000000000000000000000000000000:112233449f800001:0;");
    RunFpieeeCase(ExePath, "memvsubssdirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffff7fff0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000100809f00000000000000000000000001000000000000000000000000000000:112233449f800001:0;");
    RunFpieeeCase(ExePath, "vsubssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000100801f00000000000000000000000001000000000000000000000000000000:112233441f800001:0;");
    RunFpieeeCase(ExePath, "memvsubssdirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000100801f00000000000000000000000001000000000000000000000000000000:112233441f800001:0;");
    RunFpieeeCase(ExePath, "vsubssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffff7fff0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "memvsubssdirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffff7fff0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "vsubssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "memvsubssdirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffff7f7f00000000000000000000000001000000000000000000000000000000000020f4000000000000000000000000010000000000000000000000000000000000801f00000000000000000000000001000000000000000000000000000000:112233441f800000:0;");
    RunFpieeeCase(ExePath, "vsubssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffff7fff0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "memvsubssdirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffff7fff0000000000000000000000000100000000000000000000000000000000002074000000000000000000000000010000000000000000000000000000000000809f00000000000000000000000001000000000000000000000000000000:112233449f800000:0;");
    RunFpieeeCase(ExePath, "vaddsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "memvaddsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "vaddsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000010000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "memvaddsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:21000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000010000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "vaddsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000010000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "memvaddsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000010000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "vaddsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "memvaddsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:22000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "vaddsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "memvaddsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "vaddsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "memvaddsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:23000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "vsubsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "memvsubsddirovfdownrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "vsubsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000010000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "memvsubsddirovfdownnegrawkeepresume", "raw:c0000091:0:0:-1:1:41000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000010000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "vsubsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000010000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "memvsubsddirovfuprawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000010000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "vsubsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "memvsubsddirovfupnegrawkeepresume", "raw:c0000091:0:0:-1:1:42000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "vsubsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "memvsubsddirovfchoprawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffffffffffffef7f000000000000000003000000000000000000000000000000000000000000b4fc000000000000000003000000000000000000000000000000000000000000f01f000000000000000003000000000000000000000000000000:112233441ff00000:0;");
    RunFpieeeCase(ExePath, "vsubsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "memvsubsddirovfchopnegrawkeepresume", "raw:c0000091:0:0:-1:1:43000000040000000c00000005000000ffffffffffffefff000000000000000003000000000000000000000000000000000000000000b47c000000000000000003000000000000000000000000000000000000000000f09f000000000000000003000000000000000000000000000000:112233449ff00000:0;");
    RunFpieeeCase(ExePath, "vaddssrawunderflowexecute", "raw:c0000093:0:0:1:1:20000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddssrawunderflowexecute", "raw:c0000093:0:0:1:1:20000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "memvaddssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "vaddssfixunderflowrawresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002000000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vsubssrawunderflowexecute", "raw:c0000093:0:0:1:1:40000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvsubssrawunderflowexecute", "raw:c0000093:0:0:1:1:40000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vsubssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "memvsubssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "vsubssfixunderflowrawresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000020000000000000000000000000000100000000000000000000000000000000002080000000000000000000000000010000000000000000000000000000000000006000000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vmulssrawunderflowexecute", "raw:c0000093:0:0:1:1:60000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000ffe6db2e0000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvmulssrawunderflowexecute", "raw:c0000093:0:0:1:1:60000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000ffe6db2e0000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vmulssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:60000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000ffe6db2e0000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:112233445d0b6131:0;");
    RunFpieeeCase(ExePath, "memvmulssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:60000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000ffe6db2e0000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:112233445d0b6131:0;");
    RunFpieeeCase(ExePath, "vmulssfixunderflowrawresume", "raw:c0000093:0:0:-1:1:60000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000ffe6db2e0000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vdivssrawunderflowexecute", "raw:c0000093:0:0:1:1:80000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivssrawunderflowexecute", "raw:c0000093:0:0:1:1:80000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:80000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:112233445d0b6131:0;");
    RunFpieeeCase(ExePath, "memvdivssrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:80000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:112233445d0b6131:0;");
    RunFpieeeCase(ExePath, "vdivssfixunderflowrawresume", "raw:c0000093:0:0:-1:1:80000000020000000a000000030000006042a20d00000000000000000000000001000000000000000000000000000000f90215500000000000000000000000000100000000000000000000000000000031610b5d00000000000000000000000001000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vaddsdrawunderflowexecute", "raw:c0000093:0:0:1:1:20000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddsdrawunderflowexecute", "raw:c0000093:0:0:1:1:20000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "memvaddsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "vaddsdfixunderflowrawresume", "raw:c0000093:0:0:-1:1:20000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004000000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vsubsdrawunderflowexecute", "raw:c0000093:0:0:1:1:40000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvsubsdrawunderflowexecute", "raw:c0000093:0:0:1:1:40000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vsubsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "memvsubsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:1122334460000000:0;");
    RunFpieeeCase(ExePath, "vsubsdfixunderflowrawresume", "raw:c0000093:0:0:-1:1:40000000020000000a00000002000000000000000000040000000000000000000300000000000000000000000000000000000000000004800000000000000000030000000000000000000000000000000000000000000060000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vmulsdrawunderflowexecute", "raw:c0000093:0:0:1:1:60000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000bbbdd7d9df7cdb3d000000000000000003000000000000000000000000000000102be6708b68925f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvmulsdrawunderflowexecute", "raw:c0000093:0:0:1:1:60000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000bbbdd7d9df7cdb3d000000000000000003000000000000000000000000000000102be6708b68925f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vmulsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:60000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000bbbdd7d9df7cdb3d000000000000000003000000000000000000000000000000102be6708b68925f000000000000000003000000000000000000000000000000:112233445f92688b:0;");
    RunFpieeeCase(ExePath, "memvmulsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:60000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000bbbdd7d9df7cdb3d000000000000000003000000000000000000000000000000102be6708b68925f000000000000000003000000000000000000000000000000:112233445f92688b:0;");
    RunFpieeeCase(ExePath, "vmulsdfixunderflowrawresume", "raw:c0000093:0:0:-1:1:60000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000bbbdd7d9df7cdb3d000000000000000003000000000000000000000000000000102be6708b68925f000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vdivsdrawunderflowexecute", "raw:c0000093:0:0:1:1:80000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivsdrawunderflowexecute", "raw:c0000093:0:0:1:1:80000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:80000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:112233445d7fa017:0;");
    RunFpieeeCase(ExePath, "memvdivsdrawunderflowkeepresume", "raw:c0000093:0:0:-1:1:80000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:112233445d7fa017:0;");
    RunFpieeeCase(ExePath, "vdivsdfixunderflowrawresume", "raw:c0000093:0:0:-1:1:80000000020000000a0000000300000059f3f8c21f6ea501000000000000000003000000000000000000000000000000408cb5781daf154400000000000000000300000000000000000000000000000047f0e81217a07f5d000000000000000003000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vdivsszerorawexecute", "raw:c000008e:0:0:1:1:800000000800000008000000080000000000803f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivsszerorawexecute", "raw:c000008e:0:0:1:1:800000000800000008000000080000000000803f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivsszerorawkeepresume", "raw:c000008e:0:0:-1:1:800000000800000008000000080000000000803f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:112233443f800000:0;");
    RunFpieeeCase(ExePath, "memvdivsszerorawkeepresume", "raw:c000008e:0:0:-1:1:800000000800000008000000080000000000803f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:112233443f800000:0;");
    RunFpieeeCase(ExePath, "vdivssfixzerorawresume", "raw:c000008e:0:0:-1:1:800000000800000008000000080000000000803f0000000000000000000000000100000000000000000000000000000000000000000000000000000000000000010000000000000000000000000000000000803f00000000000000000000000000000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vdivsszeronegrawexecute", "raw:c000008e:0:0:1:1:80000000080000000800000008000000000080bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000000080bf00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivsszeronegrawexecute", "raw:c000008e:0:0:1:1:80000000080000000800000008000000000080bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000000080bf00000000000000000000000000000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivsszeronegrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000080bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000000080bf00000000000000000000000000000000000000000000000000000000:11223344bf800000:0;");
    RunFpieeeCase(ExePath, "memvdivsszeronegrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000080bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000000080bf00000000000000000000000000000000000000000000000000000000:11223344bf800000:0;");
    RunFpieeeCase(ExePath, "vdivssfixzeronegrawresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000080bf000000000000000000000000010000000000000000000000000000000000000000000000000000000000000001000000000000000000000000000000000080bf00000000000000000000000000000000000000000000000000000000:1122334440600000:0;");
    RunFpieeeCase(ExePath, "vdivsdzerorawexecute", "raw:c000008e:0:0:1:1:80000000080000000800000008000000000000000000f03f0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivsdzerorawexecute", "raw:c000008e:0:0:1:1:80000000080000000800000008000000000000000000f03f0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivsdzerorawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000000000000f03f0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:112233443ff00000:0;");
    RunFpieeeCase(ExePath, "memvdivsdzerorawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000000000000f03f0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:112233443ff00000:0;");
    RunFpieeeCase(ExePath, "vdivsdfixzerorawresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000000000000f03f0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f03f000000000000000002000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vdivsdzeronegrawexecute", "raw:c000008e:0:0:1:1:80000000080000000800000008000000000000000000f0bf0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f0bf000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvdivsdzeronegrawexecute", "raw:c000008e:0:0:1:1:80000000080000000800000008000000000000000000f0bf0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f0bf000000000000000002000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vdivsdzeronegrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000000000000f0bf0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f0bf000000000000000002000000000000000000000000000000:11223344bff00000:0;");
    RunFpieeeCase(ExePath, "memvdivsdzeronegrawkeepresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000000000000f0bf0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f0bf000000000000000002000000000000000000000000000000:11223344bff00000:0;");
    RunFpieeeCase(ExePath, "vdivsdfixzeronegrawresume", "raw:c000008e:0:0:-1:1:80000000080000000800000008000000000000000000f0bf0000000000000000030000000000000000000000000000000000000000000000000000000000000003000000000000000000000000000000000000000000f0bf000000000000000002000000000000000000000000000000:1122334440040000:0;");
    RunFpieeeCase(ExePath, "vaddssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:21000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a63f00000000000000000000000001000000000000000000000000000000:112233443fa66666:0;");
    RunFpieeeCase(ExePath, "memvaddssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:21000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a63f00000000000000000000000001000000000000000000000000000000:112233443fa66666:0;");
    RunFpieeeCase(ExePath, "vaddssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:22000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:112233443fa66667:0;");
    RunFpieeeCase(ExePath, "memvaddssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:22000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:112233443fa66667:0;");
    RunFpieeeCase(ExePath, "vaddssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:23000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a63f00000000000000000000000001000000000000000000000000000000:112233443fa66666:0;");
    RunFpieeeCase(ExePath, "memvaddssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:23000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a63f00000000000000000000000001000000000000000000000000000000:112233443fa66666:0;");
    RunFpieeeCase(ExePath, "vaddssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:21000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e00000000000000000000000001000000000000000000000000000000676666bf00000000000000000000000001000000000000000000000000000000:11223344bf666667:0;");
    RunFpieeeCase(ExePath, "memvaddssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:21000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e00000000000000000000000001000000000000000000000000000000676666bf00000000000000000000000001000000000000000000000000000000:11223344bf666667:0;");
    RunFpieeeCase(ExePath, "vaddssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:22000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e00000000000000000000000001000000000000000000000000000000666666bf00000000000000000000000001000000000000000000000000000000:11223344bf666666:0;");
    RunFpieeeCase(ExePath, "memvaddssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:22000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e00000000000000000000000001000000000000000000000000000000666666bf00000000000000000000000001000000000000000000000000000000:11223344bf666666:0;");
    RunFpieeeCase(ExePath, "vaddssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:23000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e00000000000000000000000001000000000000000000000000000000666666bf00000000000000000000000001000000000000000000000000000000:11223344bf666666:0;");
    RunFpieeeCase(ExePath, "memvaddssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:23000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e00000000000000000000000001000000000000000000000000000000666666bf00000000000000000000000001000000000000000000000000000000:11223344bf666666:0;");
    RunFpieeeCase(ExePath, "vsubssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:41000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666663f00000000000000000000000001000000000000000000000000000000:112233443f666666:0;");
    RunFpieeeCase(ExePath, "memvsubssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:41000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666663f00000000000000000000000001000000000000000000000000000000:112233443f666666:0;");
    RunFpieeeCase(ExePath, "vsubssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:42000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:112233443f666667:0;");
    RunFpieeeCase(ExePath, "memvsubssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:42000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:112233443f666667:0;");
    RunFpieeeCase(ExePath, "vsubssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:43000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666663f00000000000000000000000001000000000000000000000000000000:112233443f666666:0;");
    RunFpieeeCase(ExePath, "memvsubssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:43000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666663f00000000000000000000000001000000000000000000000000000000:112233443f666666:0;");
    RunFpieeeCase(ExePath, "vsubssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:41000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a6bf00000000000000000000000001000000000000000000000000000000:11223344bfa66667:0;");
    RunFpieeeCase(ExePath, "memvsubssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:41000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a6bf00000000000000000000000001000000000000000000000000000000:11223344bfa66667:0;");
    RunFpieeeCase(ExePath, "vsubssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:42000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a6bf00000000000000000000000001000000000000000000000000000000:11223344bfa66666:0;");
    RunFpieeeCase(ExePath, "memvsubssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:42000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a6bf00000000000000000000000001000000000000000000000000000000:11223344bfa66666:0;");
    RunFpieeeCase(ExePath, "vsubssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:43000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a6bf00000000000000000000000001000000000000000000000000000000:11223344bfa66666:0;");
    RunFpieeeCase(ExePath, "memvsubssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:43000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006666a6bf00000000000000000000000001000000000000000000000000000000:11223344bfa66666:0;");
    RunFpieeeCase(ExePath, "vmulssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:61000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae148:0;");
    RunFpieeeCase(ExePath, "memvmulssdirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:61000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae148:0;");
    RunFpieeeCase(ExePath, "vmulssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:62000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000049e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae149:0;");
    RunFpieeeCase(ExePath, "memvmulssdirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:62000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000049e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae149:0;");
    RunFpieeeCase(ExePath, "vmulssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:63000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae148:0;");
    RunFpieeeCase(ExePath, "memvmulssdirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:63000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:112233443f9ae148:0;");
    RunFpieeeCase(ExePath, "vmulssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:61000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000049e19abf00000000000000000000000001000000000000000000000000000000:11223344bf9ae149:0;");
    RunFpieeeCase(ExePath, "memvmulssdirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:61000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000049e19abf00000000000000000000000001000000000000000000000000000000:11223344bf9ae149:0;");
    RunFpieeeCase(ExePath, "vmulssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:62000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19abf00000000000000000000000001000000000000000000000000000000:11223344bf9ae148:0;");
    RunFpieeeCase(ExePath, "memvmulssdirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:62000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19abf00000000000000000000000001000000000000000000000000000000:11223344bf9ae148:0;");
    RunFpieeeCase(ExePath, "vmulssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:63000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19abf00000000000000000000000001000000000000000000000000000000:11223344bf9ae148:0;");
    RunFpieeeCase(ExePath, "memvmulssdirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:63000000010000000900000001000000cdcc8cbf00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19abf00000000000000000000000001000000000000000000000000000000:11223344bf9ae148:0;");
    RunFpieeeCase(ExePath, "vaddsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:210000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:112233443ff4cccc:0;");
    RunFpieeeCase(ExePath, "memvaddsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:210000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:112233443ff4cccc:0;");
    RunFpieeeCase(ExePath, "vaddsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:220000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccf43f000000000000000003000000000000000000000000000000:112233443ff4cccc:0;");
    RunFpieeeCase(ExePath, "memvaddsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:220000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccf43f000000000000000003000000000000000000000000000000:112233443ff4cccc:0;");
    RunFpieeeCase(ExePath, "vaddsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:230000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:112233443ff4cccc:0;");
    RunFpieeeCase(ExePath, "memvaddsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:230000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:112233443ff4cccc:0;");
    RunFpieeeCase(ExePath, "vaddsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:210000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccecbf000000000000000003000000000000000000000000000000:11223344bfeccccc:0;");
    RunFpieeeCase(ExePath, "memvaddsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:210000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccecbf000000000000000003000000000000000000000000000000:11223344bfeccccc:0;");
    RunFpieeeCase(ExePath, "vaddsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:220000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccecbf000000000000000003000000000000000000000000000000:11223344bfeccccc:0;");
    RunFpieeeCase(ExePath, "memvaddsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:220000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccecbf000000000000000003000000000000000000000000000000:11223344bfeccccc:0;");
    RunFpieeeCase(ExePath, "vaddsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:230000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccecbf000000000000000003000000000000000000000000000000:11223344bfeccccc:0;");
    RunFpieeeCase(ExePath, "memvaddsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:230000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccecbf000000000000000003000000000000000000000000000000:11223344bfeccccc:0;");
    RunFpieeeCase(ExePath, "vsubsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:410000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "memvsubsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:410000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "vsubsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:420000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "memvsubsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:420000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "vsubsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:430000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "memvsubsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:430000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccec3f000000000000000003000000000000000000000000000000:112233443feccccc:0;");
    RunFpieeeCase(ExePath, "vsubsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:410000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccf4bf000000000000000003000000000000000000000000000000:11223344bff4cccc:0;");
    RunFpieeeCase(ExePath, "memvsubsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:410000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccf4bf000000000000000003000000000000000000000000000000:11223344bff4cccc:0;");
    RunFpieeeCase(ExePath, "vsubsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:420000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf4bf000000000000000003000000000000000000000000000000:11223344bff4cccc:0;");
    RunFpieeeCase(ExePath, "memvsubsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:420000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf4bf000000000000000003000000000000000000000000000000:11223344bff4cccc:0;");
    RunFpieeeCase(ExePath, "vsubsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:430000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf4bf000000000000000003000000000000000000000000000000:11223344bff4cccc:0;");
    RunFpieeeCase(ExePath, "memvsubsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:430000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf4bf000000000000000003000000000000000000000000000000:11223344bff4cccc:0;");
    RunFpieeeCase(ExePath, "vmulsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:610000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "memvmulsddirinexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:610000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "vmulsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:620000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005e8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "memvmulsddirinexactuprawkeepresume", "raw:c000008f:0:0:-1:1:620000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005e8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "vmulsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:630000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "memvmulsddirinexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:630000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:112233443ff35c28:0;");
    RunFpieeeCase(ExePath, "vmulsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:610000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005e8fc2f5285cf3bf000000000000000003000000000000000000000000000000:11223344bff35c28:0;");
    RunFpieeeCase(ExePath, "memvmulsddirneginexactdownrawkeepresume", "raw:c000008f:0:0:-1:1:610000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005e8fc2f5285cf3bf000000000000000003000000000000000000000000000000:11223344bff35c28:0;");
    RunFpieeeCase(ExePath, "vmulsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:620000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf3bf000000000000000003000000000000000000000000000000:11223344bff35c28:0;");
    RunFpieeeCase(ExePath, "memvmulsddirneginexactuprawkeepresume", "raw:c000008f:0:0:-1:1:620000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf3bf000000000000000003000000000000000000000000000000:11223344bff35c28:0;");
    RunFpieeeCase(ExePath, "vmulsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:630000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf3bf000000000000000003000000000000000000000000000000:11223344bff35c28:0;");
    RunFpieeeCase(ExePath, "memvmulsddirneginexactchoprawkeepresume", "raw:c000008f:0:0:-1:1:630000000100000009000000010000009a9999999999f1bf0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf3bf000000000000000003000000000000000000000000000000:11223344bff35c28:0;");
    RunFpieeeCase(ExePath, "vaddsdrawinexactexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddsdrawinexactexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddpdrawinexactexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddpdrawinexactexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddsdrawinexactresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4ccccccccccc3:0;");
    RunFpieeeCase(ExePath, "vaddsdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "vaddsdmergerawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccccccccccd:0;");
    RunFpieeeCase(ExePath, "vaddsdhighrawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:1122334455667788:0;");
    RunFpieeeCase(ExePath, "vaddsshighrawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:5566778811223344:0;");
    RunFpieeeCase(ExePath, "vaddsdymmupperrawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:a1a2a3a4a5a6a7a8:0;");
    RunFpieeeCase(ExePath, "vaddpdhighrawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:4010000000000000:0;");
    RunFpieeeCase(ExePath, "vaddpd256rawinexactexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddpd256rawinexactexecute", "raw:c000008f:0:0:1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddpd256lane1rawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:4008000000000000:0;");
    RunFpieeeCase(ExePath, "vaddpd256lane2rawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:4018000000000000:0;");
    RunFpieeeCase(ExePath, "vaddpd256lane3rawinexactkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:4020000000000000:0;");
    RunFpieeeCase(ExePath, "vaddpsrawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddpsrawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddps256rawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "memvaddps256rawinexactexecute", "raw:c000008f:0:0:1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:0:1;");
    RunFpieeeCase(ExePath, "vaddpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:404000003fa66667:0;");
    RunFpieeeCase(ExePath, "vaddpshighrawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:40e0000040a00000:0;");
    RunFpieeeCase(ExePath, "vaddps256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:404000003fa66667:0;");
    RunFpieeeCase(ExePath, "vaddps256lane4rawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:41100000:0;");
    RunFpieeeCase(ExePath, "vaddps256lane5rawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:41300000:0;");
    RunFpieeeCase(ExePath, "vaddps256lane6rawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:41500000:0;");
    RunFpieeeCase(ExePath, "vaddps256lane7rawinexactkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:41700000:0;");
    RunFpieeeCase(ExePath, "vsubpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f8000003f666667:0;");
    RunFpieeeCase(ExePath, "vsubps256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f8000003f666667:0;");
    RunFpieeeCase(ExePath, "vmulpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:3f8000003f9ae148:0;");
    RunFpieeeCase(ExePath, "vmulps256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:60000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc8c3f0000000000000000000000000100000000000000000000000000000048e19a3f00000000000000000000000001000000000000000000000000000000:3f8000003f9ae148:0;");
    RunFpieeeCase(ExePath, "vdivpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:80000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:3f800000406aaaaa:0;");
    RunFpieeeCase(ExePath, "vdivps256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:80000000010000000900000001000000cdcc8c3f000000000000000000000000010000000000000000000000000000009a99993e00000000000000000000000001000000000000000000000000000000aaaa6a4000000000000000000000000001000000000000000000000000000000:3f800000406aaaaa:0;");
    RunFpieeeCase(ExePath, "vsubpdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "vsubpd256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3fecccccccccccce:0;");
    RunFpieeeCase(ExePath, "vmulpdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "vmulpd256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:600000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999f13f0000000000000000030000000000000000000000000000005d8fc2f5285cf33f000000000000000003000000000000000000000000000000:3ff35c28f5c28f5d:0;");
    RunFpieeeCase(ExePath, "vdivpdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:400d555555555556:0;");
    RunFpieeeCase(ExePath, "vdivpd256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:800000000100000009000000010000009a9999999999f13f000000000000000003000000000000000000000000000000333333333333d33f0000000000000000030000000000000000000000000000005655555555550d40000000000000000003000000000000000000000000000000:400d555555555556:0;");
    RunFpieeeCase(ExePath, "vsqrtpsrawinexactkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:3f8000003fb504f3:0;");
    RunFpieeeCase(ExePath, "vsqrtps256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000040000000000000000000000000010000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000f304b53f00000000000000000000000001000000000000000000000000000000:3f8000003fb504f3:0;");
    RunFpieeeCase(ExePath, "vsqrtpdrawinexactkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "vsqrtpd256rawinexactkeepresume", "raw:c000008f:0:0:-1:1:a000000001000000090000000100000000000000000000400000000000000000030000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000cd3b7f669ea0f63f000000000000000003000000000000000000000000000000:3ff6a09e667f3bcd:0;");
    RunFpieeeCase(ExePath, "vminpsinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:3f8000003fc00000:0;");
    RunFpieeeCase(ExePath, "vminps256invalidrawkeepresume", "raw:c0000090:0:0:-1:1:000500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:3f8000003fc00000:0;");
    RunFpieeeCase(ExePath, "vmaxpsinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:200500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:400000003fc00000:0;");
    RunFpieeeCase(ExePath, "vmaxps256invalidrawkeepresume", "raw:c0000090:0:0:-1:1:200500001000000018000000100000000000c03f000000000000000000000000010000000000000000000000000000000100807f000000000000000000000000010000000000000000000000000000000000c03f00000000000000000000000000000000000000000000000000000000:400000003fc00000:0;");
    RunFpieeeCase(ExePath, "vminpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "vminpd256invalidrawkeepresume", "raw:c0000090:0:0:-1:1:00050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "vmaxpdinvalidrawkeepresume", "raw:c0000090:0:0:-1:1:20050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "vmaxpd256invalidrawkeepresume", "raw:c0000090:0:0:-1:1:20050000100000001800000010000000000000000000f83f000000000000000003000000000000000000000000000000010000000000f07f000000000000000003000000000000000000000000000000000000000000f83f000000000000000002000000000000000000000000000000:3ff8000000000000:0;");
    RunFpieeeCase(ExePath, "vaddsubps256lane4inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:400000003f666667:0;");
    RunFpieeeCase(ExePath, "vaddsubps256lane5inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666700000000:0;");
    RunFpieeeCase(ExePath, "vaddsubpd256lane2inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:400000003feccccc:0;");
    RunFpieeeCase(ExePath, "vaddsubpd256lane3inexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccc00000000:0;");
    RunFpieeeCase(ExePath, "vhaddps256lane4inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:400000003fa66667:0;");
    RunFpieeeCase(ExePath, "vhaddps256lane5inexactrawkeepresume", "raw:c000008f:0:0:-1:1:20000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766a63f00000000000000000000000001000000000000000000000000000000:3fa6666740000000:0;");
    RunFpieeeCase(ExePath, "vhaddpd256lane2inexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:400000003ff4cccc:0;");
    RunFpieeeCase(ExePath, "vhaddpd256lane3inexactrawkeepresume", "raw:c000008f:0:0:-1:1:200000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000cdccccccccccf43f000000000000000003000000000000000000000000000000:3ff4cccc40000000:0;");
    RunFpieeeCase(ExePath, "vhsubps256lane4inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f666667:0;");
    RunFpieeeCase(ExePath, "vhsubps256lane5inexactrawkeepresume", "raw:c000008f:0:0:-1:1:40000000010000000900000001000000cdcc8c3f00000000000000000000000001000000000000000000000000000000cdcc4c3e000000000000000000000000010000000000000000000000000000006766663f00000000000000000000000001000000000000000000000000000000:3f66666700000000:0;");
    RunFpieeeCase(ExePath, "vhsubpd256lane2inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3feccccc:0;");
    RunFpieeeCase(ExePath, "vhsubpd256lane3inexactrawkeepresume", "raw:c000008f:0:0:-1:1:400000000100000009000000010000009a9999999999f13f0000000000000000030000000000000000000000000000009a9999999999c93f000000000000000003000000000000000000000000000000ceccccccccccec3f000000000000000003000000000000000000000000000000:3feccccc00000000:0;");

}
