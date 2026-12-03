/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A battery status wait against a miniport whose tag and capacity change
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <batclass.h>
#include "PoIrp.h"

#define TEST_TAG            7
#define TEST_CAPACITY       1000
#define TEST_END_MS         5000
#define TEST_SETTLE_MS      200
#define TEST_SHORT_MS       100
#define TEST_DISPATCH_MS    120000
#define TEST_TICK_MS        16

typedef struct _STATUS_WAIT
{
    PDEVICE_OBJECT Device;
    PVOID ClassData;
    BATTERY_WAIT_STATUS Wait;
    BATTERY_STATUS Result;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Returned;
    NTSTATUS Final;
} STATUS_WAIT, *PSTATUS_WAIT;

static PDRIVER_OBJECT TestDriverObject;
static PDEVICE_OBJECT TestPdo;
static PDEVICE_OBJECT TestFdo;
static PDEVICE_OBJECT TestLower;
static PFILE_OBJECT TestFileObject;
static PVOID CurrentClassData;
static volatile LONG AllowOpen;
static KMT_MESSAGE_HANDLER TestMessageHandler;
static KEVENT NotifyArmed;
static volatile ULONG CurrentTag;
static volatile ULONG CurrentCapacity;
static volatile LONG BatteryAbsent;
static volatile LONG SetNotifyCalls;
static volatile LONG QueryStatusCalls;
static BATTERY_NOTIFY ArmedNotify;
static volatile LONG DisableNotifyCalls;

typedef struct _CLASS_REQUEST
{
    PDEVICE_OBJECT Device;
    PVOID ClassData;
    ULONG IoControlCode;
    union
    {
        ULONG Timeout;
        BATTERY_WAIT_STATUS Wait;
    } Input;
    ULONG InputLength;
    union
    {
        ULONG Tag;
        BATTERY_STATUS Status;
    } Output;
    ULONG OutputLength;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Returned;
    PIRP Irp;
    KEVENT Dispatched;
    KEVENT Completed;
    ULONGLONG Start;
    ULONGLONG End;
    PKTHREAD Thread;
} CLASS_REQUEST, *PCLASS_REQUEST;

static VOID SetBattery(_In_ BOOLEAN Absent, _In_ ULONG Tag);
static VOID CacheTag(_In_ PDEVICE_OBJECT Device, _In_ PVOID ClassData);

static
NTSTATUS
NTAPI
TestQueryTag(
    _In_ PVOID Context,
    _Out_ PULONG BatteryTag)
{
    UNREFERENCED_PARAMETER(Context);
    if (BatteryAbsent)
    {
        *BatteryTag = BATTERY_TAG_INVALID;
        return STATUS_NO_SUCH_DEVICE;
    }

    *BatteryTag = CurrentTag;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
TestQueryInformation(
    _In_ PVOID Context,
    _In_ ULONG BatteryTag,
    _In_ BATTERY_QUERY_INFORMATION_LEVEL Level,
    _In_opt_ LONG AtRate,
    _Out_writes_bytes_to_(BufferLength, *ReturnedLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG ReturnedLength)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(BatteryTag);
    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(AtRate);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(BufferLength);
    *ReturnedLength = 0;
    return STATUS_NOT_SUPPORTED;
}

static
NTSTATUS
NTAPI
TestQueryStatus(
    _In_ PVOID Context,
    _In_ ULONG BatteryTag,
    _Out_ PBATTERY_STATUS BatteryStatus)
{
    UNREFERENCED_PARAMETER(Context);
    InterlockedIncrement(&QueryStatusCalls);
    if (BatteryAbsent || BatteryTag != CurrentTag)
        return STATUS_NO_SUCH_DEVICE;

    BatteryStatus->PowerState = BATTERY_DISCHARGING;
    BatteryStatus->Capacity = CurrentCapacity;
    BatteryStatus->Voltage = 11000;
    BatteryStatus->Rate = -100;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
TestSetStatusNotify(
    _In_ PVOID Context,
    _In_ ULONG BatteryTag,
    _In_ PBATTERY_NOTIFY BatteryNotify)
{
    UNREFERENCED_PARAMETER(Context);
    InterlockedIncrement(&SetNotifyCalls);
    ArmedNotify = *BatteryNotify;
    if (BatteryAbsent || BatteryTag != CurrentTag)
        return STATUS_NO_SUCH_DEVICE;

    KeSetEvent(&NotifyArmed, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
TestDisableStatusNotify(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    InterlockedIncrement(&DisableNotifyCalls);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
StatusWaitThread(
    _In_ PVOID Context)
{
    PSTATUS_WAIT Request = Context;
    KEVENT Event;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_BATTERY_QUERY_STATUS,
                                        Request->Device,
                                        &Request->Wait,
                                        sizeof(Request->Wait),
                                        &Request->Result,
                                        sizeof(Request->Result),
                                        FALSE,
                                        &Event,
                                        &Request->IoStatus);
    if (Irp == NULL)
    {
        Request->Returned = STATUS_INSUFFICIENT_RESOURCES;
        Request->Final = STATUS_INSUFFICIENT_RESOURCES;
        KeSetEvent(&NotifyArmed, IO_NO_INCREMENT, FALSE);
        return;
    }

    IoGetNextIrpStackLocation(Irp)->FileObject = TestFileObject;
    Request->Returned = IoCallDriver(Request->Device, Irp);
    Request->Final = Request->Returned;
    if (Request->Returned == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Request->Final = Request->IoStatus.Status;
    }
}

static
PKTHREAD
StartStatusWait(
    _Out_ PSTATUS_WAIT Request,
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    HANDLE ThreadHandle;
    PKTHREAD Thread;
    NTSTATUS Status;
    LARGE_INTEGER Settle;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Device = Device;
    Request->ClassData = ClassData;
    Request->Wait.BatteryTag = CurrentTag;
    Request->Wait.Timeout = (ULONG)-1;
    Request->Wait.PowerState = BATTERY_DISCHARGING;
    Request->Wait.LowCapacity = CurrentCapacity;
    Request->Wait.HighCapacity = CurrentCapacity;
    Request->Returned = STATUS_PENDING;

    KeClearEvent(&NotifyArmed);
    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, StatusWaitThread, Request);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ZwClose(ThreadHandle);
    if (!NT_SUCCESS(Status))
        return NULL;

    /* The class sets its wait up right after arming the notification. */
    Settle.QuadPart = -10000LL * TEST_END_MS;
    Status = KeWaitForSingleObject(&NotifyArmed, Executive, KernelMode, FALSE, &Settle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return Thread;
}

static
NTSTATUS
WaitForThread(
    _In_ PKTHREAD Thread,
    _In_ LONG Milliseconds)
{
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -10000LL * Milliseconds;
    return KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Timeout);
}

static
VOID
ReleaseStuckWait(
    _In_ PKTHREAD Thread,
    _In_ PVOID ClassData,
    _In_ ULONG Tag)
{
    CurrentTag = Tag;
    CurrentCapacity += TEST_CAPACITY;
    (VOID)BatteryClassStatusNotify(ClassData);
    KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
}

static KMT_IRP_HANDLER FdoCreateClose;
static KMT_IRP_HANDLER FdoDeviceControl;
static KMT_IRP_HANDLER FdoPassDown;

static
NTSTATUS
FdoCreateClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    NTSTATUS Status = STATUS_SUCCESS;

    UNREFERENCED_PARAMETER(DeviceObject);

    /* Only the test opens the battery, so the power manager does not watch it */
    if (IoStackLocation->MajorFunction == IRP_MJ_CREATE && !AllowOpen)
        Status = STATUS_ACCESS_DENIED;

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
FdoDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    NTSTATUS Status = STATUS_DEVICE_NOT_READY;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(IoStackLocation);

    if (CurrentClassData != NULL)
    {
        Status = BatteryClassIoctl(CurrentClassData, Irp);
        if (Status != STATUS_NOT_SUPPORTED)
            return Status;
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
FdoPassDown(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    IoSkipCurrentIrpStackLocation(Irp);
    if (IoStackLocation->MajorFunction == IRP_MJ_POWER)
        return PoCallDriver(TestLower, Irp);

    return IoCallDriver(TestLower, Irp);
}

/* A miniport FDO on a detected PDO, opened like a battery, so requests reach the class as they do on a real stack */
static
NTSTATUS
StartTestStack(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmtBatteryClassFdo");
    PDEVICE_OBJECT Top;
    NTSTATUS Status;

    if (TestPdo == NULL)
    {
        Status = IoReportDetectedDevice(TestDriverObject, InterfaceTypeUndefined, (ULONG)-1, (ULONG)-1,
                                        NULL, NULL, FALSE, &TestPdo);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            TestPdo = NULL;
            return Status;
        }
    }

    Status = IoCreateDevice(TestDriverObject, 0, &Name, FILE_DEVICE_BATTERY, FILE_DEVICE_SECURE_OPEN, FALSE, &TestFdo);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        TestFdo = NULL;
        return Status;
    }

    KmtRegisterIrpHandler(IRP_MJ_CREATE, TestFdo, FdoCreateClose);
    KmtRegisterIrpHandler(IRP_MJ_CLOSE, TestFdo, FdoCreateClose);
    KmtRegisterIrpHandler(IRP_MJ_CLEANUP, TestFdo, FdoCreateClose);
    KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, TestFdo, FdoDeviceControl);
    KmtRegisterIrpHandler(IRP_MJ_PNP, TestFdo, FdoPassDown);
    KmtRegisterIrpHandler(IRP_MJ_POWER, TestFdo, FdoPassDown);
    KmtRegisterIrpHandler(IRP_MJ_SYSTEM_CONTROL, TestFdo, FdoPassDown);
    TestLower = IoAttachDeviceToDeviceStack(TestFdo, TestPdo);
    ok(TestLower != NULL, "the FDO was not attached to the detected PDO\n");
    TestFdo->Flags &= ~DO_DEVICE_INITIALIZING;
    if (TestLower == NULL)
        return STATUS_NO_SUCH_DEVICE;

    InterlockedExchange(&AllowOpen, TRUE);
    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_DATA, &TestFileObject, &Top);
    InterlockedExchange(&AllowOpen, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        TestFileObject = NULL;
    else
        ok_eq_pointer(Top, TestFdo);
    return Status;
}

static
VOID
StopTestStack(VOID)
{
    if (TestFileObject != NULL)
    {
        ObDereferenceObject(TestFileObject);
        TestFileObject = NULL;
    }

    if (TestFdo != NULL)
    {
        KmtUnregisterIrpHandler(IRP_MJ_CREATE, TestFdo, FdoCreateClose);
        KmtUnregisterIrpHandler(IRP_MJ_CLOSE, TestFdo, FdoCreateClose);
        KmtUnregisterIrpHandler(IRP_MJ_CLEANUP, TestFdo, FdoCreateClose);
        KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, TestFdo, FdoDeviceControl);
        KmtUnregisterIrpHandler(IRP_MJ_PNP, TestFdo, FdoPassDown);
        KmtUnregisterIrpHandler(IRP_MJ_POWER, TestFdo, FdoPassDown);
        KmtUnregisterIrpHandler(IRP_MJ_SYSTEM_CONTROL, TestFdo, FdoPassDown);
        if (TestLower != NULL)
            IoDetachDevice(TestLower);
        IoDeleteDevice(TestFdo);
        TestFdo = NULL;
        TestLower = NULL;
    }
}

static
VOID
TestDeadTagEndsWait(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    STATUS_WAIT Request;
    PKTHREAD Thread;
    NTSTATUS Status;

    CurrentCapacity = TEST_CAPACITY;
    SetBattery(FALSE, TEST_TAG);
    CacheTag(Device, ClassData);
    Thread = StartStatusWait(&Request, Device, ClassData);
    if (Thread == NULL)
        return;

    CurrentTag = TEST_TAG + 1;
    (VOID)BatteryClassStatusNotify(ClassData);
    Status = WaitForThread(Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseStuckWait(Thread, ClassData, TEST_TAG);
    else
        ok_eq_hex(Request.Final, STATUS_NO_SUCH_DEVICE);
    ObDereferenceObject(Thread);
}

static
VOID
TestUnchangedStatusKeepsWaiting(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    STATUS_WAIT Request;
    PKTHREAD Thread;
    NTSTATUS Status;

    CurrentCapacity = TEST_CAPACITY;
    SetBattery(FALSE, TEST_TAG);
    CacheTag(Device, ClassData);
    Thread = StartStatusWait(&Request, Device, ClassData);
    if (Thread == NULL)
        return;

    Status = BatteryClassStatusNotify(ClassData);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = WaitForThread(Thread, TEST_SETTLE_MS);
    ok_eq_hex(Status, STATUS_TIMEOUT);
    if (Status == STATUS_TIMEOUT)
    {
        /* A notification less than a second after the last one acted on is held back, then acted on */
        CurrentCapacity = TEST_CAPACITY + 1;
        Status = BatteryClassStatusNotify(ClassData);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = WaitForThread(Thread, TEST_SHORT_MS);
        ok_eq_hex(Status, STATUS_TIMEOUT);
        Status = WaitForThread(Thread, TEST_END_MS);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (Status != STATUS_SUCCESS)
            ReleaseStuckWait(Thread, ClassData, TEST_TAG);
        else
        {
            ok_eq_hex(Request.Final, STATUS_SUCCESS);
            ok_eq_ulong(Request.Result.Capacity, TEST_CAPACITY + 1);
        }
    }
    ObDereferenceObject(Thread);
}

static
VOID
NTAPI
ClassRequestThread(
    _In_ PVOID Context)
{
    PCLASS_REQUEST Request = Context;
    PIRP Irp;

    Irp = IoBuildDeviceIoControlRequest(Request->IoControlCode,
                                        Request->Device,
                                        &Request->Input,
                                        Request->InputLength,
                                        &Request->Output,
                                        Request->OutputLength,
                                        FALSE,
                                        &Request->Completed,
                                        &Request->IoStatus);
    if (Irp == NULL)
    {
        Request->Returned = STATUS_INSUFFICIENT_RESOURCES;
        KeSetEvent(&Request->Dispatched, IO_NO_INCREMENT, FALSE);
        return;
    }

    Request->Irp = Irp;
    IoGetNextIrpStackLocation(Irp)->FileObject = TestFileObject;
    Request->Start = KeQueryInterruptTime();
    Request->Returned = IoCallDriver(Request->Device, Irp);
    KeSetEvent(&Request->Dispatched, IO_NO_INCREMENT, FALSE);
    if (Request->Returned == STATUS_PENDING)
        KeWaitForSingleObject(&Request->Completed, Executive, KernelMode, FALSE, NULL);
    Request->End = KeQueryInterruptTime();
}

static
VOID
InitTagRequest(
    _Out_ PCLASS_REQUEST Request,
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData,
    _In_ ULONG Timeout)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Device = Device;
    Request->ClassData = ClassData;
    Request->IoControlCode = IOCTL_BATTERY_QUERY_TAG;
    Request->Input.Timeout = Timeout;
    Request->InputLength = sizeof(ULONG);
    Request->OutputLength = sizeof(ULONG);
}

static
VOID
InitStatusRequest(
    _Out_ PCLASS_REQUEST Request,
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData,
    _In_ ULONG Tag,
    _In_ ULONG Timeout)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Device = Device;
    Request->ClassData = ClassData;
    Request->IoControlCode = IOCTL_BATTERY_QUERY_STATUS;
    Request->Input.Wait.BatteryTag = Tag;
    Request->Input.Wait.Timeout = Timeout;
    Request->Input.Wait.PowerState = BATTERY_DISCHARGING;
    Request->Input.Wait.LowCapacity = CurrentCapacity;
    Request->Input.Wait.HighCapacity = CurrentCapacity;
    Request->InputLength = sizeof(BATTERY_WAIT_STATUS);
    Request->OutputLength = sizeof(BATTERY_STATUS);
}

static
BOOLEAN
RunClassRequest(
    _Inout_ PCLASS_REQUEST Request)
{
    HANDLE ThreadHandle;
    NTSTATUS Status;

    KeInitializeEvent(&Request->Dispatched, NotificationEvent, FALSE);
    KeInitializeEvent(&Request->Completed, NotificationEvent, FALSE);
    Request->Returned = STATUS_PENDING;
    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, ClassRequestThread, Request);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode,
                                       (PVOID *)&Request->Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ZwClose(ThreadHandle);
    return NT_SUCCESS(Status);
}

static
NTSTATUS
WaitMs(
    _In_ PVOID Object,
    _In_ LONG Milliseconds)
{
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -10000LL * Milliseconds;
    return KeWaitForSingleObject(Object, Executive, KernelMode, FALSE, &Timeout);
}

/* A class that blocks in its dispatch routine is released by a battery that appears */
static
VOID
ReleaseRequest(
    _Inout_ PCLASS_REQUEST Request)
{
    NTSTATUS Status;

    BatteryAbsent = FALSE;
    CurrentTag = TEST_TAG;
    (VOID)BatteryClassStatusNotify(Request->ClassData);
    Status = WaitMs(Request->Thread, 2 * TEST_END_MS);
    if (Status != STATUS_SUCCESS && KeReadStateEvent(&Request->Dispatched))
        (VOID)IoCancelIrp(Request->Irp);
    KeWaitForSingleObject(Request->Thread, Executive, KernelMode, FALSE, NULL);
}

static
VOID
CloseRequest(
    _Inout_ PCLASS_REQUEST Request)
{
    ObDereferenceObject(Request->Thread);
    BatteryAbsent = FALSE;
    CurrentTag = TEST_TAG;
}

static
BOOLEAN
RequestPends(
    _Inout_ PCLASS_REQUEST Request)
{
    NTSTATUS Status;

    Status = WaitMs(&Request->Dispatched, TEST_DISPATCH_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        return FALSE;

    ok_eq_hex(Request->Returned, STATUS_PENDING);
    return Request->Returned == STATUS_PENDING;
}

static
VOID
SetBattery(
    _In_ BOOLEAN Absent,
    _In_ ULONG Tag)
{
    BatteryAbsent = Absent;
    CurrentTag = Tag;
}

/* A client reads the tag before it asks for the status of that battery */
static
VOID
CacheTag(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;
    NTSTATUS Status;

    InitTagRequest(&Request, Device, ClassData, TEST_END_MS);
    if (!RunClassRequest(&Request))
        return;

    Status = WaitMs(Request.Thread, 2 * TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
    {
        ReleaseRequest(&Request);
        ObDereferenceObject(Request.Thread);
        return;
    }

    ok_eq_hex(Request.Returned != STATUS_PENDING ? Request.Returned : Request.IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulong(Request.Output.Tag, CurrentTag);
    ObDereferenceObject(Request.Thread);
}

static
NTSTATUS
FinalStatus(
    _In_ PCLASS_REQUEST Request)
{
    return Request->Returned != STATUS_PENDING ? Request->Returned : Request->IoStatus.Status;
}

static
VOID
TestTagCache(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;

    /* A battery whose tag is BATTERY_TAG_INVALID is no battery */
    BatteryAbsent = FALSE;
    CurrentTag = BATTERY_TAG_INVALID;
    CurrentCapacity = TEST_CAPACITY;
    InitTagRequest(&Request, Device, ClassData, 0);
    if (RunClassRequest(&Request))
    {
        ok_eq_hex(WaitMs(Request.Thread, TEST_END_MS), STATUS_SUCCESS);
        ok_eq_hex(FinalStatus(&Request), STATUS_NO_SUCH_DEVICE);
        ObDereferenceObject(Request.Thread);
    }
    CurrentTag = TEST_TAG;

    /* No tag read yet: a status request names no battery the class knows */
    InitStatusRequest(&Request, Device, ClassData, TEST_TAG, 0);
    if (RunClassRequest(&Request))
    {
        ok_eq_hex(WaitMs(Request.Thread, TEST_END_MS), STATUS_SUCCESS);
        ok_eq_hex(Request.Returned, STATUS_PENDING);
        ok_eq_hex(FinalStatus(&Request), STATUS_NO_SUCH_DEVICE);
        ObDereferenceObject(Request.Thread);
    }

    /* A notification makes the class ask the miniport again */
    (VOID)BatteryClassStatusNotify(ClassData);
    CacheTag(Device, ClassData);
    InitStatusRequest(&Request, Device, ClassData, TEST_TAG, 0);
    if (RunClassRequest(&Request))
    {
        ok_eq_hex(WaitMs(Request.Thread, TEST_END_MS), STATUS_SUCCESS);
        ok_eq_hex(Request.Returned, STATUS_PENDING);
        ok_eq_hex(FinalStatus(&Request), STATUS_SUCCESS);
        ok_eq_ulong(Request.Output.Status.Capacity, CurrentCapacity);
        ObDereferenceObject(Request.Thread);
    }

    /* A read tag is read again on each tag request; once the miniport reported no battery, the class asks it again only after a notification */
    SetBattery(TRUE, TEST_TAG);
    InitTagRequest(&Request, Device, ClassData, 0);
    if (RunClassRequest(&Request))
    {
        ok_eq_hex(WaitMs(Request.Thread, TEST_END_MS), STATUS_SUCCESS);
        ok_eq_hex(FinalStatus(&Request), STATUS_NO_SUCH_DEVICE);
        ok_eq_ulongptr(Request.IoStatus.Information, sizeof(ULONG));
        ObDereferenceObject(Request.Thread);
    }

    BatteryAbsent = FALSE;
    InitTagRequest(&Request, Device, ClassData, 0);
    if (RunClassRequest(&Request))
    {
        ok_eq_hex(WaitMs(Request.Thread, TEST_END_MS), STATUS_SUCCESS);
        ok_eq_hex(FinalStatus(&Request), STATUS_NO_SUCH_DEVICE);
        ObDereferenceObject(Request.Thread);
    }
}

static
VOID
TestTagWaitPendsUntilBattery(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;
    NTSTATUS Status;
    KIRQL OldIrql;

    SetBattery(TRUE, CurrentTag);
    InitTagRequest(&Request, Device, ClassData, (ULONG)-1);
    if (!RunClassRequest(&Request))
        return;

    if (!RequestPends(&Request))
    {
        ReleaseRequest(&Request);
        CloseRequest(&Request);
        return;
    }

    Status = WaitMs(Request.Thread, TEST_SHORT_MS);
    ok_eq_hex(Status, STATUS_TIMEOUT);

    CurrentTag = TEST_TAG + 2;
    BatteryAbsent = FALSE;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = BatteryClassStatusNotify(ClassData);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = WaitMs(Request.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&Request);
    else
    {
        ok_eq_hex(Request.IoStatus.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Request.IoStatus.Information, sizeof(ULONG));
        ok_eq_ulong(Request.Output.Tag, TEST_TAG + 2);
    }
    CloseRequest(&Request);
}

static
VOID
TestTagWaitTimesOut(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;
    NTSTATUS Status;

    SetBattery(TRUE, CurrentTag);
    InitTagRequest(&Request, Device, ClassData, TEST_SHORT_MS);
    if (!RunClassRequest(&Request))
        return;

    (VOID)RequestPends(&Request);
    Status = WaitMs(Request.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&Request);
    else
    {
        ok_eq_hex(Request.Returned != STATUS_PENDING ? Request.Returned : Request.IoStatus.Status, STATUS_NO_SUCH_DEVICE);
        ok_eq_ulongptr(Request.IoStatus.Information, sizeof(ULONG));
        ok(Request.End - Request.Start >= (TEST_SHORT_MS - TEST_TICK_MS) * 10000ULL,
           "the wait ended after %I64u ms\n", (Request.End - Request.Start) / 10000);
        trace("tag wait timed out after %I64u ms, information %Iu\n",
              (Request.End - Request.Start) / 10000, Request.IoStatus.Information);
    }
    CloseRequest(&Request);
}

static
VOID
TestTagWaitZeroTimeout(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;
    NTSTATUS Status;

    SetBattery(TRUE, CurrentTag);
    InitTagRequest(&Request, Device, ClassData, 0);
    if (!RunClassRequest(&Request))
        return;

    Status = WaitMs(Request.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&Request);
    else
    {
        ok_eq_hex(Request.Returned, STATUS_PENDING);
        ok_eq_hex(FinalStatus(&Request), STATUS_NO_SUCH_DEVICE);
        ok_eq_ulongptr(Request.IoStatus.Information, sizeof(ULONG));
        ok_eq_ulong(Request.Output.Tag, BATTERY_TAG_INVALID);
    }
    CloseRequest(&Request);
}

static
VOID
TestTagWaitCancelled(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;
    NTSTATUS Status;

    SetBattery(TRUE, CurrentTag);
    InitTagRequest(&Request, Device, ClassData, (ULONG)-1);
    if (!RunClassRequest(&Request))
        return;

    if (!RequestPends(&Request))
    {
        ReleaseRequest(&Request);
        CloseRequest(&Request);
        return;
    }

    /* The class may be looking at the wait when the cancel comes; it ends cancelled either way */
    (VOID)IoCancelIrp(Request.Irp);
    Status = WaitMs(Request.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&Request);
    else
        ok_eq_hex(Request.IoStatus.Status, STATUS_CANCELLED);
    CloseRequest(&Request);
}

static
VOID
TestTwoTagWaiters(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST First, Second;
    NTSTATUS Status;
    BOOLEAN Pending;

    SetBattery(TRUE, CurrentTag);
    InitTagRequest(&First, Device, ClassData, (ULONG)-1);
    InitTagRequest(&Second, Device, ClassData, (ULONG)-1);
    if (!RunClassRequest(&First))
        return;
    if (!RunClassRequest(&Second))
    {
        ReleaseRequest(&First);
        CloseRequest(&First);
        return;
    }

    Pending = RequestPends(&First);
    Pending = RequestPends(&Second) && Pending;
    if (!Pending)
    {
        ReleaseRequest(&First);
        ReleaseRequest(&Second);
        CloseRequest(&First);
        CloseRequest(&Second);
        return;
    }

    CurrentTag = TEST_TAG + 3;
    BatteryAbsent = FALSE;
    Status = BatteryClassStatusNotify(ClassData);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = WaitMs(First.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&First);
    else
        ok_eq_ulong(First.Output.Tag, TEST_TAG + 3);
    Status = WaitMs(Second.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&Second);
    else
        ok_eq_ulong(Second.Output.Tag, TEST_TAG + 3);
    CloseRequest(&First);
    CloseRequest(&Second);
}

static
VOID
TestStatusWaitTimesOut(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;
    NTSTATUS Status;

    CurrentCapacity = TEST_CAPACITY;
    SetBattery(FALSE, TEST_TAG);
    CacheTag(Device, ClassData);
    InitStatusRequest(&Request, Device, ClassData, TEST_TAG, TEST_SHORT_MS);
    if (!RunClassRequest(&Request))
        return;

    (VOID)RequestPends(&Request);
    Status = WaitMs(Request.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&Request);
    else
    {
        ok_eq_hex(Request.Returned != STATUS_PENDING ? Request.Returned : Request.IoStatus.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Request.IoStatus.Information, sizeof(BATTERY_STATUS));
        ok_eq_ulong(Request.Output.Status.Capacity, TEST_CAPACITY);
        ok(Request.End - Request.Start >= (TEST_SHORT_MS - TEST_TICK_MS) * 10000ULL,
           "the wait ended after %I64u ms\n", (Request.End - Request.Start) / 10000);
    }
    CloseRequest(&Request);
}

static
VOID
TestStatusWaitDeadTagFails(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Request;
    NTSTATUS Status;

    CurrentCapacity = TEST_CAPACITY;
    SetBattery(FALSE, TEST_TAG);
    CacheTag(Device, ClassData);
    InitStatusRequest(&Request, Device, ClassData, TEST_TAG + 9, (ULONG)-1);
    if (!RunClassRequest(&Request))
        return;

    Status = WaitMs(Request.Thread, TEST_SHORT_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        ReleaseRequest(&Request);
    ok_eq_hex(Request.Returned != STATUS_PENDING ? Request.Returned : Request.IoStatus.Status,
              STATUS_NO_SUCH_DEVICE);
    CloseRequest(&Request);
}

static
VOID
InitBoundedStatusRequest(
    _Out_ PCLASS_REQUEST Request,
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData,
    _In_ ULONG Low,
    _In_ ULONG High)
{
    InitStatusRequest(Request, Device, ClassData, TEST_TAG, (ULONG)-1);
    Request->Input.Wait.LowCapacity = Low;
    Request->Input.Wait.HighCapacity = High;
}

static
VOID
TestTwoStatusWaiters(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    CLASS_REQUEST Wide, Narrow;
    NTSTATUS Status;
    BOOLEAN Pending;

    CurrentCapacity = TEST_CAPACITY;
    SetBattery(FALSE, TEST_TAG);
    CacheTag(Device, ClassData);
    InitBoundedStatusRequest(&Wide, Device, ClassData, TEST_CAPACITY / 2, TEST_CAPACITY * 3 / 2);
    InitBoundedStatusRequest(&Narrow, Device, ClassData, TEST_CAPACITY - 100, TEST_CAPACITY + 100);
    if (!RunClassRequest(&Wide))
        return;
    if (!RunClassRequest(&Narrow))
    {
        ReleaseRequest(&Wide);
        CloseRequest(&Wide);
        return;
    }

    Pending = RequestPends(&Wide);
    Pending = RequestPends(&Narrow) && Pending;
    if (Pending)
    {
        (VOID)WaitMs(Narrow.Thread, TEST_SETTLE_MS);
        ok_eq_ulong(ArmedNotify.LowCapacity, TEST_CAPACITY - 100);
        ok_eq_ulong(ArmedNotify.HighCapacity, TEST_CAPACITY + 100);

        CurrentCapacity = TEST_CAPACITY + 200;
        Status = BatteryClassStatusNotify(ClassData);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = WaitMs(Narrow.Thread, TEST_END_MS);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (Status == STATUS_SUCCESS)
            ok_eq_ulong(Narrow.Output.Status.Capacity, TEST_CAPACITY + 200);
        Status = WaitMs(Wide.Thread, TEST_SETTLE_MS);
        ok_eq_hex(Status, STATUS_TIMEOUT);
        ok_eq_ulong(ArmedNotify.LowCapacity, TEST_CAPACITY / 2);
        ok_eq_ulong(ArmedNotify.HighCapacity, TEST_CAPACITY * 3 / 2);

        (VOID)IoCancelIrp(Wide.Irp);
        Status = WaitMs(Wide.Thread, TEST_END_MS);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (Status == STATUS_SUCCESS)
            ok_eq_hex(Wide.IoStatus.Status, STATUS_CANCELLED);
    }

    if (KeReadStateEvent(&Narrow.Dispatched) && WaitMs(Narrow.Thread, 0) != STATUS_SUCCESS)
        ReleaseRequest(&Narrow);
    if (KeReadStateEvent(&Wide.Dispatched) && WaitMs(Wide.Thread, 0) != STATUS_SUCCESS)
        ReleaseRequest(&Wide);
    if (!Pending)
    {
        ReleaseRequest(&Narrow);
        ReleaseRequest(&Wide);
    }
    CloseRequest(&Narrow);
    CloseRequest(&Wide);
    CurrentCapacity = TEST_CAPACITY;
}

static
VOID
TestUpdateData(
    _In_ PDEVICE_OBJECT Device,
    _In_ PVOID ClassData)
{
    BATTERY_MINIPORT_UPDATE_DATA Update;
    CLASS_REQUEST Request;
    LONG Sets, Queries;
    NTSTATUS Status;

    SetBattery(FALSE, TEST_TAG);
    CacheTag(Device, ClassData);
    InitStatusRequest(&Request, Device, ClassData, TEST_TAG, (ULONG)-1);
    KeClearEvent(&NotifyArmed);
    if (!RunClassRequest(&Request))
        return;

    if (RequestPends(&Request))
    {
        ok_eq_hex(WaitMs(&NotifyArmed, TEST_END_MS), STATUS_SUCCESS);

        /* With the status read moments ago, an update only arms the notification again */
        RtlZeroMemory(&Update, sizeof(Update));
        Update.Version = BATTERY_MINIPORT_UPDATE_DATA_VER_1;
        Update.NotifyEvent.BatteryChargingState = BatteryInadequatePowerSupply;
        Sets = SetNotifyCalls;
        Queries = QueryStatusCalls;
        KeClearEvent(&NotifyArmed);
        Status = BatteryClassUpdateData(ClassData, &Update);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_hex(WaitMs(&NotifyArmed, TEST_END_MS), STATUS_SUCCESS);
        ok(SetNotifyCalls > Sets, "the update did not arm the notification again\n");
        ok_eq_long(QueryStatusCalls, Queries);

        Status = WaitMs(Request.Thread, 0);
        ok_eq_hex(Status, STATUS_TIMEOUT);
        (VOID)IoCancelIrp(Request.Irp);
        Status = WaitMs(Request.Thread, TEST_END_MS);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (Status == STATUS_SUCCESS)
            ok_eq_hex(Request.IoStatus.Status, STATUS_CANCELLED);
    }

    if (WaitMs(Request.Thread, 0) != STATUS_SUCCESS)
        ReleaseRequest(&Request);
    CloseRequest(&Request);
}

static
VOID
TestUnloadAbortsWait(
    _In_ PDEVICE_OBJECT Device,
    _In_ PBATTERY_MINIPORT_INFO Info)
{
    CLASS_REQUEST Request;
    PVOID ClassData;
    NTSTATUS Status;

    Status = BatteryClassInitializeDevice(Info, &ClassData);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    CurrentClassData = ClassData;
    BatteryAbsent = TRUE;
    InitTagRequest(&Request, Device, ClassData, (ULONG)-1);
    if (!RunClassRequest(&Request))
    {
        (VOID)BatteryClassUnload(ClassData);
        return;
    }

    if (!RequestPends(&Request))
    {
        ReleaseRequest(&Request);
        CloseRequest(&Request);
        (VOID)BatteryClassUnload(ClassData);
        return;
    }

    Status = BatteryClassUnload(ClassData);
    CurrentClassData = NULL;
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = WaitMs(Request.Thread, TEST_END_MS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status == STATUS_SUCCESS)
        ok_eq_hex(Request.IoStatus.Status, STATUS_DEVICE_REMOVED);
    else
        KeWaitForSingleObject(Request.Thread, Executive, KernelMode, FALSE, NULL);
    CloseRequest(&Request);
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);

    TestDriverObject = DriverObject;
    KeInitializeEvent(&NotifyArmed, NotificationEvent, FALSE);

    *DeviceName = L"BatteryClassNotify";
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

typedef VOID TEST_CASE(_In_ PDEVICE_OBJECT Device, _In_ PVOID ClassData);

static TEST_CASE *const TestCases[] =
{
    TestTagCache,
    TestUnchangedStatusKeepsWaiting,
    TestDeadTagEndsWait,
    TestTagWaitZeroTimeout,
    TestTagWaitTimesOut,
    TestTagWaitCancelled,
    TestStatusWaitTimesOut,
    TestStatusWaitDeadTagFails,
    TestTwoTagWaiters,
    TestTwoStatusWaiters,
    TestTagWaitPendsUntilBattery,
    TestUpdateData,
};

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_ PVOID Buffer OPTIONAL,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    BATTERY_MINIPORT_INFO Info;
    PVOID ClassData;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode != IOCTL_RUN_TEST)
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.MajorVersion = BATTERY_CLASS_MAJOR_VERSION;
    Info.MinorVersion = BATTERY_CLASS_MINOR_VERSION;
    Info.QueryTag = TestQueryTag;
    Info.QueryInformation = TestQueryInformation;
    Info.QueryStatus = TestQueryStatus;
    Info.SetStatusNotify = TestSetStatusNotify;
    Info.DisableStatusNotify = TestDisableStatusNotify;

    Status = BatteryClassInitializeDevice(&Info, &ClassData);
    ok_eq_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
    if (NT_SUCCESS(Status))
        (VOID)BatteryClassUnload(ClassData);

    if (NT_SUCCESS(StartTestStack()))
    {
        Info.Pdo = TestPdo;
        for (Index = 0; Index < RTL_NUMBER_OF(TestCases); Index++)
        {
            BatteryAbsent = FALSE;
            CurrentTag = TEST_TAG;
            CurrentCapacity = TEST_CAPACITY;
            Status = BatteryClassInitializeDevice(&Info, &ClassData);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (!NT_SUCCESS(Status))
                break;

            CurrentClassData = ClassData;
            TestCases[Index](TestFdo, ClassData);
            (VOID)BatteryClassUnload(ClassData);
            CurrentClassData = NULL;
        }
        TestUnloadAbortsWait(TestFdo, &Info);
    }

    StopTestStack();
    return STATUS_SUCCESS;
}
