/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for WmiDevInstToInstanceNameA/W
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <wmium.h>

static VOID CheckWide(PCWSTR DevInst, ULONG Index, ULONG Length, ULONG Needed, PCWSTR Expected)
{
    WCHAR Buffer[64];
    ULONG i, Result;

    for (i = 0; i < ARRAYSIZE(Buffer) - 1; i++)
        Buffer[i] = L'#';
    Buffer[i] = 0;
    Result = WmiDevInstToInstanceNameW(Buffer, Length, (PWSTR)DevInst, Index);
    ok(Result == Needed, "%ls %lu in %lu: %lu, %lu expected\n", DevInst, Index, Length, Result, Needed);
    if (Expected)
        ok(!wcscmp(Buffer, Expected), "%ls %lu in %lu: [%ls]\n", DevInst, Index, Length, Buffer);
    else
        ok(Buffer[0] == L'#' && Buffer[Needed] == L'#', "%ls %lu in %lu: buffer written\n", DevInst, Index, Length);
}

START_TEST(WmiInstanceName)
{
    char Ansi[32];

    CheckWide(L"ACPI\\PNP0A03\\0", 0, 0, 17, NULL);
    CheckWide(L"ACPI\\PNP0A03\\0", 0, 16, 17, NULL);
    CheckWide(L"ACPI\\PNP0A03\\0", 0, 17, 17, L"ACPI\\PNP0A03\\0_0");
    CheckWide(L"ACPI\\PNP0A03\\0", 0, 64, 17, L"ACPI\\PNP0A03\\0_0");
    CheckWide(L"ACPI\\PNP0A03\\0", 12345, 64, 21, L"ACPI\\PNP0A03\\0_12345");
    CheckWide(L"ACPI\\PNP0A03\\0", 0xffffffff, 64, 18, L"ACPI\\PNP0A03\\0_-1");
    CheckWide(L"", 3, 64, 3, L"_3");
    CheckWide(L"pci\\ven_1234", 1, 64, 15, L"pci\\ven_1234_1");
    ok(WmiDevInstToInstanceNameW(NULL, 64, (PWSTR)L"ACPI\\PNP0A03\\0", 0) == 17, "no buffer\n");

    memset(Ansi, '#', sizeof(Ansi));
    ok(WmiDevInstToInstanceNameA(Ansi, sizeof(Ansi), (PSTR)"ROOT\\X\\0000", 2) == 14 && !strcmp(Ansi, "ROOT\\X\\0000_2"),
       "ANSI: [%s]\n", Ansi);
    memset(Ansi, '#', sizeof(Ansi));
    ok(WmiDevInstToInstanceNameA(Ansi, 5, (PSTR)"ROOT\\X\\0000", 2) == 14 && Ansi[0] == '#', "ANSI short buffer\n");
    ok(WmiDevInstToInstanceNameA(NULL, 0, (PSTR)"ROOT\\X\\0000", 2) == 14, "ANSI size\n");
}
