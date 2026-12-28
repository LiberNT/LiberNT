/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that FsRtlNotifyVolumeEvent reaches the registrants of a CD-ROM volume
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <kmt_test.h>
#include <initguid.h>
#include <ioevent.h>

static const GUID SentinelEvent = {0x5d0b6f3e, 0x2a91, 0x4c47, {0x8e, 0x13, 0x6b, 0x42, 0xd9, 0x0f, 0x7a, 0xc1}};

typedef struct _VOLUME_NOTIFY_STATE
{
    KEVENT SentinelSeen;
    LONG Sequence;
    LONG MountSequence;
    LONG SentinelSequence;
    PFILE_OBJECT MountFileObject;
    GUID LockEvent;
    volatile LONG LockDelivered;
} VOLUME_NOTIFY_STATE, *PVOLUME_NOTIFY_STATE;

static
NTSTATUS
NTAPI
VolumeNotify(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PTARGET_DEVICE_CUSTOM_NOTIFICATION Notification = NotificationStructure;
    PVOLUME_NOTIFY_STATE State = Context;

    if (State == NULL)
        return STATUS_SUCCESS;
    if (IsEqualGUID(&Notification->Event, &GUID_IO_VOLUME_MOUNT) && !State->MountSequence)
    {
        State->MountSequence = InterlockedIncrement(&State->Sequence);
        State->MountFileObject = Notification->FileObject;
    }
    else if (IsEqualGUID(&Notification->Event, &GUID_IO_VOLUME_LOCK) ||
             IsEqualGUID(&Notification->Event, &GUID_IO_VOLUME_LOCK_FAILED) ||
             IsEqualGUID(&Notification->Event, &GUID_IO_VOLUME_UNLOCK))
    {
        State->LockEvent = Notification->Event;
        InterlockedExchange(&State->LockDelivered, 1);
    }
    else if (IsEqualGUID(&Notification->Event, &SentinelEvent))
    {
        State->SentinelSequence = InterlockedIncrement(&State->Sequence);
        KeSetEvent(&State->SentinelSeen, IO_NO_INCREMENT, FALSE);
    }
    return STATUS_SUCCESS;
}

static
PFILE_OBJECT
OpenCdRomVolume(VOID)
{
    WCHAR Name[] = L"\\??\\C:\\";
    UNICODE_STRING RootName;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    PFILE_OBJECT FileObject;
    HANDLE Handle;
    NTSTATUS Status;
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        Name[4] = Letter;
        RtlInitUnicodeString(&RootName, Name);
        InitializeObjectAttributes(&Attributes, &RootName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = ZwOpenFile(&Handle, FILE_LIST_DIRECTORY | SYNCHRONIZE, &Attributes, &Iosb,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
        if (!NT_SUCCESS(Status))
            continue;
        Status = ObReferenceObjectByHandle(Handle, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
        ZwClose(Handle);
        if (!NT_SUCCESS(Status))
            continue;
        if (FileObject->DeviceObject->DeviceType == FILE_DEVICE_CD_ROM && FileObject->Vpb != NULL)
            return FileObject;
        ObDereferenceObject(FileObject);
    }
    return NULL;
}

static
VOID
CheckDeliveredBeforeReturn(
    _Inout_ PVOLUME_NOTIFY_STATE State,
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG EventCode,
    _In_ const GUID *Event,
    _In_ PCSTR Name)
{
    NTSTATUS Status;
    LONG Delivered;

    RtlZeroMemory(&State->LockEvent, sizeof(State->LockEvent));
    InterlockedExchange(&State->LockDelivered, 0);
    Status = FsRtlNotifyVolumeEvent(FileObject, EventCode);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Delivered = InterlockedCompareExchange(&State->LockDelivered, 0, 0);
    ok(Delivered == 1, "%s was not delivered before FsRtlNotifyVolumeEvent returned\n", Name);
    ok(IsEqualGUID(&State->LockEvent, Event), "%s arrived as another event\n", Name);
}

START_TEST(FsRtlVolumeNotify)
{
    TARGET_DEVICE_CUSTOM_NOTIFICATION Sentinel;
    VOLUME_NOTIFY_STATE State;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT Pdo;
    PVOID Entry = NULL;
    NTSTATUS Status;

    FileObject = OpenCdRomVolume();
    if (FileObject == NULL)
    {
        skip(FALSE, "No CD-ROM drive with a mounted volume\n");
        return;
    }

    RtlZeroMemory(&State, sizeof(State));
    KeInitializeEvent(&State.SentinelSeen, NotificationEvent, FALSE);
    Pdo = IoGetDeviceAttachmentBaseRef(FileObject->DeviceObject);

    Status = IoRegisterPlugPlayNotification(EventCategoryTargetDeviceChange,
                                            0,
                                            FileObject,
                                            KmtDriverObject,
                                            VolumeNotify,
                                            &State,
                                            &Entry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = FsRtlNotifyVolumeEvent(FileObject, FSRTL_VOLUME_MOUNT);
        ok_eq_hex(Status, STATUS_SUCCESS);

        CheckDeliveredBeforeReturn(&State, FileObject, FSRTL_VOLUME_LOCK, &GUID_IO_VOLUME_LOCK, "GUID_IO_VOLUME_LOCK");
        CheckDeliveredBeforeReturn(&State, FileObject, FSRTL_VOLUME_LOCK_FAILED, &GUID_IO_VOLUME_LOCK_FAILED, "GUID_IO_VOLUME_LOCK_FAILED");
        CheckDeliveredBeforeReturn(&State, FileObject, FSRTL_VOLUME_LOCK, &GUID_IO_VOLUME_LOCK, "GUID_IO_VOLUME_LOCK");
        CheckDeliveredBeforeReturn(&State, FileObject, FSRTL_VOLUME_UNLOCK, &GUID_IO_VOLUME_UNLOCK, "GUID_IO_VOLUME_UNLOCK");

        RtlZeroMemory(&Sentinel, sizeof(Sentinel));
        Sentinel.Version = 1;
        Sentinel.Size = sizeof(Sentinel);
        Sentinel.Event = SentinelEvent;
        Sentinel.NameBufferOffset = -1;
        Status = IoReportTargetDeviceChangeAsynchronous(Pdo, &Sentinel, NULL, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            KeWaitForSingleObject(&State.SentinelSeen, Executive, KernelMode, FALSE, NULL);

        ok(State.MountSequence != 0, "GUID_IO_VOLUME_MOUNT never reached the volume's registrant\n");
        ok(State.MountSequence < State.SentinelSequence, "The mount event came after the event reported later (%ld, %ld)\n",
           State.MountSequence, State.SentinelSequence);
        ok_eq_pointer(State.MountFileObject, FileObject);

        Status = IoUnregisterPlugPlayNotificationEx(Entry);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }

    ObDereferenceObject(Pdo);
    ObDereferenceObject(FileObject);
}
