/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _initterm_e
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <string.h>
#include <windows.h>

typedef int (__cdecl *INITTERM_E_FN)(_PIFV *, _PIFV *);

static int Calls;
static int Sequence[8];

static void Record(int Value)
{
    if (Calls < 8)
        Sequence[Calls] = Value;
    ++Calls;
}

static void ResetCalls(void)
{
    Calls = 0;
    memset(Sequence, 0, sizeof(Sequence));
}

static int __cdecl InitZeroA(void) { Record(1); return 0; }
static int __cdecl InitZeroB(void) { Record(2); return 0; }
static int __cdecl InitZeroC(void) { Record(3); return 0; }
static int __cdecl InitFail44(void) { Record(4); return 44; }
static int __cdecl InitFailNegative(void) { Record(5); return -7; }

START_TEST(runtime_initterm_e)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    INITTERM_E_FN InittermE;
    _PIFV Initializers[] = { InitZeroA, NULL, InitZeroB, InitZeroC };
    _PIFV Fail44[] = { InitZeroA, InitFail44, InitZeroC };
    _PIFV FailNegative[] = { InitFailNegative, InitZeroC };
    _PIFV Empty[] = { NULL };
    int Result;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    InittermE = (INITTERM_E_FN)GetProcAddress(Ucrtbase, "_initterm_e");
    ok(InittermE != NULL, "_initterm_e is not exported\n");
    if (InittermE == NULL)
        return;

    ResetCalls();
    errno = 7;
    Result = InittermE(Initializers, Initializers + ARRAYSIZE(Initializers));
    ok(Result == 0 && errno == 7, "_initterm_e success: expected result/error 0/7, got %d/%d\n", Result, errno);
    ok(Calls == 3 && Sequence[0] == 1 && Sequence[1] == 2 && Sequence[2] == 3,
       "_initterm_e success: expected A/B/C order with the null entry skipped, got count %d order %d%d%d\n",
       Calls, Sequence[0], Sequence[1], Sequence[2]);

    ResetCalls();
    errno = 7;
    Result = InittermE(Fail44, Fail44 + ARRAYSIZE(Fail44));
    ok(Result == 44 && errno == 7, "_initterm_e failure: expected result/error 44/7, got %d/%d\n", Result, errno);
    ok(Calls == 2 && Sequence[0] == 1 && Sequence[1] == 4,
       "_initterm_e failure: expected iteration to stop after A/failure, got count %d order %d%d\n",
       Calls, Sequence[0], Sequence[1]);

    ResetCalls();
    errno = 7;
    Result = InittermE(FailNegative, FailNegative + ARRAYSIZE(FailNegative));
    ok(Result == -7 && errno == 7 && Calls == 1 && Sequence[0] == 5,
       "_initterm_e negative failure: expected result/error/count/first -7/7/1/5, got %d/%d/%d/%d\n",
       Result, errno, Calls, Sequence[0]);

    ResetCalls();
    errno = 7;
    Result = InittermE(Empty, Empty);
    ok(Result == 0 && errno == 7 && Calls == 0,
       "_initterm_e empty: expected result/error/count 0/7/0, got %d/%d/%d\n", Result, errno, Calls);
}
