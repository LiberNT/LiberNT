/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device reset interface of PCI functions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <wdmguid.h>
#include <initguid.h>
#include <devpkey.h>
#include <cfg.h>

#define NDEBUG
#include <debug.h>

#define MAX_FUNCTIONS 64
#define TEST_DEVICE_ID 0x10541AF4UL
#define TEST_NVME_ID 0x00101B36UL

typedef struct _TEST_FUNCTION
{
    PDEVICE_OBJECT Pdo;
    PDEVICE_OBJECT Top;
    BUS_INTERFACE_STANDARD Bus;
    ULONG Id;
} TEST_FUNCTION, *PTEST_FUNCTION;

typedef struct _RESET_COMPLETION
{
    KEVENT Event;
    NTSTATUS Status;
    LONG Calls;
} RESET_COMPLETION, *PRESET_COMPLETION;

static TEST_FUNCTION Functions[MAX_FUNCTIONS];
static ULONG FunctionCount;

static
NTSTATUS
QueryInterface(
    _In_ PDEVICE_OBJECT Target,
    _In_ CONST GUID *Type,
    _In_ USHORT Size,
    _In_ USHORT Version,
    _Out_writes_bytes_(Size) PVOID Interface)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Interface, Size);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = Type;
    Stack->Parameters.QueryInterface.Size = Size;
    Stack->Parameters.QueryInterface.Version = Version;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Interface;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
BOOLEAN
DescribeFunction(
    _In_ PDEVICE_OBJECT Pdo,
    _Out_ PTEST_FUNCTION Function)
{
    ULONG Id = 0;

    RtlZeroMemory(Function, sizeof(*Function));
    Function->Top = IoGetAttachedDeviceReference(Pdo);
    if (!NT_SUCCESS(QueryInterface(Function->Top, &GUID_BUS_INTERFACE_STANDARD, sizeof(Function->Bus), 1, &Function->Bus)) ||
        Function->Bus.GetBusData == NULL ||
        Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, &Id, 0, sizeof(Id)) != sizeof(Id))
    {
        ObDereferenceObject(Function->Top);
        return FALSE;
    }

    ObReferenceObject(Pdo);
    Function->Pdo = Pdo;
    Function->Id = Id;
    return TRUE;
}

static
VOID
CollectFunctions(VOID)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDEVICE_OBJECT *List;
    PDRIVER_OBJECT PciDriver;
    ULONG Count = 0, Index;
    NTSTATUS Status;

    FunctionCount = 0;
    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&PciDriver);
    if (!NT_SUCCESS(Status))
        return;

    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'rDpK');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (FunctionCount < MAX_FUNCTIONS && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0 &&
                DescribeFunction(List[Index], &Functions[FunctionCount]))
            {
                FunctionCount++;
            }
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, 'rDpK');
    }
    ObDereferenceObject(PciDriver);
}

static
UCHAR
FindExpressCapability(
    _In_ PTEST_FUNCTION Function)
{
    UCHAR Offset = 0, Header[2];
    USHORT Status = 0;
    ULONG Iteration;

    if (Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, &Status,
                                 FIELD_OFFSET(PCI_COMMON_HEADER, Status), sizeof(Status)) != sizeof(Status) ||
        !(Status & PCI_STATUS_CAPABILITIES_LIST) ||
        Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, &Offset,
                                 FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.CapabilitiesPtr), sizeof(Offset)) != sizeof(Offset))
    {
        return 0;
    }
    for (Iteration = 0; Offset >= 0x40 && Iteration < 48; Iteration++)
    {
        if (Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, Header, Offset & ~3,
                                     sizeof(Header)) != sizeof(Header))
        {
            return 0;
        }
        if (Header[0] == PCI_CAPABILITY_ID_PCI_EXPRESS)
            return Offset & ~3;
        Offset = Header[1];
    }
    return 0;
}

static
BOOLEAN
HasFunctionLevelReset(
    _In_ PTEST_FUNCTION Function)
{
    PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Capabilities;
    UCHAR Offset = FindExpressCapability(Function);

    Capabilities.AsULONG = 0;
    if (Offset == 0 ||
        Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, &Capabilities.AsULONG,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities),
                                 sizeof(Capabilities.AsULONG)) != sizeof(Capabilities.AsULONG))
    {
        return FALSE;
    }
    return Capabilities.FunctionLevelResetCapability != 0;
}

#define DevProp_PciDevice_DeviceType_PciExpressTreatedAsPci 5
#define DevProp_PciDevice_BridgeType_PciExpressTreatedAsPci 13

static
BOOLEAN
AdvertisesFlr(
    _In_ PTEST_FUNCTION Function)
{
    static const DEVPROPKEY DEVPKEY_PciDevice_DeviceType = {{0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}}, 1};
    ULONG Kind = MAXULONG, Size;
    DEVPROPTYPE Type;
    NTSTATUS Status;

    if (!HasFunctionLevelReset(Function))
        return FALSE;
    Status = IoGetDevicePropertyData(Function->Pdo, &DEVPKEY_PciDevice_DeviceType, LOCALE_NEUTRAL, 0, sizeof(Kind), &Kind, &Size, &Type);
    if (!NT_SUCCESS(Status))
        return TRUE;
    ok_eq_ulong(Type, (DEVPROPTYPE)DEVPROP_TYPE_UINT32);
    ok_eq_ulong(Size, (ULONG)sizeof(Kind));
    return Kind != DevProp_PciDevice_DeviceType_PciExpressTreatedAsPci &&
           Kind != DevProp_PciDevice_BridgeType_PciExpressTreatedAsPci;
}

static
VOID
TestInterfaceShape(
    _In_ PTEST_FUNCTION Function)
{
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    BOOLEAN Flr = AdvertisesFlr(Function);
    NTSTATUS Status;

    Status = QueryInterface(Function->Top, &GUID_DEVICE_RESET_INTERFACE_STANDARD, sizeof(Interface),
                            DEVICE_RESET_INTERFACE_VERSION, &Interface);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok_eq_uint(Interface.Size, RTL_SIZEOF_THROUGH_FIELD(DEVICE_RESET_INTERFACE_STANDARD, Reserved));
    ok_eq_uint(Interface.Version, DEVICE_RESET_INTERFACE_VERSION);
    ok(Interface.DeviceReset != NULL, "function %08lx has no DeviceReset\n", Function->Id);
    ok(Interface.InterfaceReference != NULL && Interface.InterfaceDereference != NULL,
       "function %08lx has no reference routines\n", Function->Id);
    ok_eq_hex(Interface.SupportedResetTypes & (1UL << FunctionLevelDeviceReset), Flr ? (1UL << FunctionLevelDeviceReset) : 0UL);
    Interface.InterfaceDereference(Interface.Context);
}

static
VOID
TestQueryValidation(
    _In_ PTEST_FUNCTION Function)
{
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    NTSTATUS Status;

    Status = QueryInterface(Function->Top, &GUID_DEVICE_RESET_INTERFACE_STANDARD, sizeof(Interface), 0, &Interface);
    ok_eq_hex(Status, STATUS_NOT_SUPPORTED);
    if (NT_SUCCESS(Status))
        Interface.InterfaceDereference(Interface.Context);
    Status = QueryInterface(Function->Top, &GUID_DEVICE_RESET_INTERFACE_STANDARD, sizeof(INTERFACE),
                            DEVICE_RESET_INTERFACE_VERSION, &Interface);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    if (NT_SUCCESS(Status))
        Interface.InterfaceDereference(Interface.Context);
}

static
VOID
ResetCompleted(
    _In_ NTSTATUS Status,
    _Inout_opt_ PVOID Context)
{
    PRESET_COMPLETION Completion = Context;

    ok_irql(PASSIVE_LEVEL);
    Completion->Status = Status;
    InterlockedIncrement(&Completion->Calls);
    KeSetEvent(&Completion->Event, IO_NO_INCREMENT, FALSE);
}

static
VOID
ReadState(
    _In_ PTEST_FUNCTION Function,
    _In_ UCHAR Express,
    _Out_ PPCI_COMMON_HEADER Header,
    _Out_ PPCI_EXPRESS_CAPABILITY Control)
{
    ULONG Size;

    RtlZeroMemory(Header, sizeof(*Header));
    RtlZeroMemory(Control, sizeof(*Control));
    ok_eq_ulong(Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, Header, 0, sizeof(*Header)), (ULONG)sizeof(*Header));
    if (!Express)
        return;

    Size = RTL_SIZEOF_THROUGH_FIELD(PCI_EXPRESS_CAPABILITY, LinkControl);
    ok_eq_ulong(Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, Control, Express, Size), Size);
    if (Control->ExpressCapabilities.CapabilityVersion >= 2)
    {
        ULONG Offset = FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl2);

        Size = RTL_SIZEOF_THROUGH_FIELD(PCI_EXPRESS_CAPABILITY, LinkControl2) - Offset;
        ok_eq_ulong(Function->Bus.GetBusData(Function->Bus.Context, PCI_WHICHSPACE_CONFIG, &Control->DeviceControl2, Express + Offset, Size), Size);
    }
}

static
VOID
CheckStateKept(
    _In_ PTEST_FUNCTION Function,
    _In_ UCHAR Express,
    _In_ BOOLEAN Flr,
    _In_ const PCI_COMMON_HEADER *Before,
    _In_ const PCI_EXPRESS_CAPABILITY *ControlBefore)
{
    PCI_COMMON_HEADER After;
    PCI_EXPRESS_CAPABILITY ControlAfter;
    ULONG Index;

    ReadState(Function, Express, &After, &ControlAfter);
    ok_eq_hex(After.VendorID, Before->VendorID);
    ok_eq_hex(After.DeviceID, Before->DeviceID);
    ok_eq_hex(After.Command, Before->Command);
    for (Index = 0; Index < PCI_TYPE0_ADDRESSES; Index++)
        ok_eq_hex(After.u.type0.BaseAddresses[Index], Before->u.type0.BaseAddresses[Index]);
    ok_eq_hex(After.u.type0.ROMBaseAddress, Before->u.type0.ROMBaseAddress);
    ok_eq_uint(After.u.type0.InterruptLine, Before->u.type0.InterruptLine);
    ok_eq_uint(After.CacheLineSize, Before->CacheLineSize);
    ok_eq_uint(After.LatencyTimer, Before->LatencyTimer);
    if (Express)
    {
        ok_eq_hex(ControlAfter.DeviceControl.AsUSHORT & 0x7fff, ControlBefore->DeviceControl.AsUSHORT & 0x7fff);
        ok_eq_hex(ControlAfter.ExpressCapabilities.AsUSHORT, ControlBefore->ExpressCapabilities.AsUSHORT);
        if (Flr)
        {
            ok_eq_hex(ControlAfter.LinkControl.AsUSHORT, ControlBefore->LinkControl.AsUSHORT);
            if (ControlBefore->ExpressCapabilities.CapabilityVersion >= 2)
            {
                ok_eq_hex(ControlAfter.DeviceControl2.AsUSHORT, ControlBefore->DeviceControl2.AsUSHORT);
                ok_eq_hex(ControlAfter.LinkControl2.AsUSHORT, ControlBefore->LinkControl2.AsUSHORT);
            }
        }
    }
}

static
BOOLEAN
QueryReset(
    _In_ PTEST_FUNCTION Function,
    _Out_ PDEVICE_RESET_INTERFACE_STANDARD Interface)
{
    NTSTATUS Status;

    Status = QueryInterface(Function->Top, &GUID_DEVICE_RESET_INTERFACE_STANDARD, sizeof(*Interface),
                            DEVICE_RESET_INTERFACE_VERSION, Interface);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status);
}

static
BOOLEAN
CheckStartState(
    _In_ PTEST_FUNCTION Function,
    _In_ BOOLEAN Started)
{
    ULONG Flags = 0, Size;
    DEVPROPTYPE Type;
    NTSTATUS Status;

    Status = IoGetDevicePropertyData(Function->Pdo, &DEVPKEY_Device_DevNodeStatus, LOCALE_NEUTRAL, 0, sizeof(Flags), &Flags, &Size, &Type);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(!!(Flags & DN_STARTED), Started);
    return NT_SUCCESS(Status) && !!(Flags & DN_STARTED) == Started;
}

static
VOID
TestUnstartedWithoutFlr(
    _In_ PTEST_FUNCTION Function)
{
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    PCI_COMMON_HEADER Before;
    UCHAR Express = FindExpressCapability(Function);
    PCI_EXPRESS_CAPABILITY Control;

    if (!CheckStartState(Function, FALSE) || !QueryReset(Function, &Interface))
        return;
    ReadState(Function, Express, &Before, &Control);
    ok_eq_hex(Interface.SupportedResetTypes, 0UL);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, NULL), STATUS_SUCCESS);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, PlatformLevelDeviceReset, 0, NULL), STATUS_NOT_SUPPORTED);
    CheckStateKept(Function, Express, FALSE, &Before, &Control);
    Interface.InterfaceDereference(Interface.Context);
}

static
VOID
TestUnstarted(
    _In_ PTEST_FUNCTION Function)
{
    FUNCTION_LEVEL_DEVICE_RESET_PARAMETERS Parameters;
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    RESET_COMPLETION Completion;
    NTSTATUS Status;
    PCI_COMMON_HEADER Before;
    UCHAR Express = FindExpressCapability(Function);
    PCI_EXPRESS_CAPABILITY Control;
    BOOLEAN Flr;

    if (!CheckStartState(Function, FALSE) || !QueryReset(Function, &Interface))
        return;
    Flr = AdvertisesFlr(Function);
    ok_eq_hex(Interface.SupportedResetTypes, Flr ? 1UL << FunctionLevelDeviceReset : 0UL);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, PlatformLevelDeviceReset, 0, NULL), STATUS_NOT_SUPPORTED);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, (DEVICE_RESET_TYPE)7, 0, NULL), STATUS_NOT_SUPPORTED);
    ReadState(Function, Express, &Before, &Control);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 1, NULL), STATUS_SUCCESS);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, NULL), STATUS_SUCCESS);
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    ok_eq_hex(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters),
              STATUS_SUCCESS);

    KeInitializeEvent(&Completion.Event, NotificationEvent, FALSE);
    Completion.Status = STATUS_PENDING;
    Completion.Calls = 0;
    Parameters.Size = sizeof(Parameters);
    Parameters.DeviceResetCompletion = ResetCompleted;
    Parameters.CompletionContext = &Completion;
    Status = Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Completion.Calls, 1L);
    ok_eq_hex(Completion.Status, STATUS_SUCCESS);
    CheckStateKept(Function, Express, Flr, &Before, &Control);
    Interface.InterfaceDereference(Interface.Context);
}

static
VOID
TestStarted(
    _In_ PTEST_FUNCTION Function)
{
    FUNCTION_LEVEL_DEVICE_RESET_PARAMETERS Parameters;
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    RESET_COMPLETION Completion;
    PCI_COMMON_HEADER Before;
    PCI_EXPRESS_CAPABILITY ControlBefore;
    BOOLEAN Flr;
    UCHAR Express;
    NTSTATUS Status;

    Express = FindExpressCapability(Function);
    if (skip(Express != 0 && HasFunctionLevelReset(Function), "test function %08lx has no FLR\n", Function->Id))
        return;
    if (!CheckStartState(Function, TRUE) || !QueryReset(Function, &Interface))
        return;

    Flr = AdvertisesFlr(Function);
    ok_eq_hex(Interface.SupportedResetTypes, Flr ? 1UL << FunctionLevelDeviceReset : 0UL);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, PlatformLevelDeviceReset, 0, NULL), STATUS_NOT_SUPPORTED);

    ReadState(Function, Express, &Before, &ControlBefore);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, NULL), STATUS_SUCCESS);
    CheckStateKept(Function, Express, Flr, &Before, &ControlBefore);
    ok_eq_hex(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 1, NULL), STATUS_SUCCESS);
    CheckStateKept(Function, Express, Flr, &Before, &ControlBefore);
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    ok_eq_hex(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters), STATUS_SUCCESS);
    CheckStateKept(Function, Express, Flr, &Before, &ControlBefore);

    KeInitializeEvent(&Completion.Event, NotificationEvent, FALSE);
    Completion.Status = STATUS_PENDING;
    Completion.Calls = 0;
    Parameters.Size = sizeof(Parameters);
    Parameters.DeviceResetCompletion = ResetCompleted;
    Parameters.CompletionContext = &Completion;
    Status = Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters);
    ok(Status == STATUS_SUCCESS || Status == STATUS_PENDING, "reset with completion returned %lx\n", Status);
    if (Status == STATUS_PENDING)
        ok_eq_hex(KeWaitForSingleObject(&Completion.Event, Executive, KernelMode, FALSE, NULL), STATUS_SUCCESS);
    ok_eq_long(Completion.Calls, 1L);
    ok_eq_hex(Completion.Status, STATUS_SUCCESS);
    CheckStateKept(Function, Express, Flr, &Before, &ControlBefore);
    Interface.InterfaceDereference(Interface.Context);
}

static
ULONG
FunctionBus(
    _In_ PTEST_FUNCTION Function)
{
    ULONG Bus = 0, Length = 0;

    if (!NT_SUCCESS(IoGetDeviceProperty(Function->Pdo, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length)))
        return 0;
    return Bus;
}

START_TEST(IoPciDeviceReset)
{
    PTEST_FUNCTION TestFunction = NULL, PlainFunction = NULL, StartedFunction = NULL;
    ULONG Index;

    CollectFunctions();
    if (skip(FunctionCount != 0, "no PCI functions\n"))
        return;

    for (Index = 0; Index < FunctionCount; Index++)
    {
        TestInterfaceShape(&Functions[Index]);
        if (Functions[Index].Id == TEST_DEVICE_ID && HasFunctionLevelReset(&Functions[Index]))
            TestFunction = &Functions[Index];
        else if (Functions[Index].Id == TEST_DEVICE_ID)
            PlainFunction = &Functions[Index];
        else if (Functions[Index].Id == TEST_NVME_ID && FunctionBus(&Functions[Index]) != 0)
            StartedFunction = &Functions[Index];
    }

    if (!skip(PlainFunction != NULL, "no virtio-crypto test function on the root bus\n"))
        TestUnstartedWithoutFlr(PlainFunction);
    if (!skip(TestFunction != NULL, "no virtio-crypto test function behind a PCIe root port\n"))
    {
        TestQueryValidation(TestFunction);
        TestUnstarted(TestFunction);
    }
    if (!skip(StartedFunction != NULL, "no NVMe test controller behind a PCIe root port\n"))
        TestStarted(StartedFunction);

    for (Index = 0; Index < FunctionCount; Index++)
    {
        if (Functions[Index].Bus.InterfaceDereference != NULL)
            Functions[Index].Bus.InterfaceDereference(Functions[Index].Bus.Context);
        ObDereferenceObject(Functions[Index].Top);
        ObDereferenceObject(Functions[Index].Pdo);
    }
}
