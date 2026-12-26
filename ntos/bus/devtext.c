/*
 * PROJECT:     LiberNT PCI Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Description and location of a PCI function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

#define PCI_TEXT_LOCATION 65536UL
#define PCI_TEXT_OTHER_DEVICE 65538UL

#define PCI_TEXT_SERVICE L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\pci"
#define PCI_TEXT_NUMBERS 44

static BOOLEAN
LbpClassNamed(UCHAR Base, UCHAR Sub)
{
    static const UCHAR Last[] = {1, 7, 5, 2, 2, 1, 10, 5, 5, 4, 0, 2, 9, 1, 0, 4, 0, 1};

    if (Base >= RTL_NUMBER_OF(Last))
        return FALSE;
    if (Sub <= Last[Base])
        return Base != 0x0f || Sub != 0;
    if (Sub == 0x80)
        return (Base >= 1 && Base <= 10) || Base == 0x0d || Base >= 0x10;
    switch (Base)
    {
        case 0x0b:
            return Sub == 0x10 || Sub == 0x20 || Sub == 0x40;
        case 0x0d:
            return (Sub >= 0x10 && Sub <= 0x12) || Sub == 0x20 || Sub == 0x21;
        case 0x10:
            return Sub == 0x10;
        case 0x11:
            return Sub == 0x10 || Sub == 0x20;
        default:
            return FALSE;
    }
}

NTSTATUS
LbpQueryText(PBUS_DEVICE Device, DEVICE_TEXT_TYPE Type, PULONG_PTR Information)
{
    PPCI_COMMON_CONFIG Config;
    NTSTATUS Status;
    const SIZE_T Size = sizeof(PCI_TEXT_SERVICE) + PCI_TEXT_NUMBERS * sizeof(WCHAR);
    PWSTR Text;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device != NULL);
    ASSERT(!Device->Fdo);
    ASSERT(Information != NULL);
    if (!Device->Pci || (Type != DeviceTextDescription && Type != DeviceTextLocationInformation))
        return STATUS_NOT_SUPPORTED;
    Config = &Device->PciConfig;
    Text = ExAllocatePoolWithTag(PagedPool, Size, BUS_TAG);
    if (!Text)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Type == DeviceTextDescription)
        Status = RtlStringCbPrintfW(Text, Size, PCI_TEXT_SERVICE L",%lu",
                                    LbpClassNamed(Config->BaseClass, Config->SubClass) ?
                                        ((ULONG)Config->BaseClass << 8) | Config->SubClass : PCI_TEXT_OTHER_DEVICE);
    else
        Status = RtlStringCbPrintfW(Text, Size, PCI_TEXT_SERVICE L",%lu,%lu,%lu,%lu", PCI_TEXT_LOCATION,
                                    Device->BusNumber, (ULONG)Device->SlotNumber.u.bits.DeviceNumber,
                                    (ULONG)Device->SlotNumber.u.bits.FunctionNumber);
    ASSERT(NT_SUCCESS(Status));
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Text, BUS_TAG);
        return Status;
    }
    *Information = (ULONG_PTR)Text;
    return STATUS_SUCCESS;
}
