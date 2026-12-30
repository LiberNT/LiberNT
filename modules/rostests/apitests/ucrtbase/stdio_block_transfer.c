/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio byte and block transfer operations
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>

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

static void CheckBuffer(const char *Label,
                        const unsigned char *Actual,
                        const unsigned char *Expected,
                        size_t Length)
{
    ok(memcmp(Actual, Expected, Length) == 0,
       "%s bytes differ\n", Label);
}

static int CreateDataFile(const char *Name, const void *Data, size_t Size)
{
    HANDLE File;
    DWORD Written = 0;

    _unlink(Name);
    File = CreateFileA(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return 0;
    if (!WriteFile(File, Data, (DWORD)Size, &Written, NULL) || (size_t)Written != Size)
    {
        CloseHandle(File);
        return 0;
    }
    CloseHandle(File);
    return 1;
}

static void CheckFileBytes(const char *Label,
                           const char *Name,
                           const unsigned char *Expected,
                           size_t ExpectedLength)
{
    HANDLE File;
    unsigned char Actual[64];
    DWORD Length = 0;

    memset(Actual, 0, sizeof(Actual));
    File = CreateFileA(Name, GENERIC_READ, 0, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    ok((ULONG_PTR)File != (ULONG_PTR)-1, "%s could not be opened\n", Label);
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return;
    ok(ReadFile(File, Actual, sizeof(Actual), &Length, NULL) != 0,
       "%s could not be read\n", Label);
    CloseHandle(File);
    ok(Length == ExpectedLength, "%s length is %lu, expected %u\n",
       Label, (unsigned long)Length, (unsigned)ExpectedLength);
    ok(memcmp(Actual, Expected, ExpectedLength) == 0, "%s bytes differ\n", Label);
}

static void TestBlockWrites(void)
{
    static const unsigned char BinaryBytes[] = "abcdefghijkl";
    static const unsigned char TextBytes[] =
        { 'a', '\r', '\n', 'b', '\r', '\n', 'c', '\r', '\n', 0xff };
    FILE *Stream;

    Stream = fopen("stdio-out.tmp", "wb");
    ok(Stream != NULL, "failed to open the binary output stream\n");
    if (!Stream)
        return;

    CHECK_LL("fwrite six bytes", fwrite("abcdef", 1, 6, Stream), 6, 7, 7, 0);
    CHECK_LL("fwrite three elements", fwrite("ghijkl", 2, 3, Stream), 3, 7, 7, 0);
    CHECK_LL("fwrite zero size null buffer", fwrite(NULL, 0, 1, Stream), 0, 7, 7, 0);
    CHECK_LL("fwrite zero count null buffer", fwrite(NULL, 1, 0, Stream), 0, 7, 7, 0);
    CHECK_LL("fwrite null buffer", fwrite(NULL, 1, 1, Stream), 0, EINVAL, 7, 1);
    CHECK_LL("fwrite overflowing size", fwrite("x", 2, ((size_t)-1) / 2 + 1, Stream),
             0, EINVAL, 7, 1);
    fclose(Stream);
    CheckFileBytes("binary fwrite file", "stdio-out.tmp", BinaryBytes, 12);

    CHECK_LL("fwrite null stream", fwrite("x", 1, 1, NULL), 0, EINVAL, 7, 1);

    Stream = fopen("stdio-text-out.tmp", "w");
    ok(Stream != NULL, "failed to open the text output stream\n");
    if (!Stream)
        return;
    CHECK_LL("fwrite text newlines", fwrite("a\nb\n", 1, 4, Stream), 4, 7, 7, 0);
    CHECK_LL("fputs text", fputs("c\n", Stream), 0, 7, 7, 0);
    CHECK_LL("fputc high byte", fputc(0x1ff, Stream), 0xff, 7, 7, 0);
    fclose(Stream);
    CheckFileBytes("text fwrite file", "stdio-text-out.tmp", TextBytes, 10);

    CHECK_LL("fputs null string", fputs(NULL, stdout), EOF, EINVAL, 7, 1);
    CHECK_LL("fputs null stream", fputs("x", NULL), EOF, EINVAL, 7, 1);
    CHECK_LL("fputc null stream", fputc('x', NULL), EOF, EINVAL, 7, 1);
}

static void TestBlockReads(void)
{
    static const unsigned char Data[10] = "0123456789";
    static const unsigned char FirstRead[] = { '0', '1', '2', '3', 0x5a, 0x5a, 0x5a, 0x5a };
    static const unsigned char SecondRead[] =
        { '4', '5', '6', '7', '8', '9', 0x5a, 0x5a, 0x5a, 0x5a };
    static const unsigned char PartialRead[] =
        { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 0x5a, 0x5a, 0x5a, 0x5a };
    unsigned char Buffer[32];
    FILE *Stream;

    ok(CreateDataFile("stdio-in.tmp", Data, sizeof(Data)),
       "failed to create the input file\n");
    Stream = fopen("stdio-in.tmp", "rb");
    ok(Stream != NULL, "failed to open the input stream\n");
    if (!Stream)
        return;

    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_LL("fread four bytes", fread(Buffer, 1, 4, Stream), 4, 7, 7, 0);
    CheckBuffer("fread four-byte buffer", Buffer, FirstRead, sizeof(FirstRead));
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_LL("fread three elements", fread(Buffer, 2, 3, Stream), 3, 7, 7, 0);
    CheckBuffer("fread three-element buffer", Buffer, SecondRead, sizeof(SecondRead));
    CHECK_LL("feof after exact read", feof(Stream), 0, 7, 7, 0);

    rewind(Stream);
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_LL("fread partial final element", fread(Buffer, 4, 3, Stream), 2, 7, 7, 0);
    CheckBuffer("fread partial-element buffer", Buffer, PartialRead, sizeof(PartialRead));
    CHECK_LL("feof after partial read", feof(Stream), 1, 7, 7, 0);
    CHECK_LL("ftell after partial read", ftell(Stream), 10, 7, 7, 0);

    rewind(Stream);
    CHECK_LL("fread zero size null buffer", fread(NULL, 0, 1, Stream), 0, 7, 7, 0);
    CHECK_LL("fread zero count null buffer", fread(NULL, 1, 0, Stream), 0, 7, 7, 0);
    CHECK_LL("fread null buffer", fread(NULL, 1, 1, Stream), 0, EINVAL, 7, 1);
    CHECK_LL("fread overflowing size", fread(Buffer, 2, ((size_t)-1) / 2 + 1, Stream),
             0, EINVAL, 7, 1);
    fclose(Stream);

    CHECK_LL("fread null stream", fread(Buffer, 1, 1, NULL), 0, EINVAL, 7, 1);

    Stream = fopen("stdio-writeonly.tmp", "wb");
    ok(Stream != NULL, "failed to open the write-only stream\n");
    if (!Stream)
        return;
    CHECK_LL("fread write-only stream", fread(Buffer, 1, 1, Stream), 0, 7, 7, 0);
    CHECK_LL("ferror after write-only read", ferror(Stream), 1, 7, 7, 0);
    fclose(Stream);
    _unlink("stdio-writeonly.tmp");
}

START_TEST(stdio_block_transfer)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(InvalidHandler);

    TestBlockWrites();
    TestBlockReads();

    _unlink("stdio-in.tmp");
    _unlink("stdio-out.tmp");
    _unlink("stdio-text-out.tmp");
    _set_invalid_parameter_handler(OldHandler);
}
