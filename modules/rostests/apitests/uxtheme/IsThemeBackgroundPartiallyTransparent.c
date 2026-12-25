/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the last error for a rejected theme transparency query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

START_TEST(IsThemeBackgroundPartiallyTransparent)
{
    BOOL Transparent;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Transparent = IsThemeBackgroundPartiallyTransparent(NULL, BP_PUSHBUTTON, PBS_NORMAL);
    Error = GetLastError();
    ok(!Transparent, "A NULL theme was reported as transparent\n");
    ok(Error == (DWORD)E_HANDLE, "Expected E_HANDLE, got %#lx\n", Error);
}
