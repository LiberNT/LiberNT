/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     IoReportTargetDeviceChangeAsynchronous at PASSIVE_LEVEL and DISPATCH_LEVEL
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <kmt_test.h>

#define CUSTOM_DATA "KMTASYNC"
#define WAIT_SECONDS 10

static const GUID TestEvent = {0x3c8e51a2, 0x6d07, 0x4b9f, {0xa4, 0x1e, 0x92, 0x5b, 0x0c, 0x7d, 0xe6, 0x38}};

typedef struct _ASYNC_STATE
{
    PFILE_OBJECT FileObject;
    KEVENT Notified;
    KEVENT Completed;
    LONG Notifications;
    KIRQL NotifyIrql;
    BOOLEAN NotifyDataMatches;
    PFILE_OBJECT NotifyFileObject;
    USHORT NotifySize;
    LONG Completions;
    LONG NotificationsAtCompletion;
    KIRQL CompletionIrql;
    PVOID CompletionContext;
} ASYNC_STATE, *PASYNC_STATE;

typedef struct _ASYNC_NOTIFICATION
{
    union
    {
        TARGET_DEVICE_CUSTOM_NOTIFICATION Notification;
        UCHAR Buffer[FIELD_OFFSET(TARGET_DEVICE_CUSTOM_NOTIFICATION, CustomDataBuffer) + sizeof(CUSTOM_DATA) - 1];
    };
} ASYNC_NOTIFICATION, *PASYNC_NOTIFICATION;

static
NTSTATUS
NTAPI
TargetNotify(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PTARGET_DEVICE_CUSTOM_NOTIFICATION Notification = NotificationStructure;
    PASYNC_STATE State = Context;

    if (State == NULL || !IsEqualGUID(&Notification->Event, &TestEvent)) return STATUS_SUCCESS;

    State->NotifyIrql = KeGetCurrentIrql();
    State->NotifySize = Notification->Size;
    State->NotifyFileObject = Notification->FileObject;
    State->NotifyDataMatches = Notification->Size >= sizeof(ASYNC_NOTIFICATION) &&
                               RtlCompareMemory(Notification->CustomDataBuffer,
                                                CUSTOM_DATA,
                                                sizeof(CUSTOM_DATA) - 1) == sizeof(CUSTOM_DATA) - 1;
    InterlockedIncrement(&State->Notifications);
    KeSetEvent(&State->Notified, IO_NO_INCREMENT, FALSE);

    return STATUS_SUCCESS;
}

static
VOID
NTAPI
ChangeComplete(
    _Inout_opt_ PVOID Context)
{
    PASYNC_STATE State = Context;

    if (State == NULL) return;

    State->CompletionIrql = KeGetCurrentIrql();
    State->CompletionContext = Context;
    State->NotificationsAtCompletion = State->Notifications;
    InterlockedIncrement(&State->Completions);
    KeSetEvent(&State->Completed, IO_NO_INCREMENT, FALSE);
}

static
VOID
FillNotification(
    _Out_ PASYNC_NOTIFICATION Async)
{
    RtlZeroMemory(Async, sizeof(*Async));
    Async->Notification.Version = 1;
    Async->Notification.Size = sizeof(*Async);
    Async->Notification.Event = TestEvent;
    Async->Notification.NameBufferOffset = -1;
    RtlCopyMemory(Async->Notification.CustomDataBuffer, CUSTOM_DATA, sizeof(CUSTOM_DATA) - 1);
}

static
VOID
ResetState(
    _Inout_ PASYNC_STATE State)
{
    KeClearEvent(&State->Notified);
    KeClearEvent(&State->Completed);
    State->Notifications = 0;
    State->NotifyIrql = HIGH_LEVEL;
    State->NotifyDataMatches = FALSE;
    State->NotifyFileObject = NULL;
    State->NotifySize = 0;
    State->Completions = 0;
    State->NotificationsAtCompletion = -1;
    State->CompletionIrql = HIGH_LEVEL;
    State->CompletionContext = NULL;
}

static
NTSTATUS
WaitFor(
    _In_ PKEVENT Event)
{
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -(LONGLONG)WAIT_SECONDS * 10 * 1000 * 1000;
    return KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, &Timeout);
}

static
VOID
CheckDelivery(
    _In_ PASYNC_STATE State,
    _In_ BOOLEAN WithCallback)
{
    NTSTATUS Status;

    Status = WaitFor(&State->Notified);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(State->Notifications, 1L);
    ok_eq_uint(State->NotifyIrql, PASSIVE_LEVEL);
    ok_eq_uint(State->NotifySize, (USHORT)sizeof(ASYNC_NOTIFICATION));
    ok_eq_pointer(State->NotifyFileObject, State->FileObject);
    ok(State->NotifyDataMatches, "the registrant did not receive the reported data\n");

    if (!WithCallback)
    {
        ok_eq_long(State->Completions, 0L);
        return;
    }

    Status = WaitFor(&State->Completed);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(State->Completions, 1L);
    ok_eq_uint(State->CompletionIrql, PASSIVE_LEVEL);
    ok_eq_pointer(State->CompletionContext, State);
    ok_eq_long(State->NotificationsAtCompletion, 1L);
}

START_TEST(IoTargetChangeAsync)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\??\\C:");
    PASYNC_NOTIFICATION Async;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT Pdo;
    PVOID Entry = NULL;
    ASYNC_STATE State;
    NTSTATUS Status;
    KIRQL OldIrql;

    RtlZeroMemory(&State, sizeof(State));
    KeInitializeEvent(&State.Notified, NotificationEvent, FALSE);
    KeInitializeEvent(&State.Completed, NotificationEvent, FALSE);

    Async = ExAllocatePoolZero(NonPagedPool, sizeof(*Async), 'ATmK');
    ok(Async != NULL, "no memory for the notification\n");
    if (Async == NULL) return;

    Status = IoGetDeviceObjectPointer(&DeviceName, FILE_READ_ATTRIBUTES, &State.FileObject, &DeviceObject);
    ok(Status == STATUS_SUCCESS, "opening %wZ returned 0x%lx\n", &DeviceName, Status);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Async, 'ATmK');
        return;
    }

    Pdo = IoGetDeviceAttachmentBaseRef(State.FileObject->DeviceObject);

    Status = IoRegisterPlugPlayNotification(EventCategoryTargetDeviceChange,
                                            0,
                                            State.FileObject,
                                            KmtDriverObject,
                                            TargetNotify,
                                            &State,
                                            &Entry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) goto Cleanup;

    ResetState(&State);
    FillNotification(Async);
    Status = IoReportTargetDeviceChangeAsynchronous(Pdo, &Async->Notification, ChangeComplete, &State);
    ok_eq_hex(Status, STATUS_SUCCESS);
    RtlFillMemory(Async, sizeof(*Async), 0xA5);
    if (NT_SUCCESS(Status)) CheckDelivery(&State, TRUE);

    ResetState(&State);
    FillNotification(Async);
    KeRaiseIrql(APC_LEVEL, &OldIrql);
    Status = IoReportTargetDeviceChangeAsynchronous(Pdo, &Async->Notification, ChangeComplete, &State);
    RtlFillMemory(Async, sizeof(*Async), 0xA5);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) CheckDelivery(&State, TRUE);

    ResetState(&State);
    FillNotification(Async);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = IoReportTargetDeviceChangeAsynchronous(Pdo, &Async->Notification, ChangeComplete, &State);
    RtlFillMemory(Async, sizeof(*Async), 0xA5);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Status, STATUS_PENDING);
    if (NT_SUCCESS(Status)) CheckDelivery(&State, TRUE);

    ResetState(&State);
    FillNotification(Async);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = IoReportTargetDeviceChangeAsynchronous(Pdo, &Async->Notification, NULL, NULL);
    RtlFillMemory(Async, sizeof(*Async), 0xA5);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Status, STATUS_PENDING);
    if (NT_SUCCESS(Status)) CheckDelivery(&State, FALSE);

    Status = IoUnregisterPlugPlayNotificationEx(Entry);
    ok_eq_hex(Status, STATUS_SUCCESS);

Cleanup:
    ObDereferenceObject(Pdo);
    ObDereferenceObject(State.FileObject);
    ExFreePoolWithTag(Async, 'ATmK');
}
