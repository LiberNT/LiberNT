/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Imports ldrinit_x before ldrinit_c
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ldrinit.h"

BOOL WINAPI LdrInitXLoadedB(VOID);
BOOL WINAPI LdrInitCReady(VOID);

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        LdrInitRecord(L'A');
    return TRUE;
}

BOOL WINAPI LdrInitAReady(VOID)
{
    return LdrInitXLoadedB() && LdrInitCReady();
}
