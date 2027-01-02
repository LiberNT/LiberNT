/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device behind a bridge keeps the ranges its firmware placed in the bridge's windows, whatever their size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresdb.c"
#include "ntos/io/pnpmgr/pnpresource.c"
#include "ntos/bus/pciwindow.c"
#include "ntos/bus/bus.c"
#include "sdk/lib/drivers/arblib/arblib.c"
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

static PKMUTEX FilterLock;

NTSTATUS LbpFilterMessages(PBUS_DEVICE Device, PULONG_PTR Information)
{
    HOST_CHECK(Device->Lock.OwnerThread == KeGetCurrentThread());
    return STATUS_NOT_SUPPORTED;
}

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
VOID NTAPI ExFreePool(PVOID Block) { ExFreePoolWithTag(Block, 0); }
ULONGLONG NTAPI MmGetPhysicalAddressLimit(VOID) { return 1ULL << 39; }

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (FilterLock && Object == FilterLock)
    {
        HOST_CHECK(!FilterLock->OwnerThread && !Depth);
        FilterLock->OwnerThread = KeGetCurrentThread();
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Object == &IopResourceAssignmentLock && Depth < 2);
    HOST_CHECK(IopResourceAssignmentLock.OwnerThread == (Depth ? KeGetCurrentThread() : NULL));
    ++Depth;
    IopResourceAssignmentLock.OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    if (FilterLock && Mutex == FilterLock)
    {
        HOST_CHECK(FilterLock->OwnerThread == KeGetCurrentThread());
        FilterLock->OwnerThread = NULL;
        return 0;
    }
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
    Status = IopPickOneDescriptor(&Requirement, Node, Node, NULL, 0, FALSE, &Descriptor);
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
    HOST_CHECK(IopPickOneDescriptor(&Request, &Bridge, NULL, Chosen.List.List, 1, FALSE, &Result) == STATUS_SUCCESS);
    HOST_CHECK(Result.u.Memory.Start.QuadPart == 0x81100000);
    Add(&Chosen, CmResourceTypeMemory, WINDOW, 0x81100000, 0x100000);
    Request.Flags |= CM_RESOURCE_MEMORY_PREFETCHABLE;
    HOST_CHECK(IopPickOneDescriptor(&Request, &Bridge, NULL, Chosen.List.List, 2, FALSE, &Result) == STATUS_SUCCESS);
    HOST_CHECK(Result.u.Memory.Start.QuadPart == 0x81000000);
    HOST_CHECK(IopResDbReserve(&Bridge, &Chosen.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x811FF000);
    IopResDbRelease(&Bridge);
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

static VOID
EmptyBridge(VOID)
{
    static DEVICE_NODE Root, Child;
    struct { IO_RESOURCE_REQUIREMENTS_LIST List; IO_RESOURCE_DESCRIPTOR Extra[LBP_WINDOW_REQUESTS]; } Data = {0};
    PIO_RESOURCE_DESCRIPTOR Request = Data.List.List->Descriptors;
    BUS_DEVICE Upstream = {0}, Device = {0};
    PCM_RESOURCE_LIST Assigned = NULL;
    LIST Windows = {0};
    BOOLEAN Conflict;
    IRP Irp = {0};
    IO_STACK_LOCATION Stack = {0};

    Child.Parent = &Root;
    Device.Pci = TRUE;
    Device.Bridge = &Upstream;
    Device.EmptyPortWindow = TRUE;
    Device.PciConfig.u.type1.IOBase = 0xf0;
    Add(&Windows, CmResourceTypeMemory, WINDOW, 0x81000000, 0x200000);
    Add(&Windows, CmResourceTypePort, CM_RESOURCE_PORT_WINDOW_DECODE | CM_RESOURCE_PORT_IO, 0, 0);
    HOST_CHECK(IopResDbReserve(&Root, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    Data.List.InterfaceType = PCIBus;
    Data.List.AlternativeLists = 1;
    Data.List.ListSize = sizeof(Data);
    HOST_CHECK(LbpOfferWindows(&Device, Request, &Data.List.List->Count) == STATUS_SUCCESS);
    HOST_CHECK(Data.List.List->Count <= LBP_WINDOW_REQUESTS);
    HOST_CHECK(Request->Type == CmResourceTypePort && !Request->u.Port.Length);
    HOST_CHECK(Request->Option == IO_RESOURCE_PREFERRED && Request->u.Port.Alignment == 0x1000);
    HOST_CHECK(Data.List.List->Count == 2 && Request[1].Type == CmResourceTypeDevicePrivate);
    Stack.MinorFunction = IRP_MN_FILTER_RESOURCE_REQUIREMENTS;
    Stack.Parameters.FilterResourceRequirements.IoResourceRequirementList = &Data.List;
    Irp.IoStatus.Information = (ULONG_PTR)&Data.List;
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    FilterLock = &Device.Lock;
    Device.EmptyPortWindow = FALSE;
    HOST_CHECK(LbpPdo(&Device, &Irp, &Stack) == STATUS_NOT_SUPPORTED && Request->Type == CmResourceTypePort);
    Device.EmptyPortWindow = TRUE;
    Request->u.Port.Length = 0x1000;
    HOST_CHECK(LbpPdo(&Device, &Irp, &Stack) == STATUS_NOT_SUPPORTED && Request->Type == CmResourceTypePort);
    Request->u.Port.Length = 0;
    Request[1].u.DevicePrivate.Data[1] = 0;
    HOST_CHECK(LbpPdo(&Device, &Irp, &Stack) == STATUS_NOT_SUPPORTED && Request->Type == CmResourceTypePort);
    Request[1].u.DevicePrivate.Data[1] = LBP_FIRST_WINDOW + WindowPort;
    Data.List.ListSize = sizeof(Data.List);
    HOST_CHECK(LbpPdo(&Device, &Irp, &Stack) == STATUS_NOT_SUPPORTED && Request->Type == CmResourceTypePort);
    Data.List.ListSize = sizeof(Data);
    HOST_CHECK(LbpPdo(&Device, &Irp, &Stack) == STATUS_SUCCESS);
    HOST_CHECK(LbpPdo(&Device, &Irp, &Stack) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!FilterLock->OwnerThread);
    FilterLock = NULL;
    HOST_CHECK(Irp.IoStatus.Information == (ULONG_PTR)&Data.List);
    HOST_CHECK(Request->Type == CmResourceTypePort && !Request->u.Port.Length && !Request->Option && Request->u.Port.Alignment == 1);
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Assigned, &Child, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Assigned->List->PartialResourceList;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Items = List->PartialDescriptors;

        HOST_CHECK(List->Count == 2 && Items[0].Type == CmResourceTypeNull);
        HOST_CHECK(List->Count == 2 && Items[0].Flags == (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE));
        HOST_CHECK(List->Count == 2 && Items[1].Type == CmResourceTypeDevicePrivate);
        HOST_CHECK(List->Count == 2 && Items[1].u.DevicePrivate.Data[0] == LBP_PRIVATE_RANGE);
        HOST_CHECK(List->Count == 2 && Items[1].u.DevicePrivate.Data[1] == LBP_FIRST_WINDOW + WindowPort);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

static VOID
CheckEmptyAssignment(UCHAR Type, USHORT Flags, ULONG Tag)
{
    static DEVICE_NODE Root, Child;
    struct { IO_RESOURCE_REQUIREMENTS_LIST List; IO_RESOURCE_DESCRIPTOR Extra[2]; } Data = {0};
    PIO_RESOURCE_DESCRIPTOR Request = Data.List.List->Descriptors;
    PCM_RESOURCE_LIST Assigned = NULL;
    LIST Windows = {0};
    BOOLEAN Conflict;
    NTSTATUS Status;

    Child.Parent = &Root;
    Add(&Windows, CmResourceTypeMemory, WINDOW, 0x81600000, 0x300000);
    Add(&Windows, CmResourceTypePort, CM_RESOURCE_PORT_WINDOW_DECODE | CM_RESOURCE_PORT_IO, 0, 0);
    HOST_CHECK(IopResDbReserve(&Root, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    Data.List.InterfaceType = PCIBus;
    Data.List.BusNumber = 1;
    Data.List.AlternativeLists = 1;
    Data.List.List->Version = Data.List.List->Revision = 1;
    Data.List.List->Count = Tag ? 2 : 1;
    Data.List.ListSize = LBP_REQUEST_HEADER + Data.List.List->Count * sizeof(IO_RESOURCE_DESCRIPTOR);
    Request->Type = Type;
    Request->Flags = Flags;
    if (Tag)
    {
        Request->ShareDisposition = CmResourceShareDeviceExclusive;
        Request->u.Memory.Alignment = Type == CmResourceTypePort ? 1 : 0x100000;
        Request->u.Memory.MaximumAddress.QuadPart = Type == CmResourceTypePort ? MAXUSHORT : -1;
        Request[1].Type = CmResourceTypeDevicePrivate;
        Request[1].ShareDisposition = CmResourceShareDeviceExclusive;
        Request[1].u.DevicePrivate.Data[0] = 1;
        Request[1].u.DevicePrivate.Data[1] = Tag;
    }
    else
    {
        Request->Option = IO_RESOURCE_PREFERRED;
        Request->ShareDisposition = CmResourceShareShared;
        Request->u.Interrupt.MaximumVector = MAXULONG;
    }
    Status = IopFixupResourceListWithRequirements(&Data.List, &Assigned, &Child, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS && Assigned);
    if (!Assigned)
        fprintf(stderr, "Empty request type %u flags %#x failed with %#x\n", Type, Flags, (unsigned)Status);
    if (Assigned)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Assigned->List->PartialResourceList;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;

        HOST_CHECK(List->Count == Data.List.List->Count);
        if (List->Count && (Item->Type || Item->u.Interrupt.Vector != (Tag ? 0 : MAXULONG)))
            fprintf(stderr, "Empty request type %u flags %#x assigned type %u data %x %x %x\n", Type, Flags, Item->Type,
                    (unsigned)Item->u.DevicePrivate.Data[0], (unsigned)Item->u.DevicePrivate.Data[1], (unsigned)Item->u.DevicePrivate.Data[2]);
        HOST_CHECK(List->Count && Item->Type == CmResourceTypeNull && Item->Flags == Flags);
        HOST_CHECK(List->Count && Item->ShareDisposition == Request->ShareDisposition);
        HOST_CHECK(List->Count && !Item->u.Interrupt.Level && Item->u.Interrupt.Vector == (Tag ? 0 : MAXULONG) && !Item->u.Interrupt.Affinity);
        if (Tag)
        {
            HOST_CHECK(List->Count == 2 && Item[1].Type == CmResourceTypeDevicePrivate);
            HOST_CHECK(List->Count == 2 && !memcmp(Item[1].u.DevicePrivate.Data, Request[1].u.DevicePrivate.Data, sizeof(Item[1].u.DevicePrivate.Data)));
        }
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
    if (Tag == 7)
    {
        Request[2] = Request[1];
        Request->u.Memory.MinimumAddress.QuadPart = MmGetPhysicalAddressLimit();
        Request[1] = Request[0];
        Request[1].Option = IO_RESOURCE_ALTERNATIVE;
        Request->u.Memory.Length = 0x100000;
        ++Data.List.List->Count;
        Data.List.ListSize += sizeof(*Request);
        HOST_CHECK(IopFixupResourceListWithRequirements(&Data.List, &Assigned, &Child, NULL) == STATUS_SUCCESS && Assigned);
        if (Assigned)
        {
            PCM_PARTIAL_RESOURCE_LIST List = &Assigned->List->PartialResourceList;

            HOST_CHECK(List->Count == 2 && List->PartialDescriptors[0].Type == CmResourceTypeNull && List->PartialDescriptors[0].Flags == Flags);
            HOST_CHECK(List->Count == 2 && List->PartialDescriptors[1].Type == CmResourceTypeDevicePrivate &&
                       List->PartialDescriptors[1].u.DevicePrivate.Data[1] == Tag);
            ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
        }
    }
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

static VOID
CheckZeroLength(UCHAR Type, USHORT Flags, INTERFACE_TYPE Bus, UCHAR Expected)
{
    static DEVICE_NODE Node;
    IO_RESOURCE_REQUIREMENTS_LIST Data = {0};
    PIO_RESOURCE_DESCRIPTOR Request = Data.List->Descriptors;
    PCM_RESOURCE_LIST Assigned = NULL;

    Data.ListSize = sizeof(Data);
    Data.InterfaceType = Bus;
    Data.AlternativeLists = Data.List->Count = 1;
    Request->Type = Type;
    Request->Flags = Flags;
    Request->ShareDisposition = CmResourceShareDeviceExclusive;
    Request->u.Memory.Alignment = 1;
    Request->u.Memory.MinimumAddress.QuadPart = 0x1000;
    Request->u.Memory.MaximumAddress.QuadPart = MAXUSHORT;
    FailAfter = 1;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data, &Assigned, &Node, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Assigned && !Allocated && !FailAfter);
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data, &Assigned, &Node, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Assigned->List->PartialResourceList;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;

        HOST_CHECK(List->Count == 1 && Item->Type == Expected);
        HOST_CHECK(Item->u.Memory.Start.QuadPart == 0x1000 && !Item->u.Memory.Length);
        HOST_CHECK(Item->ShareDisposition == Request->ShareDisposition);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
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
const GUID GUID_BUS_INTERFACE_STANDARD = {3};
static DEVICE_OBJECT BusPdo;
static ULONG BusReferences, BusQueries, BusTranslations, PlainTranslations;
static BOOLEAN BusMissing, BusRefuses, BusSilent;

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
               Item->Type == CmResourceTypePort || Item->Type == CmResourceTypeMemoryLarge ||
               Item->Type == CmResourceTypeDevicePrivate);
    return Item + 1;
}

static ULONG PlainBus = 1;

BOOLEAN NTAPI
HalTranslateBusAddress(INTERFACE_TYPE Type, ULONG Bus, PHYSICAL_ADDRESS Address, PULONG Space, PPHYSICAL_ADDRESS Cpu)
{
    if (Type == PCIBus)
    {
        HOST_CHECK(Bus == PlainBus);
        ++PlainTranslations;
        Cpu->QuadPart = Address.QuadPart + 0x100000000;
        return TRUE;
    }
    HOST_CHECK(Type == PNPBus && !Bus && !*Space && Address.QuadPart == 0xcf200000);
    *Cpu = Address;
    return TRUE;
}

static VOID NTAPI ReferenceBus(PVOID Context) { ++BusReferences; }

static VOID NTAPI
DereferenceBus(PVOID Context)
{
    HOST_CHECK(Context == &BusReferences && BusReferences == 1);
    --BusReferences;
}

static BOOLEAN NTAPI
TranslateOnBus(PVOID Context, PHYSICAL_ADDRESS Address, ULONG Length, PULONG Space, PPHYSICAL_ADDRESS Cpu)
{
    HOST_CHECK(Context == &BusReferences && BusReferences == 1);
    ++BusTranslations;
    HOST_CHECK(Length == (*Space ? 0x20 : Address.QuadPart == 0x2000 ? 0x1000 : MAXULONG));
    if (BusRefuses)
        return FALSE;
    Cpu->QuadPart = Address.QuadPart + 0x1f00000000;
    *Space = 0;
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

static NTSTATUS
StartedCall(PDEVICE_OBJECT Object, PIO_STACK_LOCATION Stack, PVOID *Information)
{
    PCM_RESOURCE_LIST Raw = Stack->Parameters.StartDevice.AllocatedResources;
    PCM_RESOURCE_LIST Cpu = Stack->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR A, B;

    if (Stack->MinorFunction == IRP_MN_QUERY_INTERFACE)
    {
        PBUS_INTERFACE_STANDARD Interface = (PVOID)Stack->Parameters.QueryInterface.Interface;

        HOST_CHECK(Object == &BusPdo && Stack->MajorFunction == IRP_MJ_PNP);
        HOST_CHECK(IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_BUS_INTERFACE_STANDARD));
        HOST_CHECK(Stack->Parameters.QueryInterface.Size == sizeof(*Interface) && Stack->Parameters.QueryInterface.Version == 1);
        ++BusQueries;
        if (BusMissing)
            return STATUS_NOT_SUPPORTED;
        Interface->Size = sizeof(*Interface);
        Interface->Version = 1;
        Interface->Context = &BusReferences;
        Interface->InterfaceReference = ReferenceBus;
        Interface->InterfaceDereference = DereferenceBus;
        Interface->TranslateBusAddress = BusSilent ? NULL : TranslateOnBus;
        ReferenceBus(Interface->Context);
        return STATUS_SUCCESS;
    }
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

/* A running bridge, the card that arrived behind it and what the PnP manager asked of them */
static struct
{
    DEVICE_NODE Root, Bridge, Card, Sibling;
    DEVICE_OBJECT Object;
    BUS_DEVICE Device;
    CHAR Calls[16];
    ULONG Count, FailStarts, Problem, BridgeProblem, Removals;
    ULONGLONG Length;
    BOOLEAN Refuse;
} Grown;

static NTSTATUS
LargerWindow(PIO_RESOURCE_REQUIREMENTS_LIST *Requests)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List = ExAllocatePoolWithTag(PagedPool, sizeof(*List), TAG_IO_RESOURCE);

    HOST_CHECK(List != NULL);
    RtlZeroMemory(List, sizeof(*List));
    List->ListSize = sizeof(*List);
    List->InterfaceType = PCIBus;
    List->AlternativeLists = List->List->Count = 1;
    List->List->Descriptors->Flags = WINDOW;
    List->List->Descriptors->ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(List->List->Descriptors, CmResourceTypeMemory, Grown.Length, 0x1000000, 0, MAXULONG)));
    *Requests = List;
    return STATUS_SUCCESS;
}

NTSTATUS
IopSynchronousCall(PDEVICE_OBJECT Object, PIO_STACK_LOCATION Stack, PVOID *Information)
{
    if (Object == &Grown.Object)
    {
        HOST_CHECK(Stack->MinorFunction == IRP_MN_FILTER_RESOURCE_REQUIREMENTS || Stack->MinorFunction == IRP_MN_QUERY_INTERFACE);
        return STATUS_NOT_SUPPORTED;
    }
    return StartedCall(Object, Stack, Information);
}

NTSTATUS
PiIrpQueryResourceRequirements(PDEVICE_NODE Node, PIO_RESOURCE_REQUIREMENTS_LIST *Requests)
{
    *Requests = NULL;
    if (Node == &Grown.Bridge)
        return LargerWindow(Requests);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT Object, ULONG Type, ACCESS_MASK Access, PHANDLE Key) { HOST_CHECK(Object == &Grown.Object); return STATUS_OBJECT_NAME_NOT_FOUND; }
NTSTATUS NTAPI PnpDeviceObjectToDeviceInstance(PDEVICE_OBJECT Object, PHANDLE Key, ACCESS_MASK Access) { HOST_CHECK(Object == &Grown.Object); return STATUS_OBJECT_NAME_NOT_FOUND; }

NTSTATUS
PiIrpQueryResources(PDEVICE_NODE Node, PCM_RESOURCE_LIST *Resources)
{
    HOST_CHECK(Node == &Grown.Card);
    *Resources = NULL;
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
        HOST_CHECK(IopResDbCheckBootDescriptor(Boot.List.List->PartialResourceList.PartialDescriptors, NULL, NULL, FALSE));
        HOST_CHECK(!IopResDbCheckBootDescriptor(Boot.List.List->PartialResourceList.PartialDescriptors, NULL, NULL, TRUE));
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

/* The bus number in a resource list does not say which PCI segment it is on, the device's own bus does */
static VOID
SegmentTranslation(VOID)
{
    static DEVICE_NODE Device;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item;
    PCM_RESOURCE_LIST Raw;
    LIST Source = {0};
    NTSTATUS Status;
    ULONG Mode, I;

    Add(&Source, CmResourceTypePort, 0, 0x1000, 0x20);
    Add(&Source, CmResourceTypeMemory, 0, 0x2000, 0x1000);
    Add(&Source, CmResourceTypeMemoryLarge, CM_RESOURCE_MEMORY_LARGE_40, 0x200000000, 0x200000000);
    Source.List.List->InterfaceType = PCIBus;
    Source.List.List->BusNumber = 1;
    for (Mode = 0; Mode < 6; ++Mode)
    {
        BusQueries = BusTranslations = PlainTranslations = 0;
        BusMissing = Mode == 1;
        BusRefuses = Mode == 2;
        BusSilent = Mode == 4;
        Device.PhysicalDeviceObject = Mode == 3 ? NULL : &BusPdo;
        Device.ChildInterfaceType = Mode == 5 ? Internal : PCIBus;
        Raw = ExAllocatePoolZero(PagedPool, sizeof(Source), TAG_IO_RESOURCE);
        HOST_CHECK(Raw != NULL);
        RtlCopyMemory(Raw, &Source, sizeof(Source));
        Status = IopSetDeviceResources(&Device, Raw);
        HOST_CHECK(BusQueries == (Mode != 3 && Mode != 5) && !BusReferences);
        if (Mode == 2)
        {
            HOST_CHECK(Status == STATUS_UNSUCCESSFUL && BusTranslations == 1 && !PlainTranslations && !Allocated);
            continue;
        }
        HOST_CHECK(Status == STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            continue;
        HOST_CHECK(BusTranslations == (Mode ? 0 : 3) && PlainTranslations == (Mode ? 3 : 0));
        HOST_CHECK(!memcmp(Device.ResourceList, &Source, sizeof(Source)));
        Item = Device.ResourceListTranslated->List->PartialResourceList.PartialDescriptors;
        for (I = 0; I < 3; ++I)
            HOST_CHECK(Item[I].u.Generic.Start.QuadPart ==
                       Source.List.List->PartialResourceList.PartialDescriptors[I].u.Generic.Start.QuadPart + (Mode ? 0x100000000 : 0x1f00000000));
        HOST_CHECK(Item[0].Type == (Mode ? CmResourceTypePort : CmResourceTypeMemory));
        ExFreePoolWithTag(Device.ResourceList, TAG_IO_RESOURCE);
        ExFreePoolWithTag(Device.ResourceListTranslated, TAG_IO_RESOURCE);
        Device.ResourceList = Device.ResourceListTranslated = NULL;
        HOST_CHECK(!Allocated);
    }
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
    HOST_CHECK(Pick(&Function, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x810ff000);
    IopResDbRelease(&Board);
    HOST_CHECK(Pick(&Function, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x81002000);
    Bar.List.List->PartialResourceList.PartialDescriptors->u.Memory.Start.QuadPart = 0x81100000;
    HOST_CHECK(Pick(&Function, CmResourceTypeMemory, MEMORY, 0x81100000, 0x81100fff, 0x1000, &Start) == STATUS_CONFLICTING_ADDRESSES);
    HOST_CHECK(Pick(&Function, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x810ff000);
    Function.BootResources = NULL;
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

typedef struct _ORDER_VALUE
{
    IO_RESOURCE_REQUIREMENTS_LIST Value;
    IO_RESOURCE_DESCRIPTOR Extra[5];
} ORDER_VALUE;

static VOID
AddOrder(ORDER_VALUE *Order, UCHAR Type, ULONGLONG Minimum, ULONGLONG Maximum)
{
    PIO_RESOURCE_LIST List = Order->Value.List;
    PIO_RESOURCE_DESCRIPTOR Item = &List->Descriptors[List->Count++];

    Order->Value.AlternativeLists = 1;
    Order->Value.ListSize = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors[List->Count]);
    List->Version = List->Revision = 1;
    Item->Type = Type;
    Item->u.Generic.MinimumAddress.QuadPart = Minimum;
    Item->u.Generic.MaximumAddress.QuadPart = Maximum;
}

static ORDER_VALUE Registry;
static ULONG Opens, RedirectSize;
static BOOLEAN Missing, EmptyReply;

NTSTATUS NTAPI
ZwOpenKey(PHANDLE Key, ACCESS_MASK Mask, POBJECT_ATTRIBUTES Attributes)
{
    *Key = &Registry;
    ++Opens;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Key)
{
    HOST_CHECK(Key == &Registry && Opens == 1);
    --Opens;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Size, PULONG Needed)
{
    static const WCHAR Target[] = L"Other";
    PKEY_VALUE_PARTIAL_INFORMATION Info = Buffer;
    BOOLEAN Link = RedirectSize && wcscmp(Name->Buffer, L"Pci") == 0;
    ULONG Length = Link ? RedirectSize : Registry.Value.ListSize;

    HOST_CHECK(Key == &Registry && Class == KeyValuePartialInformation);
    if (EmptyReply)
        return STATUS_SUCCESS;
    if (!Link && (Missing || (RedirectSize && wcscmp(Name->Buffer, Target) != 0)))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Length;
    if (!Buffer || Size < *Needed)
        return STATUS_BUFFER_TOO_SMALL;
    Info->Type = Link ? REG_SZ : REG_RESOURCE_REQUIREMENTS_LIST;
    Info->DataLength = Length;
    RtlCopyMemory(Info->Data, Link ? (const VOID *)Target : (const VOID *)&Registry, Length);
    return STATUS_SUCCESS;
}

static VOID
ReadOrder(BOOLEAN Success)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Value;
    ULONG Size;

    HOST_CHECK(NT_SUCCESS(ArbReadOrderingValue(L"AllocationOrder", L"Pci", &Value, &Size)) == Success);
    HOST_CHECK(!Opens && !!Value == Success && Size == (Success ? Registry.Value.ListSize : 0));
    if (Value)
    {
        HOST_CHECK(IopValidWindowOrder(Value, Size) && RtlEqualMemory(Value, &Registry, Size));
        ExFreePoolWithTag(Value, TAG_ARBITER);
    }
    HOST_CHECK(!Allocated);
}

static VOID
TestOrderRead(VOID)
{
    AddOrder(&Registry, CmResourceTypeMemory, 0x100000, MAXULONGLONG);
    ReadOrder(TRUE);
    RedirectSize = sizeof(L"Other");
    ReadOrder(TRUE);
    FailAfter = 2;
    ReadOrder(FALSE);
    Missing = TRUE;
    ReadOrder(FALSE);
    Missing = FALSE;
    --RedirectSize;
    ReadOrder(FALSE);
    --RedirectSize;
    ReadOrder(FALSE);
    RedirectSize = 0;
    EmptyReply = TRUE;
    ReadOrder(FALSE);
    EmptyReply = FALSE;
}

static VOID
TestOrderBounds(VOID)
{
    ORDER_VALUE Data = {0};
    PIO_RESOURCE_REQUIREMENTS_LIST Value = &Data.Value;
    ULONGLONG High = MAXULONGLONG, First, Last;
    ULONG Size;

    AddOrder(&Data, CmResourceTypeMemory, 0, 0x7FF);
    AddOrder(&Data, CmResourceTypeMemory, 0x1000, 0x1FFF);
    AddOrder(&Data, CmResourceTypeMemory, 0x1800, 0x2FFF);
    AddOrder(&Data, CmResourceTypePort, 0x3000, 0x3FFF);
    AddOrder(&Data, CmResourceTypeMemory, MAXULONGLONG - 0xFFF, MAXULONGLONG);
    Size = Value->ListSize;
    HOST_CHECK(IopValidWindowOrder(Value, Size));
    HOST_CHECK(!IopValidWindowOrder(NULL, Size));
    HOST_CHECK(!IopValidWindowOrder(Value, 0));
    HOST_CHECK(!IopValidWindowOrder(Value, Size - 1));
    HOST_CHECK(!IopValidWindowOrder(Value, Size + 1));
    Value->ListSize--;
    HOST_CHECK(!IopValidWindowOrder(Value, Size - 1));
    Value->ListSize++;
    Value->AlternativeLists = 2;
    HOST_CHECK(!IopValidWindowOrder(Value, Size));
    Value->AlternativeLists = 1;
    Value->List->Count = MAXULONG;
    HOST_CHECK(!IopValidWindowOrder(Value, Size));
    Value->List->Count = 5;
    Value->List->Revision = 0;
    HOST_CHECK(!IopValidWindowOrder(Value, Size));
    Value->List->Revision = 1;
    Value->List->Descriptors[2].Type = 0xFF;
    HOST_CHECK(!IopValidWindowOrder(Value, Size));
    Value->List->Descriptors[2].Type = CmResourceTypeMemory;
    Value->List->Descriptors[2].u.Memory.MaximumAddress.QuadPart = 0;
    HOST_CHECK(!IopValidWindowOrder(Value, Size));
    Value->List->Descriptors[2].u.Memory.MaximumAddress.QuadPart = 0x2FFF;
    HOST_CHECK(IopNextWindowRange(Value->List, CmResourceTypeMemory, 0, &High, &First, &Last));
    HOST_CHECK(First == 0x3000 && Last == MAXULONGLONG - 0x1000);
    High = 0x2FFF;
    HOST_CHECK(IopNextWindowRange(Value->List, CmResourceTypeMemory, 0, &High, &First, &Last));
    HOST_CHECK(First == 0x800 && Last == 0xFFF);
    High = 0x7FF;
    HOST_CHECK(!IopNextWindowRange(Value->List, CmResourceTypeMemory, 0, &High, &First, &Last));
    High = MAXULONGLONG;
    HOST_CHECK(IopNextWindowRange(Value->List, CmResourceTypePort, 0, &High, &First, &Last));
    HOST_CHECK(First == 0x4000 && Last == MAXULONGLONG);
}

static VOID
TestClosedWindow(VOID)
{
    static DEVICE_NODE Root, Child;
    ORDER_VALUE Data = {0};
    PIO_RESOURCE_DESCRIPTOR Requests = Data.Value.List->Descriptors;
    PCM_RESOURCE_LIST Assigned = NULL;
    LIST Windows = {0};
    BOOLEAN Conflict;

    Child.Parent = &Root;
    Add(&Windows, CmResourceTypeMemory, WINDOW, 0x81000000, 0x100000);
    HOST_CHECK(IopResDbReserve(&Root, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    Data.Value.InterfaceType = PCIBus;
    Data.Value.AlternativeLists = 1;
    Data.Value.ListSize = sizeof(Data);
    Data.Value.List->Count = 2;
    Requests[0].Flags = CM_RESOURCE_PORT_BAR | CM_RESOURCE_PORT_IO;
    Requests[0].Option = IO_RESOURCE_PREFERRED;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(Requests, CmResourceTypePort, 0x100, 1, 0x6000, 0x60FF)));
    Requests[1] = Requests[0];
    Requests[1].Option = IO_RESOURCE_ALTERNATIVE;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(&Requests[1], CmResourceTypePort, 0x100, 0x100, 0, MAXULONG)));
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    Data.Value.List->Count = 3;
    Requests[2].Type = Requests[4].Type = CmResourceTypeDevicePrivate;
    Requests[2].u.DevicePrivate.Data[0] = Requests[4].u.DevicePrivate.Data[0] = LBP_PRIVATE_RANGE;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    Data.Value.List->Count = 5;
    Requests[3].Flags = CM_RESOURCE_MEMORY_BAR;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(&Requests[3], CmResourceTypeMemory, 0x1000, 0x1000, 0, MAXULONG)));
    Data.Value.InterfaceType = Isa;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    Data.Value.InterfaceType = PCIBus;
    Requests[1].u.Port.MinimumAddress.QuadPart = 0x6000;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    Requests[1].u.Port.MinimumAddress.QuadPart = 0;
    Requests[1].u.Port.Length = 0;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    if (Assigned)
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    Requests[1].u.Port.Length = 0x100;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Items = Assigned->List->PartialResourceList.PartialDescriptors;

        HOST_CHECK(Assigned->List->PartialResourceList.Count == 4 && Items[0].Type == CmResourceTypeNull);
        HOST_CHECK(Items[1].Type == CmResourceTypeDevicePrivate && Items[2].u.Memory.Start.QuadPart == 0x810FF000);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
    IopResDbRelease(&Root);
    Add(&Windows, CmResourceTypePort, CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_WINDOW_DECODE, 0x8000, 0x80);
    HOST_CHECK(IopResDbReserve(&Root, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

/* A PCI pin asks for any line, and only the one it is wired to can be given */
static VOID
TestWiredLine(VOID)
{
    static DEVICE_NODE Child, Other;
    ORDER_VALUE Data = {0};
    PIO_RESOURCE_DESCRIPTOR Request = Data.Value.List->Descriptors;
    PCM_RESOURCE_LIST Assigned = NULL;
    LIST Boot = {0}, Held = {0};
    BOOLEAN Conflict;

    Data.Value.InterfaceType = PCIBus;
    Data.Value.AlternativeLists = 1;
    Data.Value.ListSize = sizeof(Data);
    Data.Value.List->Count = 1;
    Request->Type = CmResourceTypeInterrupt;
    Request->ShareDisposition = CmResourceShareShared;
    Request->u.Interrupt.MaximumVector = MAXULONG;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    if (Assigned)
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    Assigned = NULL;
    Add(&Boot, CmResourceTypeMemory, MEMORY, 0x1000, 0x1000);
    Boot.List.List->PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeInterrupt;
    Boot.List.List->PartialResourceList.PartialDescriptors[0].Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
    Boot.List.List->PartialResourceList.PartialDescriptors[0].ShareDisposition = CmResourceShareShared;
    Boot.List.List->PartialResourceList.PartialDescriptors[0].u.Interrupt.Level = 0x23;
    Boot.List.List->PartialResourceList.PartialDescriptors[0].u.Interrupt.Vector = 0x23;
    Boot.List.List->PartialResourceList.PartialDescriptors[0].u.Interrupt.Affinity = (KAFFINITY)-1;
    Child.BootResources = &Boot.List;
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_SUCCESS && Assigned);
    if (Assigned)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Assigned->List->PartialResourceList.PartialDescriptors;

        HOST_CHECK(Assigned->List->PartialResourceList.Count == 1 && Item->Type == CmResourceTypeInterrupt);
        HOST_CHECK(Item->u.Interrupt.Level == 0x23 && Item->u.Interrupt.Vector == 0x23 && Item->ShareDisposition == CmResourceShareShared);
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
        Assigned = NULL;
    }
    Held = Boot;
    Held.List.List->PartialResourceList.PartialDescriptors[0].ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(IopResDbReserve(&Other, &Held.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(IopFixupResourceListWithRequirements(&Data.Value, &Assigned, &Child, NULL) == STATUS_CONFLICTING_ADDRESSES && !Assigned);
    if (Assigned)
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    IopResDbRelease(&Other);
    HOST_CHECK(!Allocated);
}

static VOID
TestAllocationOrder(VOID)
{
    static DEVICE_NODE Root, Child;
    LIST Windows = {0}, Boot = {0};
    ORDER_VALUE Alloc = {0}, Reserved = {0};
    IOP_WINDOW_ORDER Order = {&Alloc.Value, &Reserved.Value};
    CM_FULL_RESOURCE_DESCRIPTOR Pci = {.InterfaceType = PCIBus};
    CM_PARTIAL_RESOURCE_DESCRIPTOR Result;
    IO_RESOURCE_DESCRIPTOR Request = {0};
    BOOLEAN Conflict;
    ULONGLONG Start = 0;
    ULONG Port = CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_WINDOW_DECODE;

    Child.Parent = &Root;
    Add(&Windows, CmResourceTypeMemory, WINDOW, 0xA0000, 0x20000);
    Add(&Windows, CmResourceTypeMemory, WINDOW, 0x80800000, 0x3F800000);
    Add(&Windows, CmResourceTypeMemory, WINDOW, 0x4000000000ULL, 0x4000000000ULL);
    Add(&Windows, CmResourceTypePort, Port, 0, 0xCF8);
    Add(&Windows, CmResourceTypePort, Port, 0xD00, 0xF300);
    HOST_CHECK(IopResDbReserve(&Root, &Windows.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0xBF000);
    AddOrder(&Alloc, CmResourceTypeMemory, 0x100000, MAXULONGLONG);
    AddOrder(&Alloc, CmResourceTypeMemory, 0x80000, 0xDFFFF);
    AddOrder(&Alloc, CmResourceTypePort, 0x500, MAXUSHORT);
    AddOrder(&Reserved, CmResourceTypeMemory, 0xA0000, 0xBFFFF);
    AddOrder(&Reserved, CmResourceTypePort, 0x1000, 0x1FFF);
    WritePointerRelease(&IopWindowOrders[0], &Order);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x7FFFFFF000ULL);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, PREFETCH, 0, MAXULONGLONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x7FFFFFF000ULL);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0xBFFFF000);
    HOST_CHECK(Pick(&Child, CmResourceTypePort, CM_RESOURCE_PORT_IO, 0, MAXUSHORT, 32, &Start) == STATUS_SUCCESS && Start == 0xFFE0);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, 0xFFFFF, 0x4000, &Start) == STATUS_SUCCESS && Start == 0xBC000);
    Add(&Boot, CmResourceTypeMemory, MEMORY, 0xB0000, 0x4000);
    Child.BootResources = &Boot.List;
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, 0x4000, &Start) == STATUS_SUCCESS && Start == 0xB0000);
    Child.BootResources = NULL;
    AddOrder(&Reserved, CmResourceTypeMemory, 0xA0000000, 0xAFFFFFFF);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, 0xAFFFFFFF, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x9FFFF000);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0xBFFFF000);
    Alloc.Value.List->Descriptors[0].u.Memory.MaximumAddress.QuadPart = 0x90FFFFFF;
    AddOrder(&Alloc, CmResourceTypeMemory, 0x90000000, MAXULONGLONG);
    HOST_CHECK(Pick(&Child, CmResourceTypeMemory, MEMORY, 0, MAXULONGLONG, 0x1000, &Start) == STATUS_SUCCESS && Start == 0x90FFF000);
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(&Request, CmResourceTypeMemory, 0x1000, 0x1000, 0, MAXULONGLONG)));
    HOST_CHECK(IopPickOneDescriptor(&Request, &Child, NULL, &Pci, 0, FALSE, &Result) == STATUS_SUCCESS && Result.u.Memory.Start.QuadPart == 0xBF000);
    WritePointerRelease(&IopWindowOrders[1], &Order);
    HOST_CHECK(IopPickOneDescriptor(&Request, &Child, NULL, &Pci, 0, FALSE, &Result) == STATUS_SUCCESS && Result.u.Memory.Start.QuadPart == 0x90FFF000);
    WritePointerRelease(&IopWindowOrders[1], NULL);
    AddOrder(&Reserved, CmResourceTypePort, 0x500, MAXUSHORT);
    HOST_CHECK(Pick(&Child, CmResourceTypePort, CM_RESOURCE_PORT_IO, 0, MAXUSHORT, 32, &Start) == STATUS_SUCCESS && Start == 0x4E0);
    WritePointerRelease(&IopWindowOrders[0], NULL);
    IopResDbRelease(&Root);
    HOST_CHECK(!Allocated);
}

PDEVICE_NODE IopRootDeviceNode;
static LONG References, Removals;

BOOLEAN LbpPciRoot(PBUS_DEVICE Device) { return Device->Names != NULL; }

NTSTATUS NTAPI
IoAcquireRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{
    if (Lock->Common.Removed)
        return STATUS_DELETE_PENDING;
    ++Removals;
    return STATUS_SUCCESS;
}

VOID NTAPI IoReleaseRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size) { --Removals; }

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { return ++References; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return --References; }

NTSTATUS
IopTraverseDeviceTree(PDEVICETREE_TRAVERSE_CONTEXT Context)
{
    PDEVICE_NODE Node;

    HOST_CHECK(Context->FirstDeviceNode == IopRootDeviceNode);
    for (Node = IopRootDeviceNode; Node; Node = Node->Child)
        if (Context->Action(Node, Context->Context) == STATUS_UNSUCCESSFUL)
            break;
    return STATUS_SUCCESS;
}

static ULONGLONG
PickOnBus(INTERFACE_TYPE Type, ULONG Number, UCHAR Kind, ULONG Length, ULONG Maximum)
{
    IO_RESOURCE_REQUIREMENTS_LIST List = {.ListSize = sizeof(List), .InterfaceType = Type, .BusNumber = Number, .AlternativeLists = 1, .List[0].Count = 1};
    PCM_RESOURCE_LIST Assigned = NULL;
    ULONGLONG Start = 0;
    LONG Before = Allocated;

    List.List[0].Descriptors[0].ShareDisposition = CmResourceShareDeviceExclusive;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(List.List[0].Descriptors, Kind, Length, Length, 0, Maximum)));
    if (IopFixupResourceListWithRequirements(&List, &Assigned, NULL, &List) == STATUS_SUCCESS && Assigned)
    {
        Start = (ULONGLONG)Assigned->List->PartialResourceList.PartialDescriptors->u.Generic.Start.QuadPart;
        ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
    }
    HOST_CHECK(Allocated == Before && !References && !Removals);
    return Start;
}

#define CheckPick(Type, Number, Kind, Length, Maximum, Expected) \
    do { ULONGLONG Got_ = PickOnBus(Type, Number, Kind, Length, Maximum); \
         HOST_CHECK_MSG(Got_ == (Expected), "bus %x got %llx", (unsigned)(Number), (unsigned long long)Got_); } while (0)

/* A range asked for on a PCI bus without a device node comes from the windows of the host bridge above the bus, as on Windows 11 */
static VOID
UnenumeratedFunction(VOID)
{
    static DRIVER_EXTENSION Extension = {.AddDevice = LbpAddAcpi};
    static DRIVER_OBJECT Driver = {.DriverExtension = &Extension}, Foreign;
    static BUS_DEVICE RootDevice, BridgeDevice = {.Pci = TRUE};
    static DEVICE_OBJECT Objects[3] = {{.DriverObject = &Foreign}, {.DriverObject = &Driver, .DeviceExtension = &RootDevice},
                                       {.DriverObject = &Driver, .DeviceExtension = &BridgeDevice}};
    static DEVICE_NODE System, Root, Bridge;
    LIST Aperture = {0}, Window = {0};
    BOOLEAN Conflict;

    System.PhysicalDeviceObject = &Objects[0];
    System.ChildInterfaceType = InterfaceTypeUndefined;
    Root.PhysicalDeviceObject = &Objects[1];
    Root.ChildInterfaceType = Internal;
    Bridge.PhysicalDeviceObject = &Objects[2];
    Bridge.ChildInterfaceType = PCIBus;
    System.Child = &Root;
    Root.Parent = &System;
    Root.Child = &Bridge;
    Bridge.Parent = &Root;
    RootDevice.Names = (PVOID)&RootDevice;
    BridgeDevice.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    BridgeDevice.PciConfig.u.type1.SecondaryBus = 1;
    Add(&Aperture, CmResourceTypeMemory, WINDOW, 0x40000000, 0x1000000);
    Add(&Aperture, CmResourceTypePort, CM_RESOURCE_PORT_WINDOW_DECODE, 0x4000, 0x1000);
    Add(&Window, CmResourceTypeMemory, WINDOW, 0x40F00000, 0x100000);
    HOST_CHECK(IopResDbReserve(&Root, &Aperture.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    HOST_CHECK(IopResDbReserve(&Bridge, &Window.List, &Conflict) == STATUS_SUCCESS && !Conflict);

    CheckPick(PCIBus, 0, CmResourceTypeMemory, 0x1000, MAXULONG, 0xFFFFF000);
    IopRootDeviceNode = &System;
    CheckPick(PCIBus, 0, CmResourceTypeMemory, 0x1000, MAXULONG, 0x40EFF000);
    CheckPick(PCIBus, 0, CmResourceTypePort, 0x10, MAXUSHORT, 0x4FF0);
    CheckPick(PCIBus, 1, CmResourceTypeMemory, 0x1000, MAXULONG, 0x40EFF000);
    CheckPick(PCIBus, 0, CmResourceTypeMemory, 0x1000000, MAXULONG, 0);
    CheckPick(Internal, 0, CmResourceTypeMemory, 0x1000, MAXULONG, 0xFFFFF000);
    CheckPick(PCIBus, 0x77, CmResourceTypeMemory, 0x1000, MAXULONG, 0xFFFFF000);
    CheckPick(PCIBus, 0x100, CmResourceTypeMemory, 0x1000, MAXULONG, 0xFFFFF000);
    BridgeDevice.RemoveLock.Common.Removed = TRUE;
    CheckPick(PCIBus, 1, CmResourceTypeMemory, 0x1000, MAXULONG, 0xFFFFF000);
    BridgeDevice.RemoveLock.Common.Removed = FALSE;
    Bridge.Flags = DNF_DEVICE_GONE;
    CheckPick(PCIBus, 1, CmResourceTypeMemory, 0x1000, MAXULONG, 0xFFFFF000);
    IopRootDeviceNode = NULL;
    IopResDbRelease(&Bridge);
    IopResDbRelease(&Root);
}

static VOID
Call(CHAR Name)
{
    HOST_CHECK(Grown.Count < sizeof(Grown.Calls) - 1 && !Depth);
    Grown.Calls[Grown.Count++] = Name;
}

NTSTATUS PiIrpQueryStopDevice(PDEVICE_NODE Node) { HOST_CHECK(Node == &Grown.Bridge); Call('Q'); return Grown.Refuse ? STATUS_DEVICE_BUSY : STATUS_SUCCESS; }
NTSTATUS PiIrpCancelStopDevice(PDEVICE_NODE Node) { HOST_CHECK(Node == &Grown.Bridge); Call('C'); return STATUS_SUCCESS; }
NTSTATUS PiIrpStopDevice(PDEVICE_NODE Node) { HOST_CHECK(Node == &Grown.Bridge); Call('S'); return STATUS_SUCCESS; }

static NTSTATUS
StartNode(PDEVICE_NODE Node)
{
    HOST_CHECK(Node->ResourceList && Node->ResourceListTranslated && Node->ResourceList != Node->ResourceListTranslated);
    Call(Node == &Grown.Bridge ? 'B' : 'D');
    if (Node != &Grown.Bridge || !Grown.FailStarts)
        return STATUS_SUCCESS;
    --Grown.FailStarts;
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}

static VOID
CompleteNode(PDEVICE_NODE Node, NTSTATUS Status)
{
    HOST_CHECK(Node == &Grown.Card && Node->State == DeviceNodeStartPending && NT_SUCCESS(Status));
    Node->State = DeviceNodeStarted;
}

VOID
PiQueueDeviceAction(PDEVICE_OBJECT Object, DEVICE_ACTION Action, PKEVENT Event, NTSTATUS *Status)
{
    HOST_CHECK(Object == Grown.Bridge.PhysicalDeviceObject && Action == PiActionRemoveDevice && !Event && !Status);
    ++Grown.Removals;
}

NTSTATUS IopUpdateResourceMapForPnPDevice(PDEVICE_NODE Node) { HOST_CHECK(Node == &Grown.Bridge); return STATUS_SUCCESS; }

#define PiIrpStartDevice StartNode
#define IopUpdateControlKeyWithResources(Node) HOST_CHECK((Node) == &Grown.Bridge)
#define PiCompleteStartDevice CompleteNode
#define PipDeviceAwaitsProviders(Object, Kind) FALSE
#define PiAsyncStartAllowed(Node) FALSE
#define PiDispatchDeviceRequest(Node, Minor, Walk, IoStatus) FALSE
#define PiRemoveFailedStack(Node) HOST_CHECK((Node) == &Grown.Card)
#define IopDeviceNodeSetUserFlag(Node, Flag) HOST_CHECK((Flag) == DNUF_NEED_RESTART)
#define PiSetDevNodeProblem(Node, Code) ((Node) == &Grown.Card ? (Grown.Problem = (Code)) : (Grown.BridgeProblem = (Code)))
#define PiSetDevNodeProblemStatus(Node, Code, Status) PiSetDevNodeProblem(Node, Code)
#define PiSetDevNodeState(Node, New) ((Node)->State = (New))
#include "start_child.h"

static ULONGLONG
Held(PDEVICE_NODE Node, PULONGLONG Length)
{
    PCM_RESOURCE_LIST List = Node->ResourceList;
    ULONGLONG Start = 0;

    HOST_CHECK(List && List->List->PartialResourceList.Count == 1);
    *Length = List ? RtlCmDecodeMemIoResource(List->List->PartialResourceList.PartialDescriptors, &Start) : 0;
    return Start;
}

/* A card that does not fit behind a running bridge has the bridge stopped, its window picked again and started */
static VOID
RunningBridge(ULONG Case)
{
    static const PCSTR Calls[] = {"QSBD", "QC", "QSBB", "QSBB", "", "QC", "D"};
    IO_RESOURCE_REQUIREMENTS_LIST Request = {.ListSize = sizeof(Request), .InterfaceType = PCIBus, .AlternativeLists = 1, .List[0].Count = 1};
    LIST Aperture = {0}, Window = {0};
    PCM_RESOURCE_LIST Old[2];
    BOOLEAN Conflict, Fits = Case == 0 || Case == 6;
    ULONGLONG Start, Length, Card;
    LONG Before = Allocated;

    PlainBus = 0;
    RtlZeroMemory(&Grown, sizeof(Grown));
    Grown.Length = Case == 5 ? 0x40000000 : 0x1000000;
    Grown.Refuse = Case == 1;
    Grown.FailStarts = Case == 2 ? 1 : Case == 3 ? 2 : 0;
    Grown.Root.State = Grown.Bridge.State = DeviceNodeStarted;
    Grown.Root.Child = &Grown.Bridge;
    Grown.Bridge.Parent = &Grown.Root;
    Grown.Bridge.Child = &Grown.Card;
    Grown.Bridge.PhysicalDeviceObject = Grown.Card.PhysicalDeviceObject = &Grown.Object;
    Grown.Card.Parent = Grown.Sibling.Parent = &Grown.Bridge;
    Grown.Card.State = DeviceNodeDriversAdded;
    Grown.Card.Sibling = &Grown.Sibling;
    Add(&Aperture, CmResourceTypeMemory, WINDOW, 0x40000000, 0x10000000);
    HOST_CHECK(IopResDbReserve(&Grown.Root, &Aperture.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    Window.List.List->InterfaceType = PCIBus;
    Add(&Window, CmResourceTypeMemory, WINDOW, 0x40100000, 0x100000);
    HOST_CHECK(IopResDbReserve(&Grown.Bridge, &Window.List, &Conflict) == STATUS_SUCCESS && !Conflict);
    for (ULONG I = 0; I < 2; ++I)
    {
        Old[I] = ExAllocatePoolWithTag(PagedPool, sizeof(CM_RESOURCE_LIST), TAG_IO_RESOURCE);
        RtlCopyMemory(Old[I], &Window.List, sizeof(CM_RESOURCE_LIST));
    }
    Grown.Bridge.ResourceList = Old[0];
    Grown.Bridge.ResourceListTranslated = Old[1];
    if (Case == 4)
        Grown.Sibling.ResourceList = &Window.List;
    Request.List->Descriptors->Flags = CM_RESOURCE_MEMORY_BAR;
    Request.List->Descriptors->ShareDisposition = CmResourceShareDeviceExclusive;
    Length = Case == 6 ? 0x1000 : 0x1000000;
    HOST_CHECK(NT_SUCCESS(RtlIoEncodeMemIoResource(Request.List->Descriptors, CmResourceTypeMemory, Length, Length, 0, MAXULONG)));
    Grown.Card.ResourceRequirements = &Request;

    PiProcessStartDevice(&Grown.Card, TRUE);

    HOST_CHECK_MSG(!strcmp(Grown.Calls, Calls[Case]), "case %u calls %s", Case, Grown.Calls);
    HOST_CHECK(Grown.Problem == (Fits ? 0 : CM_PROB_NORMAL_CONFLICT) && (Grown.Card.State == DeviceNodeStarted) == Fits);
    HOST_CHECK(Grown.BridgeProblem == (Case == 3 ? CM_PROB_FAILED_START : 0) && Grown.Removals == (Case == 3));
    Start = Held(&Grown.Bridge, &Length);
    if (Case)
        HOST_CHECK(Grown.Bridge.ResourceList == Old[0] && Grown.Bridge.ResourceListTranslated == Old[1]);
    else
    {
        HOST_CHECK(Length == 0x1000000 && !(Start & 0xFFFFFF) && Start >= 0x40000000 && Start + Length <= 0x50000000);
        Card = Held(&Grown.Card, &Length);
        HOST_CHECK(Card == Start && Length == 0x1000000);
    }
    Start = 0;
    HOST_CHECK(Pick(&Grown.Sibling, CmResourceTypeMemory, MEMORY, 0, MAXULONG, 0x1000, &Start) == (Case ? STATUS_SUCCESS : STATUS_CONFLICTING_ADDRESSES));
    HOST_CHECK(!Case || (Start >= 0x40100000 && Start < 0x40200000));

    IopResDbRelease(&Grown.Card);
    IopResDbRelease(&Grown.Bridge);
    IopResDbRelease(&Grown.Root);
    if (Grown.Bridge.ResourceRequirements)
        ExFreePool(Grown.Bridge.ResourceRequirements);
    for (ULONG I = 0; I < 2; ++I)
    {
        PDEVICE_NODE Node = I ? &Grown.Card : &Grown.Bridge;

        if (Node->ResourceList)
            ExFreePool(Node->ResourceList);
        if (Node->ResourceListTranslated)
            ExFreePool(Node->ResourceListTranslated);
    }
    PlainBus = 1;
    PlainTranslations = 0;
    HOST_CHECK_MSG(Allocated == Before, "case %u leaves %d", Case, Allocated - Before);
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
    TestOrderRead();
    TestOrderBounds();
    TestAllocationOrder();
    TestClosedWindow();
    TestWiredLine();
    UnenumeratedFunction();
    for (I = 0; I < 7; ++I)
        RunningBridge(I);
    BootAllocationFailure();
    ProducerOrder(CmResourceTypeMemory, 0xfed80000, 0x40000);
    ProducerOrder(CmResourceTypePort, 0, 0xcf8);
    ProducerOrder(CmResourceTypeBusNumber, 0, 0x40);
    SecondaryStart();
    SegmentTranslation();
    BridgeBar();
    EmptyBridge();
    CheckEmptyAssignment(CmResourceTypeMemory, WINDOW | PREFETCH, 8);
    CheckEmptyAssignment(CmResourceTypePort, CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE, 9);
    CheckEmptyAssignment(CmResourceTypeNull, 0, 0);
    CheckZeroLength(CmResourceTypeMemory, CM_RESOURCE_MEMORY_BAR, PCIBus, CmResourceTypeMemory);
    CheckZeroLength(CmResourceTypeMemoryLarge, CM_RESOURCE_MEMORY_LARGE_40, PCIBus, CmResourceTypeMemory);
    CheckZeroLength(CmResourceTypePort, CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_BAR, PCIBus, CmResourceTypePort);
    CheckZeroLength(CmResourceTypeMemory, WINDOW, PNPBus, CmResourceTypeMemory);
    CheckEmptyAssignment(CmResourceTypeMemoryLarge, WINDOW | PREFETCH | CM_RESOURCE_MEMORY_LARGE_40, 8);
    CheckEmptyAssignment(CmResourceTypeMemory, WINDOW, 7);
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
