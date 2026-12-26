/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for counted secure locale formatted input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <errno.h>
#include <locale.h>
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

static unsigned FloatBits(float Value)
{
    unsigned Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static void CheckState(const char *Label, int Result, int ExpectedResult,
                       int ExpectedErrno, unsigned ExpectedHandler)
{
    ok(Result == ExpectedResult, "%s returned %d, expected %d\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno is %d, expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n",
       Label, (unsigned long)_doserrno);
    ok(HandlerCalls == ExpectedHandler, "%s invoked the handler %u times, expected %u\n",
       Label, HandlerCalls, ExpectedHandler);
}

static void CheckNarrowFloat(const char *Label, const char *Input, size_t InputCount,
                             _locale_t Locale, int ExpectedResult, float ExpectedValue,
                             int ExpectedConsumed, char ExpectedNext)
{
    float Value = 0.0f;
    int Consumed = 99;
    char Next[1] = "?";
    int Result;

    ResetState();
    Result = _snscanf_s_l(Input, InputCount, "%f%n%c", Locale,
                          &Value, &Consumed, Next, (unsigned)1);
    CheckState(Label, Result, ExpectedResult, 7, 0);
    ok(FloatBits(Value) == FloatBits(ExpectedValue), "%s float bits are %08x, expected %08x\n",
       Label, FloatBits(Value), FloatBits(ExpectedValue));
    ok(Consumed == ExpectedConsumed, "%s count is %d, expected %d\n",
       Label, Consumed, ExpectedConsumed);
    ok(Next[0] == ExpectedNext, "%s next character is %#x, expected %#x\n",
       Label, (unsigned char)Next[0], (unsigned char)ExpectedNext);
}

static void CheckWideFloat(const char *Label, const wchar_t *Input, size_t InputCount,
                           _locale_t Locale, int ExpectedResult, float ExpectedValue,
                           int ExpectedConsumed, wchar_t ExpectedNext)
{
    float Value = 0.0f;
    int Consumed = 99;
    wchar_t Next[1] = L"?";
    int Result;

    ResetState();
    Result = _snwscanf_s_l(Input, InputCount, L"%f%n%c", Locale,
                           &Value, &Consumed, Next, (unsigned)1);
    CheckState(Label, Result, ExpectedResult, 7, 0);
    ok(FloatBits(Value) == FloatBits(ExpectedValue), "%s float bits are %08x, expected %08x\n",
       Label, FloatBits(Value), FloatBits(ExpectedValue));
    ok(Consumed == ExpectedConsumed, "%s count is %d, expected %d\n",
       Label, Consumed, ExpectedConsumed);
    ok(Next[0] == ExpectedNext, "%s next character is %#x, expected %#x\n",
       Label, (unsigned)Next[0], (unsigned)ExpectedNext);
}

static void CheckNarrowString(const char *Label, const char *Input, size_t InputCount,
                              int ExpectedResult, int ExpectedErrno,
                              char Expected0, char Expected1, char Expected2,
                              char Expected3, unsigned char Expected4)
{
    char Output[5];
    char Produced[160];
    int Matches;
    int Result;

    memset(Output, 0x5c, sizeof(Output));
    ResetState();
    Result = _snscanf_s_l(Input, InputCount, "%s", NULL, Output, (unsigned)sizeof(Output));
    ok(Result == ExpectedResult, "%s returned %d, expected %d\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno is %d, expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n",
       Label, (unsigned long)_doserrno);
    ok(HandlerCalls == 0, "%s invoked the handler %u times\n", Label, HandlerCalls);
    Matches = Output[0] == Expected0 && Output[1] == Expected1 && Output[2] == Expected2 &&
              Output[3] == Expected3 && (unsigned char)Output[4] == Expected4;
    SecureFormatNarrowDiagnostic(Produced, sizeof(Produced), Output, sizeof(Output));
    ok(Matches, "%s output bytes are \"%s\"\n", Label, Produced);
}

static void CheckWideString(const char *Label, const wchar_t *Input, size_t InputCount,
                            int ExpectedResult, int ExpectedErrno,
                            wchar_t Expected0, wchar_t Expected1, wchar_t Expected2,
                            wchar_t Expected3, wchar_t Expected4)
{
    wchar_t Output[5];
    char Produced[160];
    int Matches;
    int Result;

    memset(Output, 0x5c, sizeof(Output));
    ResetState();
    Result = _snwscanf_s_l(Input, InputCount, L"%ls", NULL, Output, (unsigned)5);
    ok(Result == ExpectedResult, "%s returned %d, expected %d\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno is %d, expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 7, "%s doserrno is %lu, expected 7\n",
       Label, (unsigned long)_doserrno);
    ok(HandlerCalls == 0, "%s invoked the handler %u times\n", Label, HandlerCalls);
    Matches = Output[0] == Expected0 && Output[1] == Expected1 && Output[2] == Expected2 &&
              Output[3] == Expected3 && Output[4] == Expected4;
    SecureFormatWideDiagnostic(Produced, sizeof(Produced), Output, sizeof(Output) / sizeof(Output[0]));
    ok(Matches, "%s output characters are \"%s\"\n", Label, Produced);
}

static void CheckInvalidState(const char *Label, int Result)
{
    CheckState(Label, Result, EOF, EINVAL, 1);
}

START_TEST(stdio_secure_counted_in_locale)
{
    _invalid_parameter_handler OldHandler;
    _locale_t CLocale;
    _locale_t German;
    char NarrowEmbedded[6] = { '1', '2', ',', '5', '\0', 'x' };
    char NarrowNoNull[3] = { 'a', 'b', 'c' };
    wchar_t WideEmbedded[6] = { L'1', L'2', L',', L'5', L'\0', L'x' };
    wchar_t WideNoNull[3] = { L'a', L'b', L'c' };

    OldHandler = _set_thread_local_invalid_parameter_handler(InvalidHandler);
    CLocale = _create_locale(LC_ALL, "C");
    German = _create_locale(LC_ALL, "de-DE");
    ok(CLocale != NULL, "failed to create the C locale\n");
    ok(German != NULL, "failed to create the German locale\n");
    if (CLocale && German)
    {
        CheckNarrowFloat("C locale counted input stops at a comma", "123,5x", 6, CLocale, 2, 123.0f, 3, ',');
        CheckNarrowFloat("German locale counted input accepts a comma", "123,5x", 6, German, 2, 123.5f, 5, 'x');
        CheckNarrowFloat("null-locale counted input stops at a comma", "123,5x", 6, NULL, 2, 123.0f, 3, ',');
        CheckNarrowFloat("German locale counted input truncates before the comma", "123,5x", 3, German, 1, 123.0f, 3, '?');
        CheckNarrowFloat("German locale counted input accepts a trailing comma", "123,5x", 4, German, 1, 123.0f, 4, '?');
        CheckNarrowFloat("German locale counted input stops after the fraction", "123,5x", 5, German, 1, 123.5f, 5, '?');
        CheckNarrowFloat("German locale counted input stops at a point", "123.5x", 6, German, 2, 123.0f, 3, '.');
        CheckNarrowFloat("German locale counted input accepts a leading comma", ",5x", 3, German, 2, 0.5f, 2, 'x');
        CheckNarrowFloat("German locale counted input stops at an embedded terminator", NarrowEmbedded, 6, German, 1, 12.5f, 4, '?');
        CheckNarrowFloat("German locale counted input accepts _TRUNCATE", "123,5x", _TRUNCATE, German, 2, 123.5f, 5, 'x');
        CheckNarrowFloat("German locale counted input rejects a zero count", "123,5x", 0, German, EOF, 0.0f, 99, '?');
        CheckNarrowString("counted locale input accepts an unterminated string", NarrowNoNull, 3,
                          1, 7, 'a', 'b', 'c', '\0', 0x5c);
        CheckNarrowString("counted locale input validates a _TRUNCATE string output", "abcdef", _TRUNCATE,
                          0, ENOMEM, '\0', 'b', 'c', 'd', 0x5c);
        ResetState();
        CheckInvalidState("counted locale input rejects a null input",
                          _snscanf_s_l(NULL, 1, "%f", German, &(float){0}));
        ResetState();
        CheckInvalidState("counted locale input rejects a null format",
                          _snscanf_s_l("123", 3, NULL, German, &(float){0}));
        ResetState();
        CheckInvalidState("counted locale input rejects a null output",
                          _snscanf_s_l("123", 3, "%f", German, NULL));

        CheckWideFloat("C locale counted wide input stops at a comma", L"123,5x", 6, CLocale, 2, 123.0f, 3, L',');
        CheckWideFloat("German locale counted wide input accepts a comma", L"123,5x", 6, German, 2, 123.5f, 5, L'x');
        CheckWideFloat("null-locale counted wide input stops at a comma", L"123,5x", 6, NULL, 2, 123.0f, 3, L',');
        CheckWideFloat("German locale counted wide input truncates before the comma", L"123,5x", 3, German, 1, 123.0f, 3, L'?');
        CheckWideFloat("German locale counted wide input accepts a trailing comma", L"123,5x", 4, German, 1, 123.0f, 4, L'?');
        CheckWideFloat("German locale counted wide input stops after the fraction", L"123,5x", 5, German, 1, 123.5f, 5, L'?');
        CheckWideFloat("German locale counted wide input stops at a point", L"123.5x", 6, German, 2, 123.0f, 3, L'.');
        CheckWideFloat("German locale counted wide input accepts a leading comma", L",5x", 3, German, 2, 0.5f, 2, L'x');
        CheckWideFloat("German locale counted wide input stops at an embedded terminator", WideEmbedded, 6, German, 1, 12.5f, 4, L'?');
        CheckWideFloat("German locale counted wide input accepts _TRUNCATE", L"123,5x", _TRUNCATE, German, 2, 123.5f, 5, L'x');
        CheckWideFloat("German locale counted wide input rejects a zero count", L"123,5x", 0, German, EOF, 0.0f, 99, L'?');
        CheckWideString("counted locale wide input accepts an unterminated string", WideNoNull, 3,
                        1, 7, L'a', L'b', L'c', L'\0', (wchar_t)0x5c5c);
        CheckWideString("counted locale wide input validates a _TRUNCATE string output", L"abcdef", _TRUNCATE,
                        0, ENOMEM, L'\0', L'b', L'c', L'd', (wchar_t)0x5c5c);
        ResetState();
        CheckInvalidState("counted locale wide input rejects a null input",
                          _snwscanf_s_l(NULL, 1, L"%f", German, &(float){0}));
        ResetState();
        CheckInvalidState("counted locale wide input rejects a null format",
                          _snwscanf_s_l(L"123", 3, NULL, German, &(float){0}));
        ResetState();
        CheckInvalidState("counted locale wide input rejects a null output",
                          _snwscanf_s_l(L"123", 3, L"%f", German, NULL));
    }
    if (German)
        _free_locale(German);
    if (CLocale)
        _free_locale(CLocale);
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
