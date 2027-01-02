/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Telling whoever watches a directory what happened inside it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

#define FSRTL_NOTIFY_TAG 'NRsF'

#define FSRTL_NOTIFY_INLINE_WATCHERS 16

#define WATCH_TREE         0x01
#define NOTIFY_IMMEDIATELY 0x02
#define CLEANUP_IN_PROCESS 0x04
#define WATCH_ROOT         0x10
#define DELETE_IN_PROCESS  0x20

/* What a PNOTIFY_SYNC points at: a fast mutex its owner can take again */
typedef struct _FSRTL_NOTIFY_LOCK
{
    PKTHREAD Owner;
    ULONG Depth;
    FAST_MUTEX Mutex;
} FSRTL_NOTIFY_LOCK, *PFSRTL_NOTIFY_LOCK;

/* One directory, or whole volume, somebody watches through one open handle */
typedef struct _FSRTL_WATCH
{
    LIST_ENTRY NotifyList;
    PFSRTL_NOTIFY_LOCK NotifySync;
    ULONG ReferenceCount;

    /* What is watched, for whom, and what counts as a change */
    PVOID FsContext;
    PSTRING FullDirectoryName;
    UCHAR CharacterSize;
    USHORT Flags;
    ULONG CompletionFilter;
    PCHECK_FOR_TRAVERSE_ACCESS TraverseCallback;
    PSECURITY_SUBJECT_CONTEXT SubjectContext;
    PFILTER_REPORT_CHANGE FilterCallback;
    PVOID FilterContext;

    /* The requests that wait for the next change */
    LIST_ENTRY NotifyIrps;

    /* Changes kept while no request waits. The pool of AllocatedBuffer is charged to OwningProcess. */
    PEPROCESS OwningProcess;
    PVOID AllocatedBuffer;
    PVOID Buffer;
    ULONG BufferLength;
    ULONG ThisBufferLength;
    ULONG DataLength;
    ULONG LastEntry;
} FSRTL_WATCH, *PFSRTL_WATCH;

typedef struct _NOTIFY_NAME
{
    ULONG Length;
    PCHAR Buffer;
} NOTIFY_NAME, *PNOTIFY_NAME;

/* PRIVATE FUNCTIONS **********************************************************/

static
PFSRTL_NOTIFY_LOCK
FsRtlpSyncOf(
    _In_ PNOTIFY_SYNC NotifySync)
{
    return (PFSRTL_NOTIFY_LOCK)NotifySync;
}

static
VOID
FsRtlNotifyAcquireFastMutex(
    _In_ PFSRTL_NOTIFY_LOCK Sync)
{
    if (Sync->Owner == KeGetCurrentThread())
    {
        Sync->Depth++;
        return;
    }

    ExAcquireFastMutex(&Sync->Mutex);
    Sync->Owner = KeGetCurrentThread();
    Sync->Depth = 1;
}

static
VOID
FsRtlNotifyReleaseFastMutex(
    _In_ PFSRTL_NOTIFY_LOCK Sync)
{
    if (--Sync->Depth != 0) return;

    Sync->Owner = NULL;
    ExReleaseFastMutex(&Sync->Mutex);
}

static
PVOID
FsRtlpIrpBuffer(
    _In_ PIRP Irp,
    _Out_ PULONG Length)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    *Length = Stack->Parameters.NotifyDirectory.Length;

    if (Irp->AssociatedIrp.SystemBuffer != NULL)
    {
        return Irp->AssociatedIrp.SystemBuffer;
    }

    if (Irp->MdlAddress != NULL)
    {
        return MmGetSystemAddressForMdlSafe(Irp->MdlAddress,
                                            NormalPagePriority);
    }

    *Length = 0;

    return NULL;
}

static
PFSRTL_WATCH
FsRtlpFindNotify(
    _In_ PLIST_ENTRY NotifyList,
    _In_ PVOID FsContext)
{
    PLIST_ENTRY Entry;

    for (Entry = NotifyList->Flink;
         Entry != NotifyList;
         Entry = Entry->Flink)
    {
        PFSRTL_WATCH Notify = CONTAINING_RECORD(Entry,
                                                  FSRTL_WATCH,
                                                  NotifyList);

        if (Notify->FsContext == FsContext) return Notify;
    }

    return NULL;
}

static
VOID
FsRtlNotifyCompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;

    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
}

static
VOID
FsRtlNotifyCompleteIrpList(
    _Inout_ PLIST_ENTRY Collected,
    _In_ NTSTATUS Status)
{
    while (!IsListEmpty(Collected))
    {
        PIRP Irp = CONTAINING_RECORD(RemoveHeadList(Collected),
                                     IRP,
                                     Tail.Overlay.ListEntry);

        FsRtlNotifyCompleteIrp(Irp, Status, 0);
    }
}

static
VOID
FsRtlpQueueCompletion(
    _Inout_ PLIST_ENTRY Collected,
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;

    InsertTailList(Collected, &Irp->Tail.Overlay.ListEntry);
}

static
VOID
FsRtlpCompleteQueued(
    _Inout_ PLIST_ENTRY Collected)
{
    while (!IsListEmpty(Collected))
    {
        PIRP Irp = CONTAINING_RECORD(RemoveHeadList(Collected),
                                     IRP,
                                     Tail.Overlay.ListEntry);

        IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    }
}

static
VOID
FsRtlpReferenceNotify(
    _Inout_ PFSRTL_WATCH Notify)
{
    ASSERT(Notify->NotifySync->Owner == KeGetCurrentThread());
    ASSERT(Notify->ReferenceCount != 0);
    ASSERT(Notify->ReferenceCount != MAXULONG);

    Notify->ReferenceCount++;
}

static
VOID
FsRtlpFreeNotifyBuffer(
    _Inout_ PFSRTL_WATCH Notify)
{
    if (Notify->AllocatedBuffer != NULL)
    {
        ExFreePoolWithTag(Notify->AllocatedBuffer, FSRTL_NOTIFY_TAG);
        Notify->AllocatedBuffer = NULL;
    }

    Notify->Buffer = NULL;
    Notify->ThisBufferLength = 0;
    Notify->DataLength = 0;
    Notify->LastEntry = 0;
}

static
VOID
FsRtlpFreeNotify(
    _Inout_ PFSRTL_WATCH Notify)
{
    FsRtlpFreeNotifyBuffer(Notify);

    if (Notify->SubjectContext != NULL)
    {
        SeReleaseSubjectContext(Notify->SubjectContext);
        ExFreePool(Notify->SubjectContext);
        Notify->SubjectContext = NULL;
    }

    if (Notify->FullDirectoryName != NULL)
    {
        ExFreePoolWithTag(Notify->FullDirectoryName, FSRTL_NOTIFY_TAG);
        Notify->FullDirectoryName = NULL;
    }

    ExFreePoolWithTag(Notify, FSRTL_NOTIFY_TAG);
}

static
BOOLEAN
FsRtlpDereferenceNotify(
    _Inout_ PFSRTL_WATCH Notify)
{
    ASSERT(Notify->NotifySync->Owner == KeGetCurrentThread());
    ASSERT(Notify->ReferenceCount != 0);

    if (Notify->ReferenceCount > 1)
    {
        Notify->ReferenceCount--;
        return FALSE;
    }

    Notify->ReferenceCount = 0;

    return TRUE;
}

static
BOOLEAN
FsRtlpRemoveNotifyIrp(
    _Inout_ PFSRTL_WATCH Notify,
    _In_ PIRP Irp)
{
    BOOLEAN LastReference;

    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);

    if (IoSetCancelRoutine(Irp, NULL) == NULL)
    {
        ASSERT(Irp->Cancel);
        InitializeListHead(&Irp->Tail.Overlay.ListEntry);
        return FALSE;
    }

    LastReference = FsRtlpDereferenceNotify(Notify);
    ASSERT(!LastReference);
    (VOID)LastReference;

    return TRUE;
}

static
VOID
NTAPI
FsRtlCancelNotify(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFSRTL_WATCH Notify = (PFSRTL_WATCH)
        Irp->Tail.Overlay.DriverContext[0];
    PFSRTL_NOTIFY_LOCK Sync;
    BOOLEAN LastReference;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    ASSERT(Notify != NULL);

    if (Notify == NULL)
    {
        FsRtlNotifyCompleteIrp(Irp, STATUS_CANCELLED, 0);
        return;
    }

    Sync = Notify->NotifySync;

    FsRtlNotifyAcquireFastMutex(Sync);

    if (Irp->Tail.Overlay.ListEntry.Flink != &Irp->Tail.Overlay.ListEntry)
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    }
    else
    {
        ASSERT(Irp->Tail.Overlay.ListEntry.Blink == &Irp->Tail.Overlay.ListEntry);
    }

    LastReference = FsRtlpDereferenceNotify(Notify);

    FsRtlNotifyReleaseFastMutex(Sync);

    FsRtlNotifyCompleteIrp(Irp, STATUS_CANCELLED, 0);

    if (LastReference) FsRtlpFreeNotify(Notify);
}

static
BOOLEAN
FsRtlNotifySetCancelRoutine(
    _In_ PIRP Irp,
    _In_ PFSRTL_WATCH Notify)
{
    BOOLEAN LastReference;

    IoMarkIrpPending(Irp);
    Irp->Tail.Overlay.DriverContext[0] = Notify;
    FsRtlpReferenceNotify(Notify);
    InsertTailList(&Notify->NotifyIrps, &Irp->Tail.Overlay.ListEntry);
    IoSetCancelRoutine(Irp, FsRtlCancelNotify);

    if (Irp->Cancel && (IoSetCancelRoutine(Irp, NULL) != NULL))
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        LastReference = FsRtlpDereferenceNotify(Notify);
        ASSERT(!LastReference);
        (VOID)LastReference;
        return FALSE;
    }

    return TRUE;
}

static
PSTRING
FsRtlpCopyName(
    _In_ PSTRING Name)
{
    PSTRING Copy = ExAllocatePoolWithTag(PagedPool,
                                         sizeof(STRING) + Name->Length,
                                         FSRTL_NOTIFY_TAG);

    if (Copy == NULL) return NULL;

    Copy->Length = Name->Length;
    Copy->MaximumLength = Name->Length;
    Copy->Buffer = (PCHAR)(Copy + 1);

    if (Name->Length != 0)
    {
        RtlCopyMemory(Copy->Buffer, Name->Buffer, Name->Length);
    }

    return Copy;
}

static
BOOLEAN
FsRtlNotifyUpdateBuffer(
    _In_ PVOID Buffer,
    _In_ ULONG BufferLength,
    _Inout_ PULONG DataLength,
    _Inout_ PULONG LastEntry,
    _In_ ULONG Action,
    _In_reads_bytes_(NameBytes) PVOID Name,
    _In_ ULONG NameBytes,
    _In_reads_bytes_opt_(StreamBytes) PVOID StreamName,
    _In_ ULONG StreamBytes)
{
    PFILE_NOTIFY_INFORMATION Information;
    ULONG Separator = (StreamBytes != 0) ? sizeof(WCHAR) : 0;
    ULONG TotalName = NameBytes + Separator + StreamBytes;
    ULONG Size = FIELD_OFFSET(FILE_NOTIFY_INFORMATION, FileName) + TotalName;
    ULONG Offset = (*DataLength != 0) ? ALIGN_UP_BY(*DataLength, sizeof(ULONG)) : 0;
    PUCHAR Target;

    if (Offset + Size > BufferLength) return FALSE;

    if (*DataLength != 0)
    {
        Information = (PFILE_NOTIFY_INFORMATION)((PUCHAR)Buffer + *LastEntry);
        Information->NextEntryOffset = Offset - *LastEntry;
    }

    *LastEntry = Offset;

    Information = (PFILE_NOTIFY_INFORMATION)((PUCHAR)Buffer + Offset);
    Information->NextEntryOffset = 0;
    Information->Action = Action;
    Information->FileNameLength = TotalName;

    Target = (PUCHAR)Information->FileName;
    RtlCopyMemory(Target, Name, NameBytes);
    Target += NameBytes;

    if (Separator != 0)
    {
        *(PWCHAR)Target = L':';
        Target += sizeof(WCHAR);
        RtlCopyMemory(Target, StreamName, StreamBytes);
    }

    *DataLength = Offset + Size;

    return TRUE;
}

/*
 * Builds the name a watcher should be told about when the file system hands
 * over the parent path with its short names already expanded: the long parent
 * path, a separator, and the name of whatever changed.
 */
static
VOID
FsRtlpJoinNormalizedName(
    _In_ PSTRING ParentName,
    _In_ PSTRING FullTargetName,
    _In_ USHORT TargetNameOffset,
    _Out_ PNOTIFY_NAME Joined)
{
    USHORT TailLength;
    ULONG Length;
    PCHAR Buffer;

    Joined->Buffer = NULL;
    Joined->Length = 0;

    if (FullTargetName->Length < TargetNameOffset) return;

    TailLength = (USHORT)(FullTargetName->Length - TargetNameOffset);
    if (TailLength == 0) return;

    Length = ParentName->Length + sizeof(WCHAR) + TailLength;

    Buffer = ExAllocatePoolWithTag(PagedPool, Length, FSRTL_NOTIFY_TAG);
    if (Buffer == NULL) return;

    RtlCopyMemory(Buffer, ParentName->Buffer, ParentName->Length);
    *(PWCHAR)&Buffer[ParentName->Length] = L'\\';
    RtlCopyMemory(&Buffer[ParentName->Length + sizeof(WCHAR)],
                  &FullTargetName->Buffer[TargetNameOffset],
                  TailLength);

    Joined->Buffer = Buffer;
    Joined->Length = Length;
}

static
BOOLEAN
FsRtlpSameName(
    _In_reads_bytes_(Bytes) PCHAR Left,
    _In_reads_bytes_(Bytes) PCHAR Right,
    _In_ ULONG Bytes)
{
    PCWCH One = (PCWCH)Left;
    PCWCH Two = (PCWCH)Right;
    ULONG Count = Bytes / sizeof(WCHAR);
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (RtlUpcaseUnicodeChar(One[i]) != RtlUpcaseUnicodeChar(Two[i]))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static
BOOLEAN
FsRtlpNameIsUnder(
    _In_ PSTRING Directory,
    _In_ PNOTIFY_NAME Target,
    _In_ ULONG TargetNameOffset,
    _In_ BOOLEAN WatchTree,
    _Out_ PULONG RelativeOffset)
{
    ULONG ParentLength;

    if (Target->Length < TargetNameOffset) return FALSE;

    ParentLength = TargetNameOffset;

    if ((ParentLength > sizeof(WCHAR)) &&
        (*(PWCHAR)&Target->Buffer[ParentLength - sizeof(WCHAR)] == L'\\'))
    {
        ParentLength -= sizeof(WCHAR);
    }

    if (Directory->Length > ParentLength) return FALSE;

    if (!FsRtlpSameName(Directory->Buffer, Target->Buffer, Directory->Length))
    {
        return FALSE;
    }

    if (Directory->Length == ParentLength)
    {
        *RelativeOffset = TargetNameOffset;
        return TRUE;
    }

    if (!WatchTree) return FALSE;

    /* The root already ends in the separator, so what is under it starts right after its name */
    if ((Directory->Length >= sizeof(WCHAR)) &&
        (*(PWCHAR)&Directory->Buffer[Directory->Length - sizeof(WCHAR)] == L'\\'))
    {
        *RelativeOffset = Directory->Length;
        return TRUE;
    }

    if (*(PWCHAR)&Target->Buffer[Directory->Length] != L'\\') return FALSE;

    *RelativeOffset = Directory->Length + sizeof(WCHAR);

    return TRUE;
}

static
VOID
FsRtlpCompleteWithBuffered(
    _Inout_ PFSRTL_WATCH Notify,
    _Inout_ PLIST_ENTRY Completed)
{
    PIRP Irp;
    ULONG Length = 0;
    PVOID Buffer;

    while (!IsListEmpty(&Notify->NotifyIrps))
    {
        Irp = CONTAINING_RECORD(Notify->NotifyIrps.Flink,
                                IRP,
                                Tail.Overlay.ListEntry);
        if (!FsRtlpRemoveNotifyIrp(Notify, Irp)) continue;

        Buffer = FsRtlpIrpBuffer(Irp, &Length);

        if (!FlagOn(Notify->Flags, NOTIFY_IMMEDIATELY) &&
            (Buffer != NULL) &&
            (Length >= Notify->DataLength))
        {
            RtlCopyMemory(Buffer, Notify->Buffer, Notify->DataLength);
            FsRtlpQueueCompletion(Completed, Irp, STATUS_SUCCESS, Notify->DataLength);
        }
        else
        {
            FsRtlpQueueCompletion(Completed, Irp, STATUS_NOTIFY_ENUM_DIR, 0);
        }

        ClearFlag(Notify->Flags, NOTIFY_IMMEDIATELY);
        FsRtlpFreeNotifyBuffer(Notify);
        return;
    }
}

static
VOID
FsRtlpReportToNotify(
    _Inout_ PFSRTL_WATCH Notify,
    _In_ PNOTIFY_NAME FullTargetName,
    _In_ ULONG RelativeOffset,
    _In_opt_ PSTRING StreamName,
    _In_ ULONG Action,
    _Inout_ PLIST_ENTRY Completed)
{
    PVOID Name = &FullTargetName->Buffer[RelativeOffset];
    ULONG NameBytes = FullTargetName->Length - RelativeOffset;
    PVOID Stream = NULL;
    ULONG StreamBytes = 0;
    BOOLEAN Held;

    if (StreamName != NULL)
    {
        Stream = StreamName->Buffer;
        StreamBytes = StreamName->Length;
    }

    /* The old name of a rename waits for its new name, so a watcher is told about both at once */
    Held = (Action == FILE_ACTION_RENAMED_OLD_NAME);

    while (!IsListEmpty(&Notify->NotifyIrps) &&
           !Held &&
           (Notify->DataLength == 0) &&
           !FlagOn(Notify->Flags, NOTIFY_IMMEDIATELY))
    {
        PIRP Irp = CONTAINING_RECORD(Notify->NotifyIrps.Flink,
                                     IRP,
                                     Tail.Overlay.ListEntry);
        ULONG Length = 0;
        PVOID Buffer;
        ULONG DataLength = 0;
        ULONG LastEntry = 0;

        if (!FsRtlpRemoveNotifyIrp(Notify, Irp)) continue;

        Buffer = FsRtlpIrpBuffer(Irp, &Length);

        if ((Buffer != NULL) &&
            (Notify->BufferLength != 0) &&
            FsRtlNotifyUpdateBuffer(Buffer,
                                    Length,
                                    &DataLength,
                                    &LastEntry,
                                    Action,
                                    Name,
                                    NameBytes,
                                    Stream,
                                    StreamBytes))
        {
            FsRtlpQueueCompletion(Completed, Irp, STATUS_SUCCESS, DataLength);
        }
        else
        {
            FsRtlpQueueCompletion(Completed,
                                  Irp,
                                  STATUS_NOTIFY_ENUM_DIR,
                                  0);
        }

        return;
    }

    if (!FlagOn(Notify->Flags, NOTIFY_IMMEDIATELY))
    {
        if ((Notify->Buffer == NULL) && (Notify->BufferLength != 0))
        {
            Notify->AllocatedBuffer = ExAllocatePoolWithTag(PagedPool,
                                                            Notify->BufferLength,
                                                            FSRTL_NOTIFY_TAG);

            if (Notify->AllocatedBuffer != NULL)
            {
                Notify->Buffer = Notify->AllocatedBuffer;
                Notify->ThisBufferLength = Notify->BufferLength;
                Notify->DataLength = 0;
                Notify->LastEntry = 0;
            }
        }

        if ((Notify->Buffer == NULL) ||
            !FsRtlNotifyUpdateBuffer(Notify->Buffer,
                                     Notify->ThisBufferLength,
                                     &Notify->DataLength,
                                     &Notify->LastEntry,
                                     Action,
                                     Name,
                                     NameBytes,
                                     Stream,
                                     StreamBytes))
        {
            FsRtlpFreeNotifyBuffer(Notify);
            SetFlag(Notify->Flags, NOTIFY_IMMEDIATELY);
        }
    }

    if (!Held && !IsListEmpty(&Notify->NotifyIrps))
    {
        FsRtlpCompleteWithBuffered(Notify, Completed);
    }
}

static
VOID
FsRtlNotifyCleanupOneEntry(
    _Inout_ PFSRTL_WATCH Notify,
    _Inout_ PLIST_ENTRY Collected)
{
    while (!IsListEmpty(&Notify->NotifyIrps))
    {
        PIRP Irp = CONTAINING_RECORD(Notify->NotifyIrps.Flink,
                                     IRP,
                                     Tail.Overlay.ListEntry);

        if (FsRtlpRemoveNotifyIrp(Notify, Irp))
            InsertTailList(Collected, &Irp->Tail.Overlay.ListEntry);
    }
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
NTAPI
FsRtlNotifyInitializeSync(
    _In_ PNOTIFY_SYNC *NotifySync)
{
    PFSRTL_NOTIFY_LOCK Sync;

    PAGED_CODE();

    *NotifySync = NULL;

    Sync = ExAllocatePoolWithTag(NonPagedPool,
                                 sizeof(FSRTL_NOTIFY_LOCK),
                                 FSRTL_NOTIFY_TAG);

    if (Sync == NULL) ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);

    ExInitializeFastMutex(&Sync->Mutex);
    Sync->Owner = NULL;
    Sync->Depth = 0;

    *NotifySync = (PNOTIFY_SYNC)Sync;
}

VOID
NTAPI
FsRtlNotifyUninitializeSync(
    _In_ PNOTIFY_SYNC *NotifySync)
{
    PAGED_CODE();

    if (*NotifySync == NULL) return;

    ExFreePoolWithTag(*NotifySync, FSRTL_NOTIFY_TAG);
    *NotifySync = NULL;
}

BOOLEAN
NTAPI
FsRtlIsNotifyOnList(
    _In_ PLIST_ENTRY NotifyList,
    _In_ PVOID FsContext)
{
    PAGED_CODE();

    return (BOOLEAN)(FsRtlpFindNotify(NotifyList, FsContext) != NULL);
}

VOID
NTAPI
FsRtlCheckNotifyForDelete(
    _In_ PLIST_ENTRY NotifyList,
    _In_ PVOID FsContext)
{
    LIST_ENTRY Collected;
    PFSRTL_WATCH Notify;

    PAGED_CODE();

    InitializeListHead(&Collected);

    Notify = FsRtlpFindNotify(NotifyList, FsContext);

    if (Notify != NULL)
    {
        FsRtlNotifyCleanupOneEntry(Notify, &Collected);
    }

    FsRtlNotifyCompleteIrpList(&Collected, STATUS_DELETE_PENDING);
}

VOID
NTAPI
FsRtlNotifyFilterChangeDirectory(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PVOID FsContext,
    _In_ PSTRING FullDirectoryName,
    _In_ BOOLEAN WatchTree,
    _In_ BOOLEAN IgnoreBuffer,
    _In_ ULONG CompletionFilter,
    _In_opt_ PIRP NotifyIrp,
    _In_opt_ PCHECK_FOR_TRAVERSE_ACCESS TraverseCallback,
    _In_opt_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_opt_ PFILTER_REPORT_CHANGE FilterCallback)
{
    PFSRTL_NOTIFY_LOCK Sync = FsRtlpSyncOf(NotifySync);
    PIO_STACK_LOCATION Stack;
    PFSRTL_WATCH Notify;
    LIST_ENTRY Collected;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Information = 0;
    PIRP Complete = NULL;

    PAGED_CODE();

    InitializeListHead(&Collected);

    FsRtlNotifyAcquireFastMutex(Sync);

    if (NotifyIrp == NULL)
    {
        PLIST_ENTRY Entry;

        /* Without a request the stream itself is going away, so every watch on it ends */
        for (Entry = NotifyList->Flink; Entry != NotifyList; Entry = Entry->Flink)
        {
            Notify = CONTAINING_RECORD(Entry, FSRTL_WATCH, NotifyList);

            if (Notify->FilterContext == FsContext)
            {
                FsRtlNotifyCleanupOneEntry(Notify, &Collected);
            }
        }

        FsRtlNotifyReleaseFastMutex(Sync);

        if (SubjectContext != NULL)
        {
            SeReleaseSubjectContext(SubjectContext);
            ExFreePool(SubjectContext);
        }

        FsRtlNotifyCompleteIrpList(&Collected, STATUS_DELETE_PENDING);

        return;
    }

    Stack = IoGetCurrentIrpStackLocation(NotifyIrp);
    IoMarkIrpPending(NotifyIrp);

    if (FlagOn(Stack->FileObject->Flags, FO_CLEANUP_COMPLETE))
    {
        FsRtlNotifyReleaseFastMutex(Sync);

        if (SubjectContext != NULL)
        {
            SeReleaseSubjectContext(SubjectContext);
            ExFreePool(SubjectContext);
        }

        FsRtlNotifyCompleteIrp(NotifyIrp, STATUS_NOTIFY_CLEANUP, 0);

        return;
    }

    Notify = FsRtlpFindNotify(NotifyList, FsContext);

    if (Notify == NULL)
    {
        Notify = ExAllocatePoolWithTag(PagedPool,
                                       sizeof(FSRTL_WATCH),
                                       FSRTL_NOTIFY_TAG);

        if (Notify == NULL)
        {
            FsRtlNotifyReleaseFastMutex(Sync);

            if (SubjectContext != NULL)
            {
                SeReleaseSubjectContext(SubjectContext);
                ExFreePool(SubjectContext);
            }

            FsRtlNotifyCompleteIrp(NotifyIrp,
                                   STATUS_INSUFFICIENT_RESOURCES,
                                   0);

            return;
        }

        RtlZeroMemory(Notify, sizeof(*Notify));

        Notify->NotifySync = Sync;
        Notify->FsContext = FsContext;
        Notify->FilterContext = Stack->FileObject->FsContext;
        Notify->TraverseCallback = TraverseCallback;
        Notify->SubjectContext = SubjectContext;
        Notify->FilterCallback = FilterCallback;
        Notify->CompletionFilter = CompletionFilter;
        Notify->OwningProcess = PsGetCurrentProcess();
        Notify->ReferenceCount = 1;

        /* TODO: an ANSI-name file system is not told apart here, so the reported names are taken as Unicode */
        Notify->CharacterSize = sizeof(WCHAR);

        Notify->FullDirectoryName = FsRtlpCopyName(FullDirectoryName);

        if (Notify->FullDirectoryName == NULL)
        {
            FsRtlNotifyReleaseFastMutex(Sync);
            Notify->SubjectContext = NULL;
            ExFreePoolWithTag(Notify, FSRTL_NOTIFY_TAG);

            if (SubjectContext != NULL)
            {
                SeReleaseSubjectContext(SubjectContext);
                ExFreePool(SubjectContext);
            }

            FsRtlNotifyCompleteIrp(NotifyIrp,
                                   STATUS_INSUFFICIENT_RESOURCES,
                                   0);

            return;
        }

        if (WatchTree) SetFlag(Notify->Flags, WATCH_TREE);
        if (FullDirectoryName->Length == 0) SetFlag(Notify->Flags, WATCH_ROOT);

        if (!IgnoreBuffer)
        {
            Notify->BufferLength = Stack->Parameters.NotifyDirectory.Length;
        }

        InitializeListHead(&Notify->NotifyIrps);
        InsertTailList(NotifyList, &Notify->NotifyList);
    }
    else
    {
        if (SubjectContext != NULL)
        {
            SeReleaseSubjectContext(SubjectContext);
            ExFreePool(SubjectContext);
        }
    }

    if (FlagOn(Notify->Flags, NOTIFY_IMMEDIATELY))
    {
        ClearFlag(Notify->Flags, NOTIFY_IMMEDIATELY);
        FsRtlpFreeNotifyBuffer(Notify);

        Complete = NotifyIrp;
        Status = STATUS_NOTIFY_ENUM_DIR;
        Information = 0;
    }
    else if (Notify->DataLength != 0)
    {
        ULONG Length = 0;
        PVOID Buffer = FsRtlpIrpBuffer(NotifyIrp, &Length);

        Complete = NotifyIrp;

        if ((Buffer != NULL) && (Length >= Notify->DataLength))
        {
            RtlCopyMemory(Buffer, Notify->Buffer, Notify->DataLength);
            Status = STATUS_SUCCESS;
            Information = Notify->DataLength;
        }
        else
        {
            Status = STATUS_NOTIFY_ENUM_DIR;
            Information = 0;
        }

        FsRtlpFreeNotifyBuffer(Notify);
    }
    else if (FsRtlNotifySetCancelRoutine(NotifyIrp, Notify))
    {
        NOTHING;
    }
    else
    {
        Complete = NotifyIrp;
        Status = STATUS_CANCELLED;
        Information = 0;
    }

    FsRtlNotifyReleaseFastMutex(Sync);

    FsRtlNotifyCompleteIrpList(&Collected, STATUS_DELETE_PENDING);

    if (Complete != NULL)
    {
        FsRtlNotifyCompleteIrp(Complete, Status, Information);
    }
}

VOID
NTAPI
FsRtlNotifyFullChangeDirectory(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PVOID FsContext,
    _In_ PSTRING FullDirectoryName,
    _In_ BOOLEAN WatchTree,
    _In_ BOOLEAN IgnoreBuffer,
    _In_ ULONG CompletionFilter,
    _In_opt_ PIRP NotifyIrp,
    _In_opt_ PCHECK_FOR_TRAVERSE_ACCESS TraverseCallback,
    _In_opt_ PSECURITY_SUBJECT_CONTEXT SubjectContext)
{
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     NotifyList,
                                     FsContext,
                                     FullDirectoryName,
                                     WatchTree,
                                     IgnoreBuffer,
                                     CompletionFilter,
                                     NotifyIrp,
                                     TraverseCallback,
                                     SubjectContext,
                                     NULL);
}

VOID
NTAPI
FsRtlNotifyChangeDirectory(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PVOID FsContext,
    _In_ PSTRING FullDirectoryName,
    _In_ PLIST_ENTRY NotifyList,
    _In_ BOOLEAN WatchTree,
    _In_ ULONG CompletionFilter,
    _In_opt_ PIRP NotifyIrp)
{
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     NotifyList,
                                     FsContext,
                                     FullDirectoryName,
                                     WatchTree,
                                     FALSE,
                                     CompletionFilter,
                                     NotifyIrp,
                                     NULL,
                                     NULL,
                                     NULL);
}

VOID
NTAPI
FsRtlNotifyFilterReportChange(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PSTRING FullTargetName,
    _In_ USHORT TargetNameOffset,
    _In_opt_ PSTRING StreamName,
    _In_opt_ PSTRING NormalizedParentName,
    _In_ ULONG FilterMatch,
    _In_ ULONG Action,
    _In_opt_ PVOID TargetContext,
    _In_opt_ PVOID FilterContext)
{
    PFSRTL_NOTIFY_LOCK Sync = FsRtlpSyncOf(NotifySync);
    PFSRTL_WATCH StackSnapshot[FSRTL_NOTIFY_INLINE_WATCHERS];
    PFSRTL_WATCH *Snapshot = StackSnapshot;
    NOTIFY_NAME Reported;
    NOTIFY_NAME Joined;
    ULONG NameOffset = TargetNameOffset;
    LIST_ENTRY Completed;
    LIST_ENTRY Doomed;
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    ULONG Taken = 0;
    ULONG i;

    PAGED_CODE();

    InitializeListHead(&Completed);
    InitializeListHead(&Doomed);

    Reported.Buffer = FullTargetName->Buffer;
    Reported.Length = FullTargetName->Length;
    Joined.Buffer = NULL;
    Joined.Length = 0;

    if (NormalizedParentName != NULL)
    {
        FsRtlpJoinNormalizedName(NormalizedParentName,
                                 FullTargetName,
                                 TargetNameOffset,
                                 &Joined);

        if (Joined.Buffer != NULL)
        {
            Reported = Joined;
            NameOffset = NormalizedParentName->Length + sizeof(WCHAR);
        }
    }

    FsRtlNotifyAcquireFastMutex(Sync);

    for (Entry = NotifyList->Flink; Entry != NotifyList; Entry = Entry->Flink)
    {
        Count++;
    }

    if (Count > FSRTL_NOTIFY_INLINE_WATCHERS)
    {
        Snapshot = ExAllocatePoolWithTag(PagedPool,
                                         Count * sizeof(PFSRTL_WATCH),
                                         FSRTL_NOTIFY_TAG);

        if (Snapshot == NULL)
        {
            /* FIXME: with the pool empty only the first watchers of a long list hear about the change */
            Snapshot = StackSnapshot;
            Count = FSRTL_NOTIFY_INLINE_WATCHERS;
        }
    }

    for (Entry = NotifyList->Flink;
         (Entry != NotifyList) && (Taken < Count);
         Entry = Entry->Flink)
    {
        PFSRTL_WATCH Notify = CONTAINING_RECORD(Entry,
                                                  FSRTL_WATCH,
                                                  NotifyList);

        FsRtlpReferenceNotify(Notify);
        Snapshot[Taken++] = Notify;
    }

    for (i = 0; i < Taken; i++)
    {
        PFSRTL_WATCH Notify = Snapshot[i];
        BOOLEAN WatchTree = FlagOn(Notify->Flags, WATCH_TREE) ? TRUE : FALSE;
        ULONG RelativeOffset = 0;

        if (FlagOn(Notify->Flags, CLEANUP_IN_PROCESS | DELETE_IN_PROCESS))
        {
            continue;
        }

        if (!FlagOn(Notify->CompletionFilter, FilterMatch)) continue;

        if (!FsRtlpNameIsUnder(Notify->FullDirectoryName,
                               &Reported,
                               NameOffset,
                               WatchTree,
                               &RelativeOffset))
        {
            continue;
        }

        if ((RelativeOffset != NameOffset) &&
            (Notify->TraverseCallback != NULL) &&
            !Notify->TraverseCallback(Notify->FsContext,
                                      TargetContext,
                                      Notify->SubjectContext))
        {
            continue;
        }

        if ((Notify->FilterCallback != NULL) &&
            !Notify->FilterCallback(Notify->FsContext, FilterContext))
        {
            continue;
        }

        FsRtlpReportToNotify(Notify,
                             &Reported,
                             RelativeOffset,
                             StreamName,
                             Action,
                             &Completed);
    }

    for (i = 0; i < Taken; i++)
    {
        if (FsRtlpDereferenceNotify(Snapshot[i]))
        {
            InsertTailList(&Doomed, &Snapshot[i]->NotifyList);
        }
    }

    FsRtlNotifyReleaseFastMutex(Sync);

    if (Snapshot != StackSnapshot)
    {
        ExFreePoolWithTag(Snapshot, FSRTL_NOTIFY_TAG);
    }

    if (Joined.Buffer != NULL)
    {
        ExFreePoolWithTag(Joined.Buffer, FSRTL_NOTIFY_TAG);
    }

    while (!IsListEmpty(&Doomed))
    {
        PFSRTL_WATCH Notify = CONTAINING_RECORD(RemoveHeadList(&Doomed),
                                                  FSRTL_WATCH,
                                                  NotifyList);

        FsRtlpFreeNotify(Notify);
    }

    FsRtlpCompleteQueued(&Completed);
}

VOID
NTAPI
FsRtlNotifyFullReportChange(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PSTRING FullTargetName,
    _In_ USHORT TargetNameOffset,
    _In_opt_ PSTRING StreamName,
    _In_opt_ PSTRING NormalizedParentName,
    _In_ ULONG FilterMatch,
    _In_ ULONG Action,
    _In_opt_ PVOID TargetContext)
{
    FsRtlNotifyFilterReportChange(NotifySync,
                                  NotifyList,
                                  FullTargetName,
                                  TargetNameOffset,
                                  StreamName,
                                  NormalizedParentName,
                                  FilterMatch,
                                  Action,
                                  TargetContext,
                                  NULL);
}

VOID
NTAPI
FsRtlNotifyReportChange(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PSTRING FullTargetName,
    _In_ PUSHORT FileNamePartLength,
    _In_ ULONG FilterMatch)
{
    USHORT TargetNameOffset;

    PAGED_CODE();

    if (FullTargetName->Length < *FileNamePartLength) return;

    TargetNameOffset = (USHORT)(FullTargetName->Length - *FileNamePartLength);

    FsRtlNotifyFilterReportChange(NotifySync,
                                  NotifyList,
                                  FullTargetName,
                                  TargetNameOffset,
                                  NULL,
                                  NULL,
                                  FilterMatch,
                                  FILE_ACTION_MODIFIED,
                                  NULL,
                                  NULL);
}

VOID
NTAPI
FsRtlNotifyCleanup(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PVOID FsContext)
{
    PFSRTL_NOTIFY_LOCK Sync = FsRtlpSyncOf(NotifySync);
    PFSRTL_WATCH Notify;
    LIST_ENTRY Collected;

    PAGED_CODE();

    InitializeListHead(&Collected);

    FsRtlNotifyAcquireFastMutex(Sync);

    Notify = FsRtlpFindNotify(NotifyList, FsContext);

    if (Notify != NULL)
    {
        FsRtlNotifyCleanupOneEntry(Notify, &Collected);
        RemoveEntryList(&Notify->NotifyList);
        SetFlag(Notify->Flags, CLEANUP_IN_PROCESS);

        if (!FsRtlpDereferenceNotify(Notify)) Notify = NULL;
    }

    FsRtlNotifyReleaseFastMutex(Sync);

    FsRtlNotifyCompleteIrpList(&Collected, STATUS_NOTIFY_CLEANUP);

    if (Notify != NULL) FsRtlpFreeNotify(Notify);
}

VOID
NTAPI
FsRtlNotifyCleanupAll(
    _In_ PNOTIFY_SYNC NotifySync,
    _In_ PLIST_ENTRY NotifyList)
{
    PFSRTL_NOTIFY_LOCK Sync = FsRtlpSyncOf(NotifySync);
    LIST_ENTRY Collected, Freed;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    InitializeListHead(&Collected);
    InitializeListHead(&Freed);

    FsRtlNotifyAcquireFastMutex(Sync);

    while (!IsListEmpty(NotifyList))
    {
        PFSRTL_WATCH Notify = CONTAINING_RECORD(NotifyList->Flink, FSRTL_WATCH, NotifyList);

        FsRtlNotifyCleanupOneEntry(Notify, &Collected);
        RemoveEntryList(&Notify->NotifyList);
        SetFlag(Notify->Flags, CLEANUP_IN_PROCESS);

        if (FsRtlpDereferenceNotify(Notify))
            InsertTailList(&Freed, &Notify->NotifyList);
    }

    FsRtlNotifyReleaseFastMutex(Sync);

    FsRtlNotifyCompleteIrpList(&Collected, STATUS_NOTIFY_CLEANUP);

    while (!IsListEmpty(&Freed))
    {
        Entry = RemoveHeadList(&Freed);
        FsRtlpFreeNotify(CONTAINING_RECORD(Entry, FSRTL_WATCH, NotifyList));
    }
}

/*
 * The lite forms watch one directory through one list and name what changed
 * relative to it, so no directory name is kept; the directory stands as a
 * root every reported name hangs under.
 */
static WCHAR FsRtlpLiteRootName[] = L"\\";

#define FSRTL_NOTIFY_FLAG_WATCH_TREE    0x00000001
#define FSRTL_NOTIFY_FLAG_IGNORE_BUFFER 0x00000002
#define FSRTL_NOTIFY_REPORT_FLAG_IS_PARENT 0x00000001

static
PNOTIFY_SYNC
FsRtlpLiteSync(
    _Inout_ PNOTIFY_SYNC *NotifySync)
{
    PNOTIFY_SYNC Made;

    if (*NotifySync != NULL)
        return *NotifySync;

    FsRtlNotifyInitializeSync(&Made);
    if (InterlockedCompareExchangePointer((PVOID *)NotifySync, Made, NULL) != NULL)
        FsRtlNotifyUninitializeSync(&Made);

    return *NotifySync;
}

VOID
NTAPI
FsRtlNotifyFilterChangeDirectoryLite(
    _In_ PNOTIFY_SYNC *NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_opt_ PVOID FsContext,
    _In_ ULONG NotifyFlags,
    _In_ ULONG CompletionFilter,
    _In_opt_ PIRP NotifyIrp,
    _In_opt_ PCHECK_FOR_TRAVERSE_ACCESS TraverseCallback,
    _In_opt_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_opt_ PFILTER_REPORT_CHANGE FilterCallback)
{
    STRING Root;

    PAGED_CODE();

    Root.Buffer = (PCHAR)FsRtlpLiteRootName;
    Root.Length = sizeof(WCHAR);
    Root.MaximumLength = sizeof(FsRtlpLiteRootName);

    FsRtlNotifyFilterChangeDirectory(FsRtlpLiteSync(NotifySync),
                                     NotifyList,
                                     FsContext,
                                     &Root,
                                     (BOOLEAN)((NotifyFlags & FSRTL_NOTIFY_FLAG_WATCH_TREE) != 0),
                                     (BOOLEAN)((NotifyFlags & FSRTL_NOTIFY_FLAG_IGNORE_BUFFER) != 0),
                                     CompletionFilter,
                                     NotifyIrp,
                                     TraverseCallback,
                                     SubjectContext,
                                     FilterCallback);
}

NTSTATUS
NTAPI
FsRtlNotifyFilterReportChangeLiteEx(
    _In_ PNOTIFY_SYNC *NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PUNICODE_STRING RelativeName,
    _In_opt_ PUNICODE_STRING StreamName,
    _In_ ULONG FilterMatch,
    _In_ ULONG Action,
    _In_opt_ PVOID TargetContext,
    _In_opt_ PVOID FilterContext,
    _In_ ULONG NotifyReportFlags,
    _In_opt_ PVOID Reserved)
{
    STRING FullName;
    USHORT Offset;
    PWCHAR Buffer;
    ULONG Length;

    PAGED_CODE();

    /* TODO: what the last argument changes is not known */
    UNREFERENCED_PARAMETER(Reserved);

    if (*NotifySync == NULL)
        return STATUS_SUCCESS;

    Length = (ULONG)sizeof(WCHAR) + RelativeName->Length;
    if (Length > MAXUSHORT)
        return STATUS_INTEGER_OVERFLOW;

    Buffer = ExAllocatePoolWithTag(PagedPool, Length, FSRTL_NOTIFY_TAG);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Buffer[0] = L'\\';
    RtlCopyMemory(&Buffer[1], RelativeName->Buffer, RelativeName->Length);

    /*
     * The reporter says whether the watched directory is the parent of what
     * changed. If it is not, the change lies deeper and only watches of the
     * whole tree hear of it: the name is then given no final component, so
     * its parent is never the watched directory itself.
     */
    Offset = (NotifyReportFlags & FSRTL_NOTIFY_REPORT_FLAG_IS_PARENT) ? (USHORT)sizeof(WCHAR) : (USHORT)Length;

    FullName.Buffer = (PCHAR)Buffer;
    FullName.Length = (USHORT)Length;
    FullName.MaximumLength = (USHORT)Length;

    FsRtlNotifyFilterReportChange(*NotifySync,
                                  NotifyList,
                                  &FullName,
                                  Offset,
                                  (PSTRING)StreamName,
                                  NULL,
                                  FilterMatch,
                                  Action,
                                  TargetContext,
                                  FilterContext);

    ExFreePoolWithTag(Buffer, FSRTL_NOTIFY_TAG);
    return STATUS_SUCCESS;
}

VOID
NTAPI
FsRtlNotifyFilterReportChangeLite(
    _In_ PNOTIFY_SYNC *NotifySync,
    _In_ PLIST_ENTRY NotifyList,
    _In_ PUNICODE_STRING RelativeName,
    _In_opt_ PUNICODE_STRING StreamName,
    _In_ ULONG FilterMatch,
    _In_ ULONG Action,
    _In_opt_ PVOID TargetContext,
    _In_opt_ PVOID FilterContext,
    _In_ ULONG NotifyReportFlags)
{
    FsRtlNotifyFilterReportChangeLiteEx(NotifySync,
                                        NotifyList,
                                        RelativeName,
                                        StreamName,
                                        FilterMatch,
                                        Action,
                                        TargetContext,
                                        FilterContext,
                                        NotifyReportFlags,
                                        NULL);
}


/* EOF */
