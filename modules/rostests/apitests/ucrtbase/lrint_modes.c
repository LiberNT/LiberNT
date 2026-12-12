/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rounding-mode tests for lrint and llrint
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <math.h>

#define STATUS_MASK (_SW_INEXACT | _SW_INVALID)

static void CheckDouble(double Input, int Mode, const char *ModeName, long Expected, unsigned int ExpectedStatus)
{
    long LongResult;
    long long LongLongResult;
    unsigned int Status;
    int Error;

    ok_int(fesetround(Mode), 0);

    errno = 12345;
    _clearfp();
    LongResult = lrint(Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongResult == Expected && Status == ExpectedStatus && Error == 12345,
       "lrint(%g,%s) returned %ld status %x errno %d, expected %ld status %x errno 12345\n",
       Input, ModeName, LongResult, Status, Error, Expected, ExpectedStatus);

    errno = 12345;
    _clearfp();
    LongLongResult = llrint(Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongLongResult == Expected && Status == ExpectedStatus && Error == 12345,
       "llrint(%g,%s) returned %lld status %x errno %d, expected %ld status %x errno 12345\n",
       Input, ModeName, LongLongResult, Status, Error, Expected, ExpectedStatus);
}

static void CheckFloat(float Input, int Mode, const char *ModeName, long Expected, unsigned int ExpectedStatus)
{
    long LongResult;
    long long LongLongResult;
    unsigned int Status;
    int Error;

    ok_int(fesetround(Mode), 0);

    errno = 12345;
    _clearfp();
    LongResult = lrintf(Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongResult == Expected && Status == ExpectedStatus && Error == 12345,
       "lrintf(%g,%s) returned %ld status %x errno %d, expected %ld status %x errno 12345\n",
       (double)Input, ModeName, LongResult, Status, Error, Expected, ExpectedStatus);

    errno = 12345;
    _clearfp();
    LongLongResult = llrintf(Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongLongResult == Expected && Status == ExpectedStatus && Error == 12345,
       "llrintf(%g,%s) returned %lld status %x errno %d, expected %ld status %x errno 12345\n",
       (double)Input, ModeName, LongLongResult, Status, Error, Expected, ExpectedStatus);
}

START_TEST(lrint_modes)
{
    static const int Modes[] = { FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO };
    static const char *const ModeNames[] = { "nearest", "down", "up", "zero" };
    static const struct
    {
        double Input;
        long Expected[4];
        unsigned int Status;
    } DoubleCases[] =
    {
        { 0.5, { 0, 0, 1, 0 }, _SW_INEXACT },
        { -0.5, { 0, -1, 0, 0 }, _SW_INEXACT },
        { 1.5, { 2, 1, 2, 1 }, _SW_INEXACT },
        { -1.5, { -2, -2, -1, -1 }, _SW_INEXACT },
        { 2.5, { 2, 2, 3, 2 }, _SW_INEXACT },
        { -2.5, { -2, -3, -2, -2 }, _SW_INEXACT },
        { 0.25, { 0, 0, 1, 0 }, _SW_INEXACT },
        { -0.25, { 0, -1, 0, 0 }, _SW_INEXACT },
        { 3.0, { 3, 3, 3, 3 }, 0 },
        { -3.0, { -3, -3, -3, -3 }, 0 },
    };
    static const struct
    {
        float Input;
        long Expected[4];
        unsigned int Status;
    } FloatCases[] =
    {
        { 0.5f, { 0, 0, 1, 0 }, _SW_INEXACT },
        { -0.5f, { 0, -1, 0, 0 }, _SW_INEXACT },
        { 2.5f, { 2, 2, 3, 2 }, _SW_INEXACT },
        { -2.5f, { -2, -3, -2, -2 }, _SW_INEXACT },
        { 3.0f, { 3, 3, 3, 3 }, 0 },
        { -3.0f, { -3, -3, -3, -3 }, 0 },
    };
    unsigned int CaseIndex;
    unsigned int ModeIndex;

    for (CaseIndex = 0; CaseIndex < ARRAYSIZE(DoubleCases); CaseIndex++)
    {
        for (ModeIndex = 0; ModeIndex < ARRAYSIZE(Modes); ModeIndex++)
        {
            CheckDouble(DoubleCases[CaseIndex].Input, Modes[ModeIndex], ModeNames[ModeIndex],
                        DoubleCases[CaseIndex].Expected[ModeIndex], DoubleCases[CaseIndex].Status);
        }
    }

    for (CaseIndex = 0; CaseIndex < ARRAYSIZE(FloatCases); CaseIndex++)
    {
        for (ModeIndex = 0; ModeIndex < ARRAYSIZE(Modes); ModeIndex++)
        {
            CheckFloat(FloatCases[CaseIndex].Input, Modes[ModeIndex], ModeNames[ModeIndex],
                       FloatCases[CaseIndex].Expected[ModeIndex], FloatCases[CaseIndex].Status);
        }
    }

    ok_int(fesetround(FE_TONEAREST), 0);
    _clearfp();
}
