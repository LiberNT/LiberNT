/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for narrow formatted stdio input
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

static unsigned FloatBits(float Value)
{
    unsigned Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static unsigned long long DoubleBits(double Value)
{
    unsigned long long Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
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

static void CheckIntScan(const char *Label,
                         const char *Input,
                         const char *Format,
                         int ExpectedResult,
                         int ExpectedValue,
                         int ExpectedCount)
{
    int Value = 7;
    int Count = -1;
    int Result;

    ResetState();
    Result = sscanf(Input, Format, &Value, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(Value == ExpectedValue, "%s value is %d, expected %d\n", Label, Value, ExpectedValue);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckCountScan(const char *Label,
                           const char *Input,
                           const char *Format,
                           int ExpectedResult,
                           int ExpectedCount)
{
    int Count = -1;
    int Result;

    ResetState();
    Result = sscanf(Input, Format, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckUnsignedScan(const char *Label,
                              const char *Input,
                              const char *Format,
                              int ExpectedResult,
                              unsigned ExpectedValue,
                              int ExpectedCount)
{
    unsigned Value = 7;
    int Count = -1;
    int Result;

    ResetState();
    Result = sscanf(Input, Format, &Value, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(Value == ExpectedValue, "%s value is %u, expected %u\n", Label, Value, ExpectedValue);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckStringScan(const char *Label,
                            const char *Input,
                            const char *Format,
                            int ExpectedResult,
                            const char *ExpectedText,
                            size_t TerminatorIndex,
                            int ExpectedCount)
{
    char Buffer[16];
    int Count = -1;
    int Result;

    ResetState();
    memset(Buffer, 0x5a, sizeof(Buffer));
    Result = sscanf(Input, Format, Buffer, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(strcmp(Buffer, ExpectedText) == 0, "%s produced \"%s\", expected \"%s\"\n",
       Label, Buffer, ExpectedText);
    ok(Buffer[TerminatorIndex] == '\0', "%s is not terminated at byte %lu\n",
       Label, (unsigned long)TerminatorIndex);
    ok((unsigned char)Buffer[TerminatorIndex + 1] == 0x5a,
       "%s modified byte %lu after the terminator\n", Label, (unsigned long)TerminatorIndex + 1);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckFailedStringScan(const char *Label,
                                  const char *Input,
                                  const char *Format,
                                  int ExpectedResult)
{
    char Buffer[16];
    int Count = -1;
    int Result;

    ResetState();
    memset(Buffer, 0x5a, sizeof(Buffer));
    Result = sscanf(Input, Format, Buffer, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok((unsigned char)Buffer[0] == 0x5a && (unsigned char)Buffer[3] == 0x5a,
       "%s modified the destination\n", Label);
    ok(Count == -1, "%s count is %d, expected -1\n", Label, Count);
}

static void CheckFloatScan(const char *Label,
                           const char *Input,
                           const char *Format,
                           int ExpectedResult,
                           unsigned ExpectedBits,
                           int ExpectedCount)
{
    float Value = 0.0f;
    int Count = -1;
    int Result;

    ResetState();
    Result = sscanf(Input, Format, &Value, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(FloatBits(Value) == ExpectedBits, "%s float bits are %08x, expected %08x\n",
       Label, FloatBits(Value), ExpectedBits);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static FILE *OpenInput(const char *Text)
{
    FILE *Stream;

    _unlink("stdio-format-in.tmp");
    Stream = fopen("stdio-format-in.tmp", "wb");
    if (!Stream)
        return NULL;
    fwrite(Text, 1, strlen(Text), Stream);
    fclose(Stream);
    return fopen("stdio-format-in.tmp", "rb");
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

static void TestIntegerScanning(void)
{
    CheckIntScan("decimal integer", "123abc", "%d%n", 1, 123, 3);
    CheckIntScan("integer whitespace", " \t42", "%d%n", 1, 42, 4);
    CheckIntScan("format trailing whitespace", "42  x", "%d %n", 1, 42, 4);
    CheckCountScan("literal match", "abc", "abc%n", 0, 3);
    CheckCountScan("literal mismatch", "abx", "abc%n", 0, -1);
    CheckIntScan("empty integer input", "", "%d", EOF, 7, -1);
    CheckCountScan("empty literal input", "", "x%n", EOF, -1);
    CheckCountScan("suppressed integer", "123x", "%*d%n", 0, 3);
    CheckIntScan("mixed assignment suppression", "12 34", "%*d%d%n", 1, 34, 5);
    CheckIntScan("integer width", "12345", "%3d%n", 1, 123, 3);
    CheckIntScan("signed integer width", "-12345", "%4d%n", 1, -123, 4);
    CheckIntScan("octal prefix", "010", "%i%n", 1, 8, 3);
    CheckIntScan("hexadecimal prefix", "0x10", "%i%n", 1, 16, 4);
    CheckIntScan("negative hexadecimal prefix", "-0x10", "%i%n", 1, -16, 5);
    CheckIntScan("incomplete hexadecimal prefix", "0xg", "%i%n", 0, 7, -1);
    CheckIntScan("width-limited hexadecimal prefix", "0x10", "%2i%n", 0, 7, -1);
    CheckUnsignedScan("negative unsigned input", "-1", "%u%n", 1, 0xffffffffu, 2);
    CheckUnsignedScan("hexadecimal input prefix", "0xAb", "%x%n", 1, 0xabu, 4);
    CheckIntScan("end after sign", "-", "%d%n", EOF, 7, -1);
    CheckIntScan("sign without digits", "-x", "%d%n", 0, 7, -1);
    CheckIntScan("count after conversion failure", "abc", "%d%n", 0, 7, -1);
}

static void TestOctalStopAndFloatFailure(void)
{
    unsigned Value;
    float FloatValue;
    char Character;
    int Result;

    ResetState();
    Value = 7;
    Character = 'Z';
    Result = sscanf("09", "%o%c", &Value, &Character);
    CheckNormalState("octal input stops before an invalid digit", Result, 2);
    ok(Value == 0, "octal input value is %u\n", Value);
    ok(Character == '9', "octal trailing character is %#x\n", (unsigned char)Character);

    ResetState();
    FloatValue = 9.0f;
    Result = sscanf("aX", "%a", &FloatValue);
    CheckNormalState("floating input without digits", Result, 0);
    ok(FloatBits(FloatValue) == 0x41100000u, "floating failure bits are %08x\n",
       FloatBits(FloatValue));
}

static void TestIntegerLengths(void)
{
    signed char CharValue;
    short ShortValue;
    long LongValue;
    long long LongLongValue;
    ptrdiff_t SizeValue;
    void *PointerValue;
    int Count;
    int Result;

    ResetState();
    CharValue = 7;
    Result = sscanf("-42", "%hhd", &CharValue);
    CheckNormalState("hh signed integer", Result, 1);
    ok(CharValue == -42, "hh signed integer value is %d\n", (int)CharValue);

    ResetState();
    ShortValue = 7;
    Result = sscanf("-1234", "%hd", &ShortValue);
    CheckNormalState("h signed integer", Result, 1);
    ok(ShortValue == -1234, "h signed integer value is %d\n", (int)ShortValue);

    ResetState();
    LongValue = 7;
    Result = sscanf("1234567890", "%ld", &LongValue);
    CheckNormalState("l signed integer", Result, 1);
    ok(LongValue == 1234567890L, "l signed integer value is %ld\n", LongValue);

    ResetState();
    LongLongValue = 7;
    Result = sscanf("-1234567890123", "%lld", &LongLongValue);
    CheckNormalState("ll signed integer", Result, 1);
    ok(LongLongValue == -1234567890123ll, "ll signed integer value is %lld\n", LongLongValue);

    ResetState();
    SizeValue = 7;
    Result = sscanf("123456789", "%zd", &SizeValue);
    CheckNormalState("z signed integer", Result, 1);
    ok(SizeValue == (ptrdiff_t)123456789, "z signed integer value is %llu\n",
       (unsigned long long)SizeValue);

    ResetState();
    PointerValue = (void *)(uintptr_t)7;
    Count = -1;
    Result = sscanf("1234abcd", "%p%n", &PointerValue, &Count);
    CheckNormalState("pointer input", Result, 1);
    ok((uintptr_t)PointerValue == 0x1234abcd, "pointer input value is %llx\n",
       (unsigned long long)(uintptr_t)PointerValue);
    ok(Count == 8, "pointer input count is %d\n", Count);
}

static void TestCharacterAndStringScanning(void)
{
    char Buffer[16];
    char Character;
    int Count;
    int Result;

    ResetState();
    Character = 'Z';
    Count = -1;
    Result = sscanf(" x", "%c%n", &Character, &Count);
    CheckNormalState("character input does not skip whitespace", Result, 1);
    ok(Character == ' ', "character input value is %#x\n", (unsigned char)Character);
    ok(Count == 1, "character input count is %d\n", Count);

    ResetState();
    memset(Buffer, 0x5a, sizeof(Buffer));
    Count = -1;
    Result = sscanf("abc", "%2c%n", Buffer, &Count);
    CheckNormalState("width character input", Result, 1);
    ok(memcmp(Buffer, "ab\x5a\x5a", 4) == 0, "width character input bytes differ\n");
    ok(Count == 2, "width character input count is %d\n", Count);

    CheckStringScan("string input skips whitespace", "  abc def", "%9s%n", 1, "abc", 3, 5);
    CheckStringScan("string width", "abcdef", "%5s%n", 1, "abcde", 5, 5);
    CheckStringScan("string width one", "a", "%1s%n", 1, "a", 1, 1);
    CheckFailedStringScan("string input with only whitespace", "  ", "%4s%n", EOF);
    CheckStringScan("range scanset", "abcdx", "%[a-c]%n", 1, "abc", 3, 3);
    CheckStringScan("negated scanset", "abc,def", "%[^,]%n", 1, "abc", 3, 3);
    CheckFailedStringScan("scanset does not skip whitespace", " abc", "%[a-z]%n", 0);
    CheckStringScan("width scanset", "abcdef", "%3[a-z]%n", 1, "abc", 3, 3);
}

static void TestCountAndFloatingScanning(void)
{
    double DoubleValue;
    int Count;
    int Result;

    CheckCountScan("count alone", "abc", "%n", 0, 0);
    CheckCountScan("percent literal", "%x", "%%%n", 0, 1);
    CheckFloatScan("hexadecimal-float conversion accepts decimal input", "1.5", "%a%n", 1, 0x3fc00000u, 3);
    CheckFloatScan("floating input", "1.25x", "%f%n", 1, 0x3fa00000u, 4);
    CheckFloatScan("scientific floating input", "-2.5e2x", "%f%n", 1, 0xc37a0000u, 6);
    CheckFloatScan("width floating input", "12.5", "%3f%n", 1, 0x41400000u, 3);

    ResetState();
    DoubleValue = 0;
    Count = -1;
    Result = sscanf("1.25x", "%lf%n", &DoubleValue, &Count);
    CheckNormalState("double input", Result, 1);
    ok(DoubleBits(DoubleValue) == 0x3ff4000000000000ull, "double bits are %016llx\n",
       DoubleBits(DoubleValue));
    ok(Count == 4, "double input count is %d\n", Count);
}

static void TestCountedInput(void)
{
    char Counted[3] = {'1', '2', '3'};
    int Value;
    int Count;
    int Result;

    ResetState();
    Value = 7;
    Count = -1;
    Result = _snscanf(Counted, 3, "%d%n", &Value, &Count);
    CheckNormalState("counted input need not be terminated", Result, 1);
    ok(Value == 123, "counted input value is %d\n", Value);
    ok(Count == 3, "counted input count is %d\n", Count);

    ResetState();
    Value = 7;
    Count = -1;
    Result = _snscanf("12345", 3, "%d%n", &Value, &Count);
    CheckNormalState("counted input limit", Result, 1);
    ok(Value == 123, "counted input limit value is %d\n", Value);
    ok(Count == 3, "counted input limit count is %d\n", Count);

    Value = 7;
    CHECK_STATE("counted input rejects a null input", _snscanf(NULL, 3, "%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("zero-length counted input is empty", _snscanf("1", 0, "%d", &Value), EOF, 7, 0);
}

static void TestInvalidArguments(void)
{
    int Value = 7;

    CHECK_STATE("sscanf rejects a null input", sscanf(NULL, "%d", &Value), EOF, EINVAL, 1);
    CHECK_STATE("sscanf rejects a null format", sscanf("1", NULL, &Value), EOF, EINVAL, 1);
}

static void CheckStreamIntegerFailure(const char *Label,
                                      const char *Input,
                                      const char *Format,
                                      int ExpectedResult,
                                      long ExpectedPosition)
{
    FILE *Stream;
    int Value = 7;
    int Result;
    int Error;
    unsigned long DosError;
    unsigned HandlerCount;
    long Position;

    Stream = OpenInput(Input);
    ok(Stream != NULL, "%s failed to open the input stream\n", Label);
    if (!Stream)
        return;
    ResetState();
    Result = fscanf(Stream, Format, &Value);
    Error = errno;
    DosError = (unsigned long)_doserrno;
    HandlerCount = HandlerCalls;
    Position = ftell(Stream);
    fclose(Stream);
    CheckCapturedState(Label, Result, ExpectedResult, Error, DosError, HandlerCount);
    ok(Value == 7, "%s modified the value\n", Label);
    ok(Position == ExpectedPosition, "%s position is %ld, expected %ld\n",
       Label, Position, ExpectedPosition);
}

static void TestFscanf(void)
{
    FILE *Stream;
    char Buffer[8];
    int Value;
    int Count;
    int Result;
    int Error;
    unsigned long DosError;
    unsigned HandlerCount;
    long Position;

    Stream = OpenInput("123 abc ");
    ok(Stream != NULL, "failed to open the basic fscanf stream\n");
    if (Stream)
    {
        ResetState();
        Value = 0;
        memset(Buffer, 0, sizeof(Buffer));
        Count = -1;
        Result = fscanf(Stream, "%d%5s%n", &Value, Buffer, &Count);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("basic fscanf", Result, 2, Error, DosError, HandlerCount);
        ok(Value == 123, "basic fscanf value is %d\n", Value);
        ok(strcmp(Buffer, "abc") == 0, "basic fscanf string is \"%s\"\n", Buffer);
        ok(Count == 7, "basic fscanf count is %d\n", Count);
        ok(Position == 7, "basic fscanf position is %ld\n", Position);
    }

    CheckStreamIntegerFailure("fscanf mismatch position", "abc", "%d", 0, 0);
    CheckStreamIntegerFailure("fscanf incomplete hexadecimal position", "0xg", "%i", 0, 2);
    CheckStreamIntegerFailure("fscanf whitespace at EOF", "   ", "%d", EOF, 3);
    CheckStreamIntegerFailure("fscanf empty input", "", "%d", EOF, 0);

    Stream = OpenInput("  abc ");
    ok(Stream != NULL, "failed to open the string fscanf stream\n");
    if (Stream)
    {
        ResetState();
        memset(Buffer, 0, sizeof(Buffer));
        Result = fscanf(Stream, "%5s", Buffer);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("fscanf string stop", Result, 1, Error, DosError, HandlerCount);
        ok(strcmp(Buffer, "abc") == 0, "fscanf string stop produced \"%s\"\n", Buffer);
        ok(Position == 5, "fscanf string stop position is %ld\n", Position);
    }

    Stream = OpenInput("x");
    ok(Stream != NULL, "failed to open the literal fscanf stream\n");
    if (Stream)
    {
        ResetState();
        Result = fscanf(Stream, "q");
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("fscanf literal mismatch", Result, 0, Error, DosError, HandlerCount);
        ok(Position == 0, "fscanf literal mismatch position is %ld\n", Position);
    }

    _unlink("stdio-format-in.tmp");
    Stream = fopen("stdio-format-in.tmp", "wb");
    ok(Stream != NULL, "failed to open the write-only fscanf stream\n");
    if (Stream)
    {
        Value = 7;
        CHECK_STATE("fscanf from a write-only stream fails", fscanf(Stream, "%d", &Value), EOF, 7, 0);
        fclose(Stream);
    }

    Value = 7;
    CHECK_STATE("fscanf rejects a null stream", fscanf(NULL, "%d", &Value), EOF, EINVAL, 1);
    Stream = OpenInput("1");
    ok(Stream != NULL, "failed to open the null-format fscanf stream\n");
    if (Stream)
    {
        Value = 7;
        CHECK_STATE("fscanf rejects a null format", fscanf(Stream, NULL, &Value), EOF, EINVAL, 1);
        fclose(Stream);
    }
    _unlink("stdio-format-in.tmp");
}

START_TEST(stdio_format_in)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestIntegerScanning();
    TestOctalStopAndFloatFailure();
    TestIntegerLengths();
    TestCharacterAndStringScanning();
    TestCountAndFloatingScanning();
    TestCountedInput();
    TestInvalidArguments();
    TestFscanf();
    _set_invalid_parameter_handler(OldHandler);
}
