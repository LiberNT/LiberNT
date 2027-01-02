/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Thermal zones and fans on simulated firmware, from enumeration to the last cooling request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"
#include "ntos/bus/event.h"
#include <wdmguid.h>
#include <poclass.h>
#include <oprghdlr.h>
#include <libernt/drivers/acpi/acpithermal.h>

/* The kernel takes these from the GUID library; only their identity matters here */
const GUID GUID_ACPI_INTERFACE_STANDARD = {1};
const GUID GUID_ACPI_INTERFACE_STANDARD2 = {2};
const GUID GUID_BUS_INTERFACE_STANDARD = {3};
const GUID GUID_BUS_TYPE_ACPI = {4};
const GUID GUID_BUS_TYPE_PCI = {5};
const GUID GUID_DEVICE_FAN = {6};
const GUID GUID_DEVICE_PROCESSOR = {7};
const GUID GUID_DEVICE_SYS_BUTTON = {8};
const GUID GUID_DEVICE_THERMAL_ZONE = {9};
const GUID GUID_MSIX_TABLE_CONFIG_INTERFACE = {10};
const GUID GUID_THERMAL_COOLING_INTERFACE = {11};

NTSTATUS LbpDecodeResources(AML_VALUE *Value, PBUS_DEVICE Device, HAL_ACPI_PCI_ROOT_INFO *Root) { return STATUS_SUCCESS; }
VOID NTAPI HalpConfigurePciRootBridge(const HAL_ACPI_PCI_ROOT_INFO *Root) { HOST_CHECK(0); }
PBUS_DEVICE LbpController(AML_NODE *Node) { return Node->Binding; }
BOOLEAN LbpDebuggerPath(PBUS_DEVICE Device) { return FALSE; }
NTSTATUS LbpAcpiControl(PBUS_DEVICE Device, PIRP Irp) { return STATUS_NOT_SUPPORTED; }
VOID LbpFreeMessages(PBUS_DEVICE Device) { }
VOID LbpFreeConnections(PBUS_DEVICE Device) { HOST_CHECK(!Device->Connections); }
VOID LbpAnnounceSlot(PBUS_DEVICE Bus) { }
NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }
POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State) { return State; }
VOID LbpSendNotify(AML_NODE *Node, ULONGLONG Code) { HOST_CHECK(0); }
VOID LbpCreateWake(PBUS_DEVICE Device) { }
VOID LbpStartWake(PBUS_DEVICE Device) { }
VOID LbpQueryPower(PBUS_DEVICE Device, PDEVICE_CAPABILITIES Caps) { HOST_CHECK(!Device->Fdo); }
VOID LbpStopWake(PBUS_DEVICE Device) { }
VOID LbpCheckSignal(PBUS_DEVICE Device, BOOLEAN Named) { HOST_CHECK(0); }
VOID LbpSignalWake(PBUS_DEVICE Device) { HOST_CHECK(!Device->Fdo); }
NTSTATUS LbpWaitWake(PBUS_DEVICE Device, PIRP Irp) { HOST_CHECK(0); return STATUS_NOT_SUPPORTED; }
static VOID LbpNotifyButton(PBUS_DEVICE Device, ULONG Code) { HOST_CHECK(0); }
static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
static ULONG Messages;
#undef DPRINT1
#define DPRINT1(...) ((void)++Messages)
#include "thermal_module.h"
#include "ntos/bus/acpiids.c"
#include "ntos/bus/bus.c"
#include "ntos/bus/thermal.c"

#define ICE 2732
#define NONE MAXULONG

typedef struct _TARGET
{
    PCSTR Path;
    BOOLEAN Active, Passive;
    ULONG Requests, Created;
} TARGET;

typedef struct _COOLING_REQUEST
{
    TARGET *Target;
    BOOLEAN Active, Passive, Engaged;
    UCHAR Limit;
} COOLING_REQUEST;

static TARGET Cpu = {"\\_SB.CPUX"}, Gpu = {"\\_SB.GPUX"};
static COOLING_REQUEST *LastRequest;
static DRIVER_OBJECT Driver;
static DRIVER_EXTENSION Extension;
static DEVICE_OBJECT BusObject;
static struct { const GUID *Class; PBUS_DEVICE Device; } Interfaces[16];
static ULONG InterfaceCount;

NTSTATUS NTAPI
IoRegisterDeviceInterface(PDEVICE_OBJECT Object, const GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Name)
{
    Interfaces[InterfaceCount].Class = Class;
    Interfaces[InterfaceCount++].Device = Object->DeviceExtension;
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, 4, 'tseT');
    Name->Length = 2;
    Name->MaximumLength = 4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable) { return Name->Buffer ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL; }

static TARGET *
FindTarget(PDEVICE_OBJECT Object)
{
    PBUS_DEVICE Device = Object->DeviceExtension;

    return Device->Node == Firmware(Cpu.Path) ? &Cpu : Device->Node == Firmware(Gpu.Path) ? &Gpu : NULL;
}

/* What a target supports is known when the request is made and does not change for that request */
NTSTATUS NTAPI
PoCreateThermalRequest(PVOID *Request, PDEVICE_OBJECT Target, PDEVICE_OBJECT Policy, PCOUNTED_REASON_CONTEXT Reason, ULONG Flags)
{
    COOLING_REQUEST *New = calloc(1, sizeof(*New));

    HOST_CHECK(Target != Policy && Reason->Version == POWER_REQUEST_CONTEXT_VERSION && !Flags);
    HOST_CHECK(((PBUS_DEVICE)Policy->DeviceExtension)->Node->Value.Kind == AmlThermal);
    New->Target = FindTarget(Target);
    HOST_CHECK(New->Target != NULL);
    New->Active = New->Target->Active;
    New->Passive = New->Target->Passive;
    New->Limit = 100;
    ++New->Target->Requests;
    ++New->Target->Created;
    *Request = LastRequest = New;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
PoGetThermalRequestSupport(PVOID Request, PO_THERMAL_REQUEST_TYPE Type)
{
    return Type == PoThermalRequestActive ? ((COOLING_REQUEST *)Request)->Active : ((COOLING_REQUEST *)Request)->Passive;
}

NTSTATUS NTAPI
PoSetThermalActiveCooling(PVOID Request, BOOLEAN Engaged)
{
    HOST_CHECK(((COOLING_REQUEST *)Request)->Active);
    ((COOLING_REQUEST *)Request)->Engaged = Engaged;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
PoSetThermalPassiveCooling(PVOID Request, UCHAR Limit)
{
    HOST_CHECK(((COOLING_REQUEST *)Request)->Passive && Limit <= 100);
    ((COOLING_REQUEST *)Request)->Limit = Limit;
    return STATUS_SUCCESS;
}

VOID NTAPI
PoDeleteThermalRequest(PVOID Request)
{
    --((COOLING_REQUEST *)Request)->Target->Requests;
    if (LastRequest == Request)
        LastRequest = NULL;
    free(Request);
}

typedef struct _REQUEST
{
    PIRP Irp;
    IO_STATUS_BLOCK Result;
    union { UCHAR Bytes[sizeof(ACPI_THERMAL_INFORMATION_EX)]; ULONG Number; ACPI_THERMAL_INFORMATION_EX Info; THERMAL_INFORMATION Legacy; THERMAL_WAIT_READ Read; } Buffer;
} REQUEST;

static PBUS_DEVICE
Device(PCSTR Path)
{
    HOST_CHECK(Firmware(Path)->Binding != NULL);
    return Firmware(Path)->Binding;
}

static PIO_STACK_LOCATION
Prepare(REQUEST *Request, UCHAR Major, UCHAR Minor)
{
    PIO_STACK_LOCATION Stack;

    Request->Irp = IoAllocateIrp(1, FALSE);
    Request->Result.Status = STATUS_PENDING;
    Request->Irp->UserIosb = &Request->Result;
    Request->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Request->Irp);
    Stack->MajorFunction = Major;
    Stack->MinorFunction = Minor;
    return Stack;
}

/* The last reference to an object may outlive its deletion, so the memory goes at the end of the test */
static PDEVICE_OBJECT Deleted[16];
static ULONG DeletedCount;

VOID NTAPI
IoDeleteDevice(PDEVICE_OBJECT Object)
{
    PDEVICE_OBJECT *Link = &Object->DriverObject->DeviceObject;
    ULONG Index = InterlockedIncrement((PLONG)&DeletedCount) - 1;

    while (*Link && *Link != Object)
        Link = &(*Link)->NextDevice;
    if (*Link)
        *Link = Object->NextDevice;
    HOST_CHECK(Index < RTL_NUMBER_OF(Deleted));
    if (Index < RTL_NUMBER_OF(Deleted))
        Deleted[Index] = Object;
}

static NTSTATUS
Send(REQUEST *Request, PBUS_DEVICE Target)
{
    NTSTATUS Status = IoCallDriver(Target->Self, Request->Irp);

    if (Status == STATUS_PENDING)
        return Status;
    HOST_CHECK(Request->Result.Status == Status);
    IoFreeIrp(Request->Irp);
    Request->Irp = NULL;
    return Status;
}

static NTSTATUS
Control(REQUEST *Request, PBUS_DEVICE Target, ULONG Code, ULONG In, ULONG Out)
{
    PIO_STACK_LOCATION Stack = Prepare(Request, IRP_MJ_DEVICE_CONTROL, 0);

    Request->Irp->AssociatedIrp.SystemBuffer = &Request->Buffer;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = In;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Out;
    return Send(Request, Target);
}

static NTSTATUS
Query(REQUEST *Request, PCSTR Zone, ULONG Stamp)
{
    RtlFillMemory(&Request->Buffer, sizeof(Request->Buffer), 0xCC);
    Request->Buffer.Number = Stamp;
    return Control(Request, Device(Zone), IOCTL_THERMAL_QUERY_INFORMATION, sizeof(ULONG), sizeof(ACPI_THERMAL_INFORMATION_EX));
}

/* The answer to a request that waited */
static NTSTATUS
Finish(REQUEST *Request)
{
    NTSTATUS Status = Request->Result.Status;

    HOST_CHECK(Request->Irp && Status != STATUS_PENDING);
    if (Request->Irp && Status != STATUS_PENDING)
        IoFreeIrp(Request->Irp);
    Request->Irp = NULL;
    return Status;
}

static NTSTATUS
SendByte(PCSTR Zone, ULONG Code, UCHAR Value)
{
    REQUEST Request;

    Request.Buffer.Bytes[0] = Value;
    return Control(&Request, Device(Zone), Code, sizeof(Value), 0);
}

static NTSTATUS Cool(PCSTR Zone, UCHAR Level) { return SendByte(Zone, IOCTL_RUN_ACTIVE_COOLING_METHOD, Level); }
static NTSTATUS Limit(PCSTR Zone, UCHAR Percent) { return SendByte(Zone, IOCTL_THERMAL_SET_PASSIVE_LIMIT, Percent); }
static NTSTATUS Policy(PCSTR Zone, UCHAR Mode) { return SendByte(Zone, IOCTL_THERMAL_SET_COOLING_POLICY, Mode); }
static VOID Notify(PCSTR Path, ULONG Code) { LbpDeliverNotify(NULL, Firmware(Path), Code); }

static VOID
Set(PCSTR Path, ULONG Number)
{
    HOST_CHECK(Firmware(Path)->Value.Kind == AmlInteger);
    Firmware(Path)->Value.Number = Number;
}

static NTSTATUS
Pnp(PBUS_DEVICE Target, UCHAR Minor)
{
    REQUEST Request;

    Prepare(&Request, IRP_MJ_PNP, Minor);
    return Send(&Request, Target);
}

static NTSTATUS
Power(PBUS_DEVICE Target, DEVICE_POWER_STATE State)
{
    REQUEST Request;
    PIO_STACK_LOCATION Stack = Prepare(&Request, IRP_MJ_POWER, IRP_MN_SET_POWER);

    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State.DeviceState = State;
    return Send(&Request, Target);
}

static BOOLEAN FanA(VOID) { return Read("\\_SB.PFNA.STAT") == 1; }
static BOOLEAN FanB(VOID) { return Device("\\_SB.FANB")->PowerState == PowerDeviceD0; }

static VOID
Enumerate(PCSTR Path)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    NTSTATUS Status;

    KeWaitForSingleObject(&Bus.Lock, Executive, KernelMode, FALSE, NULL);
    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    Status = LbpFirmwareDevice(&Bus, Firmware(Path), &Context);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    KeReleaseMutex(&Bus.Lock, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    if (Device(Path))
        Device(Path)->Reported = TRUE;
}

static const PCSTR Paths[] = {"\\_SB.FANA", "\\_SB.FANB", "\\_SB.FANC", "\\_SB.FAND", "\\_SB.CPUX", "\\_SB.GPUX",
                              "\\_SB.TZ00", "\\_SB.TZ01", "\\_SB.TZ02", "\\_SB.TZ03"};

static VOID
CheckInterface(PCSTR Path, const GUID *Class)
{
    ULONG I, Found = 0;

    for (I = 0; I < InterfaceCount; ++I)
        Found += Interfaces[I].Device == Device(Path) && IsEqualGUID(Interfaces[I].Class, Class);
    HOST_CHECK_MSG(Found == 1, "%s", Path);
}

static VOID
TestEnumeration(VOID)
{
    DEVICE_CAPABILITIES Caps;
    REQUEST Request;
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(Paths); ++I)
        Enumerate(Paths[I]);
    HOST_CHECK(!wcscmp(Device("\\_SB.TZ00")->Names->Ids[BusQueryDeviceID], L"ACPI\\ThermalZone"));
    for (I = 0; I < RTL_NUMBER_OF(Paths); ++I)
    {
        RtlZeroMemory(&Caps, sizeof(Caps));
        Caps.Size = sizeof(Caps);
        Caps.Version = 1;
        Prepare(&Request, IRP_MJ_PNP, IRP_MN_QUERY_CAPABILITIES)->Parameters.DeviceCapabilities.Capabilities = &Caps;
        HOST_CHECK(Send(&Request, Device(Paths[I])) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Caps.RawDeviceOK == (I != 4 && I != 5), "%s", Paths[I]);
        if (I != 5)
            HOST_CHECK(Pnp(Device(Paths[I]), IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    }
    for (I = 0; I < 4; ++I)
        CheckInterface(Paths[I], &GUID_DEVICE_FAN);
    for (I = 6; I < RTL_NUMBER_OF(Paths); ++I)
        CheckInterface(Paths[I], &GUID_DEVICE_THERMAL_ZONE);
}

static ULONG Providers;

NTSTATUS NTAPI
IoWMIRegistrationControl(PDEVICE_OBJECT Object, ULONG Action)
{
    PBUS_DEVICE Zone = Object->DeviceExtension;
    HOST_CHECK(Zone->Thermal.Present);
    if (Action == WMIREG_ACTION_REGISTER)
    {
        HOST_CHECK(!Zone->Thermal.WmiRegistered);
        ++Providers;
    }
    else
    {
        HOST_CHECK(Action == WMIREG_ACTION_DEREGISTER && Zone->Thermal.WmiRegistered && Providers);
        --Providers;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
QueryWmi(PBUS_DEVICE Zone, UCHAR Minor, PVOID Buffer, ULONG Size)
{
    static GUID Guid = MSAcpi_ThermalZoneTemperatureGuid;
    REQUEST Request;
    PIO_STACK_LOCATION Stack = Prepare(&Request, IRP_MJ_SYSTEM_CONTROL, Minor);

    Stack->Parameters.WMI.ProviderId = (ULONG_PTR)Zone->Self;
    Stack->Parameters.WMI.DataPath = &Guid;
    Stack->Parameters.WMI.BufferSize = Size;
    Stack->Parameters.WMI.Buffer = Buffer;
    return Send(&Request, Zone);
}

static VOID
TestWmi(VOID)
{
    PBUS_DEVICE Zone = Device("\\_SB.TZ00");
    ULONGLONG Buffer[32] = {0};
    PWNODE_ALL_DATA All = (PVOID)Buffer;
    PWNODE_SINGLE_INSTANCE Single = (PVOID)Buffer;
    PMSAcpi_ThermalZoneTemperature Data;
    WMIREGINFOW Registration;

    HOST_CHECK(Providers == 4);
    HOST_CHECK(QueryWmi(Zone, IRP_MN_REGINFO, &Registration, sizeof(Registration)) == STATUS_SUCCESS);
    HOST_CHECK(Registration.GuidCount == 1 && Registration.WmiRegGuid[0].Pdo == (ULONG_PTR)Zone->Self);
    HOST_CHECK(QueryWmi(Zone, IRP_MN_QUERY_ALL_DATA, Buffer, sizeof(WNODE_TOO_SMALL)) == STATUS_SUCCESS);
    HOST_CHECK(All->WnodeHeader.Flags == WNODE_FLAG_TOO_SMALL);
    All->WnodeHeader.Flags = WNODE_FLAG_ALL_DATA;
    HOST_CHECK(QueryWmi(Zone, IRP_MN_QUERY_ALL_DATA, Buffer, sizeof(Buffer)) == STATUS_SUCCESS);
    HOST_CHECK(All->InstanceCount == 1 && All->FixedInstanceSize == sizeof(*Data));
    HOST_CHECK(All->DataBlockOffset <= sizeof(Buffer) - sizeof(*Data));
    Data = (PVOID)((PUCHAR)Buffer + All->DataBlockOffset);
    HOST_CHECK(Data->CurrentTemperature == 3000 && Data->CriticalTripPoint == 3900);
    HOST_CHECK(Data->PassiveTripPoint == 3500 && Data->ActiveTripPointCount == 2);
    HOST_CHECK(Data->ActiveTripPoint[0] == 3600 && Data->ActiveTripPoint[1] == 3400);
    Single->DataBlockOffset = 96;
    Single->InstanceIndex = 1;
    HOST_CHECK(QueryWmi(Zone, IRP_MN_QUERY_SINGLE_INSTANCE, Buffer, sizeof(Buffer)) == STATUS_WMI_INSTANCE_NOT_FOUND);
    Single->InstanceIndex = 0;
    HOST_CHECK(QueryWmi(Device("\\_SB.TZ01"), IRP_MN_QUERY_SINGLE_INSTANCE, Buffer, sizeof(Buffer)) == STATUS_SUCCESS);
    Data = (PVOID)((PUCHAR)Buffer + 96);
    HOST_CHECK(!Data->PassiveTripPoint && !Data->CriticalTripPoint && Data->ActiveTripPoint[1] == 3300);
}

static VOID
TestInformation(VOID)
{
    REQUEST Request;
    ACPI_THERMAL_INFORMATION_EX *Info = &Request.Buffer.Info;
    ULONG I;

    HOST_CHECK(Query(&Request, "\\_SB.TZ00", 0) == STATUS_SUCCESS && Request.Result.Information == sizeof(*Info));
    HOST_CHECK(Info->ThermalStamp != 0 && Info->CurrentTemperature == 3000);
    HOST_CHECK(Info->ActiveTripPointCount == 2 && Info->ActiveTripPoint[0] == 3600 && Info->ActiveTripPoint[1] == 3400);
    for (I = 2; I < MAX_ACTIVE_COOLING_LEVELS; ++I)
        HOST_CHECK(Info->ActiveTripPoint[I] == NONE);
    HOST_CHECK(Info->PassiveTripPoint == 3500 && Info->ThermalStandbyTripPoint == 3750);
    HOST_CHECK(Info->S4TransitionTripPoint == 3800 && Info->CriticalTripPoint == 3900);
    HOST_CHECK(Info->ThermalConstant1 == 2 && Info->ThermalConstant2 == 3 && Info->SamplingPeriod == 20);
    HOST_CHECK(Info->PollingPeriod == 5000 && Info->MinimumThrottle == 30 && Info->PassiveCoolingDevicesPresent == 1);

    /* Trip points of 0 and of all ones are not there, and do not hide the ones after them */
    HOST_CHECK(Query(&Request, "\\_SB.TZ01", 0) == STATUS_SUCCESS);
    HOST_CHECK(Info->ActiveTripPointCount == 2 && Info->ActiveTripPoint[0] == NONE && Info->ActiveTripPoint[1] == 3300);
    HOST_CHECK(Info->PassiveTripPoint == NONE && Info->CriticalTripPoint == NONE && Info->S4TransitionTripPoint == NONE);
    HOST_CHECK(!Info->PassiveCoolingDevicesPresent && !Info->PollingPeriod);

    /* A zone that never gave a temperature reports 0 with its trip points, so that it stays watched */
    HOST_CHECK(Query(&Request, "\\_SB.TZ02", 0) == STATUS_SUCCESS && !Info->CurrentTemperature);
    HOST_CHECK(Info->ActiveTripPointCount == 1 && Info->ActiveTripPoint[0] == 3300);

    Slept = 0;
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", 0) == STATUS_SUCCESS && Info->CurrentTemperature == 3123 && Slept == 3);
    HOST_CHECK(!Info->ActiveTripPointCount && Info->CriticalTripPoint == NONE);

    Request.Buffer.Number = 0;
    HOST_CHECK(Control(&Request, Device("\\_SB.TZ00"), IOCTL_THERMAL_QUERY_INFORMATION, sizeof(ULONG), sizeof(THERMAL_INFORMATION)) == STATUS_SUCCESS);
    HOST_CHECK(Request.Result.Information == sizeof(THERMAL_INFORMATION) && Request.Buffer.Legacy.CurrentTemperature == 3000);
    HOST_CHECK(Request.Buffer.Legacy.CriticalTripPoint == 3900 && Request.Buffer.Legacy.ActiveTripPoint[1] == 3400);
}

static VOID
TestParameters(VOID)
{
    REQUEST Request;
    PBUS_DEVICE Zone = Device("\\_SB.TZ00");

    RtlZeroMemory(&Request.Buffer, sizeof(Request.Buffer));
    HOST_CHECK(Control(&Request, Zone, IOCTL_THERMAL_QUERY_INFORMATION, 3, sizeof(ACPI_THERMAL_INFORMATION_EX)) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Control(&Request, Zone, IOCTL_THERMAL_QUERY_INFORMATION, 4, sizeof(THERMAL_INFORMATION) - 1) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Control(&Request, Zone, IOCTL_RUN_ACTIVE_COOLING_METHOD, 0, 0) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Control(&Request, Zone, IOCTL_THERMAL_READ_TEMPERATURE, sizeof(THERMAL_WAIT_READ), 3) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS + 1) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Limit("\\_SB.TZ00", 101) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Policy("\\_SB.TZ00", 2) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Read("\\MODE") == 0xFF);
    HOST_CHECK(Control(&Request, Device("\\_SB.TZ03"), IOCTL_THERMAL_READ_TEMPERATURE, sizeof(THERMAL_WAIT_READ), sizeof(ULONG)) == STATUS_SUCCESS);
    HOST_CHECK(Request.Buffer.Number == 3123 && Request.Result.Information == sizeof(ULONG));
    HOST_CHECK(Control(&Request, Device("\\_SB.TZ02"), IOCTL_THERMAL_READ_TEMPERATURE, sizeof(THERMAL_WAIT_READ), sizeof(ULONG)) == STATUS_SUCCESS);
    HOST_CHECK(!Request.Buffer.Number && Request.Result.Information == sizeof(ULONG));
}

static VOID HeatUp(VOID) { Notify("\\_SB.TZ03", 0x80); }

static VOID
TestNotifications(VOID)
{
    REQUEST Request, Second;
    ULONG Stamp, Code, Logged = Messages;

    HOST_CHECK(Query(&Request, "\\_SB.TZ00", 0) == STATUS_SUCCESS);
    Stamp = Request.Buffer.Info.ThermalStamp;
    for (Code = 0x80; Code <= 0x82; ++Code)
    {
        HOST_CHECK(Query(&Request, "\\_SB.TZ00", Stamp) == STATUS_PENDING);
        HOST_CHECK(Query(&Second, "\\_SB.TZ00", Stamp) == STATUS_PENDING);
        Notify("\\_SB.TZ00", 0x83);
        Notify("\\_SB.TZ00", 0x02);
        Notify("\\_SB.TZ01", Code);
        HOST_CHECK(Request.Result.Status == STATUS_PENDING && Second.Result.Status == STATUS_PENDING);
        Set("\\TMP0", 3000 + Code);
        Notify("\\_SB.TZ00", Code);
        HOST_CHECK(Finish(&Request) == STATUS_SUCCESS && Finish(&Second) == STATUS_SUCCESS);
        HOST_CHECK(Request.Buffer.Info.CurrentTemperature == 3000 + Code && Request.Buffer.Info.ThermalStamp != Stamp);
        HOST_CHECK(Second.Buffer.Info.ThermalStamp == Request.Buffer.Info.ThermalStamp);
        Stamp = Request.Buffer.Info.ThermalStamp;
    }

    /* Reported while nobody waits */
    Set("\\TMP0", 3000);
    Notify("\\_SB.TZ00", 0x80);
    HOST_CHECK(Query(&Request, "\\_SB.TZ00", Stamp) == STATUS_SUCCESS && Request.Buffer.Info.CurrentTemperature == 3000);

    /* Reported while the temperature is read: the answer may be old, so the next wait must not start */
    DuringSleep = HeatUp;
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", 0) == STATUS_SUCCESS);
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", Request.Buffer.Info.ThermalStamp) == STATUS_SUCCESS);
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", Request.Buffer.Info.ThermalStamp) == STATUS_PENDING);
    HOST_CHECK(Request.Irp && IoCancelIrp(Request.Irp) && Finish(&Request) == STATUS_CANCELLED);
    Notify("\\_SB.TZ03", 0x80);
    HOST_CHECK(Messages == Logged);
}

/* An embedded controller that does not answer for a while: every answer has the last temperature, none is an error */
static VOID
TestLostTemperature(VOID)
{
    REQUEST Request;
    PBUS_DEVICE Zone = Device("\\_SB.TZ01");
    ULONG I, Stamp;

    Set("\\TMP1", 3100);
    HOST_CHECK(Query(&Request, "\\_SB.TZ01", 0) == STATUS_SUCCESS && Request.Buffer.Info.CurrentTemperature == 3100);
    Set("\\LOST", 1);
    Set("\\TMP1", 3400);
    for (I = 0; I < 2; ++I)
    {
        Stamp = Request.Buffer.Info.ThermalStamp;
        HOST_CHECK(Query(&Request, "\\_SB.TZ01", Stamp) == STATUS_PENDING);
        Notify("\\_SB.TZ01", 0x80);
        HOST_CHECK(Finish(&Request) == STATUS_SUCCESS && Request.Buffer.Info.CurrentTemperature == 3100);
        HOST_CHECK(Request.Buffer.Info.ThermalStamp != Stamp && Request.Buffer.Info.ActiveTripPoint[1] == 3300);
    }
    Stamp = Request.Buffer.Info.ThermalStamp;
    HOST_CHECK(Control(&Request, Zone, IOCTL_THERMAL_READ_TEMPERATURE, sizeof(THERMAL_WAIT_READ), sizeof(ULONG)) == STATUS_SUCCESS);
    HOST_CHECK(Request.Buffer.Number == 3100);

    HOST_CHECK(Query(&Request, "\\_SB.TZ01", Stamp) == STATUS_PENDING);
    Set("\\LOST", 0);
    Notify("\\_SB.TZ01", 0x80);
    HOST_CHECK(Finish(&Request) == STATUS_SUCCESS && Request.Buffer.Info.CurrentTemperature == 3400);
    Set("\\TMP1", 3000);
    HOST_CHECK(Control(&Request, Zone, IOCTL_THERMAL_READ_TEMPERATURE, sizeof(THERMAL_WAIT_READ), sizeof(ULONG)) == STATUS_SUCCESS);
    HOST_CHECK(Request.Buffer.Number == 3000);
}

static VOID
TestActiveCooling(VOID)
{
    /* At boot nothing has to run, and a fan that the firmware left on is turned off */
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS);
    HOST_CHECK(!FanA() && !FanB() && Read("\\BOFF") == 1);

    /* Level 1 is the cooler trip point: only its own list runs. Level 0 adds the other one */
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_SUCCESS && FanA() && !FanB());
    HOST_CHECK(Cool("\\_SB.TZ00", 0) == STATUS_SUCCESS && FanA() && FanB());
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_SUCCESS && FanA() && !FanB());

    /* A fan runs while any zone needs it */
    HOST_CHECK(Cool("\\_SB.TZ01", 1) == STATUS_SUCCESS && FanA());
    HOST_CHECK(Read("\\CLVL") == 0xFF && Read("\\DLVL") == 0xFF);
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && FanA());
    HOST_CHECK(Cool("\\_SB.TZ01", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && !FanA());
    HOST_CHECK(Read("\\CLVL") == 0xFF && Read("\\DLVL") == 0xFF);
    HOST_CHECK(Read("\\AON") == Read("\\AOFF") && Read("\\AON") == 1);

    /* The kernel names "no trip point reached" by the number of trip points that the zone reported */
    HOST_CHECK(Cool("\\_SB.TZ00", 0) == STATUS_SUCCESS && FanA() && FanB());
    HOST_CHECK(Cool("\\_SB.TZ00", 2) == STATUS_SUCCESS && !FanA() && !FanB());
    HOST_CHECK(Cool("\\_SB.TZ02", 1) == STATUS_SUCCESS);

    HOST_CHECK(Cool("\\_SB.TZ03", 0) == STATUS_NOT_SUPPORTED);
}

/* A fan that is started or powered up by anyone else comes back in the state the zones want */
static VOID
TestFanState(VOID)
{
    PBUS_DEVICE Fan = Device("\\_SB.FANB");

    HOST_CHECK(Power(Fan, PowerDeviceD0) == STATUS_SUCCESS && !FanB());
    HOST_CHECK(Cool("\\_SB.TZ00", 0) == STATUS_SUCCESS && FanB());
    HOST_CHECK(Power(Fan, PowerDeviceD3) == STATUS_SUCCESS && Power(Fan, PowerDeviceD0) == STATUS_SUCCESS && FanB());
    HOST_CHECK(Pnp(Fan, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && !FanB());
    HOST_CHECK(Pnp(Fan, IRP_MN_START_DEVICE) == STATUS_SUCCESS && !FanB());

    /* One that fails does not keep the others from running, is reported, and is tried again with the next change */
    Set("\\BDIV", 0);
    HOST_CHECK(Cool("\\_SB.TZ00", 0) == STATUS_ACPI_INVALID_DATA && FanA() && !FanB());
    Set("\\BDIV", 1);
    HOST_CHECK(Cool("\\_SB.TZ00", 0) == STATUS_SUCCESS && FanA() && FanB());
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && !FanA() && !FanB());
}

static VOID
TestOtherDevices(VOID)
{
    PBUS_DEVICE Device_ = Device("\\_SB.GPUX");

    /* No driver: the bus is the only one to switch it */
    HOST_CHECK(Cool("\\_SB.TZ02", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && !Read("\\GOFF"));
    HOST_CHECK(Cool("\\_SB.TZ02", 0) == STATUS_SUCCESS && Read("\\GON") == 1);
    HOST_CHECK(Cool("\\_SB.TZ02", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && Read("\\GOFF") == 1);

    /* A driver without a cooling interface: its device is left alone */
    HOST_CHECK(Pnp(Device_, IRP_MN_START_DEVICE) == STATUS_SUCCESS && Read("\\GON") == 2);
    HOST_CHECK(Cool("\\_SB.TZ02", 0) == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(Cool("\\_SB.TZ02", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS);
    HOST_CHECK(Read("\\GON") == 2 && Read("\\GOFF") == 1 && !Gpu.Requests);

    /* A driver that cools: it is asked, and the device keeps its power */
    Gpu.Active = TRUE;
    HOST_CHECK(Cool("\\_SB.TZ02", 0) == STATUS_SUCCESS && Gpu.Requests == 1 && LastRequest && LastRequest->Engaged);
    Set("\\PICK", 1);
    HOST_CHECK(Cool("\\_SB.TZ02", 0) == STATUS_SUCCESS && FanB() && Gpu.Requests == 1);

    /* A list that cannot be read turns nothing off */
    Set("\\PICK", 2);
    HOST_CHECK(Cool("\\_SB.TZ02", 0) == STATUS_ACPI_INVALID_DATA && FanB() && LastRequest && LastRequest->Engaged);
    HOST_CHECK(Cool("\\_SB.TZ02", MAX_ACTIVE_COOLING_LEVELS) == STATUS_ACPI_INVALID_DATA && FanB());

    /* A device that is no longer listed is let go */
    Set("\\PICK", 0);
    HOST_CHECK(Cool("\\_SB.TZ02", 0) == STATUS_SUCCESS && !FanB() && LastRequest && LastRequest->Engaged);
    HOST_CHECK(Cool("\\_SB.TZ02", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && LastRequest && !LastRequest->Engaged);
    HOST_CHECK(Read("\\GON") == 2 && Read("\\GOFF") == 1);
}

static VOID
TestPassiveCooling(VOID)
{
    /* The processor has no driver yet, and is asked again once it has one */
    HOST_CHECK(Limit("\\_SB.TZ00", 60) == STATUS_NOT_SUPPORTED && !Cpu.Requests && Cpu.Created == 1);
    Cpu.Passive = TRUE;
    HOST_CHECK(Limit("\\_SB.TZ00", 60) == STATUS_SUCCESS && Cpu.Requests == 1 && LastRequest->Limit == 60);
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_SUCCESS && Cpu.Requests == 1 && LastRequest->Limit == 60);
    HOST_CHECK(Limit("\\_SB.TZ00", 100) == STATUS_SUCCESS && Cpu.Created == 2 && LastRequest->Limit == 100 && FanA());
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && !FanA());
    HOST_CHECK(Limit("\\_SB.TZ01", 60) == STATUS_NOT_SUPPORTED);
}

static VOID
TestPolicy(VOID)
{
    REQUEST Request;

    HOST_CHECK(Query(&Request, "\\_SB.TZ00", 0) == STATUS_SUCCESS && Request.Buffer.Info.ActiveTripPoint[1] == 3400);
    HOST_CHECK(Query(&Request, "\\_SB.TZ00", Request.Buffer.Info.ThermalStamp) == STATUS_PENDING);
    HOST_CHECK(Policy("\\_SB.TZ00", PASSIVE_COOLING) == STATUS_SUCCESS);
    HOST_CHECK(Read("\\MODE") == 1 && Read("\\NOIS") == 5 && Read("\\WATT") == 5);
    HOST_CHECK(Finish(&Request) == STATUS_SUCCESS && Request.Buffer.Info.ActiveTripPoint[1] == 3450);
    HOST_CHECK(Policy("\\_SB.TZ00", ACTIVE_COOLING) == STATUS_SUCCESS && !Read("\\MODE"));
    HOST_CHECK(Policy("\\_SB.TZ01", PASSIVE_COOLING) == STATUS_SUCCESS && Read("\\OMOD") == 1);
    HOST_CHECK(Policy("\\_SB.TZ03", PASSIVE_COOLING) == STATUS_SUCCESS);
}

/* Someone else may ask for a fan through its cooling interface */
static VOID
TestFanInterface(VOID)
{
    THERMAL_COOLING_INTERFACE Interface = {0};
    PIO_STACK_LOCATION Stack;
    REQUEST Request;
    LONG References = HostObjectReferences;

    Stack = Prepare(&Request, IRP_MJ_PNP, IRP_MN_QUERY_INTERFACE);
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_THERMAL_COOLING_INTERFACE;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
    Stack->Parameters.QueryInterface.Size = sizeof(Interface);
    Stack->Parameters.QueryInterface.Version = THERMAL_COOLING_INTERFACE_VERSION;
    HOST_CHECK(Send(&Request, Device("\\_SB.FANA")) == STATUS_SUCCESS);
    HOST_CHECK(Interface.Flags == ThermalDeviceFlagActiveCooling && Interface.ActiveCooling && !Interface.PassiveCooling);
    if (!Interface.ActiveCooling)
        return;
    HOST_CHECK(HostObjectReferences == References + 1);
    Interface.ActiveCooling(Interface.Context, TRUE);
    HOST_CHECK(FanA());
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_SUCCESS && Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && FanA());
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_SUCCESS);
    Interface.ActiveCooling(Interface.Context, FALSE);
    HOST_CHECK(FanA());
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && !FanA());
    Interface.InterfaceDereference(Interface.Context);
    HOST_CHECK(HostObjectReferences == References);
}

static VOID
Remove(PCSTR Path)
{
    PBUS_DEVICE Target = Device(Path);

    Target->Missing = TRUE;
    HOST_CHECK(Pnp(Target, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(!Firmware(Path)->Binding);
}

static PEER Remover;
static PCSTR Leaving;

static NTSTATUS
RemovePeer(PVOID Path)
{
    Remove(Path);
    return STATUS_SUCCESS;
}

static VOID RemoveMeanwhile(VOID) { StartPeer(&Remover, RemovePeer, (PVOID)Leaving); }

static VOID
TestRemoval(VOID)
{
    REQUEST Request;
    PBUS_DEVICE Zone = Device("\\_SB.TZ01");

    /* A disabled zone answers its waiter, and works again when it is enabled */
    HOST_CHECK(Query(&Request, "\\_SB.TZ01", 0) == STATUS_SUCCESS);
    HOST_CHECK(Query(&Request, "\\_SB.TZ01", Request.Buffer.Info.ThermalStamp) == STATUS_PENDING);
    HOST_CHECK(Pnp(Zone, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && Finish(&Request) == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!NT_SUCCESS(Query(&Request, "\\_SB.TZ01", 0)));
    HOST_CHECK(Pnp(Zone, IRP_MN_START_DEVICE) == STATUS_SUCCESS && Query(&Request, "\\_SB.TZ01", 0) == STATUS_SUCCESS);

    /* A fan goes away while its power resource is being turned on, and comes back */
    Leaving = "\\_SB.FANA";
    DuringSleep = RemoveMeanwhile;
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_SUCCESS && JoinPeer(&Remover) == STATUS_SUCCESS);
    HOST_CHECK(!FanA() && !Firmware("\\_SB.PFNA")->PowerUsers);
    Enumerate(Leaving);
    HOST_CHECK(Pnp(Device(Leaving), IRP_MN_START_DEVICE) == STATUS_SUCCESS);

    /* A fan goes away while two zones hold it; the zones keep the fans they still have */
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_SUCCESS && Cool("\\_SB.TZ01", 1) == STATUS_SUCCESS && FanA());
    Remove("\\_SB.FANA");
    HOST_CHECK(!FanA() && !Firmware("\\_SB.PFNA")->PowerUsers);
    HOST_CHECK(Cool("\\_SB.TZ01", 1) == STATUS_SUCCESS && Read("\\CLVL") == 0xFF);
    HOST_CHECK(Cool("\\_SB.TZ00", 1) == STATUS_NO_SUCH_DEVICE);

    /* A zone goes away while a fan runs for it: the fan keeps running */
    HOST_CHECK(Cool("\\_SB.TZ00", 0) == STATUS_SUCCESS && FanB() && Cpu.Requests == 1);
    HOST_CHECK(Query(&Request, "\\_SB.TZ00", 0) == STATUS_SUCCESS);
    HOST_CHECK(Query(&Request, "\\_SB.TZ00", Request.Buffer.Info.ThermalStamp) == STATUS_PENDING);
    Remove("\\_SB.TZ00");
    HOST_CHECK(Finish(&Request) == STATUS_NO_SUCH_DEVICE && FanB() && !Cpu.Requests);

    /* A zone goes away while a notification reads its temperature */
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", 0) == STATUS_SUCCESS);
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", Request.Buffer.Info.ThermalStamp) == STATUS_PENDING);
    Leaving = "\\_SB.TZ03";
    DuringSleep = RemoveMeanwhile;
    Notify("\\_SB.TZ03", 0x80);
    HOST_CHECK(JoinPeer(&Remover) == STATUS_SUCCESS);
    HOST_CHECK(Finish(&Request) == STATUS_SUCCESS && Request.Buffer.Info.CurrentTemperature == 3123);
}

/* What the bus does when the system wakes: no fan kept its state, and the zones may have changed */
static VOID
WakeBus(VOID)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = &Bus;
    LbpRestorePower(&Context);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    LbpWakeThermal(&Bus);
}

static VOID
TestSystemWake(VOID)
{
    REQUEST Request;
    ULONG On, Off, ResourceOn, Stamp, Users;

    HOST_CHECK(Cool("\\_SB.TZ00", 0) == STATUS_SUCCESS && Cool("\\_SB.TZ01", 1) == STATUS_SUCCESS);
    HOST_CHECK(FanA() && FanB() && Read("\\CLVL") == 0xFF && Read("\\DLVL") == 0xFF);
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", 0) == STATUS_SUCCESS);
    Stamp = Request.Buffer.Info.ThermalStamp;
    HOST_CHECK(Query(&Request, "\\_SB.TZ03", Stamp) == STATUS_PENDING);
    On = Read("\\BON");
    Off = Read("\\BOFF");
    ResourceOn = Read("\\AON");
    Users = Firmware("\\_SB.PFNA")->PowerUsers;
    Set("\\_SB.PFNA.STAT", 0);
    WakeBus();
    HOST_CHECK(FanA() && Read("\\AON") == ResourceOn + 1 && Firmware("\\_SB.PFNA")->PowerUsers == Users);
    HOST_CHECK(FanB() && Read("\\BON") == On + 1 && Read("\\BOFF") == Off);
    HOST_CHECK(Read("\\CLVL") == 0xFF && Read("\\DLVL") == 0xFF);
    HOST_CHECK(Finish(&Request) == STATUS_SUCCESS && Request.Buffer.Info.ThermalStamp != Stamp);

    /* A fan that nobody needs is turned off when the firmware left it on */
    HOST_CHECK(Cool("\\_SB.TZ00", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS);
    HOST_CHECK(Cool("\\_SB.TZ01", MAX_ACTIVE_COOLING_LEVELS) == STATUS_SUCCESS && !FanA() && !FanB());
    On = Read("\\BON");
    Off = Read("\\BOFF");
    WakeBus();
    HOST_CHECK(!FanA() && !FanB() && Read("\\BON") == On && Read("\\BOFF") == Off + 1 && Read("\\CLVL") == 0xFF);
}

int
main(void)
{
    ULONG I;

    Extension.DriverObject = &Driver;
    Driver.DriverExtension = &Extension;
    HOST_CHECK(LbpInitializeDriver(&Driver, LbpAddAcpi) == STATUS_SUCCESS);
    LoadFirmware(TEST_AML);
    LbpInitializeCooling();
    BusObject.DriverObject = &Driver;
    BusObject.DeviceExtension = &Bus;
    LbpInitialize(&BusObject, FALSE, TRUE);
    Bus.Physical = &BusObject;
    TestEnumeration();
    TestInformation();
    TestWmi();
    TestParameters();
    TestNotifications();
    TestLostTemperature();
    TestActiveCooling();
    TestFanState();
    TestPassiveCooling();
    TestOtherDevices();
    TestPolicy();
    TestFanInterface();
    TestSystemWake();
    TestRemoval();
    for (I = 0; I < RTL_NUMBER_OF(Paths); ++I)
        if (Firmware(Paths[I])->Binding)
            Remove(Paths[I]);
    HOST_CHECK(!Providers);
    HOST_CHECK(!Cpu.Requests && !Gpu.Requests && IsListEmpty(&Bus.Children));
    for (I = 0; I < DeletedCount; ++I)
        ExFreePool(Deleted[I]);
    LbpFreeHeap(&LbpNamespaceHeap);
    return HOST_CHECK_DONE();
}
