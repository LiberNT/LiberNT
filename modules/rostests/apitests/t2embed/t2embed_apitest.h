/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared font and stream helpers of the t2embed tests
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <apitest.h>

#include <stdio.h>
#include <wingdi.h>
#include <winreg.h>
#include <winnls.h>
#include <t2embapi.h>
#include <pseh/pseh2.h>

#define MAX_TEST_FONT   0x1000
#define MAX_TEST_STREAM 0x2000

#define TTC_HEADER_SIZE 20

typedef struct
{
    WCHAR Family[64];
    WCHAR Full[64];
    USHORT Type;
    BYTE Variant;
    BOOL MacNames;
} TEST_FONT_INFO;

typedef struct
{
    BYTE Data[MAX_TEST_FONT];
    ULONG Size;
} TEST_FONT;

typedef struct
{
    BYTE Data[MAX_TEST_STREAM];
    ULONG Size;
    ULONG Position;
    ULONG Limit;
} TEST_STREAM;

USHORT GetBe16(const BYTE *Data);
ULONG GetBe32(const BYTE *Data);
void PutBe16(BYTE *Data, USHORT Value);
void PutBe32(BYTE *Data, ULONG Value);
ULONG GetSum(const BYTE *Data, ULONG Size);

void InitFontInfo(TEST_FONT_INFO *Info, PCWSTR Name);
void BuildFont(TEST_FONT *Font, const TEST_FONT_INFO *Info);
void BuildCollection(TEST_FONT *Collection, const TEST_FONT *First, const TEST_FONT *Second);
BYTE *FindTable(TEST_FONT *Font, const char *Tag, ULONG *Size);
BOOL HasName(const BYTE *Names, USHORT Platform, USHORT NameId, PCWSTR Expected);

unsigned long WINAPIV ReadStream(void *Stream, void *Buffer, const unsigned long Size);
unsigned long WINAPIV WriteStream(void *Stream, const void *Buffer, const unsigned long Size);

void BuildEot(TEST_STREAM *Stream, const TEST_FONT *Font, PCWSTR Family, PCWSTR RootString, ULONG RootStringLength, ULONG Flags);

HFONT SelectTestFont(HDC Dc, PCWSTR Family, LONG Weight, BOOL Italic);
#define TEST_WIDTH 101

LONG GetTestWidth(PCWSTR Family);

#define RUN_CASES(Function)                                                         \
    _SEH2_TRY                                                                       \
    {                                                                               \
        Function();                                                                 \
    }                                                                               \
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)                                         \
    {                                                                               \
        ok(FALSE, #Function " raised exception %08lx\n", _SEH2_GetExceptionCode()); \
    }                                                                               \
    _SEH2_END
