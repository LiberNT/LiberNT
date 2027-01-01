/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Battery class driver: requests, waits, notifications, WMI data and removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/battery/battc/battc.c"
#include <hostrt.h>

#define NOT_COMPLETED ((NTSTATUS)0x12345678)
#define MS 10000ULL

typedef struct _REQUEST
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    PVOID Buffer;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Returned;
} REQUEST, *PREQUEST;

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Pdo;
static BATTERY_MINIPORT_INFO Miniport;
static PVOID Class;

static ULONG Tag, TagCalls, StatusCalls, NotifyCalls, DisableCalls, InfoCalls, SetCalls;
static NTSTATUS TagStatus, StatusStatus, NotifyStatus, InfoStatus, SetStatus;
static BATTERY_STATUS Battery;
static BATTERY_INFORMATION Information;
static BATTERY_NOTIFY Armed;
static BATTERY_QUERY_INFORMATION SeenQuery;
static BATTERY_SET_INFORMATION_LEVEL SeenLevel;
static UCHAR SeenData[56];
static ULONG SeenLength;

static NTSTATUS RegisterStatus, EnableStatus;
static BOOLEAN Enabled;
static ULONG Enables, Disables, NamesFreed;
static VOID (*WhenDisabled)(VOID);
static VOID (*WhenWaiting)(VOID);
static VOID (*WhenBlocked)(VOID);

static ULONGLONG TimerDue;
static PKDPC TimerDpc;

VOID RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    HOST_CHECK_MSG(FALSE, "ASSERT(%s) at line %u", (PCSTR)FailedAssertion, LineNumber);
}

NTSTATUS IoRegisterDeviceInterface(PDEVICE_OBJECT Device, CONST GUID *Interface, PUNICODE_STRING Reference, PUNICODE_STRING Name)
{
    static const WCHAR Text[] = L"\\??\\battery";

    HOST_CHECK(Device == &Pdo && Reference == NULL && IsEqualGUID(Interface, &GUID_DEVICE_BATTERY));
    if (!NT_SUCCESS(RegisterStatus))
        return RegisterStatus;
    Name->Length = sizeof(Text) - sizeof(WCHAR);
    Name->MaximumLength = sizeof(Text);
    Name->Buffer = malloc(sizeof(Text));
    memcpy(Name->Buffer, Text, sizeof(Text));
    return STATUS_SUCCESS;
}

NTSTATUS IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    VOID (*Hook)(VOID) = WhenDisabled;

    HOST_CHECK(Name->Buffer != NULL && Name->Length == 22);
    if (Enable)
    {
        Enables++;
        Enabled = NT_SUCCESS(EnableStatus);
        return EnableStatus;
    }
    Disables++;
    Enabled = FALSE;
    WhenDisabled = NULL;
    if (Hook)
        Hook();
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING String)
{
    NamesFreed++;
    free(String->Buffer);
    memset(String, 0, sizeof(*String));
}

BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    BOOLEAN Set = TimerDue != 0;

    HOST_CHECK(DueTime.QuadPart < 0);
    TimerDue = KeQueryInterruptTime() + (ULONGLONG)-DueTime.QuadPart;
    TimerDpc = Dpc;
    return Set;
}

BOOLEAN KeCancelTimer(PKTIMER Timer)
{
    BOOLEAN Set = TimerDue != 0;

    TimerDue = 0;
    return Set;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;
    VOID (*Hook)(VOID) = WhenWaiting;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    WhenWaiting = NULL;
    if (Hook)
        Hook();
    if (Header->SignalState <= 0)
        HostRunWorkItems();
    if (Header->SignalState <= 0 && WhenBlocked)
        WhenBlocked();
    if (Header->SignalState <= 0)
        HostFail("a wait would never end");
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI QueryTag(PVOID Context, PULONG BatteryTag)
{
    HOST_CHECK(Context == &Miniport && KeGetCurrentIrql() == PASSIVE_LEVEL);
    TagCalls++;
    *BatteryTag = Tag;
    return TagStatus;
}

static NTSTATUS NTAPI QueryStatus(PVOID Context, ULONG BatteryTag, PBATTERY_STATUS Status)
{
    HOST_CHECK(Context == &Miniport && KeGetCurrentIrql() == PASSIVE_LEVEL);
    StatusCalls++;
    if (BatteryTag != Tag)
        return STATUS_NO_SUCH_DEVICE;
    if (NT_SUCCESS(StatusStatus))
        *Status = Battery;
    return StatusStatus;
}

static NTSTATUS NTAPI SetNotify(PVOID Context, ULONG BatteryTag, PBATTERY_NOTIFY Notify)
{
    HOST_CHECK(Context == &Miniport && BatteryTag == Tag);
    NotifyCalls++;
    Armed = *Notify;
    return NotifyStatus;
}

static NTSTATUS NTAPI DisableNotify(PVOID Context)
{
    HOST_CHECK(Context == &Miniport);
    DisableCalls++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI QueryInformation(PVOID Context, ULONG BatteryTag, BATTERY_QUERY_INFORMATION_LEVEL Level, LONG AtRate,
                                       PVOID Buffer, ULONG Length, PULONG Returned)
{
    static const WCHAR Name[] = L"Cell", Maker[] = L"Works", Serial[] = L"77";
    static const BATTERY_MANUFACTURE_DATE Date = { 9, 3, 2024 };
    static const BATTERY_REPORTING_SCALE Scale[4] = { { 10, 100 }, { 20, 200 }, { 30, 300 }, { 40, 400 } };
    static const ULONG Time = 3600, Temperature = 2982;
    const VOID *Data = NULL;
    ULONG Size = 0;

    HOST_CHECK(Context == &Miniport);
    InfoCalls++;
    SeenQuery.BatteryTag = BatteryTag;
    SeenQuery.InformationLevel = Level;
    SeenQuery.AtRate = AtRate;
    if (!NT_SUCCESS(InfoStatus))
        return InfoStatus;
    if (BatteryTag != Tag)
        return STATUS_NO_SUCH_DEVICE;
    switch (Level)
    {
        case BatteryInformation: Data = &Information; Size = sizeof(Information); break;
        case BatteryEstimatedTime: Data = &Time; Size = sizeof(Time); break;
        case BatteryTemperature: Data = &Temperature; Size = sizeof(Temperature); break;
        case BatteryGranularityInformation: Data = Scale; Size = sizeof(Scale); break;
        case BatteryManufactureDate: Data = &Date; Size = sizeof(Date); break;
        case BatteryDeviceName: Data = Name; Size = sizeof(Name); break;
        case BatteryManufactureName: Data = Maker; Size = sizeof(Maker); break;
        case BatterySerialNumber: Data = Serial; Size = sizeof(Serial); break;
        default: return STATUS_INVALID_PARAMETER;
    }
    *Returned = Size;
    if (Length < Size)
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Buffer, Data, Size);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SetInformation(PVOID Context, ULONG BatteryTag, BATTERY_SET_INFORMATION_LEVEL Level, PVOID Buffer)
{
    HOST_CHECK(Context == &Miniport && BatteryTag == Tag);
    SetCalls++;
    SeenLevel = Level;
    memcpy(SeenData, Buffer, SeenLength);
    return SetStatus;
}

static ULONG WmiGuids;
static const WMIGUIDREGINFO *WmiGuidList;
static NTSTATUS WmiStatus;
static ULONG WmiSize;

NTSTATUS NTAPI WmiSystemControl(PWMILIB_CONTEXT Context, PDEVICE_OBJECT Device, PIRP Irp, PSYSCTL_IRP_DISPOSITION Disposition)
{
    HOST_CHECK(Device == &Pdo);
    WmiGuids = Context->GuidCount;
    WmiGuidList = Context->GuidList;
    *Disposition = IrpForward;
    return STATUS_WMI_GUID_NOT_FOUND;
}

NTSTATUS NTAPI WmiCompleteRequest(PDEVICE_OBJECT Device, PIRP Irp, NTSTATUS Status, ULONG Used, CCHAR Boost)
{
    HOST_CHECK(Device == &Pdo);
    WmiStatus = Status;
    WmiSize = Used;
    return Status;
}

static VOID Reset(VOID)
{
    HostSetInterruptTime(1000000 * MS);
    Pdo.DriverObject = &Driver;
    memset(&Miniport, 0, sizeof(Miniport));
    Miniport.MajorVersion = BATTERY_CLASS_MAJOR_VERSION;
    Miniport.MinorVersion = BATTERY_CLASS_MINOR_VERSION;
    Miniport.Context = &Miniport;
    Miniport.QueryTag = QueryTag;
    Miniport.QueryInformation = QueryInformation;
    Miniport.SetInformation = SetInformation;
    Miniport.QueryStatus = QueryStatus;
    Miniport.SetStatusNotify = SetNotify;
    Miniport.DisableStatusNotify = DisableNotify;
    Miniport.Pdo = &Pdo;
    Tag = 7;
    TagStatus = StatusStatus = NotifyStatus = InfoStatus = SetStatus = RegisterStatus = EnableStatus = STATUS_SUCCESS;
    TagCalls = StatusCalls = NotifyCalls = DisableCalls = InfoCalls = SetCalls = 0;
    Enables = Disables = NamesFreed = 0;
    Battery = (BATTERY_STATUS){ BATTERY_DISCHARGING, 500, 12000, -900 };
    Information = (BATTERY_INFORMATION){ .Capabilities = BATTERY_SYSTEM_BATTERY, .Technology = 1, .Chemistry = { 'L', 'I', 'O', 'N' },
                                         .DesignedCapacity = 1100, .FullChargedCapacity = 1000, .DefaultAlert1 = 100,
                                         .DefaultAlert2 = 50, .CriticalBias = 3, .CycleCount = 12 };
    WhenDisabled = WhenWaiting = WhenBlocked = NULL;
    TimerDue = 0;
}

static VOID Start(VOID)
{
    Class = NULL;
    HOST_CHECK(BatteryClassInitializeDevice(&Miniport, &Class) == STATUS_SUCCESS && Class != NULL && Enabled);
}

static VOID Stop(VOID)
{
    HOST_CHECK(BatteryClassUnload(Class) == STATUS_SUCCESS);
    HOST_CHECK(!Enabled && Disables == 1 && NamesFreed == 1 && TimerDue == 0);
    HOST_CHECK(HostQueuedWorkItems() == 0 && HostPoolAllocations == HostPoolFrees);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Class = NULL;
}

static VOID Prepare(PREQUEST Request, ULONG Code, const VOID *Input, ULONG InputLength, ULONG OutputLength)
{
    ULONG Size = max(InputLength, OutputLength);

    memset(Request, 0, sizeof(*Request));
    Request->IoStatus.Status = NOT_COMPLETED;
    Request->Buffer = Size ? calloc(1, Size) : NULL;
    if (InputLength)
        memcpy(Request->Buffer, Input, InputLength);
    Request->Irp = HostAllocateIrp(1);
    Request->Irp->UserIosb = &Request->IoStatus;
    Request->Irp->AssociatedIrp.SystemBuffer = Request->Buffer;
    Request->Stack = IoGetCurrentIrpStackLocation(Request->Irp);
    Request->Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Request->Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Request->Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Request->Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
}

/* What the I/O manager and a miniport take from the returned status: a pended IRP is marked, one that is not supported is
   still theirs, and any other status is the one the IRP was completed with */
static VOID Deliver(PREQUEST Request)
{
    BOOLEAN Marked;

    Request->Returned = BatteryClassIoctl(Class, Request->Irp);
    Marked = (Request->Stack->Control & SL_PENDING_RETURNED) != 0;
    if (Request->Returned == STATUS_PENDING)
        HOST_CHECK_MSG(Marked, "request %#x", Request->Stack->Parameters.DeviceIoControl.IoControlCode);
    else if (Request->Returned == STATUS_NOT_SUPPORTED)
        HOST_CHECK_MSG(!Marked && Request->IoStatus.Status == NOT_COMPLETED, "request %#x was completed and handed back",
                       Request->Stack->Parameters.DeviceIoControl.IoControlCode);
    else
        HOST_CHECK_MSG(!Marked && Request->IoStatus.Status == Request->Returned, "request %#x",
                       Request->Stack->Parameters.DeviceIoControl.IoControlCode);
}

static VOID Send(PREQUEST Request, ULONG Code, const VOID *Input, ULONG InputLength, ULONG OutputLength)
{
    Prepare(Request, Code, Input, InputLength, OutputLength);
    Deliver(Request);
}

static VOID SendTag(PREQUEST Request, ULONG Milliseconds)
{
    Send(Request, IOCTL_BATTERY_QUERY_TAG, &Milliseconds, sizeof(Milliseconds), sizeof(ULONG));
    HOST_CHECK(Request->Returned == STATUS_PENDING);
}

static VOID SendStatus(PREQUEST Request, ULONG BatteryTag, ULONG Milliseconds, ULONG PowerState, ULONG Low, ULONG High)
{
    BATTERY_WAIT_STATUS Wait = { BatteryTag, Milliseconds, PowerState, Low, High };

    Send(Request, IOCTL_BATTERY_QUERY_STATUS, &Wait, sizeof(Wait), sizeof(BATTERY_STATUS));
    HOST_CHECK(Request->Returned == STATUS_PENDING);
}

static BOOLEAN Waiting(PREQUEST Request)
{
    return Request->IoStatus.Status == NOT_COMPLETED;
}

static VOID Close(PREQUEST Request)
{
    free(Request->Buffer);
    free(Request->Irp);
    Request->Irp = NULL;
}

#define EXPECT(Request, Final, Length) HOST_CHECK_MSG((Request)->IoStatus.Status == (Final) && (Request)->IoStatus.Information == (Length), \
    "completed with %#x and %lu bytes", (Request)->IoStatus.Status, (unsigned long)(Request)->IoStatus.Information)

static VOID Advance(ULONGLONG Milliseconds)
{
    ULONGLONG End = KeQueryInterruptTime() + Milliseconds * MS;
    ULONG Rounds;

    HostRunWorkItems();
    for (Rounds = 0; TimerDue != 0 && TimerDue <= End && Rounds < 1000; Rounds++)
    {
        HostSetInterruptTime(max(TimerDue, KeQueryInterruptTime()));
        TimerDue = 0;
        HostIrql = DISPATCH_LEVEL;
        TimerDpc->DeferredRoutine(TimerDpc, TimerDpc->DeferredContext, NULL, NULL);
        HostIrql = PASSIVE_LEVEL;
        HostRunWorkItems();
    }
    HOST_CHECK(Rounds < 1000);
    HostSetInterruptTime(End);
}

static VOID Notify(VOID)
{
    HostIrql = DISPATCH_LEVEL;
    HOST_CHECK(BatteryClassStatusNotify(Class) == STATUS_SUCCESS);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
}

static VOID LearnTag(VOID)
{
    REQUEST Request;

    SendTag(&Request, 0);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_SUCCESS, sizeof(ULONG));
    Close(&Request);
    TagCalls = 0;
}

static VOID TestInitialize(VOID)
{
    PVOID Unset = &Pdo;

    Reset();
    Miniport.Pdo = NULL;
    Class = Unset;
    HOST_CHECK(BatteryClassInitializeDevice(&Miniport, &Class) == STATUS_INVALID_DEVICE_REQUEST && Class == Unset && Enables == 0);

    Reset();
    HostPoolFailAfter = 0;
    HOST_CHECK(BatteryClassInitializeDevice(&Miniport, &Class) == STATUS_INSUFFICIENT_RESOURCES && Class == Unset);
    HostPoolFailAfter = -1;

    Reset();
    RegisterStatus = STATUS_OBJECT_NAME_INVALID;
    HOST_CHECK(BatteryClassInitializeDevice(&Miniport, &Class) == STATUS_OBJECT_NAME_INVALID && Class == Unset);
    HOST_CHECK(Enables == 0 && HostPoolAllocations == HostPoolFrees);

    Reset();
    EnableStatus = STATUS_OBJECT_NAME_EXISTS;
    HOST_CHECK(BatteryClassInitializeDevice(&Miniport, &Class) == STATUS_SUCCESS && Enables == 1);
    Stop();

    Reset();
    Start();
    HOST_CHECK(TagCalls == 0 && StatusCalls == 0 && InfoCalls == 0);
    Stop();
}

static VOID TestInitializeAsWindows(VOID)
{
    PVOID Unset = &Pdo;

    Reset();
    Class = Unset;
    Miniport.MajorVersion = BATTERY_CLASS_MAJOR_VERSION + 1;
    HOST_CHECK(BatteryClassInitializeDevice(&Miniport, &Class) == STATUS_REVISION_MISMATCH && Class == Unset);
    if (Class != Unset)
        Stop();

    Reset();
    Class = Unset;
    EnableStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(BatteryClassInitializeDevice(&Miniport, &Class) == STATUS_SUCCESS && Class != Unset);
    if (Class != Unset)
        Stop();
}

static VOID TestTag(VOID)
{
    REQUEST Request, Second;

    Reset();
    Start();
    SendTag(&Request, 0);
    HOST_CHECK(Waiting(&Request) && TagCalls == 0);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_SUCCESS, sizeof(ULONG));
    HOST_CHECK(*(PULONG)Request.Buffer == 7 && TagCalls == 1 && Request.Irp->PendingReturned);
    Close(&Request);

    Send(&Request, IOCTL_BATTERY_QUERY_TAG, NULL, 0, sizeof(ULONG));
    HOST_CHECK(Request.Returned == STATUS_PENDING);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_SUCCESS, sizeof(ULONG));
    HOST_CHECK(*(PULONG)Request.Buffer == 7);
    Close(&Request);

    TagStatus = STATUS_NO_SUCH_DEVICE;
    SendTag(&Request, 0);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_NO_SUCH_DEVICE, sizeof(ULONG));
    HOST_CHECK(*(PULONG)Request.Buffer == BATTERY_TAG_INVALID);
    Close(&Request);

    TagCalls = 0;
    SendTag(&Request, 300);
    SendTag(&Second, (ULONG)-1);
    Advance(299);
    HOST_CHECK(Waiting(&Request) && Waiting(&Second));
    Advance(1);
    EXPECT(&Request, STATUS_NO_SUCH_DEVICE, sizeof(ULONG));
    HOST_CHECK(Waiting(&Second) && TagCalls == 0);
    Close(&Request);

    Advance(100000);
    HOST_CHECK(Waiting(&Second) && TagCalls == 0);
    TagStatus = STATUS_SUCCESS;
    Tag = BATTERY_TAG_INVALID;
    Notify();
    HOST_CHECK(Waiting(&Second) && TagCalls == 1);
    Tag = 8;
    Notify();
    HOST_CHECK(Waiting(&Second) && TagCalls == 1);
    Advance(1000);
    EXPECT(&Second, STATUS_SUCCESS, sizeof(ULONG));
    HOST_CHECK(*(PULONG)Second.Buffer == 8 && TagCalls == 2);
    Close(&Second);
    Stop();
}

static VOID TestStatus(VOID)
{
    REQUEST Request, Second;

    Reset();
    Start();
    SendStatus(&Request, 7, 0, 0, 0, 0);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_NO_SUCH_DEVICE, 0);
    HOST_CHECK(StatusCalls == 0);
    Close(&Request);

    LearnTag();
    SendStatus(&Request, 6, 0, 0, 0, 0);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_NO_SUCH_DEVICE, 0);
    Close(&Request);

    SendStatus(&Request, 7, 0, 0, 0, 0);
    HOST_CHECK(Waiting(&Request) && StatusCalls == 0);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_SUCCESS, sizeof(BATTERY_STATUS));
    HOST_CHECK(!memcmp(Request.Buffer, &Battery, sizeof(Battery)) && StatusCalls == 1 && NotifyCalls == 0 && DisableCalls == 1);
    Close(&Request);

    SendStatus(&Request, 7, (ULONG)-1, BATTERY_DISCHARGING, 400, 600);
    SendStatus(&Second, 7, 5000, BATTERY_DISCHARGING, 450, 700);
    HostRunWorkItems();
    HOST_CHECK(Waiting(&Request) && Waiting(&Second) && StatusCalls == 1 && NotifyCalls == 1);
    HOST_CHECK(Armed.PowerState == BATTERY_DISCHARGING && Armed.LowCapacity == 450 && Armed.HighCapacity == 600);
    Advance(4999);
    HOST_CHECK(Waiting(&Second));
    Advance(1);
    EXPECT(&Second, STATUS_SUCCESS, sizeof(BATTERY_STATUS));
    HOST_CHECK(Waiting(&Request) && StatusCalls == 2 && Armed.LowCapacity == 400);
    Close(&Second);

    Battery.Capacity = 600;
    Notify();
    HOST_CHECK(Waiting(&Request) && StatusCalls == 3);
    Battery.Capacity = 601;
    Notify();
    HOST_CHECK(Waiting(&Request) && StatusCalls == 3);
    Advance(1000);
    EXPECT(&Request, STATUS_SUCCESS, sizeof(BATTERY_STATUS));
    HOST_CHECK(((PBATTERY_STATUS)Request.Buffer)->Capacity == 601 && StatusCalls == 4 && DisableCalls == 2);
    Close(&Request);

    SendStatus(&Request, 7, (ULONG)-1, BATTERY_DISCHARGING, 0, 1000);
    HostRunWorkItems();
    HOST_CHECK(Waiting(&Request));
    StatusStatus = STATUS_NO_SUCH_DEVICE;
    Advance(2000);
    Notify();
    EXPECT(&Request, STATUS_NO_SUCH_DEVICE, 0);
    Close(&Request);
    Stop();
}

static VOID TestPolling(VOID)
{
    REQUEST Request;
    ULONG Pass;

    for (Pass = 0; Pass < 2; Pass++)
    {
        Reset();
        if (Pass == 0)
            Miniport.SetStatusNotify = NULL, Miniport.DisableStatusNotify = NULL;
        else
            NotifyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
        Start();
        LearnTag();
        SendStatus(&Request, 7, (ULONG)-1, BATTERY_DISCHARGING, 400, 600);
        HostRunWorkItems();
        HOST_CHECK(Waiting(&Request) && StatusCalls == 1);
        Advance(19999);
        HOST_CHECK(Waiting(&Request) && StatusCalls == 1);
        Advance(1);
        HOST_CHECK(Waiting(&Request) && StatusCalls == 2);
        Battery.PowerState = BATTERY_POWER_ON_LINE;
        Advance(20000);
        EXPECT(&Request, STATUS_SUCCESS, sizeof(BATTERY_STATUS));
        HOST_CHECK(StatusCalls == 3 && TimerDue == 0);
        Close(&Request);
        Stop();
    }
}

static VOID TestUpdateData(VOID)
{
    BATTERY_MINIPORT_UPDATE_DATA Update = { 0 };
    REQUEST Request;

    Reset();
    Start();
    LearnTag();
    SendStatus(&Request, 7, (ULONG)-1, BATTERY_DISCHARGING, 400, 600);
    HostRunWorkItems();
    HOST_CHECK(NotifyCalls == 1 && StatusCalls == 1);
    HOST_CHECK(BatteryClassUpdateData(Class, &Update) == STATUS_SUCCESS);
    HostRunWorkItems();
    HOST_CHECK(Waiting(&Request) && NotifyCalls == 2 && StatusCalls == 1);
    HOST_CHECK(IoCancelIrp(Request.Irp));
    EXPECT(&Request, STATUS_CANCELLED, 0);
    Close(&Request);
    Stop();
}

static VOID TestCancel(VOID)
{
    REQUEST Request, Second;
    ULONG Forever = (ULONG)-1;

    Reset();
    TagStatus = STATUS_NO_SUCH_DEVICE;
    Start();
    SendTag(&Request, Forever);
    SendTag(&Second, Forever);
    HostRunWorkItems();
    HOST_CHECK(IoCancelIrp(Request.Irp) && KeGetCurrentIrql() == PASSIVE_LEVEL);
    EXPECT(&Request, STATUS_CANCELLED, 0);
    HOST_CHECK(Waiting(&Second));
    Close(&Request);

    Prepare(&Request, IOCTL_BATTERY_QUERY_TAG, &Forever, sizeof(Forever), sizeof(ULONG));
    Request.Irp->Cancel = TRUE;
    Deliver(&Request);
    HOST_CHECK(Request.Returned == STATUS_PENDING);
    EXPECT(&Request, STATUS_CANCELLED, 0);
    Close(&Request);

    Stop();
    EXPECT(&Second, STATUS_DEVICE_REMOVED, 0);
    Close(&Second);
}

static VOID TestInformation(VOID)
{
    BATTERY_QUERY_INFORMATION Query = { 7, BatteryInformation, 5 };
    REQUEST Request;

    Reset();
    Start();
    Send(&Request, IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query), sizeof(BATTERY_INFORMATION));
    HostRunWorkItems();
    EXPECT(&Request, STATUS_SUCCESS, sizeof(BATTERY_INFORMATION));
    HOST_CHECK(!memcmp(Request.Buffer, &Information, sizeof(Information)) && !memcmp(&SeenQuery, &Query, sizeof(Query)));
    Close(&Request);

    Query.InformationLevel = BatteryEstimatedTime;
    Send(&Request, IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query), sizeof(ULONG) - 1);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_BUFFER_TOO_SMALL, sizeof(ULONG));
    Close(&Request);

    Query.BatteryTag = 6;
    Send(&Request, IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query), sizeof(ULONG));
    HostRunWorkItems();
    EXPECT(&Request, STATUS_NO_SUCH_DEVICE, 0);
    Close(&Request);
    Stop();
}

/* A miniport that does not support a request ends it: the IRP must not come back to be handled a second time */
static VOID TestNotSupportedByMiniport(VOID)
{
    BATTERY_QUERY_INFORMATION Query = { 7, BatteryUniqueID, 0 };
    ULONG Set[3] = { 7, BatteryCriticalBias, 1 };
    REQUEST Request;

    Reset();
    InfoStatus = SetStatus = STATUS_NOT_SUPPORTED;
    Start();
    Send(&Request, IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query), 64);
    HOST_CHECK(Request.Returned == STATUS_PENDING);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_NOT_SUPPORTED, 0);
    Close(&Request);

    SeenLength = 4;
    Send(&Request, IOCTL_BATTERY_SET_INFORMATION, Set, sizeof(Set), 0);
    HOST_CHECK(Request.Returned == STATUS_PENDING);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_NOT_SUPPORTED, 0);
    Close(&Request);
    Stop();

    Reset();
    Miniport.SetInformation = NULL;
    Start();
    Send(&Request, IOCTL_BATTERY_SET_INFORMATION, Set, sizeof(Set), 0);
    HOST_CHECK(Request.Returned == STATUS_PENDING);
    HostRunWorkItems();
    EXPECT(&Request, STATUS_NOT_SUPPORTED, 0);
    Close(&Request);
    Stop();
}

static VOID TestSetInformation(VOID)
{
    static const struct
    {
        ULONG Level, Type, Capabilities, Length;
        NTSTATUS Status;
    } Cases[] =
    {
        { BatteryCriticalBias, 1, 0, 4, STATUS_SUCCESS },
        { BatteryCharge, 0, 0, 0, STATUS_SUCCESS },
        { BatteryDischarge, 0, 0, 0, STATUS_SUCCESS },
        { BatteryChargingSource, 1, 0, 4, STATUS_SUCCESS },
        { BatteryChargingSource, 1, BATTERY_SET_CHARGINGSOURCE_SUPPORTED, 8, STATUS_SUCCESS },
        { BatteryChargerId, 1, 0, 16, STATUS_SUCCESS },
        { BatteryChargerStatus, BatteryChargingSourceType_USB, 0, 56, STATUS_SUCCESS },
        { BatteryChargerStatus, BatteryChargingSourceType_AC, 0, 56, STATUS_INVALID_PARAMETER },
        { BatteryChargerStatus + 1, 1, 0, 56, STATUS_INVALID_PARAMETER },
    };
    ULONG Input[16], Index, Length;
    REQUEST Request;

    Reset();
    Start();
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        memset(Input, 0x5A, sizeof(Input));
        Input[0] = 7;
        Input[1] = Cases[Index].Level;
        Input[2] = Cases[Index].Type;
        Information.Capabilities = Cases[Index].Capabilities;
        Length = SeenLength = Cases[Index].Length;
        SetCalls = 0;
        Send(&Request, IOCTL_BATTERY_SET_INFORMATION, Input, 8 + Length, 0);
        HostRunWorkItems();
        EXPECT(&Request, Cases[Index].Status, 0);
        HOST_CHECK(SetCalls == (Cases[Index].Status == STATUS_SUCCESS));
        if (SetCalls)
            HOST_CHECK(SeenLevel == Cases[Index].Level && !memcmp(SeenData, &Input[2], Length));
        Close(&Request);

        if (Cases[Index].Status != STATUS_SUCCESS)
            continue;
        SetCalls = SeenLength = 0;
        Send(&Request, IOCTL_BATTERY_SET_INFORMATION, Input, 8 + Length - 1, 0);
        HostRunWorkItems();
        HOST_CHECK(Request.IoStatus.Status == STATUS_INVALID_BUFFER_SIZE && SetCalls == 0);
        Close(&Request);
    }

    SetCalls = 0;
    Input[1] = BatteryCriticalBias;
    Send(&Request, IOCTL_BATTERY_SET_INFORMATION, Input, 12, 4);
    HostRunWorkItems();
    HOST_CHECK(Request.IoStatus.Status == STATUS_INVALID_BUFFER_SIZE && SetCalls == 0);
    Close(&Request);

    Input[0] = 7;
    Input[1] = BatteryChargingSource;
    InfoStatus = STATUS_NO_SUCH_DEVICE;
    Send(&Request, IOCTL_BATTERY_SET_INFORMATION, Input, 16, 0);
    HostRunWorkItems();
    HOST_CHECK(Request.IoStatus.Status == STATUS_NO_SUCH_DEVICE && SetCalls == 0);
    Close(&Request);
    Stop();
}

static VOID TestLengths(VOID)
{
    static const struct
    {
        ULONG Code, Input, Output;
    } Cases[] =
    {
        { IOCTL_BATTERY_QUERY_TAG, 4, 3 },
        { IOCTL_BATTERY_QUERY_TAG, 4, 5 },
        { IOCTL_BATTERY_QUERY_TAG, 3, 4 },
        { IOCTL_BATTERY_QUERY_TAG, 5, 4 },
        { IOCTL_BATTERY_QUERY_STATUS, sizeof(BATTERY_WAIT_STATUS) - 1, sizeof(BATTERY_STATUS) },
        { IOCTL_BATTERY_QUERY_STATUS, sizeof(BATTERY_WAIT_STATUS) + 1, sizeof(BATTERY_STATUS) },
        { IOCTL_BATTERY_QUERY_STATUS, sizeof(BATTERY_WAIT_STATUS), sizeof(BATTERY_STATUS) - 1 },
        { IOCTL_BATTERY_QUERY_STATUS, sizeof(BATTERY_WAIT_STATUS), sizeof(BATTERY_STATUS) + 1 },
        { IOCTL_BATTERY_QUERY_INFORMATION, sizeof(BATTERY_QUERY_INFORMATION) - 1, 64 },
        { IOCTL_BATTERY_QUERY_INFORMATION, sizeof(BATTERY_QUERY_INFORMATION) + 1, 64 },
    };
    ULONG Input[8] = { 7 }, Index;
    REQUEST Request;

    Reset();
    Start();
    LearnTag();
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Send(&Request, Cases[Index].Code, Input, Cases[Index].Input, Cases[Index].Output);
        HostRunWorkItems();
        HOST_CHECK_MSG(Request.IoStatus.Status == STATUS_INVALID_BUFFER_SIZE, "case %u ended with %#x", Index, Request.IoStatus.Status);
        Close(&Request);
    }
    HOST_CHECK(TagCalls == 0 && StatusCalls == 0 && InfoCalls == 0);
    Stop();
}

static VOID TestForeignRequest(VOID)
{
    ULONG Input = 0;
    REQUEST Request;

    Reset();
    Start();
    Send(&Request, CTL_CODE(FILE_DEVICE_BATTERY, 0x101, METHOD_BUFFERED, FILE_READ_ACCESS), &Input, sizeof(Input), sizeof(Input));
    HOST_CHECK(Request.Returned == STATUS_NOT_SUPPORTED && HostQueuedWorkItems() == 0);
    Close(&Request);
    Stop();
}

static REQUEST Late[4];

static VOID SendLate(VOID)
{
    BATTERY_WAIT_STATUS Wait = { 7, (ULONG)-1, BATTERY_DISCHARGING, 0, 1000 };
    BATTERY_QUERY_INFORMATION Query = { 7, BatteryInformation, 0 };
    ULONG Set[3] = { 7, BatteryCriticalBias, 1 }, Forever = (ULONG)-1;

    SeenLength = 4;
    Send(&Late[0], IOCTL_BATTERY_QUERY_TAG, &Forever, sizeof(Forever), sizeof(ULONG));
    Send(&Late[1], IOCTL_BATTERY_QUERY_STATUS, &Wait, sizeof(Wait), sizeof(BATTERY_STATUS));
    Send(&Late[2], IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query), sizeof(BATTERY_INFORMATION));
    Send(&Late[3], IOCTL_BATTERY_SET_INFORMATION, Set, sizeof(Set), 0);
}

static VOID NotifyLate(VOID)
{
    HOST_CHECK(BatteryClassStatusNotify(Class) == STATUS_SUCCESS);
}

static VOID TestUnload(VOID)
{
    REQUEST Request, Second;
    ULONG Index;

    Reset();
    Start();
    LearnTag();
    SendStatus(&Request, 7, (ULONG)-1, BATTERY_DISCHARGING, 400, 600);
    HostRunWorkItems();
    SendTag(&Second, 0);
    WhenWaiting = NotifyLate;
    Stop();
    HOST_CHECK(WhenWaiting == NULL);
    EXPECT(&Request, STATUS_DEVICE_REMOVED, 0);
    HOST_CHECK(!Waiting(&Second));
    Close(&Request);
    Close(&Second);

    /* Requests that arrive while the class waits for its last work */
    Reset();
    Start();
    LearnTag();
    WhenWaiting = SendLate;
    Stop();
    HOST_CHECK(WhenWaiting == NULL && InfoCalls == 0 && SetCalls == 0);
    for (Index = 0; Index < RTL_NUMBER_OF(Late); Index++)
    {
        HOST_CHECK_MSG(Late[Index].Returned == STATUS_DEVICE_REMOVED, "request %u returned %#x", Index, Late[Index].Returned);
        EXPECT(&Late[Index], STATUS_DEVICE_REMOVED, 0);
        Close(&Late[Index]);
    }
}

static REQUEST Leaving;
static PDRIVER_CANCEL LeavingRoutine;

static VOID RunCancel(VOID)
{
    PDRIVER_CANCEL Routine = LeavingRoutine;

    LeavingRoutine = NULL;
    if (!Routine)
        return;
    IoAcquireCancelSpinLock(&Leaving.Irp->CancelIrql);
    Routine(&Pdo, Leaving.Irp);
}

/* Another processor has begun to cancel a wait when the class goes away */
static VOID TestCancelDuringUnload(VOID)
{
    Reset();
    TagStatus = STATUS_NO_SUCH_DEVICE;
    Start();
    SendTag(&Leaving, (ULONG)-1);
    HostRunWorkItems();
    Leaving.Irp->Cancel = TRUE;
    LeavingRoutine = IoSetCancelRoutine(Leaving.Irp, NULL);
    HOST_CHECK(LeavingRoutine != NULL);
    WhenBlocked = RunCancel;
    Stop();
    HOST_CHECK_MSG(LeavingRoutine == NULL, "the class data was freed before the wait was cancelled");
    EXPECT(&Leaving, STATUS_CANCELLED, 0);
    Close(&Leaving);
}

static VOID TestWmi(VOID)
{
    static const GUID Own = { 1, 2, 3, { 4 } };
    WMIGUIDREGINFO OwnList[1] = { { &Own, 1, 0 } };
    WMILIB_CONTEXT Context = { 0 };
    SYSCTL_IRP_DISPOSITION Disposition;
    ULONG Buffer[128], Lengths, Index;
    PBATTERY_WMI_STATIC_DATA Static = (PVOID)Buffer;
    PBATTERY_WMI_STATUS Status = (PVOID)Buffer;
    static const ULONG Sizes[] = { sizeof(BATTERY_WMI_STATUS), sizeof(BATTERY_WMI_RUNTIME), sizeof(BATTERY_WMI_TEMPERATURE),
                                   sizeof(BATTERY_WMI_FULL_CHARGED_CAPACITY), sizeof(BATTERY_WMI_CYCLE_COUNT),
                                   FIELD_OFFSET(BATTERY_WMI_STATIC_DATA, Strings) + 4 * sizeof(USHORT) + 8 + 10 + 4 };
    static const ULONG Values[] = { 500, 3600, 2982, 1000, 12 };
    static const UCHAR Strings[] = { 8, 0, 'C', 0, 'e', 0, 'l', 0, 'l', 0, 10, 0, 'W', 0, 'o', 0, 'r', 0, 'k', 0, 's', 0,
                                     4, 0, '7', 0, '7', 0, 0, 0 };
    static const WCHAR Date[] = L"20240309000000.000000+000";
    PIRP Irp = HostAllocateIrp(1);

    Reset();
    Start();
    Context.GuidCount = 1;
    Context.GuidList = OwnList;
    for (Index = 0; Index < 2; Index++)
    {
        HOST_CHECK(BatteryClassSystemControl(Class, &Context, &Pdo, Irp, &Disposition) == STATUS_WMI_GUID_NOT_FOUND);
        HOST_CHECK(Disposition == IrpForward && WmiGuids == 7 && IsEqualGUID(WmiGuidList[0].Guid, &Own));
        HOST_CHECK(IsEqualGUID(WmiGuidList[1].Guid, &BATTERY_STATUS_WMI_GUID) && WmiGuidList[1].InstanceCount == 1);
        HOST_CHECK(IsEqualGUID(WmiGuidList[6].Guid, &BATTERY_STATIC_DATA_WMI_GUID));
    }
    HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, 0, &Lengths, sizeof(Buffer), (PUCHAR)Buffer) == STATUS_WMI_GUID_NOT_FOUND);
    HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, 7, &Lengths, sizeof(Buffer), (PUCHAR)Buffer) == STATUS_WMI_GUID_NOT_FOUND);
    for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
    {
        memset(Buffer, 0xCC, sizeof(Buffer));
        Lengths = 0;
        HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, Index + 1, &Lengths, Sizes[Index] - 1, (PUCHAR)Buffer) == STATUS_BUFFER_TOO_SMALL);
        HOST_CHECK(WmiStatus == STATUS_BUFFER_TOO_SMALL && WmiSize == Sizes[Index] && Lengths == 0);
        HOST_CHECK(((PUCHAR)Buffer)[Sizes[Index] - 1] == 0xCC);
        HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, Index + 1, NULL, 0, NULL) == STATUS_BUFFER_TOO_SMALL);
        HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, Index + 1, &Lengths, Sizes[Index], (PUCHAR)Buffer) == STATUS_SUCCESS);
        HOST_CHECK(WmiSize == Sizes[Index] && Lengths == Sizes[Index] && Buffer[0] == 7 && ((PUCHAR)Buffer)[Sizes[Index]] == 0xCC);
        if (Index < RTL_NUMBER_OF(Values))
            HOST_CHECK(Buffer[1] == Values[Index]);
    }
    HOST_CHECK(!memcmp(Static->ManufactureDate, Date, sizeof(Static->ManufactureDate)) && Static->Granularity[3].Capacity == 400);
    HOST_CHECK(Static->Capabilities == BATTERY_SYSTEM_BATTERY && Static->Technology == 1 && !memcmp(&Static->Chemistry, "LION", 4));
    HOST_CHECK(Static->DesignedCapacity == 1100 && Static->DefaultAlert1 == 100 && Static->DefaultAlert2 == 50 && Static->CriticalBias == 3);
    HOST_CHECK(!memcmp(Static->Strings, Strings, sizeof(Strings)));

    HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, 1, &Lengths, sizeof(Buffer), (PUCHAR)Buffer) == STATUS_SUCCESS);
    HOST_CHECK(Status->Discharging && !Status->Charging && !Status->PowerOnline && !Status->Critical);
    HOST_CHECK(Status->DischargeRate == 900 && Status->ChargeRate == 0 && Status->Voltage == 12000);
    Battery = (BATTERY_STATUS){ BATTERY_POWER_ON_LINE | BATTERY_CHARGING | BATTERY_CRITICAL, 10, 11000, 700 };
    HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, 1, &Lengths, sizeof(Buffer), (PUCHAR)Buffer) == STATUS_SUCCESS);
    HOST_CHECK(!Status->Discharging && Status->Charging && Status->PowerOnline && Status->Critical && Status->ChargeRate == 700);
    Battery.Rate = (LONG)BATTERY_UNKNOWN_RATE;
    HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, 1, &Lengths, sizeof(Buffer), (PUCHAR)Buffer) == STATUS_SUCCESS);
    HOST_CHECK(Status->ChargeRate == 0 && Status->DischargeRate == 0);

    TagStatus = STATUS_NO_SUCH_DEVICE;
    HOST_CHECK(BatteryClassQueryWmiDataBlock(Class, &Pdo, Irp, 1, &Lengths, sizeof(Buffer), (PUCHAR)Buffer) == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(WmiStatus == STATUS_NO_SUCH_DEVICE && WmiSize == 0);
    Stop();
    free(Irp);
}

int main(void)
{
    HOST_CHECK(DriverEntry(&Driver, NULL) == STATUS_SUCCESS);
    TestInitialize();
    TestInitializeAsWindows();
    TestTag();
    TestStatus();
    TestPolling();
    TestUpdateData();
    TestCancel();
    TestInformation();
    TestNotSupportedByMiniport();
    TestSetInformation();
    TestLengths();
    TestForeignRequest();
    TestUnload();
    TestCancelDuringUnload();
    TestWmi();
    return HOST_CHECK_DONE();
}
