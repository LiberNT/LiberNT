/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wide formatted stdio input
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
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

static void FillProbeMemory(void *Memory, size_t Size)
{
    memset(Memory, 0x5a, Size);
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
                         const wchar_t *Input,
                         const wchar_t *Format,
                         int ExpectedResult,
                         int ExpectedValue,
                         int ExpectedCount)
{
    int Value = 7;
    int Count = -1;
    int Result;

    ResetState();
    Result = swscanf(Input, Format, &Value, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(Value == ExpectedValue, "%s value is %d, expected %d\n", Label, Value, ExpectedValue);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckCountScan(const char *Label,
                           const wchar_t *Input,
                           const wchar_t *Format,
                           int ExpectedResult,
                           int ExpectedCount)
{
    int Count = -1;
    int Result;

    ResetState();
    Result = swscanf(Input, Format, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckUnsignedScan(const char *Label,
                              const wchar_t *Input,
                              const wchar_t *Format,
                              int ExpectedResult,
                              unsigned ExpectedValue,
                              int ExpectedCount)
{
    unsigned Value = 7;
    int Count = -1;
    int Result;

    ResetState();
    Result = swscanf(Input, Format, &Value, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(Value == ExpectedValue, "%s value is %u, expected %u\n", Label, Value, ExpectedValue);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckNarrowCharacterScan(const char *Label,
                                     const wchar_t *Input,
                                     const wchar_t *Format,
                                     const char *ExpectedBytes,
                                     size_t ByteCount,
                                     int ExpectedCount)
{
    char Buffer[16];
    int Count = -1;
    int Result;

    ResetState();
    FillProbeMemory(Buffer, sizeof(Buffer));
    Result = swscanf(Input, Format, Buffer, &Count);
    CheckNormalState(Label, Result, 1);
    ok(memcmp(Buffer, ExpectedBytes, ByteCount) == 0, "%s bytes differ\n", Label);
    ok((unsigned char)Buffer[ByteCount] == 0x5a, "%s modified byte %lu after the input\n",
       Label, (unsigned long)ByteCount);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckWideCharacterScan(void)
{
    wchar_t Buffer[16];
    int Count = -1;
    int Result;

    ResetState();
    FillProbeMemory(Buffer, sizeof(Buffer));
    Result = swscanf(L"A", L"%lc%n", Buffer, &Count);
    CheckNormalState("wide character input", Result, 1);
    ok(Buffer[0] == L'A', "wide character input value is %#x\n", (unsigned)Buffer[0]);
    ok(Buffer[1] == 0x5a5a, "wide character input modified the next wide character\n");
    ok(Count == 1, "wide character input count is %d\n", Count);
}

static void CheckNarrowStringScan(const char *Label,
                                  const wchar_t *Input,
                                  const wchar_t *Format,
                                  int ExpectedResult,
                                  const char *ExpectedText,
                                  size_t TerminatorIndex,
                                  int ExpectedCount)
{
    char Buffer[16];
    int Count = -1;
    int Result;

    ResetState();
    FillProbeMemory(Buffer, sizeof(Buffer));
    Result = swscanf(Input, Format, Buffer, &Count);
    CheckNormalState(Label, Result, ExpectedResult);
    ok(strcmp(Buffer, ExpectedText) == 0, "%s produced \"%s\", expected \"%s\"\n",
       Label, Buffer, ExpectedText);
    ok(Buffer[TerminatorIndex] == '\0', "%s is not terminated at byte %lu\n",
       Label, (unsigned long)TerminatorIndex);
    ok((unsigned char)Buffer[TerminatorIndex + 1] == 0x5a,
       "%s modified byte %lu after the terminator\n", Label, (unsigned long)TerminatorIndex + 1);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckWideStringScan(const char *Label,
                                const wchar_t *Input,
                                const wchar_t *Format,
                                const wchar_t *ExpectedText,
                                size_t TerminatorIndex,
                                int ExpectedCount)
{
    wchar_t Buffer[16];
    int Count = -1;
    int Result;

    ResetState();
    FillProbeMemory(Buffer, sizeof(Buffer));
    Result = swscanf(Input, Format, Buffer, &Count);
    CheckNormalState(Label, Result, 1);
    ok(wcscmp(Buffer, ExpectedText) == 0, "%s produced a different string\n", Label);
    ok(Buffer[TerminatorIndex] == L'\0', "%s is not terminated at wide character %lu\n",
       Label, (unsigned long)TerminatorIndex);
    ok(Buffer[TerminatorIndex + 1] == 0x5a5a,
       "%s modified wide character %lu after the terminator\n",
       Label, (unsigned long)TerminatorIndex + 1);
    ok(Count == ExpectedCount, "%s count is %d, expected %d\n", Label, Count, ExpectedCount);
}

static void CheckFailedNarrowStringScan(void)
{
    char Buffer[16];
    int Count = -1;
    int Result;

    ResetState();
    FillProbeMemory(Buffer, sizeof(Buffer));
    Result = swscanf(L" abc", L"%[a-z]%n", Buffer, &Count);
    CheckNormalState("scanset input does not skip whitespace", Result, 0);
    ok((unsigned char)Buffer[0] == 0x5a && (unsigned char)Buffer[3] == 0x5a,
       "scanset failure modified the destination\n");
    ok(Count == -1, "scanset failure count is %d, expected -1\n", Count);
}

static void CheckFloatScan(void)
{
    float FloatValue = 0.0f;
    int Count = -1;
    int Result;

    ResetState();
    Result = swscanf(L"1.25x", L"%f%n", &FloatValue, &Count);
    CheckNormalState("floating input", Result, 1);
    ok(FloatBits(FloatValue) == 0x3fa00000u, "floating input bits are %08x\n",
       FloatBits(FloatValue));
    ok(Count == 4, "floating input count is %d\n", Count);
}

static void CheckDoubleScan(void)
{
    double DoubleValue = 0.0;
    int Count = -1;
    int Result;

    ResetState();
    Result = swscanf(L"1.25x", L"%lf%n", &DoubleValue, &Count);
    CheckNormalState("double input", Result, 1);
    ok(DoubleBits(DoubleValue) == 0x3ff4000000000000ull, "double input bits are %016llx\n",
       DoubleBits(DoubleValue));
    ok(Count == 4, "double input count is %d\n", Count);
}

static FILE *OpenWideInput(const wchar_t *Text)
{
    FILE *Stream;

    _unlink("stdio-wformat-in.tmp");
    Stream = fopen("stdio-wformat-in.tmp", "wb");
    if (!Stream)
        return NULL;
    fwrite(Text, sizeof(wchar_t), wcslen(Text), Stream);
    fclose(Stream);
    return fopen("stdio-wformat-in.tmp", "rb");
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
    CheckIntScan("decimal integer", L"123abc", L"%d%n", 1, 123, 3);
    CheckIntScan("integer whitespace", L" \t42", L"%d%n", 1, 42, 4);
    CheckIntScan("format trailing whitespace", L"42  x", L"%d %n", 1, 42, 4);
    CheckCountScan("literal match", L"abc", L"abc%n", 0, 3);
    CheckCountScan("literal mismatch", L"abx", L"abc%n", 0, -1);
    CheckIntScan("empty integer input", L"", L"%d", EOF, 7, -1);
    CheckCountScan("suppressed integer", L"123x", L"%*d%n", 0, 3);
    CheckIntScan("integer width", L"12345", L"%3d%n", 1, 123, 3);
    CheckIntScan("hexadecimal prefix", L"0x10", L"%i%n", 1, 16, 4);
    CheckIntScan("incomplete hexadecimal prefix", L"0xg", L"%i%n", 0, 7, -1);
    CheckUnsignedScan("negative unsigned input", L"-1", L"%u%n", 1, 0xffffffffu, 2);
    CheckIntScan("sign without digits", L"-x", L"%d", 0, 7, -1);
    CheckCountScan("count alone", L"abc", L"%n", 0, 0);
}

static void TestCharacterScanning(void)
{
    CheckNarrowCharacterScan("narrow character input", L"A", L"%c%n", "A", 1, 1);
    CheckNarrowCharacterScan("opposite narrow character input", L"A", L"%C%n", "A", 1, 1);
    CheckWideCharacterScan();
    CheckNarrowCharacterScan("explicit narrow character input", L"A", L"%hc%n", "A", 1, 1);
    CheckNarrowCharacterScan("width character input", L"ab", L"%2c%n", "ab", 2, 2);
}

static void TestStringScanning(void)
{
    CheckNarrowStringScan("narrow string input", L"abcde", L"%3s%n", 1, "abc", 3, 3);
    CheckNarrowStringScan("opposite narrow string input", L"abcde", L"%3S%n", 1, "abc", 3, 3);
    CheckWideStringScan("wide string input", L"abcde", L"%3ls%n", L"abc", 3, 3);
    CheckNarrowStringScan("explicit narrow string input", L"abcde", L"%3hs%n", 1, "abc", 3, 3);
    CheckNarrowStringScan("narrow scanset input", L"abcde", L"%3[a-z]%n", 1, "abc", 3, 3);
    CheckWideStringScan("wide scanset input", L"abcde", L"%3l[a-z]%n", L"abc", 3, 3);
    CheckFailedNarrowStringScan();
}

static void TestCountedInputAndInvalidArguments(void)
{
    wchar_t Counted[3] = {L'1', L'2', L'3'};
    int Value;
    int Count;
    int Result;

    ResetState();
    Value = 7;
    Count = -1;
    Result = _snwscanf(Counted, 3, L"%d%n", &Value, &Count);
    CheckNormalState("counted input need not be terminated", Result, 1);
    ok(Value == 123, "counted input value is %d\n", Value);
    ok(Count == 3, "counted input count is %d\n", Count);

    ResetState();
    Value = 7;
    Count = -1;
    Result = _snwscanf(L"12345", 3, L"%d%n", &Value, &Count);
    CheckNormalState("counted input limit", Result, 1);
    ok(Value == 123, "counted input limit value is %d\n", Value);
    ok(Count == 3, "counted input limit count is %d\n", Count);

    Value = 7;
    CHECK_STATE("counted input rejects a null input", _snwscanf(NULL, 3, L"%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("zero-length counted input is empty", _snwscanf(L"1", 0, L"%d", &Value), EOF, 7, 0);
    Value = 7;
    CHECK_STATE("swscanf rejects a null input", swscanf(NULL, L"%d", &Value), EOF, EINVAL, 1);
    Value = 7;
    CHECK_STATE("swscanf rejects a null format", swscanf(L"1", NULL, &Value), EOF, EINVAL, 1);
}

static void CheckStreamIntegerFailure(const char *Label,
                                      const wchar_t *Input,
                                      const wchar_t *Format,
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

    Stream = OpenWideInput(Input);
    ok(Stream != NULL, "%s failed to open the input stream\n", Label);
    if (!Stream)
        return;
    ResetState();
    Result = fwscanf(Stream, Format, &Value);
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

static void TestFwscanf(void)
{
    FILE *Stream;
    wchar_t WideBuffer[16];
    char NarrowBuffer[16];
    int Value;
    int Count;
    int Result;
    int Error;
    unsigned long DosError;
    unsigned HandlerCount;
    long Position;

    Stream = OpenWideInput(L"123 abc ");
    ok(Stream != NULL, "failed to open the wide fwscanf stream\n");
    if (Stream)
    {
        ResetState();
        Value = 0;
        FillProbeMemory(WideBuffer, sizeof(WideBuffer));
        Count = -1;
        Result = fwscanf(Stream, L"%d%5ls%n", &Value, WideBuffer, &Count);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("basic wide fwscanf", Result, 2, Error, DosError, HandlerCount);
        ok(Value == 123, "basic wide fwscanf value is %d\n", Value);
        ok(wcscmp(WideBuffer, L"abc") == 0, "basic wide fwscanf string differs\n");
        ok(WideBuffer[4] == 0x5a5a, "basic wide fwscanf modified data after the terminator\n");
        ok(Count == 7, "basic wide fwscanf count is %d\n", Count);
        ok(Position == 14, "basic wide fwscanf position is %ld\n", Position);
    }

    Stream = OpenWideInput(L"123 abc ");
    ok(Stream != NULL, "failed to open the narrow fwscanf stream\n");
    if (Stream)
    {
        ResetState();
        Value = 0;
        FillProbeMemory(NarrowBuffer, sizeof(NarrowBuffer));
        Count = -1;
        Result = fwscanf(Stream, L"%d%5hs%n", &Value, NarrowBuffer, &Count);
        Error = errno;
        DosError = (unsigned long)_doserrno;
        HandlerCount = HandlerCalls;
        Position = ftell(Stream);
        fclose(Stream);
        CheckCapturedState("basic narrow fwscanf", Result, 2, Error, DosError, HandlerCount);
        ok(Value == 123, "basic narrow fwscanf value is %d\n", Value);
        ok(strcmp(NarrowBuffer, "abc") == 0, "basic narrow fwscanf string is \"%s\"\n", NarrowBuffer);
        ok((unsigned char)NarrowBuffer[4] == 0x5a,
           "basic narrow fwscanf modified data after the terminator\n");
        ok(Count == 7, "basic narrow fwscanf count is %d\n", Count);
        ok(Position == 14, "basic narrow fwscanf position is %ld\n", Position);
    }

    CheckStreamIntegerFailure("fwscanf mismatch position", L"abc", L"%d", 0, 0);
    CheckStreamIntegerFailure("fwscanf incomplete hexadecimal position", L"0xg", L"%i", 0, 4);
    CheckStreamIntegerFailure("fwscanf whitespace at EOF", L"   ", L"%d", EOF, 6);

    _unlink("stdio-wformat-in.tmp");
    Stream = fopen("stdio-wformat-in.tmp", "wb");
    ok(Stream != NULL, "failed to open the write-only fwscanf stream\n");
    if (Stream)
    {
        Value = 7;
        CHECK_STATE("fwscanf from a write-only stream fails", fwscanf(Stream, L"%d", &Value), EOF, 7, 0);
        fclose(Stream);
    }

    Value = 7;
    CHECK_STATE("fwscanf rejects a null stream", fwscanf(NULL, L"%d", &Value), EOF, EINVAL, 1);
    Stream = OpenWideInput(L"1");
    ok(Stream != NULL, "failed to open the null-format fwscanf stream\n");
    if (Stream)
    {
        Value = 7;
        CHECK_STATE("fwscanf rejects a null format", fwscanf(Stream, NULL, &Value), EOF, EINVAL, 1);
        fclose(Stream);
    }
    _unlink("stdio-wformat-in.tmp");
}

START_TEST(stdio_wformat_in)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestIntegerScanning();
    TestCharacterScanning();
    TestStringScanning();
    CheckFloatScan();
    CheckDoubleScan();
    TestCountedInputAndInvalidArguments();
    TestFwscanf();
    _set_invalid_parameter_handler(OldHandler);
}
