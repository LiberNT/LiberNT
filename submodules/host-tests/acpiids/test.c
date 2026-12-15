/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compatible identifiers the ACPI bus driver reports for a _CID entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <string.h>

int HostTestFailures;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            HostTestFailures++; \
        } \
    } while (0)

static
int
MatchesMultiSz(
    const WCHAR *Buffer,
    ULONG Length,
    const char *Expected,
    ULONG ExpectedLength)
{
    ULONG i;

    if (Length != ExpectedLength)
        return 0;
    for (i = 0; i < Length; i++)
    {
        if (Buffer[i] != (WCHAR)(unsigned char)Expected[i])
            return 0;
    }
    return 1;
}

#define EXPECT_IDS(Buffer, Length, Literal) \
    CHECK(MatchesMultiSz((Buffer), (Length), (Literal), sizeof(Literal) - 1))

static
void
TestBusQualifiedCid(void)
{
    WCHAR Buffer[64];
    ULONG Length;

    /* The Surface RT EHCI controllers (NVDA0103) have the string _CID "ACPI\PNP0D20";
     * Windows RT 8.1 on that machine reports exactly ACPI\PNP0D20 as compatible ID. */
    memset(Buffer, 0xCC, sizeof(Buffer));
    Length = AcpiFormatCompatibleId(Buffer, 64, "ACPI\\PNP0D20");
    EXPECT_IDS(Buffer, Length, "ACPI\\PNP0D20\0");
    CHECK(Buffer[Length] == 0xCCCC);
}

static
void
TestPlainCid(void)
{
    WCHAR Buffer[64];
    ULONG Length;

    Length = AcpiFormatCompatibleId(Buffer, 64, "PNP0D40");
    CHECK(Length > sizeof("ACPI\\PNP0D40"));
    CHECK(MatchesMultiSz(Buffer, sizeof("ACPI\\PNP0D40"), "ACPI\\PNP0D40", sizeof("ACPI\\PNP0D40")));
}

static
void
TestLimits(void)
{
    WCHAR Buffer[64];
    ULONG Length;

    CHECK(AcpiFormatCompatibleId(Buffer, 64, "") == 0);

    Length = AcpiFormatCompatibleId(Buffer, sizeof("ACPI\\PNP0D20"), "ACPI\\PNP0D20");
    EXPECT_IDS(Buffer, Length, "ACPI\\PNP0D20\0");
    CHECK(AcpiFormatCompatibleId(Buffer, sizeof("ACPI\\PNP0D20") - 1, "ACPI\\PNP0D20") == 0);
    CHECK(AcpiFormatCompatibleId(Buffer, sizeof("ACPI\\PNP0D40"), "PNP0D40") == 0);
    CHECK(AcpiFormatCompatibleId(Buffer, 0, "PNP0D40") == 0);
}

int
main(void)
{
    TestBusQualifiedCid();
    TestPlainCid();
    TestLimits();

    if (HostTestFailures != 0)
    {
        printf("acpi.compatible_ids: %d failure(s)\n", HostTestFailures);
        return 1;
    }
    printf("acpi.compatible_ids: passed\n");
    return 0;
}
