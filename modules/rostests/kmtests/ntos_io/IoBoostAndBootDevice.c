/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Priority callbacks of a thread with a pending request, and a boot device that is removed and comes back
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct { ULONG Version; ULONG Flags; PDRIVER_OBJECT DriverObject; PDEVICE_OBJECT DeviceObject; PVOID IsReady; PVOID Context; } TEST_BOOT_REGISTRATION;

typedef NTSTATUS (NTAPI *PREGISTER_PRIORITY)(PDRIVER_OBJECT, PVOID);
typedef VOID (NTAPI *PUNREGISTER_PRIORITY)(PDRIVER_OBJECT);
typedef NTSTATUS (NTAPI *PBOOST_IO)(PETHREAD, ULONG, BOOLEAN, ULONG);
typedef NTSTATUS (NTAPI *PBOOT_REGISTER)(TEST_BOOT_REGISTRATION *, PVOID *);
typedef BOOLEAN (NTAPI *PBOOT_REMOVED)(PVOID);

NTSYSAPI NTSTATUS NTAPI IoCreateDriver(_In_opt_ PUNICODE_STRING DriverName, _In_ PDRIVER_INITIALIZE InitializationFunction);
NTSYSAPI VOID NTAPI IoDeleteDriver(_In_ PDRIVER_OBJECT DriverObject);

static PDRIVER_OBJECT TestDriver;
static PIRP PendedIrp;
static volatile LONG PriorityCalls;
static KEVENT ReadyAsked;
static PDEVICE_OBJECT ReadyDevice;
static PVOID ReadyContext;
static volatile LONG ReadyCalls;

static
PVOID
Routine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
NTSTATUS
NTAPI
PendRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    IoMarkIrpPending(Irp);
    PendedIrp = Irp;
    return STATUS_PENDING;
}

static
NTSTATUS
NTAPI
TestDriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = PendRequest;
    TestDriver = DriverObject;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PriorityCallback(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PETHREAD Thread,
    _In_ ULONG TargetPriority)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(TargetPriority);

    InterlockedIncrement(&PriorityCalls);
}

static
BOOLEAN
NTAPI
IsBootDeviceReady(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PVOID Context)
{
    ReadyDevice = PhysicalDeviceObject;
    ReadyContext = Context;
    InterlockedIncrement(&ReadyCalls);
    KeSetEvent(&ReadyAsked, IO_NO_INCREMENT, FALSE);
    return TRUE;
}

START_TEST(IoBoostAndBootDevice)
{
    PREGISTER_PRIORITY pRegister = Routine(L"IoRegisterPriorityCallback");
    PUNREGISTER_PRIORITY pUnregister = Routine(L"IoUnregisterPriorityCallback");
    PBOOST_IO pBoost = Routine(L"IoBoostThreadIo");
    PBOOT_REGISTER pBootRegister = Routine(L"ExRegisterBootDevice");
    PBOOT_REMOVED pBootRemoved = Routine(L"ExNotifyBootDeviceRemoval");
    PDEVICE_OBJECT Device = NULL;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Timeout;
    KEVENT Done;
    NTSTATUS Status;
    PIRP Irp;

    if (!pRegister || !pUnregister || !pBoost || !pBootRegister || !pBootRemoved)
    {
        skip(FALSE, "priority callback or boot device routines missing\n");
        return;
    }

    Status = IoCreateDriver(NULL, TestDriverEntry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || TestDriver == NULL)
        return;

    Status = IoCreateDevice(TestDriver, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDriver(TestDriver);
        return;
    }
    Device->Flags &= ~DO_DEVICE_INITIALIZING;

    ok_eq_hex(pRegister(TestDriver, PriorityCallback), STATUS_SUCCESS);

    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_NEITHER, FILE_ANY_ACCESS),
                                        Device, NULL, 0, NULL, 0, FALSE, &Done, &IoStatus);
    ok(Irp != NULL, "no IRP\n");
    if (Irp != NULL)
    {
        Status = IoCallDriver(Device, Irp);
        ok_eq_hex(Status, STATUS_PENDING);
        ok_eq_pointer(PendedIrp, Irp);

        PriorityCalls = 0;
        ok_eq_hex(pBoost(PsGetCurrentThread(), IoPriorityHigh, FALSE, 0), STATUS_SUCCESS);
        ok_eq_long(PriorityCalls, 0L);
        ok_eq_hex(pBoost(PsGetCurrentThread(), IoPriorityHigh, TRUE, 0), STATUS_SUCCESS);
        ok_eq_long(PriorityCalls, 0L);

        if (PendedIrp != NULL)
        {
            PendedIrp->IoStatus.Status = STATUS_SUCCESS;
            PendedIrp->IoStatus.Information = 0;
            IoCompleteRequest(PendedIrp, IO_NO_INCREMENT);
            KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
            ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
        }
    }

    pUnregister(TestDriver);

    {
        TEST_BOOT_REGISTRATION Registration;
        PVOID Handle = NULL;

        KeInitializeEvent(&ReadyAsked, NotificationEvent, FALSE);
        ReadyCalls = 0;
        RtlZeroMemory(&Registration, sizeof(Registration));
        Registration.Version = 1;
        Registration.DriverObject = TestDriver;
        Registration.DeviceObject = Device;
        Registration.IsReady = (PVOID)IsBootDeviceReady;
        Registration.Context = &ReadyAsked;

        Status = pBootRegister(&Registration, &Handle);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Handle != NULL, "no handle\n");
            ok_eq_long(ReadyCalls, 0L);

            ok_eq_bool(pBootRemoved(Handle), TRUE);
            Timeout.QuadPart = -10 * 1000 * 1000 * 20LL;
            Status = KeWaitForSingleObject(&ReadyAsked, Executive, KernelMode, FALSE, &Timeout);
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok_eq_pointer(ReadyDevice, Device);
            ok_eq_pointer(ReadyContext, &ReadyAsked);
            ok_eq_bool(pBootRemoved(&Registration), FALSE);
        }
    }

    /* The registration keeps the device and the driver; they are left to it */
}
