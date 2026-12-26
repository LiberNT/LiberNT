/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure locale variable-argument formatted stdio output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <errno.h>
#include <locale.h>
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

static void FillMemoryWithSentinel(void *Memory, size_t Size)
{
    memset(Memory, 0x5c, Size);
}

static int CallVsprintfSL(char *Buffer, size_t Count, const char *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vsprintf_s_l(Buffer, Count, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVsnprintfSL(char *Buffer, size_t Count, size_t MaxCount, const char *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vsnprintf_s_l(Buffer, Count, MaxCount, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVswprintfSL(wchar_t *Buffer, size_t Count, const wchar_t *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vswprintf_s_l(Buffer, Count, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVsnwprintfSL(wchar_t *Buffer, size_t Count, size_t MaxCount, const wchar_t *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vsnwprintf_s_l(Buffer, Count, MaxCount, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVfprintfSL(FILE *Stream, const char *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vfprintf_s_l(Stream, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVfwprintfSL(FILE *Stream, const wchar_t *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vfwprintf_s_l(Stream, Format, Locale, Args);
    va_end(Args);
    return Result;
}

#define CHECK_NARROW_OUTPUT(label, output, expression, expected_result, expected_text) \
    do \
    { \
        size_t ExpectedLength = strlen(expected_text); \
        int CheckedResult; \
        int Matches; \
        char Produced[160]; \
        ResetState(); \
        FillMemoryWithSentinel((output), sizeof(output)); \
        CheckedResult = (expression); \
        ok(CheckedResult == (expected_result), "%s returned %d, expected %d\n", \
           label, CheckedResult, (expected_result)); \
        ok(errno == 7, "%s errno is %d, expected 7\n", label, errno); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == 0, "%s invoked the handler %u times\n", label, HandlerCalls); \
        Matches = SecureFormatNarrowEquals((output), sizeof(output), expected_text); \
        SecureFormatNarrowDiagnostic(Produced, sizeof(Produced), (output), sizeof(output)); \
        ok(Matches, "%s produced \"%s\", expected \"%s\"\n", \
           label, Produced, expected_text); \
        ok((output)[ExpectedLength] == '\0', "%s is not null-terminated\n", label); \
        ok((unsigned char)(output)[ExpectedLength + 1] == 0x5c, \
           "%s modified data after the terminator\n", label); \
    } while (0)

#define CHECK_WIDE_OUTPUT(label, output, expression, expected_result, expected_text) \
    do \
    { \
        size_t ExpectedLength = wcslen(expected_text); \
        int CheckedResult; \
        int Matches; \
        char Produced[160]; \
        char WideExpected[160]; \
        ResetState(); \
        FillMemoryWithSentinel((output), sizeof(output)); \
        CheckedResult = (expression); \
        ok(CheckedResult == (expected_result), "%s returned %d, expected %d\n", \
           label, CheckedResult, (expected_result)); \
        ok(errno == 7, "%s errno is %d, expected 7\n", label, errno); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == 0, "%s invoked the handler %u times\n", label, HandlerCalls); \
        Matches = SecureFormatWideEquals((output), sizeof(output) / sizeof((output)[0]), expected_text); \
        SecureFormatWideDiagnostic(Produced, sizeof(Produced), (output), sizeof(output) / sizeof((output)[0])); \
        SecureFormatWideDiagnostic(WideExpected, sizeof(WideExpected), expected_text, ExpectedLength + 1); \
        ok(Matches, "%s produced \"%s\", expected \"%s\"\n", label, Produced, WideExpected); \
        ok((output)[ExpectedLength] == L'\0', "%s is not null-terminated\n", label); \
        ok((output)[ExpectedLength + 1] == (wchar_t)0x5c5c, \
           "%s modified data after the terminator\n", label); \
    } while (0)

#define CHECK_UNTOUCHED_NARROW(label, output, expression) \
    do \
    { \
        int CheckedResult; \
        ResetState(); \
        FillMemoryWithSentinel((output), sizeof(output)); \
        CheckedResult = (expression); \
        ok(CheckedResult == -1, "%s returned %d, expected -1\n", label, CheckedResult); \
        ok(errno == EINVAL, "%s errno is %d, expected %d\n", label, errno, EINVAL); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == 1, "%s invoked the handler %u times, expected 1\n", label, HandlerCalls); \
        ok((unsigned char)(output)[0] == 0x5c, "%s modified the buffer\n", label); \
    } while (0)

#define CHECK_UNTOUCHED_WIDE(label, output, expression) \
    do \
    { \
        int CheckedResult; \
        ResetState(); \
        FillMemoryWithSentinel((output), sizeof(output)); \
        CheckedResult = (expression); \
        ok(CheckedResult == -1, "%s returned %d, expected -1\n", label, CheckedResult); \
        ok(errno == EINVAL, "%s errno is %d, expected %d\n", label, errno, EINVAL); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == 1, "%s invoked the handler %u times, expected 1\n", label, HandlerCalls); \
        ok((output)[0] == (wchar_t)0x5c5c, "%s modified the buffer\n", label); \
    } while (0)

#define CHECK_INVALID_STATE(label, expression) \
    do \
    { \
        int CheckedResult; \
        ResetState(); \
        CheckedResult = (expression); \
        ok(CheckedResult == -1, "%s returned %d, expected -1\n", label, CheckedResult); \
        ok(errno == EINVAL, "%s errno is %d, expected %d\n", label, errno, EINVAL); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == 1, "%s invoked the handler %u times, expected 1\n", label, HandlerCalls); \
    } while (0)

static void TestNarrowLocaleOutput(_locale_t CLocale, _locale_t German)
{
    char Buffer[32];

    CHECK_NARROW_OUTPUT("C locale secure vsprintf uses a decimal point",
                        Buffer, CallVsprintfSL(Buffer, sizeof(Buffer), "%.1f", CLocale, 123.5), 5, "123.5");
    CHECK_NARROW_OUTPUT("German locale secure vsprintf uses a decimal comma",
                        Buffer, CallVsprintfSL(Buffer, sizeof(Buffer), "%.1f", German, 123.5), 5, "123,5");
    CHECK_NARROW_OUTPUT("null-locale secure vsprintf uses the current locale",
                        Buffer, CallVsprintfSL(Buffer, sizeof(Buffer), "%.1f", NULL, 123.5), 5, "123.5");
    CHECK_NARROW_OUTPUT("German locale secure vsprintf formats mixed arguments",
                        Buffer, CallVsprintfSL(Buffer, sizeof(Buffer), "%d|%.1f|%s", German, 7, 12.5, "xy"), 9, "7|12,5|xy");

    CHECK_NARROW_OUTPUT("German locale secure vsnprintf truncates with _TRUNCATE",
                        Buffer, CallVsnprintfSL(Buffer, sizeof(Buffer), _TRUNCATE, "%.1f", German, 123.5), 5, "123,5");
    ok(Buffer[sizeof(Buffer) - 1] == '\0', "secure vsnprintf did not terminate the end of the buffer\n");
    CHECK_NARROW_OUTPUT("German locale secure vsnprintf accepts an exact fit",
                        Buffer, CallVsnprintfSL(Buffer, 6, _TRUNCATE, "%.1f", German, 123.5), 5, "123,5");
    CHECK_NARROW_OUTPUT("German locale secure vsnprintf truncates to the buffer size",
                        Buffer, CallVsnprintfSL(Buffer, 5, _TRUNCATE, "%.1f", German, 123.5), -1, "123,");

    CHECK_UNTOUCHED_NARROW("locale secure vsprintf rejects a null format",
                           Buffer, CallVsprintfSL(Buffer, sizeof(Buffer), NULL, German, 123.5));
    CHECK_INVALID_STATE("locale secure vsprintf rejects a null output",
                        CallVsprintfSL(NULL, 8, "%.1f", German, 123.5));
}

static void TestWideLocaleOutput(_locale_t CLocale, _locale_t German)
{
    wchar_t Buffer[32];

    CHECK_WIDE_OUTPUT("C locale secure vswprintf uses a decimal point",
                      Buffer, CallVswprintfSL(Buffer, sizeof(Buffer) / sizeof(Buffer[0]), L"%.1f", CLocale, 123.5), 5, L"123.5");
    CHECK_WIDE_OUTPUT("German locale secure vswprintf uses a decimal comma",
                      Buffer, CallVswprintfSL(Buffer, sizeof(Buffer) / sizeof(Buffer[0]), L"%.1f", German, 123.5), 5, L"123,5");
    CHECK_WIDE_OUTPUT("null-locale secure vswprintf uses the current locale",
                      Buffer, CallVswprintfSL(Buffer, sizeof(Buffer) / sizeof(Buffer[0]), L"%.1f", NULL, 123.5), 5, L"123.5");
    CHECK_WIDE_OUTPUT("German locale secure vswprintf formats mixed arguments",
                      Buffer, CallVswprintfSL(Buffer, sizeof(Buffer) / sizeof(Buffer[0]), L"%d|%.1f|%ls", German, 7, 12.5, L"xy"), 9, L"7|12,5|xy");

    CHECK_WIDE_OUTPUT("German locale secure vsnwprintf truncates with _TRUNCATE",
                      Buffer, CallVsnwprintfSL(Buffer, sizeof(Buffer) / sizeof(Buffer[0]), _TRUNCATE, L"%.1f", German, 123.5), 5, L"123,5");
    ok(Buffer[sizeof(Buffer) / sizeof(Buffer[0]) - 1] == L'\0', "secure vsnwprintf did not terminate the end of the buffer\n");
    CHECK_WIDE_OUTPUT("German locale secure vsnwprintf accepts an exact fit",
                      Buffer, CallVsnwprintfSL(Buffer, 6, _TRUNCATE, L"%.1f", German, 123.5), 5, L"123,5");
    CHECK_WIDE_OUTPUT("German locale secure vsnwprintf truncates to the buffer size",
                      Buffer, CallVsnwprintfSL(Buffer, 5, _TRUNCATE, L"%.1f", German, 123.5), -1, L"123,");

    CHECK_UNTOUCHED_WIDE("locale secure vswprintf rejects a null format",
                         Buffer, CallVswprintfSL(Buffer, sizeof(Buffer) / sizeof(Buffer[0]), NULL, German, 123.5));
    CHECK_INVALID_STATE("locale secure vswprintf rejects a null output",
                        CallVswprintfSL(NULL, 8, L"%.1f", German, 123.5));
}

static void TestNarrowStreamOutput(_locale_t German)
{
    FILE *Stream = NULL;
    char Buffer[16];
    size_t Size;
    long Position;
    int Result;
    int SavedErrno;
    int CloseResult;
    char Path[MAX_PATH];

    if (!CreateSecureFormatTempFile("locale-narrow-out", Path, sizeof(Path)))
    {
        ok(0, "failed to create the locale vfprintf_s stream fixture\n");
        return;
    }
    Stream = fopen(Path, "wb+");
    ok(Stream != NULL, "failed to open the locale vfprintf_s stream\n");
    if (!Stream)
        goto Cleanup;

    ResetState();
    Result = CallVfprintfSL(Stream, "%d|%.1f", German, 7, 12.5);
    Position = ftell(Stream);
    SavedErrno = errno;
    CloseResult = fclose(Stream);
    Stream = NULL;
    if (CloseResult != 0)
    {
        ok(0, "locale formatted output fixture close failed\n");
        goto Cleanup;
    }
    ok(Result == 6, "locale vfprintf_s returned %d, expected 6\n", Result);
    ok(SavedErrno == 7, "locale vfprintf_s errno is %d, expected 7\n", SavedErrno);
    ok(HandlerCalls == 0, "locale vfprintf_s invoked the handler %u times\n", HandlerCalls);
    ok(Position == 6, "locale vfprintf_s position is %ld, expected 6\n", Position);

    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Stream = fopen(Path, "rb");
    ok(Stream != NULL, "failed to reopen the locale vfprintf_s stream\n");
    if (Stream)
    {
        Size = fread(Buffer, 1, sizeof(Buffer), Stream);
        fclose(Stream);
        Stream = NULL;
        ok(Size == 6, "locale vfprintf_s byte read length is %lu, expected 6\n", (unsigned long)Size);
        ok(memcmp(Buffer, "7|12,5", 6) == 0, "locale vfprintf_s wrote incorrect bytes\n");
    }

Cleanup:
    if (Stream)
        fclose(Stream);
    _unlink(Path);
}

static void TestWideStreamOutput(_locale_t German)
{
    FILE *Stream = NULL;
    unsigned char Buffer[24];
    static const unsigned char Expected[] =
    {
        '7', 0, '|', 0, '1', 0, '2', 0, ',', 0, '5', 0
    };
    size_t Size;
    long Position;
    int Result;
    int SavedErrno;
    int CloseResult;
    char Path[MAX_PATH];

    if (!CreateSecureFormatTempFile("locale-wide-out", Path, sizeof(Path)))
    {
        ok(0, "failed to create the locale vfwprintf_s stream fixture\n");
        return;
    }
    Stream = fopen(Path, "wb+");
    ok(Stream != NULL, "failed to open the locale vfwprintf_s stream\n");
    if (!Stream)
        goto Cleanup;

    ResetState();
    Result = CallVfwprintfSL(Stream, L"%d|%.1f", German, 7, 12.5);
    Position = ftell(Stream);
    SavedErrno = errno;
    CloseResult = fclose(Stream);
    Stream = NULL;
    if (CloseResult != 0)
    {
        ok(0, "locale formatted output fixture close failed\n");
        goto Cleanup;
    }
    ok(Result == 6, "locale vfwprintf_s returned %d, expected 6\n", Result);
    ok(SavedErrno == 7, "locale vfwprintf_s errno is %d, expected 7\n", SavedErrno);
    ok(HandlerCalls == 0, "locale vfwprintf_s invoked the handler %u times\n", HandlerCalls);
    ok(Position == 12, "locale vfwprintf_s position is %ld, expected 12\n", Position);

    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Stream = fopen(Path, "rb");
    ok(Stream != NULL, "failed to reopen the locale vfwprintf_s stream\n");
    if (Stream)
    {
        Size = fread(Buffer, 1, sizeof(Buffer), Stream);
        fclose(Stream);
        Stream = NULL;
        ok(Size == sizeof(Expected), "locale vfwprintf_s byte read length is %lu, expected %lu\n",
           (unsigned long)Size, (unsigned long)sizeof(Expected));
        ok(memcmp(Buffer, Expected, sizeof(Expected)) == 0, "locale vfwprintf_s wrote incorrect bytes\n");
    }

Cleanup:
    if (Stream)
        fclose(Stream);
    _unlink(Path);
}

START_TEST(stdio_secure_vformat_out_locale)
{
    _invalid_parameter_handler OldHandler;
    _locale_t CLocale;
    _locale_t German;

    OldHandler = _set_thread_local_invalid_parameter_handler(InvalidHandler);
    CLocale = _create_locale(LC_ALL, "C");
    German = _create_locale(LC_ALL, "de-DE");
    ok(CLocale != NULL, "failed to create the C locale\n");
    ok(German != NULL, "failed to create the German locale\n");
    if (CLocale && German)
    {
        TestNarrowLocaleOutput(CLocale, German);
        TestWideLocaleOutput(CLocale, German);
        TestNarrowStreamOutput(German);
        TestWideStreamOutput(German);
    }
    if (German)
        _free_locale(German);
    if (CLocale)
        _free_locale(CLocale);
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
