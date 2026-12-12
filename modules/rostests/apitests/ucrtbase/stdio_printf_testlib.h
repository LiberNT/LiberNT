/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared formatted stdout-test fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef STDIO_PRINTF_TESTLIB_H
#define STDIO_PRINTF_TESTLIB_H

#include <fcntl.h>
#include <io.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

typedef struct
{
    int Saved;
    int Capture;
    int Setup;
    int FlushOk;
    int RestoreOk;
} STDIO_PRINTF_REDIRECT;

static inline void ResetPrintfRedirect(STDIO_PRINTF_REDIRECT *Redirect)
{
    Redirect->Saved = -1;
    Redirect->Capture = -1;
    Redirect->Setup = 0;
    Redirect->FlushOk = 0;
    Redirect->RestoreOk = 1;
}

static inline int CreateStdioPrintfPath(char *Path, size_t PathSize, const char *Kind)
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
        int Written = snprintf(Path, PathSize, "%sucrtbase-stdio-printf-%lu-%u-%s.tmp",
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

static inline STDIO_PRINTF_REDIRECT BeginPrintfOutput(const char *Path)
{
    STDIO_PRINTF_REDIRECT Redirect = { -1, -1, 0, 0, 1 };

    Redirect.Capture = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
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

static inline void EndPrintfOutput(STDIO_PRINTF_REDIRECT *Redirect)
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

static inline int ReadPrintfCapture(const char *Path, unsigned char *Output, size_t Capacity)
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

static inline char *SaveNumericLocale(void)
{
    const char *Current = setlocale(LC_NUMERIC, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static inline int RestoreNumericLocale(const char *Saved)
{
    return setlocale(LC_NUMERIC, Saved) != NULL;
}

#endif /* STDIO_PRINTF_TESTLIB_H */
