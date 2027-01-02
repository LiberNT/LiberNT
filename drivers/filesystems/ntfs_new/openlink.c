/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Track which names of a file are open and which of them are to be deleted
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

/* The last component without its stream part */
static
NTSTATUS
NtfsSplitLinkName(
    _In_ PUNICODE_STRING Name,
    _Out_ PUSHORT ParentLength,
    _Out_ PUNICODE_STRING LeafName)
{
    USHORT LeafLength;

    RtlZeroMemory(LeafName, sizeof(*LeafName));
    if (!NtfsSplitParentName(Name, ParentLength, &LeafName->Buffer, &LeafLength))
        return STATUS_OBJECT_PATH_INVALID;
    LeafName->Length = LeafName->MaximumLength = LeafLength * sizeof(WCHAR);
    LeafName->Length = LeafName->MaximumLength = NtfsFindStreamPart(LeafName) * sizeof(WCHAR);
    return LeafName->Length != 0 ? STATUS_SUCCESS : STATUS_OBJECT_NAME_INVALID;
}

static
NTSTATUS
NtfsReferenceDirectoryStream(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord Directory,
    _Outptr_result_maybenull_ PStreamContextBlock *Stream)
{
    *Stream = NULL;
    if (!NtfsIsDirectoryRecord(Directory))
        return STATUS_NOT_A_DIRECTORY;
    *Stream = NtfsReferenceStreamContext(VolCB, Directory, TypeIndexAllocation, L"$I30");
    return *Stream ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS
NtfsReferenceNameParent(
    _In_ PVolumeContextBlock VolCB,
    _In_ PUNICODE_STRING Name,
    _Out_ PStreamContextBlock* ParentStream,
    _Out_ PUNICODE_STRING LeafName)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PNtfsFileRecord Parent = NULL;
    USHORT ParentLength;
    ULONG RemainingLength = 0;
    NTSTATUS Status;

    *ParentStream = NULL;
    Status = NtfsSplitLinkName(Name, &ParentLength, LeafName);
    if (!NT_SUCCESS(Status))
        return Status;
    NtfsRememberLookupParent(VolCB, Mft, Name);
    if (NtfsIsLookupParent(VolCB, Name->Buffer, ParentLength))
        return NtfsReferenceDirectoryStream(VolCB, VolCB->CachedLookupParent, ParentStream);

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Name->Buffer, ParentLength, FALSE, &RemainingLength,
                                                         &Parent);
    if (NT_SUCCESS(Status))
    {
        Status = Parent && RemainingLength == 0 ? NtfsReferenceDirectoryStream(VolCB, Parent, ParentStream)
                                                : STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (Parent)
        NtfsFileRecordDestroy(Parent);
    return Status;
}

/* The record itself names the directory, as long as the file has one link with this name only */
static
NTSTATUS
NtfsReferenceParentByLink(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ PUNICODE_STRING Name,
    _Out_ PStreamContextBlock* ParentStream,
    _Out_ PUNICODE_STRING LeafName)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PNtfsFileRecord Parent;
    ULONGLONG ParentReference = 0;
    ULONGLONG Candidate;
    UNICODE_STRING LinkName;
    USHORT ParentLength;
    ULONG Context = 0;
    ULONG Matches = 0;
    NTSTATUS Status;

    *ParentStream = NULL;
    Status = NtfsSplitLinkName(Name, &ParentLength, LeafName);
    if (!NT_SUCCESS(Status))
        return Status;
    for (;;)
    {
        Status = NtfsMasterFileTableEnumerateLinks(Mft, File, &Context, &Candidate, &LinkName);
        if (Status == STATUS_NO_MORE_ENTRIES)
            break;
        if (!NT_SUCCESS(Status))
            return Status;
        if (RtlEqualUnicodeString(&LinkName, LeafName, TRUE) && (Matches == 0 || Candidate != ParentReference))
        {
            ParentReference = Candidate;
            Matches++;
        }
    }
    if (Matches != 1)
        return STATUS_NOT_FOUND;

    *ParentStream = NtfsFindStreamContext(VolCB, ParentReference, TypeIndexAllocation, L"$I30");
    if (*ParentStream)
        return STATUS_SUCCESS;
    Status = NtfsMasterFileTableGetFileRecordByReference(Mft, ParentReference, &Parent);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsReferenceDirectoryStream(VolCB, Parent, ParentStream);
    NtfsFileRecordDestroy(Parent);
    return Status;
}

/* All opens of a link agree on its state, so the first one answers for it */
static
PFileContextBlock
NtfsFirstOpenOfLink(
    _In_ PNTFS_NATIVE_LCB Lcb)
{
    PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Lcb->CcbList.Flink, NTFS_NATIVE_CCB, LcbEntry);

    ASSERT(!IsListEmpty(&Lcb->CcbList));
    return CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);
}

static
PNTFS_NATIVE_LCB
NtfsLookupChildLink(
    _In_ PVolumeContextBlock VolCB,
    _In_ PStreamContextBlock ParentStream,
    _In_ ULONGLONG FileReference,
    _In_ PCUNICODE_STRING LinkName)
{
    PLIST_ENTRY Bucket = NtfsLinkHashBucket(VolCB, &ParentStream->NativeScb, LinkName);
    PLIST_ENTRY Entry;

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PNTFS_LCB_ENTRY Candidate = CONTAINING_RECORD(Entry, NTFS_LCB_ENTRY, HashEntry);

        if (Candidate->Lcb.ParentScb == &ParentStream->NativeScb &&
            NtfsFirstOpenOfLink(&Candidate->Lcb)->StreamCB->FileReference == FileReference &&
            RtlEqualUnicodeString(&Candidate->Lcb.FileName, LinkName, FALSE))
        {
            return &Candidate->Lcb;
        }
    }
    return NULL;
}

static
NTSTATUS
NtfsFindLinkByName(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ PUNICODE_STRING Name,
    _Outptr_result_maybenull_ PNTFS_NATIVE_LCB *Link)
{
    PStreamContextBlock ParentStream;
    UNICODE_STRING LeafName;
    UNICODE_STRING LinkName;
    NTSTATUS Status;

    *Link = NULL;
    Status = NtfsReferenceNameParent(VolCB, Name, &ParentStream, &LeafName);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsMasterFileTableGetLinkName(NtfsVolumeGetMft(VolCB->DiskVolume), File, ParentStream->FileReference,
                                            &LeafName, &LinkName);
    if (NT_SUCCESS(Status))
        *Link = NtfsLookupChildLink(VolCB, ParentStream, NtfsFileRecordGetReference(File), &LinkName);
    NtfsDereferenceStreamContext(VolCB, ParentStream);
    return Status;
}

BOOLEAN
NtfsIsLinkDeletePending(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ PUNICODE_STRING Name)
{
    PNTFS_NATIVE_LCB Lcb;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    return NT_SUCCESS(NtfsFindLinkByName(VolCB, File, Name, &Lcb)) && Lcb && NtfsFirstOpenOfLink(Lcb)->DeletePending;
}

NTSTATUS
NtfsFindOpenLink(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFileContextBlock FileCB,
    _Out_ PNTFS_NATIVE_LCB* Link)
{
    *Link = FileCB->NativeCcb.Lcb;
    return *Link ? STATUS_SUCCESS : NtfsFindLinkByName(VolCB, FileCB->FileRec, &FileCB->FileName, Link);
}

static
PNTFS_LCB_ENTRY
NtfsAllocateLinkEntry(
    _In_ PCUNICODE_STRING LinkName)
{
    PNTFS_LCB_ENTRY LinkEntry;

    ASSERT(LinkName->Length <= LinkName->MaximumLength);
    LinkEntry = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*LinkEntry), TAG_NTFS);
    if (!LinkEntry)
        return NULL;
    LinkEntry->Lcb.FileName.Buffer = ExAllocatePoolWithTag(PagedPool, LinkName->Length, TAG_NTFS);
    if (!LinkEntry->Lcb.FileName.Buffer)
    {
        ExFreePoolWithTag(LinkEntry, TAG_NTFS);
        return NULL;
    }
    RtlCopyMemory(LinkEntry->Lcb.FileName.Buffer, LinkName->Buffer, LinkName->Length);
    LinkEntry->Lcb.FileName.Length = LinkEntry->Lcb.FileName.MaximumLength = LinkName->Length;
    return LinkEntry;
}

static
VOID
NtfsFreeLinkEntry(
    _In_ PNTFS_LCB_ENTRY LinkEntry)
{
    ASSERT(LinkEntry->Lcb.FileName.Buffer != NULL);
    ExFreePoolWithTag(LinkEntry->Lcb.FileName.Buffer, TAG_NTFS);
    ExFreePoolWithTag(LinkEntry, TAG_NTFS);
}

/* A new link takes *Spare and the reference in *ParentStream over */
static
NTSTATUS
NtfsJoinLink(
    _In_ PVolumeContextBlock VolCB,
    _Inout_ PFileContextBlock FileCB,
    _In_ PCUNICODE_STRING LinkName,
    _In_opt_ PNTFS_OPEN_PARENT OpenParent,
    _Inout_ PStreamContextBlock *ParentStream,
    _Inout_ PNTFS_LCB_ENTRY *Spare)
{
    PNTFS_NATIVE_LCB Lcb;

    Lcb = NtfsLookupChildLink(VolCB, *ParentStream, FileCB->StreamCB->FileReference, LinkName);
    if (Lcb)
    {
        if (NtfsFirstOpenOfLink(Lcb)->DeletePending)
            return STATUS_DELETE_PENDING;
        if (Lcb->CleanupCount == MAXULONG)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        if (!*Spare)
            return STATUS_INSUFFICIENT_RESOURCES;
        Lcb = &(*Spare)->Lcb;
        Lcb->ParentScb = &(*ParentStream)->NativeScb;
        InitializeListHead(&Lcb->CcbList);
        InsertTailList(&(*ParentStream)->NativeScb.ChildLcbList, &Lcb->ParentEntry);
        InsertTailList(NtfsLinkHashBucket(VolCB, Lcb->ParentScb, &Lcb->FileName), &(*Spare)->HashEntry);
        *ParentStream = NULL;
        *Spare = NULL;
    }
    InsertTailList(&Lcb->CcbList, &FileCB->NativeCcb.LcbEntry);
    if (Lcb->CleanupCount++ == 0)
        NtfsSetOpenParent(Lcb, OpenParent);
    else
        NtfsReleaseOpenParent(OpenParent);
    FileCB->NativeCcb.Lcb = Lcb;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsFindOwnLink(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFileContextBlock FileCB,
    _Out_ PStreamContextBlock *ParentStream,
    _Out_ PUNICODE_STRING LinkName)
{
    UNICODE_STRING LeafName;
    NTSTATUS Status = STATUS_NOT_FOUND;

    *ParentStream = NULL;
    if (!ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource))
        Status = NtfsReferenceParentByLink(VolCB, FileCB->FileRec, &FileCB->FileName, ParentStream, &LeafName);
    if (!NT_SUCCESS(Status))
        Status = NtfsReferenceNameParent(VolCB, &FileCB->FileName, ParentStream, &LeafName);
    if (!NT_SUCCESS(Status))
        return Status;
    return NtfsMasterFileTableGetLinkName(NtfsVolumeGetMft(VolCB->DiskVolume), FileCB->FileRec,
                                          (*ParentStream)->FileReference, &LeafName, LinkName);
}

NTSTATUS
NtfsRegisterOpenLink(
    _In_ PVolumeContextBlock VolCB,
    _Inout_ PFileContextBlock FileCB,
    _In_ PFILE_OBJECT FileObject)
{
    PNTFS_NATIVE_CCB Ccb = &FileCB->NativeCcb;
    PStreamContextBlock ParentStream = NULL;
    PNTFS_OPEN_PARENT OpenParent = NULL;
    PNTFS_LCB_ENTRY Spare = NULL;
    UNICODE_STRING LinkName;
    BOOLEAN Locked;
    NTSTATUS Status = STATUS_SUCCESS;

    Ccb->Lcb = NULL;
    if (!(FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID) && FileCB->FileName.Length > sizeof(WCHAR))
    {
        Status = NtfsFindOwnLink(VolCB, FileCB, &ParentStream, &LinkName);
        if (NT_SUCCESS(Status))
            Status = NtfsReferenceOpenParent(VolCB, ParentStream->FileReference, &OpenParent);
        if (!NT_SUCCESS(Status))
        {
            if (ParentStream)
                NtfsDereferenceStreamContext(VolCB, ParentStream);
            return Status;
        }
        Spare = NtfsAllocateLinkEntry(&LinkName);
    }

    Locked = NtfsLockOpenLinks(VolCB);
    if (ParentStream)
        Status = NtfsJoinLink(VolCB, FileCB, &LinkName, OpenParent, &ParentStream, &Spare);
    if (NT_SUCCESS(Status))
    {
        Ccb->FileName = FileCB->FileName;
        Ccb->FileObject = FileObject;
        InsertTailList(&FileCB->StreamCB->NativeScb.CcbList, &Ccb->StreamEntry);
        if (!Ccb->Lcb)
            NtfsIndexIdOpen(VolCB, FileCB, TRUE);
    }
    else
    {
        NtfsReleaseOpenParent(OpenParent);
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (Spare)
        NtfsFreeLinkEntry(Spare);
    if (ParentStream)
        NtfsDereferenceStreamContext(VolCB, ParentStream);
    return Status;
}

VOID
NtfsSetLinkDeletePending(
    _In_ PFileContextBlock FileCB,
    _In_ BOOLEAN DeletePending)
{
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    PLIST_ENTRY Entry;

    FileCB->DeletePending = DeletePending;
    if (!Lcb)
        return;
    for (Entry = Lcb->CcbList.Flink; Entry != &Lcb->CcbList; Entry = Entry->Flink)
    {
        PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, LcbEntry);
        PFileContextBlock Other = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

        Other->DeletePending = DeletePending;
        if (Ccb->FileObject)
            Ccb->FileObject->DeletePending = DeletePending || (Other->StreamCB && Other->StreamCB->DeletePending);
    }
}

/* Returns the entry of a link that nobody has open any more */
static
PNTFS_LCB_ENTRY
NtfsLeaveLink(
    _In_ PVolumeContextBlock VolCB,
    _Inout_ PFileContextBlock FileCB)
{
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    PNTFS_LCB_ENTRY LinkEntry = CONTAINING_RECORD(Lcb, NTFS_LCB_ENTRY, Lcb);

    if (!FileCB->CleanupComplete)
        NtfsCleanupOpenLink(VolCB, Lcb);
    RemoveEntryList(&FileCB->NativeCcb.LcbEntry);
    if (!IsListEmpty(&Lcb->CcbList))
        return NULL;
    ASSERT(Lcb->CleanupCount == 0);
    if (!NtfsIsLinkDetached(Lcb))
    {
        RemoveEntryList(&Lcb->ParentEntry);
        RemoveEntryList(&LinkEntry->HashEntry);
    }
    return LinkEntry;
}

VOID
NtfsRemoveOpenLink(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFileContextBlock FileCB)
{
    PNTFS_NATIVE_CCB Ccb = &FileCB->NativeCcb;
    PNTFS_LCB_ENTRY LinkEntry = NULL;
    PStreamContextBlock ParentStream;
    BOOLEAN Acquired;
    BOOLEAN Locked;

    KeEnterCriticalRegion();
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Locked = NtfsLockOpenLinks(VolCB);
    if (Ccb->StreamEntry.Flink)
    {
        RemoveEntryList(&Ccb->StreamEntry);
        Ccb->StreamEntry.Flink = Ccb->StreamEntry.Blink = NULL;
        if (Ccb->Lcb)
            LinkEntry = NtfsLeaveLink(VolCB, FileCB);
        else
            NtfsIndexIdOpen(VolCB, FileCB, FALSE);
        Ccb->Lcb = NULL;
        Ccb->FileObject = NULL;
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (LinkEntry)
    {
        ParentStream = CONTAINING_RECORD(LinkEntry->Lcb.ParentScb, StreamContextBlock, NativeScb);
        NtfsFreeLinkEntry(LinkEntry);
        NtfsDereferenceStreamContext(VolCB, ParentStream);
    }
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);
    KeLeaveCriticalRegion();
}
