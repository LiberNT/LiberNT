/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate abort behavior flag handling
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

typedef unsigned int (__cdecl *SET_ABORT_BEHAVIOR)(unsigned int, unsigned int);

static SET_ABORT_BEHAVIOR p_set_abort_behavior;

static void CheckAbortBehavior(const char *Name, unsigned int Flags, unsigned int Mask,
                               unsigned int ExpectedResult, unsigned int ExpectedAfter)
{
    unsigned int Result;
    unsigned int After;
    int Error;

    errno = 7;
    Result = p_set_abort_behavior(Flags, Mask);
    Error = errno;
    After = p_set_abort_behavior(0, 0);
    ok(Result == ExpectedResult, "%s result %x expected %x\n", Name, Result, ExpectedResult);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(After == ExpectedAfter, "%s after %x expected %x\n", Name, After, ExpectedAfter);
}

START_TEST(runtime_abort_behavior)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    unsigned int Initial;

    p_set_abort_behavior = (SET_ABORT_BEHAVIOR)GetProcAddress(Ucrt, "_set_abort_behavior");
    ok(p_set_abort_behavior != NULL, "_set_abort_behavior export is missing\n");
    if (!p_set_abort_behavior)
        return;

    errno = 7;
    Initial = p_set_abort_behavior(0, 0);
    ok(Initial == _CALL_REPORTFAULT, "initial flags %x expected %x\n", Initial, (unsigned int)_CALL_REPORTFAULT);
    ok(errno == 7, "initial errno %d expected 7\n", errno);

    CheckAbortBehavior("clear-write", 0, _WRITE_ABORT_MSG, _CALL_REPORTFAULT, _CALL_REPORTFAULT);
    CheckAbortBehavior("set-write", _WRITE_ABORT_MSG, _WRITE_ABORT_MSG,
                       _CALL_REPORTFAULT, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    CheckAbortBehavior("clear-report", 0, _CALL_REPORTFAULT,
                       _WRITE_ABORT_MSG | _CALL_REPORTFAULT, _WRITE_ABORT_MSG);
    CheckAbortBehavior("set-report", _CALL_REPORTFAULT, _CALL_REPORTFAULT,
                       _WRITE_ABORT_MSG, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    CheckAbortBehavior("all-bits", 0xffffffffu, 0xffffffffu,
                       _WRITE_ABORT_MSG | _CALL_REPORTFAULT, 0xffffffffu);
    CheckAbortBehavior("zero-mask", 0, 0, 0xffffffffu, 0xffffffffu);

    errno = 7;
    ok(p_set_abort_behavior(Initial, 0xffffffffu) == 0xffffffffu, "restore result is not the all-bits state\n");
    ok(errno == 7, "restore errno %d expected 7\n", errno);
    ok(p_set_abort_behavior(0, 0) == Initial, "restored flags are not the initial state\n");
}
