/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure locale variable-argument formatted stdio input
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <locale.h>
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

static int CallVsscanfSL(const char *Input, const char *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vsscanf_s_l(Input, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVswscanfSL(const wchar_t *Input, const wchar_t *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vswscanf_s_l(Input, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVfscanfSL(FILE *Stream, const char *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vfscanf_s_l(Stream, Format, Locale, Args);
    va_end(Args);
    return Result;
}

static int CallVfwscanfSL(FILE *Stream, const wchar_t *Format, _locale_t Locale, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Locale);
    Result = _vfwscanf_s_l(Stream, Format, Locale, Args);
    va_end(Args);
    return Result;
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

static void CheckNarrowFloat(const char *Label, const char *Input, _locale_t Locale,
                             int ExpectedResult, float ExpectedValue,
                             int ExpectedCount, char ExpectedNext)
{
    float Value = 0.0f;
    int Count = 99;
    char Next[2] = "?";
    int Result;

    ResetState();
    Result = CallVsscanfSL(Input, "%f%n%c", Locale, &Value, &Count, Next, (unsigned)2);
    CheckState(Label, Result, ExpectedResult, 7, 0);
    ok(FloatBits(Value) == FloatBits(ExpectedValue), "%s float bits are %08x, expected %08x\n",
       Label, FloatBits(Value), FloatBits(ExpectedValue));
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
    ok(Next[0] == ExpectedNext, "%s next character is %#x, expected %#x\n",
       Label, (unsigned char)Next[0], (unsigned char)ExpectedNext);
}

static void CheckWideFloat(const char *Label, const wchar_t *Input, _locale_t Locale,
                           int ExpectedResult, float ExpectedValue,
                           int ExpectedCount, wchar_t ExpectedNext)
{
    float Value = 0.0f;
    int Count = 99;
    wchar_t Next[2] = L"?";
    int Result;

    ResetState();
    Result = CallVswscanfSL(Input, L"%f%n%c", Locale, &Value, &Count, Next, (unsigned)2);
    CheckState(Label, Result, ExpectedResult, 7, 0);
    ok(FloatBits(Value) == FloatBits(ExpectedValue), "%s float bits are %08x, expected %08x\n",
       Label, FloatBits(Value), FloatBits(ExpectedValue));
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
    ok(Next[0] == ExpectedNext, "%s next character is %#x, expected %#x\n",
       Label, (unsigned)Next[0], (unsigned)ExpectedNext);
}

static void CheckNarrowMixed(const char *Label, _locale_t Locale,
                             float ExpectedValue, int ExpectedCount, char ExpectedNext)
{
    int Integer = 0;
    float Value = 0.0f;
    int Count = 99;
    char Next[2] = "?";
    int Result;

    ResetState();
    Result = CallVsscanfSL("7|12,5x", "%d|%f%n%c", Locale,
                           &Integer, &Value, &Count, Next, (unsigned)2);
    CheckState(Label, Result, 3, 7, 0);
    ok(Integer == 7, "%s integer is %d, expected 7\n", Label, Integer);
    ok(FloatBits(Value) == FloatBits(ExpectedValue), "%s float bits are %08x, expected %08x\n",
       Label, FloatBits(Value), FloatBits(ExpectedValue));
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
    ok(Next[0] == ExpectedNext, "%s next character is %#x, expected %#x\n",
       Label, (unsigned char)Next[0], (unsigned char)ExpectedNext);
}

static void CheckWideMixed(const char *Label, _locale_t Locale,
                           float ExpectedValue, int ExpectedCount, wchar_t ExpectedNext)
{
    int Integer = 0;
    float Value = 0.0f;
    int Count = 99;
    wchar_t Next[2] = L"?";
    int Result;

    ResetState();
    Result = CallVswscanfSL(L"7|12,5x", L"%d|%f%n%c", Locale,
                            &Integer, &Value, &Count, Next, (unsigned)2);
    CheckState(Label, Result, 3, 7, 0);
    ok(Integer == 7, "%s integer is %d, expected 7\n", Label, Integer);
    ok(FloatBits(Value) == FloatBits(ExpectedValue), "%s float bits are %08x, expected %08x\n",
       Label, FloatBits(Value), FloatBits(ExpectedValue));
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
    ok(Next[0] == ExpectedNext, "%s next character is %#x, expected %#x\n",
       Label, (unsigned)Next[0], (unsigned)ExpectedNext);
}

static FILE *OpenInput(const char *Text)
{
    FILE *Stream;

    _unlink("stdio-secure-locale-in.tmp");
    Stream = fopen("stdio-secure-locale-in.tmp", "wb");
    if (!Stream)
        return NULL;
    fwrite(Text, 1, strlen(Text), Stream);
    fclose(Stream);
    return fopen("stdio-secure-locale-in.tmp", "rb");
}

static FILE *OpenWideInput(const wchar_t *Text)
{
    FILE *Stream;

    _unlink("stdio-secure-locale-in.tmp");
    Stream = fopen("stdio-secure-locale-in.tmp", "wb");
    if (!Stream)
        return NULL;
    fwrite(Text, sizeof(wchar_t), wcslen(Text), Stream);
    fclose(Stream);
    return fopen("stdio-secure-locale-in.tmp", "rb");
}

static void TestNarrowStream(_locale_t German)
{
    FILE *Stream = OpenInput("7|12,5x");
    int Integer = 0;
    float Value = 0.0f;
    int Count = 99;
    char Next[2] = "?";
    int Result;
    int SavedErrno;
    unsigned long SavedDosError;
    unsigned SavedHandlerCalls;
    long Position;

    ok(Stream != NULL, "failed to open the locale vfscanf_s stream\n");
    if (!Stream)
        return;
    ResetState();
    Result = CallVfscanfSL(Stream, "%d|%f%n%c", German,
                           &Integer, &Value, &Count, Next, (unsigned)2);
    SavedErrno = errno;
    SavedDosError = (unsigned long)_doserrno;
    SavedHandlerCalls = HandlerCalls;
    Position = ftell(Stream);
    fclose(Stream);
    ok(Result == 3, "locale vfscanf_s returned %d, expected 3\n", Result);
    ok(SavedErrno == 7, "locale vfscanf_s errno is %d, expected 7\n", SavedErrno);
    ok(SavedDosError == 7, "locale vfscanf_s doserrno is %lu, expected 7\n", SavedDosError);
    ok(SavedHandlerCalls == 0, "locale vfscanf_s invoked the handler %u times\n", SavedHandlerCalls);
    ok(Integer == 7, "locale vfscanf_s integer is %d, expected 7\n", Integer);
    ok(FloatBits(Value) == FloatBits(12.5f), "locale vfscanf_s float bits are %08x\n", FloatBits(Value));
    ok(Count == 6, "locale vfscanf_s count is %d, expected 6\n", Count);
    ok(Next[0] == 'x', "locale vfscanf_s next character is %#x\n", (unsigned char)Next[0]);
    ok(Position == 7, "locale vfscanf_s position is %ld, expected 7\n", Position);
    _unlink("stdio-secure-locale-in.tmp");
}

static void TestWideStream(_locale_t German)
{
    FILE *Stream = OpenWideInput(L"7|12,5x");
    int Integer = 0;
    float Value = 0.0f;
    int Count = 99;
    wchar_t Next[2] = L"?";
    int Result;
    int SavedErrno;
    unsigned long SavedDosError;
    unsigned SavedHandlerCalls;
    long Position;

    ok(Stream != NULL, "failed to open the locale vfwscanf_s stream\n");
    if (!Stream)
        return;
    ResetState();
    Result = CallVfwscanfSL(Stream, L"%d|%f%n%c", German,
                            &Integer, &Value, &Count, Next, (unsigned)2);
    SavedErrno = errno;
    SavedDosError = (unsigned long)_doserrno;
    SavedHandlerCalls = HandlerCalls;
    Position = ftell(Stream);
    fclose(Stream);
    ok(Result == 3, "locale vfwscanf_s returned %d, expected 3\n", Result);
    ok(SavedErrno == 7, "locale vfwscanf_s errno is %d, expected 7\n", SavedErrno);
    ok(SavedDosError == 7, "locale vfwscanf_s doserrno is %lu, expected 7\n", SavedDosError);
    ok(SavedHandlerCalls == 0, "locale vfwscanf_s invoked the handler %u times\n", SavedHandlerCalls);
    ok(Integer == 7, "locale vfwscanf_s integer is %d, expected 7\n", Integer);
    ok(FloatBits(Value) == FloatBits(12.5f), "locale vfwscanf_s float bits are %08x\n", FloatBits(Value));
    ok(Count == 6, "locale vfwscanf_s count is %d, expected 6\n", Count);
    ok(Next[0] == L'x', "locale vfwscanf_s next character is %#x\n", (unsigned)Next[0]);
    ok(Position == 14, "locale vfwscanf_s position is %ld, expected 14\n", Position);
    _unlink("stdio-secure-locale-in.tmp");
}

static void CheckInvalidState(const char *Label, int Result)
{
    CheckState(Label, Result, EOF, EINVAL, 1);
}

START_TEST(stdio_secure_vformat_in_locale)
{
    _invalid_parameter_handler OldHandler;
    _locale_t CLocale;
    _locale_t German;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    CLocale = _create_locale(LC_ALL, "C");
    German = _create_locale(LC_ALL, "de-DE");
    ok(CLocale != NULL, "failed to create the C locale\n");
    ok(German != NULL, "failed to create the German locale\n");
    if (CLocale && German)
    {
        CheckNarrowFloat("C locale vsscanf stops at a comma", "123,5x", CLocale, 2, 123.0f, 3, ',');
        CheckNarrowFloat("German locale vsscanf accepts a comma", "123,5x", German, 2, 123.5f, 5, 'x');
        CheckNarrowFloat("null-locale vsscanf stops at a comma", "123,5x", NULL, 2, 123.0f, 3, ',');
        CheckNarrowFloat("C locale vsscanf accepts a point", "123.5x", CLocale, 2, 123.5f, 5, 'x');
        CheckNarrowFloat("German locale vsscanf stops at a point", "123.5x", German, 2, 123.0f, 3, '.');
        CheckNarrowFloat("null-locale vsscanf accepts a point", "123.5x", NULL, 2, 123.5f, 5, 'x');
        CheckNarrowFloat("C locale vsscanf accepts a leading point", ".5x", CLocale, 2, 0.5f, 2, 'x');
        CheckNarrowFloat("German locale vsscanf accepts a leading comma", ",5x", German, 2, 0.5f, 2, 'x');
        CheckNarrowMixed("German locale vsscanf mixed conversion", German, 12.5f, 6, 'x');
        CheckNarrowMixed("C locale vsscanf mixed conversion", CLocale, 12.0f, 4, ',');
        CheckNarrowFloat("locale vsscanf conversion mismatch", "abc", German, 0, 0.0f, 99, '?');
        CheckNarrowFloat("locale vsscanf empty input", "", German, EOF, 0.0f, 99, '?');
        ResetState();
        CheckInvalidState("locale vsscanf rejects a null input",
                          CallVsscanfSL(NULL, "%f%n%c", German, &(float){0}, &(int){0}, (char[2]){0}, (unsigned)2));
        ResetState();
        CheckInvalidState("locale vsscanf rejects a null format",
                          CallVsscanfSL("123", NULL, German, &(float){0}, &(int){0}, (char[2]){0}, (unsigned)2));
        ResetState();
        CheckInvalidState("locale vsscanf rejects a null output",
                          CallVsscanfSL("123", "%f%n%c", German, NULL, &(int){0}, (char[2]){0}, (unsigned)2));

        CheckWideFloat("C locale vswscanf stops at a comma", L"123,5x", CLocale, 2, 123.0f, 3, L',');
        CheckWideFloat("German locale vswscanf accepts a comma", L"123,5x", German, 2, 123.5f, 5, L'x');
        CheckWideFloat("null-locale vswscanf stops at a comma", L"123,5x", NULL, 2, 123.0f, 3, L',');
        CheckWideFloat("C locale vswscanf accepts a point", L"123.5x", CLocale, 2, 123.5f, 5, L'x');
        CheckWideFloat("German locale vswscanf stops at a point", L"123.5x", German, 2, 123.0f, 3, L'.');
        CheckWideFloat("null-locale vswscanf accepts a point", L"123.5x", NULL, 2, 123.5f, 5, L'x');
        CheckWideFloat("C locale vswscanf accepts a leading point", L".5x", CLocale, 2, 0.5f, 2, L'x');
        CheckWideFloat("German locale vswscanf accepts a leading comma", L",5x", German, 2, 0.5f, 2, L'x');
        CheckWideMixed("German locale vswscanf mixed conversion", German, 12.5f, 6, L'x');
        CheckWideMixed("C locale vswscanf mixed conversion", CLocale, 12.0f, 4, L',');
        CheckWideFloat("locale vswscanf conversion mismatch", L"abc", German, 0, 0.0f, 99, L'?');
        CheckWideFloat("locale vswscanf empty input", L"", German, EOF, 0.0f, 99, L'?');
        ResetState();
        CheckInvalidState("locale vswscanf rejects a null input",
                          CallVswscanfSL(NULL, L"%f%n%c", German, &(float){0}, &(int){0}, (wchar_t[2]){0}, (unsigned)2));
        ResetState();
        CheckInvalidState("locale vswscanf rejects a null format",
                          CallVswscanfSL(L"123", NULL, German, &(float){0}, &(int){0}, (wchar_t[2]){0}, (unsigned)2));
        ResetState();
        CheckInvalidState("locale vswscanf rejects a null output",
                          CallVswscanfSL(L"123", L"%f%n%c", German, NULL, &(int){0}, (wchar_t[2]){0}, (unsigned)2));

        TestNarrowStream(German);
        TestWideStream(German);
        ResetState();
        CheckInvalidState("locale vfscanf_s rejects a null stream",
                          CallVfscanfSL(NULL, "%f%n%c", German, &(float){0}, &(int){0}, (char[2]){0}, (unsigned)2));
        ResetState();
        CheckInvalidState("locale vfwscanf_s rejects a null stream",
                          CallVfwscanfSL(NULL, L"%f%n%c", German, &(float){0}, &(int){0}, (wchar_t[2]){0}, (unsigned)2));
    }
    if (German)
        _free_locale(German);
    if (CLocale)
        _free_locale(CLocale);
    _set_invalid_parameter_handler(OldHandler);
}
