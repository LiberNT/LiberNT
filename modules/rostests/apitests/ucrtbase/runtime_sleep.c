/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the legacy CRT sleep function
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <windows.h>

typedef void (__cdecl *SLEEP_FN)(unsigned long);

static SLEEP_FN SleepFn;

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(7);
}

static void CheckPreservedState(const char *Label)
{
    ok(errno == 7, "%s errno is %d, expected 7\n", Label, errno);
    ok(DosError() == 7, "%s doserrno is %lu, expected 7\n", Label, DosError());
}

START_TEST(runtime_sleep)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    unsigned long long Before;
    unsigned long long Elapsed;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;
    SleepFn = (SLEEP_FN)GetProcAddress(Ucrtbase, "_sleep");
    ok(SleepFn != NULL, "_sleep is not exported\n");
    if (SleepFn == NULL)
        return;

    ResetState();
    Before = GetTickCount64();
    SleepFn(0);
    Elapsed = GetTickCount64() - Before;
    CheckPreservedState("zero sleep");
    ok(Elapsed < 1000, "zero sleep elapsed %I64u ms, expected below 1000\n", Elapsed);

    ResetState();
    Before = GetTickCount64();
    SleepFn(20);
    Elapsed = GetTickCount64() - Before;
    CheckPreservedState("twenty-millisecond sleep");
    ok(Elapsed >= 10, "twenty-millisecond sleep elapsed %I64u ms, expected at least 10\n", Elapsed);
    ok(Elapsed < 5000, "twenty-millisecond sleep elapsed %I64u ms, expected below 5000\n", Elapsed);
}
