/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NTFS change journal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

/* FIXME: the journal lives in paged pool and is lost at dismount; it is not persisted to $Extend\$UsnJrnl */

#define NTFS_USN_MAX_USN 0x00000FFFFFFF0000LL
#define NTFS_USN_SIZE_UNIT (256 * 1024ULL)
#define NTFS_USN_GIB (1024ULL * 1024 * 1024)
#define NTFS_USN_FILE_BUCKETS 256
#define NTFS_USN_V2_HEADER FIELD_OFFSET(USN_RECORD_V2, FileName)
#define NTFS_USN_V3_HEADER FIELD_OFFSET(USN_RECORD_V3, FileName)
#define NTFS_USN_ALIGN(x) (((x) + sizeof(LONGLONG) - 1) & ~(ULONG)(sizeof(LONGLONG) - 1))
#define NTFS_USN_NO_RECORD (USN_REASON_FILE_DELETE | USN_REASON_HARD_LINK_CHANGE)
#define TAG_NTFS_USN 'nsUN'

C_ASSERT(NTFS_USN_V2_HEADER == 60);
C_ASSERT(NTFS_USN_V3_HEADER == 76);

typedef struct _NTFS_USN_PAGE
{
    LIST_ENTRY Link;
    USN Base;
    ULONG Used;
    UCHAR Data[USN_PAGE_SIZE];
} NTFS_USN_PAGE, *PNTFS_USN_PAGE;

/* FIXME: the last USN of a file is kept here instead of in its $STANDARD_INFORMATION */
typedef struct _NTFS_USN_FILE
{
    LIST_ENTRY HashEntry;
    ULONGLONG FileReference;
    USN Usn;
    ULONG Reason;
    ULONGLONG LinkParent;
    UNICODE_STRING LinkName;
} NTFS_USN_FILE, *PNTFS_USN_FILE;

struct _NTFS_USN_JOURNAL
{
    ULONGLONG JournalId;
    USN FirstUsn;
    USN NextUsn;
    ULONGLONG MaximumSize;
    ULONGLONG AllocationDelta;
    LIST_ENTRY Pages;
    LIST_ENTRY Files[NTFS_USN_FILE_BUCKETS];
};

typedef struct _NTFS_USN_IDENTITY
{
    ULONGLONG FileReference;
    ULONGLONG ParentReference;
    ULONG FileAttributes;
    UNICODE_STRING Name;
} NTFS_USN_IDENTITY, *PNTFS_USN_IDENTITY;

/* A captured identity that outlives the file record, for the record written after a delete */
typedef struct _NTFS_USN_CLOSE
{
    ULONGLONG JournalId;
    NTFS_USN_IDENTITY Identity;
    WCHAR Buffer[1];
} NTFS_USN_CLOSE, *PNTFS_USN_CLOSE;

typedef struct _NTFS_USN_READ
{
    USN StartUsn;
    USN WaitFrom;
    LONG Inserting;
    ULONG ReasonMask;
    ULONG ReturnOnlyOnClose;
    ULONGLONG BytesToWaitFor;
    ULONGLONG UsnJournalId;
    USHORT Version;
} NTFS_USN_READ, *PNTFS_USN_READ;

static
ULONG
NtfsUsnRecordLength(_In_ USHORT Version,
                    _In_ USHORT NameLength)
{
    return NTFS_USN_ALIGN((Version == 3 ? NTFS_USN_V3_HEADER : NTFS_USN_V2_HEADER) + (ULONG)NameLength);
}

static
VOID
NtfsUsnEmitRecord(_Out_writes_bytes_(Length) PUCHAR Out,
                  _In_ ULONG Length,
                  _In_ USHORT Version,
                  _In_ PNTFS_USN_IDENTITY Identity,
                  _In_ USN Usn,
                  _In_ LONGLONG TimeStamp,
                  _In_ ULONG Reason)
{
    ASSERT(Length == NtfsUsnRecordLength(Version, Identity->Name.Length));
    RtlZeroMemory(Out, Length);
    if (Version == 3)
    {
        PUSN_RECORD_V3 Record = (PUSN_RECORD_V3)Out;

        Record->RecordLength = Length;
        Record->MajorVersion = 3;
        RtlCopyMemory(Record->FileReferenceNumber.Identifier, &Identity->FileReference, sizeof(ULONGLONG));
        RtlCopyMemory(Record->ParentFileReferenceNumber.Identifier, &Identity->ParentReference, sizeof(ULONGLONG));
        Record->Usn = Usn;
        Record->TimeStamp.QuadPart = TimeStamp;
        Record->Reason = Reason;
        Record->FileAttributes = Identity->FileAttributes;
        Record->FileNameLength = Identity->Name.Length;
        Record->FileNameOffset = NTFS_USN_V3_HEADER;
        RtlCopyMemory(Record->FileName, Identity->Name.Buffer, Identity->Name.Length);
    }
    else
    {
        PUSN_RECORD_V2 Record = (PUSN_RECORD_V2)Out;

        ASSERT(Version == 2);
        Record->RecordLength = Length;
        Record->MajorVersion = 2;
        Record->FileReferenceNumber = Identity->FileReference;
        Record->ParentFileReferenceNumber = Identity->ParentReference;
        Record->Usn = Usn;
        Record->TimeStamp.QuadPart = TimeStamp;
        Record->Reason = Reason;
        Record->FileAttributes = Identity->FileAttributes;
        Record->FileNameLength = Identity->Name.Length;
        Record->FileNameOffset = NTFS_USN_V2_HEADER;
        RtlCopyMemory(Record->FileName, Identity->Name.Buffer, Identity->Name.Length);
    }
}

/* Records are read in versions 2 and 3; a range that admits neither is refused */
static
NTSTATUS
NtfsUsnSelectVersion(_In_ USHORT MinMajorVersion,
                     _In_ USHORT MaxMajorVersion,
                     _Out_ PUSHORT Version)
{
    USHORT Selected = min(MaxMajorVersion, (USHORT)3);

    if (MinMajorVersion > MaxMajorVersion || Selected < 2 || MinMajorVersion > Selected)
        return STATUS_INVALID_PARAMETER;
    *Version = Selected;
    return STATUS_SUCCESS;
}

static
PVolumeContextBlock
NtfsUsnCsqVolume(_In_ PIO_CSQ Csq)
{
    return CONTAINING_RECORD(Csq, VolumeContextBlock, UsnWaitQueue);
}

static
VOID
NTAPI
NtfsUsnCsqInsert(_In_ PIO_CSQ Csq,
                 _In_ PIRP Irp)
{
    InsertTailList(&NtfsUsnCsqVolume(Csq)->UsnWaiters, &Irp->Tail.Overlay.ListEntry);
}

static
VOID
NTAPI
NtfsUsnCsqRemove(_In_ PIO_CSQ Csq,
                 _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Csq);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    InitializeListHead(&Irp->Tail.Overlay.ListEntry);
}

/* Selects the waiters of one handle, or those the journal's next USN satisfies; no context selects all */
typedef struct _NTFS_USN_PEEK
{
    PFILE_OBJECT FileObject;
    PNTFS_USN_READ Read;
    USN NextUsn;
} NTFS_USN_PEEK, *PNTFS_USN_PEEK;

static
PIRP
NTAPI
NtfsUsnCsqPeek(_In_ PIO_CSQ Csq,
               _In_opt_ PIRP Irp,
               _In_opt_ PVOID PeekContext)
{
    PVolumeContextBlock VolCB = NtfsUsnCsqVolume(Csq);
    PNTFS_USN_PEEK Peek = PeekContext;
    PLIST_ENTRY Entry = Irp ? Irp->Tail.Overlay.ListEntry.Flink : VolCB->UsnWaiters.Flink;

    for (; Entry != &VolCB->UsnWaiters; Entry = Entry->Flink)
    {
        PIRP Next = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        PNTFS_USN_READ Read = Next->Tail.Overlay.DriverContext[0];

        ASSERT(Read != NULL);
        if (!Peek)
            return Next;
        if (Peek->FileObject)
        {
            if (IoGetCurrentIrpStackLocation(Next)->FileObject == Peek->FileObject)
                return Next;
        }
        else if (Peek->NextUsn >= Read->WaitFrom &&
                 (ULONGLONG)(Peek->NextUsn - Read->WaitFrom) >= Read->BytesToWaitFor)
        {
            return Next;
        }
    }
    return NULL;
}

_IRQL_raises_(DISPATCH_LEVEL)
static
VOID
NTAPI
NtfsUsnCsqAcquire(_In_ PIO_CSQ Csq,
                  _Out_ _At_(*Irql, _IRQL_saves_) PKIRQL Irql)
{
    KeAcquireSpinLock(&NtfsUsnCsqVolume(Csq)->UsnWaitLock, Irql);
}

_IRQL_requires_(DISPATCH_LEVEL)
static
VOID
NTAPI
NtfsUsnCsqRelease(_In_ PIO_CSQ Csq,
                  _In_ _IRQL_restores_ KIRQL Irql)
{
    KeReleaseSpinLock(&NtfsUsnCsqVolume(Csq)->UsnWaitLock, Irql);
}

static
VOID
NtfsUsnCompleteWait(_Inout_ PIRP Irp,
                    _In_ NTSTATUS Status)
{
    PNTFS_USN_READ Read = Irp->Tail.Overlay.DriverContext[0];

    ASSERT(Read != NULL);
    Irp->Tail.Overlay.DriverContext[0] = NULL;
    ExFreePoolWithTag(Read, TAG_NTFS_USN);
    if (!NT_SUCCESS(Status) && Status != STATUS_JOURNAL_ENTRY_DELETED)
        Irp->IoStatus.Information = 0;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
}

static
VOID
NTAPI
NtfsUsnCsqCompleteCanceled(_In_ PIO_CSQ Csq,
                           _In_ PIRP Irp)
{
    PNTFS_USN_READ Read = Irp->Tail.Overlay.DriverContext[0];

    UNREFERENCED_PARAMETER(Csq);
    ASSERT(Read != NULL);
    if (!InterlockedExchange(&Read->Inserting, FALSE))
        NtfsUsnCompleteWait(Irp, STATUS_CANCELLED);
}

static
VOID
NtfsUsnQueueReadLocked(_In_ PVolumeContextBlock VolCB,
                       _Inout_ PIRP Irp,
                       _Inout_ PLIST_ENTRY Completed)
{
    PNTFS_USN_READ Read = Irp->Tail.Overlay.DriverContext[0];

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    ASSERT(Read != NULL);
    InterlockedExchange(&Read->Inserting, TRUE);
    IoCsqInsertIrp(&VolCB->UsnWaitQueue, Irp, NULL);
    if (!InterlockedExchange(&Read->Inserting, FALSE))
    {
        Irp->IoStatus.Status = STATUS_CANCELLED;
        InsertTailList(Completed, &Irp->Tail.Overlay.ListEntry);
    }
}

VOID
NtfsUsnInitializeVolume(_Out_ PVolumeContextBlock VolCB)
{
    ExInitializeFastMutex(&VolCB->UsnMutex);
    VolCB->UsnJournal = NULL;
    VolCB->UsnLastJournalId = 0;
    KeInitializeSpinLock(&VolCB->UsnWaitLock);
    InitializeListHead(&VolCB->UsnWaiters);
    IoCsqInitialize(&VolCB->UsnWaitQueue,
                    NtfsUsnCsqInsert,
                    NtfsUsnCsqRemove,
                    NtfsUsnCsqPeek,
                    NtfsUsnCsqAcquire,
                    NtfsUsnCsqRelease,
                    NtfsUsnCsqCompleteCanceled);
}

static
PLIST_ENTRY
NtfsUsnFileBucket(_In_ PNTFS_USN_JOURNAL Journal,
                  _In_ ULONGLONG FileReference)
{
    return &Journal->Files[(ULONG)FileReference & (NTFS_USN_FILE_BUCKETS - 1)];
}

static
PNTFS_USN_FILE
NtfsUsnFindFile(_In_ PNTFS_USN_JOURNAL Journal,
                _In_ ULONGLONG FileReference)
{
    PLIST_ENTRY Bucket = NtfsUsnFileBucket(Journal, FileReference);
    PLIST_ENTRY Entry;

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PNTFS_USN_FILE File = CONTAINING_RECORD(Entry, NTFS_USN_FILE, HashEntry);

        if (File->FileReference == FileReference)
            return File;
    }
    return NULL;
}

static
PNTFS_USN_FILE
NtfsUsnReferenceFile(_In_ PNTFS_USN_JOURNAL Journal,
                     _In_ ULONGLONG FileReference)
{
    PNTFS_USN_FILE File = NtfsUsnFindFile(Journal, FileReference);

    if (File)
        return File;
    File = ExAllocatePoolZero(PagedPool, sizeof(*File), TAG_NTFS_USN);
    if (!File)
        return NULL;
    File->FileReference = FileReference;
    InsertHeadList(NtfsUsnFileBucket(Journal, FileReference), &File->HashEntry);
    return File;
}

static
VOID
NtfsUsnClearLink(_Inout_ PNTFS_USN_FILE File)
{
    if (File->LinkName.Buffer)
        ExFreePoolWithTag(File->LinkName.Buffer, TAG_NTFS_USN);
    RtlZeroMemory(&File->LinkName, sizeof(File->LinkName));
    File->LinkParent = 0;
}

static
VOID
NtfsUsnFreeFile(_In_ PNTFS_USN_FILE File)
{
    RemoveEntryList(&File->HashEntry);
    NtfsUsnClearLink(File);
    ExFreePoolWithTag(File, TAG_NTFS_USN);
}

static
VOID
NtfsUsnFreeJournal(_In_ PNTFS_USN_JOURNAL Journal)
{
    ULONG Index;

    while (!IsListEmpty(&Journal->Pages))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Journal->Pages), NTFS_USN_PAGE, Link), TAG_NTFS_USN);
    for (Index = 0; Index < NTFS_USN_FILE_BUCKETS; Index++)
    {
        while (!IsListEmpty(&Journal->Files[Index]))
            NtfsUsnFreeFile(CONTAINING_RECORD(Journal->Files[Index].Flink, NTFS_USN_FILE, HashEntry));
    }
    ExFreePoolWithTag(Journal, TAG_NTFS_USN);
}

static
PNTFS_USN_PAGE
NtfsUsnFindPage(_In_ PNTFS_USN_JOURNAL Journal,
                _In_ USN Usn)
{
    USN Base = Usn & ~(USN)(USN_PAGE_SIZE - 1);
    PLIST_ENTRY Entry;

    for (Entry = Journal->Pages.Blink; Entry != &Journal->Pages; Entry = Entry->Blink)
    {
        PNTFS_USN_PAGE Page = CONTAINING_RECORD(Entry, NTFS_USN_PAGE, Link);

        if (Page->Base == Base)
            return Page;
        if (Page->Base < Base)
            break;
    }
    return NULL;
}

/* Trims whole allocation units off the front once the journal passes its maximum size */
static
VOID
NtfsUsnTrim(_Inout_ PNTFS_USN_JOURNAL Journal)
{
    /* FIXME: trimmed as soon as the journal passes MaximumSize rather than at the next checkpoint */
    while ((ULONGLONG)(Journal->NextUsn - Journal->FirstUsn) > Journal->MaximumSize)
        Journal->FirstUsn += (USN)Journal->AllocationDelta;
    ASSERT(Journal->FirstUsn <= Journal->NextUsn);
    while (!IsListEmpty(&Journal->Pages))
    {
        PNTFS_USN_PAGE Page = CONTAINING_RECORD(Journal->Pages.Flink, NTFS_USN_PAGE, Link);

        if (Page->Base + USN_PAGE_SIZE > Journal->FirstUsn)
            break;
        RemoveEntryList(&Page->Link);
        ExFreePoolWithTag(Page, TAG_NTFS_USN);
    }
}

/* Records never cross a page: one that does not fit starts the next page */
static
PUCHAR
NtfsUsnReserve(_Inout_ PNTFS_USN_JOURNAL Journal,
               _In_ ULONG Length,
               _Out_ USN* Usn)
{
    PNTFS_USN_PAGE Page = NULL;
    USN Start = Journal->NextUsn;
    ULONG Offset;

    ASSERT(Length != 0 && Length <= USN_PAGE_SIZE && Length % sizeof(LONGLONG) == 0);
    ASSERT(Start % sizeof(LONGLONG) == 0);
    if ((Start & (USN_PAGE_SIZE - 1)) + Length > USN_PAGE_SIZE)
        Start = (Start | (USN_PAGE_SIZE - 1)) + 1;
    if (Start + Length > NTFS_USN_MAX_USN)
        return NULL;
    if (!IsListEmpty(&Journal->Pages))
        Page = CONTAINING_RECORD(Journal->Pages.Blink, NTFS_USN_PAGE, Link);
    if (!Page || Page->Base != (Start & ~(USN)(USN_PAGE_SIZE - 1)))
    {
        Page = ExAllocatePoolWithTag(PagedPool, sizeof(*Page), TAG_NTFS_USN);
        if (!Page)
            return NULL;
        Page->Base = Start & ~(USN)(USN_PAGE_SIZE - 1);
        Page->Used = 0;
        InsertTailList(&Journal->Pages, &Page->Link);
    }
    Offset = (ULONG)(Start - Page->Base);
    ASSERT(Offset >= Page->Used);
    ASSERT(Offset + Length <= USN_PAGE_SIZE);
    Page->Used = Offset + Length;
    Journal->NextUsn = Start + Length;
    *Usn = Start;
    return &Page->Data[Offset];
}

/* Returns the USN of the record, or -1 when none was written */
static
USN
NtfsUsnAppendLocked(_In_ PVolumeContextBlock VolCB,
                    _Inout_ PNTFS_USN_JOURNAL Journal,
                    _In_ PNTFS_USN_IDENTITY Identity,
                    _In_ ULONG Reason)
{
    ULONG Length = NtfsUsnRecordLength(2, Identity->Name.Length);
    LARGE_INTEGER Now;
    PUCHAR Record;
    USN Usn;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    ASSERT(Identity->Name.Length % sizeof(WCHAR) == 0);
    Record = NtfsUsnReserve(Journal, Length, &Usn);
    if (!Record)
        return -1;
    KeQuerySystemTime(&Now);
    NtfsUsnEmitRecord(Record, Length, 2, Identity, Usn, Now.QuadPart, Reason);
    NtfsUsnTrim(Journal);
    return Usn;
}

/* Copies the records from StartUsn that pass the filter; returns the USN to resume from */
static
USN
NtfsUsnCopyRecords(_In_ PNTFS_USN_JOURNAL Journal,
                   _In_ PNTFS_USN_READ Read,
                   _Out_writes_bytes_to_(Length, *Copied) PUCHAR Out,
                   _In_ ULONG Length,
                   _Out_ PULONG Copied)
{
    USN Position = max(Read->WaitFrom, Journal->FirstUsn);
    PNTFS_USN_PAGE Page = NULL;
    ULONG Used = 0;

    while (Position < Journal->NextUsn)
    {
        PUSN_RECORD_V2 Record;
        ULONG Offset;

        if (!Page || Position - Page->Base >= USN_PAGE_SIZE)
            Page = NtfsUsnFindPage(Journal, Position);
        ASSERT(Page != NULL);
        if (!Page)
            break;
        Offset = (ULONG)(Position - Page->Base);
        if (Offset >= Page->Used)
        {
            Position = Page->Base + USN_PAGE_SIZE;
            continue;
        }
        Record = (PUSN_RECORD_V2)&Page->Data[Offset];
        ASSERT(Record->RecordLength >= NTFS_USN_V2_HEADER && Offset + Record->RecordLength <= Page->Used);
        if ((Record->Reason & Read->ReasonMask) &&
            (!Read->ReturnOnlyOnClose || (Record->Reason & USN_REASON_CLOSE)))
        {
            ULONG OutLength = NtfsUsnRecordLength(Read->Version, Record->FileNameLength);

            if (OutLength > Length - Used)
                break;
            if (Read->Version == 2)
            {
                RtlCopyMemory(Out + Used, Record, OutLength);
            }
            else
            {
                NTFS_USN_IDENTITY Identity;

                Identity.FileReference = Record->FileReferenceNumber;
                Identity.ParentReference = Record->ParentFileReferenceNumber;
                Identity.FileAttributes = Record->FileAttributes;
                Identity.Name.Buffer = Record->FileName;
                Identity.Name.Length = Identity.Name.MaximumLength = Record->FileNameLength;
                NtfsUsnEmitRecord(Out + Used, OutLength, Read->Version, &Identity, Record->Usn,
                                  Record->TimeStamp.QuadPart, Record->Reason);
            }
            Used += OutLength;
        }
        Position += Record->RecordLength;
    }
    *Copied = Used;
    return Position;
}

/* Fills a read whose wait is over; the output buffer is locked in the IRP's MDL */
static
NTSTATUS
NtfsUsnFillRead(_In_ PNTFS_USN_JOURNAL Journal,
                _Inout_ PIRP Irp,
                _Inout_ PNTFS_USN_READ Read)
{
    ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.OutputBufferLength;
    PUCHAR Out;
    ULONG Copied;
    USN Next;

    ASSERT(Irp->MdlAddress != NULL);
    ASSERT(Length >= sizeof(USN));
    Out = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
    if (!Out)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Read->StartUsn && Read->StartUsn < Journal->FirstUsn)
    {
        *(USN*)Out = Journal->FirstUsn;
        Irp->IoStatus.Information = sizeof(USN);
        return STATUS_JOURNAL_ENTRY_DELETED;
    }
    Next = NtfsUsnCopyRecords(Journal, Read, Out + sizeof(USN), Length - sizeof(USN), &Copied);
    if (Read->BytesToWaitFor && !Copied && Next >= Journal->NextUsn)
    {
        Read->WaitFrom = Next;
        return STATUS_PENDING;
    }
    *(USN*)Out = Next;
    Irp->IoStatus.Information = sizeof(USN) + Copied;
    return STATUS_SUCCESS;
}

static
VOID
NtfsUsnRetryReadLocked(_In_ PVolumeContextBlock VolCB,
                       _Inout_ PIRP Irp,
                       _Inout_ PLIST_ENTRY Completed)
{
    PNTFS_USN_READ Read = Irp->Tail.Overlay.DriverContext[0];
    PNTFS_USN_JOURNAL Journal = VolCB->UsnJournal;
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    ASSERT(Read != NULL);
    ASSERT(Journal && Journal->JournalId == Read->UsnJournalId);
    if (ReadBooleanAcquire(&NtfsGetFileContext(FileObject)->CleanupComplete))
        Irp->IoStatus.Status = STATUS_CANCELLED;
    else
        Irp->IoStatus.Status = NtfsVolumeHandleStatus(VolCB, FileObject, STATUS_VOLUME_DISMOUNTED, FALSE);
    if (NT_SUCCESS(Irp->IoStatus.Status))
        Irp->IoStatus.Status = NtfsUsnFillRead(Journal, Irp, Read);
    if (Irp->IoStatus.Status == STATUS_PENDING)
    {
        NtfsUsnQueueReadLocked(VolCB, Irp, Completed);
    }
    else
    {
        InsertTailList(Completed, &Irp->Tail.Overlay.ListEntry);
    }
}

/* Takes the waiters the journal's growth satisfied; they are completed once the journal lock is dropped */
static
VOID
NtfsUsnCollectWaiters(_In_ PVolumeContextBlock VolCB,
                      _In_ PNTFS_USN_JOURNAL Journal,
                      _Inout_ PLIST_ENTRY Completed)
{
    NTFS_USN_PEEK Peek;
    PIRP Irp;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    RtlZeroMemory(&Peek, sizeof(Peek));
    Peek.NextUsn = Journal->NextUsn;
    while ((Irp = IoCsqRemoveNextIrp(&VolCB->UsnWaitQueue, &Peek)) != NULL)
    {
        NtfsUsnRetryReadLocked(VolCB, Irp, Completed);
    }
}

static
VOID
NtfsUsnCompleteWaiters(_Inout_ PLIST_ENTRY Completed)
{
    while (!IsListEmpty(Completed))
    {
        PIRP Irp = CONTAINING_RECORD(RemoveHeadList(Completed), IRP, Tail.Overlay.ListEntry);

        NtfsUsnCompleteWait(Irp, Irp->IoStatus.Status);
    }
}

static
VOID
NtfsUsnCollectFailedWaitersLocked(_In_ PVolumeContextBlock VolCB,
                                  _In_opt_ PNTFS_USN_PEEK Peek,
                                  _In_ NTSTATUS Status,
                                  _Inout_ PLIST_ENTRY Completed)
{
    PIRP Irp;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    ASSERT(!NT_SUCCESS(Status));
    while ((Irp = IoCsqRemoveNextIrp(&VolCB->UsnWaitQueue, Peek)) != NULL)
    {
        Irp->IoStatus.Status = Status;
        InsertTailList(Completed, &Irp->Tail.Overlay.ListEntry);
    }
}

/*
 * A record carries the reasons the file gathered since its last close record.
 * Only a change that adds a reason writes one; FILE_DELETE and HARD_LINK_CHANGE
 * wait for the close record, and RENAME_OLD_NAME belongs to its own record only.
 */
static
USN
NtfsUsnCloseLocked(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PNTFS_USN_JOURNAL Journal,
                   _In_ PNTFS_USN_IDENTITY Identity,
                   _In_ BOOLEAN Forced);

static
VOID
NtfsUsnPostLocked(_In_ PVolumeContextBlock VolCB,
                  _Inout_ PNTFS_USN_JOURNAL Journal,
                  _In_ PNTFS_USN_IDENTITY Identity,
                  _In_ ULONG Reason,
                  _In_opt_ PNTFS_USN_LINK Link)
{
    PNTFS_USN_FILE File;
    ULONG Combined;
    USN Usn;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    ASSERT(Reason != 0);
    ASSERT(!(Reason & USN_REASON_CLOSE));
    File = NtfsUsnReferenceFile(Journal, Identity->FileReference);
    if (!File)
        return;
    Combined = File->Reason | Reason;
    if ((Reason & USN_REASON_HARD_LINK_CHANGE) && Link && Link->Name)
    {
        NTFS_USN_IDENTITY Named = *Identity;

        /* A new link closes the file's reasons at once, under its name and with the attributes from before it */
        NtfsUsnClearLink(File);
        File->Reason = Combined;
        Named.ParentReference = Link->ParentReference;
        Named.Name = *Link->Name;
        if (Link->FileAttributes)
            Named.FileAttributes = Link->FileAttributes;
        NtfsUsnCloseLocked(VolCB, Journal, &Named, FALSE);
        return;
    }
    if (!(Reason & ~NTFS_USN_NO_RECORD))
    {
        File->Reason = Combined;
        if (Link && Link->Name && Link->Name->Length != 0)
        {
            PWCHAR Name = ExAllocatePoolWithTag(PagedPool, Link->Name->Length, TAG_NTFS_USN);

            NtfsUsnClearLink(File);
            if (Name)
            {
                RtlCopyMemory(Name, Link->Name->Buffer, Link->Name->Length);
                File->LinkName.Buffer = Name;
                File->LinkName.Length = File->LinkName.MaximumLength = Link->Name->Length;
                File->LinkParent = Link->ParentReference;
            }
        }
        return;
    }
    if (Combined == File->Reason)
        return;
    if (Link && Link->Name)
    {
        NTFS_USN_IDENTITY Named = *Identity;

        Named.ParentReference = Link->ParentReference;
        Named.Name = *Link->Name;
        Usn = NtfsUsnAppendLocked(VolCB, Journal, &Named, Combined);
    }
    else
    {
        Usn = NtfsUsnAppendLocked(VolCB, Journal, Identity, Combined);
    }
    if (Usn < 0)
        return;
    File->Usn = Usn;
    File->Reason = Combined & ~USN_REASON_RENAME_OLD_NAME;
}

/* Writes the close record; Forced writes it even when the file gathered no reason */
static
USN
NtfsUsnCloseLocked(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PNTFS_USN_JOURNAL Journal,
                   _In_ PNTFS_USN_IDENTITY Identity,
                   _In_ BOOLEAN Forced)
{
    PNTFS_USN_FILE File = NtfsUsnFindFile(Journal, Identity->FileReference);
    BOOLEAN Created = File == NULL;
    NTFS_USN_IDENTITY Named = *Identity;
    ULONG Reason;
    USN Usn;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    if (!File && Forced)
        File = NtfsUsnReferenceFile(Journal, Identity->FileReference);
    if (!File || (!File->Reason && !Forced))
        return -1;
    if (File->LinkName.Length != 0)
    {
        Named.ParentReference = File->LinkParent;
        Named.Name = File->LinkName;
    }
    Reason = File->Reason | USN_REASON_CLOSE;
    Usn = NtfsUsnAppendLocked(VolCB, Journal, &Named, Reason);
    if (Usn < 0 && Forced)
    {
        if (Created)
            NtfsUsnFreeFile(File);
        return Usn;
    }
    NtfsUsnClearLink(File);
    File->Reason = 0;
    if (Usn >= 0)
        File->Usn = Usn;
    if (Reason & USN_REASON_FILE_DELETE)
        NtfsUsnFreeFile(File);
    return Usn;
}

/* The caller holds the metadata lock; the name stays valid while it does */
static
NTSTATUS
NtfsUsnGetIdentity(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB,
                   _Out_ PNTFS_USN_IDENTITY Identity)
{
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    NtfsFileBasicInformation Basic;

    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    if (ReadBooleanAcquire(&VolCB->Dismounted))
        return STATUS_VOLUME_DISMOUNTED;
    RtlZeroMemory(Identity, sizeof(*Identity));
    if (!FileCB->FileRec || FileCB->IsVolumeOpen)
        return STATUS_INVALID_PARAMETER;
    Identity->FileReference = NtfsFileRecordGetReference(FileCB->FileRec);
    if (NT_SUCCESS(NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Basic)))
        Identity->FileAttributes = Basic.FileAttributes;
    if (Lcb && Lcb->ParentScb)
    {
        Identity->ParentReference =
            CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference;
        Identity->Name = Lcb->FileName;
    }
    else
    {
        ULONG Context = 0;

        if (!NT_SUCCESS(NtfsMasterFileTableEnumerateLinks(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                          FileCB->FileRec,
                                                          &Context,
                                                          &Identity->ParentReference,
                                                          &Identity->Name)))
        {
            return STATUS_INVALID_PARAMETER;
        }
    }
    return Identity->Name.Length ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

VOID
NtfsUsnPostChange(_In_ PVolumeContextBlock VolCB,
                  _In_ PFileContextBlock FileCB,
                  _In_ ULONG Reason,
                  _In_opt_ PNTFS_USN_LINK Link)
{
    NTFS_USN_IDENTITY Identity;
    LIST_ENTRY Completed;
    BOOLEAN Acquired;
    BOOLEAN Locked;

    if (!Reason || !NtfsUsnActive(VolCB) || !VolCB->DiskVolume)
        return;
    InitializeListHead(&Completed);
    KeEnterCriticalRegion();
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Locked = NtfsLockOpenLinks(VolCB);
    if (NT_SUCCESS(NtfsUsnGetIdentity(VolCB, FileCB, &Identity)))
    {
        ExAcquireFastMutex(&VolCB->UsnMutex);
        if (VolCB->UsnJournal)
        {
            NtfsUsnPostLocked(VolCB, VolCB->UsnJournal, &Identity, Reason, Link);
            NtfsUsnCollectWaiters(VolCB, VolCB->UsnJournal, &Completed);
        }
        ExReleaseFastMutex(&VolCB->UsnMutex);
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);
    KeLeaveCriticalRegion();
    NtfsUsnCompleteWaiters(&Completed);
}


ULONG
NtfsUsnWriteReason(_In_ PFileContextBlock FileCB,
                   _In_ LONGLONG Offset,
                   _In_ ULONG Length,
                   _In_ LONGLONG OldSize)
{
    BOOLEAN Named = FileCB->RequestedStream && FileCB->RequestedStream[0];
    ULONG Reason = 0;

    if (Length == 0 || FileCB->RequestedType != TypeData)
        return 0;
    if (Offset < OldSize)
        Reason |= Named ? USN_REASON_NAMED_DATA_OVERWRITE : USN_REASON_DATA_OVERWRITE;
    if (Offset + (LONGLONG)Length > OldSize)
        Reason |= Named ? USN_REASON_NAMED_DATA_EXTEND : USN_REASON_DATA_EXTEND;
    return Reason;
}

ULONG
NtfsUsnSizeReason(_In_ PFileContextBlock FileCB,
                  _In_ LONGLONG NewSize,
                  _In_ LONGLONG OldSize)
{
    BOOLEAN Named = FileCB->RequestedStream && FileCB->RequestedStream[0];

    if (FileCB->RequestedType != TypeData || NewSize == OldSize)
        return 0;
    if (NewSize > OldSize)
        return Named ? USN_REASON_NAMED_DATA_EXTEND : USN_REASON_DATA_EXTEND;
    return Named ? USN_REASON_NAMED_DATA_TRUNCATION : USN_REASON_DATA_TRUNCATION;
}

/* A delete leaves its reason for the close record; LastLink tells a file delete from a link delete */
VOID
NtfsUsnNoteDelete(_In_ PVolumeContextBlock VolCB,
                  _In_ ULONGLONG FileReference,
                  _In_ BOOLEAN LastLink)
{
    if (!NtfsUsnActive(VolCB))
        return;
    ExAcquireFastMutex(&VolCB->UsnMutex);
    if (VolCB->UsnJournal)
    {
        PNTFS_USN_FILE File = NtfsUsnReferenceFile(VolCB->UsnJournal, FileReference);

        if (File)
            File->Reason |= LastLink ? USN_REASON_FILE_DELETE : USN_REASON_HARD_LINK_CHANGE;
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
}

/* Taken before cleanup can delete the file; the close record is written from this copy */
PVOID
NtfsUsnCaptureClose(_In_ PVolumeContextBlock VolCB,
                    _In_ PFileContextBlock FileCB)
{
    PNTFS_USN_CLOSE Close = NULL;
    NTFS_USN_IDENTITY Identity;
    ULONGLONG JournalId = 0;
    BOOLEAN Acquired;
    BOOLEAN Locked;

    if (!NtfsUsnActive(VolCB) || !VolCB->DiskVolume || !FileCB->StreamCB)
        return NULL;
    ExAcquireFastMutex(&VolCB->UsnMutex);
    if (VolCB->UsnJournal && !ReadBooleanAcquire(&VolCB->Dismounted))
        JournalId = VolCB->UsnJournal->JournalId;
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (!JournalId)
        return NULL;
    KeEnterCriticalRegion();
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Locked = NtfsLockOpenLinks(VolCB);
    if (NT_SUCCESS(NtfsUsnGetIdentity(VolCB, FileCB, &Identity)))
    {
        Close = ExAllocatePoolWithTag(PagedPool,
                                      FIELD_OFFSET(NTFS_USN_CLOSE, Buffer) + Identity.Name.Length,
                                      TAG_NTFS_USN);
        if (Close)
        {
            Close->JournalId = JournalId;
            Close->Identity = Identity;
            RtlCopyMemory(Close->Buffer, Identity.Name.Buffer, Identity.Name.Length);
            Close->Identity.Name.Buffer = Close->Buffer;
            Close->Identity.Name.MaximumLength = Identity.Name.Length;
        }
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);
    KeLeaveCriticalRegion();
    return Close;
}

/* The close record goes out once no handle is left on any stream of the file */
VOID
NtfsUsnFinishClose(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB,
                   _In_opt_ PVOID Captured)
{
    PNTFS_USN_CLOSE Close = Captured;
    LIST_ENTRY Completed;
    BOOLEAN Open = FALSE;

    if (!Close)
        return;
    InitializeListHead(&Completed);
    if (FileCB->StreamCB)
    {
        ULONGLONG FileReference = FileCB->StreamCB->FileReference;
        PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
        PLIST_ENTRY Entry;

        NtfsLockStreamBucket(VolCB, FileReference);
        for (Entry = Bucket->Flink; Entry != Bucket && !Open; Entry = Entry->Flink)
        {
            PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

            Open = Stream->FileReference == FileReference && ReadAcquire(&Stream->UncleanCount) != 0;
        }
        NtfsUnlockStreamBucket(VolCB, FileReference);
    }
    if (!Open)
    {
        ExAcquireFastMutex(&VolCB->UsnMutex);
        if (VolCB->UsnJournal && VolCB->UsnJournal->JournalId == Close->JournalId &&
            !ReadBooleanAcquire(&VolCB->Dismounted))
        {
            (void)NtfsUsnCloseLocked(VolCB, VolCB->UsnJournal, &Close->Identity, FALSE);
            NtfsUsnCollectWaiters(VolCB, VolCB->UsnJournal, &Completed);
        }
        ExReleaseFastMutex(&VolCB->UsnMutex);
    }
    ExFreePoolWithTag(Close, TAG_NTFS_USN);
    NtfsUsnCompleteWaiters(&Completed);
}

static
NTSTATUS
NtfsUsnCaptureInput(_In_ PIRP Irp,
                    _In_ PIO_STACK_LOCATION IrpSp,
                    _Out_writes_bytes_(Length) PVOID Destination,
                    _In_ ULONG Length)
{
    PVOID Input = IrpSp->Parameters.FileSystemControl.Type3InputBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(Destination, Length);
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Input, Length, sizeof(UCHAR));
        RtlCopyMemory(Destination, Input, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* The output of the METHOD_NEITHER requests is written through an MDL the IRP's completion releases */
static
NTSTATUS
NtfsUsnLockOutput(_Inout_ PIRP Irp,
                  _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    ASSERT(Irp->MdlAddress == NULL);
    if (Length == 0)
        return STATUS_SUCCESS;
    if (!Irp->UserBuffer)
        return STATUS_INVALID_USER_BUFFER;
    Mdl = IoAllocateMdl(Irp->UserBuffer, Length, FALSE, FALSE, Irp);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, Irp->RequestorMode, IoWriteAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_INVALID_USER_BUFFER;
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ASSERT(Irp->MdlAddress == Mdl);
        Irp->MdlAddress = NULL;
        IoFreeMdl(Mdl);
    }
    return Status;
}

static
PUCHAR
NtfsUsnOutput(_In_ PIRP Irp)
{
    ASSERT(Irp->MdlAddress != NULL);
    return MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
}

static
NTSTATUS
NtfsUsnVolumeStatus(_In_ PVolumeContextBlock VolCB,
                    _In_ PIO_STACK_LOCATION IrpSp)
{
    NTSTATUS LockedStatus = STATUS_VOLUME_DISMOUNTED;

    switch (IrpSp->Parameters.FileSystemControl.FsControlCode)
    {
        case FSCTL_CREATE_USN_JOURNAL:
            LockedStatus = STATUS_VOLUME_NOT_UPGRADED;
            break;
        case FSCTL_READ_USN_JOURNAL:
            LockedStatus = STATUS_JOURNAL_NOT_ACTIVE;
            break;
    }
    return NtfsVolumeHandleStatus(VolCB, IrpSp->FileObject, LockedStatus, FALSE);
}

static
NTSTATUS
NtfsUsnVolumeBytes(_In_ PVolumeContextBlock VolCB,
                   _In_ PIO_STACK_LOCATION IrpSp,
                   _Out_ PULONGLONG Bytes)
{
    NTSTATUS Status;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsUsnVolumeStatus(VolCB, IrpSp);
    if (NT_SUCCESS(Status) && NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        Status = STATUS_MEDIA_WRITE_PROTECTED;
    if (NT_SUCCESS(Status))
        *Bytes = NtfsVolumeGetClustersInVolume(VolCB->DiskVolume) *
                 NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume) *
                 NtfsVolumeGetBytesPerSector(VolCB->DiskVolume);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

static
VOID
NtfsUsnJournalSize(_In_ ULONGLONG VolumeBytes,
                   _In_ ULONGLONG RequestMaximum,
                   _In_ ULONGLONG RequestDelta,
                   _Out_ PULONGLONG Maximum,
                   _Out_ PULONGLONG Delta)
{
    if (VolumeBytes < NTFS_USN_GIB)
    {
        *Maximum = 4 * NTFS_USN_SIZE_UNIT;
        *Delta = NTFS_USN_SIZE_UNIT;
    }
    else if (RequestMaximum == 0 || RequestMaximum == 128 * NTFS_USN_SIZE_UNIT)
    {
        *Maximum = VolumeBytes < 8 * NTFS_USN_GIB ? 8 * NTFS_USN_SIZE_UNIT :
                   VolumeBytes < 16 * NTFS_USN_GIB ? 16 * NTFS_USN_SIZE_UNIT : 128 * NTFS_USN_SIZE_UNIT;
        *Delta = *Maximum / 4;
    }
    else
    {
        *Maximum = max(4 * NTFS_USN_SIZE_UNIT, RequestMaximum / NTFS_USN_SIZE_UNIT * NTFS_USN_SIZE_UNIT);
        *Delta = max(NTFS_USN_SIZE_UNIT, min(RequestDelta, *Maximum / 4) / NTFS_USN_SIZE_UNIT * NTFS_USN_SIZE_UNIT);
    }
    ASSERT(*Delta != 0 && *Delta <= *Maximum / 4);
}

static
NTSTATUS
NtfsUsnJournalStatusLocked(_In_ PVolumeContextBlock VolCB,
                           _In_ PIO_STACK_LOCATION IrpSp)
{
    NTSTATUS Status;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    Status = NtfsUsnVolumeStatus(VolCB, IrpSp);
    if (NT_SUCCESS(Status) && !VolCB->UsnJournal)
        Status = STATUS_JOURNAL_NOT_ACTIVE;
    return Status;
}

static
NTSTATUS
NtfsUsnQueryJournal(_In_ PVolumeContextBlock VolCB,
                    _Inout_ PIRP Irp,
                    _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG Length = IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    PVOID Output = Irp->AssociatedIrp.SystemBuffer;
    USN_JOURNAL_DATA_V2 Data;
    NTSTATUS Status;
    ULONG Size;

    if (Length < sizeof(USN_JOURNAL_DATA_V0) || !Output)
        return STATUS_INVALID_USER_BUFFER;
    RtlZeroMemory(&Data, sizeof(Data));
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Status = NtfsUsnJournalStatusLocked(VolCB, IrpSp);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&VolCB->UsnMutex);
        return Status;
    }
    Data.UsnJournalID = VolCB->UsnJournal->JournalId;
    Data.FirstUsn = VolCB->UsnJournal->FirstUsn;
    Data.NextUsn = VolCB->UsnJournal->NextUsn;
    Data.LowestValidUsn = 0;
    Data.MaxUsn = NTFS_USN_MAX_USN;
    Data.MaximumSize = VolCB->UsnJournal->MaximumSize;
    Data.AllocationDelta = VolCB->UsnJournal->AllocationDelta;
    ExReleaseFastMutex(&VolCB->UsnMutex);
    Data.MinSupportedMajorVersion = 2;
    Data.MaxSupportedMajorVersion = 4;
    Size = Length >= sizeof(USN_JOURNAL_DATA_V2) ? sizeof(USN_JOURNAL_DATA_V2) :
           Length >= sizeof(USN_JOURNAL_DATA_V1) ? sizeof(USN_JOURNAL_DATA_V1) : sizeof(USN_JOURNAL_DATA_V0);
    RtlCopyMemory(Output, &Data, Size);
    Irp->IoStatus.Information = Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnCreateJournal(_In_ PVolumeContextBlock VolCB,
                     _Inout_ PIRP Irp,
                     _In_ PIO_STACK_LOCATION IrpSp)
{
    CREATE_USN_JOURNAL_DATA Create;
    PNTFS_USN_JOURNAL Journal;
    ULONGLONG Bytes, Maximum, Delta;
    LARGE_INTEGER Now;
    NTSTATUS Status;
    ULONG Index;

    if (IrpSp->Parameters.FileSystemControl.InputBufferLength < sizeof(Create))
        return STATUS_INVALID_PARAMETER;
    Status = NtfsUsnCaptureInput(Irp, IrpSp, &Create, sizeof(Create));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsUsnVolumeBytes(VolCB, IrpSp, &Bytes);
    if (!NT_SUCCESS(Status))
        return Status;
    NtfsUsnJournalSize(Bytes, Create.MaximumSize, Create.AllocationDelta, &Maximum, &Delta);

    Journal = ExAllocatePoolZero(PagedPool, sizeof(*Journal), TAG_NTFS_USN);
    if (!Journal)
        return STATUS_INSUFFICIENT_RESOURCES;
    InitializeListHead(&Journal->Pages);
    for (Index = 0; Index < NTFS_USN_FILE_BUCKETS; Index++)
        InitializeListHead(&Journal->Files[Index]);
    Journal->MaximumSize = Maximum;
    Journal->AllocationDelta = Delta;

    ExAcquireFastMutex(&VolCB->UsnMutex);
    Status = NtfsUsnVolumeStatus(VolCB, IrpSp);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&VolCB->UsnMutex);
        NtfsUsnFreeJournal(Journal);
        return Status;
    }
    KeQuerySystemTime(&Now);
    Journal->JournalId = max((ULONGLONG)Now.QuadPart, VolCB->UsnLastJournalId + 1);
    if (VolCB->UsnJournal)
    {
        VolCB->UsnJournal->MaximumSize = Maximum;
        VolCB->UsnJournal->AllocationDelta = Delta;
        NtfsUsnTrim(VolCB->UsnJournal);
    }
    else
    {
        VolCB->UsnLastJournalId = Journal->JournalId;
        InterlockedExchangePointer((PVOID volatile *)&VolCB->UsnJournal, Journal);
        Journal = NULL;
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (Journal)
        NtfsUsnFreeJournal(Journal);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnDeleteJournal(_In_ PVolumeContextBlock VolCB,
                     _Inout_ PIRP Irp,
                     _In_ PIO_STACK_LOCATION IrpSp)
{
    PDELETE_USN_JOURNAL_DATA Delete = Irp->AssociatedIrp.SystemBuffer;
    LIST_ENTRY Completed;
    PNTFS_USN_JOURNAL Journal = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    if (IrpSp->Parameters.FileSystemControl.InputBufferLength <
            RTL_SIZEOF_THROUGH_FIELD(DELETE_USN_JOURNAL_DATA, DeleteFlags) ||
        !Delete)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Delete->DeleteFlags & ~USN_DELETE_VALID_FLAGS)
        return STATUS_INVALID_PARAMETER;
    InitializeListHead(&Completed);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Status = NtfsUsnJournalStatusLocked(VolCB, IrpSp);
    if (NT_SUCCESS(Status))
    {
        if (VolCB->UsnJournal->JournalId != Delete->UsnJournalID)
            Status = STATUS_INVALID_PARAMETER;
        else if (Delete->DeleteFlags & USN_DELETE_FLAG_DELETE)
        {
            Journal = InterlockedExchangePointer((PVOID volatile *)&VolCB->UsnJournal, NULL);
            NtfsUsnCollectFailedWaitersLocked(VolCB, NULL, STATUS_JOURNAL_DELETE_IN_PROGRESS, &Completed);
        }
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (Journal)
    {
        NtfsUsnCompleteWaiters(&Completed);
        NtfsUsnFreeJournal(Journal);
    }
    return Status;
}

/* A read may only start on a record, or anywhere past the last one of its page */
static
BOOLEAN
NtfsUsnIsRecordStart(_In_ PNTFS_USN_JOURNAL Journal,
                     _In_ USN Usn)
{
    PNTFS_USN_PAGE Page = NtfsUsnFindPage(Journal, Usn);
    ULONG Target = (ULONG)(Usn & (USN_PAGE_SIZE - 1));
    ULONG Offset = 0;

    if (!Page)
        return FALSE;
    while (Offset < Page->Used)
    {
        PUSN_RECORD_V2 Record = (PUSN_RECORD_V2)&Page->Data[Offset];

        if (Offset == Target)
            return TRUE;
        ASSERT(Record->RecordLength != 0);
        Offset += Record->RecordLength;
    }
    return Target >= Page->Used;
}

static
NTSTATUS
NtfsUsnReadJournal(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PIRP Irp,
                   _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG InputLength = IrpSp->Parameters.FileSystemControl.InputBufferLength;
    ULONG Length = IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    READ_USN_JOURNAL_DATA_V1 Input;
    PNTFS_USN_READ Read;
    LIST_ENTRY Completed;
    NTSTATUS Status;
    USHORT Version = 2;

    if (InputLength < sizeof(READ_USN_JOURNAL_DATA_V0))
        return STATUS_INVALID_PARAMETER;
    Status = NtfsUsnCaptureInput(Irp, IrpSp, &Input, min(InputLength, (ULONG)sizeof(Input)));
    if (!NT_SUCCESS(Status))
        return Status;
    if (InputLength >= sizeof(READ_USN_JOURNAL_DATA_V1))
    {
        Status = NtfsUsnSelectVersion(Input.MinMajorVersion, Input.MaxMajorVersion, &Version);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Input.StartUsn < 0)
        return STATUS_INVALID_PARAMETER;
    if (Length < sizeof(USN))
        return STATUS_BUFFER_TOO_SMALL;
    Read = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Read), TAG_NTFS_USN);
    if (!Read)
        return STATUS_INSUFFICIENT_RESOURCES;
    Read->StartUsn = Input.StartUsn;
    Read->WaitFrom = Input.StartUsn;
    Read->ReasonMask = Input.ReasonMask;
    Read->ReturnOnlyOnClose = Input.ReturnOnlyOnClose;
    Read->BytesToWaitFor = Input.BytesToWaitFor;
    if (Input.BytesToWaitFor && Input.Timeout && BooleanFlagOn(IrpSp->FileObject->Flags, FO_SYNCHRONOUS_IO))
        Read->BytesToWaitFor = 1;
    Read->UsnJournalId = Input.UsnJournalID;
    Read->Version = Version;
    Status = NtfsUsnLockOutput(Irp, Length);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Read, TAG_NTFS_USN);
        return Status;
    }

    InitializeListHead(&Completed);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    if (ReadBooleanAcquire(&NtfsGetFileContext(IrpSp->FileObject)->CleanupComplete))
        Status = STATUS_CANCELLED;
    else
        Status = NtfsUsnJournalStatusLocked(VolCB, IrpSp);
    if (NT_SUCCESS(Status))
    {
        PNTFS_USN_JOURNAL Journal = VolCB->UsnJournal;

        if (Journal->JournalId != Read->UsnJournalId)
            Status = STATUS_INVALID_PARAMETER;
        else if (Read->StartUsn >= Journal->FirstUsn && Read->StartUsn < Journal->NextUsn &&
                 (Read->StartUsn % sizeof(LONGLONG) != 0 || !NtfsUsnIsRecordStart(Journal, Read->StartUsn)))
            Status = STATUS_INVALID_PARAMETER;
        else
            Status = NtfsUsnFillRead(Journal, Irp, Read);
    }
    if (Status == STATUS_PENDING)
    {
        Irp->Tail.Overlay.DriverContext[0] = Read;
        IoMarkIrpPending(Irp);
        NtfsUsnQueueReadLocked(VolCB, Irp, &Completed);
        ExReleaseFastMutex(&VolCB->UsnMutex);
        NtfsUsnCompleteWaiters(&Completed);
        return STATUS_PENDING;
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
    ExFreePoolWithTag(Read, TAG_NTFS_USN);
    return Status;
}

static
BOOLEAN
NtfsUsnEnumerable(_In_ const FileRecordHeader *Header,
                  _In_ ULONGLONG Number)
{
    return Number > NTFS_LAST_RESERVED_FILE_RECORD &&
           (Header->Flags & FR_IN_USE) &&
           !(Header->Flags & FR_IS_EXTENSION) &&
           Header->BaseFileRecord == 0;
}

static
NTSTATUS
NtfsUsnEnumData(_In_ PVolumeContextBlock VolCB,
                _Inout_ PIRP Irp,
                _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG InputLength = IrpSp->Parameters.FileSystemControl.InputBufferLength;
    ULONG Length = IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    PNtfsMasterFileTable Mft = NULL;
    NtfsVolumeInformation Information;
    MFT_ENUM_DATA_V1 Input;
    PUCHAR RawRecord = NULL;
    PUCHAR Output;
    ULONGLONG Number, Count, Next;
    ULONG Used = sizeof(ULONGLONG);
    NTSTATUS Status;
    USHORT Version = 2;
    BOOLEAN Found = FALSE;

    if (InputLength < sizeof(MFT_ENUM_DATA_V0))
        return STATUS_INVALID_PARAMETER;
    Status = NtfsUsnCaptureInput(Irp, IrpSp, &Input, min(InputLength, (ULONG)sizeof(Input)));
    if (!NT_SUCCESS(Status))
        return Status;
    if (InputLength >= sizeof(MFT_ENUM_DATA_V1))
    {
        Status = NtfsUsnSelectVersion(Input.MinMajorVersion, Input.MaxMajorVersion, &Version);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Length < sizeof(ULONGLONG))
        return STATUS_BUFFER_TOO_SMALL;
    Status = NtfsUsnLockOutput(Irp, Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Output = NtfsUsnOutput(Irp);
    if (!Output)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsUsnVolumeStatus(VolCB, IrpSp);
    if (NT_SUCCESS(Status))
    {
        Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
        Status = Mft ? NtfsVolumeQueryInformation(VolCB->DiskVolume, &Information) : STATUS_INVALID_DEVICE_STATE;
    }
    if (NT_SUCCESS(Status) && Information.BytesPerFileRecordSegment == 0)
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (NT_SUCCESS(Status))
    {
        RawRecord = ExAllocatePoolWithTag(PagedPool, Information.BytesPerFileRecordSegment, TAG_NTFS_USN);
        if (!RawRecord)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    Count = NT_SUCCESS(Status) ? Information.MftValidDataLength / Information.BytesPerFileRecordSegment : 0;
    Number = max(Input.StartFileReferenceNumber & 0x0000FFFFFFFFFFFFULL, NTFS_LAST_RESERVED_FILE_RECORD + 1ULL);
    Next = Count;
    for (; NT_SUCCESS(Status) && Number < Count; Number++)
    {
        const FileRecordHeader *Header = (const FileRecordHeader *)RawRecord;
        ULONG RecordLength = Information.BytesPerFileRecordSegment;
        ULONGLONG Returned = 0;
        PNtfsFileRecord File = NULL;
        NTFS_USN_IDENTITY Identity;
        NtfsFileBasicInformation Basic;
        ULONG Context = 0;
        ULONG OutLength;
        USN Usn = 0;

        if (!NT_SUCCESS(NtfsMasterFileTableReadFileRecord(Mft, Number, &Returned, RawRecord, &RecordLength)) ||
            (Returned & 0x0000FFFFFFFFFFFFULL) != Number ||
            RecordLength < sizeof(FileRecordHeader) ||
            !NtfsUsnEnumerable(Header, Number))
        {
            continue;
        }
        if (!NT_SUCCESS(NtfsMasterFileTableGetFileRecordByReference(Mft,
                                                                    Number | ((ULONGLONG)Header->SequenceNumber << 48),
                                                                    &File)))
        {
            continue;
        }
        RtlZeroMemory(&Identity, sizeof(Identity));
        Identity.FileReference = NtfsFileRecordGetReference(File);
        if (NT_SUCCESS(NtfsFileRecordGetBasicInformation(File, &Basic)))
            Identity.FileAttributes = Basic.FileAttributes;
        if (!NT_SUCCESS(NtfsMasterFileTableEnumerateLinks(Mft, File, &Context, &Identity.ParentReference,
                                                          &Identity.Name)) ||
            Identity.Name.Length == 0)
        {
            NtfsFileRecordDestroy(File);
            continue;
        }
        ExAcquireFastMutex(&VolCB->UsnMutex);
        if (VolCB->UsnJournal)
        {
            PNTFS_USN_FILE Entry = NtfsUsnFindFile(VolCB->UsnJournal, Identity.FileReference);

            if (Entry)
                Usn = Entry->Usn;
        }
        ExReleaseFastMutex(&VolCB->UsnMutex);
        if (Usn < Input.LowUsn || Usn > Input.HighUsn)
        {
            NtfsFileRecordDestroy(File);
            continue;
        }
        Found = TRUE;
        OutLength = NtfsUsnRecordLength(Version, Identity.Name.Length);
        if (OutLength > Length - Used)
        {
            NtfsFileRecordDestroy(File);
            Next = Number;
            break;
        }
        NtfsUsnEmitRecord(Output + Used, OutLength, Version, &Identity, Usn, 0, 0);
        Used += OutLength;
        NtfsFileRecordDestroy(File);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (RawRecord)
        ExFreePoolWithTag(RawRecord, TAG_NTFS_USN);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Found)
        return STATUS_END_OF_FILE;
    *(PULONGLONG)Output = Next;
    Irp->IoStatus.Information = Used;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnReadFileData(_In_ PVolumeContextBlock VolCB,
                    _In_ PFileContextBlock FileCB,
                    _Inout_ PIRP Irp,
                    _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG Length = IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    NTFS_USN_IDENTITY Identity;
    READ_FILE_USN_DATA Input;
    NTSTATUS Status;
    PUCHAR Output;
    BOOLEAN Acquired;
    BOOLEAN Locked;
    USHORT Version = 2;

    if (IrpSp->Parameters.FileSystemControl.InputBufferLength >= sizeof(Input))
    {
        Status = NtfsUsnCaptureInput(Irp, IrpSp, &Input, sizeof(Input));
        if (!NT_SUCCESS(Status))
            return Status;
        Status = NtfsUsnSelectVersion(Input.MinMajorVersion, Input.MaxMajorVersion, &Version);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = NtfsUsnLockOutput(Irp, Length);
    if (!NT_SUCCESS(Status))
        return Status;

    KeEnterCriticalRegion();
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Locked = NtfsLockOpenLinks(VolCB);
    Status = NtfsUsnGetIdentity(VolCB, FileCB, &Identity);
    if (!NT_SUCCESS(Status))
        goto Unlock;
    if (Length < NtfsUsnRecordLength(Version, Identity.Name.Length))
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else if (!(Output = NtfsUsnOutput(Irp)))
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        USN Usn = 0;

        ExAcquireFastMutex(&VolCB->UsnMutex);
        if (VolCB->UsnJournal)
        {
            PNTFS_USN_FILE Entry = NtfsUsnFindFile(VolCB->UsnJournal, Identity.FileReference);

            if (Entry)
                Usn = Entry->Usn;
        }
        ExReleaseFastMutex(&VolCB->UsnMutex);
        NtfsUsnEmitRecord(Output, NtfsUsnRecordLength(Version, Identity.Name.Length), Version, &Identity, Usn, 0, 0);
        Irp->IoStatus.Information = NtfsUsnRecordLength(Version, Identity.Name.Length);
    }
Unlock:
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
NtfsUsnWriteCloseRecord(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _Inout_ PIRP Irp,
                        _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG Length = IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    NTFS_USN_IDENTITY Identity;
    LIST_ENTRY Completed;
    NTSTATUS Status;
    PUCHAR Output;
    BOOLEAN Acquired;
    BOOLEAN Locked;

    if (Length < sizeof(USN))
        return STATUS_BUFFER_TOO_SMALL;
    Status = NtfsUsnLockOutput(Irp, Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Output = NtfsUsnOutput(Irp);
    if (!Output)
        return STATUS_INSUFFICIENT_RESOURCES;

    InitializeListHead(&Completed);
    KeEnterCriticalRegion();
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Locked = NtfsLockOpenLinks(VolCB);
    Status = NtfsUsnGetIdentity(VolCB, FileCB, &Identity);
    if (NT_SUCCESS(Status))
    {
        ExAcquireFastMutex(&VolCB->UsnMutex);
        Status = NtfsUsnJournalStatusLocked(VolCB, IrpSp);
        if (NT_SUCCESS(Status))
        {
            USN Usn = NtfsUsnCloseLocked(VolCB, VolCB->UsnJournal, &Identity, TRUE);

            if (Usn < 0)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
            else
            {
                *(USN*)Output = Usn;
                Irp->IoStatus.Information = sizeof(USN);
            }
            NtfsUsnCollectWaiters(VolCB, VolCB->UsnJournal, &Completed);
        }
        ExReleaseFastMutex(&VolCB->UsnMutex);
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);
    KeLeaveCriticalRegion();
    NtfsUsnCompleteWaiters(&Completed);
    return Status;
}

/* Completes the IRP unless a read is left waiting */
NTSTATUS
NtfsUsnFileSystemControl(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                         _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PVolumeContextBlock VolCB = VolumeDeviceObject->DeviceExtension;
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    ULONG Code = IrpSp->Parameters.FileSystemControl.FsControlCode;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    if (VolumeDeviceObject == NtfsDiskFileSystemDeviceObject || !VolCB || !FileCB)
        Status = STATUS_INVALID_DEVICE_REQUEST;
    else if (ReadBooleanAcquire(&VolCB->Dismounted) || !VolCB->DiskVolume)
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (Code == FSCTL_QUERY_USN_JOURNAL)
        Status = NtfsUsnQueryJournal(VolCB, Irp, IrpSp);
    else if (Code == FSCTL_READ_FILE_USN_DATA || Code == FSCTL_WRITE_USN_CLOSE_RECORD)
        Status = FileCB->IsVolumeOpen || !FileCB->FileRec ? STATUS_INVALID_PARAMETER :
                 Code == FSCTL_READ_FILE_USN_DATA ? NtfsUsnReadFileData(VolCB, FileCB, Irp, IrpSp) :
                                                    NtfsUsnWriteCloseRecord(VolCB, FileCB, Irp, IrpSp);
    else if (!FileCB->IsVolumeOpen)
        Status = STATUS_INVALID_PARAMETER;
    else if (Code == FSCTL_CREATE_USN_JOURNAL)
        Status = NtfsUsnCreateJournal(VolCB, Irp, IrpSp);
    else if (Code == FSCTL_DELETE_USN_JOURNAL)
        Status = NtfsUsnDeleteJournal(VolCB, Irp, IrpSp);
    else if (Code == FSCTL_READ_USN_JOURNAL)
        Status = NtfsUsnReadJournal(VolCB, Irp, IrpSp);
    else if (Code == FSCTL_ENUM_USN_DATA)
        Status = NtfsUsnEnumData(VolCB, Irp, IrpSp);
    else
        Status = STATUS_INVALID_DEVICE_REQUEST;
    if (Status == STATUS_PENDING)
        return Status;
    if (!NT_SUCCESS(Status) && Status != STATUS_JOURNAL_ENTRY_DELETED)
        Irp->IoStatus.Information = 0;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

VOID
NtfsUsnCompleteVolumeReads(_In_ PVolumeContextBlock VolCB,
                           _In_ PFILE_OBJECT FileObject,
                           _In_ NTSTATUS Status)
{
    NTFS_USN_PEEK Peek;
    LIST_ENTRY Completed;

    InitializeListHead(&Completed);
    RtlZeroMemory(&Peek, sizeof(Peek));
    Peek.FileObject = FileObject;
    ExAcquireFastMutex(&VolCB->UsnMutex);
    NtfsUsnCollectFailedWaitersLocked(VolCB, &Peek, Status, &Completed);
    ExReleaseFastMutex(&VolCB->UsnMutex);
    NtfsUsnCompleteWaiters(&Completed);
}

/* Reads left waiting on a volume handle end with it */
VOID
NtfsUsnCleanupVolumeOpen(_In_ PVolumeContextBlock VolCB,
                         _In_ PFILE_OBJECT FileObject)
{
    NtfsUsnCompleteVolumeReads(VolCB, FileObject, STATUS_CANCELLED);
}

VOID
NtfsUsnDismountVolume(_Inout_ PVolumeContextBlock VolCB)
{
    PNTFS_USN_JOURNAL Journal;
    LIST_ENTRY Completed;

    InitializeListHead(&Completed);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Journal = InterlockedExchangePointer((PVOID volatile *)&VolCB->UsnJournal, NULL);
    NtfsUsnCollectFailedWaitersLocked(VolCB, NULL, STATUS_VOLUME_DISMOUNTED, &Completed);
    ExReleaseFastMutex(&VolCB->UsnMutex);
    NtfsUsnCompleteWaiters(&Completed);
    if (Journal)
        NtfsUsnFreeJournal(Journal);
}
