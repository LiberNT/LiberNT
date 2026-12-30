/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IDs and texts of a channel device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

#define CHANNEL_INTERNAL_ID     L"Internal_IDE_Channel"
#define CHANNEL_COMPATIBLE_ID   L"*PNP0600"
#define MAX_CHANNEL_TEXT        64

/* Drivers of a channel are installed by these names, all other controllers have the number in their ID */
PCIIDEX_PAGED_DATA static const struct
{
    USHORT VendorID;
    WCHAR Name[8];
} VendorNames[] =
{
    { 0x0E11, L"Compaq" },
    { 0x1039, L"SiS" },
    { 0x1095, L"CMD" },
    { 0x10AD, L"WinBond" },
    { 0x10B9, L"ALi" },
    { 0x8086, L"Intel" },
};

PCIIDEX_PAGED_DATA static const struct
{
    USHORT DeviceID;
    WCHAR Name[8];
} IntelNames[] =
{
    { 0x1230, L"PIIX" },
    { 0x7010, L"PIIX3" },
    { 0x7111, L"PIIX4" },
};

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXReturnText(
    _Inout_ PIRP Irp,
    _In_reads_bytes_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    PWCHAR Buffer;

    PAGED_CODE();

    Buffer = ExAllocatePoolUninitialized(PagedPool, Length, TAG_PCIIDEX);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Buffer, Text, Length);
    Irp->IoStatus.Information = (ULONG_PTR)Buffer;

    return STATUS_SUCCESS;
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXReturnNumber(
    _Inout_ PIRP Irp,
    _In_ PCWSTR Format,
    _In_ ULONG Number)
{
    WCHAR Text[MAX_CHANNEL_TEXT];
    NTSTATUS Status;

    PAGED_CODE();

    Status = RtlStringCbPrintfW(Text, sizeof(Text), Format, Number);
    if (!NT_SUCCESS(Status))
        return Status;

    return PciIdeXReturnText(Irp, Text, (wcslen(Text) + 1) * sizeof(WCHAR));
}

/* Names the channel after the chip, such as Intel-PIIX4 or 1106-0571 */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXBuildChipId(
    _In_ PATA_CONTROLLER Controller,
    _Out_writes_bytes_(Length) PWCHAR Text,
    _In_ SIZE_T Length)
{
    WCHAR VendorNumber[5], DeviceNumber[5];
    PCWSTR Vendor = VendorNumber, Device = DeviceNumber;
    ULONG i;

    PAGED_CODE();

    RtlStringCbPrintfW(VendorNumber, sizeof(VendorNumber), L"%04x", Controller->Pci.VendorID);
    RtlStringCbPrintfW(DeviceNumber, sizeof(DeviceNumber), L"%04x", Controller->Pci.DeviceID);

    for (i = 0; i < RTL_NUMBER_OF(VendorNames); ++i)
    {
        if (VendorNames[i].VendorID == Controller->Pci.VendorID)
            Vendor = VendorNames[i].Name;
    }

    for (i = 0; i < RTL_NUMBER_OF(IntelNames) && Controller->Pci.VendorID == PCI_VEN_INTEL; ++i)
    {
        if (IntelNames[i].DeviceID == Controller->Pci.DeviceID)
            Device = IntelNames[i].Name;
    }

    return RtlStringCbPrintfW(Text, Length, L"%ls-%ls", Vendor, Device);
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryHardwareIds(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    static const WCHAR GenericIds[] = CHANNEL_INTERNAL_ID L"\0" CHANNEL_COMPATIBLE_ID L"\0";
    PATA_CONTROLLER Controller = &((PFDO_DEVICE_EXTENSION)PdoExt->Common.FdoExt)->Controller;
    WCHAR Ids[MAX_CHANNEL_TEXT];
    SIZE_T Count = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (!(Controller->Flags & CTRL_FLAG_NON_PNP))
    {
        Status = PciIdeXBuildChipId(Controller, Ids, sizeof(Ids) - sizeof(GenericIds));
        if (!NT_SUCCESS(Status))
            return Status;

        Count = wcslen(Ids) + 1;
    }

    RtlCopyMemory(&Ids[Count], GenericIds, sizeof(GenericIds));
    return PciIdeXReturnText(Irp, Ids, Count * sizeof(WCHAR) + sizeof(GenericIds));
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelId(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    static const WCHAR DeviceId[] = L"PCIIDE\\IDEChannel";
    static const WCHAR CompatibleIds[] = CHANNEL_COMPATIBLE_ID L"\0";
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);

    PAGED_CODE();

    switch (IoStack->Parameters.QueryId.IdType)
    {
        case BusQueryDeviceID:
            return PciIdeXReturnText(Irp, DeviceId, sizeof(DeviceId));

        case BusQueryHardwareIDs:
            return PciIdeXQueryHardwareIds(PdoExt, Irp);

        case BusQueryCompatibleIDs:
            return PciIdeXReturnText(Irp, CompatibleIds, sizeof(CompatibleIds));

        case BusQueryInstanceID:
            return PciIdeXReturnNumber(Irp, L"%lu", PdoExt->Channel);

        default:
            return Irp->IoStatus.Status;
    }
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelText(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);

    PAGED_CODE();

    switch (IoStack->Parameters.QueryDeviceText.DeviceTextType)
    {
        case DeviceTextDescription:
            return PciIdeXReturnNumber(Irp, L"ATA Channel %lu", PdoExt->Channel);

        case DeviceTextLocationInformation:
            return PciIdeXReturnNumber(Irp, L"Channel %lu", PdoExt->Channel);

        default:
            return Irp->IoStatus.Status;
    }
}
