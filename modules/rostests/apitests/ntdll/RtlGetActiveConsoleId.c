/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the RtlGetActiveConsoleId export of ntdll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef ULONG (NTAPI *PRTL_GET_ACTIVE_CONSOLE_ID)(VOID);

START_TEST(RtlGetActiveConsoleId)
{
    PRTL_GET_ACTIVE_CONSOLE_ID Routine;

    Routine = (PRTL_GET_ACTIVE_CONSOLE_ID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetActiveConsoleId");
    ok(Routine != NULL, "ntdll does not export RtlGetActiveConsoleId\n");
    if (Routine == NULL)
        return;

    ok_long(Routine(), WTSGetActiveConsoleSessionId());
    ok_long(Routine(), SharedUserData->ActiveConsoleId);
}
