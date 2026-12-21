/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     user32 exports the window timer routines and no system timer routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(SystemTimerExports)
{
    static const PCSTR Absent[] = { "SetSystemTimer", "KillSystemTimer" };
    static const PCSTR Present[] = { "SetTimer", "KillTimer" };
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    UINT Index;

    ok(User32 != NULL, "user32 is not loaded\n");
    if (!User32)
        return;

    for (Index = 0; Index < ARRAYSIZE(Absent); Index++)
        ok(GetProcAddress(User32, Absent[Index]) == NULL, "user32 exports %s\n", Absent[Index]);
    for (Index = 0; Index < ARRAYSIZE(Present); Index++)
        ok(GetProcAddress(User32, Present[Index]) != NULL, "user32 does not export %s\n", Present[Index]);
}
