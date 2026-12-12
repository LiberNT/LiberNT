/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared stdout line-write fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef STDIO_PUTS_TESTLIB_H
#define STDIO_PUTS_TESTLIB_H

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <windows.h>

typedef struct
{
    int Saved;
    int Capture;
    int Setup;
    int FlushOk;
    int RestoreOk;
} STDIO_PUTS_REDIRECT;

static inline void ResetPutsRedirect(STDIO_PUTS_REDIRECT *Redirect)
{
    Redirect->Saved = -1;
    Redirect->Capture = -1;
    Redirect->Setup = 0;
    Redirect->FlushOk = 0;
    Redirect->RestoreOk = 1;
}

static inline int CreateStdioPutsPath(char *Path, size_t PathSize, const char *Kind)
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
        int Written = snprintf(Path, PathSize, "%sucrtbase-stdio-puts-%lu-%u-%s.tmp",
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

static inline STDIO_PUTS_REDIRECT BeginPutsOutput(const char *Path, int TextMode)
{
    STDIO_PUTS_REDIRECT Redirect = { -1, -1, 0, 0, 1 };
    int Mode = _O_WRONLY | _O_CREAT | _O_TRUNC | (TextMode ? _O_TEXT : _O_BINARY);

    Redirect.Capture = _open(Path, Mode, 0666);
    if (Redirect.Capture >= 0 && fflush(stdout) == 0)
    {
        Redirect.Saved = _dup(_fileno(stdout));
        if (Redirect.Saved >= 0 && _dup2(Redirect.Capture, _fileno(stdout)) == 0)
        {
            if (_close(Redirect.Capture) == 0)
                Redirect.Capture = -1;
            Redirect.Setup = 1;
        }
    }
    return Redirect;
}

static inline void EndPutsOutput(STDIO_PUTS_REDIRECT *Redirect)
{
    int RestoreOk = 1;

    if (Redirect->Setup)
        Redirect->FlushOk = fflush(stdout) == 0;
    if (Redirect->Saved >= 0)
    {
        if (_dup2(Redirect->Saved, _fileno(stdout)) != 0)
            RestoreOk = 0;
        if (_close(Redirect->Saved) != 0)
            RestoreOk = 0;
        Redirect->Saved = -1;
    }
    clearerr(stdout);
    if (Redirect->Capture >= 0)
    {
        if (_close(Redirect->Capture) != 0)
            RestoreOk = 0;
        Redirect->Capture = -1;
    }
    Redirect->RestoreOk = RestoreOk;
}

static inline int ReadPutsCapture(const char *Path, unsigned char *Output, size_t Capacity)
{
    int Fd = _open(Path, _O_RDONLY | _O_BINARY);
    int Count = -1;

    if (Fd >= 0)
    {
        Count = _read(Fd, Output, (unsigned int)Capacity);
        _close(Fd);
    }
    return Count;
}

#endif /* STDIO_PUTS_TESTLIB_H */
