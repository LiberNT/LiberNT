/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Turn possible ACPI configurations into PnP resource alternatives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <cfg.h>

typedef struct
{
    BUS_TEMPLATE Common, Dependent;
    PULONG Starts;
    ULONG Count;
} BUS_CHOICES;

static NTSTATUS
LbpReadChoices(const AML_VALUE *Template, PBUS_DEVICE Device, BUS_CHOICES *Choices)
{
    const uint8_t *At = Template->Bytes, *End = At + Template->Size, *Data;
    BUS_TEMPLATE *List = &Choices->Common;
    ULONG Size, I, Before;
    UCHAR Type;
    BOOLEAN Closed = FALSE;

    ASSERT(Choices->Count == 0);
    for (I = 0; I < LBP_TEMPLATE_LIMIT && LbpDescriptor(&At, End, &Type, &Size, &Data); ++I)
    {
        if (Type == 0x78)
        {
            if (Size != 1 || List != &Choices->Common || (!Choices->Count && !List->Count))
                return STATUS_ACPI_INVALID_DATA;
            return STATUS_SUCCESS;
        }
        if (Type == 0x30 || Type == 0x38)
        {
            if (Closed || (Choices->Count && Choices->Dependent.Count == Choices->Starts[Choices->Count - 1]))
                return STATUS_ACPI_INVALID_DATA;
            if (Type == 0x38)
            {
                if (Size || !Choices->Count)
                    return STATUS_ACPI_INVALID_DATA;
                Closed = TRUE;
                List = &Choices->Common;
                continue;
            }
            if (Size > 1)
                return STATUS_ACPI_INVALID_DATA;
            if (!Choices->Starts)
            {
                Choices->Starts = ExAllocatePoolWithTag(PagedPool, min(Template->Size, LBP_TEMPLATE_LIMIT) * sizeof(ULONG), BUS_TAG);
                if (!Choices->Starts)
                    return STATUS_INSUFFICIENT_RESOURCES;
            }
            List = &Choices->Dependent;
            ASSERT(Choices->Count <= I);
            Choices->Starts[Choices->Count++] = List->Count;
            continue;
        }
        if ((Type == 0x20 && (Size == 2 || Size == 3) && !LbpLittle(Data, 2)) ||
            (Type == 0x28 && Size == 2 && !Data[0] && (Data[1] & 3) != 3))
            continue;
        Before = List->Count;
        if (!LbpDecodeItem(List, Type, Data, Size, NULL, Device, I))
            return STATUS_INSUFFICIENT_RESOURCES;
        if (Before == List->Count)
            return STATUS_ACPI_INVALID_DATA;
    }
    return STATUS_ACPI_INVALID_DATA;
}

static NTSTATUS
LbpPackChoices(const BUS_CHOICES *Choices, PBUS_DEVICE Device)
{
    ULONG Lists = max(Choices->Count, 1u), I, Start, End;
    ULONG Common = Choices->Common.Count, Dependent = Choices->Dependent.Count;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    PIO_RESOURCE_LIST List;
    SIZE_T Size;

    ASSERT(!!Choices->Starts == !!Choices->Count);
    ASSERT(!!Dependent == !!Choices->Count);
    ASSERT(Lists <= LBP_TEMPLATE_LIMIT);
    if (Common > (LBP_TEMPLATE_LIMIT * 256 - Dependent) / Lists)
        return STATUS_ACPI_INVALID_DATA;
    Size = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + Lists * FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
           (Common * Lists + Dependent) * sizeof(IO_RESOURCE_DESCRIPTOR);
    ASSERT(Size >= sizeof(*Requests));
    ASSERT(Size <= MAXULONG);
    Requests = ExAllocatePoolWithTag(PagedPool, Size, BUS_TAG);
    if (!Requests)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Requests, FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List));
    Requests->ListSize = (ULONG)Size;
    Requests->InterfaceType = PNPBus;
    Requests->BusNumber = Device->BusNumber;
    Requests->AlternativeLists = Lists;
    List = Requests->List;
    for (I = 0; I < Lists; ++I)
    {
        Start = Dependent ? Choices->Starts[I] : 0;
        End = I + 1 < Lists ? Choices->Starts[I + 1] : Dependent;
        ASSERT(Start <= End);
        ASSERT(End <= Dependent);
        List->Version = List->Revision = 1;
        List->Count = End - Start + Common;
        ASSERT(List->Count != 0);
        if (Dependent)
            RtlCopyMemory(List->Descriptors, Choices->Dependent.Requests->List->Descriptors + Start, (End - Start) * sizeof(IO_RESOURCE_DESCRIPTOR));
        if (Common)
            RtlCopyMemory(List->Descriptors + (End - Start), Choices->Common.Requests->List->Descriptors, Common * sizeof(IO_RESOURCE_DESCRIPTOR));
        List = (PVOID)&List->Descriptors[List->Count];
    }
    ASSERT((PUCHAR)List == (PUCHAR)Requests + Size);
    if (Device->FirmwareRequirements)
        ExFreePoolWithTag(Device->FirmwareRequirements, BUS_TAG);
    Device->FirmwareRequirements = Requests;
    return STATUS_SUCCESS;
}

NTSTATUS
LbpDecodeChoices(const AML_VALUE *Template, PBUS_DEVICE Device)
{
    BUS_CHOICES Choices = {0};
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Template->Kind == AmlBuffer);
    ASSERT(Device->Node != NULL);
    ASSERT(!Device->Pci);
    ASSERT(!Device->Fdo);
    if (!Template->Size || !Template->Bytes)
        return STATUS_ACPI_INVALID_DATA;
    Status = LbpReadChoices(Template, Device, &Choices);
    if (NT_SUCCESS(Status))
        Status = LbpPackChoices(&Choices, Device);
    if (Choices.Common.Requests)
        ExFreePoolWithTag(Choices.Common.Requests, BUS_TAG);
    if (Choices.Dependent.Requests)
        ExFreePoolWithTag(Choices.Dependent.Requests, BUS_TAG);
    if (Choices.Starts)
        ExFreePoolWithTag(Choices.Starts, BUS_TAG);
    return Status;
}

static BOOLEAN
LbpContainsBootItem(const IO_RESOURCE_DESCRIPTOR *Request, const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item)
{
    ULONGLONG Base, Maximum;
    ULONG Length, Alignment;

    if (Request->Type != Item->Type || Request->ShareDisposition != Item->ShareDisposition || Request->Flags != Item->Flags)
        return FALSE;
    switch (Item->Type)
    {
        case CmResourceTypePort:
        case CmResourceTypeMemory:
            Base = Item->u.Generic.Start.QuadPart;
            Maximum = Request->u.Generic.MaximumAddress.QuadPart;
            Length = Item->u.Generic.Length;
            Alignment = Request->u.Generic.Alignment;
            return Length && Length == Request->u.Generic.Length &&
                   Base >= (ULONGLONG)Request->u.Generic.MinimumAddress.QuadPart && Base <= Maximum &&
                   Length - 1 <= Maximum - Base && (!Alignment || !(Base % Alignment));
        case CmResourceTypeInterrupt:
            return Request->u.Interrupt.MinimumVector == Item->u.Interrupt.Vector;
        case CmResourceTypeDma:
            if (Item->Flags & CM_RESOURCE_DMA_V3)
                return Request->u.DmaV3.Channel == Item->u.DmaV3.Channel && Request->u.DmaV3.RequestLine == Item->u.DmaV3.RequestLine &&
                       Request->u.DmaV3.TransferWidth == Item->u.DmaV3.TransferWidth;
            return Request->u.Dma.MinimumChannel == Item->u.Dma.Channel;
        case CmResourceTypeDevicePrivate:
            return RtlEqualMemory(Request->u.DevicePrivate.Data, Item->u.DevicePrivate.Data, sizeof(Item->u.DevicePrivate.Data));
        default:
            return FALSE;
    }
}

static ULONG
LbpNextResource(const IO_RESOURCE_LIST *List, ULONG Index)
{
    ASSERT(Index < List->Count);
    ASSERT(!(List->Descriptors[Index].Option & IO_RESOURCE_ALTERNATIVE));
    ++Index;
    while (Index < List->Count && (List->Descriptors[Index].Option & IO_RESOURCE_ALTERNATIVE))
        ++Index;
    return Index;
}

static BOOLEAN
LbpMatchesBoot(const IO_RESOURCE_LIST *List, const CM_PARTIAL_RESOURCE_LIST *Boot, PBOOLEAN KeepOriginal)
{
    ULONG I, At = 0, Next;

    for (I = 0; I < Boot->Count; ++I)
    {
        const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item = &Boot->PartialDescriptors[I];

        if (At == List->Count)
            return FALSE;
        Next = LbpNextResource(List, At);
        if (Item->Type != CmResourceTypeInterrupt && Next > At + 1)
            *KeepOriginal = TRUE;
        while (At < Next && !LbpContainsBootItem(&List->Descriptors[At], Item))
            ++At;
        if (At == Next)
            return FALSE;
        if (Item->Type == CmResourceTypePort || Item->Type == CmResourceTypeMemory)
        {
            const IO_RESOURCE_DESCRIPTOR *Range = &List->Descriptors[At];

            if ((ULONGLONG)Range->u.Generic.MaximumAddress.QuadPart - (ULONGLONG)Range->u.Generic.MinimumAddress.QuadPart >= Item->u.Generic.Length)
                *KeepOriginal = TRUE;
        }
        At = Next;
    }
    return At == List->Count && (*KeepOriginal || List->Count > Boot->Count);
}

NTSTATUS
LbpPreferBoot(PBUS_DEVICE Device, PULONG_PTR Information)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Current = (PVOID)*Information, Filtered, Original = Device->FirmwareRequirements;
    PCM_PARTIAL_RESOURCE_LIST Boot;
    PIO_RESOURCE_LIST List;
    PIO_RESOURCE_DESCRIPTOR Request;
    SIZE_T Size, Extra, Header = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List);
    BOOLEAN KeepOriginal, Root;
    ULONG I, At = 0;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Device->Pci || !Device->Resources || !Original || Original->InterfaceType != PNPBus || !Current || Current == Original ||
        Current->ListSize != Original->ListSize || !RtlEqualMemory(Current, Original, Original->ListSize))
        return STATUS_NOT_SUPPORTED;
    ASSERT(Device->Resources->Count == 1);
    Boot = &Device->Resources->List->PartialResourceList;
    if (!Boot->Count)
        return STATUS_NOT_SUPPORTED;
    List = Current->List;
    Root = Device->Names && LbpPciRoot(Device);
    /* Windows keeps only the boot list when the sole choice is the IRQ. */
    KeepOriginal = Root || Current->AlternativeLists > 1;
    for (I = 0; I < Current->AlternativeLists; ++I)
    {
        if ((Root && List->Count == Boot->Count) || (!Root && LbpMatchesBoot(List, Boot, &KeepOriginal)))
            break;
        List = (PVOID)(List->Descriptors + List->Count);
    }
    if (I == Current->AlternativeLists)
        return STATUS_NOT_SUPPORTED;
    Extra = FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + (1 + (SIZE_T)Boot->Count) * sizeof(*Request);
    Size = KeepOriginal ? Current->ListSize : Header;
    if (Extra > MAXULONG - Size)
        return STATUS_INTEGER_OVERFLOW;
    Filtered = ExAllocatePoolWithTag(PagedPool, Size + Extra, BUS_TAG);
    if (!Filtered)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Filtered, Current, Header);
    Filtered->ListSize = (ULONG)(Size + Extra);
    Filtered->AlternativeLists = KeepOriginal ? Current->AlternativeLists + 1 : 1;
    Filtered->List->Version = Filtered->List->Revision = 1;
    Filtered->List->Count = Boot->Count + 1;
    Request = Filtered->List->Descriptors;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Type = CmResourceTypeConfigData;
    Request->Option = IO_RESOURCE_PREFERRED;
    Request->u.ConfigData.Priority = LCPRI_BOOTCONFIG;
    if (Root)
        Request->ShareDisposition = CmResourceShareShared;
    for (I = 0; I < Boot->Count; ++I)
    {
        const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item = &Boot->PartialDescriptors[I];

        if (Root)
        {
            ++Request;
            *Request = List->Descriptors[I];
            if (Request->Type != CmResourceTypeDevicePrivate)
                Request->Option = IO_RESOURCE_PREFERRED;
            ++At;
            continue;
        }
        ASSERT(At < List->Count);
        ++Request;
        *Request = List->Descriptors[At];
        Request->Option = IO_RESOURCE_PREFERRED;
        if (Request->Type == CmResourceTypePort || Request->Type == CmResourceTypeMemory)
        {
            Request->u.Generic.MinimumAddress = Item->u.Generic.Start;
            Request->u.Generic.MaximumAddress.QuadPart = (ULONGLONG)Item->u.Generic.Start.QuadPart + (Item->u.Generic.Length - 1);
        }
        else if (Request->Type == CmResourceTypeInterrupt)
            Request->u.Interrupt.MinimumVector = Request->u.Interrupt.MaximumVector = Item->u.Interrupt.Vector;
        else if (Request->Type == CmResourceTypeDma && !(Request->Flags & CM_RESOURCE_DMA_V3))
            Request->u.Dma.MinimumChannel = Request->u.Dma.MaximumChannel = Item->u.Dma.Channel;
        ASSERT(LbpContainsBootItem(Request, Item));
        At = LbpNextResource(List, At);
    }
    ASSERT(At == List->Count);
    ASSERT((PUCHAR)(Request + 1) == (PUCHAR)Filtered->List + Extra);
    if (KeepOriginal)
        RtlCopyMemory(Request + 1, Current->List, Current->ListSize - Header);
    *Information = (ULONG_PTR)Filtered;
    ExFreePool(Current);
    return STATUS_SUCCESS;
}
