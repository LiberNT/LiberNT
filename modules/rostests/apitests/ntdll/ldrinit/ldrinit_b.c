/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Imports ldrinit_c and records whether it was initialized first
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ldrinit.h"

BOOL WINAPI LdrInitCReady(VOID);

static BOOL s_SawC = -1;

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        LdrInitRecord(L'B');
        s_SawC = LdrInitCReady();
    }
    return TRUE;
}

BOOL WINAPI LdrInitBSawC(VOID)
{
    return s_SawC;
}
