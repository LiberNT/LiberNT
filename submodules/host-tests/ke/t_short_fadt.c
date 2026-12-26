/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HAL takes the address of the DSDT only from fields the fixed ACPI table has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <acpival.h>
#include <hostrt.h>

#undef printf
int printf(const char *, ...);

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

#define LEGACY   0x3FFE0040u
#define EXTENDED 0x7F0000123ULL
#define GARBAGE  0xA5

static union { FADT Fixed; UCHAR Bytes[sizeof(FADT) + 64]; } Firmware;
static DESCRIPTION_HEADER Dsdt;
static ULONGLONG Mapped;

PVOID NTAPI HalpAcpiGetTable(PLOADER_PARAMETER_BLOCK LoaderBlock, ULONG Signature)
{
    CHECK(Signature == FADT_SIGNATURE);
    return &Firmware.Fixed;
}

static PDESCRIPTION_HEADER Map(PHYSICAL_ADDRESS Address)
{
    Mapped = Address.QuadPart;
    return Address.QuadPart == LEGACY || Address.QuadPart == EXTENDED ? &Dsdt : NULL;
}

#define HALP_ACPI_HEADER_PAGES 2
#define HalpAcpiMapTable(LoaderBlock, Address, Pages) Map(Address)
#define HalpAcpiUnmapTable(LoaderBlock, Header, Pages) ((void)0)
#define HalpAcpiAvailableForTable(LoaderBlock, Address) MAXULONG
#define HalpAcpiTableWithinRange(LoaderBlock, Header, Available) TRUE
#define HalpAcpiRemapTable(LoaderBlock, Address, Header, PageCount) (*(PageCount) = 1, (Header))
#define HalpAcpiValidateTable(Header, Available) HalpAcpiAccepted
#define DPRINT1(...) ((void)0)
#define DPRINT(...) ((void)0)

#include "short-fadt.h"

/* A table of the given length; everything behind it belongs to somebody else */
static void Find(ULONG Length, ULONGLONG Address, ULONGLONG Expected)
{
    PFN_COUNT Pages;
    PDESCRIPTION_HEADER Table;

    RtlFillMemory(&Firmware, sizeof(Firmware), GARBAGE);
    RtlZeroMemory(&Firmware, Length);
    Firmware.Fixed.Header.Signature = FADT_SIGNATURE;
    Firmware.Fixed.Header.Length = Length;
    Firmware.Fixed.dsdt = LEGACY;
    if (Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, x_dsdt))
        Firmware.Fixed.x_dsdt.QuadPart = Address;
    Mapped = 0;
    Table = HalpAcpiGetTableFromBios(NULL, DSDT_SIGNATURE, &Pages);
    CHECK(Mapped == Expected);
    CHECK(Table == &Dsdt);
}

int main(void)
{
    ULONG Length;

    Dsdt.Signature = DSDT_SIGNATURE;
    Dsdt.Length = sizeof(Dsdt);
    /* ACPI 1.0 ends at the flags, 116 bytes; every length up to the last byte of the field is too short for it */
    CHECK(RTL_SIZEOF_THROUGH_FIELD(FADT, flags) == 116);
    for (Length = 116; Length < RTL_SIZEOF_THROUGH_FIELD(FADT, x_dsdt); Length++)
        Find(Length, 0, LEGACY);
    Find(RTL_SIZEOF_THROUGH_FIELD(FADT, x_dsdt), EXTENDED, EXTENDED);
    Find(sizeof(FADT), EXTENDED, EXTENDED);
    Find(sizeof(FADT), 0, LEGACY);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
