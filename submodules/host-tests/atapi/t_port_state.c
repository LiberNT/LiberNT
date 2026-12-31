/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The thread of an ATA port handles errors, resets, scans and power changes while commands run
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/atapi.h"
#include "drivers/storage/ide/atapi/ataqueue.h"
#include "drivers/storage/ide/atapi/channel.h"
#include <hostrt.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define PORT 3
#define DEVICES 3
#define DEPTH 4

typedef struct _TEST_IO
{
    SCSI_REQUEST_BLOCK Srb;
    PIRP Irp;
    UCHAR Sense[18];
    ULONG Flags;
    PATA_DEVICE_REQUEST Request;
    ULONG Device;
    ULONG Counts;
    ULONG Starts;
    ULONG Done;
} TEST_IO, *PTEST_IO;

typedef enum { Succeeds, Fails, Hangs, LosesLink } ANSWER;

static ATAPORT_CHANNEL_EXTENSION Channel;
static ATAPORT_DEVICE_EXTENSION Devices[DEVICES];
static ATA_DEVICE_REQUEST Requests[DEVICES][DEPTH];
static UCHAR LocalBuffers[DEVICES][ATA_LOCAL_BUFFER_SIZE];
static DEVICE_OBJECT Pdo[DEVICES], Fdo;
static DRIVER_OBJECT Driver;
static CONTROLLER_OBJECT Controller;
static PATAPORT_PORT_DATA const Port = &Channel.PortData;

/* What the port thread does, in order */
static CHAR Log[4096];
static pthread_mutex_t LogLock = PTHREAD_MUTEX_INITIALIZER;

static VOID Note(PCSTR Format, ...)
{
    size_t Length;
    va_list Arguments;

    pthread_mutex_lock(&LogLock);
    Length = strlen(Log);
    if (Length)
        Log[Length++] = ' ';
    va_start(Arguments, Format);
    vsnprintf(Log + Length, sizeof(Log) - Length, Format, Arguments);
    va_end(Arguments);
    pthread_mutex_unlock(&LogLock);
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
static KSPIN_LOCK InterruptLock, ListLock;
static __thread BOOLEAN IsPortThread;

VOID KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    VOID (*Hook)(VOID) = LockHook;

    if (IsPortThread && Hook && SpinLock == HookedLock)
    {
        LockHook = NULL;
        Hook();
    }
    while (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE))
        sched_yield();
}
VOID KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock) { __atomic_store_n(SpinLock, 0, __ATOMIC_RELEASE); }

KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    KIRQL Old = KfRaiseIrql(HIGH_LEVEL);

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

/* DPCs run on the main thread, which stands for all other processors */
static LONG DpcsRunning;
BOOLEAN KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    if (__atomic_load_n(&Dpc->DpcData, __ATOMIC_SEQ_CST))
        return FALSE;
    Dpc->SystemArgument1 = SystemArgument1;
    Dpc->SystemArgument2 = SystemArgument2;
    __atomic_store_n(&Dpc->DpcData, (PVOID)1, __ATOMIC_SEQ_CST);
    return TRUE;
}
static BOOLEAN RunDpc(PRKDPC Dpc)
{
    BOOLEAN IsQueued;
    KIRQL Old;

    __atomic_add_fetch(&DpcsRunning, 1, __ATOMIC_SEQ_CST);
    IsQueued = __atomic_exchange_n(&Dpc->DpcData, NULL, __ATOMIC_SEQ_CST) != NULL;
    if (IsQueued)
    {
        Old = KfRaiseIrql(DISPATCH_LEVEL);
        Dpc->DeferredRoutine(Dpc, Dpc->DeferredContext, Dpc->SystemArgument1, Dpc->SystemArgument2);
        KeLowerIrql(Old);
    }
    __atomic_sub_fetch(&DpcsRunning, 1, __ATOMIC_SEQ_CST);
    return IsQueued;
}
VOID KeFlushQueuedDpcs(VOID)
{
    HOST_CHECK(IsPortThread && KeGetCurrentIrql() == PASSIVE_LEVEL);
    while (__atomic_load_n(&AtapCompletionDpc.DpcData, __ATOMIC_SEQ_CST) || __atomic_load_n(&Port->Worker.Dpc.DpcData, __ATOMIC_SEQ_CST) ||
           __atomic_load_n(&DpcsRunning, __ATOMIC_SEQ_CST))
        usleep(20);
}

/* The port thread. It shows what it waits for, so that the main thread knows when nothing goes on by itself */
static pthread_t Thread;
static PRKEVENT Waiting;
static BOOLEAN ThreadEnded;
static ULONG Runs, StoppedWaits, WaitCount;
static VOID PnpWait(PVOID Object);

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;

    HOST_CHECK(Mode == KernelMode && !Timeout && KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!IsPortThread)
    {
        PnpWait(Object);
        return STATUS_SUCCESS;
    }
    __atomic_fetch_add(&WaitCount, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&Waiting, Event, __ATOMIC_SEQ_CST);
    while (!__atomic_load_n(&Event->Header.SignalState, __ATOMIC_SEQ_CST))
        usleep(20);
    __atomic_store_n(&Waiting, NULL, __ATOMIC_SEQ_CST);
    if (Event == &Port->Worker.ThreadEvent)
        Runs++;
    if (Event == &Port->QueueStoppedEvent)
        StoppedWaits++;
    return STATUS_SUCCESS;
}

NTSTATUS PsTerminateSystemThread(NTSTATUS Status)
{
    __atomic_store_n(&ThreadEnded, TRUE, __ATOMIC_SEQ_CST);
    pthread_exit(NULL);
}

static void *PortThread(void *Context)
{
    IsPortThread = TRUE;
    Port->Worker.Thread = KeGetCurrentThread();
    AtaPortWorkerThread(Port);
    return NULL;
}

/* The channel. A command of the port thread is answered by a later interrupt */
static ANSWER Answer;
static ULONG Targets;
static BOOLEAN Unanswered;
static ATA_DEVICE_STATUS IdentifyStatus[DEVICES];
static VOID (*TimingHook)(VOID), (*CommandHook)(VOID), (*PrepareHook)(VOID);
static BOOLEAN ReportsReset, LinkFlaps, IsSilent, ControllerBusy, ControllerTaken, Detached;
static ULONG Aborts, Counts, Resets;
static PDRIVER_CONTROL WaitingRoutine;
static PVOID WaitingContext;
static ULONG Rescans;

static VOID CheckOwner(VOID)
{
    if (Port->PortFlags & PORT_FLAG_IS_SIMPLEX)
        HOST_CHECK_MSG(ControllerBusy && !ControllerTaken, "the port uses the hardware while the other channel owns it");
}

static BOOLEAN NTAPI AllocateSlot(PVOID Context, PATA_DEVICE_REQUEST Request, BOOLEAN Allocate) { return TRUE; }
static VOID NTAPI PrepareIo(PVOID Context, PATA_DEVICE_REQUEST Request)
{
    VOID (*Hook)(VOID) = PrepareHook;

    if (!Hook || !(Request->Flags & REQUEST_FLAG_INTERNAL))
        return;
    PrepareHook = NULL;
    Hook();
}

static BOOLEAN NTAPI StartIo(PVOID Context, PATA_DEVICE_REQUEST Request)
{
    HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL && Port->Slots[Request->Slot] == Request);
    HOST_CHECK(Port->ActiveSlotsBitmap & (1UL << Request->Slot));
    CheckOwner();
    HOST_CHECK_MSG(!Detached, "a command starts on a channel that is detached");
    if (Request->Flags & REQUEST_FLAG_INTERNAL)
    {
        Note("cmd(%u:%02x)", (unsigned)CONTAINING_RECORD(Request->Device, ATAPORT_DEVICE_EXTENSION, Device)->Device.AtaScsiAddress.TargetId,
             Request->Cdb[0]);
        __atomic_store_n(&Unanswered, TRUE, __ATOMIC_SEQ_CST);
    }
    else
    {
        CONTAINING_RECORD(Request->Srb, TEST_IO, Srb)->Starts++;
        CONTAINING_RECORD(Request->Srb, TEST_IO, Srb)->Counts = Counts;
    }
    return FALSE;
}
static VOID NTAPI AbortChannel(PVOID Context, BOOLEAN DisableInterrupts)
{
    HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL && InterruptLock);
    HOST_CHECK_MSG(!IsPortThread || !Detached, "the registers of a channel that is detached are used");
    Aborts++;
    /* The command of the port thread has ended, and is not answered once more */
    if (!(Port->ActiveSlotsBitmap & 1))
        __atomic_store_n(&Unanswered, FALSE, __ATOMIC_SEQ_CST);
    /* From here on the channel says nothing until it is reset */
    if (DisableInterrupts)
        IsSilent = TRUE;
}
static VOID ChangeLink(VOID);
static VOID NTAPI ResetChannel(PVOID Context)
{
    ULONG Before = Aborts;

    HOST_CHECK(Port->InterruptFlags == PORT_INT_FLAG_IGNORE_LINK_IRQ && !Detached);
    CheckOwner();
    Note("reset");
    Resets++;
    ChangeLink();
    HOST_CHECK_MSG(Aborts == Before, "the reset takes its own link change for a new one");
}
static ULONG NTAPI EnumerateChannel(PVOID Context)
{
    HOST_CHECK(Port->InterruptFlags == PORT_INT_FLAG_IGNORE_LINK_IRQ);
    CheckOwner();
    Note("count");
    Counts++;
    IsSilent = FALSE;
    if (ReportsReset)
        AtaPortNotification(AtaResetDetected, Port, MAXULONG);
    if (LinkFlaps)
        LockHook = ChangeLink;
    LinkFlaps = FALSE;
    return Targets;
}
static NTSTATUS NTAPI AttachChannel(PVOID Context, BOOLEAN Attach)
{
    HOST_CHECK(!Attach && !Detached && KeGetCurrentIrql() == PASSIVE_LEVEL);
    Note("detach");
    Detached = TRUE;
    return STATUS_SUCCESS;
}
/* The slow timings are set for every place, the others for the devices that are there */
static VOID NTAPI SetTransferMode(PVOID Context, PCHANNEL_DEVICE_CONFIG *List)
{
    VOID (*Hook)(VOID) = TimingHook;

    CheckOwner();
    Note(List[ATA_MAX_DEVICE - 1] ? "slow" : "timings");
    TimingHook = NULL;
    if (Hook)
        Hook();
}

/* The rest of the driver: every configuration is one command of the port thread */
static NTSTATUS SendCommand(PATAPORT_DEVICE_EXTENSION DevExt, UCHAR Command)
{
    PATA_DEVICE_REQUEST Request = &Port->Worker.InternalRequest;

    Request->Flags = 0;
    Request->TimeOut = 5;
    Request->TaskFile.Command = Command;
    return AtaPortSendRequest(Port, DevExt);
}

ATA_DEVICE_STATUS AtaPortIdentifyDevice(PATAPORT_PORT_DATA PortData, PATAPORT_DEVICE_EXTENSION DevExt)
{
    ULONG Target = DevExt->Device.AtaScsiAddress.TargetId;

    HOST_CHECK(DevExt->Device.QueueFlags & QUEUE_FLAG_FROZEN_PORT_BUSY);
    if (SendCommand(DevExt, IDE_COMMAND_IDENTIFY) == STATUS_ADAPTER_HARDWARE_ERROR)
        return DEV_STATUS_FAILED;
    return IdentifyStatus[Target];
}
NTSTATUS AtaPortDeviceProcessConfig(PATAPORT_PORT_DATA PortData, PATAPORT_DEVICE_EXTENSION DevExt) { return SendCommand(DevExt, IDE_COMMAND_SET_FEATURE); }
UCHAR AtaReqSetFixedAtaSenseData(PATA_DEVICE_REQUEST Request) { return SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID; }
VOID AtaReqBuildReadLogTaskFile(PATA_DEVICE_REQUEST Request, UCHAR LogAddress, UCHAR PageNumber, USHORT BlockCount)
{
    Request->Flags = 0;
    Request->TaskFile.Command = IDE_COMMAND_READ_LOG_EXT;
}
static BOOLEAN NTAPI DowngradeInterfaceSpeed(PVOID Context) { return FALSE; }

UCHAR AtaReqExecuteScsi(PATAPORT_DEVICE_EXTENSION DevExt, PATA_DEVICE_REQUEST Request, PSCSI_REQUEST_BLOCK Srb)
{
    PTEST_IO Io = CONTAINING_RECORD(Srb, TEST_IO, Srb);

    Io->Request = Request;
    Request->Flags = Io->Flags;
    return SRB_STATUS_PENDING;
}
VOID IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(DeviceObject == Channel.Pdo && Type == BusRelations);
    Rescans++;
}
POWER_STATE PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State) { return State; }
NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Routine, PVOID Context, PIRP *Irp) { return STATUS_PENDING; }
PVOID IoAllocateErrorLogEntry(PVOID IoObject, UCHAR Size) { return NULL; }
VOID AtaGetRegistryKey(PATAPORT_CHANNEL_EXTENSION ChanExt, UCHAR TargetId, PCWSTR KeyName, PULONG KeyValue, ULONG DefaultValue) { *KeyValue = DefaultValue; }
VOID AtaSetRegistryKey(PATAPORT_CHANNEL_EXTENSION ChanExt, UCHAR TargetId, PCWSTR KeyName, ULONG KeyValue) { }
NTSTATUS AtaPdoWmiRegistration(PATAPORT_DEVICE_EXTENSION DevExt, BOOLEAN Register) { return STATUS_SUCCESS; }
PULONG PoRegisterDeviceForIdleDetection(PDEVICE_OBJECT DeviceObject, ULONG ConservationIdleTime, ULONG PerformanceIdleTime, DEVICE_POWER_STATE State) { return NULL; }
NTSTATUS IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable) { return STATUS_SUCCESS; }
VOID ExFreePoolWithTag(PVOID Pointer, ULONG Tag) { }
NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG Size, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    return STATUS_INSUFFICIENT_RESOURCES;
}

/* What the PnP manager takes away. The port thread has no business with a device after its removal */
static BOOLEAN TimerStopped, FdoDeleted, Deleted[DEVICES], RemovalWaits;
static ULONG Waited[DEVICES];
VOID IoStopTimer(PDEVICE_OBJECT DeviceObject) { TimerStopped = TRUE; }
VOID IoReleaseRemoveLockAndWaitEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    ULONG i, Tries;

    /* One reference is for the request, and one belongs to every lock; the others are waited for */
    __atomic_store_n(&Lock->Common.Removed, TRUE, __ATOMIC_SEQ_CST);
    for (Tries = 0; __atomic_load_n(&Lock->Common.IoCount, __ATOMIC_SEQ_CST) > 2 && Tries < 2000; Tries++)
    {
        __atomic_store_n(&RemovalWaits, TRUE, __ATOMIC_SEQ_CST);
        if (!RunDpc(&AtapCompletionDpc) && !RunDpc(&Port->Worker.Dpc))
            usleep(1000);
    }
    HOST_CHECK_MSG(Lock->Common.IoCount == 2, "a removal waits for good for %d reference(s)", (int)Lock->Common.IoCount - 2);
    for (i = 0; i < DEVICES; i++)
        Waited[i] += Lock == &Devices[i].Common.RemoveLock;
}
VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    ULONG i;

    for (i = 0; i < DEVICES; i++)
    {
        if (DeviceObject != &Pdo[i])
            continue;
        Deleted[i] = TRUE;
        memset(&Devices[i].Worker, 0xDD, sizeof(Devices[i].Worker));
    }
    if (DeviceObject == &Fdo)
    {
        FdoDeleted = TRUE;
        HOST_CHECK_MSG(!Port->Worker.Dpc.DpcData && !AtapCompletionDpc.DpcData, "a DPC runs after its device is deleted");
    }
}
static NTSTATUS NTAPI LowerPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* The controller that the two channels of a simplex adapter share */
VOID IoAllocateController(PCONTROLLER_OBJECT Object, PDEVICE_OBJECT DeviceObject, PDRIVER_CONTROL Routine, PVOID Context)
{
    HOST_CHECK(Object == &Controller && DeviceObject == Port->ChannelObject && KeGetCurrentIrql() == DISPATCH_LEVEL);
    HOST_CHECK_MSG(!WaitingRoutine, "the channel waits for the controller twice");
    if (ControllerBusy)
    {
        WaitingRoutine = Routine;
        WaitingContext = Context;
        return;
    }
    ControllerBusy = TRUE;
    HOST_CHECK(Routine(DeviceObject, NULL, NULL, Context) == KeepObject);
}
VOID IoFreeController(PCONTROLLER_OBJECT Object)
{
    PDRIVER_CONTROL Routine = WaitingRoutine;

    HOST_CHECK(Object == &Controller && ControllerBusy && KeGetCurrentIrql() == DISPATCH_LEVEL);
    ControllerTaken = FALSE;
    ControllerBusy = Routine != NULL;
    WaitingRoutine = NULL;
    if (Routine)
        HOST_CHECK(Routine(Port->ChannelObject, NULL, NULL, WaitingContext) == KeepObject);
}

/* Interrupts */
static VOID Notify(PORT_NOTIFICATION_TYPE Type, PATA_DEVICE_REQUEST Request)
{
    KIRQL Old = KeAcquireInterruptSpinLock(NULL);

    if (Type == AtaRequestComplete)
        AtaPortNotification(Type, Port, 1UL << Request->Slot);
    else
        AtaPortNotification(Type, Port, Request);
    KeReleaseInterruptSpinLock(NULL, Old);
}
static VOID End(PTEST_IO Io, UCHAR SrbStatus)
{
    HOST_CHECK_MSG(Io->Request != NULL, "a command of disk %u was never started, status %x", Io->Device, Io->Srb.SrbStatus);
    if (!Io->Request)
        return;
    HOST_CHECK(Port->ActiveSlotsBitmap & (1UL << Io->Request->Slot));
    Io->Request->SrbStatus = SrbStatus;
    Notify(SrbStatus == SRB_STATUS_SUCCESS ? AtaRequestComplete : AtaRequestFailed, Io->Request);
}
static VOID ChangeLink(VOID) { Notify(AtaBusChangeDetected, NULL); }

static BOOLEAN AnswerCommand(VOID)
{
    PATA_DEVICE_REQUEST Request = &Port->Worker.InternalRequest;
    VOID (*Hook)(VOID) = CommandHook;
    ANSWER This = Answer;

    if (!__atomic_load_n(&Unanswered, __ATOMIC_SEQ_CST) || IsSilent || (This == Hangs && !Hook))
        return FALSE;
    if (Hook)
    {
        CommandHook = NULL;
        Hook();
        return TRUE;
    }
    __atomic_store_n(&Unanswered, FALSE, __ATOMIC_SEQ_CST);
    Request->SrbStatus = This == Succeeds ? SRB_STATUS_SUCCESS : SRB_STATUS_ERROR;
    if (This == LosesLink)
        ChangeLink();
    else
        Notify(This == Succeeds ? AtaRequestComplete : AtaRequestFailed, Request);
    return TRUE;
}

/* Lets everything happen that happens by itself, and returns the event that the port thread is left waiting for */
static PRKEVENT Settle(VOID)
{
    time_t End = time(NULL) + 15;
    PRKEVENT Event;
    ULONG Wait;

    while (time(NULL) < End)
    {
        /* The thread may wake, queue a DPC and wait for the same event again while the DPCs are looked at */
        Wait = __atomic_load_n(&WaitCount, __ATOMIC_SEQ_CST);
        Event = __atomic_load_n(&Waiting, __ATOMIC_SEQ_CST);
        if (RunDpc(&AtapCompletionDpc) || RunDpc(&Port->Worker.Dpc) || AnswerCommand())
            continue;
        if (__atomic_load_n(&ThreadEnded, __ATOMIC_SEQ_CST))
            return NULL;
        if (Event && !__atomic_load_n(&Event->Header.SignalState, __ATOMIC_SEQ_CST) && Event == __atomic_load_n(&Waiting, __ATOMIC_SEQ_CST) &&
            Wait == __atomic_load_n(&WaitCount, __ATOMIC_SEQ_CST))
        {
            return Event;
        }
        usleep(20);
    }
    HostFail("the port thread does not come to rest");
    return NULL;
}
static VOID ExpectRest(int Line, PCSTR What)
{
    PRKEVENT Event = Settle();

    if (Event == &Port->Worker.ThreadEvent)
        return;
    HOST_CHECK_MSG(FALSE, "line %d: %s: the port thread waits for good for %s (free %#x, paused %#x, active %#x)", Line, What,
                   Event == &Port->QueueStoppedEvent ? "an idle port" : Event == &Port->Worker.CompletionEvent ? "a command" : "something",
                   Port->FreeSlotsBitmap, Port->Worker.PausedSlotsBitmap, Port->ActiveSlotsBitmap);
    fflush(NULL);
    _exit(4);
}
#define REST(What) ExpectRest(__LINE__, What)

static VOID Tick(ULONG Seconds)
{
    KIRQL Old;

    while (Seconds--)
    {
        Old = KfRaiseIrql(DISPATCH_LEVEL);
        AtaPortIoTimer(&Fdo, Port);
        KeLowerIrql(Old);
    }
}

static BOOLEAN PortRemoved;
static NTSTATUS NTAPI Completed(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PTEST_IO Io = Context;

    Io->Done++;
    HOST_CHECK_MSG(!Deleted[Io->Device], "a command ends after its device is deleted");
    /* An AHCI port stops its work when its devices are counted, or when it is detached */
    HOST_CHECK_MSG(!PortRemoved || !Io->Starts || Detached || Counts != Io->Counts, "the memory of a command is given back while the channel still works");
    return STATUS_MORE_PROCESSING_REQUIRED;
}
static PTEST_IO Send(ULONG Device, ULONG Flags)
{
    PTEST_IO Io = calloc(1, sizeof(*Io));
    PIO_STACK_LOCATION Stack;

    Io->Flags = Flags;
    Io->Device = Device;
    Io->Irp = HostAllocateIrp(2);
    Io->Srb.Length = sizeof(Io->Srb);
    Io->Srb.Function = SRB_FUNCTION_EXECUTE_SCSI;
    Io->Srb.OriginalRequest = Io->Irp;
    Io->Srb.TimeOutValue = 10;
    Io->Srb.SenseInfoBuffer = Io->Sense;
    Io->Srb.SenseInfoBufferLength = sizeof(Io->Sense);
    Stack = IoGetNextIrpStackLocation(Io->Irp);
    Stack->MajorFunction = IRP_MJ_SCSI;
    Stack->Parameters.Scsi.Srb = &Io->Srb;
    IoSetCompletionRoutine(Io->Irp, Completed, Io, TRUE, TRUE, TRUE);
    IofCallDriver(&Pdo[Device], Io->Irp);
    return Io;
}

static DRIVER_OBJECT LowerDriver;
static DEVICE_OBJECT Lower;
static VOID StartPort(ULONG Depth, ULONG PortFlags)
{
    ULONG i, j;

    Targets = DEVICES;
    LowerDriver.MajorFunction[IRP_MJ_PNP] = LowerPnp;
    Lower.DriverObject = &LowerDriver;
    Channel.Common.LowerDeviceObject = &Lower;
    IoInitializeRemoveLock(&Channel.Common.RemoveLock, 0, 0, 0);
    Channel.Common.Flags = DO_IS_FDO;
    Channel.Common.Self = &Fdo;
    Channel.Pdo = &Fdo;
    Fdo.DeviceExtension = &Channel;
    Fdo.DriverObject = &Driver;
    Driver.MajorFunction[IRP_MJ_SCSI] = AtaDispatchScsi;
    Port->PortFlags = PortFlags | PORT_FLAG_IO_TIMER_ACTIVE | PORT_FLAG_CHANNEL_ATTACHED;
    Port->PortNumber = PORT;
    Port->ChannelContext = &Channel;
    Port->ChannelObject = &Fdo;
    Port->HwSyncObject = &Controller;
    Port->AllocateSlot = AllocateSlot;
    Port->PrepareIo = PrepareIo;
    Port->StartIo = StartIo;
    Port->AbortChannel = AbortChannel;
    Port->ResetChannel = ResetChannel;
    Port->EnumerateChannel = EnumerateChannel;
    Port->AttachChannel = AttachChannel;
    Port->SetTransferMode = SetTransferMode;
    Port->DowngradeInterfaceSpeed = DowngradeInterfaceSpeed;
    Port->InterruptFlags = PORT_INT_FLAG_IS_IO_ACTIVE;
    Port->QueueDepth = Depth;
    Port->FreeSlotsBitmap = Port->MaxSlotsBitmap = NUM_TO_BITMAP(Depth);
    Port->LastUsedSlot = 31;
    InitializeListHead(&Port->PortQueueList);
    KeInitializeEvent(&Port->QueueStoppedEvent, NotificationEvent, FALSE);
    KeInitializeDpc(&Port->Worker.Dpc, AtaPortWorkerSignalDpc, Port);
    KeInitializeEvent(&Port->Worker.ThreadEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Port->Worker.EnumerationEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Port->Worker.CompletionEvent, NotificationEvent, FALSE);
#if DBG
    Port->Worker.InternalRequest.Signature = ATA_DEVICE_REQUEST_SIGNATURE;
#endif
    for (i = DEVICES; i-- > 0;)
    {
        PATAPORT_IO_CONTEXT Device = &Devices[i].Device;

        Pdo[i].DriverObject = &Driver;
        Pdo[i].DeviceExtension = &Devices[i];
        Devices[i].Common.Self = &Pdo[i];
        Devices[i].Common.FdoExt = &Channel;
        Devices[i].Common.DevicePowerState = PowerDeviceD0;
        Devices[i].Common.SystemPowerState = PowerSystemWorking;
        Devices[i].TransferModeAllowedMask = Devices[i].TransferModeUserAllowedMask = MAXULONG;
        IoInitializeRemoveLock(&Devices[i].Common.RemoveLock, 0, 0, 0);
        InitializeListHead(&Devices[i].PowerIrpQueueList);
        KeInitializeEvent(&Devices[i].Worker.EnumerationEvent, NotificationEvent, FALSE);
        KeInitializeEvent(&Devices[i].Worker.ConfigureEvent, NotificationEvent, FALSE);
        IdentifyStatus[i] = DEV_STATUS_SAME_DEVICE;
        Device->PortData = Port;
        Device->DeviceFlags = DEVICE_PNP_STARTED;
        Device->LocalBuffer = LocalBuffers[i];
        Device->AtaScsiAddress = AtaMarshallScsiAddress(PORT, i, 0);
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
        Devices[i].ListEntry.Next = Channel.PdoList.Next;
        Channel.PdoList.Next = &Devices[i].ListEntry;
    }
    KeInitializeDpc(&AtapCompletionDpc, AtaReqCompletionDpc, NULL);
    InitializeSListHead(&AtapCompletionQueueList);
    pthread_create(&Thread, NULL, PortThread, NULL);
    REST("start");
}

/* Nothing is left behind, and the port works */
static VOID CheckIdle(int Line, ULONG DeviceCount)
{
    PTEST_IO Io;
    ULONG i;

    REST("end");
    HOST_CHECK_MSG(Port->FreeSlotsBitmap == Port->MaxSlotsBitmap && !Port->AllocatedSlots && !Port->ActiveSlotsBitmap && !Port->ActiveTimersBitmap,
                   "line %d: free %#x, allocated %d, active %#x, timers %#x", Line, Port->FreeSlotsBitmap, (int)Port->AllocatedSlots,
                   Port->ActiveSlotsBitmap, Port->ActiveTimersBitmap);
    HOST_CHECK_MSG(!Port->QueueFlags && IsListEmpty(&Port->PortQueueList) && Port->InterruptFlags == PORT_INT_FLAG_IS_IO_ACTIVE,
                   "line %d: queue flags %#x, interrupt flags %#x", Line, Port->QueueFlags, Port->InterruptFlags);
    HOST_CHECK(!Port->Worker.EventsPending && !Port->Worker.PausedSlotsBitmap && !Port->Worker.FailedRequest && !ControllerBusy);
    for (i = 0; i < Port->QueueDepth; i++)
        HOST_CHECK(!Port->Slots[i]);
    for (i = 0; i < DEVICES; i++)
        HOST_CHECK(Devices[i].Common.RemoveLock.Common.IoCount == 1);
    for (i = 0; i < DeviceCount; i++)
    {
        HOST_CHECK_MSG(!Devices[i].Device.QueueFlags, "line %d: device %u has the queue flags %#x", Line, i, (unsigned)Devices[i].Device.QueueFlags);
        Io = Send(i, 0);
        HOST_CHECK(Io->Starts == 1);
        End(Io, SRB_STATUS_SUCCESS);
        REST("command");
        HOST_CHECK(Io->Done == 1 && Io->Srb.SrbStatus == SRB_STATUS_SUCCESS);
    }
}
#define IDLE() CheckIdle(__LINE__, DEVICES)

static VOID Request(ATA_PORT_ACTION Action, ULONG Device)
{
    AtaDeviceQueueEvent(Port, Device < DEVICES ? &Devices[Device] : NULL, Action);
}

#define SCAN "cmd(0:ec) cmd(1:ec) cmd(2:ec)"
#define CONFIGURE "cmd(0:ef) cmd(1:ef) cmd(2:ef)"
#define RESET "reset count slow " SCAN " timings " CONFIGURE

/* Scans */
static VOID TestScan(VOID)
{
    PTEST_IO Io;

    StartPort(DEPTH, 0);
    Request(ACTION_ENUM_PORT, DEVICES);
    REST("scan");
    EXPECT("count");
    HOST_CHECK(Port->Worker.EnumerationEvent.Header.SignalState && Port->Worker.DeviceCount == DEVICES && !Rescans && Runs == 1);
    ReportsReset = TRUE;
    KeClearEvent(&Port->Worker.EnumerationEvent);
    Request(ACTION_ENUM_PORT, DEVICES);
    REST("scan with a reset");
    EXPECT("count " SCAN " timings " CONFIGURE);
    HOST_CHECK(Port->Worker.EnumerationEvent.Header.SignalState);
    ReportsReset = FALSE;
    IDLE();

    /* A command that runs ends first, and what arrives meanwhile waits */
    Io = Send(0, 0);
    Request(ACTION_ENUM_PORT, DEVICES);
    HOST_CHECK(Settle() == &Port->QueueStoppedEvent);
    EXPECT("");
    HOST_CHECK(Send(1, 0)->Starts == 0);
    End(Io, SRB_STATUS_SUCCESS);
    REST("scan while a command succeeds");
    EXPECT("count");
    HOST_CHECK(Io->Done == 1 && Port->ActiveSlotsBitmap);
}

static VOID ScanWhile(PCSTR What, VOID (*Event)(PTEST_IO Io))
{
    PTEST_IO First, Second, Waits;

    StartPort(DEPTH, 0);
    First = Send(0, REQUEST_FLAG_NCQ);
    Second = Send(0, REQUEST_FLAG_NCQ);
    Request(ACTION_ENUM_PORT, DEVICES);
    HOST_CHECK(Settle() == &Port->QueueStoppedEvent);
    Waits = Send(1, 0);
    Event(First);
    REST(What);
    HOST_CHECK(strstr(Log, "count") && Port->Worker.EnumerationEvent.Header.SignalState);
    HOST_CHECK(First->Starts == 2 || First->Done);
    HOST_CHECK(!Second->Done && !Waits->Done);
    if (Second->Starts == 1)
    {
        /* The error of the first command froze the queue before the second one was sent again */
        HOST_CHECK(First->Done && Devices[0].Device.QueueFlags == QUEUE_FLAG_FROZEN_QUEUE_FREEZE && Waits->Starts == 1);
        End(Waits, SRB_STATUS_SUCCESS);
        REST(What);
        AtaDevThaw(&Devices[0].Device, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
    }
    HOST_CHECK(Second->Starts == 2);
    if (!First->Done)
        End(First, SRB_STATUS_SUCCESS);
    End(Second, SRB_STATUS_SUCCESS);
    REST(What);
    HOST_CHECK(First->Done == 1 && Second->Done == 1 && Waits->Starts == 1);
    if (!Waits->Done)
        End(Waits, SRB_STATUS_SUCCESS);
    AtaDevThaw(&Devices[0].Device, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
    IDLE();
}
static VOID LinkEvent(PTEST_IO Io) { ChangeLink(); }
static VOID TimeEvent(PTEST_IO Io) { Tick(10); }
static VOID ErrorEvent(PTEST_IO Io) { Answer = Fails; End(Io, SRB_STATUS_ERROR); Settle(); Answer = Succeeds; }
static VOID TestScanWhileCommandFails(VOID) { ScanWhile("scan while a command fails", ErrorEvent); }
static VOID TestScanWhileCommandTimesOut(VOID) { ScanWhile("scan while a command times out", TimeEvent); }
static VOID TestScanWhileLinkChanges(VOID) { ScanWhile("scan while the link changes", LinkEvent); }

/* Errors: the sense data is read, other commands are sent again, and the queue of the device freezes */
static VOID TestError(VOID)
{
    PTEST_IO Failed, Other;

    StartPort(1, 0);
    Devices[0].Device.TransportFlags |= DEVICE_IS_ATAPI;
    LocalBuffers[0][2] = SCSI_SENSE_NOT_READY;
    Failed = Send(0, REQUEST_FLAG_PACKET_COMMAND);
    Other = Send(1, 0);
    HOST_CHECK(Failed->Starts == 1 && !Other->Starts);
    End(Failed, SRB_STATUS_ERROR);
    REST("error");
    EXPECT("cmd(0:03)");
    HOST_CHECK(Failed->Done == 1 && Failed->Srb.SrbStatus == (SRB_STATUS_ERROR | SRB_STATUS_AUTOSENSE_VALID | SRB_STATUS_QUEUE_FROZEN));
    HOST_CHECK(Failed->Sense[2] == SCSI_SENSE_NOT_READY && Failed->Srb.ScsiStatus == SCSISTAT_CHECK_CONDITION);
    HOST_CHECK(Devices[0].Device.QueueFlags == QUEUE_FLAG_FROZEN_QUEUE_FREEZE && Other->Starts == 1 && Aborts == 1 && !Rescans);
    End(Other, SRB_STATUS_SUCCESS);
    AtaDevThaw(&Devices[0].Device, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
    IDLE();

    /* The device does not give its sense data: the command runs again, three times at most */
    Failed = Send(0, REQUEST_FLAG_PACKET_COMMAND);
    Answer = Fails;
    End(Failed, SRB_STATUS_ERROR);
    REST("no sense data");
    HOST_CHECK(Failed->Starts == 2 && !Failed->Done);
    Answer = Succeeds;
    End(Failed, SRB_STATUS_SUCCESS);
    IDLE();
}

static VOID TestQueuedError(VOID)
{
    PTEST_IO Io[3];
    ULONG i, Sum = 0;
    PGP_LOG_NCQ_COMMAND_ERROR Page = (PGP_LOG_NCQ_COMMAND_ERROR)LocalBuffers[1];

    StartPort(DEPTH, 0);
    for (i = 0; i < 3; i++)
        Io[i] = Send(1, REQUEST_FLAG_NCQ);
    HOST_CHECK(Port->ActiveSlotsBitmap == 7);
    Page->NcqTag = (UCHAR)Io[1]->Request->Slot;
    Page->Status = IDE_STATUS_ERROR;
    for (i = 0; i < IDE_GP_LOG_SECTOR_SIZE - 1; i++)
        Sum += LocalBuffers[1][i];
    LocalBuffers[1][IDE_GP_LOG_SECTOR_SIZE - 1] = (UCHAR)-Sum;
    End(Io[0], SRB_STATUS_ERROR);
    REST("queued error");
    EXPECT("cmd(1:2f)");
    HOST_CHECK(Io[1]->Done == 1 && !Io[0]->Done && !Io[2]->Done);
    AtaDevThaw(&Devices[1].Device, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
    HOST_CHECK(Io[0]->Starts == 2);
    End(Io[0], SRB_STATUS_SUCCESS);
    REST("queued commands again");
    HOST_CHECK(Io[2]->Starts == 2);
    End(Io[2], SRB_STATUS_SUCCESS);
    IDLE();
    Log[0] = 0;

    /* The channel does not know which command failed */
    Io[0] = Send(1, 0);
    Notify(AtaRequestFailed, NULL);
    REST("unknown error");
    EXPECT(RESET);
    HOST_CHECK(Io[0]->Starts == 2);
    End(Io[0], SRB_STATUS_SUCCESS);
    IDLE();
}

static VOID TestTimeout(VOID)
{
    PTEST_IO Io, Other;

    StartPort(1, 0);
    Io = Send(0, REQUEST_DMA_FLAGS);
    Tick(5);
    Other = Send(1, 0);
    Tick(4);
    REST("nothing yet");
    EXPECT("");
    Tick(1);
    REST("timeout");
    EXPECT(RESET);
    HOST_CHECK(!Io->Done && (SRB_GET_FLAGS(&Io->Srb) & SRB_FLAG_PIO_RETRY) && !(SRB_GET_FLAGS(&Other->Srb) & SRB_FLAG_PIO_RETRY));
    HOST_CHECK(Other->Starts == 1 && Port->TimerCount[Other->Request->Slot] == 10);
    End(Other, SRB_STATUS_SUCCESS);
    REST("other device");
    HOST_CHECK(Io->Starts == 2 && Other->Done == 1 && Port->TimerCount[Io->Request->Slot] == 10);
    End(Io, SRB_STATUS_SUCCESS);
    IDLE();
}

/* The link */
static VOID TestLinkChange(VOID)
{
    StartPort(DEPTH, 0);
    ChangeLink();
    REST("link change");
    EXPECT(RESET);
    HOST_CHECK(Aborts == 1 && !Rescans && !Port->Worker.EnumerationEvent.Header.SignalState);
    Devices[1].Device.DeviceFlags = 0;
    ChangeLink();
    REST("link change before the start of a device");
    EXPECT("reset count slow " SCAN " timings cmd(0:ef) cmd(2:ef)");
    IDLE();
}

/* A device that is being removed is left alone, one that stays counts as busy */
/* A device that is disabled is still there. It is found with the others, and its settings come with its next start */
static VOID TestDeviceRemoved(VOID)
{
    ULONG BusyCounter = 7;

    StartPort(DEPTH, 0);
    Devices[0].Device.PowerIdleCounter = &BusyCounter;
    AtaReqFreezeQueue(&Devices[2], QUEUE_FLAG_FROZEN_REMOVED);
    ChangeLink();
    REST("link change after a removal");
    EXPECT("reset count slow " SCAN " timings cmd(0:ef) cmd(1:ef)");
    HOST_CHECK(BusyCounter == 0 && !Devices[2].RemovalPending && !Rescans && Devices[2].Device.QueueFlags == QUEUE_FLAG_FROZEN_REMOVED);
    HOST_CHECK(Devices[2].Common.RemoveLock.Common.IoCount == 1);
    CheckIdle(__LINE__, 2);

    /* Work of the port keeps the devices awake, also when no command is sent */
    BusyCounter = 7;
    Request(ACTION_PORT_TIMING, DEVICES);
    REST("timings");
    HOST_CHECK(BusyCounter == 0);
}

static VOID TestDeviceGone(VOID)
{
    PTEST_IO Runs1, Waits;

    StartPort(1, 0);
    Runs1 = Send(2, 0);
    Waits = Send(2, 0);
    Targets = 2;
    ChangeLink();
    REST("device gone");
    EXPECT("reset count slow cmd(0:ec) cmd(1:ec) timings cmd(0:ef) cmd(1:ef)");
    HOST_CHECK(Devices[2].RemovalPending && Devices[2].Worker.EnumStatus == DEV_STATUS_NO_DEVICE);
    HOST_CHECK(Devices[2].Worker.EnumerationEvent.Header.SignalState && Devices[2].Worker.ConfigureEvent.Header.SignalState);
    HOST_CHECK(Runs1->Done == 1 && Waits->Done == 1 && Devices[2].Device.QueueFlags & QUEUE_FLAG_FROZEN_REMOVED);
    HOST_CHECK_MSG(Rescans == 1, "a device that is gone was reported %u times", Rescans);
    CheckIdle(__LINE__, 2);
    Log[0] = 0;

    /* It is reported once, and not looked at again */
    ChangeLink();
    REST("next link change");
    EXPECT("reset count slow cmd(0:ec) cmd(1:ec) timings cmd(0:ef) cmd(1:ef)");
    HOST_CHECK(Rescans <= 1);

    /* The PnP manager that asks finds it out by itself */
    Rescans = 0;
    Targets = 1;
    Request(ACTION_ENUM_PORT, DEVICES);
    REST("scan without a device");
    HOST_CHECK(!Rescans && Devices[1].RemovalPending && Port->Worker.DeviceCount == 1);
}

/* A device is plugged into the last place, which was empty */
static VOID UnplugLast(VOID)
{
    Devices[1].ListEntry.Next = NULL;
    Targets = 2;
}
static VOID TestDevicePlugged(VOID)
{
    StartPort(DEPTH, 0);
    UnplugLast();
    ChangeLink();
    REST("link change without a new device");
    HOST_CHECK(!Rescans);
    Targets = 3;
    ChangeLink();
    REST("a device is plugged in");
    HOST_CHECK_MSG(Rescans == 1, "a new device was reported %u times", Rescans);
    Log[0] = 0;

    /* The PnP manager looks for it, and it is bad: the resets that follow ask for no further scan */
    Request(ACTION_ENUM_PORT, DEVICES);
    REST("scan");
    HOST_CHECK(Port->Worker.DeviceCount == 3 && Rescans == 1);
    IdentifyStatus[2] = DEV_STATUS_FAILED;
    Devices[2].Device.DeviceFlags = DEVICE_UNINITIALIZED;
    Port->Worker.EnumDevExt = &Devices[2];
    Request(ACTION_ENUM_DEVICE_NEW, 2);
    REST("bad new device");
    HOST_CHECK(Devices[2].Worker.EnumStatus == DEV_STATUS_NO_DEVICE && Rescans == 1);

    /* Nor does an error of another device */
    IdentifyStatus[0] = DEV_STATUS_SAME_DEVICE;
    Notify(AtaRequestFailed, NULL);
    REST("reset after an error");
    HOST_CHECK(Rescans == 1);
    CheckIdle(__LINE__, 2);
}
/* The link changes while the PnP manager has a new device identified: the answer that it waits for is enough */
static VOID TestLinkChangeDuringScan(VOID)
{
    StartPort(DEPTH, 0);
    UnplugLast();
    Targets = 3;
    Devices[2].Device.DeviceFlags = DEVICE_UNINITIALIZED;
    IdentifyStatus[2] = DEV_STATUS_NEW_DEVICE;
    Port->Worker.EnumDevExt = &Devices[2];
    CommandHook = ChangeLink;
    Request(ACTION_ENUM_DEVICE_NEW, 2);
    REST("link change during a scan");
    HOST_CHECK(Devices[2].Worker.EnumStatus == DEV_STATUS_NEW_DEVICE && !Rescans);
}

static VOID TestLinkChangeAfterReset(VOID)
{
    StartPort(DEPTH, 0);
    TimingHook = ChangeLink;
    ChangeLink();
    REST("link changes after the reset");
    EXPECT("reset count slow " RESET);
    IDLE();
}
static VOID NewDeviceArrives(VOID) { Request(ACTION_PORT_TIMING, DEVICES); }
static VOID TestTimingsAskedAgain(VOID)
{
    StartPort(DEPTH, 0);
    TimingHook = NewDeviceArrives;
    Request(ACTION_PORT_TIMING, DEVICES);
    REST("timings");
    EXPECT("timings timings");
    IDLE();
}
/* The devices are counted, and the link changes before the port has looked for those that are gone */
static VOID TestLinkChangeWhileResetEnds(VOID)
{
    StartPort(DEPTH, 0);
    HookedLock = &Channel.PdoListLock;
    LinkFlaps = TRUE;
    ChangeLink();
    REST("link changes at the end of the reset");
    HOST_CHECK(!LockHook && Aborts == 2);
    EXPECT("reset count slow " RESET);
    IDLE();
}

/* The commands of the port thread */
static VOID TestInternalError(VOID)
{
    StartPort(DEPTH, 0);
    Answer = Fails;
    Request(ACTION_DEVICE_CONFIG, 1);
    REST("failed configuration");
    EXPECT("cmd(1:ef)");
    HOST_CHECK(Devices[1].Worker.ConfigureEvent.Header.SignalState && Aborts == 1 && !Devices[1].Worker.ResetRetryCount);
    Answer = Succeeds;
    IDLE();
}

static VOID TestLinkChangeMeetsCommand(VOID)
{
    StartPort(DEPTH, 0);
    PrepareHook = ChangeLink;
    Request(ACTION_DEVICE_CONFIG, 1);
    REST("the link changes before the command starts");
    EXPECT(RESET);
    HOST_CHECK(Devices[1].Worker.ConfigureEvent.Header.SignalState);
    IDLE();
}

static VOID TestInternalTimeout(VOID)
{
    PTEST_IO Io;

    StartPort(DEPTH, 0);
    Io = Send(0, 0);
    Port->TimerCount[0] = 2;
    Answer = Hangs;
    Request(ACTION_DEVICE_CONFIG, 1);
    End(Io, SRB_STATUS_SUCCESS);
    HOST_CHECK(Settle() == &Port->Worker.CompletionEvent);
    Tick(4);
    HOST_CHECK(Settle() == &Port->Worker.CompletionEvent);
    EXPECT("cmd(1:ef)");
    Answer = Succeeds;
    Unanswered = FALSE;
    Tick(1);
    REST("timeout of a configuration");
    EXPECT(RESET);
    HOST_CHECK(Devices[1].Worker.ConfigureEvent.Header.SignalState && Devices[1].Worker.ResetRetryCount == 1);
    IDLE();
}

static VOID TestBadDevice(VOID)
{
    StartPort(DEPTH, 0);
    IdentifyStatus[1] = DEV_STATUS_FAILED;
    Request(ACTION_ENUM_DEVICE, 1);
    REST("bad device");
    HOST_CHECK(Devices[1].RemovalPending && Rescans == 1 && Devices[1].Worker.EnumerationEvent.Header.SignalState);
    HOST_CHECK(Devices[1].Worker.EnumStatus == DEV_STATUS_NO_DEVICE && Devices[1].Worker.ResetRetryCount == 4 && !Devices[0].RemovalPending);
}

static VOID TestBadPort(VOID)
{
    StartPort(DEPTH, 0);
    Answer = LosesLink;
    Request(ACTION_ENUM_DEVICE, 0);
    REST("bad port");
    HOST_CHECK(Devices[0].RemovalPending && Devices[1].RemovalPending && Devices[2].RemovalPending);
    HOST_CHECK_MSG(Resets == 10, "the port is given up after %u resets", (unsigned)Resets);
}

/* A command of the port thread has its own time, whatever is left of a command that it interrupted */
static VOID TestInternalTime(VOID)
{
    PTEST_IO Io;

    StartPort(1, 0);
    Io = Send(0, 0);
    Tick(9);
    HOST_CHECK(Port->TimerCount[0] == 1);
    ChangeLink();
    REST("reset");
    EXPECT(RESET);
    HOST_CHECK(Io->Starts == 2);
    End(Io, SRB_STATUS_SUCCESS);
    IDLE();
}
static volatile int Issuing, TimerRuns;
static VOID NTAPI PrepareSlowly(PVOID Context, PATA_DEVICE_REQUEST Request)
{
    if (!(Request->Flags & REQUEST_FLAG_INTERNAL) || Issuing)
        return;
    Issuing = 1;
    while (!TimerRuns)
        usleep(20);
}
static VOID IssueNow(VOID)
{
    TimerRuns = 1;
    while (__atomic_load_n(&InterruptLock, __ATOMIC_ACQUIRE) || Port->TimerCount[0] != 5)
        usleep(20);
}
static VOID TestInternalMeetsTimer(VOID)
{
    PTEST_IO Io;
    KIRQL Old;

    StartPort(1, 0);
    Port->PrepareIo = PrepareSlowly;
    Io = Send(0, 0);
    Tick(9);
    Answer = Hangs;
    ChangeLink();
    while (!Issuing)
        if (!RunDpc(&Port->Worker.Dpc))
            usleep(20);
    /* The timer has counted the old second, and the new command is on its way before it looks at the slot */
    Old = KfRaiseIrql(DISPATCH_LEVEL);
    IsPortThread = TRUE;
    HookedLock = &InterruptLock;
    LockHook = IssueNow;
    AtaPortIoTimer(&Fdo, Port);
    IsPortThread = FALSE;
    if (LockHook)
    {
        LockHook = NULL;
        IssueNow();
    }
    KeLowerIrql(Old);
    HOST_CHECK_MSG(!(Port->Worker.EventsPending & ACTION_PORT_RESET), "a command that was sent this instant has timed out");
    Answer = Succeeds;
    REST("reset");
    EXPECT(RESET);
    HOST_CHECK(Io->Starts == 2);
    End(Io, SRB_STATUS_SUCCESS);
    IDLE();
}

/* Power */
static PIRP SetPower(ULONG Device, DEVICE_POWER_STATE State)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack;
    KIRQL Old;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.State.DeviceState = State;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoAcquireRemoveLock(&Devices[Device].Common.RemoveLock, Irp);
    KeAcquireSpinLock(&Devices[Device].Device.QueueLock, &Old);
    InsertTailList(&Devices[Device].PowerIrpQueueList, &Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&Devices[Device].Device.QueueLock, Old);
    Request(ACTION_DEVICE_POWER, Device);
    return Irp;
}

static VOID TestPower(VOID)
{
    PTEST_IO Io, Other;
    PIRP Irp;

    StartPort(DEPTH, 0);
    Irp = SetPower(1, PowerDeviceD3);
    REST("power down");
    EXPECT("cmd(1:e0)");
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS && Devices[1].Common.DevicePowerState == PowerDeviceD3);
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_POWER);
    Io = Send(1, 0);
    Other = Send(0, 0);
    HOST_CHECK(!Io->Starts && Other->Starts == 1);
    End(Other, SRB_STATUS_SUCCESS);
    Irp = SetPower(1, PowerDeviceD0);
    REST("power up");
    EXPECT("cmd(1:e1) cmd(1:ef)");
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS && Devices[1].Common.DevicePowerState == PowerDeviceD0 && Io->Starts == 1);
    End(Io, SRB_STATUS_SUCCESS);
    IDLE();
    Log[0] = 0;

    /* While a command fails */
    Io = Send(0, 0);
    Irp = SetPower(1, PowerDeviceD3);
    HOST_CHECK(Settle() == &Port->QueueStoppedEvent);
    End(Io, SRB_STATUS_ERROR);
    REST("power down while a command fails");
    EXPECT("cmd(1:e0)");
    HOST_CHECK(Io->Done == 1 && Irp->IoStatus.Status == STATUS_SUCCESS);
}

/* Devices that the PnP manager asks about */
static VOID TestDeviceScan(VOID)
{
    StartPort(DEPTH, 0);
    Request(ACTION_ENUM_DEVICE, 2);
    REST("scan of a device");
    EXPECT("cmd(2:ec)");
    HOST_CHECK(Devices[2].Worker.EnumStatus == DEV_STATUS_SAME_DEVICE && Devices[2].Worker.EnumerationEvent.Header.SignalState);
    HOST_CHECK(!Devices[0].Worker.EnumerationEvent.Header.SignalState && !Rescans);
    IDLE();
    Log[0] = 0;

    /* Another device has taken the place of the old one */
    IdentifyStatus[2] = DEV_STATUS_NEW_DEVICE;
    KeClearEvent(&Devices[2].Worker.EnumerationEvent);
    Request(ACTION_ENUM_DEVICE, 2);
    REST("scan of a changed device");
    EXPECT("cmd(2:ec)");
    HOST_CHECK(Devices[2].RemovalPending && Devices[2].Worker.EnumerationEvent.Header.SignalState && Rescans == 1);
    CheckIdle(__LINE__, 2);
}

static VOID TestNewDevice(VOID)
{
    StartPort(DEPTH, 0);
    Devices[1].ListEntry.Next = NULL;
    Devices[2].Device.DeviceFlags = DEVICE_UNINITIALIZED;
    IdentifyStatus[2] = DEV_STATUS_NEW_DEVICE;
    Port->Worker.EnumDevExt = &Devices[2];
    Request(ACTION_ENUM_DEVICE_NEW, 2);
    REST("new device");
    EXPECT("cmd(2:ec)");
    HOST_CHECK(Devices[2].Worker.EnumStatus == DEV_STATUS_NEW_DEVICE && Devices[2].Worker.EnumerationEvent.Header.SignalState);
    HOST_CHECK(Devices[2].Device.QueueFlags == QUEUE_FLAG_FROZEN_PORT_BUSY && !Devices[2].RemovalPending && !Port->Worker.EventsPending);
    Devices[1].ListEntry.Next = &Devices[2].ListEntry;
    Request(ACTION_PORT_TIMING, DEVICES);
    REST("timings for the new device");
    EXPECT("timings");
    IDLE();
}

static VOID TestResetOfOneDevice(VOID)
{
    StartPort(DEPTH, 0);
    Devices[1].Device.DeviceFlags = 0;
    /* The notification belongs to the port thread; it is at rest */
    Port->InterruptFlags = 0;
    Port->Worker.Thread = KeGetCurrentThread();
    AtaPortNotification(AtaResetDetected, Port, 3);
    HOST_CHECK(Port->Worker.EventsPending == (ACTION_ENUM_DEVICE | ACTION_DEVICE_CONFIG | ACTION_PORT_TIMING));
    HOST_CHECK(Devices[0].Worker.EventsPending == (ACTION_ENUM_DEVICE | ACTION_DEVICE_CONFIG));
    HOST_CHECK(Devices[1].Worker.EventsPending == ACTION_ENUM_DEVICE && !Devices[2].Worker.EventsPending);
    Port->InterruptFlags = PORT_INT_FLAG_IS_IO_ACTIVE;
    Request(ACTION_PORT_TIMING, DEVICES);
    REST("reset of two devices");
    EXPECT("cmd(0:ec) cmd(1:ec) timings cmd(0:ef)");
    IDLE();
}

static ULONG Notified;
static VOID NTAPI NotificationDpc(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2) { HOST_CHECK(Context == Port); Notified = PtrToUlong(Argument1); }
static VOID TestNotification(VOID)
{
    KIRQL Old;

    StartPort(DEPTH, 0);
    KeInitializeDpc(&Port->Worker.NotificationDpc, NotificationDpc, Port);
    Old = KeAcquireInterruptSpinLock(NULL);
    AtaPortNotification(AtaAsyncNotificationDetected, Port, 5);
    KeReleaseInterruptSpinLock(NULL, Old);
    HOST_CHECK(RunDpc(&Port->Worker.NotificationDpc) && Notified == 5);
    IDLE();
}

static VOID TestManyCompletions(VOID)
{
    PTEST_IO Io[DEPTH];
    KIRQL Old;
    ULONG i;

    StartPort(DEPTH, 0);
    for (i = 0; i < DEPTH; i++)
    {
        Io[i] = Send(0, REQUEST_FLAG_NCQ);
        Io[i]->Request->SrbStatus = SRB_STATUS_SUCCESS;
    }
    Old = KeAcquireInterruptSpinLock(NULL);
    AtaPortNotification(AtaRequestComplete, Port, 0xB);
    KeReleaseInterruptSpinLock(NULL, Old);
    HOST_CHECK(Port->ActiveSlotsBitmap == 4);
    REST("completions");
    HOST_CHECK(Io[0]->Done && Io[1]->Done && !Io[2]->Done && Io[3]->Done);
    End(Io[2], SRB_STATUS_SUCCESS);
    IDLE();
}

/* While the port thread works, the slots are its own: a request that waits for one gets none, whoever thaws a queue */
static PTEST_IO Waiter;
static VOID ThawOther(VOID)
{
    AtaDevThaw(&Devices[2].Device, QUEUE_FLAG_FROZEN_PNP);
    HOST_CHECK_MSG(Port->Slots[0] == &Port->Worker.InternalRequest, "the slot of the port thread was given away");
}
static VOID TestThawDuringRecovery(VOID)
{
    PTEST_IO Io[4], Flush;
    ULONG i;

    StartPort(DEPTH, 0);
    Devices[1].Device.TransportFlags = 2 << DEVICE_QUEUE_DEPTH_SHIFT;
    for (i = 0; i < 4; i++)
        Io[i] = Send(0, REQUEST_FLAG_NCQ);
    End(Io[0], SRB_STATUS_SUCCESS);
    End(Io[1], SRB_STATUS_SUCCESS);
    REST("two commands");
    Flush = Send(0, 0);
    Waiter = Send(1, REQUEST_FLAG_NCQ);
    HOST_CHECK(!Flush->Starts && !Waiter->Starts);
    End(Io[2], SRB_STATUS_SUCCESS);
    REST("one command");
    CommandHook = ThawOther;
    ChangeLink();
    REST("recovery");
    HOST_CHECK(!CommandHook && Io[3]->Starts + Flush->Starts + Waiter->Starts >= 2);
    for (i = 0; i < 4 && !(Io[3]->Done && Flush->Done && Waiter->Done); i++)
    {
        PTEST_IO All[] = { Io[3], Flush, Waiter };
        ULONG j;

        for (j = 0; j < 3; j++)
        {
            if (!All[j]->Done && All[j]->Request && Port->Slots[All[j]->Request->Slot] == All[j]->Request &&
                (Port->ActiveSlotsBitmap & (1UL << All[j]->Request->Slot)))
            {
                End(All[j], SRB_STATUS_SUCCESS);
                REST("rest");
            }
        }
    }
    HOST_CHECK(Io[3]->Done == 1 && Flush->Done == 1 && Waiter->Done == 1);
    IDLE();
}

/* An adapter whose two channels cannot work at the same time */
static VOID TestSimplexError(VOID)
{
    PTEST_IO Io, Other;

    StartPort(1, PORT_FLAG_IS_SIMPLEX);
    Io = Send(0, 0);
    HOST_CHECK(ControllerBusy);
    Other = Send(1, 0);
    Tick(10);
    REST("timeout");
    EXPECT(RESET);
    HOST_CHECK(Io->Starts == 1 && Other->Starts == 1 && ControllerBusy);
    End(Other, SRB_STATUS_SUCCESS);
    REST("other device");
    HOST_CHECK(Io->Starts == 2 && ControllerBusy);
    End(Io, SRB_STATUS_SUCCESS);
    REST("retry");
    HOST_CHECK(Io->Done == 1 && !ControllerBusy);
    IDLE();
}
static VOID TestSimplexScan(VOID)
{
    KIRQL Old;

    StartPort(1, PORT_FLAG_IS_SIMPLEX);
    ControllerBusy = ControllerTaken = TRUE;
    ChangeLink();
    Settle();
    HOST_CHECK_MSG(!Log[0], "the other channel has the controller, and this one does %s", Log);
    Old = KfRaiseIrql(DISPATCH_LEVEL);
    IoFreeController(&Controller);
    KeLowerIrql(Old);
    REST("reset when the other channel is done");
    EXPECT(RESET);
    HOST_CHECK(!ControllerBusy);
    IDLE();
}

/* The end of the thread */
static VOID RemovePort(VOID)
{
    KIRQL Old = KeGetCurrentIrql();

    IsPortThread = FALSE;
    KeLowerIrql(PASSIVE_LEVEL);
    Port->PortFlags |= PORT_FLAG_EXIT_THREAD;
    AtaPortSignalWorkerThread(Port);
    KfRaiseIrql(Old);
    IsPortThread = TRUE;
}
static VOID TestExit(VOID)
{
    StartPort(DEPTH, 0);
    RemovePort();
    IsPortThread = FALSE;
    HOST_CHECK(Settle() == NULL && ThreadEnded);
    EXPECT("detach");
}
static VOID TestExitMeetsEvent(VOID)
{
    StartPort(DEPTH, 0);
    HookedLock = &Port->Worker.Lock;
    LockHook = RemovePort;
    Request(ACTION_PORT_TIMING, DEVICES);
    HOST_CHECK_MSG(Settle() == NULL && ThreadEnded, "the thread misses the request to end");
}

/* One event, one run */
static VOID TestNoExtraRun(VOID)
{
    PTEST_IO Io;

    StartPort(DEPTH, 0);
    Io = Send(0, 0);
    Request(ACTION_ENUM_PORT, DEVICES);
    Settle();
    End(Io, SRB_STATUS_ERROR);
    REST("scan while a command fails");
    HOST_CHECK(Io->Done == 1 && StoppedWaits == 1);
    EXPECT("count");
    ChangeLink();
    REST("reset");
    EXPECT(RESET);
    AtaDevThaw(&Devices[0].Device, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
    IDLE();
}

/* The PnP thread is the main thread: while it waits, everything else goes on */
static VOID (*WhilePnpWaits)(PVOID Object);
static BOOLEAN (*PnpMayGoOn)(PVOID Object);
static PVOID PnpObject;

/* The other channel of a simplex adapter gives the controller back while this port waits for its own command */
static BOOLEAN GiveController(VOID)
{
    KIRQL Old;

    if (!ControllerTaken || __atomic_load_n(&Waiting, __ATOMIC_SEQ_CST) != &Port->QueueStoppedEvent)
        return FALSE;
    Old = KfRaiseIrql(DISPATCH_LEVEL);
    IoFreeController(&Controller);
    KeLowerIrql(Old);
    return TRUE;
}

static VOID PnpWait(PVOID Object)
{
    BOOLEAN IsThread = Object == Port->Worker.Thread;
    VOID (*Hook)(PVOID) = WhilePnpWaits;
    time_t Limit = time(NULL) + 5;

    __atomic_store_n(&PnpObject, Object, __ATOMIC_SEQ_CST);
    if (Hook)
        Hook(Object);
    while ((IsThread ? !__atomic_load_n(&ThreadEnded, __ATOMIC_SEQ_CST)
                     : !__atomic_load_n(&((PRKEVENT)Object)->Header.SignalState, __ATOMIC_SEQ_CST)) ||
           (PnpMayGoOn && !PnpMayGoOn(Object)))
    {
        if (RunDpc(&AtapCompletionDpc) || RunDpc(&Port->Worker.Dpc) || AnswerCommand() || GiveController())
            continue;
        if (time(NULL) > Limit)
        {
            HOST_CHECK_MSG(FALSE, "the PnP thread waits for good for %s", IsThread ? "the port thread" : "an event");
            fflush(NULL);
            _exit(4);
        }
        usleep(20);
    }
    __atomic_store_n(&PnpObject, NULL, __ATOMIC_SEQ_CST);
}

static PIRP Pnp(PDEVICE_OBJECT DeviceObject, UCHAR Minor)
{
    PIRP Irp = HostAllocateIrp(4);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = DeviceObject;
    if (Minor == IRP_MN_QUERY_DEVICE_RELATIONS)
        Stack->Parameters.QueryDeviceRelations.Type = BusRelations;
    AtaDispatchPnp(DeviceObject, Irp);
    return Irp;
}
static VOID RemoveMissing(ULONG Device)
{
    Pnp(&Pdo[Device], IRP_MN_SURPRISE_REMOVAL);
    Pnp(&Pdo[Device], IRP_MN_REMOVE_DEVICE);
    HOST_CHECK(Waited[Device] == 1 && Deleted[Device]);
}

/* The link is lost while the PnP manager waits for the scan of the last device, and that device does not come back */
static VOID LinkAtLastScan(PVOID Object)
{
    if (Object != &Devices[2].Worker.EnumerationEvent)
        return;
    WhilePnpWaits = NULL;
    IdentifyStatus[2] = DEV_STATUS_NO_DEVICE;
    ChangeLink();
}
static VOID TestScanMeetsReset(VOID)
{
    PDEVICE_RELATIONS Relations;

    StartPort(DEPTH, 0);
    WhilePnpWaits = LinkAtLastScan;
    Relations = (PDEVICE_RELATIONS)Pnp(&Fdo, IRP_MN_QUERY_DEVICE_RELATIONS)->IoStatus.Information;
    HOST_CHECK(Relations && Relations->Count == 2 && Devices[2].ReportedMissing);
    REST("the scan");
    HOST_CHECK_MSG(Devices[2].Common.RemoveLock.Common.IoCount == 1, "the port thread keeps %d reference(s) to a device that is gone",
                   (int)Devices[2].Common.RemoveLock.Common.IoCount - 1);
    RemoveMissing(2);
}

/* The PnP manager ends its scan, if it can, while the chipset driver sets the timings */
static BOOLEAN InTimings, ScanDone;
static VOID WaitForScan(VOID)
{
    ULONG Tries;

    __atomic_store_n(&InTimings, TRUE, __ATOMIC_SEQ_CST);
    for (Tries = 0; !__atomic_load_n(&ScanDone, __ATOMIC_SEQ_CST) && Tries < 300; Tries++)
        usleep(1000);
}
static VOID SkipSlowTimings(VOID) { TimingHook = WaitForScan; }
static BOOLEAN GoOnInTimings(PVOID Object) { return Object != &Devices[2].Worker.EnumerationEvent || __atomic_load_n(&InTimings, __ATOMIC_SEQ_CST); }
static VOID TestScanMeetsTimings(VOID)
{
    StartPort(DEPTH, 0);
    WhilePnpWaits = LinkAtLastScan;
    TimingHook = SkipSlowTimings;
    PnpMayGoOn = GoOnInTimings;
    Pnp(&Fdo, IRP_MN_QUERY_DEVICE_RELATIONS);
    HOST_CHECK(Devices[2].ReportedMissing);
    __atomic_store_n(&ScanDone, TRUE, __ATOMIC_SEQ_CST);
    REST("the scan");
    EXPECT("count " "cmd(0:ec) cmd(1:ec) " "reset count slow " SCAN " timings cmd(0:ef) cmd(1:ef)");
}

/* The PnP manager has its answer, and the devices go away before it reads how many there are */
static VOID WaitForReader(VOID)
{
    PVOID Object = NULL;
    ULONG Tries;

    __atomic_store_n(&InTimings, TRUE, __ATOMIC_SEQ_CST);
    /* It waits for the scan of a device now, or it is done already */
    for (Tries = 0; !__atomic_load_n(&ScanDone, __ATOMIC_SEQ_CST) && Tries < 3000; Tries++)
    {
        Object = __atomic_load_n(&PnpObject, __ATOMIC_SEQ_CST);
        if (Object && Object != &Port->Worker.EnumerationEvent)
            break;
        usleep(1000);
    }
}
static BOOLEAN GoOnAfterCount(PVOID Object)
{
    if (Object != &Port->Worker.EnumerationEvent)
        return TRUE;
    if (Targets)
    {
        Targets = 0;
        TimingHook = WaitForReader;
        ChangeLink();
    }
    return __atomic_load_n(&InTimings, __ATOMIC_SEQ_CST);
}
static VOID TestCountIsReadLate(VOID)
{
    ULONG i;

    StartPort(DEPTH, 0);
    PnpMayGoOn = GoOnAfterCount;
    Pnp(&Fdo, IRP_MN_QUERY_DEVICE_RELATIONS);
    __atomic_store_n(&ScanDone, TRUE, __ATOMIC_SEQ_CST);
    REST("the scan");
    for (i = 0; i < DEVICES; i++)
        HOST_CHECK_MSG(Devices[i].ReportedMissing && Devices[i].Common.RemoveLock.Common.IoCount == 1,
                       "device %u: the port thread keeps %d reference(s)", (unsigned)i, (int)Devices[i].Common.RemoveLock.Common.IoCount - 1);
}

/* A device that was dropped before is removed while the port thread looks at it once more */
static BOOLEAN InDrop;
static VOID WaitForRemoval(VOID)
{
    __atomic_store_n(&InDrop, TRUE, __ATOMIC_SEQ_CST);
    while (!__atomic_load_n(&RemovalWaits, __ATOMIC_SEQ_CST))
        usleep(20);
}
static VOID HookDrop(PVOID Object)
{
    if (Object != &Devices[1].Worker.EnumerationEvent)
        return;
    WhilePnpWaits = NULL;
    /* The run before this one is over then, and the next one starts with a DPC */
    while (__atomic_load_n(&Waiting, __ATOMIC_SEQ_CST) != &Port->Worker.ThreadEvent)
        usleep(20);
    HookedLock = &Devices[2].Device.QueueLock;
    LockHook = WaitForRemoval;
}
static BOOLEAN GoOnInDrop(PVOID Object) { return Object != &Devices[1].Worker.EnumerationEvent || __atomic_load_n(&InDrop, __ATOMIC_SEQ_CST); }
static VOID TestRemovedWhileDropped(VOID)
{
    LONG Poison;

    StartPort(DEPTH, 0);
    Targets = 2;
    ChangeLink();
    REST("device gone");
    HOST_CHECK(Devices[2].RemovalPending && Devices[2].Common.RemoveLock.Common.IoCount == 1);
    WhilePnpWaits = HookDrop;
    PnpMayGoOn = GoOnInDrop;
    Pnp(&Fdo, IRP_MN_QUERY_DEVICE_RELATIONS);
    HOST_CHECK(Devices[2].ReportedMissing);
    PnpMayGoOn = NULL;
    RemoveMissing(2);
    __atomic_store_n(&RemovalWaits, TRUE, __ATOMIC_SEQ_CST);
    memset(&Poison, 0xDD, sizeof(Poison));
    REST("the scan");
    HOST_CHECK_MSG(Devices[2].Worker.EnumStatus == Poison, "the port thread writes to a device that is deleted");
}

/* The controller goes away, and every request comes back */
static VOID SurprisePort(VOID)
{
    ULONG i;

    PortRemoved = TRUE;
    for (i = 0; i < DEVICES; i++)
        Pnp(&Pdo[i], IRP_MN_SURPRISE_REMOVAL);
    Pnp(&Fdo, IRP_MN_SURPRISE_REMOVAL);
    HOST_CHECK(ThreadEnded && TimerStopped && Detached);
    while (RunDpc(&AtapCompletionDpc) || RunDpc(&Port->Worker.Dpc))
        ;
}
static VOID CheckReturned(PTEST_IO Io, PCSTR What)
{
    HOST_CHECK_MSG(Io->Done == 1, "%s is never completed: free slots %#x of %#x", What, Port->FreeSlotsBitmap, Port->MaxSlotsBitmap);
    HOST_CHECK(!Io->Done || Io->Srb.SrbStatus == (Io->Starts ? SRB_STATUS_NO_DEVICE : SRB_STATUS_ABORTED));
}
static VOID CheckClosed(VOID)
{
    ULONG i;

    HOST_CHECK(Port->FreeSlotsBitmap == Port->MaxSlotsBitmap && !Port->ActiveSlotsBitmap && !Port->Worker.PausedSlotsBitmap);
    HOST_CHECK(IsListEmpty(&Port->PortQueueList) && !Rescans);
    HOST_CHECK_MSG(!ControllerBusy, "the other channel never gets the controller again");
    for (i = 0; i < DEVICES; i++)
        HOST_CHECK(Devices[i].Common.RemoveLock.Common.IoCount == 1 && (Devices[i].Device.QueueFlags & QUEUE_FLAG_FROZEN_REMOVED));
}
static VOID TestRemovalWithActiveCommand(VOID)
{
    PTEST_IO Io, Waits;

    StartPort(1, 0);
    Io = Send(0, 0);
    Waits = Send(1, 0);
    SurprisePort();
    CheckReturned(Waits, "a command that waits for a slot");
    CheckReturned(Io, "a command on the channel");
    CheckClosed();
}
static VOID TestRemovalWithPausedCommand(VOID)
{
    PTEST_IO Io;

    StartPort(1, 0);
    Io = Send(0, 0);
    ChangeLink();
    SurprisePort();
    CheckReturned(Io, "a paused command");
    CheckClosed();
}
static VOID TestRemovalWithFailedCommand(VOID)
{
    PTEST_IO Io;

    StartPort(1, 0);
    Io = Send(0, 0);
    End(Io, SRB_STATUS_ERROR);
    SurprisePort();
    CheckReturned(Io, "a command that has failed");
    CheckClosed();
}
static VOID TestRemovalWithController(VOID)
{
    PTEST_IO Io;

    StartPort(1, PORT_FLAG_IS_SIMPLEX);
    Io = Send(0, 0);
    ChangeLink();
    SurprisePort();
    CheckReturned(Io, "a paused command");
    CheckClosed();
}
static VOID TestRemovalWaitsForController(VOID)
{
    PTEST_IO Io;
    KIRQL Old;

    StartPort(1, PORT_FLAG_IS_SIMPLEX);
    ControllerBusy = ControllerTaken = TRUE;
    Io = Send(0, 0);
    SurprisePort();
    if (ControllerTaken)
    {
        Old = KfRaiseIrql(DISPATCH_LEVEL);
        IoFreeController(&Controller);
        KeLowerIrql(Old);
    }
    HOST_CHECK(!Io->Starts && Io->Done == 1);
    CheckClosed();
}
static VOID TestRemovalWithPowerIrp(VOID)
{
    PIRP Irp;

    StartPort(DEPTH, 0);
    Irp = SetPower(1, PowerDeviceD3);
    SurprisePort();
    HOST_CHECK_MSG(Irp->IoStatus.Status != STATUS_NOT_SUPPORTED && IsListEmpty(&Devices[1].PowerIrpQueueList), "a power request is never completed");
    CheckClosed();
}
/* The port thread ends the reset and starts the command again before it looks for the end */
static VOID TestRemovalDuringReset(VOID)
{
    PTEST_IO Io;

    StartPort(1, 0);
    Io = Send(0, 0);
    Answer = Hangs;
    ChangeLink();
    HOST_CHECK(Settle() == &Port->Worker.CompletionEvent && !Io->Done);
    Answer = Succeeds;
    SurprisePort();
    CheckReturned(Io, "a command that was paused by the reset");
}
/* A slot is free again as soon as a command ends, and nothing may be sent then */
static VOID CompleteNow(VOID)
{
    LockHook = CompleteNow;
    while (RunDpc(&AtapCompletionDpc) || __atomic_load_n(&DpcsRunning, __ATOMIC_SEQ_CST))
        ;
}
static VOID TestRemovalStartsNothing(VOID)
{
    PTEST_IO Io, Waits;

    StartPort(1, 0);
    Io = Send(0, 0);
    Waits = Send(1, 0);
    /* Only the port itself is removed so far */
    HookedLock = &Channel.PdoListLock;
    LockHook = CompleteNow;
    PortRemoved = TRUE;
    Pnp(&Fdo, IRP_MN_SURPRISE_REMOVAL);
    LockHook = NULL;
    while (RunDpc(&AtapCompletionDpc) || RunDpc(&Port->Worker.Dpc))
        ;
    HOST_CHECK_MSG(!Waits->Starts, "a command starts on a port that goes away");
    CheckReturned(Waits, "a command that waits for a slot");
    CheckReturned(Io, "a command on the channel");
    CheckClosed();

    /* A shared interrupt still calls the interrupt routine of a controller that is gone, and nobody is left to look at the events */
    ChangeLink();
    HOST_CHECK_MSG(!Port->Worker.Dpc.DpcData, "a DPC is queued for a port that is closed");
    Io = Send(0, 0);
    while (RunDpc(&AtapCompletionDpc))
        ;
    HOST_CHECK(!Io->Starts && Io->Done == 1);
}
/* After a stop the registers are not mapped any more */
static VOID TestRemovalAfterStop(VOID)
{
    PTEST_IO Io;

    StartPort(1, 0);
    Io = Send(0, 0);
    Pnp(&Fdo, IRP_MN_STOP_DEVICE);
    EXPECT("detach");
    SurprisePort();
    EXPECT("");
    CheckReturned(Io, "a command on the channel");
    CheckClosed();
}
/* The start of the port failed before the channel was attached */
static VOID TestRemovalAfterFailedStart(VOID)
{
    StartPort(1, 0);
    Port->PortFlags &= ~PORT_FLAG_CHANNEL_ATTACHED;
    Pnp(&Fdo, IRP_MN_REMOVE_DEVICE);
    HOST_CHECK(ThreadEnded && FdoDeleted && !Aborts);
    EXPECT("");
}
/* The controller is still there, so it may write to memory until it is stopped */
static VOID TestRemovalWithoutSurprise(VOID)
{
    PTEST_IO Io;

    StartPort(1, 0);
    Io = Send(0, 0);
    PortRemoved = TRUE;
    Pnp(&Fdo, IRP_MN_REMOVE_DEVICE);
    EXPECT("reset detach");
    HOST_CHECK(ThreadEnded && FdoDeleted && Deleted[0] && Deleted[1] && Deleted[2]);
    CheckReturned(Io, "a command on the channel");
}
/* The devices go before the port, and the removal of a device waits for its command. The drive never answers */
static VOID TimePasses(PVOID Object)
{
    if (Object != &Devices[0].Device.QueueStoppedEvent)
        return;
    WhilePnpWaits = NULL;
    Tick(10);
}
static VOID TestRemovalInOrder(VOID)
{
    PTEST_IO Io;
    ULONG i;

    StartPort(1, 0);
    Io = Send(0, 0);
    WhilePnpWaits = TimePasses;
    for (i = 0; i < DEVICES; i++)
        Pnp(&Pdo[i], IRP_MN_REMOVE_DEVICE);
    HOST_CHECK(Io->Done == 1 && Io->Starts == 1 && Io->Irp->IoStatus.Status != STATUS_SUCCESS);
    REST("the devices are removed");
    Log[0] = 0;
    PortRemoved = TRUE;
    Pnp(&Fdo, IRP_MN_REMOVE_DEVICE);
    EXPECT("detach");
    HOST_CHECK(ThreadEnded && FdoDeleted && Deleted[0] && Deleted[1] && Deleted[2]);
}

/* The next power request comes while the one before is completed */
static PIRP NextPower;
static NTSTATUS NTAPI FirstPowerDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    IsPortThread = FALSE;
    NextPower = SetPower(1, PowerDeviceD0);
    IsPortThread = TRUE;
    return STATUS_MORE_PROCESSING_REQUIRED;
}
static VOID TestNextPowerRequest(VOID)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack;
    KIRQL Old;

    StartPort(DEPTH, 0);
    IoSetNextIrpStackLocation(Irp);
    IoSetCompletionRoutine(Irp, FirstPowerDone, NULL, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.State.DeviceState = PowerDeviceD3;
    IoAcquireRemoveLock(&Devices[1].Common.RemoveLock, Irp);
    KeAcquireSpinLock(&Devices[1].Device.QueueLock, &Old);
    InsertTailList(&Devices[1].PowerIrpQueueList, &Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&Devices[1].Device.QueueLock, Old);
    Request(ACTION_DEVICE_POWER, 1);
    REST("power down");
    HOST_CHECK(NextPower);
    HOST_CHECK_MSG(NextPower->IoStatus.Status == STATUS_SUCCESS, "the next power request is never handled: events of the device %#x, queue %s",
                   (unsigned)Devices[1].Worker.EventsPending, IsListEmpty(&Devices[1].PowerIrpQueueList) ? "empty" : "not empty");
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD0);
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
        alarm(50);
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

/* A new disk stands in the list next to the one it replaces, which is not removed yet */
static VOID TestSwappedDisk(VOID)
{
    ULONG i;

    StartPort(DEPTH, 0);
    Channel.PdoList.Next = NULL;
    Devices[2].Device.AtaScsiAddress = AtaMarshallScsiAddress(PORT, 1, 0);
    AtaFdoDeviceListInsert(&Channel, &Devices[0], TRUE);
    AtaFdoDeviceListInsert(&Channel, &Devices[1], TRUE);
    Devices[1].RemovalPending = TRUE;
    AtaFdoDeviceListInsert(&Channel, &Devices[2], TRUE);
    for (i = 1; i <= 3; i++)
    {
        Request(ACTION_PORT_TIMING, DEVICES);
        REST("timings for the new device");
        HOST_CHECK_MSG(!(Devices[2].Device.QueueFlags & QUEUE_FLAG_FROZEN_PORT_BUSY), "round %u: the new disk stays frozen", i);
        HOST_CHECK_MSG(Devices[2].Common.RemoveLock.Common.IoCount == 1, "round %u: %d references on the new disk", i,
                       (int)Devices[2].Common.RemoveLock.Common.IoCount);
        HOST_CHECK(Devices[0].Common.RemoveLock.Common.IoCount == 1 && Devices[1].Common.RemoveLock.Common.IoCount == 1);
    }
    Log[0] = 0;
}

int main(void)
{
    RUN_CASE(TestScan);
    RUN_CASE(TestScanWhileCommandFails);
    RUN_CASE(TestScanWhileCommandTimesOut);
    RUN_CASE(TestScanWhileLinkChanges);
    RUN_CASE(TestError);
    RUN_CASE(TestQueuedError);
    RUN_CASE(TestTimeout);
    RUN_CASE(TestLinkChange);
    RUN_CASE(TestDeviceRemoved);
    RUN_CASE(TestDeviceGone);
    RUN_CASE(TestDevicePlugged);
    RUN_CASE(TestLinkChangeDuringScan);
    RUN_CASE(TestLinkChangeAfterReset);
    RUN_CASE(TestLinkChangeWhileResetEnds);
    RUN_CASE(TestTimingsAskedAgain);
    RUN_CASE(TestInternalError);
    RUN_CASE(TestLinkChangeMeetsCommand);
    RUN_CASE(TestInternalTimeout);
    RUN_CASE(TestInternalTime);
    RUN_CASE(TestInternalMeetsTimer);
    RUN_CASE(TestBadDevice);
    RUN_CASE(TestBadPort);
    RUN_CASE(TestPower);
    RUN_CASE(TestDeviceScan);
    RUN_CASE(TestNewDevice);
    RUN_CASE(TestResetOfOneDevice);
    RUN_CASE(TestNotification);
    RUN_CASE(TestManyCompletions);
    RUN_CASE(TestThawDuringRecovery);
    RUN_CASE(TestSimplexError);
    RUN_CASE(TestSimplexScan);
    RUN_CASE(TestExit);
    RUN_CASE(TestExitMeetsEvent);
    RUN_CASE(TestNoExtraRun);
    RUN_CASE(TestScanMeetsReset);
    RUN_CASE(TestScanMeetsTimings);
    RUN_CASE(TestCountIsReadLate);
    RUN_CASE(TestRemovedWhileDropped);
    RUN_CASE(TestRemovalWithActiveCommand);
    RUN_CASE(TestRemovalWithPausedCommand);
    RUN_CASE(TestRemovalWithFailedCommand);
    RUN_CASE(TestRemovalWithController);
    RUN_CASE(TestRemovalWaitsForController);
    RUN_CASE(TestRemovalWithPowerIrp);
    RUN_CASE(TestRemovalDuringReset);
    RUN_CASE(TestRemovalStartsNothing);
    RUN_CASE(TestRemovalAfterStop);
    RUN_CASE(TestRemovalAfterFailedStart);
    RUN_CASE(TestRemovalWithoutSurprise);
    RUN_CASE(TestRemovalInOrder);
    RUN_CASE(TestNextPowerRequest);
    RUN_CASE(TestSwappedDisk);
    return HOST_CHECK_DONE();
}
