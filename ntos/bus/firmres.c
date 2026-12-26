/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decode ACPI firmware resource templates for PnP and the PCI roots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <reshub.h>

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
        if (List->Capacity > (MAXULONG - LBP_REQUEST_HEADER) / sizeof(*Request) / 2)
            return FALSE;
        Capacity = List->Capacity ? List->Capacity * 2 : 4;
        ASSERT(Capacity > List->Capacity);
        ASSERT(Capacity <= (MAXULONG - LBP_REQUEST_HEADER) / sizeof(*Request));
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

static DECLSPEC_ALIGN(8) volatile LONG64 LbpConnectionId;

VOID
LbpFreeConnections(PBUS_DEVICE Device)
{
    BUS_CONNECTION *Entry;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    while ((Entry = Device->Connections) != NULL)
    {
        Device->Connections = Entry->Next;
        if (Entry->Hub)
            ZwClose(Entry->Hub);
        ExFreePoolWithTag(Entry, BUS_TAG);
    }
}

VOID
LbpIdentifyConnection(BUS_CONNECTION *Entry, PIO_RESOURCE_DESCRIPTOR Request)
{
    ASSERT(!Entry->Id.QuadPart);
    Entry->Id.QuadPart = InterlockedIncrement64(&LbpConnectionId);
    ASSERT(Entry->Id.QuadPart > 0);
    if (Request->Type == CmResourceTypeConnection)
    {
        Request->u.Connection.IdLowPart = Entry->Id.LowPart;
        Request->u.Connection.IdHighPart = Entry->Id.HighPart;
    }
}

static BOOLEAN
LbpConnection(BUS_TEMPLATE *List, const uint8_t *Bytes, ULONG Size, AML_NODE *Scope)
{
    static const UCHAR Minimum[] = {0, 6, 9, 10};
    IO_RESOURCE_DESCRIPTOR Request = {0};
    BUS_CONNECTION *Entry;
    ULONG Source, End = Size, Pins, Length;

    ASSERT(List->Tail != NULL);
    ASSERT(!*List->Tail);
    ASSERT(Size >= 3);
    ASSERT(Size <= MAXUSHORT + 3u);
    Request.Type = CmResourceTypeConnection;
    if (Bytes[0] == SERIAL_BUS_DESCRIPTOR)
    {
        const PNP_SERIAL_BUS_DESCRIPTOR *Serial = (const VOID *)Bytes;

        if (Size < sizeof(*Serial) || (Serial->RevisionId != SERIAL_BUS_DESCRIPTOR_REVISION && Serial->RevisionId != SERIAL_BUS_DESCRIPTOR_REVISION_V2) ||
            !Serial->SerialBusType || Serial->SerialBusType >= RTL_NUMBER_OF(Minimum) || Serial->TypeDataLength < Minimum[Serial->SerialBusType])
            return TRUE;
        Source = sizeof(*Serial) + Serial->TypeDataLength;
        Request.u.Connection.Class = CM_RESOURCE_CONNECTION_CLASS_SERIAL;
        Request.u.Connection.Type = Serial->SerialBusType;
        if (Serial->RevisionId == SERIAL_BUS_DESCRIPTOR_REVISION_V2)
            Request.ShareDisposition = (Serial->GeneralFlags & SERIAL_BUS_FLAG_SHARED_DESCRIPTOR) ? CmResourceShareShared : CmResourceShareDeviceExclusive;
    }
    else
    {
        const PNP_GPIO_INTERRUPT_IO_DESCRIPTOR *Gpio = (const VOID *)Bytes;

        ASSERT(Bytes[0] == GPIO_INTERRUPT_IO_DESCRIPTOR);
        if (Size < sizeof(*Gpio) || Gpio->Revision != PNP_GPIO_IRQ_DESCRIPTOR_REVISION || Gpio->DescriptorType > PNP_GPIO_IRQ_DESCRIPTOR_TYPE_IO)
            return TRUE;
        Pins = Gpio->PinTableOffset;
        Source = Gpio->ResourceSourceOffset;
        End = Gpio->VendorDataOffset;
        Length = Gpio->VendorDataLength;
        if (!End && !Length)
            End = Size;
        if (Pins < sizeof(*Gpio) || Source <= Pins || ((Source - Pins) & 1) || End + Length != Size)
            return TRUE;
        if (Gpio->DescriptorType == PNP_GPIO_IRQ_DESCRIPTOR_TYPE_IO)
        {
            Request.u.Connection.Class = CM_RESOURCE_CONNECTION_CLASS_GPIO;
            Request.u.Connection.Type = CM_RESOURCE_CONNECTION_TYPE_GPIO_IO;
        }
        else
        {
            if (Source - Pins != sizeof(USHORT))
                return TRUE;
            Request.Type = CmResourceTypeInterrupt;
            Request.ShareDisposition = (Gpio->InterruptIoFlags & PNP_GPIO_IRQ_SHARED) ? CmResourceShareShared : CmResourceShareDeviceExclusive;
            Request.Flags = CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT;
            if (Gpio->InterruptIoFlags & PNP_GPIO_IRQ_MODE_EDGE)
                Request.Flags |= CM_RESOURCE_INTERRUPT_LATCHED;
            if (Gpio->InterruptIoFlags & PNP_GPIO_IRQ_WAKE_HINT)
                Request.Flags |= CM_RESOURCE_INTERRUPT_WAKE_HINT;
            if ((Gpio->InterruptIoFlags & PNP_GPIO_IRQ_POLARITY) == PNP_GPIO_IRQ_POLARITY_LOW)
                Request.u.Interrupt.AffinityPolicy = IrqPolicyOneCloseProcessor;
        }
    }
    if (Source + 2 > End || Bytes[End - 1] || memchr(Bytes + Source, 0, End - Source - 1))
        return TRUE;
    Entry = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_CONNECTION, Bytes) + Size, BUS_TAG);
    if (!Entry)
        return FALSE;
    RtlZeroMemory(Entry, FIELD_OFFSET(BUS_CONNECTION, Bytes));
    if (AmlResourceSource(Scope, Bytes + Source, End - Source))
        LbpIdentifyConnection(Entry, &Request);
    Entry->Index = List->Count;
    Entry->Source = Source;
    Entry->SourceLength = End - Source;
    Entry->Size = Size;
    RtlCopyMemory(Entry->Bytes, Bytes, Size);
    *List->Tail = Entry;
    List->Tail = &Entry->Next;
    return LbpAppendRequest(List, &Request);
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

static BOOLEAN
LbpRootWindow(HAL_ACPI_PCI_ROOT_INFO *Root, BOOLEAN Port, UCHAR Flags, ULONGLONG Base, ULONGLONG Limit, ULONGLONG Translation)
{
    PHAL_ACPI_PCI_WINDOW Window;
    ULONG Count = Root->WindowCount;

    ASSERT(Base <= Limit);
    ASSERT(Translation <= MAXULONGLONG - Limit);
    ASSERT(!!Count == !!Root->Windows);
    if (!Count || !(Count & (Count - 1)))
    {
        if (Count > MAXULONG / sizeof(*Window) / 2)
            return FALSE;
        Window = ExAllocatePoolWithTag(NonPagedPool, (Count ? Count * 2 : 1) * sizeof(*Window), BUS_TAG);
        if (!Window)
            return FALSE;
        if (Count)
        {
            RtlCopyMemory(Window, Root->Windows, Count * sizeof(*Window));
            ExFreePoolWithTag(Root->Windows, BUS_TAG);
        }
        Root->Windows = Window;
    }
    Window = &Root->Windows[Root->WindowCount++];
    Window->Io = Port;
    Window->TypeTranslation = Port && (Flags & 0x10);
    Window->Prefetchable = !Port && (Flags & 6) == 6;
    Window->Base = Base;
    Window->Limit = Limit;
    Window->Translation = Translation;
    return TRUE;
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
        Request.ShareDisposition = Producer ? CmResourceShareShared : CmResourceShareDeviceExclusive;
        Request.u.BusNumber.MinBusNumber = (ULONG)Base;
        Request.u.BusNumber.MaxBusNumber = (ULONG)Limit;
        Request.u.BusNumber.Length = (ULONG)Length;
        if (!LbpAppendRequest(List, &Request))
            return FALSE;
        Private.Type = CmResourceTypeDevicePrivate;
        Private.Flags = 1;
        return !Producer || LbpAppendRequest(List, &Private);
    }
    if (Data[0] > 1 || Translation > MAXULONGLONG - Limit)
        return TRUE;
    Request.Type = Port ? CmResourceTypePort : CmResourceTypeMemory;
    Request.ShareDisposition = Producer ? CmResourceShareShared : CmResourceShareDeviceExclusive;
    if (Port)
        Request.Flags = (Data[1] & 2) ? CM_RESOURCE_PORT_PASSIVE_DECODE : CM_RESOURCE_PORT_POSITIVE_DECODE;
    else
        Request.Flags = Cache[(Data[2] >> 1) & 3] | ((Data[2] & 1) ? CM_RESOURCE_MEMORY_READ_WRITE : CM_RESOURCE_MEMORY_READ_ONLY);
    Request.u.Generic.Alignment = 1;
    if (Length > MAXULONG)
    {
        CM_PARTIAL_RESOURCE_DESCRIPTOR Encoded = {0};

        if (!Root || !Producer || !NT_SUCCESS(RtlCmEncodeMemIoResource(&Encoded, Request.Type, Length, Base)))
            return TRUE;
        Request.Type = Encoded.Type;
        Request.Flags |= Encoded.Flags;
        Request.u.Generic.Length = Encoded.u.Generic.Length;
    }
    else
        Request.u.Generic.Length = (ULONG)Length;
    if (Root && Producer && !LbpRootWindow(Root, Port, Data[2], Base, Limit, Translation))
        return FALSE;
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
        case CmResourceTypeConnection:
            RtlCopyMemory(&Boot->u.Connection, &Request->u.Connection, sizeof(Boot->u.Connection));
            break;
        case CmResourceTypeBusNumber:
            Boot->u.BusNumber.Start = Request->u.BusNumber.MinBusNumber;
            Boot->u.BusNumber.Length = Request->u.BusNumber.Length;
            break;
        case CmResourceTypeInterrupt:
            ASSERT(Request->u.Interrupt.MinimumVector == Request->u.Interrupt.MaximumVector);
            Boot->u.Interrupt.Level = Boot->u.Interrupt.Vector = Request->u.Interrupt.MinimumVector;
            Boot->u.Interrupt.Affinity = MAXULONG;
            if (Boot->Flags & CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT)
                break;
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
            ASSERT(Request->Type == CmResourceTypeMemory || Request->Type == CmResourceTypeMemoryLarge || Request->Type == CmResourceTypePort);
            Boot->u.Generic.Start = Request->u.Generic.MinimumAddress;
            Boot->u.Generic.Length = Request->u.Generic.Length;
            break;
    }
}

BOOLEAN
LbpDecodeItem(BUS_TEMPLATE *List, UCHAR Type, const uint8_t *Data, ULONG Size, HAL_ACPI_PCI_ROOT_INFO *Root, PBUS_DEVICE Device, ULONG Index)
{
    ULONG Width;

    ASSERT(List != NULL);
    ASSERT(Data != NULL);
    ASSERT(Root || Index < LBP_TEMPLATE_LIMIT);
    switch (Type)
    {
        case GPIO_INTERRUPT_IO_DESCRIPTOR:
        case SERIAL_BUS_DESCRIPTOR:
            return !List->Tail || LbpConnection(List, Data - 3, Size + 3, Device->Node);
        case 0x20:
        case 0x89:
            return LbpInterrupts(List, Type, Data, Size);
        case 0x28:
        case 0x50:
            return LbpDmaChannels(List, Type, Data, Size);
        case 0x40:
        case 0x48:
        case 0x81:
        case 0x85:
        case 0x86:
            return (Root && LbpConfigPorts(Type, Data, Size)) || LbpLegacyRange(List, Type, Data, Size);
        case 0x87:
        case 0x88:
        case 0x8a:
            Width = Type == 0x88 ? 2 : Type == 0x87 ? 4 : 8;
            if (Size < 3 + Width * 5)
            {
                DPRINT1("ACPI: descriptor %lu of %.4s is too short\n", Index, Device->Node->Name);
                return TRUE;
            }
            return LbpAddressRange(List, Data, Width, Root);
        default:
            return TRUE;
    }
}

NTSTATUS
LbpDecodeResources(AML_VALUE *Template, PBUS_DEVICE Device, HAL_ACPI_PCI_ROOT_INFO *Root)
{
    BUS_TEMPLATE List = {0};
    HAL_ACPI_PCI_ROOT_INFO Bridge;
    const uint8_t *At, *End, *Data;
    ULONG Size, Index;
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
    ASSERT(!Device->Connections);
    List.Tail = &Device->Connections;
    if (Root)
    {
        ASSERT(!Root->WindowCount);
        ASSERT(!Root->Windows);
        Bridge = *Root;
    }
    At = Template->Bytes;
    End = Template->Size ? At + Template->Size : At;
    for (Index = 0; (Root || Index < LBP_TEMPLATE_LIMIT) && At != End && LbpDescriptor(&At, End, &Type, &Size, &Data); ++Index)
    {
        ASSERT(At <= End);
        if (Type == 0x78)
        {
            Ended = Size == 1;
            break;
        }
        Success = LbpDecodeItem(&List, Type, Data, Size, Root ? &Bridge : NULL, Device, Index);
        if (!Success)
            break;
    }
    Requests = List.Requests;
    if (Success && !Ended)
        DPRINT1("ACPI: _CRS of %.4s has no end, its first %lu descriptors count\n", Device->Node->Name, Index);
    Boot = Success ? LbpResources(List.Count, PNPBus, Device->BusNumber) : NULL;
    if (!Boot)
    {
        LbpFreeConnections(Device);
        if (Root && Bridge.Windows)
            ExFreePoolWithTag(Bridge.Windows, BUS_TAG);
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
        {
            PIO_RESOURCE_DESCRIPTOR Request = &Requests->List->Descriptors[Index];

            LbpBootDescriptor(&Boot->List->PartialResourceList.PartialDescriptors[Index], Request);
            if (Root && Request->Type == CmResourceTypeMemory && Request->ShareDisposition == CmResourceShareShared)
                Request->Flags |= CM_RESOURCE_MEMORY_COMPAT_FOR_INACCESSIBLE_RANGE;
        }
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
