/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware resource decoding, truncation and allocation failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/bus.h"
#include "ntos/io/pnpmgr/pnpresdb.c"
#include "ntos/io/pnpmgr/pnpresource.c"
#include <hostrt.h>
#include "memio.h"
#include "bus_query.h"
#include "firmres.h"
#include "ntos/bus/assign.c"

static ULONG Live, Calls, FailAt, Hints;
static ULONGLONG AddressLimit = MAXULONGLONG;
static AML_NODE Node = {.Name = "FRES"};
static PBUS_DEVICE Protected;

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == (Protected ? &Protected->Lock : &IopResourceAssignmentLock));
    HOST_CHECK(!((PKMUTEX)Object)->OwnerThread);
    ((PKMUTEX)Object)->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex->OwnerThread == KeGetCurrentThread());
    Mutex->OwnerThread = NULL;
    return 0;
}

PVOID NTAPI
ExAllocatePoolWithTag(POOL_TYPE Pool, SIZE_T Size, ULONG Tag)
{
    PVOID Block;

    if (++Calls == FailAt)
        return NULL;
    Block = malloc(Size);
    if (Block)
        ++Live;
    return Block;
}

VOID NTAPI
ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    --Live;
    free(Memory);
}

VOID NTAPI ExFreePool(PVOID Memory) { ExFreePoolWithTag(Memory, BUS_TAG); }

BOOLEAN LbpPciRoot(PBUS_DEVICE Device) { return Device->Names != NULL; }
NTSTATUS LbpOfferRanges(PBUS_DEVICE Device, PIO_RESOURCE_DESCRIPTOR Requests, PULONG Count) { HOST_CHECK(0); return STATUS_UNSUCCESSFUL; }
NTSTATUS LbpOfferMessages(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST *Requests) { HOST_CHECK(0); return STATUS_UNSUCCESSFUL; }

PCM_PARTIAL_RESOURCE_DESCRIPTOR NTAPI
PipGetNextCmPartialDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Item)
{
    HOST_CHECK(Item->Type != CmResourceTypeDeviceSpecific);
    return Item + 1;
}

VOID NTAPI
HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR Trigger)
{
    HOST_CHECK(Gsi < 32);
    if (Gsi < 32)
        Hints |= 1u << Gsi;
    HOST_CHECK(Polarity == (Gsi == 4 || Gsi == 5 || Gsi == 7 ? HAL_ACPI_POLARITY_HIGH : HAL_ACPI_POLARITY_LOW));
    HOST_CHECK(Trigger == (Gsi == 4 || Gsi == 5 || Gsi == 7 ? HAL_ACPI_TRIGGER_EDGE : HAL_ACPI_TRIGGER_LEVEL));
}

static VOID
Release(PBUS_DEVICE Device)
{
    LbpFreeConnections(Device);
    if (Device->FirmwareRequirements)
        ExFreePoolWithTag(Device->FirmwareRequirements, BUS_TAG);
    if (Device->Resources)
        ExFreePoolWithTag(Device->Resources, BUS_TAG);
    HOST_CHECK(!Live);
}

static NTSTATUS
Decode(PBUS_DEVICE Device, PUCHAR Data, ULONG Size, HAL_ACPI_PCI_ROOT_INFO *Root)
{
    AML_VALUE Template = {.Kind = AmlBuffer, .Size = Size, .Bytes = Data};

    RtlZeroMemory(Device, sizeof(*Device));
    Device->Node = &Node;
    Hints = Calls = 0;
    return LbpDecodeResources(&Template, Device, Root);
}

static ULONG
Count(PBUS_DEVICE Device)
{
    return Device->Resources ? Device->Resources->List->PartialResourceList.Count : 0;
}

static VOID
CheckPrefixes(VOID)
{
    static const struct
    {
        ULONG Size, Count;
        UCHAR Data[46];
    } Cases[] =
    {
        {3, 2, {0x22, 0xa0, 0}},
        {4, 1, {0x23, 0x20, 0, 1}},
        {3, 1, {0x2a, 0x20, 0x46}},
        {6, 1, {0x55, 0x34, 0x12, 6, 0, 2}},
        {8, 1, {0x47, 1, 0x60, 7, 0x60, 7, 8, 8}},
        {4, 1, {0x4b, 0x90, 2, 4}},
        {12, 1, {0x81, 9, 0, 0, 0, 0xd0, 0x1f, 0xd0, 0x10, 0, 0x20, 0}},
        {20, 1, {0x85, 17, 0, 1, 0, 0, 1, 0xcf, 0xff, 0x1f, 1, 0xcf, 1, 0, 0, 0, 0, 0x20, 0, 0}},
        {12, 1, {0x86, 9, 0, 0, 0, 0, 2, 0xcf, 0, 0x10, 0, 0}},
        {13, 2, {0x89, 10, 0, 0x0d, 2, 18, 0, 0, 0, 19, 0, 0, 0}},
        {16, 2, {0x88, 13, 0, 1, 13, 3, 0, 0, 0x10, 8, 0x17, 8, 0, 0, 8, 0}},
        {26, 2, {0x87, 23, 0, 0, 13, 6, 0, 0, 0, 0, 0, 0, 6, 0xcf, 0xff, 0xf, 6, 0xcf, 0, 0, 0, 0, 0, 0x10, 0, 0}},
        {46, 3, {0x8a, 43, 0, 0, 12, 3, [18] = 1, [22] = 0xff, 0xf, [26] = 1, [33] = 0x10, [39] = 0x10}}
    };
    BUS_DEVICE Device;
    ULONG I, N;

    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        for (N = 0; N <= Cases[I].Size; ++N)
        {
            PUCHAR Data = malloc(4 + N);

            if (!Data)
            {
                HOST_CHECK(0);
                return;
            }
            RtlCopyMemory(Data, "\x4b\x80\x00\x01", 4);
            RtlCopyMemory(Data + 4, Cases[I].Data, N);
            HOST_CHECK(Decode(&Device, Data, N + 4, NULL) == STATUS_SUCCESS);
            free(Data);
            HOST_CHECK_MSG(Count(&Device) == 1 + (N == Cases[I].Size ? Cases[I].Count : 0), "tag %x size %u", Cases[I].Data[0], N);
            if (Count(&Device))
                HOST_CHECK(Device.Resources->List->PartialResourceList.PartialDescriptors[0].u.Port.Start.QuadPart == 0x80);
            Release(&Device);
        }
    }
}

static VOID
CheckMixed(VOID)
{
    UCHAR Data[] = {0x89, 10, 0, 0x0d, 2, 18, 0, 0, 0, 19, 0, 0, 0, 0x22, 0xa0, 0,
                    0x55, 0x34, 0x12, 6, 0, 2, 0x2a, 0x20, 0x46, 0x79, 0, 0x4b, 0x80, 0, 1};
    BUS_DEVICE Device;
    ULONG_PTR First = 0, Second = 0;
    ULONG Allocations;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    PIO_RESOURCE_DESCRIPTOR Items;

    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS);
    Allocations = Calls;
    HOST_CHECK(Count(&Device) == 6);
    HOST_CHECK(Hints == ((1u << 18) | (1u << 19) | (1u << 5) | (1u << 7)));
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &First) == STATUS_SUCCESS && First);
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Second) == STATUS_SUCCESS && Second && First != Second);
    Requests = (PVOID)First;
    HOST_CHECK(Requests && Requests->List->Count == 6);
    if (Requests && Requests->List->Count == 6)
    {
        Items = Requests->List->Descriptors;
        HOST_CHECK(!Items[0].Option && Items[1].Option == IO_RESOURCE_ALTERNATIVE && !Items[2].Option && Items[3].Option == IO_RESOURCE_ALTERNATIVE);
        HOST_CHECK(Items[1].u.Interrupt.MinimumVector == 19 && Items[3].u.Interrupt.MinimumVector == 7);
        HOST_CHECK(Items[4].u.DmaV3.RequestLine == 0x1234 && Items[4].u.DmaV3.Channel == 6 && Items[4].u.DmaV3.TransferWidth == 2);
        HOST_CHECK(Items[5].Flags == 0x29 && Items[5].u.Dma.MinimumChannel == 5 && Items[5].u.Dma.MaximumChannel == 5);
        HOST_CHECK(Second && !memcmp(Requests, (PVOID)Second, Requests->ListSize));
    }
    if (First)
        ExFreePoolWithTag((PVOID)First, BUS_TAG);
    if (Second)
        ExFreePoolWithTag((PVOID)Second, BUS_TAG);
    Release(&Device);
    for (FailAt = 1; FailAt <= Allocations; ++FailAt)
    {
        HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!Device.Resources && !Hints);
        Release(&Device);
    }
    FailAt = 0;
}

static VOID
CheckBounds(VOID)
{
    UCHAR Invalid[] = {0x89, 6, 0, 0xd, 2, 18, 0, 0, 0, 0x86, 8, 0, 0, 0, 0, 0, 0, 1, 0, 0,
                       0x55, 1, 0, 0, 0, 6, 0x81, 1, 0, 1, 0x2a, 0, 0, 0x4b, 0x80, 0, 1, 0x79, 0};
    UCHAR Overflow[48] = {0x8a, 43, 0, 0, 12, 1, [14] = 0x00, 0xf0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                          [22] = 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, [31] = 0x10, [39] = 0x10, [46] = 0x79};
    UCHAR Windows[] = {0x88, 13, 0, 2, 12, 0, 0, 0, 0x80, 0, 0x8f, 0, 0, 0, 0x10, 0,
                       0x88, 13, 0, 1, 12, 3, 0, 0, 0x20, 8, 0x27, 8, 0, 0x10, 8, 0, 0x79, 0};
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    BUS_DEVICE Device;

    HOST_CHECK(Decode(&Device, Invalid, 0, NULL) == STATUS_SUCCESS && !Count(&Device));
    Release(&Device);
    HOST_CHECK(Decode(&Device, Invalid, sizeof(Invalid), NULL) == STATUS_SUCCESS && Count(&Device) == 1 && !Hints);
    Release(&Device);
    HOST_CHECK(Decode(&Device, Overflow, sizeof(Overflow), NULL) == STATUS_SUCCESS && !Count(&Device));
    Release(&Device);
    HOST_CHECK(Decode(&Device, Windows, sizeof(Windows), &Root) == STATUS_SUCCESS && Count(&Device) == 5);
    HOST_CHECK(Device.LastBus == 0x8f && Root.BusRangePresent && Root.BusStart == 0x80 && Root.BusEnd == 0x8f);
    HOST_CHECK(Root.WindowCount == 1 && Root.Windows[0].Io && Root.Windows[0].Base == 0x820 &&
               Root.Windows[0].Limit == 0x827 && Root.Windows[0].Translation == 0x1000);
    HOST_CHECK(Root.WindowCount && !Root.Windows[0].TypeTranslation);
    if (Root.Windows)
        ExFreePoolWithTag(Root.Windows, BUS_TAG);
    Release(&Device);
    RtlZeroMemory(&Root, sizeof(Root));
    Windows[21] |= 0x10;
    HOST_CHECK(Decode(&Device, Windows, sizeof(Windows), &Root) == STATUS_SUCCESS);
    HOST_CHECK(Root.WindowCount == 1 && Root.Windows[0].TypeTranslation);
    if (Root.Windows)
        ExFreePoolWithTag(Root.Windows, BUS_TAG);
    Release(&Device);
}

static VOID
CheckRootWindows(VOID)
{
    static const ULONGLONG Bases[] = {0x400000, 0x300000, 0x301000, 0x300800, 0x300400, 0x100000000, 0x380000000000};
    UCHAR Data[46 * (RTL_NUMBER_OF(Bases) + 2) + 2] = {0};
    UCHAR Copy[sizeof(Data)];
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    BUS_DEVICE Device;
    AML_VALUE Template = {.Kind = AmlBuffer, .Size = sizeof(Data), .Bytes = Copy};
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG I, Total;

    for (I = 0; I < RTL_NUMBER_OF(Bases) + 2; ++I)
    {
        PUCHAR At = Data + (SIZE_T)I * 46;
        ULONGLONG Base = I < RTL_NUMBER_OF(Bases) ? Bases[I] : MAXULONGLONG - 0xfff;
        ULONGLONG Length = I == 4 ? 0x400 : I == 6 ? 0x800000000 : I == 7 ? 0 : 0x1000;
        ULONGLONG Limit = Base + Length - 1;
        ULONGLONG Translation = I == 5 || I == 8 ? 0x100000000 : 0;

        At[0] = 0x8a;
        At[1] = 43;
        At[4] = 12;
        At[5] = I == 1 || I == 5 ? 7 : 1;
        memcpy(At + 14, &Base, 8);
        memcpy(At + 22, &Limit, 8);
        memcpy(At + 30, &Translation, 8);
        memcpy(At + 38, &Length, 8);
    }
    Data[sizeof(Data) - 2] = 0x79;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), &Root) == STATUS_SUCCESS);
    Total = Calls;
    HOST_CHECK(Root.WindowCount == RTL_NUMBER_OF(Bases));
    for (I = 0; I < Root.WindowCount && I < RTL_NUMBER_OF(Bases); ++I)
    {
        HOST_CHECK(!Root.Windows[I].Io && Root.Windows[I].Base == Bases[I]);
        HOST_CHECK(Root.Windows[I].Prefetchable == (I == 1 || I == 5));
        HOST_CHECK(Root.Windows[I].Translation == (I == 5 ? 0x100000000 : 0));
    }
    if (Root.Windows)
        ExFreePoolWithTag(Root.Windows, BUS_TAG);
    HOST_CHECK(Count(&Device) == 3 * RTL_NUMBER_OF(Bases));
    if (Count(&Device) == 3 * RTL_NUMBER_OF(Bases))
    {
        List = &Device.Resources->List->PartialResourceList;
        for (I = 0; I < RTL_NUMBER_OF(Bases); ++I)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[(SIZE_T)3 * I];
            ULONGLONG Start;
            ULONGLONG Size = RtlCmDecodeMemIoResource(Item, &Start);

            HOST_CHECK(Start == Bases[I] && Size == (I == 4 ? 0x400 : I == 6 ? 0x800000000 : 0x1000));
            HOST_CHECK(!!(Item->Flags & CM_RESOURCE_MEMORY_PREFETCHABLE) == (I == 1 || I == 5));
            HOST_CHECK(Item[1].Type == CmResourceTypeDevicePrivate && Item[1].Flags == 0x6000 &&
                       Item[1].u.DevicePrivate.Data[0] == Item->Type && Item[1].u.DevicePrivate.Data[1] == (ULONG)Start &&
                       Item[1].u.DevicePrivate.Data[2] == (Start >> 32) + (I == 5));
            HOST_CHECK(Item[2].Type == CmResourceTypeDevicePrivate && Item[2].Flags == 1);
        }
        memcpy(Copy, Data, sizeof(Data));
        Template.Size -= 46;
        Copy[Template.Size - 2] = 0x79;
        HOST_CHECK(LbpFillSettings(&Template, List, TRUE));
        HOST_CHECK(!memcmp(Copy, Data, Template.Size - 2));
    }
    Release(&Device);
    for (FailAt = 1; FailAt <= Total; ++FailAt)
    {
        HAL_ACPI_PCI_ROOT_INFO Empty = {0};

        HOST_CHECK(Decode(&Device, Data, sizeof(Data), &Empty) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!Empty.WindowCount && !Empty.Windows);
        HOST_CHECK(!Device.Resources && !Device.FirmwareRequirements);
        Release(&Device);
    }
    FailAt = 0;
}

static VOID
CheckRootPlacement(VOID)
{
    static DEVICE_NODE RootNode, Child;
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    UCHAR Data[] = {0x88, 13, 0, 1, 12, 3, 0, 0, 0, 0, 0xf7, 0xc, 0, 0, 0xf8, 0xc,
                    0x47, 1, 0xf8, 0xc, 0xf8, 0xc, 1, 8,
                    0x88, 13, 0, 1, 12, 3, 0, 0, 0, 0xd, 0xff, 0xff, 0, 0, 0, 0xf3, 0x79, 0};
    BUS_DEVICE Device;
    IO_RESOURCE_DESCRIPTOR Request = {0};
    CM_PARTIAL_RESOURCE_DESCRIPTOR Answer;
    PCM_RESOURCE_LIST Assigned = NULL;
    BOOLEAN Conflict;
    UCHAR Copy[sizeof(Data)];
    AML_VALUE Settings = {.Kind = AmlBuffer, .Bytes = Copy, .Size = sizeof(Copy)};

    IopResDbInitialize();
    Child.Parent = &RootNode;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), &Root) == STATUS_SUCCESS);
    HOST_CHECK(Count(&Device) == 6);
    HOST_CHECK(Root.WindowCount == 2 && Root.Windows[0].Io && !Root.Windows[0].Base && Root.Windows[1].Io && Root.Windows[1].Base == 0xd00);
    if (Root.Windows)
        ExFreePoolWithTag(Root.Windows, BUS_TAG);
    RootNode.BootResources = Device.Resources;
    HOST_CHECK(IopFixupResourceListWithRequirements(Device.FirmwareRequirements, &Assigned, &RootNode, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        ULONG Before = Live;

        FailAt = Calls + 2;
        HOST_CHECK(IopResDbReserveList(&RootNode, NULL, Assigned, FALSE, FALSE, &Conflict) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Live == Before);
        FailAt = 0;
        IopResDbRelease(&RootNode);
        HOST_CHECK(IopResDbReserveList(&RootNode, NULL, Assigned, FALSE, FALSE, &Conflict) == STATUS_SUCCESS && !Conflict);
        Request.Type = CmResourceTypePort;
        Request.Flags = CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_BAR;
        Request.ShareDisposition = CmResourceShareDeviceExclusive;
        Request.u.Port.Alignment = Request.u.Port.Length = 0x100;
        Request.u.Port.MinimumAddress.QuadPart = 0xd00;
        Request.u.Port.MaximumAddress.QuadPart = MAXULONG;
        HOST_CHECK(IopPickOneDescriptor(&Request, &Child, NULL, NULL, 0, FALSE, &Answer) == STATUS_SUCCESS && Answer.u.Port.Start.QuadPart == 0xff00);
        Request.u.Port.MinimumAddress.QuadPart = 0xcf8;
        Request.u.Port.MaximumAddress.QuadPart = 0xcff;
        Request.u.Port.Alignment = Request.u.Port.Length = 8;
        HOST_CHECK(IopPickOneDescriptor(&Request, &Child, NULL, NULL, 0, FALSE, &Answer) == STATUS_CONFLICTING_ADDRESSES);
        memcpy(Copy, Data, sizeof(Copy));
        HOST_CHECK(LbpFillSettings(&Settings, &Assigned->List->PartialResourceList, TRUE) && !memcmp(Data, Copy, sizeof(Data)));
        IopResDbRelease(&RootNode);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
    RootNode.BootResources = NULL;
    Release(&Device);
}

static VOID
CheckReachableList(PBUS_DEVICE Device, ULONGLONG Length, ULONGLONG Base)
{
    SIZE_T ListSize = FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + 3 * sizeof(IO_RESOURCE_DESCRIPTOR);
    SIZE_T Size = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + 2 * ListSize;
    PIO_RESOURCE_REQUIREMENTS_LIST Source = Device->FirmwareRequirements, Both = calloc(1, Size);
    PCM_RESOURCE_LIST Assigned = NULL;
    ULONGLONG Start;
    ULONG I;

    HOST_CHECK(Both != NULL && Source->List->Count >= 9);
    if (Both && Source->List->Count >= 9)
    {
        Both->ListSize = (ULONG)Size;
        Both->InterfaceType = Source->InterfaceType;
        Both->AlternativeLists = 2;
        for (I = 0; I < 2; ++I)
        {
            PIO_RESOURCE_LIST List = (PVOID)((PUCHAR)Both->List + I * ListSize);

            List->Version = List->Revision = 1;
            List->Count = 3;
            memcpy(List->Descriptors, &Source->List->Descriptors[I ? 0 : 6], 3 * sizeof(List->Descriptors[0]));
        }
        HOST_CHECK(IopFixupResourceListWithRequirements(Both, &Assigned, NULL, NULL) == STATUS_SUCCESS && Assigned);
        if (Assigned)
        {
            HOST_CHECK(Assigned->List->PartialResourceList.Count == 3);
            HOST_CHECK(RtlCmDecodeMemIoResource(Assigned->List->PartialResourceList.PartialDescriptors, &Start) == Length && Start == Base);
            ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
        }
    }
    free(Both);
}

static VOID
CheckRootReach(ULONGLONG Limit)
{
    static DEVICE_NODE RootNode, Child;
    static const ULONGLONG Bases[] = {0x80000000, 0xfff00000, 0x180000000, 0x980000000};
    static const ULONGLONG Lengths[] = {0x30000000, 0x200000, 0x800000000, 0x1000};
    BOOLEAN Wide = Limit > 0x100000000;
    UCHAR Data[46 * RTL_NUMBER_OF(Bases) + 2] = {0}, Copy[sizeof(Data)];
    AML_VALUE Settings = {.Kind = AmlBuffer, .Bytes = Copy, .Size = sizeof(Copy)};
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    BUS_DEVICE Device;
    IO_RESOURCE_DESCRIPTOR Request = {0};
    CM_PARTIAL_RESOURCE_DESCRIPTOR Answer;
    PCM_RESOURCE_LIST Assigned = NULL;
    BOOLEAN Conflict;
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(Bases); ++I)
    {
        PUCHAR At = Data + (SIZE_T)I * 46;
        ULONGLONG Last = Bases[I] + Lengths[I] - 1;

        At[0] = 0x8a;
        At[1] = 43;
        At[4] = 12;
        At[5] = 1;
        memcpy(At + 14, &Bases[I], 8);
        memcpy(At + 22, &Last, 8);
        memcpy(At + 38, &Lengths[I], 8);
    }
    Data[sizeof(Data) - 2] = 0x79;
    AddressLimit = Limit;
    IopResDbInitialize();
    Child.Parent = &RootNode;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), &Root) == STATUS_SUCCESS);
    HOST_CHECK(Root.WindowCount == RTL_NUMBER_OF(Bases) && Count(&Device) == 3 * RTL_NUMBER_OF(Bases));
    if (Root.Windows)
        ExFreePoolWithTag(Root.Windows, BUS_TAG);
    RootNode.BootResources = Device.Resources;
    HOST_CHECK(IopFixupResourceListWithRequirements(Device.FirmwareRequirements, &Assigned, &RootNode, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Assigned->List->PartialResourceList;

        HOST_CHECK(List->Count == 3 * RTL_NUMBER_OF(Bases));
        for (I = 0; I < RTL_NUMBER_OF(Bases) && List->Count == 3 * RTL_NUMBER_OF(Bases); ++I)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[(SIZE_T)3 * I];
            ULONGLONG Start;

            HOST_CHECK(RtlCmDecodeMemIoResource(Item, &Start) == Lengths[I] && Start == Bases[I]);
            HOST_CHECK(PipIsProducer(Assigned->List->InterfaceType, Item, NULL, List->Count - 3 * I));
        }
        memcpy(Copy, Data, sizeof(Copy));
        HOST_CHECK(LbpFillSettings(&Settings, List, TRUE) && !memcmp(Data, Copy, sizeof(Data)));
        HOST_CHECK(IopResDbReserveList(&RootNode, NULL, Assigned, FALSE, FALSE, &Conflict) == STATUS_SUCCESS && !Conflict);
        Request.Type = CmResourceTypeMemory;
        Request.ShareDisposition = CmResourceShareDeviceExclusive;
        Request.u.Memory.Alignment = Request.u.Memory.Length = 0x1000;
        Request.u.Memory.MaximumAddress.QuadPart = MAXLONGLONG;
        HOST_CHECK(IopPickOneDescriptor(&Request, &Child, NULL, NULL, 0, FALSE, &Answer) == STATUS_SUCCESS && Answer.u.Memory.Start.QuadPart == 0xaffff000);
        Request.u.Memory.MinimumAddress.QuadPart = 0xfff00000;
        HOST_CHECK(IopPickOneDescriptor(&Request, &Child, NULL, NULL, 0, FALSE, &Answer) == STATUS_SUCCESS &&
                   Answer.u.Memory.Start.QuadPart == (Wide ? 0x1000ff000 : 0xfffff000));
        Request.u.Memory.MinimumAddress.QuadPart = 0x180000000;
        HOST_CHECK(IopPickOneDescriptor(&Request, &Child, NULL, NULL, 0, FALSE, &Answer) == (Wide ? STATUS_SUCCESS : STATUS_CONFLICTING_ADDRESSES));
        HOST_CHECK(!Wide || Answer.u.Memory.Start.QuadPart == 0x97ffff000);
        IopResDbRelease(&RootNode);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
    RootNode.BootResources = NULL;
    CheckReachableList(&Device, Wide ? Lengths[2] : Lengths[0], Wide ? Bases[2] : Bases[0]);
    Release(&Device);
    AddressLimit = MAXULONGLONG;
}

static VOID
CheckManyWindows(VOID)
{
    static UCHAR Data[16 * (LBP_TEMPLATE_LIMIT + 1) + 2];
    static const UCHAR Range[16] = {0x88, 13, 0, 1, 12, 3, 0, 0, 0, 0x40, 0xff, 0x40, 0, 0, 0, 1};
    BUS_DEVICE Device;
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    ULONG I;

    for (I = 0; I <= LBP_TEMPLATE_LIMIT; ++I)
        memcpy(Data + I * sizeof(Range), Range, sizeof(Range));
    Data[sizeof(Data) - 2] = 0x79;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), &Root) == STATUS_SUCCESS);
    HOST_CHECK(Root.WindowCount == LBP_TEMPLATE_LIMIT + 1 && Count(&Device) == Root.WindowCount * 3);
    if (Root.Windows)
        ExFreePoolWithTag(Root.Windows, BUS_TAG);
    Release(&Device);
}

static VOID
CheckChoices(VOID)
{
    UCHAR Bytes[] = {0x4b, 0x80, 0, 1, 0x31, 5, 0x22, 0, 0xc, 0x30, 0x22, 0x10, 0, 0x38, 0x2a, 6, 0x21, 0x79, 0};
    UCHAR Bad[] = {0x30, 0x38, 0x79, 0};
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Bytes, .Size = sizeof(Bytes)};
    BUS_DEVICE Device = {.Node = &Node};
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    PIO_RESOURCE_LIST List;
    ULONG_PTR Result = 0;
    ULONG Total, I;

    Calls = Hints = 0;
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_SUCCESS);
    Total = Calls;
    Requests = Device.FirmwareRequirements;
    HOST_CHECK(Requests && Requests->AlternativeLists == 2 && !Device.Resources && !Hints);
    HOST_CHECK(LbpQueryResources(&Device, FALSE, &Result) == STATUS_SUCCESS && !Result);
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Result) == STATUS_SUCCESS && Result && (PVOID)Result != Requests);
    if (Requests && Result)
    {
        HOST_CHECK(!memcmp((PVOID)Result, Requests, Requests->ListSize));
        List = Requests->List;
        HOST_CHECK(List->Count == 5 && List->Descriptors[0].u.Interrupt.MinimumVector == 10);
        HOST_CHECK(List->Descriptors[1].Option == IO_RESOURCE_ALTERNATIVE && List->Descriptors[2].Type == CmResourceTypePort);
        List = (PVOID)&List->Descriptors[List->Count];
        HOST_CHECK(List->Count == 4 && List->Descriptors[0].u.Interrupt.MinimumVector == 4);
        HOST_CHECK(List->Descriptors[1].Type == CmResourceTypePort && List->Descriptors[3].Option == IO_RESOURCE_ALTERNATIVE);
        HOST_CHECK((PUCHAR)&List->Descriptors[List->Count] == (PUCHAR)Requests + Requests->ListSize);
        ExFreePoolWithTag((PVOID)Result, BUS_TAG);
    }
    for (I = 1; I <= Total; ++I)
    {
        Calls = 0;
        FailAt = I;
        HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Device.FirmwareRequirements == Requests && Live == 1);
    }
    FailAt = 0;
    for (I = 0; I < sizeof(Bytes); ++I)
    {
        Template.Size = I;
        HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_ACPI_INVALID_DATA);
        HOST_CHECK(Device.FirmwareRequirements == Requests && Live == 1);
    }
    Template.Bytes = Bad;
    Template.Size = sizeof(Bad);
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_ACPI_INVALID_DATA);
    Template.Bytes = Bytes + 14;
    Template.Size = sizeof(Bytes) - 14;
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_SUCCESS);
    HOST_CHECK(Device.FirmwareRequirements->AlternativeLists == 1 && Device.FirmwareRequirements->List->Count == 2);
    Release(&Device);
}

ULONGLONG NTAPI MmGetPhysicalAddressLimit(VOID) { return AddressLimit; }

static VOID
CheckPortChoice(VOID)
{
    UCHAR Bytes[] = {0x31, 5, 0x47, 1, 0x70, 0, 0x70, 0, 8, 8,
                     0x31, 0, 0x47, 1, 0xf8, 2, 0xf8, 2, 8, 8, 0x38, 0x79, 0};
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Bytes, .Size = sizeof(Bytes)};
    BUS_DEVICE Device = {.Node = &Node};
    static DEVICE_NODE Port, Rtc;
    PCM_RESOURCE_LIST First = NULL, Chosen = NULL;
    BOOLEAN Conflict;
    ULONG I;

    IopResDbInitialize();
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_SUCCESS);
    HOST_CHECK(IopFixupResourceListWithRequirements(Device.FirmwareRequirements, &First, &Port, &Port) == STATUS_SUCCESS);
    if (First)
    {
        HOST_CHECK(First->Count == 1 && First->List->PartialResourceList.Count == 1);
        HOST_CHECK(First->List->PartialResourceList.PartialDescriptors->u.Port.Start.QuadPart == 0x70);
        HOST_CHECK(IopResDbReserveList(&Rtc, NULL, First, FALSE, FALSE, &Conflict) == STATUS_SUCCESS && !Conflict);
        for (I = 0; I < 2; ++I)
        {
            Port.BootResources = I ? First : NULL;
            HOST_CHECK(IopFixupResourceListWithRequirements(Device.FirmwareRequirements, &Chosen, &Port, &Port) == STATUS_SUCCESS);
            HOST_CHECK(Chosen && Chosen->Count == 1 && Chosen->List->PartialResourceList.Count == 1);
            if (Chosen)
            {
                HOST_CHECK(Chosen->List->PartialResourceList.PartialDescriptors->u.Port.Start.QuadPart == 0x2f8);
                HOST_CHECK(Chosen->List->PartialResourceList.PartialDescriptors->u.Port.Length == 8);
                ExFreePoolWithTag(Chosen, TAG_IO_RESOURCE);
            }
        }
        Port.BootResources = NULL;
        IopResDbRelease(&Rtc);
        ExFreePoolWithTag(First, TAG_IO_RESOURCE);
    }
    Release(&Device);
}

static VOID
CheckBootChoice(BOOLEAN Serial)
{
    UCHAR Bytes[] = {0x31, 0, 0x47, 1, 0xf8, 2, 0xf8, 2, 8, 8, 0x22, 8, 0,
                     0x31, 5, 0x47, 1, 0xf8, 3, 0xf8, 3, 8, 8, 0x22, 16, 0, 0x38, 0x79, 0};
    UCHAR Sets[] = {0x31, 0, 0x47, 1, 0xf8, 2, 0xf8, 2, 1, 8, 0x22, 8, 0, 0x2a, 0, 0,
                    0x30, 0x47, 1, 0xf8, 2, 0xf8, 2, 1, 8, 0x22, 0xb8, 0x1e, 0x2a, 0, 0,
                    0x30, 0x47, 1, 0xf8, 3, 0xf8, 3, 1, 8, 0x22, 0xb8, 0x1e, 0x2a, 0, 0, 0x38, 0x79, 0};
    UCHAR Boot[] = {0x47, 1, 0xf8, 3, 0xf8, 3, 8, 8, 0x22, 16, 0, 0x79, 0};
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Bytes, .Size = sizeof(Bytes)};
    BUS_DEVICE Device;
    static DEVICE_NODE Port, Other;
    PCM_RESOURCE_LIST Chosen = NULL;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG_PTR Information = 0;
    ULONG Alternatives = Serial ? 3 : 2;
    BOOLEAN Conflict;
    NTSTATUS Status;

    if (Serial)
    {
        Template.Bytes = Sets;
        Template.Size = sizeof(Sets);
    }
    HOST_CHECK(Decode(&Device, Boot, sizeof(Boot), NULL) == STATUS_SUCCESS);
    Status = LbpDecodeChoices(&Template, &Device);
    HOST_CHECK(Status == STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        Release(&Device);
        return;
    }
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    if (!Information)
    {
        Release(&Device);
        return;
    }
    Requests = (PVOID)Information;
    HOST_CHECK(Requests->AlternativeLists == Alternatives && Requests->List->Descriptors->u.Port.MinimumAddress.LowPart == 0x2f8);
    FailAt = Calls + 1;
    HOST_CHECK(LbpPreferBoot(&Device, &Information) == STATUS_INSUFFICIENT_RESOURCES && (PVOID)Information == Requests);
    FailAt = 0;
    HOST_CHECK(LbpPreferBoot(&Device, &Information) == STATUS_SUCCESS && Information);
    if (!Information)
    {
        Release(&Device);
        return;
    }
    Requests = (PVOID)Information;
    HOST_CHECK(Requests->AlternativeLists == Alternatives + 1 && Requests->List->Count == 3);
    HOST_CHECK(Requests->List->Descriptors[0].Type == CmResourceTypeConfigData && Requests->List->Descriptors[0].u.ConfigData.Priority == 1);
    HOST_CHECK(Requests->List->Descriptors[1].Option == IO_RESOURCE_PREFERRED);
    HOST_CHECK(LbpPreferBoot(&Device, &Information) == STATUS_NOT_SUPPORTED);
    Port.BootResources = Device.Resources;
    HOST_CHECK(IopFixupResourceListWithRequirements(Requests, &Chosen, &Port, &Port) == STATUS_SUCCESS && Chosen);
    if (Chosen)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Chosen->List->PartialResourceList;

        HOST_CHECK(List->Count == 2 && List->PartialDescriptors[0].u.Port.Start.LowPart == 0x3f8);
        HOST_CHECK(List->Count == 2 && List->PartialDescriptors[1].u.Interrupt.Vector == 4);
        ExFreePoolWithTag(Chosen, TAG_IO_RESOURCE);
        Chosen = NULL;
    }
    HOST_CHECK(IopResDbReserveList(&Other, NULL, Device.Resources, FALSE, FALSE, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(IopFixupResourceListWithRequirements(Requests, &Chosen, &Port, &Port) == STATUS_SUCCESS && Chosen);
    if (Chosen)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Chosen->List->PartialResourceList;

        HOST_CHECK(List->Count == 2 && List->PartialDescriptors[0].u.Port.Start.LowPart == 0x2f8);
        HOST_CHECK(List->Count == 2 && List->PartialDescriptors[1].u.Interrupt.Vector == 3);
        ExFreePoolWithTag(Chosen, TAG_IO_RESOURCE);
    }
    IopResDbRelease(&Other);
    Port.BootResources = NULL;
    ExFreePoolWithTag(Requests, BUS_TAG);
    Release(&Device);
}

static VOID
CheckContainedBoot(VOID)
{
    UCHAR Boot[] = {0x47, 1, 0x18, 9, 0x18, 9, 1, 8, 0x22, 32, 0, 0x2a, 8, 0,
                    0x86, 9, 0, 1, 0, 0x10, 0x38, 0xcf, 0, 0x10, 0, 0, 0x79, 0};
    UCHAR Bytes[] = {0x47, 1, 0x10, 9, 0x20, 9, 8, 8, 0x22, 0xb8, 4, 0x2a, 14, 0,
                     0x85, 17, 0, 1, 0, 0, 0x38, 0xcf, 0, 0x20, 0x38, 0xcf, 0, 0x10, 0, 0, 0, 0x10, 0, 0, 0x79, 0};
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Bytes, .Size = sizeof(Bytes)};
    BUS_DEVICE Device;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests, Original;
    PIO_RESOURCE_DESCRIPTOR D;
    ULONG_PTR Information = 0;
    ULONG I;

    HOST_CHECK(Decode(&Device, Boot, sizeof(Boot), NULL) == STATUS_SUCCESS);
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_SUCCESS);
    Original = Device.FirmwareRequirements;
    HOST_CHECK(Original->AlternativeLists == 1 && Original->List->Count == 10);
    List = &Device.Resources->List->PartialResourceList;
    Item = List->PartialDescriptors;
    HOST_CHECK(List->Count == 4);
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Information) == STATUS_SUCCESS && Information);
    for (I = 0; I < 10; ++I)
    {
        CM_PARTIAL_RESOURCE_DESCRIPTOR Saved[4];
        ULONG_PTR Before = Information;

        memcpy(Saved, Item, sizeof(Saved));
        switch (I)
        {
            case 0: Item[0].u.Port.Start.LowPart = 0x911; break;
            case 1: Item[0].u.Port.Start.LowPart = 0x908; break;
            case 2: Item[0].u.Port.Start.LowPart = 0x928; break;
            case 3: Item[0].u.Port.Length = 4; break;
            case 4: Item[1].u.Interrupt.Vector = 6; break;
            case 5: Item[2].u.Dma.Channel = 0; break;
            case 6: Item[3].u.Memory.Start.LowPart += 1; break;
            case 7: Item[3].u.Memory.Start.QuadPart = -1; break;
            case 8: Item[1].ShareDisposition = CmResourceShareShared; break;
            case 9: --List->Count; break;
        }
        HOST_CHECK(LbpPreferBoot(&Device, &Information) == STATUS_NOT_SUPPORTED && Information == Before);
        memcpy(Item, Saved, sizeof(Saved));
        List->Count = 4;
    }
    HOST_CHECK(LbpPreferBoot(&Device, &Information) == STATUS_SUCCESS);
    Requests = (PVOID)Information;
    HOST_CHECK(Requests->AlternativeLists == 2 && Requests->List->Count == 5);
    if (Requests->AlternativeLists == 2 && Requests->List->Count == 5)
    {
        D = Requests->List->Descriptors;
        HOST_CHECK(D->Type == CmResourceTypeConfigData && D->u.ConfigData.Priority == 1);
        for (I = 1; I <= 4; ++I)
            HOST_CHECK(D[I].Option == IO_RESOURCE_PREFERRED && D[I].Type == Item[I - 1].Type);
        HOST_CHECK(D[1].u.Port.MinimumAddress.QuadPart == 0x918 && D[1].u.Port.MaximumAddress.QuadPart == 0x91f);
        HOST_CHECK(D[2].u.Interrupt.MinimumVector == 5 && D[2].u.Interrupt.MaximumVector == 5);
        HOST_CHECK(D[3].u.Dma.MinimumChannel == 3 && D[3].u.Dma.MaximumChannel == 3);
        HOST_CHECK(D[4].u.Memory.MinimumAddress.QuadPart == 0xcf381000 && D[4].u.Memory.MaximumAddress.QuadPart == 0xcf381fff);
        HOST_CHECK(!memcmp(D + 5, Original->List, Original->ListSize - FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List)));
    }
    ExFreePoolWithTag(Requests, BUS_TAG);
    Release(&Device);
}

static VOID
CheckSingleChoice(VOID)
{
    static struct
    {
        ULONG Size, Count;
        BOOLEAN Interrupt;
        UCHAR Boot[16], Possible[16];
    } Cases[] = {
        {5, 2, TRUE, {0x22, 32, 0, 0x79, 0}, {0x22, 0xb8, 4, 0x79, 0}},
        {16, 3, TRUE, {0x47, 1, 0xf8, 2, 0xf8, 2, 1, 8, 0x22, 32, 0, 0x2a, 0, 0, 0x79, 0},
                      {0x47, 1, 0xf8, 2, 0xf8, 2, 1, 8, 0x22, 0xb8, 4, 0x2a, 0, 0, 0x79, 0}},
        {10, 2, FALSE, {0x47, 1, 0x18, 9, 0x18, 9, 1, 8, 0x79, 0}, {0x47, 1, 0x10, 9, 0x20, 9, 8, 8, 0x79, 0}},
        {10, 2, FALSE, {0x47, 1, 0x20, 9, 0x20, 9, 1, 8, 0x79, 0}, {0x47, 1, 0x10, 9, 0x20, 9, 8, 8, 0x79, 0}},
        {10, 2, FALSE, {0x47, 1, 0x10, 9, 0x10, 9, 1, 8, 0x79, 0}, {0x47, 1, 0x10, 9, 0x20, 9, 0, 8, 0x79, 0}}
    };
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Cases[I].Possible, .Size = Cases[I].Size};
        BUS_DEVICE Device;
        PIO_RESOURCE_REQUIREMENTS_LIST Requests;
        PIO_RESOURCE_DESCRIPTOR D;
        ULONG_PTR Information = 0;
        ULONG Count = Cases[I].Count;

        HOST_CHECK(Decode(&Device, Cases[I].Boot, Cases[I].Size, NULL) == STATUS_SUCCESS);
        HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_SUCCESS);
        HOST_CHECK(LbpQueryResources(&Device, TRUE, &Information) == STATUS_SUCCESS && Information);
        HOST_CHECK(LbpPreferBoot(&Device, &Information) == STATUS_SUCCESS);
        Requests = (PVOID)Information;
        HOST_CHECK(Requests->AlternativeLists == (Cases[I].Interrupt ? 1u : 2u) && Requests->List->Count == Count);
        if (Requests->List->Count == Count)
        {
            D = Requests->List->Descriptors + Count - 1;
            HOST_CHECK(D->Option == IO_RESOURCE_PREFERRED);
            if (Cases[I].Interrupt)
            {
                static DEVICE_NODE Port, Other;
                CM_RESOURCE_LIST Taken = *Device.Resources;
                PCM_RESOURCE_LIST Chosen = NULL;
                BOOLEAN Conflict;

                HOST_CHECK(D->Type == CmResourceTypeInterrupt && D->u.Interrupt.MinimumVector == 5 && D->u.Interrupt.MaximumVector == 5);
                HOST_CHECK((PUCHAR)(D + 1) == (PUCHAR)Requests + Requests->ListSize);
                Port.BootResources = Device.Resources;
                Taken.List->PartialResourceList.Count = 1;
                Taken.List->PartialResourceList.PartialDescriptors[0] = Device.Resources->List->PartialResourceList.PartialDescriptors[Count - 2];
                HOST_CHECK(IopResDbReserveList(&Other, NULL, &Taken, FALSE, FALSE, &Conflict) == STATUS_SUCCESS && !Conflict);
                HOST_CHECK(IopFixupResourceListWithRequirements(Requests, &Chosen, &Port, &Port) == STATUS_CONFLICTING_ADDRESSES && !Chosen);
                if (Chosen)
                    ExFreePoolWithTag(Chosen, TAG_IO_RESOURCE);
                IopResDbRelease(&Other);
                Port.BootResources = NULL;
            }
            else
            {
                HOST_CHECK(D->Type == CmResourceTypePort && D->u.Port.MinimumAddress.LowPart == 0x900u + Cases[I].Boot[2]);
                HOST_CHECK(D->u.Port.MaximumAddress.LowPart == 0x907u + Cases[I].Boot[2]);
            }
        }
        ExFreePoolWithTag(Requests, BUS_TAG);
        Release(&Device);
    }
}

static VOID
CheckEmptyMasks(VOID)
{
    UCHAR Bytes[] = {0x47, 1, 0xf8, 2, 0xf8, 2, 1, 8, 0x23, 0, 0, 0x18, 0x2a, 0, 0x25, 0x79, 0};
    UCHAR Copy[sizeof(Bytes)];
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Bytes, .Size = sizeof(Bytes)};
    BUS_DEVICE Device;
    PCM_PARTIAL_RESOURCE_LIST List;

    memcpy(Copy, Bytes, sizeof(Bytes));
    HOST_CHECK(Decode(&Device, Bytes, sizeof(Bytes), NULL) == STATUS_SUCCESS);
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_SUCCESS);
    HOST_CHECK(Device.FirmwareRequirements->List->Count == 1 && Count(&Device) == 1);
    List = &Device.Resources->List->PartialResourceList;
    HOST_CHECK(LbpFillSettings(&Template, List, FALSE));
    HOST_CHECK(!memcmp(Bytes, Copy, sizeof(Bytes)));
    Bytes[9] = Bytes[13] = 8;
    HOST_CHECK(LbpFillSettings(&Template, List, FALSE));
    HOST_CHECK(!memcmp(Bytes, Copy, sizeof(Bytes)));
    Bytes[14] |= 3;
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(!LbpFillSettings(&Template, List, FALSE));
    Bytes[12] = 0x29;
    Bytes[14] = 0x79;
    Bytes[15] = 0;
    Template.Size = 16;
    HOST_CHECK(LbpDecodeChoices(&Template, &Device) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(!LbpFillSettings(&Template, List, FALSE));
    Release(&Device);
}

static VOID
CheckConnections(VOID)
{
    UCHAR Data[] = {0x8e, 25, 0, 2, 0, 1, 2, 0, 0, 1, 6, 0, 0x80, 0x1a, 6, 0, 0x4a, 0, '\\', '_', 'S', 'B', '.', 'L', 'B', 'G', '0', 0,
                    0x8c, 32, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 23, 0, 0, 25, 0, 35, 0, 0, 0, 19, 0, '\\', '_', 'S', 'B', '.', 'L', 'B', 'G', '0', 0, 0x79, 0};
    UCHAR Copy[sizeof(Data)];
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Data, .Size = sizeof(Data)};
    BUS_DEVICE Device;
    ULONG Total, I;

    memcpy(Copy, Data, sizeof(Data));
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS);
    Total = Calls;
    HOST_CHECK(Count(&Device) == 2);
    if (Count(&Device) == 2)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Device.Resources->List->PartialResourceList;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;
        PIO_RESOURCE_DESCRIPTOR Request = Device.FirmwareRequirements->List->Descriptors;

        HOST_CHECK(Item[0].Type == CmResourceTypeConnection && Item[0].u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL);
        HOST_CHECK(Item[1].Type == CmResourceTypeConnection && Item[1].u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_GPIO_IO);
        HOST_CHECK(Item[0].u.Connection.IdLowPart && Item[0].u.Connection.IdLowPart != Item[1].u.Connection.IdLowPart);
        HOST_CHECK(Item[1].u.Connection.IdLowPart == Request[1].u.Connection.IdLowPart);
        HOST_CHECK(LbpFillSettings(&Template, List, FALSE));
        List->Count = 1;
        Item[0] = Item[1];
        HOST_CHECK(LbpFillSettings(&Template, List, FALSE));
        Item->u.Connection.Type = 0xff;
        HOST_CHECK(!LbpFillSettings(&Template, List, FALSE));
        HOST_CHECK(!memcmp(Data, Copy, sizeof(Data)));
    }
    Release(&Device);
    for (I = 1; I <= Total; ++I)
    {
        FailAt = I;
        HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!Live && !Device.Resources && !Device.FirmwareRequirements);
        FailAt = 0;
    }
    Data[10] = 0xff;
    Data[28 + 17] = 24;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS && !Count(&Device));
    Release(&Device);
    Data[10] = 6;
    Data[27] = 'x';
    Data[28 + 17] = 25;
    Data[28 + 21] = 1;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS && !Count(&Device));
    Release(&Device);
}

#include "ntos/bus/serial.c"

HAL_PRIVATE_DISPATCH HalPrivateDispatchTable;
static DEVICE_OBJECT Provider;
static BUS_DEVICE Controller = {.Self = &Provider};
static AML_NODE Source = {.Name = "LBG0", .Binding = &Controller};
static BOOLEAN Missing, Offline, Refuse, Remove, Locked;
static LONG Handles, References;
static ULONG Submissions, SecondaryLines;

static NTSTATUS NTAPI
AllocateSecondary(PCCHAR Owner, USHORT Length, PULONG Vector)
{
    HOST_CHECK(!Locked && Length == 9 && !memcmp(Owner, "\\_SB.LBG0", 9));
    *Vector = 0x400 + SecondaryLines++;
    return STATUS_SUCCESS;
}

PBUS_DEVICE LbpOurDevice(PDEVICE_OBJECT Object) { return Object->DeviceExtension; }

NTSTATUS NTAPI
IoAcquireRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{
    HOST_CHECK(!Protected && !Locked);
    Protected = CONTAINING_RECORD(Lock, BUS_DEVICE, RemoveLock);
    return STATUS_SUCCESS;
}

VOID NTAPI
IoReleaseRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    HOST_CHECK(Protected && Lock == &Protected->RemoveLock && !Protected->Lock.OwnerThread && !Locked);
    Protected = NULL;
}

VOID LbpAcquireAml(VOID) { HOST_CHECK(!Locked); Locked = TRUE; }
VOID LbpReleaseAml(VOID) { HOST_CHECK(Locked); Locked = FALSE; }
BOOLEAN LbpAmlOwned(VOID) { return Locked; }
int AmlNodeRetired(const AML_NODE *Object) { return 0; }
PBUS_DEVICE LbpController(AML_NODE *Object) { HOST_CHECK(Locked && Object == &Source); return Source.Binding; }
AML_NODE *AmlResourceSource(AML_NODE *Scope, const uint8_t *Path, unsigned Length) { return Missing ? NULL : &Source; }
LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { HOST_CHECK(Locked && Object == &Provider); return ++References; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { HOST_CHECK(!Locked && Object == &Provider); return --References; }

NTSTATUS NTAPI
ZwOpenFile(PHANDLE File, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io, ULONG Share, ULONG Options)
{
    HOST_CHECK(!Locked);
    if (Offline)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *File = &Handles;
    ++Handles;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE File)
{
    HOST_CHECK(File == &Handles && !Locked && Handles > 0);
    --Handles;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Io,
                      ULONG Code, PVOID Input, ULONG Length, PVOID Output, ULONG Capacity)
{
    PRH_REGISTER_CONNECTION_INPUT Request = Input;

    HOST_CHECK(!Locked && File == &Handles && Code == IOCTL_RH_REGISTER_CONNECTION);
    HOST_CHECK(Request->ControllerDevice == (Source.Binding ? &Provider : NULL) && References == !!Source.Binding);
    HOST_CHECK(Request->ConnectionId.QuadPart && Request->Version == RH_REGISTER_FIRMWARE_VERSION);
    if (Request->Firmware.InterruptVector)
    {
        HOST_CHECK(Request->PropertiesLength == 35 && Request->Firmware.Properties[0] == 0x8c);
        HOST_CHECK(Request->Firmware.InterruptVector == 0x400 && Request->Class == CM_RESOURCE_CONNECTION_CLASS_GPIO);
    }
    else
        HOST_CHECK(Request->PropertiesLength == 28 && Request->Firmware.Properties[0] == 0x8e);
    ++Submissions;
    if (Remove)
        Source.Binding = NULL;
    return Refuse && (Request->Firmware.InterruptVector || Request->Firmware.Properties[16] == 0x4a) ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
}

static VOID
CheckPublication(PBUS_DEVICE Device, ULONG Count)
{
    ULONG_PTR Result = 0;
    PCM_RESOURCE_LIST Boot;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;

    HOST_CHECK(LbpPublishConnections(Device) == STATUS_SUCCESS);
    HOST_CHECK(!References && !Locked && Handles == (LONG)Count - 1);
    HOST_CHECK(LbpQueryResources(Device, FALSE, &Result) == STATUS_SUCCESS && Result);
    Boot = (PVOID)Result;
    if (Boot)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Boot->List->PartialResourceList.PartialDescriptors;

        HOST_CHECK(Boot->List->PartialResourceList.Count == Count && Item->Type == CmResourceTypeMemory && Item->u.Memory.Start.QuadPart == 0xcf200000);
        if (Count > 1 && Boot->List->PartialResourceList.Count == Count)
        {
            if (Device->Connections->Next)
                HOST_CHECK(Item[Count - 1].u.Connection.IdLowPart == Device->Connections->Next->Id.LowPart);
            else
                HOST_CHECK(Item[1].Type == CmResourceTypeInterrupt && Item[1].u.Interrupt.Vector == 0x400);
        }
        ExFreePool(Boot);
    }
    Result = 0;
    HOST_CHECK(LbpQueryResources(Device, TRUE, &Result) == STATUS_SUCCESS && Result);
    Requests = (PVOID)Result;
    if (Requests)
    {
        HOST_CHECK(Requests->List->Count == Count && Requests->ListSize == LBP_REQUEST_HEADER + Count * sizeof(IO_RESOURCE_DESCRIPTOR));
        HOST_CHECK(Requests->List->Descriptors->u.Memory.MinimumAddress.QuadPart == 0xcf200000);
        if (Count > 1 && Requests->List->Count == Count && !Device->Connections->Next)
        {
            PIO_RESOURCE_DESCRIPTOR Request = &Requests->List->Descriptors[1];

            HOST_CHECK(Request->Type == CmResourceTypeInterrupt && Request->u.Interrupt.MinimumVector == 0x400 && Request->u.Interrupt.MaximumVector == 0x400);
        }
        ExFreePool(Requests);
    }
}

static PDEVICE_OBJECT Restarted;
static ULONG Restarts;

VOID
PiQueueDeviceAction(PDEVICE_OBJECT Object, DEVICE_ACTION Action, PKEVENT Event, NTSTATUS *Status)
{
    HOST_CHECK(Action == PiActionResetDevice && !Event && !Status);
    HOST_CHECK(!Protected->Lock.OwnerThread && !LbpAmlOwned());
    Restarted = Object;
    ++Restarts;
}

static ULONG
Resume(PBUS_DEVICE Bus)
{
    HOST_CHECK(!Protected);
    if (!IsListEmpty(&Bus->Children))
        Protected = CONTAINING_RECORD(Bus->Children.Flink, BUS_DEVICE, Link);
    Restarts = 0;
    LbpResumeWaiting(Bus);
    HOST_CHECK(!Protected || !Protected->Lock.OwnerThread);
    Protected = NULL;
    return Restarts;
}

static VOID
CheckLateController(VOID)
{
    UCHAR Data[] = {0x86, 9, 0, 1, 0, 0, 0x20, 0xcf, 0, 0x10, 0, 0,
                    0x8e, 25, 0, 2, 0, 1, 2, 0, 0, 1, 6, 0, 0x80, 0x1a, 6, 0, 0x4a, 0, 92, '_', 'S', 'B', '.', 'L', 'B', 'G', '0', 0,
                    0x8e, 25, 0, 2, 0, 1, 2, 0, 0, 1, 6, 0, 0x80, 0x1a, 6, 0, 0x4b, 0, 92, '_', 'S', 'B', '.', 'L', 'B', 'G', '0', 0, 0x79, 0};
    BUS_DEVICE Device;
    ULONG Before;
    DEVICE_OBJECT Object = {.DeviceExtension = &Device};
    BUS_DEVICE Bus = {.Fdo = TRUE};

    InitializeListHead(&Bus.Children);
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(Resume(&Bus) == 0);
    Missing = TRUE;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS);
    Device.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpPublishConnections(&Device) == STATUS_OBJECT_NAME_NOT_FOUND && !Handles);
    Missing = FALSE;
    Offline = TRUE;
    CheckPublication(&Device, 1);
    Offline = FALSE;
    Refuse = TRUE;
    CheckPublication(&Device, 2);
    Refuse = FALSE;
    CheckPublication(&Device, 3);
    Before = Submissions;
    CheckPublication(&Device, 3);
    HOST_CHECK(Submissions == Before);
    Release(&Device);
    HOST_CHECK(!Handles && !References);

    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS);
    Device.Lock.OwnerThread = KeGetCurrentThread();
    Remove = TRUE;
    CheckPublication(&Device, 2);
    Remove = FALSE;
    Source.Binding = &Controller;
    CheckPublication(&Device, 3);
    Release(&Device);
    HOST_CHECK(!Handles && !References);

    Source.Binding = NULL;
    Source.Absent = TRUE;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS);
    Device.Lock.OwnerThread = KeGetCurrentThread();
    CheckPublication(&Device, 3);
    Before = Submissions;
    Device.Lock.OwnerThread = NULL;
    Device.Self = &Object;
    InsertTailList(&Bus.Children, &Device.Link);
    HOST_CHECK(Resume(&Bus) == 0);
    HOST_CHECK(LbpWaitingForController(&Object));
    HOST_CHECK(Resume(&Bus) == 0 && Resume(&Bus) == 0);
    Source.Absent = FALSE;
    Device.Absent = TRUE;
    HOST_CHECK(Resume(&Bus) == 0);
    Device.Absent = FALSE;
    HOST_CHECK(Resume(&Bus) == 1 && Restarted == &Object);
    HOST_CHECK(Resume(&Bus) == 0);
    Source.Absent = TRUE;
    HOST_CHECK(LbpWaitingForController(&Object));
    Source.Absent = FALSE;
    HOST_CHECK(!LbpWaitingForController(&Object));
    HOST_CHECK(Resume(&Bus) == 0);
    Device.Lock.OwnerThread = KeGetCurrentThread();
    Source.Binding = &Controller;
    CheckPublication(&Device, 3);
    HOST_CHECK(Submissions == Before + 2);
    Release(&Device);
    HOST_CHECK(!Handles && !References);
}

static VOID
CheckGpioRetry(VOID)
{
    UCHAR Data[] = {0x86, 9, 0, 1, 0, 0, 0x20, 0xcf, 0, 0x10, 0, 0,
                    0x8c, 32, 0, 1, 0, 1, 0, 2, 0, 1, 0, 0, 0, 0, 23, 0, 0, 25, 0, 35, 0, 0, 0,
                    35, 0, 92, '_', 'S', 'B', '.', 'L', 'B', 'G', '0', 0, 0x79, 0};
    BUS_DEVICE Device;
    ULONG Before = Submissions;

    Source.Binding = NULL;
    Source.Absent = TRUE;
    HalAllocateGsivForSecondaryInterrupt = AllocateSecondary;
    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS);
    Device.Lock.OwnerThread = KeGetCurrentThread();
    Offline = TRUE;
    CheckPublication(&Device, 1);
    HOST_CHECK(Device.ConnectionWarning && !SecondaryLines);
    Offline = FALSE;
    FailAt = Calls + 1;
    CheckPublication(&Device, 1);
    FailAt = 0;
    HOST_CHECK(SecondaryLines == 1 && Before == Submissions);
    Refuse = TRUE;
    CheckPublication(&Device, 1);
    Refuse = FALSE;
    CheckPublication(&Device, 2);
    HOST_CHECK(SecondaryLines == 1 && Submissions == Before + 2);
    Release(&Device);
    HOST_CHECK(!Handles && !References);
    Source.Absent = FALSE;
    Source.Binding = &Controller;
    HalAllocateGsivForSecondaryInterrupt = NULL;
}

static VOID
CheckGpioInterrupt(VOID)
{
    UCHAR Data[] = {0x8c, 0x20, 0, 1, 0, 1, 0, 2, 0, 1, 0, 0, 0, 0, 0x17, 0, 0, 0x19, 0, 0x23,
                    0, 0, 0, 0x23, 0, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0, 0x22, 32, 0, 0x79, 0};
    UCHAR Original[sizeof(Data)];
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Data, .Size = sizeof(Data)};
    struct { CM_RESOURCE_LIST List; CM_PARTIAL_RESOURCE_DESCRIPTOR More; } Raw = {0};
    PCM_PARTIAL_RESOURCE_LIST List = &Raw.List.List->PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;

    memcpy(Original, Data, sizeof(Data));
    List->Count = 2;
    Item[0].Type = Item[1].Type = CmResourceTypeInterrupt;
    Item[0].Flags = CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT;
    Item[0].u.Interrupt.Vector = 0x400;
    Item[1].u.Interrupt.Vector = 5;
    HOST_CHECK(LbpFillSettings(&Template, List, FALSE));
    HOST_CHECK(!memcmp(Data, Original, sizeof(Data)));
    Template.Bytes += 35;
    Template.Size -= 35;
    HOST_CHECK(!LbpFillSettings(&Template, List, FALSE));
}

static VOID
CheckSettings(VOID)
{
    UCHAR Data[] = {0x86, 9, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0x72, 0xab, 0xcd,
                    0x88, 13, 0, 1, 13, 3, 0, 0, 0x10, 8, 0x17, 8, 0, 0, 8, 0, 0x79, 0};
    UCHAR Expected[sizeof(Data)], Copy[sizeof(Data)];
    AML_VALUE Template = {.Kind = AmlBuffer, .Bytes = Copy};
    CM_RESOURCE_LIST Raw = {0};
    PCM_PARTIAL_RESOURCE_LIST List = &Raw.List->PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;
    ULONG I;

    List->Count = 1;
    Item->Type = CmResourceTypePort;
    Item->u.Port.Start.LowPart = 0xfff8;
    Item->u.Port.Length = 8;
    memcpy(Expected, Data, sizeof(Data));
    Expected[23] = 0xf8;
    Expected[24] = Expected[25] = Expected[26] = 0xff;
    for (I = 1; I <= sizeof(Data); ++I)
    {
        memcpy(Copy, Data, I);
        Template.Size = I;
        HOST_CHECK(LbpFillSettings(&Template, List, FALSE) == (I == sizeof(Data)));
    }
    HOST_CHECK(!memcmp(Copy, Expected, sizeof(Data)));
    Item->u.Port.Start.LowPart++;
    HOST_CHECK(!LbpFillSettings(&Template, List, FALSE));
    Item->u.Port.Start.LowPart = 0;
    Item->u.Port.Length = 0x10000;
    HOST_CHECK(!LbpFillSettings(&Template, List, FALSE));
    Item->u.Port.Length = 8;
    Item->Type = CmResourceTypeMemory;
    HOST_CHECK(!LbpFillSettings(&Template, List, FALSE));
}

int
main(void)
{
    CheckPrefixes();
    CheckMixed();
    CheckBounds();
    CheckManyWindows();
    CheckRootWindows();
    CheckRootPlacement();
    CheckRootReach(0x100000000);
    CheckRootReach(1ULL << 48);
    CheckChoices();
    CheckPortChoice();
    CheckBootChoice(FALSE);
    CheckBootChoice(TRUE);
    CheckContainedBoot();
    CheckSingleChoice();
    CheckEmptyMasks();
    CheckConnections();
    CheckLateController();
    CheckGpioRetry();
    CheckGpioInterrupt();
    CheckSettings();
    return HOST_CHECK_DONE();
}
