/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find open descendants without scanning unrelated streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/openindex.h"

static
ULONG
NtfsOpenParentBucket(_In_ PVolumeContextBlock VolCB, _In_ ULONGLONG Reference)
{
    return (ULONG)(Reference % RTL_NUMBER_OF(VolCB->OpenParents));
}

static
PNTFS_OPEN_PARENT
NtfsFindOpenParent(_In_ PVolumeContextBlock VolCB, _In_ ULONGLONG Reference)
{
    PLIST_ENTRY Head = &VolCB->OpenParents[NtfsOpenParentBucket(VolCB, Reference)].Active;
    PLIST_ENTRY Entry;

    NtfsAssertOpenIndexLocked(VolCB);
    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
    {
        PNTFS_OPEN_PARENT Node = CONTAINING_RECORD(Entry, NTFS_OPEN_PARENT, Entry);

        ASSERT(Node->Users != 0);
        if (Node->Reference == Reference)
            return Node;
    }
    return NULL;
}

NTSTATUS
NtfsCheckDirectoryOpenChildren(_In_ PVolumeContextBlock VolCB, _In_ ULONGLONG DirectoryReference)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    return NtfsFindOpenParent(VolCB, DirectoryReference) ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
}

VOID
NtfsForgetOpenParent(_In_ PVolumeContextBlock VolCB, _In_ ULONGLONG Reference)
{
    ULONG Index = NtfsOpenParentBucket(VolCB, Reference);

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    if (VolCB->OpenParents[Index].Reference == Reference)
        VolCB->OpenParents[Index].Reference = 0;
}

static
NTSTATUS
NtfsReadOpenParent(_In_ PVolumeContextBlock VolCB, _In_ ULONGLONG Reference, _Out_ PULONGLONG Parent)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PNtfsFileRecord Record;
    ULONG Context = 0;
    UNICODE_STRING Name;
    NTSTATUS Status;

    Status = NtfsMasterFileTableGetFileRecordByReference(Mft, Reference, &Record);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!(NtfsFileRecordGetHeader(Record)->Flags & FR_IS_DIRECTORY))
        Status = STATUS_FILE_CORRUPT_ERROR;
    else
        Status = NtfsMasterFileTableEnumerateLinks(Mft, Record, &Context, Parent, &Name);
    NtfsFileRecordDestroy(Record);
    return Status == STATUS_NO_MORE_ENTRIES ? STATUS_FILE_CORRUPT_ERROR : Status;
}

NTSTATUS
NtfsReferenceOpenParent(_In_ PVolumeContextBlock VolCB,
                        _In_ ULONGLONG Reference,
                        _Outptr_result_maybenull_ PNTFS_OPEN_PARENT *Result)
{
    PNTFS_OPEN_PARENT Pending = NULL, Parent = NULL, Node;
    ULONGLONG Checkpoint = Reference, Interval = 1, Distance = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Locked = NtfsLockOpenLinks(VolCB);

    *Result = NULL;
    while ((Reference & 0x0000ffffffffffffULL) != _Root)
    {
        ULONG Index = NtfsOpenParentBucket(VolCB, Reference);
        ULONGLONG Above;

        Parent = NtfsFindOpenParent(VolCB, Reference);
        if (Parent)
        {
            ASSERT(Parent->Users < MAXULONG_PTR);
            Parent->Users++;
            break;
        }
        if (VolCB->OpenParents[Index].Reference == Reference)
        {
            Above = VolCB->OpenParents[Index].Parent;
        }
        else
        {
            NtfsUnlockOpenLinks(VolCB, Locked);
            Status = NtfsReadOpenParent(VolCB, Reference, &Above);
            Locked = NtfsLockOpenLinks(VolCB);
            if (!NT_SUCCESS(Status))
                break;
            VolCB->OpenParents[Index].Reference = Reference;
            VolCB->OpenParents[Index].Parent = Above;
        }
        if (!Above || Above == Checkpoint)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        if (++Distance == Interval)
        {
            Checkpoint = Above;
            Distance = 0;
            Interval *= 2;
        }
        Node = ExAllocatePoolWithTag(PagedPool, sizeof(*Node), TAG_NTFS);
        if (!Node)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        Node->Reference = Reference;
        Node->Parent = Pending;
        Pending = Node;
        Reference = Above;
    }

    while (Pending)
    {
        PNTFS_OPEN_PARENT Existing;

        Node = Pending;
        Pending = Node->Parent;
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Node, TAG_NTFS);
            continue;
        }
        Existing = NtfsFindOpenParent(VolCB, Node->Reference);
        if (Existing)
        {
            ASSERT(Existing->Parent == Parent);
            NtfsReleaseOpenParent(Parent);
            ExFreePoolWithTag(Node, TAG_NTFS);
            ASSERT(Existing->Users < MAXULONG_PTR);
            Existing->Users++;
            Parent = Existing;
        }
        else
        {
            Node->Users = 1;
            Node->Parent = Parent;
            InsertTailList(&VolCB->OpenParents[NtfsOpenParentBucket(VolCB, Node->Reference)].Active, &Node->Entry);
            Parent = Node;
        }
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    *Result = Parent;
    return Status;
}

NTSTATUS
NtfsGetIdRenamePrefix(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _Out_ PUNICODE_STRING Prefix)
{
    ULONG Length, Capacity = MAXUSHORT / sizeof(WCHAR);
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    RtlZeroMemory(Prefix, sizeof(*Prefix));
    if (IsListEmpty(&VolCB->IdOpens) || !(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY))
        return STATUS_SUCCESS;

    /* An ID path can spell out a directory opened through a short name. */
    Prefix->Buffer = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(WCHAR), TAG_NTFS);
    if (!Prefix->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsMasterFileTableGetPathFromFileReference(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                         FileCB->StreamCB->FileReference,
                                                         Prefix->Buffer, Capacity, &Length);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Length <= Capacity);
        Prefix->Length = Prefix->MaximumLength = (USHORT)(Length * sizeof(WCHAR));
    }
    return Status;
}

ULONG
NtfsIdPrefixLength(_In_ PCUNICODE_STRING Name, _In_ PCUNICODE_STRING Prefix)
{
    ULONG Length = Prefix->Length / sizeof(WCHAR);

    if (Length && RtlPrefixUnicodeString(Prefix, Name, TRUE) &&
        (Name->Length == Prefix->Length || Name->Buffer[Length] == L'\\' || Name->Buffer[Length] == L':'))
    {
        return Length;
    }
    return 0;
}

SIZE_T
NtfsCollectOpenByIdBelow(_In_ PVolumeContextBlock VolCB,
                         _In_ PFileContextBlock FileCB,
                         _In_ PCUNICODE_STRING Prefix,
                         _Out_writes_opt_(Capacity) PFileContextBlock *Files,
                         _In_ SIZE_T Capacity)
{
    BOOLEAN Directory;
    PLIST_ENTRY Head, Entry;
    SIZE_T Found = 0;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    if (IsListEmpty(&VolCB->IdOpens))
        return 0;
    Directory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    Head = Directory ? &VolCB->IdOpens : &FileCB->StreamCB->NativeScb.CcbList;
    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
    {
        PNTFS_NATIVE_CCB Ccb = Directory ? CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, LcbEntry)
                                         : CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, StreamEntry);
        PFileContextBlock Other = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

        ASSERT(!Directory || !Ccb->Lcb);
        if (Other == FileCB || !(Other->CreateOptions & FILE_OPEN_BY_FILE_ID) || Ccb->Lcb ||
            (!NtfsIdPrefixLength(&Other->FileName, &FileCB->FileName) && !NtfsIdPrefixLength(&Other->FileName, Prefix)))
            continue;
        if (Files)
        {
            ASSERT(Found < Capacity);
            if (Found == Capacity)
                break;
            Files[Found] = Other;
        }
        Found++;
    }
    return Found;
}
