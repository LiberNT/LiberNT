/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test result bits, errno and status flags of acosh, atanh, log1pf and log2 for NaN and domain inputs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

#define STATUS_MASK (_SW_INEXACT | _SW_UNDERFLOW | _SW_OVERFLOW | _SW_ZERODIVIDE | _SW_INVALID | _SW_DENORMAL)
#define ERRNO_KEPT (-1)

#define D_QNAN    0x7ff8000000000000ULL
#define D_QNANP   0x7ff8000000000123ULL
#define D_NQNAN   0xfff8000000000123ULL
#define D_SNAN    0x7ff0000000000001ULL
#define D_SNANQ   0x7ff8000000000001ULL
#define D_NSNAN   0xfff0000000000001ULL
#define D_ZERO    0x0000000000000000ULL
#define D_HALF    0x3fe0000000000000ULL
#define D_ONE     0x3ff0000000000000ULL
#define D_NONE    0xbff0000000000000ULL
#define D_TWO     0x4000000000000000ULL
#define D_NTWO    0xc000000000000000ULL
#define D_INF     0x7ff0000000000000ULL
#define D_NINF    0xfff0000000000000ULL

#define F_QNAN    0x7fc00000UL
#define F_QNANP   0x7fc00123UL
#define F_NQNAN   0xffc00000UL
#define F_SNAN    0x7f800001UL
#define F_SNANQ   0x7fc00001UL
#define F_NSNAN   0xff800001UL
#define F_ZERO    0x00000000UL
#define F_HALF    0x3f000000UL
#define F_ONE     0x3f800000UL
#define F_NONE    0xbf800000UL
#define F_TWO     0x40000000UL
#define F_NTWO    0xc0000000UL
#define F_TEN     0x41200000UL
#define F_INF     0x7f800000UL
#define F_NINF    0xff800000UL

typedef enum _FUNC
{
    Acosh,
    AcoshF,
    Atanh,
    AtanhF,
    Log1p,
    Log1pF,
    Log2,
    Log2F
} FUNC;

typedef struct _ROW
{
    FUNC Function;
    const char *Name;
    ULONGLONG X;
    ULONGLONG Expected;
    int Errno;
    unsigned int Status;
} ROW;

static const ROW Rows[] =
{
    { Acosh,  "acosh(0)",       D_ZERO,  D_QNAN,  EDOM,       _SW_INVALID },
    { Acosh,  "acosh(0.5)",     D_HALF,  D_QNAN,  EDOM,       _SW_INVALID },
    { Acosh,  "acosh(-inf)",    D_NINF,  D_QNAN,  EDOM,       _SW_INVALID },
    { Acosh,  "acosh(qnan)",    D_QNAN,  D_QNAN,  ERRNO_KEPT, 0 },
    { Acosh,  "acosh(qnan p)",  D_QNANP, D_QNANP, ERRNO_KEPT, 0 },
    { Acosh,  "acosh(-qnan)",   D_NQNAN, D_NQNAN, ERRNO_KEPT, 0 },
    { Acosh,  "acosh(snan)",    D_SNAN,  D_SNAN,  ERRNO_KEPT, 0 },
    { Acosh,  "acosh(1)",       D_ONE,   D_ZERO,  ERRNO_KEPT, 0 },
    { Acosh,  "acosh(inf)",     D_INF,   D_INF,   ERRNO_KEPT, 0 },
    { AcoshF, "acoshf(0)",      F_ZERO,  F_QNAN,  EDOM,       _SW_INVALID },
    { AcoshF, "acoshf(0.5)",    F_HALF,  F_QNAN,  EDOM,       _SW_INVALID },
    { AcoshF, "acoshf(-2)",     F_NTWO,  F_QNAN,  EDOM,       _SW_INVALID },
    { AcoshF, "acoshf(qnan)",   F_QNAN,  F_QNAN,  ERRNO_KEPT, 0 },
    { AcoshF, "acoshf(qnan p)", F_QNANP, F_QNANP, ERRNO_KEPT, 0 },
    { AcoshF, "acoshf(-qnan)",  F_NQNAN, F_NQNAN, ERRNO_KEPT, 0 },
    { AcoshF, "acoshf(snan)",   F_SNAN,  F_SNAN,  ERRNO_KEPT, 0 },
    { AcoshF, "acoshf(1)",      F_ONE,   F_ZERO,  ERRNO_KEPT, 0 },
    { AcoshF, "acoshf(inf)",    F_INF,   F_INF,   ERRNO_KEPT, 0 },
    { Atanh,  "atanh(2)",       D_TWO,   D_QNAN,  EDOM,       _SW_INVALID },
    { Atanh,  "atanh(-2)",      D_NTWO,  D_QNAN,  EDOM,       _SW_INVALID },
    { Atanh,  "atanh(inf)",     D_INF,   D_QNAN,  EDOM,       _SW_INVALID },
    { Atanh,  "atanh(1)",       D_ONE,   D_INF,   ERANGE,     _SW_ZERODIVIDE },
    { Atanh,  "atanh(-1)",      D_NONE,  D_NINF,  ERANGE,     _SW_ZERODIVIDE },
    { Atanh,  "atanh(qnan)",    D_QNANP, D_QNANP, ERRNO_KEPT, 0 },
    { Atanh,  "atanh(-qnan)",   D_NQNAN, D_NQNAN, ERRNO_KEPT, 0 },
    { Atanh,  "atanh(snan)",    D_SNAN,  D_SNAN,  ERRNO_KEPT, 0 },
    { Atanh,  "atanh(-snan)",   D_NSNAN, D_NSNAN, ERRNO_KEPT, 0 },
    { AtanhF, "atanhf(2)",      F_TWO,   F_QNAN,  EDOM,       _SW_INVALID },
    { AtanhF, "atanhf(10)",     F_TEN,   F_QNAN,  EDOM,       _SW_INVALID },
    { AtanhF, "atanhf(-2)",     F_NTWO,  F_QNAN,  EDOM,       _SW_INVALID },
    { AtanhF, "atanhf(1)",      F_ONE,   F_INF,   ERANGE,     _SW_ZERODIVIDE },
    { AtanhF, "atanhf(-1)",     F_NONE,  F_NINF,  ERANGE,     _SW_ZERODIVIDE },
    { AtanhF, "atanhf(qnan)",   F_QNANP, F_QNANP, ERRNO_KEPT, 0 },
    { AtanhF, "atanhf(-qnan)",  F_NQNAN, F_NQNAN, ERRNO_KEPT, 0 },
    { AtanhF, "atanhf(snan)",   F_SNAN,  F_SNAN,  ERRNO_KEPT, 0 },
    { Log1p,  "log1p(-2)",      D_NTWO,  D_QNAN,  EDOM,       _SW_INVALID },
    { Log1p,  "log1p(-1)",      D_NONE,  D_NINF,  ERANGE,     _SW_ZERODIVIDE },
    { Log1p,  "log1p(qnan)",    D_QNANP, D_QNANP, ERRNO_KEPT, 0 },
    { Log1p,  "log1p(-qnan)",   D_NQNAN, D_NQNAN, ERRNO_KEPT, 0 },
    { Log1p,  "log1p(snan)",    D_SNAN,  D_SNAN,  ERRNO_KEPT, 0 },
    { Log1p,  "log1p(-snan)",   D_NSNAN, D_NSNAN, ERRNO_KEPT, 0 },
    { Log1pF, "log1pf(-2)",     F_NTWO,  F_QNAN,  EDOM,       _SW_INVALID },
    { Log1pF, "log1pf(-inf)",   F_NINF,  F_QNAN,  EDOM,       _SW_INVALID },
    { Log1pF, "log1pf(-1)",     F_NONE,  F_NINF,  ERANGE,     _SW_ZERODIVIDE },
    { Log1pF, "log1pf(qnan)",   F_QNANP, F_QNANP, ERRNO_KEPT, 0 },
    { Log1pF, "log1pf(-qnan)",  F_NQNAN, F_NQNAN, ERRNO_KEPT, 0 },
    { Log1pF, "log1pf(snan)",   F_SNAN,  F_SNAN,  ERRNO_KEPT, 0 },
    { Log1pF, "log1pf(-snan)",  F_NSNAN, F_NSNAN, ERRNO_KEPT, 0 },
    { Log1pF, "log1pf(inf)",    F_INF,   F_INF,   ERRNO_KEPT, 0 },
    { Log2,   "log2(qnan)",     D_QNAN,  D_QNAN,  ERRNO_KEPT, 0 },
    { Log2,   "log2(qnan p)",   D_QNANP, D_QNANP, ERRNO_KEPT, 0 },
    { Log2,   "log2(-qnan)",    D_NQNAN, D_NQNAN, ERRNO_KEPT, 0 },
    { Log2,   "log2(snan)",     D_SNAN,  D_SNANQ, ERRNO_KEPT, 0 },
    { Log2,   "log2(inf)",      D_INF,   D_INF,   ERRNO_KEPT, 0 },
    { Log2F,  "log2f(qnan)",    F_QNAN,  F_QNAN,  ERRNO_KEPT, 0 },
    { Log2F,  "log2f(-qnan)",   F_NQNAN, F_NQNAN, ERRNO_KEPT, 0 },
    { Log2F,  "log2f(snan)",    F_SNAN,  F_SNANQ, ERRNO_KEPT, _SW_INVALID },
};

static double (__cdecl *volatile pAcosh)(double) = acosh;
static float (__cdecl *volatile pAcoshF)(float) = acoshf;
static double (__cdecl *volatile pAtanh)(double) = atanh;
static float (__cdecl *volatile pAtanhF)(float) = atanhf;
static double (__cdecl *volatile pLog1p)(double) = log1p;
static float (__cdecl *volatile pLog1pF)(float) = log1pf;
static double (__cdecl *volatile pLog2)(double) = log2;
static float (__cdecl *volatile pLog2F)(float) = log2f;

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

static ULONGLONG Call(const ROW *Row)
{
    switch (Row->Function)
    {
        case Acosh:  return FromDouble(pAcosh(ToDouble(Row->X)));
        case AcoshF: return FromFloat(pAcoshF(ToFloat(Row->X)));
        case Atanh:  return FromDouble(pAtanh(ToDouble(Row->X)));
        case AtanhF: return FromFloat(pAtanhF(ToFloat(Row->X)));
        case Log1p:  return FromDouble(pLog1p(ToDouble(Row->X)));
        case Log1pF: return FromFloat(pLog1pF(ToFloat(Row->X)));
        case Log2:   return FromDouble(pLog2(ToDouble(Row->X)));
        case Log2F:  return FromFloat(pLog2F(ToFloat(Row->X)));
    }
    return 0;
}

static void ExpectedFor(const ROW *Row, ULONGLONG *Expected, unsigned int *Status)
{
    *Expected = Row->Expected;
    *Status = Row->Status;

#ifdef _M_IX86
    /* On x86 a signaling NaN operand and result pass through st(0): loading it there quiets it and raises invalid */
    if (Row->Function == AcoshF || Row->Function == AtanhF || Row->Function == Log1pF || Row->Function == Log2F)
    {
        if ((Row->X & 0x7f800000) == 0x7f800000 && (Row->X & 0x007fffff) && !(Row->X & 0x00400000))
        {
            *Expected |= 0x00400000;
            *Status |= _SW_INVALID;
        }
    }
    else if ((Row->X & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL && (Row->X & 0x000fffffffffffffULL) &&
             !(Row->X & 0x0008000000000000ULL))
    {
        *Expected |= 0x0008000000000000ULL;
        *Status |= _SW_INVALID;
    }
#endif
}

START_TEST(nan_domain_status)
{
    unsigned int Index;
    unsigned int Status, ExpectedStatus;
    ULONGLONG Result, Expected;
    int Error;

    for (Index = 0; Index < ARRAYSIZE(Rows); Index++)
    {
        const ROW *Row = &Rows[Index];

        ExpectedFor(Row, &Expected, &ExpectedStatus);
        _clearfp();
        errno = ERRNO_KEPT;
        Result = Call(Row);
        Error = errno;
        Status = _statusfp() & STATUS_MASK;
        _clearfp();

        ok(Result == Expected, "%s returned %#I64x, expected %#I64x\n", Row->Name, Result, Expected);
        ok(Error == Row->Errno, "%s set errno to %d, expected %d\n", Row->Name, Error, Row->Errno);
        ok(Status == ExpectedStatus, "%s raised %#x, expected %#x\n", Row->Name, Status, ExpectedStatus);
    }
}
