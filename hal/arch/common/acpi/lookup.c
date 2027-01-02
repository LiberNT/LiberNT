/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Complete the firmware cache and select ACPI descriptions by identifier
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>
#include <acpifault.h>
#include "cache.h"
#include <acpilookup.h>
#include <debug.h>

CODE_SEG("INIT")
static
VOID
HalpCacheFirmwareTable(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PHYSICAL_ADDRESS Address,
    _In_ ULONG Expected)
{
    DESCRIPTION_HEADER Description;
    PDESCRIPTION_HEADER Header;
    PACPI_CACHED_TABLE Copy;
    ULONG Length, Available, Signature;
    SIZE_T Size;
    HALP_ACPI_VERDICT Verdict;

    ASSERT(LoaderBlock != NULL);
    ASSERT(HalpAcpiTableCacheLock.Owner == KeGetCurrentThread());
    ASSERT(Expected == DSDT_SIGNATURE || Expected == 0);
    if (!Address.QuadPart)
        return;
    Available = HalpAcpiFirmwareRangeLength(LoaderBlock, Address);
    if (Available < sizeof(*Header))
        return;

    Header = MmMapIoSpace(Address, sizeof(*Header), MmCached);
    if (!Header)
        return;
    RtlCopyMemory(&Description, Header, sizeof(Description));
    MmUnmapIoSpace(Header, sizeof(*Header));
    Length = Description.Length;
    Signature = Description.Signature;
    if (Expected ? Signature != Expected : Signature == DSDT_SIGNATURE)
        return;
    Size = FIELD_OFFSET(ACPI_CACHED_TABLE, Header) + (SIZE_T)Length;
    if (Length < sizeof(*Header) || Length > Available || Size < Length)
    {
        HalpAcpiRecordFault(Signature, HalpAcpiFaultBadLength, 0, 0, Length, Available);
        return;
    }

    if (HalpFindTable(Signature, (PCSTR)Description.OEMID, (PCSTR)Description.OEMTableID))
        return;

    Header = MmMapIoSpace(Address, Length, MmCached);
    if (!Header)
        return;
    Copy = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_HAL);
    if (Copy)
        RtlCopyMemory(&Copy->Header, Header, Length);
    MmUnmapIoSpace(Header, Length);
    if (!Copy)
        return;
    Verdict = HalpAcpiValidateTable(&Copy->Header, Length);
    if (!RtlEqualMemory(&Copy->Header, &Description, sizeof(Description)) ||
        (Verdict != HalpAcpiAccepted && Verdict != HalpAcpiBadChecksum))
    {
        ExFreePoolWithTag(Copy, TAG_HAL);
        return;
    }
    HalpAcpiCacheTable(&Copy->Header);
}

CODE_SEG("INIT")
VOID
NTAPI
HalpAcpiCompleteTableCache(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PDESCRIPTION_HEADER Root;
    PFADT Fixed;
    ULONG Width, Offset = sizeof(*Root);

    ASSERT(LoaderBlock != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ExAcquireFastMutex(&HalpAcpiTableCacheLock);
    ASSERT(HalpAcpiTableCacheLock.Owner == KeGetCurrentThread());
    Fixed = (PFADT)HalpAcpiGetCachedTable(FADT_SIGNATURE);
    if (Fixed && Fixed->Header.Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, dsdt) && !HalpAcpiGetCachedTable(DSDT_SIGNATURE))
    {
        PHYSICAL_ADDRESS Extended = {0};

        if (Fixed->Header.Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, x_dsdt))
            Extended = Fixed->x_dsdt;
        HalpCacheFirmwareTable(LoaderBlock, HalpAcpiSelectFadtPointer(Fixed->dsdt, Extended), DSDT_SIGNATURE);
    }

    Root = HalpAcpiGetCachedTable(XSDT_SIGNATURE);
    if (!Root)
        Root = HalpAcpiGetCachedTable(RSDT_SIGNATURE);
    if (Root && Root->Length >= Offset)
    {
        Width = Root->Signature == XSDT_SIGNATURE ? sizeof(ULONGLONG) : sizeof(ULONG);
        while (Root->Length - Offset >= Width)
        {
            PHYSICAL_ADDRESS Address = {0};

            RtlCopyMemory(&Address, (PUCHAR)Root + Offset, Width);
            HalpCacheFirmwareTable(LoaderBlock, Address, 0);
            Offset += Width;
        }
    }
    ExReleaseFastMutex(&HalpAcpiTableCacheLock);
}

PVOID
NTAPI
HaliGetCachedAcpiTable(
    _In_ ULONG Signature,
    _In_opt_ PCSTR OemId,
    _In_opt_ PCSTR OemTableId)
{
    PDESCRIPTION_HEADER Table;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ExAcquireFastMutex(&HalpAcpiTableCacheLock);
    ASSERT(HalpAcpiTableCacheLock.Owner == KeGetCurrentThread());
    Table = HalpAcpiGetTable(NULL, Signature);
    if (Table && !HalpAcpiMatchesIds(Table, OemId, OemTableId))
        Table = HalpFindTable(Signature, OemId, OemTableId);
    ExReleaseFastMutex(&HalpAcpiTableCacheLock);
    return Table;
}

BOOLEAN
NTAPI
HalpAcpiFirmwareDescribesDevices(VOID)
{
    PDESCRIPTION_HEADER Fixed = HalAcpiGetTable(NULL, FADT_SIGNATURE);

    return Fixed && !HalpAcpiMatchesIds(Fixed, "LBRNT ", "DTPLATFM");
}
