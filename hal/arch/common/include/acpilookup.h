/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Match optional HAL identifiers against ACPI description fields
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static
BOOLEAN
HalpAcpiMatchesIds(
    _In_ const DESCRIPTION_HEADER *Header,
    _In_opt_ PCSTR OemId,
    _In_opt_ PCSTR OemTableId)
{
    ASSERT(Header != NULL);
    C_ASSERT(sizeof(Header->OEMID) == 6);
    C_ASSERT(sizeof(Header->OEMTableID) == 8);
    return (!OemId || !strncmp((PCSTR)Header->OEMID, OemId, sizeof(Header->OEMID))) &&
           (!OemTableId || !strncmp((PCSTR)Header->OEMTableID, OemTableId, sizeof(Header->OEMTableID)));
}

static
PDESCRIPTION_HEADER
HalpFindTable(
    _In_ ULONG Signature,
    _In_opt_ PCSTR OemId,
    _In_opt_ PCSTR OemTableId)
{
    PLIST_ENTRY Head = &HalpAcpiTableCacheList, Link;

    ASSERT(Head->Flink != NULL);
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PACPI_CACHED_TABLE Entry = CONTAINING_RECORD(Link, ACPI_CACHED_TABLE, Links);

        if (Entry->Header.Signature == Signature && HalpAcpiMatchesIds(&Entry->Header, OemId, OemTableId))
            return &Entry->Header;
    }
    return NULL;
}
