/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A streaming filter counts its pins and stays open until they are closed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ks.h>
#include "KsPin.h"

#define TEST_PIN_INSTANCES  2
#define TEST_MAX_EVENTS     32

typedef struct _TEST_CONNECT
{
    KSPIN_CONNECT Connect;
    KSDATAFORMAT Format;
} TEST_CONNECT;

typedef VOID TEST_CASE(VOID);

static const GUID TestFilterGuid =
    { 0x6f1b2c4a, 0x3d5e, 0x4f70, { 0x9a, 0x21, 0x5c, 0x7e, 0x11, 0x08, 0x4b, 0xd3 } };
static const GUID TestInterfaceSet =
    { 0x1a8766a0, 0x62ce, 0x11cf, { 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00 } };
static const GUID TestMediumSet =
    { 0x4747b320, 0x62ce, 0x11cf, { 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00 } };

static const KSDATARANGE TestRange =
{
    {
        sizeof(KSDATARANGE),
        0,
        0,
        0,
        { 0xe436eb83, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } },
        { 0xe436eb8e, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } },
        { 0x0f6417d6, 0xc318, 0x11d0, { 0xa4, 0x3f, 0x00, 0xa0, 0xc9, 0x22, 0x31, 0x96 } }
    }
};

static const PKSDATARANGE TestRanges[] = { (PKSDATARANGE)&TestRange };

static PDRIVER_DISPATCH KsDispatch[IRP_MJ_MAXIMUM_FUNCTION + 1];
static PDRIVER_OBJECT TestDriverObject;
static PDEVICE_OBJECT TestPdo;
static PDEVICE_OBJECT TestFdo;
static PDEVICE_OBJECT TestLower;
static volatile LONG KsReady;
static PKSFILTER OpenFilter;
static CHAR Events[TEST_MAX_EVENTS + 1];
static volatile LONG EventCount;
static BOOLEAN FailPinCreate;
static KMT_MESSAGE_HANDLER TestMessageHandler;

static
VOID
Record(
    _In_ CHAR Event)
{
    LONG Index = InterlockedIncrement(&EventCount) - 1;

    if (Index < TEST_MAX_EVENTS)
        Events[Index] = Event;
}

static
VOID
ResetEvents(VOID)
{
    RtlZeroMemory(Events, sizeof(Events));
    EventCount = 0;
}

static
NTSTATUS
NTAPI
TestFilterCreate(
    _In_ PKSFILTER Filter,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);

    OpenFilter = Filter;
    Record('F');
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
TestFilterClose(
    _In_ PKSFILTER Filter,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);

    ok_eq_pointer(Filter, OpenFilter);
    OpenFilter = NULL;
    Record('f');
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
TestFilterProcess(
    _In_ PKSFILTER Filter,
    _In_ PKSPROCESSPIN_INDEXENTRY Index)
{
    UNREFERENCED_PARAMETER(Filter);
    UNREFERENCED_PARAMETER(Index);

    return STATUS_PENDING;
}

static
NTSTATUS
NTAPI
TestPinCreate(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);

    ok_eq_pointer(KsPinGetParentFilter(Pin), OpenFilter);
    if (FailPinCreate)
    {
        Record('x');
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Record('P');
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
TestPinClose(
    _In_ PKSPIN Pin,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);

    ok(OpenFilter != NULL, "the filter was closed before its pin\n");
    ok_eq_pointer(KsPinGetParentFilter(Pin), OpenFilter);
    Record('p');
    return STATUS_SUCCESS;
}

static const KSFILTER_DISPATCH TestFilterDispatch =
{
    TestFilterCreate,
    TestFilterClose,
    TestFilterProcess,
    NULL
};

static const KSPIN_DISPATCH TestPinDispatch =
{
    TestPinCreate,
    TestPinClose,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL
};

static const KSPIN_DESCRIPTOR_EX TestPins[] =
{
    {
        &TestPinDispatch,
        NULL,
        {
            0,
            NULL,
            0,
            NULL,
            RTL_NUMBER_OF(TestRanges),
            TestRanges,
            KSPIN_DATAFLOW_IN,
            KSPIN_COMMUNICATION_SINK,
            NULL,
            NULL,
            { 0 }
        },
        0,
        TEST_PIN_INSTANCES,
        0,
        NULL,
        NULL
    }
};

static const KSFILTER_DESCRIPTOR TestFilterDescriptor =
{
    &TestFilterDispatch,
    NULL,
    KSFILTER_DESCRIPTOR_VERSION,
    0,
    &TestFilterGuid,
    RTL_NUMBER_OF(TestPins),
    sizeof(TestPins[0]),
    TestPins,
    0,
    NULL,
    0,
    sizeof(KSNODE_DESCRIPTOR),
    NULL,
    0,
    NULL,
    NULL
};

static const KSFILTER_DESCRIPTOR *const TestFilterDescriptors[] = { &TestFilterDescriptor };

static const KSDEVICE_DESCRIPTOR TestDeviceDescriptor =
{
    NULL,
    RTL_NUMBER_OF(TestFilterDescriptors),
    TestFilterDescriptors,
    0,
    0
};

static
NTSTATUS
TestDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    UCHAR MajorFunction = IoStackLocation->MajorFunction;
    NTSTATUS Status;

    if (KsReady && KsDispatch[MajorFunction] != NULL)
        return KsDispatch[MajorFunction](DeviceObject, Irp);

    if (MajorFunction == IRP_MJ_POWER)
    {
        PoStartNextPowerIrp(Irp);
        IoSkipCurrentIrpStackLocation(Irp);
        return PoCallDriver(TestPdo, Irp);
    }

    if (MajorFunction == IRP_MJ_PNP || MajorFunction == IRP_MJ_SYSTEM_CONTROL)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(TestPdo, Irp);
    }

    Status = MajorFunction == IRP_MJ_CLEANUP ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_REQUEST;
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static const UCHAR TestMajorFunctions[] =
{
    IRP_MJ_CREATE,
    IRP_MJ_CLOSE,
    IRP_MJ_CLEANUP,
    IRP_MJ_DEVICE_CONTROL,
    IRP_MJ_PNP,
    IRP_MJ_POWER,
    IRP_MJ_SYSTEM_CONTROL
};

static
NTSTATUS
NTAPI
StartCompleted(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
StartDevice(VOID)
{
    PIO_STACK_LOCATION IoStack;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    Irp = IoAllocateIrp(TestFdo->StackSize, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->MajorFunction = IRP_MJ_PNP;
    IoStack->MinorFunction = IRP_MN_START_DEVICE;
    IoSetCompletionRoutine(Irp, StartCompleted, &Event, TRUE, TRUE, TRUE);

    (VOID)IoCallDriver(TestFdo, Irp);
    KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
    Status = Irp->IoStatus.Status;
    IoFreeIrp(Irp);
    return Status;
}

static
NTSTATUS
StartTestStack(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmtKsPin");
    NTSTATUS Status;
    ULONG Index;

    Status = IoReportDetectedDevice(TestDriverObject, InterfaceTypeUndefined, (ULONG)-1, (ULONG)-1,
                                    NULL, NULL, FALSE, &TestPdo);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        TestPdo = NULL;
        return Status;
    }

    Status = IoCreateDevice(TestDriverObject, sizeof(KSDEVICE_HEADER), &Name, FILE_DEVICE_KS, 0, FALSE, &TestFdo);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        TestFdo = NULL;
        return Status;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(TestMajorFunctions); Index++)
        KmtRegisterIrpHandler(TestMajorFunctions[Index], TestFdo, TestDispatch);

    Status = KsInitializeDevice(TestFdo, TestPdo, TestPdo, &TestDeviceDescriptor);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;

    KsReady = TRUE;
    TestLower = IoAttachDeviceToDeviceStack(TestFdo, TestPdo);
    ok_eq_pointer(TestLower, TestPdo);
    TestFdo->Flags &= ~DO_DEVICE_INITIALIZING;
    if (TestLower != TestPdo)
        return STATUS_NO_SUCH_DEVICE;

    Status = StartDevice();
    ok_eq_hex(Status, STATUS_SUCCESS);
    return Status;
}

static
VOID
StopTestStack(VOID)
{
    ULONG Index;

    if (TestFdo == NULL)
        return;

    if (KsReady)
    {
        KsReady = FALSE;
        KsTerminateDevice(TestFdo);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(TestMajorFunctions); Index++)
        KmtUnregisterIrpHandler(TestMajorFunctions[Index], TestFdo, TestDispatch);

    if (TestLower != NULL)
        IoDetachDevice(TestLower);
    IoDeleteDevice(TestFdo);
    TestFdo = NULL;
    TestLower = NULL;
}

static
NTSTATUS
OpenTestFilter(
    _Out_ PHANDLE Filter)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmtKsPin\\{6F1B2C4A-3D5E-4F70-9A21-5C7E11084BD3}");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;

    *Filter = NULL;
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwCreateFile(Filter, GENERIC_READ | GENERIC_WRITE, &ObjectAttributes, &IoStatus, NULL,
                        FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN, 0, NULL, 0);
}

static
NTSTATUS
CreateTestPin(
    _In_ HANDLE Filter,
    _Out_ PHANDLE Pin)
{
    TEST_CONNECT Request;

    *Pin = NULL;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = TestInterfaceSet;
    Request.Connect.Interface.Id = KSINTERFACE_STANDARD_STREAMING;
    Request.Connect.Medium.Set = TestMediumSet;
    Request.Connect.Medium.Id = KSMEDIUM_TYPE_ANYINSTANCE;
    Request.Connect.PinId = 0;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    Request.Format = TestRange;

    return KsCreatePin(Filter, &Request.Connect, GENERIC_READ | GENERIC_WRITE, Pin);
}

static
ULONG
ChildPinCount(VOID)
{
    ULONG Count;

    if (OpenFilter == NULL)
        return MAXULONG;

    KsFilterAcquireControl(OpenFilter);
    Count = KsFilterGetChildPinCount(OpenFilter, 0);
    KsFilterReleaseControl(OpenFilter);
    return Count;
}

static
VOID
TestPinClosedFirst(VOID)
{
    HANDLE Filter, Pin;
    NTSTATUS Status;

    ResetEvents();
    Status = OpenTestFilter(&Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = CreateTestPin(Filter, &Pin);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_str(Events, "FP");
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(ChildPinCount(), 1UL);
        ok_eq_hex(ZwClose(Pin), STATUS_SUCCESS);
        ok_eq_str(Events, "FPp");
        ok_eq_ulong(ChildPinCount(), 0UL);
    }

    ok_eq_hex(ZwClose(Filter), STATUS_SUCCESS);
    ok_eq_str(Events, NT_SUCCESS(Status) ? "FPpf" : "Ff");
}

static
VOID
TestPinInstancesCounted(VOID)
{
    HANDLE Pins[TEST_PIN_INSTANCES], Filter, Extra;
    NTSTATUS Status;
    ULONG Index;

    ResetEvents();
    Status = OpenTestFilter(&Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (Index = 0; Index < TEST_PIN_INSTANCES; Index++)
    {
        Status = CreateTestPin(Filter, &Pins[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_ulong(ChildPinCount(), Index + 1);
    }
    ok_eq_str(Events, "FPP");

    Status = CreateTestPin(Filter, &Extra);
    ok(!NT_SUCCESS(Status), "a pin beyond the possible instances was created\n");
    trace("a pin beyond the possible instances: 0x%lx\n", Status);
    ok_eq_ulong(ChildPinCount(), (ULONG)TEST_PIN_INSTANCES);
    if (NT_SUCCESS(Status))
        ZwClose(Extra);

    ResetEvents();
    for (Index = 0; Index < TEST_PIN_INSTANCES; Index++)
    {
        if (Pins[Index] != NULL)
            ok_eq_hex(ZwClose(Pins[Index]), STATUS_SUCCESS);
        ok_eq_ulong(ChildPinCount(), TEST_PIN_INSTANCES - Index - 1);
    }
    ok_eq_str(Events, "pp");

    Status = CreateTestPin(Filter, &Extra);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(ChildPinCount(), 1UL);
    if (NT_SUCCESS(Status))
        ok_eq_hex(ZwClose(Extra), STATUS_SUCCESS);
    ok_eq_ulong(ChildPinCount(), 0UL);

    ok_eq_hex(ZwClose(Filter), STATUS_SUCCESS);
    ok_eq_str(Events, "ppPpf");
}

static
VOID
TestFilterHandleClosedFirst(VOID)
{
    HANDLE Filter, Pin;
    NTSTATUS Status;

    ResetEvents();
    Status = OpenTestFilter(&Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = CreateTestPin(Filter, &Pin);
    ok_eq_hex(Status, STATUS_SUCCESS);

    ok_eq_hex(ZwClose(Filter), STATUS_SUCCESS);
    ok_eq_str(Events, NT_SUCCESS(Status) ? "FP" : "Ff");
    if (!NT_SUCCESS(Status))
        return;

    ok_eq_ulong(ChildPinCount(), 1UL);
    ok_eq_hex(ZwClose(Pin), STATUS_SUCCESS);
    ok_eq_str(Events, "FPpf");
}

static
VOID
TestFilterHandleClosedBeforeTwoPins(VOID)
{
    HANDLE Pins[TEST_PIN_INSTANCES], Filter;
    NTSTATUS Status;
    ULONG Index;

    ResetEvents();
    Status = OpenTestFilter(&Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (Index = 0; Index < TEST_PIN_INSTANCES; Index++)
    {
        Status = CreateTestPin(Filter, &Pins[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }

    ok_eq_hex(ZwClose(Filter), STATUS_SUCCESS);
    ok_eq_str(Events, "FPP");

    if (Pins[0] != NULL)
        ok_eq_hex(ZwClose(Pins[0]), STATUS_SUCCESS);
    ok_eq_str(Events, "FPPp");
    if (Pins[1] != NULL)
        ok_eq_hex(ZwClose(Pins[1]), STATUS_SUCCESS);
    ok_eq_str(Events, "FPPppf");
}

static
VOID
TestRefusedPinLeavesFilter(VOID)
{
    HANDLE Filter, Pin;
    NTSTATUS Status;

    ResetEvents();
    Status = OpenTestFilter(&Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    FailPinCreate = TRUE;
    Status = CreateTestPin(Filter, &Pin);
    FailPinCreate = FALSE;
    ok_eq_hex(Status, STATUS_INSUFFICIENT_RESOURCES);
    ok_eq_str(Events, "Fx");
    ok_eq_ulong(ChildPinCount(), 0UL);
    if (NT_SUCCESS(Status))
        ZwClose(Pin);

    Status = CreateTestPin(Filter, &Pin);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(ChildPinCount(), 1UL);
    if (NT_SUCCESS(Status))
        ok_eq_hex(ZwClose(Pin), STATUS_SUCCESS);
    ok_eq_str(Events, "FxPp");

    ok_eq_hex(ZwClose(Filter), STATUS_SUCCESS);
    ok_eq_str(Events, "FxPpf");
}

static TEST_CASE *const InstanceCases[] =
{
    TestPinClosedFirst,
    TestPinInstancesCounted,
    NULL
};

static TEST_CASE *const KeepsFilterCases[] =
{
    TestPinClosedFirst,
    TestRefusedPinLeavesFilter,
    TestFilterHandleClosedFirst,
    TestFilterHandleClosedBeforeTwoPins,
    NULL
};

static
VOID
NTAPI
TestThread(
    _In_ PVOID Context)
{
    TEST_CASE *const *Case;

    for (Case = Context; *Case != NULL; Case++)
        (*Case)();
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    PDRIVER_DISPATCH Before[IRP_MJ_MAXIMUM_FUNCTION + 1];
    PDRIVER_ADD_DEVICE AddDevice;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    TestDriverObject = DriverObject;
    AddDevice = DriverObject->DriverExtension->AddDevice;
    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        Before[Index] = DriverObject->MajorFunction[Index];

    Status = KsInitializeDriver(DriverObject, (PUNICODE_STRING)RegistryPath, NULL);
    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        {
            if (DriverObject->MajorFunction[Index] != Before[Index])
                KsDispatch[Index] = DriverObject->MajorFunction[Index];
        }
    }
    /* The test framework owns the driver object: only the streaming dispatch routines are kept */
    DriverObject->DriverExtension->AddDevice = AddDevice;

    *DeviceName = L"KsPin";
    *Flags = TESTENTRY_NO_EXCLUSIVE_DEVICE;

    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    PAGED_CODE();
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_ PVOID Buffer OPTIONAL,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    TEST_CASE *const *Cases;
    PKTHREAD Thread;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode == IOCTL_PIN_INSTANCES)
        Cases = InstanceCases;
    else if (ControlCode == IOCTL_PIN_KEEPS_FILTER)
        Cases = KeepsFilterCases;
    else
        return STATUS_NOT_SUPPORTED;

    ok(KsDispatch[IRP_MJ_CREATE] != NULL, "the streaming library set no create routine\n");
    ok(KsDispatch[IRP_MJ_CLOSE] != NULL, "the streaming library set no close routine\n");

    if (NT_SUCCESS(StartTestStack()))
    {
        Thread = KmtStartThread(TestThread, (PVOID)Cases);
        KmtFinishThread(Thread, NULL);
    }

    StopTestStack();
    return STATUS_SUCCESS;
}
