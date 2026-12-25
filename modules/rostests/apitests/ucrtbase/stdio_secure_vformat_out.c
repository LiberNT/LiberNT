/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure variable-argument formatted stdio output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "stdio_secure_format_testlib.h"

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

static int CallVsprintfS(char *Buffer, size_t Count, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vsprintf_s(Buffer, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVsnprintfS(char *Buffer, size_t Count, size_t MaxCount, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vsnprintf_s(Buffer, Count, MaxCount, Format, Args);
    va_end(Args);
    return Result;
}

static int CallLegacyVsnprintfS(char *Buffer, size_t Count, size_t MaxCount, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = _vsnprintf_s(Buffer, Count, MaxCount, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVfprintfS(FILE *Stream, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfprintf_s(Stream, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVswprintfS(wchar_t *Buffer, size_t Count, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vswprintf_s(Buffer, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallLegacyVsnwprintfS(wchar_t *Buffer, size_t Count, size_t MaxCount, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = _vsnwprintf_s(Buffer, Count, MaxCount, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVfwprintfS(FILE *Stream, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfwprintf_s(Stream, Format, Args);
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

#define CHECK_FORMAT_STATE(label, expression, result, error_value, handler_count, expected_text) \
    do \
    { \
        char Buffer[80]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        size_t ExpectedLength = strlen(expected_text); \
        int Matches; \
        char Produced[160]; \
        ResetState(); \
        memset(Buffer, 0x5c, sizeof(Buffer)); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, CheckedValue, (long long)(result)); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, CheckedDosErrno); \
        ok(CheckedHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, CheckedHandlerCalls, (unsigned)(handler_count)); \
        Matches = SecureFormatNarrowEquals(Buffer, sizeof(Buffer), expected_text); \
        SecureFormatNarrowDiagnostic(Produced, sizeof(Produced), Buffer, sizeof(Buffer)); \
        ok(Matches, \
           "%s produced \"%s\", expected \"%s\"\n", \
           label, Produced, expected_text); \
        ok(Buffer[ExpectedLength] == '\0', "%s is not null-terminated\n", label); \
        ok((unsigned char)Buffer[ExpectedLength + 1] == 0x5c, \
           "%s wrote past the terminator\n", label); \
    } while (0)

#define CHECK_WFORMAT_STATE(label, expression, result, error_value, handler_count, expected_text) \
    do \
    { \
        wchar_t Buffer[64]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        size_t ExpectedLength = wcslen(expected_text); \
        int Matches; \
        char Produced[160]; \
        char WideExpected[160]; \
        ResetState(); \
        memset(Buffer, 0x5c, sizeof(Buffer)); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, CheckedValue, (long long)(result)); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, CheckedDosErrno); \
        ok(CheckedHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, CheckedHandlerCalls, (unsigned)(handler_count)); \
        Matches = SecureFormatWideEquals(Buffer, sizeof(Buffer) / sizeof(Buffer[0]), expected_text); \
        SecureFormatWideDiagnostic(Produced, sizeof(Produced), Buffer, sizeof(Buffer) / sizeof(Buffer[0])); \
        SecureFormatWideDiagnostic(WideExpected, sizeof(WideExpected), expected_text, ExpectedLength + 1); \
        ok(Matches, \
           "%s produced \"%s\", expected \"%s\"\n", label, Produced, WideExpected); \
        ok(Buffer[ExpectedLength] == L'\0', "%s is not null-terminated\n", label); \
        ok(Buffer[ExpectedLength + 1] == (wchar_t)0x5c5c, \
           "%s wrote past the terminator\n", label); \
    } while (0)

#define CHECK_SMALL_NARROW_OUTPUT(label, expression) \
    do \
    { \
        char Buffer[8]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        memset(Buffer, 0x5c, sizeof(Buffer)); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == -1, "%s returned %lld, expected -1\n", label, CheckedValue); \
        ok(CheckedErrno == ERANGE, "%s errno is %d, expected %d\n", label, CheckedErrno, ERANGE); \
        ok(CheckedDosErrno == 7, "%s doserrno is %lu, expected 7\n", label, CheckedDosErrno); \
        ok(CheckedHandlerCalls == 1, "%s invoked the handler %u times, expected 1\n", label, CheckedHandlerCalls); \
        ok(Buffer[0] == '\0', "%s did not empty the destination\n", label); \
        ok(Buffer[1] == 'b' && Buffer[2] == 'c' && Buffer[3] == '\0', \
           "%s did not leave the observed partial output\n", label); \
        ok((unsigned char)Buffer[4] == 0x5c, "%s wrote past the buffer\n", label); \
    } while (0)

#define CHECK_SMALL_WIDE_OUTPUT(label, expression) \
    do \
    { \
        wchar_t Buffer[8]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        memset(Buffer, 0x5c, sizeof(Buffer)); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == -1, "%s returned %lld, expected -1\n", label, CheckedValue); \
        ok(CheckedErrno == ERANGE, "%s errno is %d, expected %d\n", label, CheckedErrno, ERANGE); \
        ok(CheckedDosErrno == 7, "%s doserrno is %lu, expected 7\n", label, CheckedDosErrno); \
        ok(CheckedHandlerCalls == 1, "%s invoked the handler %u times, expected 1\n", label, CheckedHandlerCalls); \
        ok(Buffer[0] == L'\0', "%s did not empty the destination\n", label); \
        ok(Buffer[1] == L'b' && Buffer[2] == L'c' && Buffer[3] == L'\0', \
           "%s did not leave the observed partial output\n", label); \
        ok(Buffer[4] == (wchar_t)0x5c5c, "%s wrote past the buffer\n", label); \
    } while (0)

#define CHECK_UNTOUCHED_NARROW(label, expression, error_value) \
    do \
    { \
        char Buffer[8]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        memset(Buffer, 0x5c, sizeof(Buffer)); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == -1, "%s returned %lld, expected -1\n", label, CheckedValue); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == 7, "%s doserrno is %lu, expected 7\n", label, CheckedDosErrno); \
        ok(CheckedHandlerCalls == 1, "%s invoked the handler %u times, expected 1\n", label, CheckedHandlerCalls); \
        ok((unsigned char)Buffer[0] == 0x5c, "%s modified the buffer\n", label); \
    } while (0)

#define CHECK_UNTOUCHED_WIDE(label, expression, error_value) \
    do \
    { \
        wchar_t Buffer[8]; \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        memset(Buffer, 0x5c, sizeof(Buffer)); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == -1, "%s returned %lld, expected -1\n", label, CheckedValue); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == 7, "%s doserrno is %lu, expected 7\n", label, CheckedDosErrno); \
        ok(CheckedHandlerCalls == 1, "%s invoked the handler %u times, expected 1\n", label, CheckedHandlerCalls); \
        ok(Buffer[0] == (wchar_t)0x5c5c, "%s modified the buffer\n", label); \
    } while (0)

static void TestVsnprintfS(void)
{
    CHECK_FORMAT_STATE("secure vsnprintf basic output", CallLegacyVsnprintfS(Buffer, 32, 32, "A%04d%s", 7, "zy"), 7, 7, 0, "A0007zy");
    CHECK_FORMAT_STATE("secure vsnprintf fitting output", CallVsnprintfS(Buffer, 10, 10, "abc%d", 12), 5, 7, 0, "abc12");
    CHECK_FORMAT_STATE("secure vsnprintf exact output", CallVsnprintfS(Buffer, 5, 5, "abcd"), 4, 7, 0, "abcd");
    CHECK_FORMAT_STATE("legacy secure vsnprintf accepts exact count at the buffer edge", CallLegacyVsnprintfS(Buffer, 5, 4, "abcd"), 4, 7, 0, "abcd");
    CHECK_FORMAT_STATE("secure snprintf accepts exact count at the buffer edge", _snprintf_s(Buffer, 5, 4, "abcd"), 4, 7, 0, "abcd");
    CHECK_FORMAT_STATE("secure vsnprintf truncates with _TRUNCATE", CallVsnprintfS(Buffer, 4, _TRUNCATE, "abcdef"), -1, 7, 0, "abc");
    CHECK_SMALL_NARROW_OUTPUT("secure vsnprintf rejects truncation without enough room", CallVsnprintfS(Buffer, 4, 4, "abcdef"));
    CHECK_FORMAT_STATE("secure vsnprintf honors a smaller maximum count", CallVsnprintfS(Buffer, 32, 3, "abcdef"), -1, 7, 0, "abc");
    CHECK_FORMAT_STATE("secure vsnprintf writes an empty string for a zero maximum count", CallVsnprintfS(Buffer, 32, 0, "abcdef"), -1, 7, 0, "");
    CHECK_UNTOUCHED_NARROW("zero-size secure vsnprintf is invalid", CallVsnprintfS(Buffer, 0, _TRUNCATE, "abc"), EINVAL);
    CHECK_STATE_LL("null zero-size secure vsnprintf is invalid", CallVsnprintfS(NULL, 0, _TRUNCATE, "abc"), -1, EINVAL, 7, 1);
    CHECK_STATE_LL("secure vsnprintf rejects a null buffer with nonzero size", CallVsnprintfS(NULL, 4, _TRUNCATE, "abc"), -1, EINVAL, 7, 1);
    CHECK_UNTOUCHED_NARROW("secure vsnprintf rejects a null format", CallVsnprintfS(Buffer, 4, _TRUNCATE, NULL), EINVAL);
}

static void TestVsprintfS(void)
{
    CHECK_FORMAT_STATE("secure vsprintf basic output", CallVsprintfS(Buffer, 32, "A%04d%s", 7, "zy"), 7, 7, 0, "A0007zy");
    CHECK_SMALL_NARROW_OUTPUT("secure vsprintf rejects a small buffer", CallVsprintfS(Buffer, 4, "abcdef"));
    CHECK_UNTOUCHED_NARROW("zero-size secure vsprintf is invalid", CallVsprintfS(Buffer, 0, "abc"), EINVAL);
}

static void TestVfprintfS(void)
{
    FILE *Stream = NULL;
    unsigned char Buffer[16];
    size_t ReadSize;
    long Position;
    int CloseResult;
    char Path[MAX_PATH];

    if (!CreateSecureFormatTempFile("vformat-out", Path, sizeof(Path)))
    {
        ok(0, "failed to create the vfprintf/vfwprintf test stream fixture\n");
        return;
    }
    Stream = fopen(Path, "wb");
    ok(Stream != NULL, "failed to open the vfprintf_s test stream\n");
    if (!Stream)
        goto Cleanup;

    CHECK_STATE_LL("vfprintf_s returns the byte count", CallVfprintfS(Stream, "A%04d%s", 7, "zy"), 7, 7, 7, 0);
    Position = ftell(Stream);
    CloseResult = fclose(Stream);
    Stream = NULL;
    if (CloseResult != 0)
    {
        ok(0, "formatted output fixture close failed\n");
        goto Cleanup;
    }
    ok(Position == 7, "vfprintf_s position is %ld, expected 7\n", Position);

    Stream = fopen(Path, "rb");
    ok(Stream != NULL, "failed to reopen the vfprintf_s test stream\n");
    if (!Stream)
        goto Cleanup;
    memset(Buffer, 0, sizeof(Buffer));
    ReadSize = fread(Buffer, 1, sizeof(Buffer), Stream);
    fclose(Stream);
    Stream = NULL;
    ok(ReadSize == 7, "vfprintf_s byte read length is %lu, expected 7\n", (unsigned long)ReadSize);
    ok(memcmp(Buffer, "A0007zy", 7) == 0, "vfprintf_s wrote incorrect bytes\n");

    Stream = fopen(Path, "rb");
    ok(Stream != NULL, "failed to open the read-only vfprintf_s test stream\n");
    if (!Stream)
        goto Cleanup;
    CHECK_STATE_LL("vfprintf_s to a read-only stream fails", CallVfprintfS(Stream, "x"), -1, EBADF, 7, 0);
    fclose(Stream);
    Stream = NULL;

    CHECK_STATE_LL("vfprintf_s rejects a null stream", CallVfprintfS(NULL, "x"), -1, EINVAL, 7, 1);

    Stream = fopen(Path, "wb");
    ok(Stream != NULL, "failed to reopen the vfprintf_s null-format stream\n");
    if (!Stream)
        goto Cleanup;
    CHECK_STATE_LL("vfprintf_s rejects a null format", CallVfprintfS(Stream, NULL), -1, EINVAL, 7, 1);
    fclose(Stream);
    Stream = NULL;

Cleanup:
    if (Stream)
        fclose(Stream);
    _unlink(Path);
}

static void TestVsnwprintfS(void)
{
    CHECK_WFORMAT_STATE("secure vsnwprintf basic output", CallLegacyVsnwprintfS(Buffer, 32, 32, L"A%04d%s", 7, "zy"), 7, 7, 0, L"A0007zy");
    CHECK_WFORMAT_STATE("secure vsnwprintf fitting output", CallLegacyVsnwprintfS(Buffer, 10, 10, L"abc%d", 12), 5, 7, 0, L"abc12");
    CHECK_WFORMAT_STATE("legacy secure vsnwprintf accepts exact count at the buffer edge", CallLegacyVsnwprintfS(Buffer, 5, 4, L"abcd"), 4, 7, 0, L"abcd");
    CHECK_WFORMAT_STATE("secure vsnwprintf truncates with _TRUNCATE", CallLegacyVsnwprintfS(Buffer, 4, _TRUNCATE, L"abcdef"), -1, 7, 0, L"abc");
    CHECK_SMALL_WIDE_OUTPUT("secure vsnwprintf rejects truncation without enough room", CallLegacyVsnwprintfS(Buffer, 4, 4, L"abcdef"));
    CHECK_WFORMAT_STATE("secure vsnwprintf honors a smaller maximum count", CallLegacyVsnwprintfS(Buffer, 32, 3, L"abcdef"), -1, 7, 0, L"abc");
    CHECK_UNTOUCHED_WIDE("zero-size secure vsnwprintf is invalid", CallLegacyVsnwprintfS(Buffer, 0, _TRUNCATE, L"abc"), EINVAL);
    CHECK_STATE_LL("null zero-size secure vsnwprintf is invalid", CallLegacyVsnwprintfS(NULL, 0, _TRUNCATE, L"abc"), -1, EINVAL, 7, 1);
    CHECK_STATE_LL("secure vsnwprintf rejects a null buffer with nonzero size", CallLegacyVsnwprintfS(NULL, 4, _TRUNCATE, L"abc"), -1, EINVAL, 7, 1);
    CHECK_UNTOUCHED_WIDE("secure vsnwprintf rejects a null format", CallLegacyVsnwprintfS(Buffer, 4, _TRUNCATE, NULL), EINVAL);
}

static void TestVswprintfS(void)
{
    CHECK_WFORMAT_STATE("secure vswprintf basic output", CallVswprintfS(Buffer, 32, L"A%04d%s", 7, "zy"), 7, 7, 0, L"A0007zy");
    CHECK_SMALL_WIDE_OUTPUT("secure vswprintf rejects a small buffer", CallVswprintfS(Buffer, 4, L"abcdef"));
    CHECK_UNTOUCHED_WIDE("zero-size secure vswprintf is invalid", CallVswprintfS(Buffer, 0, L"abc"), EINVAL);
}

static void TestVfwprintfS(void)
{
    static const unsigned char ExpectedBytes[] =
    {
        'A', 0, '0', 0, '0', 0, '0', 0, '7', 0, 'z', 0, 'y', 0
    };
    FILE *Stream = NULL;
    unsigned char Buffer[32];
    size_t ReadSize;
    long Position;
    int CloseResult;
    char Path[MAX_PATH];

    if (!CreateSecureFormatTempFile("vformat-out", Path, sizeof(Path)))
    {
        ok(0, "failed to create the vfprintf/vfwprintf test stream fixture\n");
        return;
    }
    Stream = fopen(Path, "wb");
    ok(Stream != NULL, "failed to open the vfwprintf_s test stream\n");
    if (!Stream)
        goto Cleanup;

    CHECK_STATE_LL("vfwprintf_s returns the wide-character count", CallVfwprintfS(Stream, L"A%04d%s", 7, "zy"), 7, 7, 7, 0);
    Position = ftell(Stream);
    CloseResult = fclose(Stream);
    Stream = NULL;
    if (CloseResult != 0)
    {
        ok(0, "formatted output fixture close failed\n");
        goto Cleanup;
    }
    ok(Position == 14, "vfwprintf_s byte position is %ld, expected 14\n", Position);

    Stream = fopen(Path, "rb");
    ok(Stream != NULL, "failed to reopen the vfwprintf_s test stream\n");
    if (!Stream)
        goto Cleanup;
    memset(Buffer, 0, sizeof(Buffer));
    ReadSize = fread(Buffer, 1, sizeof(Buffer), Stream);
    fclose(Stream);
    Stream = NULL;
    ok(ReadSize == sizeof(ExpectedBytes), "vfwprintf_s byte read length is %lu, expected %lu\n",
       (unsigned long)ReadSize, (unsigned long)sizeof(ExpectedBytes));
    ok(memcmp(Buffer, ExpectedBytes, sizeof(ExpectedBytes)) == 0,
       "vfwprintf_s wrote incorrect binary bytes\n");

    Stream = fopen(Path, "rb");
    ok(Stream != NULL, "failed to open the read-only vfwprintf_s test stream\n");
    if (!Stream)
        goto Cleanup;
    CHECK_STATE_LL("vfwprintf_s to a read-only stream fails", CallVfwprintfS(Stream, L"x"), -1, EBADF, 7, 0);
    fclose(Stream);
    Stream = NULL;

    CHECK_STATE_LL("vfwprintf_s rejects a null stream", CallVfwprintfS(NULL, L"x"), -1, EINVAL, 7, 1);

    Stream = fopen(Path, "wb");
    ok(Stream != NULL, "failed to reopen the vfwprintf_s null-format stream\n");
    if (!Stream)
        goto Cleanup;
    CHECK_STATE_LL("vfwprintf_s rejects a null format", CallVfwprintfS(Stream, NULL), -1, EINVAL, 7, 1);
    fclose(Stream);
    Stream = NULL;

Cleanup:
    if (Stream)
        fclose(Stream);
    _unlink(Path);
}

START_TEST(stdio_secure_vformat_out)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(InvalidHandler);
    TestVsnprintfS();
    TestVsprintfS();
    TestVfprintfS();
    TestVsnwprintfS();
    TestVswprintfS();
    TestVfwprintfS();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
