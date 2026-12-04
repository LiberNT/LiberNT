/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _fpclass and _fpclassf
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <float.h>

typedef int (__cdecl *PFN_FPCLASS)(double);
typedef int (__cdecl *PFN_FPCLASSF)(float);
typedef int (__cdecl *PFN_FPCLASS_BITS)(unsigned __int64);

static PFN_FPCLASS p_fpclass;
static PFN_FPCLASSF p_fpclassf;
static int TestCase;

typedef struct _FPCLASS64_CASE {
    unsigned __int64 Bits;
    int Expected;
} FPCLASS64_CASE;

typedef struct _FPCLASS32_CASE {
    unsigned int Bits;
    int Expected;
} FPCLASS32_CASE;

static const FPCLASS64_CASE Cases64[] =
{
    { 0x0000000000000000, _FPCLASS_PZ },
    { 0x8000000000000000, _FPCLASS_NZ },
    { 0x0000000000000001, _FPCLASS_PD },
    { 0x8000000000000001, _FPCLASS_ND },
    { 0x000fffffffffffff, _FPCLASS_PD },
    { 0x800fffffffffffff, _FPCLASS_ND },
    { 0x0010000000000000, _FPCLASS_PN },
    { 0x8010000000000000, _FPCLASS_NN },
    { 0x3ff0000000000000, _FPCLASS_PN },
    { 0xbff0000000000000, _FPCLASS_NN },
    { 0x7ff0000000000000, _FPCLASS_PINF },
    { 0xfff0000000000000, _FPCLASS_NINF },
    { 0x7ff0000000000001, _FPCLASS_SNAN },
    { 0xfff0000000000001, _FPCLASS_SNAN },
    { 0x7ff7ffffffffffff, _FPCLASS_SNAN },
    { 0x7ff8000000000000, _FPCLASS_QNAN },
    { 0xfff8000000000000, _FPCLASS_QNAN },
    { 0x7fffffffffffffff, _FPCLASS_QNAN },
    { 0xffffffffffffffff, _FPCLASS_QNAN },
};

static const FPCLASS32_CASE Cases32[] =
{
    { 0x00000000, _FPCLASS_PZ },
    { 0x80000000, _FPCLASS_NZ },
    { 0x00000001, _FPCLASS_PD },
    { 0x80000001, _FPCLASS_ND },
    { 0x007fffff, _FPCLASS_PD },
    { 0x807fffff, _FPCLASS_ND },
    { 0x00800000, _FPCLASS_PN },
    { 0x80800000, _FPCLASS_NN },
    { 0x3f800000, _FPCLASS_PN },
    { 0xbf800000, _FPCLASS_NN },
    { 0x7f800000, _FPCLASS_PINF },
    { 0xff800000, _FPCLASS_NINF },
    { 0x7f800001, _FPCLASS_SNAN },
    { 0xff800001, _FPCLASS_SNAN },
    { 0x7fbfffff, _FPCLASS_SNAN },
    { 0x7fc00000, _FPCLASS_QNAN },
    { 0xffc00000, _FPCLASS_QNAN },
    { 0x7fffffff, _FPCLASS_QNAN },
    { 0xffffffff, _FPCLASS_QNAN },
};

static void
Check64(const FPCLASS64_CASE *Case)
{
    union { unsigned __int64 Bits; double Value; } Input;
    int Result;
    int CaseNo = ++TestCase;

    Input.Bits = Case->Bits;
#if defined(_M_IX86)
    /* An x87 load quiets a signaling NaN, so the cdecl argument is written as its bit pattern */
    Result = ((PFN_FPCLASS_BITS)p_fpclass)(Case->Bits);
#else
    Result = p_fpclass(Input.Value);
#endif
    trace("case %d bits64 %I64x result %d\n", CaseNo, Case->Bits, Result);
    ok(Result == Case->Expected, "case %d bits64 %I64x result %d, expected %d\n",
       CaseNo, Case->Bits, Result, Case->Expected);
}

static void
Check32(const FPCLASS32_CASE *Case)
{
    union { unsigned int Bits; float Value; } Input;
    int Result;
    int CaseNo = ++TestCase;

    Input.Bits = Case->Bits;
    Result = p_fpclassf(Input.Value);
    trace("case %d bits32 %x result %d\n", CaseNo, Case->Bits, Result);
    ok(Result == Case->Expected, "case %d bits32 %x result %d, expected %d\n",
       CaseNo, Case->Bits, Result, Case->Expected);
}

START_TEST(_fpclass)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    unsigned int i;
    SYSTEM_INFO system;

    GetSystemInfo(&system);
    p_fpclass = (PFN_FPCLASS)GetProcAddress(Msvcrt, "_fpclass");
    p_fpclassf = (PFN_FPCLASSF)GetProcAddress(Msvcrt, "_fpclassf");
    ok(p_fpclass != NULL, "_fpclass is not exported\n");
    ok((p_fpclassf != NULL) == (system.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_INTEL),
       "Unexpected _fpclassf availability for processor architecture %u\n", system.wProcessorArchitecture);
    if (!p_fpclass)
        return;

    for (i = 0; i < ARRAY_SIZE(Cases64); i++)
        Check64(&Cases64[i]);
    if (p_fpclassf)
        for (i = 0; i < ARRAY_SIZE(Cases32); i++)
            Check32(&Cases32[i]);
}
