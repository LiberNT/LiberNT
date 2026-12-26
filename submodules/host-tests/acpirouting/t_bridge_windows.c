/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device behind a bridge keeps the ranges its firmware placed in the bridge's windows, whatever their size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresdb.c"
#include "ntos/io/pnpmgr/pnpresource.c"
#include "ntos/bus/pciwindow.c"
#include <hostrt.h>
#include "memio.h"

#define GB (1ULL << 30)
#define MEMORY CM_RESOURCE_MEMORY_READ_WRITE
#define PREFETCH (CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_PREFETCHABLE)
#define WINDOW CM_RESOURCE_MEMORY_WINDOW_DECODE
#define WINDOW_BASE 0x6000000000ULL

typedef union _LIST
{
    CM_RESOURCE_LIST List;
    UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + 39 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)];
} LIST;

static LONG Allocated, FailAfter, Depth, Updates;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) {
    if (FailAfter)
    {
        --FailAfter;
        if (!FailAfter)
            return NULL;
    }
    ++Allocated;
    return malloc(Size);
}
VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag) { --Allocated; free(Block); }
ULONGLONG NTAPI MmGetPhysicalAddressLimit(VOID) { return 1ULL << 39; }

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &IopResourceAssignmentLock && Depth < 2);
    HOST_CHECK(IopResourceAssignmentLock.OwnerThread == (Depth ? KeGetCurrentThread() : NULL));
    ++Depth;
    IopResourceAssignmentLock.OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &IopResourceAssignmentLock && Depth && Mutex->OwnerThread == KeGetCurrentThread());
    if (!--Depth)
        Mutex->OwnerThread = NULL;
    return -Depth;
}

static VOID
Add(LIST *List, UCHAR Type, USHORT Flags, ULONGLONG Start, ULONGLONG Length)
{
    PCM_PARTIAL_RESOURCE_LIST Partial = &List->List.List[0].PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &Partial->PartialDescriptors[Partial->Count++];

    List->List.Count = 1;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = Flags;
    HOST_CHECK(NT_SUCCESS(RtlCmEncodeMemIoResource(Descriptor, Type, Length, Start)));
}

/* The bus asks for exactly the range its registers hold */
static NTSTATUS
Pick(PDEVICE_NODE Node, UCHAR Type, USHORT Flags, ULONGLONG Minimum, ULONGLONG Maximum, ULONGLONG Length, PULONGLONG Start)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    IO_RESOURCE_DESCRIPTOR Requirement = {0};
    NTSTATUS Status;

    Requirement.ShareDisposition = CmResourceShareDeviceExclusive;
    Requirement.Flags = Flags;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(&Requirement, Type, Length, Length, Minimum, Maximum)));
    Status = IopPickOneDescriptor(&Requirement, Node, Node, NULL, 0, &Descriptor);
    if (NT_SUCCESS(Status))
        HOST_CHECK(RtlCmDecodeMemIoResource(&Descriptor, Start) == Length && Descriptor.ShareDisposition == CmResourceShareDeviceExclusive);
    return Status;
}

static VOID
BridgeBar(VOID)
{
    static DEVICE_NODE Root, Bridge, Child;
    LIST Aperture = {0}, Chosen = {0};
    CM_PARTIAL_RESOURCE_DESCRIPTOR Result = {0};
    IO_RESOURCE_DESCRIPTOR Request = {0};
    BOOLEAN Conflict;
    ULONGLONG Start = 0;

    Bridge.Parent = &Root;
    Child.Parent = &Bridge;
    Add(&Aperture, CmResourceTypeMemory, WINDOW, 0x81000000, 0x300000);
    HOST_CHECK(IopResDbReserve(&Root, &Aperture.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    Chosen.List.List->InterfaceType = PCIBus;
    Add(&Chosen, CmResourceTypeMemory, CM_RESOURCE_MEMORY_BAR, 0x812FF000, 0x1000);
    Request.Flags = WINDOW;
    Request.ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(&Request, CmResourceTypeMemory, 0x100000, 0x100000, 0, MAXULONG)));
    HOST_CHECK(IopPickOneDescriptor(&Request, &Bridge, NULL, Chosen.List.List, 1, &Result) == STATUS_SUCCESS);
    HOST_CHECK(Result.u.Memory.Start.QuadPart == 0x81100000);
    Add(&Chosen, CmResourceTypeMemory, WINDOW, 0x81100000, 0x100000);
    Request.Flags |= CM_RESOURCE_MEMORY_PREFETCHABLE;
    HOST_CHECK(IopPickOneDescriptor(&Request, &Bridge, NULL, Chosen.List.List, 2, &Result) == STATUS_SUCCESS);
    HOST_CHECK(Result.u.Memory.Start.QuadPart == 0x81000000);
    HOST_CHECK(IopResDbReserve(&Bridge, &Chosen.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x811FF000);
    IopResDbRelease(&Bridge);
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

static VOID
ExhaustedPorts(VOID)
{
    static DEVICE_NODE Root, Bridge, Other;
    struct { IO_RESOURCE_REQUIREMENTS_LIST List; IO_RESOURCE_DESCRIPTOR Extra[4]; } Data = {0};
    BUS_DEVICE Device = {0};
    LIST Aperture = {0}, Taken = {0};
    PCM_RESOURCE_LIST Assigned = NULL;
    BOOLEAN Conflict;

    Bridge.Parent = Other.Parent = &Root;
    Add(&Aperture, CmResourceTypeMemory, WINDOW, 0x81000000, 0x100000);
    Add(&Aperture, CmResourceTypePort, CM_RESOURCE_PORT_WINDOW_DECODE | CM_RESOURCE_PORT_IO, 0x4000, 0x1000);
    Add(&Taken, CmResourceTypePort, CM_RESOURCE_PORT_IO, 0x4000, 0x1000);
    HOST_CHECK(IopResDbReserve(&Root, &Aperture.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(IopResDbReserve(&Other, &Taken.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    Device.WindowCount = 2;
    Device.Windows[WindowMemory] = (BUS_WINDOW){0x100000, 0x100000, MAXULONG};
    Device.Windows[WindowPort] = (BUS_WINDOW){0x1000, 0x1000, MAXUSHORT};
    Data.List.InterfaceType = PCIBus;
    Data.List.AlternativeLists = 1;
    Data.List.ListSize = sizeof(Data);
    HOST_CHECK(LbpOfferWindows(&Device, Data.List.List->Descriptors, &Data.List.List->Count) == STATUS_SUCCESS);
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Assigned, &Bridge, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Assigned->List->PartialResourceList;

        HOST_CHECK(List->Count == 4 && List->PartialDescriptors[0].u.Memory.Start.QuadPart == 0x81000000);
        HOST_CHECK(List->Count == 4 && List->PartialDescriptors[2].Type == CmResourceTypeNull);
        HOST_CHECK(List->Count == 4 && List->PartialDescriptors[3].u.DevicePrivate.Data[1] == 9);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
    IopResDbRelease(&Other);
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

static VOID
ManyWindows(VOID)
{
    static DEVICE_NODE Root, Child;
    LIST Windows = {0}, Boot = {0};
    ULONGLONG Start;
    ULONG I;
    BOOLEAN Conflict;

    Child.Parent = &Root;
    for (I = 0; I < 40; ++I)
        Add(&Windows, CmResourceTypeMemory, WINDOW, WINDOW_BASE + I * 2ULL * GB, GB);
    HOST_CHECK(IopResDbReserve(&Root, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    for (I = 1; I <= 3; ++I)
    {
        FailAfter = I;
        HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, GB, &Start) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Allocated == 40);
    }
    FailAfter = 0;
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, WINDOW_BASE + 78 * GB, MAXULONGLONG, GB, &Start) == STATUS_SUCCESS &&
               Start == WINDOW_BASE + 78 * GB);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, GB, &Start) == STATUS_SUCCESS && Start == WINDOW_BASE);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, WINDOW_BASE + GB, WINDOW_BASE + 2 * GB - 1, GB, &Start) == STATUS_CONFLICTING_ADDRESSES);
    Add(&Boot, CmResourceTypeMemory, MEMORY, WINDOW_BASE + 2 * GB, GB);
    Child.BootResources = &Boot.List;
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, GB, &Start) == STATUS_SUCCESS && Start == WINDOW_BASE + 2 * GB);
    Boot.List.List->PartialResourceList.PartialDescriptors->u.Memory.Start.QuadPart = WINDOW_BASE + GB;
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, GB, &Start) == STATUS_SUCCESS && Start == WINDOW_BASE);
    Child.BootResources = NULL;
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

#include "start_device.h"

static DEVICE_NODE Peripheral;
static DEVICE_OBJECT Pdo;
static BOOLEAN FailTranslation;

NTSTATUS
IopUpdateResourceMap(PDEVICE_NODE Node, PWSTR First, PWSTR Second, PCM_RESOURCE_LIST Resources)
{
    HOST_CHECK(!Node && Resources && !Depth);
    ++Updates;
    return STATUS_SUCCESS;
}

#include "report_resources.h"

PCM_PARTIAL_RESOURCE_DESCRIPTOR NTAPI
PipGetNextCmPartialDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Item)
{
    HOST_CHECK(Item->Type == CmResourceTypeMemory || Item->Type == CmResourceTypeInterrupt ||
               Item->Type == CmResourceTypePort || Item->Type == CmResourceTypeDevicePrivate);
    return Item + 1;
}

BOOLEAN NTAPI
HalTranslateBusAddress(INTERFACE_TYPE Type, ULONG Bus, PHYSICAL_ADDRESS Address, PULONG Space, PPHYSICAL_ADDRESS Cpu)
{
    HOST_CHECK(Type == PNPBus && !Bus && !*Space && Address.QuadPart == 0xcf200000);
    *Cpu = Address;
    return TRUE;
}

ULONG NTAPI
HalGetInterruptVector(INTERFACE_TYPE Type, ULONG Bus, ULONG Level, ULONG Vector, PKIRQL Irql, PKAFFINITY Affinity)
{
    HOST_CHECK(Type == PNPBus && !Bus && Level == 0x400 && Vector == 0x400);
    *Irql = 5;
    *Affinity = 2;
    return FailTranslation ? 0 : 0x51;
}

NTSTATUS
IopSynchronousCall(PDEVICE_OBJECT Object, PIO_STACK_LOCATION Stack, PVOID *Information)
{
    PCM_RESOURCE_LIST Raw = Stack->Parameters.StartDevice.AllocatedResources;
    PCM_RESOURCE_LIST Cpu = Stack->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR A, B;

    HOST_CHECK(Object == &Pdo && Stack->MajorFunction == IRP_MJ_PNP && Stack->MinorFunction == IRP_MN_START_DEVICE);
    HOST_CHECK(Raw && Cpu && Raw != Cpu && Raw == Peripheral.ResourceList && Cpu == Peripheral.ResourceListTranslated);
    if (!Raw || !Cpu)
        return STATUS_UNSUCCESSFUL;
    A = Raw->List->PartialResourceList.PartialDescriptors;
    B = Cpu->List->PartialResourceList.PartialDescriptors;
    HOST_CHECK(A->u.Memory.Start.QuadPart == 0xcf200000 && A->u.Memory.Length == 0x1000 && !memcmp(A, B, sizeof(*A)));
    ++A;
    ++B;
    HOST_CHECK(A->Type == CmResourceTypeInterrupt && A->Flags == CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT);
    HOST_CHECK(B->Type == A->Type && B->Flags == A->Flags && B->ShareDisposition == CmResourceShareDeviceExclusive);
    HOST_CHECK(A->u.Interrupt.Level == 0x400 && A->u.Interrupt.Vector == 0x400 && A->u.Interrupt.Affinity == MAXULONG);
    HOST_CHECK(B->u.Interrupt.Level == 5 && B->u.Interrupt.Vector == 0x51 && B->u.Interrupt.Affinity == 2);
    return STATUS_SUCCESS;
}

NTSTATUS
PiIrpQueryResourceRequirements(PDEVICE_NODE Node, PIO_RESOURCE_REQUIREMENTS_LIST *Requests)
{
    *Requests = NULL;
    return STATUS_NOT_SUPPORTED;
}

static VOID
BootAllocationFailure(VOID)
{
    static DEVICE_NODE Device;
    LIST Boot = {0};
    ULONG I;

    Add(&Boot, CmResourceTypeMemory, 0, 0xcf200000, 0x1000);
    Add(&Boot, CmResourceTypeMemory, 0, 0xcf202000, 0x1000);
    Device.BootResources = &Boot.List;
    for (I = 1; I <= 3; ++I)
    {
        HOST_CHECK(IopResDbReserveBoot(&Device, &Boot.List) == STATUS_SUCCESS);
        FailAfter = I;
        HOST_CHECK(IopAssignDeviceResources(&Device) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!FailAfter && !Device.ResourceList && !Device.ResourceListTranslated && Allocated == 2);
        HOST_CHECK(IopResDbCheckList(&Boot.List));
        HOST_CHECK(!IopResDbCheckBootDescriptor(Boot.List.List->PartialResourceList.PartialDescriptors, NULL, NULL));
        IopResDbRelease(&Device);
        HOST_CHECK(!Allocated);
    }
    Device.BootResources = NULL;
}

static VOID
SecondaryStart(VOID)
{
    struct { IO_RESOURCE_REQUIREMENTS_LIST List; IO_RESOURCE_DESCRIPTOR Extra; } Data = {0};
    PIO_RESOURCE_DESCRIPTOR Request = Data.List.List->Descriptors;
    PCM_RESOURCE_LIST Raw = NULL;

    Peripheral.PhysicalDeviceObject = &Pdo;
    Peripheral.ResourceRequirements = &Data.List;
    Data.List.InterfaceType = PNPBus;
    Data.List.AlternativeLists = 1;
    Data.List.List->Count = 2;
    Data.List.ListSize = sizeof(Data);
    Request->ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(Request, CmResourceTypeMemory, 0x1000, 1, 0xcf200000, 0xcf200fff)));
    ++Request;
    Request->Type = CmResourceTypeInterrupt;
    Request->Flags = CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT;
    Request->ShareDisposition = CmResourceShareDeviceExclusive;
    Request->u.Interrupt.MinimumVector = Request->u.Interrupt.MaximumVector = 0x400;
    Request->u.Interrupt.AffinityPolicy = IrqPolicyOneCloseProcessor;
    FailTranslation = TRUE;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Raw, &Peripheral, NULL) == STATUS_SUCCESS && Raw);
    if (Raw)
        HOST_CHECK(IopSetDeviceResources(&Peripheral, Raw) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(!Peripheral.ResourceList && !Peripheral.ResourceListTranslated && !Allocated);
    FailTranslation = FALSE;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Raw, &Peripheral, NULL) == STATUS_SUCCESS && Raw);
    if (Raw && NT_SUCCESS(IopSetDeviceResources(&Peripheral, Raw)))
    {
        Peripheral.State = DeviceNodeStartPending;
        HOST_CHECK(PiIrpStartDevice(&Peripheral) == STATUS_SUCCESS);
        ExFreePoolWithTag(Peripheral.ResourceList, TAG_IO_RESOURCE);
        ExFreePoolWithTag(Peripheral.ResourceListTranslated, TAG_IO_RESOURCE);
        RtlZeroMemory(&Peripheral, sizeof(Peripheral));
    }
    else
        HOST_CHECK(FALSE);
    HOST_CHECK(!Allocated);
}

static BOOLEAN
AssignRange(PDEVICE_NODE Node, UCHAR Type, ULONG Base, ULONG Size, UCHAR Share, BOOLEAN Producer)
{
    struct { IO_RESOURCE_REQUIREMENTS_LIST List; IO_RESOURCE_DESCRIPTOR Extra[2]; } Data = {0};
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = &Data.List;
    PIO_RESOURCE_DESCRIPTOR Request = Requests->List->Descriptors;
    ULONG Count = Producer ? (Type == CmResourceTypeBusNumber ? 2 : 3) : 1;
    PCM_RESOURCE_LIST Assigned = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item;
    BOOLEAN Conflict;
    NTSTATUS Status;

    Requests->InterfaceType = PNPBus;
    Requests->AlternativeLists = 1;
    Requests->List->Count = Count;
    Requests->ListSize = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors[Count]);
    Request->ShareDisposition = Share;
    if (Type == CmResourceTypeBusNumber)
    {
        Request->Type = Type;
        Request->u.BusNumber.MinBusNumber = Base;
        Request->u.BusNumber.MaxBusNumber = Base + Size - 1;
        Request->u.BusNumber.Length = Size;
    }
    else
        HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(Request, Type, Size, 1, Base, Base + Size - 1)));
    if (Count == 3)
    {
        Request[1].Type = CmResourceTypeDevicePrivate;
        Request[1].Flags = 0x6000;
        Request[1].u.DevicePrivate.Data[0] = Type;
        Request[1].u.DevicePrivate.Data[1] = Base;
    }
    if (Producer)
    {
        Request[Count - 1].Type = CmResourceTypeDevicePrivate;
        Request[Count - 1].Flags = 1;
    }
    Status = IopFixupResourceListWithRequirements(Requests, &Assigned, Node, NULL);
    if (!NT_SUCCESS(Status))
    {
        HOST_CHECK(Status == STATUS_CONFLICTING_ADDRESSES && !Assigned);
        return FALSE;
    }
    Item = Assigned->List->PartialResourceList.PartialDescriptors;
    HOST_CHECK(Assigned->List->PartialResourceList.Count == Count && Item->Type == Type && Item->ShareDisposition == Share);
    HOST_CHECK(Type == CmResourceTypeBusNumber ? Item->u.BusNumber.Start == Base && Item->u.BusNumber.Length == Size :
               Item->u.Generic.Start.QuadPart == Base && Item->u.Generic.Length == Size);
    HOST_CHECK(IopResDbReserve(Node, Assigned, &Conflict) == STATUS_SUCCESS && !Conflict);
    ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    return TRUE;
}

static VOID
FixedBootRanges(VOID)
{
    static DEVICE_NODE Root, Bridge, Board, Function;
    static const struct
    {
        UCHAR Type;
        ULONG Base, Length;
        BOOLEAN Fits;
    } Ranges[] =
    {
        {CmResourceTypeMemory, 0xe0000000, 0x10000000, FALSE},
        {CmResourceTypeMemory, 0xff100000, 0x1000, FALSE},
        {CmResourceTypeMemory, 0xdffff000, 0x2000, FALSE},
        {CmResourceTypeMemory, 0xdffff000, 0x1000, TRUE},
        {CmResourceTypePort, 0xcf8, 8, FALSE},
        {CmResourceTypePort, 0xcf4, 8, FALSE},
        {CmResourceTypePort, 0xcf4, 4, TRUE}
    };
    LIST Boot = {0}, Bar = {0};
    ULONGLONG Start;
    ULONG I;

    Board.Parent = &Root;
    Bridge.Parent = &Root;
    Function.Parent = &Bridge;
    HOST_CHECK(AssignRange(&Root, CmResourceTypeMemory, 0x40000000, 0xa0000000, CmResourceShareShared, TRUE));
    HOST_CHECK(AssignRange(&Root, CmResourceTypePort, 0, 0xcf8, CmResourceShareShared, TRUE));
    for (I = 0; I < RTL_NUMBER_OF(Ranges); ++I)
    {
        LIST Fixed = {0};
        UCHAR Type = Ranges[I].Type;
        ULONG Base = Ranges[I].Base, Size = Ranges[I].Length;

        Add(&Fixed, Type, 0, Base, Size);
        Fixed.List.List->InterfaceType = PNPBus;
        Board.BootResources = &Fixed.List;
        HOST_CHECK(IopResDbReserveBoot(&Board, &Fixed.List) == STATUS_SUCCESS);
        HOST_CHECK(AssignRange(&Board, Type, Base, Size, CmResourceShareDeviceExclusive, FALSE) == Ranges[I].Fits);
        IopResDbRelease(&Board);
        Board.BootResources = NULL;
    }

    HOST_CHECK(AssignRange(&Bridge, CmResourceTypeMemory, 0x81000000, 0x100000, CmResourceShareShared, TRUE));
    Add(&Boot, CmResourceTypeMemory, MEMORY, 0x81002000, 0x1000);
    Boot.List.List->InterfaceType = PNPBus;
    HOST_CHECK(IopResDbReserveBoot(&Board, &Boot.List) == STATUS_SUCCESS);
    Add(&Bar, CmResourceTypeMemory, MEMORY, 0x81002000, 0x1000);
    Bar.List.List->InterfaceType = PCIBus;
    Function.BootResources = &Bar.List;
    HOST_CHECK(Pick(&Function, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x81002000);
    Bar.List.List->PartialResourceList.PartialDescriptors->u.Memory.Start.QuadPart = 0x81100000;
    HOST_CHECK(Pick(&Function, CmResourceTypeMemory, MEMORY, 0x81100000, 0x81100fff, 0x1000, &Start) == STATUS_CONFLICTING_ADDRESSES);
    HOST_CHECK(Pick(&Function, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x810ff000);
    Function.BootResources = NULL;
    IopResDbRelease(&Board);
    IopResDbRelease(&Bridge);
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

static VOID
MixedRanges(UCHAR Type, ULONG Base, ULONG Size)
{
    static DEVICE_NODE Root;
    struct { IO_RESOURCE_REQUIREMENTS_LIST List; IO_RESOURCE_DESCRIPTOR Extra[3]; } Data = {0};
    PIO_RESOURCE_DESCRIPTOR Request = Data.List.List->Descriptors;
    PCM_RESOURCE_LIST Assigned = NULL;

    Data.List.InterfaceType = PNPBus;
    Data.List.AlternativeLists = 1;
    Data.List.List->Count = 4;
    Data.List.ListSize = sizeof(Data);
    Request->ShareDisposition = CmResourceShareShared;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(Request, Type, Size, 1, Base, Base + Size - 1)));
    Request[1].Type = CmResourceTypeDevicePrivate;
    Request[1].Flags = 0x6000;
    Request[1].u.DevicePrivate.Data[0] = Type;
    Request[2].Type = CmResourceTypeDevicePrivate;
    Request[2].Flags = 1;
    Request[3].ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(&Request[3], Type, 1, 1, Base, Base)));
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Assigned, &Root, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        HOST_CHECK(Assigned->List->PartialResourceList.Count == 4);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
        Assigned = NULL;
    }
    Data.List.InterfaceType = PCIBus;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Assigned, &Root, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    Data.List.InterfaceType = PNPBus;
    Request[2].Flags = 0;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Assigned, &Root, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    HOST_CHECK(!Allocated);
}

static VOID
ProducerOrder(UCHAR Type, ULONG Base, ULONG Size)
{
    static DEVICE_NODE Root, OtherRoot, Sibling, Other, Child;
    ULONG First = Base + (Type == CmResourceTypeBusNumber ? 0 : Size / 2);
    ULONG I;
    static DRIVER_OBJECT Driver;
    LIST Boot = {0}, Report = {0}, Empty = {0};
    BOOLEAN Conflict;

    Child.Parent = &Root;
    if (Type != CmResourceTypeBusNumber)
    {
        Add(&Boot, Type, 0, Base, Size);
        Boot.List.List->PartialResourceList.PartialDescriptors->ShareDisposition = CmResourceShareShared;
        Root.BootResources = &Boot.List;
    }
    for (I = 0; I < 2; ++I)
    {
        UCHAR Share = I ? CmResourceShareShared : CmResourceShareDeviceExclusive;

        HOST_CHECK(AssignRange(&Sibling, Type, First, 1, Share, FALSE));
        HOST_CHECK(AssignRange(&Root, Type, Base, Size, CmResourceShareShared, TRUE));
        HOST_CHECK(AssignRange(&OtherRoot, Type, Base + Size, Size, CmResourceShareShared, TRUE));
        HOST_CHECK(!AssignRange(&Other, Type, First, 1, CmResourceShareDeviceExclusive, FALSE));
        IopResDbRelease(&Root);
        HOST_CHECK(AssignRange(&Root, Type, Base, Size, CmResourceShareShared, TRUE));
        IopResDbRelease(&Sibling);
        HOST_CHECK(AssignRange(&Sibling, Type, First, 1, Share, FALSE));
        if (Type != CmResourceTypeBusNumber)
        {
            HOST_CHECK(AssignRange(&Child, Type, Base + 2, 1, CmResourceShareDeviceExclusive, FALSE));
            HOST_CHECK(!AssignRange(&Child, Type, Base + Size, 1, CmResourceShareDeviceExclusive, FALSE));
            IopResDbRelease(&Child);
        }
        IopResDbRelease(&Sibling);
        IopResDbRelease(&Root);
        IopResDbRelease(&OtherRoot);
        HOST_CHECK(!Allocated);
    }
    Root.BootResources = NULL;
    if (Type == CmResourceTypeBusNumber)
        return;

    MixedRanges(Type, Base, Size);
    Add(&Report, Type, 0, First, 1);
    Updates = 0;
    HOST_CHECK(IoReportResourceForDetection(&Driver, &Report.List, sizeof(Report), NULL, NULL, 0, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(Updates == 1 && !Depth);
    HOST_CHECK(AssignRange(&Root, Type, Base, Size, CmResourceShareShared, TRUE));
    HOST_CHECK(!AssignRange(&Other, Type, Base, Size, CmResourceShareShared, FALSE));
    IopResDbRelease(&Root);
    FailAfter = 1;
    HOST_CHECK(IoReportResourceUsage(NULL, &Driver, &Boot.List, sizeof(Boot), NULL, NULL, 0, FALSE, &Conflict) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Updates == 1 && !Depth && !Conflict);
    HOST_CHECK(IopResDbCheckList(&Report.List));
    HOST_CHECK(IoReportResourceUsage(NULL, &Driver, &Empty.List, sizeof(Empty), NULL, NULL, 0, FALSE, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(!IopResDbCheckList(&Report.List));
    HOST_CHECK(AssignRange(&Root, Type, Base, Size, CmResourceShareShared, TRUE));
    HOST_CHECK(IoReportResourceUsage(NULL, &Driver, &Report.List, sizeof(Report), NULL, NULL, 0, FALSE, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(IoReportResourceForDetection(&Driver, &Empty.List, sizeof(Empty), NULL, NULL, 0, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(Updates == 4 && !Depth);
    IopResDbRelease(&Root);
    HOST_CHECK(IopResDbReserveBoot(&Sibling, &Report.List) == STATUS_SUCCESS);
    FailAfter = 1;
    HOST_CHECK(IopResDbReserveBoot(&Sibling, &Boot.List) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(IopResDbCheckList(&Report.List));
    FailAfter = 1;
    HOST_CHECK(IopResDbReserve(&Sibling, &Boot.List, &Conflict) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(IopResDbCheckList(&Report.List));
    IopResDbRelease(&Sibling);
    HOST_CHECK(!Allocated);
}

int main(void)
{
    static const ULONGLONG Sizes[] = {0x100000, 2 * GB, 4 * GB, 8 * GB, 16 * GB};
    static DEVICE_NODE Bus, Port, Device, Other;
    BOOLEAN Conflict;
    ULONGLONG Start, Size;
    USHORT Kind;
    ULONG I, Prefetchable;

    IopResDbInitialize();
    IopResDbSeedState = 2;
    BootAllocationFailure();
    ProducerOrder(CmResourceTypeMemory, 0xfed80000, 0x40000);
    ProducerOrder(CmResourceTypePort, 0, 0xcf8);
    ProducerOrder(CmResourceTypeBusNumber, 0, 0x40);
    SecondaryStart();
    BridgeBar();
    ExhaustedPorts();
    ManyWindows();
    FixedBootRanges();
    Port.Parent = &Bus;
    Device.Parent = Other.Parent = &Port;

    for (I = 0; I < RTL_NUMBER_OF(Sizes); ++I)
        for (Prefetchable = 0; Prefetchable < 2; ++Prefetchable)
        {
            LIST Windows = {0}, Boot = {0}, Taken = {0};

            Size = Sizes[I];
            Kind = Prefetchable ? PREFETCH : MEMORY;
            Add(&Windows, CmResourceTypeMemory, MEMORY | WINDOW, 0x82000000, 0x1000000);
            Add(&Windows, CmResourceTypeMemory, PREFETCH | WINDOW, WINDOW_BASE, 64 * GB);
            HOST_CHECK(IopResDbReserve(&Port, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);

            /* The one window of a bridge above 4 GB is the prefetchable one, so the firmware puts any large range there */
            Add(&Boot, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB, Size);
            Device.BootResources = &Boot.List;
            Start = 0;
            HOST_CHECK_MSG(Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB, WINDOW_BASE + 16 * GB + Size - 1, Size, &Start) ==
                               STATUS_SUCCESS && Start == WINDOW_BASE + 16 * GB,
                           "size 0x%llx flags 0x%x: 0x%llx", (unsigned long long)Size, Kind, (unsigned long long)Start);

            /* The setting of the firmware comes first where the device could lie elsewhere too */
            Start = 0;
            if (Prefetchable)
                HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, 0, MAXULONGLONG, Size, &Start) == STATUS_SUCCESS &&
                           Start == WINDOW_BASE + 16 * GB);

            /* Not when another device got it, nor when the requirement leaves it out */
            Start = 0;
            if (Prefetchable)
                HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB + Size, MAXULONGLONG, Size, &Start) == STATUS_SUCCESS &&
                           Start == WINDOW_BASE + 64 * GB - Size);
            Add(&Taken, CmResourceTypeMemory, PREFETCH, WINDOW_BASE + 16 * GB, 0x1000);
            HOST_CHECK(IopResDbReserve(&Other, &Taken.List, &Conflict) == STATUS_SUCCESS && !Conflict);
            HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE + 16 * GB, WINDOW_BASE + 16 * GB + Size - 1, Size, &Start) ==
                       STATUS_CONFLICTING_ADDRESSES);
            if (Prefetchable)
                HOST_CHECK(Pick(&Device, CmResourceTypeMemory, Kind, 0, MAXULONGLONG, Size, &Start) == STATUS_SUCCESS &&
                           Start == WINDOW_BASE + 64 * GB - Size);

            /* Without a setting of the firmware, a range that is not prefetchable stays out of a prefetchable window */
            Device.BootResources = NULL;
            HOST_CHECK(Prefetchable || Pick(&Device, CmResourceTypeMemory, Kind, WINDOW_BASE, WINDOW_BASE + 64 * GB - 1, Size, &Start) ==
                       STATUS_CONFLICTING_ADDRESSES);
            IopResDbRelease(&Other);
            IopResDbRelease(&Port);
            HOST_CHECK(!Allocated);
        }
    return HOST_CHECK_DONE();
}
