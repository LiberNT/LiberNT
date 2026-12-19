/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reports whether its process attach has run
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ldrinit.h"

static BOOL s_Ready, s_Reserved;

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        LdrInitRecord(L'C');
        s_Reserved = Reserved != NULL;
        s_Ready = TRUE;
    }
    return TRUE;
}

BOOL WINAPI LdrInitCReady(VOID)
{
    return s_Ready;
}

BOOL WINAPI LdrInitCReserved(VOID)
{
    return s_Reserved;
}
