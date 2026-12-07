/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio wide-character transfer operations
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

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

#define CHECK_LL(label, expression, result, error_value, handler_count) \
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
        ok(Result == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, Result, (long long)(result)); \
        ok(ResultErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, ResultErrno, (error_value)); \
        ok(ResultDosErrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, ResultDosErrno); \
        ok(ResultHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, ResultHandlerCalls, (unsigned)(handler_count)); \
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

static void CheckWideBuffer(const char *Label,
                            const wchar_t *Actual,
                            const wchar_t *Expected,
                            size_t Length)
{
    ok(memcmp(Actual, Expected, Length * sizeof(*Actual)) == 0,
       "%s wide characters differ\n", Label);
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
    unsigned char Actual[64];
    HANDLE File;
    DWORD Length = 0;

    memset(Actual, 0, sizeof(Actual));
    File = CreateFileA(Name, GENERIC_READ, 0, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    ok((ULONG_PTR)File != (ULONG_PTR)-1, "%s could not be opened\n", Label);
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return;
    ok(ReadFile(File, Actual, sizeof(Actual), &Length, NULL) != FALSE,
       "%s could not be read\n", Label);
    CloseHandle(File);
    ok(Length == (DWORD)ExpectedLength, "%s is %lu bytes, expected %u\n",
       Label, (unsigned long)Length, (unsigned)ExpectedLength);
    CheckBuffer(Label, Actual, Expected, ExpectedLength);
}

static void TestWideWrites(void)
{
    static const unsigned char ExpectedBytes[] =
    {
        0x41, 0x00, 0xac, 0x20, 0x58, 0x00, 0x0a, 0x00
    };
    FILE *Stream;

    Stream = fopen("stdio-wide-out.tmp", "wb");
    ok(Stream != NULL, "failed to create the binary output stream\n");
    if (!Stream)
        return;

    CHECK_LL("fputwc writes an ASCII wide character", fputwc(L'A', Stream), L'A', 7, 0);
    CHECK_LL("fputwc writes a non-ASCII wide character", fputwc(0x20ac, Stream), 0x20ac, 7, 0);
    CHECK_LL("fputws writes without appending a newline", fputws(L"X\n", Stream), 0, 7, 0);
    ok(fclose(Stream) == 0, "failed to close the binary output stream\n");
    CheckFileBytes("binary wide output", "stdio-wide-out.tmp", ExpectedBytes, sizeof(ExpectedBytes));

    CHECK_LL("fputwc rejects a null stream", fputwc(L'x', NULL), WEOF, EINVAL, 1);
    CHECK_LL("fputws rejects a null stream", fputws(L"x", NULL), EOF, EINVAL, 1);
    CHECK_LL("fputws rejects a null string", fputws(NULL, stdout), EOF, EINVAL, 1);

    _unlink("stdio-wide-out.tmp");
}

static void TestTextWideWrites(void)
{
    static const unsigned char ExpectedBytes[] =
    {
        'a', '\r', '\n', 'b', '\r', '\n'
    };
    FILE *Stream;

    Stream = fopen("stdio-wide-text-out.tmp", "w");
    ok(Stream != NULL, "failed to create the text output stream\n");
    if (!Stream)
        return;

    CHECK_LL("text fputwc writes ASCII", fputwc(L'a', Stream), L'a', 7, 0);
    CHECK_LL("text fputwc writes a newline", fputwc(L'\n', Stream), L'\n', 7, 0);
    CHECK_LL("text fputws writes a string", fputws(L"b\n", Stream), 0, 7, 0);
    ok(fclose(Stream) == 0, "failed to close the text output stream\n");
    CheckFileBytes("text wide output", "stdio-wide-text-out.tmp", ExpectedBytes, sizeof(ExpectedBytes));

    _unlink("stdio-wide-text-out.tmp");
}

static void TestWideInputAndPushback(void)
{
    static const unsigned char Data[] =
    {
        0x41, 0x00, 0x42, 0x00, 0x43, 0x00, 0x44, 0x00
    };
    FILE *Stream;

    ok(CreateDataFile("stdio-wide-in.tmp", Data, sizeof(Data)),
       "failed to recreate the binary input file\n");
    Stream = fopen("stdio-wide-in.tmp", "rb");
    ok(Stream != NULL, "failed to open the binary input stream\n");
    if (!Stream)
        return;

    CHECK_LL("fgetwc reads the first wide character", fgetwc(Stream), L'A', 7, 0);
    CHECK_LL("ungetwc pushes back a replacement", ungetwc(L'X', Stream), L'X', 7, 0);
    CHECK_LL("fgetwc reads the pushed-back character", fgetwc(Stream), L'X', 7, 0);

    rewind(Stream);
    CHECK_LL("ungetwc succeeds at the start", ungetwc(L'Q', Stream), L'Q', 7, 0);
    CHECK_LL("a second consecutive ungetwc fails", ungetwc(L'R', Stream), WEOF, 7, 0);
    CHECK_LL("fgetwc reads the start pushback", fgetwc(Stream), L'Q', 7, 0);

    while (fgetwc(Stream) != WEOF)
        ;
    CHECK_LL("feof is set after wide EOF", feof(Stream), 1, 7, 0);
    CHECK_LL("ungetwc succeeds after EOF", ungetwc(L'Z', Stream), L'Z', 7, 0);
    CHECK_LL("ungetwc clears EOF", feof(Stream), 0, 7, 0);
    CHECK_LL("fgetwc reads the EOF pushback", fgetwc(Stream), L'Z', 7, 0);
    CHECK_LL("ungetwc rejects WEOF", ungetwc(WEOF, Stream), WEOF, 7, 0);
    fclose(Stream);

    CHECK_LL("fgetwc rejects a null stream", fgetwc(NULL), WEOF, EINVAL, 1);
    CHECK_LL("ungetwc rejects a null stream", ungetwc(L'x', NULL), WEOF, EINVAL, 1);

    _unlink("stdio-wide-in.tmp");
}

static void TestWideLineInput(void)
{
    static const unsigned char Data[] =
    {
        0x41, 0x00, 0x42, 0x00, 0x43, 0x00, 0x44, 0x00
    };
    wchar_t Buffer[8];
    FILE *Stream;

    ok(CreateDataFile("stdio-wide-in.tmp", Data, sizeof(Data)),
       "failed to recreate the line input file\n");
    Stream = fopen("stdio-wide-in.tmp", "rb");
    ok(Stream != NULL, "failed to open the line input stream\n");
    if (!Stream)
        return;

    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgetws honors the character count", fgetws(Buffer, 3, Stream), Buffer, 7, 0);
    CheckWideBuffer("counted fgetws buffer", Buffer, L"AB", 3);

    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgetws reads the remaining characters", fgetws(Buffer, 16, Stream), Buffer, 7, 0);
    CheckWideBuffer("remaining fgetws buffer", Buffer, L"CD", 3);

    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgetws fails at EOF", fgetws(Buffer, 16, Stream), NULL, 7, 0);
    ok(Buffer[0] == 0x5a5a, "EOF fgetws modified the buffer\n");

    rewind(Stream);
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("fgetws count one reads no character", fgetws(Buffer, 1, Stream), Buffer, 7, 0);
    ok(Buffer[0] == L'\0' && Buffer[1] == 0x5a5a,
       "count-one fgetws did not write only the terminator\n");

    CHECK_PTR("fgetws count zero null returns null", fgetws(NULL, 0, Stream), NULL, 7, 0);
    CHECK_PTR("fgetws rejects a negative count", fgetws(Buffer, -1, Stream), NULL, EINVAL, 1);
    CHECK_PTR("fgetws rejects a null buffer", fgetws(NULL, 2, Stream), NULL, EINVAL, 1);
    fclose(Stream);

    CHECK_PTR("fgetws rejects a null stream", fgetws(Buffer, 2, NULL), NULL, EINVAL, 1);
    _unlink("stdio-wide-in.tmp");
}

static void TestTextWideInput(void)
{
    static const unsigned char Data[] =
    {
        'a', '\r', '\n', 'b', '\r', '\n'
    };
    wchar_t Buffer[8];
    FILE *Stream;

    ok(CreateDataFile("stdio-wide-text-in.tmp", Data, sizeof(Data)),
       "failed to recreate the text input file\n");
    Stream = fopen("stdio-wide-text-in.tmp", "r");
    ok(Stream != NULL, "failed to open the text input stream\n");
    if (!Stream)
        return;

    CHECK_LL("text fgetwc reads ASCII", fgetwc(Stream), L'a', 7, 0);
    CHECK_LL("text fgetwc translates CRLF", fgetwc(Stream), L'\n', 7, 0);
    memset(Buffer, 0x5a, sizeof(Buffer));
    CHECK_PTR("text fgetws reads the rest", fgetws(Buffer, 16, Stream), Buffer, 7, 0);
    CheckWideBuffer("text fgetws buffer", Buffer, L"b\n", 3);
    fclose(Stream);

    _unlink("stdio-wide-text-in.tmp");
}

static void TestWideWriteErrors(void)
{
    static const unsigned char Data[] =
    {
        0x41, 0x00, 0x42, 0x00
    };
    FILE *Stream;

    ok(CreateDataFile("stdio-wide-in.tmp", Data, sizeof(Data)),
       "failed to recreate the error input file\n");
    Stream = fopen("stdio-wide-in.tmp", "rb");
    ok(Stream != NULL, "failed to open the read-only stream\n");
    if (Stream)
    {
        CHECK_LL("fputwc on a read-only stream fails", fputwc(L'x', Stream), WEOF, EBADF, 0);
        CHECK_LL("failed fputwc sets the error flag", ferror(Stream), 1, 7, 0);
        fclose(Stream);
    }

    Stream = fopen("stdio-wide-out.tmp", "wb");
    ok(Stream != NULL, "failed to open the write-only stream\n");
    if (Stream)
    {
        CHECK_LL("ungetwc on a write-only stream fails", ungetwc(L'x', Stream), WEOF, 7, 0);
        fclose(Stream);
    }

    _unlink("stdio-wide-in.tmp");
    _unlink("stdio-wide-out.tmp");
}

START_TEST(stdio_wide_transfer)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestWideWrites();
    TestTextWideWrites();
    TestWideInputAndPushback();
    TestWideLineInput();
    TestTextWideInput();
    TestWideWriteErrors();
    _set_invalid_parameter_handler(OldHandler);
}
