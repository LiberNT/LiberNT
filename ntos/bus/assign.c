/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Program an ACPI device with the raw resources assigned at start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

static BOOLEAN
LbpSetRange(UCHAR Type, PUCHAR Data, ULONG Size, const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item)
{
    ULONGLONG Base, Length;
    ULONG Width;

    if (Item->Type != CmResourceTypePort && Item->Type != CmResourceTypeMemory)
        return FALSE;
    Base = Item->u.Generic.Start.QuadPart;
    Length = Item->u.Generic.Length;
    if (!Length || Base > MAXULONGLONG - (Length - 1))
        return FALSE;
    if (Type == 0x40 || Type == 0x48)
    {
        if (Item->Type != CmResourceTypePort || Size != (Type == 0x40 ? 7u : 3u) ||
            Base + Length - 1 > MAXUSHORT || Length > MAXUCHAR)
            return FALSE;
        if (Type == 0x40)
        {
            Data[0] = !!(Item->Flags & CM_RESOURCE_PORT_16_BIT_DECODE);
            RtlCopyMemory(Data + 1, &Base, 2);
            RtlCopyMemory(Data + 3, &Base, 2);
            Data[5] = 1;
        }
        else
        {
            if (Base > 0x3ff)
                return FALSE;
            RtlCopyMemory(Data, &Base, 2);
        }
        Data[Size - 1] = (UCHAR)Length;
        return TRUE;
    }
    if (Type == 0x81 || Type == 0x85 || Type == 0x86)
    {
        if (Item->Type != CmResourceTypeMemory || Size != (Type == 0x85 ? 17u : 9u) || Base + Length - 1 > MAXULONG)
            return FALSE;
        Width = Type == 0x81 ? 2 : 4;
        if (Type == 0x81)
        {
            if (((Base | Length) & 0xff) || Base + Length - 1 > 0xffffff || (Length >> 8) > MAXUSHORT)
                return FALSE;
            Base >>= 8;
            Length >>= 8;
        }
        RtlCopyMemory(Data + 1, &Base, Width);
        if (Type != 0x86)
            RtlCopyMemory(Data + 1 + Width, &Base, Width);
        if (Type == 0x85)
            RtlZeroMemory(Data + 9, 4);
        /* Windows 11 encodes the Memory32Fixed length in units of 256 bytes in _SRS. */
        if (Type == 0x86)
            Length >>= 8;
        RtlCopyMemory(Data + Size - Width, &Length, Width);
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN
LbpSetItem(UCHAR Type, PUCHAR Data, ULONG Size, const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item)
{
    ULONG Vector, Channel;

    if (Type == 0x20 || Type == 0x89)
    {
        if (Item->Type != CmResourceTypeInterrupt || (Item->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            return FALSE;
        Vector = Item->u.Interrupt.Vector;
        if (Type == 0x89)
        {
            if (Size < 6 || !Data[1] || Data[1] > (Size - 2) / 4)
                return FALSE;
            RtlCopyMemory(Data + 2, &Vector, 4);
        }
        else
        {
            if ((Size != 2 && Size != 3) || Vector >= 16)
                return FALSE;
            Vector = 1u << Vector;
            RtlCopyMemory(Data, &Vector, 2);
        }
        return TRUE;
    }
    if (Type == 0x28)
    {
        if (Item->Type != CmResourceTypeDma || (Item->Flags & CM_RESOURCE_DMA_V3) || Size != 2)
            return FALSE;
        Channel = Item->u.Dma.Channel;
        if (Channel >= 8)
            return FALSE;
        Data[0] = (UCHAR)(1u << Channel);
        /* Windows 11 writes the speed and bus master bits with the transfer size cleared. */
        Data[1] = (Item->Flags & CM_RESOURCE_DMA_BUS_MASTER) ? 4 : 0;
        if (Item->Flags & CM_RESOURCE_DMA_TYPE_F)
            Data[1] |= 0x60;
        else if (Item->Flags & CM_RESOURCE_DMA_TYPE_B)
            Data[1] |= 0x40;
        else if (Item->Flags & CM_RESOURCE_DMA_TYPE_A)
            Data[1] |= 0x20;
        return TRUE;
    }
    if (Type == 0x50)
    {
        if (Item->Type != CmResourceTypeDma || !(Item->Flags & CM_RESOURCE_DMA_V3) || Size != 5 ||
            Item->u.DmaV3.RequestLine > MAXUSHORT || Item->u.DmaV3.Channel > MAXUSHORT)
            return FALSE;
        RtlCopyMemory(Data, &Item->u.DmaV3.RequestLine, 2);
        RtlCopyMemory(Data + 2, &Item->u.DmaV3.Channel, 2);
        Data[4] = Item->u.DmaV3.TransferWidth;
        return TRUE;
    }
    return LbpSetRange(Type, Data, Size, Item);
}

static BOOLEAN
LbpSetAddress(PUCHAR Data, ULONG Width, const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item)
{
    ULONGLONG Base, Length, Limit, Maximum, Translation;

    ASSERT(Width == 2 || Width == 4 || Width == 8);
    if (Data[0] == 2)
    {
        ASSERT(Item->Type == CmResourceTypeBusNumber);
        Base = Item->u.BusNumber.Start;
        Length = Item->u.BusNumber.Length;
    }
    else
    {
        ASSERT(Data[0] ? Item->Type == CmResourceTypePort : Item->Type == CmResourceTypeMemory || Item->Type == CmResourceTypeMemoryLarge);
        Length = RtlCmDecodeMemIoResource((PCM_PARTIAL_RESOURCE_DESCRIPTOR)Item, &Base);
    }
    Maximum = Width == 2 ? MAXUSHORT : Width == 4 ? MAXULONG : MAXULONGLONG;
    if (!Length || Length > Maximum || Base > Maximum - (Length - 1))
        return FALSE;
    Limit = Base + (Length - 1);
    Translation = LbpLittle(Data + 3 + (SIZE_T)3 * Width, Width);
    if (Translation > MAXULONGLONG - Limit || (Data[0] == 2 && Limit > MAXUCHAR))
        return FALSE;
    RtlCopyMemory(Data + 3 + Width, &Base, Width);
    RtlCopyMemory(Data + 3 + (SIZE_T)2 * Width, &Limit, Width);
    RtlCopyMemory(Data + 3 + (SIZE_T)4 * Width, &Length, Width);
    return TRUE;
}

static BOOLEAN
LbpFillSettings(AML_VALUE *Settings, const CM_PARTIAL_RESOURCE_LIST *Raw, BOOLEAN Root)
{
    const uint8_t *At = Settings->Bytes, *End = At + Settings->Size, *Data;
    ULONG Size, I, Index, Used = 0, Secondary = 0, Connection = 0, Next[CmResourceTypeBusNumber + 1] = {0};
    const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item;
    UCHAR Type, Kind;

    ASSERT(Settings->Kind == AmlBuffer);
    ASSERT(Settings->Size != 0);
    if (!Root && Raw->Count > LBP_TEMPLATE_LIMIT * 3)
        return FALSE;
    for (I = 0; (Root || I < LBP_TEMPLATE_LIMIT) && LbpDescriptor(&At, End, &Type, &Size, &Data); ++I)
    {
        ULONG Width = 0;

        if (Type == 0x78)
        {
            if (Size != 1 || Used != Raw->Count)
                return FALSE;
            Settings->Bytes[Data - Settings->Bytes] = 0;
            Settings->Size = (ULONG)(At - Settings->Bytes);
            return TRUE;
        }
        /* Dependent resources come first in the assignment, but _SRS follows _CRS order. */
        if (Type == 0x20 || Type == 0x89)
            Kind = CmResourceTypeInterrupt;
        else if (Type == 0x28 || Type == 0x50)
            Kind = CmResourceTypeDma;
        else if (Type == 0x40 || Type == 0x48)
        {
            if ((Root && LbpConfigPorts(Type, Data, Size)) || (Size == (Type == 0x40 ? 7u : 3u) && !Data[Size - 1]))
                continue;
            Kind = CmResourceTypePort;
        }
        else if (Type == 0x81 || Type == 0x85 || Type == 0x86)
        {
            ULONG Bytes = Type == 0x81 ? 2 : 4;

            if (Size == (Type == 0x85 ? 17u : 9u) && !LbpLittle(Data + Size - Bytes, Bytes))
                continue;
            Kind = CmResourceTypeMemory;
        }
        else if (Type == 0x87 || Type == 0x88 || Type == 0x8a)
        {
            Width = Type == 0x88 ? 2 : Type == 0x87 ? 4 : 8;
            if (Size < 3 + 5 * Width)
                return FALSE;
            if (!LbpLittle(Data + 3 + (SIZE_T)4 * Width, Width))
                continue;
            if (Data[0] == 2 && Root)
                Kind = CmResourceTypeBusNumber;
            else if (Data[0] > 1)
                continue;
            else
                Kind = Data[0] ? CmResourceTypePort : CmResourceTypeMemory;
        }
        else if (Type == 0x8c && Size >= 20 && Data[0] == 1 && Data[1] == 0)
        {
            /* A GpioInt may have a secondary interrupt, but its pin stays in the template. */
            while (Secondary < Raw->Count)
            {
                Item = &Raw->PartialDescriptors[Secondary++];
                if (Item->Type == CmResourceTypeInterrupt && (Item->Flags & CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT))
                {
                    ++Used;
                    break;
                }
            }
            continue;
        }
        else if ((Type == 0x8c && Size >= 20 && Data[1] == 1) || (Type == 0x8e && Size >= 9))
        {
            while (Connection < Raw->Count && Raw->PartialDescriptors[Connection].Type != CmResourceTypeConnection)
                ++Connection;
            if (Connection < Raw->Count)
            {
                Item = &Raw->PartialDescriptors[Connection];
                if (Item->u.Connection.Class == (Type == 0x8c ? CM_RESOURCE_CONNECTION_CLASS_GPIO : CM_RESOURCE_CONNECTION_CLASS_SERIAL) &&
                    Item->u.Connection.Type == (Type == 0x8c ? CM_RESOURCE_CONNECTION_TYPE_GPIO_IO : Data[2]))
                {
                    ++Connection;
                    ++Used;
                }
            }
            continue;
        }
        else if (Type == 0x30 || Type == 0x38)
            return FALSE;
        else
            continue;

        ASSERT(Kind < RTL_NUMBER_OF(Next));
        Index = Next[Kind];
        for (; Index < Raw->Count; ++Index)
        {
            Item = &Raw->PartialDescriptors[Index];
            if (Width && Kind == CmResourceTypeMemory && Item->Type == CmResourceTypeMemoryLarge)
                break;
            if (Item->Type == Kind && (Kind != CmResourceTypeInterrupt || !(Item->Flags & CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT)))
                break;
        }
        if (Index == Raw->Count)
        {
            if (Type == 0x20 && (Size == 2 || Size == 3))
                RtlZeroMemory((PUCHAR)Data, 2);
            else if (Type == 0x28 && Size == 2 && (Data[1] & 3) != 3)
                ((PUCHAR)Data)[0] = 0;
            else
                return FALSE;
            Next[Kind] = Index;
            continue;
        }
        Item = &Raw->PartialDescriptors[Index];
        if (Width)
        {
            if (!LbpSetAddress((PUCHAR)Data, Width, Item))
                return FALSE;
            if (Kind == CmResourceTypeBusNumber && !(Data[1] & 1) && Index + 1 < Raw->Count &&
                Item[1].Type == CmResourceTypeDevicePrivate && Item[1].Flags == 1)
                ++Used;
            else if (Index + 1 < Raw->Count && Item[1].Type == CmResourceTypeDevicePrivate &&
                     Item[1].Flags == 0x6000 && Item[1].u.DevicePrivate.Data[0] == Item->Type)
            {
                ++Used;
                if (!(Data[1] & 1) && Index + 2 < Raw->Count && Item[2].Type == CmResourceTypeDevicePrivate && Item[2].Flags == 1)
                    ++Used;
            }
        }
        else if (!LbpSetItem(Type, (PUCHAR)Data, Size, Item))
            return FALSE;
        Next[Kind] = Index + 1;
        ++Used;
        ASSERT(Used <= Raw->Count);
    }
    return FALSE;
}

static NTSTATUS
LbpProgramDevice(AML_CONTEXT *Context, PBUS_DEVICE Device, AML_NODE *Method, const CM_PARTIAL_RESOURCE_LIST *Raw)
{
    AML_VALUE Current, Input, Result;
    AML_NODE *Node = Device->Node, *State;
    BOOLEAN Valid;

    ASSERT(LbpAmlOwned());
    ASSERT(Method != NULL);
    if (!Raw->Count)
        return STATUS_UNSUCCESSFUL;
    Valid = LbpValue(Context, Node, "_CRS", &Current) && Current.Kind == AmlBuffer && Current.Size;
    if (!Valid && Context->Error == AmlNoMemory)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Valid)
    {
        Input = Current;
        Input.Bytes = Context->Allocate(Context->Heap, Current.Size);
        if (!Input.Bytes)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(Input.Bytes, Current.Bytes, Current.Size);
        Valid = LbpFillSettings(&Input, Raw, LbpPciRoot(Device));
    }
    State = AmlChild(Node, "_STA");
    if (State && (!AmlEvaluate(Context, State, NULL, 0, &Result) || Result.Kind != AmlInteger || !(Result.Number & 1)))
        return STATUS_NO_SUCH_DEVICE;
    if (!Valid)
    {
        if (State && !(Result.Number & 2))
            return STATUS_UNSUCCESSFUL;
        DPRINT1("ACPI: cannot encode the assignment of %.4s, retaining its enabled configuration without _SRS\n", Node->Name);
        return STATUS_SUCCESS;
    }
    ASSERT(Input.Kind == AmlBuffer);
    ASSERT(Input.Size <= Current.Size);
    if (!AmlEvaluate(Context, Method, &Input, 1, &Result))
    {
        DPRINT1("ACPI: _SRS of %.4s failed, error %u\n", Node->Name, Context->Error);
        if (Context->Error == AmlMutexNotOwned)
            return STATUS_ACPI_MUTEX_NOT_OWNED;
        if (Context->Error == AmlNoMemory)
            return STATUS_INSUFFICIENT_RESOURCES;
        return STATUS_UNSUCCESSFUL;
    }
    if (State && (!AmlEvaluate(Context, State, NULL, 0, &Result) || Result.Kind != AmlInteger || !(Result.Number & 2)))
        return STATUS_INVALID_DEVICE_STATE;
    ASSERT(LbpAmlOwned());
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    Device->FirmwareDisabled = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS
LbpAssignResources(PBUS_DEVICE Device, PCM_RESOURCE_LIST Assigned)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Method = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Device->Fdo);
    ASSERT(!Device->Pci);
    ASSERT(Assigned != NULL);
    if (!Assigned->Count)
        return STATUS_SUCCESS;
    LbpAcquireAml();
    if (!Device->Node || AmlNodeRetired(Device->Node))
        Status = STATUS_NO_SUCH_DEVICE;
    else
        Method = AmlChild(Device->Node, "_SRS");
    if (Method)
    {
        ASSERT(Device->Node->Binding == Device);
        if (Assigned->Count != 1)
            Status = STATUS_INVALID_PARAMETER;
        else
        {
            LbpOpenContext(&Context, &Heap);
            ASSERT(Device->Parent != NULL);
            ASSERT(Device->Parent->Fdo);
            Context.EventDevice = Device->Parent;
            Status = LbpProgramDevice(&Context, Device, Method, &Assigned->List->PartialResourceList);
            LbpFreeHeap(&Heap);
        }
    }
    LbpReleaseAml();
    return Status;
}
