/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry, PCI configuration space and waiting, for the driver and for its miniports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

static
MPSTATUS
USBPORT_NtStatusToMpStatus(
    _In_ NTSTATUS Status)
{
    return Status == STATUS_SUCCESS ? MP_STATUS_SUCCESS : MP_STATUS_UNSUCCESSFUL;
}

static
NTSTATUS
USBPORT_OpenDeviceKey(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ BOOL IsDriverKey,
    _Out_ PHANDLE KeyHandle)
{
    return IoOpenDeviceRegistryKey(PdoDevice,
                                   IsDriverKey ? PLUGPLAY_REGKEY_DRIVER : PLUGPLAY_REGKEY_DEVICE,
                                   STANDARD_RIGHTS_ALL,
                                   KeyHandle);
}

NTSTATUS
NTAPI
USBPORT_SetRegistryKeyValue(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ BOOL IsDriverKey,
    _In_ ULONG Type,
    _In_ PCWSTR Name,
    _In_reads_bytes_(Length) PVOID Data,
    _In_ ULONG Length)
{
    UNICODE_STRING ValueName;
    HANDLE KeyHandle;
    NTSTATUS Status;

    Status = USBPORT_OpenDeviceKey(PdoDevice, IsDriverKey, &KeyHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwSetValueKey(KeyHandle, &ValueName, 0, Type, Data, Length);
    ZwClose(KeyHandle);

    return Status;
}

/* A shorter value is filled up with zeros. Buffer changes only on success */
NTSTATUS
NTAPI
USBPORT_GetRegistryKeyValueFullInfo(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ BOOL IsDriverKey,
    _In_ PCWSTR Name,
    _In_ ULONG NameLength,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    PKEY_VALUE_FULL_INFORMATION Value;
    ULONGLONG ValueLength = sizeof(*Value) + (ULONGLONG)NameLength + Length;
    UNICODE_STRING ValueName;
    ULONG ResultLength;
    HANDLE KeyHandle;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(FdoDevice);

    if (ValueLength > MAXULONG)
        return STATUS_INTEGER_OVERFLOW;

    Status = USBPORT_OpenDeviceKey(PdoDevice, IsDriverKey, &KeyHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    Value = ExAllocatePoolWithTag(PagedPool, (ULONG)ValueLength, USB_PORT_TAG);
    if (!Value)
    {
        ZwClose(KeyHandle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwQueryValueKey(KeyHandle,
                             &ValueName,
                             KeyValueFullInformation,
                             Value,
                             (ULONG)ValueLength,
                             &ResultLength);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(Buffer, Length);
        RtlCopyMemory(Buffer, (PUCHAR)Value + Value->DataOffset, min(Length, Value->DataLength));
    }

    ExFreePoolWithTag(Value, USB_PORT_TAG);
    ZwClose(KeyHandle);

    return Status;
}

MPSTATUS
NTAPI
USBPORT_GetMiniportRegistryKeyValue(
    _In_ PVOID MiniPortExtension,
    _In_ BOOL IsDriverKey,
    _In_ PCWSTR Name,
    _In_ SIZE_T NameLength,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ SIZE_T Length)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;
    NTSTATUS Status;

    if (NameLength > MAXULONG || Length > MAXULONG)
        return MP_STATUS_UNSUCCESSFUL;

    Status = USBPORT_GetRegistryKeyValueFullInfo(FdoExtension->CommonExtension.SelfDevice,
                                                 FdoExtension->CommonExtension.LowerPdoDevice,
                                                 IsDriverKey,
                                                 Name,
                                                 (ULONG)NameLength,
                                                 Buffer,
                                                 (ULONG)Length);

    return USBPORT_NtStatusToMpStatus(Status);
}

/* A controller that is not on a PCI bus has no configuration space, it reads as zeros */
static
NTSTATUS
USBPORT_AccessConfigSpace(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ BOOLEAN IsRead,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PBUS_INTERFACE_STANDARD Bus = &FdoExtension->BusInterface;
    ULONG DoneLength;

    if (IsRead)
        RtlZeroMemory(Buffer, Length);

    if (!Bus->GetBusData || !Bus->SetBusData)
        return STATUS_NOT_SUPPORTED;

    if (IsRead)
        DoneLength = Bus->GetBusData(Bus->Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length);
    else
        DoneLength = Bus->SetBusData(Bus->Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length);

    return DoneLength == Length ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

MPSTATUS
NTAPI
USBPORT_ReadWriteConfigSpace(
    _In_ PVOID MiniPortExtension,
    _In_ BOOLEAN IsRead,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;

    return USBPORT_NtStatusToMpStatus(USBPORT_AccessConfigSpace(FdoExtension, IsRead, Buffer, Offset, Length));
}

/* A relative time that is over after at least that long, a timer can expire up to one tick too early */
LONGLONG
USBPORT_GetDueTime(
    _In_ ULONG Milliseconds)
{
    return -(Milliseconds * 10000LL + KeQueryTimeIncrement() - 1);
}

/* The driver itself calls this as well, with whatever it has for the first parameter */
NTSTATUS
NTAPI
USBPORT_Wait(
    _In_ PVOID MiniPortExtension,
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Interval;

    UNREFERENCED_PARAMETER(MiniPortExtension);

    if (!Milliseconds)
        return STATUS_SUCCESS;

    Interval.QuadPart = USBPORT_GetDueTime(Milliseconds);

    return KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

/* Without an endpoint all of them are visited */
ULONG
NTAPI
USBPORT_InvalidateEndpoint(
    _In_ PVOID MiniPortExtension,
    _In_opt_ PVOID MiniPortEndpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;
    PUSBPORT_ENDPOINT Endpoint = MiniPortEndpoint ? (PUSBPORT_ENDPOINT)MiniPortEndpoint - 1 : NULL;

    USBPORT_InvalidateEndpointHandler(FdoExtension->CommonExtension.SelfDevice, Endpoint, INVALIDATE_ENDPOINT_ONLY);

    return 0;
}

/* For miniports that are built for debugging: like in a release build, nothing is printed and nobody stops */
ULONG
USBPORT_DbgPrint(
    _In_ PVOID MiniPortExtension,
    _In_ ULONG Level,
    _In_ PCH Format,
    ...)
{
    UNREFERENCED_PARAMETER(MiniPortExtension);
    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(Format);

    return 0;
}

ULONG
NTAPI
USBPORT_TestDebugBreak(
    _In_ PVOID MiniPortExtension)
{
    UNREFERENCED_PARAMETER(MiniPortExtension);

    return 0;
}

ULONG
NTAPI
USBPORT_AssertFailure(
    _In_ PVOID MiniPortExtension,
    _In_ PVOID FailedAssertion,
    _In_ PVOID FileName,
    _In_ ULONG LineNumber,
    _In_opt_ PCHAR Message)
{
    UNREFERENCED_PARAMETER(MiniPortExtension);
    UNREFERENCED_PARAMETER(FailedAssertion);
    UNREFERENCED_PARAMETER(LineNumber);

    KeBugCheckEx(BUGCODE_USB_DRIVER, USBPORT_BUGCODE_ASSERTION, 0, (ULONG_PTR)Message, (ULONG_PTR)FileName);
}

/* The hardware does something that the miniport cannot go on with */
VOID
NTAPI
USBPORT_BugCheck(
    _In_ PVOID MiniPortExtension)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;
    ULONG PciId = ((ULONG)FdoExtension->VendorID << 16) | FdoExtension->DeviceID;

    KeBugCheckEx(BUGCODE_USB_DRIVER, USBPORT_BUGCODE_MINIPORT, PciId, 0, 0);
}

ULONG
NTAPI
USBPORT_LogEntry(
    _In_ PVOID MiniPortExtension,
    _In_ ULONG DriverTag,
    _In_ ULONG EnumTag,
    _In_ ULONG P1,
    _In_ ULONG P2,
    _In_ ULONG P3)
{
    UNREFERENCED_PARAMETER(MiniPortExtension);
    UNREFERENCED_PARAMETER(DriverTag);
    UNREFERENCED_PARAMETER(EnumTag);
    UNREFERENCED_PARAMETER(P1);
    UNREFERENCED_PARAMETER(P2);
    UNREFERENCED_PARAMETER(P3);

    /* TODO: keep the entries in a ring, and name the last one in a bug check */
    return 0;
}
