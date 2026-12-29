/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the command set of a fresh system image
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

START_TEST(retired)
{
    static const PCWSTR Names[] = { L"dwnl.exe", L"wlanconf.exe", L"wbem\\wmic.exe" };
    WCHAR Path[MAX_PATH];
    UINT Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    ULONG Index;

    ok(Length && Length < ARRAYSIZE(Path), "GetSystemDirectoryW returned %u\n", Length);
    if (!Length || Length >= ARRAYSIZE(Path))
        return;

    for (Index = 0; Index < ARRAYSIZE(Names); ++Index)
    {
        DWORD Attributes, Error;
        size_t Size = wcslen(Names[Index]) + 1;

        if (Length + 1 + Size > ARRAYSIZE(Path))
        {
            ok(FALSE, "System path too long for %ls\n", Names[Index]);
            continue;
        }
        Path[Length] = L'\\';
        memcpy(Path + Length + 1, Names[Index], Size * sizeof(WCHAR));
        Attributes = GetFileAttributesW(Path);
        Error = GetLastError();
        ok(Attributes == INVALID_FILE_ATTRIBUTES && (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND),
           "%ls: attributes %#lx, error %lu\n", Path, Attributes, Error);
    }
}
