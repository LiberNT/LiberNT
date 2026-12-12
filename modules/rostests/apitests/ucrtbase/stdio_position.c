/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio stream position and state operations
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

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

static void ResetState(void)
{
    errno = 7;
    _doserrno = 7;
    HandlerCalls = 0;
}

static void CheckResult(const char *Label,
                        long long Actual,
                        long long Expected,
                        int ActualErrno,
                        unsigned long ActualDosErrno,
                        unsigned ActualHandlerCalls,
                        int ExpectedErrno,
                        unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    ok(Actual == Expected, "%s returned %lld, expected %lld\n",
       Label, Actual, Expected);
    ok(ActualErrno == ExpectedErrno, "%s errno is %d, expected %d\n",
       Label, ActualErrno, ExpectedErrno);
    ok(ActualDosErrno == ExpectedDosErrno,
       "%s doserrno is %lu, expected %lu\n",
       Label, ActualDosErrno, ExpectedDosErrno);
    ok(ActualHandlerCalls == ExpectedHandlerCalls,
       "%s invoked the invalid-parameter handler %u times, expected %u\n",
       Label, ActualHandlerCalls, ExpectedHandlerCalls);
}

#define CHECK_LL(label, expression, result, error_value, dos_error, handler_count) \
    do \
    { \
        long long Result; \
        int ResultErrno; \
        unsigned long ResultDosErrno; \
        unsigned ResultHandlerCalls; \
        ResetState(); \
        Result = (long long)(expression); \
        ResultErrno = errno; \
        ResultDosErrno = (unsigned long)_doserrno; \
        ResultHandlerCalls = HandlerCalls; \
        CheckResult(label, Result, (result), ResultErrno, ResultDosErrno, \
                    ResultHandlerCalls, (error_value), (dos_error), (handler_count)); \
    } while (0)

static void CheckPositionResult(const char *Label,
                                int Actual,
                                fpos_t ActualPosition,
                                int ActualErrno,
                                unsigned long ActualDosErrno,
                                unsigned ActualHandlerCalls,
                                int Expected,
                                fpos_t ExpectedPosition,
                                int ExpectedErrno,
                                unsigned ExpectedHandlerCalls)
{
    ok(Actual == Expected, "%s returned %d, expected %d\n",
       Label, Actual, Expected);
    ok(ActualPosition == ExpectedPosition, "%s position is %lld, expected %lld\n",
       Label, (long long)ActualPosition, (long long)ExpectedPosition);
    ok(ActualErrno == ExpectedErrno, "%s errno is %d, expected %d\n",
       Label, ActualErrno, ExpectedErrno);
    ok(ActualDosErrno == 7, "%s doserrno is %lu, expected 7\n",
       Label, ActualDosErrno);
    ok(ActualHandlerCalls == ExpectedHandlerCalls,
       "%s invoked the invalid-parameter handler %u times, expected %u\n",
       Label, ActualHandlerCalls, ExpectedHandlerCalls);
}

static int CreateDataFile(const char *Name, const void *Data, size_t Size)
{
    HANDLE File;
    DWORD Written = 0;

    _unlink(Name);
    File = CreateFileA(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return 0;
    if (!WriteFile(File, Data, (DWORD)Size, &Written, NULL) || (size_t)Written != Size)
    {
        CloseHandle(File);
        return 0;
    }
    CloseHandle(File);
    return 1;
}

static void TestBinaryPositioning(void)
{
    static const unsigned char Data[10] = "0123456789";
    FILE *Stream;
    fpos_t Position;
    int i;

    ok(CreateDataFile("stdio-position.tmp", Data, sizeof(Data)),
       "failed to create the binary test file\n");
    errno = 2;
    _doserrno = 2;
    Stream = fopen("stdio-position.tmp", "rb");
    ok(Stream != NULL, "fopen failed with errno %d\n", errno);
    if (!Stream)
        return;

    CHECK_LL("ftell at start", ftell(Stream), 0, 7, 7, 0);
    CHECK_LL("_ftelli64 at start", _ftelli64(Stream), 0, 7, 7, 0);
    for (i = 0; i < 4; ++i)
        ok(fgetc(Stream) == '0' + i, "read byte %d incorrectly\n", i);

    CHECK_LL("ftell after four reads", ftell(Stream), 4, 7, 7, 0);
    CHECK_LL("_ftelli64 after four reads", _ftelli64(Stream), 4, 7, 7, 0);

    Position = 0;
    ResetState();
    {
        int Result = fgetpos(Stream, &Position);
        CheckPositionResult("fgetpos after four reads", Result, Position, errno, (unsigned long)_doserrno, HandlerCalls, 0, 4, 7, 0);
    }

    CHECK_LL("fseek absolute position", fseek(Stream, 3, SEEK_SET), 0, 7, 7, 0);
    CHECK_LL("ftell absolute position", ftell(Stream), 3, 7, 7, 0);
    CHECK_LL("fseek relative forward", fseek(Stream, 2, SEEK_CUR), 0, 7, 7, 0);
    CHECK_LL("fseek relative to end", fseek(Stream, -2, SEEK_END), 0, 7, 7, 0);
    CHECK_LL("fseek current zero", fseek(Stream, 0, SEEK_CUR), 0, 7, 7, 0);
    CHECK_LL("ftell after end-relative seek", ftell(Stream), 8, 7, 7, 0);
    CHECK_LL("feof before end", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("ferror before end", ferror(Stream), 0, 7, 7, 0);

    CHECK_LL("fseek to end", fseek(Stream, 0, SEEK_END), 0, 7, 7, 0);
    CHECK_LL("fgetc at end", fgetc(Stream), EOF, 7, 7, 0);
    CHECK_LL("feof after end read", feof(Stream), 1, 7, 7, 0);
    CHECK_LL("ferror after end read", ferror(Stream), 0, 7, 7, 0);
    CHECK_LL("ftell at end", ftell(Stream), 10, 7, 7, 0);

    CHECK_LL("fseek after EOF", fseek(Stream, 4, SEEK_SET), 0, 7, 7, 0);
    CHECK_LL("feof after fseek", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("fseek before start", fseek(Stream, -5, SEEK_CUR), -1, EINVAL, 131, 0);
    CHECK_LL("ftell after failed seek", ftell(Stream), 4, 7, 7, 0);
    CHECK_LL("fseek with invalid origin", fseek(Stream, 0, 999), -1, EINVAL, 7, 1);

    CHECK_LL("_fseeki64 above 4 GiB", _fseeki64(Stream, 0x100000000ll, SEEK_SET), 0, 7, 7, 0);
    CHECK_LL("_ftelli64 above 4 GiB", _ftelli64(Stream), 0x100000000ll, 7, 7, 0);
    CHECK_LL("ftell above 4 GiB", ftell(Stream), -1, EINVAL, 7, 0);
    CHECK_LL("_ftelli64 after ftell failure", _ftelli64(Stream), 0x100000000ll, 7, 7, 0);
    CHECK_LL("fseek back to start", fseek(Stream, 0, SEEK_SET), 0, 7, 7, 0);

    Position = 4;
    CHECK_LL("fsetpos to saved position", fsetpos(Stream, &Position), 0, 7, 7, 0);
    CHECK_LL("ftell after fsetpos", ftell(Stream), 4, 7, 7, 0);

    Position = 4;
    ResetState();
    {
        int Result = fgetpos(NULL, &Position);
        CheckPositionResult("fgetpos null stream", Result, Position, errno, (unsigned long)_doserrno, HandlerCalls, -1, 4, EINVAL, 1);
    }
    ResetState();
    {
        int Result = fgetpos(Stream, NULL);
        CheckPositionResult("fgetpos null position", Result, Position, errno, (unsigned long)_doserrno, HandlerCalls, -1, 4, EINVAL, 1);
    }
    CHECK_LL("fsetpos null stream", fsetpos(NULL, &Position), -1, EINVAL, 7, 1);
    CHECK_LL("fsetpos null position", fsetpos(Stream, NULL), -1, EINVAL, 7, 1);

    ResetState();
    clearerr(Stream);
    CheckResult("clearerr valid stream", 0, 0, errno, (unsigned long)_doserrno, HandlerCalls, 7, 7, 0);
    ResetState();
    rewind(Stream);
    CheckResult("rewind valid stream", 0, 0, errno, (unsigned long)_doserrno, HandlerCalls, 7, 7, 0);
    CHECK_LL("ftell after rewind", ftell(Stream), 0, 7, 7, 0);
    fclose(Stream);
}

static void TestStateManagement(void)
{
    FILE *Stream;

    Stream = fopen("stdio-position.tmp", "rb");
    ok(Stream != NULL, "failed to reopen the binary test file\n");
    if (!Stream)
        return;

    while (fgetc(Stream) != EOF)
        ;
    CHECK_LL("feof at end", feof(Stream), 1, 7, 7, 0);
    CHECK_LL("ferror at end", ferror(Stream), 0, 7, 7, 0);
    ResetState();
    clearerr(Stream);
    CheckResult("clearerr end-of-file", 0, 0, errno, (unsigned long)_doserrno, HandlerCalls, 7, 7, 0);
    CHECK_LL("feof after clearerr", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("ftell after clearerr", ftell(Stream), 10, 7, 7, 0);
    ResetState();
    rewind(Stream);
    CheckResult("rewind end-of-file", 0, 0, errno, (unsigned long)_doserrno, HandlerCalls, 7, 7, 0);
    CHECK_LL("feof after rewind", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("ftell after rewind", ftell(Stream), 0, 7, 7, 0);
    fclose(Stream);

    Stream = fopen("stdio-position.tmp", "rb");
    ok(Stream != NULL, "failed to reopen the read-only stream\n");
    if (!Stream)
        return;
    CHECK_LL("fputc on read-only stream", fputc('x', Stream), EOF, EBADF, 7, 0);
    CHECK_LL("feof after write error", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("ferror after write error", ferror(Stream), 1, 7, 7, 0);
    ResetState();
    clearerr(Stream);
    CheckResult("clearerr write error", 0, 0, errno, (unsigned long)_doserrno, HandlerCalls, 7, 7, 0);
    CHECK_LL("ferror after clearerr", ferror(Stream), 0, 7, 7, 0);
    fclose(Stream);

    CHECK_LL("feof null stream", feof(NULL), 0, EINVAL, 7, 1);
    CHECK_LL("ferror null stream", ferror(NULL), 0, EINVAL, 7, 1);
    ResetState();
    clearerr(NULL);
    CheckResult("clearerr null stream", 0, 0, errno, (unsigned long)_doserrno, HandlerCalls, EINVAL, 7, 1);
    ResetState();
    rewind(NULL);
    CheckResult("rewind null stream", 0, 0, errno, (unsigned long)_doserrno, HandlerCalls, EINVAL, 7, 1);
    CHECK_LL("fseek null stream", fseek(NULL, 0, SEEK_SET), -1, EINVAL, 7, 1);
    CHECK_LL("ftell null stream", ftell(NULL), -1, EINVAL, 7, 1);
    CHECK_LL("_ftelli64 null stream", _ftelli64(NULL), -1, EINVAL, 7, 1);
}

static void TestTextPositioning(void)
{
    static const unsigned char Text[6] = { 'a', '\r', '\n', 'b', '\r', '\n' };
    FILE *Stream;
    fpos_t Position;

    ok(CreateDataFile("stdio-text.tmp", Text, sizeof(Text)),
       "failed to create the text test file\n");
    Stream = fopen("stdio-text.tmp", "r");
    ok(Stream != NULL, "failed to open the text test file\n");
    if (!Stream)
        return;

    CHECK_LL("first text character", fgetc(Stream), 'a', 7, 7, 0);
    CHECK_LL("ftell after first text character", ftell(Stream), 1, 7, 7, 0);
    CHECK_LL("translated newline", fgetc(Stream), '\n', 7, 7, 0);
    CHECK_LL("ftell after translated newline", ftell(Stream), 3, 7, 7, 0);

    Position = 0;
    ResetState();
    {
        int Result = fgetpos(Stream, &Position);
        CheckPositionResult("fgetpos in text mode", Result, Position, errno, (unsigned long)_doserrno, HandlerCalls, 0, 3, 7, 0);
    }
    CHECK_LL("third text character", fgetc(Stream), 'b', 7, 7, 0);
    CHECK_LL("ftell after third text character", ftell(Stream), 4, 7, 7, 0);
    CHECK_LL("fsetpos in text mode", fsetpos(Stream, &Position), 0, 7, 7, 0);
    CHECK_LL("character after text fsetpos", fgetc(Stream), 'b', 7, 7, 0);
    CHECK_LL("ftell after text fsetpos", ftell(Stream), 4, 7, 7, 0);
    fclose(Stream);
}

START_TEST(stdio_position)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(InvalidHandler);

    TestBinaryPositioning();
    TestStateManagement();
    TestTextPositioning();

    _unlink("stdio-position.tmp");
    _unlink("stdio-text.tmp");
    _set_invalid_parameter_handler(OldHandler);
}
