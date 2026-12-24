/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firmware namespace, resource discovery and interrupt links
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <libernt/drivers/acpi/acpi.h>
#include <libernt/hiberfil.h>
#include <oprghdlr.h>

typedef struct _BUS_BLOCK
{
    SINGLE_LIST_ENTRY Link;
    SIZE_T Used, Capacity;
    ULONGLONG Data[1];
} BUS_BLOCK;

static KMUTEX LbpAmlMutex;
static KEVENT LbpPowerChanged;
static BUS_HEAP LbpNamespaceHeap;
static AML_NODE *LbpNamespace;
static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static volatile LONG LbpRouteCount;

typedef enum
{
    BusWaiting, BusGranted, BusTimedOut, BusCancelled, BusRemoving
} BUS_WAIT_STATE;

typedef struct _BUS_WAIT
{
    LIST_ENTRY Link;
    PBUS_DEVICE Device;
    AML_NODE *Object;
    AML_CONTEXT *Context;
    KEVENT Event;
    volatile LONG State;
} BUS_WAIT;

static LIST_ENTRY LbpWaiters = {&LbpWaiters, &LbpWaiters};
static ULONG LbpSerialCalls;

static VOID LbpUpdateSerial(PBUS_DEVICE Device, BOOLEAN Available);

typedef struct _BUS_TABLE_RANGE
{
    uint64_t Address, Length;
} BUS_TABLE_RANGE;

static BUS_TABLE_RANGE *LbpTableRanges;
static ULONG LbpRangeCount;

static VOID
LbpCaptureTableRanges(PLOADER_PARAMETER_BLOCK Loader)
{
    PEFI_FIRMWARE_INFORMATION Information;
    LNT_EFI_MEMORY_DESCRIPTOR Entry;
    ULONG Offset, Size, Stride;
    PUCHAR Map;

    ASSERT(!LbpRangeCount);
    if (!Loader || !Loader->FirmwareInformation.FirmwareTypeEfi)
        return;
    Information = &Loader->FirmwareInformation.u.EfiInformation;
    Map = Information->EfiMemoryMap;
    Size = Information->EfiMemoryMapSize;
    Stride = Information->EfiMemoryMapDescriptorSize;
    if (!Map || Stride < sizeof(Entry) || Stride > Size || Size % Stride)
        return;
    LbpTableRanges = ExAllocatePoolWithTag(PagedPool, (Size / Stride) * sizeof(*LbpTableRanges), BUS_TAG);
    if (!LbpTableRanges)
        return;
    for (Offset = 0; Offset < Size; Offset += Stride)
    {
        RtlCopyMemory(&Entry, Map + Offset, sizeof(Entry));
        /* ACPI 6.6 section 19.6.77 restricts Load to EfiReservedMemoryType and EfiACPIMemoryNVS. */
        if ((Entry.Type != 0 && Entry.Type != 10) || !Entry.NumberOfPages ||
            Entry.NumberOfPages > (UINT64_MAX - Entry.PhysicalStart) / 4096)
            continue;
        ASSERT(LbpRangeCount < Size / Stride);
        LbpTableRanges[LbpRangeCount].Address = Entry.PhysicalStart;
        LbpTableRanges[LbpRangeCount].Length = Entry.NumberOfPages * 4096;
        ++LbpRangeCount;
    }
}

static int
LbpReadTable(uint64_t Address, uint8_t *Data, uint32_t Size)
{
    PHYSICAL_ADDRESS Physical;
    BUS_TABLE_RANGE *Range;
    PVOID Mapping;
    ULONG I;

    PAGED_CODE();
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Size > 0);
    for (I = 0; I < LbpRangeCount; ++I)
    {
        Range = &LbpTableRanges[I];
        if (Address < Range->Address || Size > Range->Length || Address - Range->Address > Range->Length - Size)
            continue;
        Physical.QuadPart = (LONGLONG)Address;
        Mapping = MmMapIoSpace(Physical, Size, MmNonCached);
        if (!Mapping)
            return 0;
        RtlCopyMemory(Data, Mapping, Size);
        MmUnmapIoSpace(Mapping, Size);
        return 1;
    }
    return 0;
}

static const uint8_t *
LbpFindTable(unsigned Index, size_t *Size)
{
    PDESCRIPTION_HEADER Header = LbpFirmwareTable(Index);

    C_ASSERT(sizeof(DESCRIPTION_HEADER) == 36);
    C_ASSERT(FIELD_OFFSET(FACS, Length) == FIELD_OFFSET(DESCRIPTION_HEADER, Length));
    if (!Header && (!Index || LbpFirmwareTable(Index - 1)))
        Header = LbpFirmwareControl();
    if (!Header)
        return NULL;
    *Size = Header->Length;
    return (const uint8_t *)Header;
}

static void *
LbpAllocateTable(size_t Size)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    return ExAllocatePoolWithTag(PagedPool, Size, BUS_TAG);
}

static void
LbpFreeTable(void *Block)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ExFreePoolWithTag(Block, BUS_TAG);
}

static int
LbpCanUnload(AML_CONTEXT *Context)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    return (Context->Invocation || Context->EventDevice) && KeReadStateMutant(&LbpAmlMutex) == 0 && !LbpSerialCalls && IsListEmpty(&LbpWaiters);
}

static AML_TABLES LbpTables = {
    .Allocate = LbpAllocateTable, .Free = LbpFreeTable, .Find = LbpFindTable,
    .Read = LbpReadTable, .CanUnload = LbpCanUnload, .Changed = LbpTablesChanged
};

VOID
LbpInitializeAml(VOID)
{
    KeInitializeMutex(&LbpAmlMutex, 0);
    KeInitializeEvent(&LbpPowerChanged, NotificationEvent, FALSE);
    LbpInitializeCooling();
    LbpInitializeEvents();
    LbpInitializeWake();
    LbpCaptureTableRanges(KeLoaderBlock);
}

VOID
LbpAcquireAml(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&LbpAmlMutex, Executive, KernelMode, FALSE, NULL);
}

BOOLEAN
LbpAmlOwned(VOID)
{
    return LbpAmlMutex.OwnerThread == KeGetCurrentThread();
}

VOID
LbpReleaseAml(VOID)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if ((LbpTables.Retired || LbpTables.Saved) && KeReadStateMutant(&LbpAmlMutex) == 0 && !LbpSerialCalls && IsListEmpty(&LbpWaiters) &&
        !LbpNotificationsPending())
        AmlReclaimTables(&LbpTables);
    KeReleaseMutex(&LbpAmlMutex, FALSE);
}

AML_NODE *
LbpFirmwareRoot(VOID)
{
    ASSERT(LbpAmlOwned());
    return LbpNamespace;
}

BOOLEAN
LbpSuspendAml(VOID)
{
    ASSERT(LbpAmlOwned());
    if (KeReadStateMutant(&LbpAmlMutex) != 0 || LbpSerialCalls == MAXULONG)
        return FALSE;
    ++LbpSerialCalls;
    LbpReleaseAml();
    return TRUE;
}

VOID
LbpResumeAml(VOID)
{
    LbpAcquireAml();
    ASSERT(LbpSerialCalls > 0);
    --LbpSerialCalls;
}

static BOOLEAN
LbpFinishWait(BUS_WAIT *Wait, BUS_WAIT_STATE State)
{
    LONG Previous;

    ASSERT(State != BusWaiting);
    Previous = InterlockedCompareExchange(&Wait->State, State, BusWaiting);
    ASSERT(Previous >= BusWaiting && Previous <= BusRemoving);
    if (Previous != BusWaiting)
        return FALSE;
    KeSetEvent(&Wait->Event, IO_NO_INCREMENT, FALSE);
    return TRUE;
}

static VOID NTAPI
LbpCancelWait(PDEVICE_OBJECT Object, PIRP Irp)
{
    BUS_WAIT *Wait = Irp->Tail.Overlay.DriverContext[0];

    UNREFERENCED_PARAMETER(Object);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Wait != NULL);
    LbpFinishWait(Wait, BusCancelled);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
}

VOID
LbpStopAml(PBUS_DEVICE Device, BOOLEAN Stopping)
{
    PLIST_ENTRY Link;

    LbpAcquireAml();
    Device->AmlStopping = Stopping;
    if (Stopping)
    {
        for (Link = LbpWaiters.Flink; Link != &LbpWaiters; Link = Link->Flink)
        {
            BUS_WAIT *Wait = CONTAINING_RECORD(Link, BUS_WAIT, Link);
            if (Wait->Device == Device || Wait->Device->Parent == Device)
                LbpFinishWait(Wait, BusRemoving);
        }
        if (Device->SerialReady || Device->SerialThread)
            LbpUpdateSerial(Device, FALSE);
    }
    LbpReleaseAml();
}

static VOID
LbpStopGpioWaits(PBUS_DEVICE Device)
{
    PLIST_ENTRY Link;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    for (Link = LbpWaiters.Flink; Link != &LbpWaiters; Link = Link->Flink)
    {
        BUS_WAIT *Wait = CONTAINING_RECORD(Link, BUS_WAIT, Link);
        if (Wait->Context->EventDevice == Device)
            LbpFinishWait(Wait, BusRemoving);
    }
}

static AML_CONTEXT *
LbpWakeAml(AML_NODE *Object)
{
    PLIST_ENTRY Link;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    for (Link = LbpWaiters.Flink; Link != &LbpWaiters; Link = Link->Flink)
    {
        BUS_WAIT *Wait = CONTAINING_RECORD(Link, BUS_WAIT, Link);
        if (Wait->Object == Object && LbpFinishWait(Wait, BusGranted))
            return Wait->Context;
    }
    return NULL;
}

static AML_WAIT_RESULT
LbpWaitAml(AML_CONTEXT *Context, AML_NODE *Object, unsigned Timeout)
{
    PIRP Irp = Context->Invocation;
    BUS_WAIT Wait = {0};
    KIRQL Irql;
    PVOID Saved = NULL;
    PDRIVER_CANCEL Cancel;
    NTSTATUS Status;
    LARGE_INTEGER Interval;
    LONG State;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Timeout && (!Object || Timeout <= MAXUSHORT));
    ASSERT(!Irp || !Context->EventDevice);
    if ((!Irp && !Context->EventDevice) || KeReadStateMutant(&LbpAmlMutex) != 0)
    {
        Context->Error = AmlUnsupported;
        return AmlWaitFailed;
    }
    Wait.Device = Irp ? IoGetCurrentIrpStackLocation(Irp)->DeviceObject->DeviceExtension : Context->EventDevice;
    if ((!Irp && !Wait.Device->Fdo && !Wait.Device->GpioAccess) || Wait.Device->AmlStopping || (Wait.Device->Parent && Wait.Device->Parent->AmlStopping))
    {
        Context->Error = AmlRemoving;
        return AmlWaitFailed;
    }
    Wait.Context = Context;
    Wait.Object = Object;
    KeInitializeEvent(&Wait.Event, NotificationEvent, FALSE);
    if (Irp)
    {
        IoAcquireCancelSpinLock(&Irql);
        if (Irp->Cancel || Irp->CancelRoutine)
        {
            AML_ERROR Error = Irp->Cancel ? AmlCancelled : AmlUnsupported;
            IoReleaseCancelSpinLock(Irql);
            Context->Error = Error;
            return AmlWaitFailed;
        }
        Saved = Irp->Tail.Overlay.DriverContext[0];
        Irp->Tail.Overlay.DriverContext[0] = &Wait;
        Cancel = IoSetCancelRoutine(Irp, LbpCancelWait);
        ASSERT(!Cancel);
        IoReleaseCancelSpinLock(Irql);
    }
    InsertTailList(&LbpWaiters, &Wait.Link);
    LbpReleaseAml();
    Interval.QuadPart = -(LONGLONG)Timeout * 10000;
    Status = KeWaitForSingleObject(&Wait.Event, Executive, KernelMode, FALSE, Object && Timeout == MAXUSHORT ? NULL : &Interval);
    if (Status != STATUS_SUCCESS)
        LbpFinishWait(&Wait, Status == STATUS_TIMEOUT ? BusTimedOut : BusCancelled);
    if (Irp)
    {
        IoAcquireCancelSpinLock(&Irql);
        Cancel = IoSetCancelRoutine(Irp, NULL);
        ASSERT(Cancel == LbpCancelWait || (!Cancel && Irp->Cancel));
        ASSERT(Irp->Tail.Overlay.DriverContext[0] == &Wait);
        Irp->Tail.Overlay.DriverContext[0] = Saved;
        IoReleaseCancelSpinLock(Irql);
    }
    LbpAcquireAml();
    RemoveEntryList(&Wait.Link);
    State = ReadAcquire(&Wait.State);
    ASSERT(State != BusWaiting);
    if (State == BusGranted)
        return AmlWaitGranted;
    if (State == BusTimedOut)
        return AmlWaitTimedOut;
    Context->Error = State == BusRemoving ? AmlRemoving : AmlCancelled;
    return AmlWaitFailed;
}

VOID
LbpRequestCheck(PBUS_DEVICE Bus)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (Bus && Bus->Node && Bus->Node->Binding == Bus && !Bus->Rescan)
    {
        ASSERT(Bus->Fdo && !Bus->Pci);
        Bus->Rescan = TRUE;
        IoInvalidateDeviceRelations(Bus->Physical, BusRelations);
    }
}

static int
LbpFatal(uint8_t Type, uint32_t Code, uint64_t Argument)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    DPRINT1("ACPI: firmware Fatal type %02x code %08lx argument %I64x\n", Type, (ULONG)Code, Argument);
    return 0;
}

static int
LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code)
{
    ASSERT(Node != NULL);
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (Code == 0 || Code == 1)
        LbpRequestCheck(Context->Root->Binding);
    LbpNotifySlot(Node, Code);
    LbpSendNotify(Node, Code);
    return 1;
}

/* TODO: a _REG that sleeps fails when Bus is NULL: GPIO spaces, and every space that goes away */
BOOLEAN
LbpRegionRegistration(PBUS_DEVICE Bus, AML_NODE *Node, ULONG Space, BOOLEAN Available)
{
    AML_VALUE Arguments[2] = {{.Kind = AmlInteger, .Number = Space}, {.Kind = AmlInteger, .Number = Available}}, Result;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Region = Node->Child, *Method = AmlChild(Node, "_REG");
    BOOLEAN Success;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Bus;
    while (Region && (Region->Value.Kind != AmlRegion || Region->Space != Space))
        Region = Region->Next;
    /* An embedded controller may keep its registers in another space and still learn from _REG that it is driven */
    if (!Region && Method && Space == ACPI_OPREGION_REGION_SPACE_EC)
        Success = AmlEvaluate(&Context, Method, Arguments, 2, &Result) != 0;
    else
        Success = AmlRegisterSpace(&Context, Node, Space, Available) != 0;
    LbpFreeHeap(&Heap);
    return Success;
}

VOID
LbpSerialChanged(VOID)
{
    LbpAcquireAml();
    if (LbpNamespace)
        LbpRequestCheck(LbpNamespace->Binding);
    LbpReleaseAml();
}

static VOID
LbpUpdateSerial(PBUS_DEVICE Device, BOOLEAN Available)
{
    BOOLEAN Connected;
    ULONGLONG Epoch;
    AML_NODE *Node = Device->Node;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Node != NULL);
    if (Device->SerialThread)
    {
        if (!Available)
            ++Device->SerialEpoch;
        return;
    }
    if (Available == Device->SerialReady)
        return;
    Epoch = ++Device->SerialEpoch;
    if (!Available)
    {
        Device->SerialReady = FALSE;
        (void)LbpRegionRegistration(NULL, Node, 9, FALSE);
        if (LbpNamespace)
            LbpRequestCheck(LbpNamespace->Binding);
        return;
    }
    if (Device->AmlStopping || !NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &Epoch)))
        return;
    Device->SerialThread = KeGetCurrentThread();
    Connected = LbpRegionRegistration(Device->Parent, Node, 9, TRUE);
    ASSERT(Device->SerialThread == KeGetCurrentThread());
    Device->SerialThread = NULL;
    if (Connected)
    {
        if (Epoch == Device->SerialEpoch && !Device->AmlStopping && LbpController(Node) == Device)
            Device->SerialReady = TRUE;
        else
            (void)LbpRegionRegistration(NULL, Node, 9, FALSE);
    }
    IoReleaseRemoveLock(&Device->RemoveLock, &Epoch);
}

static VOID
LbpRefreshSerial(AML_NODE *Root)
{
    AML_NODE *Node = Root->Child, *Region;
    PBUS_DEVICE Device;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    while (Node)
    {
        if (Node->Value.Kind == AmlDevice)
        {
            for (Region = Node->Child; Region; Region = Region->Next)
            {
                if (Region->Value.Kind != AmlRegion || Region->Space != 9)
                    continue;
                Device = LbpController(Node);
                if (Device && !Device->AmlStopping)
                    LbpUpdateSerial(Device, LbpSerialAvailable(Device->Self));
                break;
            }
        }
        if (Node->Child)
        {
            Node = Node->Child;
            continue;
        }
        while (Node != Root && !Node->Next)
            Node = Node->Parent;
        if (Node == Root)
            break;
        Node = Node->Next;
    }
}

static int
LbpSerialAccess(AML_CONTEXT *Context, AML_NODE *Node, const uint8_t *Data, unsigned Size, const uint8_t *Output, unsigned Out, uint8_t *Input, unsigned In)
{
    PBUS_DEVICE Device;
    ULONGLONG Epoch;
    PUCHAR Descriptor;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Device = LbpController(Node);
    if (!Device || Device->AmlStopping || (!Device->SerialReady && Device->SerialThread != KeGetCurrentThread()) ||
        KeReadStateMutant(&LbpAmlMutex) != 0 || LbpSerialCalls == MAXULONG)
        return -1;
    ASSERT(Device->Node == Node);
    Descriptor = Context->Allocate(Context->Heap, Size);
    if (!Descriptor)
        return 0x07;
    RtlCopyMemory(Descriptor, Data, Size);
    if (!NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &Epoch)))
        return -1;
    Epoch = Device->SerialEpoch;
    ++LbpSerialCalls;
    LbpReleaseAml();
    Status = LbpTransferSerial(Device->Self, Descriptor, Size, Output, Out, Input, In);
    LbpAcquireAml();
    ASSERT(LbpSerialCalls > 0);
    --LbpSerialCalls;
    if (Epoch != Device->SerialEpoch || Device->AmlStopping || LbpController(Node) != Device)
        Status = STATUS_NO_SUCH_DEVICE;
    IoReleaseRemoveLock(&Device->RemoveLock, &Epoch);
    switch (Status)
    {
        case STATUS_SUCCESS: return 0;
        case STATUS_NO_SUCH_DEVICE:
        case STATUS_DEVICE_NOT_CONNECTED:
        case STATUS_OBJECT_NAME_NOT_FOUND: return 0x10;
        case STATUS_DEVICE_PROTOCOL_ERROR:
        case STATUS_IO_DEVICE_ERROR: return 0x11;
        case STATUS_IO_TIMEOUT:
        case STATUS_TIMEOUT: return 0x18;
        case STATUS_NOT_SUPPORTED:
        case STATUS_INVALID_DEVICE_REQUEST: return 0x19;
        case STATUS_DEVICE_BUSY: return 0x1a;
        default: return 0x07;
    }
}

NTSTATUS NTAPI
LbpGpioConnect(PVOID Context, PACPI_GPIO_REGION_ACCESS Access, PVOID AccessContext)
{
    PBUS_DEVICE Device = Context;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    if (!Device || !Access)
        return STATUS_INVALID_PARAMETER;
    LbpAcquireAml();
    if (!Device->Node || Device->Node->Binding != Device)
        Status = STATUS_NO_SUCH_DEVICE;
    else if (Device->GpioAccess)
        Status = STATUS_OBJECT_NAME_COLLISION;
    else
    {
        Device->GpioContext = AccessContext;
        Device->GpioAccess = Access;
        if (LbpRegionRegistration(NULL, Device->Node, 8, TRUE))
            LbpRequestCheck(Device->Parent);
        else
        {
            Device->GpioAccess = NULL;
            Device->GpioContext = NULL;
            Status = STATUS_ACPI_INVALID_DATA;
        }
    }
    LbpReleaseAml();
    return Status;
}

VOID NTAPI
LbpGpioDisconnect(PVOID Context)
{
    PBUS_DEVICE Device = Context;

    PAGED_CODE();
    ASSERT(Device != NULL);
    LbpAcquireAml();
    LbpStopGpioWaits(Device);
    if (Device->GpioAccess && Device->Node && Device->Node->Binding == Device)
    {
        (void)LbpRegionRegistration(NULL, Device->Node, 8, FALSE);
        LbpRequestCheck(Device->Parent);
    }
    Device->GpioAccess = NULL;
    Device->GpioContext = NULL;
    LbpReleaseAml();
}

VOID
LbpDetachNode(PBUS_DEVICE Device)
{
    PAGED_CODE();
    ASSERT(!Device->Pci);
    LbpAcquireAml();
    LbpStopGpioWaits(Device);
    if (Device->Node->Binding == Device)
    {
        if (Device->GpioAccess)
            (void)LbpRegionRegistration(NULL, Device->Node, 8, FALSE);
        Device->Node->Binding = NULL;
    }
    if (!Device->Fdo && Device->Reported && Device->Missing && !Device->Absent)
        LbpRequestCheck(Device->Parent);
    Device->GpioAccess = NULL;
    Device->GpioContext = NULL;
    Device->Node = NULL;
    LbpReleaseAml();
}

static int
LbpGpioAccess(AML_NODE *Node, const uint8_t *Data, unsigned Size, unsigned Index, unsigned Count, int Write, uint64_t *Bits)
{
    PBUS_DEVICE Device;
    ULONG64 Value = *Bits;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Count > 0 && Count <= 64);
    if (!Node)
        return 0;
    Device = Node->Binding;
    if (!Device || !Device->GpioAccess)
        return 0;
    ASSERT(Device->Node == Node);
    Status = Device->GpioAccess(Device->GpioContext, Write != 0, Data, Size, Index, Count, &Value);
    if (!NT_SUCCESS(Status))
        return 0;
    *Bits = Value;
    return 1;
}

static PVOID
LbpAllocate(PVOID Opaque, size_t Size)
{
    BUS_HEAP *Heap = Opaque;
    BUS_BLOCK *Block = (BUS_BLOCK *)Heap->Blocks.Next;
    SIZE_T Capacity;
    PVOID Data;

    if (Size > ((SIZE_T)16 * 1024 * 1024))
        return NULL;
    Size = (Size + 7) & ~(SIZE_T)7;
    if (!Block || Block->Capacity - Block->Used < Size)
    {
        Capacity = max(4096, Size);
        if (Heap->Bytes > ((SIZE_T)16 * 1024 * 1024) - Capacity)
            return NULL;
        Block = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_BLOCK, Data) + Capacity, BUS_TAG);
        if (!Block)
            return NULL;
        Heap->Bytes += Capacity;
        Block->Used = 0;
        Block->Capacity = Capacity;
        PushEntryList(&Heap->Blocks, &Block->Link);
    }
    ASSERT(Block->Used + Size <= Block->Capacity);
    Data = (PUCHAR)Block->Data + Block->Used;
    Block->Used += Size;
    return Data;
}

static VOID
LbpRewind(PVOID Opaque, PVOID Mark)
{
    BUS_HEAP *Heap = Opaque;
    BUS_BLOCK *Block;
    SIZE_T Offset;

    ASSERT(Mark != NULL);
    while ((Block = (BUS_BLOCK *)Heap->Blocks.Next) != NULL)
    {
        Offset = (ULONG_PTR)Mark - (ULONG_PTR)Block->Data;
        if (Offset < Block->Used)
        {
            ASSERT(!(Offset & 7));
            Block->Used = Offset;
            return;
        }
        ASSERT(Heap->Bytes >= Block->Capacity);
        Heap->Bytes -= Block->Capacity;
        PopEntryList(&Heap->Blocks);
        ExFreePoolWithTag(Block, BUS_TAG);
    }
    ASSERT(FALSE);
}

static int
LbpTemporary(PVOID Opaque, const void *Address)
{
    BUS_HEAP *Heap = Opaque;
    PSINGLE_LIST_ENTRY Link;

    if (Heap == &LbpNamespaceHeap)
        return 0;
    for (Link = Heap->Blocks.Next; Link; Link = Link->Next)
    {
        BUS_BLOCK *Block = (BUS_BLOCK *)Link;
        if ((ULONG_PTR)Address - (ULONG_PTR)Block->Data < Block->Used)
            return 1;
    }
    return 0;
}

VOID
LbpFreeHeap(BUS_HEAP *Heap)
{
    PSINGLE_LIST_ENTRY Entry;
    while ((Entry = PopEntryList(&Heap->Blocks)) != NULL)
        ExFreePoolWithTag(Entry, BUS_TAG);
    Heap->Bytes = 0;
}

static int
LbpStackAvailable(VOID)
{
    return IoGetRemainingStackSize() >= PAGE_SIZE;
}

typedef struct _BUS_CALLOUT
{
    int (*Routine)(void *);
    PVOID Parameter;
    int Result;
} BUS_CALLOUT;

static VOID NTAPI
LbpRunCallout(PVOID Parameter)
{
    BUS_CALLOUT *Callout = Parameter;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(LbpStackAvailable());
    Callout->Result = Callout->Routine(Callout->Parameter);
}

static int
LbpRunBlock(int (*Routine)(void *), void *Parameter)
{
    BUS_CALLOUT Callout = {Routine, Parameter, 0};
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    C_ASSERT(2 * PAGE_SIZE <= MAXIMUM_EXPANSION_SIZE);
    if (IoGetRemainingStackSize() >= 2 * PAGE_SIZE)
        return Routine(Parameter);
    Status = KeExpandKernelStackAndCalloutEx(LbpRunCallout, &Callout, 2 * PAGE_SIZE, TRUE, NULL);
    return NT_SUCCESS(Status) && Callout.Result;
}

static uint64_t
LbpTimer(VOID)
{
    ULONG64 Counter;
    return KeQueryInterruptTimePrecise(&Counter);
}

static VOID
LbpStall(unsigned Microseconds)
{
    ASSERT(Microseconds > 0 && Microseconds <= 100);
    KeStallExecutionProcessor(Microseconds);
}

VOID
LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap)
{
    RtlZeroMemory(Context, sizeof(*Context));
    Context->Heap = Heap;
    Context->Allocate = LbpAllocate;
    Context->Rewind = LbpRewind;
    Context->Temporary = LbpTemporary;
    Context->StackAvailable = LbpStackAvailable;
    Context->RunBlock = LbpRunBlock;
    Context->Timer = LbpTimer;
    Context->Stall = LbpStall;
    Context->Access = LbpAccessRegion;
    Context->Gpio = LbpGpioAccess;
    Context->Serial = LbpSerialAccess;
    Context->Notify = LbpNotify;
    Context->Fatal = LbpFatal;
    Context->Wait = LbpWaitAml;
    Context->Wake = LbpWakeAml;
    Context->FirmwareLock = LbpFirmwareLock;
    Context->Available = LbpSpaceAvailable;
    Context->Root = LbpNamespace;
    Context->Tables = &LbpTables;
}

NTSTATUS
LbpTableControl(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG Length = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    ACPI_GET_SYSTEM_TABLE_INPUT Input;
    PACPI_ENUM_SYSTEM_TABLES_ENTRY Entries = Buffer;
    PDESCRIPTION_HEADER Table;
    ULONG Index, Instance = 0;

    if (Code == IOCTL_ACPI_GET_SYSTEM_TABLE)
    {
        if (!Buffer || Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(Input))
            return STATUS_INFO_LENGTH_MISMATCH;
        RtlCopyMemory(&Input, Buffer, sizeof(Input));
        for (Index = 0; (Table = LbpFirmwareTable(Index)) != NULL; ++Index)
        {
            if (RtlEqualMemory(&Table->Signature, Input.Signature, 4) && ++Instance == Input.Instance)
            {
                Length = min(Length, Table->Length);
                RtlCopyMemory(Buffer, Table, Length);
                Irp->IoStatus.Information = Length;
                return Length < Table->Length ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
            }
        }
        return STATUS_NOT_FOUND;
    }
    if (Code != IOCTL_ACPI_ENUM_SYSTEM_TABLES)
        return STATUS_NOT_SUPPORTED;
    for (Index = 0; (Table = LbpFirmwareTable(Index)) != NULL; ++Index)
    {
        if (Index >= Length / sizeof(*Entries))
            return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Entries[Index].Signature, &Table->Signature, 4);
        Entries[Index].Instance = 1;
        for (ULONG I = 0; I < Index; I++)
            if (RtlEqualMemory(Entries[Index].Signature, Entries[I].Signature, 4))
                Entries[Index].Instance++;
    }
    Irp->IoStatus.Information = Index * sizeof(*Entries);
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpLoadNamespace(VOID)
{
    AML_CONTEXT Context;
    PDESCRIPTION_HEADER Header;
    ULONG Index, Pass;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (LbpNamespace)
        return STATUS_SUCCESS;
    LbpOpenContext(&Context, &LbpNamespaceHeap);
    LbpMapFirmwareControl();
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Index = 0; (Header = LbpFirmwareTable(Index)) != NULL; ++Index)
        {
            if (Header->Signature != (Pass ? SSDT_SIGNATURE : DSDT_SIGNATURE))
                continue;
            if (!AmlLoad(&Context, (PUCHAR)(Header + 1), Header->Length > sizeof(*Header) ? Header->Length - sizeof(*Header) : 0))
            {
                ULONG_PTR Offset = (ULONG_PTR)Context.Fault - (ULONG_PTR)Header;
                DPRINT1("ACPI: stopped loading %.4s at byte %lu, error %u\n", (PCSTR)&Header->Signature,
                        Offset < Header->Length ? (ULONG)Offset : 0, Context.Error);
                if (!Context.Root)
                {
                    LbpFreeHeap(&LbpNamespaceHeap);
                    return STATUS_ACPI_INVALID_DATA;
                }
            }
            if (!Pass)
                break;
        }
    }
    LbpNamespace = Context.Root;
    return STATUS_SUCCESS;
}

BOOLEAN
LbpValue(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, AML_VALUE *Result)
{
    return AmlEvaluate(Context, AmlChild(Scope, Name), NULL, 0, Result) != 0;
}

ULONGLONG
LbpInteger(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, ULONGLONG Default)
{
    AML_VALUE Value;
    if (LbpValue(Context, Scope, Name, &Value) && Value.Kind == AmlInteger)
        return Value.Number;
    return Default;
}

AML_NODE *
LbpFindFunction(AML_NODE *Root, ULONG Address)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Node = NULL;

    if (!Root)
        return NULL;
    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    for (Node = Root->Child; Node; Node = Node->Next)
    {
        if (Node->Value.Kind == AmlDevice && LbpInteger(&Context, Node, "_ADR", MAXULONGLONG) == Address)
        {
            if (Node->Table)
                ++Node->Pins;
            break;
        }
    }
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return Node;
}

static ULONGLONG
LbpLittle(const uint8_t *Bytes, unsigned Width)
{
    ULONGLONG Value = 0;
    RtlCopyMemory(&Value, Bytes, Width);
    return Value;
}

static BOOLEAN
LbpDescriptor(const uint8_t **At, const uint8_t *End, UCHAR *Type, ULONG *Length, const uint8_t **Data)
{
    const uint8_t *P = *At;
    if (P >= End)
        return FALSE;
    *Type = *P++;
    if (*Type & 0x80)
    {
        if (End - P < 2)
            return FALSE;
        *Length = (ULONG)LbpLittle(P, 2);
        P += 2;
    }
    else
    {
        *Length = *Type & 7;
        *Type &= 0x78;
    }
    if (*Length > (SIZE_T)(End - P))
        return FALSE;
    *At = P + *Length;
    *Data = P;
    return TRUE;
}

static AML_NODE *
LbpGpioMethod(AML_NODE *Node, USHORT Pin, BOOLEAN Edge)
{
    static const char Hex[] = "0123456789ABCDEF";
    AML_NODE *Method;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (Pin < 0xff)
    {
        char Name[4] = {'_', Edge ? 'E' : 'L', Hex[Pin >> 4], Hex[Pin & 15]};
        Method = AmlChild(Node, Name);
        if (Method && Method->Value.Kind == AmlMethod && !(Method->Flags & 7))
            return Method;
    }
    Method = AmlChild(Node, "_EVT");
    return Method && Method->Value.Kind == AmlMethod && (Method->Flags & 7) == 1 ? Method : NULL;
}

static NTSTATUS
LbpParseGpioEvents(AML_CONTEXT *Context, AML_NODE *Node, ULONG TotalPins, AML_VALUE *Value, PACPI_GPIO_EVENT *Events)
{
    const uint8_t *At, *End, *Descriptor, *Data;
    PACPI_GPIO_EVENT Event;
    PUCHAR Seen;
    ULONG Size, Pins, Source, Vendor, Length, Count = 0;
    USHORT Flags, Pin;
    UCHAR Type;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(TotalPins && TotalPins <= 65536);
    ASSERT(!*Events);
    if (Value->Kind != AmlBuffer || !Value->Bytes || Value->Size < 2)
        return STATUS_ACPI_INVALID_DATA;
    Seen = Context->Allocate(Context->Heap, (TotalPins + 7) / 8);
    if (!Seen)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Seen, (TotalPins + 7) / 8);
    At = Value->Bytes;
    End = At + Value->Size;
    while (At < End)
    {
        Descriptor = At;
        if (!LbpDescriptor(&At, End, &Type, &Size, &Data) || ++Count > 4096)
            break;
        if (Type == 0x78)
            return Size == 1 && At == End ? STATUS_SUCCESS : STATUS_ACPI_INVALID_DATA;
        if (Type != 0x8c)
            continue;
        if (Size < 20)
            break;
        ASSERT(Data == Descriptor + 3);
        if (Descriptor[3] != 1 || Descriptor[4] != 0)
            continue;
        Size += 3;
        Flags = (USHORT)LbpLittle(Descriptor + 7, 2);
        Pins = (ULONG)LbpLittle(Descriptor + 14, 2);
        Source = (ULONG)LbpLittle(Descriptor + 17, 2);
        Vendor = (ULONG)LbpLittle(Descriptor + 19, 2);
        Length = (ULONG)LbpLittle(Descriptor + 21, 2);
        if (!Vendor && !Length)
            Vendor = Size;
        if (Pins < 23 || Source != Pins + 2 || Source + 1 >= Vendor || Vendor > Size ||
            Length != Size - Vendor || Descriptor[Vendor - 1] || memchr(Descriptor + Source, 0, Vendor - Source - 1))
            break;
        Pin = (USHORT)LbpLittle(Descriptor + Pins, 2);
        if (Pin >= TotalPins || (Seen[Pin >> 3] & (1u << (Pin & 7))) ||
            (Flags & 6) == 6 || (Flags & 7) == 4 ||
            AmlResourceSource(Node, Descriptor + Source, Vendor - Source) != Node ||
            !LbpGpioMethod(Node, Pin, Flags & 1))
            continue;
        Event = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Event) + Length, ACPI_GPIO_EVENT_TAG);
        if (!Event)
            return STATUS_INSUFFICIENT_RESOURCES;
        Event->Next = NULL;
        Event->Pin = Pin;
        Event->InterruptFlags = Flags;
        Event->PullConfiguration = Descriptor[9];
        Event->DebounceTimeout = (USHORT)LbpLittle(Descriptor + 12, 2);
        Event->VendorDataLength = (USHORT)Length;
        if (Length)
            RtlCopyMemory(Event->VendorData, Descriptor + Vendor, Length);
        *Events = Event;
        Events = &Event->Next;
        Seen[Pin >> 3] |= (UCHAR)(1u << (Pin & 7));
    }
    return STATUS_ACPI_INVALID_DATA;
}

NTSTATUS NTAPI
LbpQueryGpioEvents(PVOID Context, ULONG TotalPins, PACPI_GPIO_EVENT *Events)
{
    PBUS_DEVICE Device = Context;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Interpreter;
    AML_NODE *Aei;
    AML_VALUE Value;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Events)
        return STATUS_INVALID_PARAMETER;
    *Events = NULL;
    if (!Device || !TotalPins || TotalPins > 65536)
        return STATUS_INVALID_PARAMETER;
    Status = IoAcquireRemoveLock(&Device->RemoveLock, &Heap);
    if (!NT_SUCCESS(Status))
        return Status;
    LbpAcquireAml();
    if (!Device->GpioAccess || !Device->Node || Device->Node->Binding != Device || Device->AmlStopping)
        Status = STATUS_NO_SUCH_DEVICE;
    else if ((Aei = AmlChild(Device->Node, "_AEI")) != NULL)
    {
        LbpOpenContext(&Interpreter, &Heap);
        if (!AmlEvaluate(&Interpreter, Aei, NULL, 0, &Value))
            Status = STATUS_ACPI_INVALID_DATA;
        else if (!Device->GpioAccess || !Device->Node || Device->Node->Binding != Device || Device->AmlStopping)
            Status = STATUS_NO_SUCH_DEVICE;
        else
            Status = LbpParseGpioEvents(&Interpreter, Device->Node, TotalPins, &Value, Events);
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
    IoReleaseRemoveLock(&Device->RemoveLock, &Heap);
    if (!NT_SUCCESS(Status))
    {
        while (*Events)
        {
            PACPI_GPIO_EVENT Event = *Events;
            *Events = Event->Next;
            ExFreePoolWithTag(Event, ACPI_GPIO_EVENT_TAG);
        }
    }
    return Status;
}

NTSTATUS NTAPI
LbpDispatchGpioEvent(PVOID Context, USHORT Pin, BOOLEAN Edge)
{
    PBUS_DEVICE Device = Context;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Interpreter;
    AML_NODE *Method;
    AML_VALUE Arg = {AmlInteger, 0, {Pin}}, Value;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Device)
        return STATUS_INVALID_PARAMETER;
    Status = IoAcquireRemoveLock(&Device->RemoveLock, &Heap);
    if (!NT_SUCCESS(Status))
        return Status;
    LbpAcquireAml();
    if (!Device->GpioAccess || !Device->Node || Device->Node->Binding != Device || Device->AmlStopping)
        Status = STATUS_NO_SUCH_DEVICE;
    else if ((Method = LbpGpioMethod(Device->Node, Pin, Edge)) == NULL)
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    else
    {
        LbpOpenContext(&Interpreter, &Heap);
        Interpreter.EventDevice = Device;
        if (!AmlEvaluate(&Interpreter, Method, &Arg, Method->Flags & 7, &Value))
            Status = Interpreter.Error == AmlRemoving ? STATUS_NO_SUCH_DEVICE : STATUS_ACPI_INVALID_DATA;
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
    IoReleaseRemoveLock(&Device->RemoveLock, &Heap);
    return Status;
}

static BOOLEAN
LbpInterrupt(UCHAR Type, const uint8_t *Data, ULONG Size, HAL_ACPI_PCI_ROUTE_ENTRY *Route)
{
    UCHAR Flags;
    if (Type == 0x89 && Size >= 6 && Data[1] && Data[1] <= (Size - 2) / 4)
    {
        Route->Gsi = (ULONG)LbpLittle(Data + 2, 4);
        Flags = Data[0] >> 1;
    }
    else if (Type == 0x20 && Size >= 2 && (Data[0] || Data[1]))
    {
        ULONG Mask = (ULONG)LbpLittle(Data, 2);
        Route->Gsi = 0;
        while (!(Mask & (1u << Route->Gsi)))
            Route->Gsi++;
        Flags = Size > 2 ? (Data[2] & 1) | ((Data[2] >> 2) & 2) : 1;
    }
    else
        return FALSE;
    Route->Polarity = (Flags & 2) ? HAL_ACPI_POLARITY_LOW : HAL_ACPI_POLARITY_HIGH;
    Route->TriggerMode = (Flags & 1) ? HAL_ACPI_TRIGGER_EDGE : HAL_ACPI_TRIGGER_LEVEL;
    return TRUE;
}

static NTSTATUS
LbpDecodeResources(AML_VALUE *Template, PBUS_DEVICE Device, HAL_ACPI_PCI_ROOT_INFO *Root)
{
    const uint8_t *At, *End, *Data;
    ULONG Size, Count = 0, Index, Width;
    UCHAR Type = 0;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    HAL_ACPI_PCI_ROUTE_ENTRY Route = {0};
    PHAL_ACPI_PCI_WINDOW Window;
    ULONGLONG Base, Length, Translation;
    BOOLEAN Port;

    ASSERT(Template->Kind == AmlBuffer);
    At = Template->Bytes;
    End = At + Template->Size;
    while (Count < 4096 && LbpDescriptor(&At, End, &Type, &Size, &Data))
    {
        ++Count;
        if (Type == 0x78)
            break;
    }
    if (!Count || Type != 0x78)
        DPRINT1("ACPI: _CRS of %.4s has no end, its first %lu descriptors count\n", Device->Node->Name, Count);
    Device->Resources = LbpResources(Count, Root ? PCIBus : Internal, Device->BusNumber);
    if (!Device->Resources)
        return STATUS_INSUFFICIENT_RESOURCES;
    List = &Device->Resources->List->PartialResourceList;
    At = Template->Bytes;
    for (Index = 0; Index < Count && LbpDescriptor(&At, End, &Type, &Size, &Data) && Type != 0x78; ++Index)
    {
        ASSERT(List->Count <= Index);
        Descriptor = &List->PartialDescriptors[List->Count];
        Base = Length = 0;
        Port = FALSE;
        if (LbpInterrupt(Type, Data, Size, &Route))
        {
            Descriptor->Type = CmResourceTypeInterrupt;
            Descriptor->ShareDisposition = CmResourceShareShared;
            Descriptor->Flags = Route.TriggerMode == HAL_ACPI_TRIGGER_EDGE ? CM_RESOURCE_INTERRUPT_LATCHED :
                                                                            CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
            Descriptor->u.Interrupt.Level = Descriptor->u.Interrupt.Vector = Route.Gsi;
            Descriptor->u.Interrupt.Affinity = (KAFFINITY)-1;
            HalpSetAcpiInterruptShape(Route.Gsi, Route.Polarity, Route.TriggerMode);
            List->Count++;
            continue;
        }
        if (Type == 0x86 && Size >= 9)
        {
            Base = LbpLittle(Data + 1, 4);
            Length = LbpLittle(Data + 5, 4);
        }
        else if (Type == 0x40 && Size >= 7)
        {
            Port = TRUE;
            Base = LbpLittle(Data + 1, 2);
            Length = Data[6];
        }
        else if (Type == 0x48 && Size >= 3)
        {
            Port = TRUE;
            Base = LbpLittle(Data, 2);
            Length = Data[2];
        }
        else if (Type == 0x87 || Type == 0x88 || Type == 0x8a)
        {
            Width = Type == 0x88 ? 2 : Type == 0x87 ? 4 : 8;
            if (Size < 3 + Width * 5)
            {
                DPRINT1("ACPI: descriptor %lu in _CRS of %.4s is too short\n", Index, Device->Node->Name);
                continue;
            }
            Base = LbpLittle(Data + 3 + Width, Width);
            Translation = LbpLittle(Data + 3 + (SIZE_T)3 * Width, Width);
            Length = LbpLittle(Data + 3 + (SIZE_T)4 * Width, Width);
            if (!Length || Base > MAXULONGLONG - (Length - 1))
                continue;
            if (Data[0] == 2 && Root && Base + Length - 1 <= MAXUCHAR)
            {
                Root->BusRangePresent = TRUE;
                Root->BusStart = (ULONG)Base;
                Root->BusEnd = Device->LastBus = (ULONG)(Base + Length - 1);
                Descriptor->Type = CmResourceTypeBusNumber;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->u.BusNumber.Start = (ULONG)Base;
                Descriptor->u.BusNumber.Length = (ULONG)Length;
                List->Count++;
                continue;
            }
            if (Data[0] > 1)
                continue;
            Port = Data[0] == 1;
            if (Root && !(Data[1] & 1))
            {
                Window = Port ? &Root->IoWindow : (Data[2] & 6) == 6 ? &Root->PrefetchWindow : &Root->MemoryWindow;
                if (Window->Present && !Port && !Root->PrefetchWindow.Present)
                    Window = &Root->PrefetchWindow;
                if (!Window->Present)
                {
                    Window->Present = TRUE;
                    Window->HasTranslation = Translation != 0;
                    Window->Base = Base;
                    Window->Limit = Base + Length - 1;
                    Window->Translation = Translation;
                }
                continue;
            }
        }
        if (!Length || Length > MAXULONG || Base > MAXULONGLONG - (Length - 1))
            continue;
        Descriptor->Type = Port ? CmResourceTypePort : CmResourceTypeMemory;
        Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptor->Flags = Port ? CM_RESOURCE_PORT_IO : CM_RESOURCE_MEMORY_READ_WRITE;
        Descriptor->u.Memory.Start.QuadPart = (LONGLONG)Base;
        Descriptor->u.Memory.Length = (ULONG)Length;
        List->Count++;
    }
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger)
{
    LONG Count = ReadAcquire(&LbpRouteCount);
    UNREFERENCED_PARAMETER(Function);
    ASSERT(Gsi != NULL);
    for (LONG I = 0; I < Count; ++I)
    {
        const HAL_ACPI_PCI_ROUTE_ENTRY *Entry = &LbpRoutes[I];
        if (Entry->Segment != Segment || Entry->Bus != Bus || Entry->Device != Device || Entry->Pin != Pin)
            continue;
        *Gsi = Entry->Gsi;
        if (Polarity)
            *Polarity = Entry->Polarity;
        if (Trigger)
            *Trigger = Entry->TriggerMode;
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN
LbpLink(AML_CONTEXT *Context, AML_NODE *Node, ULONG Index, HAL_ACPI_PCI_ROUTE_ENTRY *Route)
{
    AML_VALUE Template;
    const uint8_t *At, *End, *Data;
    ULONG Length;
    UCHAR Type;

    if (!LbpValue(Context, Node, "_CRS", &Template) || Template.Kind != AmlBuffer)
        return FALSE;
    At = Template.Bytes;
    End = At + Template.Size;
    while (LbpDescriptor(&At, End, &Type, &Length, &Data) && Type != 0x78)
    {
        if (!Index--)
        {
            if (!LbpInterrupt(Type, Data, Length, Route))
                return FALSE;
            LbpRememberLink(Node, &Template);
            return TRUE;
        }
    }
    return FALSE;
}

static NTSTATUS
LbpBusRoutes(AML_CONTEXT *Context, const AML_VALUE *Table, USHORT Segment, UCHAR Bus, HAL_ACPI_PCI_ROUTE_ENTRY **Entries, PULONG Count)
{
    HAL_ACPI_PCI_ROUTE_ENTRY *Routes, *Route;
    AML_VALUE *Fields;
    ULONG I;

    ASSERT(Table->Kind == AmlPackage);
    if (!Table->Size)
        return STATUS_SUCCESS;
    if (Table->Size > 65536 - *Count)
    {
        DPRINT1("ACPI: the _PRT of bus %02x with %lu entries is too long\n", Bus, Table->Size);
        return STATUS_SUCCESS;
    }
    Routes = ExAllocatePoolWithTag(NonPagedPool, (*Count + Table->Size) * sizeof(*Routes), BUS_TAG);
    if (!Routes)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (*Entries)
    {
        RtlCopyMemory(Routes, *Entries, *Count * sizeof(*Routes));
        ExFreePoolWithTag(*Entries, BUS_TAG);
    }
    *Entries = Routes;
    for (I = 0; I < Table->Size; I++)
    {
        if (Table->Items[I].Kind != AmlPackage || Table->Items[I].Size != 4)
            continue;
        Fields = Table->Items[I].Items;
        if (Fields[0].Kind != AmlInteger || Fields[0].Number >> 16 >= PCI_MAX_DEVICES ||
            Fields[1].Kind != AmlInteger || Fields[1].Number > 3 ||
            Fields[3].Kind != AmlInteger || Fields[3].Number > MAXULONG)
            continue;
        Route = &Routes[*Count];
        RtlZeroMemory(Route, sizeof(*Route));
        Route->Segment = Segment;
        Route->Bus = Bus;
        Route->Device = (UCHAR)(Fields[0].Number >> 16);
        Route->Pin = (UCHAR)(Fields[1].Number + 1);
        if (Fields[2].Kind == AmlReference)
        {
            if (!LbpLink(Context, Fields[2].Object, (ULONG)Fields[3].Number, Route))
                continue;
        }
        else if (Fields[2].Kind == AmlInteger && Fields[2].Number == 0)
        {
            Route->Gsi = (ULONG)Fields[3].Number;
            Route->Polarity = HAL_ACPI_POLARITY_LOW;
            Route->TriggerMode = HAL_ACPI_TRIGGER_LEVEL;
        }
        else
            continue;
        HalpSetAcpiInterruptShape(Route->Gsi, Route->Polarity, Route->TriggerMode);
        ++*Count;
    }
    return STATUS_SUCCESS;
}

/* ACPI 6.6 section 5.8.1: the model \_PIC takes follows the controllers the MADT describes. */
static ULONG
LbpInterruptModel(VOID)
{
    static const struct { UCHAR Type, Model; } Models[] = {{1, 1}, {0x0b, 4}, {0x11, 5}, {0x18, 6}};
    PDESCRIPTION_HEADER Table;
    const UCHAR *At, *End;
    ULONG I;

    for (I = 0; (Table = LbpFirmwareTable(I)) != NULL && Table->Signature != APIC_SIGNATURE; ++I)
        ;
    if (!Table || Table->Length < sizeof(*Table) + 2 * sizeof(ULONG))
        return 0;
    At = (PUCHAR)(Table + 1) + 2 * sizeof(ULONG);
    End = (PUCHAR)Table + Table->Length;
    while (End - At >= 2 && At[1] >= 2 && At[1] <= End - At)
    {
        for (I = 0; I < RTL_NUMBER_OF(Models); ++I)
            if (At[0] == Models[I].Type)
                return Models[I].Model;
        At += At[1];
    }
    return 0;
}

BOOLEAN
LbpPciRoot(PBUS_DEVICE Device)
{
    return LbpHasId(Device->Names, L"PNP0A08") || LbpHasId(Device->Names, L"PNP0A03");
}

static AML_NODE *
LbpNextNode(AML_NODE *Node)
{
    if (Node->Child)
        return Node->Child;
    while (Node && !Node->Next)
        Node = Node->Parent;
    return Node ? Node->Next : NULL;
}

/* Marks the links a _PRT names; one that cannot be told leaves the table incomplete */
static BOOLEAN
LbpMarkLinks(const AML_VALUE *Table)
{
    const AML_VALUE *Entry, *Source;
    BOOLEAN Complete = TRUE;

    for (ULONG I = 0; I < Table->Size; ++I)
    {
        Entry = &Table->Items[I];
        if (Entry->Kind != AmlPackage || Entry->Size != 4)
        {
            Complete = FALSE;
            continue;
        }
        Source = &Entry->Items[2];
        if (Source->Kind == AmlReference)
            Source->Object->Linked = TRUE;
        else if (Source->Kind != AmlInteger || Source->Number)
            Complete = FALSE;
    }
    return Complete;
}

/* The firmware leaves its links routed to the interrupts of the PIC, which an APIC still sees */
/* TODO: a sleep may switch the unused links on again; only the used ones are restored */
static VOID
LbpDisableLinks(AML_NODE *Namespace)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Node, *Method;
    AML_VALUE Result;

    for (Node = Namespace->Child; Node; Node = LbpNextNode(Node))
    {
        if (Node->Value.Kind != AmlDevice || Node->Linked)
            continue;
        Method = AmlChild(Node, "_DIS");
        if (!Method)
            continue;
        LbpOpenContext(&Context, &Heap);
        if (LbpNodeHasId(&Context, Node, L"PNP0C0F") && (LbpInteger(&Context, Node, "_STA", 0xf) & 9) &&
            !AmlEvaluate(&Context, Method, NULL, 0, &Result))
            DPRINT1("ACPI: interrupt link %.4s could not be disabled, error %u\n", Node->Name, Context.Error);
        LbpFreeHeap(&Heap);
    }
}

static NTSTATUS
LbpReadRoutes(AML_NODE *Namespace, HAL_ACPI_PCI_ROUTE_ENTRY **Routes, PULONG Count)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Model = {AmlInteger, 0, {0}}, Result, Table;
    AML_NODE *Method = AmlChild(Namespace, "_PIC"), *Node, *Scope;
    PBUS_DEVICE Root;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Complete = TRUE;
    UCHAR Bus;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(!*Routes && !*Count);
    Model.Number = LbpInterruptModel();
    if (Method && Model.Number)
    {
        LbpOpenContext(&Context, &Heap);
        if (!AmlEvaluate(&Context, Method, &Model, 1, &Result))
            DPRINT1("ACPI: _PIC failed, error %u\n", Context.Error);
        LbpFreeHeap(&Heap);
    }
    for (Node = Namespace->Child; Node && NT_SUCCESS(Status); Node = LbpNextNode(Node))
    {
        if (Node->Value.Kind != AmlDevice || !AmlChild(Node, "_PRT"))
            continue;
        LbpOpenContext(&Context, &Heap);
        if (!LbpValue(&Context, Node, "_PRT", &Table) || Table.Kind != AmlPackage)
        {
            DPRINT1("ACPI: _PRT of %.4s could not be read, error %u\n", Node->Name, Context.Error);
            Complete = FALSE;
        }
        else
        {
            if (!LbpMarkLinks(&Table))
                Complete = FALSE;
            for (Scope = Node; Scope && (!Scope->Binding || Scope == Namespace || !LbpPciRoot(Scope->Binding)); Scope = Scope->Parent)
                ;
            Root = Scope ? Scope->Binding : NULL;
            if (Root && Scope == Node)
                Bus = (UCHAR)Root->BusNumber;
            if (Root && !Node->Absent && (Scope == Node || LbpBridgeBus(Node, &Bus)))
                Status = LbpBusRoutes(&Context, &Table, Root->Segment, Bus, Routes, Count);
        }
        LbpFreeHeap(&Heap);
    }
    if (NT_SUCCESS(Status) && Complete && Model.Number)
        LbpDisableLinks(Namespace);
    return Status;
}

/* A transition gives up the AML lock while its firmware sleeps; whoever needs the same device or resource waits for its end */
static BOOLEAN
LbpAwaitPower(VOID)
{
    ASSERT(LbpAmlOwned());
    KeClearEvent(&LbpPowerChanged);
    if (!LbpSuspendAml())
        return FALSE;
    KeWaitForSingleObject(&LbpPowerChanged, Executive, KernelMode, FALSE, NULL);
    LbpResumeAml();
    return TRUE;
}

static BOOLEAN
LbpSwitchResource(AML_CONTEXT *Context, AML_NODE *Node, PCSTR Method)
{
    AML_VALUE Result;
    BOOLEAN Switched;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(!Node->PowerTransition);
    Node->PowerTransition = TRUE;
    Switched = LbpValue(Context, Node, Method, &Result);
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Node->PowerTransition);
    Node->PowerTransition = FALSE;
    KeSetEvent(&LbpPowerChanged, IO_NO_INCREMENT, FALSE);
    return Switched;
}

BOOLEAN
LbpDropPower(AML_CONTEXT *Context, PBUS_POWER_SET *Pointer, BOOLEAN Final)
{
    PBUS_POWER_SET Set = *Pointer;
    AML_NODE *Node;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (!Set)
        return TRUE;
    while (Set->Count)
    {
        Node = Set->Nodes[Set->Count - 1];
        ASSERT(Node->Value.Kind == AmlPower);
        ASSERT(Node->PowerUsers != 0);
        if (Node->PowerUsers == 1 && !LbpSwitchResource(Context, Node, "_OFF") && !Final)
            return FALSE;
        --Node->PowerUsers;
        --Set->Count;
    }
    ExFreePoolWithTag(Set, BUS_TAG);
    *Pointer = NULL;
    return TRUE;
}

static NTSTATUS
LbpPowerList(AML_CONTEXT *Context, AML_NODE *Device, PCSTR Name, ULONG First, PBUS_POWER_SET *Pointer)
{
    AML_VALUE List;
    AML_NODE *Node;
    PBUS_POWER_SET Set, Old = *Pointer;
    ULONG I, J, Held = Old ? Old->Count : 0, Budget = 100000;

    if (!AmlChild(Device, Name))
        return STATUS_SUCCESS;
    if (!LbpValue(Context, Device, Name, &List) || List.Kind != AmlPackage || List.Size > 65535)
        return STATUS_ACPI_INVALID_DATA;
    if (List.Size <= First)
        return STATUS_SUCCESS;
    Set = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_POWER_SET, Nodes) + (Held + List.Size - First) * sizeof(AML_NODE *), BUS_TAG);
    if (!Set)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Held)
        RtlCopyMemory(Set->Nodes, Old->Nodes, Held * sizeof(AML_NODE *));
    for (I = First; I < List.Size; ++I, ++Held)
    {
        if (List.Items[I].Kind != AmlReference)
            goto Invalid;
        Node = List.Items[I].Object;
        if (!Node || Node->Value.Kind != AmlPower || Node->PowerUsers == MAXULONG)
            goto Invalid;
        for (J = Held; J; --J)
        {
            if (!Budget)
                goto Invalid;
            --Budget;
            if ((Set->Nodes[J - 1]->Address >> 8) <= (Node->Address >> 8))
                break;
            Set->Nodes[J] = Set->Nodes[J - 1];
        }
        Set->Nodes[J] = Node;
    }
    Set->Count = Held;
    if (Old)
        ExFreePoolWithTag(Old, BUS_TAG);
    *Pointer = Set;
    return STATUS_SUCCESS;

Invalid:
    ExFreePoolWithTag(Set, BUS_TAG);
    return STATUS_ACPI_INVALID_DATA;
}

/* The firmware may bring the system back with a power resource off that devices still use */
VOID
LbpRestorePower(AML_CONTEXT *Context)
{
    PBUS_POWER_SET Set;
    AML_NODE *Node;
    ULONG I, J, Count = 0;

    ASSERT(LbpAmlOwned());
    for (Node = LbpNamespace; Node; Node = LbpNextNode(Node))
        if (Node->Value.Kind == AmlPower && Node->PowerUsers)
            ++Count;
    if (!Count)
        return;
    Set = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_POWER_SET, Nodes) + Count * sizeof(AML_NODE *), BUS_TAG);
    if (!Set)
    {
        DPRINT1("ACPI: no memory to check %lu power resources after the sleep\n", Count);
        return;
    }
    Set->Count = 0;
    for (Node = LbpNamespace; Node; Node = LbpNextNode(Node))
    {
        if (Node->Value.Kind != AmlPower || !Node->PowerUsers || Node->PowerUsers == MAXULONG)
            continue;
        ASSERT(Set->Count < Count);
        for (J = Set->Count; J && (Set->Nodes[J - 1]->Address >> 8) > (Node->Address >> 8); --J)
            Set->Nodes[J] = Set->Nodes[J - 1];
        Set->Nodes[J] = Node;
        ++Set->Count;
        ++Node->PowerUsers;
    }
    for (I = 0; I < Set->Count; ++I)
    {
        Node = Set->Nodes[I];
        while (Node->PowerTransition && LbpAwaitPower())
            ;
        if (!Node->PowerTransition && !(LbpInteger(Context, Node, "_STA", 0) & 1) && !LbpSwitchResource(Context, Node, "_ON_"))
            DPRINT1("ACPI: power resource %.4s stays off after the sleep\n", Node->Name);
    }
    LbpDropPower(Context, &Set, TRUE);
    ASSERT(!Set);
}

/* The next request runs its methods again, whatever state the device had */
VOID
LbpForgetPower(PBUS_DEVICE Device)
{
    LbpAcquireAml();
    while (Device->PowerBusy && LbpAwaitPower())
        ;
    if (!Device->PowerBusy)
        Device->PowerState = PowerDeviceUnspecified;
    LbpReleaseAml();
}

/* Whether a resource the device has now is missing from the next state's list */
static BOOLEAN
LbpLosesPower(PBUS_POWER_SET Now, PBUS_POWER_SET Next)
{
    ULONG I, J;

    for (I = 0; Now && I < Now->Count; ++I)
    {
        for (J = 0; Next && J < Next->Count; ++J)
            if (Now->Nodes[I] == Next->Nodes[J])
                break;
        if (!Next || J == Next->Count)
            return TRUE;
    }
    return FALSE;
}

/* _PR3 names what D3hot needs; a device that may go to D3cold gets none of it */
/* Count goes along with what was switched on, so that a set that failed can be dropped */
static NTSTATUS
LbpTakePower(AML_CONTEXT *Context, PBUS_POWER_SET Set)
{
    ULONG I, Count = Set ? Set->Count : 0;
    AML_NODE *Node;

    ASSERT(LbpAmlOwned());
    if (Set)
        Set->Count = 0;
    for (I = 0; I < Count; ++I)
    {
        Node = Set->Nodes[I];
        while (Node->PowerTransition)
            if (!LbpAwaitPower())
                return STATUS_DEVICE_BUSY;
        if (Node->PowerUsers == MAXULONG || (!Node->PowerUsers && !LbpSwitchResource(Context, Node, "_ON_")))
            return STATUS_ACPI_INVALID_DATA;
        ++Node->PowerUsers;
        ++Set->Count;
    }
    return STATUS_SUCCESS;
}

/* The power a device needs to wake the system, until LbpDropPower lets it go */
NTSTATUS
LbpHoldPower(AML_CONTEXT *Context, PBUS_DEVICE Device, PBUS_POWER_SET *Pointer)
{
    NTSTATUS Status;

    ASSERT(LbpAmlOwned());
    ASSERT(!*Pointer);
    Status = LbpPowerList(Context, Device->Node, "_PRW", 2, Pointer);
    if (NT_SUCCESS(Status))
        Status = LbpTakePower(Context, *Pointer);
    if (!NT_SUCCESS(Status))
        LbpDropPower(Context, Pointer, TRUE);
    return Status;
}

static NTSTATUS
LbpChangePower(AML_CONTEXT *Context, PBUS_DEVICE Device, DEVICE_POWER_STATE State, BOOLEAN Cold)
{
    CHAR List[] = "_PR0", Method[] = "_PS0";
    PBUS_POWER_SET Next = NULL;
    AML_VALUE Result;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (State < PowerDeviceD0 || State > PowerDeviceD3)
        return STATUS_INVALID_PARAMETER;
    if (!LbpDropPower(Context, &Device->Retiring, FALSE))
        return STATUS_ACPI_INVALID_DATA;
    if (Device->PowerState == State)
        return STATUS_SUCCESS;
    ASSERT(!Cold || State == PowerDeviceD3);
    Method[3] = List[3] = (CHAR)('0' + State - PowerDeviceD0);
    if (!Cold)
    {
        Status = LbpPowerList(Context, Device->Node, List, 0, &Next);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    /* The power to wake the system is switched along with the device */
    if (Device->Wake.Armed && Device->Wake.Source == Device && !NT_SUCCESS(LbpPowerList(Context, Device->Node, "_PRW", 2, &Next)))
        DPRINT1("ACPI: %.4s has no power to wake the system with\n", Device->Node->Name);
    Status = LbpTakePower(Context, Next);
    if (NT_SUCCESS(Status) && AmlChild(Device->Node, Method) && !LbpValue(Context, Device->Node, Method, &Result))
        Status = STATUS_ACPI_INVALID_DATA;
    if (!NT_SUCCESS(Status))
    {
        Device->Retiring = Next;
        LbpDropPower(Context, &Device->Retiring, FALSE);
        return Status;
    }
    if (State > PowerDeviceD0 && LbpLosesPower(Device->Power, Next))
        Device->PowerLost = TRUE;
    Device->Retiring = Device->Power;
    Device->Power = Next;
    Device->PowerState = State;
    return LbpDropPower(Context, &Device->Retiring, FALSE) ? STATUS_SUCCESS : STATUS_ACPI_INVALID_DATA;
}

NTSTATUS
LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, BOOLEAN Cold)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    NTSTATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    LbpAcquireAml();
    while (Device->PowerBusy)
    {
        if (!LbpAwaitPower())
        {
            LbpReleaseAml();
            return STATUS_DEVICE_BUSY;
        }
    }
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Device->Parent;
    Device->PowerBusy = TRUE;
    Status = LbpChangePower(&Context, Device, State, Cold);
    ASSERT(Device->PowerBusy);
    Device->PowerBusy = FALSE;
    KeSetEvent(&LbpPowerChanged, IO_NO_INCREMENT, FALSE);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return Status;
}

/* How deep an idle function may sleep and still wake the system, and whether its power can go altogether */
VOID
LbpQueryIdlePower(PBUS_DEVICE Device, PDEVICE_WAKE_DEPTH Depth, PBOOLEAN Cold)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    ULONGLONG State;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Depth = DeviceWakeDepthNotWakeable;
    *Cold = FALSE;
    LbpAcquireAml();
    if (Device->Node)
    {
        LbpOpenContext(&Context, &Heap);
        if (AmlChild(Device->Node, "_PRW"))
        {
            State = LbpInteger(&Context, Device->Node, "_S0W", MAXULONGLONG);
            if (State <= DeviceWakeDepthD3cold - DeviceWakeDepthD0)
                *Depth = (DEVICE_WAKE_DEPTH)(DeviceWakeDepthD0 + State);
        }
        *Cold = AmlChild(Device->Node, "_PR3") != NULL || *Depth == DeviceWakeDepthD3cold;
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
}

VOID
LbpReleasePower(PBUS_DEVICE Device)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;

    PAGED_CODE();
    LbpAcquireAml();
    ASSERT(!Device->PowerBusy);
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Device->Parent;
    LbpDropPower(&Context, &Device->Retiring, TRUE);
    LbpDropPower(&Context, &Device->Power, TRUE);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
}

static BOOLEAN
LbpDependenciesReady(AML_CONTEXT *Context, AML_NODE *Node)
{
    AML_VALUE List;
    AML_NODE *Region, *Owner;
    PBUS_DEVICE Controller;
    ULONG I;

    if (!AmlChild(Node, "_DEP"))
        return TRUE;
    /* It only gives an order: an entry that names nothing cannot be waited for */
    if (!LbpValue(Context, Node, "_DEP", &List) || List.Kind != AmlPackage)
    {
        DPRINT1("ACPI: _DEP of %.4s could not be read, error %u\n", Node->Name, Context->Error);
        return TRUE;
    }
    for (I = 0; I < List.Size; ++I)
    {
        if (List.Items[I].Kind != AmlReference)
        {
            DPRINT1("ACPI: entry %lu in _DEP of %.4s names no device\n", I, Node->Name);
            continue;
        }
        Owner = List.Items[I].Object;
        Controller = LbpController(Owner);
        for (Region = Owner->Child; Region; Region = Region->Next)
        {
            if (Region->Value.Kind == AmlRegion && Region->Space == 8 &&
                (!Controller || !Controller->GpioAccess))
                return FALSE;
            if (Region->Value.Kind == AmlRegion && Region->Space == 9 &&
                (!Controller || !Controller->SerialReady))
                return FALSE;
        }
    }
    return TRUE;
}

static BOOLEAN
LbpPresent(AML_CONTEXT *Context, AML_NODE *Node)
{
    AML_VALUE Resources;
    ULONG I;

    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    if (!LbpDependenciesReady(Context, Node))
        return FALSE;
    if (LbpValue(Context, Node, "_PR0", &Resources) && Resources.Kind == AmlPackage)
    {
        for (I = 0; I < Resources.Size; ++I)
        {
            if (Resources.Items[I].Kind == AmlReference &&
                !LbpDependenciesReady(Context, Resources.Items[I].Object))
                return FALSE;
        }
    }
    if (!AmlChild(Node, "_STA"))
        return TRUE;
    if (!LbpValue(Context, Node, "_STA", &Resources) || Resources.Kind != AmlInteger)
    {
        DPRINT1("ACPI: %.4s is left out, its _STA could not be read, error %u\n", Node->Name, Context->Error);
        return FALSE;
    }
    return (Resources.Number & 1) != 0;
}

/* TODO: Windows lists a device below the PCI function that is its parent in the namespace, not below the root */
static PBUS_DEVICE
LbpFindRoot(AML_NODE *Node)
{
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    for (Node = Node->Parent; Node && Node != LbpNamespace; Node = Node->Parent)
    {
        if (Node->Binding && LbpPciRoot(Node->Binding))
            return Node->Binding;
    }
    return NULL;
}

static NTSTATUS
LbpFirmwareDevice(PBUS_DEVICE Bus, AML_NODE *Node, AML_CONTEXT *Context)
{
    AML_VALUE Value;
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    PBUS_DEVICE Device;
    ULONGLONG Base;
    PBUS_NAMES Names;
    BOOLEAN Pci;
    static const struct { PCWSTR Id; ULONG Caps; } Buttons[] = {
        {L"PNP0C0C", SYS_BUTTON_POWER}, {L"PNP0C0D", SYS_BUTTON_LID}, {L"PNP0C0E", SYS_BUTTON_SLEEP}
    };
    NTSTATUS Status;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(LbpAmlMutex.OwnerThread == KeGetCurrentThread());
    Node->Absent = Node->Parent->Absent;
    if (Node->Value.Kind != AmlDevice && Node->Value.Kind != AmlProcessor && Node->Value.Kind != AmlThermal)
        return STATUS_SUCCESS;
    if (!Node->Absent && !LbpPresent(Context, Node))
    {
        if (Context->Error == AmlNoMemory)
            return STATUS_INSUFFICIENT_RESOURCES;
        Node->Absent = TRUE;
    }
    Device = Node->Binding;
    if (Device)
    {
        ASSERT(Device->Parent == Bus);
        Device->Absent = Node->Absent;
        Device->PciRoot = LbpFindRoot(Node);
        return STATUS_SUCCESS;
    }
    if (Node->Absent)
        return STATUS_SUCCESS;
    Status = LbpReadNames(Context, Node, &Names);
    if (!NT_SUCCESS(Status) || !Names)
        return Status;
    /* An interrupt link is set up for the devices behind it and is no device itself */
    if (LbpHasId(Names, L"PNP0C0F"))
    {
        ExFreePoolWithTag(Names, BUS_TAG);
        return STATUS_SUCCESS;
    }
    Status = LbpCreateChild(Bus, &Device);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Names, BUS_TAG);
        return Status;
    }
    ASSERT(!Node->Binding);
    Device->Node = Node;
    Node->Binding = Device;
    Device->PciRoot = LbpFindRoot(Node);
    LbpAssignNames(Device, Names);
    Device->Ejectable = !Names->Processor && AmlChild(Node, "_EJ0");
    Device->Removable = Device->Ejectable || (!Names->Processor && (LbpInteger(Context, Node, "_RMV", 0) & 1));
    Device->Hidden = !(LbpInteger(Context, Node, "_STA", 0xf) & 4);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Buttons); ++I)
    {
        if (LbpHasId(Names, Buttons[I].Id))
        {
            LbpCreateButton(Device, Buttons[I].Caps);
            break;
        }
    }
    if (Node->Value.Kind == AmlThermal)
        LbpCreateThermal(Device);
    Device->Fan = LbpHasId(Names, L"PNP0C0B");
    Device->Address = (ULONG)LbpInteger(Context, Node, "_ADR", MAXULONG);
    Pci = LbpPciRoot(Device);
    if (Pci)
    {
        /* The other bits are reserved */
        Device->Segment = (USHORT)LbpInteger(Context, Node, "_SEG", 0);
        Device->BusNumber = (UCHAR)LbpInteger(Context, Node, "_BBN", 0);
        Root.Segment = Device->Segment;
        Root.Bus = Root.BusStart = Device->BusNumber;
        Root.BusEnd = MAXUCHAR;
        Base = LbpInteger(Context, Node, "_CBA", MAXULONGLONG);
        if (Base != MAXULONGLONG)
        {
            Root.ConfigSpaceBasePresent = TRUE;
            Root.ConfigSpaceBase = Base;
        }
    }
    if (LbpValue(Context, Node, "_CRS", &Value) && Value.Kind == AmlBuffer)
    {
        Status = LbpDecodeResources(&Value, Device, Pci ? &Root : NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else if (AmlChild(Node, "_CRS"))
        DPRINT1("ACPI: %.4s has no resources, its _CRS could not be read, error %u\n", Node->Name, Context->Error);
    if (Pci)
    {
        if (!AmlChild(Node, "_BBN") && Root.BusRangePresent)
            Device->BusNumber = Root.Bus = Root.BusStart;
        HalpConfigurePciRootBridge(&Root);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpScanAcpi(PBUS_DEVICE Bus, BOOLEAN Initial)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Node;
    HAL_ACPI_PCI_ROUTE_ENTRY *Routes = NULL;
    ULONG Count = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    LbpAcquireAml();
    if (!Initial && !Bus->Rescan)
    {
        LbpReleaseAml();
        return STATUS_SUCCESS;
    }
    Bus->Rescan = FALSE;
    Status = LbpLoadNamespace();
    if (NT_SUCCESS(Status) && LbpNamespace)
    {
        if (LbpNamespace->Binding && LbpNamespace->Binding != Bus)
        {
            LbpReleaseAml();
            return STATUS_DEVICE_BUSY;
        }
        Bus->Node = LbpNamespace;
        LbpRefreshSerial(LbpNamespace);
        /* The namespace no longer leads to the devices of a table that was unloaded */
        for (PLIST_ENTRY Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
        {
            PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

            if (!Child->Pci && Child->Node && AmlNodeRetired(Child->Node))
                Child->Absent = TRUE;
        }
        Node = LbpNamespace->Child;
        while (Node)
        {
            LbpOpenContext(&Context, &Heap);
            Status = LbpFirmwareDevice(Bus, Node, &Context);
            LbpFreeHeap(&Heap);
            if (!NT_SUCCESS(Status))
                break;
            if (Node->Child)
            {
                Node = Node->Child;
                continue;
            }
            while (Node && !Node->Next)
                Node = Node->Parent;
            if (Node)
                Node = Node->Next;
        }
        if (NT_SUCCESS(Status) && !LbpRoutes)
            Status = LbpReadRoutes(LbpNamespace, &Routes, &Count);
        if (NT_SUCCESS(Status) && Count && !LbpRoutes)
        {
            LbpRoutes = Routes;
            WriteRelease(&LbpRouteCount, (LONG)Count);
            HalpSetPciRoutingMap(Routes, Count);
            HalpRegisterPciRouteQuery(LbpRoute);
            Routes = NULL;
        }
    }
    if (NT_SUCCESS(Status) && Bus->Node)
        Bus->Node->Binding = Bus;
    if (!NT_SUCCESS(Status) && !Initial)
        Bus->Rescan = TRUE;
    LbpReleaseAml();
    if (Routes)
        ExFreePoolWithTag(Routes, BUS_TAG);
    return Status;
}

/* A scan may have changed what a PCI root lists, and only the bus itself is being asked */
static VOID
LbpInvalidateRoots(PBUS_DEVICE Bus)
{
    PLIST_ENTRY First, Second;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    for (First = Bus->Children.Flink; First != &Bus->Children; First = First->Flink)
    {
        PBUS_DEVICE Root = CONTAINING_RECORD(First, BUS_DEVICE, Link);

        if (!Root->Reported || Root->Absent || Root->Missing || !LbpPciRoot(Root))
            continue;
        for (Second = Bus->Children.Flink; Second != &Bus->Children; Second = Second->Flink)
        {
            PBUS_DEVICE Child = CONTAINING_RECORD(Second, BUS_DEVICE, Link);

            if (Child->PciRoot == Root && !Child->Missing && Child->Reported == Child->Absent)
            {
                IoInvalidateDeviceRelations(Root->Self, BusRelations);
                break;
            }
        }
    }
}

static VOID
LbpResetWakes(PBUS_DEVICE Bus)
{
    PLIST_ENTRY Link;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    LbpAcquireAml();
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
        LbpResetWake(CONTAINING_RECORD(Link, BUS_DEVICE, Link));
    LbpReleaseAml();
}

NTSTATUS
LbpRefreshAcpi(PBUS_DEVICE Bus)
{
    PLIST_ENTRY Last = Bus->Children.Blink, Link;
    NTSTATUS Status;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    Status = LbpScanAcpi(Bus, FALSE);
    if (!NT_SUCCESS(Status))
    {
        while (Bus->Children.Blink != Last)
            LbpDeleteChild(CONTAINING_RECORD(Bus->Children.Blink, BUS_DEVICE, Link));
        return Status;
    }
    for (Link = Last->Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        ASSERT(!Child->Reported);
        Child->Self->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    LbpResetWakes(Bus);
    LbpInvalidateRoots(Bus);
    return STATUS_SUCCESS;
}

#pragma pack(push, 1)
typedef struct _BUS_ECDT
{
    DESCRIPTION_HEADER Header;
    GEN_ADDR Command, Data;
    ULONG Uid;
    UCHAR Gpe;
    CHAR Id[1];
} BUS_ECDT;
#pragma pack(pop)
C_ASSERT(FIELD_OFFSET(BUS_ECDT, Data) == 48);
C_ASSERT(FIELD_OFFSET(BUS_ECDT, Gpe) == 64);
C_ASSERT(FIELD_OFFSET(BUS_ECDT, Id) == 65);

static AML_NODE *
LbpBootController(AML_CONTEXT *Context)
{
    const BUS_ECDT *Table = HalGetCachedAcpiTable ? HalGetCachedAcpiTable('TDCE', NULL, NULL) : NULL;
    BUS_CONTROLLER_INFO Info = {0};
    AML_NODE *Node;
    SIZE_T Length;

    C_ASSERT('TDCE' == 0x54444345);
    if (!Table || Table->Header.Length <= FIELD_OFFSET(BUS_ECDT, Id))
        return NULL;
    Length = strnlen(Table->Id, Table->Header.Length - FIELD_OFFSET(BUS_ECDT, Id));
    Node = AmlPath(Context->Root, Table->Id, Length);
    if (!Node || Node->Value.Kind != AmlDevice || !Table->Data.Address.QuadPart || !Table->Command.Address.QuadPart)
        return NULL;
    Info.Space[0] = Table->Data.AddressSpaceID;
    Info.Address[0] = (ULONGLONG)Table->Data.Address.QuadPart;
    Info.Space[1] = Table->Command.AddressSpaceID;
    Info.Address[1] = (ULONGLONG)Table->Command.Address.QuadPart;
    Info.Gpe = Table->Gpe;
    Info.Locked = (LbpInteger(Context, Node, "_GLK", 0) & 1) != 0;
    LbpAddController(Node, &Info);
    return Node;
}

static BOOLEAN
LbpControllerInfo(AML_CONTEXT *Context, AML_NODE *Node, BUS_CONTROLLER_INFO *Info)
{
    const uint8_t *At, *End, *Data;
    AML_VALUE Value, *Event = &Value;
    ULONG Length, Ports = 0;
    UCHAR Type;

    RtlZeroMemory(Info, sizeof(*Info));
    Info->Locked = (LbpInteger(Context, Node, "_GLK", 0) & 1) != 0;
    if (!LbpValue(Context, Node, "_CRS", &Value) || Value.Kind != AmlBuffer)
        return FALSE;
    At = Value.Bytes;
    End = At + Value.Size;
    while (Ports < 2 && LbpDescriptor(&At, End, &Type, &Length, &Data) && Type != 0x78)
    {
        if (Type == 0x40 && Length >= 7)
            Info->Address[Ports] = LbpLittle(Data + 1, 2);
        else if (Type == 0x48 && Length >= 3)
            Info->Address[Ports] = LbpLittle(Data, 2);
        else
            continue;
        Info->Space[Ports++] = 1;
    }
    /* TODO: an embedded controller that signals through GpioInt instead of _GPE is not serviced */
    if (Ports < 2 || !LbpValue(Context, Node, "_GPE", &Value))
        return FALSE;
    if (Value.Kind == AmlPackage)
    {
        if (Value.Size != 2 || Value.Items[0].Kind != AmlReference)
            return FALSE;
        Info->GpeDevice = Value.Items[0].Object;
        Event = &Value.Items[1];
    }
    if (Event->Kind != AmlInteger || Event->Number > MAXUSHORT)
        return FALSE;
    Info->Gpe = (USHORT)Event->Number;
    return TRUE;
}

static VOID
LbpAddControllers(PBUS_DEVICE Bus, const AML_NODE *Boot)
{
    BUS_HEAP Heap = {0};
    BUS_CONTROLLER_INFO Info;
    AML_CONTEXT Context;
    AML_VALUE Id;
    WCHAR Hardware[48];
    AML_NODE *Node = LbpNamespace->Child;

    ASSERT(LbpAmlOwned());
    while (Node)
    {
        if (Node->Value.Kind == AmlDevice && Node != Boot && AmlChild(Node, "_HID"))
        {
            LbpOpenContext(&Context, &Heap);
            Context.EventDevice = Bus;
            if (LbpValue(&Context, Node, "_HID", &Id) && LbpId(&Id, Hardware, RTL_NUMBER_OF(Hardware)) &&
                !wcscmp(Hardware, L"PNP0C09") && LbpPresent(&Context, Node) && LbpControllerInfo(&Context, Node, &Info))
                LbpAddController(Node, &Info);
            LbpFreeHeap(&Heap);
        }
        if (Node->Child)
        {
            Node = Node->Child;
            continue;
        }
        while (Node && !Node->Next)
            Node = Node->Parent;
        if (Node)
            Node = Node->Next;
    }
}

static VOID
LbpRegisterPciSpace(PBUS_DEVICE Bus)
{
    AML_NODE *Root = LbpNamespace, *Node = Root;

    while (Node)
    {
        if (AmlChild(Node, "_REG") && !LbpRegionRegistration(Bus, Node, ACPI_OPREGION_REGION_SPACE_PCI_CONFIG, TRUE))
            DPRINT1("ACPI: _REG of %.4s failed for PCI configuration space\n", Node->Name);
        if (Node->Child)
        {
            Node = Node->Child;
            continue;
        }
        while (Node && !Node->Next)
            Node = Node->Parent;
        if (Node)
            Node = Node->Next;
    }
}

static NTSTATUS
LbpPrepareAcpi(PBUS_DEVICE Bus, PCM_RESOURCE_LIST Resources)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Boot;
    BOOLEAN Loaded;
    NTSTATUS Status;

    PAGED_CODE();
    LbpAcquireAml();
    Loaded = LbpNamespace != NULL;
    Status = LbpLoadNamespace();
    LbpReleaseAml();
    if (!NT_SUCCESS(Status) || !LbpNamespace)
        return Status;
    Status = LbpStartEvents(Bus, LbpNamespace, Resources);
    if (!NT_SUCCESS(Status))
        return Status;
    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Bus;
    Boot = LbpBootController(&Context);
    LbpFreeHeap(&Heap);
    if (!Loaded)
    {
        LbpRegisterPciSpace(Bus);
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Bus;
        if (!AmlInitializeDevices(&Context))
            DPRINT1("ACPI: an _INI method failed, last error %u\n", Context.Error);
        LbpFreeHeap(&Heap);
    }
    LbpAddControllers(Bus, Boot);
    LbpReleaseAml();
    return STATUS_SUCCESS;
}

NTSTATUS
LbpDiscoverAcpi(PBUS_DEVICE Bus, PCM_RESOURCE_LIST Resources)
{
    NTSTATUS Status = LbpPrepareAcpi(Bus, Resources);

    if (NT_SUCCESS(Status))
        Status = LbpScanAcpi(Bus, TRUE);
    if (NT_SUCCESS(Status))
    {
        LbpEnableEvents();
        LbpResetWakes(Bus);
        LbpRegisterSleepStates(Bus);
    }
    if (NT_SUCCESS(Status))
        Status = LbpCreateFixedButton(Bus);
    if (NT_SUCCESS(Status))
        Status = LbpRegister(Bus, &GUID_ACPI_SYSTEM_INTERFACE, &Bus->SystemInterface);
    if (NT_SUCCESS(Status))
        Status = LbpRegister(Bus, &GUID_ACPI_PCI_INTERFACE, &Bus->Interface);
    return Status;
}
