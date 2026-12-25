/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio streams created from lowio descriptors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "stdio_fdopen_testlib.h"

static unsigned int InvalidCalls;

static void __cdecl CountInvalid(const wchar_t *Expression,
                                 const wchar_t *Function,
                                 const wchar_t *File,
                                 unsigned int Line,
                                 uintptr_t Reserved)
{
    ++InvalidCalls;
}

static int OpenTestFile(const char *Path)
{
    int Fd;

    errno = 0;
    Fd = _open(Path, _O_CREAT | _O_TRUNC | _O_RDWR | _O_BINARY, 0644);
    ok(Fd >= 0, "_open failed with errno %d\n", errno);
    ok(errno == 0, "_open left errno %d\n", errno);
    return Fd;
}

static int CheckFailedFdopen(int Fd, const char *Mode, const char *Label,
                             int ExpectedError, unsigned int ExpectedInvalid)
{
    FILE *Stream;
    unsigned int Before = InvalidCalls;
    unsigned int Calls;
    int Error;
    int WasNull;

    errno = 0;
    Stream = _fdopen(Fd, Mode);
    Error = errno;
    Calls = InvalidCalls - Before;
    WasNull = Stream == NULL;
    ok(WasNull, "%s returned a stream\n", Label);
    if (Stream != NULL)
    {
        int CloseResult = fclose(Stream);

        ok(CloseResult == 0, "%s unexpected stream close failed\n", Label);
    }
    ok(Error == ExpectedError, "%s errno was %d, expected %d\n",
       Label, Error, ExpectedError);
    ok(Calls == ExpectedInvalid, "%s invalid handler count was %u, expected %u\n",
       Label, Calls, ExpectedInvalid);
    return WasNull;
}

static void CheckFdopenStreams(const char *Path)
{
    int Fd, Result;
    FILE *Stream;
    char Buffer[8];

    Fd = OpenTestFile(Path);
    if (Fd < 0)
        return;

    errno = 0;
    Stream = _fdopen(Fd, "r+b");
    ok(Stream != NULL, "_fdopen failed with errno %d\n", errno);
    ok(errno == 0, "_fdopen left errno %d\n", errno);
    ok(InvalidCalls == 0, "valid _fdopen invoked the invalid handler\n");
    if (Stream)
    {
        errno = 0;
        Result = (int)fwrite("abc", 1, 3, Stream);
        ok(Result == 3, "fwrite returned %d\n", Result);
        ok(errno == 0, "fwrite left errno %d\n", errno);

        errno = 0;
        Result = fseek(Stream, 0, SEEK_SET);
        ok(Result == 0, "fseek returned %d\n", Result);
        ok(errno == 0, "fseek left errno %d\n", errno);

        memset(Buffer, 0, sizeof(Buffer));
        errno = 0;
        Result = (int)fread(Buffer, 1, 3, Stream);
        ok(Result == 3, "fread returned %d\n", Result);
        ok(errno == 0, "fread left errno %d\n", errno);
        ok(memcmp(Buffer, "abc", 3) == 0, "fread data differed\n");

        errno = 0;
        Result = fclose(Stream);
        ok(Result == 0, "fclose returned %d\n", Result);
        ok(errno == 0, "fclose left errno %d\n", errno);
    }

    errno = 0;
    Result = _close(Fd);
    ok(Result == -1, "_close after fclose returned %d\n", Result);
    ok(errno == EBADF, "_close after fclose errno was %d\n", errno);

    errno = 0;
    Stream = _fdopen(-1, "rb");
    Result = errno;
    ok(Stream == NULL, "_fdopen accepted an invalid descriptor\n");
    if (Stream != NULL)
    {
        int CloseResult = fclose(Stream);

        ok(CloseResult == 0, "invalid descriptor unexpected stream close failed\n");
    }
    ok(Result == EBADF, "invalid descriptor errno was %d\n", Result);
    ok(InvalidCalls == 2, "invalid descriptor handler count was %u\n", InvalidCalls);

    Fd = OpenTestFile(Path);
    if (Fd >= 0)
    {
        if (CheckFailedFdopen(Fd, NULL, "null mode", EINVAL, 1))
        {
            errno = 0;
            Result = _close(Fd);
            ok(Result == 0, "_close after null mode returned %d\n", Result);
            ok(errno == 0, "_close after null mode errno was %d\n", errno);
        }
    }

    Fd = OpenTestFile(Path);
    if (Fd >= 0)
    {
        if (CheckFailedFdopen(Fd, "q", "invalid mode", EINVAL, 1))
        {
            errno = 0;
            Result = _close(Fd);
            ok(Result == 0, "_close after invalid mode returned %d\n", Result);
            ok(errno == 0, "_close after invalid mode errno was %d\n", errno);
        }
    }

    Fd = OpenTestFile(Path);
    if (Fd >= 0)
    {
        errno = 0;
        Stream = _wfdopen(Fd, L"r+b");
        ok(Stream != NULL, "_wfdopen failed with errno %d\n", errno);
        ok(errno == 0, "_wfdopen left errno %d\n", errno);
        if (Stream)
        {
            errno = 0;
            Result = fclose(Stream);
            ok(Result == 0, "wide fclose returned %d\n", Result);
            ok(errno == 0, "wide fclose left errno %d\n", errno);
        }

        errno = 0;
        Result = _close(Fd);
        ok(Result == -1, "_close after wide fclose returned %d\n", Result);
        ok(errno == EBADF, "_close after wide fclose errno was %d\n", errno);
    }

    errno = 0;
    Fd = _open(Path, _O_RDWR | _O_BINARY);
    ok(Fd >= 0, "reopen after wide close failed with errno %d\n", errno);
    if (Fd >= 0)
        _close(Fd);
}

START_TEST(stdio_fdopen)
{
    char Path[64];
    _invalid_parameter_handler Previous;
    int HavePath = ReserveFdopenFixture(Path, sizeof(Path), "main");

    ok(HavePath, "failed to reserve a unique fdopen fixture\n");
    if (!HavePath)
        return;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalid);
    CheckFdopenStreams(Path);
    RemoveFdopenFixture(Path);
    _set_thread_local_invalid_parameter_handler(Previous);
}
