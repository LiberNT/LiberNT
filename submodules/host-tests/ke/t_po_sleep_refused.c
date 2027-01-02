/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device that refuses the query does not keep the system awake
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ex/extimer.c"
#include "ntos/po/sleep.c"
#include "ntos/po/podevice.c"
#include "ntos/po/poshutdown.c"
#include <setjmp.h>
#include <pthread.h>
#include <hostrt.h>
#include <libernt/drivers/acpitime.h>
#include "drivers/acpi/acpitime/acpitime.c"

static DEVICE_NODE RootNode, Nodes[7];
static DEVICE_OBJECT Devices[7], PowerRoot;
static ULONG NodeCount = 3;
static ULONG HeldIndex;
static BOOLEAN ChangePath;
static enum { NoStackChange, StartAtQuery, StartAtWake, RemoveAtSet, RemoveAtWake, AttachAtQuery, AttachAtSet,
              ReplaceAtSet, AttachAtWake, AttachAtPeer, FailGrowth } Change;
static DEVICE_OBJECT Filter;
static PDEVICE_OBJECT Filtered;
static ULONG FilterCalls, Resized;
static ULONG ErrorIndex, ErrorHits;
static NTSTATUS DriverError;
static BOOLEAN FailRoot, StopAfterRequest;
ERESOURCE IopDeviceTreeResource;
static ULONG Refusing;
static POWER_ACTION Expected;
static BOOLEAN CheckReasons;
static SYSTEM_POWER_STATE Previous;
static DEVICE_OBJECT Target;
static POWER_ACTION DeviceAction;
static DEVICE_POWER_STATE DeviceState;
static UCHAR DeviceMinor;
static PIRP Held;
static sigjmp_buf Shutdown;
static enum { NoRace, InQuery, InSet, Asleep, InWake, Refused, Cancelled, EntryFailed } Phase;
static pthread_barrier_t Rendezvous;
static pthread_t ShutdownThread;
static BOOLEAN Started, Waited;
static ULONG PowerDowns;
static _Thread_local BOOLEAN ShuttingDown;

PDEVICE_NODE IopRootDeviceNode;
POP_POWER_ACTION PopAction;
SYSTEM_POWER_CAPABILITIES PopCapabilities;
BOOLEAN PopAoAc;
PCALLBACK_OBJECT PowerStateCallback;
ULONG KeProcessorCount = 1;
static LONG PortHeld;

BOOLEAN NTAPI PsWin32CalloutsEstablished(VOID) { return FALSE; }
VOID NTAPI KdpPortLock(VOID) { PortHeld++; }
VOID NTAPI KdpPortUnlock(VOID) { PortHeld--; }

/* The clock may poll the debugger's adapter at any time, so its state changes only with the port held */
static NTSTATUS Transfer(BOOLEAN Sleeping)
{
    HOST_CHECK(Sleeping && PortHeld == 1);
    return STATUS_SUCCESS;
}

static const KD_LINK Link = { .Save = Transfer, .Restore = Transfer };
const KD_LINK *KdpDebugLink = &Link;

VOID NTAPI ExNotifyCallback(PCALLBACK_OBJECT Callback, PVOID Argument1, PVOID Argument2) { (void)Callback; (void)Argument1; (void)Argument2; }
BOOLEAN NTAPI ExAcquireTimeRefreshLock(BOOLEAN Wait) { (void)Wait; return FALSE; }
VOID NTAPI PopFlushVolumes(BOOLEAN Wait) { (void)Wait; }
ULONG NTAPI IoPnPDeliverServicePowerNotification(POWER_ACTION PowerOperation, ULONG PowerNotificationCode, ULONG PowerNotificationData, BOOLEAN Synchronous) { return 0; }
BOOLEAN NTAPI PopLockConsoleOnWake(VOID) { return FALSE; }
VOID NTAPI PopPpmResumeFromSystemState(SYSTEM_POWER_STATE SystemState) { (void)SystemState; }

BOOLEAN NTAPI PopHiberIsReady(VOID) { return TRUE; }
NTSTATUS NTAPI PopHiberPrepare(PVOID *Context) { *Context = NULL; return STATUS_SUCCESS; }
VOID NTAPI PopHiberInvalidate(VOID) {}
VOID NTAPI PopHiberRelease(VOID) {}
VOID NTAPI MmPrepareHibernation(VOID) {}
VOID NTAPI MmCompleteHibernation(VOID) {}

VOID NTAPI KdpLogWatchdogDisable(VOID)
{
    if (Phase != NoRace && !Waited)
        siglongjmp(Shutdown, 1);
    HOST_CHECK(!PopAction.IrpMinor && !PopShutdownListAvailable);
}
VOID NTAPI IoShutdownSystem(ULONG Pass) {}

BOOLEAN NTAPI IoSetThreadHardErrorMode(BOOLEAN EnableHardErrors)
{
    BOOLEAN Previous = !PsGetCurrentThread()->HardErrorsAreDisabled;

    PsGetCurrentThread()->HardErrorsAreDisabled = !EnableHardErrors;
    return Previous;
}

PEPROCESS NTAPI PsGetNextProcess(PEPROCESS Process)
{
    HOST_CHECK_MSG(PsGetCurrentThread()->HardErrorsAreDisabled, "a disk error of the shutdown would wait for an answer from a held process");
    return NULL;
}
NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_ACCESS_DENIED; }
VOID NTAPI CmShutdownSystem(VOID) {}
VOID NTAPI KdShutdownBootLog(VOID) {}
VOID NTAPI KdStopPrintWriter(VOID) {}
VOID NTAPI CcShutdownSystem(VOID) {}
VOID MmShutdownSystem(ULONG Pass) {}
BOOLEAN NTAPI KeFreezeExecution(PKTRAP_FRAME Trap, PKEXCEPTION_FRAME Exception) { return TRUE; }

VOID NTAPI HalReturnToFirmware(FIRMWARE_REENTRY Action)
{
    HOST_CHECK(Action == HalPowerDownRoutine);
    ++PowerDowns;
    siglongjmp(Shutdown, 1);
}

static PVOID RunShutdown(PVOID Context)
{
    ShuttingDown = TRUE;
    PsGetCurrentThread()->HardErrorsAreDisabled = FALSE;
    if (sigsetjmp(Shutdown, 0) == 0)
    {
        PopShutdownSystem(PowerActionShutdownOff);
        HOST_CHECK(FALSE);
    }
    ShuttingDown = FALSE;
    if (Phase != NoRace && !Waited)
        pthread_barrier_wait(&Rendezvous);
    return NULL;
}

static VOID StartShutdown(VOID)
{
    if (Started)
        return;
    Started = TRUE;
    if (pthread_create(&ShutdownThread, NULL, RunShutdown, NULL))
        HostFail("Cannot start the shutdown thread");
    pthread_barrier_wait(&Rendezvous);
    HOST_CHECK(Waited && !PowerDowns && PopShutdownListAvailable);
    if (Waited && KeGetCurrentIrql() == PASSIVE_LEVEL)
        HOST_CHECK(PopShutdownSystem(PowerActionShutdownReset) == STATUS_SUCCESS);
}

static CHAR Steps[160];

static VOID Step(CHAR Device, CHAR What, ULONG State)
{
    SIZE_T Length = strlen(Steps);
    int Written = snprintf(Steps + Length, sizeof(Steps) - Length, "%s%c%c%u", Length ? " " : "", Device, What, (unsigned)State);

    HOST_CHECK(Written > 0 && (SIZE_T)Written < sizeof(Steps) - Length);
}

VOID NTAPI IopSleepIommu(VOID) { Step('I', 's', 3); }
VOID NTAPI IopWakeIommu(VOID) { Step('I', 's', 0); }

NTSTATUS IopTraverseDeviceTree(PDEVICETREE_TRAVERSE_CONTEXT Context)
{
    ULONG i;

    if (Context->Action(&RootNode, Context->Context) == STATUS_UNSUCCESSFUL)
        return STATUS_SUCCESS;
    for (i = 0; i < NodeCount; i++)
    {
        NTSTATUS Status = Context->Action(&Nodes[i], Context->Context);
        if (Status == STATUS_UNSUCCESSFUL)
            break;
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT NTAPI IoGetAttachedDeviceReference(PDEVICE_OBJECT DeviceObject)
{
    if (Filtered && Filtered == DeviceObject)
        DeviceObject = &Filter;
    ObReferenceObject(DeviceObject);
    return DeviceObject;
}

NTSTATUS NTAPI IopGetSystemPowerDeviceObject(PDEVICE_OBJECT *DeviceObject)
{
    *DeviceObject = RootNode.PhysicalDeviceObject;
    return *DeviceObject ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE;
}

NTSTATUS PopSendSetSystemPowerState(PDEVICE_OBJECT Device, SYSTEM_POWER_STATE State, POWER_ACTION Action, ULONG Context)
{
    HOST_CHECK(Device == &PowerRoot);
    return STATUS_INSUFFICIENT_RESOURCES;
}

VOID NTAPI IoCleanupIrp(PIRP Irp)
{
    HOST_CHECK(!Held && !Irp->MdlAddress && !Irp->Tail.Overlay.IrpExtension);
}

static ULONG Policy = 1, Seconds[2], Clears, Sets, Disables, RefuseTimer;
static BOOLEAN CancelDuringSleep, PassDeadline, AlarmOn, WaitPending, RefuseWait;
static BOOLEAN FailClear, Late, ClockOff, BadPolicy;
static BOOLEAN ExpireAtQuery, AdjustDeadline, WakeEarly, InvalidReadback, FailAllocation;
static enum { WakeNever, WakeAtQuery, WakeAtSet, WakeAtFreeze, WakeAsleep, WakeAtResume } ReportAt;
static SYSTEM_POWER_STATE ReportState;
static ULONG ExpectedSeconds;
static ULONGLONG AlarmTime;
static EXP_TIMER First, Second;
static DEVICE_OBJECT AlarmDevice;
static FILE_OBJECT AlarmFile;
static union { IRP Irp; UCHAR Bytes[sizeof(IRP) + 2 * sizeof(IO_STACK_LOCATION)]; } WaitRequest;
static PIRP WakeRequest;
HAL_PRIVATE_DISPATCH HalPrivateDispatchTable;

static VOID NTAPI SetAlarm(ULONGLONG Ac, ULONGLONG Dc)
{
    HOST_CHECK(Ac == Dc && !AlarmOn);
    AlarmTime = Ac;
}

static VOID NTAPI EnableAlarm(BOOLEAN Enable)
{
    HOST_CHECK(Enable != AlarmOn);
    AlarmOn = Enable;
    if (!Enable)
        ++Disables;
}

BOOLEAN NTAPI PopReadPowerSetting(LPCGUID Setting, PVOID Value, ULONG Length)
{
    HOST_CHECK(Length == sizeof(ULONG));
    *(PULONG)Value = Policy;
    return TRUE;
}

NTSTATUS NTAPI IoGetDeviceInterfaces(const GUID *Guid, PDEVICE_OBJECT Device, ULONG Flags, PWSTR *List)
{
    *List = ExAllocatePoolWithTag(PagedPool, 3 * sizeof(WCHAR), 'tseT');
    (*List)[0] = PopCapabilities.WakeAlarmPresent ? 'A' : 0;
    (*List)[1] = (*List)[2] = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING Name, ACCESS_MASK Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    *File = &AlarmFile;
    ObReferenceObject(*File);
    *Device = &AlarmDevice;
    AlarmDevice.StackSize = 2;
    return STATUS_SUCCESS;
}

static PCALLBACK_FUNCTION PowerCallback;
static PVOID CallbackContext;
static ULONG ClockReads;

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Pdo, const GUID *Guid, PUNICODE_STRING Name, PUNICODE_STRING LinkName)
{
    RtlZeroMemory(LinkName, sizeof(*LinkName));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ExCreateCallback(PCALLBACK_OBJECT *Object, POBJECT_ATTRIBUTES Attributes, BOOLEAN Create, BOOLEAN Multiple)
{
    *Object = (PCALLBACK_OBJECT)&AlarmDevice;
    ObReferenceObject(*Object);
    return STATUS_SUCCESS;
}

PVOID NTAPI ExRegisterCallback(PCALLBACK_OBJECT Object, PCALLBACK_FUNCTION Routine, PVOID Context)
{
    PowerCallback = Routine;
    CallbackContext = Context;
    return Context;
}

VOID NTAPI ExUnregisterCallback(PVOID Registration)
{
    HOST_CHECK(Registration == CallbackContext);
    PowerCallback = NULL;
}

static VOID TestNotification(VOID)
{
    DRIVER_OBJECT Driver = {0};
    PACPITIME_DEVICE_EXTENSION Extension;

    HOST_CHECK(AcpiTimeAddDevice(&Driver, &AlarmDevice) == STATUS_SUCCESS);
    Extension = Driver.DeviceObject->DeviceExtension;
    Extension->Started = TRUE;
    HOST_CHECK(PowerCallback != NULL);
    if (PowerCallback)
        PowerCallback(CallbackContext, (PVOID)PO_CB_SYSTEM_STATE_LOCK, NULL);
    ClockOff = TRUE;
    AcpiTimeNotification(Extension, 2);
    HostRunWorkItems();
    HOST_CHECK(!ClockReads);
    ClockOff = FALSE;
    if (PowerCallback)
        PowerCallback(CallbackContext, (PVOID)PO_CB_SYSTEM_STATE_LOCK, (PVOID)1);
    HostRunWorkItems();
    HOST_CHECK(ClockReads == 1 && !Extension->WorkCount && Extension->RemoveLock.Common.IoCount == 1);
    if (PowerCallback)
        ExUnregisterCallback(Extension);
    IoDetachDevice(&AlarmDevice);
    IoDeleteDevice(Driver.DeviceObject);
}

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT Device, ULONG Type, ACCESS_MASK Access, PHANDLE Key)
{
    return STATUS_NOT_SUPPORTED;
}

static ULONG IoCode;
static PVOID IoInput, IoOutput;
static PIO_STATUS_BLOCK IoResult;
static union { IRP Irp; UCHAR Bytes[sizeof(IRP) + sizeof(IO_STACK_LOCATION)]; } Control;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InLength,
                                        PVOID Output, ULONG OutLength, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Result)
{
    HOST_CHECK(Device == &AlarmDevice && KeGetCurrentIrql() == PASSIVE_LEVEL);
    IoCode = Code;
    IoInput = Input;
    IoOutput = Output;
    IoResult = Result;
    HostInitializeIrp(&Control.Irp, sizeof(Control), 1);
    return &Control.Irp;
}

static NTSTATUS SystemRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp);

static VOID QueueDevice(UCHAR Minor, DEVICE_POWER_STATE State, POWER_ACTION Action)
{
    POWER_STATE Power;
    KIRQL Irql;
    NTSTATUS Status;

    Power.DeviceState = State;
    DeviceState = State;
    DeviceMinor = Minor;
    DeviceAction = Action;
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    Status = PoRequestPowerIrp(&Target, Minor, Power, NULL, NULL, NULL);
    KeLowerIrql(Irql);
    HOST_CHECK(Status == STATUS_PENDING);
}

static VOID CheckPower(PIO_STACK_LOCATION Stack)
{
    SYSTEM_POWER_STATE State = Stack->Parameters.Power.State.SystemState;
    SYSTEM_POWER_STATE_CONTEXT Context = Stack->Parameters.Power.SystemPowerStateContext;
    DEVICE_POWER_STATE D;

    HOST_CHECK(Context.TargetSystemState == State);
    HOST_CHECK(Context.EffectiveSystemState == State);
    HOST_CHECK(Context.CurrentSystemState == Previous);
    if (State == PowerSystemWorking)
        return;

    HOST_CHECK(HostRunWorkItems() == 1);
    for (D = PowerDeviceD0; D < PowerDeviceD3; ++D)
    {
        QueueDevice(Stack->MinorFunction, D, D == PowerDeviceD0 ? PowerActionNone : Expected);
        HOST_CHECK(HostRunWorkItems() == 1);
    }
    QueueDevice(Stack->MinorFunction, PowerDeviceD3, Expected);
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    PACPITIME_TIMER_SET Set = IoInput;
    PACPITIME_TIMER_INFORMATION Get = IoOutput;
    PACPITIME_DEVICE_INFORMATION Info = IoOutput;
    ULONG Timer;

    if (Device == &Target)
    {
        PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

        HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
        HOST_CHECK(Stack->MinorFunction == DeviceMinor);
        HOST_CHECK(Stack->Parameters.Power.Type == DevicePowerState);
        HOST_CHECK(Stack->Parameters.Power.State.DeviceState == DeviceState);
        HOST_CHECK(Stack->Parameters.Power.SystemContext == 0);
        HOST_CHECK_MSG(Stack->Parameters.Power.ShutdownType == DeviceAction, "minor %u D%u action %u expected %u",
                       (unsigned)DeviceMinor, (unsigned)(DeviceState - PowerDeviceD0),
                       (unsigned)Stack->Parameters.Power.ShutdownType, (unsigned)DeviceAction);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        HOST_CHECK(Stack->CompletionRoutine(Device, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
        return STATUS_SUCCESS;
    }
    if (Irp != &Control.Irp)
        return SystemRequest(Device, Irp);
    Timer = IoInput ? *(PULONG)IoInput : 0;

    if (IoCode == IOCTL_ACPI_EVAL_METHOD)
    {
        PACPI_EVAL_INPUT_BUFFER Input = IoInput;
        PACPI_EVAL_OUTPUT_BUFFER Output = IoOutput;
        if (!Input || !Output)
            return STATUS_INVALID_PARAMETER;
        if (Input->MethodNameAsUlong == ACPITIME_METHOD('_', 'G', 'R', 'T'))
        {
            ACPITIME_TIME_INFORMATION Time = {.Year = 2026, .Month = 12, .Day = 28, .Valid = TRUE};

            ++ClockReads;
            if (ClockOff)
                return STATUS_ACPI_INVALID_DATA;
            Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
            Output->Length = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + ACPI_METHOD_ARGUMENT_LENGTH(sizeof(Time));
            Output->Count = 1;
            ACPI_METHOD_SET_ARGUMENT_BUFFER(Output->Argument, &Time, sizeof(Time));
            IoResult->Information = Output->Length;
            return STATUS_SUCCESS;
        }
        HOST_CHECK(Input->MethodNameAsUlong == ACPITIME_METHOD('_', 'G', 'C', 'P'));
        Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
        Output->Length = sizeof(*Output);
        Output->Count = 1;
        ACPI_METHOD_SET_ARGUMENT_INTEGER(Output->Argument, ACPITIME_CAP_REAL_TIME);
        IoResult->Information = sizeof(*Output);
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Device == &AlarmDevice && Irp == &Control.Irp && Timer < 2);
    if (Timer >= RTL_NUMBER_OF(Seconds))
        return STATUS_INVALID_PARAMETER;
    IoResult->Information = 0;
    switch (IoCode)
    {
        case IOCTL_ACPITIME_QUERY_INFORMATION:
            Info->Version = ACPITIME_DRIVER_INTERFACE_VERSION;
            Info->Capabilities = ACPITIME_CAP_AC_WAKE | ACPITIME_CAP_DC_WAKE;
            IoResult->Information = sizeof(*Info);
            break;
        case IOCTL_ACPITIME_SET_TIMER:
            if (!Set)
                return STATUS_INVALID_PARAMETER;
            if (Set->Value == ACPITIME_TIMER_DISABLED)
                ++Disables;
            else
            {
                HOST_CHECK(WaitPending && Set->Policy == 0 && Set->Value == ExpectedSeconds);
                if (Timer + 1 == RefuseTimer)
                    return STATUS_IO_DEVICE_ERROR;
                ++Sets;
            }
            Seconds[Timer] = Set->Value;
            break;
        case IOCTL_ACPITIME_GET_TIMER:
            Get->Timer = Timer;
            Get->Value = InvalidReadback ? MAXULONG : Seconds[Timer];
            Get->Policy = BadPolicy ? MAXULONG : 0;
            Get->Status = 0;
            IoResult->Information = sizeof(*Get);
            break;
        case IOCTL_ACPITIME_CLEAR_STATUS:
            ++Clears;
            if (FailClear && Disables)
                return STATUS_IO_DEVICE_ERROR;
            break;
        default:
            HOST_CHECK(FALSE);
            return STATUS_INVALID_DEVICE_REQUEST;
    }
    return STATUS_SUCCESS;
}

static VOID CompleteWait(NTSTATUS Status)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(WakeRequest);
    WakeRequest->IoStatus.Status = Status;
    HOST_CHECK(Stack->CompletionRoutine(&AlarmDevice, WakeRequest, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
    WaitPending = FALSE;
}

BOOLEAN NTAPI IoCancelIrp(PIRP Irp)
{
    HOST_CHECK(Irp == WakeRequest);
    if (!WaitPending)
        return FALSE;
    CompleteWait(STATUS_CANCELLED);
    return TRUE;
}

static VOID SetWake(PEXP_TIMER Timer, ULONGLONG Due)
{
    KIRQL Irql;
    KeAcquireSpinLock(&Timer->Lock, &Irql);
    Timer->KeTimer.Header.Inserted = Due != 0;
    Timer->KeTimer.DueTime.QuadPart = Due;
    ExpSetWakeTimer(Timer, Due != 0);
    KeReleaseSpinLock(&Timer->Lock, Irql);
}

static NTSTATUS TrySleep(VOID)
{
    LONG References = HostObjectReferences;
    NTSTATUS Status;
    RtlZeroMemory(Steps, sizeof(Steps));
    Sets = Disables = Clears = 0;
    AlarmTime = 0;
    Seconds[0] = Seconds[1] = ACPITIME_TIMER_DISABLED;
    HostSetInterruptTime(10000000);
    Refusing = 0;
    Expected = PowerActionSleep;
    Status = PopSleepSystem(PowerActionSleep, PowerSystemSleeping3, 0);
    HOST_CHECK(!AlarmOn && !WaitPending && !WakeRequest && KeReadStateEvent(&PopSleepFinished));
    HOST_CHECK(Seconds[0] == ACPITIME_TIMER_DISABLED && Seconds[1] == ACPITIME_TIMER_DISABLED);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(!!strstr(Steps, "Zz3") == NT_SUCCESS(Status));
    return Status;
}

static VOID Report(ULONG Where)
{
    KIRQL Irql;

    if (ReportAt != Where)
        return;
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    PopReportWake(ReportState);
    KeLowerIrql(Irql);
}

static VOID TestWakeReports(VOID)
{
    static const SYSTEM_POWER_STATE States[] = {PowerSystemUnspecified, PowerSystemWorking, PowerSystemSleeping2,
                                                PowerSystemSleeping3, PowerSystemHibernate, PowerSystemShutdown};
    BOOLEAN CallsOff;
    ULONG i;

    for (ReportAt = WakeNever; ReportAt <= WakeAtResume; ++ReportAt)
    {
        for (i = 0; i < RTL_NUMBER_OF(States); ++i)
        {
            ReportState = States[i];
            CallsOff = (ReportAt == WakeAtSet || ReportAt == WakeAtFreeze) && ReportState >= PowerSystemSleeping3;
            HOST_CHECK(TrySleep() == (CallsOff ? STATUS_CANCELLED : STATUS_SUCCESS));
            HOST_CHECK_MSG(!strcmp(Steps, !CallsOff ? "Cq3 Aq3 Bq3 Cs3 As3 Bs3 Is3 Zz3 Is0 As0 Bs0 Cs0" : ReportAt == WakeAtSet ?
                                   "Cq3 Aq3 Bq3 Cs3 As3 Bs3 As0 Bs0 Cs0" : "Cq3 Aq3 Bq3 Cs3 As3 Bs3 Is3 Is0 As0 Bs0 Cs0"),
                           "report %u for S%d: %s", (unsigned)ReportAt, (int)ReportState - PowerSystemWorking, Steps);
        }
    }
    ReportAt = WakeNever;
}

static VOID TestAlarms(VOID)
{
    PopStateHandlers[PowerStateSleeping3].RtcWake = TRUE;
    PopCapabilities.RtcWake = PowerSystemSleeping3;
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && !AlarmTime && !Disables);
    SetWake(&First, 90000000);
    SetWake(&Second, 30000001);
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && AlarmTime == 30000001 && Disables == 1);
    SetWake(&Second, 0);
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && AlarmTime == 90000000 && Disables == 1);
    SetWake(&Second, 10000000);
    HOST_CHECK(TrySleep() == STATUS_CANCELLED && !AlarmTime);
    SetWake(&Second, 30000001);
    ExpireAtQuery = TRUE;
    HOST_CHECK(TrySleep() == STATUS_CANCELLED && !AlarmTime);
    ExpireAtQuery = FALSE;
    SetWake(&Second, 30000001);
    AdjustDeadline = TRUE;
    HOST_CHECK(TrySleep() == STATUS_CANCELLED && Disables == 1);
    AdjustDeadline = FALSE;
    SetWake(&Second, 30000001);
    PassDeadline = TRUE;
    HOST_CHECK(TrySleep() == STATUS_CANCELLED && Disables == 1);
    PassDeadline = FALSE;
    Late = TRUE;
    HOST_CHECK(TrySleep() == STATUS_CANCELLED && Disables == 1);
    Late = FALSE;
    CancelDuringSleep = TRUE;
    HOST_CHECK(TrySleep() == STATUS_CANCELLED && Disables == 1);
    CancelDuringSleep = FALSE;
    SetWake(&Second, 30000001);
    PopCapabilities.WakeAlarmPresent = TRUE;
    ExpectedSeconds = 3;
    WakeEarly = TRUE;
    HOST_CHECK(TrySleep() == STATUS_CANCELLED && Sets == 2 && Disables == 2);
    WakeEarly = FALSE;
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && !AlarmTime && Sets == 2 && Disables == 2 && Clears == 4);
    RefuseTimer = 2;
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && Sets == 1 && Disables >= 1 && AlarmTime == 30000001);
    FailClear = TRUE;
    HOST_CHECK(TrySleep() == STATUS_IO_DEVICE_ERROR && !AlarmTime && Disables == 2);
    FailClear = FALSE;
    PopStateHandlers[PowerStateSleeping3].RtcWake = FALSE;
    PopCapabilities.RtcWake = PowerSystemUnspecified;
    HOST_CHECK(!NT_SUCCESS(TrySleep()) && Sets == 1 && Disables >= 1);
    RefuseTimer = 0;
    InvalidReadback = TRUE;
    HOST_CHECK(TrySleep() == STATUS_DEVICE_PROTOCOL_ERROR && Sets == 1 && Disables == 1);
    InvalidReadback = FALSE;
    BadPolicy = TRUE;
    HOST_CHECK(TrySleep() == STATUS_DEVICE_PROTOCOL_ERROR && Sets == 1 && Disables == 1);
    BadPolicy = FALSE;
    FailAllocation = TRUE;
    HOST_CHECK(TrySleep() == STATUS_INSUFFICIENT_RESOURCES && !Sets);
    FailAllocation = FALSE;
    RefuseWait = TRUE;
    HOST_CHECK(!NT_SUCCESS(TrySleep()) && !Sets);
    RefuseWait = FALSE;
    SetWake(&First, 0);
    ExpectedSeconds = MAXULONG - 1;
    SetWake(&Second, MAXULONG * 10000000ULL);
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && Sets == 2 && Disables == 2);
    SetWake(&Second, MAXLONGLONG);
    HOST_CHECK(!NT_SUCCESS(TrySleep()) && !Sets);
    Policy = 0;
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && !Sets && !AlarmTime);
    Policy = 2;
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && !Sets && !AlarmTime);
    Policy = 1;
    SetWake(&Second, 0);
    HOST_CHECK(TrySleep() == STATUS_SUCCESS && !Sets && !AlarmTime && !Disables);
}

PIRP NTAPI IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    PIRP Irp;

    (void)ChargeQuota;
    if (StackSize == 2)
    {
        HOST_CHECK(!WakeRequest);
        if (FailAllocation)
            return NULL;
        WakeRequest = &WaitRequest.Irp;
        HostInitializeIrp(WakeRequest, sizeof(WaitRequest), StackSize);
        return WakeRequest;
    }
    HOST_CHECK(StackSize == 1 || StackSize == 3);
    if (Filtered && StackSize == 3)
        ++Resized;
    Irp = ExAllocatePoolWithTag(NonPagedPool, IoSizeOfIrp(StackSize), 'tseT');
    if (Irp)
        IoInitializeIrp(Irp, IoSizeOfIrp(StackSize), StackSize);
    return Irp;
}

VOID NTAPI IoFreeIrp(PIRP Irp)
{
    if (Irp == WakeRequest)
    {
        HOST_CHECK(!WaitPending);
        WakeRequest = NULL;
    }
    else
    {
        HOST_CHECK(Irp->StackCount == 1 || Irp->StackCount == 3);
        ExFreePoolWithTag(Irp, 'tseT');
    }
}

static NTSTATUS DriverStatus(ULONG Index, BOOLEAN Query)
{
    if (DriverError && Index == ErrorIndex)
    {
        ++ErrorHits;
        return DriverError;
    }
    return Query && (Refusing & (1u << Index)) ? STATUS_POWER_STATE_INVALID : STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (ShuttingDown && Phase != NoRace && !Waited)
    {
        HOST_CHECK(Reason == Executive && Mode == KernelMode && !KeReadStateEvent(Object));
        Waited = TRUE;
        pthread_barrier_wait(&Rendezvous);
        pthread_barrier_wait(&Rendezvous);
    }
    if (Held)
    {
        PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Held);
        PPOP_SLEEP_IRP_CONTEXT Context = Stack->Context;

        HOST_CHECK(Object == &Context->Traverse->Event);
        HOST_CHECK(!KeReadStateEvent(Object));
        if (CheckReasons)
            CheckPower(Stack);
        Held->IoStatus.Status = DriverStatus(HeldIndex, FALSE);
        HOST_CHECK(Stack->CompletionRoutine(&Devices[HeldIndex], Held, Context) == STATUS_MORE_PROCESSING_REQUIRED);
        Held = NULL;
    }
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !Timeout && !Alertable);
    HOST_CHECK(KeReadStateEvent(Object));
    if (((PDISPATCHER_HEADER)Object)->Type == MutantObject)
        ((PKMUTEX)Object)->Header.SignalState--;
    return STATUS_SUCCESS;
}

static NTSTATUS SystemRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    BOOLEAN Query = Stack->MinorFunction == IRP_MN_QUERY_POWER;
    ULONG Index;

    if (DeviceObject == &AlarmDevice)
    {
        HOST_CHECK(Stack->MinorFunction == IRP_MN_WAIT_WAKE && Stack->Parameters.WaitWake.PowerState == PowerSystemSleeping3);
        WaitPending = TRUE;
        if (!RefuseWait)
            return STATUS_PENDING;
        CompleteWait(STATUS_INVALID_DEVICE_STATE);
        return STATUS_INVALID_DEVICE_STATE;
    }
    HOST_CHECK(!IopDeviceTreeResource.ActiveCount);
    if (DeviceObject == &PowerRoot)
    {
        HOST_CHECK(!Held && !Query && Stack->MinorFunction == IRP_MN_SET_POWER);
        HOST_CHECK(Stack->Parameters.Power.ShutdownType == PowerActionShutdownOff);
        HOST_CHECK(Stack->Parameters.Power.State.SystemState == PowerSystemShutdown);
        HOST_CHECK(Stack->Parameters.Power.SystemPowerStateContext.CurrentSystemState == PowerSystemWorking);
        Step('R', 's', 5);
        Irp->IoStatus.Status = FailRoot ? STATUS_DEVICE_BUSY : DriverStatus(NodeCount, FALSE);
        HOST_CHECK(Stack->CompletionRoutine(DeviceObject, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
        return STATUS_SUCCESS;
    }
    if (DeviceObject == &Filter)
    {
        HOST_CHECK(Filtered && Irp->StackCount >= Filter.StackSize);
        ++FilterCalls;
        Index = (ULONG)(Filtered - Devices);
    }
    else
    {
        Index = (ULONG)(DeviceObject - Devices);
        HOST_CHECK(DeviceObject != Filtered);
    }
    if (Change != NoStackChange)
    {
        if (Query && Index == 5 && Change == StartAtQuery)
            Nodes[6].State = DeviceNodeStarted;
        if (Query && Index == 5 && Change == AttachAtQuery)
            Filtered = &Devices[1];
        if (Query && Index == 0 && Change == AttachAtQuery)
            HOST_CHECK(Resized == 1);
        if (Query && Index == 0 && Change == AttachAtPeer)
            Filtered = &Devices[1];
        if (!Query && Index == 5 && Stack->Parameters.Power.State.SystemState == PowerSystemSleeping3)
        {
            if (Change == RemoveAtSet)
                Nodes[6].State = DeviceNodeStopped;
            if (Change == AttachAtSet || Change == ReplaceAtSet || Change == FailGrowth)
            {
                Filtered = &Devices[6];
                if (Change == FailGrowth)
                    HostPoolFailAfter = 0;
            }
        }
    }
    if (Index == 2 && Query)
        Report(WakeAtQuery);
    if (Index == 1 && !Query)
        Report(Stack->Parameters.Power.State.SystemState == PowerSystemWorking ? WakeAtResume : WakeAtSet);
    if (Query && Index == 2 && ExpireAtQuery)
    {
        HostSetInterruptTime(30000001);
        Second.KeTimer.Header.Inserted = FALSE;
    }
    if (!Query && Index == 2 && Stack->Parameters.Power.State.SystemState == PowerSystemSleeping3)
    {
        if (AdjustDeadline)
            Second.KeTimer.DueTime.QuadPart = 20000000;
        if (WakeEarly && WaitPending)
            CompleteWait(STATUS_SUCCESS);
        if (PassDeadline)
            HostSetInterruptTime(30000001);
        if (CancelDuringSleep)
            SetWake(&Second, 0);
    }

    HOST_CHECK(Index < RTL_NUMBER_OF(Devices));
    HOST_CHECK(Stack->Parameters.Power.Type == SystemPowerState);
    HOST_CHECK_MSG(Stack->Parameters.Power.ShutdownType ==
                   (Stack->Parameters.Power.State.SystemState == PowerSystemWorking ? PowerActionSleep : Expected),
                   "action %u", (unsigned)Stack->Parameters.Power.ShutdownType);
    if (Index == 1 && ((Query && (Phase == InQuery || Phase == Refused)) ||
                      (!Query && Phase == InSet && Stack->Parameters.Power.State.SystemState == PowerSystemSleeping3) ||
                      (!Query && Phase == InWake && Stack->Parameters.Power.State.SystemState == PowerSystemWorking)))
        StartShutdown();
    Step((CHAR)('A' + Index), Query ? 'q' : 's', Stack->Parameters.Power.State.SystemState - PowerSystemWorking);
    if (StopAfterRequest && Index == 3)
        Nodes[Index].State = DeviceNodeStopped;
    if (NodeCount == 7 && !Query)
    {
        BOOLEAN Up = Stack->Parameters.Power.State.SystemState == PowerSystemWorking;

        if (Change == AttachAtWake && Up && Index == 6)
            HOST_CHECK(Held && HeldIndex == 2);
        else
            HOST_CHECK(!Held);
        if ((!Up && Index == 0) || (!ChangePath && (Index == 2 || Index == 3)))
        {
            Held = Irp;
            HeldIndex = Index;
            return STATUS_PENDING;
        }
    }
    if (CheckReasons && Index == 0)
    {
        if (Expected == PowerActionShutdown)
        {
            HOST_CHECK(!Held);
            Held = Irp;
            HeldIndex = Index;
            return STATUS_PENDING;
        }
        CheckPower(Stack);
    }
    Irp->IoStatus.Status = DriverStatus(Index, Query);
    HOST_CHECK(Stack->CompletionRoutine(DeviceObject, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
    if (CheckReasons && Index == 1 && Expected == PowerActionShutdownReset)
    {
        HOST_CHECK(HostRunWorkItems() == 1);
        QueueDevice(IRP_MN_QUERY_POWER, PowerDeviceD2, Expected);
    }
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI HalQueryRealTimeClock(PTIME_FIELDS Fields) { return FALSE; }
VOID NTAPI KiSuspendClockTime(VOID) { HOST_CHECK(!Late); }
VOID NTAPI KiResumeClockTime(ULONGLONG SleepTime) { HOST_CHECK(SleepTime == 0); }

static NTSTATUS NTAPI
EnterSleep(PVOID Context, PENTER_STATE_SYSTEM_HANDLER Handler, PVOID System, LONG Count, volatile LONG *Number)
{
    Previous = Expected == PowerActionHibernate ? PowerSystemHibernate : PowerSystemSleeping3;
    if (Change == StartAtWake)
        Nodes[6].State = DeviceNodeStarted;
    if (Change == RemoveAtWake)
        Nodes[6].State = DeviceNodeStopped;
    if (Change == AttachAtWake)
        Filtered = &Devices[6];
    if (ChangePath)
    {
        Devices[3].Flags |= DO_POWER_PAGABLE;
        Devices[6].Flags &= ~DO_POWER_PAGABLE;
    }
    if (Phase == Asleep || Phase == Cancelled || Phase == EntryFailed)
        StartShutdown();
    if (Phase == Cancelled || Phase == EntryFailed)
        return Phase == Cancelled ? STATUS_CANCELLED : STATUS_UNSUCCESSFUL;
    Report(WakeAsleep);
    Step('Z', 'z', 3);
    return STATUS_SUCCESS;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Context)
{
    static KIPCR Pcr;
    ULONG_PTR Result;
    KIRQL Irql;

    Pcr.Self = (PVOID)&Pcr;
    Pcr.CurrentPrcb = &Pcr.Prcb;
    HostUseProcessorBlock(&Pcr);
    Report(WakeAtFreeze);
    if (Late)
        HostSetInterruptTime(30000001);
    KeRaiseIrql(IPI_LEVEL, &Irql);
    Result = Worker(Context);
    KeLowerIrql(Irql);
    HostUseProcessorBlock(NULL);
    return Result;
}

#define QUERY "Cq3 Aq3 Bq3 "
#define STAY  "As0 Bs0 Cs0 "
#define SLEEP "Cs3 As3 Bs3 Is3 Zz3 Is0 As0 Bs0 Cs0"

static VOID Sleep3(ULONG Flags, ULONG Refuse, PCSTR Order)
{
    NTSTATUS Status;

    RtlZeroMemory(Steps, sizeof(Steps));
    Refusing = Refuse;
    Expected = PowerActionSleep;
    Status = PopSleepSystem(PowerActionSleep, PowerSystemSleeping3, Flags);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!strcmp(Steps, Order), "refused by %u, flags 0x%x: %s, not %s", (unsigned)Refuse, (unsigned)Flags, Steps, Order);
    HOST_CHECK(KeReadStateEvent(&PopSleepFinished) && PopAction.Action == PowerActionNone);
}

static VOID TestReason(POWER_ACTION Action)
{
    LONG References = HostObjectReferences;
    NTSTATUS Status;

    RtlZeroMemory(Steps, sizeof(Steps));
    Previous = PowerSystemWorking;
    Refusing = 0;
    Expected = Action;
    CheckReasons = TRUE;
    QueueDevice(IRP_MN_SET_POWER, PowerDeviceD3, PowerActionNone);
    if (Action == PowerActionSleep || Action == PowerActionHibernate)
        Status = PopSleepSystem(Action, PowerSystemSleeping3, 0);
    else
        Status = PopShutdownSendDevices(Action);
    HOST_CHECK(Status == STATUS_SUCCESS);
    if (Action == PowerActionShutdown)
    {
        HOST_CHECK(!Held);
        HOST_CHECK_MSG(!strcmp(Steps, "Cs5 As5 Bs5"), "%s", Steps);
    }
    HOST_CHECK(HostRunWorkItems() == 1);
    QueueDevice(IRP_MN_QUERY_POWER, PowerDeviceD2, PowerActionNone);
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(PopAction.Action == PowerActionNone && !PopAction.IrpMinor);
    CheckReasons = FALSE;
}

#define ASK_TREE "Fq3 Dq3 Eq3 Cq3 Gq3 Aq3 Bq3 "
#define DOWN_TREE "Fs3 Es3 Gs3 As3 Ds3 Cs3 Bs3 Is3 Zz3 Is0 "
#define UP_TREE "Bs0 Cs0 Ds0 As0 Gs0 Es0 Fs0"
#define OFF_TREE "Fs5 Es5 Gs5 As5 Ds5 Cs5 Bs5 Rs5"
#define OFF_SERIAL "Fs5 Ds5 Es5 Cs5 Gs5 As5 Bs5 Rs5"

static VOID TestDriverErrors(VOID)
{
    static const NTSTATUS Errors[] = {STATUS_NOT_IMPLEMENTED, STATUS_INVALID_DEVICE_REQUEST, STATUS_UNSUCCESSFUL, STATUS_DEVICE_BUSY};
    ULONG i, Pass;

    for (i = 0; i < RTL_NUMBER_OF(Errors); ++i)
    {
        DriverError = Errors[i];
        for (ErrorIndex = 0; ErrorIndex <= NodeCount; ++ErrorIndex)
        {
            if (ErrorIndex < NodeCount)
            {
                ErrorHits = 0;
                Sleep3(0, 0, ASK_TREE UP_TREE " " DOWN_TREE UP_TREE);
                HOST_CHECK(ErrorHits == 4);
            }
            RootNode.PhysicalDeviceObject = &PowerRoot;
            Expected = PowerActionShutdownOff;
            for (Pass = 0; Pass < 2; ++Pass)
            {
                ErrorHits = 0;
                Steps[0] = 0;
                HostPoolFailAfter = Pass ? 0 : -1;
                HOST_CHECK(PopShutdownSendDevices(Expected) == DriverError);
                HOST_CHECK_MSG(!strcmp(Steps, Pass ? OFF_SERIAL : OFF_TREE), "driver %u: %s", (unsigned)ErrorIndex, Steps);
                HOST_CHECK(ErrorHits == 1 && !Held && HostPoolFailAfter == -1);
            }
            if (ErrorIndex == 5)
            {
                FailRoot = TRUE;
                Steps[0] = 0;
                HOST_CHECK(PopShutdownSendDevices(Expected) == DriverError);
                HOST_CHECK(!strcmp(Steps, OFF_TREE));
                FailRoot = FALSE;
            }
            RootNode.PhysicalDeviceObject = NULL;
        }
    }
    DriverError = STATUS_SUCCESS;
}

static VOID TestStackChanges(VOID)
{
    for (Change = StartAtQuery; Change <= FailGrowth; ++Change)
    {
        Filter.StackSize = Change == ReplaceAtSet ? 1 : 3;
        Filter.Flags = Change == AttachAtWake ? 0 : DO_POWER_PAGABLE;
        FilterCalls = Resized = 0;
        if (Change == StartAtQuery || Change == StartAtWake)
            Nodes[6].State = DeviceNodeStopped;
        if (Change == StartAtQuery)
            Sleep3(0, 0, "Fq3 Dq3 Eq3 Cq3 Aq3 Bq3 " DOWN_TREE UP_TREE);
        else if (Change == StartAtWake)
            Sleep3(0, 0, "Fq3 Dq3 Eq3 Cq3 Aq3 Bq3 Fs3 Es3 As3 Ds3 Cs3 Bs3 Is3 Zz3 Is0 Bs0 Cs0 Ds0 As0 Es0 Fs0");
        else if (Change == RemoveAtSet)
            Sleep3(0, 0, ASK_TREE "Fs3 Es3 As3 Ds3 Cs3 Bs3 Is3 Zz3 Is0 Bs0 Cs0 Ds0 As0 Es0 Fs0");
        else if (Change == RemoveAtWake)
            Sleep3(0, 0, ASK_TREE DOWN_TREE "Bs0 Cs0 Ds0 As0 Es0 Fs0");
        else if (Change == AttachAtWake)
            Sleep3(0, 0, ASK_TREE DOWN_TREE "Bs0 Cs0 Gs0 Ds0 As0 Es0 Fs0");
        else
            Sleep3(0, 0, ASK_TREE DOWN_TREE UP_TREE);
        if (Change >= AttachAtQuery)
        {
            HOST_CHECK(Filtered != NULL);
            if (Change == AttachAtQuery || Change == AttachAtPeer)
                HOST_CHECK(FilterCalls == 3);
            else
                HOST_CHECK(FilterCalls == (Change == AttachAtWake ? 1 : 2));
            HOST_CHECK(Resized == (Change == ReplaceAtSet ? 0 : Change == AttachAtQuery || Change == FailGrowth ? 2 : 1));
        }
        HOST_CHECK(HostPoolFailAfter == -1);
        HostPoolFailAfter = -1;
        Filtered = NULL;
        Nodes[6].State = DeviceNodeStarted;
    }
    Change = NoStackChange;
}

static VOID TestPagingOrder(VOID)
{
    static const ULONG Parents[] = {0, 0, 2, 3, 3, 5, 2};
    LONG References = HostObjectReferences;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Allocations;
    ULONG i;

    NodeCount = RTL_NUMBER_OF(Nodes);
    for (i = 0; i < NodeCount; ++i)
    {
        PDEVICE_NODE Parent = Parents[i] ? &Nodes[Parents[i] - 1] : &RootNode;

        Nodes[i].Parent = Parent;
        Nodes[i].Level = Parent->Level + 1;
        Nodes[i].PhysicalDeviceObject = &Devices[i];
        Nodes[i].State = DeviceNodeStarted;
        Devices[i].StackSize = 1;
        Devices[i].Flags = i == 3 ? 0 : DO_POWER_PAGABLE;
    }

    Sleep3(0, 0, ASK_TREE DOWN_TREE UP_TREE);
    Sleep3(0, 1u << 3, ASK_TREE UP_TREE " " DOWN_TREE UP_TREE);
    PowerRoot.StackSize = 1;
    TestDriverErrors();
    Expected = PowerActionShutdownOff;
    StopAfterRequest = TRUE;
    HostPoolFailAfter = 0;
    RootNode.PhysicalDeviceObject = &PowerRoot;
    Steps[0] = 0;
    HOST_CHECK(PopShutdownSendDevices(Expected) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strcmp(Steps, OFF_SERIAL), "%s", Steps);
    RootNode.PhysicalDeviceObject = NULL;
    Nodes[3].State = DeviceNodeStarted;
    StopAfterRequest = FALSE;
    TestStackChanges();
    ChangePath = TRUE;
    Sleep3(0, 0, ASK_TREE DOWN_TREE "Bs0 Gs0 As0 Cs0 Ds0 Es0 Fs0");
    ChangePath = FALSE;

    Devices[3].Flags = 0;
    Devices[6].Flags = DO_POWER_PAGABLE;
    for (i = 0; i < 4 * NodeCount; ++i)
    {
        Steps[0] = 0;
        HostPoolFailAfter = i;
        HOST_CHECK(PopSleepSystem(PowerActionSleep, PowerSystemSleeping3, 0) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!strcmp(Steps, i < 2 * NodeCount ? "" : "Fq3 Dq3 Eq3 Cq3 Gq3 Aq3 Bq3"));
        HOST_CHECK(HostPoolFailAfter == -1 && KeReadStateEvent(&PopSleepFinished) && !PopAction.IrpMinor);
        HostPoolFailAfter = -1;
        HOST_CHECK(HostObjectReferences == References);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    }
    Expected = PowerActionShutdownOff;
    RootNode.PhysicalDeviceObject = &PowerRoot;
    for (i = 0; i <= 2 * NodeCount; ++i)
    {
        Steps[0] = 0;
        PopInitShutdownList();
        PowerDowns = 0;
        Allocations = HostPoolAllocations;
        HostPoolFailAfter = i;
        RunShutdown(NULL);
        HOST_CHECK(PowerDowns == 1 && !PopShutdownListAvailable);
        PopShutdownStarted = FALSE;
        HOST_CHECK(HostPoolFailAfter == (i == 2 * NodeCount ? 0 : -1));
        HostPoolFailAfter = -1;
        HOST_CHECK(HostPoolAllocations - Allocations == i);
        HOST_CHECK_MSG(!strcmp(Steps, i == 2 * NodeCount ? OFF_TREE : OFF_SERIAL), "allocation %u: %s", (unsigned)i, Steps);
        HOST_CHECK(!Held && !PopAction.IrpMinor && PopAction.Action == PowerActionNone);
        HOST_CHECK(HostObjectReferences == References);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    }
    Steps[0] = 0;
    RootNode.PhysicalDeviceObject = NULL;
    Expected = PowerActionShutdownReset;
    HOST_CHECK(PopShutdownSendDevices(Expected) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strcmp(Steps, "Fs5 Es5 Gs5 As5 Ds5 Cs5 Bs5"), "%s", Steps);
    HOST_CHECK(!Held);
    Nodes[2].State = DeviceNodeStopped;
    Steps[0] = 0;
    HOST_CHECK(PopShutdownSendDevices(Expected) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strcmp(Steps, "Fs5 Es5 Gs5 As5 Ds5 Bs5"), "%s", Steps);
    Nodes[2].State = DeviceNodeStarted;
    HOST_CHECK(!IopDeviceTreeResource.ActiveCount);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    NodeCount = 3;
    for (i = 0; i < NodeCount; ++i)
        Devices[i].Flags = 0;
}

static VOID TestOverlap(VOID)
{
    NTSTATUS Status;
    LONG References = HostObjectReferences;

    HOST_CHECK(!pthread_barrier_init(&Rendezvous, NULL, 2));
    for (Phase = InQuery; Phase <= EntryFailed; ++Phase)
    {
        PopInitShutdownList();
        Steps[0] = 0;
        Started = Waited = FALSE;
        PowerDowns = 0;
        Refusing = Phase == Refused ? 2 : 0;
        Expected = PowerActionSleep;
        Status = PopSleepSystem(PowerActionSleep, PowerSystemSleeping3, 0);
        HOST_CHECK(Status == (Phase == EntryFailed ? STATUS_UNSUCCESSFUL : Phase == Cancelled ? STATUS_CANCELLED : STATUS_SUCCESS));
        HOST_CHECK(Started && Waited && !PowerDowns && !PopAction.IrpMinor);
        if (Phase == Refused)
            HOST_CHECK(!strcmp(Steps, QUERY STAY SLEEP));
        if (Waited)
        {
            HOST_CHECK(PopShutdownSystem(PowerActionShutdownReset) == STATUS_SUCCESS);
            HOST_CHECK(PopSleepSystem(PowerActionSleep, PowerSystemSleeping3, 0) == STATUS_DEVICE_BUSY);
            Expected = PowerActionShutdownOff;
            Steps[0] = 0;
            pthread_barrier_wait(&Rendezvous);
        }
        if (Started)
            HOST_CHECK(!pthread_join(ShutdownThread, NULL));
        HOST_CHECK(PowerDowns == 1 && !PopShutdownListAvailable);
        HOST_CHECK_MSG(!strcmp(Steps, "Cs5 As5 Bs5"), "phase %u: %s", (unsigned)Phase, Steps);
        HOST_CHECK(HostObjectReferences == References);
        PopShutdownStarted = FALSE;
    }
    Phase = NoRace;
    HOST_CHECK(!pthread_barrier_destroy(&Rendezvous));
}

int main(void)
{
    ULONG i;

    PopInitializeDevicePower();
    PopInitShutdownList();
    Target.StackSize = 2;
    InitializeListHead(&ExpWakeList);
    KeInitializeSpinLock(&ExpWakeListLock);
    HalSetWakeAlarm = SetAlarm;
    HalSetWakeEnable = EnableAlarm;
    InitializeListHead(&PopSleepDisableList);
    KeInitializeGuardedMutex(&PopStateHandlerLock);
    PopStateHandlers[PowerStateSleeping3].Type = PowerStateSleeping3;
    PopStateHandlers[PowerStateSleeping3].Handler = EnterSleep;
    PopCapabilities.SystemS3 = TRUE;
    IopRootDeviceNode = &RootNode;
    for (i = 0; i < NodeCount; i++)
    {
        Nodes[i].Parent = i == 2 ? &Nodes[1] : &RootNode;
        Nodes[i].Level = i == 2 ? 2 : 1;
        Nodes[i].State = DeviceNodeStarted;
        Nodes[i].PhysicalDeviceObject = &Devices[i];
        Devices[i].StackSize = 1;
    }

    /* Bit 0 is A, bit 1 is B on the same level, bit 2 is C below a bridge; the order was measured on Windows 11 */
    for (i = 0; i < 1u << NodeCount; i++)
    {
        PCSTR Order = i ? QUERY STAY SLEEP : QUERY SLEEP;

        Sleep3(0, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_UI_ALLOWED, i, Order);
        Sleep3(POWER_ACTION_OVERRIDE_APPS, i, Order);
        Sleep3(POWER_ACTION_CRITICAL, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_CRITICAL, i, Order);
    }
    PopStateHandlers[PowerStateSleeping4].Handler = EnterSleep;
    TestReason(PowerActionSleep);
    TestReason(PowerActionHibernate);
    TestReason(PowerActionShutdown);
    TestReason(PowerActionShutdownReset);
    TestReason(PowerActionShutdownOff);
    TestNotification();
    TestWakeReports();
    TestAlarms();
    TestPagingOrder();
    TestOverlap();
    return HOST_CHECK_DONE();
}
