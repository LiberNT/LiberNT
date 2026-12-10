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

#define CHECK_PTR(label, expression, expected, error_value, handler_count) \
    do \
    { \
        void *Result; \
        int ResultErrno; \
        unsigned long ResultDosErrno; \
        unsigned ResultHandlerCalls; \
        ResetState(); \
        Result = (void *)(expression); \
        ResultErrno = errno; \
        ResultDosErrno = (unsigned long)_doserrno; \
        ResultHandlerCalls = HandlerCalls; \
        ok(Result == (void *)(expected), \
           "%s returned %p, expected %p\n", \
           label, Result, (void *)(expected)); \
        ok(ResultErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, ResultErrno, (error_value)); \
        ok(ResultDosErrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, ResultDosErrno); \
        ok(ResultHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, ResultHandlerCalls, (unsigned)(handler_count)); \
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

static void TestPushback(void)
{
    static const unsigned char Data[10] = "0123456789";
    FILE *Stream;

    ok(CreateDataFile("stdio-in.tmp", Data, sizeof(Data)),
       "failed to recreate the input file\n");
    Stream = fopen("stdio-in.tmp", "rb");
    ok(Stream != NULL, "failed to reopen the input stream\n");
    if (!Stream)
        return;

    CHECK_LL("fgetc first byte", fgetc(Stream), '0', 7, 7, 0);
    CHECK_LL("ungetc after read", ungetc('X', Stream), 'X', 7, 7, 0);
    CHECK_LL("fgetc pushed byte", fgetc(Stream), 'X', 7, 7, 0);
    CHECK_LL("ftell after pushed byte", ftell(Stream), 1, 7, 7, 0);

    rewind(Stream);
    CHECK_LL("ungetc at start", ungetc('Q', Stream), 'Q', 7, 7, 0);
    CHECK_LL("second consecutive ungetc", ungetc('R', Stream), EOF, 7, 7, 0);
    CHECK_LL("fgetc after double ungetc", fgetc(Stream), 'Q', 7, 7, 0);

    while (fgetc(Stream) != EOF)
        ;
    CHECK_LL("feof before pushback", feof(Stream), 1, 7, 7, 0);
    CHECK_LL("ungetc after EOF", ungetc('Z', Stream), 'Z', 7, 7, 0);
    CHECK_LL("feof after pushback", feof(Stream), 0, 7, 7, 0);
    CHECK_LL("fgetc EOF pushback", fgetc(Stream), 'Z', 7, 7, 0);
    CHECK_LL("ungetc EOF value", ungetc(EOF, Stream), EOF, 7, 7, 0);
    fclose(Stream);

    CHECK_LL("fgetc null stream", fgetc(NULL), EOF, EINVAL, 7, 1);
    CHECK_LL("ungetc null stream", ungetc('x', NULL), EOF, EINVAL, 7, 1);

    Stream = fopen("stdio-writeonly.tmp", "wb");
    ok(Stream != NULL, "failed to open pushback write-only stream\n");
    if (!Stream)
        return;
    CHECK_LL("ungetc write-only stream", ungetc('x', Stream), EOF, 7, 7, 0);
    fclose(Stream);
    _unlink("stdio-writeonly.tmp");
}

static void TestLineInput(void)
{
    static const unsigned char Data[10] = "0123456789";
    static const unsigned char Count3Buffer[] = { '0', '1', 0, 0x5a, 0x5a, 0x5a };
    static const unsigned char RestBuffer[] =
        { '2', '3', '4', '5', '6', '7', '8', '9', 0, 0x5a };
    static const unsigned char UnmodifiedBuffer[] = { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a };
    static const unsigned char Count1Buffer[] = { 0, 0x5a, 0x5a, 0x5a };
    unsigned char Buffer[32];
    FILE *Stream;

    ok(CreateDataFile("stdio-in.tmp", Data, sizeof(Data)),
       "failed to recreate the line-input file\n");
    Stream = fopen("stdio-in.tmp", "rb");
    ok(Stream != NULL, "failed to open the line-input stream\n");
    if (!Stream)
        return;

    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgets count three", fgets((char *)Buffer, 3, Stream), Buffer, 7, 0);
    CheckBuffer("fgets count-three buffer", Buffer, Count3Buffer, sizeof(Count3Buffer));
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgets remainder", fgets((char *)Buffer, sizeof(Buffer), Stream), Buffer, 7, 0);
    CheckBuffer("fgets remainder buffer", Buffer, RestBuffer, sizeof(RestBuffer));
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgets at EOF", fgets((char *)Buffer, sizeof(Buffer), Stream), NULL, 7, 0);
    CheckBuffer("fgets EOF unmodified buffer", Buffer, UnmodifiedBuffer,
                sizeof(UnmodifiedBuffer));

    rewind(Stream);
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgets count one", fgets((char *)Buffer, 1, Stream), Buffer, 7, 0);
    CheckBuffer("fgets count-one buffer", Buffer, Count1Buffer, sizeof(Count1Buffer));
    CHECK_PTR("fgets count zero null buffer", fgets(NULL, 0, Stream), NULL, 7, 0);
    CHECK_PTR("fgets negative count", fgets((char *)Buffer, -1, Stream), NULL, EINVAL, 1);
    CHECK_PTR("fgets null buffer", fgets(NULL, 2, Stream), NULL, EINVAL, 1);
    fclose(Stream);

    CHECK_PTR("fgets null stream", fgets((char *)Buffer, 2, NULL), NULL, EINVAL, 1);
}

static void TestTextTransfer(void)
{
    static const unsigned char Text[6] = { 'a', '\r', '\n', 'b', '\r', '\n' };
    static const unsigned char TextRead[] = { 'a', '\n', 'b', '\n', 0x5a, 0x5a, 0x5a, 0x5a };
    static const unsigned char TextLine[] = { 'b', '\n', 0, 0x5a, 0x5a, 0x5a };
    unsigned char Buffer[32];
    FILE *Stream;

    ok(CreateDataFile("stdio-text-in.tmp", Text, sizeof(Text)),
       "failed to create the text input file\n");
    Stream = fopen("stdio-text-in.tmp", "r");
    ok(Stream != NULL, "failed to open the text input stream\n");
    if (!Stream)
        return;

    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_LL("fread translated text", fread(Buffer, 1, 4, Stream), 4, 7, 7, 0);
    CheckBuffer("fread translated-text buffer", Buffer, TextRead, sizeof(TextRead));
    rewind(Stream);
    CHECK_LL("first translated character", fgetc(Stream), 'a', 7, 7, 0);
    CHECK_LL("translated newline", fgetc(Stream), '\n', 7, 7, 0);
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgets translated text", fgets((char *)Buffer, sizeof(Buffer), Stream), Buffer, 7, 0);
    CheckBuffer("fgets translated-text buffer", Buffer, TextLine, sizeof(TextLine));
    fclose(Stream);
}

static void TestWriteError(void)
{
    static const unsigned char Data[10] = "0123456789";
    FILE *Stream;

    ok(CreateDataFile("stdio-in.tmp", Data, sizeof(Data)),
       "failed to recreate the write-error file\n");
    Stream = fopen("stdio-in.tmp", "rb");
    ok(Stream != NULL, "failed to open the write-error stream\n");
    if (!Stream)
        return;
    CHECK_LL("fputc read-only stream", fputc('x', Stream), EOF, EBADF, 7, 0);
    CHECK_LL("ferror after read-only write", ferror(Stream), 1, 7, 7, 0);
    fclose(Stream);
}

START_TEST(stdio_character_transfer)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(InvalidHandler);

    TestPushback();
    TestLineInput();
    TestTextTransfer();
    TestWriteError();

    _unlink("stdio-in.tmp");
    _unlink("stdio-text-in.tmp");
    _set_invalid_parameter_handler(OldHandler);
}
