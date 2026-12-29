// This file is converted by code7bit.
// code7bit: https://github.com/katahiromz/code7bit
// To revert conversion, please execute "code7bit -r <file>".
/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for RtlGenerate8dot3Name
 * COPYRIGHT:   Copyright 2015-2016 Pierre Schweitzer <pierre@reactos.org>
 *              Copyright 2021 Jérôme Gardou <jerome.gardou@reactos.org>
 */

#include "precomp.h"
#include <winnls.h>

NTSYSAPI
NTSTATUS
NTAPI
RtlGenerate8dot3Name(
  _In_ PCUNICODE_STRING Name,
  _In_ BOOLEAN AllowExtendedCharacters,
  _Inout_ PGENERATE_NAME_CONTEXT Context,
  _Inout_ PUNICODE_STRING Name8dot3);

ULONG Locales[][2] =
{
    {1252, 850}, // Most used for latin langs
    {1252, 437}, // Used for English US (not only)
    {1252, 775}, // Used for Estonian
    {1252, 932}, // Western SBCS, Japanese
    {932, 1252}, // Japanese, Western SBCS
    {932, 932},  // Japanese, Japanese
};
#define LOCALES_COUNT _countof(Locales)

PWSTR Names[] = {
    L"Menu D\u00E9marrer",
    L"S\u00E9lecteur de configuration clavier.lnk",
    L"\u00E9\u00E8\u00E0\u00F9\u00E7.txt",
    L"\u00E7\u00F9\u00E0\u00E8\u00E9.txt",
    L"\u00E9\u00E8\u00E0\u00F9.txt",
    L"\u00E7\u00F9\u00E0\u00E8.txt",
    L"\u00E9\u00E8\u00E0\u00F9\u00E7eeauc.txt",
    L"\u00E9e\u00E8\u00E9\u00E7c\u00F9u.txt",
    L"test.\u00E9x\u00E8",
    L"t\u00A3$t\u00A4.txt",
    L"Long file name.txt",
    L"Long file name",
    L"Longfilename.txt",
    L"Longfilename",
    L"\u30c7\u30b9\u30af\u30c8\u30c3\u30d7" /* Desktop in Japanese */
};
#define NAMES_COUNT _countof(Names)

static PCWSTR const ShortNames1[NAMES_COUNT] =
{
    L"MENUDM~1", L"SLECTE~1.LNK", L"77FD~1.TXT", L"150A~1.TXT", L"D662~1.TXT", L"7778~1.TXT", L"EEAUC~1.TXT", L"ECU~1.TXT", L"TEST~1.X", L"T$T~1.TXT", L"LONGFI~1.TXT", L"LONGFI~1", L"LONGFI~1.TXT", L"LONGFI~1", L"AE7A~1"
};
static PCWSTR const ShortNames2[NAMES_COUNT] =
{
    L"MENUDM~2", L"SLECTE~2.LNK", L"77FD~2.TXT", L"150A~2.TXT", L"D662~2.TXT", L"7778~2.TXT", L"EEAUC~2.TXT", L"ECU~2.TXT", L"TEST~2.X", L"T$T~2.TXT", L"LONGFI~2.TXT", L"LONGFI~2", L"LONGFI~2.TXT", L"LONGFI~2", L"AE7A~2"
};
PWSTR ExShortNames1[LOCALES_COUNT][NAMES_COUNT] =
{
    { L"MENUD\u00C9~1", L"S\u00C9LECT~1.LNK", L"\u00C9\u00C8\u00C0\u00D9\u00C7~1.TXT", L"\u00C7\u00D9\u00C0\u00C8\u00C9~1.TXT", L"\u00C9\u00C8\u00C0\u00D9~1.TXT", L"\u00C7\u00D9\u00C0\u00C8~1.TXT", L"\u00C9\u00C8\u00C0\u00D9\u00C7E~1.TXT", L"\u00C9E\u00C8\u00C9\u00C7C~1.TXT", L"TEST~1.\u00C9X\u00C8", L"T\u00A3$T\u00A4~1.TXT", L"LONGFI~1.TXT", L"LONGFI~1", L"LONGFI~1.TXT", L"LONGFI~1", L"AE7A~1" },
    { L"MENUD\u00C9~1", L"S\u00C9LECT~1.LNK", L"\u00C9\u00C8\u00C0\u00D9\u00C7~1.TXT", L"\u00C7\u00D9\u00C0\u00C8\u00C9~1.TXT", L"\u00C9\u00C8\u00C0\u00D9~1.TXT", L"\u00C7\u00D9\u00C0\u00C8~1.TXT", L"\u00C9\u00C8\u00C0\u00D9\u00C7E~1.TXT", L"\u00C9E\u00C8\u00C9\u00C7C~1.TXT", L"TEST~1.\u00C9X\u00C8", L"T\u00A3$T_~1.TXT", L"LONGFI~1.TXT", L"LONGFI~1", L"LONGFI~1.TXT", L"LONGFI~1", L"AE7A~1" },
    { L"MENUD\u00C9~1", L"S\u00C9LECT~1.LNK", L"\u00C9CAU~1.TXT", L"UAC\u00C9~1.TXT", L"\u00C9CAU~1.TXT", L"UAC~1.TXT", L"\u00C9CAUEE~1.TXT", L"\u00C9EC\u00C9CU~1.TXT", L"TEST~1.\u00C9XC", L"T\u00A3$T\u00A4~1.TXT", L"LONGFI~1.TXT", L"LONGFI~1", L"LONGFI~1.TXT", L"LONGFI~1", L"AE7A~1" },
    { L"MENUDE~1", L"SELECT~1.LNK", L"EEAUC~1.TXT", L"CUAEE~1.TXT", L"EEAU~1.TXT", L"CUAE~1.TXT", L"EEAUCE~1.TXT", L"EEEECC~1.TXT", L"TEST~1.EXE", L"T\uFFE1$T~1.TXT", L"LONGFI~1.TXT", L"LONGFI~1", L"LONGFI~1.TXT", L"LONGFI~1", L"\u30c7\u30b9\u30af~1" },
    { L"MENUD\u00C9~1", L"S\u00C9LECT~1.LNK", L"\u00C9\u00C8\u00C0\u00D9\u00C7~1.TXT", L"\u00C7\u00D9\u00C0\u00C8\u00C9~1.TXT", L"\u00C9\u00C8\u00C0\u00D9~1.TXT", L"\u00C7\u00D9\u00C0\u00C8~1.TXT", L"\u00C9\u00C8\u00C0\u00D9\u00C7E~1.TXT", L"\u00C9E\u00C8\u00C9\u00C7C~1.TXT", L"TEST~1.\u00C9X\u00C8", L"T\u00A3$T\u00A4~1.TXT", L"LONGFI~1.TXT", L"LONGFI~1", L"LONGFI~1.TXT", L"LONGFI~1", L"AE7A~1" },
    { L"MENUDE~1", L"SELECT~1.LNK", L"EEAUC~1.TXT", L"CUAEE~1.TXT", L"EEAU~1.TXT", L"CUAE~1.TXT", L"EEAUCE~1.TXT", L"EEEECC~1.TXT", L"TEST~1.EXE", L"T\uFFE1$T~1.TXT", L"LONGFI~1.TXT", L"LONGFI~1", L"LONGFI~1.TXT", L"LONGFI~1", L"\u30c7\u30b9\u30af~1" },
};
PWSTR ExShortNames2[LOCALES_COUNT][NAMES_COUNT] =
{
    { L"MENUD\u00C9~2", L"S\u00C9LECT~2.LNK", L"\u00C9\u00C8\u00C0\u00D9\u00C7~2.TXT", L"\u00C7\u00D9\u00C0\u00C8\u00C9~2.TXT", L"\u00C9\u00C8\u00C0\u00D9~2.TXT", L"\u00C7\u00D9\u00C0\u00C8~2.TXT", L"\u00C9\u00C8\u00C0\u00D9\u00C7E~2.TXT", L"\u00C9E\u00C8\u00C9\u00C7C~2.TXT", L"TEST~2.\u00C9X\u00C8", L"T\u00A3$T\u00A4~2.TXT", L"LONGFI~2.TXT", L"LONGFI~2", L"LONGFI~2.TXT", L"LONGFI~2", L"AE7A~2" },
    { L"MENUD\u00C9~2", L"S\u00C9LECT~2.LNK", L"\u00C9\u00C8\u00C0\u00D9\u00C7~2.TXT", L"\u00C7\u00D9\u00C0\u00C8\u00C9~2.TXT", L"\u00C9\u00C8\u00C0\u00D9~2.TXT", L"\u00C7\u00D9\u00C0\u00C8~2.TXT", L"\u00C9\u00C8\u00C0\u00D9\u00C7E~2.TXT", L"\u00C9E\u00C8\u00C9\u00C7C~2.TXT", L"TEST~2.\u00C9X\u00C8", L"T\u00A3$T_~2.TXT", L"LONGFI~2.TXT", L"LONGFI~2", L"LONGFI~2.TXT", L"LONGFI~2", L"AE7A~2" },
    { L"MENUD\u00C9~2", L"S\u00C9LECT~2.LNK", L"\u00C9CAU~2.TXT", L"UAC\u00C9~2.TXT", L"\u00C9CAU~2.TXT", L"UAC~2.TXT", L"\u00C9CAUEE~2.TXT", L"\u00C9EC\u00C9CU~2.TXT", L"TEST~2.\u00C9XC", L"T\u00A3$T\u00A4~2.TXT", L"LONGFI~2.TXT", L"LONGFI~2", L"LONGFI~2.TXT", L"LONGFI~2", L"AE7A~2" },
    { L"MENUDE~2", L"SELECT~2.LNK", L"EEAUC~2.TXT", L"CUAEE~2.TXT", L"EEAU~2.TXT", L"CUAE~2.TXT", L"EEAUCE~2.TXT", L"EEEECC~2.TXT", L"TEST~2.EXE", L"T\uFFE1$T~2.TXT", L"LONGFI~2.TXT", L"LONGFI~2", L"LONGFI~2.TXT", L"LONGFI~2", L"\u30c7\u30b9\u30af~2" },
    { L"MENUD\u00C9~2", L"S\u00C9LECT~2.LNK", L"\u00C9\u00C8\u00C0\u00D9\u00C7~2.TXT", L"\u00C7\u00D9\u00C0\u00C8\u00C9~2.TXT", L"\u00C9\u00C8\u00C0\u00D9~2.TXT", L"\u00C7\u00D9\u00C0\u00C8~2.TXT", L"\u00C9\u00C8\u00C0\u00D9\u00C7E~2.TXT", L"\u00C9E\u00C8\u00C9\u00C7C~2.TXT", L"TEST~2.\u00C9X\u00C8", L"T\u00A3$T\u00A4~2.TXT", L"LONGFI~2.TXT", L"LONGFI~2", L"LONGFI~2.TXT", L"LONGFI~2", L"AE7A~2" },
    { L"MENUDE~2", L"SELECT~2.LNK", L"EEAUC~2.TXT", L"CUAEE~2.TXT", L"EEAU~2.TXT", L"CUAE~2.TXT", L"EEAUCE~2.TXT", L"EEEECC~2.TXT", L"TEST~2.EXE", L"T\uFFE1$T~2.TXT", L"LONGFI~2.TXT", L"LONGFI~2", L"LONGFI~2.TXT", L"LONGFI~2", L"\u30c7\u30b9\u30af~2" },
};

#define LONG_NAMES_COUNT 12
PWSTR LongNames[LONG_NAMES_COUNT] =
{
    L"Long File Name 1.txt", L"Long File Name 2.txt", L"Long File Name 3.txt", L"Long File Name 4.txt", L"Long File Name 5.txt", L"Long File Name 6.txt",
    L"Very Long File Name 1.txt", L"Very Long File Name 2.txt", L"Very Long File Name 3.txt", L"Very Long File Name 4.txt", L"Very Long File Name 5.txt", L"Very Long File Name 6.txt",
};

PWSTR LongShortNames[LONG_NAMES_COUNT] =
{
    L"LONGFI~1.TXT", L"LONGFI~2.TXT", L"LONGFI~3.TXT", L"LONGFI~4.TXT", L"LO8FE5~1.TXT", L"LO8FE5~2.TXT",
    L"VERYLO~1.TXT", L"VERYLO~2.TXT", L"VERYLO~3.TXT", L"VERYLO~4.TXT", L"VEA92E~1.TXT", L"VEA92E~2.TXT",
};

/* Windows 11 can retain the boot OEM mapping across RtlResetRtlTranslations.
 * Identify the active table independently of short name generation. */
static ULONG ActiveOemFixture(ULONG Requested)
{
    static const UCHAR Currency[] = {207, 15, 159, 63, 164, 63};
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\u00A4");
    CHAR Buffer[2] = {0};
    CHAR Counted[2] = {0};
    OEM_STRING Oem = {0, sizeof(Counted), Counted};
    NTSTATUS Status, Expected;
    ULONG Length = 0, i;

    Status = RtlUpcaseUnicodeToOemN(Buffer, sizeof(Buffer), &Length, Name.Buffer, Name.Length);
    ok(Status == STATUS_SUCCESS && Length == 1, "OEM probe %08lx, %lu\n", Status, Length);
    if (!NT_SUCCESS(Status) || Length != 1)
        return Requested;

    Expected = Buffer[0] == '?' ? STATUS_UNMAPPABLE_CHARACTER : STATUS_SUCCESS;
    Status = RtlUpcaseUnicodeStringToCountedOemString(&Oem, &Name, FALSE);
    ok_ntstatus(Status, Expected);
    ok_int(Oem.Length, 1);
    ok_int(Counted[0], Buffer[0]);
    ok_int(Counted[1], 0);
    if ((UCHAR)Buffer[0] == Currency[Requested])
        return Requested;
    for (i = 0; i < ARRAYSIZE(Currency); ++i)
    {
        if ((UCHAR)Buffer[0] == Currency[i] && Locales[i][1] == GetOEMCP())
            return i;
    }
    return Requested;
}

static void TestCollisionSequence(void)
{
    static const struct
    {
        ULONG Attempt;
        PCWSTR Result;
    } Cases[] =
    {
        {1, L"LONGFI~1.TXT"},
        {4, L"LONGFI~4.TXT"},
        {5, L"LO7F3E~1.TXT"},
        {13, L"LO7F3E~9.TXT"},
        {14, L"LO7F3~10.TXT"},
        {104, L"LO7F~100.TXT"},
        {1004, L"LO7~1000.TXT"},
        {10004, L"LO~10000.TXT"},
        {100004, L"L~100000.TXT"},
        {1000003, L"L~999999.TXT"},
    };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Long file name.txt");
    GENERATE_NAME_CONTEXT Context = {0};
    WCHAR Data[13];
    UNICODE_STRING Output = {0, 12 * sizeof(WCHAR), Data};
    UNICODE_STRING Expected;
    ULONG i, Attempt = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        while (Attempt < Cases[i].Attempt && NT_SUCCESS(Status))
        {
            Data[12] = 0x5555;
            Output.Length = 0;
            Status = RtlGenerate8dot3Name(&Name, FALSE, &Context, &Output);
            ++Attempt;
        }

        RtlInitUnicodeString(&Expected, Cases[i].Result);
        ok(Attempt == Cases[i].Attempt, "Stopped at %lu\n", Attempt);
        ok(Status == (i + 1 == ARRAYSIZE(Cases) ? STATUS_FILE_SYSTEM_LIMITATION : STATUS_SUCCESS),
           "Attempt %lu: status %08lx\n", Attempt, Status);
        ok(RtlEqualUnicodeString(&Expected, &Output, FALSE), "Attempt %lu: wrong short name\n", Attempt);
        ok(Data[12] == 0x5555, "Attempt %lu: wrote past the output\n", Attempt);
    }
}

static void TestShortComponents(void)
{
    static const struct
    {
        PCWSTR Input;
        PCWSTR Expected;
    } Cases[] =
    {
        {L"....abc", L"ABC~1"},
        {L"abc.", L"ABC~1"},
        {L"abc.txt.orig", L"ABCTXT~1.OR~"},
        {L"abc.abc ", L"ABC~1.ABC"},
        {L"abc.a b c d", L"ABC~1.AB~"},
        {L"a+b.c=d", L"A_B~1.C_D"},
        {L"ab", L"AB69D1~1"},
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        GENERATE_NAME_CONTEXT Context = {0};
        WCHAR Data[12];
        UNICODE_STRING Input, Expected;
        UNICODE_STRING Output = {0, sizeof(Data), Data};
        NTSTATUS Status;

        RtlInitUnicodeString(&Input, Cases[i].Input);
        RtlInitUnicodeString(&Expected, Cases[i].Expected);
        Status = RtlGenerate8dot3Name(&Input, FALSE, &Context, &Output);
        ok(Status == STATUS_SUCCESS, "%lu: status %08lx\n", i, Status);
        ok(RtlEqualUnicodeString(&Expected, &Output, FALSE), "%lu: wrong short name\n", i);
    }
}

START_TEST(RtlGenerate8dot3Name)
{
    USHORT i, j;

    TestShortComponents();
    TestCollisionSequence();

    for (j = 0; j < LOCALES_COUNT; ++j)
    {
        ULONG Fixture;
        SetupLocale(Locales[j][0], Locales[j][1], -1);
        Fixture = ActiveOemFixture(j);

        for (i = 0; i < NAMES_COUNT; ++i)
        {
            WCHAR Buffer[12];
            GENERATE_NAME_CONTEXT Context;
            UNICODE_STRING LongName, ShortName, Expected;

            RtlZeroMemory(&Context, sizeof(GENERATE_NAME_CONTEXT));
            RtlInitUnicodeString(&LongName, Names[i]);
            ShortName.Buffer = Buffer;
            ShortName.Length = 0;
            ShortName.MaximumLength = sizeof(Buffer);

            RtlGenerate8dot3Name(&LongName, FALSE, &Context, &ShortName);
            RtlInitUnicodeString(&Expected, ShortNames1[i]);
            ok(RtlEqualUnicodeString(&Expected, &ShortName, FALSE), "%u,%u:: Generated: %.*ls. Expected: %.*ls\n", j, i, (int)(ShortName.Length / sizeof(WCHAR)), ShortName.Buffer, (int)(Expected.Length / sizeof(WCHAR)), Expected.Buffer);

            ShortName.Length = 0;
            RtlGenerate8dot3Name(&LongName, FALSE, &Context, &ShortName);
            RtlInitUnicodeString(&Expected, ShortNames2[i]);
            ok(RtlEqualUnicodeString(&Expected, &ShortName, FALSE), "%u,%u:: Generated: %.*ls. Expected: %.*ls\n", j, i, (int)(ShortName.Length / sizeof(WCHAR)), ShortName.Buffer, (int)(Expected.Length / sizeof(WCHAR)), Expected.Buffer);

            RtlZeroMemory(&Context, sizeof(GENERATE_NAME_CONTEXT));
            ShortName.Length = 0;
            RtlGenerate8dot3Name(&LongName, TRUE, &Context, &ShortName);
            RtlInitUnicodeString(&Expected, ExShortNames1[Fixture][i]);
            ok(RtlEqualUnicodeString(&Expected, &ShortName, FALSE), "%u,%u:: Generated: %.*ls. Expected: %.*ls\n", j, i, (int)(ShortName.Length / sizeof(WCHAR)), ShortName.Buffer, (int)(Expected.Length / sizeof(WCHAR)), Expected.Buffer);
            if (!RtlEqualUnicodeString(&Expected, &ShortName, FALSE))
            {
                for (int k = 0; k < (ShortName.Length / sizeof(WCHAR)); k++)
                    trace("Got \\u%04x at %d\n", ShortName.Buffer[k], k);
            }

            ShortName.Length = 0;
            RtlGenerate8dot3Name(&LongName, TRUE, &Context, &ShortName);
            RtlInitUnicodeString(&Expected, ExShortNames2[Fixture][i]);
            ok(RtlEqualUnicodeString(&Expected, &ShortName, FALSE), "%u,%u:: Generated: %.*ls. Expected: %.*ls\n", j, i, (int)(ShortName.Length / sizeof(WCHAR)), ShortName.Buffer, (int)(Expected.Length / sizeof(WCHAR)), Expected.Buffer);
            if (!RtlEqualUnicodeString(&Expected, &ShortName, FALSE))
            {
                for (int k = 0; k < (ShortName.Length / sizeof(WCHAR)); k++)
                    trace("Got \\u%04x at %d\n", ShortName.Buffer[k], k);
            }
        }
    }

    {
        WCHAR Buffer[12];
        GENERATE_NAME_CONTEXT Context;
        UNICODE_STRING LongName, ShortName, Expected;

        ShortName.Buffer = Buffer;
        ShortName.MaximumLength = sizeof(Buffer);

        for (i = 0; i < LONG_NAMES_COUNT; ++i)
        {
            if (i % 6 == 0) RtlZeroMemory(&Context, sizeof(GENERATE_NAME_CONTEXT));

            RtlInitUnicodeString(&LongName, LongNames[i]);
            ShortName.Length = 0;

            RtlGenerate8dot3Name(&LongName, FALSE, &Context, &ShortName);
            RtlInitUnicodeString(&Expected, LongShortNames[i]);
            ok(RtlEqualUnicodeString(&Expected, &ShortName, FALSE), "%u:: Generated: %.*ls. Expected: %.*ls\n", i, (int)(ShortName.Length / sizeof(WCHAR)), ShortName.Buffer, (int)(Expected.Length / sizeof(WCHAR)), Expected.Buffer);
        }
    }
}
