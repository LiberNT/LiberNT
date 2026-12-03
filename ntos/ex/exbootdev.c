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

NTSTATUS
NTAPI
ExRegisterBootDevice(
    _In_ PEX_BOOT_DEVICE_REGISTRATION Registration,
    _Out_ EX_BOOT_DEVICE_HANDLE *Handle)
{
    PEXP_BOOT_DEVICE Device;
    KIRQL OldIrql;

    PAGED_CODE();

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

    /* TODO: the removal is counted; nothing holds the system until the device is ready again */
    if (InterlockedIncrement(&Device->Removals) == 1)
        InterlockedIncrement(&ExpBootDevicesRemoved);

    return TRUE;
}
