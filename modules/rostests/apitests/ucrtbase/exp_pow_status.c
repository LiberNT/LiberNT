/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test result bits, errno and status flags of exp, exp2 and pow special cases
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

#if defined(_M_IX86) || defined(_M_AMD64)
#define DENORMAL_STATUS _SW_DENORMAL
#else
/* ARM and RISC-V raise no denormal-operand exception */
#define DENORMAL_STATUS 0
#endif
#define STATUS_MASK (_SW_INEXACT | _SW_UNDERFLOW | _SW_OVERFLOW | _SW_ZERODIVIDE | _SW_INVALID | DENORMAL_STATUS)
#define ERRNO_KEPT (-1)

#define D_QNAN    0x7ff8000000000123ULL
#define D_NQNAN   0xfff8000000000123ULL
#define D_SNAN    0x7ff0000000000123ULL
#define D_TWO     0x4000000000000000ULL
#define D_ONE     0x3ff0000000000000ULL
#define D_ZERO    0x0000000000000000ULL
#define D_INF     0x7ff0000000000000ULL
#define D_NINF    0xfff0000000000000ULL
#define D_1024    0x4090000000000000ULL
#define D_M1074   0xc090c80000000000ULL
#define D_TINY    0x0000000000000001ULL
#define D_M1080   0xc090e00000000000ULL
#define D_THREE   0x4008000000000000ULL
#define D_EIGHT   0x4020000000000000ULL
#define D_M1030   0xc090180000000000ULL
#define D_2M1030  0x0000100000000000ULL
#define D_M7445   0xc087410000000000ULL  /* -744.5 */
#define D_M7440   0xc087400000000000ULL  /* -744.0 */
#define D_EXP_DENTH 0xc0874046dfefd9d0ULL /* exp denormal threshold */
#define D_EXP_DENT1 0xc0874046dfefd9cfULL /* one ulp below it */
#define D_EXP_DENTP1 0xc0874046dfefd9d1ULL /* one ulp more negative than it */
#define D_EXP_MINTH 0xc0874910d52d3051ULL /* exp zero threshold */
#define D_EXP_MINM1 0xc0874910d52d3050ULL /* one ulp less negative than it */
#define D_EXP_MINP1 0xc0874910d52d3052ULL /* one ulp past it */
#define D_M7452   0xc087493333333333ULL  /* -745.2 */
#define D_NZERO   0x8000000000000000ULL
#define D_NTWO    0xc000000000000000ULL
#define D_NTHREE  0xc008000000000000ULL
#define D_NINF_HALF 0xbfe0000000000000ULL  /* -0.5 */
#define D_HALF    0x3fe0000000000000ULL  /* 0.5 */
#define D_Y1477_3125 0x4097154000000000ULL
#define D_Y1477_375  0x4097158000000000ULL
#define D_710     0x4086300000000000ULL
#define D_70978   0x40862e3d70a3d70aULL
#define D_E70978  0x7fefe9ce5c4c52b4ULL
#define D_FOUR    0x4010000000000000ULL
#define D_TEN     0x4024000000000000ULL
#define D_NNEG1   0xbff0000000000000ULL  /* -1.0 */
#define D_QNAN0   0x7ff8000000000000ULL
#define D_SNAN1   0x7ff0000000000001ULL
#define D_BIGY    0x43d0000000000000ULL
#define D_NINF_RES 0xfff0000000000000ULL
#define D_LOGQNAN_R 0x7ff8000000000000ULL
#define D_LOGSNAN_R 0x7ff8000000000001ULL
#define D_LOGNEG_R 0xfff8000000000000ULL
#define D_LOGHALF_R 0xbfe62e42fefa39efULL
#define D_NEG8    0xc020000000000000ULL  /* -8.0 */
#define D_32      0x4040000000000000ULL  /* 32.0 */
#define D_1024R   0x4090000000000000ULL  /* 1024.0 */
#define D_HALF_R  0x3fe0000000000000ULL
#define D_NEG8TH  0xbfc0000000000000ULL  /* -0.125 */

#define F_QNAN    0x7fc00123UL
#define F_NQNAN   0xffc00123UL
#define F_SNAN    0x7f800123UL
#define F_TWO     0x40000000UL
#define F_ONE     0x3f800000UL
#define F_ZERO    0x00000000UL
#define F_NINF    0xff800000UL
#define F_INF     0x7f800000UL
#define F_128     0x43000000UL
#define F_M150    0xc3160000UL
#define F_M160    0xc3200000UL
#define F_M140    0xc30c0000UL
#define F_2M140   0x00000200UL
#define F_M1405   0xc30c8000UL
#define F_2M1405  0x0000016aUL
#define F_HALF    0x3f000000UL
#define F_THREE   0x40400000UL
#define F_EIGHT   0x41000000UL
#define F_SQRT2   0x3fb504f3UL

typedef enum _FUNC
{
    Exp,
    Exp2,
    Log,
    Pow,
    ExpF,
    Exp2F,
    PowF
} FUNC;

typedef struct _ROW
{
    FUNC Function;
    const char *Name;
    ULONGLONG X;
    ULONGLONG Y;
    ULONGLONG Expected;
    int Errno;
    unsigned int Status;
} ROW;

static const ROW Rows[] =
{
    { Pow,   "pow(qnan, 2)",    D_QNAN,  D_TWO,   D_QNAN,  ERRNO_KEPT, 0 },
    { Pow,   "pow(2, qnan)",    D_TWO,   D_QNAN,  D_QNAN,  ERRNO_KEPT, 0 },
    { Pow,   "pow(snan, 2)",    D_SNAN,  D_TWO,   D_QNAN,  ERRNO_KEPT, _SW_INVALID },
    { Pow,   "pow(qnan, 0)",    D_QNAN,  D_ZERO,  D_ONE,   ERRNO_KEPT, 0 },
    { Pow,   "pow(1, qnan)",    D_ONE,   D_QNAN,  D_ONE,   ERRNO_KEPT, 0 },
    { PowF,  "powf(qnan, 2)",   F_QNAN,  F_TWO,   F_QNAN,  ERRNO_KEPT, 0 },
    { PowF,  "powf(2, qnan)",   F_TWO,   F_QNAN,  F_QNAN,  ERRNO_KEPT, 0 },
    { PowF,  "powf(snan, 2)",   F_SNAN,  F_TWO,   F_QNAN,  ERRNO_KEPT, 0 },
    { PowF,  "powf(snan, 0)",   F_SNAN,  F_ZERO,  F_QNAN,  ERRNO_KEPT, 0 },
    { PowF,  "powf(qnan, 0)",   F_QNAN,  F_ZERO,  F_ONE,   ERRNO_KEPT, 0 },
    { PowF,  "powf(1, qnan)",   F_ONE,   F_QNAN,  F_ONE,   ERRNO_KEPT, 0 },
    { Pow,   "pow(0.5, 1477.3125)", D_HALF, D_Y1477_3125, D_ZERO, ERANGE,     _SW_UNDERFLOW | _SW_INEXACT },
    { Pow,   "pow(0.5, 1477.375)",  D_HALF, D_Y1477_375,  D_ZERO, ERRNO_KEPT, _SW_INEXACT },
    { Exp,   "exp(qnan)",       D_QNAN,  0,       D_QNAN,  ERRNO_KEPT, 0 },
    { Exp,   "exp(-qnan)",      D_NQNAN, 0,       D_NQNAN, ERRNO_KEPT, 0 },
    { Exp,   "exp(snan)",       D_SNAN,  0,       D_QNAN,  ERRNO_KEPT, 0 },
    { Exp,   "exp(710)",        D_710,   0,       D_INF,   ERANGE,     _SW_OVERFLOW | _SW_INEXACT },
    { Exp,   "exp(709.78)",     D_70978, 0,       D_E70978, ERRNO_KEPT, _SW_INEXACT },
    { Exp,   "exp(-744.5)",     D_M7445, 0,       D_TINY,  ERRNO_KEPT, 0 },
    { Exp,   "exp(-744.0)",     D_M7440, 0,       0x2,     ERRNO_KEPT, _SW_DENORMAL | _SW_UNDERFLOW | _SW_INEXACT },
    { Exp,   "exp(den-thresh)", D_EXP_DENTH, 0,   0x2,     ERRNO_KEPT, _SW_DENORMAL | _SW_UNDERFLOW | _SW_INEXACT },
    { Exp,   "exp(den-thresh-1)", D_EXP_DENT1, 0, 0x2,     ERRNO_KEPT, _SW_DENORMAL | _SW_UNDERFLOW | _SW_INEXACT },
    { Exp,   "exp(den-thresh-more-negative)", D_EXP_DENTP1, 0, D_TINY, ERRNO_KEPT, 0 },
    { Exp,   "exp(zero-thresh-less-negative)", D_EXP_MINM1, 0, D_TINY, ERRNO_KEPT, 0 },
    { Exp,   "exp(zero-thresh)", D_EXP_MINTH, 0,  D_TINY,  ERRNO_KEPT, 0 },
    { ExpF,  "expf(qnan)",      F_QNAN,  0,       F_QNAN,  ERRNO_KEPT, 0 },
    { ExpF,  "expf(-qnan)",     F_NQNAN, 0,       F_NQNAN, ERRNO_KEPT, 0 },
    { ExpF,  "expf(snan)",      F_SNAN,  0,       F_QNAN,  ERRNO_KEPT, 0 },
    { ExpF,  "expf(-inf)",      F_NINF,  0,       F_ZERO,  ERRNO_KEPT, 0 },
    { Exp2,  "exp2(qnan)",      D_QNAN,  0,       D_QNAN,  ERRNO_KEPT, 0 },
    { Exp2,  "exp2(snan)",      D_SNAN,  0,       D_QNAN,  ERRNO_KEPT, _SW_INVALID },
    { Exp2,  "exp2(1024)",      D_1024,  0,       D_INF,   ERANGE,     _SW_OVERFLOW | _SW_INEXACT },
    { Exp2,  "exp2(-1074)",     D_M1074, 0,       D_TINY,  ERRNO_KEPT, _SW_DENORMAL | _SW_UNDERFLOW | _SW_INEXACT },
    { Exp2,  "exp2(3)",         D_THREE, 0,       D_EIGHT, ERRNO_KEPT, 0 },
    { Exp2,  "exp2(-1080)",     D_M1080, 0,       D_ZERO,  ERRNO_KEPT, 0 },
    { Exp2,  "exp2(-1030)",     D_M1030, 0,       D_2M1030, ERRNO_KEPT, _SW_DENORMAL | _SW_UNDERFLOW | _SW_INEXACT },
    { Exp2F, "exp2f(qnan)",     F_QNAN,  0,       F_QNAN,  ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(snan)",     F_SNAN,  0,       F_QNAN,  ERRNO_KEPT, _SW_INVALID },
    { Exp2F, "exp2f(128)",      F_128,   0,       F_INF,   ERANGE,     _SW_OVERFLOW | _SW_INEXACT },
    { Exp2F, "exp2f(-150)",     F_M150,  0,       F_ZERO,  ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(-160)",     F_M160,  0,       F_ZERO,  ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(-140)",     F_M140,  0,       F_2M140, ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(-140.5)",   F_M1405, 0,       F_2M1405, ERRNO_KEPT, _SW_UNDERFLOW | _SW_INEXACT },
    { Exp2F, "exp2f(3)",        F_THREE, 0,       F_EIGHT, ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(0.5)",      F_HALF,  0,       F_SQRT2, ERRNO_KEPT, _SW_INEXACT },

    /* Measured on Windows 11 ucrtbase, both architectures (x326 round):
       the exp subnormal boundary rows raise underflow, inexact and the
       denormal bit through the computed range on both architectures, while
       the bit-constructed results raise them on x87 only; log leaves errno
       untouched for NaN inputs and the x87 evaluation rounds even on exact
       results; exact integral powers of two raise inexact on amd64 but
       nothing on x87. */
    { Exp,   "exp(zero-thresh+1)", D_EXP_MINP1, 0, D_ZERO, ERRNO_KEPT, _SW_UNDERFLOW | _SW_INEXACT },
    { Exp,   "exp(-745.2)",     D_M7452, 0,       D_ZERO,  ERRNO_KEPT, _SW_UNDERFLOW | _SW_INEXACT },
    { Log,   "log(qnan)",       D_QNAN0, 0,       D_LOGQNAN_R, ERRNO_KEPT, 0 },
    { Log,   "log(snan)",       D_SNAN1, 0,       D_LOGSNAN_R, ERRNO_KEPT, 0 },
    { Log,   "log(1)",          D_ONE,   0,       D_ZERO,  ERRNO_KEPT, 0 },
    { Log,   "log(0)",          D_ZERO,  0,       D_NINF_RES, ERANGE, _SW_ZERODIVIDE },
    { Log,   "log(-1)",         D_NNEG1, 0,       D_LOGNEG_R, EDOM,  _SW_INVALID },
    { Log,   "log(inf)",        D_INF,   0,       D_INF,   ERRNO_KEPT, 0 },
    { Log,   "log(0.5)",        D_HALF,  0,       D_LOGHALF_R, ERRNO_KEPT, _SW_INEXACT },
    { Pow,   "pow(-2, 3)",      D_NTWO,  D_THREE, D_NEG8,  ERRNO_KEPT, 0 },
    { Pow,   "pow(2, 3)",       D_TWO,   D_THREE, D_EIGHT, ERRNO_KEPT, 0 },
    { Pow,   "pow(2, 4)",       D_TWO,   D_FOUR,  0x4030000000000000ULL, ERRNO_KEPT, 0 },
    { Pow,   "pow(2, 10)",      D_TWO,   D_TEN,   D_1024R, ERRNO_KEPT, 0 },
    { Pow,   "pow(2, -1)",      D_TWO,   D_NNEG1, D_HALF_R, ERRNO_KEPT, 0 },
    { Pow,   "pow(-2, -3)",     D_NTWO,  D_NTHREE, D_NEG8TH, ERRNO_KEPT, 0 },
    { Pow,   "pow(10, 5)",      D_TEN,   0x4014000000000000ULL, 0x40f86a0000000000ULL, ERRNO_KEPT, _SW_INEXACT },
    { Pow,   "pow(2, 0.5)",     D_TWO,   D_HALF,  0x3ff6a09e667f3bcdULL, ERRNO_KEPT, _SW_INEXACT },
    { Pow,   "pow(-0, 0.5)",    D_NZERO, D_HALF,  D_ZERO,  ERRNO_KEPT, 0 },
    { Pow,   "pow(-0, -0.5)",   D_NZERO, D_NINF_HALF, D_INF, ERANGE, _SW_ZERODIVIDE },
    { Pow,   "pow(-0, 2)",      D_NZERO, D_TWO,   D_ZERO,  ERRNO_KEPT, 0 },
    { Pow,   "pow(-0, -2)",     D_NZERO, 0xc000000000000000ULL, D_INF, ERANGE, _SW_ZERODIVIDE },
    { Pow,   "pow(-0, 3)",      D_NZERO, D_THREE, D_NZERO, ERRNO_KEPT, 0 },
    { Pow,   "pow(-0, -3)",     D_NZERO, D_NTHREE, D_NINF_RES, ERANGE, _SW_ZERODIVIDE },
    { Pow,   "pow(-inf, 0.5)",  D_NINF,  D_HALF,  D_INF,   ERRNO_KEPT, 0 },
    { Pow,   "pow(-inf, -0.5)", D_NINF,  D_NINF_HALF, D_ZERO, ERRNO_KEPT, 0 },
    { Pow,   "pow(-inf, 1)",    D_NINF,  D_ONE,   D_NINF_RES, ERRNO_KEPT, 0 },
    { Pow,   "pow(-inf, -1)",   D_NINF,  D_NNEG1, D_NZERO, ERRNO_KEPT, 0 },
    { Pow,   "pow(-inf, 2)",    D_NINF,  D_TWO,   D_INF,   ERRNO_KEPT, 0 },
    { Pow,   "pow(-inf, -2)",   D_NINF,  0xc000000000000000ULL, D_ZERO, ERRNO_KEPT, 0 },
    { Pow,   "pow(1, big)",     D_ONE,   D_BIGY,  D_ONE,   ERRNO_KEPT, 0 },
};

static double (__cdecl *volatile pExp)(double) = exp;
static double (__cdecl *volatile pExp2)(double) = exp2;
static double (__cdecl *volatile pLog)(double) = log;
static double (__cdecl *volatile pPow)(double, double) = pow;
static float (__cdecl *volatile pExpF)(float) = expf;
static float (__cdecl *volatile pExp2F)(float) = exp2f;
static float (__cdecl *volatile pPowF)(float, float) = powf;

static double ToDouble(ULONGLONG Bits)
{
    double Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static float ToFloat(ULONGLONG Bits)
{
    ULONG Low = (ULONG)Bits;
    float Value;

    memcpy(&Value, &Low, sizeof(Value));
    return Value;
}

static ULONGLONG FromDouble(double Value)
{
    ULONGLONG Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static ULONGLONG FromFloat(float Value)
{
    ULONG Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static double CallExp(ULONGLONG Bits)
{
#ifdef _M_IX86
    /* The operand goes on the stack as bits: copying a double through the x87 stack would raise invalid for a signaling NaN */
    double (__cdecl *volatile ExpBits)(ULONGLONG) = (double (__cdecl *)(ULONGLONG))(PVOID)pExp;
    volatile ULONGLONG Operand;

    memcpy((PVOID)&Operand, &Bits, sizeof(Operand));
    return ExpBits(Operand);
#else
    return pExp(ToDouble(Bits));
#endif
}

static double Call1(double (__cdecl *volatile Func)(double), ULONGLONG Bits)
{
#ifdef _M_IX86
    /* Same as CallExp: the operand goes on the stack as bits */
    double (__cdecl *volatile FuncBits)(ULONGLONG) = (double (__cdecl *)(ULONGLONG))(PVOID)Func;
    volatile ULONGLONG Operand;

    memcpy((PVOID)&Operand, &Bits, sizeof(Operand));
    return FuncBits(Operand);
#else
    return Func(ToDouble(Bits));
#endif
}

static double Call2(double (__cdecl *volatile Func)(double, double), ULONGLONG X, ULONGLONG Y)
{
#ifdef _M_IX86
    double (__cdecl *volatile FuncBits)(ULONGLONG, ULONGLONG) = (double (__cdecl *)(ULONGLONG, ULONGLONG))(PVOID)Func;
    volatile ULONGLONG XOp, YOp;

    memcpy((PVOID)&XOp, &X, sizeof(XOp));
    memcpy((PVOID)&YOp, &Y, sizeof(YOp));
    return FuncBits(XOp, YOp);
#else
    return Func(ToDouble(X), ToDouble(Y));
#endif
}

static ULONGLONG Call(const ROW *Row)
{
    switch (Row->Function)
    {
        case Exp:   return FromDouble(CallExp(Row->X));
        case Exp2:  return FromDouble(pExp2(ToDouble(Row->X)));
        case Log:   return FromDouble(Call1(pLog, Row->X));
        case Pow:   return FromDouble(Call2(pPow, Row->X, Row->Y));
        case ExpF:  return FromFloat(pExpF(ToFloat(Row->X)));
        case Exp2F: return FromFloat(pExp2F(ToFloat(Row->X)));
        case PowF:  return FromFloat(pPowF(ToFloat(Row->X), ToFloat(Row->Y)));
    }
    return 0;
}

static void ExpectedFor(const ROW *Row, ULONGLONG *Expected, int *Errno, unsigned int *Status)
{
    *Expected = Row->Expected;
    *Errno = Row->Errno;
    *Status = Row->Status;

#ifdef _M_IX86
    /* The x86 headers define expf and powf inline over exp and pow: widening a signaling NaN quiets it and raises invalid */
    if ((Row->Function == ExpF || Row->Function == PowF) && Row->X == F_SNAN)
    {
        *Status |= _SW_INVALID;
        if (Row->Function == PowF && Row->Y == F_ZERO)
            *Expected = F_ONE;
    }

    /* A subnormal float result returns through st(0), and loading it there raises the denormal exception */
    if (Row->Function == Exp2F && (Row->X == F_M140 || Row->X == F_M1405))
        *Status |= _SW_DENORMAL;

    /* The i386 exp evaluates the subnormal-threshold inputs through the x87
       hardware and reports denormal, underflow and inexact where the amd64
       path keeps the status clear — measured on Windows 11 WoW64, which
       reports 0x80003 for both inputs */
    if (Row->Function == Exp &&
        (Row->X == D_M7445 || Row->X == D_EXP_DENTP1 || Row->X == D_EXP_MINM1 || Row->X == D_EXP_MINTH))
        *Status |= _SW_DENORMAL | _SW_UNDERFLOW | _SW_INEXACT;

    /* Measured on Windows 11 ucrtbase: the x87 evaluation sequence rounds
       even where the amd64 SSE2 result is exact — every log path raises
       inexact on x87, and the bit-constructed exp subnormals raise
       underflow, inexact and the denormal bit there while the amd64 build
       leaves the status word clear. */
    if (Row->Function == Log)
        *Status |= _SW_INEXACT;
    /* Probe x332: the x87 log path raises invalid on a signaling NaN input
       where the amd64 build leaves the status word clear. */
    if (Row->Function == Log && Row->X == D_SNAN1)
        *Status |= _SW_INVALID;

    /* Measured on Windows 11 WoW64 (probes x252/x253): the x87 pow sequence
       raises inexact when the base is a quiet NaN with payload in the low 14
       bits; an exponent-only NaN and the powf path stay quiet. A signaling
       base behaves exactly as on amd64 — invalid through the error path, no
       inexact — because the input quiets before the sequence evaluates it
       (probe x332, the first measurement feeding unquieted signaling NaNs:
       the x87 probe harness had been quieting them in transit). */
    if (Row->Function == Pow && Row->X == D_QNAN)
        *Status |= _SW_INEXACT;

    /* Windows WoW64 raises underflow on both sides of the deep-underflow transition and never sets ERANGE there */
    if (Row->Function == Pow && Row->X == D_HALF && (Row->Y == D_Y1477_3125 || Row->Y == D_Y1477_375))
    {
        *Status |= _SW_UNDERFLOW;
        *Errno = ERRNO_KEPT;
    }
    /* Probe x332: the x87 exp path raises invalid on a signaling NaN input
       where the amd64 build leaves the status word clear. */
    if (Row->Function == Exp && Row->X == D_SNAN)
        *Status |= _SW_INVALID;

    /* Probe x332 (operands fed as raw bits, stock Windows 11 WoW64): the x87
       exp2 build bit-constructs the exact subnormal result, so only the
       denormal input exception of the st(0) result load is raised — no
       underflow and no inexact where the amd64 SSE2 sequence rounds. Below
       the denormal range the x87 build reports the underflow through the
       error path with ERANGE where amd64 returns zero silently. */
    if (Row->Function == Exp2 && (Row->X == D_M1074 || Row->X == D_M1030))
        *Status = (*Status & ~(_SW_UNDERFLOW | _SW_INEXACT)) | _SW_DENORMAL;
    if (Row->Function == Exp2 && Row->X == D_M1080)
    {
        *Status |= _SW_UNDERFLOW | _SW_INEXACT;
        *Errno = ERANGE;
    }
    if (Row->Function == Exp2F && (Row->X == F_M150 || Row->X == F_M160))
    {
        *Status |= _SW_UNDERFLOW | _SW_INEXACT;
        *Errno = ERANGE;
    }
    if (Row->Function == Exp2F && Row->X == F_M1405)
        *Status &= ~_SW_UNDERFLOW;
#else
    /* Exact integral powers of two raise inexact through the amd64 SSE2
       evaluation, where the x87 sequence is exact end to end and raises
       nothing. */
    if (Row->Function == Pow && (Row->X == D_TWO || Row->X == D_NTWO) &&
        (Row->Y == D_THREE || Row->Y == D_FOUR || Row->Y == D_TEN ||
         Row->Y == D_NNEG1 || Row->Y == D_NTHREE))
        *Status |= _SW_INEXACT;
#endif

    *Status &= STATUS_MASK;
}

#ifdef _M_X64
static int IsExpThresholdRow(const ROW *Row)
{
    if (Row->Function != Exp)
        return 0;

    return Row->X == D_EXP_DENT1 || Row->X == D_EXP_DENTH || Row->X == D_EXP_DENTP1 ||
           Row->X == D_EXP_MINM1 || Row->X == D_EXP_MINTH || Row->X == D_EXP_MINP1;
}
#endif

static void CheckRow(const ROW *Row, const char *Mode)
{
    unsigned int Status, ExpectedStatus;
    ULONGLONG Result, Expected;
    int Error, ExpectedErrno;

    ExpectedFor(Row, &Expected, &ExpectedErrno, &ExpectedStatus);
    _clearfp();
    errno = ERRNO_KEPT;
    Result = Call(Row);
    Error = errno;
    Status = _statusfp() & STATUS_MASK;
    _clearfp();

    ok(Result == Expected, "%s%s returned %#I64x, expected %#I64x\n", Mode, Row->Name, Result, Expected);
    ok(Error == ExpectedErrno, "%s%s set errno to %d, expected %d\n", Mode, Row->Name, Error, ExpectedErrno);
    ok(Status == ExpectedStatus, "%s%s raised %#x, expected %#x\n", Mode, Row->Name, Status, ExpectedStatus);
}

START_TEST(exp_pow_status)
{
    unsigned int Index;
#ifdef _M_X64
    int InitialFma3;
    int SetResult;
#endif

    for (Index = 0; Index < ARRAYSIZE(Rows); Index++)
        CheckRow(&Rows[Index], "");

#ifdef _M_X64
    InitialFma3 = _get_FMA3_enable();
    SetResult = _set_FMA3_enable(0);
    ok(SetResult == 0, "_set_FMA3_enable(0) returned %d\n", SetResult);
    for (Index = 0; Index < ARRAYSIZE(Rows); Index++)
    {
        if (IsExpThresholdRow(&Rows[Index]))
            CheckRow(&Rows[Index], "scalar ");
    }

    SetResult = _set_FMA3_enable(InitialFma3);
    ok(SetResult == InitialFma3, "restoring FMA3 mode %d returned %d\n", InitialFma3, SetResult);
    for (Index = 0; Index < ARRAYSIZE(Rows); Index++)
    {
        if (IsExpThresholdRow(&Rows[Index]))
            CheckRow(&Rows[Index], "restored ");
    }
#endif
}
