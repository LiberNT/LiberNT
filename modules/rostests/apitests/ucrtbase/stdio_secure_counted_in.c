/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for counted secure formatted stdio input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <errno.h>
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

#define CHECK_LONG_NARROW(label, output, expression) \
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

static void TestNarrowCountedInput(void)
{
    char Buffer[8];
    char NoNullInput[3] = { 'a', 'b', 'c' };
    char ExactFiveInput[5] = { 'a', 'b', 'c', 'd', 'e' };
    char OverFiveInput[6] = { 'a', 'b', 'c', 'd', 'e', 'f' };
    char EmbeddedNullInput[4] = { 'a', 'b', '\0', 'd' };
    int Value;
    int Count;

    Value = 0;
    Count = -1;
    CHECK_STATE("counted secure input reads a full integer",
                _snscanf_s("12345", 5, "%d%n", &Value, &Count), 1, 7, 0);
    ok(Value == 12345, "full counted integer value is %d\n", Value);
    ok(Count == 5, "full counted integer count is %d\n", Count);

    Value = 0;
    Count = -1;
    CHECK_STATE("counted secure input truncates an integer",
                _snscanf_s("12345", 2, "%d%n", &Value, &Count), 1, 7, 0);
    ok(Value == 12, "truncated counted integer value is %d\n", Value);
    ok(Count == 2, "truncated counted integer count is %d\n", Count);

    Value = 7;
    Count = -1;
    CHECK_STATE("counted secure input rejects an empty count as end of input",
                _snscanf_s("12345", 0, "%d%n", &Value, &Count), EOF, 7, 0);
    ok(Value == 7, "zero-count counted integer modified the value\n");
    ok(Count == -1, "zero-count counted integer count is %d\n", Count);

    Value = 0;
    Count = -1;
    CHECK_STATE("counted secure input stops at the terminator before the count",
                _snscanf_s("123", 99, "%d%n", &Value, &Count), 1, 7, 0);
    ok(Value == 123, "large-count integer value is %d\n", Value);
    ok(Count == 3, "large-count integer count is %d\n", Count);

    Value = 0;
    Count = -1;
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    CHECK_STATE("counted secure input stops before a character conversion at the count",
                _snscanf_s("12abc", 2, "%d%c%n", &Value, Buffer, (unsigned)1, &Count), 1, 7, 0);
    ok(Value == 12, "end-of-count integer value is %d\n", Value);
    ok(Count == -1, "end-of-count input reached %%n\n");
    ok((unsigned char)Buffer[0] == 0x5c, "end-of-count input wrote the character output\n");

    CHECK_NARROW_STRING("counted secure input accepts an unterminated counted string",
                        Buffer, _snscanf_s(NoNullInput, 3, "%s", Buffer, (unsigned)4), 1, 7, "abc");
    CHECK_NARROW_STRING("counted secure input limits a string to the count",
                        Buffer, _snscanf_s("abcdef", 3, "%s", Buffer, (unsigned)4), 1, 7, "abc");
    CHECK_NARROW_STRING("counted secure input accepts five characters at the input edge",
                        Buffer, _snscanf_s(ExactFiveInput, 5, "%s", Buffer, (unsigned)6), 1, 7, "abcde");
    CHECK_NARROW_STRING("counted secure input stops after five counted input characters",
                        Buffer, _snscanf_s(OverFiveInput, 5, "%s", Buffer, (unsigned)6), 1, 7, "abcde");
    CHECK_NARROW_STRING("counted secure input stops a string at an embedded terminator",
                        Buffer, _snscanf_s(EmbeddedNullInput, 4, "%s", Buffer, (unsigned)4), 1, 7, "ab");
    CHECK_LONG_NARROW("counted secure input rejects a long string",
                      Buffer, _snscanf_s("abcdef", 6, "%s", Buffer, (unsigned)4));
    CHECK_LONG_NARROW("counted secure input accepts a truncate count and still validates the output size",
                      Buffer, _snscanf_s("abcdef", _TRUNCATE, "%s", Buffer, (unsigned)4));
    CHECK_NARROW_STRING("counted secure input limits a scanset to the count",
                        Buffer, _snscanf_s("abcdef", 2, "%[abc]", Buffer, (unsigned)4), 1, 7, "ab");

    ResetState();
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    ok(_snscanf_s("xyz", 1, "%c", Buffer, (unsigned)1) == 1,
       "counted secure character input did not return 1\n");
    ok(errno == 7, "counted secure character input errno is %d\n", errno);
    ok(HandlerCalls == 0, "counted secure character input invoked the handler %u times\n", HandlerCalls);
    ok(Buffer[0] == 'x', "counted secure character input differs\n");
    ok((unsigned char)Buffer[1] == 0x5c, "counted secure character input wrote a terminator\n");

    Value = 7;
    CHECK_STATE("counted secure input rejects a null input with a zero count",
                _snscanf_s(NULL, 0, "%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("counted secure input rejects a null input",
                _snscanf_s(NULL, 1, "%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("counted secure input rejects a null format",
                _snscanf_s("1", 1, NULL, &Value), EOF, EINVAL, 1);
    CHECK_STATE("counted secure input rejects a null output",
                _snscanf_s("1", 1, "%d", NULL), EOF, EINVAL, 1);
}

static void TestWideCountedInput(void)
{
    wchar_t Buffer[8];
    wchar_t NoNullInput[3] = { L'a', L'b', L'c' };
    wchar_t EmbeddedNullInput[4] = { L'a', L'b', L'\0', L'd' };
    int Value;
    int Count;

    Value = 0;
    Count = -1;
    CHECK_STATE("counted secure wide input truncates an integer",
                _snwscanf_s(L"12345", 2, L"%d%n", &Value, &Count), 1, 7, 0);
    ok(Value == 12, "truncated counted wide integer value is %d\n", Value);
    ok(Count == 2, "truncated counted wide integer count is %d\n", Count);

    Value = 7;
    Count = -1;
    CHECK_STATE("counted secure wide input rejects an empty count as end of input",
                _snwscanf_s(L"12345", 0, L"%d%n", &Value, &Count), EOF, 7, 0);
    ok(Value == 7, "zero-count counted wide integer modified the value\n");
    ok(Count == -1, "zero-count counted wide integer count is %d\n", Count);

    Value = 0;
    Count = -1;
    CHECK_STATE("counted secure wide input stops at the terminator before the count",
                _snwscanf_s(L"123", 99, L"%d%n", &Value, &Count), 1, 7, 0);
    ok(Value == 123, "large-count wide integer value is %d\n", Value);
    ok(Count == 3, "large-count wide integer count is %d\n", Count);

    CHECK_WIDE_STRING("counted secure wide input accepts an unterminated counted string",
                      Buffer, _snwscanf_s(NoNullInput, 3, L"%ls", Buffer, (unsigned)4), 1, 7, L"abc");
    CHECK_WIDE_STRING("counted secure wide input limits a string to the character count",
                      Buffer, _snwscanf_s(L"abcdef", 3, L"%ls", Buffer, (unsigned)4), 1, 7, L"abc");
    CHECK_WIDE_STRING("counted secure wide input stops a string at an embedded terminator",
                      Buffer, _snwscanf_s(EmbeddedNullInput, 4, L"%ls", Buffer, (unsigned)4), 1, 7, L"ab");
    CHECK_LONG_WIDE("counted secure wide input rejects a long string",
                    Buffer, _snwscanf_s(L"abcdef", 6, L"%ls", Buffer, (unsigned)4));
    CHECK_LONG_WIDE("counted secure wide input accepts a truncate count and still validates the output size",
                    Buffer, _snwscanf_s(L"abcdef", _TRUNCATE, L"%ls", Buffer, (unsigned)4));
    CHECK_WIDE_STRING("counted secure wide input limits a scanset to the count",
                      Buffer, _snwscanf_s(L"abcdef", 2, L"%l[abc]", Buffer, (unsigned)4), 1, 7, L"ab");

    ResetState();
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    ok(_snwscanf_s(L"xyz", 1, L"%lc", Buffer, (unsigned)1) == 1,
       "counted secure wide character input did not return 1\n");
    ok(errno == 7, "counted secure wide character input errno is %d\n", errno);
    ok(HandlerCalls == 0, "counted secure wide character input invoked the handler %u times\n", HandlerCalls);
    ok(Buffer[0] == L'x', "counted secure wide character input differs\n");
    ok(Buffer[1] == (wchar_t)0x5c5c, "counted secure wide character input wrote a terminator\n");

    Value = 7;
    CHECK_STATE("counted secure wide input rejects a null input with a zero count",
                _snwscanf_s(NULL, 0, L"%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("counted secure wide input rejects a null input",
                _snwscanf_s(NULL, 1, L"%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("counted secure wide input rejects a null format",
                _snwscanf_s(L"1", 1, NULL, &Value), EOF, EINVAL, 1);
    CHECK_STATE("counted secure wide input rejects a null output",
                _snwscanf_s(L"1", 1, L"%d", NULL), EOF, EINVAL, 1);
}

START_TEST(stdio_secure_counted_in)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(InvalidHandler);
    TestNarrowCountedInput();
    TestWideCountedInput();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
