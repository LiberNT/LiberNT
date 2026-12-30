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
#define D_MINSUB  0x0000000000000001ULL
#define D_NMINSUB 0x8000000000000001ULL
#define D_1EM310  0x000012688b70e62bULL
#define D_N1EM310 0x800012688b70e62bULL
#define D_321M308 0x00171516d8909bffULL
#define D_N321M308 0x80171516d8909bffULL
#define D_322M308 0x0017277f6401822aULL
#define D_N322M308 0x8017277f6401822aULL
#define D_1EM300  0x01a56e1fc2f8f359ULL
#define D_N1EM300 0x81a56e1fc2f8f359ULL
#define D_M7445   0xc087410000000000ULL  /* -744.5 */
#define D_M7440   0xc087400000000000ULL  /* -744.0 */
#define D_EXP_DENTH 0xc0874046dfefd9d0ULL /* exp denormal threshold */
#define D_EXP_DENT1 0xc0874046dfefd9cfULL /* one ulp below it */
#define D_EXP_DENTP1 0xc0874046dfefd9d1ULL /* one ulp more negative than it */
#define D_EXP_MINTH 0xc0874910d52d3051ULL /* exp zero threshold */
#define D_EXP_MINM1 0xc0874910d52d3050ULL /* one ulp less negative than it */
#define D_HALF    0x3fe0000000000000ULL
#define D_Y1477_3125 0x4097154000000000ULL
#define D_Y1477_375  0x4097158000000000ULL
#define D_EXP_MINP1 0xc0874910d52d3052ULL
#define D_M7452   0xc087493333333333ULL
#define D_710     0x4086300000000000ULL
#define D_70978   0x40862e3d70a3d70aULL
#define D_E70978  0x7fefe9ce5c4c52b4ULL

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
    { Exp2,  "exp2(minsub)",    D_MINSUB, 0,      D_ONE,   ERRNO_KEPT, _SW_DENORMAL | _SW_INEXACT },
    { Exp2,  "exp2(-minsub)",   D_NMINSUB, 0,     D_ONE,   ERRNO_KEPT, _SW_DENORMAL | _SW_INEXACT },
    { Exp2,  "exp2(1e-310)",    D_1EM310, 0,      D_ONE,   ERRNO_KEPT, _SW_DENORMAL | _SW_INEXACT },
    { Exp2,  "exp2(-1e-310)",   D_N1EM310, 0,     D_ONE,   ERRNO_KEPT, _SW_DENORMAL | _SW_INEXACT },
    { Exp2,  "exp2(3.21e-308)", D_321M308, 0,     D_ONE,   ERRNO_KEPT, _SW_INEXACT },
    { Exp2,  "exp2(-3.21e-308)", D_N321M308, 0,   D_ONE,   ERRNO_KEPT, _SW_INEXACT },
    { Exp2,  "exp2(3.22e-308)", D_322M308, 0,     D_ONE,   ERRNO_KEPT, _SW_INEXACT },
    { Exp2,  "exp2(-3.22e-308)", D_N322M308, 0,   D_ONE,   ERRNO_KEPT, _SW_INEXACT },
    { Exp2,  "exp2(1e-300)",    D_1EM300, 0,      D_ONE,   ERRNO_KEPT, _SW_INEXACT },
    { Exp2,  "exp2(-1e-300)",   D_N1EM300, 0,     D_ONE,   ERRNO_KEPT, _SW_INEXACT },
    { Exp2F, "exp2f(qnan)",     F_QNAN,  0,       F_QNAN,  ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(snan)",     F_SNAN,  0,       F_QNAN,  ERRNO_KEPT, _SW_INVALID },
    { Exp2F, "exp2f(128)",      F_128,   0,       F_INF,   ERANGE,     _SW_OVERFLOW | _SW_INEXACT },
    { Exp2F, "exp2f(-150)",     F_M150,  0,       F_ZERO,  ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(-160)",     F_M160,  0,       F_ZERO,  ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(-140)",     F_M140,  0,       F_2M140, ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(-140.5)",   F_M1405, 0,       F_2M1405, ERRNO_KEPT, _SW_UNDERFLOW | _SW_INEXACT },
    { Exp2F, "exp2f(3)",        F_THREE, 0,       F_EIGHT, ERRNO_KEPT, 0 },
    { Exp2F, "exp2f(0.5)",      F_HALF,  0,       F_SQRT2, ERRNO_KEPT, _SW_INEXACT },

    { Exp,   "exp(zero-thresh+1)", D_EXP_MINP1, 0, D_ZERO, ERRNO_KEPT, _SW_UNDERFLOW | _SW_INEXACT },
    { Exp,   "exp(-745.2)",     D_M7452, 0,       D_ZERO,  ERRNO_KEPT, _SW_UNDERFLOW | _SW_INEXACT },
};

static double (__cdecl *volatile pExp)(double) = exp;
static double (__cdecl *volatile pExp2)(double) = exp2;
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

static ULONGLONG Call(const ROW *Row)
{
    switch (Row->Function)
    {
        case Exp:   return FromDouble(CallExp(Row->X));
        case Exp2:  return FromDouble(pExp2(ToDouble(Row->X)));
        case Pow:   return FromDouble(pPow(ToDouble(Row->X), ToDouble(Row->Y)));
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

    /* Windows WoW64 raises underflow on both sides of the deep-underflow transition and never sets ERANGE there */
    if (Row->Function == Pow && Row->X == D_HALF && (Row->Y == D_Y1477_3125 || Row->Y == D_Y1477_375))
    {
        *Status |= _SW_UNDERFLOW;
        *Errno = ERRNO_KEPT;
    }

    /* Measured on Windows 11 WoW64: the x87 paths diverge from the SSE2 behavior the rows pin.
       exp2 with a subnormal double result raises only the denormal load exception. */
    if (Row->Function == Exp2 && (Row->X == D_M1074 || Row->X == D_M1030))
        *Status &= ~(_SW_UNDERFLOW | _SW_INEXACT);
    /* exp2f with a subnormal float result raises denormal and inexact but not underflow */
    if (Row->Function == Exp2F && Row->X == F_M1405)
        *Status &= ~_SW_UNDERFLOW;
    /* A hard underflow to zero raises underflow and inexact and sets ERANGE */
    if ((Row->Function == Exp2 && Row->X == D_M1080) ||
        (Row->Function == Exp2F && (Row->X == F_M150 || Row->X == F_M160)))
    {
        *Status |= _SW_UNDERFLOW | _SW_INEXACT;
        *Errno = ERANGE;
    }
    /* The x87 f2xm1 path signals invalid for a signaling NaN input */
    if (Row->Function == Exp && Row->X == D_SNAN)
        *Status |= _SW_INVALID;
    /* The pinned NaN payloads use low payload bits; the x87 fyl2x/frndint pow
       sequence leaves inexact raised for them, including the quiet input. */
    if (Row->Function == Pow &&
        ((Row->X == D_QNAN && (Row->Y == D_ZERO || Row->Y == D_TWO)) ||
         (Row->X == D_SNAN && Row->Y == D_TWO)))
        *Status |= _SW_INEXACT;

    /* The x87 evaluation rounds the x*ln2 term through double precision:
       below DBL_MIN/ln2 = 3.2101e-308 the intermediate is a subnormal
       inexact result and Windows raises underflow; amd64 never does
       (measured x290/x291 on Windows 11). */
    if (Row->Function == Exp2 &&
        (Row->X == D_MINSUB || Row->X == D_NMINSUB ||
         Row->X == D_1EM310 || Row->X == D_N1EM310 ||
         Row->X == D_321M308 || Row->X == D_N321M308))
        *Status |= _SW_UNDERFLOW;
    /* Measured x299 on Windows 11 WoW64: at 3.21e-308 the x87 x*ln2
       intermediate is itself subnormal, and loading it raises the
       denormal exception in addition (raised 0x80003). */
    if (Row->Function == Exp2 && (Row->X == D_321M308 || Row->X == D_N321M308))
        *Status |= _SW_DENORMAL;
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
