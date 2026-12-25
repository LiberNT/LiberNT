/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test font smoothing system parameters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    UINT Value;
    BOOL Success;
    UINT Readback;
} SETTINGS_CASE;

static void
TestSetting(UINT GetAction, UINT SetAction, const SETTINGS_CASE *Cases, SIZE_T Count)
{
    const DWORD Sentinel = 0xcafe;
    SIZE_T Index;
    UINT Original, Readback;
    DWORD Error, ExpectedError;
    BOOL Result;

    Result = SystemParametersInfoW(GetAction, 0, &Original, 0);
    ok(Result, "Could not read action %#x, error %lu\n", GetAction, GetLastError());
    if (!Result)
        return;

    for (Index = 0; Index < Count; ++Index)
    {
        SetLastError(Sentinel);
        Result = SystemParametersInfoW(SetAction, 0, UlongToPtr(Cases[Index].Value), 0);
        Error = GetLastError();
        ExpectedError = Cases[Index].Success ? Sentinel : ERROR_INVALID_PARAMETER;
        ok(!!Result == Cases[Index].Success, "Action %#x value %#x returned %d, expected %d\n",
           SetAction, Cases[Index].Value, Result, Cases[Index].Success);
        ok(Error == ExpectedError, "Action %#x value %#x set error %lu, expected %lu\n",
           SetAction, Cases[Index].Value, Error, ExpectedError);

        Readback = ~0u;
        Result = SystemParametersInfoW(GetAction, 0, &Readback, 0);
        ok(Result, "Could not read action %#x after setting %#x, error %lu\n",
           GetAction, Cases[Index].Value, GetLastError());
        ok(Readback == Cases[Index].Readback, "Action %#x value %#x read back %#x, expected %#x\n",
           SetAction, Cases[Index].Value, Readback, Cases[Index].Readback);
    }

    Result = SystemParametersInfoW(SetAction, 0, UlongToPtr(Original), 0);
    ok(Result, "Could not restore action %#x to %#x, error %lu\n", SetAction, Original, GetLastError());
}

START_TEST(FontSmoothingSettings)
{
    static const SETTINGS_CASE TypeCases[] =
    {
        { 0, TRUE, 0 },
        { FE_FONTSMOOTHINGSTANDARD, TRUE, FE_FONTSMOOTHINGSTANDARD },
        { FE_FONTSMOOTHINGCLEARTYPE, TRUE, FE_FONTSMOOTHINGCLEARTYPE },
        { 3, TRUE, 3 },
        { 4, FALSE, 3 },
        { FE_FONTSMOOTHINGDOCKING, FALSE, 3 },
        { FE_FONTSMOOTHINGDOCKING | FE_FONTSMOOTHINGCLEARTYPE, FALSE, 3 },
        { ~0u, FALSE, 3 },
    };
    static const SETTINGS_CASE OrientationCases[] =
    {
        { FE_FONTSMOOTHINGORIENTATIONRGB, TRUE, FE_FONTSMOOTHINGORIENTATIONRGB },
        { 2, FALSE, FE_FONTSMOOTHINGORIENTATIONRGB },
        { FE_FONTSMOOTHINGORIENTATIONBGR, TRUE, FE_FONTSMOOTHINGORIENTATIONBGR },
        { 3, FALSE, FE_FONTSMOOTHINGORIENTATIONBGR },
        { ~0u, FALSE, FE_FONTSMOOTHINGORIENTATIONBGR },
    };

    TestSetting(SPI_GETFONTSMOOTHINGTYPE, SPI_SETFONTSMOOTHINGTYPE, TypeCases, ARRAYSIZE(TypeCases));
    TestSetting(SPI_GETFONTSMOOTHINGORIENTATION, SPI_SETFONTSMOOTHINGORIENTATION,
                OrientationCases, ARRAYSIZE(OrientationCases));
}
