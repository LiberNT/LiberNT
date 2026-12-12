/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared runtime-system test fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef RUNTIME_SYSTEM_TESTLIB_H
#define RUNTIME_SYSTEM_TESTLIB_H

#include <stdio.h>
#include <windows.h>

static inline int CreateRuntimeSystemWorkDir(const char *Tag, char *Path, size_t PathSize)
{
    char TempPath[MAX_PATH];
    DWORD Length;
    unsigned int Attempt;
    int Written;

    Length = GetTempPathA(ARRAYSIZE(TempPath), TempPath);
    if (Length == 0 || Length >= ARRAYSIZE(TempPath))
        return FALSE;

    for (Attempt = 0; Attempt < 256; ++Attempt)
    {
        Written = snprintf(Path, PathSize, "%sucrt-%s-%lx-%u",
                           TempPath, Tag, (unsigned long)GetCurrentProcessId(), Attempt);
        if (Written < 0 || (size_t)Written >= PathSize)
            return FALSE;
        if (CreateDirectoryA(Path, NULL))
            return TRUE;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static inline int JoinRuntimeSystemPath(char *Output, size_t Capacity, const char *Directory, const char *Name)
{
    int Length = snprintf(Output, Capacity, "%s\\%s", Directory, Name);

    return Length >= 0 && (size_t)Length < Capacity;
}

#endif
