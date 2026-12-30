/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure variable-argument formatted stdio input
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

static void FillMemoryWithSentinel(void *Memory, size_t Size)
{
    memset(Memory, 0x5c, Size);
}

static int CallVsscanfS(const char *Input, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vsscanf_s(Input, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVswscanfS(const wchar_t *Input, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vswscanf_s(Input, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVfscanfS(FILE *Stream, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfscanf_s(Stream, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVfwscanfS(FILE *Stream, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfwscanf_s(Stream, Format, Args);
    va_end(Args);
    return Result;
}

static char InputPath[MAX_PATH];

static FILE *OpenInput(const char *Text)
{
    return OpenSecureFormatInputFile("vformat-in", Text, 1, strlen(Text), InputPath, sizeof(InputPath));
}

static FILE *OpenWideInput(const wchar_t *Text)
{
    return OpenSecureFormatInputFile("vformat-in", Text, sizeof(wchar_t), wcslen(Text), InputPath, sizeof(InputPath));
}

#define CHECK_STATE(label, expression, expected_result, expected_errno, expected_handler) \
    do \
    { \
        int CheckedResult; \
        ResetState(); \
        CheckedResult = (expression); \
        ok(CheckedResult == (expected_result), "%s returned %d, expected %d\n", \
           label, CheckedResult, (expected_result)); \
        ok(errno == (expected_errno), "%s errno is %d, expected %d\n", \
           label, errno, (expected_errno)); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == (expected_handler), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, HandlerCalls, (unsigned)(expected_handler)); \
    } while (0)

#define CHECK_NARROW_STRING(label, output, expression, expected_result, expected_errno, expected_text) \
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
        ok(errno == (expected_errno), "%s errno is %d, expected %d\n", \
           label, errno, (expected_errno)); \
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

#define CHECK_WIDE_STRING(label, output, expression, expected_result, expected_errno, expected_text) \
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
        ok(errno == (expected_errno), "%s errno is %d, expected %d\n", \
           label, errno, (expected_errno)); \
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


#define CHECK_NARROW_LITERAL(label, output, expected_text) \
    do \
    { \
        int Matches; \
        char Produced[160]; \
        Matches = SecureFormatNarrowEquals((output), sizeof(output), (expected_text)); \
        SecureFormatNarrowDiagnostic(Produced, sizeof(Produced), (output), sizeof(output)); \
        ok(Matches, "%s produced \"%s\", expected \"%s\"\n", \
           label, Produced, (expected_text)); \
    } while (0)

#define CHECK_WIDE_LITERAL(label, output, expected_text) \
    do \
    { \
        int Matches; \
        char Produced[160]; \
        char WideExpected[160]; \
        Matches = SecureFormatWideEquals((output), sizeof(output) / sizeof((output)[0]), (expected_text)); \
        SecureFormatWideDiagnostic(Produced, sizeof(Produced), (output), sizeof(output) / sizeof((output)[0])); \
        SecureFormatWideDiagnostic(WideExpected, sizeof(WideExpected), (expected_text), wcslen(expected_text) + 1); \
        ok(Matches, "%s produced \"%s\", expected \"%s\"\n", label, Produced, WideExpected); \
    } while (0)

#define CHECK_LONG_NARROW(label, output, expression, expected_result) \
    do \
    { \
        int CheckedResult; \
        ResetState(); \
        FillMemoryWithSentinel((output), sizeof(output)); \
        CheckedResult = (expression); \
        ok(CheckedResult == (expected_result), "%s returned %d, expected %d\n", \
           label, CheckedResult, (expected_result)); \
        ok(errno == ENOMEM, "%s errno is %d, expected %d\n", label, errno, ENOMEM); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == 0, "%s invoked the handler %u times\n", label, HandlerCalls); \
        ok((output)[0] == '\0', "%s did not empty the first output byte\n", label); \
        ok((output)[1] == 'b' && (output)[2] == 'c', "%s did not leave the observed partial output\n", label); \
        ok((unsigned char)(output)[3] == 0x5c, "%s wrote past the observed partial output\n", label); \
    } while (0)

#define CHECK_LONG_WIDE(label, output, expression) \
    do \
    { \
        int CheckedResult; \
        ResetState(); \
        FillMemoryWithSentinel((output), sizeof(output)); \
        CheckedResult = (expression); \
        ok(CheckedResult == 0, "%s returned %d, expected 0\n", label, CheckedResult); \
        ok(errno == ENOMEM, "%s errno is %d, expected %d\n", label, errno, ENOMEM); \
        ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n", \
           label, (unsigned long)_doserrno); \
        ok(HandlerCalls == 0, "%s invoked the handler %u times\n", label, HandlerCalls); \
        ok((output)[0] == L'\0', "%s did not empty the first output character\n", label); \
        ok((output)[1] == L'b' && (output)[2] == L'c', "%s did not leave the observed partial output\n", label); \
        ok((output)[3] == (wchar_t)0x5c5c, "%s wrote past the observed partial output\n", label); \
    } while (0)

static void TestNarrowStringInput(void)
{
    char Buffer[32];
    int Value;
    int Count;
    int Result;

    ResetState();
    Value = 0;
    Count = -1;
    Result = CallVsscanfS("123abc", "%d%n", &Value, &Count);
    ok(Result == 1, "secure vsscanf integer returned %d, expected 1\n", Result);
    ok(errno == 7, "secure vsscanf integer errno is %d\n", errno);
    ok((unsigned long)_doserrno == 7, "secure vsscanf integer doserrno is %lu\n", (unsigned long)_doserrno);
    ok(HandlerCalls == 0, "secure vsscanf integer invoked the handler %u times\n", HandlerCalls);
    ok(Value == 123, "secure vsscanf integer value is %d\n", Value);
    ok(Count == 3, "secure vsscanf integer count is %d\n", Count);

    ResetState();
    Value = 0;
    Count = -1;
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Result = CallVsscanfS("123 abc", "%d%9s%n", &Value, Buffer, (unsigned)sizeof(Buffer), &Count);
    ok(Result == 2, "basic secure vsscanf returned %d, expected 2\n", Result);
    ok(errno == 7, "basic secure vsscanf errno is %d\n", errno);
    ok(HandlerCalls == 0, "basic secure vsscanf invoked the handler %u times\n", HandlerCalls);
    ok(Value == 123, "basic secure vsscanf value is %d\n", Value);
    CHECK_NARROW_LITERAL("basic secure vsscanf string", Buffer, "abc");
    ok((unsigned char)Buffer[4] == 0x5c, "basic secure vsscanf modified data after the terminator\n");
    ok(Count == 7, "basic secure vsscanf count is %d\n", Count);

    CHECK_NARROW_STRING("secure vsscanf exact string fit", Buffer, CallVsscanfS("abc", "%3s", Buffer, (unsigned)4), 1, 7, "abc");
    CHECK_NARROW_STRING("secure vsscanf width limits a long string", Buffer, CallVsscanfS("abcdef", "%3s", Buffer, (unsigned)4), 1, 7, "abc");
    CHECK_LONG_NARROW("secure vsscanf rejects a counted long string", Buffer, CallVsscanfS("abcdef", "%6s", Buffer, (unsigned)4), 0);
    CHECK_LONG_NARROW("secure vsscanf rejects an uncounted long string", Buffer, CallVsscanfS("abcdef", "%s", Buffer, (unsigned)4), 0);

    ResetState();
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Result = CallVsscanfS("a", "%s", Buffer, (unsigned)1);
    ok(Result == EOF, "size-one secure vsscanf returned %d, expected %d\n", Result, EOF);
    ok(errno == ENOMEM, "size-one secure vsscanf errno is %d, expected %d\n", errno, ENOMEM);
    ok(HandlerCalls == 0, "size-one secure vsscanf invoked the handler %u times\n", HandlerCalls);
    ok(Buffer[0] == '\0', "size-one secure vsscanf first byte is not empty\n");
    ok((unsigned char)Buffer[1] == 0x5c, "size-one secure vsscanf wrote past the terminator\n");

    ResetState();
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Result = CallVsscanfS("a", "%s", Buffer, (unsigned)0);
    ok(Result == 0, "size-zero secure vsscanf returned %d, expected 0\n", Result);
    ok(errno == ENOMEM, "size-zero secure vsscanf errno is %d, expected %d\n", errno, ENOMEM);
    ok(HandlerCalls == 0, "size-zero secure vsscanf invoked the handler %u times\n", HandlerCalls);
    ok((unsigned char)Buffer[0] == 0x5c, "size-zero secure vsscanf modified the buffer\n");

    CHECK_LONG_NARROW("secure vsscanf rejects width five with size four", Buffer, CallVsscanfS("abcde", "%5s", Buffer, (unsigned)4), 0);
    CHECK_NARROW_STRING("secure vsscanf scanset", Buffer, CallVsscanfS("abcdef", "%[abc]", Buffer, (unsigned)4), 1, 7, "abc");
    CHECK_LONG_NARROW("secure vsscanf rejects a long scanset", Buffer, CallVsscanfS("abcdef", "%[abcdef]", Buffer, (unsigned)4), 0);
}

static void TestNarrowCharactersAndInvalidInput(void)
{
    char Buffer[8];
    int Value;
    int Result;

    ResetState();
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Result = CallVsscanfS("xyz", "%c", Buffer, (unsigned)2);
    ok(Result == 1, "secure vsscanf character returned %d, expected 1\n", Result);
    ok(errno == 7, "secure vsscanf character errno is %d\n", errno);
    ok(HandlerCalls == 0, "secure vsscanf character invoked the handler %u times\n", HandlerCalls);
    ok(Buffer[0] == 'x', "secure vsscanf character is %#x\n", (unsigned char)Buffer[0]);
    ok((unsigned char)Buffer[1] == 0x5c, "secure vsscanf character wrote a terminator\n");

    ResetState();
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Result = CallVsscanfS("xyz", "%2c", Buffer, (unsigned)3);
    ok(Result == 1, "secure vsscanf counted characters returned %d, expected 1\n", Result);
    ok(Buffer[0] == 'x' && Buffer[1] == 'y', "secure vsscanf counted characters differ\n");
    ok((unsigned char)Buffer[2] == 0x5c, "secure vsscanf counted characters wrote a terminator\n");

    ResetState();
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Result = CallVsscanfS("abc", "%*s");
    ok(Result == 0, "suppressed secure vsscanf returned %d, expected 0\n", Result);
    ok(errno == 7, "suppressed secure vsscanf errno is %d\n", errno);
    ok(HandlerCalls == 0, "suppressed secure vsscanf invoked the handler %u times\n", HandlerCalls);
    ok((unsigned char)Buffer[0] == 0x5c, "suppressed secure vsscanf modified local storage\n");

    Value = 7;
    CHECK_STATE("secure vsscanf conversion mismatch", CallVsscanfS("abc", "%d", &Value), 0, 7, 0);
    Value = 7;
    CHECK_STATE("secure vsscanf empty input", CallVsscanfS("", "%d", &Value), EOF, 7, 0);
    Value = 7;
    CHECK_STATE("secure vsscanf rejects a null input", CallVsscanfS(NULL, "%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("secure vsscanf rejects a null format", CallVsscanfS("1", NULL, &Value), EOF, EINVAL, 1);
    CHECK_STATE("secure vsscanf rejects a null output", CallVsscanfS("1", "%d", NULL), EOF, EINVAL, 1);
}

static void TestWideStringInput(void)
{
    wchar_t WideBuffer[32];
    char NarrowBuffer[32];
    int Value;
    int Count;
    int Result;

    ResetState();
    Value = 0;
    Count = -1;
    FillMemoryWithSentinel(WideBuffer, sizeof(WideBuffer));
    Result = CallVswscanfS(L"123 abc", L"%d%5ls%n", &Value, WideBuffer, (unsigned)16, &Count);
    ok(Result == 2, "basic secure vswscanf returned %d, expected 2\n", Result);
    ok(errno == 7, "basic secure vswscanf errno is %d\n", errno);
    ok(HandlerCalls == 0, "basic secure vswscanf invoked the handler %u times\n", HandlerCalls);
    ok(Value == 123, "basic secure vswscanf value is %d\n", Value);
    CHECK_WIDE_LITERAL("basic secure vswscanf string", WideBuffer, L"abc");
    ok(WideBuffer[4] == (wchar_t)0x5c5c, "basic secure vswscanf modified data after the terminator\n");
    ok(Count == 7, "basic secure vswscanf count is %d\n", Count);

    CHECK_WIDE_STRING("secure vswscanf width limits a wide string", WideBuffer, CallVswscanfS(L"abcdef", L"%3ls", WideBuffer, (unsigned)4), 1, 7, L"abc");
    CHECK_LONG_WIDE("secure vswscanf rejects a counted long wide string", WideBuffer, CallVswscanfS(L"abcdef", L"%6ls", WideBuffer, (unsigned)4));
    CHECK_NARROW_STRING("secure vswscanf narrow string output", NarrowBuffer, CallVswscanfS(L"abc", L"%3s", NarrowBuffer, (unsigned)4), 1, 7, "abc");
    CHECK_NARROW_STRING("secure vswscanf opposite narrow string output", NarrowBuffer, CallVswscanfS(L"abc", L"%3S", NarrowBuffer, (unsigned)4), 1, 7, "abc");
    CHECK_LONG_NARROW("secure vswscanf rejects a long narrow string", NarrowBuffer, CallVswscanfS(L"abcdef", L"%s", NarrowBuffer, (unsigned)4), 0);

    ResetState();
    FillMemoryWithSentinel(WideBuffer, sizeof(WideBuffer));
    Result = CallVswscanfS(L"xyz", L"%lc", WideBuffer, (unsigned)2);
    ok(Result == 1, "secure vswscanf wide character returned %d, expected 1\n", Result);
    ok(errno == 7, "secure vswscanf wide character errno is %d\n", errno);
    ok(HandlerCalls == 0, "secure vswscanf wide character invoked the handler %u times\n", HandlerCalls);
    ok(WideBuffer[0] == L'x', "secure vswscanf wide character differs\n");
    ok(WideBuffer[1] == (wchar_t)0x5c5c, "secure vswscanf wide character wrote a terminator\n");

    CHECK_WIDE_STRING("secure vswscanf wide scanset", WideBuffer, CallVswscanfS(L"abcdef", L"%l[abc]", WideBuffer, (unsigned)4), 1, 7, L"abc");

    Value = 7;
    CHECK_STATE("secure vswscanf conversion mismatch", CallVswscanfS(L"abc", L"%d", &Value), 0, 7, 0);
    Value = 7;
    CHECK_STATE("secure vswscanf rejects a null input", CallVswscanfS(NULL, L"%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("secure vswscanf rejects a null format", CallVswscanfS(L"1", NULL, &Value), EOF, EINVAL, 1);
}

static void TestStreamInput(void)
{
    FILE *Stream;
    char NarrowBuffer[32];
    wchar_t WideBuffer[32];
    int Value;
    int Result;
    long Position;

    Stream = OpenInput("123 abc");
    ok(Stream != NULL, "failed to open the vfscanf_s stream\n");
    if (Stream)
    {
        ResetState();
        Value = 0;
        FillMemoryWithSentinel(NarrowBuffer, sizeof(NarrowBuffer));
        Result = CallVfscanfS(Stream, "%d%9s", &Value, NarrowBuffer, (unsigned)sizeof(NarrowBuffer));
        Position = ftell(Stream);
        fclose(Stream);
        _unlink(InputPath);
        ok(Result == 2, "basic vfscanf_s returned %d, expected 2\n", Result);
        ok(errno == 7, "basic vfscanf_s errno is %d\n", errno);
        ok(HandlerCalls == 0, "basic vfscanf_s invoked the handler %u times\n", HandlerCalls);
        ok(Value == 123, "basic vfscanf_s value is %d\n", Value);
        CHECK_NARROW_LITERAL("basic vfscanf_s string", NarrowBuffer, "abc");
        ok(Position == 7, "basic vfscanf_s position is %ld, expected 7\n", Position);
    }

    Stream = OpenInput("abc");
    ok(Stream != NULL, "failed to open the vfscanf_s mismatch stream\n");
    if (Stream)
    {
        ResetState();
        Value = 7;
        Result = CallVfscanfS(Stream, "%d", &Value);
        Position = ftell(Stream);
        fclose(Stream);
        _unlink(InputPath);
        ok(Result == 0, "vfscanf_s mismatch returned %d, expected 0\n", Result);
        ok(errno == 7, "vfscanf_s mismatch errno is %d\n", errno);
        ok(Value == 7, "vfscanf_s mismatch modified the value\n");
        ok(Position == 0, "vfscanf_s mismatch position is %ld, expected 0\n", Position);
    }

    Value = 7;
    CHECK_STATE("vfscanf_s rejects a null stream", CallVfscanfS(NULL, "%d", &Value), EOF, EINVAL, 1);
    Stream = OpenInput("1");
    ok(Stream != NULL, "failed to open the vfscanf_s null-format stream\n");
    if (Stream)
    {
        Value = 7;
        CHECK_STATE("vfscanf_s rejects a null format", CallVfscanfS(Stream, NULL, &Value), EOF, EINVAL, 1);
        fclose(Stream);
        _unlink(InputPath);
    }

    Stream = OpenWideInput(L"123 abc");
    ok(Stream != NULL, "failed to open the vfwscanf_s stream\n");
    if (Stream)
    {
        ResetState();
        Value = 0;
        FillMemoryWithSentinel(WideBuffer, sizeof(WideBuffer));
        Result = CallVfwscanfS(Stream, L"%d%5ls", &Value, WideBuffer, (unsigned)16);
        Position = ftell(Stream);
        fclose(Stream);
        _unlink(InputPath);
        ok(Result == 2, "basic vfwscanf_s returned %d, expected 2\n", Result);
        ok(errno == 7, "basic vfwscanf_s errno is %d\n", errno);
        ok(HandlerCalls == 0, "basic vfwscanf_s invoked the handler %u times\n", HandlerCalls);
        ok(Value == 123, "basic vfwscanf_s value is %d\n", Value);
        CHECK_WIDE_LITERAL("basic vfwscanf_s string", WideBuffer, L"abc");
        ok(Position == 14, "basic vfwscanf_s position is %ld, expected 14\n", Position);
    }

    Stream = OpenWideInput(L"abc");
    ok(Stream != NULL, "failed to open the vfwscanf_s mismatch stream\n");
    if (Stream)
    {
        ResetState();
        Value = 7;
        Result = CallVfwscanfS(Stream, L"%d", &Value);
        Position = ftell(Stream);
        fclose(Stream);
        _unlink(InputPath);
        ok(Result == 0, "vfwscanf_s mismatch returned %d, expected 0\n", Result);
        ok(errno == 7, "vfwscanf_s mismatch errno is %d\n", errno);
        ok(Value == 7, "vfwscanf_s mismatch modified the value\n");
        ok(Position == 0, "vfwscanf_s mismatch position is %ld, expected 0\n", Position);
    }

    Value = 7;
    CHECK_STATE("vfwscanf_s rejects a null stream", CallVfwscanfS(NULL, L"%d", &Value), EOF, EINVAL, 1);
    Stream = OpenWideInput(L"1");
    ok(Stream != NULL, "failed to open the vfwscanf_s null-format stream\n");
    if (Stream)
    {
        Value = 7;
        CHECK_STATE("vfwscanf_s rejects a null format", CallVfwscanfS(Stream, NULL, &Value), EOF, EINVAL, 1);
        fclose(Stream);
        _unlink(InputPath);
    }
    _unlink(InputPath);
}

START_TEST(stdio_secure_vformat_in)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(InvalidHandler);
    TestNarrowStringInput();
    TestNarrowCharactersAndInvalidInput();
    TestWideStringInput();
    TestStreamInput();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
