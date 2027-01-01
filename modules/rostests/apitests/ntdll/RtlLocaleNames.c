/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the full set of locale names and for RtlConvertLCIDToString
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NEUTRAL 1

NTSYSAPI NTSTATUS NTAPI RtlLcidToLocaleName(LCID, PUNICODE_STRING, ULONG, BOOLEAN);
NTSYSAPI NTSTATUS NTAPI RtlLocaleNameToLcid(PCWSTR, PLCID, ULONG);
NTSYSAPI BOOLEAN NTAPI RtlIsValidLocaleName(PCWSTR, ULONG);
NTSYSAPI NTSTATUS NTAPI RtlConvertLCIDToString(LCID, ULONG, ULONG, PWSTR, ULONG);

static const struct
{
    PCWSTR Name;
    LCID Locale;
    ULONG Flags;
} Names[] =
{
    { L"aa", 0x1000, NEUTRAL },
    { L"aa-DJ", 0x1000, 0 },
    { L"ar-001", 0x1000, 0 },
    { L"arn-Latn-CL", 0x47a, 0 },
    { L"bgc-Deva-IN", 0x1000, 0 },
    { L"ckb", 0x92, NEUTRAL },
    { L"ckb-IQ", 0x492, 0 },
    { L"cv-Cyrl-RU", 0x1000, 0 },
    { L"de-DE_phoneb", 0x10407, 0 },
    { L"de-DE-u-co-phonebk", 0x10407, 0 },
    { L"en-MV", 0x1000, 0 },
    { L"en_us", 0x409, 0 },
    { L"es-ES-u-co-trad", 0x40a, 0 },
    { L"fa-AF", 0x48c, 0 },
    { L"hi-Latn-IN", 0x1000, 0 },
    { L"ibb-NG", 0x469, 0 },
    { L"ja-JP-radstr", 0x40411, 0 },
    { L"ja-JP_radstr", 0x40411, 0 },
    { L"pap-029", 0x479, 0 },
    { L"qps-Latn-x-sh", 0x901, 0 },
    { L"qps-ploc", 0x501, 0 },
    { L"qps-ploca", 0x5fe, 0 },
    { L"qps-plocm", 0x9ff, 0 },
    { L"sr-Latn-CS", 0x81a, 0 },
    { L"tzm-Arab-MA", 0x45f, 0 },
    { L"tzm-Tfng", 0x785f, NEUTRAL },
    { L"x-IV_mathan", 0x1007f, 0 },
    { L"x-IV-mathan", 0x1007f, 0 },
    { L"zh_hans_cn_U_CO_PHONEBK", 0x50804, 0 },
    { L"zh-Hans-CN-u-co-phonebk", 0x50804, 0 },
    { L"zu-ZA", 0x435, 0 },
};

static const PCWSTR BadNames[] =
{
    L"e", L"en-", L"en-U", L"en-USA", L"en--US", L"enUS", L"en-", L"en-U\x017f", L"\xff45n-US", L"k\x212a", L"en-US-POSIX", L"iw", L"no-NO", L"zh-CHS", L"kaa-UZ", L"bew-ID",
    L"!x-sys-default-locale", L"de-DE_phone", L"zz", L"zh-Hans-CN-u-co-phonebk-and-more",
};

static void TestNames(void)
{
    UNICODE_STRING String;
    NTSTATUS Status;
    LCID Locale;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        BOOLEAN Neutral = (Names[i].Flags & NEUTRAL) != 0;

        Locale = 0xdeadbeef;
        Status = RtlLocaleNameToLcid(Names[i].Name, &Locale, 0);
        ok(Status == (Neutral ? STATUS_INVALID_PARAMETER_1 : STATUS_SUCCESS), "%ls: Status 0x%08lx\n", Names[i].Name, Status);
        ok(Locale == (Neutral ? 0xdeadbeef : Names[i].Locale), "%ls: Locale 0x%lx\n", Names[i].Name, Locale);

        Locale = 0xdeadbeef;
        Status = RtlLocaleNameToLcid(Names[i].Name, &Locale, RTL_LOCALE_ALLOW_NEUTRAL_NAMES);
        ok(Status == STATUS_SUCCESS, "%ls: Status 0x%08lx\n", Names[i].Name, Status);
        ok(Locale == Names[i].Locale, "%ls: Locale 0x%lx\n", Names[i].Name, Locale);

        Locale = 0xdeadbeef;
        RtlInitUnicodeString(&String, Names[i].Name);
        ok(RtlCultureNameToLCID(&String, &Locale) == TRUE, "%ls: not found\n", Names[i].Name);
        ok(Locale == Names[i].Locale, "%ls: Locale 0x%lx\n", Names[i].Name, Locale);

        ok(RtlIsValidLocaleName(Names[i].Name, 0) == !Neutral, "%ls: wrong without flags\n", Names[i].Name);
        ok(RtlIsValidLocaleName(Names[i].Name, RTL_LOCALE_ALLOW_NEUTRAL_NAMES) == TRUE, "%ls: not valid\n", Names[i].Name);
    }

    for (i = 0; i < RTL_NUMBER_OF(BadNames); i++)
    {
        Locale = 0xdeadbeef;
        Status = RtlLocaleNameToLcid(BadNames[i], &Locale, RTL_LOCALE_ALLOW_NEUTRAL_NAMES);
        ok(Status == STATUS_INVALID_PARAMETER_1, "%ls: Status 0x%08lx\n", BadNames[i], Status);
        ok(Locale == 0xdeadbeef, "%ls: Locale 0x%lx\n", BadNames[i], Locale);

        RtlInitUnicodeString(&String, BadNames[i]);
        ok(RtlCultureNameToLCID(&String, &Locale) == FALSE, "%ls: found\n", BadNames[i]);
        ok(RtlIsValidLocaleName(BadNames[i], RTL_LOCALE_ALLOW_NEUTRAL_NAMES) == FALSE, "%ls: valid\n", BadNames[i]);
    }

    /* The length counts, and a terminator before it ends the name too */
    String.Buffer = (PWSTR)L"en-USxx";
    String.Length = 5 * sizeof(WCHAR);
    String.MaximumLength = 5 * sizeof(WCHAR);
    ok(RtlCultureNameToLCID(&String, &Locale) == TRUE, "en-US not found\n");
    ok(Locale == 0x409, "Locale 0x%lx\n", Locale);
    String.Buffer = (PWSTR)L"en\0US";
    ok(RtlCultureNameToLCID(&String, &Locale) == TRUE, "en not found\n");
    ok(Locale == 0x9, "Locale 0x%lx\n", Locale);

    ok(RtlIsValidLocaleName(NULL, 0) == FALSE, "NULL is valid\n");
    ok(RtlIsValidLocaleName(L"", 0) == TRUE, "The invariant locale is not valid\n");
    ok(RtlIsValidLocaleName(L"en-US", 0x1) == FALSE, "Flag 1 accepted\n");
    ok(RtlIsValidLocaleName(L"en-US", 0x3) == FALSE, "Flag 1 accepted\n");
    ok(RtlIsValidLocaleName(L"en-US", 0x4) == FALSE, "Flag 4 accepted\n");
}

static void TestIdentifiers(void)
{
    UNICODE_STRING String;
    WCHAR Buffer[40];
    NTSTATUS Status;
    ULONG Neutral = 0;
    ULONG Specific = 0;
    ULONG Different = 0;
    LCID Locale;
    LCID Back;

    /* The only identifiers whose name leads to another one: 0x8c, 0x400, 0x800 and 0xc00 */
    for (Locale = 0; Locale < 0x60000; Locale++)
    {
        RtlInitEmptyUnicodeString(&String, Buffer, sizeof(Buffer));
        Status = RtlLcidToLocaleName(Locale, &String, RTL_LOCALE_ALLOW_NEUTRAL_NAMES, FALSE);
        if (!NT_SUCCESS(Status))
            continue;

        Status = RtlLocaleNameToLcid(Buffer, &Back, RTL_LOCALE_ALLOW_NEUTRAL_NAMES);
        if (Status != STATUS_SUCCESS || Back != Locale)
            Different++;

        if (NT_SUCCESS(RtlLcidToLocaleName(Locale, &String, 0, FALSE)))
            Specific++;
        else
            Neutral++;
    }

    ok(Specific == 283, "%lu specific locales\n", Specific);
    ok(Neutral == 170, "%lu neutral locales\n", Neutral);
    ok(Different == 4, "%lu names lead to another identifier\n", Different);

    RtlInitEmptyUnicodeString(&String, Buffer, 5 * sizeof(WCHAR) + 1);
    String.Length = 0x77;
    Status = RtlLcidToLocaleName(0x409, &String, 0, FALSE);
    ok(Status == STATUS_SUCCESS, "Status 0x%08lx\n", Status);
    ok(String.Length == 10, "Length %u\n", String.Length);

    String.Length = 0x77;
    String.MaximumLength = 5 * sizeof(WCHAR);
    Status = RtlLcidToLocaleName(0x409, &String, 0, FALSE);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "Status 0x%08lx\n", Status);
    ok(String.Length == 0x77, "Length %u\n", String.Length);
    ok(RtlLCIDToCultureName(0x409, &String) == FALSE, "Fitted into 10 bytes\n");

    RtlInitEmptyUnicodeString(&String, NULL, 0);
    Status = RtlLcidToLocaleName(0x409, &String, 0, TRUE);
    ok(Status == STATUS_SUCCESS, "Status 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(String.Length == 10, "Length %u\n", String.Length);
        ok(String.MaximumLength == 12, "MaximumLength %u\n", String.MaximumLength);
        ok(!wcscmp(String.Buffer, L"en-US"), "Name %ls\n", String.Buffer);
        RtlFreeUnicodeString(&String);
    }
}

static const struct
{
    ULONG Base;
    ULONG Padding;
    ULONG Size;
    NTSTATUS Status;
    PCWSTR Text;
} Numbers[] =
{
    { 10, 0, 4, STATUS_BUFFER_OVERFLOW, L"####" },
    { 10, 8, 4, STATUS_BUFFER_OVERFLOW, L"####" },
    { 10, 0, 5, STATUS_SUCCESS, L"1033" },
    { 0, 1, 20, STATUS_SUCCESS, L"1033" },
    { 16, 0, 20, STATUS_SUCCESS, L"409" },
    { 16, 4, 20, STATUS_SUCCESS, L"0409" },
    { 16, 8, 9, STATUS_SUCCESS, L"00000409" },
    { 16, 8, 8, STATUS_UNSUCCESSFUL, L"0000040" },
    { 10, 8, 5, STATUS_UNSUCCESSFUL, L"0000" },
    { 10, 9, 5, STATUS_UNSUCCESSFUL, L"00000###" },
    { 8, 8, 20, STATUS_SUCCESS, L"00002011" },
    { 2, 0, 20, STATUS_SUCCESS, L"10000001001" },
    { 2, 0, 11, STATUS_BUFFER_OVERFLOW, L"####" },
    { 1, 0, 20, STATUS_INVALID_PARAMETER, L"####" },
    { 17, 0, 20, STATUS_INVALID_PARAMETER, L"####" },
};

static void TestNumbers(void)
{
    WCHAR Buffer[40];
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Numbers); i++)
    {
        SIZE_T Length = wcslen(Numbers[i].Text);

        wcscpy(Buffer, L"#######################################");
        Status = RtlConvertLCIDToString(0x409, Numbers[i].Base, Numbers[i].Padding, Buffer, Numbers[i].Size);
        ok(Status == Numbers[i].Status, "%lu: Status 0x%08lx\n", i, Status);
        ok(!wcsncmp(Buffer, Numbers[i].Text, Length + (Numbers[i].Text[Length - 1] != L'#')), "%lu: %ls\n", i, Buffer);
    }

    Status = RtlConvertLCIDToString(0xfffffff0, 10, 0, Buffer, 20);
    ok(Status == STATUS_SUCCESS, "Status 0x%08lx\n", Status);
    ok(!wcscmp(Buffer, L"4294967280"), "%ls\n", Buffer);
}

START_TEST(RtlLocaleNames)
{
    TestNames();
    TestIdentifiers();
    TestNumbers();
}
