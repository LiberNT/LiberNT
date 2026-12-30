/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The way of a request through the ATA port driver: device queue, command slot, channel, completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/portqueue.c"
#include "drivers/storage/ide/atapi/devqueue.c"
#include "drivers/storage/ide/atapi/reqsend.c"
#include "drivers/storage/ide/atapi/reqcomplete.c"
#include "drivers/storage/ide/atapi/scsi.c"
#include <hostrt.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct _TEST_IO
{
    SCSI_REQUEST_BLOCK Srb;
    PIRP Irp;
    MDL Mdl;
    PFN_NUMBER Pages[4];
    CHAR Name;
    ULONG Flags;
    UCHAR Immediate;
    BOOLEAN StartReturns;
    BOOLEAN OwnMdl;
    ATA_COMPLETION_ACTION Action;
    PREQUEST_COMPLETION_ROUTINE Complete;
    PATA_DEVICE_REQUEST Request;
    NTSTATUS Returned;
    NTSTATUS Status;
    ULONG Done;
} TEST_IO, *PTEST_IO;

static ATAPORT_CHANNEL_EXTENSION Channel;
static ATAPORT_DEVICE_EXTENSION Devices[2];
static ATA_DEVICE_REQUEST Requests[2][32];
static DEVICE_OBJECT Pdo[2], Fdo;
static DRIVER_OBJECT Driver;
static CONTROLLER_OBJECT Controller;
static DMA_ADAPTER Adapter;
static UCHAR Data[PAGE_SIZE * 3];
static ULONG BusyCounter;
static CHAR Log[8192];
static PATAPORT_PORT_DATA const Port = &Channel.PortData;

static BOOLEAN OtherProcessor, Freed, SlotRefused, ListFails, ListDeferred, PioRefused, MapFails, ReservedFails, Quiet;
static PTEST_IO Deferred;
static PDRIVER_LIST_CONTROL DeferredRoutine;
static ULONG TimedOut, PowerRequests;

static VOID Note(PCSTR Format, ...)
{
    size_t Length = strlen(Log);
    va_list Arguments;

    if (Quiet)
        return;
    va_start(Arguments, Format);
    if (Length)
        Log[Length++] = ' ';
    vsnprintf(Log + Length, sizeof(Log) - Length, Format, Arguments);
    va_end(Arguments);
}

static VOID ExpectLog(int Line, PCSTR Expected)
{
    HOST_CHECK_MSG(!strcmp(Log, Expected), "line %d: \"%s\", expected \"%s\"", Line, Log, Expected);
    Log[0] = 0;
}
#define EXPECT(Text) ExpectLog(__LINE__, Text)

/* Locks that really wait, with a hook for what another processor does just before one is taken */
static PKSPIN_LOCK HookedLock;
static VOID (*LockHook)(VOID);

VOID KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock);

VOID KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    VOID (*Hook)(VOID) = LockHook;

    if (Hook && SpinLock == HookedLock)
    {
        LockHook = NULL;
        OtherProcessor = TRUE;
        Hook();
        OtherProcessor = FALSE;
    }
    while (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE))
        YieldProcessor();
}

static KSPIN_LOCK InterruptLock, ListLock;
static VOID (*InterruptHook)(VOID);

KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    KIRQL Old;
    VOID (*Hook)(VOID) = InterruptHook;

    if (Hook)
    {
        InterruptHook = NULL;
        OtherProcessor = TRUE;
        Hook();
        OtherProcessor = FALSE;
    }
    Old = KfRaiseIrql(HIGH_LEVEL);
    KefAcquireSpinLockAtDpcLevel(&InterruptLock);
    return Old;
}
VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    KefReleaseSpinLockFromDpcLevel(&InterruptLock);
    KeLowerIrql(OldIrql);
}

PSLIST_ENTRY ExpInterlockedPushEntrySList(PSLIST_HEADER ListHead, PSLIST_ENTRY Entry)
{
    PSLIST_ENTRY First;

    KefAcquireSpinLockAtDpcLevel(&ListLock);
    First = (PSLIST_ENTRY)(ULONG_PTR)ListHead->Region;
    Entry->Next = First;
    ListHead->Region = (ULONGLONG)(ULONG_PTR)Entry;
    KefReleaseSpinLockFromDpcLevel(&ListLock);
    return First;
}
PSLIST_ENTRY ExpInterlockedFlushSList(PSLIST_HEADER ListHead)
{
    PSLIST_ENTRY First;

    KefAcquireSpinLockAtDpcLevel(&ListLock);
    First = (PSLIST_ENTRY)(ULONG_PTR)ListHead->Region;
    ListHead->Region = 0;
    KefReleaseSpinLockFromDpcLevel(&ListLock);
    return First;
}

static PTEST_IO FromRequest(PATA_DEVICE_REQUEST Request) { return CONTAINING_RECORD(Request->Srb, TEST_IO, Srb); }

/* What the rest of the driver does */
UCHAR AtaReqExecuteScsi(PATAPORT_DEVICE_EXTENSION DevExt, PATA_DEVICE_REQUEST Request, PSCSI_REQUEST_BLOCK Srb)
{
    PTEST_IO Io = CONTAINING_RECORD(Srb, TEST_IO, Srb);

    HOST_CHECK(Request->Flags == 0 && Request->State == 0 && Request->Complete == NULL);
    HOST_CHECK(Request->Srb == Srb && Request->Irp == Io->Irp && Request->Mdl == Io->Irp->MdlAddress);
    HOST_CHECK(Request->DataBuffer == Srb->DataBuffer && Request->DataTransferLength == Srb->DataTransferLength);
    HOST_CHECK(Request->TimeOut == Srb->TimeOutValue && Request->Device == (PATA_IO_CONTEXT_COMMON)&DevExt->Device);
    Io->Request = Request;
    Request->Flags = Io->Flags;
    Request->Complete = Io->Complete;
    if (Io->OwnMdl)
        HOST_CHECK(AtaReqAllocateMdl(Request));
    return Io->Immediate;
}
UCHAR AtaReqSmartIoControl(PATAPORT_DEVICE_EXTENSION DevExt, PATA_DEVICE_REQUEST Request, PSCSI_REQUEST_BLOCK Srb)
{
    Note("smart(%c)", CONTAINING_RECORD(Srb, TEST_IO, Srb)->Name);
    return AtaReqExecuteScsi(DevExt, Request, Srb);
}
BOOLEAN AtaReqDmaTransferToPioTransfer(PATA_DEVICE_REQUEST Request)
{
    Note("pio(%c)", FromRequest(Request)->Name);
    if (PioRefused)
        return FALSE;
    Request->Flags &= ~REQUEST_DMA_FLAGS;
    return TRUE;
}
NTSTATUS AtaPdoHandleMiniportSmartVersion(PATAPORT_DEVICE_EXTENSION DevExt, PSCSI_REQUEST_BLOCK Srb) { Srb->SrbStatus = SRB_STATUS_SUCCESS; Note("version"); return STATUS_SUCCESS; }
NTSTATUS AtaPdoHandleMiniportIdentify(PATAPORT_DEVICE_EXTENSION DevExt, PSCSI_REQUEST_BLOCK Srb) { Srb->SrbStatus = SRB_STATUS_ERROR; Note("identify"); return STATUS_IO_DEVICE_ERROR; }
VOID AtaPortTimeout(PATAPORT_PORT_DATA PortData, ULONG Slot)
{
    HOST_CHECK(InterruptLock != 0);
    TimedOut |= 1UL << Slot;
    Note("timeout(%u)", (unsigned)Slot);
}

/* The channel */
static BOOLEAN AllocateSlot(PVOID Context, PATA_DEVICE_REQUEST Request, BOOLEAN Allocate)
{
    HOST_CHECK(Context == &Channel && Port->QueueLock != 0 && KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (!Allocate)
        Note("free(%c)", FromRequest(Request)->Name);
    return !Allocate || !SlotRefused;
}
static VOID PreparePrdTable(PVOID Context, PATA_DEVICE_REQUEST Request, PSCATTER_GATHER_LIST List)
{
    HOST_CHECK(Request->SgList == List && (Request->Flags & REQUEST_FLAG_HAS_SG_LIST));
    Note("prd(%c)", Request->Srb ? FromRequest(Request)->Name : '-');
}
static VOID PrepareIo(PVOID Context, PATA_DEVICE_REQUEST Request)
{
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL && (OtherProcessor || Port->QueueLock == 0));
}
static BOOLEAN StartIo(PVOID Context, PATA_DEVICE_REQUEST Request)
{
    HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL && InterruptLock != 0);
    HOST_CHECK(Port->ActiveSlotsBitmap & (1UL << Request->Slot));
    if (!Request->Srb)
    {
        Note("start(-)");
        return FALSE;
    }
    Note("start(%c%u)", FromRequest(Request)->Name, (unsigned)Request->Slot);
    return FromRequest(Request)->StartReturns;
}

/* Memory, controller and power */
static SCATTER_GATHER_LIST SgList;

static NTSTATUS NTAPI GetScatterGatherList(PDMA_ADAPTER DmaAdapter, PDEVICE_OBJECT DeviceObject, PMDL Mdl, PVOID CurrentVa, ULONG Length,
                                           PDRIVER_LIST_CONTROL Routine, PVOID Context, BOOLEAN WriteToDevice)
{
    PATA_DEVICE_REQUEST Request = Context;

    HOST_CHECK(DmaAdapter == &Adapter && DeviceObject == Port->ChannelObject && Mdl == Request->Mdl);
    HOST_CHECK(CurrentVa == Request->DataBuffer && Length == Request->DataTransferLength);
    HOST_CHECK(WriteToDevice == ((Request->Flags & REQUEST_FLAG_DATA_OUT) != 0) && KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (ListFails)
        return STATUS_INSUFFICIENT_RESOURCES;
    Note("list(%c)", FromRequest(Request)->Name);
    if (ListDeferred)
    {
        Deferred = FromRequest(Request);
        DeferredRoutine = Routine;
    }
    else
        Routine(DeviceObject, NULL, &SgList, Context);
    return STATUS_SUCCESS;
}
static VOID NTAPI PutScatterGatherList(PDMA_ADAPTER DmaAdapter, PSCATTER_GATHER_LIST List, BOOLEAN WriteToDevice)
{
    HOST_CHECK(DmaAdapter == &Adapter && List == &SgList);
    Note("unlist(%u)", WriteToDevice);
}
static DMA_OPERATIONS Operations = { .Size = sizeof(DMA_OPERATIONS), .GetScatterGatherList = GetScatterGatherList, .PutScatterGatherList = PutScatterGatherList };

PVOID MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE Mode, MEMORY_CACHING_TYPE Cache, PVOID Address, ULONG BugCheck, ULONG Priority)
{
    if (MapFails)
        return NULL;
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
}
PVOID MmMapLockedPagesWithReservedMapping(PVOID Address, ULONG Tag, PMDL Mdl, MEMORY_CACHING_TYPE Cache)
{
    HOST_CHECK(Address == Port->ReservedVaSpace && Tag == ATAPORT_TAG && Cache == MmCached && Port->ReservedMappingLock == 1);
    Note("reserve");
    return ReservedFails ? NULL : MmGetMdlVirtualAddress(Mdl);
}
VOID MmUnmapReservedMapping(PVOID Address, ULONG Tag, PMDL Mdl)
{
    HOST_CHECK(Address == Port->ReservedVaSpace && Tag == ATAPORT_TAG && Port->ReservedMappingLock == 1);
    Note("unreserve");
}

static PDRIVER_CONTROL WaitingRoutine;
static PVOID WaitingContext;
static BOOLEAN ControllerBusy;

VOID IoAllocateController(PCONTROLLER_OBJECT Object, PDEVICE_OBJECT DeviceObject, PDRIVER_CONTROL Routine, PVOID Context)
{
    HOST_CHECK(Object == &Controller && KeGetCurrentIrql() == DISPATCH_LEVEL && Port->QueueLock == 0);
    if (ControllerBusy)
    {
        WaitingRoutine = Routine;
        WaitingContext = Context;
        return;
    }
    ControllerBusy = TRUE;
    Note("own");
    HOST_CHECK(Routine(DeviceObject, NULL, NULL, Context) == KeepObject);
}
VOID IoFreeController(PCONTROLLER_OBJECT Object)
{
    PDRIVER_CONTROL Routine = WaitingRoutine;

    HOST_CHECK(Object == &Controller && ControllerBusy);
    Note("disown");
    ControllerBusy = FALSE;
    WaitingRoutine = NULL;
    if (Routine)
        IoAllocateController(Object, Port->ChannelObject, Routine, WaitingContext);
}

NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Routine, PVOID Context, PIRP *Irp)
{
    HOST_CHECK(Minor == IRP_MN_SET_POWER && State.DeviceState == PowerDeviceD0 && !Routine);
    PowerRequests++;
    return STATUS_PENDING;
}

/* A port with two devices */
static VOID Start(ULONG Depth)
{
    ULONG i, j;

    memset(&Channel, 0, sizeof(Channel));
    memset(Devices, 0, sizeof(Devices));
    memset(Requests, 0, sizeof(Requests));
    Log[0] = 0;
    Channel.Common.Flags = DO_IS_FDO;
    Channel.Common.Self = &Fdo;
    Fdo.DeviceExtension = &Channel;
    Fdo.DriverObject = Pdo[0].DriverObject = Pdo[1].DriverObject = &Driver;
    Driver.MajorFunction[IRP_MJ_SCSI] = AtaDispatchScsi;
    Port->ChannelContext = &Channel;
    Port->ChannelObject = &Fdo;
    Port->AllocateSlot = AllocateSlot;
    Port->PreparePrdTable = PreparePrdTable;
    Port->PrepareIo = PrepareIo;
    Port->StartIo = StartIo;
    Port->DmaAdapter = &Adapter;
    Adapter.DmaOperations = &Operations;
    Port->HwSyncObject = &Controller;
    Port->InterruptFlags = PORT_INT_FLAG_IS_IO_ACTIVE;
    Port->QueueDepth = Depth;
    Port->FreeSlotsBitmap = Port->MaxSlotsBitmap = NUM_TO_BITMAP(Depth);
    Port->LastUsedSlot = 31;
    InitializeListHead(&Port->PortQueueList);
    KeInitializeEvent(&Port->QueueStoppedEvent, NotificationEvent, FALSE);
    for (i = 0; i < 2; i++)
    {
        PATAPORT_IO_CONTEXT Device = &Devices[i].Device;

        Devices[i].Common.Self = &Pdo[i];
        Devices[i].Common.FdoExt = &Channel;
        Devices[i].Common.DevicePowerState = PowerDeviceD0;
        Devices[i].Common.SystemPowerState = PowerSystemWorking;
        IoInitializeRemoveLock(&Devices[i].Common.RemoveLock, 0, 0, 0);
        Pdo[i].DeviceExtension = &Devices[i];
        Device->PortData = Port;
        Device->PowerIdleCounter = &BusyCounter;
        Device->AtaScsiAddress.TargetId = (UCHAR)(i + 1);
        Device->AtaScsiAddress.PathId = 3;
        Device->AtaScsiAddress.Lun = 5;
        Device->TransportFlags = Depth << DEVICE_QUEUE_DEPTH_SHIFT;
        Device->FreeRequestsBitmap = Device->MaxRequestsBitmap = NUM_TO_BITMAP(Depth);
        Device->Requests = Requests[i];
        InitializeListHead(&Device->DeviceQueueList);
        KeInitializeEvent(&Device->QueueStoppedEvent, NotificationEvent, FALSE);
        for (j = 0; j < Depth; j++)
        {
            Requests[i][j].Device = (PATA_IO_CONTEXT_COMMON)Device;
#if DBG
            Requests[i][j].Signature = ATA_DEVICE_REQUEST_SIGNATURE;
#endif
        }
    }
    KeInitializeDpc(&AtapCompletionDpc, AtaReqCompletionDpc, NULL);
    InitializeSListHead(&AtapCompletionQueueList);
}

static NTSTATUS NTAPI Completed(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PTEST_IO Io = Context;

    Io->Status = Irp->IoStatus.Status;
    if (!Quiet && !OtherProcessor)
        HOST_CHECK(Devices[0].Device.QueueLock == 0 && Devices[1].Device.QueueLock == 0 && Port->QueueLock == 0);
    Note("done(%c)", Io->Name);
    if (Freed)
        memset(&Irp->Tail.Overlay.DriverContext, 0xDD, sizeof(Irp->Tail.Overlay.DriverContext));
    __atomic_add_fetch(&Io->Done, 1, __ATOMIC_SEQ_CST);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static PTEST_IO NewIo(CHAR Name, UCHAR Function)
{
    PTEST_IO Io = calloc(1, sizeof(*Io));

    Io->Name = Name;
    Io->Immediate = SRB_STATUS_PENDING;
    Io->Irp = HostAllocateIrp(2);
    Io->Srb.Length = sizeof(Io->Srb);
    Io->Srb.Function = Function;
    Io->Srb.OriginalRequest = Io->Irp;
    Io->Srb.TimeOutValue = 10;
    Io->Srb.SrbExtension = Io;
    return Io;
}

static PTEST_IO Submit(ULONG Device, PTEST_IO Io)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Io->Irp);

    Stack->MajorFunction = IRP_MJ_SCSI;
    Stack->Parameters.Scsi.Srb = &Io->Srb;
    IoSetCompletionRoutine(Io->Irp, Completed, Io, TRUE, TRUE, TRUE);
    Io->Returned = IofCallDriver(&Pdo[Device], Io->Irp);
    return Io;
}

static PTEST_IO Send(ULONG Device, CHAR Name) { return Submit(Device, NewIo(Name, SRB_FUNCTION_EXECUTE_SCSI)); }
static PTEST_IO SendSorted(ULONG Device, CHAR Name, ULONG Key)
{
    PTEST_IO Io = NewIo(Name, SRB_FUNCTION_EXECUTE_SCSI);

    Io->Srb.QueueSortKey = Key;
    return Submit(Device, Io);
}
static PTEST_IO SendFlags(ULONG Device, CHAR Name, ULONG Flags)
{
    PTEST_IO Io = NewIo(Name, SRB_FUNCTION_EXECUTE_SCSI);

    Io->Flags = Flags;
    return Submit(Device, Io);
}
static PTEST_IO NewData(CHAR Name, ULONG Flags, ULONG Offset, ULONG Length)
{
    PTEST_IO Io = NewIo(Name, SRB_FUNCTION_EXECUTE_SCSI);

    Io->Flags = Flags;
    MmInitializeMdl(&Io->Mdl, Data, sizeof(Data));
    Io->Mdl.MdlFlags |= MDL_PAGES_LOCKED;
    Io->Irp->MdlAddress = &Io->Mdl;
    Io->Srb.DataBuffer = Data + Offset;
    Io->Srb.DataTransferLength = Length;
    return Io;
}
static NTSTATUS Function(ULONG Device, UCHAR Code)
{
    PTEST_IO Io = NewIo('f', Code);
    CHAR Saved[sizeof(Log)];

    Submit(Device, Io);
    memcpy(Saved, Log, sizeof(Log));
    HOST_CHECK(Io->Done == 1 && Io->Srb.SrbStatus == SRB_STATUS_SUCCESS && Io->Status == STATUS_SUCCESS);
    return Io->Returned;
}

static VOID RunDpcs(VOID)
{
    while (AtapCompletionDpc.DpcData)
        HostRunDpc(&AtapCompletionDpc);
}
static VOID Interrupt(PTEST_IO Io, UCHAR SrbStatus, UCHAR State)
{
    KIRQL Old = KeAcquireInterruptSpinLock(NULL);

    HOST_CHECK(Port->ActiveSlotsBitmap & (1UL << Io->Request->Slot));
    HOST_CHECK(Port->Slots[Io->Request->Slot] == Io->Request);
    Port->ActiveSlotsBitmap &= ~(1UL << Io->Request->Slot);
    Io->Request->SrbStatus = SrbStatus;
    Io->Request->InternalState = State;
    AtaReqStartCompletionDpc(Io->Request);
    KeReleaseInterruptSpinLock(NULL, Old);
}
static VOID Finish(PTEST_IO Io, UCHAR SrbStatus)
{
    Interrupt(Io, SrbStatus, REQUEST_STATE_NONE);
    RunDpcs();
}
static VOID Good(PTEST_IO Io) { Finish(Io, SRB_STATUS_SUCCESS); }

static PTEST_IO WaitedFor;

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;

    if (!Event->Header.SignalState && WaitedFor)
    {
        PTEST_IO Io = WaitedFor;

        WaitedFor = NULL;
        Note("wait");
        Good(Io);
    }
    if (!Event->Header.SignalState)
        HostFail("a wait never ends");
    return STATUS_SUCCESS;
}

static VOID Idle(VOID)
{
    ULONG i;

    HOST_CHECK(Port->FreeSlotsBitmap == Port->MaxSlotsBitmap && Port->AllocatedSlots == 0 && Port->ActiveTimersBitmap == 0);
    HOST_CHECK(IsListEmpty(&Port->PortQueueList) && Port->QueueFlags == 0 && Port->ActiveSlotsBitmap == 0);
    HOST_CHECK(Port->ReservedMappingLock == 0 && !ControllerBusy);
    for (i = 0; i < 2; i++)
    {
        HOST_CHECK(Devices[i].Device.FreeRequestsBitmap == Devices[i].Device.MaxRequestsBitmap);
        HOST_CHECK(IsListEmpty(&Devices[i].Device.DeviceQueueList) && Devices[i].Device.QueueFlags == 0);
        HOST_CHECK(Devices[i].Common.RemoveLock.Common.IoCount == 1);
    }
}

static VOID TestSingle(VOID)
{
    PTEST_IO A;

    Start(1);
    BusyCounter = 7;
    A = Send(0, 'a');
    EXPECT("start(a0)");
    HOST_CHECK(A->Returned == STATUS_PENDING && !A->Done && BusyCounter == 0);
    HOST_CHECK(A->Srb.PathId == 3 && A->Srb.TargetId == 1 && A->Srb.Lun == 5 && A->Srb.SrbExtension == NULL);
    HOST_CHECK(Port->TimerCount[0] == 10 && Port->ActiveTimersBitmap == 1 && Port->AllocatedSlots == -1);
    Good(A);
    EXPECT("free(a) done(a)");
    HOST_CHECK(A->Status == STATUS_SUCCESS && A->Srb.SrbStatus == SRB_STATUS_SUCCESS);
    BusyCounter = 7;
    A = NewIo('b', SRB_FUNCTION_EXECUTE_SCSI);
    A->Srb.SrbFlags = SRB_FLAGS_NO_KEEP_AWAKE;
    A->StartReturns = TRUE;
    Submit(0, A);
    HOST_CHECK(BusyCounter == 7);
    A->Request->DataTransferLength = 77;
    Good(A);
    HOST_CHECK(A->Irp->IoStatus.Information == 77);
    Idle();
}

static VOID TestStatus(VOID)
{
    static const struct { UCHAR Srb; NTSTATUS Status; } Table[] =
    {
        { SRB_STATUS_SUCCESS, STATUS_SUCCESS }, { SRB_STATUS_TIMEOUT, STATUS_IO_TIMEOUT }, { SRB_STATUS_NO_DEVICE, STATUS_DEVICE_DOES_NOT_EXIST },
        { SRB_STATUS_DATA_OVERRUN, STATUS_BUFFER_OVERFLOW }, { SRB_STATUS_SELECTION_TIMEOUT, STATUS_DEVICE_NOT_CONNECTED },
        { SRB_STATUS_INVALID_REQUEST, STATUS_INVALID_DEVICE_REQUEST }, { SRB_STATUS_ERROR, STATUS_IO_DEVICE_ERROR },
        { SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID, STATUS_IO_DEVICE_ERROR }, { SRB_STATUS_BUS_RESET, STATUS_IO_DEVICE_ERROR },
    };
    PTEST_IO A;
    ULONG i;

    Start(2);
    for (i = 0; i < RTL_NUMBER_OF(Table); i++)
    {
        A = Send(0, 'a');
        Good(A);
        A = Send(0, 'a');
        Finish(A, Table[i].Srb);
        HOST_CHECK_MSG(A->Status == Table[i].Status && A->Srb.SrbStatus == Table[i].Srb, "SRB status %#x gives %#x", Table[i].Srb, (unsigned)A->Status);

        /* The translation can end a request at once */
        A = NewIo('i', SRB_FUNCTION_EXECUTE_SCSI);
        A->Immediate = Table[i].Srb;
        Log[0] = 0;
        Submit(0, A);
        HOST_CHECK(A->Returned == STATUS_PENDING && !A->Done);
        RunDpcs();
        EXPECT("done(i)");
        HOST_CHECK(A->Done == 1 && A->Status == Table[i].Status && A->Srb.SrbStatus == Table[i].Srb);
    }
    Idle();
    A = Submit(0, NewIo('s', SRB_FUNCTION_SHUTDOWN));
    RunDpcs();
    HOST_CHECK(A->Done == 1 && A->Status == STATUS_SUCCESS);
    A = Submit(0, NewIo('s', SRB_FUNCTION_FLUSH));
    RunDpcs();
    HOST_CHECK(A->Done == 1 && A->Status == STATUS_SUCCESS);
    Idle();
}

static VOID TestSortedQueue(VOID)
{
    PTEST_IO Io[6];
    ULONG i;

    Start(1);
    Io[0] = SendSorted(0, 'a', 50);
    Io[1] = SendSorted(0, 'b', 70);
    Io[2] = SendSorted(0, 'c', 20);
    Io[3] = SendSorted(0, 'd', 70);
    Io[4] = SendSorted(0, 'e', 30);
    EXPECT("start(a0)");
    for (i = 0; i < 5; i++)
        HOST_CHECK(Io[i]->Returned == STATUS_PENDING);
    Good(Io[0]);
    EXPECT("free(a) start(c0) done(a)");
    Good(Io[2]);
    EXPECT("free(c) start(e0) done(c)");
    Good(Io[4]);
    EXPECT("free(e) start(b0) done(e)");
    Good(Io[1]);
    EXPECT("free(b) start(d0) done(b)");
    Good(Io[3]);
    EXPECT("free(d) done(d)");
    Idle();
}

static VOID TestSlots(VOID)
{
    PTEST_IO A, B, C, D, E;

    /* The slots go round */
    Start(4);
    A = SendFlags(0, 'a', REQUEST_FLAG_NCQ);
    B = SendFlags(0, 'b', REQUEST_FLAG_NCQ);
    EXPECT("start(a0) start(b1)");
    HOST_CHECK(Port->AllocatedSlots == 2 && Port->FreeSlotsBitmap == 0xC);
    Good(A);
    C = SendFlags(0, 'c', REQUEST_FLAG_NCQ);
    D = SendFlags(1, 'd', REQUEST_FLAG_NCQ);
    E = SendFlags(1, 'e', REQUEST_FLAG_NCQ);
    EXPECT("free(a) done(a) start(c2) start(d3) start(e0)");
    Good(B); Good(C); Good(D); Good(E);
    Log[0] = 0;
    Idle();

    /* A queued command and another one exclude each other */
    A = SendFlags(0, 'a', REQUEST_FLAG_NCQ);
    B = SendFlags(1, 'b', 0);
    C = SendFlags(1, 'c', REQUEST_FLAG_NCQ);
    EXPECT("start(a1)");
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT && !IsListEmpty(&Port->PortQueueList));
    Good(A);
    EXPECT("free(a) start(b2) done(a)");
    HOST_CHECK(Devices[1].Device.QueueFlags == 0 && Port->AllocatedSlots == -1);
    A = SendFlags(0, 'd', REQUEST_FLAG_NCQ);
    EXPECT("");
    Good(B);
    EXPECT("free(b) start(d3) start(c0) done(b)");
    Good(A); Good(C);
    Log[0] = 0;
    Idle();

    /* A command that needs the port for itself */
    A = SendFlags(0, 'a', 0);
    B = SendFlags(1, 'b', REQUEST_FLAG_EXCLUSIVE);
    EXPECT("start(a1)");
    Good(A);
    EXPECT("free(a) start(b2) done(a)");
    HOST_CHECK(Port->QueueFlags == PORT_QUEUE_FLAG_EXCLUSIVE_MODE);
    A = SendFlags(0, 'c', 0);
    EXPECT("");
    Good(B);
    EXPECT("free(b) start(c3) done(b)");
    HOST_CHECK(Port->QueueFlags == 0);
    Good(A);
    Log[0] = 0;
    Idle();

    /* The device takes fewer commands than the port */
    Devices[0].Device.TransportFlags = 1 << DEVICE_QUEUE_DEPTH_SHIFT;
    A = SendFlags(0, 'a', REQUEST_FLAG_NCQ);
    B = SendFlags(0, 'b', REQUEST_FLAG_NCQ);
    EXPECT("start(a0)");
    Good(A);
    EXPECT("free(a) start(b1) done(a)");
    Good(B);
    Log[0] = 0;

    /* The channel refuses the slot, and the request goes to the end of the queue */
    A = SendFlags(0, 'a', 0);
    SlotRefused = TRUE;
    B = SendFlags(1, 'b', 0);
    C = SendFlags(0, 'c', 0);
    D = SendFlags(0, 'd', 0);
    HOST_CHECK(Devices[0].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT && Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT);
    Good(A);
    EXPECT("start(a2) free(a) done(a)");
    HOST_CHECK(Devices[0].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT && Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT);
    SlotRefused = FALSE;
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    EXPECT("start(c3) start(d0)");
    Good(C);
    EXPECT("free(c) start(b1) done(c)");
    Good(B); Good(D);
    Idle();
}

static VOID TestData(VOID)
{
    PTEST_IO A;

    Start(1);
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN, 100, 512));
    EXPECT("start(a0)");
    HOST_CHECK(A->Request->DataBuffer == Data + 100);
    Good(A);
    HOST_CHECK(A->Irp->IoStatus.Information == 512);
    Log[0] = 0;

    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_OUT | REQUEST_DMA_FLAGS, 200, 1024));
    EXPECT("list(a) prd(a) start(a0)");
    Good(A);
    EXPECT("unlist(1) free(a) done(a)");
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN | REQUEST_DMA_FLAGS, 0, 1024));
    Good(A);
    Log[0] = 0;

    /* A transfer to the memory of the driver, with a description of its own */
    A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);
    A->Flags = REQUEST_FLAG_DATA_IN;
    A->OwnMdl = TRUE;
    A->Srb.DataBuffer = Data;
    A->Srb.DataTransferLength = 512;
    HostPoolAllocations = HostPoolFrees = 0;
    Submit(0, A);
    HOST_CHECK(HostPoolAllocations == 1 && HostPoolFrees == 0 && A->Request->Mdl != A->Irp->MdlAddress);
    Good(A);
    HOST_CHECK(HostPoolFrees == 1 && A->Done == 1);
    Log[0] = 0;

    /* No list: the transfer goes on without DMA */
    ListFails = TRUE;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN | REQUEST_DMA_FLAGS, 0, 1024));
    EXPECT("pio(a) start(a0)");
    Good(A);
    Log[0] = 0;

    /* Neither: one more try, then the request fails */
    PioRefused = TRUE;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN | REQUEST_DMA_FLAGS, 0, 1024));
    HOST_CHECK(A->Returned == STATUS_PENDING);
    RunDpcs();
    EXPECT("pio(a) free(a) pio(a) free(a) done(a)");
    HOST_CHECK(A->Status == STATUS_INSUFFICIENT_RESOURCES && A->Srb.SrbStatus == SRB_STATUS_INTERNAL_ERROR);
    HOST_CHECK_MSG(A->Irp->IoStatus.Information == 0, "%u bytes of a transfer that never began", (unsigned)A->Irp->IoStatus.Information);
    HOST_CHECK((NTSTATUS)A->Srb.InternalStatus == STATUS_INSUFFICIENT_RESOURCES);

    /* A channel without PIO never asks for it */
    Devices[0].Device.DeviceFlags = DEVICE_PIO_VIA_DMA;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN, 0, 1024));
    RunDpcs();
    EXPECT("free(a) free(a) done(a)");
    ListFails = PioRefused = FALSE;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN, 0, 1024));
    EXPECT("list(a) prd(a) start(a0)");
    Good(A);
    Log[0] = 0;
    Devices[0].Device.DeviceFlags = 0;

    /* No address for the data */
    MapFails = TRUE;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN, 0, 1024));
    RunDpcs();
    EXPECT("free(a) free(a) done(a)");
    HOST_CHECK(A->Status == STATUS_INSUFFICIENT_RESOURCES);
    Port->ReservedVaSpace = Data;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN, 64, 1024));
    EXPECT("reserve start(a0)");
    HOST_CHECK(A->Request->DataBuffer == Data + 64);
    Good(A);
    EXPECT("unreserve free(a) done(a)");
    HOST_CHECK(Port->ReservedMappingLock == 0);
    ReservedFails = TRUE;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN, 0, 1024));
    RunDpcs();
    EXPECT("reserve free(a) reserve free(a) done(a)");
    HOST_CHECK(Port->ReservedMappingLock == 0);
    ReservedFails = FALSE;
    Port->ReservedMappingLock = 1;
    A = Submit(0, NewData('a', REQUEST_FLAG_DATA_IN, 0, 1024));
    RunDpcs();
    EXPECT("free(a) free(a) done(a)");
    Port->ReservedMappingLock = 0;
    A = NewData('a', REQUEST_FLAG_DATA_IN, 0, 1024);
    A->Mdl.ByteCount = PAGE_SIZE * (ATA_RESERVED_PAGES + 1);
    Submit(0, A);
    RunDpcs();
    EXPECT("free(a) free(a) done(a)");
    Idle();
}

static ATA_COMPLETION_ACTION InternalDone(PATA_DEVICE_REQUEST Request) { Note("internal"); return COMPLETE_IRP; }

static VOID TestInternal(VOID)
{
    PATA_DEVICE_REQUEST Request = &Port->Worker.InternalRequest;
    KIRQL Old;

    Start(1);
#if DBG
    Request->Signature = ATA_DEVICE_REQUEST_SIGNATURE;
#endif
    Port->InterruptFlags = 0;
    Request->Device = (PATA_IO_CONTEXT_COMMON)&Devices[0].Device;
    Request->Complete = InternalDone;
    Request->TimeOut = 3;
    Request->DataTransferLength = 96;
    Port->Slots[0] = Request;
    Devices[0].Device.LocalBuffer = Data;
    Old = KfRaiseIrql(DISPATCH_LEVEL);
    Request->Flags = REQUEST_FLAG_INTERNAL | REQUEST_FLAG_DATA_IN | REQUEST_FLAG_HAS_LOCAL_BUFFER;
    AtaReqSendRequest(Request);
    HOST_CHECK(Request->DataBuffer == Data && Port->ActiveSlotsBitmap == 1 && Port->TimerCount[0] == 3);
    Port->ActiveSlotsBitmap = 0;
    Request->Flags = REQUEST_FLAG_INTERNAL | REQUEST_FLAG_DATA_IN | REQUEST_FLAG_HAS_LOCAL_BUFFER | REQUEST_FLAG_PROGRAM_DMA;
    AtaReqSendRequest(Request);
    HOST_CHECK(Request->SgList == (PSCATTER_GATHER_LIST)Port->LocalSgListBuffer && Request->SgList->Elements[0].Length == 96);
    Port->ActiveSlotsBitmap = 0;
    AtaReqStartCompletionDpc(Request);
    KeLowerIrql(Old);
    RunDpcs();
    EXPECT("start(-) prd(-) start(-) internal");
    HOST_CHECK(Port->FreeSlotsBitmap == 1 && Devices[0].Device.FreeRequestsBitmap == 1);
}

static ATA_COMPLETION_ACTION KeepIrp(PATA_DEVICE_REQUEST Request)
{
    HOST_CHECK(Devices[0].Device.QueueLock != 0);
    Note("complete(%c)", FromRequest(Request)->Name);
    return FromRequest(Request)->Action;
}

static VOID TestCompletionRoutine(VOID)
{
    PTEST_IO A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);

    Start(1);
    A->Complete = KeepIrp;
    Submit(0, A);
    Good(A);
    EXPECT("start(a0) complete(a) free(a) done(a)");
    A = NewIo('b', SRB_FUNCTION_EXECUTE_SCSI);
    A->Complete = KeepIrp;
    A->Action = COMPLETE_NO_IRP;
    Submit(0, A);
    Good(A);
    EXPECT("start(b0) complete(b) free(b)");
    HOST_CHECK(!A->Done);

    /* Who keeps the IRP keeps the device with it */
    HOST_CHECK(Devices[0].Common.RemoveLock.Common.IoCount == 2);
    IoReleaseRemoveLock(&Devices[0].Common.RemoveLock, A->Irp);
    A = NewIo('c', SRB_FUNCTION_EXECUTE_SCSI);
    A->Complete = KeepIrp;
    A->Immediate = SRB_STATUS_ERROR;
    Submit(0, A);
    RunDpcs();
    EXPECT("done(c)");
    Idle();
}

/* As the completion routines of READ CAPACITY and MODE SENSE do */
static ATA_COMPLETION_ACTION Answer(PATA_DEVICE_REQUEST Request)
{
    Note("answer(%c)", FromRequest(Request)->Name);
    Request->SrbStatus = SRB_STATUS_SUCCESS;
    return COMPLETE_IRP;
}

/* A command that never ran goes back to the queue, and nobody evaluates its result */
static VOID TestCommandNeverRan(VOID)
{
    PTEST_IO A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);

    Start(1);
    A->Complete = Answer;
    Submit(0, A);
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PORT_BUSY);
    Interrupt(A, SRB_STATUS_BUSY, REQUEST_STATE_REQUEUE);
    RunDpcs();
    HOST_CHECK_MSG(!A->Done, "a command that never ran ends with %#x", (unsigned)A->Status);
    EXPECT("start(a0) free(a)");
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PORT_BUSY);
    EXPECT("start(a0)");
    if (!A->Done)
        Good(A);
    EXPECT("answer(a) free(a) done(a)");
}

/* The data is in place only when the list has been given back */
static VOID TestDataBeforeResult(VOID)
{
    PTEST_IO A = NewData('a', REQUEST_FLAG_DATA_IN | REQUEST_DMA_FLAGS, 0, 512);

    Start(1);
    A->Complete = Answer;
    Submit(0, A);
    Good(A);
    EXPECT("list(a) prd(a) start(a0) unlist(0) answer(a) free(a) done(a)");
    Idle();
}

static VOID TestFreeze(VOID)
{
    static const ULONG Reasons[] = { QUEUE_FLAG_FROZEN_PORT_BUSY, QUEUE_FLAG_FROZEN_PNP, QUEUE_FLAG_FROZEN_POWER, QUEUE_FLAG_FROZEN_QUEUE_LOCK,
                                     QUEUE_FLAG_FROZEN_QUEUE_FREEZE };
    PTEST_IO A, B, C;
    ULONG i;

    Start(2);
    for (i = 0; i < RTL_NUMBER_OF(Reasons); i++)
    {
        BOOLEAN Bypass = Reasons[i] == QUEUE_FLAG_FROZEN_QUEUE_LOCK || Reasons[i] == QUEUE_FLAG_FROZEN_QUEUE_FREEZE;

        AtaReqFreezeQueue(&Devices[0], Reasons[i]);
        A = Send(0, 'a');
        EXPECT("");
        HOST_CHECK(A->Returned == STATUS_PENDING);
        B = NewIo('b', SRB_FUNCTION_EXECUTE_SCSI);
        B->Srb.SrbFlags = SRB_FLAGS_BYPASS_FROZEN_QUEUE | SRB_FLAGS_BYPASS_LOCKED_QUEUE;
        Submit(0, B);
        C = Send(1, 'c');
        if (Bypass)
        {
            HOST_CHECK_MSG(strstr(Log, "start(b") != NULL, "reason %#x: %s", (unsigned)Reasons[i], Log);
            Good(B);
        }
        Good(C);
        HOST_CHECK(strstr(Log, "start(a") == NULL && !A->Done);
        AtaReqThawQueue(&Devices[0], Reasons[i]);
        HOST_CHECK(strstr(Log, "start(a") != NULL);
        Good(A);
        if (!Bypass)
            Good(B);
        Log[0] = 0;
        Idle();
    }

    /* A request that passes the lock is found behind others when a tag gets free */
    Start(1);
    A = Send(0, 'a');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    B = Send(0, 'b');
    C = NewIo('c', SRB_FUNCTION_EXECUTE_SCSI);
    C->Srb.SrbFlags = SRB_FLAGS_BYPASS_LOCKED_QUEUE;
    Submit(0, C);
    Good(A);
    EXPECT("start(a0) free(a) start(c0) done(a)");
    Good(C);
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    EXPECT("free(c) done(c) start(b0)");
    Good(B);
    Idle();
}

/* As many commands start again as the device takes, not one after the other */
static VOID TestThawStartsAll(VOID)
{
    PTEST_IO A, B, C, D;

    Start(3);
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    A = SendFlags(0, 'a', REQUEST_FLAG_NCQ);
    B = SendFlags(0, 'b', REQUEST_FLAG_NCQ);
    C = SendFlags(0, 'c', REQUEST_FLAG_NCQ);
    D = SendFlags(0, 'd', REQUEST_FLAG_NCQ);
    EXPECT("");
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    EXPECT("start(a0) start(b1) start(c2)");
    Good(A);
    EXPECT("free(a) start(d0) done(a)");
    Good(B); Good(C); Good(D);
    Log[0] = 0;
    Idle();

    /* A request that ends at once does not hold up the ones behind it */
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    A = NewIo('a', SRB_FUNCTION_FLUSH);
    Submit(0, A);
    B = SendFlags(0, 'b', REQUEST_FLAG_NCQ);
    C = SendFlags(0, 'c', REQUEST_FLAG_NCQ);
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    RunDpcs();
    HOST_CHECK_MSG(A->Done == 1 && strstr(Log, "start(b") && strstr(Log, "start(c"), "%s", Log);
    Good(B); Good(C);
    Log[0] = 0;
    Idle();

    /* A reason that is left keeps all of them waiting, and a command that needs the port for itself is not passed */
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP | QUEUE_FLAG_FROZEN_POWER);
    A = SendFlags(0, 'a', REQUEST_FLAG_NCQ);
    B = SendFlags(0, 'b', 0);
    C = SendFlags(0, 'c', REQUEST_FLAG_NCQ);
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    EXPECT("");
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_POWER);
    HOST_CHECK_MSG(strstr(Log, "start(a") && !strstr(Log, "start(b") && !strstr(Log, "start(c"), "%s", Log);
    Good(A);
    HOST_CHECK_MSG(strstr(Log, "start(b") && !strstr(Log, "start(c"), "%s", Log);
    Good(B);
    HOST_CHECK_MSG(strstr(Log, "start(c") != NULL, "%s", Log);
    Good(C);
    Idle();
}

static VOID TestErrorFreezes(VOID)
{
    PTEST_IO A, B;

    Start(1);
    A = Send(0, 'a');
    B = Send(0, 'b');
    Interrupt(A, SRB_STATUS_ERROR, REQUEST_STATE_FREEZE_QUEUE);
    RunDpcs();
    EXPECT("start(a0) free(a) done(a)");
    HOST_CHECK(A->Srb.SrbStatus == (SRB_STATUS_ERROR | SRB_STATUS_QUEUE_FROZEN) && A->Status == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Devices[0].Device.QueueFlags == QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
    HOST_CHECK(Function(0, SRB_FUNCTION_RELEASE_QUEUE) == STATUS_SUCCESS);
    EXPECT("start(b0) done(f)");
    Good(B);
    Log[0] = 0;

    A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);
    A->Srb.SrbFlags = SRB_FLAGS_NO_QUEUE_FREEZE;
    Submit(0, A);
    B = Send(0, 'b');
    Interrupt(A, SRB_STATUS_ERROR, REQUEST_STATE_FREEZE_QUEUE);
    RunDpcs();
    EXPECT("start(a0) free(a) start(b0) done(a)");
    HOST_CHECK(A->Srb.SrbStatus == SRB_STATUS_ERROR);
    Good(B);
    Idle();
}

static VOID TestPortStopped(VOID)
{
    PTEST_IO A, B;

    /* The port has stopped, but this device does not know yet */
    Start(2);
    Port->InterruptFlags = 0;
    A = Send(0, 'a');
    RunDpcs();
    EXPECT("free(a)");
    HOST_CHECK(A->Returned == STATUS_PENDING && !A->Done && Devices[0].Device.QueueFlags == QUEUE_FLAG_FROZEN_PORT_BUSY);
    Port->InterruptFlags = PORT_INT_FLAG_IS_IO_ACTIVE;
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PORT_BUSY);
    EXPECT("start(a1)");

    /* Commands that the reset took away are sent again */
    B = Send(0, 'b');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PORT_BUSY);
    Interrupt(A, SRB_STATUS_BUSY, REQUEST_STATE_REQUEUE);
    Interrupt(B, SRB_STATUS_BUSY, REQUEST_STATE_REQUEUE);
    RunDpcs();
    EXPECT("start(b0) free(b) free(a)");
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PORT_BUSY);
    EXPECT("start(b1) start(a0)");
    Good(B);
    Good(A);
    HOST_CHECK(A->Done == 1 && B->Done == 1);
    Idle();
}

static VOID TestPortIdle(VOID)
{
    PTEST_IO A, B;

    Start(2);
    A = Send(0, 'a');
    B = Send(1, 'b');
    Port->QueueFlags |= PORT_QUEUE_FLAG_SIGNAL_STOP;
    Good(A);
    HOST_CHECK(!Port->QueueStoppedEvent.Header.SignalState);
    Good(B);
    HOST_CHECK(Port->QueueStoppedEvent.Header.SignalState == 1);
    Idle();

    /* Commands that wait for the end of the error handling count as idle */
    KeClearEvent(&Port->QueueStoppedEvent);
    A = Send(0, 'a');
    B = Send(1, 'b');
    Port->Worker.PausedSlotsBitmap = 1UL << B->Request->Slot;
    Port->QueueFlags |= PORT_QUEUE_FLAG_SIGNAL_STOP;
    Good(A);
    HOST_CHECK(Port->QueueStoppedEvent.Header.SignalState == 1);
}

static VOID TestQuiesce(VOID)
{
    PTEST_IO A, B, C, Q;

    Start(1);
    HOST_CHECK(Function(0, SRB_FUNCTION_LOCK_QUEUE) == STATUS_SUCCESS);
    HOST_CHECK(Devices[0].Device.QueueFlags == QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    Q = Submit(0, NewIo('q', SRB_FUNCTION_QUIESCE_DEVICE));
    HOST_CHECK(Q->Returned == STATUS_PENDING && Q->Done == 1 && Q->Status == STATUS_SUCCESS && Q->Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Function(0, SRB_FUNCTION_UNLOCK_QUEUE) == STATUS_SUCCESS);
    Log[0] = 0;
    Idle();

    /* With a command under way */
    A = Send(0, 'a');
    B = Send(0, 'b');
    Function(0, SRB_FUNCTION_LOCK_QUEUE);
    Q = Submit(0, NewIo('q', SRB_FUNCTION_QUIESCE_DEVICE));
    HOST_CHECK(Q->Returned == STATUS_PENDING && !Q->Done);
    Good(A);
    HOST_CHECK(Q->Done == 1 && Q->Status == STATUS_SUCCESS && A->Done == 1 && !B->Done);
    HOST_CHECK_MSG(strstr(Log, "done(a) done(q)") != NULL, "%s", Log);
    Log[0] = 0;
    Function(0, SRB_FUNCTION_UNLOCK_QUEUE);
    EXPECT("start(b0) done(f)");

    /* With a request that waits for a slot: it goes back to its device */
    C = Send(1, 'c');
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT);
    Function(1, SRB_FUNCTION_LOCK_QUEUE);
    Q = Submit(1, NewIo('q', SRB_FUNCTION_QUIESCE_DEVICE));
    HOST_CHECK(Q->Done == 1 && !C->Done && IsListEmpty(&Port->PortQueueList));
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    Good(B);
    Function(1, SRB_FUNCTION_UNLOCK_QUEUE);
    Good(C);
    Idle();

    /* A request that passes the lock starts when the last command ends, and is waited for too */
    A = Send(0, 'a');
    Function(0, SRB_FUNCTION_LOCK_QUEUE);
    B = NewIo('b', SRB_FUNCTION_EXECUTE_SCSI);
    B->Srb.SrbFlags = SRB_FLAGS_BYPASS_LOCKED_QUEUE;
    Submit(0, B);
    Q = Submit(0, NewIo('q', SRB_FUNCTION_QUIESCE_DEVICE));
    Good(A);
    HOST_CHECK_MSG(!Q->Done, "the device counts as quiet while a command runs");
    Good(B);
    HOST_CHECK(Q->Done == 1);
    Function(0, SRB_FUNCTION_UNLOCK_QUEUE);
    Idle();

    /* Two at the same time */
    A = Send(0, 'a');
    Function(0, SRB_FUNCTION_LOCK_QUEUE);
    Q = Submit(0, NewIo('q', SRB_FUNCTION_QUIESCE_DEVICE));
    B = Submit(0, NewIo('r', SRB_FUNCTION_QUIESCE_DEVICE));
    HOST_CHECK(!Q->Done && !B->Done);
    Good(A);
    HOST_CHECK_MSG(Q->Done == 1 && B->Done == 1, "of two quiesce requests %u and %u completed", Q->Done, B->Done);
    HOST_CHECK(Q->Status == STATUS_SUCCESS && B->Status == STATUS_SUCCESS && !Devices[0].Device.QuiescenceSrb);
    Function(0, SRB_FUNCTION_UNLOCK_QUEUE);
    Idle();

    /* The wait of the plug and play code */
    A = Send(0, 'a');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    WaitedFor = A;
    AtaReqWaitForOutstandingIoToComplete(&Devices[0].Device, NULL);
    HOST_CHECK(A->Done == 1 && Devices[0].Device.QueueStoppedEvent.Header.SignalState == 1);
    AtaReqWaitForOutstandingIoToComplete(&Devices[0].Device, NULL);
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    Idle();
}

static VOID TestFlush(VOID)
{
    PTEST_IO A, B, C, D;

    Start(1);
    A = Send(0, 'a');
    B = Send(0, 'b');
    C = Send(0, 'c');
    D = Send(1, 'd');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
    Log[0] = 0;
    HOST_CHECK(Function(0, SRB_FUNCTION_FLUSH_QUEUE) == STATUS_SUCCESS);
    EXPECT("done(b) done(c) done(f)");
    HOST_CHECK(B->Status == STATUS_CANCELLED && B->Srb.SrbStatus == SRB_STATUS_ABORTED && C->Status == STATUS_CANCELLED);
    HOST_CHECK(Devices[0].Device.QueueFlags == 0 && !A->Done && !D->Done);

    /* The device goes, with a request that waits for a slot */
    AtaReqFreezeQueue(&Devices[1], QUEUE_FLAG_FROZEN_REMOVED);
    AtaReqFlushDeviceQueue(&Devices[1].Device);
    HOST_CHECK(D->Done == 1 && D->Srb.SrbStatus == SRB_STATUS_ABORTED);
    HOST_CHECK_MSG(D->Status == STATUS_CANCELLED, "a request that waited for a slot ends with %#x", (unsigned)D->Status);
    B = Send(1, 'b');
    HOST_CHECK(B->Done == 1 && B->Status == STATUS_NO_SUCH_DEVICE && B->Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
    Devices[1].Device.QueueFlags = 0;
    Good(A);
    Idle();

    /* Only the request of this device is taken out of the port queue */
    Start(2);
    A = Send(0, 'a');
    SlotRefused = TRUE;
    B = Send(1, 'b');
    C = Send(0, 'c');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    AtaReqFlushDeviceQueue(&Devices[0].Device);
    HOST_CHECK(C->Done == 1 && !B->Done && Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT);
    SlotRefused = FALSE;
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    Good(A);
    Good(B);
    Idle();

    Devices[1].Common.RemoveLock.Common.Removed = TRUE;
    B = Send(1, 'b');
    HOST_CHECK(B->Done == 1 && B->Returned == STATUS_NO_SUCH_DEVICE && B->Status == STATUS_NO_SUCH_DEVICE && B->Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
}

/* The memory of a completed request is gone */
static VOID TestFlushFreed(VOID)
{
    PTEST_IO Io[3];
    ULONG i;

    Start(1);
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    for (i = 0; i < 3; i++)
        Io[i] = Send(0, (CHAR)('a' + i));
    Freed = TRUE;
    AtaReqFlushDeviceQueue(&Devices[0].Device);
    for (i = 0; i < 3; i++)
        HOST_CHECK(Io[i]->Done == 1);
}

static VOID TestCancel(VOID)
{
    PTEST_IO A, B, C;

    Start(1);
    A = Send(0, 'a');
    B = Send(0, 'b');
    C = Send(0, 'c');
    HOST_CHECK(IoCancelIrp(B->Irp));
    HOST_CHECK(B->Done == 1 && B->Status == STATUS_CANCELLED && B->Srb.SrbStatus == SRB_STATUS_ABORTED);
    HOST_CHECK(!IoCancelIrp(A->Irp) && !A->Done);
    Good(A);
    Good(C);
    HOST_CHECK(A->Status == STATUS_SUCCESS && C->Status == STATUS_SUCCESS);

    /* Cancelled before it arrives */
    A = Send(0, 'a');
    B = NewIo('b', SRB_FUNCTION_EXECUTE_SCSI);
    B->Irp->Cancel = TRUE;
    Submit(0, B);
    HOST_CHECK(B->Done == 1 && B->Status == STATUS_CANCELLED && B->Srb.SrbStatus == SRB_STATUS_ABORTED);
    HOST_CHECK(IsListEmpty(&Devices[0].Device.DeviceQueueList));

    /* Cancelled when it goes back to the queue */
    A->Irp->Cancel = TRUE;
    Interrupt(A, SRB_STATUS_BUSY, REQUEST_STATE_REQUEUE);
    RunDpcs();
    HOST_CHECK(A->Done == 1 && A->Srb.SrbStatus == SRB_STATUS_ABORTED);
    HOST_CHECK_MSG(A->Status == STATUS_CANCELLED, "a request cancelled on its way back ends with %#x", (unsigned)A->Status);
    Idle();
}

/* IoCancelIrp has taken the cancel routine, but the routine does not have the queue lock yet */
static PDRIVER_CANCEL TakeCancel(PTEST_IO Io)
{
    Io->Irp->Cancel = TRUE;
    return IoSetCancelRoutine(Io->Irp, NULL);
}
static VOID RunCancel(PTEST_IO Io, PDRIVER_CANCEL Routine)
{
    IoAcquireCancelSpinLock(&Io->Irp->CancelIrql);
    Routine(&Pdo[0], Io->Irp);
}

static VOID TestCancelMeetsCompletion(VOID)
{
    PDRIVER_CANCEL Routine;
    PTEST_IO A, B, C;

    Start(1);
    A = Send(0, 'a');
    B = Send(0, 'b');
    C = Send(0, 'c');
    Routine = TakeCancel(B);
    HOST_CHECK(Routine != NULL);
    Good(A);
    EXPECT("start(a0) free(a) start(c0) done(a)");
    RunCancel(B, Routine);
    HOST_CHECK(B->Done == 1 && B->Status == STATUS_CANCELLED);
    Good(C);
    Idle();
}

static VOID TestCancelMeetsBypass(VOID)
{
    PDRIVER_CANCEL Routine;
    PTEST_IO A, B, C;

    Start(1);
    A = Send(0, 'a');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    B = NewIo('b', SRB_FUNCTION_EXECUTE_SCSI);
    C = NewIo('c', SRB_FUNCTION_EXECUTE_SCSI);
    B->Srb.SrbFlags = C->Srb.SrbFlags = SRB_FLAGS_BYPASS_LOCKED_QUEUE;
    Submit(0, B);
    Submit(0, C);
    Routine = TakeCancel(B);
    Good(A);
    EXPECT("start(a0) free(a) start(c0) done(a)");
    RunCancel(B, Routine);
    HOST_CHECK(B->Done == 1 && B->Status == STATUS_CANCELLED);
    Good(C);
}

static VOID TestCancelMeetsFlush(VOID)
{
    PDRIVER_CANCEL Routine;
    PTEST_IO A, B;

    Start(1);
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    A = Send(0, 'a');
    B = Send(0, 'b');
    Routine = TakeCancel(A);
    AtaReqFlushDeviceQueue(&Devices[0].Device);
    HOST_CHECK(!A->Done && B->Done == 1);
    RunCancel(A, Routine);
    HOST_CHECK(A->Done == 1 && A->Status == STATUS_CANCELLED);
}

/* A routine that marks a request pending returns STATUS_PENDING */
static VOID TestPendingReturned(VOID)
{
    PTEST_IO A;

    Start(1);
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_REMOVED);
    A = Send(0, 'a');
    HOST_CHECK(A->Done == 1);
    HOST_CHECK_MSG(A->Returned == STATUS_PENDING, "device gone: returned %#x", (unsigned)A->Returned);
    Start(1);
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);
    A->Irp->Cancel = TRUE;
    Submit(0, A);
    HOST_CHECK(A->Done == 1);
    HOST_CHECK_MSG(A->Returned == STATUS_PENDING, "cancelled: returned %#x", (unsigned)A->Returned);
}

static VOID TestPower(VOID)
{
    PTEST_IO A;

    Start(1);
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_POWER);
    A = Send(0, 'a');
    HOST_CHECK(PowerRequests == 0);
    Devices[0].Common.DevicePowerState = PowerDeviceD3;
    Send(0, 'b');
    HOST_CHECK(PowerRequests == 1);
    Devices[0].Common.SystemPowerState = PowerSystemSleeping3;
    Send(0, 'c');
    HOST_CHECK(PowerRequests == 1 && !A->Done);

    /* A thaw asks for power only while commands are under way */
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    HOST_CHECK(PowerRequests == 1);
    Start(1);
    Send(0, 'a');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_POWER);
    Devices[0].Common.DevicePowerState = PowerDeviceD3;
    AtaReqThawQueue(&Devices[0], QUEUE_FLAG_FROZEN_PNP);
    HOST_CHECK(PowerRequests == 2);
}

/* Nobody sends requests to the port itself */
static VOID TestPortDevice(VOID)
{
    PTEST_IO A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(A->Irp);

    Start(1);
    Stack->MajorFunction = IRP_MJ_SCSI;
    Stack->Parameters.Scsi.Srb = &A->Srb;
    IoSetCompletionRoutine(A->Irp, Completed, A, TRUE, TRUE, TRUE);
    HOST_CHECK(IofCallDriver(&Fdo, A->Irp) == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(A->Done == 1 && A->Status == STATUS_NO_SUCH_DEVICE && A->Srb.SrbStatus == SRB_STATUS_NO_DEVICE);
}

/* The port is idle when no request has a slot any more, the one that waited included */
static VOID TestIdleMeetsWaiting(VOID)
{
    PTEST_IO A, B;

    Start(1);
    A = Send(0, 'a');
    B = Send(1, 'b');
    AtaReqFreezeQueue(&Devices[0], QUEUE_FLAG_FROZEN_PORT_BUSY);
    AtaReqFreezeQueue(&Devices[1], QUEUE_FLAG_FROZEN_PORT_BUSY);
    Port->InterruptFlags = 0;
    Port->QueueFlags |= PORT_QUEUE_FLAG_SIGNAL_STOP;
    Interrupt(A, SRB_STATUS_SUCCESS, REQUEST_STATE_NONE);
    HostRunDpc(&AtapCompletionDpc);
    HOST_CHECK_MSG(Port->FreeSlotsBitmap == Port->MaxSlotsBitmap || !Port->QueueStoppedEvent.Header.SignalState,
                   "the port is reported idle while a request has a slot");
    RunDpcs();
    HOST_CHECK(Port->FreeSlotsBitmap == Port->MaxSlotsBitmap && Port->QueueStoppedEvent.Header.SignalState == 1 && !B->Done);
}

static VOID TestSimplex(VOID)
{
    PTEST_IO A, B;

    Start(2);
    Port->PortFlags = PORT_FLAG_IS_SIMPLEX;
    A = Send(0, 'a');
    B = Send(1, 'b');
    EXPECT("own start(a0)");
    Good(A);
    EXPECT("disown own start(b1) free(a) done(a)");
    Good(B);
    EXPECT("disown free(b) done(b)");
    Idle();
}

static VOID Tick(VOID)
{
    KIRQL Old = KfRaiseIrql(DISPATCH_LEVEL);

    AtaPortIoTimer(&Fdo, Port);
    KeLowerIrql(Old);
}

static VOID TestTimer(VOID)
{
    PTEST_IO A, B;

    Start(2);
    A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);
    A->Srb.TimeOutValue = 2;
    Submit(0, A);
    B = Send(1, 'b');
    Tick();
    HOST_CHECK(TimedOut == 0 && Port->TimerCount[0] == 1 && Port->TimerCount[1] == 9);
    Tick();
    HOST_CHECK(TimedOut == 1);
    Tick();
    HOST_CHECK(TimedOut == 1 && Port->TimerCount[0] == 0 && Port->TimerCount[1] == 7);
    Good(A);
    TimedOut = 0;
    Good(B);
    for (int i = 0; i < 20; i++)
        Tick();
    HOST_CHECK(TimedOut == 0);
    Idle();
}

static VOID StartDeferred(VOID)
{
    KIRQL Old = KfRaiseIrql(DISPATCH_LEVEL);

    DeferredRoutine(&Fdo, NULL, &SgList, Deferred->Request);
    KeLowerIrql(Old);
}

/* The time that an earlier command had left does not end a new one */
static VOID TestTimerOfEarlierCommand(VOID)
{
    PTEST_IO A;

    Start(1);
    A = NewIo('a', SRB_FUNCTION_EXECUTE_SCSI);
    A->Srb.TimeOutValue = 1;
    Submit(0, A);
    Good(A);
    ListDeferred = TRUE;
    A = Submit(0, NewData('b', REQUEST_FLAG_DATA_IN | REQUEST_DMA_FLAGS, 0, 512));
    InterruptHook = StartDeferred;
    Tick();
    HOST_CHECK_MSG(TimedOut == 0, "the new command timed out at once");
    if (InterruptHook)
    {
        InterruptHook = NULL;
        StartDeferred();
    }
    HOST_CHECK(Port->TimerCount[0] == 10);
    Good(A);
    Idle();
}

static VOID TestFunctions(VOID)
{
    static const ULONG Queued[] = { IOCTL_SCSI_MINIPORT_DISABLE_SMART, IOCTL_SCSI_MINIPORT_ENABLE_DISABLE_AUTOSAVE,
        IOCTL_SCSI_MINIPORT_ENABLE_DISABLE_AUTO_OFFLINE, IOCTL_SCSI_MINIPORT_ENABLE_SMART, IOCTL_SCSI_MINIPORT_EXECUTE_OFFLINE_DIAGS,
        IOCTL_SCSI_MINIPORT_READ_SMART_ATTRIBS, IOCTL_SCSI_MINIPORT_READ_SMART_LOG, IOCTL_SCSI_MINIPORT_READ_SMART_THRESHOLDS,
        IOCTL_SCSI_MINIPORT_RETURN_STATUS, IOCTL_SCSI_MINIPORT_SAVE_ATTRIBUTE_VALUES, IOCTL_SCSI_MINIPORT_WRITE_SMART_LOG };
    SRB_IO_CONTROL Control = { 0 };
    PTEST_IO A;
    ULONG i;

    Start(1);
    A = Submit(0, NewIo('a', SRB_FUNCTION_CLAIM_DEVICE));
    HOST_CHECK(A->Returned == STATUS_SUCCESS && A->Status == STATUS_SUCCESS && A->Srb.SrbStatus == SRB_STATUS_SUCCESS && A->Srb.DataBuffer == &Pdo[0]);
    A = Submit(0, NewIo('a', SRB_FUNCTION_CLAIM_DEVICE));
    HOST_CHECK(A->Returned == STATUS_DEVICE_BUSY && A->Status == STATUS_DEVICE_BUSY && A->Srb.SrbStatus == SRB_STATUS_BUSY);
    HOST_CHECK(Function(0, SRB_FUNCTION_RELEASE_DEVICE) == STATUS_SUCCESS && !Devices[0].DeviceClaimed);
    A = Submit(0, NewIo('a', SRB_FUNCTION_ABORT_COMMAND));
    HOST_CHECK(A->Returned == STATUS_INVALID_DEVICE_REQUEST && A->Srb.SrbStatus == SRB_STATUS_INVALID_REQUEST && A->Done == 1);
    Log[0] = 0;

    for (i = 0; i < RTL_NUMBER_OF(Queued); i++)
    {
        A = NewIo('a', SRB_FUNCTION_IO_CONTROL);
        A->Srb.DataBuffer = &Control;
        Control.ControlCode = Queued[i];
        Submit(0, A);
        EXPECT("smart(a) start(a0)");
        Good(A);
        HOST_CHECK(A->Returned == STATUS_PENDING && A->Status == STATUS_SUCCESS);
        Log[0] = 0;
    }
    A = NewIo('a', SRB_FUNCTION_IO_CONTROL);
    A->Srb.DataBuffer = &Control;
    Control.ControlCode = IOCTL_SCSI_MINIPORT_SMART_VERSION;
    Submit(0, A);
    HOST_CHECK(A->Returned == STATUS_SUCCESS && A->Done == 1);
    A = NewIo('a', SRB_FUNCTION_IO_CONTROL);
    A->Srb.DataBuffer = &Control;
    Control.ControlCode = IOCTL_SCSI_MINIPORT_IDENTIFY;
    Submit(0, A);
    HOST_CHECK(A->Returned == STATUS_IO_DEVICE_ERROR && A->Done == 1);
    EXPECT("version done(a) identify done(a)");
    A = NewIo('a', SRB_FUNCTION_IO_CONTROL);
    A->Srb.DataBuffer = &Control;
    Control.ControlCode = 0x1234;
    Submit(0, A);
    HOST_CHECK(A->Returned == STATUS_INVALID_DEVICE_REQUEST && A->Srb.SrbStatus == SRB_STATUS_INVALID_REQUEST && A->Done == 1);
    Idle();
}

static VOID TestSense(VOID)
{
    ATA_DEVICE_REQUEST Request = { 0 };
    SCSI_REQUEST_BLOCK Srb = { 0 };
    SCSI_SENSE_CODE Code = { 0 };
    SENSE_DATA Sense;

    Code.SrbStatus = SRB_STATUS_ERROR;
    Code.SenseKey = SCSI_SENSE_MEDIUM_ERROR;
    Code.AdditionalSenseCode = 0x11;
    Code.AdditionalSenseCodeQualifier = 4;
    HOST_CHECK(AtaReqSetFixedSenseData(&Srb, Code) == SRB_STATUS_ERROR && Srb.ScsiStatus == 0);
    AtaReqSetLbaInformation(&Srb, 1);
    memset(&Sense, 0xCC, sizeof(Sense));
    Srb.SenseInfoBuffer = &Sense;
    HOST_CHECK(AtaReqSetFixedSenseData(&Srb, Code) == SRB_STATUS_ERROR && Sense.ErrorCode == (0xCC & 0x7F));
    Srb.SenseInfoBufferLength = sizeof(Sense);
    HOST_CHECK(AtaReqSetFixedSenseData(&Srb, Code) == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID));
    HOST_CHECK(Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION && Sense.ErrorCode == 0x70 && Sense.SenseKey == SCSI_SENSE_MEDIUM_ERROR);
    HOST_CHECK(Sense.AdditionalSenseLength == 10 && Sense.AdditionalSenseCode == 0x11 && Sense.AdditionalSenseCodeQualifier == 4);
    HOST_CHECK_MSG(!Sense.Valid, "the block address counts as valid before it is set");
    AtaReqSetLbaInformation(&Srb, 0x12345678);
    HOST_CHECK(Sense.Information[0] == 0x12 && Sense.Information[1] == 0x34 && Sense.Information[2] == 0x56 && Sense.Information[3] == 0x78 && Sense.Valid);
    memset(&Sense, 0xCC, sizeof(Sense));
    Srb.SenseInfoBufferLength = 3;
    HOST_CHECK(AtaReqSetFixedSenseData(&Srb, Code) == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID));
    AtaReqSetLbaInformation(&Srb, 0x12345678);
    HOST_CHECK(Sense.SenseKey == SCSI_SENSE_MEDIUM_ERROR && Sense.Information[0] == 0xCC && Sense.AdditionalSenseCode == 0xCC);

    Request.DataBuffer = Data + 8;
    Request.DataTransferLength = 512;
    HOST_CHECK(AtaReqAllocateMdl(&Request) && Request.Flags == REQUEST_FLAG_HAS_MDL);
    HOST_CHECK(MmGetMdlVirtualAddress(Request.Mdl) == Data + 8 && MmGetMdlByteCount(Request.Mdl) == 512);
    IoFreeMdl(Request.Mdl);
    Request.Flags = 0;
    HostPoolFailAfter = 0;
    HOST_CHECK(!AtaReqAllocateMdl(&Request) && Request.Flags == 0);
}

/* A block address with more than 32 bits does not fit the fixed format */
static VOID TestSenseLargeAddress(VOID)
{
    SCSI_REQUEST_BLOCK Srb = { 0 };
    SCSI_SENSE_CODE Code = { .SrbStatus = SRB_STATUS_ERROR, .SenseKey = SCSI_SENSE_MEDIUM_ERROR };
    SENSE_DATA Sense;

    Srb.SenseInfoBuffer = &Sense;
    Srb.SenseInfoBufferLength = sizeof(Sense);
    AtaReqSetFixedSenseData(&Srb, Code);
    AtaReqSetLbaInformation(&Srb, 0x112345678ULL);
    HOST_CHECK(!Sense.Valid);
}

/* The port gives the waiting request its slot while the device takes the request back */
static PTEST_IO Hooked;
static VOID FinishHooked(VOID) { Good(Hooked); }

static VOID TestTakeBackMeetsSlot(VOID)
{
    PTEST_IO B;

    Start(1);
    Hooked = Send(0, 'a');
    B = Send(1, 'b');
    AtaReqFreezeQueue(&Devices[1], QUEUE_FLAG_FROZEN_REMOVED);
    HookedLock = &Port->QueueLock;
    LockHook = FinishHooked;
    AtaReqFlushDeviceQueue(&Devices[1].Device);
    HOST_CHECK(Hooked->Done == 1 && !B->Done);
    Good(B);
    HOST_CHECK(B->Done == 1);
}

/* A second request arrives while the port tries the first one again */
static volatile LONG Stage;
static PTEST_IO Second;

static VOID AtPortLock(VOID) { Stage = 2; }
static void *SendSecond(void *Context)
{
    while (Stage != 1)
        YieldProcessor();
    HookedLock = &Port->QueueLock;
    LockHook = AtPortLock;
    Second = Send(1, 'c');
    Stage = 3;
    return NULL;
}
static BOOLEAN RefuseWhileSending(PVOID Context, PATA_DEVICE_REQUEST Request, BOOLEAN Allocate)
{
    ULONG i;

    if (Allocate && Stage == 0)
    {
        Stage = 1;
        for (i = 0; i < 200000000 && Stage == 1; i++)
            YieldProcessor();
    }
    return !Allocate;
}

static VOID TestSecondRequestWhileWaiting(VOID)
{
    pthread_t Thread;
    PTEST_IO A, B;

    Start(2);
    Quiet = TRUE;
    A = Send(0, 'a');
    SlotRefused = TRUE;
    B = Send(1, 'b');
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT);
    Port->AllocateSlot = RefuseWhileSending;
    pthread_create(&Thread, NULL, SendSecond, NULL);
    Good(A);
    pthread_join(Thread, NULL);
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_SLOT);
    HOST_CHECK_MSG(Port->PortQueueList.Flink->Flink == &Port->PortQueueList, "a device has two requests in the port queue");
    HOST_CHECK(!B->Done && !Second->Done);
}

/* A processor freezes a device while another one gives a slot to the request of that device */
#define ROUNDS 100000
static volatile LONG Round, Finished;

static void *FreezeRounds(void *Context)
{
    LONG i;

    for (i = 1; i <= ROUNDS; i++)
    {
        while (Round != i)
            YieldProcessor();
        AtaReqFreezeQueue(&Devices[1], QUEUE_FLAG_FROZEN_REMOVED);
        Finished = i;
    }
    return NULL;
}

static VOID TestFreezeMeetsSlot(VOID)
{
    ULONG Lost = 0, Stuck = 0;
    PTEST_IO A, B;
    pthread_t Thread;
    LONG i;

    Quiet = OtherProcessor = TRUE;
    pthread_create(&Thread, NULL, FreezeRounds, NULL);
    for (i = 1; i <= ROUNDS; i++)
    {
        Start(1);
        A = Send(0, 'a');
        B = Send(1, 'b');
        Interrupt(A, SRB_STATUS_SUCCESS, REQUEST_STATE_NONE);
        Round = i;
        RunDpcs();
        while (Finished != i)
            YieldProcessor();
        Lost += !(Devices[1].Device.QueueFlags & QUEUE_FLAG_FROZEN_REMOVED);
        Stuck += (Devices[1].Device.QueueFlags & QUEUE_FLAG_FROZEN_SLOT) != 0;
        free(A->Irp);
        free(A);
        free(B->Irp);
        free(B);
    }
    pthread_join(Thread, NULL);
    HOST_CHECK_MSG(Lost == 0, "the freeze was lost %u times in %u", (unsigned)Lost, ROUNDS);
    HOST_CHECK_MSG(Stuck == 0, "the wait for a slot came back %u times in %u", (unsigned)Stuck, ROUNDS);
}

/* A command of a device fails while another processor gives a slot to the request of that device that waits */
static PTEST_IO Failed;

static void *FailRounds(void *Context)
{
    LONG i;

    KfRaiseIrql(DISPATCH_LEVEL);
    for (i = 1; i <= ROUNDS; i++)
    {
        while (Round != i)
            YieldProcessor();
        AtaReqCompleteRequest(Failed->Request);
        Finished = i;
    }
    return NULL;
}

static VOID TestErrorMeetsSlot(VOID)
{
    ULONG Lost = 0, Stuck = 0;
    PTEST_IO A, B, C;
    pthread_t Thread;
    LONG i, j;

    Quiet = OtherProcessor = TRUE;
    pthread_create(&Thread, NULL, FailRounds, NULL);
    for (i = 1; i <= ROUNDS; i++)
    {
        KIRQL Old;

        Start(2);
        A = Send(0, 'a');
        Failed = Send(1, 'b');
        for (j = 0; j < 2; j++)
        {
            Devices[j].Device.FreeRequestsBitmap = 6;
            Devices[j].Device.MaxRequestsBitmap = 7;
            Requests[j][2] = Requests[j][1];
        }
        C = Send(0, 'd');
        B = Send(1, 'c');
        Port->ActiveSlotsBitmap = 0;
        Failed->Request->SrbStatus = SRB_STATUS_ERROR;
        Failed->Request->InternalState = REQUEST_STATE_FREEZE_QUEUE;
        A->Request->SrbStatus = SRB_STATUS_SUCCESS;
        Old = KfRaiseIrql(DISPATCH_LEVEL);
        Round = i;
        AtaReqCompleteRequest(A->Request);
        while (Finished != i)
            YieldProcessor();
        KeLowerIrql(Old);
        Lost += !(Devices[1].Device.QueueFlags & QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
        Stuck += (Devices[1].Device.QueueFlags & QUEUE_FLAG_FROZEN_SLOT) != 0 && IsListEmpty(&Port->PortQueueList);
        free(A->Irp);
        free(A);
        free(B->Irp);
        free(B);
        free(C->Irp);
        free(C);
        free(Failed->Irp);
        free(Failed);
    }
    pthread_join(Thread, NULL);
    HOST_CHECK_MSG(Lost == 0, "the freeze was lost %u times in %u", (unsigned)Lost, ROUNDS);
    HOST_CHECK_MSG(Stuck == 0, "the device waits for a slot for good %u times in %u", (unsigned)Stuck, ROUNDS);
}

/* Every case has a process of its own */
static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Pipe[2], Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(Pipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        alarm(20);
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        fflush(NULL);
        _exit(write(Pipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(Pipe[1]);
    waitpid(Child, &Status, 0);
    if (read(Pipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(Pipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

#define RUN_CASE(Case) RunCase(#Case, Case)

int main(void)
{
    RUN_CASE(TestSingle);
    RUN_CASE(TestStatus);
    RUN_CASE(TestSortedQueue);
    RUN_CASE(TestSlots);
    RUN_CASE(TestData);
    RUN_CASE(TestInternal);
    RUN_CASE(TestCompletionRoutine);
    RUN_CASE(TestCommandNeverRan);
    RUN_CASE(TestDataBeforeResult);
    RUN_CASE(TestFreeze);
    RUN_CASE(TestThawStartsAll);
    RUN_CASE(TestErrorFreezes);
    RUN_CASE(TestPortStopped);
    RUN_CASE(TestPortIdle);
    RUN_CASE(TestQuiesce);
    RUN_CASE(TestFlush);
    RUN_CASE(TestFlushFreed);
    RUN_CASE(TestCancel);
    RUN_CASE(TestCancelMeetsCompletion);
    RUN_CASE(TestCancelMeetsBypass);
    RUN_CASE(TestCancelMeetsFlush);
    RUN_CASE(TestPendingReturned);
    RUN_CASE(TestPower);
    RUN_CASE(TestPortDevice);
    RUN_CASE(TestIdleMeetsWaiting);
    RUN_CASE(TestSimplex);
    RUN_CASE(TestTimer);
    RUN_CASE(TestTimerOfEarlierCommand);
    RUN_CASE(TestFunctions);
    RUN_CASE(TestSense);
    RUN_CASE(TestSenseLargeAddress);
    RUN_CASE(TestTakeBackMeetsSlot);
    RUN_CASE(TestSecondRequestWhileWaiting);
    RUN_CASE(TestFreezeMeetsSlot);
    RUN_CASE(TestErrorMeetsSlot);
    return HOST_CHECK_DONE();
}
