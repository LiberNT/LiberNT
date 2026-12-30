/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SD bus driver powers the bus before it enables the SD clock, sets the controller up again after a system sleep before it runs the requests that waited,
 *              keeps a late interrupt off the next transfer and blames no command for the one before it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <ntifs.h>
#include <ntddsd.h>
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
static ULONG StatusAsked, Stopped;
static BOOLEAN EmmcRun, InterruptLocked, ClockGlitch, HoldReady, LostCardEvent;
static ULONG SpuriousWakes, NextSector;
static VOID EmmcPoll(ULONG Register);
static VOID EmmcInterrupt(VOID);
static ULONG EmmcData(VOID);
static VOID EmmcBusyReleased(VOID);
static VOID EmmcWrite(ULONG Register, ULONG Value, ULONG Size);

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
    if (EmmcRun)
    {
        if (Register == SDHCI_BUFFER_DATA_PORT)
            Value = EmmcData();
        if (Register == SDHCI_PRESENT_STATE)
            EmmcBusyReleased();
        EmmcPoll(Register);
        EmmcInterrupt();
    }
    return Value;
}

static VOID ModelWrite(volatile VOID *Address, ULONG Value, ULONG Size)
{
    ULONG Register = ModelOffset(Address, Size);

    if (!ControllerPowered)
        return;
    if (CommandsRun && Register == SDHCI_COMMAND)
    {
        UCHAR Index = Value >> SDHCI_CMD_INDEX_SHIFT;

        if (Index == SDCMD_SEND_STATUS)
            StatusAsked++;
        if (Index == SDCMD_STOP_TRANSMISSION)
            Stopped++;
        RegisterFile[SDHCI_RESPONSE0 / 4] = SD_STATUS_READY_FOR_DATA | (SD_STATE_TRANSFER << SD_STATUS_CURRENT_STATE_SHIFT);
        RegisterFile[SDHCI_INT_STATUS / 4] |= SDHCI_INT_CMD_COMPLETE;
    }
    if (EmmcRun && Register == SDHCI_INT_STATUS &&
        (Value & RegisterFile[SDHCI_INT_STATUS / 4] & (SDHCI_INT_CARD_INSERTION | SDHCI_INT_CARD_REMOVAL)))
        LostCardEvent = TRUE;
    if ((CommandsRun || EmmcRun) && Register == SDHCI_INT_STATUS)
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
    if (Register == SDHCI_SOFTWARE_RESET && (Value & SDHCI_RESET_ALL) && !ResetSticks)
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
    if (EmmcRun && Register == SDHCI_HOST_CONTROL2 &&
        ((*(PUSHORT)&Registers[Register] ^ Value) & SDHCI_HC2_UHS_MODE_MASK) &&
        (Registers[SDHCI_CLOCK_CONTROL] & SDHCI_CLK_SD_CLK_ENABLE))
        ClockGlitch = TRUE;
    RtlCopyMemory(&Registers[Register], &Value, Size);
    if (EmmcRun)
    {
        if (HoldReady && Register == SDHCI_INT_STATUS)
        {
            HoldReady = FALSE;
            swapcontext(&InterruptSide, &RequestSide);
        }
        EmmcWrite(Register, Value, Size);
        EmmcInterrupt();
    }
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
#include <drivers/bus/sd/sdhost.h>
#include <drivers/bus/sd/dwmmc.h>
#include "sdbus_power_clock_code.h"
#include "sdbus_interrupt_code.h"
/* Bits 23, 22 and 19 of the card status, as the answer to CMD3 holds them */
#define SD_R6_COM_CRC_ERROR 0x00008000
#define SD_R6_ILLEGAL_CMD   0x00004000
#define SdBusWaitForBusyRelease SdBusEnumWaitForBusyRelease
#define SdBusEnumerateCard SdBusEnumerateEmmc
#define SdBusSetTransferClock SdBusSetEmmcClock
#include <drivers/bus/sd/enum.c>
#undef SdBusSetTransferClock
#undef SdBusEnumerateCard
#undef SdBusWaitForBusyRelease
#include <drivers/bus/sd/emmc.c>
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
    Identified++;
    if (!ControllerPowered || !(ClockNow() & SDHCI_CLK_SD_CLK_ENABLE))
        return STATUS_IO_TIMEOUT;
    Note(EvCard);
    if (EmmcRun)
    {
        NTSTATUS Status = SdBusEnumerateEmmc(FdoExtension, PdoExtension, ForceNoUhs);

        CardKnown = NT_SUCCESS(Status);
        return Status;
    }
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

NTSTATUS SdBusSetTransferClock(PFDO_EXTENSION FdoExtension, PPDO_EXTENSION PdoExtension, BOOLEAN AfterHs200)
{
    return EmmcRun ? SdBusSetEmmcClock(FdoExtension, PdoExtension, AfterHs200) : STATUS_SUCCESS;
}

VOID SdBusHardwareSetPllClock(PFDO_EXTENSION FdoExtension, ULONG TargetClockKhz)
{
    /* A 208 MHz PLL can supply exactly 52 MHz with the SDHCI divider. */
    if (EmmcRun)
        FdoExtension->MaxClockFrequency = TargetClockKhz == 52000 ? 208000 : 200000;
}

VOID SdBusHardwareSelectPins(PFDO_EXTENSION FdoExtension, BOOLEAN MmcTiming) { UNREFERENCED_PARAMETER(FdoExtension); UNREFERENCED_PARAMETER(MmcTiming); }
NTSTATUS SdBusSetSdioFunctionEnabled(PPDO_EXTENSION PdoExtension, BOOLEAN Enable) { UNREFERENCED_PARAMETER(PdoExtension); UNREFERENCED_PARAMETER(Enable); return STATUS_SUCCESS; }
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
    if (Object == &Fdo.CommandEvent && SpuriousWakes)
    {
        SpuriousWakes--;
        HostSetInterruptTime(KeQueryInterruptTime() + SD_CMD_TIMEOUT_MS * 10000ULL);
        return STATUS_SUCCESS;
    }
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

typedef struct
{
    SDBUS_REQUEST_PACKET Packet;
    PIRP Irp;
    BOOLEAN Done;
    NTSTATUS Status;
    ULONG Data[128];
} REQUEST;

static NTSTATUS NTAPI RequestDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    REQUEST *Request = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    HOST_CHECK(!Request->Done);
    Request->Done = TRUE;
    Request->Status = Irp->IoStatus.Status;
    if (Request->Packet.Parameters.DeviceCommand.Mdl)
        IoFreeMdl(Request->Packet.Parameters.DeviceCommand.Mdl);
    free(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static VOID Submit(REQUEST *Request)
{
    PIO_STACK_LOCATION Stack;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Packet.RequestFunction = SDRF_DEVICE_COMMAND;
    if (EmmcRun)
    {
        SDCMD_DESCRIPTOR *Command = &Request->Packet.Parameters.DeviceCommand.CmdDesc;
        PMDL Mdl = IoAllocateMdl(Request->Data, sizeof(Request->Data), FALSE, FALSE, NULL);

        MmBuildMdlForNonPagedPool(Mdl);
        Command->Cmd = SDCMD_READ_SINGLE_BLOCK;
        Command->CmdClass = SDCC_STANDARD;
        Command->TransferDirection = SDTD_READ;
        Command->TransferType = SDTT_SINGLE_BLOCK;
        Command->ResponseType = SDRT_1;
        Request->Packet.Parameters.DeviceCommand.Argument = ++NextSector;
        Request->Packet.Parameters.DeviceCommand.Length = sizeof(Request->Data);
        Request->Packet.Parameters.DeviceCommand.Mdl = Mdl;
    }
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

static VOID PauseInterrupt(VOID)
{
    InterruptHolds = TRUE;
    getcontext(&InterruptSide);
    InterruptSide.uc_stack.ss_sp = InterruptStack;
    InterruptSide.uc_stack.ss_size = sizeof(InterruptStack);
    InterruptSide.uc_link = &RequestSide;
    makecontext(&InterruptSide, InterruptBody, 0);
    swapcontext(&RequestSide, &InterruptSide);
    HOST_CHECK(InterruptHolds);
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
        PauseInterrupt();
    }
}

/* Whoever wants the interrupt lock waits for the interrupt routine */
BOOLEAN KeSynchronizeExecution(PKINTERRUPT Interrupt, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    BOOLEAN Result;

    UNREFERENCED_PARAMETER(Interrupt);
    if (InterruptHolds)
        InterruptGoesOn();
    InterruptLocked = TRUE;
    Result = Routine(Context);
    InterruptLocked = FALSE;
    if (EmmcRun)
        EmmcInterrupt();
    return Result;
}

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

#define HC2 (*(PUSHORT)&Registers[SDHCI_HOST_CONTROL2])
#define PRESENT RegisterFile[SDHCI_PRESENT_STATE / 4]
#define PENDING RegisterFile[SDHCI_INT_STATUS / 4]
#define TUNING_BITS (SDHCI_HC2_EXEC_TUNING | SDHCI_HC2_SAMPLING_CLK_SELECT)

enum TUNE_FAULT
{
    Clean, LastBlock, MissOnce, NoWindow, NeverEnds, NoReady, ReadyAndError,
    LateError, StuckData, StuckReset, BadEntry, LostEntry, BadFinal,
    HeldReady, Expired, BadState, FinalState, DatActive, EntryCrc, EntrySilent, EntryCardCrc, EntryState, Refused, BusyForever,
    SlowReady, SlowIdle, SlowCommand, LegacyOnly, ProbeCrc, ProbeTimeout, ProbeIndex, ProbeEnd,
    FinalTimeout, FinalIndex, FinalEnd
};

enum EXIT_FAULT
{
    ExitOk, NoClock, NoSwitch, Rejected, NoStatus, NotReady, NotTran, BusyError, NoReply, BadCrc, SlowState, DeadCard, NewCid, BadRetry,
    HighSwitch, HighBusy, HighHost, HighClock, HighTimeout, HighRejected, HighState, NoHighSpeed
};

static struct
{
    enum TUNE_FAULT Fault;
    enum EXIT_FAULT Exit;
    BOOLEAN Busy, Buffered, ReadingCsd, Switching, EntryChecked, ExitChecked, ClockFailed;
    ULONG Attempts, Blocks, Resets, Words, PortReads, EmptyReads, Interrupts;
    ULONG Switches, Exits, Probes, ResetsAtStart, CardResets, Width;
    ULONG HighSwitches, HighChecks;
    ULONG Signals, Unsafe, OpConds, Identities, Selected, Verified, SlowChecks;
    ULONG DelayReady, DelayIdle, DelayCommand, Sector, Reads[5], SubmitAt;
    ULONG Media[5][128];
    UCHAR Csd[512];
    REQUEST *During;
} Card;

NTSTATUS SdBusHardwareSetHs400EnhancedStrobe(PFDO_EXTENSION FdoExtension, BOOLEAN Enable)
{
    UNREFERENCED_PARAMETER(FdoExtension);
    UNREFERENCED_PARAMETER(Enable);
    Card.Unsafe++;
    return STATUS_NOT_SUPPORTED;
}

VOID SdBusInitializeDeviceUsage(PSDBUS_COMMON_EXTENSION Common, BOOLEAN Pagable)
{
    Common->PowerPagable = Pagable;
}

static VOID EmmcInterrupt(VOID)
{
    BOOLEAN Ready;

    if (InterruptLocked || !Fdo.InterruptObject || !ControllerPowered)
        return;

    InterruptLocked = TRUE;
    Ready = (PENDING & SDHCI_INT_BUFFER_READ_READY) != 0;
    if (SdBusInterruptService(Fdo.InterruptObject, &Fdo) && Card.Attempts && Ready)
        Card.Interrupts++;
    InterruptLocked = FALSE;
}

static VOID EmmcPoll(ULONG Register)
{
    if (Card.Fault == Expired && Card.Attempts &&
        (Register == SDHCI_INT_STATUS || Register == SDHCI_PRESENT_STATE))
        HostSetInterruptTime(KeQueryInterruptTime() + 200 * 10000ULL);
    if (Register == SDHCI_INT_STATUS && Card.DelayReady)
    {
        Card.DelayReady = 0;
        HostSetInterruptTime(KeQueryInterruptTime() + 200 * 10000ULL);
        PENDING |= SDHCI_INT_BUFFER_READ_READY;
    }
    if (Register == SDHCI_PRESENT_STATE && Card.DelayIdle)
    {
        Card.DelayIdle--;
        if (!Card.DelayIdle)
        {
            HostSetInterruptTime(KeQueryInterruptTime() + 200 * 10000ULL);
            PRESENT &= ~SDHCI_PS_DATA_INHIBIT;
        }
    }
    if (Register == SDHCI_INT_STATUS && Card.DelayCommand && !SpuriousWakes)
    {
        Card.DelayCommand = 0;
        PENDING |= SDHCI_INT_CMD_COMPLETE;
    }
}

static ULONG EmmcData(VOID)
{
    ULONG Value = 0;

    if (!Card.Words || !(PRESENT & SDHCI_PS_BUFFER_READ_ENABLE))
    {
        Card.EmptyReads++;
        return 0;
    }
    if (Card.ReadingCsd)
        RtlCopyMemory(&Value, Card.Csd + sizeof(Card.Csd) - Card.Words * sizeof(Value), sizeof(Value));
    else if (Card.Sector)
        Value = Card.Media[Card.Sector][128 - Card.Words];
    else
        Card.PortReads++;
    if (!--Card.Words)
    {
        PRESENT &= ~(SDHCI_PS_BUFFER_READ_ENABLE | SDHCI_PS_DATA_INHIBIT);
        if (Card.Sector)
        {
            Card.Sector = 0;
            PENDING |= SDHCI_INT_XFER_COMPLETE;
        }
        else if (Card.ReadingCsd)
        {
            PENDING |= SDHCI_INT_XFER_COMPLETE;
            if (Card.Fault == DatActive && Card.CardResets == 1 && Fdo.CurrentBusWidth > 1)
                PRESENT |= SDHCI_PS_DATA_INHIBIT;
        }
        else if (Card.Attempts == 1 && Card.Fault == LateError)
            PENDING |= SDHCI_INT_ERROR | SDHCI_INT_DATA_CRC;
        Card.ReadingCsd = FALSE;
    }
    return Value;
}

static VOID EmmcBlock(VOID)
{
    ULONG Size = RegisterFile[SDHCI_BLOCK_SIZE / 4] & SDHCI_BLOCK_SIZE_MASK;

    if (!Card.EntryChecked || Card.Csd[EMMC_EXT_CSD_HS_TIMING] != EMMC_TIMING_HS200 ||
        !(HC2 & SDHCI_HC2_EXEC_TUNING) || Fdo.CurrentClockKhz != 200000 ||
        (PRESENT & (SDHCI_PS_CMD_INHIBIT | SDHCI_PS_DATA_INHIBIT)) ||
        Size != Card.Width * 16 || Card.Words)
        Card.Unsafe++;
    Card.Blocks++;
    if (Card.Fault == NeverEnds || ((Card.Fault == LastBlock || Card.Fault == Expired) && Card.Blocks < 40))
    {
        PENDING |= SDHCI_INT_BUFFER_READ_READY;
        return;
    }
    if (Card.Fault == NoReady && Card.Attempts == 1)
    {
        PRESENT |= SDHCI_PS_CMD_INHIBIT | SDHCI_PS_DATA_INHIBIT;
        return;
    }
    HC2 &= ~SDHCI_HC2_EXEC_TUNING;
    if (Card.Fault != NoWindow && Card.Fault != StuckReset &&
        !(Card.Fault == MissOnce && Card.Attempts == 1))
        HC2 |= SDHCI_HC2_SAMPLING_CLK_SELECT;
    if (Card.Fault == StuckData && Card.Attempts == 1)
        PRESENT |= SDHCI_PS_DATA_INHIBIT;
    if (Card.Buffered)
    {
        Card.Words = Size / 4;
        PRESENT |= SDHCI_PS_BUFFER_READ_ENABLE | SDHCI_PS_DATA_INHIBIT;
    }
    PENDING |= SDHCI_INT_BUFFER_READ_READY | SDHCI_INT_CARD_INSERTION;
    if (Card.Fault == SlowReady)
    {
        PENDING &= ~SDHCI_INT_BUFFER_READ_READY;
        Card.DelayReady = 1;
    }
    if (Card.Fault == SlowIdle)
    {
        PRESENT |= SDHCI_PS_DATA_INHIBIT;
        Card.DelayIdle = 2;
    }
    if (Card.Fault == HeldReady && !InterruptHolds)
    {
        InterruptLocked = HoldReady = TRUE;
        PauseInterrupt();
        Card.Interrupts++;
    }
    if (Card.Fault == ReadyAndError && Card.Attempts == 1)
        PENDING |= SDHCI_INT_ERROR | SDHCI_INT_DATA_CRC;
}

static VOID EmmcBusyReleased(VOID)
{
    if (!Card.Busy)
        return;

    Card.Busy = FALSE;
    PRESENT &= ~SDHCI_PS_DATA_INHIBIT;
    if ((Card.Exits && Card.Exit == BusyError) || (Card.HighSwitches && Card.Exit == HighBusy))
        PENDING |= SDHCI_INT_ERROR | SDHCI_INT_DATA_TIMEOUT;
    else
        PENDING |= SDHCI_INT_XFER_COMPLETE;
}

static ULONG EmmcStatus(VOID)
{
    if (!Card.Switching)
    {
        if (Card.Csd[EMMC_EXT_CSD_HS_TIMING] == EMMC_TIMING_HS200)
        {
            static const struct { enum TUNE_FAULT Probe, Final; ULONG Bit; } Errors[] =
            {
                { ProbeCrc, BadFinal, SDHCI_INT_CMD_CRC },
                { ProbeTimeout, FinalTimeout, SDHCI_INT_CMD_TIMEOUT },
                { ProbeIndex, FinalIndex, SDHCI_INT_CMD_INDEX },
                { ProbeEnd, FinalEnd, SDHCI_INT_CMD_END_BIT }
            };

            Card.Probes++;
            for (ULONG i = 0; i < RTL_NUMBER_OF(Errors); i++)
            {
                if ((Card.Probes == 1 && Card.Fault == Errors[i].Probe) ||
                    (Card.Probes == 2 && Card.Fault == Errors[i].Final))
                    PENDING |= SDHCI_INT_ERROR | Errors[i].Bit;
            }
            if ((Card.Probes == 1 && Card.Fault == BadState) || (Card.Probes == 2 && Card.Fault == FinalState))
                return EMMC_STATE_DATA << EMMC_STATUS_CURRENT_STATE_SHIFT;
            if (Card.Probes == 2 && !(PENDING & SDHCI_INT_ERROR))
                Card.Verified++;
        }
        else if (Card.Fault == LegacyOnly && Card.CardResets == 1 && Fdo.CurrentBusWidth > 1)
        {
            PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT;
        }
        else if ((Card.CardResets > 1 || Card.Switches) && Fdo.CurrentBusWidth > 1)
        {
            if ((HC2 & (TUNING_BITS | SDHCI_HC2_UHS_MODE_MASK)) || Fdo.HostHighSpeed || Fdo.CurrentClockKhz > 26000)
                Card.Unsafe++;
            if (Card.CardResets > 1 && Card.Exit == BadRetry)
                return CARD_READY | EMMC_STATUS_SWITCH_ERROR;
            if (Card.Exit == SlowState && Card.CardResets == 1)
                return EMMC_STATE_DATA << EMMC_STATUS_CURRENT_STATE_SHIFT;
            Card.SlowChecks++;
            Card.Verified++;
        }
        return CARD_READY;
    }

    Card.Switching = FALSE;
    if (Card.HighSwitches)
    {
        Card.HighChecks++;
        if ((HC2 & (TUNING_BITS | SDHCI_HC2_UHS_MODE_MASK)) || !Fdo.HostHighSpeed ||
            !(Registers[SDHCI_HOST_CONTROL] & SDHCI_HC_HIGH_SPEED) || Fdo.CurrentClockKhz != 52000 ||
            (PRESENT & SDHCI_PS_DATA_INHIBIT))
            Card.Unsafe++;
        if (Card.Exit == HighTimeout)
            PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT;
        else if (Card.Exit == HighRejected)
            return CARD_READY | EMMC_STATUS_SWITCH_ERROR;
        else if (Card.Exit == HighState)
            return EMMC_STATE_DATA << EMMC_STATUS_CURRENT_STATE_SHIFT;
        else
            Card.Verified++;
    }
    else if (!Card.Exits)
    {
        if ((HC2 & SDHCI_HC2_UHS_MODE_MASK) != SDHCI_HC2_UHS_SDR104 ||
            Fdo.CurrentClockKhz > 26000)
            Card.Unsafe++;
        if (Card.Fault == BadEntry)
            return CARD_READY | EMMC_STATUS_SWITCH_ERROR;
        Card.EntryChecked = TRUE;
        if (Card.Fault == EntryCrc)
            PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_CRC;
        if (Card.Fault == EntryCardCrc)
            return CARD_READY | SD_STATUS_COM_CRC_ERROR;
        if (Card.Fault == EntrySilent)
            SpuriousWakes = 1;
        if (Card.Fault == EntryState)
            return EMMC_STATE_DATA << EMMC_STATUS_CURRENT_STATE_SHIFT;
    }
    else
    {
        if ((HC2 & (TUNING_BITS | SDHCI_HC2_UHS_MODE_MASK)) || Fdo.HostHighSpeed ||
            Fdo.CurrentClockKhz > 26000)
            Card.Unsafe++;
        switch (Card.Exit)
        {
            case Rejected: return CARD_READY | EMMC_STATUS_SWITCH_ERROR;
            case BadCrc: return CARD_READY | SD_STATUS_COM_CRC_ERROR;
            case NoReply: SpuriousWakes = 3; break;
            case DeadCard:
            case BadRetry:
            case NewCid:
            case NoStatus: PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT; break;
            case NotReady: return CARD_READY & ~SD_STATUS_READY_FOR_DATA;
            case NotTran: return SD_STATUS_READY_FOR_DATA;
            default: Card.ExitChecked = TRUE; Card.Verified++; break;
        }
    }
    return CARD_READY;
}

static LONG EmmcClock(UCHAR Timing)
{
    return Timing == EMMC_TIMING_HS200 ? 200000 : Timing == EMMC_TIMING_HIGH_SPEED ? 52000 : 25000;
}

static VOID EmmcWrite(ULONG Register, ULONG Value, ULONG Size)
{
    ULONG Index, Argument, Response = CARD_READY;

    if (Register == SDHCI_SOFTWARE_RESET && Value)
    {
        if (InterruptHolds)
        {
            InterruptGoesOn();
            InterruptLocked = FALSE;
        }
        if (Value & SDHCI_RESET_CMD)
            PRESENT &= ~SDHCI_PS_CMD_INHIBIT;
        if (Value & SDHCI_RESET_DATA)
        {
            PRESENT &= ~(SDHCI_PS_DATA_INHIBIT | SDHCI_PS_BUFFER_READ_ENABLE);
            Card.Words = 0;
            PENDING &= ~(SDHCI_INT_BUFFER_READ_READY | SDHCI_INT_XFER_COMPLETE);
        }
        if (Card.Attempts && Value == (SDHCI_RESET_CMD | SDHCI_RESET_DATA))
        {
            if (HC2 & TUNING_BITS)
                Card.Unsafe++;
            Card.Resets++;
            if (Card.Fault == StuckReset && Card.Resets == 1)
                return;
        }
        Registers[Register] = 0;
    }
    if (Register == SDHCI_HOST_CONTROL2 && (Value & SDHCI_HC2_EXEC_TUNING))
    {
        if ((Value & SDHCI_HC2_SAMPLING_CLK_SELECT) ||
            (Card.Attempts && Card.Resets == Card.ResetsAtStart))
            Card.Unsafe++;
        Card.ResetsAtStart = Card.Resets;
        Card.Attempts++;
        Card.Signals = SignalsNow();
        PENDING |= SDHCI_INT_CARD_REMOVAL;
    }
    if (Register == SDHCI_HOST_CONTROL && Card.HighSwitches && Card.Exit == HighHost)
        Registers[Register] &= ~SDHCI_HC_HIGH_SPEED;
    if (Register == SDHCI_CLOCK_CONTROL && !Card.ClockFailed && (Value & SDHCI_CLK_FREQ_SEL_MASK) &&
        ((Card.Exit == NoClock && Card.Attempts) || (Card.Exit == HighClock && Fdo.MaxClockFrequency == 208000)))
    {
        Registers[Register] &= ~SDHCI_CLK_INT_CLK_STABLE;
        Card.ClockFailed = TRUE;
    }
    if (Register == SDHCI_COMMAND)
        Index = Value >> SDHCI_CMD_INDEX_SHIFT;
    else if (Register == SDHCI_TRANSFER_MODE && Size == 4)
        Index = Value >> (16 + SDHCI_CMD_INDEX_SHIFT);
    else
        return;

    Argument = RegisterFile[SDHCI_ARGUMENT / 4];
    if (Card.During && Index == Card.SubmitAt)
    {
        Submit(Card.During);
        HOST_CHECK(!Card.During->Done && !Executed);
        HOST_CHECK(SdBusAcquireRequestAdmission(&Fdo) == STATUS_DEVICE_NOT_READY);
        Card.During = NULL;
    }
    if (Index == SDCMD_SEND_TUNING_BLOCK_MMC)
    {
        EmmcBlock();
        return;
    }
    if (Index == SDCMD_READ_SINGLE_BLOCK)
    {
        UCHAR Timing = Card.Csd[EMMC_EXT_CSD_HS_TIMING];

        Executed++;
        if (!CardKnown || !(ClockNow() & SDHCI_CLK_SD_CLK_ENABLE) || !Card.Verified || !Argument || Argument >= RTL_NUMBER_OF(Card.Media) ||
            Timing != Child.ExtCsd[EMMC_EXT_CSD_HS_TIMING] || Fdo.HostHighSpeed != (Timing != EMMC_TIMING_LEGACY) ||
            Fdo.CurrentBusWidth != Card.Width || (PRESENT & SDHCI_PS_DATA_INHIBIT) ||
            Fdo.CurrentClockKhz != EmmcClock(Timing) ||
            (HC2 & TUNING_BITS) != (Timing == EMMC_TIMING_HS200 ? SDHCI_HC2_SAMPLING_CLK_SELECT : 0))
        {
            Card.Unsafe++;
            PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_INDEX;
            return;
        }
        Card.Reads[Argument]++;
        Card.Sector = Argument;
        Card.Words = 128;
        PRESENT |= SDHCI_PS_BUFFER_READ_ENABLE | SDHCI_PS_DATA_INHIBIT;
        PENDING |= SDHCI_INT_BUFFER_READ_READY;
    }
    if (Index == SDCMD_GO_IDLE_STATE)
    {
        Card.CardResets++;
        if (Card.CardResets > 1 && ((HC2 & (TUNING_BITS | SDHCI_HC2_UHS_MODE_MASK)) ||
            Fdo.HostHighSpeed || Fdo.CurrentClockKhz > SD_INIT_CLOCK_KHZ || Fdo.CurrentBusWidth != 1 ||
            !(ClockNow() & SDHCI_CLK_SD_CLK_ENABLE) || Argument))
            Card.Unsafe++;
        if (Card.CardResets == 2 && Card.Exit == NoReply && !SpuriousWakes)
            Card.Unsafe++;
        Card.Switching = Card.Busy = FALSE;
        Card.Verified = 0;
        SpuriousWakes = 0;
        Card.Csd[EMMC_EXT_CSD_HS_TIMING] = EMMC_TIMING_LEGACY;
    }
    if (Index == SDCMD_IO_SEND_OP_COND || (Index == SDCMD_SEND_IF_COND && Argument))
    {
        if (Card.CardResets > 1)
            Card.Unsafe++;
        PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT;
        return;
    }
    if (Index == SDCMD_SEND_OP_COND)
    {
        Card.OpConds++;
        if (Card.Exit == DeadCard && Card.CardResets >= 2)
        {
            PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT;
            return;
        }
        Response = MMC_OCR_BUSY | MMC_OCR_SECTOR_MODE;
    }
    if (Index == SDCMD_SELECT_CARD)
        Card.Selected++;
    if (Index == SDCMD_SET_BLOCKLEN)
        PENDING |= SDHCI_INT_CARD_REMOVAL;
    if (Index == SDCMD_ALL_SEND_CID)
    {
        Card.Identities++;
        Response = (Card.Exit == NewCid && Card.CardResets == 2) ? 0x10000 : 0;
    }
    if (Index == SDCMD_SEND_IF_COND)
    {
        PENDING |= SDHCI_INT_CARD_REMOVAL;
        Card.Words = 128;
        Card.ReadingCsd = TRUE;
        PRESENT |= SDHCI_PS_BUFFER_READ_ENABLE | SDHCI_PS_DATA_INHIBIT;
        PENDING |= SDHCI_INT_BUFFER_READ_READY;
    }
    if (Index == SDCMD_SWITCH_FUNC && (UCHAR)(Argument >> 16) == EMMC_EXT_CSD_HS_TIMING)
    {
        UCHAR Timing = Argument >> 8;

        Card.Switches++;
        if (Card.CardResets > 1)
            Card.Unsafe++;
        if (Timing == EMMC_TIMING_HIGH_SPEED)
        {
            Card.HighSwitches++;
            if (!Card.Verified || Card.Csd[EMMC_EXT_CSD_HS_TIMING] != EMMC_TIMING_LEGACY ||
                Fdo.HostHighSpeed || Fdo.CurrentClockKhz > 25000 || (HC2 & (TUNING_BITS | SDHCI_HC2_UHS_MODE_MASK)))
                Card.Unsafe++;
            Card.Verified = 0;
            if (Card.Exit == HighSwitch)
            {
                PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT;
                return;
            }
        }
        if (Timing == EMMC_TIMING_HS200 && Card.Fault == Refused)
        {
            RegisterFile[SDHCI_RESPONSE0 / 4] = CARD_READY | SD_STATUS_ERROR;
            PENDING |= SDHCI_INT_CMD_COMPLETE;
            return;
        }
        Card.Switching = TRUE;
        if (Timing == EMMC_TIMING_LEGACY)
        {
            Card.Exits++;
            if ((HC2 & SDHCI_HC2_UHS_MODE_MASK) != SDHCI_HC2_UHS_SDR104 ||
                !Fdo.HostHighSpeed || Fdo.CurrentClockKhz > 26000 ||
                (PRESENT & SDHCI_PS_DATA_INHIBIT) || (HC2 & TUNING_BITS))
                Card.Unsafe++;
            if (Card.Exit == NoSwitch)
            {
                PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT;
                return;
            }
        }
        if (PRESENT & SDHCI_PS_DATA_INHIBIT)
            Card.Unsafe++;
        if (Card.Fault == LostEntry && !Card.Exits)
        {
            PENDING |= SDHCI_INT_ERROR | SDHCI_INT_CMD_TIMEOUT;
            return;
        }
        Card.Busy = Card.Fault != BusyForever;
        PRESENT |= SDHCI_PS_DATA_INHIBIT;
        if (!(Timing == EMMC_TIMING_HS200 && Card.Fault == BadEntry) &&
            !(Timing == EMMC_TIMING_HIGH_SPEED && Card.Exit == HighRejected) &&
            !(Timing == EMMC_TIMING_LEGACY && Card.Exit == Rejected))
            Card.Csd[EMMC_EXT_CSD_HS_TIMING] = Timing;
    }
    if (Index == SDCMD_SEND_STATUS)
    {
        if (Argument != (1UL << 16))
            Card.Unsafe++;
        Response = EmmcStatus();
        if (SpuriousWakes)
            return;
        if (Card.Fault == SlowCommand && Card.Probes == 2)
        {
            RegisterFile[SDHCI_RESPONSE0 / 4] = Response;
            Card.DelayCommand = SpuriousWakes = 1;
            return;
        }
    }
    RegisterFile[SDHCI_RESPONSE0 / 4] = Response;
    PENDING |= SDHCI_INT_CMD_COMPLETE;
}

static VOID StartEmmc(enum TUNE_FAULT Fault, enum EXIT_FAULT Exit, ULONG Width)
{
    Start();
    ClockGlitch = LostCardEvent = FALSE;
    EmmcRun = TRUE;
    Fdo.UseMiniportDispatch = FALSE;
    RtlZeroMemory(&Card, sizeof(Card));
    Card.Fault = Fault;
    Card.Exit = Exit;
    Card.Width = Width;
    NextSector = 0;
    for (ULONG Sector = 1; Sector < RTL_NUMBER_OF(Card.Media); Sector++)
        for (ULONG Word = 0; Word < 128; Word++)
            Card.Media[Sector][Word] = (Sector << 16) | Word;
    if (Fault != LegacyOnly)
        Card.Csd[EMMC_EXT_CSD_DEVICE_TYPE] = EMMC_DEVICE_TYPE_HS200_18 | EMMC_DEVICE_TYPE_HS_52;
    if (Fault == NoWindow && Exit == ExitOk)
    {
        Card.Csd[EMMC_EXT_CSD_DEVICE_TYPE] |= EMMC_DEVICE_TYPE_HS400_18;
        Card.Csd[EMMC_EXT_CSD_STROBE_SUPPORT] = 1;
    }
    if (Exit == NoHighSpeed || Exit == SlowState)
        Card.Csd[EMMC_EXT_CSD_DEVICE_TYPE] &= ~EMMC_DEVICE_TYPE_HS_52;
    Card.Csd[EMMC_EXT_CSD_SEC_COUNT + 2] = 1;
    KeInitializeDpc(&Fdo.CommandDpc, CommandDpc, NULL);
    Fdo.InterruptObject = (PKINTERRUPT)&WorkerThreadObject;
    Fdo.HostCapabilities |= SDHCI_CAP_HIGH_SPEED | SDHCI_CAP_SLOT_TYPE_EMBEDDED;
    if (Width == 8)
        Fdo.HostCapabilities |= SDHCI_CAP_8BIT_SUPPORT;
    Fdo.HostCapabilities2 = SDHCI_CAP2_SDR104_SUPPORT;
}

static VOID EndEmmc(VOID)
{
    HOST_CHECK(!InterruptHolds && !InterruptLocked);
    HOST_CHECK_MSG(!Card.Unsafe, "unsafe command, fault %u exit %u", (unsigned)Card.Fault, (unsigned)Card.Exit);
    HOST_CHECK(!ClockGlitch && !Card.Busy);
    HOST_CHECK(!Card.EmptyReads);
    HOST_CHECK(!LostCardEvent);
    HOST_CHECK(!DeadAccesses);
    HOST_CHECK(Card.OpConds == Card.CardResets);
    HOST_CHECK(!Card.DelayCommand && !Card.DelayReady && !Card.DelayIdle);
    HOST_CHECK(Card.Identities == Card.CardResets - (Card.Exit == DeadCard));
    HOST_CHECK(Card.Selected == Card.Identities);
    HOST_CHECK(Child.RemoveLock.Common.IoCount == 1 && !Fdo.OutstandingRequestCount);
    EmmcRun = FALSE;
    Fdo.InterruptObject = NULL;
    TearDown();
}

static BOOLEAN RetryEmmc(enum TUNE_FAULT Fault, enum EXIT_FAULT Exit)
{
    return (Exit != ExitOk && Exit != NoHighSpeed) || Fault == StuckReset || Fault == LostEntry ||
           Fault == BusyForever || Fault == DatActive || Fault == EntryState || Fault == LegacyOnly;
}

static BOOLEAN LeaveHs200(enum TUNE_FAULT Fault)
{
    return Fault == NoWindow || Fault == NeverEnds || Fault == BadFinal ||
           Fault == BadState || Fault == FinalState || Fault >= ProbeCrc;
}

static VOID CheckEmmcTiming(PPDO_EXTENSION Pdo)
{
    BOOLEAN Retry = RetryEmmc(Card.Fault, Card.Exit);
    BOOLEAN Refusal = Card.Fault == BadEntry || Card.Fault == Refused;
    BOOLEAN Leave = LeaveHs200(Card.Fault);
    BOOLEAN High = (Leave || Refusal) && (Card.Exit == ExitOk || (Card.Exit >= HighSwitch && Card.Exit <= HighState));
    UCHAR Timing = Retry || Card.Exit == NoHighSpeed ? EMMC_TIMING_LEGACY : High ? EMMC_TIMING_HIGH_SPEED : EMMC_TIMING_HS200;

    HOST_CHECK(Card.HighSwitches == High);
    HOST_CHECK(Card.HighChecks == (High && (Card.Exit == ExitOk || Card.Exit >= HighTimeout)));
    HOST_CHECK(Card.Exit != HighClock || Card.ClockFailed);
    HOST_CHECK(!Refusal || Card.SlowChecks == 1 + (Card.Exit == NoHighSpeed || Retry));
    HOST_CHECK(!Leave || (Retry && !High) || Card.ExitChecked);
    HOST_CHECK(Card.Fault != NoWindow || Card.Attempts == 2);
    HOST_CHECK(!Refusal || !Card.Attempts);
    HOST_CHECK(Card.Csd[EMMC_EXT_CSD_HS_TIMING] == Timing && Pdo->ExtCsd[EMMC_EXT_CSD_HS_TIMING] == Timing);
    HOST_CHECK(Fdo.HostHighSpeed == (Timing != EMMC_TIMING_LEGACY));
    HOST_CHECK(!!(Registers[SDHCI_HOST_CONTROL] & SDHCI_HC_HIGH_SPEED) == Fdo.HostHighSpeed);
    HOST_CHECK(Fdo.CurrentClockKhz == EmmcClock(Timing));
    HOST_CHECK((HC2 & TUNING_BITS) == (Timing == EMMC_TIMING_HS200 ? SDHCI_HC2_SAMPLING_CLK_SELECT : 0));
    HOST_CHECK(Card.Verified && (Timing != EMMC_TIMING_HS200 || Card.Probes == 2));
    HOST_CHECK(Timing != EMMC_TIMING_LEGACY || Card.SlowChecks);
}

static VOID WakeEmmc(enum TUNE_FAULT Fault, enum EXIT_FAULT Exit, ULONG Attempts, BOOLEAN Buffered, BOOLEAN Poll)
{
    REQUEST First, Canceled, During = { 0 }, After;
    BOOLEAN Failed = Exit == DeadCard || Exit == NewCid || Exit == BadRetry;
    BOOLEAN Retry = RetryEmmc(Fault, Exit);
    ULONG Signals = SDHCI_INT_BUFFER_READ_READY | SDHCI_INT_ERROR |
                    SDHCI_INT_CMD_ERROR_MASK | SDHCI_INT_DATA_ERROR_MASK;

    StartEmmc(Fault, Exit, Buffered ? 4 : 8);
    if (Poll)
        Fdo.InterruptObject = NULL;
    Card.Buffered = Buffered;
    SendSystem(PowerSystemSleeping3);
    Settle();
    Submit(&First);
    Submit(&Canceled);
    Settle();
    HOST_CHECK(!First.Done && !Canceled.Done);
    if (!Canceled.Done)
        IoCancelIrp(Canceled.Irp);
    HOST_CHECK(Canceled.Done && Canceled.Status == STATUS_CANCELLED);
    Card.During = &During;
    Card.SubmitAt = Attempts ? SDCMD_SEND_TUNING_BLOCK_MMC : SDCMD_GO_IDLE_STATE;
    SendSystem(PowerSystemWorking);
    Settle();
    HOST_CHECK(SystemDone && !Asked.Used && SystemStatus == STATUS_SUCCESS);
    HOST_CHECK_MSG(Card.Attempts == Attempts, "fault %u exit %u, %u attempts", (unsigned)Fault, (unsigned)Exit, Card.Attempts);
    HOST_CHECK(Card.Blocks == Attempts * ((Fault == LastBlock || Fault == NeverEnds || Fault == Expired) ? 40 : 1));
    HOST_CHECK(Card.CardResets == 1 + Retry);
    HOST_CHECK(!Attempts || (Card.Signals & Signals) == Signals);
    HOST_CHECK(!Attempts || Poll || Card.Interrupts);
    HOST_CHECK(!Attempts || Card.EntryChecked);
    HOST_CHECK(!Attempts || (Card.Signals == SignalsNow()));
    HOST_CHECK(!Attempts || !(HC2 & SDHCI_HC2_EXEC_TUNING));
    HOST_CHECK(!Buffered || Card.PortReads == Card.Width * 4 * Attempts);
    HOST_CHECK(Card.Resets == (Fault == NeverEnds || Fault == NoWindow ? 2 :
                               Attempts == 2 || Fault == StuckReset ? 1 : 0) + (Retry && Attempts));
    HOST_CHECK(Card.Switches == (Fault == DatActive || Fault == LegacyOnly ? 0 :
                                 LeaveHs200(Fault) && Exit != NoClock ? 2 : 1) + Card.HighSwitches);
    SpuriousWakes = 0;
    Submit(&After);
    Settle();
    HOST_CHECK(First.Done && After.Done && During.Done && !Card.During);
    HOST_CHECK(!Card.Reads[2] && Canceled.Status == STATUS_CANCELLED);
    if (Failed)
    {
        HOST_CHECK(First.Status == STATUS_SD_CARD_REMOVED && After.Status == STATUS_SD_CARD_REMOVED);
        HOST_CHECK(During.Status == STATUS_SD_CARD_REMOVED);
        HOST_CHECK(!Executed && !Child.Present && Child.ReportedMissing);
        HOST_CHECK(!Card.Reads[1] && !Card.Reads[3] && !Card.Reads[4]);
    }
    else
    {
        HOST_CHECK(First.Status == STATUS_SUCCESS && During.Status == STATUS_SUCCESS && After.Status == STATUS_SUCCESS);
        HOST_CHECK(!Card.During && Executed == 3 && Child.Present);
        CheckEmmcTiming(&Child);
        HOST_CHECK(Card.Reads[1] == 1 && Card.Reads[3] == 1 && Card.Reads[4] == 1);
        HOST_CHECK(First.Packet.Information == sizeof(First.Data) && !memcmp(First.Data, Card.Media[1], sizeof(First.Data)));
        HOST_CHECK(During.Packet.Information == sizeof(During.Data) && !memcmp(During.Data, Card.Media[3], sizeof(During.Data)));
        HOST_CHECK(After.Packet.Information == sizeof(After.Data) && !memcmp(After.Data, Card.Media[4], sizeof(After.Data)));
        HOST_CHECK(Fdo.CurrentBusWidth == Card.Width && Child.TotalSectors == 65536);
        HOST_CHECK(!(Fdo.CommandInterruptStatus & (SDHCI_INT_BUFFER_READ_READY | SDHCI_INT_ERROR_MASK)));
    }
    EndEmmc();
}

static VOID StartCard(enum TUNE_FAULT Fault, enum EXIT_FAULT Exit)
{
    PPDO_EXTENSION Pdo;
    NTSTATUS Status;
    BOOLEAN Failed = Exit == DeadCard || Exit == BadRetry;
    BOOLEAN Retry = RetryEmmc(Fault, Exit);

    StartEmmc(Fault, Exit, 8);
    Card.Buffered = TRUE;
    RemoveEntryList(&Child.ListEntry);
    PRESENT = SDHCI_PS_CARD_INSERTED | SDHCI_PS_CARD_STATE_STABLE;
    SdBusEnableRuntimeInterrupts(&Fdo);
    RegisterFile[SDHCI_INT_STATUS_ENABLE / 4] = SignalsNow() | SDHCI_INT_CARD_INSERTION | SDHCI_INT_CARD_REMOVAL;
    Status = SdBusEnumerateInsertedCard(&Fdo, FALSE, FALSE);
    HOST_CHECK(NT_SUCCESS(Status) == !Failed);
    HOST_CHECK(IsListEmpty(&Fdo.ChildPdoList) == Failed && Fdo.ChildPdoCount == !Failed);
    HOST_CHECK(Card.CardResets == 1 + Retry);
    HOST_CHECK((!Card.Blocks || Card.Interrupts) && Card.PortReads == Card.Blocks * 32);
    if (!IsListEmpty(&Fdo.ChildPdoList))
    {
        Pdo = CONTAINING_RECORD(Fdo.ChildPdoList.Flink, PDO_EXTENSION, ListEntry);
        HOST_CHECK(Pdo->Present && Card.Verified);
        CheckEmmcTiming(Pdo);
        RemoveEntryList(&Pdo->ListEntry);
        IoDeleteDevice(Pdo->Common.Self);
    }
    EndEmmc();
}

static VOID TestTuning(VOID)
{
    enum EXIT_FAULT Exit;
    enum TUNE_FAULT Fault;

    StartCard(Refused, ExitOk);
    StartCard(BadEntry, ExitOk);
    StartCard(NoWindow, ExitOk);
    StartCard(Refused, HighSwitch);
    StartCard(BadFinal, HighTimeout);
    StartCard(ProbeTimeout, ExitOk);
    StartCard(BadFinal, ExitOk);
    for (Exit = HighSwitch; Exit <= NoHighSpeed; Exit++)
        StartCard(NoWindow, Exit);
    StartCard(Clean, ExitOk);
    StartCard(LostEntry, ExitOk);
    StartCard(LegacyOnly, ExitOk);
    StartCard(BusyForever, ExitOk);
    StartCard(NoWindow, SlowState);
    StartCard(BadFinal, DeadCard);
    StartCard(BadFinal, BadRetry);
    StartCard(NoWindow, Rejected);
    StartCard(BadFinal, NoSwitch);
    WakeEmmc(Clean, ExitOk, 1, TRUE, FALSE);
    WakeEmmc(Clean, ExitOk, 1, FALSE, TRUE);
    WakeEmmc(LastBlock, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(HeldReady, ExitOk, 1, TRUE, FALSE);
    WakeEmmc(Expired, ExitOk, 1, FALSE, TRUE);
    WakeEmmc(SlowReady, ExitOk, 1, FALSE, TRUE);
    WakeEmmc(SlowIdle, ExitOk, 1, FALSE, TRUE);
    WakeEmmc(SlowCommand, ExitOk, 1, FALSE, TRUE);
    WakeEmmc(EntryCrc, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(EntrySilent, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(EntryCardCrc, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(EntryState, ExitOk, 0, FALSE, FALSE);
    WakeEmmc(Refused, ExitOk, 0, FALSE, FALSE);
    WakeEmmc(Refused, HighSwitch, 0, FALSE, FALSE);
    WakeEmmc(BadFinal, HighTimeout, 1, FALSE, FALSE);
    WakeEmmc(BusyForever, ExitOk, 0, FALSE, FALSE);
    WakeEmmc(BadState, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(FinalState, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(DatActive, ExitOk, 0, FALSE, FALSE);
    WakeEmmc(MissOnce, ExitOk, 2, FALSE, FALSE);
    for (Fault = ProbeCrc; Fault <= FinalEnd; Fault++)
        WakeEmmc(Fault, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(NoReady, ExitOk, 2, FALSE, TRUE);
    WakeEmmc(ReadyAndError, ExitOk, 2, FALSE, TRUE);
    WakeEmmc(ReadyAndError, ExitOk, 2, FALSE, FALSE);
    WakeEmmc(LateError, ExitOk, 2, TRUE, FALSE);
    WakeEmmc(StuckData, ExitOk, 2, FALSE, TRUE);
    WakeEmmc(StuckReset, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(NeverEnds, ExitOk, 2, FALSE, FALSE);
    WakeEmmc(BadEntry, ExitOk, 0, FALSE, FALSE);
    WakeEmmc(LostEntry, ExitOk, 0, FALSE, FALSE);
    WakeEmmc(LegacyOnly, ExitOk, 0, FALSE, FALSE);
    WakeEmmc(BadFinal, ExitOk, 1, FALSE, FALSE);
    WakeEmmc(BadFinal, NoSwitch, 1, FALSE, FALSE);
    for (Exit = ExitOk; Exit <= NoHighSpeed; Exit++)
        WakeEmmc(NoWindow, Exit, 2, FALSE, FALSE);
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
    TestTuning();
    return HOST_CHECK_DONE();
}
