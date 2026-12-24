/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NTFS change journal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

#ifndef NTFS_USN_MAX_USN
#define NTFS_USN_MAX_USN 0x7fffffffffff0000LL
#endif
#define NTFS_USN_FILE_BUCKETS 256
#define NTFS_USN_V2_HEADER FIELD_OFFSET(USN_RECORD_V2, FileName)
#define NTFS_USN_V3_HEADER FIELD_OFFSET(USN_RECORD_V3, FileName)
#define NTFS_USN_ALIGN(x) (((x) + sizeof(LONGLONG) - 1) & ~(ULONG)(sizeof(LONGLONG) - 1))
#define NTFS_USN_MAX_RECORD (NTFS_USN_ALIGN(NTFS_USN_V2_HEADER + 255 * sizeof(WCHAR)))
#define NTFS_USN_NO_RECORD (USN_REASON_FILE_DELETE | USN_REASON_HARD_LINK_CHANGE)
#define TAG_NTFS_USN 'nsUN'
#define NTFS_USN_MARK_HANDLE_VALID (MARK_HANDLE_PROTECT_CLUSTERS |                    \
                                    MARK_HANDLE_TXF_SYSTEM_LOG |                      \
                                    MARK_HANDLE_NOT_TXF_SYSTEM_LOG |                  \
                                    MARK_HANDLE_REALTIME |                            \
                                    MARK_HANDLE_NOT_REALTIME |                        \
                                    MARK_HANDLE_READ_COPY |                           \
                                    MARK_HANDLE_NOT_READ_COPY |                       \
                                    MARK_HANDLE_FILTER_METADATA |                     \
                                    MARK_HANDLE_RETURN_PURGE_FAILURE |                \
                                    MARK_HANDLE_CLOUD_SYNC |                          \
                                    MARK_HANDLE_DISABLE_FILE_METADATA_OPTIMIZATION |  \
                                    MARK_HANDLE_ENABLE_USN_SOURCE_ON_PAGING_IO |      \
                                    MARK_HANDLE_SKIP_COHERENCY_SYNC_DISALLOW_WRITES)

C_ASSERT(NTFS_USN_V2_HEADER == 60);
C_ASSERT(NTFS_USN_V3_HEADER == 76);

typedef struct _NTFS_USN_PAGE
{
    LIST_ENTRY Link;
    USN Base;
    ULONG Used;
    UCHAR Data[USN_PAGE_SIZE];
} NTFS_USN_PAGE, *PNTFS_USN_PAGE;

typedef struct _NTFS_USN_FILE
{
    LIST_ENTRY HashEntry;
    ULONGLONG FileReference;
    USN Usn;
    ULONG Reason;
    ULONG SourceInfo;
    ULONGLONG LinkParent;
    UNICODE_STRING LinkName;
} NTFS_USN_FILE, *PNTFS_USN_FILE;

struct _NTFS_USN_JOURNAL
{
    ULONGLONG JournalId;
    USN FirstUsn;
    USN NextUsn;
    ULONGLONG LowestValidUsn;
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
    ULONG SourceInfo;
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
    USN CheckedUsn;
    ULONG ReasonMask;
    ULONG ReturnOnlyOnClose;
    ULONGLONG BytesToWaitFor;
    ULONGLONG UsnJournalId;
    USHORT Version;
    BOOLEAN AnyData;
    BOOLEAN StripName;
    PFILE_OBJECT FileObject;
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
        Record->SourceInfo = Identity->SourceInfo;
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
        Record->SourceInfo = Identity->SourceInfo;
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
            if (Read->FileObject == Peek->FileObject)
                return Next;
        }
        else if (Peek->NextUsn > Read->StartUsn && Read->CheckedUsn != Peek->NextUsn)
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
    if (!NT_SUCCESS(Status))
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
    UNREFERENCED_PARAMETER(Csq);
    NtfsUsnCompleteWait(Irp, STATUS_CANCELLED);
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

/* Bytes of the records a read starting at StartUsn would return */
static
ULONGLONG
NtfsUsnMatchingBytes(_In_ PNTFS_USN_JOURNAL Journal,
                     _In_ PNTFS_USN_READ Read)
{
    USN PageBase = Read->StartUsn & ~(USN)(USN_PAGE_SIZE - 1);
    ULONGLONG Total = 0;

    while (PageBase < Journal->NextUsn)
    {
        PNTFS_USN_PAGE Page = NtfsUsnFindPage(Journal, PageBase);
        ULONG Offset;

        if (!Page)
        {
            PageBase += USN_PAGE_SIZE;
            continue;
        }
        Offset = Page->Base < Journal->FirstUsn
                     ? (ULONG)(Journal->FirstUsn - Page->Base)
                     : 0;
        while (Offset < Page->Used)
        {
            PUSN_RECORD_V2 Record = (PUSN_RECORD_V2)&Page->Data[Offset];

            if (Record->RecordLength < NTFS_USN_V2_HEADER ||
                Offset + Record->RecordLength > Page->Used ||
                Record->Usn != Page->Base + Offset)
            {
                break;
            }
            if (Record->Usn >= Read->StartUsn &&
                (Record->Reason & Read->ReasonMask) &&
                (!Read->ReturnOnlyOnClose || (Record->Reason & USN_REASON_CLOSE)))
            {
                Total += NtfsUsnRecordLength(Read->Version,
                                             Read->StripName ? 0 : Record->FileNameLength);
            }
            Offset += Record->RecordLength;
        }
        PageBase += USN_PAGE_SIZE;
    }
    return Total;
}

/* Drops the pages that ended up entirely behind the persisted FirstUsn */
static
VOID
NtfsUsnTrimPages(_Inout_ PNTFS_USN_JOURNAL Journal)
{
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

/* The USN a record of Length gets at NextUsn: a record never crosses a page */
static
USN
NtfsUsnAdvance(_In_ USN NextUsn,
               _In_ ULONG Length)
{
    if ((NextUsn & (USN_PAGE_SIZE - 1)) + Length > USN_PAGE_SIZE)
        return (NextUsn | (USN_PAGE_SIZE - 1)) + 1;
    return NextUsn;
}

static
ULONG
NtfsUsnBuildRecord(_In_ PNTFS_USN_IDENTITY Identity,
                   _In_ ULONG Reason,
                   _Out_writes_bytes_(NTFS_USN_MAX_RECORD) PUCHAR Buffer)
{
    ULONG Length = NtfsUsnRecordLength(2, Identity->Name.Length);
    LARGE_INTEGER Now;

    ASSERT(Length <= NTFS_USN_MAX_RECORD);
    ASSERT((Identity->Name.Length & (sizeof(WCHAR) - 1)) == 0);
    KeQuerySystemTime(&Now);
    NtfsUsnEmitRecord(Buffer, Length, 2, Identity, 0, Now.QuadPart, Reason);
    return Length;
}

static
BOOLEAN
NtfsUsnStoreRecord(_Inout_ PNTFS_USN_JOURNAL Journal,
                   _In_reads_bytes_(Length) PUCHAR Record,
                   _In_ ULONG Length,
                   _In_ USN Usn)
{
    USN Base = Usn & ~(USN)(USN_PAGE_SIZE - 1);
    ULONG Offset = (ULONG)(Usn - Base);
    PNTFS_USN_PAGE Page = NULL;
    PNTFS_USN_PAGE Last = NULL;

    ASSERT(Length != 0 && Length <= USN_PAGE_SIZE && Offset + Length <= USN_PAGE_SIZE);
    ASSERT(Offset % sizeof(LONGLONG) == 0);
    if (!IsListEmpty(&Journal->Pages))
    {
        Last = CONTAINING_RECORD(Journal->Pages.Blink, NTFS_USN_PAGE, Link);
        if (Last->Base == Base)
            Page = Last;
        else
        {
            ASSERT(Last->Base < Base);
            ASSERT(Offset == 0);
        }
    }
    if (!Page)
    {
        Page = ExAllocatePoolZero(PagedPool, sizeof(*Page), TAG_NTFS_USN);
        if (!Page)
            return FALSE;
        Page->Base = Base;
        Page->Used = 0;
        InsertTailList(&Journal->Pages, &Page->Link);
    }
    ASSERT(Offset >= Page->Used);
    if (Offset < Page->Used)
        return FALSE;
    RtlCopyMemory(Page->Data + Offset, Record, Length);
    Page->Used = Offset + Length;
    return TRUE;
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
    USN PageBase = Read->StartUsn & ~(USN)(USN_PAGE_SIZE - 1);
    ULONG Used = 0;

    *Copied = 0;
    if (Read->StartUsn >= Journal->NextUsn)
        return Read->StartUsn;
    while (PageBase < Journal->NextUsn)
    {
        PNTFS_USN_PAGE Page = NtfsUsnFindPage(Journal, PageBase);
        ULONG Offset;

        if (!Page)
        {
            PageBase += USN_PAGE_SIZE;
            continue;
        }
        Offset = Page->Base < Journal->FirstUsn
                     ? (ULONG)(Journal->FirstUsn - Page->Base)
                     : 0;
        while (Offset < Page->Used)
        {
            PUSN_RECORD_V2 Record = (PUSN_RECORD_V2)&Page->Data[Offset];
            ULONG RecordLength = Record->RecordLength;

            if (RecordLength < NTFS_USN_V2_HEADER ||
                Offset + RecordLength > Page->Used ||
                Record->Usn != Page->Base + Offset)
            {
                break;
            }
            if (Record->Usn >= Read->StartUsn &&
                (Record->Reason & Read->ReasonMask) &&
                (!Read->ReturnOnlyOnClose || (Record->Reason & USN_REASON_CLOSE)))
            {
                USHORT NameLength = Read->StripName ? 0 : Record->FileNameLength;
                ULONG OutLength = NtfsUsnRecordLength(Read->Version, NameLength);

                if (OutLength > Length - Used)
                {
                    *Copied = Used;
                    return Record->Usn;
                }
                if (Read->Version == 2 && !Read->StripName)
                {
                    RtlCopyMemory(Out + Used, Record, OutLength);
                }
                else
                {
                    NTFS_USN_IDENTITY Identity;

                    Identity.FileReference = Record->FileReferenceNumber;
                    Identity.ParentReference = Record->ParentFileReferenceNumber;
                    Identity.FileAttributes = Record->FileAttributes;
                    Identity.SourceInfo = Record->SourceInfo;
                    Identity.Name.Buffer = Record->FileName;
                    Identity.Name.Length = Identity.Name.MaximumLength = NameLength;
                    NtfsUsnEmitRecord(Out + Used, OutLength, Read->Version, &Identity, Record->Usn,
                                      Record->TimeStamp.QuadPart, Record->Reason);
                }
                Used += OutLength;
            }
            Offset += RecordLength;
        }
        PageBase += USN_PAGE_SIZE;
    }
    *Copied = Used;
    return Journal->NextUsn;
}

/* Fills a read whose wait is over; the output buffer is locked in the IRP's MDL */
static
NTSTATUS
NtfsUsnFillRead(_In_ PNTFS_USN_JOURNAL Journal,
                _Inout_ PIRP Irp,
                _In_ PNTFS_USN_READ Read)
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
    Next = NtfsUsnCopyRecords(Journal, Read, Out + sizeof(USN), Length - sizeof(USN), &Copied);
    *(USN*)Out = Next;
    Irp->IoStatus.Information = sizeof(USN) + Copied;
    return STATUS_SUCCESS;
}

/* Takes the waiters the journal's growth satisfied; they are completed once the journal lock is dropped */
static
BOOLEAN
NtfsUsnIsRecordStart(_In_ PNTFS_USN_JOURNAL Journal,
                     _In_ USN Usn);

static
VOID
NtfsUsnCollectWaiters(_In_ PVolumeContextBlock VolCB,
                      _In_ PNTFS_USN_JOURNAL Journal,
                      _Inout_ PLIST_ENTRY Completed)
{
    NTFS_USN_PEEK Peek;
    PIRP Irp;

    ASSERT(VolCB->UsnMutex.Owner == KeGetCurrentThread());
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    RtlZeroMemory(&Peek, sizeof(Peek));
    Peek.NextUsn = Journal->NextUsn;
    while ((Irp = IoCsqRemoveNextIrp(&VolCB->UsnWaitQueue, &Peek)) != NULL)
    {
        PNTFS_USN_READ Read = Irp->Tail.Overlay.DriverContext[0];
        ULONGLONG Matching;

        ASSERT(Read != NULL);
        if (Read->StartUsn < Journal->FirstUsn)
        {
            Irp->IoStatus.Status = STATUS_JOURNAL_ENTRY_DELETED;
            InsertTailList(Completed, &Irp->Tail.Overlay.ListEntry);
            continue;
        }
        if (Read->StartUsn < Peek.NextUsn &&
            (Read->StartUsn % sizeof(LONGLONG) != 0 ||
             !NtfsUsnIsRecordStart(Journal, Read->StartUsn)))
        {
            Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
            InsertTailList(Completed, &Irp->Tail.Overlay.ListEntry);
            continue;
        }
        Matching = NtfsUsnMatchingBytes(Journal, Read);
        if (Read->AnyData ? (Matching != 0) : (Matching >= Read->BytesToWaitFor))
        {
            Irp->IoStatus.Status = NtfsUsnFillRead(Journal, Irp, Read);
            InsertTailList(Completed, &Irp->Tail.Overlay.ListEntry);
        }
        else
        {
            Read->CheckedUsn = Peek.NextUsn;
            IoCsqInsertIrp(&VolCB->UsnWaitQueue, Irp, NULL);
        }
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

/* Appends one record to $UsnJrnl and mirrors it in the cached pages; the caller owns the metadata lock */
static
NTSTATUS
NtfsUsnAppendRecord(_In_ PVolumeContextBlock VolCB,
                    _In_ PNTFS_USN_JOURNAL Journal,
                    _In_opt_ PNtfsFileRecord FileRecord,
                    _In_ ULONGLONG FileReference,
                    _In_ PNTFS_USN_IDENTITY Identity,
                    _In_ ULONG Reason,
                    _Out_ USN* UsnOut)
{
    UCHAR Record[NTFS_USN_MAX_RECORD];
    PNTFS_USN_PAGE NewPage = NULL;
    PNTFS_USN_PAGE Last = NULL;
    LIST_ENTRY Completed;
    NtfsUsnJournalInformation Info;
    USN Expected;
    UINT64 Assigned = 0;
    ULONG Length;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    Length = NtfsUsnRecordLength(2, Identity->Name.Length);
    if (Length > sizeof(Record))
        return STATUS_INVALID_PARAMETER;
    Expected = NtfsUsnAdvance(Journal->NextUsn, Length);
    if (!IsListEmpty(&Journal->Pages))
        Last = CONTAINING_RECORD(Journal->Pages.Blink, NTFS_USN_PAGE, Link);
    if (!Last || Last->Base != (Expected & ~(USN)(USN_PAGE_SIZE - 1)))
    {
        NewPage = ExAllocatePoolZero(PagedPool, sizeof(*NewPage), TAG_NTFS_USN);
        if (!NewPage)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    Length = NtfsUsnBuildRecord(Identity, Reason, Record);
    Status = NtfsVolumeUsnJournalAppend(VolCB->DiskVolume,
                                        FileRecord,
                                        FileReference,
                                        Record,
                                        Length,
                                        &Assigned,
                                        &Info);
    if (!NT_SUCCESS(Status))
    {
        if (NewPage)
            ExFreePoolWithTag(NewPage, TAG_NTFS_USN);
        return Status;
    }
    InitializeListHead(&Completed);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    ASSERT(VolCB->UsnJournal == Journal);
    if (Info.MaximumSize == 0 ||
        Info.NextUsn < Journal->NextUsn ||
        Info.NextUsn < Assigned + Length ||
        (Info.NextUsn & (sizeof(LONGLONG) - 1)) != 0 ||
        Info.FirstUsn > Info.NextUsn)
    {
        if (NewPage)
            ExFreePoolWithTag(NewPage, TAG_NTFS_USN);
        DPRINT1("NtfsUsnAppendRecord: bad state max=%I64u first=%I64x next=%I64x assigned=%I64x len=%lu\n",
                Info.MaximumSize,
                Info.FirstUsn,
                Info.NextUsn,
                Assigned,
                Length);
        ExReleaseFastMutex(&VolCB->UsnMutex);
        return STATUS_FILE_CORRUPT_ERROR;
    }
    if (NewPage)
    {
        if (Assigned == Expected)
        {
            NewPage->Base = Assigned & ~(USN)(USN_PAGE_SIZE - 1);
            NewPage->Used = 0;
            InsertTailList(&Journal->Pages, &NewPage->Link);
        }
        else
        {
            ExFreePoolWithTag(NewPage, TAG_NTFS_USN);
        }
        NewPage = NULL;
    }
    if (Assigned != Expected)
        DPRINT1("NtfsUsnAppendRecord: expected USN %I64x, wrote %I64x\n", Expected, Assigned);
    if (!NtfsUsnStoreRecord(Journal, Record, Length, Assigned))
        DPRINT1("NtfsUsnAppendRecord: no page for record at USN %I64x\n", Assigned);
    Journal->NextUsn = Info.NextUsn;
    Journal->FirstUsn = Info.FirstUsn;
    Journal->LowestValidUsn = Info.LowestValidUsn;
    Journal->MaximumSize = Info.MaximumSize;
    Journal->AllocationDelta = Info.AllocationDelta;
    NtfsUsnTrimPages(Journal);
    NtfsUsnCollectWaiters(VolCB, Journal, &Completed);
    ExReleaseFastMutex(&VolCB->UsnMutex);
    NtfsUsnCompleteWaiters(&Completed);
    *UsnOut = Assigned;
    return STATUS_SUCCESS;
}

/* The USN a file reports while the journal is active: the latest cached record, else its persisted SI value */
static
USN
NtfsUsnCurrentFileUsn(_In_ PVolumeContextBlock VolCB,
                      _In_ ULONGLONG FileReference,
                      _In_opt_ PFileContextBlock FileCB,
                      _In_opt_ PNtfsFileRecord File)
{
    PNTFS_USN_JOURNAL Journal;
    USN Usn = 0;

    ExAcquireFastMutex(&VolCB->UsnMutex);
    Journal = VolCB->UsnJournal;
    if (Journal)
    {
        PNTFS_USN_FILE Entry = NtfsUsnFindFile(Journal, FileReference);

        if (Entry)
            Usn = Entry->Usn;
        else
        {
            UINT64 Persisted = 0;
            PNtfsFileRecord Record = File ? File : (FileCB ? FileCB->FileRec : NULL);

            if (Record && NT_SUCCESS(NtfsFileRecordGetUsn(Record, &Persisted)))
                Usn = Persisted;
        }
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
    return Usn;
}

/* After a journal delete every open handle's cached record must agree with the zeros on disk */
static
VOID
NtfsUsnResetOpenFileUsns(_In_ PVolumeContextBlock VolCB)
{
    PNtfsFileRecord* Records = NULL;
    ULONG Needed = 0;
    ULONG Count = 0;
    ULONG Index;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    NtfsLockAllStreamBuckets(VolCB);
    for (Index = 0; Index < NTFS_STREAM_HASH_BUCKETS; Index++)
    {
        PLIST_ENTRY Entry;

        for (Entry = VolCB->StreamHash[Index].Flink; Entry != &VolCB->StreamHash[Index]; Entry = Entry->Flink)
        {
            PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);
            PLIST_ENTRY CcbEntry;

            for (CcbEntry = Stream->NativeScb.CcbList.Flink;
                 CcbEntry != &Stream->NativeScb.CcbList;
                 CcbEntry = CcbEntry->Flink)
            {
                PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(CcbEntry, NTFS_NATIVE_CCB, StreamEntry);
                PFileContextBlock Other = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

                if (Other->FileRec && !Other->IsVolumeOpen)
                    Needed++;
            }
        }
    }
    NtfsUnlockAllStreamBuckets(VolCB);
    if (Needed == 0)
    {
        NtfsEvictAllCachedRecords(VolCB);
        return;
    }
    Records = ExAllocatePoolWithTag(PagedPool, Needed * sizeof(*Records), TAG_NTFS_USN);
    if (!Records)
    {
        DPRINT1("NtfsUsnResetOpenFileUsns: no memory for %lu records\n", Needed);
        NtfsEvictAllCachedRecords(VolCB);
        return;
    }
    NtfsLockAllStreamBuckets(VolCB);
    for (Index = 0; Index < NTFS_STREAM_HASH_BUCKETS; Index++)
    {
        PLIST_ENTRY Entry;

        for (Entry = VolCB->StreamHash[Index].Flink; Entry != &VolCB->StreamHash[Index]; Entry = Entry->Flink)
        {
            PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);
            PLIST_ENTRY CcbEntry;

            for (CcbEntry = Stream->NativeScb.CcbList.Flink;
                 CcbEntry != &Stream->NativeScb.CcbList;
                 CcbEntry = CcbEntry->Flink)
            {
                PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(CcbEntry, NTFS_NATIVE_CCB, StreamEntry);
                PFileContextBlock Other = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

                if (Other->FileRec && !Other->IsVolumeOpen && Count < Needed)
                    Records[Count++] = Other->FileRec;
            }
        }
    }
    NtfsUnlockAllStreamBuckets(VolCB);
    for (Index = 0; Index < Count; Index++)
    {
        UINT64 Existing;
        PNtfsFileRecord Fresh = NULL;
        NTSTATUS Status;

        if (!NT_SUCCESS(NtfsFileRecordGetUsn(Records[Index], &Existing)) || Existing == 0)
            continue;
        /*
         * The library already cleared the USNs on disk.  Bring the cached
         * record up to date from a fresh copy instead of writing the cached
         * one back: it may carry stale names or links and must not resurrect
         * a USN another path already cleared.
         */
        Status = NtfsMasterFileTableGetFileRecordByReference(
            NtfsVolumeGetMft(VolCB->DiskVolume),
            NtfsFileRecordGetReference(Records[Index]),
            &Fresh);
        if (NT_SUCCESS(Status))
        {
            UINT64 DiskUsn = 0;

            if (NT_SUCCESS(NtfsFileRecordGetUsn(Fresh, &DiskUsn)) && DiskUsn != 0)
            {
                Status = NtfsFileRecordSetUsn(Fresh, 0);
            }
            if (NT_SUCCESS(Status))
                Status = NtfsFileRecordRefresh(Records[Index], Fresh);
            NtfsFileRecordDestroy(Fresh);
            if (!NT_SUCCESS(Status))
                DPRINT1("NtfsUsnResetOpenFileUsns: refresh failed 0x%08lx\n", Status);
        }
    }
    ExFreePoolWithTag(Records, TAG_NTFS_USN);
    NtfsEvictAllCachedRecords(VolCB);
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
    RtlZeroMemory(Identity, sizeof(*Identity));
    if (ReadBooleanAcquire(&VolCB->Dismounted))
        return STATUS_VOLUME_DISMOUNTED;
    if (!FileCB->FileRec || FileCB->IsVolumeOpen)
        return STATUS_INVALID_PARAMETER;
    Identity->FileReference = NtfsFileRecordGetReference(FileCB->FileRec);
    Identity->SourceInfo = FileCB->UsnSourceInfo;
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

/* The journal paths run with the metadata serialization held; a caller that already owns it keeps it */
static
BOOLEAN
NtfsUsnAcquireMetadata(_In_ PVolumeContextBlock VolCB)
{
    ASSERT(KeAreApcsDisabled());
    if (ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource))
        return FALSE;
    ASSERT(!ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    NtfsAcquireMetadata(VolCB);
    return TRUE;
}

VOID
NtfsUsnPostChange(_In_ PVolumeContextBlock VolCB,
                  _In_ PFileContextBlock FileCB,
                  _In_ ULONG Reason,
                  _In_opt_ PNTFS_USN_LINK Link)
{
    NTFS_USN_IDENTITY Identity;
    NTFS_USN_IDENTITY Named;
    PNTFS_USN_JOURNAL Journal;
    PNTFS_USN_FILE File = NULL;
    ULONG Combined;
    ULONG RecordReason = 0;
    USN Usn = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Acquired;
    BOOLEAN CloseNow = FALSE;

    if (!Reason || !VolCB->DiskVolume)
        return;
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    if (!NtfsUsnActive(VolCB))
        goto Done;
    Status = NtfsUsnGetIdentity(VolCB, FileCB, &Identity);
    if (!NT_SUCCESS(Status))
        goto Done;
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Journal = VolCB->UsnJournal;
    if (!Journal)
    {
        ExReleaseFastMutex(&VolCB->UsnMutex);
        goto Done;
    }
    File = NtfsUsnReferenceFile(Journal, Identity.FileReference);
    if (!File)
    {
        ExReleaseFastMutex(&VolCB->UsnMutex);
        goto Done;
    }
    if (File->Reason == 0)
        File->SourceInfo = Identity.SourceInfo;
    Combined = File->Reason | Reason;
    if ((Reason & USN_REASON_HARD_LINK_CHANGE) && Link && Link->Name)
    {
        CloseNow = TRUE;
        Named = Identity;
        Named.ParentReference = Link->ParentReference;
        Named.Name = *Link->Name;
        Named.SourceInfo = File->SourceInfo;
        if (Link->FileAttributes)
            Named.FileAttributes = Link->FileAttributes;
        RecordReason = Combined | USN_REASON_CLOSE;
    }
    else if (!(Reason & ~NTFS_USN_NO_RECORD))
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
        ExReleaseFastMutex(&VolCB->UsnMutex);
        goto Done;
    }
    else if (Combined == File->Reason)
    {
        ExReleaseFastMutex(&VolCB->UsnMutex);
        goto Done;
    }
    else
    {
        Named = Identity;
        Named.SourceInfo = File->SourceInfo;
        if (Link && Link->Name)
        {
            Named.ParentReference = Link->ParentReference;
            Named.Name = *Link->Name;
        }
        RecordReason = Combined;
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);

    Status = NtfsUsnAppendRecord(VolCB, Journal, NULL, 0, &Named, RecordReason, &Usn);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    ASSERT(VolCB->UsnJournal == Journal);
    if (NT_SUCCESS(Status))
    {
        File->Usn = Usn;
        if (CloseNow)
        {
            NtfsUsnClearLink(File);
            File->Reason = 0;
            File->SourceInfo = 0;
            if (RecordReason & USN_REASON_FILE_DELETE)
            {
                NtfsUsnFreeFile(File);
                File = NULL;
            }
        }
        else
        {
            File->Reason = Combined & ~USN_REASON_RENAME_OLD_NAME;
        }
    }
    else
    {
        DPRINT1("NtfsUsnPostChange: journal append failed 0x%08lx\n", Status);
        if (CloseNow)
            File->Reason = Combined;
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
Done:
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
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
                  _In_ ULONG SourceInfo,
                  _In_ BOOLEAN LastLink)
{
    BOOLEAN Acquired;

    if (!NtfsUsnActive(VolCB))
        return;
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    if (VolCB->UsnJournal)
    {
        PNTFS_USN_FILE File = NtfsUsnReferenceFile(VolCB->UsnJournal, FileReference);

        if (File)
        {
            if (File->Reason == 0)
                File->SourceInfo = SourceInfo;
            File->Reason |= LastLink ? USN_REASON_FILE_DELETE : USN_REASON_HARD_LINK_CHANGE;
        }
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}

/* Writes the close record of a link or file that an overwriting rename or hard link replaced */
VOID
NtfsUsnCloseDeletedFile(_In_ PVolumeContextBlock VolCB,
                        _In_ ULONGLONG FileReference,
                        _In_ ULONGLONG ParentReference,
                        _In_ PCUNICODE_STRING Name,
                        _In_ ULONG FileAttributes,
                        _In_ BOOLEAN LastLink)
{
    NTFS_USN_IDENTITY Identity;
    NTFS_USN_IDENTITY Named;
    PNTFS_USN_JOURNAL Journal;
    PNTFS_USN_FILE File;
    ULONG RecordReason;
    USN Usn = 0;
    NTSTATUS Status;
    BOOLEAN Acquired;
    BOOLEAN PersistTarget = FALSE;

    ASSERT(Name != NULL);
    ASSERT(Name->Length != 0 && (Name->Length & (sizeof(WCHAR) - 1)) == 0);
    ASSERT(Name->Buffer != NULL);
    if (!VolCB->DiskVolume)
        return;
    RtlZeroMemory(&Identity, sizeof(Identity));
    Identity.FileReference = FileReference;
    Identity.ParentReference = ParentReference;
    Identity.FileAttributes = FileAttributes;
    Identity.Name = *Name;
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    if (!NtfsUsnActive(VolCB))
        goto Done;
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Journal = VolCB->UsnJournal;
    File = Journal ? NtfsUsnReferenceFile(Journal, FileReference) : NULL;
    if (!Journal || !File)
    {
        ExReleaseFastMutex(&VolCB->UsnMutex);
        goto Done;
    }
    if (File->Reason == 0)
        File->SourceInfo = Identity.SourceInfo;
    File->Reason |= LastLink ? USN_REASON_FILE_DELETE : USN_REASON_HARD_LINK_CHANGE;
    Named = Identity;
    if (File->LinkName.Length != 0)
    {
        Named.ParentReference = File->LinkParent;
        Named.Name = File->LinkName;
    }
    Named.SourceInfo = File->SourceInfo;
    RecordReason = File->Reason | USN_REASON_CLOSE;
    ExReleaseFastMutex(&VolCB->UsnMutex);

    Status = NtfsUsnAppendRecord(VolCB, Journal, NULL, LastLink ? 0 : FileReference, &Named, RecordReason, &Usn);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    ASSERT(VolCB->UsnJournal == Journal);
    if (NT_SUCCESS(Status))
    {
        NtfsUsnClearLink(File);
        File->Reason = 0;
        File->SourceInfo = 0;
        File->Usn = Usn;
        if (RecordReason & USN_REASON_FILE_DELETE)
            NtfsUsnFreeFile(File);
        else
            PersistTarget = TRUE;
    }
    else
    {
        DPRINT1("NtfsUsnCloseDeletedFile: journal append failed 0x%08lx\n", Status);
    }
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (PersistTarget)
        NtfsEvictCachedRecordsOfFile(VolCB, FileReference);
Done:
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}

/* Taken before cleanup can delete the file; the close record is written from this copy */
PVOID
NtfsUsnCaptureClose(_In_ PVolumeContextBlock VolCB,
                    _In_ PFileContextBlock FileCB)
{
    PNTFS_USN_CLOSE Close = NULL;
    NTFS_USN_IDENTITY Identity;
    ULONGLONG JournalId = 0;
    NTSTATUS Status;
    BOOLEAN Acquired;

    if (!NtfsUsnActive(VolCB) || !VolCB->DiskVolume || !FileCB->StreamCB)
        return NULL;
    ExAcquireFastMutex(&VolCB->UsnMutex);
    if (VolCB->UsnJournal && !ReadBooleanAcquire(&VolCB->Dismounted))
        JournalId = VolCB->UsnJournal->JournalId;
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (!JournalId)
        return NULL;
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    Status = NtfsUsnGetIdentity(VolCB, FileCB, &Identity);
    if (NT_SUCCESS(Status))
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
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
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
    NTFS_USN_IDENTITY Named;
    PNTFS_USN_JOURNAL Journal;
    PNTFS_USN_FILE File;
    ULONG RecordReason;
    USN Usn = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Open = FALSE;
    BOOLEAN Acquired;

    if (!Close)
        return;
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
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
        USN PendingSi = 0;

        ExAcquireFastMutex(&VolCB->UsnMutex);
        Journal = VolCB->UsnJournal;
        File = Journal ? NtfsUsnFindFile(Journal, Close->Identity.FileReference) : NULL;
        if (!Journal || !File || Journal->JournalId != Close->JournalId ||
            ReadBooleanAcquire(&VolCB->Dismounted))
        {
            ExReleaseFastMutex(&VolCB->UsnMutex);
        }
        else if (File->Reason == 0)
        {
            if (File->Usn != 0)
                PendingSi = File->Usn;
            ExReleaseFastMutex(&VolCB->UsnMutex);
        }
        else
        {
            Named = Close->Identity;
            if (File->LinkName.Length != 0)
            {
                Named.ParentReference = File->LinkParent;
                Named.Name = File->LinkName;
            }
            Named.SourceInfo = File->SourceInfo;
            RecordReason = File->Reason | USN_REASON_CLOSE;
            ExReleaseFastMutex(&VolCB->UsnMutex);

            Status = NtfsUsnAppendRecord(VolCB,
                                         Journal,
                                         NULL,
                                         (RecordReason & USN_REASON_FILE_DELETE)
                                             ? 0
                                             : Close->Identity.FileReference,
                                         &Named,
                                         RecordReason,
                                         &Usn);
            ExAcquireFastMutex(&VolCB->UsnMutex);
            ASSERT(VolCB->UsnJournal == Journal);
            if (NT_SUCCESS(Status))
            {
                NtfsUsnClearLink(File);
                File->Reason = 0;
                File->SourceInfo = 0;
                File->Usn = Usn;
                if (RecordReason & USN_REASON_FILE_DELETE)
                    NtfsUsnFreeFile(File);
            }
            else
            {
                DPRINT1("NtfsUsnFinishClose: journal append failed 0x%08lx\n", Status);
            }
            ExReleaseFastMutex(&VolCB->UsnMutex);
            if (NT_SUCCESS(Status) && !(RecordReason & USN_REASON_FILE_DELETE))
                NtfsEvictCachedRecordsOfFile(VolCB, Close->Identity.FileReference);
        }
        if (PendingSi != 0)
        {
            PNtfsFileRecord Fresh = NULL;

            /*
             * The cached record can be older than the names or links the file
             * has now (rename, hard link, link removal).  Persist the updated
             * USN on a fresh copy so the close never rewrites stale metadata.
             */
            Status = NtfsMasterFileTableGetFileRecordByReference(
                NtfsVolumeGetMft(VolCB->DiskVolume),
                Close->Identity.FileReference,
                &Fresh);
            if (NT_SUCCESS(Status))
            {
                Status = NtfsFileRecordSetUsn(Fresh, PendingSi);
                NtfsFileRecordDestroy(Fresh);
            }
            if (NT_SUCCESS(Status))
                NtfsEvictCachedRecordsOfFile(VolCB, Close->Identity.FileReference);
            else
                DPRINT1("NtfsUsnFinishClose: final USN %I64x not stored: 0x%08lx\n", PendingSi, Status);
        }
    }
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    ExFreePoolWithTag(Close, TAG_NTFS_USN);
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
    Data.LowestValidUsn = VolCB->UsnJournal->LowestValidUsn;
    Data.MaxUsn = NTFS_USN_MAX_USN;
    Data.MaximumSize = VolCB->UsnJournal->MaximumSize;
    Data.AllocationDelta = VolCB->UsnJournal->AllocationDelta;
    ExReleaseFastMutex(&VolCB->UsnMutex);
    Data.MinSupportedMajorVersion = 2;
    Data.MaxSupportedMajorVersion = 4;
    if (Length >= sizeof(USN_JOURNAL_DATA_V2))
        Size = sizeof(USN_JOURNAL_DATA_V2);
    else if (Length >= sizeof(USN_JOURNAL_DATA_V1))
        Size = sizeof(USN_JOURNAL_DATA_V1);
    else if (Length >= RTL_SIZEOF_THROUGH_FIELD(USN_JOURNAL_DATA_V1, MaxSupportedMajorVersion))
        Size = RTL_SIZEOF_THROUGH_FIELD(USN_JOURNAL_DATA_V1, MaxSupportedMajorVersion);
    else
        Size = sizeof(USN_JOURNAL_DATA_V0);
    ASSERT(Size >= sizeof(USN_JOURNAL_DATA_V0) && Size <= Length);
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
    PNTFS_USN_JOURNAL Journal = NULL;
    PNTFS_USN_JOURNAL Existing;
    NtfsUsnJournalInformation Info;
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN Acquired;

    if (IrpSp->Parameters.FileSystemControl.InputBufferLength < sizeof(Create))
        return STATUS_INVALID_PARAMETER;
    Status = NtfsUsnCaptureInput(Irp, IrpSp, &Create, sizeof(Create));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsUsnVolumeStatus(VolCB, IrpSp);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Existing = VolCB->UsnJournal;
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (!Existing)
    {
        Journal = ExAllocatePoolZero(PagedPool, sizeof(*Journal), TAG_NTFS_USN);
        if (!Journal)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        InitializeListHead(&Journal->Pages);
        for (Index = 0; Index < NTFS_USN_FILE_BUCKETS; Index++)
            InitializeListHead(&Journal->Files[Index]);
    }
    Status = NtfsVolumeUsnJournalCreate(VolCB->DiskVolume,
                                        Create.MaximumSize,
                                        Create.AllocationDelta,
                                        &Info);
    if (NT_SUCCESS(Status))
    {
        if (!Existing)
        {
            Journal->JournalId = Info.JournalId;
            Journal->FirstUsn = Info.FirstUsn;
            Journal->NextUsn = Info.NextUsn;
            Journal->LowestValidUsn = Info.LowestValidUsn;
            Journal->MaximumSize = Info.MaximumSize;
            Journal->AllocationDelta = Info.AllocationDelta;
            ExAcquireFastMutex(&VolCB->UsnMutex);
            ASSERT(VolCB->UsnJournal == NULL);
            InterlockedExchangePointer((PVOID volatile *)&VolCB->UsnJournal, Journal);
            if (Info.JournalId > VolCB->UsnLastJournalId)
                VolCB->UsnLastJournalId = Info.JournalId;
            ExReleaseFastMutex(&VolCB->UsnMutex);
            Journal = NULL;
        }
        else
        {
            ExAcquireFastMutex(&VolCB->UsnMutex);
            if (VolCB->UsnJournal == Existing)
            {
                Existing->JournalId = Info.JournalId;
                Existing->FirstUsn = Info.FirstUsn;
                Existing->NextUsn = Info.NextUsn;
                Existing->LowestValidUsn = Info.LowestValidUsn;
                Existing->MaximumSize = Info.MaximumSize;
                Existing->AllocationDelta = Info.AllocationDelta;
                NtfsUsnTrimPages(Existing);
            }
            ExReleaseFastMutex(&VolCB->UsnMutex);
            if (Info.JournalId > VolCB->UsnLastJournalId)
                VolCB->UsnLastJournalId = Info.JournalId;
        }
    }
    else
    {
        DPRINT1("NtfsUsnCreateJournal: journal create failed 0x%08lx\n", Status);
    }
Done:
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (Journal)
        NtfsUsnFreeJournal(Journal);
    return Status;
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
    BOOLEAN Acquired;

    if (IrpSp->Parameters.FileSystemControl.InputBufferLength <
            RTL_SIZEOF_THROUGH_FIELD(DELETE_USN_JOURNAL_DATA, DeleteFlags) ||
        !Delete)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Delete->DeleteFlags & ~USN_DELETE_VALID_FLAGS)
        return STATUS_INVALID_PARAMETER;
    if ((Delete->DeleteFlags & USN_DELETE_FLAG_DELETE) &&
        NtfsVolumeIsReadOnly(VolCB->DiskVolume))
    {
        return STATUS_MEDIA_WRITE_PROTECTED;
    }
    InitializeListHead(&Completed);
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Status = NtfsUsnJournalStatusLocked(VolCB, IrpSp);
    if (NT_SUCCESS(Status) && VolCB->UsnJournal->JournalId != Delete->UsnJournalID)
        Status = STATUS_INVALID_PARAMETER;
    ExReleaseFastMutex(&VolCB->UsnMutex);
    if (NT_SUCCESS(Status) && (Delete->DeleteFlags & USN_DELETE_FLAG_DELETE))
    {
        Status = NtfsVolumeUsnJournalDelete(VolCB->DiskVolume);
        if (NT_SUCCESS(Status))
        {
            ExAcquireFastMutex(&VolCB->UsnMutex);
            Journal = InterlockedExchangePointer((PVOID volatile *)&VolCB->UsnJournal, NULL);
            if (Journal)
                NtfsUsnCollectFailedWaitersLocked(VolCB, NULL, STATUS_JOURNAL_DELETE_IN_PROGRESS, &Completed);
            ExReleaseFastMutex(&VolCB->UsnMutex);
            NtfsUsnCompleteWaiters(&Completed);
            if (Journal)
                NtfsUsnFreeJournal(Journal);
            NtfsUsnResetOpenFileUsns(VolCB);
        }
        else
        {
            DPRINT1("NtfsUsnDeleteJournal: journal delete failed 0x%08lx\n", Status);
        }
    }
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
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
    if (Page->Base < Journal->FirstUsn)
        Offset = (ULONG)(Journal->FirstUsn - Page->Base);
    while (Offset < Page->Used)
    {
        PUSN_RECORD_V2 Record = (PUSN_RECORD_V2)&Page->Data[Offset];

        if (Offset == Target)
            return TRUE;
        ASSERT(Record->RecordLength != 0);
        Offset += Record->RecordLength;
    }
    return Target == Page->Used;
}

static
NTSTATUS
NtfsUsnReadJournal(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PIRP Irp,
                   _In_ PIO_STACK_LOCATION IrpSp,
                   _In_ BOOLEAN StripName)
{
    ULONG InputLength = IrpSp->Parameters.FileSystemControl.InputBufferLength;
    ULONG Length = IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    READ_USN_JOURNAL_DATA_V1 Input;
    PNTFS_USN_READ Read;
    LIST_ENTRY Completed;
    NTSTATUS Status;
    USHORT Version = 2;
    BOOLEAN Wait;

    if (InputLength < sizeof(READ_USN_JOURNAL_DATA_V0))
        return STATUS_INVALID_USER_BUFFER;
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
    Read->CheckedUsn = 0;
    Read->ReasonMask = Input.ReasonMask;
    Read->ReturnOnlyOnClose = Input.ReturnOnlyOnClose;
    Read->BytesToWaitFor = Input.BytesToWaitFor;
    Read->UsnJournalId = Input.UsnJournalID;
    Read->Version = Version;
    Read->StripName = StripName;
    Read->AnyData = IrpSp->FileObject != NULL &&
                    BooleanFlagOn(IrpSp->FileObject->Flags, FO_SYNCHRONOUS_IO) &&
                    Input.Timeout != 0;
    Read->FileObject = IrpSp->FileObject;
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
    if (NT_SUCCESS(Status) && VolCB->UsnJournal->JournalId != Read->UsnJournalId)
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status))
    {
        PNTFS_USN_JOURNAL Journal = VolCB->UsnJournal;

        if (Read->StartUsn == 0)
            Read->StartUsn = Journal->FirstUsn;
        if (Read->StartUsn < Journal->FirstUsn)
            Status = STATUS_JOURNAL_ENTRY_DELETED;
        else if (Read->StartUsn < Journal->NextUsn &&
                 (Read->StartUsn % sizeof(LONGLONG) != 0 || !NtfsUsnIsRecordStart(Journal, Read->StartUsn)))
            Status = STATUS_INVALID_PARAMETER;
        else
        {
            Wait = Read->BytesToWaitFor != 0 && NtfsUsnMatchingBytes(Journal, Read) == 0;
            if (Wait)
            {
                Read->CheckedUsn = Journal->NextUsn;
                Status = STATUS_PENDING;
            }
            else
            {
                Status = NtfsUsnFillRead(Journal, Irp, Read);
            }
        }
    }
    if (Status == STATUS_PENDING)
    {
        Irp->Tail.Overlay.DriverContext[0] = Read;
        IoMarkIrpPending(Irp);
        IoCsqInsertIrp(&VolCB->UsnWaitQueue, Irp, NULL);
        ExReleaseFastMutex(&VolCB->UsnMutex);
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
        Usn = NtfsUsnCurrentFileUsn(VolCB, Identity.FileReference, NULL, File);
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
    {
        /* The identity check already produced the final status. */
    }
    else if (Length < NtfsUsnRecordLength(Version, Identity.Name.Length))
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

        Usn = NtfsUsnCurrentFileUsn(VolCB, Identity.FileReference, FileCB, NULL);
        NtfsUsnEmitRecord(Output, NtfsUsnRecordLength(Version, Identity.Name.Length), Version, &Identity, Usn, 0, 0);
        Irp->IoStatus.Information = NtfsUsnRecordLength(Version, Identity.Name.Length);
    }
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
    NTFS_USN_IDENTITY Named;
    PNTFS_USN_JOURNAL Journal;
    PNTFS_USN_FILE File;
    ULONG RecordReason;
    USN Usn = 0;
    NTSTATUS Status;
    PUCHAR Output;
    BOOLEAN Acquired;

    if (Length < sizeof(USN))
        return STATUS_BUFFER_TOO_SMALL;
    Status = NtfsUsnLockOutput(Irp, Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Output = NtfsUsnOutput(Irp);
    if (!Output)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    Status = NtfsUsnGetIdentity(VolCB, FileCB, &Identity);
    if (!NT_SUCCESS(Status))
    {
        /* The identity check already produced the final status. */
    }
    else
    {
        ExAcquireFastMutex(&VolCB->UsnMutex);
        Status = NtfsUsnJournalStatusLocked(VolCB, IrpSp);
        if (NT_SUCCESS(Status))
        {
            Journal = VolCB->UsnJournal;
            File = NtfsUsnReferenceFile(Journal, Identity.FileReference);
            if (!File)
                Status = STATUS_JOURNAL_NOT_ACTIVE;
        }
        if (!NT_SUCCESS(Status) || !File)
        {
            ExReleaseFastMutex(&VolCB->UsnMutex);
        }
        else
        {
            Named = Identity;
            if (File->LinkName.Length != 0)
            {
                Named.ParentReference = File->LinkParent;
                Named.Name = File->LinkName;
            }
            Named.SourceInfo = File->Reason ? File->SourceInfo : Identity.SourceInfo;
            RecordReason = File->Reason | USN_REASON_CLOSE;
            ExReleaseFastMutex(&VolCB->UsnMutex);

            Status = NtfsUsnAppendRecord(VolCB, Journal, NULL, 0, &Named, RecordReason, &Usn);
            ExAcquireFastMutex(&VolCB->UsnMutex);
            ASSERT(VolCB->UsnJournal == Journal);
            if (NT_SUCCESS(Status))
            {
                NtfsUsnClearLink(File);
                File->Reason = 0;
                File->SourceInfo = 0;
                File->Usn = Usn;
            }
            ExReleaseFastMutex(&VolCB->UsnMutex);
            if (NT_SUCCESS(Status))
            {
                *(USN*)Output = Usn;
                Irp->IoStatus.Information = sizeof(USN);
            }
            else
            {
                DPRINT1("NtfsUsnWriteCloseRecord: journal append failed 0x%08lx\n", Status);
            }
        }
    }
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

typedef struct _NTFS_USN_MARK_HANDLE32
{
    ULONG UsnSourceInfo;
    UINT32 VolumeHandle;
    ULONG HandleInfo;
} NTFS_USN_MARK_HANDLE32, *PNTFS_USN_MARK_HANDLE32;

C_ASSERT(sizeof(NTFS_USN_MARK_HANDLE32) == 12);

static
NTSTATUS
NtfsUsnMarkHandle(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                  _In_ PVolumeContextBlock VolCB,
                  _In_ PFileContextBlock FileCB,
                  _In_ PIRP Irp,
                  _In_ PIO_STACK_LOCATION IrpSp)
{
    MARK_HANDLE_INFO LocalInfo;
    PMARK_HANDLE_INFO Info;
    PFILE_OBJECT VolumeFileObject = NULL;
    PFileContextBlock VolumeCB;
    ULONG Length = IrpSp->Parameters.FileSystemControl.InputBufferLength;
    BOOLEAN Acquired;
    BOOLEAN Is32bit;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!FileCB || FileCB->IsVolumeOpen || !FileCB->FileRec)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&LocalInfo, sizeof(LocalInfo));
    Is32bit = sizeof(HANDLE) > sizeof(ULONG) && Irp->RequestorMode != KernelMode && IoIs32bitProcess(Irp);
    if (Is32bit)
    {
        if (Length < sizeof(NTFS_USN_MARK_HANDLE32))
            return STATUS_BUFFER_TOO_SMALL;
        if (!Irp->AssociatedIrp.SystemBuffer)
            return STATUS_INVALID_USER_BUFFER;
        {
            PNTFS_USN_MARK_HANDLE32 Info32 = Irp->AssociatedIrp.SystemBuffer;

            LocalInfo.UsnSourceInfo = Info32->UsnSourceInfo;
            LocalInfo.VolumeHandle = (HANDLE)(ULONG_PTR)(LONG)Info32->VolumeHandle;
            LocalInfo.HandleInfo = Info32->HandleInfo;
        }
        Info = &LocalInfo;
    }
    else
    {
        if (Length < sizeof(MARK_HANDLE_INFO))
            return STATUS_BUFFER_TOO_SMALL;
        if (!Irp->AssociatedIrp.SystemBuffer)
            return STATUS_INVALID_USER_BUFFER;
        Info = Irp->AssociatedIrp.SystemBuffer;
    }

    ASSERT(Info != NULL);
    if (Info->UsnSourceInfo & ~USN_SOURCE_VALID_FLAGS)
        return STATUS_INVALID_PARAMETER;
    if (Info->HandleInfo & ~NTFS_USN_MARK_HANDLE_VALID)
        return STATUS_INVALID_PARAMETER;

    if ((Info->UsnSourceInfo != 0 || Info->HandleInfo != 0) &&
        VolCB->DiskVolume && NtfsVolumeIsReadOnly(VolCB->DiskVolume))
    {
        return STATUS_MEDIA_WRITE_PROTECTED;
    }

    if (Irp->RequestorMode != KernelMode && IrpSp->MinorFunction != IRP_MN_KERNEL_CALL &&
        !FileCB->ManageVolumeAccess)
    {
        BOOLEAN NeedsVolumeHandle =
            (Info->UsnSourceInfo != 0 || Info->HandleInfo != 0) &&
            !(Info->UsnSourceInfo == USN_SOURCE_CLIENT_REPLICATION_MANAGEMENT &&
              Info->HandleInfo == 0);

        if (NeedsVolumeHandle)
        {
            if (!Info->VolumeHandle)
                return STATUS_ACCESS_DENIED;
            Status = ObReferenceObjectByHandle(Info->VolumeHandle,
                                               0,
                                               *IoFileObjectType,
                                               Irp->RequestorMode,
                                               (PVOID*)&VolumeFileObject,
                                               NULL);
            if (!NT_SUCCESS(Status))
                return Status;
            VolumeCB = NtfsGetFileContext(VolumeFileObject);
            if (!VolumeDeviceObject->Vpb || VolumeFileObject->Vpb != VolumeDeviceObject->Vpb)
                Status = STATUS_INVALID_PARAMETER;
            else if (!VolumeCB || !VolumeCB->IsVolumeOpen)
                Status = STATUS_ACCESS_DENIED;
            else if (!(VolumeCB->DesiredAccess & (FILE_READ_DATA | FILE_READ_EA)))
                Status = STATUS_INVALID_PARAMETER;
            else
                Status = STATUS_SUCCESS;
            ObDereferenceObject(VolumeFileObject);
            if (!NT_SUCCESS(Status))
                return Status;
        }
    }

    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    FileCB->UsnSourceInfo = Info->UsnSourceInfo;
    if (Info->HandleInfo & MARK_HANDLE_PROTECT_CLUSTERS)
        FileCB->UsnProtectClusters = TRUE;
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return STATUS_SUCCESS;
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
    else if (FileCB->IsVolumeOpen &&
             !(FileCB->DesiredAccess & (FILE_READ_DATA | FILE_READ_EA)))
        Status = STATUS_INVALID_DEVICE_REQUEST;
    else if (Code == FSCTL_QUERY_USN_JOURNAL)
        Status = NtfsUsnQueryJournal(VolCB, Irp, IrpSp);
    else if (Code == FSCTL_READ_FILE_USN_DATA || Code == FSCTL_WRITE_USN_CLOSE_RECORD)
        Status = FileCB->IsVolumeOpen || !FileCB->FileRec ? STATUS_INVALID_PARAMETER :
                 Code == FSCTL_READ_FILE_USN_DATA ? NtfsUsnReadFileData(VolCB, FileCB, Irp, IrpSp) :
                                                    NtfsUsnWriteCloseRecord(VolCB, FileCB, Irp, IrpSp);
    else if (Code == FSCTL_MARK_HANDLE)
        Status = NtfsUsnMarkHandle(VolumeDeviceObject, VolCB, FileCB, Irp, IrpSp);
    else if (Code == FSCTL_READ_USN_JOURNAL)
        Status = !FileCB->IsVolumeOpen && Irp->RequestorMode != KernelMode &&
                         IrpSp->MinorFunction != IRP_MN_KERNEL_CALL && !FileCB->ManageVolumeAccess
                     ? STATUS_ACCESS_DENIED
                     : NtfsUsnReadJournal(VolCB, Irp, IrpSp, FALSE);
    else if (Code == FSCTL_READ_UNPRIVILEGED_USN_JOURNAL)
        Status = NtfsUsnReadJournal(VolCB, Irp, IrpSp, TRUE);
    else if (Code == FSCTL_ENUM_USN_DATA)
        Status = !FileCB->IsVolumeOpen && Irp->RequestorMode != KernelMode &&
                         IrpSp->MinorFunction != IRP_MN_KERNEL_CALL && !FileCB->ManageVolumeAccess
                     ? STATUS_ACCESS_DENIED
                     : NtfsUsnEnumData(VolCB, Irp, IrpSp);
    else if (!FileCB->IsVolumeOpen)
        Status = STATUS_INVALID_PARAMETER;
    else if (Code == FSCTL_CREATE_USN_JOURNAL)
        Status = NtfsUsnCreateJournal(VolCB, Irp, IrpSp);
    else if (Code == FSCTL_DELETE_USN_JOURNAL)
        Status = NtfsUsnDeleteJournal(VolCB, Irp, IrpSp);
    else
        Status = STATUS_INVALID_DEVICE_REQUEST;
    if (Status == STATUS_PENDING)
        return Status;
    if (!NT_SUCCESS(Status))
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

static
NTSTATUS
NtfsUsnRebuildPage(_In_ void* Context,
                   _In_ const UCHAR* Record,
                   _In_ ULONG RecordLength,
                   _In_ UINT64 Usn)
{
    PNTFS_USN_JOURNAL Journal = Context;
    USN Base = (USN)Usn & ~(USN)(USN_PAGE_SIZE - 1);
    ULONG Offset = (ULONG)(Usn - Base);
    PNTFS_USN_PAGE Page = NULL;
    PNTFS_USN_PAGE Last = NULL;

    if (!Record || RecordLength == 0 || RecordLength > USN_PAGE_SIZE ||
        (Usn & (sizeof(LONGLONG) - 1)) != 0 || Offset + RecordLength > USN_PAGE_SIZE)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    if (!IsListEmpty(&Journal->Pages))
    {
        Last = CONTAINING_RECORD(Journal->Pages.Blink, NTFS_USN_PAGE, Link);
        if (Last->Base == Base)
            Page = Last;
    }
    if (!Page)
    {
        Page = ExAllocatePoolZero(PagedPool, sizeof(*Page), TAG_NTFS_USN);
        if (!Page)
            return STATUS_INSUFFICIENT_RESOURCES;
        Page->Base = Base;
        Page->Used = 0;
        InsertTailList(&Journal->Pages, &Page->Link);
    }
    if (Offset < Page->Used)
        return STATUS_FILE_CORRUPT_ERROR;
    RtlCopyMemory(Page->Data + Offset, Record, RecordLength);
    Page->Used = Offset + RecordLength;
    return STATUS_SUCCESS;
}

/* Recovers the persisted journal when the volume is mounted */
VOID
NtfsUsnMountVolume(_Inout_ PVolumeContextBlock VolCB)
{
    PNTFS_USN_JOURNAL Journal;
    NtfsUsnJournalInformation Info;
    UINT64 NextUsn = 0;
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN Acquired;

    if (!VolCB || !VolCB->DiskVolume)
        return;
    Journal = ExAllocatePoolZero(PagedPool, sizeof(*Journal), TAG_NTFS_USN);
    if (!Journal)
    {
        DPRINT1("NtfsUsnMountVolume: no memory for the journal\n");
        return;
    }
    InitializeListHead(&Journal->Pages);
    for (Index = 0; Index < NTFS_USN_FILE_BUCKETS; Index++)
        InitializeListHead(&Journal->Files[Index]);
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    Status = NtfsVolumeUsnJournalLoad(VolCB->DiskVolume, &Info);
    if (Status == STATUS_JOURNAL_NOT_ACTIVE)
    {
        ExFreePoolWithTag(Journal, TAG_NTFS_USN);
        Journal = NULL;
        Status = STATUS_SUCCESS;
        goto Done;
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NtfsUsnMountVolume: journal load failed 0x%08lx\n", Status);
        goto Done;
    }
    Journal->JournalId = Info.JournalId;
    Journal->FirstUsn = Info.FirstUsn;
    Journal->NextUsn = Info.NextUsn;
    Journal->LowestValidUsn = Info.LowestValidUsn;
    Journal->MaximumSize = Info.MaximumSize;
    Journal->AllocationDelta = Info.AllocationDelta;
    Status = NtfsVolumeUsnJournalRead(VolCB->DiskVolume, 0, NtfsUsnRebuildPage, Journal, &NextUsn);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NtfsUsnMountVolume: journal read failed 0x%08lx\n", Status);
        goto Done;
    }
    ExAcquireFastMutex(&VolCB->UsnMutex);
    ASSERT(VolCB->UsnJournal == NULL);
    InterlockedExchangePointer((PVOID volatile *)&VolCB->UsnJournal, Journal);
    if (Info.JournalId > VolCB->UsnLastJournalId)
        VolCB->UsnLastJournalId = Info.JournalId;
    ExReleaseFastMutex(&VolCB->UsnMutex);
    Journal = NULL;
Done:
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (Journal)
        NtfsUsnFreeJournal(Journal);
}

VOID
NtfsUsnDismountVolume(_Inout_ PVolumeContextBlock VolCB)
{
    PNTFS_USN_JOURNAL Journal;
    LIST_ENTRY Completed;
    BOOLEAN Acquired;

    if (!VolCB)
        return;
    InitializeListHead(&Completed);
    KeEnterCriticalRegion();
    Acquired = NtfsUsnAcquireMetadata(VolCB);
    ExAcquireFastMutex(&VolCB->UsnMutex);
    Journal = InterlockedExchangePointer((PVOID volatile *)&VolCB->UsnJournal, NULL);
    NtfsUsnCollectFailedWaitersLocked(VolCB, NULL, STATUS_VOLUME_DISMOUNTED, &Completed);
    ExReleaseFastMutex(&VolCB->UsnMutex);
    NtfsUsnCompleteWaiters(&Completed);
    if (Journal)
        NtfsUsnFreeJournal(Journal);
    if (Acquired)
        NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}
