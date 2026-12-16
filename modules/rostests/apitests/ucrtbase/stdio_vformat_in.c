/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for variable-argument formatted stdio input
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

static void FillMemoryWithSentinel(void *Memory, size_t Size)
{
    memset(Memory, 0x5a, Size);
}

static int CallVsscanf(const char *Input, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vsscanf(Input, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVswscanf(const wchar_t *Input, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vswscanf(Input, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVsnwscanf(const wchar_t *Input, size_t Count, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = _vsnwscanf_l(Input, Count, Format, NULL, Args);
    va_end(Args);
    return Result;
}

static int CallVfscanf(FILE *Stream, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfscanf(Stream, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVfwscanf(FILE *Stream, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    Result = vfwscanf(Stream, Format, Args);
    va_end(Args);
    return Result;
}

static FILE *OpenInput(const char *Text)
{
    FILE *Stream;

    _unlink("stdio-vformat-in.tmp");
    Stream = fopen("stdio-vformat-in.tmp", "wb");
    if (!Stream)
        return NULL;
    fwrite(Text, 1, strlen(Text), Stream);
    fclose(Stream);
    return fopen("stdio-vformat-in.tmp", "rb");
}

static FILE *OpenWideInput(const wchar_t *Text)
{
    FILE *Stream;

    _unlink("stdio-vformat-in.tmp");
    Stream = fopen("stdio-vformat-in.tmp", "wb");
    if (!Stream)
        return NULL;
    fwrite(Text, sizeof(wchar_t), wcslen(Text), Stream);
    fclose(Stream);
    return fopen("stdio-vformat-in.tmp", "rb");
}

static void CheckCapturedState(const char *Label,
                               int Result,
                               int ExpectedResult,
                               int Error,
                               unsigned long DosError,
                               unsigned HandlerCount)
{
    ok(Result == ExpectedResult, "%s returned %d, expected %d\n", Label, Result, ExpectedResult);
    ok(Error == 7, "%s errno is %d, expected 7\n", Label, Error);
    ok(DosError == 7, "%s doserrno is %lu, expected 7\n", Label, DosError);
    ok(HandlerCount == 0, "%s invoked the invalid-parameter handler %u times\n", Label, HandlerCount);
}

static void CheckNormalState(const char *Label, int Result, int ExpectedResult)
{
    CheckCapturedState(Label, Result, ExpectedResult, errno, (unsigned long)_doserrno, HandlerCalls);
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

static void CheckNarrowIntegerScan(const char *Label,
                                   const char *Input,
                                   const char *Format,
                                   int ExpectedValue,
                                   int ExpectedCount)
{
    int Value = 0;
    int Count = -1;
    int Result;

    ResetState();
    Result = CallVsscanf(Input, Format, &Value, &Count);
    CheckNormalState(Label, Result, 1);
    ok(Value == ExpectedValue, "%s value is %d, expected %d\n", Label, Value, ExpectedValue);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void TestNarrowStringInput(void)
{
    char Buffer[16];
    int Value;
    int Count;
    int Result;

    ResetState();
    Value = 0;
    Count = -1;
    FillMemoryWithSentinel(Buffer, sizeof(Buffer));
    Result = CallVsscanf("123 abc", "%d%9s%n", &Value, Buffer, &Count);
    CheckNormalState("basic vsscanf", Result, 2);
    ok(Value == 123, "basic vsscanf value is %d\n", Value);
    ok(strcmp(Buffer, "abc") == 0, "basic vsscanf string is \"%s\"\n", Buffer);
    ok((unsigned char)Buffer[4] == 0x5a, "basic vsscanf modified data after the terminator\n");
    ok(Count == 7, "basic vsscanf count is %d\n", Count);

    CheckNarrowIntegerScan("suppressed and width-limited vsscanf", "12 345", "%*d%2d%n", 34, 5);
    CheckNarrowIntegerScan("hexadecimal vsscanf", "0x10", "%i%n", 16, 4);

    ResetState();
    Value = 7;
    Result = CallVsscanf("", "%d", &Value);
    CheckNormalState("empty vsscanf input", Result, EOF);
    ok(Value == 7, "empty vsscanf modified the value\n");

    ResetState();
    Value = 7;
    Result = CallVsscanf("abc", "%d", &Value);
    CheckNormalState("vsscanf conversion mismatch", Result, 0);
    ok(Value == 7, "vsscanf conversion mismatch modified the value\n");

    Value = 7;
    CHECK_STATE("vsscanf rejects a null input", CallVsscanf(NULL, "%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("vsscanf rejects a null format", CallVsscanf("1", NULL, &Value), EOF, EINVAL, 1);
}

static void TestWideStringInput(void)
{
    wchar_t WideBuffer[16];
    char NarrowBuffer[16];
    wchar_t Counted[3] = {L'1', L'2', L'3'};
    int Value;
    int Count;
    int Result;

    ResetState();
    Value = 0;
    Count = -1;
    FillMemoryWithSentinel(WideBuffer, sizeof(WideBuffer));
    Result = CallVswscanf(L"123 abc", L"%d%5ls%n", &Value, WideBuffer, &Count);
    CheckNormalState("basic wide vswscanf", Result, 2);
    ok(Value == 123, "basic wide vswscanf value is %d\n", Value);
    ok(wcscmp(WideBuffer, L"abc") == 0, "basic wide vswscanf string differs\n");
    ok(WideBuffer[4] == 0x5a5a, "basic wide vswscanf modified data after the terminator\n");
    ok(Count == 7, "basic wide vswscanf count is %d\n", Count);

    ResetState();
    Value = 0;
    Count = -1;
    FillMemoryWithSentinel(NarrowBuffer, sizeof(NarrowBuffer));
    Result = CallVswscanf(L"123 abc", L"%d%5hs%n", &Value, NarrowBuffer, &Count);
    CheckNormalState("basic narrow-output vswscanf", Result, 2);
    ok(Value == 123, "basic narrow-output vswscanf value is %d\n", Value);
    ok(strcmp(NarrowBuffer, "abc") == 0, "basic narrow-output vswscanf string is \"%s\"\n", NarrowBuffer);
    ok((unsigned char)NarrowBuffer[4] == 0x5a,
       "basic narrow-output vswscanf modified data after the terminator\n");
    ok(Count == 7, "basic narrow-output vswscanf count is %d\n", Count);

    ResetState();
    Value = 7;
    Result = CallVswscanf(L"", L"%d", &Value);
    CheckNormalState("empty vswscanf input", Result, EOF);
    ok(Value == 7, "empty vswscanf modified the value\n");

    ResetState();
    Value = 7;
    Result = CallVswscanf(L"abc", L"%d", &Value);
    CheckNormalState("vswscanf conversion mismatch", Result, 0);
    ok(Value == 7, "vswscanf conversion mismatch modified the value\n");

    ResetState();
    Value = 0;
    Count = -1;
    Result = CallVsnwscanf(Counted, 3, L"%d%n", &Value, &Count);
    CheckNormalState("counted variable-argument input", Result, 1);
    ok(Value == 123, "counted variable-argument input value is %d\n", Value);
    ok(Count == 3, "counted variable-argument input count is %d\n", Count);

    Value = 7;
    CHECK_STATE("vswscanf rejects a null input", CallVswscanf(NULL, L"%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("vswscanf rejects a null format", CallVswscanf(L"1", NULL, &Value), EOF, EINVAL, 1);
}

static void TestStreamInput(void)
{
    FILE *Stream;
    char NarrowBuffer[16];
    wchar_t WideBuffer[16];
    int Value;
    int Result;
    int Error;
    unsigned long DosError;
    unsigned HandlerCount;
    long Position;

    Stream = OpenInput("123 abc");
    ok(Stream != NULL, "failed to open the vfscanf stream\n");
    if (Stream)
    {
        ResetState();
        Value = 0;
        FillMemoryWithSentinel(NarrowBuffer, sizeof(NarrowBuffer));
        Result = CallVfscanf(Stream, "%d%9s", &Value, NarrowBuffer);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("basic vfscanf", Result, 2, Error, DosError, HandlerCount);
        ok(Value == 123, "basic vfscanf value is %d\n", Value);
        ok(strcmp(NarrowBuffer, "abc") == 0, "basic vfscanf string is \"%s\"\n", NarrowBuffer);
        ok(Position == 7, "basic vfscanf position is %ld\n", Position);
    }

    Stream = OpenInput("abc");
    ok(Stream != NULL, "failed to open the vfscanf mismatch stream\n");
    if (Stream)
    {
        ResetState();
        Value = 7;
        Result = CallVfscanf(Stream, "%d", &Value);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("vfscanf conversion mismatch", Result, 0, Error, DosError, HandlerCount);
        ok(Value == 7, "vfscanf conversion mismatch modified the value\n");
        ok(Position == 0, "vfscanf mismatch position is %ld\n", Position);
    }

    Value = 7;
    CHECK_STATE("vfscanf rejects a null stream", CallVfscanf(NULL, "%d", &Value), EOF, EINVAL, 1);

    Stream = OpenWideInput(L"123 abc");
    ok(Stream != NULL, "failed to open the vfwscanf stream\n");
    if (Stream)
    {
        ResetState();
        Value = 0;
        FillMemoryWithSentinel(WideBuffer, sizeof(WideBuffer));
        Result = CallVfwscanf(Stream, L"%d%5ls", &Value, WideBuffer);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("basic vfwscanf", Result, 2, Error, DosError, HandlerCount);
        ok(Value == 123, "basic vfwscanf value is %d\n", Value);
        ok(wcscmp(WideBuffer, L"abc") == 0, "basic vfwscanf string differs\n");
        ok(Position == 14, "basic vfwscanf position is %ld\n", Position);
    }

    Stream = OpenWideInput(L"abc");
    ok(Stream != NULL, "failed to open the vfwscanf mismatch stream\n");
    if (Stream)
    {
        ResetState();
        Value = 7;
        Result = CallVfwscanf(Stream, L"%d", &Value);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("vfwscanf conversion mismatch", Result, 0, Error, DosError, HandlerCount);
        ok(Value == 7, "vfwscanf conversion mismatch modified the value\n");
        ok(Position == 0, "vfwscanf mismatch position is %ld\n", Position);
    }

    Value = 7;
    CHECK_STATE("vfwscanf rejects a null stream", CallVfwscanf(NULL, L"%d", &Value), EOF, EINVAL, 1);
    _unlink("stdio-vformat-in.tmp");
}

START_TEST(stdio_vformat_in)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestNarrowStringInput();
    TestWideStringInput();
    TestStreamInput();
    _set_invalid_parameter_handler(OldHandler);
}
