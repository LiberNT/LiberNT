/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The address ranges of a PCI function: which it has, where they may lie and where they are put
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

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

static BOOLEAN
LbpOmitPorts(PBUS_DEVICE Device)
{
    PBUS_DEVICE Bridge = Device->Bridge;
    PCM_PARTIAL_RESOURCE_LIST List;
    BOOLEAN Memory = FALSE, Port = FALSE;
    ULONG I;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Bridge != NULL);
    ASSERT(Bridge->Lock.OwnerThread == KeGetCurrentThread());
    if (!Bridge->Started || !Bridge->Resources || (Device->PciConfig.Command & PCI_ENABLE_IO_SPACE))
        return FALSE;
    for (I = 0; I < Device->RangeCount; ++I)
    {
        const BUS_RANGE *Range = &Device->Ranges[I];

        if (!Range->Port)
            Memory = TRUE;
        else if (Range->Home || Range->Start)
            return FALSE;
        else
            Port = TRUE;
    }
    if (!Port || !Memory)
        return FALSE;
    ASSERT(Bridge->Resources->Count == 1);
    List = &Bridge->Resources->List->PartialResourceList;
    for (I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];

        if (Item->Type == CmResourceTypePort && LbpIsWindow(Item->Type, Item->Flags))
            return FALSE;
    }
    return TRUE;
}

/* What a function asks for: the place the firmware gave each range, or any other. Count is what was written; Requests has room for LBP_RANGE_REQUESTS each */
NTSTATUS
LbpOfferRanges(PBUS_DEVICE Device, PIO_RESOURCE_DESCRIPTOR Requests, PULONG Count)
{
    BOOLEAN Fixed = LbpDebuggerPath(Device);
    BOOLEAN OmitPorts = Device->HotPlugged && !Fixed && LbpOmitPorts(Device);
    PIO_RESOURCE_DESCRIPTOR Request = Requests;
    NTSTATUS Status;
    ULONG I;

    ASSERT(Device->Pci && !Device->Fdo);
    for (I = 0; I < Device->RangeCount; ++I)
    {
        const BUS_RANGE *Range = &Device->Ranges[I];
        ULONGLONG Home = Device->RestartEmpty ? 0 : Range->Home;

        ASSERT(Range->Length && !(Range->Length & (Range->Length - 1)));
        if (OmitPorts && Range->Port)
        {
            Request++->Type = CmResourceTypeNull;
            continue;
        }
        if (Home)
        {
            Status = LbpOfferRange(Request++, Range, IO_RESOURCE_PREFERRED, Range->Length > MAXULONG ? Range->Length : 1, Home, Home + Range->Length - 1);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (!Home || !Fixed)
        {
            Status = LbpOfferRange(Request++, Range, Home ? IO_RESOURCE_ALTERNATIVE : IO_RESOURCE_PREFERRED, Range->Length, 0, Range->Maximum);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        Request->Type = CmResourceTypeDevicePrivate;
        Request->ShareDisposition = CmResourceShareDeviceExclusive;
        Request->u.DevicePrivate.Data[0] = LBP_PRIVATE_RANGE;
        Request++->u.DevicePrivate.Data[1] = Range->Index;
    }
    *Count = (ULONG)(Request - Requests);
    ASSERT(*Count <= Device->RangeCount * LBP_RANGE_REQUESTS);
    return LbpOfferWindows(Device, Request, Count);
}

static BOOLEAN
LbpWriteRange(PBUS_DEVICE Device, const ULONG *Values, ULONG Offset, ULONG Size)
{
    ULONG Read[2] = {0};

    return LbpConfig(Device, Offset, (PVOID)Values, sizeof(ULONG), TRUE) &&
           (Size == sizeof(ULONG) || LbpConfig(Device, Offset + sizeof(ULONG), (PVOID)&Values[1], sizeof(ULONG), TRUE)) &&
           LbpConfig(Device, Offset, Read, Size, FALSE) && RtlEqualMemory(Read, Values, Size);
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

typedef struct _BUS_PLACEMENT
{
    PBUS_RANGE Range;
    ULONG Saved[2], Values[2], Offset, Size;
    ULONGLONG Start;
} BUS_PLACEMENT;

/* Puts the ranges where the PnP manager wants them. A range moves while the function decodes nothing: Command is what it has afterwards */
NTSTATUS
LbpPlaceRanges(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PUSHORT Command)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Resources->List->PartialResourceList;
    BUS_PLACEMENT Changes[PCI_TYPE0_ADDRESSES];
    ULONG I, Count = 0, Seen = 0;
    USHORT Quiet = *Command & ~LBP_DECODES, Moving = 0;
    BOOLEAN InUse = LbpBootPath(Device);

    PAGED_CODE();
    C_ASSERT(FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.BaseAddresses));
    ASSERT(Device->RangeCount <= RTL_NUMBER_OF(Changes));
    for (I = 0; I + 1 < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Place = &List->PartialDescriptors[I], Private = Place + 1;
        BUS_PLACEMENT *Change;
        ULONGLONG Start, Length;
        PBUS_RANGE Range;
        ULONG Kind;

        if (Private->Type != CmResourceTypeDevicePrivate || Private->u.DevicePrivate.Data[0] != LBP_PRIVATE_RANGE ||
            Place->Type == CmResourceTypeNull || LbpIsWindow(Place->Type, Place->Flags))
            continue;
        Range = LbpFindRange(Device, Private->u.DevicePrivate.Data[1]);
        if (!Range || !LbpIsRange(Place->Type, Place->Flags) || Range->Port != (Place->Type == CmResourceTypePort) ||
            (Seen & (1u << Range->Index)))
            return STATUS_INVALID_PARAMETER;
        Seen |= 1u << Range->Index;
        Length = RtlCmDecodeMemIoResource(Place, &Start);
        if (Length != Range->Length || !Start || (Start & (Length - 1)) || Start > Range->Maximum - (Length - 1))
            return STATUS_INVALID_PARAMETER;
        ASSERT(Count < RTL_NUMBER_OF(Changes));
        Change = &Changes[Count];
        Change->Range = Range;
        Change->Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) + Range->Index * sizeof(ULONG);
        Change->Size = Range->Wide ? 2 * sizeof(ULONG) : sizeof(ULONG);
        Change->Start = Start;
        Kind = Device->PciConfig.u.type0.BaseAddresses[Range->Index] & ~(Range->Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
        Change->Values[0] = (ULONG)Start | Kind;
        Change->Values[1] = (ULONG)(Start >> 32);
        if (!LbpConfig(Device, Change->Offset, Change->Saved, Change->Size, FALSE))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (Start != Range->Start || !RtlEqualMemory(Change->Saved, Change->Values, Change->Size))
        {
            /* The screen or the debugger goes on using the ranges it has */
            if (InUse && Range->Start)
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            Moving |= Range->Port ? PCI_ENABLE_IO_SPACE : PCI_ENABLE_MEMORY_SPACE;
            ++Count;
        }
    }
    if (!Count)
        return STATUS_SUCCESS;
    if (!InUse)
    {
        if (*Command != Quiet && !LbpWriteCommand(Device, Quiet, Moving))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        *Command = Quiet;
    }
    for (I = 0; I < Count; ++I)
    {
        BUS_PLACEMENT *Change = &Changes[I];

        if (!LbpWriteRange(Device, Change->Values, Change->Offset, Change->Size))
        {
            DPRINT1("PCI: %02lx:%02x.%u does not take range %u to 0x%I64x\n", Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber,
                    Device->SlotNumber.u.bits.FunctionNumber, Change->Range->Index, Change->Start);
            for (ULONG J = 0; J <= I; ++J)
            {
                Change = &Changes[J];
                if (!LbpWriteRange(Device, Change->Saved, Change->Offset, Change->Size))
                    DPRINT1("PCI: could not restore BAR %u on bus %lx\n", Change->Range->Index, Device->BusNumber);
            }
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
    }
    for (I = 0; I < Count; ++I)
    {
        BUS_PLACEMENT *Change = &Changes[I];

        RtlCopyMemory(&Device->PciConfig.u.type0.BaseAddresses[Change->Range->Index], Change->Values, Change->Size);
        Change->Range->Start = Change->Start;
    }
    return LbpListRanges(Device);
}
