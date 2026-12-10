/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Child-process tests for _assert and _wassert stderr behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

void __cdecl _assert(const char *Expression, const char *File, unsigned Line);
void __cdecl _wassert(const wchar_t *Expression, const wchar_t *File, unsigned Line);

#define ASSERT_OUTPUT_NARROW_TEXT   "assert-narrow-text.bin"
#define ASSERT_OUTPUT_WIDE_TEXT     "assert-wide-text.bin"
#define ASSERT_OUTPUT_NARROW_BINARY "assert-narrow-binary.bin"
#define ASSERT_OUTPUT_WIDE_BINARY   "assert-wide-binary.bin"

#define NARROW_TEXT_EXPECTED   "Assertion failed: narrow_value < 42, file assert_narrow_source.c, line 2424\r\n"
#define NARROW_BINARY_EXPECTED "Assertion failed: narrow_value < 42, file assert_narrow_source.c, line 2424\n"

static const char WideTextExpected[] = "Assertion failed: wide_value < 42, file assert_wide_source.c, line 4242\r\n";
static const wchar_t WideBinaryExpected[] = L"Assertion failed: wide_value < 42, file assert_wide_source.c, line 4242\n";

static void AssertChild(unsigned int Mode)
{
    const char *Output;
    const char *OpenMode;
    int Wide;
    int Binary;

    Wide = (Mode & 1) != 0;
    Binary = (Mode & 2) != 0;
    switch (Mode)
    {
    case 0: Output = ASSERT_OUTPUT_NARROW_TEXT; break;
    case 1: Output = ASSERT_OUTPUT_WIDE_TEXT; break;
    case 2: Output = ASSERT_OUTPUT_NARROW_BINARY; break;
    case 3: Output = ASSERT_OUTPUT_WIDE_BINARY; break;
    default: _exit(90);
    }
    OpenMode = Binary ? "wb" : "w";

    _set_abort_behavior(0, _CALL_REPORTFAULT);
    _set_error_mode(_OUT_TO_STDERR);

    if (freopen(Output, OpenMode, stderr) == NULL)
        _exit(92);

    if (Wide)
        _wassert(L"wide_value < 42", L"assert_wide_source.c", 4242);
    else
        _assert("narrow_value < 42", "assert_narrow_source.c", 2424);

    _exit(91);
}

static void CheckOutput(const char *Name, const char *Path, const void *Expected, size_t ExpectedLength)
{
    unsigned char Contents[512];
    char Got[160];
    size_t Length = 0;
    size_t Index;
    int Extra = 0;
    FILE *Input;

    Input = fopen(Path, "rb");
    ok(Input != NULL, "%s: assertion output file was not created\n", Name);
    if (Input == NULL)
    {
        ok(0, "%s: no assertion bytes to compare\n", Name);
        return;
    }

    Length = fread(Contents, 1, sizeof(Contents), Input);
    Extra = fgetc(Input) != EOF;
    fclose(Input);

    Got[0] = '\0';
    for (Index = 0; Index < Length && Index < 48; ++Index)
        sprintf(Got + Index * 2, "%02x", Contents[Index]);

    ok(!Extra && Length == ExpectedLength && memcmp(Contents, Expected, ExpectedLength) == 0,
       "%s: output length %lu extra %d bytes %s, expected length %lu\n",
       Name, (unsigned long)Length, Extra, Got, (unsigned long)ExpectedLength);
}

static void CheckAssertCase(unsigned int Mode, const char *Name, const char *Path, const void *Expected, size_t ExpectedLength)
{
    static char ModeEnvironment[] = "ASSERT_MODE=0";
    char Self[MAX_PATH];
    const char *Arguments[3];
    intptr_t Result;

    ok(GetModuleFileNameA(NULL, Self, ARRAYSIZE(Self)) != 0,
       "%s: GetModuleFileNameA failed\n", Name);

    remove(Path);
    ModeEnvironment[12] = (char)('0' + Mode);
    _putenv("ASSERT_CHILD=1");
    _putenv(ModeEnvironment);

    Arguments[0] = Self;
    Arguments[1] = "runtime_assert";
    Arguments[2] = NULL;
    Result = _spawnv(_P_WAIT, Self, Arguments);

    _putenv("ASSERT_CHILD=");
    _putenv("ASSERT_MODE=");

    ok(Result == 3, "%s: assertion child exit %Id expected 3\n", Name, Result);
    CheckOutput(Name, Path, Expected, ExpectedLength);
}

START_TEST(runtime_assert)
{
    const char *Mode = getenv("ASSERT_MODE");

    if (getenv("ASSERT_CHILD") != NULL)
        AssertChild(Mode != NULL ? (unsigned int)atoi(Mode) : 99);

    CheckAssertCase(0, "narrow-text", ASSERT_OUTPUT_NARROW_TEXT,
                    NARROW_TEXT_EXPECTED, sizeof(NARROW_TEXT_EXPECTED) - 1);
    CheckAssertCase(1, "wide-text", ASSERT_OUTPUT_WIDE_TEXT,
                    WideTextExpected, sizeof(WideTextExpected) - 1);
    CheckAssertCase(2, "narrow-binary", ASSERT_OUTPUT_NARROW_BINARY,
                    NARROW_BINARY_EXPECTED, sizeof(NARROW_BINARY_EXPECTED) - 1);
    CheckAssertCase(3, "wide-binary", ASSERT_OUTPUT_WIDE_BINARY,
                    WideBinaryExpected, wcslen(WideBinaryExpected) * sizeof(wchar_t));
}
