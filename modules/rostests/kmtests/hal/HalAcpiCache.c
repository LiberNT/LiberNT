/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Query the HAL's cached ACPI descriptions after boot
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <libernt/drivers/acpi/acpi.h>

static
VOID
CheckTable(
    _In_ ULONG Signature,
    _In_ BOOLEAN Required)
{
    PDESCRIPTION_HEADER Table, Match;
    CHAR Oem[7], Id[9];
    SIZE_T Size;

    Table = HalGetCachedAcpiTable(Signature, NULL, NULL);
    if (!Table)
    {
        ok(!Required, "Missing %.4s\n", (PCSTR)&Signature);
        return;
    }
    ok(Table->Signature == Signature, "Expected %.4s, got %.4s\n", (PCSTR)&Signature, (PCSTR)&Table->Signature);
    ok(Table->Length >= sizeof(*Table), "Short %.4s, %lu bytes\n", (PCSTR)&Signature, Table->Length);
    if (Table->Length < sizeof(*Table))
        return;

    Size = sizeof(Table->OEMID);
    RtlCopyMemory(Oem, Table->OEMID, Size);
    while (Size && (Oem[Size - 1] == ' ' || !Oem[Size - 1]))
        --Size;
    Oem[Size] = 0;
    Size = sizeof(Table->OEMTableID);
    RtlCopyMemory(Id, Table->OEMTableID, Size);
    while (Size && (Id[Size - 1] == ' ' || !Id[Size - 1]))
        --Size;
    Id[Size] = 0;
    Match = HalGetCachedAcpiTable(Signature, Oem, Id);
    ok_eq_pointer(Match, Table);
    Oem[0] = Oem[0] == 'A' ? 'B' : 'A';
    Match = HalGetCachedAcpiTable(Signature, Oem, Id);
    ok_eq_pointer(Match, NULL);
    Match = HalGetCachedAcpiTable(Signature, NULL, NULL);
    ok_eq_pointer(Match, Table);
    trace("Cached %.4s, %lu bytes\n", (PCSTR)&Signature, Table->Length);
}

START_TEST(HalAcpiCache)
{
    if (skip(HalGetCachedAcpiTable != NULL, "No ACPI table lookup on this HAL\n"))
        return;
    CheckTable(FADT_SIGNATURE, TRUE);
    CheckTable(APIC_SIGNATURE, TRUE);
    CheckTable(MCFG_SIGNATURE, FALSE);
    CheckTable(DSDT_SIGNATURE, FALSE);
}
