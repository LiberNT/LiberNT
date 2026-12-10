/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wide formatted stdio output
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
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

#define CHECK_STATE_LL(label, expression, result, error_value, dos_error, handler_count) \
    do \
    { \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, CheckedValue, (long long)(result)); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == (dos_error), "%s doserrno is %lu, expected %d\n", \
           label, CheckedDosErrno, (int)(dos_error)); \
        ok(CheckedHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, CheckedHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

#define CHECK_WFORMAT(label, expression, result, expected_text) \
    do \
    { \
        wchar_t Buffer[40]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        size_t ExpectedLength = wcslen(expected_text); \
        ResetState(); \
        memset(Buffer, 0x5c, sizeof(Buffer)); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, CheckedValue, (long long)(result)); \
        ok(CheckedErrno == 7, "%s errno is %d, expected 7\n", \
           label, CheckedErrno); \
        ok(CheckedDosErrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, CheckedDosErrno); \
        ok(CheckedHandlerCalls == 0, \
           "%s invoked the invalid-parameter handler %u times\n", \
           label, CheckedHandlerCalls); \
        ok(wcscmp(Buffer, expected_text) == 0, \
           "%s produced incorrect wide output\n", label); \
        ok(Buffer[ExpectedLength] == L'\0', "%s is not null-terminated\n", label); \
        ok(Buffer[ExpectedLength + 1] == (wchar_t)0x5c5c, \
           "%s wrote past the terminator\n", label); \
    } while (0)

static void TestSwprintf(void)
{
    CHECK_WFORMAT("decimal integer", swprintf(Buffer, 32, L"%d", -42), 3, L"-42");
    CHECK_WFORMAT("unsigned integer", swprintf(Buffer, 32, L"%u", 4000000000u), 10, L"4000000000");
    CHECK_WFORMAT("hexadecimal integer", swprintf(Buffer, 32, L"%x", 0xdeadbeefu), 8, L"deadbeef");
    CHECK_WFORMAT("narrow character", swprintf(Buffer, 32, L"%c", 'A'), 1, L"A");
    CHECK_WFORMAT("wide character", swprintf(Buffer, 32, L"%C", L'B'), 1, L"B");
    CHECK_WFORMAT("narrow string", swprintf(Buffer, 32, L"%s", "hello"), 5, L"hello");
    CHECK_WFORMAT("wide string", swprintf(Buffer, 32, L"%S", L"hello"), 5, L"hello");
    CHECK_WFORMAT("explicit wide string", swprintf(Buffer, 32, L"%ls", L"wide"), 4, L"wide");
    CHECK_WFORMAT("explicit narrow string", swprintf(Buffer, 32, L"%hs", "narrow"), 6, L"narrow");
    CHECK_WFORMAT("right-aligned width", swprintf(Buffer, 32, L"%5d", 42), 5, L"   42");
    CHECK_WFORMAT("left-aligned width", swprintf(Buffer, 32, L"%-5d", 42), 5, L"42   ");
    CHECK_WFORMAT("zero-padded negative", swprintf(Buffer, 32, L"%05d", -42), 5, L"-0042");
    CHECK_WFORMAT("integer precision", swprintf(Buffer, 32, L"%.3d", 7), 3, L"007");
    CHECK_WFORMAT("narrow string width and precision", swprintf(Buffer, 32, L"%8.3s", "abcdef"), 8, L"     abc");
    CHECK_WFORMAT("wide string width and precision", swprintf(Buffer, 32, L"%8.3S", L"abcdef"), 8, L"     abc");
    CHECK_WFORMAT("plus flag", swprintf(Buffer, 32, L"%+d", 42), 3, L"+42");
    CHECK_WFORMAT("alternate hexadecimal", swprintf(Buffer, 32, L"%#x", 0xabu), 4, L"0xab");
    CHECK_WFORMAT("long long integer", swprintf(Buffer, 32, L"%lld", -1234567890123ll), 14, L"-1234567890123");
    CHECK_WFORMAT("size length", swprintf(Buffer, 32, L"%zu", (size_t)123456789u), 9, L"123456789");
    CHECK_WFORMAT("null narrow string", swprintf(Buffer, 32, L"%s", (char *)NULL), 6, L"(null)");
    CHECK_WFORMAT("null wide string", swprintf(Buffer, 32, L"%S", (wchar_t *)NULL), 6, L"(null)");
}

static void TestSwprintfBounds(void)
{
    wchar_t Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_WFORMAT("swprintf fitting output", swprintf(Buffer, 10, L"abc%d", 12), 5, L"abc12");
    CHECK_WFORMAT("swprintf exact output", swprintf(Buffer, 5, L"abcd"), 4, L"abcd");
    CHECK_WFORMAT("swprintf truncated output", swprintf(Buffer, 4, L"abcdef"), -1, L"abc");

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = swprintf(Buffer, 0, L"abc");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "zero-size swprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == 7, "zero-size swprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "zero-size swprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "zero-size swprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(Buffer[0] == (wchar_t)0x5c5c, "zero-size swprintf modified the buffer\n");

    CHECK_STATE_LL("null zero-size swprintf is valid", swprintf(NULL, 0, L"abc"), 3, 7, 7, 0);
}

static void TestLegacySnwprintf(void)
{
    wchar_t Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_WFORMAT("legacy snwprintf fitting output", _snwprintf(Buffer, 10, L"abc%d", 12), 5, L"abc12");
    CHECK_WFORMAT("legacy snwprintf exact output", _snwprintf(Buffer, 5, L"abcd"), 4, L"abcd");

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = _snwprintf(Buffer, 4, L"abcdef");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "truncated legacy snwprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == 7, "truncated legacy snwprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "truncated legacy snwprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "truncated legacy snwprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(memcmp(Buffer, L"abcd", 4 * sizeof(wchar_t)) == 0,
       "truncated legacy snwprintf produced incorrect wide characters\n");
    ok(Buffer[4] == (wchar_t)0x5c5c, "truncated legacy snwprintf wrote a terminator\n");

    CHECK_WFORMAT("uncounted legacy swprintf", _swprintf(Buffer, L"A%d", 7), 2, L"A7");
}

static void TestInvalidArguments(void)
{
    wchar_t Buffer[16];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_STATE_LL("swprintf rejects a null buffer with nonzero size", swprintf(NULL, 4, L"abc"), -1, EINVAL, 7, 1);

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = swprintf(Buffer, 4, NULL);
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "null-format swprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == EINVAL, "null-format swprintf errno is %d, expected %d\n", CheckedErrno, EINVAL);
    ok(CheckedDosErrno == 7, "null-format swprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 1, "null-format swprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(Buffer[0] == (wchar_t)0x5c5c, "null-format swprintf modified the buffer\n");
}

static void TestFwprintf(void)
{
    static const unsigned char ExpectedBytes[] =
    {
        'A', 0, '0', 0, '0', 0, '0', 0, '7', 0, 'z', 0, 'y', 0
    };
    FILE *Stream;
    unsigned char Buffer[32];
    size_t ReadSize;

    _unlink("stdio-wformat.tmp");
    Stream = fopen("stdio-wformat.tmp", "wb");
    ok(Stream != NULL, "failed to open the fwprintf test stream\n");
    if (!Stream)
        return;

    CHECK_STATE_LL("fwprintf returns the wide-character count", fwprintf(Stream, L"A%04d%s", 7, "zy"), 7, 7, 7, 0);
    fclose(Stream);

    Stream = fopen("stdio-wformat.tmp", "rb");
    ok(Stream != NULL, "failed to reopen the fwprintf test stream\n");
    if (!Stream)
        return;
    memset(Buffer, 0, sizeof(Buffer));
    ReadSize = fread(Buffer, 1, sizeof(Buffer), Stream);
    fclose(Stream);
    ok(ReadSize == sizeof(ExpectedBytes), "fwprintf byte read length is %lu, expected %lu\n",
       (unsigned long)ReadSize, (unsigned long)sizeof(ExpectedBytes));
    ok(memcmp(Buffer, ExpectedBytes, sizeof(ExpectedBytes)) == 0,
       "fwprintf wrote incorrect binary bytes\n");

    Stream = fopen("stdio-wformat.tmp", "rb");
    ok(Stream != NULL, "failed to open the read-only fwprintf test stream\n");
    if (!Stream)
        return;
    CHECK_STATE_LL("fwprintf to a read-only stream fails", fwprintf(Stream, L"x"), -1, EBADF, 7, 0);
    fclose(Stream);

    CHECK_STATE_LL("fwprintf rejects a null stream", fwprintf(NULL, L"x"), -1, EINVAL, 7, 1);
    _unlink("stdio-wformat.tmp");
}

START_TEST(stdio_wformat_out)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestSwprintf();
    TestSwprintfBounds();
    TestLegacySnwprintf();
    TestInvalidArguments();
    TestFwprintf();
    _set_invalid_parameter_handler(OldHandler);
}
