/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power requests of a USB host controller and its root hub: suspend, resume, restart and the wait for a wake-up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define USE_REAL_CSQ
#include "usbport_fixture.h"
#include <stdlib.h>

/* The other processor cancels a request at the worst moment: its cancel routine waits for the lock that the driver holds */
static PIRP CancelledBetween;
static PDRIVER_CANCEL TakenRoutine;

static PDRIVER_CANCEL SetCancelRoutine(PIRP Irp, PDRIVER_CANCEL Routine)
{
    PDRIVER_CANCEL Last = IoSetCancelRoutine(Irp, Routine);

    if (Routine && Irp == CancelledBetween)
    {
        Irp->Cancel = TRUE;
        TakenRoutine = IoSetCancelRoutine(Irp, NULL);
    }
    return Last;
}

#define IoSetCancelRoutine SetCancelRoutine
#include "drivers/usb/usbport/waitwake.c"
#include "drivers/usb/usbport/power.c"
#undef IoSetCancelRoutine

#define UNCHANGED STATUS_NOT_SUPPORTED
#define MS 10000

typedef struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[3];
} POWER_IRP;

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static DEVICE_OBJECT Lower, LowerPdo;
static DRIVER_OBJECT LowerDriver;
static UCHAR CommonBuffer[128];
static POWER_IRP Request, Second, Idle, HcRequest;

/* The bus driver */
static NTSTATUS LowerStatus, SeenStatus;
static BOOLEAN LowerHolds;
static PIRP LowerIrp;

/* The miniport */
static MPSTATUS ResumeStatus, StartStatus;

/* The power manager */
static NTSTATUS AskStatus;
static ULONG Asked;
static PREQUEST_POWER_COMPLETE AskedRoutine;
static PVOID AskedContext;
static PIRP SystemWakeIrp, ToldIrp;
static VOID (*WakeWait)(VOID);
static ULONG StateChanges;

static BOOLEAN IsDone(POWER_IRP *Power)
{
    return Power->Irp.Type != IO_TYPE_IRP;
}

PIRP NTAPI IoCsqRemoveNextIrp(PIO_CSQ Csq, PVOID PeekContext)
{
    HOST_CHECK(Csq == &Extension->IdleIoCsq);
    return Extension->IdleLockCounter == 0 && !IsDone(&Idle) ? &Idle.Irp : NULL;
}

VOID NTAPI IoCsqInsertIrp(PIO_CSQ Csq, PIRP Irp, PIO_CSQ_IRP_CONTEXT Context)
{
}

VOID NTAPI KeFlushQueuedDpcs(VOID)
{
    CHECK_PASSIVE("KeFlushQueuedDpcs");
}

static VOID SetEvent(PRKEVENT Event)
{
    Event->Header.SignalState = 1;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;

    CHECK_PASSIVE("KeWaitForSingleObject");
    if (Event == &Extension->HcWakeDone && WakeWait)
        WakeWait();
    HOST_CHECK_MSG(Event->Header.SignalState == 1, "a wait that never ends");
    return STATUS_SUCCESS;
}

VOID NTAPI IoInvalidateDeviceState(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &LowerPdo && KeGetCurrentIrql() <= DISPATCH_LEVEL);
    StateChanges++;
}

BOOLEAN NTAPI PoGetSystemWake(PIRP Irp)
{
    HOST_CHECK(Irp == &HcRequest.Irp);
    return Irp == SystemWakeIrp;
}

VOID NTAPI PoSetSystemWake(PIRP Irp)
{
    HOST_CHECK(!ToldIrp && Irp->Type == IO_TYPE_IRP);
    ToldIrp = Irp;
}

static NTSTATUS NTAPI AskedEnded(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    POWER_STATE State;

    State.SystemState = PowerSystemSleeping3;
    AskedRoutine(&LowerPdo, IRP_MN_WAIT_WAKE, State, AskedContext, &Irp->IoStatus);
    return STATUS_CONTINUE_COMPLETION;
}

/* As the kernel does it, the request reaches the controller later */
NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Routine, PVOID Context,
                                 PIRP *Irp)
{
    HOST_CHECK(Device == &LowerPdo && Minor == IRP_MN_WAIT_WAKE && State.SystemState == PowerSystemSleeping3 && !HeldCount);
    Asked++;
    if (!NT_SUCCESS(AskStatus))
        return AskStatus;
    AskedRoutine = Routine;
    AskedContext = Context;
    IoInitializeIrp(&HcRequest.Irp, sizeof(HcRequest), 3);
    IoSetNextIrpStackLocation(&HcRequest.Irp);
    IoSetCompletionRoutine(&HcRequest.Irp, AskedEnded, NULL, TRUE, TRUE, TRUE);
    IoGetNextIrpStackLocation(&HcRequest.Irp)->MajorFunction = IRP_MJ_POWER;
    IoGetNextIrpStackLocation(&HcRequest.Irp)->MinorFunction = IRP_MN_WAIT_WAKE;
    *Irp = &HcRequest.Irp;
    return STATUS_PENDING;
}

static NTSTATUS Deliver(VOID)
{
    IoSetNextIrpStackLocation(&HcRequest.Irp);
    IoGetCurrentIrpStackLocation(&HcRequest.Irp)->DeviceObject = &Fdo;
    return USBPORT_FdoPower(&Fdo, &HcRequest.Irp);
}

static VOID EndLower(NTSTATUS Status)
{
    PIRP Irp = LowerIrp;

    LowerIrp = NULL;
    IoSetCancelRoutine(Irp, NULL);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static VOID NTAPI CancelLower(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(Device == &Lower && Irp == LowerIrp);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    EndLower(STATUS_CANCELLED);
}

static NTSTATUS NTAPI LowerPower(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    HOST_CHECK(Device == &Lower && !LowerIrp);
    if (Stack->MinorFunction == IRP_MN_SET_POWER)
        Record("lower%u ", (unsigned)Stack->Parameters.Power.State.DeviceState);
    else
        Record("lower ");
    SeenStatus = Irp->IoStatus.Status;
    if (LowerHolds)
    {
        IoMarkIrpPending(Irp);
        LowerIrp = Irp;
        return STATUS_PENDING;
    }
    Irp->IoStatus.Status = LowerStatus;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return LowerStatus;
}

static VOID NTAPI McSuspend(PVOID MiniPortExtension)
{
    ULONG Flags = USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_RH_SUSPENDED;

    CHECK_EXTENSION();
    CHECK_PASSIVE("SuspendController");
    HOST_CHECK_MSG(WaitedTime >= 10 * MS, "the bus is suspended after %u ms", (unsigned)(WaitedTime / MS));
    HOST_CHECK_MSG((Extension->TimerFlags & Flags) == Flags, "the timer looks at a controller that is being suspended");
    HOST_CHECK_MSG(Extension->PendingTransfersStopped, "a transfer can start while the controller is being suspended");
    HOST_CHECK(!(Extension->Flags & USBPORT_FLAG_HC_SUSPEND) && (Extension->MiniPortFlags & USBPORT_MPFLAG_SUSPENDED));
    WaitedTime = 0;
    Record("suspend ");
}

static MPSTATUS NTAPI McResume(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_PASSIVE("ResumeController");
    HOST_CHECK(Extension->Flags & USBPORT_FLAG_HC_SUSPEND);
    HOST_CHECK(!(Extension->TimerFlags & (USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_RH_SUSPENDED)));
    WaitedTime = 0;
    Record("resume ");
    return ResumeStatus;
}

static VOID NTAPI McStop(PVOID MiniPortExtension, BOOLEAN DisableInterrupts)
{
    CHECK_EXTENSION();
    CHECK_PASSIVE("StopController");
    HOST_CHECK(Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING && Extension->AsyncCallbacks.IsStopped);
    HOST_CHECK(Extension->TimerFlags & USBPORT_TMFLAG_HC_RESUME);
    memset(Controller.Miniport, 0xCC, sizeof(Controller.Miniport));
    Record("stop%u ", DisableInterrupts);
}

static MPSTATUS NTAPI McStart(PVOID MiniPortExtension, PUSBPORT_RESOURCES Resources)
{
    ULONG i, Used = 0;

    CHECK_EXTENSION();
    CHECK_PASSIVE("StartController");
    for (i = 0; i < 64; i++)
        Used += Controller.Miniport[i] != 0;
    HOST_CHECK_MSG(!Used && Controller.Miniport[64] == 0xCC, "the memory of the miniport was not cleared, or too much of it");
    for (i = 0; i < 100; i++)
        Used += CommonBuffer[i] != 0;
    HOST_CHECK_MSG(!Used && CommonBuffer[100] == 0xCC, "the common buffer was not cleared, or too much of it");
    HOST_CHECK(Resources == &Extension->UsbPortResources && Resources->IsChirpHandled);
    Record("start ");
    return StartStatus;
}

static VOID NTAPI McEnable(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("EnableInterrupts");
    HOST_CHECK(Extension->IsrDpcRundownState == 0);
    Record("on ");
}

static VOID NTAPI McDisable(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("DisableInterrupts");
    Record("off ");
}

static VOID Start(VOID)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &Interface.Packet;

    BlockCount = 0;
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    Packet->SuspendController = McSuspend;
    Packet->ResumeController = McResume;
    Packet->StopController = McStop;
    Packet->StartController = McStart;
    Packet->EnableInterrupts = McEnable;
    Packet->DisableInterrupts = McDisable;
    Packet->MiniPortExtensionSize = 64;
    Packet->MiniPortResourcesSize = 100;
    memset(CommonBuffer, 0xCC, sizeof(CommonBuffer));
    Extension->UsbPortResources.StartVA = (ULONG_PTR)CommonBuffer;
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->CommonExtension.LowerDevice = &Lower;
    Extension->CommonExtension.LowerPdoDevice = &LowerPdo;
    Extension->CommonExtension.DevicePowerState = PowerDeviceD0;
    Extension->Capabilities.SystemWake = PowerSystemSleeping3;
    Extension->Capabilities.DeviceWake = PowerDeviceD3;
    Extension->MiniPortFlags = USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    Extension->Flags |= USBPORT_FLAG_INTERRUPT_ENABLED;
    Extension->IdleLockCounter = -1;
    RootHub.CommonExtension.SelfDevice = &RootHubPdo;
    RootHub.CommonExtension.DevicePowerState = PowerDeviceD0;
    RootHub.FdoDevice = &Fdo;
    KeInitializeDpc(&Extension->IsrDpc, USBPORT_IsrDpc, &Fdo);
    KeInitializeDpc(&Extension->HcWakeDpc, USBPORT_HcWakeDpc, &Fdo);
    KeInitializeEvent(&Extension->HcWakeDone, NotificationEvent, FALSE);
    KeInitializeEvent(&Extension->IsrDpcRundownEvent, NotificationEvent, FALSE);
    EventHook = SetEvent;
    Extension->IsrDpcRundownState = USBPORT_ISR_DPC_RUNDOWN_STOPPING;
    USBPORT_StartIsrDpcRundown(Extension);
    USBPORT_InitializeAsyncCallbacks(Extension);
    USBPORT_AllowAsyncCallbacks(Extension);

    LowerDriver.MajorFunction[IRP_MJ_POWER] = LowerPower;
    Lower.DriverObject = &LowerDriver;
    LowerStatus = STATUS_SUCCESS;
    LowerHolds = FALSE;
    LowerIrp = NULL;
    ResumeStatus = StartStatus = MP_STATUS_SUCCESS;
    AskStatus = STATUS_SUCCESS;
    Asked = 0;
    SystemWakeIrp = ToldIrp = NULL;
    WakeWait = NULL;
    CancelledBetween = NULL;
    WaitedTime = 0;
    IoInitializeIrp(&HcRequest.Irp, sizeof(HcRequest), 3);
}

static NTSTATUS SendAs(PDEVICE_OBJECT Device, POWER_IRP *Power, UCHAR Minor, POWER_STATE_TYPE Type, ULONG State, POWER_ACTION Action,
                       BOOLEAN Cancel)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoInitializeIrp(&Power->Irp, sizeof(*Power), 3);
    IoSetNextIrpStackLocation(&Power->Irp);
    Stack = IoGetCurrentIrpStackLocation(&Power->Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = Device;
    if (Minor != IRP_MN_WAIT_WAKE)
    {
        Stack->Parameters.Power.Type = Type;
        Stack->Parameters.Power.State.DeviceState = State;
        Stack->Parameters.Power.ShutdownType = Action;
    }
    Power->Irp.Cancel = Cancel;
    Power->Irp.IoStatus.Status = UNCHANGED;
    Power->Irp.IoStatus.Information = Device == &Fdo ? 0 : 0x55;
    Status = Device == &Fdo ? USBPORT_FdoPower(Device, &Power->Irp) : USBPORT_PdoPower(Device, &Power->Irp);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    if (Status == STATUS_PENDING)
        HOST_CHECK_MSG(IsDone(Power) || (Stack->Control & SL_PENDING_RETURNED) || (Device == &Fdo && !(Stack - 1)->CompletionRoutine),
                       "a request is pending and not marked so");
    else
        HOST_CHECK_MSG(IsDone(Power) && Power->Irp.IoStatus.Status == Status && !Power->Irp.IoStatus.Information,
                       "0x%x was returned, and the request %s with 0x%x", (unsigned)Status, IsDone(Power) ? "ended" : "goes on",
                       (unsigned)Power->Irp.IoStatus.Status);
    return Status;
}

static NTSTATUS SetDevice(PDEVICE_OBJECT Device, DEVICE_POWER_STATE State)
{
    return SendAs(Device, &Request, IRP_MN_SET_POWER, DevicePowerState, State, PowerActionNone, FALSE);
}

static NTSTATUS WaitWake(POWER_IRP *Power)
{
    return SendAs(&RootHubPdo, Power, IRP_MN_WAIT_WAKE, 0, 0, 0, FALSE);
}

static VOID WaitForIdle(VOID)
{
    IoInitializeIrp(&Idle.Irp, sizeof(Idle), 1);
    IoSetNextIrpStackLocation(&Idle.Irp);
    Extension->IdleLockCounter = 0;
}

static VOID CheckResumed(PCSTR Name)
{
    HOST_CHECK_MSG(!(Extension->Flags & USBPORT_FLAG_HC_SUSPEND) && !(Extension->MiniPortFlags & USBPORT_MPFLAG_SUSPENDED) &&
                   !(Extension->TimerFlags & (USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_HC_RESUME | USBPORT_TMFLAG_RH_SUSPENDED)) &&
                   !Extension->PendingTransfersStopped && !Extension->UsbPortResources.IsChirpHandled,
                   "%s: flags %x, miniport %x, timer %x after the resume", Name, (unsigned)Extension->Flags,
                   (unsigned)Extension->MiniPortFlags, (unsigned)Extension->TimerFlags);
}

static VOID CheckSuspended(PCSTR Name)
{
    HOST_CHECK_MSG((Extension->Flags & USBPORT_FLAG_HC_SUSPEND) && (Extension->TimerFlags & USBPORT_TMFLAG_HC_SUSPENDED) &&
                   (Extension->TimerFlags & USBPORT_TMFLAG_RH_SUSPENDED) && !Extension->PendingTransfersStopped,
                   "%s: flags %x, timer %x after the suspend", Name, (unsigned)Extension->Flags, (unsigned)Extension->TimerFlags);
}

/* Every device state at the root hub, with a running and a suspended controller, with and without the hibernation file on it */
static VOID TestRootHubStates(VOID)
{
    ULONG State, IsSuspended, Path, Action;
    DEVICE_POWER_STATE Expected;
    NTSTATUS Status, Want;
    CHAR Name[80];

    for (State = PowerDeviceUnspecified; State <= PowerDeviceMaximum + 1; State++)
    {
        for (IsSuspended = 0; IsSuspended < 2; IsSuspended++)
        {
            for (Path = 0; Path < 2; Path++)
            {
                for (Action = PowerActionNone; Action <= PowerActionWarmEject; Action++)
                {
                    BOOLEAN IsLow = State >= PowerDeviceD1 && State <= PowerDeviceD3, IsKept = IsLow && Path && Action == PowerActionHibernate;

                    Start();
                    if (IsSuspended)
                        SetDevice(&RootHubPdo, PowerDeviceD2);
                    Expected = RootHub.CommonExtension.DevicePowerState;
                    Extension->HibernationPathCount = Path;
                    Calls[0] = 0;
                    snprintf(Name, sizeof(Name), "D%d, %s, path %u, action %u", (int)State - 1, IsSuspended ? "suspended" : "running",
                             (unsigned)Path, (unsigned)Action);

                    Status = SendAs(&RootHubPdo, &Request, IRP_MN_SET_POWER, DevicePowerState, State, Action, FALSE);
                    Want = State == PowerDeviceUnspecified ? UNCHANGED : State >= PowerDeviceMaximum ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
                    HOST_CHECK_MSG(Status == Want, "%s: 0x%x, not 0x%x", Name, (unsigned)Status, (unsigned)Want);
                    if (State == PowerDeviceD0 || (IsLow && !IsKept))
                        Expected = State;
                    HOST_CHECK_MSG(RootHub.CommonExtension.DevicePowerState == Expected, "%s: the root hub is in D%d", Name,
                                   RootHub.CommonExtension.DevicePowerState - 1);
                    CHECK_CALLS(State == PowerDeviceD0 && IsSuspended ? "resume " : IsLow && !IsKept && !IsSuspended ? "suspend " : "", Name);
                    if (State == PowerDeviceD0)
                        CheckResumed(Name);
                    else if (IsSuspended || (IsLow && !IsKept))
                        CheckSuspended(Name);
                    if (IsLow && !IsKept)
                        HOST_CHECK(Extension->TimerFlags & USBPORT_TMFLAG_WAKE);
                }
            }
        }
    }
}

/* What is neither a device state nor a wait */
static VOID TestRootHubOthers(VOID)
{
    ULONG State, Before;

    for (State = PowerSystemUnspecified; State <= PowerSystemMaximum; State++)
    {
        for (Before = 0; Before < 2; Before++)
        {
            Start();
            Extension->TimerFlags = Before ? USBPORT_TMFLAG_WAKE | USBPORT_TMFLAG_TIMER_QUEUED : USBPORT_TMFLAG_TIMER_QUEUED;
            HOST_CHECK(SendAs(&RootHubPdo, &Request, IRP_MN_SET_POWER, SystemPowerState, State, PowerActionSleep, FALSE) == STATUS_SUCCESS);
            HOST_CHECK_MSG(Extension->TimerFlags == ((State == PowerSystemWorking ? USBPORT_TMFLAG_WAKE : 0) | USBPORT_TMFLAG_TIMER_QUEUED),
                           "timer flags %x in the system state %u", (unsigned)Extension->TimerFlags, (unsigned)State);
            CHECK_CALLS("", "a system state");
        }
    }

    Start();
    HOST_CHECK(SendAs(&RootHubPdo, &Request, IRP_MN_QUERY_POWER, DevicePowerState, PowerDeviceD3, PowerActionSleep, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(SendAs(&RootHubPdo, &Request, IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemHibernate, 0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(SendAs(&RootHubPdo, &Request, IRP_MN_POWER_SEQUENCE, 0, 0, 0, FALSE) == UNCHANGED);
    HOST_CHECK(SendAs(&RootHubPdo, &Request, 0x20, 0, 0, 0, FALSE) == UNCHANGED);
    HOST_CHECK(SendAs(&RootHubPdo, &Request, IRP_MN_SET_POWER, DevicePowerState + 1, PowerDeviceD3, 0, FALSE) == UNCHANGED);
    CHECK_CALLS("", "other requests");
    HOST_CHECK(RootHub.CommonExtension.DevicePowerState == PowerDeviceD0 && !Extension->TimerFlags);
}

/* The root hub wakes up: whoever waits for that hears of it */
static VOID TestRootHubWakes(VOID)
{
    Start();
    HOST_CHECK(WaitWake(&Second) == STATUS_PENDING);
    WaitForIdle();
    HOST_CHECK(SetDevice(&RootHubPdo, PowerDeviceD3) == STATUS_SUCCESS && !IsDone(&Second) && !IsDone(&Idle));
    CheckSuspended("a root hub that waits");
    HOST_CHECK(SetDevice(&RootHubPdo, PowerDeviceD0) == STATUS_SUCCESS);
    HOST_CHECK(IsDone(&Second) && Second.Irp.IoStatus.Status == STATUS_SUCCESS && !Second.Irp.IoStatus.Information);
    HOST_CHECK(IsDone(&Idle) && Idle.Irp.IoStatus.Status == STATUS_CANCELLED && Extension->IdleLockCounter == -1);
    HOST_CHECK_MSG(WaitedTime >= 100 * MS, "the devices get %u ms to recover", (unsigned)(WaitedTime / MS));
}

static VOID CheckFlagStays(VOID)
{
    HOST_CHECK_MSG(Extension->Flags & USBPORT_FLAG_HC_SUSPEND, "transfers can start before the devices have recovered");
}

/* A controller that has lost its power is started anew, and its endpoints are gone */
static VOID TestRestart(VOID)
{
    static USBPORT_DEVICE_HANDLE Device;
    static USBPORT_PIPE_HANDLE Pipe;
    PUSBPORT_ENDPOINT Endpoint;
    ULONG IsStarted;

    for (IsStarted = 0; IsStarted < 2; IsStarted++)
    {
        Start();
        InitDevice(&Device, UsbFullSpeed, 1);
        InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 64, 0);
        Endpoint = OpenEndpointOf(&Device, &Pipe);
        SetDevice(&RootHubPdo, PowerDeviceD3);
        HOST_CHECK(!(Endpoint->Flags & ENDPOINT_FLAG_NUKE));
        Calls[0] = 0;
        ResumeStatus = MP_STATUS_HW_ERROR;
        StartStatus = IsStarted ? MP_STATUS_SUCCESS : MP_STATUS_HW_ERROR;
        WaitHook = CheckFlagStays;
        StateChanges = 0;
        HOST_CHECK(SetDevice(&RootHubPdo, PowerDeviceD0) == STATUS_SUCCESS);
        CHECK_CALLS(IsStarted ? "resume off stop1 start on " : "resume off stop1 start ", "a restart");
        HOST_CHECK_MSG(StateChanges == !IsStarted, "the PnP manager hears %u times of a controller that %s", (unsigned)StateChanges,
                       IsStarted ? "runs" : "does not run");
        HOST_CHECK_MSG(!!(Extension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED) == IsStarted, "interrupts of a controller that %s",
                       IsStarted ? "runs are off" : "does not run are on");
        HOST_CHECK(Extension->IsrDpcRundownState == (IsStarted ? 0 : USBPORT_ISR_DPC_RUNDOWN_STOPPING) && !Extension->AsyncCallbacks.IsStopped);
        HOST_CHECK((Endpoint->Flags & ENDPOINT_FLAG_NUKE) && WaitedTime >= 100 * MS);
        CheckResumed("a restart");
    }
}

/* A controller without interrupts has no miniport that could be told */
static VOID TestNoInterrupts(VOID)
{
    Start();
    Extension->MiniPortFlags = 0;
    HOST_CHECK(SetDevice(&RootHubPdo, PowerDeviceD3) == STATUS_SUCCESS);
    CheckSuspended("no interrupts");
    HOST_CHECK(SetDevice(&RootHubPdo, PowerDeviceD0) == STATUS_SUCCESS);
    CheckResumed("no interrupts");
    CHECK_CALLS("", "no interrupts");
}

/* Every system state at the controller, which passes the request on */
static VOID TestControllerSystemStates(VOID)
{
    BOOLEAN IsLow;
    ULONG State, Path;
    CHAR Expected[40];

    for (State = PowerSystemUnspecified; State <= PowerSystemMaximum; State++)
    {
        for (Path = 0; Path < 2; Path++)
        {
            Start();
            Extension->HibernationPathCount = Path;
            IsLow = State > PowerSystemWorking && State < PowerSystemMaximum && !(State == PowerSystemHibernate && Path);
            SendAs(&Fdo, &Request, IRP_MN_SET_POWER, SystemPowerState, State, PowerActionSleep, FALSE);
            snprintf(Expected, sizeof(Expected), "%slower%u ", IsLow ? "suspend " : "", (unsigned)State);
            CHECK_CALLS(Expected, "a system state");
            HOST_CHECK(IsDone(&Request) && SeenStatus == STATUS_SUCCESS && Request.Irp.IoStatus.Status == STATUS_SUCCESS);
            HOST_CHECK(Extension->CommonExtension.DevicePowerState == PowerDeviceD0);
            if (IsLow)
                CheckSuspended("a system state");
        }
    }

    Start();
    SendAs(&Fdo, &Request, IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemSleeping3, PowerActionSleep, FALSE);
    HOST_CHECK(IsDone(&Request) && SeenStatus == STATUS_SUCCESS);
    SendAs(&Fdo, &Request, IRP_MN_POWER_SEQUENCE, 0, 0, 0, FALSE);
    HOST_CHECK(IsDone(&Request) && SeenStatus == UNCHANGED);
    CHECK_CALLS("lower lower ", "requests that change nothing");
}

/* D1 to D3: the controller is suspended while it still has power */
static VOID TestControllerOff(VOID)
{
    CHAR Expected[40];
    ULONG State, Kept;

    for (State = PowerDeviceD1; State <= PowerDeviceD3; State++)
    {
        for (Kept = 0; Kept < 2; Kept++)
        {
            Start();
            Extension->HibernationPathCount = Kept;
            SendAs(&Fdo, &Request, IRP_MN_SET_POWER, DevicePowerState, State, PowerActionHibernate, FALSE);
            HOST_CHECK(IsDone(&Request) && Request.Irp.IoStatus.Status == STATUS_SUCCESS);
            snprintf(Expected, sizeof(Expected), "%slower%u ", Kept ? "" : "suspend ", (unsigned)State);
            CHECK_CALLS(Expected, "a controller that is switched off");
            if (!Kept)
                HOST_CHECK(Extension->CommonExtension.DevicePowerState == State);
        }
    }
}

/* D0: the bus driver comes first, and the resume runs where it can wait */
static VOID TestControllerOn(VOID)
{
    KIRQL OldIrql;
    ULONG Holds;

    for (Holds = 0; Holds < 2; Holds++)
    {
        Start();
        SetDevice(&RootHubPdo, PowerDeviceD3);
        SetDevice(&Fdo, PowerDeviceD3);
        CHECK_CALLS("suspend lower4 ", "off");
        WaitForIdle();
        HOST_CHECK(WaitWake(&Second) == STATUS_PENDING);

        LowerHolds = Holds;
        HOST_CHECK_MSG(SetDevice(&Fdo, PowerDeviceD0) == STATUS_PENDING, "the controller was used before the bus driver had switched it on");
        if (Holds)
        {
            CHECK_CALLS("lower1 ", "a bus driver that needs time");
            HOST_CHECK(Extension->CommonExtension.DevicePowerState == PowerDeviceD3 && !HostQueuedWorkItems());
            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            if (LowerIrp)
                EndLower(STATUS_SUCCESS);
            KeLowerIrql(OldIrql);
        }
        CHECK_CALLS(Holds ? "" : "lower1 ", "before the resume");
        HOST_CHECK(!IsDone(&Request) && !IsDone(&Second));
        HOST_CHECK(HostRunWorkItems() == 1 && !PoolBlocks);
        CHECK_CALLS("resume ", "on");
        CheckResumed("on");
        HOST_CHECK(IsDone(&Request) && Request.Irp.IoStatus.Status == STATUS_SUCCESS);
        HOST_CHECK(Extension->CommonExtension.DevicePowerState == PowerDeviceD0);
        HOST_CHECK(IsDone(&Second) && Second.Irp.IoStatus.Status == STATUS_SUCCESS && IsDone(&Idle));
        HOST_CHECK(RootHub.CommonExtension.DevicePowerState == PowerDeviceD3);
        HOST_CHECK(SetDevice(&RootHubPdo, PowerDeviceD0) == STATUS_SUCCESS && RootHub.CommonExtension.DevicePowerState == PowerDeviceD0);
        CHECK_CALLS("", "the root hub follows");
    }
}

/* The controller stays off, so does its root hub */
static VOID TestControllerStaysOff(VOID)
{
    static const NTSTATUS Failures[] = { STATUS_DEVICE_POWER_FAILURE, STATUS_INSUFFICIENT_RESOURCES };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Failures); i++)
    {
        Start();
        SetDevice(&RootHubPdo, PowerDeviceD3);
        SetDevice(&Fdo, PowerDeviceD3);
        HOST_CHECK(WaitWake(&Second) == STATUS_PENDING);
        Calls[0] = 0;
        LowerStatus = i == 0 ? Failures[i] : STATUS_SUCCESS;
        HostPoolFailAfter = i == 1 ? 0 : -1;
        HOST_CHECK(SetDevice(&Fdo, PowerDeviceD0) == STATUS_PENDING);
        HostPoolFailAfter = -1;
        HOST_CHECK(!HostRunWorkItems() && IsDone(&Request) && Request.Irp.IoStatus.Status == Failures[i]);
        CHECK_CALLS("lower1 ", "a controller without power");
        CheckSuspended("a controller without power");
        HOST_CHECK(Extension->CommonExtension.DevicePowerState == PowerDeviceD3);
        HOST_CHECK(IsDone(&Second) && Second.Irp.IoStatus.Status == Failures[i]);
        HOST_CHECK_MSG(SetDevice(&RootHubPdo, PowerDeviceD0) == Failures[i], "a root hub without power answers 0x%x",
                       (unsigned)Request.Irp.IoStatus.Status);
        HOST_CHECK(RootHub.CommonExtension.DevicePowerState == PowerDeviceD3);
        CHECK_CALLS("", "a root hub without power");

        LowerStatus = STATUS_SUCCESS;
        HOST_CHECK(SetDevice(&Fdo, PowerDeviceD0) == STATUS_PENDING && HostRunWorkItems() == 1);
        HOST_CHECK(SetDevice(&RootHubPdo, PowerDeviceD0) == STATUS_SUCCESS && RootHub.CommonExtension.DevicePowerState == PowerDeviceD0);
        CHECK_CALLS("lower1 resume ", "the next try");
    }
}

/* One request waits at the root hub until it ends, is cancelled, or the root hub is back in D0 */
static VOID TestWaitWake(VOID)
{
    Start();
    Extension->Capabilities.SystemWake = PowerSystemUnspecified;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && !IsDone(&Request) && !Asked);
    HOST_CHECK_MSG(WaitWake(&Second) == STATUS_DEVICE_BUSY, "a second request gave 0x%x", (unsigned)Second.Irp.IoStatus.Status);
    USBPORT_CompletePdoWaitWake(&Fdo);
    HOST_CHECK(IsDone(&Request) && Request.Irp.IoStatus.Status == STATUS_SUCCESS && !Request.Irp.IoStatus.Information && !ToldIrp);
    USBPORT_CompletePdoWaitWake(&Fdo);

    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING);
    HOST_CHECK(IoCancelIrp(&Request.Irp) && IsDone(&Request) && Request.Irp.IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(!Request.Irp.IoStatus.Information && !RootHub.WakeIrp);

    HOST_CHECK(SendAs(&RootHubPdo, &Request, IRP_MN_WAIT_WAKE, 0, 0, 0, TRUE) == STATUS_CANCELLED && !RootHub.WakeIrp);

    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING);
    USBPORT_HcQueueWakeDpc(&Fdo);
    HOST_CHECK(!IsDone(&Request) && Extension->HcWakeDpc.DpcData);
    HostRunDpc(&Extension->HcWakeDpc);
    HOST_CHECK(IsDone(&Request) && Request.Irp.IoStatus.Status == STATUS_SUCCESS);

    Extension->Flags &= ~USBPORT_FLAG_HC_STARTED;
    HOST_CHECK(WaitWake(&Request) == STATUS_NOT_SUPPORTED && !RootHub.WakeIrp);
}

static VOID FinishCancel(PKSPIN_LOCK Lock)
{
    PDRIVER_CANCEL Routine = TakenRoutine;
    KIRQL OldIrql;

    if (Lock != &Extension->PowerWakeSpinLock || !Routine)
        return;
    TakenRoutine = NULL;
    IoAcquireCancelSpinLock(&OldIrql);
    CancelledBetween->CancelIrql = OldIrql;
    Routine(&RootHubPdo, CancelledBetween);
}

/* The request is cancelled just after it got its cancel routine */
static VOID TestCancelRace(VOID)
{
    Start();
    Extension->Capabilities.SystemWake = PowerSystemUnspecified;
    ReleaseHook = FinishCancel;
    CancelledBetween = &Request.Irp;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING);
    HOST_CHECK(IsDone(&Request) && Request.Irp.IoStatus.Status == STATUS_CANCELLED && !RootHub.WakeIrp);
}

static VOID TestCancelRaceBusy(VOID)
{
    Start();
    Extension->Capabilities.SystemWake = PowerSystemUnspecified;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING);
    ReleaseHook = FinishCancel;
    CancelledBetween = &Second.Irp;
    HOST_CHECK(WaitWake(&Second) == STATUS_DEVICE_BUSY && !IsDone(&Request) && RootHub.WakeIrp == &Request.Irp);
}

/* The interrupt that ends the suspend can come when the root hub has gone */
static VOID TestNoRootHub(VOID)
{
    Start();
    Extension->RootHubPdo = NULL;
    Extension->RootHubPdoExtension = NULL;
    USBPORT_CompletePdoWaitWake(&Fdo);
    USBPORT_HcQueueWakeDpc(&Fdo);
    HostRunDpc(&Extension->HcWakeDpc);
}

/* The controller asks its bus driver for the wake-up on behalf of the root hub */
static VOID TestControllerWakes(VOID)
{
    static const struct
    {
        NTSTATUS Status;
        BOOLEAN IsSystemWake, IsTold;
    } Cases[] = {
        { STATUS_SUCCESS, TRUE, TRUE },
        { STATUS_SUCCESS, FALSE, FALSE },
        { STATUS_UNSUCCESSFUL, TRUE, FALSE },
        { STATUS_SUCCESS, FALSE, FALSE },
    };
    ULONG i;

    Start();
    LowerHolds = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        ToldIrp = NULL;
        HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == i + 1 && !IsDone(&Request));
        HOST_CHECK(Deliver() == STATUS_PENDING && LowerIrp == &HcRequest.Irp);
        CHECK_CALLS("lower ", "the request of the controller");
        SystemWakeIrp = Cases[i].IsSystemWake ? &HcRequest.Irp : NULL;
        EndLower(Cases[i].Status);
        HOST_CHECK(IsDone(&HcRequest) && IsDone(&Request) && Request.Irp.IoStatus.Status == Cases[i].Status);
        HOST_CHECK_MSG(ToldIrp == (Cases[i].IsTold ? &Request.Irp : NULL), "case %u: the root hub's request is %s the one that woke up the system",
                       (unsigned)i, ToldIrp ? "marked as" : "not marked as");
    }

    /* The mark of a request that nobody waited for any more does not go to the next one */
    ToldIrp = NULL;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Deliver() == STATUS_PENDING);
    HOST_CHECK(IoCancelIrp(&Request.Irp) && IsDone(&Request) && !IsDone(&HcRequest));
    SystemWakeIrp = &HcRequest.Irp;
    EndLower(STATUS_SUCCESS);
    SystemWakeIrp = NULL;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == i + 2);
    USBPORT_CompletePdoWaitWake(&Fdo);
    HOST_CHECK(IsDone(&Request) && !ToldIrp);

    /* It is asked only once, and not when it cannot wake up the system */
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == i + 2);
    Start();
    AskStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == 1 && IsDone(&Request) && Request.Irp.IoStatus.Status == AskStatus);
    AskStatus = STATUS_SUCCESS;
    Extension->Capabilities.DeviceWake = PowerDeviceUnspecified;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == 1 && !IsDone(&Request));
}

static VOID DeliverLate(VOID)
{
    HOST_CHECK(Deliver() == STATUS_CANCELLED && IsDone(&HcRequest));
}

static VOID EndLate(VOID)
{
    HOST_CHECK(LowerIrp && !IsDone(&HcRequest));
    EndLower(STATUS_CANCELLED);
}

/* The controller goes: its request has ended when USBPORT_DisarmHcWake returns */
static VOID TestDisarm(VOID)
{
    Start();
    USBPORT_DisarmHcWake(&Fdo);

    LowerHolds = TRUE;
    WakeWait = DeliverLate;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == 1);
    USBPORT_DisarmHcWake(&Fdo);
    HOST_CHECK(IsDone(&HcRequest) && !IsDone(&Request) && !LowerIrp);
    USBPORT_CompletePdoWaitWake(&Fdo);

    WakeWait = NULL;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == 2 && Deliver() == STATUS_PENDING);
    IoSetCancelRoutine(LowerIrp, CancelLower);
    USBPORT_DisarmHcWake(&Fdo);
    HOST_CHECK(IsDone(&HcRequest) && !IsDone(&Request));
    USBPORT_CompletePdoWaitWake(&Fdo);

    WakeWait = EndLate;
    HOST_CHECK(WaitWake(&Request) == STATUS_PENDING && Asked == 3 && Deliver() == STATUS_PENDING);
    USBPORT_DisarmHcWake(&Fdo);
    HOST_CHECK(IsDone(&HcRequest) && !IsDone(&Request));

    /* Somebody else's request is only passed on */
    Start();
    LowerHolds = TRUE;
    HOST_CHECK(SendAs(&Fdo, &Second, IRP_MN_WAIT_WAKE, 0, 0, 0, FALSE) == STATUS_PENDING && LowerIrp == &Second.Irp);
    EndLower(STATUS_SUCCESS);
    HOST_CHECK(IsDone(&Second) && !Extension->HcWakeState);
}

static VOID TestCapabilities(VOID)
{
    PDEVICE_CAPABILITIES Hc = &Extension->Capabilities, Hub = &RootHub.Capabilities;
    ULONG State, Wake;

    for (Wake = PowerSystemUnspecified; Wake <= PowerSystemHibernate; Wake++)
    {
        Start();
        memset(Hc, 0xFF, sizeof(*Hc));
        Hc->Size = sizeof(*Hc);
        Hc->Version = 1;
        Hc->SystemWake = Wake;
        Hc->DeviceWake = PowerDeviceD3;
        Hc->UINumber = 7;
        Hc->Address = 0x1D0007;
        Hc->D3Latency = 1234;
        Hc->SilentInstall = 0;
        for (State = 0; State < PowerSystemMaximum; State++)
            Hc->DeviceState[State] = State <= PowerSystemWorking ? State : PowerDeviceD2;
        USBPORT_AdjustDeviceCapabilities(&Fdo, &RootHubPdo);

        HOST_CHECK(Hub->Size == sizeof(*Hub) && Hub->Version == 1 && Hub->D3Latency == 1234 && !Hub->SilentInstall && Hub->SurpriseRemovalOK);
        HOST_CHECK(!Hub->Address && !Hub->Removable && !Hub->UniqueID);
        HOST_CHECK_MSG(Hub->UINumber == 7, "the root hub has the number %u, its controller 7", (unsigned)Hub->UINumber);
        HOST_CHECK(!Hub->DeviceD1 && Hub->DeviceD2 && Hub->WakeFromD0 && !Hub->WakeFromD1 && Hub->WakeFromD2 && !Hub->WakeFromD3);
        HOST_CHECK(Hub->DeviceWake == PowerDeviceD2 && Hub->SystemWake == (Wake ? Wake : PowerSystemWorking));
        HOST_CHECK(Hub->DeviceState[PowerSystemWorking] == PowerDeviceD0 && Hub->DeviceState[PowerSystemShutdown] == PowerDeviceD2);
        for (State = PowerSystemSleeping1; State <= PowerSystemHibernate; State++)
            HOST_CHECK(Hub->DeviceState[State] == PowerDeviceD3);
    }
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) = { TestRootHubStates, TestRootHubOthers, TestRootHubWakes, TestRestart, TestNoInterrupts,
                                           TestControllerSystemStates, TestControllerOff, TestControllerOn, TestControllerStaysOff,
                                           TestWaitWake, TestCancelRace, TestCancelRaceBusy, TestNoRootHub, TestControllerWakes, TestDisarm,
                                           TestCapabilities };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
