/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identifiers the ACPI bus driver reports for _HID, _SUB, _HRV and _CID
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

/* Hardware and compatible IDs Windows RT 8.1 reports for the Surface RT ACPI devices (PnP dump of that machine) */
static
void
TestVendorIds(void)
{
    WCHAR Buffer[256];
    ULONG Length;

    /* MSHW0001: _HRV method returning 0x01010006, no _SUB */
    Length = AcpiFormatVendorHardwareIds(Buffer, 256, "MSHW0001", NULL, TRUE, 0x01010006);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_MSHW&DEV_0001&REV_1010006\0ACPI\\VEN_MSHW&DEV_0001\0");
    CHECK(AcpiFormatVendorCompatibleIds(Buffer, 256, "MSHW0001", NULL, TRUE, 0x01010006) == 0);

    /* NVDA0103 _HRV 2 and NVDAF241 _HRV 0: the revision has at least four digits */
    Length = AcpiFormatVendorHardwareIds(Buffer, 256, "NVDA0103", NULL, TRUE, 2);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_NVDA&DEV_0103&REV_0002\0ACPI\\VEN_NVDA&DEV_0103\0");
    Length = AcpiFormatVendorHardwareIds(Buffer, 256, "NVDAF241", NULL, TRUE, 0);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_NVDA&DEV_F241&REV_0000\0ACPI\\VEN_NVDA&DEV_F241\0");
    Length = AcpiFormatVendorHardwareIds(Buffer, 256, "NVDA010E", NULL, TRUE, 0x33017);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_NVDA&DEV_010E&REV_33017\0ACPI\\VEN_NVDA&DEV_010E\0");

    /* NVDA0101: neither _SUB nor _HRV */
    Length = AcpiFormatVendorHardwareIds(Buffer, 256, "NVDA0101", NULL, FALSE, 0);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_NVDA&DEV_0101\0");

    /* MSHW0004 (cover, from WDSA): _SUB "MSAY0001", _HRV 0x0207666A; the unqualified IDs become compatible IDs */
    Length = AcpiFormatVendorHardwareIds(Buffer, 256, "MSHW0004", "MSAY0001", TRUE, 0x0207666A);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_MSHW&DEV_0004&SUBSYS_MSAY0001&REV_207666A\0ACPI\\VEN_MSHW&DEV_0004&SUBSYS_MSAY0001\0");
    Length = AcpiFormatVendorCompatibleIds(Buffer, 256, "MSHW0004", "MSAY0001", TRUE, 0x0207666A);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_MSHW&DEV_0004&REV_207666A\0ACPI\\VEN_MSHW&DEV_0004\0");

    /* IDs that are not vendor/device IDs get no vendor-qualified forms */
    CHECK(AcpiFormatVendorHardwareIds(Buffer, 256, "ACPI0007X", NULL, TRUE, 1) == 0);
    CHECK(AcpiFormatVendorHardwareIds(Buffer, 256, "PNP", NULL, FALSE, 0) == 0);
    Length = AcpiFormatVendorHardwareIds(Buffer, 256, "PNP0C50", "TOOLONGSUB", FALSE, 0);
    EXPECT_IDS(Buffer, Length, "ACPI\\VEN_PNP&DEV_0C50\0");

    /* A buffer too small for the whole list yields nothing */
    CHECK(AcpiFormatVendorHardwareIds(Buffer, sizeof("ACPI\\VEN_MSHW&DEV_0001&REV_1010006"), "MSHW0001", NULL, TRUE, 0x01010006) == 0);
    CHECK(AcpiFormatVendorHardwareIds(Buffer, sizeof("ACPI\\VEN_NVDA&DEV_0101"), "NVDA0101", NULL, FALSE, 0) == sizeof("ACPI\\VEN_NVDA&DEV_0101"));
}

int
main(void)
{
    TestBusQualifiedCid();
    TestPlainCid();
    TestLimits();
    TestVendorIds();

    if (HostTestFailures != 0)
    {
        printf("acpi.compatible_ids: %d failure(s)\n", HostTestFailures);
        return 1;
    }
    printf("acpi.compatible_ids: passed\n");
    return 0;
}
