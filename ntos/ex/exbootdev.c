/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Registration of removable boot devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* From ntosp.h */
#define EX_BOOT_DEVICE_REGISTRATION_VERSION_1 1

typedef PVOID EX_BOOT_DEVICE_HANDLE;

typedef
BOOLEAN
(*PEX_IS_BOOT_DEVICE_READY)(
    _In_ struct _DEVICE_OBJECT *PhysicalDeviceObject,
    _In_opt_ PVOID Context);

typedef struct _EX_BOOT_DEVICE_REGISTRATION
{
    ULONG Version;
    ULONG Flags;
    struct _DRIVER_OBJECT *DriverObject;
    struct _DEVICE_OBJECT *DeviceObject;
    PEX_IS_BOOT_DEVICE_READY IsBootDeviceReady;
    PVOID Context;
} EX_BOOT_DEVICE_REGISTRATION, *PEX_BOOT_DEVICE_REGISTRATION;

#define EXP_BOOT_DEVICE_SIGNATURE 'PNDB'

typedef struct _EXP_BOOT_DEVICE
{
    ULONG Signature;
    volatile LONG Removals;
    LIST_ENTRY Link;
    EX_BOOT_DEVICE_REGISTRATION Registration;
} EXP_BOOT_DEVICE, *PEXP_BOOT_DEVICE;

static LIST_ENTRY ExpBootDevices = { &ExpBootDevices, &ExpBootDevices };
static KSPIN_LOCK ExpBootDeviceLock;
static volatile LONG ExpBootDevicesRemoved;
static KEVENT ExpBootDeviceRemoved;
static volatile LONG ExpBootDeviceWatcherState;

#define EXP_BOOT_DEVICE_RETRIES 60
#define EXP_BOOT_DEVICE_RETRY_INTERVAL (-10 * 1000 * 1000LL)

/* Asks each removed device whether it is back; TRUE once none is away any more */
static
BOOLEAN
ExpBootDevicesReturned(VOID)
{
    PEXP_BOOT_DEVICE Device;
    PLIST_ENTRY Link;
    KIRQL OldIrql;

    /* Registrations are never taken off the list, so a link read under the lock stays good */
    KeAcquireSpinLock(&ExpBootDeviceLock, &OldIrql);
    Link = ExpBootDevices.Flink;
    KeReleaseSpinLock(&ExpBootDeviceLock, OldIrql);

    while (Link != &ExpBootDevices)
    {
        Device = CONTAINING_RECORD(Link, EXP_BOOT_DEVICE, Link);

        if (Device->Removals != 0 &&
            Device->Registration.IsBootDeviceReady(Device->Registration.DeviceObject, Device->Registration.Context) &&
            InterlockedDecrement(&Device->Removals) == 0 &&
            InterlockedDecrement(&ExpBootDevicesRemoved) == 0)
        {
            return TRUE;
        }

        KeAcquireSpinLock(&ExpBootDeviceLock, &OldIrql);
        Link = Link->Flink;
        KeReleaseSpinLock(&ExpBootDeviceLock, OldIrql);
    }

    return (BOOLEAN)(ExpBootDevicesRemoved == 0);
}

/*
 * A boot device that goes away is given a minute to come back, asked once a
 * second; a system whose boot device stays away cannot go on.
 */
static
VOID
NTAPI
ExpBootDeviceWatcher(
    _In_ PVOID Context)
{
    LARGE_INTEGER Interval;
    ULONG Retries;

    UNREFERENCED_PARAMETER(Context);

    Interval.QuadPart = EXP_BOOT_DEVICE_RETRY_INTERVAL;

    for (;;)
    {
        KeWaitForSingleObject(&ExpBootDeviceRemoved, Executive, KernelMode, FALSE, NULL);

        for (Retries = EXP_BOOT_DEVICE_RETRIES; Retries != 0; Retries--)
        {
            if (ExpBootDevicesReturned())
                break;

            /* TODO: the other processors keep running while the device is waited for */
            KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        }

        if (Retries == 0)
            KeBugCheckEx(INACCESSIBLE_BOOT_DEVICE, 0, 0, 3, 0);
    }
}

/* The watcher is started by the first registration; the others wait for it */
static
NTSTATUS
ExpStartBootDeviceWatcher(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE ThreadHandle;
    PKTHREAD Thread;
    NTSTATUS Status;
    LONG State;

    for (;;)
    {
        State = InterlockedCompareExchange(&ExpBootDeviceWatcherState, 1, 0);
        if (State == 2)
            return STATUS_SUCCESS;
        if (State == 0)
            break;

        YieldProcessor();
    }

    KeInitializeEvent(&ExpBootDeviceRemoved, SynchronizationEvent, FALSE);
    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);

    Status = PsCreateSystemThread(&ThreadHandle, 0, &ObjectAttributes, NULL, NULL, ExpBootDeviceWatcher, NULL);
    if (!NT_SUCCESS(Status))
    {
        InterlockedExchange(&ExpBootDeviceWatcherState, 0);
        return Status;
    }

    Status = ObReferenceObjectByHandle(ThreadHandle, THREAD_ALL_ACCESS, NULL, KernelMode, (PVOID *)&Thread, NULL);
    ASSERT(NT_SUCCESS(Status));
    if (NT_SUCCESS(Status))
    {
        KeSetPriorityThread(Thread, HIGH_PRIORITY);
        ObDereferenceObject(Thread);
    }

    ZwClose(ThreadHandle);
    InterlockedExchange(&ExpBootDeviceWatcherState, 2);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExRegisterBootDevice(
    _In_ PEX_BOOT_DEVICE_REGISTRATION Registration,
    _Out_ EX_BOOT_DEVICE_HANDLE *Handle)
{
    PEXP_BOOT_DEVICE Device;
    NTSTATUS Status;
    KIRQL OldIrql;

    PAGED_CODE();

    Status = ExpStartBootDeviceWatcher();
    if (!NT_SUCCESS(Status))
        return Status;

    if (Registration->Version != EX_BOOT_DEVICE_REGISTRATION_VERSION_1 ||
        Registration->DriverObject == NULL ||
        Registration->Flags != 0 ||
        Registration->IsBootDeviceReady == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Device = ExAllocatePoolZero(NonPagedPool, sizeof(*Device), EXP_BOOT_DEVICE_SIGNATURE);
    if (Device == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    ObReferenceObject(Registration->DriverObject);
    if (Registration->DeviceObject != NULL)
        ObReferenceObject(Registration->DeviceObject);

    Device->Signature = EXP_BOOT_DEVICE_SIGNATURE;
    Device->Registration = *Registration;

    KeAcquireSpinLock(&ExpBootDeviceLock, &OldIrql);
    InsertTailList(&ExpBootDevices, &Device->Link);
    KeReleaseSpinLock(&ExpBootDeviceLock, OldIrql);

    *Handle = Device;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
ExNotifyBootDeviceRemoval(
    _In_ EX_BOOT_DEVICE_HANDLE Handle)
{
    PEXP_BOOT_DEVICE Device = Handle;

    if (Device->Signature != EXP_BOOT_DEVICE_SIGNATURE)
        return FALSE;

    if (InterlockedIncrement(&Device->Removals) == 1 &&
        InterlockedIncrement(&ExpBootDevicesRemoved) == 1)
    {
        KeSetEvent(&ExpBootDeviceRemoved, IO_NO_INCREMENT, FALSE);
    }

    return TRUE;
}
