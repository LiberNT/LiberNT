/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opens of the software device bus while the bus announces a new device (kernel mode)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <wdmguid.h>

static const GUID NotifyInterface = { 0x6f1d2c41, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };

static struct
{
    PVOID Entry;
    WCHAR Buffer[256];
    UNICODE_STRING Name;
    PKTHREAD Thread;
    NTSTATUS Opened;
    NTSTATUS Waited;
    KEVENT Notified;
} Bus;

static KSTART_ROUTINE OpenBusThread;

static
VOID
NTAPI
OpenBusThread(
    _In_ PVOID Context)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;

    UNREFERENCED_PARAMETER(Context);
    InitializeObjectAttributes(&Attributes, &Bus.Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Bus.Opened = ZwOpenFile(&Handle, FILE_GENERIC_READ, &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE, 0);
    if (NT_SUCCESS(Bus.Opened))
        ZwClose(Handle);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static DRIVER_NOTIFICATION_CALLBACK_ROUTINE BusNotified;

/* Asks the bus for a device that it does not have, which it has to answer at once */
static
NTSTATUS
NTAPI
BusNotified(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;
    LARGE_INTEGER Timeout;
    HANDLE Handle;

    UNREFERENCED_PARAMETER(Context);
    if (!IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL) || Bus.Thread != NULL)
        return STATUS_SUCCESS;
    RtlInitEmptyUnicodeString(&Bus.Name, Bus.Buffer, sizeof(Bus.Buffer));
    if (Notification->SymbolicLinkName->Length < sizeof(Bus.Buffer))
    {
        RtlCopyUnicodeString(&Bus.Name, Notification->SymbolicLinkName);
        Bus.Buffer[Bus.Name.Length / sizeof(WCHAR) - 1] = L'x';
    }
    if (NT_SUCCESS(PsCreateSystemThread(&Handle, THREAD_ALL_ACCESS, NULL, NULL, NULL, OpenBusThread, NULL)))
    {
        (VOID)ObReferenceObjectByHandle(Handle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Bus.Thread, NULL);
        ZwClose(Handle);
        Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
        Bus.Waited = KeWaitForSingleObject(Bus.Thread, Executive, KernelMode, FALSE, &Timeout);
    }
    KeSetEvent(&Bus.Notified, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

START_TEST(KsBusNotifyStart)
{
    NTSTATUS Status;

    RtlZeroMemory(&Bus, sizeof(Bus));
    Bus.Opened = Bus.Waited = STATUS_UNSUCCESSFUL;
    KeInitializeEvent(&Bus.Notified, NotificationEvent, FALSE);
    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange, 0, (PVOID)&NotifyInterface, KmtDriverObject, BusNotified, NULL, &Bus.Entry);
    ok_eq_hex(Status, STATUS_SUCCESS);
}

START_TEST(KsBusNotifyEnd)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    if (Bus.Entry == NULL)
        return;
    Timeout.QuadPart = -10LL * 1000 * 1000 * 10;
    Status = KeWaitForSingleObject(&Bus.Notified, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    IoUnregisterPlugPlayNotificationEx(Bus.Entry);
    ok_eq_hex(Bus.Waited, STATUS_SUCCESS);
    if (Bus.Thread != NULL)
    {
        KeWaitForSingleObject(Bus.Thread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Bus.Thread);
    }
    ok_eq_hex(Bus.Opened, STATUS_OBJECT_NAME_NOT_FOUND);
    RtlZeroMemory(&Bus, sizeof(Bus));
}
