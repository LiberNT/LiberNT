/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the WTSGetServiceSessionId export of kernelbase
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef DWORD (WINAPI *PWTS_GET_SERVICE_SESSION_ID)(VOID);

START_TEST(WTSGetServiceSessionId)
{
    PWTS_GET_SERVICE_SESSION_ID Routine;
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");

    ok(KernelBase != NULL, "kernelbase is not loaded\n");
    if (KernelBase == NULL)
        return;

    Routine = (PWTS_GET_SERVICE_SESSION_ID)GetProcAddress(KernelBase, "WTSGetServiceSessionId");
    ok(Routine != NULL, "kernelbase does not export WTSGetServiceSessionId\n");
    if (Routine == NULL)
        return;

    ok_long(Routine(), 0);
}
