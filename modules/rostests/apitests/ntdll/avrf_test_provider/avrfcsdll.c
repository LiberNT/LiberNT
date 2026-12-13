/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Critical-section unload fixture for the application-verifier tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <windows.h>

static CRITICAL_SECTION AvrfCs;

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, PVOID Reserved)
{
    (void)Instance;
    (void)Reason;
    (void)Reserved;
    return TRUE;
}

VOID WINAPI AvrfCsArm(VOID)
{
    InitializeCriticalSection(&AvrfCs);
}

VOID WINAPI AvrfCsDisarm(VOID)
{
    DeleteCriticalSection(&AvrfCs);
}
