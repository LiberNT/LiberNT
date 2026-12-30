/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Imports ldrinit_x before ldrinit_c and reports the initialization order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

BOOL WINAPI LdrInitXLoadedB(VOID);
BOOL WINAPI LdrInitCReady(VOID);
BOOL WINAPI LdrInitCReserved(VOID);

VOID WINAPI LdrInitExeMain(VOID)
{
    BOOL (WINAPI *pLdrInitBSawC)(VOID);
    WCHAR Order[8];
    DWORD Length, Code, i;
    HMODULE B;

    Code = 0;
    Length = GetEnvironmentVariableW(L"LDRINIT_ORDER", Order, ARRAYSIZE(Order));
    for (i = 0; i < Length && i < 3; i++)
        Code |= (DWORD)(Order[i] & 0xFF) << (i * 8);
    B = GetModuleHandleW(L"ldrinit_b.dll");
    pLdrInitBSawC = B ? (PVOID)GetProcAddress(B, "LdrInitBSawC") : NULL;
    if (LdrInitXLoadedB() && LdrInitCReady() && pLdrInitBSawC && pLdrInitBSawC() == TRUE)
        Code |= 0x01000000;
    if (LdrInitCReserved())
        Code |= 0x02000000;
    ExitProcess(Code);
}
