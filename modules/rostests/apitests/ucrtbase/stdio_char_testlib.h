/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared stdin/stdout character-test fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef STDIO_CHAR_TESTLIB_H
#define STDIO_CHAR_TESTLIB_H

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <windows.h>

static inline int CreateStdioCharPath(char *Path, size_t PathSize, const char *Kind)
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
        int Written = snprintf(Path, PathSize, "%sucrtbase-stdio-char-%lu-%u-%s.tmp",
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

static inline int OpenStdioCharInput(const char *Path, const unsigned char *Bytes, size_t ByteCount, int ReadMode)
{
    int Input = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, 0666);
    int WriteOk;
    int CloseOk;

    if (Input < 0)
        return -1;
    WriteOk = _write(Input, Bytes, (unsigned int)ByteCount) == (int)ByteCount;
    CloseOk = _close(Input) == 0;
    if (!WriteOk || !CloseOk)
        return -1;
    return _open(Path, _O_RDONLY | ReadMode);
}

static inline int BeginStdoutCapture(const char *Path, int OpenMode, int *Capture, int *Saved)
{
    *Capture = _open(Path, _O_WRONLY | _O_CREAT | _O_TRUNC | OpenMode, 0666);
    if (*Capture < 0)
        return 0;
    if (fflush(stdout) != 0)
        return 0;
    *Saved = _dup(_fileno(stdout));
    if (*Saved < 0)
        return 0;
    if (_dup2(*Capture, _fileno(stdout)) != 0)
        return 0;
    _close(*Capture);
    *Capture = -1;
    return 1;
}

static inline int BeginStdinRedirect(int Input, int *Saved)
{
    *Saved = _dup(_fileno(stdin));
    if (*Saved < 0)
        return 0;
    if (_dup2(Input, _fileno(stdin)) != 0)
        return 0;
    return 1;
}

static inline int EndStdioRedirect(FILE *Stream, int *Capture, int *Saved)
{
    int Ok = 1;

    if (*Saved >= 0)
    {
        if (_dup2(*Saved, _fileno(Stream)) != 0)
            Ok = 0;
        if (_close(*Saved) != 0)
            Ok = 0;
        *Saved = -1;
    }
    clearerr(Stream);
    if (*Capture >= 0)
    {
        if (_close(*Capture) != 0)
            Ok = 0;
        *Capture = -1;
    }
    return Ok;
}

#endif /* STDIO_CHAR_TESTLIB_H */
