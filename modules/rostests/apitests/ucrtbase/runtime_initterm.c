/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _initterm
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <string.h>
#include <windows.h>

typedef void (__cdecl *INITTERM_FN)(_PVFV *, _PVFV *);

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

static void __cdecl InitA(void) { Record(1); }
static void __cdecl InitB(void) { Record(2); }
static void __cdecl InitC(void) { Record(3); }

START_TEST(runtime_initterm)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    INITTERM_FN Initterm;
    _PVFV Initializers[] = { InitA, NULL, InitB, InitC };
    _PVFV Empty[] = { NULL };

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Initterm = (INITTERM_FN)GetProcAddress(Ucrtbase, "_initterm");
    ok(Initterm != NULL, "_initterm is not exported\n");
    if (Initterm == NULL)
        return;

    ResetCalls();
    errno = 7;
    Initterm(Initializers, Initializers + ARRAYSIZE(Initializers));
    ok(Calls == 3 && Sequence[0] == 1 && Sequence[1] == 2 && Sequence[2] == 3 && errno == 7,
       "_initterm: expected A/B/C order with the null entry skipped, got count %d order %d%d%d/error %d\n",
       Calls, Sequence[0], Sequence[1], Sequence[2], errno);

    ResetCalls();
    errno = 7;
    Initterm(Empty, Empty);
    ok(Calls == 0 && errno == 7,
       "_initterm empty: expected no calls/error 7, got count %d/error %d\n", Calls, errno);
}
