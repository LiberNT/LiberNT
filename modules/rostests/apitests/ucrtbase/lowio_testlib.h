/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared lowio temporary-directory validation helpers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef UCRTBASE_LOWIO_TESTLIB_H
#define UCRTBASE_LOWIO_TESTLIB_H

#include <apitest.h>
#include <direct.h>

static char LowioWorkDir[MAX_PATH];

static inline int StartLowioWorkDir(char *Original, size_t OriginalSize)
{
    unsigned Attempt;

    char Temp[MAX_PATH];
    DWORD Length;

    if (!_getcwd(Original, (int)OriginalSize))
        return FALSE;
    Length = GetTempPathA(ARRAYSIZE(Temp), Temp);
    if (!Length || Length + 30 >= ARRAYSIZE(Temp))
        return FALSE;
    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        snprintf(LowioWorkDir, ARRAYSIZE(LowioWorkDir), "%slowio-test-%lu-%u",
                 Temp, (unsigned long)GetCurrentProcessId(), Attempt);
        if (CreateDirectoryA(LowioWorkDir, NULL))
        {
            if (!_chdir(LowioWorkDir))
                return TRUE;
            RemoveDirectoryA(LowioWorkDir);
            return FALSE;
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static inline void EndLowioWorkDir(const char *Original)
{
    int RestoreResult = _chdir(Original);
    int Removed;
    DWORD RemoveError;

    ok(RestoreResult == 0, "failed to restore the original working directory\n");
    if (RestoreResult != 0)
        return;
    Removed = RemoveDirectoryA(LowioWorkDir);
    RemoveError = GetLastError();
    ok(Removed, "failed to remove the fixture directory, error %lu\n",
       (unsigned long)RemoveError);
}

#endif
