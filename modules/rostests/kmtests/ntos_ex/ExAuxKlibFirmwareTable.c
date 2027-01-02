/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AuxKlib hands drivers the ACPI tables the firmware published
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <aux_klib.h>
#include <libernt/drivers/acpi/acpi.h>

#define TEST_PROVIDER_ACPI  0x41435049
#define TEST_TABLE_FADT     0x50434146

static
VOID
CheckDescription(
    _In_ ULONG Signature,
    _In_ ULONG Count)
{
    PDESCRIPTION_HEADER Table, Cached;
    ULONG Length = 0, Needed = 0;
    NTSTATUS Status;

    Status = AuxKlibGetSystemFirmwareTable(TEST_PROVIDER_ACPI, Signature, NULL, 0, &Length);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok(Length >= sizeof(*Table), "%.4s size %lu\n", (PCSTR)&Signature, Length);
    if (Length < sizeof(*Table))
        return;

    Table = ExAllocatePoolZero(PagedPool, Length, 'tfAT');
    ok(Table != NULL, "No memory for %.4s\n", (PCSTR)&Signature);
    if (!Table)
        return;

    Status = AuxKlibGetSystemFirmwareTable(TEST_PROVIDER_ACPI, Signature, Table, Length, &Needed);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Needed, Length);
    ok_eq_hex(Table->Signature, Signature);
    ok_eq_ulong(Table->Length, Length);
    if (Signature == SSDT_SIGNATURE && RtlEqualMemory(Table->OEMTableID, "HALCACHE", sizeof(Table->OEMTableID)))
        ok(Count >= 3, "Only %lu SSDTs enumerated\n", Count);
    if (HalGetCachedAcpiTable)
    {
        Cached = HalGetCachedAcpiTable(Signature, NULL, NULL);
        ok(Cached && Cached->Length == Length && RtlEqualMemory(Cached, Table, Length),
           "%.4s does not match the first cached table\n", (PCSTR)&Signature);
    }
    ExFreePoolWithTag(Table, 'tfAT');
}

START_TEST(ExAuxKlibFirmwareTable)
{
    PULONG Tables;
    PUCHAR Fadt;
    ULONG Length = 0, Needed = 0, Index;
    BOOLEAN Listed = FALSE;
    ULONG DsdtCount = 0, RootCount = 0, SsdtCount = 0;
    NTSTATUS Status;

    Status = AuxKlibInitialize();
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = AuxKlibGetSystemFirmwareTable(TEST_PROVIDER_ACPI, TEST_TABLE_FADT, NULL, 0, &Length);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok(Length >= 116, "The FADT is %lu bytes\n", Length);
    if (Length < 116)
        return;

    Fadt = ExAllocatePoolZero(PagedPool, Length, 'tfAT');
    ok(Fadt != NULL, "No memory for the FADT\n");
    if (Fadt == NULL)
        return;

    Status = AuxKlibGetSystemFirmwareTable(TEST_PROVIDER_ACPI, TEST_TABLE_FADT, Fadt, Length, &Needed);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Needed, Length);
    ok(RtlEqualMemory(Fadt, "FACP", 4), "The table returned is not the FADT\n");
    ok_eq_ulong(*(PULONG)(Fadt + 4), Length);
    ExFreePoolWithTag(Fadt, 'tfAT');

    Status = AuxKlibGetSystemFirmwareTable(TEST_PROVIDER_ACPI, 0x58585858, NULL, 0, &Needed);
    ok(!NT_SUCCESS(Status) && (Status != STATUS_BUFFER_TOO_SMALL), "A missing table answered 0x%08lx\n", Status);

    Status = AuxKlibEnumerateSystemFirmwareTables(TEST_PROVIDER_ACPI, NULL, 0, &Length);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok((Length != 0) && ((Length % sizeof(ULONG)) == 0), "The ACPI table list is %lu bytes\n", Length);
    if ((Length == 0) || ((Length % sizeof(ULONG)) != 0))
        return;

    Tables = ExAllocatePoolZero(PagedPool, Length, 'tfAT');
    ok(Tables != NULL, "No memory for the table list\n");
    if (Tables == NULL)
        return;

    Status = AuxKlibEnumerateSystemFirmwareTables(TEST_PROVIDER_ACPI, Tables, Length, &Needed);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Needed, Length);
    for (Index = 0; NT_SUCCESS(Status) && Index < min(Needed, Length) / sizeof(ULONG); Index++)
    {
        if (Tables[Index] == TEST_TABLE_FADT)
            Listed = TRUE;
        if (Tables[Index] == DSDT_SIGNATURE)
            ++DsdtCount;
        if (Tables[Index] == RSDT_SIGNATURE || Tables[Index] == XSDT_SIGNATURE)
            ++RootCount;
        if (Tables[Index] == SSDT_SIGNATURE)
            ++SsdtCount;
    }
    ok(Listed, "The FADT is not in the ACPI table list\n");
    ExFreePoolWithTag(Tables, 'tfAT');
    ok_eq_ulong(DsdtCount, 0);
    ok_eq_ulong(RootCount, 0);
    CheckDescription(DSDT_SIGNATURE, DsdtCount);
    if (SsdtCount)
        CheckDescription(SSDT_SIGNATURE, SsdtCount);
}
