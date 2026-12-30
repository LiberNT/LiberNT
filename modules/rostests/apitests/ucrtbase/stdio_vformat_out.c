/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for variable-argument formatted stdio output
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <stdarg.h>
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

static int CallVsprintf(char *Buffer, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vsprintf(Buffer, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVsnprintf(char *Buffer, size_t Count, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vsnprintf(Buffer, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallLegacyVsnprintf(char *Buffer, size_t Count, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = _vsnprintf(Buffer, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVfprintf(FILE *Stream, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfprintf(Stream, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVswprintf(wchar_t *Buffer, size_t Count, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vswprintf(Buffer, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallLegacyVsnwprintf(wchar_t *Buffer, size_t Count, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = _vsnwprintf(Buffer, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVfwprintf(FILE *Stream, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfwprintf(Stream, Format, Args);
    va_end(Args);
    return Result;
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
        char Buffer[80]; \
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

#define CHECK_WFORMAT(label, expression, result, expected_text) \
    do \
    { \
        wchar_t Buffer[64]; \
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

static void TestVsprintf(void)
{
    CHECK_FORMAT("vsprintf formats integer and string arguments", CallVsprintf(Buffer, "A%04d%s", 7, "zy"), 7, "A0007zy");
    CHECK_FORMAT("vsprintf forwards mixed argument types", CallVsprintf(Buffer, "M%d|%.2f|%c|%s|%lld|%zu", -42, 12.25, 'Z', "ok", -1234567890123ll, (size_t)123), 34, "M-42|12.25|Z|ok|-1234567890123|123");
}

static void TestVsnprintf(void)
{
    char Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_FORMAT("vsnprintf fitting output", CallVsnprintf(Buffer, 10, "abc%d", 12), 5, "abc12");
    CHECK_FORMAT("vsnprintf exact output", CallVsnprintf(Buffer, 5, "abcd"), 4, "abcd");
    CHECK_FORMAT("vsnprintf truncated output", CallVsnprintf(Buffer, 4, "abcdef"), 6, "abc");

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = CallVsnprintf(Buffer, 0, "abc");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == 3, "zero-size vsnprintf returned %lld, expected 3\n", CheckedValue);
    ok(CheckedErrno == 7, "zero-size vsnprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "zero-size vsnprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "zero-size vsnprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok((unsigned char)Buffer[0] == 0x5c, "zero-size vsnprintf modified the buffer\n");

    CHECK_STATE_LL("null zero-size vsnprintf is valid", CallVsnprintf(NULL, 0, "abc"), 3, 7, 7, 0);
}

static void TestLegacyVsnprintf(void)
{
    char Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_FORMAT("legacy vsnprintf fitting output", CallLegacyVsnprintf(Buffer, 10, "abc%d", 12), 5, "abc12");
    CHECK_FORMAT("legacy vsnprintf exact output", CallLegacyVsnprintf(Buffer, 5, "abcd"), 4, "abcd");

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = CallLegacyVsnprintf(Buffer, 4, "abcdef");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "truncated legacy vsnprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == 7, "truncated legacy vsnprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "truncated legacy vsnprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "truncated legacy vsnprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(memcmp(Buffer, "abcd", 4) == 0, "truncated legacy vsnprintf produced incorrect bytes\n");
    ok((unsigned char)Buffer[4] == 0x5c, "truncated legacy vsnprintf wrote a terminator\n");
}

static void TestNarrowInvalidArguments(void)
{
    char Buffer[16];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_STATE_LL("legacy vsnprintf rejects a null buffer with nonzero size", CallLegacyVsnprintf(NULL, 4, "abc"), -1, EINVAL, 7, 1);

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = CallVsnprintf(Buffer, 4, NULL);
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "null-format vsnprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == EINVAL, "null-format vsnprintf errno is %d, expected %d\n", CheckedErrno, EINVAL);
    ok(CheckedDosErrno == 7, "null-format vsnprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 1, "null-format vsnprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok((unsigned char)Buffer[0] == 0x5c, "null-format vsnprintf modified the buffer\n");
}

static void TestVfprintf(void)
{
    FILE *Stream;
    unsigned char Buffer[16];
    size_t ReadSize;
    long Position;

    _unlink("stdio-vformat.tmp");
    Stream = fopen("stdio-vformat.tmp", "wb");
    ok(Stream != NULL, "failed to open the vfprintf test stream\n");
    if (!Stream)
        return;

    CHECK_STATE_LL("vfprintf returns the byte count", CallVfprintf(Stream, "A%04d%s", 7, "zy"), 7, 7, 7, 0);
    Position = ftell(Stream);
    fclose(Stream);
    ok(Position == 7, "vfprintf position is %ld, expected 7\n", Position);

    Stream = fopen("stdio-vformat.tmp", "rb");
    ok(Stream != NULL, "failed to reopen the vfprintf test stream\n");
    if (!Stream)
        return;
    memset(Buffer, 0, sizeof(Buffer));
    ReadSize = fread(Buffer, 1, sizeof(Buffer), Stream);
    fclose(Stream);
    ok(ReadSize == 7, "vfprintf byte read length is %lu, expected 7\n", (unsigned long)ReadSize);
    ok(memcmp(Buffer, "A0007zy", 7) == 0, "vfprintf wrote incorrect bytes\n");

    Stream = fopen("stdio-vformat.tmp", "rb");
    ok(Stream != NULL, "failed to open the read-only vfprintf test stream\n");
    if (!Stream)
        return;
    CHECK_STATE_LL("vfprintf to a read-only stream fails", CallVfprintf(Stream, "x"), -1, EBADF, 7, 0);
    fclose(Stream);

    CHECK_STATE_LL("vfprintf rejects a null stream", CallVfprintf(NULL, "x"), -1, EINVAL, 7, 1);
    _unlink("stdio-vformat.tmp");
}

static void TestVswprintf(void)
{
    wchar_t Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_WFORMAT("vswprintf formats integer and narrow-string arguments", CallVswprintf(Buffer, 32, L"A%04d%s", 7, "zy"), 7, L"A0007zy");
    CHECK_WFORMAT("vswprintf forwards mixed argument types", CallVswprintf(Buffer, 64, L"M%d|%.2f|%lc|%ls|%lld|%zu", -42, 12.25, L'Z', L"ok", -1234567890123ll, (size_t)123), 34, L"M-42|12.25|Z|ok|-1234567890123|123");
    CHECK_WFORMAT("vswprintf fitting output", CallVswprintf(Buffer, 10, L"abc%d", 12), 5, L"abc12");
    CHECK_WFORMAT("vswprintf exact output", CallVswprintf(Buffer, 5, L"abcd"), 4, L"abcd");
    CHECK_WFORMAT("vswprintf truncated output", CallVswprintf(Buffer, 4, L"abcdef"), -1, L"abc");

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = CallVswprintf(Buffer, 0, L"abc");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "zero-size vswprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == 7, "zero-size vswprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "zero-size vswprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "zero-size vswprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(Buffer[0] == (wchar_t)0x5c5c, "zero-size vswprintf modified the buffer\n");

    CHECK_STATE_LL("null zero-size vswprintf is valid", CallVswprintf(NULL, 0, L"abc"), 3, 7, 7, 0);
}

static void TestLegacyVsnwprintf(void)
{
    wchar_t Buffer[8];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_WFORMAT("legacy vsnwprintf fitting output", CallLegacyVsnwprintf(Buffer, 10, L"abc%d", 12), 5, L"abc12");
    CHECK_WFORMAT("legacy vsnwprintf exact output", CallLegacyVsnwprintf(Buffer, 5, L"abcd"), 4, L"abcd");

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = CallLegacyVsnwprintf(Buffer, 4, L"abcdef");
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "truncated legacy vsnwprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == 7, "truncated legacy vsnwprintf errno is %d, expected 7\n", CheckedErrno);
    ok(CheckedDosErrno == 7, "truncated legacy vsnwprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 0, "truncated legacy vsnwprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(memcmp(Buffer, L"abcd", 4 * sizeof(wchar_t)) == 0,
       "truncated legacy vsnwprintf produced incorrect wide characters\n");
    ok(Buffer[4] == (wchar_t)0x5c5c, "truncated legacy vsnwprintf wrote a terminator\n");
}

static void TestWideInvalidArguments(void)
{
    wchar_t Buffer[16];
    long long CheckedValue;
    int CheckedErrno;
    unsigned long CheckedDosErrno;
    unsigned CheckedHandlerCalls;

    CHECK_STATE_LL("legacy vsnwprintf rejects a null buffer with nonzero size", CallLegacyVsnwprintf(NULL, 4, L"abc"), -1, EINVAL, 7, 1);

    ResetState();
    memset(Buffer, 0x5c, sizeof(Buffer));
    CheckedValue = CallVswprintf(Buffer, 4, NULL);
    CheckedErrno = errno;
    CheckedDosErrno = (unsigned long)_doserrno;
    CheckedHandlerCalls = HandlerCalls;
    ok(CheckedValue == -1, "null-format vswprintf returned %lld, expected -1\n", CheckedValue);
    ok(CheckedErrno == EINVAL, "null-format vswprintf errno is %d, expected %d\n", CheckedErrno, EINVAL);
    ok(CheckedDosErrno == 7, "null-format vswprintf doserrno is %lu, expected 7\n", CheckedDosErrno);
    ok(CheckedHandlerCalls == 1, "null-format vswprintf invoked the handler %u times\n", CheckedHandlerCalls);
    ok(Buffer[0] == (wchar_t)0x5c5c, "null-format vswprintf modified the buffer\n");
}

static void TestVfwprintf(void)
{
    static const unsigned char ExpectedBytes[] =
    {
        'A', 0, '0', 0, '0', 0, '0', 0, '7', 0, 'z', 0, 'y', 0
    };
    FILE *Stream;
    unsigned char Buffer[32];
    size_t ReadSize;
    long Position;

    _unlink("stdio-vformat.tmp");
    Stream = fopen("stdio-vformat.tmp", "wb");
    ok(Stream != NULL, "failed to open the vfwprintf test stream\n");
    if (!Stream)
        return;

    CHECK_STATE_LL("vfwprintf returns the wide-character count", CallVfwprintf(Stream, L"A%04d%s", 7, "zy"), 7, 7, 7, 0);
    Position = ftell(Stream);
    fclose(Stream);
    ok(Position == 14, "vfwprintf byte position is %ld, expected 14\n", Position);

    Stream = fopen("stdio-vformat.tmp", "rb");
    ok(Stream != NULL, "failed to reopen the vfwprintf test stream\n");
    if (!Stream)
        return;
    memset(Buffer, 0, sizeof(Buffer));
    ReadSize = fread(Buffer, 1, sizeof(Buffer), Stream);
    fclose(Stream);
    ok(ReadSize == sizeof(ExpectedBytes), "vfwprintf byte read length is %lu, expected %lu\n",
       (unsigned long)ReadSize, (unsigned long)sizeof(ExpectedBytes));
    ok(memcmp(Buffer, ExpectedBytes, sizeof(ExpectedBytes)) == 0,
       "vfwprintf wrote incorrect binary bytes\n");

    Stream = fopen("stdio-vformat.tmp", "rb");
    ok(Stream != NULL, "failed to open the read-only vfwprintf test stream\n");
    if (!Stream)
        return;
    CHECK_STATE_LL("vfwprintf to a read-only stream fails", CallVfwprintf(Stream, L"x"), -1, EBADF, 7, 0);
    fclose(Stream);

    CHECK_STATE_LL("vfwprintf rejects a null stream", CallVfwprintf(NULL, L"x"), -1, EINVAL, 7, 1);
    _unlink("stdio-vformat.tmp");
}

START_TEST(stdio_vformat_out)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestVsprintf();
    TestVsnprintf();
    TestLegacyVsnprintf();
    TestNarrowInvalidArguments();
    TestVfprintf();
    TestVswprintf();
    TestLegacyVsnwprintf();
    TestWideInvalidArguments();
    TestVfwprintf();
    _set_invalid_parameter_handler(OldHandler);
}
