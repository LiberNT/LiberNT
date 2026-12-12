/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT pipe process functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <io.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "runtime_system_testlib.h"

static unsigned HandlerCalls;

static void __cdecl InvalidHandler(const wchar_t *Expression,
                                   const wchar_t *Function,
                                   const wchar_t *File,
                                   unsigned int Line,
                                   uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++HandlerCalls;
}

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(7);
    HandlerCalls = 0;
}

static void RunPopenReader(void)
{
    unsigned char Buffer[128];
    unsigned char Prefix[3] = { 0 };
    size_t Total = 0;
    size_t Index;
    int Count;

    for (;;)
    {
        Count = _read(0, Buffer, sizeof(Buffer));
        if (Count <= 0)
            break;
        for (Index = 0; Index < (size_t)Count && Total + Index < sizeof(Prefix); ++Index)
            Prefix[Total + Index] = Buffer[Index];
        Total += (size_t)Count;
    }

    _exit(Count == 0 && Total == 3 && memcmp(Prefix, "abc", 3) == 0 ? 7 : 8);
}

static void CloseAndCheck(FILE *Stream, int ExpectedStatus, const char *Label)
{
    int Result;

    errno = 7;
    _set_doserrno(7);
    Result = _pclose(Stream);
    ok(Result == ExpectedStatus,
       "%s: expected close status %d, got %d\n", Label, ExpectedStatus, Result);
    ok(errno == 7,
       "%s: expected close errno 7, got %d\n", Label, errno);
    ok(DosError() == 7,
       "%s: expected close doserrno 7, got %lu\n", Label, DosError());
}

static void CheckInvalidOpen(const char *Label, const char *Command, const char *Type)
{
    FILE *Stream;

    ResetState();
    Stream = _popen(Command, Type);
    ok(Stream == NULL,
       "%s: expected NULL stream, got %p\n", Label, (void *)Stream);
    ok(errno == EINVAL,
       "%s: expected errno EINVAL, got %d\n", Label, errno);
    ok(DosError() == 7,
       "%s: expected doserrno 7, got %lu\n", Label, DosError());
    ok(HandlerCalls == 1,
       "%s: expected one invalid-parameter event, got %u\n", Label, HandlerCalls);
    if (Stream)
        _pclose(Stream);
}

static void CheckRead(const char *Label,
                      const char *Type,
                      int Wide,
                      const char *Expected,
                      size_t ExpectedCount,
                      int ExpectedOpenError,
                      unsigned ExpectedHandlerCalls)
{
    unsigned char Data[64];
    FILE *Stream;
    size_t Count;

    memset(Data, 0xa5, sizeof(Data));
    ResetState();
    if (Wide)
        Stream = _wpopen(L"echo popen-wide", L"rb");
    else
        Stream = _popen("echo popen-abc", Type);

    ok(Stream != NULL,
       "%s: expected a pipe stream\n", Label);
    ok(errno == ExpectedOpenError,
       "%s: expected open errno %d, got %d\n", Label, ExpectedOpenError, errno);
    ok(DosError() == 7,
       "%s: expected open doserrno 7, got %lu\n", Label, DosError());
    ok(HandlerCalls == ExpectedHandlerCalls,
       "%s: expected %u invalid-parameter events, got %u\n",
       Label, ExpectedHandlerCalls, HandlerCalls);
    if (!Stream)
        return;

    Count = fread(Data, 1, sizeof(Data), Stream);
    ok(Count == ExpectedCount,
       "%s: expected %u output bytes, got %u\n",
       Label, (unsigned)ExpectedCount, (unsigned)Count);
    ok(Count <= sizeof(Data) && memcmp(Data, Expected, ExpectedCount) == 0,
       "%s: output bytes differ\n", Label);
    ok(feof(Stream) != 0,
       "%s: EOF is not set after a short read\n", Label);
    ok(ferror(Stream) == 0,
       "%s: stream error is set after output\n", Label);
    CloseAndCheck(Stream, 0, Label);
}

static void CheckTypeExit(const char *Label, const char *Type)
{
    FILE *Stream;

    ResetState();
    Stream = _popen("exit 0", Type);
    ok(Stream != NULL,
       "%s: expected a pipe stream for type '%s'\n", Label, Type);
    ok(errno == 7,
       "%s: expected open errno 7, got %d\n", Label, errno);
    ok(DosError() == 7,
       "%s: expected open doserrno 7, got %lu\n", Label, DosError());
    ok(HandlerCalls == 0,
       "%s: expected no invalid-parameter event, got %u\n", Label, HandlerCalls);
    if (Stream)
        CloseAndCheck(Stream, 0, Label);
}

static void CheckExitStatus(void)
{
    FILE *Stream;

    ResetState();
    Stream = _popen("exit 9", "r");
    ok(Stream != NULL,
       "exit status: expected a pipe stream\n");
    ok(errno == 7 && DosError() == 7 && HandlerCalls == 0,
       "exit status: open changed errno %d/doserrno %lu/handler %u\n",
       errno, DosError(), HandlerCalls);
    if (Stream)
        CloseAndCheck(Stream, 9, "exit status");
}

static void CheckWriteMode(void)
{
    char ExePath[MAX_PATH];
    char Command[MAX_PATH * 2];
    DWORD Length;
    const char *OriginalReader;
    char *SavedReader = NULL;
    FILE *Stream;
    size_t Written;
    int Flush;

    Length = GetModuleFileNameA(NULL, ExePath, ARRAYSIZE(ExePath));
    if (Length == 0 || Length >= ARRAYSIZE(ExePath))
    {
        ok(0, "write mode: executable path length %lu\n", Length);
        return;
    }
    snprintf(Command, sizeof(Command), "\"%s\" runtime_popen", ExePath);
    OriginalReader = getenv("UCRTBASE_POPEN_READER");
    if (OriginalReader)
    {
        SavedReader = malloc(strlen(OriginalReader) + 1);
        if (SavedReader)
            strcpy(SavedReader, OriginalReader);
        if (!SavedReader)
        {
            ok(0, "write mode: failed to save the reader environment\n");
            return;
        }
    }
    _putenv_s("UCRTBASE_POPEN_READER", "1");

    ResetState();
    Stream = _popen(Command, "wb");
    if (SavedReader)
        _putenv_s("UCRTBASE_POPEN_READER", SavedReader);
    else
        _putenv("UCRTBASE_POPEN_READER=");
    free(SavedReader);
    ok(Stream != NULL,
       "write mode: expected a pipe stream\n");
    ok(errno == 7 && DosError() == 7 && HandlerCalls == 0,
       "write mode: open changed errno %d/doserrno %lu/handler %u\n",
       errno, DosError(), HandlerCalls);
    if (!Stream)
        return;

    Written = fwrite("abc", 1, 3, Stream);
    Flush = fflush(Stream);
    ok(Written == 3,
       "write mode: expected three written bytes, got %u\n", (unsigned)Written);
    ok(Flush == 0,
       "write mode: expected successful flush, got %d\n", Flush);
    ok(ferror(Stream) == 0,
       "write mode: stream error is set after writing\n");
    CloseAndCheck(Stream, 7, "write mode");
}

static void CheckCloseErrors(const char *WorkDir)
{
    FILE *Stream;
    FILE *Regular;
    int First;
    int Second;
    int Result;
    char RegularPath[MAX_PATH];

    ResetState();
    Stream = _popen("exit 0", "r");
    ok(Stream != NULL,
       "double close: expected a pipe stream\n");
    First = Stream ? _pclose(Stream) : -99;
    ok(First == 0,
       "double close: expected first close status 0, got %d\n", First);
    errno = 7;
    _set_doserrno(7);
    HandlerCalls = 0;
    Second = Stream ? _pclose(Stream) : -99;
    ok(Second == -1,
       "double close: expected second close -1, got %d\n", Second);
    ok(errno == EBADF,
       "double close: expected EBADF, got %d\n", errno);
    ok(DosError() == 7,
       "double close: expected doserrno 7, got %lu\n", DosError());
    ok(HandlerCalls == 0,
       "double close: expected no invalid-parameter event, got %u\n", HandlerCalls);

    ResetState();
    Result = _pclose(NULL);
    ok(Result == -1,
       "null close: expected -1, got %d\n", Result);
    ok(errno == EINVAL,
       "null close: expected EINVAL, got %d\n", errno);
    ok(DosError() == 7,
       "null close: expected doserrno 7, got %lu\n", DosError());
    ok(HandlerCalls == 1,
       "null close: expected one invalid-parameter event, got %u\n", HandlerCalls);

    if (!JoinRuntimeSystemPath(RegularPath, sizeof(RegularPath), WorkDir, "popen-regular.bin"))
    {
        ok(0, "regular close: file path is too long for the private directory\n");
        return;
    }
    Regular = fopen(RegularPath, "wb");
    ok(Regular != NULL,
       "regular close: expected a regular file stream\n");
    if (Regular)
    {
        ResetState();
        Result = _pclose(Regular);
        ok(Result == -1,
           "regular close: expected -1, got %d\n", Result);
        ok(errno == EBADF,
           "regular close: expected EBADF, got %d\n", errno);
        ok(DosError() == 7,
           "regular close: expected doserrno 7, got %lu\n", DosError());
        ok(HandlerCalls == 0,
           "regular close: expected no invalid-parameter event, got %u\n", HandlerCalls);
        fclose(Regular);
    }
    _unlink(RegularPath);
}

static void RestoreComspec(const char *Saved)
{
    if (!Saved)
    {
        _putenv("COMSPEC=");
        return;
    }
    _putenv_s("COMSPEC", Saved);
}

static void CheckMissingComspec(void)
{
    const char *Original = getenv("COMSPEC");
    char *Saved = NULL;
    FILE *Stream;

    if (Original)
    {
        Saved = malloc(strlen(Original) + 1);
        if (Saved)
            strcpy(Saved, Original);
    }

    _putenv("COMSPEC=Z:\\definitely-missing-cmd.exe");
    ResetState();
    Stream = _popen("exit 0", "r");
    ok(Stream == NULL,
       "missing COMSPEC: expected NULL stream, got %p\n", (void *)Stream);
    ok(errno == EBADF,
       "missing COMSPEC: expected errno EBADF, got %d\n", errno);
    ok(DosError() == 0,
       "missing COMSPEC: expected doserrno 0, got %lu\n", DosError());
    ok(HandlerCalls == 1,
       "missing COMSPEC: expected one invalid-parameter event, got %u\n", HandlerCalls);
    if (Stream)
        _pclose(Stream);

    RestoreComspec(Saved);
    free(Saved);
}

START_TEST(runtime_popen)
{
    _invalid_parameter_handler OldHandler;
    char WorkDir[MAX_PATH];

    if (getenv("UCRTBASE_POPEN_READER") != NULL)
        RunPopenReader();

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);

    if (!CreateRuntimeSystemWorkDir("popen", WorkDir, sizeof(WorkDir)))
    {
        ok(0, "failed to create a private popen directory, error %lu\n", GetLastError());
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    CheckInvalidOpen("null command", NULL, "r");
    CheckInvalidOpen("null type", "exit 0", NULL);
    CheckInvalidOpen("empty type", "exit 0", "");
    CheckInvalidOpen("bad first type", "exit 0", "x");
    CheckInvalidOpen("uppercase read type", "exit 0", "R");
    CheckInvalidOpen("uppercase write type", "exit 0", "W");

    CheckRead("text read", "r", 0, "popen-abc\n", 10, 7, 0);
    CheckRead("binary read", "rb", 0, "popen-abc\r\n", 11, 7, 0);
    CheckRead("spaced binary read", " r b ", 0, "popen-abc\r\n", 11, 7, 0);
    CheckRead("invalid suffix read", "r x", 0, "popen-abc\n", 10, EINVAL, 1);
    CheckRead("wide binary read", "rb", 1, "popen-wide\r\n", 12, 7, 0);

    CheckExitStatus();
    CheckWriteMode();
    CheckTypeExit("text suffix", "rt");
    CheckTypeExit("extra suffix", "rbz");
    CheckTypeExit("spaced text suffix", " r t ");
    CheckCloseErrors(WorkDir);
    CheckMissingComspec();
    RemoveDirectoryA(WorkDir);
    _set_invalid_parameter_handler(OldHandler);
}
