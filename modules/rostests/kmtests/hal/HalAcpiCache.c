/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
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
    CHAR Oem[sizeof(Table->OEMID) + 2] = {0};
    CHAR Id[sizeof(Table->OEMTableID) + 2] = {0};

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

    RtlCopyMemory(Oem, Table->OEMID, sizeof(Table->OEMID));
    RtlCopyMemory(Id, Table->OEMTableID, sizeof(Table->OEMTableID));
    Match = HalGetCachedAcpiTable(Signature, Oem, Id);
    ok_eq_pointer(Match, Table);
    Match = HalGetCachedAcpiTable(Signature, Oem, NULL);
    ok_eq_pointer(Match, Table);
    Match = HalGetCachedAcpiTable(Signature, NULL, Id);
    ok_eq_pointer(Match, Table);
    Oem[sizeof(Table->OEMID)] = 'X';
    Match = HalGetCachedAcpiTable(Signature, Oem, NULL);
    ok_eq_pointer(Match, Table);
    Id[sizeof(Table->OEMTableID)] = 'Y';
    Match = HalGetCachedAcpiTable(Signature, NULL, Id);
    ok_eq_pointer(Match, Table);
    Match = HalGetCachedAcpiTable(Signature, Oem, Id);
    ok_eq_pointer(Match, Table);
    if (Oem[sizeof(Table->OEMID) - 1] == ' ')
    {
        Oem[sizeof(Table->OEMID) - 1] = 0;
        Match = HalGetCachedAcpiTable(Signature, Oem, NULL);
        ok(Match != Table, "%.4s accepted a shortened OEM ID\n", (PCSTR)&Signature);
        Oem[sizeof(Table->OEMID) - 1] = ' ';
    }
    if (Id[sizeof(Table->OEMTableID) - 1] == ' ')
    {
        Id[sizeof(Table->OEMTableID) - 1] = 0;
        Match = HalGetCachedAcpiTable(Signature, NULL, Id);
        ok(Match != Table, "%.4s accepted a shortened table ID\n", (PCSTR)&Signature);
        Id[sizeof(Table->OEMTableID) - 1] = ' ';
    }
    Oem[0] = Oem[0] == 'A' ? 'B' : 'A';
    Match = HalGetCachedAcpiTable(Signature, Oem, Id);
    ok_eq_pointer(Match, NULL);
    Match = HalGetCachedAcpiTable(Signature, NULL, NULL);
    ok_eq_pointer(Match, Table);
    Id[0] = Id[0] == 'A' ? 'B' : 'A';
    Match = HalGetCachedAcpiTable(Signature, NULL, Id);
    ok_eq_pointer(Match, NULL);
}

static
VOID
CheckSecondaryTables(VOID)
{
    PDESCRIPTION_HEADER First, Second, Third;

    First = HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, NULL);
    if (skip(First && RtlEqualMemory(First->OEMTableID, "HALCACHE", sizeof(First->OEMTableID)),
             "Load HalAcpiCache, IoAcpiBlocking and IoAcpiResources in that order\n"))
        return;

    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, "LBRNT1", "HALCACHE"), First);
    Second = HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "BLOCKING");
    ok(Second && Second != First && Second->Signature == SSDT_SIGNATURE &&
       RtlEqualMemory(Second->OEMTableID, "BLOCKING", sizeof(Second->OEMTableID)), "Second SSDT %p\n", Second);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, "LBRNT0", NULL), Second);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, "LBRNT0X", "BLOCKINGY"), Second);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, "LBRNT1", "BLOCKING"), NULL);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "blocking"), NULL);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "BLOCKIN"), NULL);
    Third = HalGetCachedAcpiTable(SSDT_SIGNATURE, "LBRNT0", "RESLIST");
    ok(Third && Third != First && Third != Second && Third->Signature == SSDT_SIGNATURE &&
       RtlEqualMemory(Third->OEMTableID, "RESLIST", sizeof(Third->OEMTableID)), "Third SSDT %p\n", Third);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "RESLIST "), NULL);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "RESLIST"), Third);
    ok_eq_pointer(HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, NULL), First);

    First = HalGetCachedAcpiTable('1MEO', NULL, NULL);
    if (First && RtlEqualMemory(First->OEMTableID, "HANDLED", sizeof(First->OEMTableID)) &&
        HalGetCachedAcpiTable(SSDT_SIGNATURE, NULL, "FAULT19"))
    {
        Second = HalGetCachedAcpiTable('1MEO', "LBRNT0", "FAULT20");
        ok(Second && Second != First && Second->Signature == '1MEO' &&
           RtlEqualMemory(Second->OEMTableID, "FAULT20", sizeof(Second->OEMTableID)), "Second OEM1 %p\n", Second);
        ok_eq_pointer(HalGetCachedAcpiTable('1MEO', NULL, NULL), First);
    }
}

START_TEST(HalAcpiCache)
{
    if (skip(HalGetCachedAcpiTable != NULL, "No ACPI table lookup on this HAL\n"))
        return;
    CheckTable(FADT_SIGNATURE, TRUE);
    CheckTable(APIC_SIGNATURE, TRUE);
    CheckTable(MCFG_SIGNATURE, FALSE);
    CheckTable(DSDT_SIGNATURE, TRUE);
    CheckSecondaryTables();
}
