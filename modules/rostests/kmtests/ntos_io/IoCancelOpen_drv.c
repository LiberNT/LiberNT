/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test driver: a device that keeps opens waiting until they are released or cancelled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoCancelOpen.h"

#define TAG_CANCEL_OPEN 'OCmK'

static KMT_MESSAGE_HANDLER TestMessageHandler;
static KMT_IRP_HANDLER TestCreate;
static KMT_IRP_HANDLER TestQueryInformation;
static KMT_IRP_HANDLER TestCleanupClose;
static KMT_IRP_HANDLER TestQueryPath;
static DRIVER_CANCEL TestCancel;

static PDEVICE_OBJECT HolderDevice;
static KSPIN_LOCK HeldLock;
static LIST_ENTRY HeldList;
static KSEMAPHORE HeldSemaphore;
static CANCEL_OPEN_STATE State;
static HANDLE ExitThreadId;
static PDEVICE_OBJECT ProviderDevice;
static HANDLE ProviderHandle;
static PDEVICE_OBJECT LaterDevice;
static HANDLE LaterHandle;
static KEVENT ProviderRelease;
static BOOLEAN NotifyRegistered;

static
BOOLEAN
NameIs(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return RtlEqualUnicodeString(&FileObject->FileName, &String, TRUE);
}

static
NTSTATUS
Redirect(
    _In_ PFILE_OBJECT FileObject,
    _In_ PCWSTR Target)
{
    ULONG Size = (ULONG)(wcslen(Target) + 1) * sizeof(WCHAR);
    PWSTR Buffer;

    Buffer = ExAllocatePoolWithTag(PagedPool, Size, TAG_CANCEL_OPEN);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Buffer, Target, Size);
    ExFreePool(FileObject->FileName.Buffer);
    FileObject->FileName.Buffer = Buffer;
    FileObject->FileName.Length = (USHORT)(Size - sizeof(UNICODE_NULL));
    FileObject->FileName.MaximumLength = (USHORT)Size;
    return STATUS_REPARSE;
}

static
VOID
Complete(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;

    if (Status == STATUS_SUCCESS && FileObject != NULL && NameIs(FileObject, L"\\DeafRedirect"))
        Status = Redirect(FileObject, CANCEL_OPEN_DEVICE L"\\Open");

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) && Status != STATUS_REPARSE ? FILE_OPENED : 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
NTAPI
TestCancel(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    BOOLEAN Succeed = FileObject != NULL && NameIs(FileObject, L"\\Succeed");
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&HeldLock, &OldIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    State.Held--;
    State.CancelCalls++;
    KeReleaseSpinLock(&HeldLock, OldIrql);

    Complete(Irp, Succeed ? STATUS_SUCCESS : STATUS_CANCELLED);
}

static
NTSTATUS
Hold(
    _In_ PIRP Irp,
    _In_ BOOLEAN Cancellable)
{
    BOOLEAN Cancelled = FALSE;
    KIRQL OldIrql;

    IoMarkIrpPending(Irp);
    Irp->Tail.Overlay.DriverContext[0] = (PVOID)(ULONG_PTR)Cancellable;

    KeAcquireSpinLock(&HeldLock, &OldIrql);
    if (Cancellable)
    {
        IoSetCancelRoutine(Irp, TestCancel);
        Cancelled = Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL;
    }
    if (!Cancelled)
    {
        InsertTailList(&HeldList, &Irp->Tail.Overlay.ListEntry);
        State.Held++;
    }
    KeReleaseSpinLock(&HeldLock, OldIrql);

    if (Cancelled)
        Complete(Irp, STATUS_CANCELLED);
    KeReleaseSemaphore(&HeldSemaphore, IO_NO_INCREMENT, 1, FALSE);
    return STATUS_PENDING;
}

static
ULONG
Release(
    _In_ NTSTATUS Status)
{
    LIST_ENTRY Released;
    PLIST_ENTRY Entry, Next;
    ULONG Count = 0;
    KIRQL OldIrql;
    PIRP Irp;

    InitializeListHead(&Released);

    KeAcquireSpinLock(&HeldLock, &OldIrql);
    for (Entry = HeldList.Flink; Entry != &HeldList; Entry = Next)
    {
        Next = Entry->Flink;
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        if (Irp->Tail.Overlay.DriverContext[0] != NULL && IoSetCancelRoutine(Irp, NULL) == NULL)
            continue;
        RemoveEntryList(Entry);
        InsertTailList(&Released, Entry);
        State.Held--;
        Count++;
    }
    KeReleaseSpinLock(&HeldLock, OldIrql);
    KeSetEvent(&ProviderRelease, IO_NO_INCREMENT, FALSE);

    while (!IsListEmpty(&Released))
    {
        Entry = RemoveHeadList(&Released);
        Complete(CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry), Status);
    }
    return Count;
}

static
NTSTATUS
TestCreate(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    PFILE_OBJECT FileObject = IoStackLocation->FileObject;
    NTSTATUS Status = STATUS_SUCCESS;

    UNREFERENCED_PARAMETER(DeviceObject);

    InterlockedIncrement((PLONG)&State.Creates);

    if (NameIs(FileObject, L"\\Wait") || NameIs(FileObject, L"\\Succeed"))
        return Hold(Irp, TRUE);
    if (NameIs(FileObject, L"\\Deaf") || NameIs(FileObject, L"\\DeafRedirect"))
        return Hold(Irp, FALSE);

    if (NameIs(FileObject, L"\\Redirect"))
        Status = Redirect(FileObject, CANCEL_OPEN_DEVICE L"\\Wait");

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Status == STATUS_REPARSE ? IO_REPARSE : FILE_OPENED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
TestQueryInformation(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(IoStackLocation);

    return Hold(Irp, TRUE);
}

static
NTSTATUS
TestCleanupClose(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    InterlockedIncrement((PLONG)(IoStackLocation->MajorFunction == IRP_MJ_CLEANUP ? &State.Cleanups : &State.Closes));

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* \\kmtcancelopen\pend leaves the query pending, \\kmtcancelopen\block waits in the caller's thread,
 * \\kmtcancelopen\later leaves only the query of the provider that is asked last pending */
static
NTSTATUS
TestQueryPath(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    UNICODE_STRING Pend = RTL_CONSTANT_STRING(L"\\kmtcancelopen\\pend\\");
    UNICODE_STRING Block = RTL_CONSTANT_STRING(L"\\kmtcancelopen\\block\\");
    UNICODE_STRING Later = RTL_CONSTANT_STRING(L"\\kmtcancelopen\\later\\");
    UNICODE_STRING Server = RTL_CONSTANT_STRING(L"\\kmtcancelopen\\");
    PQUERY_PATH_REQUEST_EX Request = IoStackLocation->Parameters.DeviceIoControl.Type3InputBuffer;
    NTSTATUS Status = STATUS_BAD_NETWORK_PATH;
    KIRQL OldIrql;

    if (IoStackLocation->Parameters.DeviceIoControl.IoControlCode != IOCTL_REDIR_QUERY_PATH_EX)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else if (DeviceObject == LaterDevice)
    {
        if (RtlPrefixUnicodeString(&Server, &Request->PathName, TRUE))
            InterlockedIncrement((PLONG)&State.LaterQueries);
        if (RtlPrefixUnicodeString(&Later, &Request->PathName, TRUE))
            return Hold(Irp, TRUE);
    }
    else if (RtlPrefixUnicodeString(&Pend, &Request->PathName, TRUE))
    {
        return Hold(Irp, TRUE);
    }
    else if (RtlPrefixUnicodeString(&Block, &Request->PathName, TRUE))
    {
        KeAcquireSpinLock(&HeldLock, &OldIrql);
        State.Held++;
        KeReleaseSpinLock(&HeldLock, OldIrql);
        KeReleaseSemaphore(&HeldSemaphore, IO_NO_INCREMENT, 1, FALSE);

        Status = FsRtlCancellableWaitForSingleObject(&ProviderRelease, NULL, Irp);

        KeAcquireSpinLock(&HeldLock, &OldIrql);
        State.Held--;
        if (Status != STATUS_SUCCESS)
            State.CancelCalls++;
        KeReleaseSpinLock(&HeldLock, OldIrql);
        if (Status == STATUS_SUCCESS)
            Status = STATUS_BAD_NETWORK_PATH;
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
VOID
NTAPI
OpenOnExit(
    _In_ HANDLE ProcessId,
    _In_ HANDLE ThreadId,
    _In_ BOOLEAN Create)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(CANCEL_OPEN_DEVICE L"\\Wait");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(ProcessId);

    if (Create || ThreadId != ExitThreadId)
        return;
    ExitThreadId = NULL;

    ZwAlertThread(ZwCurrentThread());
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Handle, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (NT_SUCCESS(Status))
        ZwClose(Handle);
    State.ExitOpenStatus = Status;
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    CANCEL_OPEN_STATE Snapshot;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    switch (ControlCode)
    {
        case IOCTL_CANCEL_OPEN_RESET:
            ok_eq_ulong(State.Held, 0UL);
            RtlZeroMemory(&State, sizeof(State));
            KeInitializeSemaphore(&HeldSemaphore, 0, MAXLONG);
            KeClearEvent(&ProviderRelease);
            return STATUS_SUCCESS;

        case IOCTL_CANCEL_OPEN_WAIT_HELD:
            return KeWaitForSingleObject(&HeldSemaphore, Executive, KernelMode, FALSE, NULL);

        case IOCTL_CANCEL_OPEN_RELEASE:
            if (Buffer == NULL || InLength < sizeof(ULONG) || *OutLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            *(PULONG)Buffer = Release(*(NTSTATUS *)Buffer);
            *OutLength = sizeof(ULONG);
            return STATUS_SUCCESS;

        case IOCTL_CANCEL_OPEN_QUERY:
            if (Buffer == NULL || *OutLength < sizeof(State))
                return STATUS_BUFFER_TOO_SMALL;
            KeAcquireSpinLock(&HeldLock, &OldIrql);
            Snapshot = State;
            Snapshot.HeldMarkedCancelled = 0;
            for (Entry = HeldList.Flink; Entry != &HeldList; Entry = Entry->Flink)
            {
                if (CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry)->Cancel)
                    Snapshot.HeldMarkedCancelled++;
            }
            KeReleaseSpinLock(&HeldLock, OldIrql);
            *(PCANCEL_OPEN_STATE)Buffer = Snapshot;
            *OutLength = sizeof(State);
            return STATUS_SUCCESS;

        case IOCTL_CANCEL_OPEN_ALERT:
            if (Buffer == NULL || InLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            return ZwAlertThread(ULongToHandle(*(PULONG)Buffer));

        case IOCTL_CANCEL_OPEN_ON_EXIT:
            if (Buffer == NULL || InLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            ExitThreadId = ULongToHandle(*(PULONG)Buffer);
            return STATUS_SUCCESS;

        case IOCTL_CANCEL_OPEN_TEAR_DOWN:
            ok_eq_ulong(State.Held, 0UL);
            ok_eq_long(HolderDevice->ReferenceCount, 0L);
            if (NotifyRegistered)
                PsRemoveCreateThreadNotifyRoutine(OpenOnExit);
            NotifyRegistered = FALSE;
            FsRtlDeregisterUncProvider(LaterHandle);
            ok_eq_long(LaterDevice->ReferenceCount, 0L);
            IoDeleteDevice(LaterDevice);
            LaterDevice = NULL;
            FsRtlDeregisterUncProvider(ProviderHandle);
            ok_eq_long(ProviderDevice->ReferenceCount, 0L);
            IoDeleteDevice(ProviderDevice);
            ProviderDevice = NULL;
            IoDeleteDevice(HolderDevice);
            HolderDevice = NULL;
            return STATUS_SUCCESS;

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(CANCEL_OPEN_DEVICE);
    UNICODE_STRING ProviderName = RTL_CONSTANT_STRING(L"\\Device\\KmtCancelOpenProvider");
    UNICODE_STRING LaterName = RTL_CONSTANT_STRING(L"\\Device\\KmtCancelOpenLater");
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"IoCancelOpen";

    KeInitializeSpinLock(&HeldLock);
    InitializeListHead(&HeldList);
    KeInitializeSemaphore(&HeldSemaphore, 0, MAXLONG);
    KeInitializeEvent(&ProviderRelease, NotificationEvent, FALSE);

    Status = PsSetCreateThreadNotifyRoutine(OpenOnExit);
    if (!NT_SUCCESS(Status))
        return Status;
    NotifyRegistered = TRUE;

    Status = IoCreateDevice(DriverObject, 0, &Name, FILE_DEVICE_UNKNOWN, 0, FALSE, &HolderDevice);
    if (NT_SUCCESS(Status))
    {
        Status = IoCreateDevice(DriverObject, 0, NULL, FILE_DEVICE_NETWORK_FILE_SYSTEM, FILE_REMOTE_DEVICE, FALSE,
                                &ProviderDevice);
        if (NT_SUCCESS(Status))
        {
            Status = IoCreateDevice(DriverObject, 0, NULL, FILE_DEVICE_NETWORK_FILE_SYSTEM, FILE_REMOTE_DEVICE, FALSE,
                                    &LaterDevice);
            if (!NT_SUCCESS(Status))
                IoDeleteDevice(ProviderDevice);
        }
        if (!NT_SUCCESS(Status))
            IoDeleteDevice(HolderDevice);
    }
    if (!NT_SUCCESS(Status))
    {
        PsRemoveCreateThreadNotifyRoutine(OpenOnExit);
        return Status;
    }

    KmtRegisterIrpHandler(IRP_MJ_CREATE, HolderDevice, TestCreate);
    KmtRegisterIrpHandler(IRP_MJ_QUERY_INFORMATION, HolderDevice, TestQueryInformation);
    KmtRegisterIrpHandler(IRP_MJ_CLEANUP, HolderDevice, TestCleanupClose);
    KmtRegisterIrpHandler(IRP_MJ_CLOSE, HolderDevice, TestCleanupClose);
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, ProviderDevice, TestQueryPath);
    KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, LaterDevice, TestQueryPath);
    HolderDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    ProviderDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    LaterDevice->Flags &= ~DO_DEVICE_INITIALIZING;

    Status = FsRtlRegisterUncProviderEx(&ProviderHandle, &ProviderName, ProviderDevice, 0);
    if (NT_SUCCESS(Status))
    {
        Status = FsRtlRegisterUncProviderEx(&LaterHandle, &LaterName, LaterDevice, 0);
        if (!NT_SUCCESS(Status))
            FsRtlDeregisterUncProvider(ProviderHandle);
    }
    if (!NT_SUCCESS(Status))
    {
        PsRemoveCreateThreadNotifyRoutine(OpenOnExit);
        IoDeleteDevice(LaterDevice);
        IoDeleteDevice(ProviderDevice);
        IoDeleteDevice(HolderDevice);
    }
    return Status;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
}
