/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The address ranges of a PCI function: which it has, where they may lie and where they are put
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

#define PCI_DECODES (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE)

/* A private descriptor after a range says which base address register it belongs to */
#define PRIVATE_RANGE 1

static USHORT
LbpRangeFlags(const BUS_RANGE *Range)
{
    if (Range->Port)
        return CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_BAR;
    return CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_BAR | (Range->Prefetchable ? CM_RESOURCE_MEMORY_PREFETCHABLE : 0);
}

/* The ranges that have a place lead the list of the function, its windows and its interrupt line follow */
NTSTATUS
LbpListRanges(PBUS_DEVICE Device)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Device->Resources->List->PartialResourceList;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Listed[PCI_TYPE0_ADDRESSES];
    ULONG Old = 0, Count = 0, I;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->RangeCount <= RTL_NUMBER_OF(Device->Ranges));
    RtlZeroMemory(Listed, sizeof(Listed));
    for (I = 0; I < Device->RangeCount; ++I)
    {
        const BUS_RANGE *Range = &Device->Ranges[I];

        if (!Range->Start)
            continue;
        Listed[Count].ShareDisposition = CmResourceShareDeviceExclusive;
        Listed[Count].Flags = LbpRangeFlags(Range);
        /* A range of 4 GB or more becomes CmResourceTypeMemoryLarge */
        Status = RtlCmEncodeMemIoResource(&Listed[Count++], Range->Port ? CmResourceTypePort : CmResourceTypeMemory, Range->Length, Range->Start);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    while (Old < List->Count && LbpIsRange(List->PartialDescriptors[Old].Type, List->PartialDescriptors[Old].Flags))
        ++Old;
    RtlMoveMemory(&List->PartialDescriptors[Count], &List->PartialDescriptors[Old], (List->Count - Old) * sizeof(*Listed));
    RtlCopyMemory(List->PartialDescriptors, Listed, Count * sizeof(*Listed));
    List->Count = List->Count - Old + Count;
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpOfferRange(PIO_RESOURCE_DESCRIPTOR Request, const BUS_RANGE *Range, UCHAR Option, ULONGLONG Alignment, ULONGLONG First, ULONGLONG Last)
{
    Request->Option = Option;
    Request->ShareDisposition = CmResourceShareDeviceExclusive;
    Request->Flags = LbpRangeFlags(Range);
    return RtlIoEncodeMemIoResource(Request, Range->Port ? CmResourceTypePort : CmResourceTypeMemory, Range->Length, Alignment, First, Last);
}

/* What a function asks for: the place the firmware gave each range, or any other. Count is what was written; Requests has room for LBP_RANGE_REQUESTS each */
NTSTATUS
LbpOfferRanges(PBUS_DEVICE Device, PIO_RESOURCE_DESCRIPTOR Requests, PULONG Count)
{
    BOOLEAN Fixed = LbpDebuggerPath(Device), Memory = FALSE;
    PIO_RESOURCE_DESCRIPTOR Request = Requests;
    NTSTATUS Status;
    ULONG I;

    ASSERT(Device->Pci && !Device->Fdo);
    for (I = 0; I < Device->RangeCount; ++I)
        Memory |= !Device->Ranges[I].Port;
    for (I = 0; I < Device->RangeCount; ++I)
    {
        const BUS_RANGE *Range = &Device->Ranges[I];

        ASSERT(Range->Length && !(Range->Length & (Range->Length - 1)));
        if (Range->Home)
        {
            Status = LbpOfferRange(Request++, Range, IO_RESOURCE_PREFERRED, Range->Length > MAXULONG ? Range->Length : 1, Range->Home,
                                   Range->Home + Range->Length - 1);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (!Range->Home || !Fixed)
        {
            Status = LbpOfferRange(Request++, Range, Range->Home ? IO_RESOURCE_ALTERNATIVE : IO_RESOURCE_PREFERRED, Range->Length, 0,
                                   Range->Wide ? MAXULONGLONG : MAXULONG);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        /* FIXME: a bridge that forwards no ports is not opened for the function, which then has to do without */
        if (Range->Port && !Range->Home && Memory)
        {
            Request->Option = IO_RESOURCE_ALTERNATIVE;
            Request++->Type = CmResourceTypeNull;
        }
        Request->Type = CmResourceTypeDevicePrivate;
        Request->ShareDisposition = CmResourceShareDeviceExclusive;
        Request->u.DevicePrivate.Data[0] = PRIVATE_RANGE;
        Request++->u.DevicePrivate.Data[1] = Range->Index;
    }
    *Count = (ULONG)(Request - Requests);
    ASSERT(*Count <= Device->RangeCount * LBP_RANGE_REQUESTS);
    return STATUS_SUCCESS;
}

static BOOLEAN
LbpWriteRange(PBUS_DEVICE Device, const ULONG *Values, ULONG Offset, ULONG Size)
{
    ULONG Read[2] = {0};

    return LbpConfig(Device, Offset, (PVOID)Values, sizeof(ULONG), TRUE) &&
           (Size == sizeof(ULONG) || LbpConfig(Device, Offset + sizeof(ULONG), (PVOID)&Values[1], sizeof(ULONG), TRUE)) &&
           LbpConfig(Device, Offset, Read, Size, FALSE) && RtlEqualMemory(Read, Values, Size);
}

static NTSTATUS
LbpMoveRange(PBUS_DEVICE Device, PBUS_RANGE Range, ULONGLONG Start)
{
    PULONG Registers = &Device->PciConfig.u.type0.BaseAddresses[Range->Index];
    ULONG Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) + Range->Index * sizeof(ULONG);
    ULONG Kind = Registers[0] & ~(Range->Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
    ULONG Size = Range->Wide ? 2 * sizeof(ULONG) : sizeof(ULONG);
    ULONG Values[2] = {(ULONG)Start | Kind, (ULONG)(Start >> 32)};

    C_ASSERT(FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.BaseAddresses));
    if (!LbpWriteRange(Device, Values, Offset, Size))
    {
        DPRINT1("PCI: %02lx:%02x.%u does not take range %u to 0x%I64x\n", Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber,
                Device->SlotNumber.u.bits.FunctionNumber, Range->Index, Start);
        (void)LbpWriteRange(Device, Registers, Offset, Size);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    RtlCopyMemory(Registers, Values, Size);
    Range->Start = Start;
    return STATUS_SUCCESS;
}

static PBUS_RANGE
LbpFindRange(PBUS_DEVICE Device, ULONG Index)
{
    ULONG I;

    for (I = 0; I < Device->RangeCount; ++I)
        if (Device->Ranges[I].Index == Index)
            return &Device->Ranges[I];
    return NULL;
}

/* Puts the ranges where the PnP manager wants them. A range moves while the function decodes nothing: Command is what it has afterwards */
NTSTATUS
LbpPlaceRanges(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PUSHORT Command)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Resources->List->PartialResourceList;
    BOOLEAN Moved = FALSE;
    NTSTATUS Status;
    ULONG I;

    PAGED_CODE();
    for (I = 0; I + 1 < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Place = &List->PartialDescriptors[I], Private = Place + 1;
        USHORT Quiet = *Command & ~PCI_DECODES;
        ULONGLONG Start, Length;
        PBUS_RANGE Range;

        if (Private->Type != CmResourceTypeDevicePrivate || Private->u.DevicePrivate.Data[0] != PRIVATE_RANGE ||
            Place->Type == CmResourceTypeNull)
            continue;
        Range = LbpFindRange(Device, Private->u.DevicePrivate.Data[1]);
        if (!Range || !LbpIsRange(Place->Type, Place->Flags) || Range->Port != (Place->Type == CmResourceTypePort))
            return STATUS_INVALID_PARAMETER;
        Length = RtlCmDecodeMemIoResource(Place, &Start);
        if (Length != Range->Length || !Start || (Start & (Length - 1)) || (!Range->Wide && Start > MAXULONG))
            return STATUS_INVALID_PARAMETER;
        if (Start == Range->Start)
            continue;
        ASSERT(!LbpDebuggerPath(Device));
        if (*Command != Quiet)
        {
            if (!LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Quiet, sizeof(Quiet), TRUE))
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            *Command = Quiet;
        }
        Status = LbpMoveRange(Device, Range, Start);
        if (!NT_SUCCESS(Status))
            return Status;
        Moved = TRUE;
    }
    return Moved ? LbpListRanges(Device) : STATUS_SUCCESS;
}
