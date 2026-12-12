/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared stdin line-input fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef STDIO_GETS_TESTLIB_H
#define STDIO_GETS_TESTLIB_H

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

typedef struct
{
    int Saved;
    int Input;
    int Setup;
    int RestoreOk;
} STDIO_GETS_REDIRECT;

static inline void ResetGetsRedirect(STDIO_GETS_REDIRECT *Redirect)
{
    Redirect->Saved = -1;
    Redirect->Input = -1;
    Redirect->Setup = 0;
    Redirect->RestoreOk = 1;
}

static inline int CreateStdioGetsPath(char *Path, size_t PathSize, const char *Kind)
{
    static unsigned int Sequence;
    char Directory[MAX_PATH];
    DWORD Length = GetTempPathA(ARRAY_SIZE(Directory), Directory);
    unsigned int Attempt;

    if (Length == 0 || Length >= ARRAY_SIZE(Directory))
        return 0;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        HANDLE File;
        int Written = snprintf(Path, PathSize, "%sucrtbase-stdio-gets-%lu-%u-%s.tmp",
                               Directory, (unsigned long)GetCurrentProcessId(), ++Sequence, Kind);

        if (Written < 0 || (size_t)Written >= PathSize)
            return 0;
        File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (File == INVALID_HANDLE_VALUE)
        {
            if (GetLastError() == ERROR_FILE_EXISTS)
                continue;
            return 0;
        }
        CloseHandle(File);
        return 1;
    }
    return 0;
}

static inline STDIO_GETS_REDIRECT BeginGetsInput(const char *Path, const unsigned char *Bytes, size_t Count)
{
    STDIO_GETS_REDIRECT Redirect = { -1, -1, 0, 1 };
    int WriteOk;
    int CloseOk;

    Redirect.Input = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
    if (Redirect.Input < 0)
        return Redirect;
    WriteOk = _write(Redirect.Input, Bytes, (unsigned int)Count) == (int)Count;
    CloseOk = _close(Redirect.Input) == 0;
    Redirect.Input = -1;
    if (WriteOk && CloseOk)
        Redirect.Input = _open(Path, _O_RDONLY | _O_BINARY);
    if (Redirect.Input >= 0)
    {
        Redirect.Saved = _dup(_fileno(stdin));
        if (Redirect.Saved >= 0 && _dup2(Redirect.Input, _fileno(stdin)) == 0)
        {
            if (_close(Redirect.Input) == 0)
                Redirect.Input = -1;
            Redirect.Setup = 1;
        }
    }
    return Redirect;
}

static inline void EndGetsInput(STDIO_GETS_REDIRECT *Redirect)
{
    int RestoreOk = 1;

    if (Redirect->Saved >= 0)
    {
        if (_dup2(Redirect->Saved, _fileno(stdin)) != 0)
            RestoreOk = 0;
        if (_close(Redirect->Saved) != 0)
            RestoreOk = 0;
        Redirect->Saved = -1;
    }
    clearerr(stdin);
    if (Redirect->Input >= 0)
    {
        if (_close(Redirect->Input) != 0)
            RestoreOk = 0;
        Redirect->Input = -1;
    }
    Redirect->RestoreOk = RestoreOk;
}

static inline int NarrowTerminated(const char *Buffer, size_t Size)
{
    return memchr(Buffer, '\0', Size) != NULL;
}

static inline int WideTerminated(const wchar_t *Buffer, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        if (Buffer[Index] == 0)
            return 1;
    }
    return 0;
}

#endif /* STDIO_GETS_TESTLIB_H */
