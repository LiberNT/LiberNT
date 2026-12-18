/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An SD controller whose context cannot be restored stays closed until PnP starts it again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/sdport/sdport.c"
#include "drivers/storage/port/sdport/command.c"
#include <hostrt.h>
#include <pthread.h>

#define TEST_VECTOR 33

static DRIVER_OBJECT SdDriver, BusDriver;
static DEVICE_OBJECT Pdo;
static PDEVICE_OBJECT Fdo;
static PSDPORT_FDO_EXTENSION Extension;
static PKSERVICE_ROUTINE Service;
static PVOID ServiceContext;
static NTSTATUS LowerStatus, RestoreStatus, IssueStatus, SenderStatus, InitializeStatus, ConnectStatus, SlotStatus;
static ULONG Issued, Restores, Saves, Interrupts, MiniportCalls, Invalidations, Completions, RequestsCompleted;
static BOOLEAN PublishedAtCompletion;
static pthread_mutex_t BatonLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t BatonPassed = PTHREAD_COND_INITIALIZER;
static int Baton;
static BOOLEAN SenderRunning;
static __thread int Self;

/* Runs the other thread until it hands the baton back */
static VOID Switch(VOID)
{
    pthread_mutex_lock(&BatonLock);
    Baton = !Self;
    pthread_cond_broadcast(&BatonPassed);
    while (Baton != Self)
        pthread_cond_wait(&BatonPassed, &BatonLock);
    pthread_mutex_unlock(&BatonLock);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Header->SignalState <= 0 && Self)
        Switch();
    if (Header->SignalState <= 0)
        return STATUS_TIMEOUT;
    if (Header->Type != NotificationEvent)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

VOID NTAPI ExInitializeRundownProtection(PEX_RUNDOWN_REF RunRef) { RunRef->Count = 0; }

VOID NTAPI ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF RunRef)
{
    RunRef->Count |= 1;
    if (RunRef->Count != 1 && SenderRunning)
        Switch();
    HOST_CHECK_MSG(RunRef->Count == 1, "the miniport is still in use: %u", (unsigned)(RunRef->Count >> 1));
    RunRef->Count = 1;
}

VOID NTAPI IoInvalidateDeviceState(PDEVICE_OBJECT PhysicalDeviceObject)
{
    HOST_CHECK(PhysicalDeviceObject == &Pdo);
    Invalidations++;
}

NTSTATUS NTAPI IoConnectInterrupt(PKINTERRUPT *InterruptObject, PKSERVICE_ROUTINE ServiceRoutine, PVOID Context, PKSPIN_LOCK SpinLock,
                                  ULONG Vector, KIRQL Irql, KIRQL SynchronizeIrql, KINTERRUPT_MODE Mode, BOOLEAN ShareVector,
                                  KAFFINITY ProcessorEnableMask, BOOLEAN FloatingSave)
{
    static UCHAR Object;

    if (!NT_SUCCESS(ConnectStatus))
        return ConnectStatus;
    *InterruptObject = (PKINTERRUPT)&Object;
    Service = ServiceRoutine;
    ServiceContext = Context;
    return STATUS_SUCCESS;
}

VOID NTAPI IoDisconnectInterrupt(PKINTERRUPT InterruptObject) { Service = NULL; }
PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Length, MEMORY_CACHING_TYPE Type) { return malloc(Length); }
VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Length) { free(Address); }
VOID SdPortFreeAdmaDescriptors(PSDPORT_SLOT_EXTENSION Slot) { }
NTSTATUS SdPortInitializeCard(PSDPORT_FDO_EXTENSION FdoExtension, PSDPORT_SLOT_EXTENSION Slot) { return STATUS_SUCCESS; }

static NTSTATUS Initialize(PVOID Context, PHYSICAL_ADDRESS PhysicalBase, PVOID VirtualBase, ULONG Length, BOOLEAN CrashdumpMode)
{
    return InitializeStatus;
}

static NTSTATUS GetSlotCount(PVOID Context, PUCHAR SlotCount)
{
    *SlotCount = 1;
    return SlotStatus;
}

static NTSTATUS SaveContext(PVOID Context)
{
    Saves++;
    return STATUS_SUCCESS;
}

static NTSTATUS RestoreContext(PVOID Context)
{
    Restores++;
    return RestoreStatus;
}

static NTSTATUS IssueBusOperation(PVOID Context, PVOID Operation)
{
    MiniportCalls++;
    return STATUS_SUCCESS;
}

static BOOLEAN GetCardDetectState(PVOID Context)
{
    MiniportCalls++;
    return TRUE;
}

static NTSTATUS IssueRequest(PVOID Context, PVOID Request)
{
    MiniportCalls++;
    Issued++;
    return IssueStatus;
}

static BOOLEAN Interrupt(PVOID Context, PULONG Events, PULONG Errors, PBOOLEAN CardChange, PBOOLEAN SdioInterrupt, PBOOLEAN Tuning)
{
    MiniportCalls++;
    Interrupts++;
    *Events = SDHCI_INT_CMD_COMPLETE;
    return TRUE;
}

static NTSTATUS NTAPI BusDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    NTSTATUS Status = IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_POWER ? LowerStatus : Irp->IoStatus.Status;

    if (Status == STATUS_NOT_SUPPORTED)
        Status = STATUS_SUCCESS;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static BOOLEAN IsFailed(VOID);

static NTSTATUS NTAPI Completed(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    Completions++;
    if (Context)
        PublishedAtCompletion = Invalidations == 1 && IsFailed();
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static PIRP NewIrp(UCHAR MajorFunction, UCHAR MinorFunction)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack;

    IoSetCompletionRoutine(Irp, Completed, MajorFunction == IRP_MJ_POWER ? &Pdo : NULL, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = MajorFunction;
    Stack->MinorFunction = MinorFunction;
    Stack->DeviceObject = Fdo;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    return Irp;
}

static BOOLEAN IsFailed(VOID)
{
    PIRP Irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_PNP_DEVICE_STATE);
    BOOLEAN Failed;

    Irp->IoStatus.Information = PNP_DEVICE_NOT_DISABLEABLE;
    SdPortDispatchPnp(Fdo, Irp);
    Failed = (Irp->IoStatus.Information & PNP_DEVICE_FAILED) != 0;
    HOST_CHECK_MSG((Irp->IoStatus.Information & ~(ULONG_PTR)PNP_DEVICE_FAILED) == PNP_DEVICE_NOT_DISABLEABLE,
                   "the query changed another flag: 0x%x", (unsigned)Irp->IoStatus.Information);
    free(Irp);
    return Failed;
}

static NTSTATUS SetPower(DEVICE_POWER_STATE State)
{
    PIRP Irp = NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State.DeviceState = State;
    Completions = Invalidations = Saves = Restores = 0;
    PublishedAtCompletion = FALSE;
    Status = SdPortDispatchPower(Fdo, Irp);
    HOST_CHECK(Status == Irp->IoStatus.Status);
    free(Irp);
    return Status;
}

static NTSTATUS StartController(VOID)
{
    static struct { CM_RESOURCE_LIST List; CM_PARTIAL_RESOURCE_DESCRIPTOR Second; } Resources;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = Resources.List.List[0].PartialResourceList.PartialDescriptors;
    PIRP Irp = NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Resources.List.Count = 1;
    Resources.List.List[0].PartialResourceList.Count = 2;
    Descriptor[0].Type = CmResourceTypeMemory;
    Descriptor[0].u.Memory.Length = 0x100;
    Descriptor[1].Type = CmResourceTypeInterrupt;
    Descriptor[1].u.Interrupt.Vector = TEST_VECTOR;
    Descriptor[1].u.Interrupt.Level = 9;
    Stack->Parameters.StartDevice.AllocatedResources = &Resources.List;
    Stack->Parameters.StartDevice.AllocatedResourcesTranslated = &Resources.List;
    Status = SdPortDispatchPnp(Fdo, Irp);
    free(Irp);
    return Status;
}

static VOID NewController(VOID)
{
    memset(&Pdo, 0, sizeof(Pdo));
    Pdo.DriverObject = &BusDriver;
    Pdo.StackSize = 1;
    BusDriver.MajorFunction[IRP_MJ_POWER] = BusDriver.MajorFunction[IRP_MJ_PNP] = BusDispatch;
    SdPortMiniportInitData.Initialize = Initialize;
    SdPortMiniportInitData.GetSlotCount = GetSlotCount;
    SdPortMiniportInitData.Interrupt = Interrupt;
    SdPortMiniportInitData.IssueRequest = IssueRequest;
    SdPortMiniportInitData.IssueBusOperation = IssueBusOperation;
    SdPortMiniportInitData.GetCardDetectState = GetCardDetectState;
    SdPortMiniportInitData.SaveContext = SaveContext;
    SdPortMiniportInitData.RestoreContext = RestoreContext;
    SdPortMiniportInitData.PrivateExtensionSize = 16;
    LowerStatus = RestoreStatus = IssueStatus = InitializeStatus = ConnectStatus = SlotStatus = STATUS_SUCCESS;
    Issued = RequestsCompleted = 0;
    HOST_CHECK(SdPortAddDevice(&SdDriver, &Pdo) == STATUS_SUCCESS);
    Fdo = Pdo.AttachedDevice;
    Extension = Fdo->DeviceExtension;
    HOST_CHECK(StartController() == STATUS_SUCCESS);
    HOST_CHECK(Extension->DeviceState == SdPortDeviceStateStarted && !IsFailed());
}

static VOID RequestCompleted(PSDPORT_FDO_EXTENSION FdoExtension, PSDPORT_REQUEST Request, PVOID Context)
{
    RequestsCompleted++;
    *(NTSTATUS *)Context = Request->Status;
}

static BOOLEAN InterruptFires(VOID)
{
    KIRQL OldIrql;
    BOOLEAN Handled;

    if (!Service)
        return FALSE;
    KeRaiseIrql(9, &OldIrql);
    Handled = Service((PKINTERRUPT)&Service, ServiceContext);
    KeLowerIrql(DISPATCH_LEVEL);
    SdPortInterruptDpc(&Extension->InterruptDpc, Extension, NULL, NULL);
    KeLowerIrql(OldIrql);
    return Handled;
}

/* What a controller in use does, when it works and when it has failed */
static VOID CheckUse(const char *Name, BOOLEAN Works)
{
    static SDPORT_REQUEST Queued[16];
    static NTSTATUS Results[16];
    static ULONG Uses;
    PNTSTATUS Result = &Results[Uses];
    SDPORT_REQUEST Request;
    NTSTATUS Status;
    BOOLEAN Handled;

    MiniportCalls = Interrupts = RequestsCompleted = 0;
    *Result = STATUS_PENDING;
    SdPortBuildCommand(&Queued[Uses], 13, 0, SDRT_1, SDTT_CMD_ONLY, SDTD_UNSPECIFIED);
    Status = SdPortQueueRequest(Extension, 0, &Queued[Uses++], RequestCompleted, Result);
    HOST_CHECK_MSG(Status == (Works ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY), "%s: queueing gave 0x%08x", Name, (unsigned)Status);
    Handled = InterruptFires();
    HOST_CHECK_MSG(Handled == Works && Interrupts == (Works ? 1 : 0), "%s: interrupt taken %d", Name, Handled);
    HOST_CHECK_MSG(RequestsCompleted == 1 && *Result == (Works ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY),
                   "%s: completed %u times with 0x%08x", Name, (unsigned)RequestsCompleted, (unsigned)*Result);
    if (Works)
        return;

    SdPortBuildCommand(&Request, 13, 0, SDRT_1, SDTT_CMD_ONLY, SDTD_UNSPECIFIED);
    Status = SdPortSendCommand(Extension, &Extension->Slots[0], &Request);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY, "%s: a command gave 0x%08x", Name, (unsigned)Status);
    IoAcquireRemoveLock(&Extension->RemoveLock, Extension->CardChangeWorkItem);
    SdPortCardChangeWorker(Fdo, Extension);
    HOST_CHECK_MSG(!MiniportCalls, "%s: %u calls reached the miniport", Name, (unsigned)MiniportCalls);
}

static VOID *Sender(void *Context)
{
    SDPORT_REQUEST Request;

    Self = 1;
    pthread_mutex_lock(&BatonLock);
    while (Baton != Self)
        pthread_cond_wait(&BatonPassed, &BatonLock);
    pthread_mutex_unlock(&BatonLock);

    SdPortBuildCommand(&Request, 13, 0, SDRT_1, SDTT_CMD_ONLY, SDTD_UNSPECIFIED);
    SenderStatus = SdPortSendCommand(Extension, &Extension->Slots[0], &Request);

    pthread_mutex_lock(&BatonLock);
    SenderRunning = FALSE;
    Baton = 0;
    pthread_cond_broadcast(&BatonPassed);
    pthread_mutex_unlock(&BatonLock);
    return NULL;
}

/* The restart of a failed controller fails as well; a later one works */
static VOID TestFailedRestart(const char *Name, PNTSTATUS Stage)
{
    PIRP Irp;

    NewController();
    SetPower(PowerDeviceD3);
    RestoreStatus = STATUS_UNSUCCESSFUL;
    SetPower(PowerDeviceD0);
    RestoreStatus = STATUS_SUCCESS;
    Irp = NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE);
    HOST_CHECK(SdPortDispatchPnp(Fdo, Irp) == STATUS_SUCCESS);
    free(Irp);
    HOST_CHECK_MSG(IsFailed(), "%s: stopping the controller lost the failure", Name);

    *Stage = STATUS_DEVICE_HARDWARE_ERROR;
    HOST_CHECK(StartController() == STATUS_DEVICE_HARDWARE_ERROR);
    HOST_CHECK_MSG(IsFailed(), "%s: a failed restart lost the failure", Name);
    CheckUse(Name, FALSE);

    *Stage = STATUS_SUCCESS;
    HOST_CHECK(StartController() == STATUS_SUCCESS && !IsFailed());
    CheckUse(Name, TRUE);
}

/* A command waits for its interrupt when the power-up fails */
static VOID TestWaitingCommand(VOID)
{
    pthread_t Thread;

    NewController();
    SetPower(PowerDeviceD3);
    SenderRunning = TRUE;
    SenderStatus = STATUS_PENDING;
    pthread_create(&Thread, NULL, Sender, NULL);
    Switch();
    HOST_CHECK(SenderRunning && Issued == 1);
    MiniportCalls = 0;
    RestoreStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!SenderRunning && SenderStatus == STATUS_DEVICE_NOT_READY, "waiting command: still waits %d, status 0x%08x",
                   SenderRunning, (unsigned)SenderStatus);
    while (SenderRunning)
        Switch();
    pthread_join(Thread, NULL);
    HOST_CHECK_MSG(!MiniportCalls, "waiting command: %u calls reached the failed miniport", (unsigned)MiniportCalls);
}

int main(void)
{
    static SDPORT_REQUEST Requests[3];
    static NTSTATUS Results[3] = { STATUS_PENDING, STATUS_PENDING, STATUS_PENDING };
    NTSTATUS Status;
    PIRP Irp;
    ULONG i;

    NewController();
    CheckUse("started", TRUE);
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS && Saves == 1 && !Restores);
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS && Restores == 1 && !Invalidations && !IsFailed());
    CheckUse("restored", TRUE);

    SetPower(PowerDeviceD3);
    LowerStatus = STATUS_NO_SUCH_DEVICE;
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_NO_SUCH_DEVICE && !Restores && !Invalidations && !IsFailed());
    LowerStatus = STATUS_SUCCESS;
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS && Restores == 1);

    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
    {
        SdPortBuildCommand(&Requests[i], 13, 0, SDRT_1, SDTT_CMD_ONLY, SDTD_UNSPECIFIED);
        SdPortQueueRequest(Extension, 0, &Requests[i], RequestCompleted, &Results[i]);
    }
    RequestsCompleted = MiniportCalls = 0;
    RestoreStatus = STATUS_UNSUCCESSFUL;
    Status = SetPower(PowerDeviceD0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Invalidations == 1, "the power request gave 0x%08x, PnP was told %u times",
                   (unsigned)Status, (unsigned)Invalidations);
    HOST_CHECK_MSG(PublishedAtCompletion, "the power request completed before PnP could see the failure");
    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
        HOST_CHECK_MSG(Results[i] == STATUS_DEVICE_NOT_READY, "request %u: 0x%08x", (unsigned)i, (unsigned)Results[i]);
    HOST_CHECK_MSG(RequestsCompleted == RTL_NUMBER_OF(Requests) && !MiniportCalls, "%u requests completed, %u miniport calls",
                   (unsigned)RequestsCompleted, (unsigned)MiniportCalls);
    CheckUse("failed", FALSE);

    RestoreStatus = STATUS_SUCCESS;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS && SetPower(PowerDeviceD0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Restores && IsFailed(), "another power cycle: restored %u times, failed %d", (unsigned)Restores, IsFailed());
    CheckUse("failed, after another power cycle", FALSE);

    Irp = NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE);
    HOST_CHECK(SdPortDispatchPnp(Fdo, Irp) == STATUS_SUCCESS);
    free(Irp);
    HOST_CHECK(StartController() == STATUS_SUCCESS);
    HOST_CHECK_MSG(!IsFailed(), "a restarted controller still counts as failed");
    CheckUse("restarted", TRUE);
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS && Saves == 1);
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS && Restores == 1 && !IsFailed());

    TestFailedRestart("the miniport cannot be initialized", &InitializeStatus);
    TestFailedRestart("the interrupt cannot be connected", &ConnectStatus);
    TestFailedRestart("the slots cannot be set up", &SlotStatus);
    TestWaitingCommand();
    return HOST_CHECK_DONE();
}
