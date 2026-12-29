/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device that refuses the query does not keep the system awake
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ex/extimer.c"
#include "ntos/po/sleep.c"
#include <hostrt.h>
#include <libernt/drivers/acpitime.h>
#include "drivers/acpi/acpitime/acpitime.c"

static DEVICE_NODE RootNode, Nodes[3];
static DEVICE_OBJECT Devices[3];
static union { IRP Irp; UCHAR Bytes[sizeof(IRP) + 2 * sizeof(IO_STACK_LOCATION)]; } Request;
static ULONG Refusing;
static POWER_ACTION Expected;

PDEVICE_NODE IopRootDeviceNode;
POP_POWER_ACTION PopAction;
SYSTEM_POWER_CAPABILITIES PopCapabilities;
BOOLEAN PopAoAc;
PCALLBACK_OBJECT PowerStateCallback;
ULONG KeProcessorCount = 1;
static LONG PortHeld;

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
BOOLEAN NTAPI PopLockConsoleOnWake(VOID) { return FALSE; }
VOID NTAPI PopPpmResumeFromSystemState(SYSTEM_POWER_STATE SystemState) { (void)SystemState; }

static CHAR Steps[96];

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

    for (i = 0; i < RTL_NUMBER_OF(Nodes); i++)
        HOST_CHECK(Context->Action(&Nodes[i], Context->Context) == STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT NTAPI IoGetAttachedDeviceReference(PDEVICE_OBJECT DeviceObject) { ObReferenceObject(DeviceObject); return DeviceObject; }
NTSTATUS NTAPI IopGetSystemPowerDeviceObject(PDEVICE_OBJECT *DeviceObject) { *DeviceObject = NULL; return STATUS_NO_SUCH_DEVICE; }

static ULONG Policy = 1, Seconds[2], Clears, Sets, Disables, RefuseTimer;
static BOOLEAN CancelDuringSleep, PassDeadline, AlarmOn, WaitPending, RefuseWait;
static BOOLEAN FailClear, Late, ClockOff, BadPolicy;
static BOOLEAN ExpireAtQuery, AdjustDeadline, WakeEarly, InvalidReadback, FailAllocation;
static ULONG ExpectedSeconds;
static ULONGLONG AlarmTime;
static ETIMER First, Second;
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

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    PACPITIME_TIMER_SET Set = IoInput;
    PACPITIME_TIMER_INFORMATION Get = IoOutput;
    PACPITIME_DEVICE_INFORMATION Info = IoOutput;
    ULONG Timer = IoInput ? *(PULONG)IoInput : 0;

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

static VOID SetWake(PETIMER Timer, ULONGLONG Due)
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
    HOST_CHECK(!AlarmOn && !WaitPending && !WakeRequest && !PopSleepInProgress);
    HOST_CHECK(Seconds[0] == ACPITIME_TIMER_DISABLED && Seconds[1] == ACPITIME_TIMER_DISABLED);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(!!strstr(Steps, "Zz3") == NT_SUCCESS(Status));
    return Status;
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
    HOST_CHECK(StackSize == 1);
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Irp.StackCount = 1;
    Request.Irp.CurrentLocation = 2;
    Request.Irp.Tail.Overlay.CurrentStackLocation = (PIO_STACK_LOCATION)(&Request.Irp + 1) + 1;
    return &Request.Irp;
}

VOID NTAPI IoFreeIrp(PIRP Irp)
{
    if (Irp == WakeRequest)
    {
        HOST_CHECK(!WaitPending);
        WakeRequest = NULL;
    }
    else
        HOST_CHECK(Irp == &Request.Irp);
}

NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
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
    Index = (ULONG)(DeviceObject - Devices);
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
    HOST_CHECK_MSG(Stack->Parameters.Power.ShutdownType == Expected, "action %u", (unsigned)Stack->Parameters.Power.ShutdownType);
    Step((CHAR)('A' + Index), Query ? 'q' : 's', Stack->Parameters.Power.State.SystemState - PowerSystemWorking);
    Irp->IoStatus.Status = (Query && (Refusing & (1u << Index))) ? STATUS_POWER_STATE_INVALID : STATUS_SUCCESS;
    HOST_CHECK(Stack->CompletionRoutine(DeviceObject, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI HalQueryRealTimeClock(PTIME_FIELDS Fields) { return FALSE; }
VOID NTAPI KiSuspendClockTime(VOID) { HOST_CHECK(!Late); }
VOID NTAPI KiResumeClockTime(ULONGLONG SleepTime) { HOST_CHECK(SleepTime == 0); }

static NTSTATUS NTAPI
EnterSleep(PVOID Context, PENTER_STATE_SYSTEM_HANDLER Handler, PVOID System, LONG Count, volatile LONG *Number)
{
    Step('Z', 'z', 3);
    return STATUS_SUCCESS;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Context)
{
    static KIPCR Pcr;
    ULONG_PTR Result;
    KIRQL Irql;

    Pcr.Self = (PKPCR)&Pcr;
    Pcr.CurrentPrcb = &Pcr.Prcb;
    HostUseProcessorBlock(&Pcr);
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
    HOST_CHECK(PopSleepInProgress == FALSE && PopAction.Action == PowerActionNone);
}

int main(void)
{
    ULONG i;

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
    for (i = 0; i < RTL_NUMBER_OF(Nodes); i++)
    {
        Nodes[i].Level = i == 2 ? 2 : 1;
        Nodes[i].State = DeviceNodeStarted;
        Nodes[i].PhysicalDeviceObject = &Devices[i];
        Devices[i].StackSize = 1;
    }

    /* Bit 0 is A, bit 1 is B on the same level, bit 2 is C below a bridge; the order was measured on Windows 11 */
    for (i = 0; i < 1u << RTL_NUMBER_OF(Nodes); i++)
    {
        PCSTR Order = i ? QUERY STAY SLEEP : QUERY SLEEP;

        Sleep3(0, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_UI_ALLOWED, i, Order);
        Sleep3(POWER_ACTION_OVERRIDE_APPS, i, Order);
        Sleep3(POWER_ACTION_CRITICAL, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_CRITICAL, i, Order);
    }
    TestNotification();
    TestAlarms();
    return HOST_CHECK_DONE();
}
