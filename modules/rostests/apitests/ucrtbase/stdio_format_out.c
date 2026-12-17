/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for narrow formatted stdio output
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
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

#define CHECK_FORMAT(label, expression, result, expected_text) \
    do \
    { \
        char Buffer[64]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        size_t ExpectedLength = strlen(expected_text); \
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
        ok(strcmp(Buffer, expected_text) == 0, \
           "%s produced \"%s\", expected \"%s\"\n", \
           label, Buffer, expected_text); \
        ok(Buffer[ExpectedLength] == '\0', "%s is not null-terminated\n", label); \
        ok((unsigned char)Buffer[ExpectedLength + 1] == 0x5c, \
           "%s wrote past the terminator\n", label); \
    } while (0)

static void TestSprintf(void)
{
    CHECK_FORMAT("decimal integer", sprintf(Buffer, "%d", -42), 3, "-42");
    CHECK_FORMAT("integer synonym", sprintf(Buffer, "%i", 42), 2, "42");
    CHECK_FORMAT("unsigned integer", sprintf(Buffer, "%u", 4000000000u), 10, "4000000000");
    CHECK_FORMAT("lowercase hexadecimal", sprintf(Buffer, "%x", 0xdeadbeefu), 8, "deadbeef");
    CHECK_FORMAT("uppercase hexadecimal", sprintf(Buffer, "%X", 0xdeadbeefu), 8, "DEADBEEF");
    CHECK_FORMAT("octal", sprintf(Buffer, "%o", 0777u), 3, "777");
    CHECK_FORMAT("character", sprintf(Buffer, "%c", 'A'), 1, "A");
    CHECK_FORMAT("string", sprintf(Buffer, "%s", "hello"), 5, "hello");
    CHECK_FORMAT("percent", sprintf(Buffer, "%%"), 1, "%");
    CHECK_FORMAT("right-aligned width", sprintf(Buffer, "%5d", 42), 5, "   42");
    CHECK_FORMAT("left-aligned width", sprintf(Buffer, "%-5d", 42), 5, "42   ");
    CHECK_FORMAT("zero-padded negative", sprintf(Buffer, "%05d", -42), 5, "-0042");
    CHECK_FORMAT("integer precision", sprintf(Buffer, "%.3d", 7), 3, "007");
    CHECK_FORMAT("string width and precision", sprintf(Buffer, "%8.3s", "abcdef"), 8, "     abc");
    CHECK_FORMAT("plus flag", sprintf(Buffer, "%+d", 42), 3, "+42");
    CHECK_FORMAT("space flag", sprintf(Buffer, "% d", 42), 3, " 42");
    CHECK_FORMAT("alternate hexadecimal", sprintf(Buffer, "%#x", 0xabu), 4, "0xab");
    CHECK_FORMAT("long long integer", sprintf(Buffer, "%lld", -1234567890123ll), 14, "-1234567890123");
    CHECK_FORMAT("size length", sprintf(Buffer, "%zu", (size_t)123456789u), 9, "123456789");
    CHECK_FORMAT("null string", sprintf(Buffer, "%s", (char *)NULL), 6, "(null)");
}

static void TestSnprintf(void)
{
    CHECK_FORMAT("snprintf fitting output", snprintf(Buffer, 10, "abc%d", 12), 5, "abc12");
    CHECK_FORMAT("snprintf exact output", snprintf(Buffer, 5, "abcd"), 4, "abcd");
    CHECK_FORMAT("snprintf truncated output", snprintf(Buffer, 4, "abcdef"), 6, "abc");
}

static void TestSnprintfZeroSize(void)
{
    char Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = snprintf(Buffer, 0, "abc");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == 3, "zero-size snprintf returned %lld, expected 3\n", CheckedValue);
    ok(CheckedErrno == 7, "zero-size snprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "zero-size snprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "zero-size snprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok((unsigned char)Buffer[0] == 0x5c, "zero-size snprintf modified the buffer\n");

    CHECK_STATE_LL("null zero-size snprintf is valid", snprintf(NULL, 0, "abc"), 3, 7, 7, 0);
}

static void TestLegacySnprintf(void)
{
    char Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_FORMAT("legacy snprintf fitting output", _snprintf(Buffer, 10, "abc%d", 12), 5, "abc12");
    CHECK_FORMAT("legacy snprintf exact output", _snprintf(Buffer, 5, "abcd"), 4, "abcd");

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = _snprintf(Buffer, 4, "abcdef");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "truncated legacy snprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == 7, "truncated legacy snprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "truncated legacy snprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "truncated legacy snprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(memcmp(Buffer, "abcd", 4) == 0, "truncated legacy snprintf produced incorrect bytes\n");
    ok((unsigned char)Buffer[4] == 0x5c, "truncated legacy snprintf wrote a terminator\n");
}

static void TestInvalidArguments(void)
{
    char Buffer[16];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_STATE_LL("sprintf rejects a null buffer", sprintf(NULL, "x"), -1, EINVAL, 7, 1);

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = sprintf(Buffer, NULL);
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "null-format sprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == EINVAL, "null-format sprintf errno is %d, expected %d\n", CheckedErrno, EINVAL);
    ok(CheckedDosErrno == 7, "null-format sprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 1, "null-format sprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok((unsigned char)Buffer[0] == 0x5c, "null-format sprintf modified the buffer\n");

    CHECK_STATE_LL("snprintf rejects a null buffer with nonzero size", snprintf(NULL, 4, "abc"), -1, EINVAL, 7, 1);

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = snprintf(Buffer, 4, NULL);
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "null-format snprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == EINVAL, "null-format snprintf errno is %d, expected %d\n", CheckedErrno, EINVAL);
    ok(CheckedDosErrno == 7, "null-format snprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 1, "null-format snprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok((unsigned char)Buffer[0] == 0x5c, "null-format snprintf modified the buffer\n");
}

static void TestFprintf(void)
{
    FILE *Stream;
    char Buffer[16];
    size_t ReadSize;

    _unlink("stdio-format.tmp");
    Stream = fopen("stdio-format.tmp", "wb");
    ok(Stream != NULL, "failed to open the fprintf test stream\n");
    if (!Stream)
        return;

    CHECK_STATE_LL("fprintf returns the byte count", fprintf(Stream, "A%04d%s", 7, "z"), 6, 7, 7, 0);
    fclose(Stream);

    Stream = fopen("stdio-format.tmp", "rb");
    ok(Stream != NULL, "failed to reopen the fprintf test stream\n");
    if (!Stream)
        return;
    memset(Buffer, 0, sizeof(Buffer));
    ReadSize = fread(Buffer, 1, sizeof(Buffer), Stream);
    fclose(Stream);
    ok(ReadSize == 6, "fprintf byte read length is %lu, expected 6\n", (unsigned long)ReadSize);
    ok(memcmp(Buffer, "A0007z", 6) == 0, "fprintf wrote incorrect bytes\n");

    Stream = fopen("stdio-format.tmp", "rb");
    ok(Stream != NULL, "failed to open the read-only fprintf test stream\n");
    if (!Stream)
        return;
    CHECK_STATE_LL("fprintf to a read-only stream fails", fprintf(Stream, "x"), -1, EBADF, 7, 0);
    fclose(Stream);

    CHECK_STATE_LL("fprintf rejects a null stream", fprintf(NULL, "x"), -1, EINVAL, 7, 1);
    _unlink("stdio-format.tmp");
}

START_TEST(stdio_format_out)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestSprintf();
    TestSnprintf();
    TestSnprintfZeroSize();
    TestLegacySnprintf();
    TestInvalidArguments();
    TestFprintf();
    _set_invalid_parameter_handler(OldHandler);
}
