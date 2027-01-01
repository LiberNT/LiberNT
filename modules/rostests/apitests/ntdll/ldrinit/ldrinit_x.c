/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loads ldrinit_b from its process attach
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ldrinit.h"

static HMODULE s_B;

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    WCHAR Path[MAX_PATH];
    DWORD Length, Slash, i;
    WCHAR Name[ARRAYSIZE(L"ldrinit_b.dll")];
    HMODULE Pending;

    if (Reason != DLL_PROCESS_ATTACH)
        return TRUE;
    LdrInitRecord(L'X');
    Length = GetModuleFileNameW(Instance, Path, ARRAYSIZE(Path));
    Slash = 0;
    for (i = 0; i < Length; i++)
    {
        if (Path[i] == L'\\')
            Slash = i + 1;
    }
    if (Slash == 0 || Slash + ARRAYSIZE(L"ldrinit_b.dll") > ARRAYSIZE(Path))
        return TRUE;
    Length = GetEnvironmentVariableW(L"LDRINIT_LOAD", Name, ARRAYSIZE(Name));
    if (Length != 0 && Length < ARRAYSIZE(Name))
    {
        lstrcpyW(Path + Slash, Name);
        Pending = LoadLibraryW(Path);
        LdrInitRecord(Pending ? L'x' : L'n');
        if (Pending)
            FreeLibrary(Pending);
        return TRUE;
    }
    lstrcpyW(Path + Slash, L"ldrinit_b.dll");
    s_B = LoadLibraryW(Path);
    return TRUE;
}

BOOL WINAPI LdrInitXLoadedB(VOID)
{
    return s_B != NULL;
}
