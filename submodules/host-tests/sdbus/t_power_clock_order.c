/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SD bus driver powers the bus before it enables the SD clock, sets the controller up again after a system sleep before it runs the requests that waited,
 *              keeps a late interrupt off the next transfer and blames no command for the one before it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <ntifs.h>
#include <libernt/drivers/sd/sdhci.h>
#include <setjmp.h>
#include <string.h>
#include <ucontext.h>
#include <hostrt.h>

/* Register model: the controller ignores the SD clock enable while the bus has no power, and forgets everything without power of its own */
static ULONG RegisterFile[0x80];
#define Registers ((PUCHAR)RegisterFile)
static BOOLEAN ControllerPowered, StableNever, ResetSticks;
static ULONG Events, PowerWrittenAt, ClockWrittenAt, DeadAccesses;

/* Commands and transfers: what the card answers, and an interrupt routine that another processor runs at the same time */
static BOOLEAN CommandsRun, TransferRuns, InterruptLate, InterruptHolds;
static ULONG CardAnswer, IssuedAddress[4], IssuedCount;
static ucontext_t RequestSide, InterruptSide;
static VOID InterruptGoesOn(VOID);

static ULONG ModelOffset(volatile VOID *Address, ULONG Size)
{
    ULONG_PTR Offset = (ULONG_PTR)Address - (ULONG_PTR)Registers;

    if (Offset + Size > sizeof(RegisterFile))
        HostFail("register access outside the controller");
    if (!ControllerPowered)
        DeadAccesses++;
    return (ULONG)Offset;
}

static ULONG ModelRead(volatile VOID *Address, ULONG Size)
{
    ULONG Register = ModelOffset(Address, Size);
    ULONG Value = 0;

    if (!ControllerPowered)
        return 0xFFFFFFFF >> (32 - Size * 8);
    RtlCopyMemory(&Value, &Registers[Register], Size);
    if (CommandsRun && Register == SDHCI_SDMA_ADDRESS && InterruptHolds)
        swapcontext(&InterruptSide, &RequestSide);
    return Value;
}

static VOID ModelWrite(volatile VOID *Address, ULONG Value, ULONG Size)
{
    ULONG Register = ModelOffset(Address, Size);

    if (!ControllerPowered)
        return;
    if (CommandsRun && Register == SDHCI_INT_STATUS)
        Value = RegisterFile[SDHCI_INT_STATUS / 4] & ~Value;
    if (CommandsRun && Register == SDHCI_TRANSFER_MODE && Size == 4)
    {
        InterruptGoesOn();
        if (IssuedCount < RTL_NUMBER_OF(IssuedAddress))
            IssuedAddress[IssuedCount++] = RegisterFile[SDHCI_SDMA_ADDRESS / 4];
        RegisterFile[SDHCI_RESPONSE0 / 4] = CardAnswer;
        RegisterFile[SDHCI_INT_STATUS / 4] |= SDHCI_INT_CMD_COMPLETE;
        TransferRuns = TRUE;
    }
    if (Register == SDHCI_POWER_CONTROL)
        PowerWrittenAt = ++Events;
    if (Register == SDHCI_SOFTWARE_RESET && !ResetSticks)
    {
        RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
        Value = 0;
    }
    if (Register == SDHCI_CLOCK_CONTROL)
    {
        if (!(Registers[SDHCI_POWER_CONTROL] & SDHCI_PC_BUS_POWER_ON))
            Value &= ~(ULONG)SDHCI_CLK_SD_CLK_ENABLE;
        if ((Value & SDHCI_CLK_INT_CLK_ENABLE) && !StableNever)
            Value |= SDHCI_CLK_INT_CLK_STABLE;
        if (!ClockWrittenAt)
            ClockWrittenAt = ++Events;
    }
    RtlCopyMemory(&Registers[Register], &Value, Size);
}

#undef READ_REGISTER_UCHAR
#undef READ_REGISTER_USHORT
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_UCHAR
#undef WRITE_REGISTER_USHORT
#undef WRITE_REGISTER_ULONG
#define READ_REGISTER_UCHAR(Address) ((UCHAR)ModelRead(Address, 1))
#define READ_REGISTER_USHORT(Address) ((USHORT)ModelRead(Address, 2))
#define READ_REGISTER_ULONG(Address) ModelRead(Address, 4)
#define WRITE_REGISTER_UCHAR(Address, Value) ModelWrite(Address, Value, 1)
#define WRITE_REGISTER_USHORT(Address, Value) ModelWrite(Address, Value, 2)
#define WRITE_REGISTER_ULONG(Address, Value) ModelWrite(Address, Value, 4)

#include <drivers/bus/sd/sdbus.h>

static USHORT ClockNow(VOID) { return *(PUSHORT)&Registers[SDHCI_CLOCK_CONTROL]; }
static ULONG SignalsNow(VOID) { return *(PULONG)&Registers[SDHCI_INT_SIGNAL_ENABLE]; }

#define NDEBUG
#include <debug.h>
#include "sdbus_power_clock_code.h"
#include "sdbus_interrupt_code.h"
/* Bits 23, 22 and 19 of the card status, as the answer to CMD3 holds them */
#define SD_R6_COM_CRC_ERROR 0x00008000
#define SD_R6_ILLEGAL_CMD   0x00004000
#define SD_R6_ERROR         0x00002000
#include "sdbus_response_code.h"
#include "sdbus_sdio_response_code.h"
#include <sdk/lib/drivers/csq/csq.c>
#include <drivers/bus/sd/request.c>
#include <drivers/bus/sd/pdo.c>
#include <drivers/bus/sd/power.c>

static DEVICE_OBJECT FdoDevice, ChildDevice, LowerDevice;
static DRIVER_OBJECT FdoDriver, LowerDriver;
static FDO_EXTENSION Fdo;
static PDO_EXTENSION Child;
static KEVENT WorkerThreadObject;

/* What happened, in order */
enum { EvLowerSystem = 1, EvLowerD3, EvLowerD0, EvCard, EvRequest, EvSystemDone };
static UCHAR Trace[64];
static ULONG TraceCount;

static VOID Note(UCHAR Event)
{
    if (TraceCount < sizeof(Trace))
        Trace[TraceCount++] = Event;
}

static BOOLEAN Traced(const UCHAR *Expected, ULONG Count)
{
    ULONG i;

    if (TraceCount == Count && !memcmp(Trace, Expected, Count))
        return TRUE;
    printf("trace:");
    for (i = 0; i < TraceCount; i++)
        printf(" %u", Trace[i]);
    printf("\n");
    return FALSE;
}
#define TRACED(...) Traced((const UCHAR[]){ __VA_ARGS__ }, sizeof((const UCHAR[]){ __VA_ARGS__ }))

/* The card: it needs the controller's clock, and has to be identified again once it lost its power */
static BOOLEAN CardKnown, CardSwapped;
static ULONG Executed, Identified;
static VOID (*DuringRequest)(VOID);

NTSTATUS SdBusEnumerateCard(PFDO_EXTENSION FdoExtension, PPDO_EXTENSION PdoExtension, BOOLEAN ForceNoUhs)
{
    UNREFERENCED_PARAMETER(FdoExtension);
    UNREFERENCED_PARAMETER(ForceNoUhs);
    Identified++;
    if (!ControllerPowered || !(ClockNow() & SDHCI_CLK_SD_CLK_ENABLE))
        return STATUS_IO_TIMEOUT;
    Note(EvCard);
    if (CardSwapped)
        PdoExtension->Cid.ManufacturerId ^= 0xFF;
    CardKnown = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI RunRequest(PVOID Context, PVOID Request)
{
    VOID (*Hook)(VOID) = DuringRequest;

    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Request);
    DuringRequest = NULL;
    if (Hook)
        Hook();
    Note(EvRequest);
    Executed++;
    if (!ControllerPowered || !CardKnown || !(ClockNow() & SDHCI_CLK_SD_CLK_ENABLE))
        return STATUS_IO_TIMEOUT;
    return STATUS_SUCCESS;
}

NTSTATUS SdBusSetTransferClock(PFDO_EXTENSION FdoExtension, PPDO_EXTENSION PdoExtension) { UNREFERENCED_PARAMETER(FdoExtension); UNREFERENCED_PARAMETER(PdoExtension); return STATUS_SUCCESS; }
NTSTATUS SdBusSetSdioFunctionEnabled(PPDO_EXTENSION PdoExtension, BOOLEAN Enable) { UNREFERENCED_PARAMETER(PdoExtension); UNREFERENCED_PARAMETER(Enable); return STATUS_SUCCESS; }
NTSTATUS SdBusEnumerateInsertedCard(PFDO_EXTENSION FdoExtension, BOOLEAN Notify, BOOLEAN Hotplug) { UNREFERENCED_PARAMETER(FdoExtension); UNREFERENCED_PARAMETER(Notify); UNREFERENCED_PARAMETER(Hotplug); return STATUS_SUCCESS; }
VOID SdBusHardwareInitializeController(PFDO_EXTENSION FdoExtension) { UNREFERENCED_PARAMETER(FdoExtension); }
VOID SdBusProcessPendingSdioEnables(PFDO_EXTENSION FdoExtension) { UNREFERENCED_PARAMETER(FdoExtension); }
VOID SdBusRefreshCardInterrupt(PFDO_EXTENSION FdoExtension) { UNREFERENCED_PARAMETER(FdoExtension); }
VOID SdBusDeleteMissingInternalSdioHosts(PFDO_EXTENSION FdoExtension) { UNREFERENCED_PARAMETER(FdoExtension); }
VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type) { UNREFERENCED_PARAMETER(DeviceObject); UNREFERENCED_PARAMETER(Type); }

/* The worker thread runs until it would wait */
static jmp_buf WorkerStops;
static BOOLEAN InWorker, WorkerEnded, ThreadStarted;
static PIRP LowerPending;

static VOID CompleteLower(VOID)
{
    PIRP Irp = LowerPending;

    LowerPending = NULL;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static VOID RunWorker(VOID)
{
    KIRQL OldIrql = KeGetCurrentIrql();

    if (!ThreadStarted || WorkerEnded || InWorker)
        return;
    HostIrql = PASSIVE_LEVEL;
    InWorker = TRUE;
    if (!setjmp(WorkerStops))
        SdBusRequestWorker(&Fdo);
    InWorker = FALSE;
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HostIrql = OldIrql;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKEVENT Event = Object;

    UNREFERENCED_PARAMETER(WaitReason);
    UNREFERENCED_PARAMETER(WaitMode);
    UNREFERENCED_PARAMETER(Alertable);
    HOST_CHECK(KeGetCurrentIrql() < DISPATCH_LEVEL || (Timeout && !Timeout->QuadPart));
    if (Object == &WorkerThreadObject)
    {
        RunWorker();
        HOST_CHECK(WorkerEnded);
        return STATUS_SUCCESS;
    }
    if (!KeReadStateEvent(Event) && LowerPending)
        CompleteLower();
    if (!KeReadStateEvent(Event))
    {
        if (Timeout)
            return STATUS_TIMEOUT;
        if (InWorker && Event == &Fdo.RequestArrived)
            longjmp(WorkerStops, 1);
        HostFail("a wait would never end");
    }
    if (Event->Header.Type == SynchronizationEvent)
        KeClearEvent(Event);
    return STATUS_SUCCESS;
}

NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    UNREFERENCED_PARAMETER(WaitMode);
    UNREFERENCED_PARAMETER(Alertable);
    HOST_CHECK(KeGetCurrentIrql() < DISPATCH_LEVEL);
    HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)-Interval->QuadPart);
    return STATUS_SUCCESS;
}

NTSTATUS PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes, HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(ObjectAttributes);
    UNREFERENCED_PARAMETER(ProcessHandle);
    UNREFERENCED_PARAMETER(ClientId);
    HOST_CHECK(StartRoutine == SdBusRequestWorker && StartContext == &Fdo);
    ThreadStarted = TRUE;
    WorkerEnded = FALSE;
    *ThreadHandle = (HANDLE)(ULONG_PTR)4;
    return STATUS_SUCCESS;
}

NTSTATUS PsTerminateSystemThread(NTSTATUS ExitStatus)
{
    UNREFERENCED_PARAMETER(ExitStatus);
    WorkerEnded = TRUE;
    longjmp(WorkerStops, 1);
}

NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType, KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(ObjectType);
    UNREFERENCED_PARAMETER(AccessMode);
    UNREFERENCED_PARAMETER(HandleInformation);
    *Object = &WorkerThreadObject;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { UNREFERENCED_PARAMETER(Handle); return STATUS_SUCCESS; }
LONG_PTR ObfDereferenceObject(PVOID Object) { UNREFERENCED_PARAMETER(Object); return 1; }
LONG_PTR ObfReferenceObject(PVOID Object) { UNREFERENCED_PARAMETER(Object); return 1; }

/* The power manager: it answers a request for device power later, and a driver of the paging path at DISPATCH_LEVEL */
static struct { BOOLEAN Used; DEVICE_POWER_STATE State; PREQUEST_POWER_COMPLETE Done; PVOID Context; } Asked;
static ULONG AskedD0, AskedD3, Attempts;
static NTSTATUS AskStatus, LowerSystemStatus, LowerDeviceStatus;
static BOOLEAN LowerPends;

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState, PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    HOST_CHECK(MinorFunction == IRP_MN_SET_POWER);
    HOST_CHECK(!Asked.Used);
    Attempts++;
    if (!NT_SUCCESS(AskStatus))
        return AskStatus;
    if (PowerState.DeviceState == PowerDeviceD0)
        AskedD0++;
    else if (PowerState.DeviceState == PowerDeviceD3)
        AskedD3++;
    else
        HostFail("D%d requested", PowerState.DeviceState - PowerDeviceD0);
    Asked.Used = TRUE;
    Asked.State = PowerState.DeviceState;
    Asked.Done = CompletionFunction;
    Asked.Context = Context;
    return STATUS_PENDING;
}

static NTSTATUS NTAPI DeviceIrpDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PREQUEST_POWER_COMPLETE Done = Asked.Done;
    POWER_STATE State = { .DeviceState = Asked.State };
    IO_STATUS_BLOCK Iosb = Irp->IoStatus;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Context);
    Asked.Used = FALSE;
    if (Done)
        Done(&FdoDevice, IRP_MN_SET_POWER, State, Asked.Context, &Iosb);
    free(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static BOOLEAN SystemDone;
static NTSTATUS SystemStatus;
static NTSTATUS NTAPI SystemIrpDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Context);
    Note(EvSystemDone);
    SystemDone = TRUE;
    SystemStatus = Irp->IoStatus.Status;
    free(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static VOID SendPower(POWER_STATE_TYPE Type, POWER_STATE State, PIO_COMPLETION_ROUTINE Done)
{
    PIRP Irp = HostAllocateIrp(4);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = Type;
    Stack->Parameters.Power.State = State;
    IoSetCompletionRoutine(Irp, Done, NULL, TRUE, TRUE, TRUE);
    PoCallDriver(&FdoDevice, Irp);
}

static VOID DeliverAsked(VOID)
{
    POWER_STATE State = { .DeviceState = Asked.State };
    KIRQL OldIrql = KeGetCurrentIrql();

    if (FdoDevice.Flags & DO_POWER_PAGABLE)
        HostIrql = PASSIVE_LEVEL;
    else
        HostIrql = DISPATCH_LEVEL;
    SendPower(DevicePowerState, State, DeviceIrpDone);
    HostIrql = OldIrql;
}

static VOID Settle(VOID)
{
    BOOLEAN Delivered = FALSE;

    for (;;)
    {
        if (Asked.Used && !Delivered)
        {
            Delivered = TRUE;
            DeliverAsked();
        }
        RunWorker();
        if (!Asked.Used)
            break;
        HOST_CHECK(!Delivered);
        if (Delivered)
            break;
    }
}

static VOID SendSystem(SYSTEM_POWER_STATE System)
{
    POWER_STATE State = { .SystemState = System };

    Attempts = 0;
    SystemDone = FALSE;
    SystemStatus = STATUS_PENDING;
    SendPower(SystemPowerState, State, SystemIrpDone);
}

static NTSTATUS NTAPI FdoPower(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return SdBusFdoPower(DeviceObject, Irp); }

static ULONG SignalsAtPowerDown;
static NTSTATUS NTAPI LowerPower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    if (Stack->Parameters.Power.Type == SystemPowerState)
    {
        Note(EvLowerSystem);
        Irp->IoStatus.Status = LowerSystemStatus;
    }
    else if (!NT_SUCCESS(LowerDeviceStatus))
    {
        Irp->IoStatus.Status = LowerDeviceStatus;
    }
    else if (Stack->Parameters.Power.State.DeviceState == PowerDeviceD0)
    {
        Note(EvLowerD0);
        ControllerPowered = TRUE;
    }
    else
    {
        Note(EvLowerD3);
        SignalsAtPowerDown = SignalsNow();
        RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
        ControllerPowered = CardKnown = FALSE;
    }

    if (LowerPends)
    {
        IoMarkIrpPending(Irp);
        LowerPending = Irp;
        return STATUS_PENDING;
    }
    PoStartNextPowerIrp(Irp);
    {
        NTSTATUS Status = Irp->IoStatus.Status;

        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
}

/* What sleep does to the hardware whatever the driver did */
static VOID HardwareSleeps(VOID)
{
    RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
    ControllerPowered = CardKnown = FALSE;
}

typedef struct { SDBUS_REQUEST_PACKET Packet; PIRP Irp; BOOLEAN Done; NTSTATUS Status; } REQUEST;
static NTSTATUS NTAPI RequestDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    REQUEST *Request = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    HOST_CHECK(!Request->Done);
    Request->Done = TRUE;
    Request->Status = Irp->IoStatus.Status;
    free(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static VOID Submit(REQUEST *Request)
{
    PIO_STACK_LOCATION Stack;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Packet.RequestFunction = SDRF_DEVICE_COMMAND;
    Request->Irp = HostAllocateIrp(2);
    Stack = IoGetNextIrpStackLocation(Request->Irp);
    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_SD_SUBMIT_REQUEST;
    Stack->Parameters.Others.Argument1 = &Request->Packet;
    IoSetCompletionRoutine(Request->Irp, RequestDone, Request, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Request->Irp);
    IoGetCurrentIrpStackLocation(Request->Irp)->DeviceObject = &ChildDevice;
    SdBusPdoInternalDeviceControl(&ChildDevice, Request->Irp);
}

static VOID Start(VOID)
{
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(&Child, sizeof(Child));
    RtlZeroMemory(&FdoDevice, sizeof(FdoDevice));
    RtlZeroMemory(&ChildDevice, sizeof(ChildDevice));
    RtlZeroMemory(&Asked, sizeof(Asked));
    RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
    ControllerPowered = CardKnown = TRUE;
    StableNever = ResetSticks = CardSwapped = LowerPends = FALSE;
    TraceCount = Executed = Identified = DeadAccesses = AskedD0 = AskedD3 = 0;
    AskStatus = LowerSystemStatus = LowerDeviceStatus = STATUS_SUCCESS;
    LowerPending = NULL;
    DuringRequest = NULL;
    SignalsAtPowerDown = MAXULONG;

    FdoDriver.MajorFunction[IRP_MJ_POWER] = FdoPower;
    LowerDriver.MajorFunction[IRP_MJ_POWER] = LowerPower;
    FdoDevice.DriverObject = &FdoDriver;
    FdoDevice.DeviceExtension = &Fdo;
    FdoDevice.StackSize = 3;
    ChildDevice.DriverObject = &FdoDriver;
    ChildDevice.DeviceExtension = &Child;
    LowerDevice.DriverObject = &LowerDriver;
    LowerDevice.StackSize = 2;

    Fdo.Common.Self = &FdoDevice;
    Fdo.Common.IsFdo = TRUE;
    Fdo.Common.DeviceState = SdBusDeviceStateStarted;
    Fdo.Common.DevicePowerState = PowerDeviceD0;
    Fdo.RegisterBase = Registers;
    Fdo.LowerDevice = Fdo.PhysicalDevice = &LowerDevice;
    Fdo.HostType = SdBusHostSdhci;
    Fdo.NonRemovable = TRUE;
    Fdo.RegistersMapped = TRUE;
    Fdo.HostCapabilities = SDHCI_CAP_VOLTAGE_180;
    Fdo.MaxClockFrequency = 200000;
    Fdo.UseMiniportDispatch = TRUE;
    Fdo.MiniportIssueRequest = RunRequest;
    InitializeListHead(&Fdo.ChildPdoList);
    KeInitializeSpinLock(&Fdo.Lock);
    KeInitializeEvent(&Fdo.CommandEvent, SynchronizationEvent, FALSE);
    ExInitializeFastMutex(&Fdo.CommandMutex);
    IoInitializeRemoveLock(&Fdo.RemoveLock, TAG_SDBUS, 0, 0);

    Child.Common.Self = &ChildDevice;
    Child.Common.DeviceState = SdBusDeviceStateStarted;
    Child.FdoExtension = &Fdo;
    Child.Present = Child.Started = TRUE;
    Child.CardType = SdCardTypeEmmc;
    IoInitializeRemoveLock(&Child.RemoveLock, TAG_SDBUS, 0, 0);
    InsertTailList(&Fdo.ChildPdoList, &Child.ListEntry);

    HOST_CHECK(NT_SUCCESS(SdBusPowerUpBus(&Fdo, Fdo.HostCapabilities)));
    *(PULONG)&Registers[SDHCI_INT_SIGNAL_ENABLE] = SDHCI_INT_CMD_COMPLETE;
    HOST_CHECK(NT_SUCCESS(SdBusInitializeRequestQueue(&Fdo)));
    HOST_CHECK(ThreadStarted);
}

static VOID TearDown(VOID)
{
    SdBusTearDownRequestQueue(&Fdo);
    HOST_CHECK(WorkerEnded);
    HOST_CHECK(IsListEmpty(&Fdo.RequestQueue));
}

static VOID SleepAndWake(SYSTEM_POWER_STATE System)
{
    REQUEST Before, Held[2], After;

    Submit(&Before);
    Settle();
    HOST_CHECK(Before.Done && Before.Status == STATUS_SUCCESS);
    TraceCount = 0;

    SendSystem(System);
    Settle();
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
    HOST_CHECK(TRACED(EvLowerSystem, EvLowerD3, EvSystemDone));
    HOST_CHECK(SignalsAtPowerDown == 0);
    HardwareSleeps();
    TraceCount = DeadAccesses = 0;

    /* Nothing touches the registers now: not another device's interrupt on the same line, not a signal update, not a direct user */
    HOST_CHECK(!SdBusInterruptService(NULL, &Fdo));
    SdBusUpdateInterruptSignalEnable(&Fdo, SDHCI_INT_CARD_INSERTION, 0);
    HOST_CHECK(SdBusAcquireRequestAdmission(&Fdo) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(DeadAccesses == 0);

    /* A request that comes before the controller is back waits for it */
    Submit(&Held[0]);
    Submit(&Held[1]);
    Settle();
    HOST_CHECK(!Held[0].Done && !Held[1].Done);
    HOST_CHECK(DeadAccesses == 0);
    HOST_CHECK(TraceCount == 0);

    SendSystem(PowerSystemWorking);
    ControllerPowered = TRUE;
    Settle();
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
    HOST_CHECK(TRACED(EvLowerSystem, EvLowerD0, EvCard, EvSystemDone, EvRequest, EvRequest));
    HOST_CHECK(Held[0].Done && Held[0].Status == STATUS_SUCCESS);
    HOST_CHECK(Held[1].Done && Held[1].Status == STATUS_SUCCESS);
    HOST_CHECK((SignalsNow() & SDHCI_INT_CMD_COMPLETE) != 0);
    HOST_CHECK(Child.Present);

    Submit(&After);
    Settle();
    HOST_CHECK(After.Done && After.Status == STATUS_SUCCESS);
    HOST_CHECK(DeadAccesses == 0);
    HOST_CHECK(NT_SUCCESS(SdBusAcquireRequestAdmission(&Fdo)));
    SdBusReleaseRequestAdmission(&Fdo);
    HOST_CHECK(Fdo.OutstandingRequestCount == 0);
}

static VOID PowerDownNow(VOID)
{
    SendSystem(PowerSystemSleeping3);
    if (Asked.Used)
        DeliverAsked();
    /* The request that runs keeps its controller */
    HOST_CHECK(ControllerPowered);
    HOST_CHECK(!SystemDone);
}

static VOID TestStartOrder(VOID)
{
    NTSTATUS Status;

    /* A host with 3.3 V and a 100 MHz base clock: the clock enable has to stick */
    RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    ControllerPowered = TRUE;
    Fdo.RegisterBase = Registers;
    Fdo.MaxClockFrequency = 100000;
    Status = SdBusPowerUpBus(&Fdo, SDHCI_CAP_VOLTAGE_330);
    HOST_CHECK(NT_SUCCESS(Status));
    HOST_CHECK(Registers[SDHCI_POWER_CONTROL] == (SDHCI_PC_BUS_VOLTAGE_330 | SDHCI_PC_BUS_POWER_ON));
    HOST_CHECK(PowerWrittenAt && ClockWrittenAt && PowerWrittenAt < ClockWrittenAt);
    HOST_CHECK(ClockNow() & SDHCI_CLK_SD_CLK_ENABLE);
    HOST_CHECK(ClockNow() & SDHCI_CLK_INT_CLK_ENABLE);
    HOST_CHECK(Fdo.CurrentClockKhz != 0 && Fdo.CurrentClockKhz <= SD_INIT_CLOCK_KHZ);

    /* No supported voltage: no clock without power */
    RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    Fdo.RegisterBase = Registers;
    PowerWrittenAt = ClockWrittenAt = 0;
    Fdo.MaxClockFrequency = 100000;
    Status = SdBusPowerUpBus(&Fdo, 0);
    HOST_CHECK(Status == STATUS_SD_BUS_POWER_ERROR);
    HOST_CHECK(!Registers[SDHCI_POWER_CONTROL] && !ClockWrittenAt && !Fdo.CurrentClockKhz);

    /* An internal clock that never settles times out and leaves the SD clock off */
    RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    Fdo.RegisterBase = Registers;
    Fdo.MaxClockFrequency = 100000;
    StableNever = TRUE;
    Status = SdBusPowerUpBus(&Fdo, SDHCI_CAP_VOLTAGE_180);
    HOST_CHECK(Status == STATUS_IO_TIMEOUT);
    HOST_CHECK(!(ClockNow() & SDHCI_CLK_SD_CLK_ENABLE) && !Fdo.CurrentClockKhz);
    StableNever = FALSE;
}

static VOID TestSleep(VOID)
{
    SYSTEM_POWER_STATE System;

    for (System = PowerSystemSleeping1; System <= PowerSystemHibernate; System++)
    {
        Start();
        SleepAndWake(System);
        SleepAndWake(System);
        TearDown();
    }

    /* The lower driver answers later, and a driver outside the paging path is called at PASSIVE_LEVEL */
    Start();
    LowerPends = TRUE;
    FdoDevice.Flags |= DO_POWER_PAGABLE;
    SendSystem(PowerSystemSleeping3);
    HOST_CHECK(LowerPending != NULL);
    if (LowerPending)
        CompleteLower();
    Settle();
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
    HOST_CHECK(AskedD3 == 1 && !ControllerPowered);
    LowerPends = FALSE;
    TearDown();

    /* Shutdown powers the controller down as well */
    Start();
    SendSystem(PowerSystemShutdown);
    Settle();
    HOST_CHECK(TRACED(EvLowerSystem, EvLowerD3, EvSystemDone));
    TearDown();
}

static VOID TestRunningRequest(VOID)
{
    REQUEST Running, Next;

    Start();
    DuringRequest = PowerDownNow;
    Submit(&Running);
    Submit(&Next);
    Settle();
    HOST_CHECK(Running.Done && Running.Status == STATUS_SUCCESS);
    HOST_CHECK(!Next.Done);
    HOST_CHECK(TRACED(EvLowerSystem, EvRequest, EvLowerD3, EvSystemDone));
    SendSystem(PowerSystemWorking);
    Settle();
    HOST_CHECK(Next.Done && Next.Status == STATUS_SUCCESS);
    TearDown();
}

static VOID TestFailures(VOID)
{
    REQUEST Held, Later;

    /* The controller does not come back: the requests fail instead of waiting for good */
    Start();
    SendSystem(PowerSystemSleeping3);
    Settle();
    Submit(&Held);
    ResetSticks = TRUE;
    SendSystem(PowerSystemWorking);
    Settle();
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
    HOST_CHECK(Held.Done && !NT_SUCCESS(Held.Status));
    Submit(&Later);
    Settle();
    HOST_CHECK(Later.Done && !NT_SUCCESS(Later.Status));
    HOST_CHECK(Executed == 0);
    ResetSticks = FALSE;
    SendSystem(PowerSystemWorking);
    Settle();
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
    Submit(&Later);
    Settle();
    HOST_CHECK(Later.Done && Later.Status == STATUS_SUCCESS);
    TearDown();

    /* Another card came in while the system slept */
    Start();
    SendSystem(PowerSystemSleeping3);
    Settle();
    Submit(&Held);
    CardSwapped = TRUE;
    SendSystem(PowerSystemWorking);
    Settle();
    HOST_CHECK(Held.Done && Held.Status == STATUS_SD_CARD_REMOVED);
    HOST_CHECK(!Child.Present && Executed == 0);
    TearDown();

    /* A failed request below us cannot veto a system set-power IRP. */
    for (ULONG Failure = 0; Failure < 3; ++Failure)
    {
        Start();
        if (Failure == 0)
            LowerSystemStatus = STATUS_UNSUCCESSFUL;
        else if (Failure == 1)
            AskStatus = STATUS_INSUFFICIENT_RESOURCES;
        else
            LowerDeviceStatus = STATUS_DEVICE_BUSY;
        SendSystem(PowerSystemSleeping3);
        Settle();
        HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
        HOST_CHECK(AskedD3 == (Failure == 2 ? 1 : 0));
        HOST_CHECK(SignalsNow() == 0);
        HardwareSleeps();
        LowerSystemStatus = AskStatus = LowerDeviceStatus = STATUS_SUCCESS;
        Submit(&Held);
        Settle();
        HOST_CHECK(!Held.Done && !DeadAccesses && !Executed);
        SendSystem(PowerSystemWorking);
        Settle();
        HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
        HOST_CHECK(AskedD0 == 1 && Held.Done && Held.Status == STATUS_SUCCESS && Executed == 1);
        HOST_CHECK((SignalsNow() & SDHCI_INT_CMD_COMPLETE) != 0 && !DeadAccesses);
        Submit(&Later);
        Settle();
        HOST_CHECK(Later.Done && Later.Status == STATUS_SUCCESS);
        TearDown();
    }
}

static VOID TestMissedPower(VOID)
{
    REQUEST Held, Fresh;
    NTSTATUS Status;

    /* Sleep cannot finish until even a direct controller user has left. */
    Start();
    Status = SdBusAcquireRequestAdmission(&Fdo);
    HOST_CHECK(Status == STATUS_SUCCESS);
    AskStatus = STATUS_INSUFFICIENT_RESOURCES;
    SendSystem(PowerSystemSleeping3);
    Settle();
    HOST_CHECK(!SystemDone && Attempts == 1);
    if (NT_SUCCESS(Status))
        SdBusReleaseRequestAdmission(&Fdo);
    Settle();
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS && !SignalsNow());
    TearDown();

    /* The lower stack rejected the system wake. No device request was made to retry. */
    Start();
    SendSystem(PowerSystemSleeping3);
    Settle();
    Submit(&Held);
    LowerSystemStatus = STATUS_INSUFFICIENT_RESOURCES;
    SendSystem(PowerSystemWorking);
    Settle();
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS && Attempts == 0);
    HOST_CHECK(Held.Done && !NT_SUCCESS(Held.Status) && !Executed);
    HOST_CHECK(Fdo.RemoveLock.Common.IoCount == 1 && !Asked.Used);
    TearDown();

    for (ULONG Failure = 0; Failure < 3; ++Failure)
    {
        Start();
        SendSystem(PowerSystemSleeping3);
        Settle();
        Submit(&Held);
        AskStatus = STATUS_INSUFFICIENT_RESOURCES;
        SendSystem(PowerSystemWorking);
        HOST_CHECK(!SystemDone && Attempts == 1);
        if (Failure == 2)
        {
            TearDown();
            HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS && Attempts == 1);
            HOST_CHECK(Held.Done && !NT_SUCCESS(Held.Status) && !Executed);
        }
        else
        {
            if (!Failure)
                AskStatus = STATUS_SUCCESS;
            Settle();
            HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS && Attempts == 2);
            Submit(&Fresh);
            Settle();
            HOST_CHECK(Held.Done && NT_SUCCESS(Held.Status) == !Failure);
            HOST_CHECK(Fresh.Done && NT_SUCCESS(Fresh.Status) == !Failure);
            HOST_CHECK(Executed == (Failure ? 0 : 2) && !DeadAccesses);
            TearDown();
        }
        HOST_CHECK(Fdo.RemoveLock.Common.IoCount == 1 && !Asked.Used);
    }
}

static VOID TestRemoval(VOID)
{
    REQUEST Held, Canceled;

    /* Removed while it sleeps: the requests that wait are answered */
    Start();
    SendSystem(PowerSystemSleeping3);
    Settle();
    Submit(&Held);
    Submit(&Canceled);
    Settle();
    HOST_CHECK(!Canceled.Done);
    if (!Canceled.Done)
        IoCancelIrp(Canceled.Irp);
    HOST_CHECK(Canceled.Done && Canceled.Status == STATUS_CANCELLED);
    HOST_CHECK(!Held.Done);
    TearDown();
    HOST_CHECK(Held.Done && !NT_SUCCESS(Held.Status));
    HOST_CHECK(Executed == 0);

    /* Removed before the worker reached the power request: the request still goes down and is answered */
    Start();
    SendSystem(PowerSystemSleeping3);
    HOST_CHECK(Asked.Used);
    if (Asked.Used)
        DeliverAsked();
    TearDown();
    HOST_CHECK(SystemDone && !Asked.Used);
    HOST_CHECK(TRACED(EvLowerSystem, EvLowerD3, EvSystemDone));

    /* A device that is not started only passes the requests on */
    Start();
    TearDown();
    Fdo.Common.DeviceState = SdBusDeviceStateStopped;
    Fdo.RegistersMapped = FALSE;
    SendSystem(PowerSystemSleeping3);
    HOST_CHECK(SystemDone && SystemStatus == STATUS_SUCCESS);
    HOST_CHECK(TRACED(EvLowerSystem, EvSystemDone));

    /* Already where it should be */
    Start();
    SendSystem(PowerSystemWorking);
    Settle();
    HOST_CHECK(SystemDone && AskedD0 == 0);
    HOST_CHECK(TRACED(EvLowerSystem, EvSystemDone));
    TearDown();
}

/* The data of a transfer has moved: the controller reports the end and the buffer boundary together */
static UCHAR InterruptStack[256 * 1024];

static VOID InterruptBody(VOID)
{
    HOST_CHECK(SdBusInterruptService(NULL, &Fdo));
    InterruptHolds = FALSE;
}

static VOID InterruptGoesOn(VOID)
{
    if (InterruptHolds)
        swapcontext(&RequestSide, &InterruptSide);
    HOST_CHECK(!InterruptHolds);
}

VOID KeStallExecutionProcessor(ULONG MicroSeconds)
{
    HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)MicroSeconds * 10);
    if (!TransferRuns)
        return;
    TransferRuns = FALSE;
    RegisterFile[SDHCI_SDMA_ADDRESS / 4] += (RegisterFile[SDHCI_BLOCK_SIZE / 4] >> 16) * 512;
    RegisterFile[SDHCI_INT_STATUS / 4] |= SDHCI_INT_XFER_COMPLETE | SDHCI_INT_DMA;
    if (InterruptLate)
    {
        /* It stops right after it has read the DMA address */
        InterruptLate = FALSE;
        InterruptHolds = TRUE;
        getcontext(&InterruptSide);
        InterruptSide.uc_stack.ss_sp = InterruptStack;
        InterruptSide.uc_stack.ss_size = sizeof(InterruptStack);
        InterruptSide.uc_link = &RequestSide;
        makecontext(&InterruptSide, InterruptBody, 0);
        swapcontext(&RequestSide, &InterruptSide);
        HOST_CHECK(InterruptHolds);
    }
}

/* Whoever wants the interrupt lock waits for the interrupt routine */
BOOLEAN KeSynchronizeExecution(PKINTERRUPT Interrupt, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    UNREFERENCED_PARAMETER(Interrupt);
    InterruptGoesOn();
    return Routine(Context);
}

static ULONG StatusAsked, Stopped;
NTSTATUS SdBusSendCommand(PFDO_EXTENSION FdoExtension, UCHAR CommandIndex, ULONG Argument, USHORT CommandFlags, PULONG Response)
{
    UNREFERENCED_PARAMETER(FdoExtension);
    UNREFERENCED_PARAMETER(Argument);
    UNREFERENCED_PARAMETER(CommandFlags);
    if (CommandIndex == SDCMD_SEND_STATUS)
        StatusAsked++;
    if (CommandIndex == SDCMD_STOP_TRANSMISSION)
        Stopped++;
    if (Response)
        *Response = SD_STATUS_READY_FOR_DATA | (SD_STATE_TRANSFER << SD_STATUS_CURRENT_STATE_SHIFT);
    return STATUS_SUCCESS;
}

NTSTATUS SdBusResetHost(PFDO_EXTENSION FdoExtension, UCHAR ResetMask) { UNREFERENCED_PARAMETER(FdoExtension); UNREFERENCED_PARAMETER(ResetMask); return STATUS_SUCCESS; }
static VOID NTAPI CommandDpc(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
}

#define BOUNCE_PHYSICAL 0x00200000
static UCHAR Bounce[4096], Data[4096];

static NTSTATUS Transfer(SD_TRANSFER_DIRECTION Direction, ULONG Answer)
{
    SDBUS_REQUEST_PACKET Packet = { 0 };
    SDCMD_DESCRIPTOR *Command = &Packet.Parameters.DeviceCommand.CmdDesc;
    NTSTATUS Status;
    PMDL Mdl = IoAllocateMdl(Data, sizeof(Data), FALSE, FALSE, NULL);

    MmBuildMdlForNonPagedPool(Mdl);
    Command->Cmd = Direction == SDTD_READ ? 18 : 25;
    Command->CmdClass = SDCC_STANDARD;
    Command->TransferDirection = Direction;
    Command->TransferType = SDTT_MULTI_BLOCK;
    Command->ResponseType = SDRT_1;
    Packet.RequestFunction = SDRF_DEVICE_COMMAND;
    Packet.Parameters.DeviceCommand.Mdl = Mdl;
    Packet.Parameters.DeviceCommand.Length = sizeof(Data);
    CardAnswer = Answer;
    Status = SdBusHandleDeviceCommand(&Child, &Packet);
    HOST_CHECK(!NT_SUCCESS(Status) || Packet.Information == sizeof(Data));
    HOST_CHECK(!NT_SUCCESS(Status) || Packet.ResponseData.AsULONG[0] == Answer);
    IoFreeMdl(Mdl);
    return Status;
}

static VOID StartTransfers(VOID)
{
    Start();
    KeInitializeDpc(&Fdo.CommandDpc, CommandDpc, NULL);
    RtlZeroMemory(RegisterFile, sizeof(RegisterFile));
    Child.CardType = SdCardTypeSdhc;
    Fdo.InterruptObject = (PKINTERRUPT)&WorkerThreadObject;
    Fdo.UseSdma = TRUE;
    Fdo.DmaBuffer = Bounce;
    Fdo.DmaBufferSize = sizeof(Bounce);
    Fdo.DmaPhysical.LowPart = BOUNCE_PHYSICAL;
    CommandsRun = TRUE;
    InterruptLate = InterruptHolds = TransferRuns = FALSE;
    IssuedCount = StatusAsked = Stopped = 0;
}

static VOID EndTransfers(VOID)
{
    CommandsRun = FALSE;
    HOST_CHECK(!InterruptHolds && !InterruptLate);
    Fdo.InterruptObject = NULL;
    TearDown();
}

#define CARD_READY (SD_STATUS_READY_FOR_DATA | (SD_STATE_TRANSFER << SD_STATUS_CURRENT_STATE_SHIFT))

static VOID TestLateInterrupt(VOID)
{
    ULONG Round;

    /* The interrupt routine has reported the end of a transfer and is not done with it while the next one is set up */
    for (Round = 0; Round < 4; Round++)
    {
        StartTransfers();
        InterruptLate = TRUE;
        memset(Data, 0x11, sizeof(Data));
        memset(Bounce, 0x22, sizeof(Bounce));
        HOST_CHECK(Transfer(Round & 1 ? SDTD_READ : SDTD_WRITE, CARD_READY) == STATUS_SUCCESS);
        HOST_CHECK(Data[0] == (Round & 1 ? 0x22 : 0x11) && Bounce[4095] == Data[4095]);
        HOST_CHECK(Transfer(Round & 2 ? SDTD_READ : SDTD_WRITE, CARD_READY) == STATUS_SUCCESS);
        HOST_CHECK(IssuedCount == 2);
        HOST_CHECK(IssuedAddress[0] == BOUNCE_PHYSICAL);
        HOST_CHECK_MSG(IssuedAddress[1] == BOUNCE_PHYSICAL, "the second transfer went to %#x", IssuedAddress[1]);
        EndTransfers();
    }

    /* The end was seen without the interrupt routine: a boundary it still reports belongs to no transfer */
    StartTransfers();
    HOST_CHECK(Transfer(SDTD_WRITE, CARD_READY) == STATUS_SUCCESS);
    HOST_CHECK(Transfer(SDTD_WRITE, CARD_READY) == STATUS_SUCCESS);
    HOST_CHECK(IssuedCount == 2 && IssuedAddress[1] == BOUNCE_PHYSICAL);
    EndTransfers();
}

static VOID TestCardAnswers(VOID)
{
    static const struct { ULONG Bit; NTSTATUS Status; } Own[] =
    {
        { SD_STATUS_OUT_OF_RANGE, STATUS_INVALID_PARAMETER },
        { SD_STATUS_ADDRESS_ERROR, STATUS_INVALID_PARAMETER },
        { SD_STATUS_BLOCK_LEN_ERROR, STATUS_INVALID_PARAMETER },
        { SD_STATUS_WP_VIOLATION, STATUS_MEDIA_WRITE_PROTECTED },
        { SD_STATUS_CARD_ECC_FAILED, STATUS_DEVICE_DATA_ERROR },
        { SD_STATUS_CC_ERROR, STATUS_DEVICE_DATA_ERROR },
        { SD_STATUS_ERROR, STATUS_DEVICE_DATA_ERROR },
    };
    static const ULONG Before[] = { SD_STATUS_ILLEGAL_COMMAND, SD_STATUS_COM_CRC_ERROR, SD_STATUS_ILLEGAL_COMMAND | SD_STATUS_COM_CRC_ERROR };
    ULONG i, k;

    for (i = 0; i < RTL_NUMBER_OF(Before); i++)
    {
        /* The card tells with this answer that it refused the command before this one */
        StartTransfers();
        memset(Data, 0x33, sizeof(Data));
        memset(Bounce, 0x44, sizeof(Bounce));
        HOST_CHECK(Transfer(SDTD_READ, CARD_READY | Before[i]) == STATUS_SUCCESS);
        HOST_CHECK(Data[0] == 0x44 && Data[4095] == 0x44);
        HOST_CHECK(Transfer(SDTD_WRITE, CARD_READY | Before[i]) == STATUS_SUCCESS);
        HOST_CHECK(IssuedCount == 2 && StatusAsked == 0 && Stopped == 0);
        EndTransfers();

        HOST_CHECK(SdBusR1Status(CARD_READY | Before[i]) == STATUS_SUCCESS);
        for (k = 0; k < RTL_NUMBER_OF(Own); k++)
        {
            HOST_CHECK(SdBusR1Status(CARD_READY | Own[k].Bit) == Own[k].Status);
            HOST_CHECK(SdBusR1Status(CARD_READY | Own[k].Bit | Before[i]) == Own[k].Status);
        }
    }

    for (k = 0; k < RTL_NUMBER_OF(Own); k++)
    {
        StartTransfers();
        HOST_CHECK(Transfer(SDTD_READ, CARD_READY | Own[k].Bit) == Own[k].Status);
        HOST_CHECK(StatusAsked != 0);
        EndTransfers();
    }

    HOST_CHECK(SdBusSdioR5Status(0x1000) == STATUS_SUCCESS);
    HOST_CHECK(SdBusSdioR5Status(0x1000 | SDIO_R5_COM_CRC_ERROR) == STATUS_SUCCESS);
    HOST_CHECK(SdBusSdioR5Status(0x1000 | SDIO_R5_ILLEGAL_COMMAND) == STATUS_SUCCESS);
    HOST_CHECK(SdBusSdioR5Status(0x1000 | SDIO_R5_OUT_OF_RANGE | SDIO_R5_COM_CRC_ERROR | SDIO_R5_ILLEGAL_COMMAND) == SdBusSdioR5Status(0x1000 | SDIO_R5_OUT_OF_RANGE));
    HOST_CHECK(!NT_SUCCESS(SdBusSdioR5Status(0x1000 | SDIO_R5_OUT_OF_RANGE)));
    HOST_CHECK(SdBusR6Status(0x12340500) == STATUS_SUCCESS);
    HOST_CHECK(SdBusR6Status(0x12340500 | SD_R6_COM_CRC_ERROR) == STATUS_SUCCESS);
    HOST_CHECK(SdBusR6Status(0x12340500 | SD_R6_ILLEGAL_CMD) == STATUS_SUCCESS);
    HOST_CHECK(SdBusR6Status(0x12340500 | SD_R6_ERROR) == STATUS_DEVICE_DATA_ERROR);
    HOST_CHECK(SdBusR6Status(0x12340500 | SD_R6_ERROR | SD_R6_COM_CRC_ERROR | SD_R6_ILLEGAL_CMD) == STATUS_DEVICE_DATA_ERROR);
}

int main(void)
{
    TestStartOrder();
    TestSleep();
    TestRunningRequest();
    TestFailures();
    TestMissedPower();
    TestRemoval();
    TestLateInterrupt();
    TestCardAnswers();
    return HOST_CHECK_DONE();
}
