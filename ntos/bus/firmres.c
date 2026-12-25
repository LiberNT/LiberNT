/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decode ACPI firmware resource templates for PnP and the PCI roots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

#define LBP_TEMPLATE_LIMIT 4096u
#define LBP_REQUEST_HEADER FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors)

typedef struct
{
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG Count, Capacity;
} BUS_TEMPLATE;

C_ASSERT((SIZE_T)LBP_TEMPLATE_LIMIT * 256 <= (MAXULONG - sizeof(IO_RESOURCE_REQUIREMENTS_LIST)) / sizeof(IO_RESOURCE_DESCRIPTOR));

static BOOLEAN
LbpAppendRequest(BUS_TEMPLATE *List, const IO_RESOURCE_DESCRIPTOR *Request)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Larger;
    ULONG Capacity;

    ASSERT(List != NULL);
    ASSERT(Request != NULL);
    ASSERT(Request->Type != CmResourceTypeNull);
    ASSERT(List->Count <= List->Capacity);
    ASSERT(!!List->Capacity == !!List->Requests);
    if (List->Count == List->Capacity)
    {
        Capacity = List->Capacity ? List->Capacity * 2 : 4;
        ASSERT(Capacity > List->Capacity);
        ASSERT(Capacity <= LBP_TEMPLATE_LIMIT * 256);
        Larger = ExAllocatePoolWithTag(PagedPool, LBP_REQUEST_HEADER + Capacity * sizeof(*Request), BUS_TAG);
        if (!Larger)
            return FALSE;
        RtlZeroMemory(Larger, LBP_REQUEST_HEADER);
        if (List->Requests)
        {
            RtlCopyMemory(Larger->List->Descriptors, List->Requests->List->Descriptors, List->Count * sizeof(*Request));
            ExFreePoolWithTag(List->Requests, BUS_TAG);
        }
        List->Requests = Larger;
        List->Capacity = Capacity;
    }
    ASSERT(List->Count < List->Capacity);
    ASSERT(List->Requests != NULL);
    List->Requests->List->Descriptors[List->Count++] = *Request;
    return TRUE;
}

static BOOLEAN
LbpInterrupts(BUS_TEMPLATE *List, UCHAR Type, const uint8_t *Data, ULONG Size)
{
    HAL_ACPI_PCI_ROUTE_ENTRY Route = {0};
    IO_RESOURCE_DESCRIPTOR Request = {0};
    ULONG Mask, I, Vector;
    UCHAR Flags;

    if ((Type == 0x20 && Size > 3) || !LbpInterrupt(Type, Data, Size, &Route))
        return TRUE;
    ASSERT(Type == 0x20 || Type == 0x89);
    ASSERT(Size >= 2);
    ASSERT(Type != 0x89 || Data[1] <= (Size - 2) / 4);
    Flags = Type == 0x89 ? (UCHAR)(Data[0] << 1) : Size == 3 ? Data[2] : 0;
    Request.Type = CmResourceTypeInterrupt;
    Request.ShareDisposition = (Flags & 0x10) ? CmResourceShareShared : CmResourceShareDeviceExclusive;
    if (Route.TriggerMode == HAL_ACPI_TRIGGER_EDGE)
        Request.Flags = CM_RESOURCE_INTERRUPT_LATCHED;
    if (Flags & 0x20)
        Request.Flags |= CM_RESOURCE_INTERRUPT_WAKE_HINT;
    if (Route.Polarity == HAL_ACPI_POLARITY_LOW)
        Request.u.Interrupt.AffinityPolicy = IrqPolicyOneCloseProcessor;

    Mask = Type == 0x20 ? (ULONG)LbpLittle(Data, 2) : 0;
    for (I = 0; I < (Type == 0x20 ? 16u : Data[1]); ++I)
    {
        if (Type == 0x20 && !(Mask & (1u << I)))
            continue;
        Vector = Type == 0x20 ? I : (ULONG)LbpLittle(Data + 2 + (SIZE_T)4 * I, 4);
        Request.u.Interrupt.MinimumVector = Request.u.Interrupt.MaximumVector = Vector;
        if (!LbpAppendRequest(List, &Request))
            return FALSE;
        Request.Option = IO_RESOURCE_ALTERNATIVE;
    }
    return TRUE;
}

static BOOLEAN
LbpDmaChannels(BUS_TEMPLATE *List, UCHAR Type, const uint8_t *Data, ULONG Size)
{
    static const USHORT Transfer[] = {CM_RESOURCE_DMA_8, CM_RESOURCE_DMA_8_AND_16, CM_RESOURCE_DMA_16};
    static const USHORT Speed[] = {0, CM_RESOURCE_DMA_TYPE_A, CM_RESOURCE_DMA_TYPE_B, CM_RESOURCE_DMA_TYPE_F};
    IO_RESOURCE_DESCRIPTOR Request = {0};
    ULONG I;

    ASSERT(Type == 0x28 || Type == 0x50);
    Request.Type = CmResourceTypeDma;
    Request.ShareDisposition = CmResourceShareDeviceExclusive;
    if (Type == 0x50)
    {
        if (Size != 5 || Data[4] > 5)
            return TRUE;
        Request.Flags = CM_RESOURCE_DMA_V3;
        Request.u.DmaV3.RequestLine = (ULONG)LbpLittle(Data, 2);
        /* Windows 11 repeats the request line in both words of the channel range. */
        Request.u.DmaV3.Reserved = Request.u.DmaV3.RequestLine;
        Request.u.DmaV3.Channel = (ULONG)LbpLittle(Data + 2, 2);
        Request.u.DmaV3.TransferWidth = Data[4];
        return LbpAppendRequest(List, &Request);
    }
    if (Size != 2 || (Data[1] & 3) >= RTL_NUMBER_OF(Transfer))
        return TRUE;
    Request.Flags = Transfer[Data[1] & 3] | Speed[(Data[1] >> 5) & 3];
    if (Data[1] & 4)
        Request.Flags |= CM_RESOURCE_DMA_BUS_MASTER;
    for (I = 0; I < 8; ++I)
    {
        if (!(Data[0] & (1u << I)))
            continue;
        Request.u.Dma.MinimumChannel = Request.u.Dma.MaximumChannel = I;
        if (!LbpAppendRequest(List, &Request))
            return FALSE;
        Request.Option = IO_RESOURCE_ALTERNATIVE;
    }
    return TRUE;
}

static BOOLEAN
LbpLegacyRange(BUS_TEMPLATE *List, UCHAR Type, const uint8_t *Data, ULONG Size)
{
    IO_RESOURCE_DESCRIPTOR Request = {0};
    ULONGLONG Minimum, Maximum;
    ULONG Alignment, Length, Width, Shift;

    Request.ShareDisposition = CmResourceShareDeviceExclusive;
    if (Type == 0x40 || Type == 0x48)
    {
        if (Size != (Type == 0x40 ? 7u : 3u))
            return TRUE;
        Request.Type = CmResourceTypePort;
        Request.Flags = CM_RESOURCE_PORT_IO | (Type == 0x40 && (Data[0] & 1) ? CM_RESOURCE_PORT_16_BIT_DECODE : CM_RESOURCE_PORT_10_BIT_DECODE);
        Minimum = LbpLittle(Type == 0x40 ? Data + 1 : Data, 2);
        Maximum = Type == 0x40 ? LbpLittle(Data + 3, 2) : Minimum;
        Alignment = Type == 0x40 ? Data[5] : 1;
        Length = Data[Size - 1];
    }
    else
    {
        ASSERT(Type == 0x81 || Type == 0x85 || Type == 0x86);
        if (Size != (Type == 0x85 ? 17u : 9u))
            return TRUE;
        Request.Type = CmResourceTypeMemory;
        Request.Flags = (Data[0] & 1) ? CM_RESOURCE_MEMORY_READ_WRITE : CM_RESOURCE_MEMORY_READ_ONLY;
        Width = Type == 0x81 ? 2 : 4;
        Shift = Type == 0x81 ? 8 : 0;
        if (Type == 0x81)
            Request.Flags |= CM_RESOURCE_MEMORY_24;
        Minimum = LbpLittle(Data + 1, Width) << Shift;
        Maximum = Type == 0x86 ? Minimum : LbpLittle(Data + 1 + Width, Width) << Shift;
        Alignment = Type == 0x86 ? 1 : (ULONG)LbpLittle(Data + 1 + (SIZE_T)2 * Width, Width);
        Length = (ULONG)LbpLittle(Data + Size - Width, Width) << Shift;
    }
    if (!Length || Maximum < Minimum)
        return TRUE;
    Request.u.Generic.Length = Length;
    Request.u.Generic.Alignment = Alignment;
    Request.u.Generic.MinimumAddress.QuadPart = (LONGLONG)Minimum;
    Request.u.Generic.MaximumAddress.QuadPart = (LONGLONG)(Maximum + Length - 1);
    return LbpAppendRequest(List, &Request);
}

static VOID
LbpRootWindow(HAL_ACPI_PCI_ROOT_INFO *Root, BOOLEAN Port, UCHAR Flags, ULONGLONG Base, ULONGLONG Limit, ULONGLONG Translation)
{
    PHAL_ACPI_PCI_WINDOW Window;

    ASSERT(Base <= Limit);
    Window = Port ? &Root->IoWindow : (Flags & 6) == 6 ? &Root->PrefetchWindow : &Root->MemoryWindow;
    if (Window->Present && !Port && !Root->PrefetchWindow.Present)
        Window = &Root->PrefetchWindow;
    if (!Window->Present)
    {
        Window->Present = TRUE;
        Window->HasTranslation = Translation != 0;
        Window->Base = Base;
        Window->Limit = Limit;
        Window->Translation = Translation;
    }
}

static BOOLEAN
LbpAddressRange(BUS_TEMPLATE *List, const uint8_t *Data, ULONG Width, HAL_ACPI_PCI_ROOT_INFO *Root)
{
    static const USHORT Cache[] = {0, CM_RESOURCE_MEMORY_CACHEABLE, CM_RESOURCE_MEMORY_COMBINEDWRITE, CM_RESOURCE_MEMORY_PREFETCHABLE};
    IO_RESOURCE_DESCRIPTOR Request = {0}, Private = {0};
    ULONGLONG Base, Limit, Translation, Length;
    BOOLEAN Port = Data[0] == 1, Producer = !(Data[1] & 1);

    ASSERT(Width == 2 || Width == 4 || Width == 8);
    Base = LbpLittle(Data + 3 + Width, Width);
    Translation = LbpLittle(Data + 3 + (SIZE_T)3 * Width, Width);
    Length = LbpLittle(Data + 3 + (SIZE_T)4 * Width, Width);
    if (!Length || Base > MAXULONGLONG - (Length - 1))
        return TRUE;
    Limit = Base + (Length - 1);
    if (Data[0] == 2 && Root && Limit <= MAXUCHAR)
    {
        Root->BusRangePresent = TRUE;
        Root->BusStart = (ULONG)Base;
        Root->BusEnd = (ULONG)Limit;
        Request.Type = CmResourceTypeBusNumber;
        Request.ShareDisposition = CmResourceShareDeviceExclusive;
        Request.u.BusNumber.MinBusNumber = (ULONG)Base;
        Request.u.BusNumber.MaxBusNumber = (ULONG)Limit;
        Request.u.BusNumber.Length = (ULONG)Length;
        return LbpAppendRequest(List, &Request);
    }
    if (Data[0] > 1)
        return TRUE;
    if (Producer && Root)
    {
        LbpRootWindow(Root, Port, Data[2], Base, Limit, Translation);
        return TRUE;
    }
    if (Length > MAXULONG || Translation > MAXULONGLONG - Limit)
        return TRUE;

    Request.Type = Port ? CmResourceTypePort : CmResourceTypeMemory;
    Request.ShareDisposition = Producer ? CmResourceShareShared : CmResourceShareDeviceExclusive;
    if (Port)
        Request.Flags = (Data[1] & 2) ? CM_RESOURCE_PORT_PASSIVE_DECODE : CM_RESOURCE_PORT_POSITIVE_DECODE;
    else
        Request.Flags = Cache[(Data[2] >> 1) & 3] | ((Data[2] & 1) ? CM_RESOURCE_MEMORY_READ_WRITE : CM_RESOURCE_MEMORY_READ_ONLY);
    Request.u.Generic.Alignment = 1;
    Request.u.Generic.Length = (ULONG)Length;
    Request.u.Generic.MinimumAddress.QuadPart = (LONGLONG)Base;
    Request.u.Generic.MaximumAddress.QuadPart = (LONGLONG)Limit;
    if (!LbpAppendRequest(List, &Request))
        return FALSE;

    /* Windows 11 follows the bus address with its translated base and a separate producer marker. */
    Private.Type = CmResourceTypeDevicePrivate;
    Private.Flags = 0x6000;
    Private.u.DevicePrivate.Data[0] = Request.Type;
    Private.u.DevicePrivate.Data[1] = (ULONG)(Base + Translation);
    Private.u.DevicePrivate.Data[2] = (ULONG)((Base + Translation) >> 32);
    if (!LbpAppendRequest(List, &Private))
        return FALSE;
    if (!Producer)
        return TRUE;
    Private.Flags = 1;
    RtlZeroMemory(&Private.u, sizeof(Private.u));
    return LbpAppendRequest(List, &Private);
}

static VOID
LbpBootDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Boot, const IO_RESOURCE_DESCRIPTOR *Request)
{
    Boot->Type = Request->Type;
    Boot->ShareDisposition = Request->ShareDisposition;
    Boot->Flags = Request->Flags;
    switch (Request->Type)
    {
        case CmResourceTypeBusNumber:
            Boot->u.BusNumber.Start = Request->u.BusNumber.MinBusNumber;
            Boot->u.BusNumber.Length = Request->u.BusNumber.Length;
            break;
        case CmResourceTypeInterrupt:
            ASSERT(Request->u.Interrupt.MinimumVector == Request->u.Interrupt.MaximumVector);
            Boot->u.Interrupt.Level = Boot->u.Interrupt.Vector = Request->u.Interrupt.MinimumVector;
            Boot->u.Interrupt.Affinity = MAXULONG;
            HalpSetAcpiInterruptShape(Boot->u.Interrupt.Vector,
                                       Request->u.Interrupt.AffinityPolicy == IrqPolicyOneCloseProcessor ? HAL_ACPI_POLARITY_LOW : HAL_ACPI_POLARITY_HIGH,
                                       (Boot->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? HAL_ACPI_TRIGGER_EDGE : HAL_ACPI_TRIGGER_LEVEL);
            break;
        case CmResourceTypeDma:
            if (Request->Flags & CM_RESOURCE_DMA_V3)
            {
                Boot->u.DmaV3.Channel = Request->u.DmaV3.Channel;
                Boot->u.DmaV3.RequestLine = Request->u.DmaV3.RequestLine;
                Boot->u.DmaV3.TransferWidth = (UCHAR)Request->u.DmaV3.TransferWidth;
            }
            else
                Boot->u.Dma.Channel = Request->u.Dma.MinimumChannel;
            break;
        case CmResourceTypeDevicePrivate:
            RtlCopyMemory(Boot->u.DevicePrivate.Data, Request->u.DevicePrivate.Data, sizeof(Boot->u.DevicePrivate.Data));
            break;
        default:
            ASSERT(Request->Type == CmResourceTypeMemory || Request->Type == CmResourceTypePort);
            Boot->u.Generic.Start = Request->u.Generic.MinimumAddress;
            Boot->u.Generic.Length = Request->u.Generic.Length;
            break;
    }
}

/* TODO: GPIO and serial bus connections, _PRS choices with _SRS, more than one window of a kind per PCI root */
NTSTATUS
LbpDecodeResources(AML_VALUE *Template, PBUS_DEVICE Device, HAL_ACPI_PCI_ROOT_INFO *Root)
{
    BUS_TEMPLATE List = {0};
    HAL_ACPI_PCI_ROOT_INFO Bridge;
    const uint8_t *At, *End, *Data;
    ULONG Size, Index, Width;
    UCHAR Type = 0;
    BOOLEAN Success = TRUE, Ended = FALSE;
    PCM_RESOURCE_LIST Boot;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Template != NULL);
    ASSERT(Template->Kind == AmlBuffer);
    ASSERT(Template->Bytes != NULL || !Template->Size);
    ASSERT(Device != NULL);
    ASSERT(Device->Node != NULL);
    ASSERT(!Device->Pci);
    ASSERT(!Device->Fdo);
    ASSERT(!Device->Resources);
    ASSERT(!Device->FirmwareRequirements);
    if (Root)
        Bridge = *Root;
    At = Template->Bytes;
    End = Template->Size ? At + Template->Size : At;
    for (Index = 0; Index < LBP_TEMPLATE_LIMIT && At != End && LbpDescriptor(&At, End, &Type, &Size, &Data); ++Index)
    {
        ASSERT(At <= End);
        if (Type == 0x78)
        {
            Ended = Size == 1;
            break;
        }
        switch (Type)
        {
            case 0x20:
            case 0x89:
                Success = LbpInterrupts(&List, Type, Data, Size);
                break;
            case 0x28:
            case 0x50:
                Success = LbpDmaChannels(&List, Type, Data, Size);
                break;
            case 0x40:
            case 0x48:
            case 0x81:
            case 0x85:
            case 0x86:
                Success = LbpLegacyRange(&List, Type, Data, Size);
                break;
            case 0x87:
            case 0x88:
            case 0x8a:
                Width = Type == 0x88 ? 2 : Type == 0x87 ? 4 : 8;
                if (Size < 3 + Width * 5)
                    DPRINT1("ACPI: descriptor %lu in _CRS of %.4s is too short\n", Index, Device->Node->Name);
                else
                    Success = LbpAddressRange(&List, Data, Width, Root ? &Bridge : NULL);
                break;
            default:
                continue;
        }
        if (!Success)
            break;
    }
    Requests = List.Requests;
    if (Success && !Ended)
        DPRINT1("ACPI: _CRS of %.4s has no end, its first %lu descriptors count\n", Device->Node->Name, Index);
    Boot = Success ? LbpResources(List.Count, Root ? PCIBus : PNPBus, Device->BusNumber) : NULL;
    if (!Boot)
    {
        if (Requests)
            ExFreePoolWithTag(Requests, BUS_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ASSERT(!!Requests == !!List.Count);
    if (Requests)
    {
        ASSERT(List.Count != 0);
        ASSERT(List.Count <= List.Capacity);
        Requests->ListSize = (ULONG)(LBP_REQUEST_HEADER + List.Count * sizeof(IO_RESOURCE_DESCRIPTOR));
        Requests->InterfaceType = Boot->List->InterfaceType;
        Requests->BusNumber = Device->BusNumber;
        Requests->AlternativeLists = 1;
        Requests->List->Version = Requests->List->Revision = 1;
        Requests->List->Count = List.Count;
        for (Index = 0; Index < List.Count; ++Index)
            LbpBootDescriptor(&Boot->List->PartialResourceList.PartialDescriptors[Index], &Requests->List->Descriptors[Index]);
        Boot->List->PartialResourceList.Count = List.Count;
    }
    if (Root)
    {
        *Root = Bridge;
        if (Root->BusRangePresent)
            Device->LastBus = Root->BusEnd;
    }
    Device->Resources = Boot;
    Device->FirmwareRequirements = Requests;
    return STATUS_SUCCESS;
}
