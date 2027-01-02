/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new file information
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/information.h"
#include "include/openindex.h"

static
BOOLEAN
NtfsIsFileRecordOpen(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG RecordNumber)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, RecordNumber);
    BOOLEAN Open = FALSE;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    NtfsLockStreamBucket(VolCB, RecordNumber);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if ((StreamCB->FileReference & 0x0000FFFFFFFFFFFFULL) != RecordNumber)
            continue;
        if (ReadAcquire(&StreamCB->UncleanCount) || StreamCB->ShareAccess.OpenCount || StreamCB->DirectExtending ||
            ExIsResourceAcquiredSharedLite(&StreamCB->PagingIoResource) ||
            !ExAcquireResourceExclusiveLite(&StreamCB->PagingIoResource, FALSE))
        {
            Open = TRUE;
            break;
        }
        ExReleaseResourceLite(&StreamCB->PagingIoResource);
    }
    NtfsUnlockStreamBucket(VolCB, RecordNumber);
    return Open;
}

static
VOID
NtfsMarkFileRecordStreamsDeleted(_In_ PVolumeContextBlock VolCB,
                                 _In_ ULONGLONG RecordNumber)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, RecordNumber);

    NtfsLockStreamBucket(VolCB, RecordNumber);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if ((StreamCB->FileReference & 0x0000FFFFFFFFFFFFULL) == RecordNumber)
        {
            StreamCB->Deleted = TRUE;
            StreamCB->SizePending = FALSE;
        }
    }
    NtfsUnlockStreamBucket(VolCB, RecordNumber);
}

static
NTSTATUS
NtfsCheckNamespaceAccess(
    _In_ PVolumeContextBlock VolCB,
    _In_ PUNICODE_STRING ParentName,
    _In_opt_ PFILE_OBJECT ParentObject,
    _In_opt_ PNtfsFileRecord ReplacedFile,
    _In_ ACCESS_MASK ParentAccess,
    _In_ KPROCESSOR_MODE AccessMode)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    PPRIVILEGE_SET Privileges = NULL;
    PNtfsFileRecord Parent = NULL;
    PFileContextBlock ParentFileCB;
    ACCESS_MASK GrantedAccess;
    ULONG RemainingNameLength = 0;
    NTSTATUS Status;

    if (AccessMode == KernelMode)
        return STATUS_SUCCESS;
    if (ParentObject && !ReplacedFile)
    {
        ParentFileCB = NtfsGetFileContext(ParentObject);
        return ParentFileCB &&
               (ParentFileCB->DesiredAccess & ParentAccess) == ParentAccess
            ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
    }

    SeCaptureSubjectContext(&SubjectContext);
    if (ReplacedFile)
    {
        Status = NtfsCheckRecordAccess(ReplacedFile, &SubjectContext,
                                       DELETE, 0, AccessMode,
                                       &GrantedAccess, &Privileges);
        if (Privileges)
        {
            SeFreePrivileges(Privileges);
            Privileges = NULL;
        }
        if (Status != STATUS_ACCESS_DENIED)
            goto Done;
    }

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(
        NtfsVolumeGetMft(VolCB->DiskVolume), ParentName->Buffer,
        ParentName->Length / sizeof(WCHAR), TRUE, &RemainingNameLength, &Parent);
    if (NT_SUCCESS(Status) &&
        (RemainingNameLength != 0 || !Parent ||
         !(NtfsFileRecordGetHeader(Parent)->Flags & FR_IS_DIRECTORY)))
    {
        Status = STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (NT_SUCCESS(Status))
        Status = NtfsCheckRecordAccess(Parent, &SubjectContext,
                                       ParentAccess, 0, AccessMode,
                                       &GrantedAccess, &Privileges);

Done:
    if (Privileges)
        SeFreePrivileges(Privileges);
    if (Parent)
        NtfsFileRecordDestroy(Parent);
    SeReleaseSubjectContext(&SubjectContext);
    return Status;
}

static
NTSTATUS
NtfsCheckReplacedReadOnly(_In_ PNtfsFileRecord ReplacedFile,
                          _In_ ULONG RenameFlags,
                          _In_ KPROCESSOR_MODE AccessMode)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    NtfsFileBasicInformation Basic;
    PPRIVILEGE_SET Privileges = NULL;
    ACCESS_MASK GrantedAccess;
    NTSTATUS Status;

    Status = NtfsFileRecordGetBasicInformation(ReplacedFile, &Basic);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!(Basic.FileAttributes & FILE_ATTRIBUTE_READONLY))
        return STATUS_SUCCESS;
    if (!(RenameFlags & FILE_RENAME_IGNORE_READONLY_ATTRIBUTE))
        return STATUS_ACCESS_DENIED;
    if (AccessMode == KernelMode)
        return STATUS_SUCCESS;

    SeCaptureSubjectContext(&SubjectContext);
    Status = NtfsCheckRecordAccess(ReplacedFile, &SubjectContext, FILE_WRITE_ATTRIBUTES, 0,
                                   AccessMode, &GrantedAccess, &Privileges);
    if (Privileges)
        SeFreePrivileges(Privileges);
    SeReleaseSubjectContext(&SubjectContext);
    return Status;
}

static
NTSTATUS
NtfsCheckReplacedFile(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _In_ PUNICODE_STRING ParentName,
                      _In_ PNtfsFileRecord ReplacedFile,
                      _In_ ULONG RenameFlags,
                      _In_ BOOLEAN Link,
                      _In_ KPROCESSOR_MODE AccessMode)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Link || !FileCB->RestoreAccess || !(FileCB->CreateOptions & FILE_OPEN_FOR_BACKUP_INTENT))
        Status = NtfsCheckNamespaceAccess(VolCB, ParentName, NULL, ReplacedFile, FILE_DELETE_CHILD, AccessMode);
    if (NT_SUCCESS(Status))
        Status = NtfsCheckReplacedReadOnly(ReplacedFile, RenameFlags, AccessMode);
    return Status;
}

NTSTATUS
NtfsCheckReplacedName(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _In_ PUNICODE_STRING ParentName,
                      _In_ PCUNICODE_STRING ReplacedName,
                      _In_ ULONG RenameFlags,
                      _In_ BOOLEAN Link,
                      _In_ KPROCESSOR_MODE AccessMode)
{
    PNtfsFileRecord ReplacedFile = NULL;
    ULONG RemainingNameLength = 0;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), ReplacedName->Buffer,
                                                         ReplacedName->Length / sizeof(WCHAR), TRUE,
                                                         &RemainingNameLength, &ReplacedFile);
    if (NT_SUCCESS(Status) && (RemainingNameLength != 0 || !ReplacedFile))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Status))
        Status = NtfsCheckReplacedFile(VolCB, FileCB, ParentName, ReplacedFile, RenameFlags, Link, AccessMode);
    if (ReplacedFile)
        NtfsFileRecordDestroy(ReplacedFile);
    return Status;
}

static
VOID
NtfsTargetLeaf(_Inout_ PUNICODE_STRING Name)
{
    USHORT End, Start;

    ASSERT(Name->Buffer != NULL);
    ASSERT(Name->Length != 0);
    ASSERT(Name->Length % sizeof(WCHAR) == 0);
    ASSERT(Name->Length <= Name->MaximumLength);

    End = Name->Length / sizeof(WCHAR);
    if (Name->Buffer[End - 1] == L'\\')
        --End;
    Start = End;
    while (Start && Name->Buffer[Start - 1] != L'\\')
        --Start;
    Name->Buffer += Start;
    Name->Length = Name->MaximumLength = (End - Start) * sizeof(WCHAR);
}

static
NTSTATUS
NtfsSetTransactedName(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _In_opt_ PFILE_OBJECT TargetFileObject,
                      _In_opt_ PFileContextBlock TargetFileCB,
                      _In_ PUNICODE_STRING ParentName,
                      _In_ PCUNICODE_STRING LeafName,
                      _In_ ACCESS_MASK AddAccess,
                      _In_ ULONG RenameFlags,
                      _In_ BOOLEAN Link,
                      _In_ KPROCESSOR_MODE AccessMode)
{
    UNICODE_STRING LogicalParent = { 0 };
    NTSTATUS Status;

    if (!TargetFileObject)
    {
        Status = NtfsTxfResolveParent(FileCB, &LogicalParent);
        if (!NT_SUCCESS(Status))
            return Status;
        ParentName = &LogicalParent;
    }
    Status = NtfsCheckNamespaceAccess(VolCB, ParentName, TargetFileObject, NULL, AddAccess, AccessMode);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsTxfRename(VolCB, FileCB, TargetFileObject ? TargetFileCB : NULL, ParentName, LeafName,
                               RenameFlags, AccessMode, Link);
    }
    if (LogicalParent.Buffer)
        ExFreePool(LogicalParent.Buffer);
    return Status;
}

static
NTSTATUS
NtfsSetLinkInformation(_In_ PVolumeContextBlock VolCB,
                       _In_ PFileContextBlock FileCB,
                       _In_ PIO_STACK_LOCATION IrpSp,
                       _In_ PFILE_LINK_INFORMATION LinkInfo,
                       _In_ ULONG BufferLength,
                       _In_ KPROCESSOR_MODE AccessMode)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PFILE_OBJECT TargetFileObject;
    PFileContextBlock TargetFileCB = NULL;
    PNtfsFileRecord ExistingRecord = NULL;
    PNtfsFileRecord RefreshedRecord = NULL;
    UNICODE_STRING ParentName;
    UNICODE_STRING LeafName;
    UNICODE_STRING NewName;
    ULONGLONG ExistingRecordNumber;
    ULONG RemainingNameLength = 0;
    USHORT PrefixLength;
    USHORT Index;
    NTSTATUS Status;
    BOOLEAN RootParent;
    BOOLEAN ReplaceIfExists;
    BOOLEAN ExistingIsDirectory;
    BOOLEAN RecordDeleted = FALSE;
    ULONG LinkAttributes = 0;

    if (BufferLength < FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) || LinkInfo->FileNameLength == 0 ||
        (LinkInfo->FileNameLength & (sizeof(WCHAR) - 1)) != 0 ||
        BufferLength - FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) < LinkInfo->FileNameLength)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (LinkInfo->FileNameLength > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    if (FileCB->IsVolumeOpen || FileCB->FileName.Length <= sizeof(WCHAR) || FileCB->RequestedStream || !FileCB->FileRec)
        return STATUS_INVALID_PARAMETER;
    if (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
        return STATUS_FILE_IS_A_DIRECTORY;
    if (FileCB->DeletePending)
        return STATUS_DELETE_PENDING;
    ReplaceIfExists = IrpSp->Parameters.SetFile.ReplaceIfExists || LinkInfo->ReplaceIfExists;

    LeafName.Buffer = LinkInfo->FileName;
    LeafName.Length = LeafName.MaximumLength = (USHORT)LinkInfo->FileNameLength;
    TargetFileObject = IrpSp->Parameters.SetFile.FileObject;
    if (TargetFileObject)
    {
        TargetFileCB = NtfsGetFileContext(TargetFileObject);
        if (!TargetFileCB || !TargetFileCB->FileRec ||
            !(NtfsFileRecordGetHeader(TargetFileCB->FileRec)->Flags & FR_IS_DIRECTORY))
        {
            return STATUS_INVALID_PARAMETER;
        }
        ParentName = TargetFileCB->FileName;
        NtfsTargetLeaf(&LeafName);
    }
    else
    {
        PWCHAR OldLeafName;
        USHORT OldLeafLength;
        USHORT ParentLength;

        if (!NtfsSplitParentName(&FileCB->FileName, &ParentLength, &OldLeafName, &OldLeafLength))
            return STATUS_OBJECT_PATH_INVALID;
        ParentName.Buffer = FileCB->FileName.Buffer;
        ParentName.Length = ParentLength * sizeof(WCHAR);
    }
    ParentName.MaximumLength = ParentName.Length;

    if (LeafName.Length == 0 || ParentName.Length == 0)
        return STATUS_OBJECT_NAME_INVALID;
    for (Index = 0; Index < LeafName.Length / sizeof(WCHAR); Index++)
    {
        if (LeafName.Buffer[Index] == L'\\' || LeafName.Buffer[Index] == L'/' ||
            (!TargetFileObject && LeafName.Buffer[Index] == L':'))
        {
            return STATUS_OBJECT_NAME_INVALID;
        }
    }

    if (FileCB->Txf)
    {
        return NtfsSetTransactedName(VolCB, FileCB, TargetFileObject, TargetFileCB, &ParentName, &LeafName, FILE_ADD_FILE,
                                     ReplaceIfExists ? FILE_RENAME_REPLACE_IF_EXISTS : 0, TRUE, AccessMode);
    }
    Status = NtfsCheckNamespaceAccess(VolCB, &ParentName, TargetFileObject,
                                      NULL, FILE_ADD_FILE, AccessMode);
    if (!NT_SUCCESS(Status))
        return Status;

    RootParent = ParentName.Length == sizeof(WCHAR) && ParentName.Buffer[0] == L'\\';
    if ((ULONG)ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    NewName.Length = ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length;
    NewName.MaximumLength = NewName.Length;
    NewName.Buffer = ExAllocatePoolWithTag(PagedPool, NewName.Length, TAG_NTFS);
    if (!NewName.Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    PrefixLength = RootParent ? 0 : ParentName.Length;
    if (PrefixLength)
        RtlCopyMemory(NewName.Buffer, ParentName.Buffer, PrefixLength);
    NewName.Buffer[PrefixLength / sizeof(WCHAR)] = L'\\';
    RtlCopyMemory((PUCHAR)NewName.Buffer + PrefixLength + sizeof(WCHAR), LeafName.Buffer, LeafName.Length);
    Status = NtfsTxfCheckNewName(VolCB, &NewName);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
        return Status;
    }

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, NewName.Buffer, NewName.Length / sizeof(WCHAR), TRUE,
                                                         &RemainingNameLength, &ExistingRecord);
    if (NT_SUCCESS(Status) && RemainingNameLength == 0 && ExistingRecord)
    {
        ExistingRecordNumber = NtfsFileRecordGetNumber(ExistingRecord);
        ExistingIsDirectory = !!(NtfsFileRecordGetHeader(ExistingRecord)->Flags & FR_IS_DIRECTORY);
        if (ReplaceIfExists &&
            ExistingRecordNumber != NtfsFileRecordGetNumber(FileCB->FileRec) &&
            !ExistingIsDirectory)
        {
            Status = NtfsCheckReplacedFile(VolCB, FileCB, &ParentName, ExistingRecord, 0, TRUE, AccessMode);
            if (!NT_SUCCESS(Status))
            {
                NtfsFileRecordDestroy(ExistingRecord);
                ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
                return Status;
            }
        }
        NtfsFileRecordDestroy(ExistingRecord);
        ExistingRecord = NULL;

        if (!ReplaceIfExists)
        {
            ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
            return STATUS_OBJECT_NAME_COLLISION;
        }
        if (ExistingRecordNumber == NtfsFileRecordGetNumber(FileCB->FileRec))
        {
            Status = NtfsMasterFileTableRenameFile(Mft, NewName.Buffer, NewName.Length / sizeof(WCHAR),
                                                   NewName.Buffer, NewName.Length / sizeof(WCHAR));
            if (NT_SUCCESS(Status))
            {
                NtfsEvictCachedRecord(VolCB, NewName.Buffer, NewName.Length / sizeof(WCHAR), FALSE);
            }
            goto RefreshRecord;
        }
        if (ExistingIsDirectory || NtfsIsFileRecordOpen(VolCB, ExistingRecordNumber))
        {
            ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
            return STATUS_ACCESS_DENIED;
        }

        /* TODO: the replaced file gets no FILE_DELETE close record in the change journal */
        Status = NtfsMasterFileTableDeleteFileEx(Mft, NewName.Buffer, NewName.Length / sizeof(WCHAR), FALSE,
                                                NULL, TRUE, &RecordDeleted);
        if (RecordDeleted)
            NtfsMarkFileRecordStreamsDeleted(VolCB, ExistingRecordNumber);
        NtfsEvictCachedRecord(VolCB, NewName.Buffer, (USHORT)(NewName.Length / sizeof(WCHAR)), RecordDeleted);
        NtfsEvictCachedRecordsOfFile(VolCB, ExistingRecordNumber);
        InterlockedIncrement(&VolCB->DirGeneration);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
            return Status;
        }
    }
    else if (ExistingRecord)
    {
        NtfsFileRecordDestroy(ExistingRecord);
    }

    if (NtfsUsnActive(VolCB))
    {
        NtfsFileBasicInformation LinkBasic;

        if (NT_SUCCESS(NtfsFileRecordGetBasicInformation(FileCB->FileRec, &LinkBasic)))
            LinkAttributes = LinkBasic.FileAttributes;
    }
    Status = NtfsMasterFileTableCreateHardLink(Mft, FileCB->FileName.Buffer, FileCB->FileName.Length / sizeof(WCHAR),
                                               NewName.Buffer, NewName.Length / sizeof(WCHAR));
    if (NT_SUCCESS(Status) && NtfsUsnActive(VolCB))
    {
        PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
        NTFS_USN_LINK Link;

        Link.ParentReference = TargetFileCB ? NtfsFileRecordGetReference(TargetFileCB->FileRec) :
                               Lcb && Lcb->ParentScb ?
                                   CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference : 0;
        Link.Name = &LeafName;
        Link.FileAttributes = LinkAttributes;
        NtfsUsnPostChange(VolCB, FileCB, USN_REASON_HARD_LINK_CHANGE, Link.ParentReference ? &Link : NULL);
    }
RefreshRecord:
    if (NT_SUCCESS(Status))
    {
        NtfsEvictCachedRecord(VolCB, FileCB->FileName.Buffer, FileCB->FileName.Length / sizeof(WCHAR), FALSE);
        NtfsForgetMissingName(VolCB, NewName.Buffer, NewName.Length / sizeof(WCHAR));
        InterlockedIncrement(&VolCB->DirGeneration);

        RemainingNameLength = 0;
        if (NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, FileCB->FileName.Buffer,
                                                                   FileCB->FileName.Length / sizeof(WCHAR), TRUE,
                                                                   &RemainingNameLength, &RefreshedRecord)) &&
            RemainingNameLength == 0)
        {
            Status = NtfsFileRecordRefresh(FileCB->FileRec, RefreshedRecord);
        }
        if (RefreshedRecord)
            NtfsFileRecordDestroy(RefreshedRecord);
    }

    ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
    return Status;
}

static
VOID
NtfsFreeRenameNames(_In_opt_ PFileContextBlock* Files,
                     _In_opt_ PUNICODE_STRING Names,
                     _In_ SIZE_T Count)
{
    SIZE_T Index;

    if (Names)
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (Names[Index].Buffer)
                ExFreePoolWithTag(Names[Index].Buffer, TAG_NTFS);
        }
        ExFreePoolWithTag(Names, TAG_NTFS);
    }
    if (Files)
        ExFreePoolWithTag(Files, TAG_NTFS);
}

static
NTSTATUS
NtfsPrepareRenameNames(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _In_opt_ PNTFS_NATIVE_LCB Lcb,
                        _In_ PUNICODE_STRING NewName,
                        _In_ PCUNICODE_STRING Prefix,
                        _Out_ PFileContextBlock** Files,
                        _Out_ PUNICODE_STRING* Names,
                        _Out_ PSIZE_T Count)
{
    PLIST_ENTRY Entry;
    SIZE_T Index = 1, LinkCount, ById;
    NTSTATUS Status = STATUS_SUCCESS;

    *Files = NULL;
    *Names = NULL;
    *Count = 1;
    if (Lcb)
    {
        for (Entry = Lcb->CcbList.Flink; Entry != &Lcb->CcbList; Entry = Entry->Flink)
        {
            PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, LcbEntry);

            if (Ccb != &FileCB->NativeCcb)
                (*Count)++;
        }
    }
    LinkCount = *Count;
    ById = NtfsCollectOpenByIdBelow(VolCB, FileCB, Prefix, NULL, 0);
    if (ById > MAXULONG_PTR / sizeof(**Files) - *Count)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Count += ById;
    if (*Count > MAXULONG_PTR / sizeof(**Files) ||
        *Count > MAXULONG_PTR / sizeof(**Names))
        return STATUS_INSUFFICIENT_RESOURCES;
    *Files = ExAllocatePoolWithTag(PagedPool, *Count * sizeof(**Files), TAG_NTFS);
    *Names = ExAllocatePoolZero(PagedPool, *Count * sizeof(**Names), TAG_NTFS);
    if (!*Files || !*Names)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Failure;
    }
    (*Files)[0] = FileCB;
    if (Lcb)
    {
        for (Entry = Lcb->CcbList.Flink; Entry != &Lcb->CcbList; Entry = Entry->Flink)
        {
            PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, LcbEntry);

            if (Ccb != &FileCB->NativeCcb)
                (*Files)[Index++] = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);
        }
    }
    ASSERT(Index == LinkCount);
    *Count = LinkCount + NtfsCollectOpenByIdBelow(VolCB, FileCB, Prefix, *Files + LinkCount, ById);
    ASSERT(*Count == LinkCount + ById);
    for (Index = 0; Index < *Count; Index++)
    {
        PFileContextBlock Other = (*Files)[Index];
        ULONG Offset;
        ULONG SuffixLength;
        ULONG Length;

        if (Index >= LinkCount)
        {
            Offset = NtfsIdPrefixLength(&Other->FileName, &FileCB->FileName);
            if (!Offset)
                Offset = Prefix->Length / sizeof(WCHAR);
            ASSERT(Offset && Offset * sizeof(WCHAR) <= Other->FileName.Length);
        }
        else
        {
            for (Offset = 0; Offset < Other->FileName.Length / sizeof(WCHAR); Offset++)
            {
                if (Other->FileName.Buffer[Offset] == L':')
                    break;
            }
        }
        SuffixLength = Other->FileName.Length - Offset * sizeof(WCHAR);
        Length = NewName->Length + SuffixLength;
        if (Length > MAXUSHORT)
        {
            Status = STATUS_NAME_TOO_LONG;
            goto Failure;
        }
        (*Names)[Index].Buffer = ExAllocatePoolWithTag(PagedPool, Length, TAG_NTFS);
        if (!(*Names)[Index].Buffer)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Failure;
        }
        RtlCopyMemory((*Names)[Index].Buffer, NewName->Buffer, NewName->Length);
        RtlCopyMemory((PUCHAR)(*Names)[Index].Buffer + NewName->Length,
                      Other->FileName.Buffer + Offset, SuffixLength);
        (*Names)[Index].Length = (*Names)[Index].MaximumLength = (USHORT)Length;
    }
    return STATUS_SUCCESS;

Failure:
    NtfsFreeRenameNames(*Files, *Names, *Count);
    *Files = NULL;
    *Names = NULL;
    *Count = 0;
    return Status;
}

NTSTATUS
NtfsCaptureNotifyName(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB)
{
    ULONG Capacity = MAXUSHORT / sizeof(WCHAR) - 1;
    ULONG Length = 0;
    PWCHAR Buffer;
    PWCHAR Name;
    PWCHAR OldName;
    NTSTATUS Status;

    Buffer = ExAllocatePoolWithTag(PagedPool, MAXUSHORT, TAG_NTFS);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsMasterFileTableGetPathFromFileReference(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                         FileCB->StreamCB->FileReference,
                                                         Buffer,
                                                         Capacity,
                                                         &Length);
    if (NT_SUCCESS(Status) && Length == 0)
        Status = STATUS_OBJECT_PATH_INVALID;
    if (NT_SUCCESS(Status))
    {
        Name = ExAllocatePoolWithTag(PagedPool, Length * sizeof(WCHAR), TAG_NTFS);
        if (!Name)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            RtlCopyMemory(Name, Buffer, Length * sizeof(WCHAR));
            OldName = FileCB->NotifyName.Buffer;
            FileCB->NotifyName.Buffer = Name;
            FileCB->NotifyName.Length = (USHORT)(Length * sizeof(WCHAR));
            FileCB->NotifyName.MaximumLength = FileCB->NotifyName.Length;
            if (OldName)
                ExFreePoolWithTag(OldName, TAG_NTFS);
        }
    }
    ExFreePoolWithTag(Buffer, TAG_NTFS);
    return Status;
}

VOID
NtfsReportNameChange(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG ParentReference,
                     _In_ PCUNICODE_STRING LeafName,
                     _In_ ULONG FilterMatch,
                     _In_ ULONG Action)
{
    ULONG Capacity = MAXUSHORT / sizeof(WCHAR) - 1;
    ULONG Length = 0;
    UNICODE_STRING FullName;
    PWCHAR Buffer;

    if (!VolCB->NotifySync || !VolCB->DiskVolume || LeafName->Length == 0 ||
        IsListEmpty(&VolCB->NotifyList))
    {
        return;
    }
    Buffer = ExAllocatePoolWithTag(PagedPool, MAXUSHORT, TAG_NTFS);
    if (!Buffer)
        return;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (NT_SUCCESS(NtfsMasterFileTableGetPathFromFileReference(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                               ParentReference,
                                                               Buffer,
                                                               Capacity,
                                                               &Length)) &&
        Length != 0 &&
        Length + 1 + LeafName->Length / sizeof(WCHAR) <= Capacity)
    {
        if (Length != 1)
            Buffer[Length++] = L'\\';
        RtlCopyMemory(&Buffer[Length], LeafName->Buffer, LeafName->Length);
        FullName.Buffer = Buffer;
        FullName.Length = (USHORT)(Length * sizeof(WCHAR) + LeafName->Length);
        FullName.MaximumLength = FullName.Length;
        FsRtlNotifyFullReportChange(VolCB->NotifySync,
                                    &VolCB->NotifyList,
                                    (PSTRING)&FullName,
                                    (USHORT)(Length * sizeof(WCHAR)),
                                    NULL,
                                    NULL,
                                    FilterMatch,
                                    Action,
                                    NULL);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    ExFreePoolWithTag(Buffer, TAG_NTFS);
}

VOID
NtfsReportFileChange(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB,
                     _In_ ULONG FilterMatch,
                     _In_ ULONG Action)
{
    PNTFS_NATIVE_LCB Lcb;

    if (!VolCB->NotifySync || IsListEmpty(&VolCB->NotifyList))
        return;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Lcb = FileCB->NativeCcb.Lcb;
    if (Lcb)
    {
        NtfsReportNameChange(VolCB,
                             CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference,
                             &Lcb->FileName,
                             FilterMatch,
                             Action);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}

typedef struct _NTFS_STREAM_RENAME
{
    PFileContextBlock File;
    UNICODE_STRING FileName;
    PWSTR StreamName;
} NTFS_STREAM_RENAME, *PNTFS_STREAM_RENAME;

static
BOOLEAN
NtfsIsValidStreamComponent(_In_reads_(Length) PCWSTR Name,
                           _In_ USHORT Length)
{
    USHORT Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Name[Index] == L'\\' || Name[Index] == L'/' || Name[Index] == L':' || Name[Index] == UNICODE_NULL)
            return FALSE;
    }
    return TRUE;
}

static
PStreamContextBlock
NtfsFindDataStreamContext(_In_ PVolumeContextBlock VolCB,
                          _In_ ULONGLONG FileReference,
                          _In_ PCUNICODE_STRING StreamName)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    PLIST_ENTRY Entry;

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference == FileReference && StreamCB->RequestedType == TypeData &&
            RtlEqualUnicodeString(&StreamCB->RequestedStream, StreamName, TRUE))
        {
            return StreamCB;
        }
    }
    return NULL;
}

static
VOID
NtfsFreeStreamRenames(_In_opt_ PNTFS_STREAM_RENAME Renames,
                      _In_ SIZE_T Count)
{
    SIZE_T Index;

    if (!Renames)
        return;
    for (Index = 0; Index < Count; Index++)
    {
        if (Renames[Index].FileName.Buffer)
            ExFreePoolWithTag(Renames[Index].FileName.Buffer, TAG_NTFS);
        if (Renames[Index].StreamName)
            ExFreePoolWithTag(Renames[Index].StreamName, TAG_NTFS);
    }
    ExFreePoolWithTag(Renames, TAG_NTFS);
}

static
NTSTATUS
NtfsPrepareStreamRenames(_In_ PStreamContextBlock StreamCB,
                         _In_ PCUNICODE_STRING NewStream,
                         _Out_ PNTFS_STREAM_RENAME* Renames,
                         _Out_ PSIZE_T Count)
{
    PNTFS_STREAM_RENAME List;
    PLIST_ENTRY Entry;
    SIZE_T Total = 0;
    SIZE_T Index = 0;

    *Renames = NULL;
    *Count = 0;
    for (Entry = StreamCB->NativeScb.CcbList.Flink; Entry != &StreamCB->NativeScb.CcbList; Entry = Entry->Flink)
        Total++;
    if (!Total)
        return STATUS_SUCCESS;
    if (Total > MAXULONG_PTR / sizeof(*List))
        return STATUS_INSUFFICIENT_RESOURCES;
    List = ExAllocatePoolZero(PagedPool, Total * sizeof(*List), TAG_NTFS);
    if (!List)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (Entry = StreamCB->NativeScb.CcbList.Flink;
         Entry != &StreamCB->NativeScb.CcbList && Index < Total;
         Entry = Entry->Flink, Index++)
    {
        PFileContextBlock Other =
            CONTAINING_RECORD(CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, StreamEntry), FileContextBlock, NativeCcb);
        USHORT Base = 0;
        ULONG Length;

        List[Index].File = Other;
        while (Base < Other->FileName.Length / sizeof(WCHAR) && Other->FileName.Buffer[Base] != L':')
            Base++;
        Length = Base * sizeof(WCHAR) + (NewStream->Length ? sizeof(WCHAR) + NewStream->Length : 0);
        if (Length > MAXUSHORT)
        {
            NtfsFreeStreamRenames(List, Total);
            return STATUS_NAME_TOO_LONG;
        }
        List[Index].FileName.Buffer = ExAllocatePoolWithTag(PagedPool, max(Length, sizeof(WCHAR)), TAG_NTFS);
        if (NewStream->Length)
            List[Index].StreamName = ExAllocatePoolWithTag(PagedPool, NewStream->Length + sizeof(WCHAR), TAG_NTFS);
        if (!List[Index].FileName.Buffer || (NewStream->Length && !List[Index].StreamName))
        {
            NtfsFreeStreamRenames(List, Total);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlCopyMemory(List[Index].FileName.Buffer, Other->FileName.Buffer, Base * sizeof(WCHAR));
        if (NewStream->Length)
        {
            List[Index].FileName.Buffer[Base] = L':';
            RtlCopyMemory(List[Index].FileName.Buffer + Base + 1, NewStream->Buffer, NewStream->Length);
            RtlCopyMemory(List[Index].StreamName, NewStream->Buffer, NewStream->Length);
            List[Index].StreamName[NewStream->Length / sizeof(WCHAR)] = UNICODE_NULL;
        }
        List[Index].FileName.Length = List[Index].FileName.MaximumLength = (USHORT)Length;
    }

    *Renames = List;
    *Count = Index;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsRenameStream(_In_ PVolumeContextBlock VolCB,
                 _In_ PFileContextBlock FileCB,
                 _In_ PFILE_OBJECT FileObject,
                 _In_ PCUNICODE_STRING NewStreamName,
                 _In_ BOOLEAN ReplaceIfExists)
{
    static const UNICODE_STRING DataType = RTL_CONSTANT_STRING(L"$DATA");
    static const UNICODE_STRING IndexType = RTL_CONSTANT_STRING(L"$INDEX_ALLOCATION");
    UNICODE_STRING StreamName;
    UNICODE_STRING TypeName;
    UNICODE_STRING OldStream;
    PNTFS_STREAM_RENAME Renames = NULL;
    PStreamContextBlock StreamCB = FileCB->StreamCB;
    PStreamContextBlock TargetCB;
    PWSTR NewName = NULL;
    SIZE_T RenameCount = 0;
    SIZE_T Index;
    USHORT Characters = NewStreamName->Length / sizeof(WCHAR);
    USHORT Colons = 0;
    USHORT Split;
    BOOLEAN IsDirectory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    BOOLEAN DirectoryStream;
    NTSTATUS Status;

    for (Index = 0; Index < Characters; Index++)
    {
        if (NewStreamName->Buffer[Index] == L':')
            Colons++;
    }
    Split = 1;
    while (Split < Characters && NewStreamName->Buffer[Split] != L':')
        Split++;
    StreamName.Buffer = NewStreamName->Buffer + 1;
    StreamName.Length = StreamName.MaximumLength = (USHORT)((Split - 1) * sizeof(WCHAR));
    TypeName.Buffer = NewStreamName->Buffer + min(Split + 1, Characters);
    TypeName.Length = TypeName.MaximumLength =
        (USHORT)((Characters > Split ? Characters - Split - 1 : 0) * sizeof(WCHAR));

    if (NewStreamName->Buffer[Characters - 1] == L':' || Colons > 3 ||
        !NtfsIsValidStreamComponent(StreamName.Buffer, StreamName.Length / sizeof(WCHAR)) ||
        !NtfsIsValidStreamComponent(TypeName.Buffer, TypeName.Length / sizeof(WCHAR)) ||
        (!StreamName.Length && !TypeName.Length) ||
        StreamName.Length > 255 * sizeof(WCHAR) ||
        (!StreamName.Length && IsDirectory))
    {
        return STATUS_INVALID_PARAMETER;
    }

    DirectoryStream = IsDirectory && !(FileCB->RequestedStream && FileCB->RequestedStream[0]);
    if (TypeName.Length &&
        !RtlEqualUnicodeString(&TypeName, DirectoryStream ? &IndexType : &DataType, TRUE))
    {
        return STATUS_OBJECT_TYPE_MISMATCH;
    }
    if (DirectoryStream || FileCB->RequestedType != TypeData || !StreamCB)
        return STATUS_INVALID_PARAMETER;

    RtlInitUnicodeString(&OldStream, FileCB->RequestedStream && FileCB->RequestedStream[0] ? FileCB->RequestedStream : NULL);
    if (RtlEqualUnicodeString(&StreamName, &OldStream, TRUE))
        return STATUS_SUCCESS;

    NtfsLockStreamBucket(VolCB, StreamCB->FileReference);
    TargetCB = NtfsFindDataStreamContext(VolCB, StreamCB->FileReference, &StreamName);
    Status = (ReplaceIfExists && TargetCB && TargetCB->UncleanCount) ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
    NtfsUnlockStreamBucket(VolCB, StreamCB->FileReference);
    if (!NT_SUCCESS(Status))
        return Status;

    if (StreamName.Length)
    {
        NewName = ExAllocatePoolWithTag(PagedPool, StreamName.Length + sizeof(WCHAR), TAG_NTFS);
        if (!NewName)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(NewName, StreamName.Buffer, StreamName.Length);
        NewName[StreamName.Length / sizeof(WCHAR)] = UNICODE_NULL;
    }
    Status = NtfsPrepareStreamRenames(StreamCB, &StreamName, &Renames, &RenameCount);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordRenameDataStream(FileCB->FileRec, OldStream.Length ? FileCB->RequestedStream : NULL,
                                                NewName, ReplaceIfExists);
    if (!NT_SUCCESS(Status))
    {
        NtfsFreeStreamRenames(Renames, RenameCount);
        if (NewName)
            ExFreePoolWithTag(NewName, TAG_NTFS);
        return Status;
    }

    for (Index = 0; Index < RenameCount; Index++)
    {
        PFileContextBlock Other = Renames[Index].File;

        NtfsEvictCachedRecord(VolCB, Other->FileName.Buffer, Other->FileName.Length / sizeof(WCHAR), FALSE);
        if (Other->FileName.Buffer != Other->InlineFileName)
            ExFreePoolWithTag(Other->FileName.Buffer, TAG_NTFS);
        Other->FileName = Renames[Index].FileName;
        Other->NativeCcb.FileName = Other->FileName;
        Renames[Index].FileName.Buffer = NULL;
        if (Other->RequestedStream)
            ExFreePool(Other->RequestedStream);
        Other->RequestedStream = Renames[Index].StreamName;
        Renames[Index].StreamName = NULL;
    }
    NtfsFreeStreamRenames(Renames, RenameCount);

    NtfsLockStreamBucket(VolCB, StreamCB->FileReference);
    TargetCB = NtfsFindDataStreamContext(VolCB, StreamCB->FileReference, &StreamName);
    if (TargetCB && TargetCB != StreamCB)
    {
        TargetCB->Deleted = TRUE;
        TargetCB->RequestedType = TypeAttributeEndMarker;
    }
    if (StreamCB->RequestedStream.Buffer)
        ExFreePool(StreamCB->RequestedStream.Buffer);
    StreamCB->RequestedStream.Buffer = NewName;
    StreamCB->RequestedStream.Length = StreamName.Length;
    StreamCB->RequestedStream.MaximumLength = NewName ? StreamName.Length + sizeof(WCHAR) : 0;
    NtfsUnlockStreamBucket(VolCB, StreamCB->FileReference);

    InterlockedIncrement(&VolCB->DirGeneration);
    InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);
    /* TODO: no USN record is posted for a stream rename */
    return STATUS_SUCCESS;
}

static
BOOLEAN
NtfsCollectReplacementRecordsLocked(_In_ PVolumeContextBlock VolCB,
                                    _In_ ULONGLONG TargetReference,
                                    _Inout_updates_(Capacity) PNtfsFileRecord *Records,
                                    _In_ SIZE_T Capacity,
                                    _Out_ PNtfsFileRecord *Canonical,
                                    _Out_ PStreamContextBlock *ImageStream)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, TargetReference);
    PLIST_ENTRY Entry;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(NtfsStreamBucketLock(VolCB, TargetReference)->Owner == KeGetCurrentThread());
    ASSERT(Capacity && !(Capacity & (Capacity - 1)));
    *Canonical = NULL;
    *ImageStream = NULL;
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);
        PLIST_ENTRY CcbEntry;

        if (StreamCB->FileReference != TargetReference)
            continue;
        if (!*ImageStream && StreamCB->RequestedType == TypeData && !StreamCB->RequestedStream.Length)
            *ImageStream = StreamCB;
        for (CcbEntry = StreamCB->NativeScb.CcbList.Flink;
             CcbEntry != &StreamCB->NativeScb.CcbList;
             CcbEntry = CcbEntry->Flink)
        {
            PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(CcbEntry, NTFS_NATIVE_CCB, StreamEntry);
            PNtfsFileRecord Record = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb)->FileRec;
            SIZE_T Start, Slot;

            if (!Record)
                continue;
            if (!*Canonical)
                *Canonical = Record;
            Start = Slot = ((ULONG_PTR)Record >> 4) & (Capacity - 1);
            while (Records[Slot] && Records[Slot] != Record)
            {
                Slot = (Slot + 1) & (Capacity - 1);
                if (Slot == Start)
                    return FALSE;
            }
            Records[Slot] = Record;
        }
    }
    if (*ImageStream)
        (*ImageStream)->ReferenceCount++;
    return TRUE;
}

static
NTSTATUS
NtfsUnlinkReplacedTarget(_In_ PVolumeContextBlock VolCB,
                         _In_ PUNICODE_STRING Name,
                         _In_ ULONGLONG RecordNumber,
                         _In_ BOOLEAN IsDirectory,
                         _In_ PStreamContextBlock Parent,
                         _In_ PCUNICODE_STRING Leaf)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PStreamContextBlock ImageStream = NULL;
    PNtfsFileRecord Target = NULL;
    PNtfsFileRecord LocalRecords[8] = {0};
    PNtfsFileRecord *Records = LocalRecords;
    PNtfsFileRecord Canonical;
    SIZE_T Capacity = RTL_NUMBER_OF(LocalRecords);
    SIZE_T Index;
    PLIST_ENTRY Bucket;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    ULONGLONG TargetReference;
    ULONG RemainingNameLength = 0;
    BOOLEAN RecordDeleted = FALSE;
    BOOLEAN LastLink;
    NTSTATUS Status;

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Name->Buffer, Name->Length / sizeof(WCHAR), TRUE,
                                                         &RemainingNameLength, &Target);
    if (NT_SUCCESS(Status) && (RemainingNameLength || !Target || NtfsFileRecordGetNumber(Target) != RecordNumber))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (!NT_SUCCESS(Status))
    {
        if (Target)
            NtfsFileRecordDestroy(Target);
        return Status;
    }
    LastLink = NtfsFileRecordGetLinkCount(Target) <= 1;
    ASSERT(IsDirectory == !!(NtfsFileRecordGetHeader(Target)->Flags & FR_IS_DIRECTORY));
    ASSERT(!IsDirectory || LastLink);
    TargetReference = NtfsFileRecordGetReference(Target);
    ASSERT((TargetReference & 0x0000FFFFFFFFFFFFULL) == RecordNumber);

    Bucket = NtfsStreamHashBucket(VolCB, TargetReference);
    for (;;)
    {
        BOOLEAN Collected;

        NtfsLockStreamBucket(VolCB, TargetReference);
        Collected = NtfsCollectReplacementRecordsLocked(VolCB, TargetReference, Records, Capacity,
                                                        &Canonical, &ImageStream);
        NtfsUnlockStreamBucket(VolCB, TargetReference);
        if (Collected)
            break;
        if (Records != LocalRecords)
            ExFreePoolWithTag(Records, TAG_NTFS);
        if (Capacity > MAXULONG_PTR / 2 / sizeof(*Records))
        {
            NtfsFileRecordDestroy(Target);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Capacity *= 2;
        Records = ExAllocatePoolZero(PagedPool, Capacity * sizeof(*Records), TAG_NTFS);
        if (!Records)
        {
            NtfsFileRecordDestroy(Target);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    if (ImageStream)
    {
        if (LastLink && !MmFlushImageSection(&ImageStream->SectionObjectPointers, MmFlushForDelete))
            Status = STATUS_ACCESS_DENIED;
        NtfsDereferenceStreamContext(VolCB, ImageStream);
    }

    if (NT_SUCCESS(Status))
    {
        Status = LastLink
            ? NtfsMasterFileTableUnlinkFile(Mft, Name->Buffer, Name->Length / sizeof(WCHAR), IsDirectory,
                                            Canonical)
            : NtfsMasterFileTableDeleteFileEx(Mft, Name->Buffer, Name->Length / sizeof(WCHAR), FALSE,
                                              Canonical, FALSE, &RecordDeleted);
        for (Index = 0; NT_SUCCESS(Status) && Index < Capacity; Index++)
        {
            if (Records[Index] && Records[Index] != Canonical)
                (void)NtfsFileRecordRefresh(Records[Index], Canonical);
        }
    }
    if (Records != LocalRecords)
        ExFreePoolWithTag(Records, TAG_NTFS);
    NtfsFileRecordDestroy(Target);
    NtfsEvictCachedRecord(VolCB, Name->Buffer, (USHORT)(Name->Length / sizeof(WCHAR)), FALSE);
    NtfsEvictCachedRecordsOfFile(VolCB, TargetReference);
    InterlockedIncrement(&VolCB->DirGeneration);
    if (!NT_SUCCESS(Status))
        return Status;

    if (LastLink)
    {
        NtfsLockStreamBucket(VolCB, TargetReference);
        for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
        {
            PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

            if (StreamCB->FileReference == TargetReference)
            {
                StreamCB->DeletePending = TRUE;
                WriteBooleanRelease(&StreamCB->Unlinked, TRUE);
            }
        }
        NtfsUnlockStreamBucket(VolCB, TargetReference);
    }

    Bucket = NtfsLinkHashBucket(VolCB, &Parent->NativeScb, Leaf);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Next)
    {
        PNTFS_LCB_ENTRY LinkEntry = CONTAINING_RECORD(Entry, NTFS_LCB_ENTRY, HashEntry);

        Next = Entry->Flink;
        if (LinkEntry->Lcb.ParentScb == &Parent->NativeScb &&
            RtlEqualUnicodeString(&LinkEntry->Lcb.FileName, Leaf, TRUE))
        {
            NtfsSetOpenParent(&LinkEntry->Lcb, NULL);
            RemoveEntryList(&LinkEntry->Lcb.ParentEntry);
            InitializeListHead(&LinkEntry->Lcb.ParentEntry);
            RemoveEntryList(&LinkEntry->HashEntry);
            InitializeListHead(&LinkEntry->HashEntry);
        }
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsSetRenameInformation(_In_ PVolumeContextBlock VolCB,
                         _In_ PFileContextBlock FileCB,
                         _In_ PFILE_OBJECT FileObject,
                         _In_ PIO_STACK_LOCATION IrpSp,
                         _In_ PFILE_RENAME_INFORMATION RenameInfo,
                         _In_ ULONG BufferLength,
                         _In_ KPROCESSOR_MODE AccessMode)
{
    PFILE_OBJECT TargetFileObject;
    PFileContextBlock TargetFileCB = NULL;
    PNtfsFileRecord RefreshedRecord = NULL;
    PNtfsFileRecord ExistingRecord = NULL;
    UNICODE_STRING ParentName;
    UNICODE_STRING LeafName;
    UNICODE_STRING NewName;
    PWCHAR NameBuffer;
    PNTFS_NATIVE_LCB Lcb = NULL;
    PStreamContextBlock NewParent = NULL;
    PNTFS_OPEN_PARENT OpenParent = NULL;
    UNICODE_STRING IdPrefix;
    UNICODE_STRING NewLeaf;
    NTFS_TUNNEL_NAME OldTunnel;
    NTFS_TUNNEL_NAME NewTunnel;
    PWCHAR NewLeafBuffer = NULL;
    PFileContextBlock* RenamedFiles = NULL;
    PUNICODE_STRING RenamedNames = NULL;
    SIZE_T RenamedCount = 0;
    SIZE_T NameIndex;
    ULONGLONG ExistingRecordNumber;
    ULONG RemainingNameLength = 0;
    USHORT PrefixLength;
    NTSTATUS Status;
    BOOLEAN RootParent;
    BOOLEAN ReplaceIfExists;
    BOOLEAN ExistingIsDirectory;
    BOOLEAN RecordDeleted = FALSE;
    BOOLEAN IsDirectory;
    BOOLEAN SameParent = FALSE;
    ULONG NameFilter;
    ULONG RenameFlags;

    if (BufferLength < FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) || RenameInfo->FileNameLength == 0 || (RenameInfo->FileNameLength & (sizeof(WCHAR) - 1)) != 0 || BufferLength - FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) < RenameInfo->FileNameLength)
        return STATUS_INVALID_PARAMETER;
    if (RenameInfo->FileNameLength > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    if (!(FileCB->DesiredAccess & DELETE))
        return STATUS_ACCESS_DENIED;
    if (!IrpSp->Parameters.SetFile.FileObject && RenameInfo->FileName[0] == L':')
    {
        UNICODE_STRING NewStreamName;

        if (IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformationEx)
        {
            if (RenameInfo->Flags & ~(FILE_RENAME_REPLACE_IF_EXISTS | FILE_RENAME_POSIX_SEMANTICS |
                                      FILE_RENAME_SUPPRESS_PIN_STATE_INHERITANCE |
                                      FILE_RENAME_SUPPRESS_STORAGE_RESERVE_INHERITANCE |
                                      FILE_RENAME_PRESERVE_AVAILABLE_SPACE |
                                      FILE_RENAME_IGNORE_READONLY_ATTRIBUTE | FILE_RENAME_FORCE_RESIZE_SR))
            {
                return STATUS_INVALID_PARAMETER;
            }
            ReplaceIfExists = BooleanFlagOn(RenameInfo->Flags, FILE_RENAME_REPLACE_IF_EXISTS);
        }
        else
        {
            ReplaceIfExists = IrpSp->Parameters.SetFile.ReplaceIfExists || RenameInfo->ReplaceIfExists;
        }
        if (FileCB->IsVolumeOpen)
            return STATUS_INVALID_PARAMETER;
        if (FileCB->Txf)
            return STATUS_OPERATION_NOT_SUPPORTED_IN_TRANSACTION;
        NewStreamName.Buffer = RenameInfo->FileName;
        NewStreamName.Length = NewStreamName.MaximumLength = (USHORT)RenameInfo->FileNameLength;
        Status = NtfsRenameStream(VolCB, FileCB, FileObject, &NewStreamName, ReplaceIfExists);
        if (NT_SUCCESS(Status))
            NtfsUsnPostChange(VolCB, FileCB, USN_REASON_STREAM_CHANGE, NULL);
        return Status;
    }
    if (FileCB->DeletePending)
        return STATUS_DELETE_PENDING;
    if (FileCB->IsVolumeOpen || FileCB->FileName.Length <= sizeof(WCHAR) || FileCB->RequestedStream)
        return STATUS_INVALID_PARAMETER;
    if (IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformationEx)
    {
        RenameFlags = RenameInfo->Flags;
        if (RenameFlags & ~(FILE_RENAME_REPLACE_IF_EXISTS | FILE_RENAME_POSIX_SEMANTICS |
                            FILE_RENAME_SUPPRESS_PIN_STATE_INHERITANCE |
                            FILE_RENAME_SUPPRESS_STORAGE_RESERVE_INHERITANCE |
                            FILE_RENAME_PRESERVE_AVAILABLE_SPACE |
                            FILE_RENAME_IGNORE_READONLY_ATTRIBUTE | FILE_RENAME_FORCE_RESIZE_SR))
        {
            return STATUS_INVALID_PARAMETER;
        }
        /* TODO: storage reserve areas, and the manage-volume access their rename flags require, are not implemented */
    }
    else
    {
        RenameFlags = (IrpSp->Parameters.SetFile.ReplaceIfExists || RenameInfo->ReplaceIfExists)
                          ? FILE_RENAME_REPLACE_IF_EXISTS : 0;
    }
    ReplaceIfExists = BooleanFlagOn(RenameFlags, FILE_RENAME_REPLACE_IF_EXISTS);

    TargetFileObject = IrpSp->Parameters.SetFile.FileObject;
    if (TargetFileObject)
    {
        TargetFileCB = NtfsGetFileContext(TargetFileObject);
        if (!TargetFileCB || !TargetFileCB->FileRec || !(NtfsFileRecordGetHeader(TargetFileCB->FileRec)->Flags & FR_IS_DIRECTORY))
            return STATUS_INVALID_PARAMETER;
        ParentName = TargetFileCB->FileName;
        /* The target object describes the opened parent directory. The
         * destination's final component remains in the rename request. */
        LeafName.Buffer = RenameInfo->FileName;
        LeafName.Length = LeafName.MaximumLength = (USHORT)RenameInfo->FileNameLength;
        NtfsTargetLeaf(&LeafName);
    }
    else
    {
        PWCHAR OldLeafName;
        USHORT OldLeafLength;
        USHORT ParentLength;

        if (!NtfsSplitParentName(&FileCB->FileName, &ParentLength, &OldLeafName, &OldLeafLength))
            return STATUS_OBJECT_PATH_INVALID;
        ParentName.Buffer = FileCB->FileName.Buffer;
        ParentName.Length = ParentLength * sizeof(WCHAR);
        ParentName.MaximumLength = ParentName.Length;
        LeafName.Buffer = RenameInfo->FileName;
        LeafName.Length = (USHORT)RenameInfo->FileNameLength;
        LeafName.MaximumLength = LeafName.Length;
    }

    if (LeafName.Length == 0 || ParentName.Length == 0)
        return STATUS_OBJECT_NAME_INVALID;
    for (PrefixLength = 0; PrefixLength < LeafName.Length / sizeof(WCHAR); PrefixLength++)
    {
        if (LeafName.Buffer[PrefixLength] == L'\\' || LeafName.Buffer[PrefixLength] == L'/' ||
            (!TargetFileObject && LeafName.Buffer[PrefixLength] == L':'))
        {
            return STATUS_OBJECT_NAME_INVALID;
        }
    }

    /* The target directory's open is a file open inside a directory moved into itself, which [MS-FSA] refuses */
    if ((NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY) &&
        RtlPrefixUnicodeString(&FileCB->FileName, &ParentName,
                               !(IrpSp->FileObject->Flags & FO_OPENED_CASE_SENSITIVE)) &&
        (ParentName.Length == FileCB->FileName.Length ||
         ParentName.Buffer[FileCB->FileName.Length / sizeof(WCHAR)] == L'\\'))
    {
        return STATUS_ACCESS_DENIED;
    }

    if (FileCB->Txf)
    {
        return NtfsSetTransactedName(VolCB, FileCB, TargetFileObject, TargetFileCB, &ParentName, &LeafName,
                                     (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
                                         ? FILE_ADD_SUBDIRECTORY : FILE_ADD_FILE,
                                     RenameFlags, FALSE, AccessMode);
    }
    Status = NtfsCheckNamespaceAccess(VolCB, &ParentName, TargetFileObject,
                                      NULL,
                                      (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
                                          ? FILE_ADD_SUBDIRECTORY : FILE_ADD_FILE,
                                      AccessMode);
    if (!NT_SUCCESS(Status))
        return Status;

    RootParent = ParentName.Length == sizeof(WCHAR) && ParentName.Buffer[0] == L'\\';
    if ((ULONG)ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    NewName.Length = ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length;
    NewName.MaximumLength = NewName.Length;
    NameBuffer = ExAllocatePoolWithTag(PagedPool, NewName.Length, TAG_NTFS);
    if (!NameBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    NewName.Buffer = NameBuffer;
    PrefixLength = RootParent ? 0 : ParentName.Length;
    if (PrefixLength)
        RtlCopyMemory(NewName.Buffer, ParentName.Buffer, PrefixLength);
    NewName.Buffer[PrefixLength / sizeof(WCHAR)] = L'\\';
    RtlCopyMemory((PUCHAR)NewName.Buffer + PrefixLength + sizeof(WCHAR), LeafName.Buffer, LeafName.Length);
    Status = NtfsTxfCheckNewName(VolCB, &NewName);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(NameBuffer, TAG_NTFS);
        return Status;
    }

    if (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
    {
        Status = NtfsCheckDirectoryOpenChildren(VolCB, FileCB->StreamCB->FileReference);
        if (!NT_SUCCESS(Status))
            goto Finish;
    }
    if (NewName.Length == FileCB->FileName.Length &&
        RtlCompareMemory(NewName.Buffer, FileCB->FileName.Buffer, NewName.Length) == NewName.Length)
    {
        Status = STATUS_SUCCESS;
        goto Finish;
    }
    Status = NtfsFindOpenLink(VolCB, FileCB, &Lcb);
    if (!NT_SUCCESS(Status))
        goto Finish;
    Status = NtfsReferenceNameParent(VolCB, &NewName, &NewParent, &NewLeaf);
    if (!NT_SUCCESS(Status))
        goto Finish;
    if (Lcb)
    {
        if (Lcb->CleanupCount && Lcb->ParentScb != &NewParent->NativeScb)
        {
            Status = NtfsReferenceOpenParent(VolCB, NewParent->FileReference, &OpenParent);
            if (!NT_SUCCESS(Status))
            {
                NtfsDereferenceStreamContext(VolCB, NewParent);
                ExFreePoolWithTag(NameBuffer, TAG_NTFS);
                return Status;
            }
        }
        NewLeafBuffer = ExAllocatePoolWithTag(PagedPool, NewLeaf.Length, TAG_NTFS);
        if (!NewLeafBuffer)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Finish;
        }
        RtlCopyMemory(NewLeafBuffer, NewLeaf.Buffer, NewLeaf.Length);
    }
    Status = NtfsGetIdRenamePrefix(VolCB, FileCB, &IdPrefix);
    if (NT_SUCCESS(Status))
        Status = NtfsPrepareRenameNames(VolCB, FileCB, Lcb, &NewName, &IdPrefix, &RenamedFiles, &RenamedNames, &RenamedCount);
    if (IdPrefix.Buffer)
        ExFreePoolWithTag(IdPrefix.Buffer, TAG_NTFS);
    if (!NT_SUCCESS(Status))
        goto Finish;

    /*
     * A destination that already exists is only overwritten when the caller
     * asked for it, and a directory only by an empty directory under POSIX
     * semantics. Renaming a file onto its own name is a no-op, so it must not
     * reach the delete below.
     */
    IsDirectory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), NewName.Buffer, NewName.Length / sizeof(WCHAR), TRUE, &RemainingNameLength, &ExistingRecord);
    if (NT_SUCCESS(Status) && RemainingNameLength == 0 && ExistingRecord)
    {
        ExistingRecordNumber = NtfsFileRecordGetNumber(ExistingRecord);
        ExistingIsDirectory = !!(NtfsFileRecordGetHeader(ExistingRecord)->Flags & FR_IS_DIRECTORY);
        if (ReplaceIfExists &&
            ExistingRecordNumber != NtfsFileRecordGetNumber(FileCB->FileRec) &&
            (!ExistingIsDirectory || (IsDirectory && (RenameFlags & FILE_RENAME_POSIX_SEMANTICS))))
        {
            Status = NtfsCheckReplacedFile(VolCB, FileCB, &ParentName, ExistingRecord, RenameFlags, FALSE, AccessMode);
            if (!NT_SUCCESS(Status))
            {
                NtfsFileRecordDestroy(ExistingRecord);
                ExistingRecord = NULL;
                goto Finish;
            }
        }
        NtfsFileRecordDestroy(ExistingRecord);
        ExistingRecord = NULL;

        if (ExistingRecordNumber == NtfsFileRecordGetNumber(FileCB->FileRec))
        {
            if (NewName.Length == FileCB->FileName.Length &&
                RtlCompareMemory(NewName.Buffer, FileCB->FileName.Buffer, NewName.Length) == NewName.Length)
            {
                Status = STATUS_SUCCESS;
                goto Finish;
            }
        }
        else if (!ReplaceIfExists)
        {
            Status = STATUS_OBJECT_NAME_COLLISION;
            goto Finish;
        }
        else if ((RenameFlags & FILE_RENAME_POSIX_SEMANTICS) && ExistingIsDirectory != IsDirectory)
        {
            Status = ExistingIsDirectory ? STATUS_FILE_IS_A_DIRECTORY : STATUS_NOT_A_DIRECTORY;
            goto Finish;
        }
        else if (ExistingIsDirectory && !(RenameFlags & FILE_RENAME_POSIX_SEMANTICS))
        {
            Status = STATUS_ACCESS_DENIED;
            goto Finish;
        }
        else if (NtfsIsFileRecordOpen(VolCB, ExistingRecordNumber))
        {
            Status = (RenameFlags & FILE_RENAME_POSIX_SEMANTICS)
                ? NtfsUnlinkReplacedTarget(VolCB, &NewName, ExistingRecordNumber, ExistingIsDirectory, NewParent, &NewLeaf)
                : STATUS_ACCESS_DENIED;
            if (!NT_SUCCESS(Status))
                goto Finish;
        }
        else
        {
            ASSERT(!ExistingIsDirectory || (IsDirectory && (RenameFlags & FILE_RENAME_POSIX_SEMANTICS)));
            /* TODO: the replaced file gets no FILE_DELETE close record in the change journal */
            Status = NtfsMasterFileTableDeleteFileEx(NtfsVolumeGetMft(VolCB->DiskVolume), NewName.Buffer,
                                                    NewName.Length / sizeof(WCHAR), ExistingIsDirectory, NULL, TRUE, &RecordDeleted);
            if (RecordDeleted)
                NtfsMarkFileRecordStreamsDeleted(VolCB, ExistingRecordNumber);
            NtfsEvictCachedRecord(VolCB, NewName.Buffer, (USHORT)(NewName.Length / sizeof(WCHAR)), RecordDeleted);
            NtfsEvictCachedRecordsOfFile(VolCB, ExistingRecordNumber);
            InterlockedIncrement(&VolCB->DirGeneration);
            if (!NT_SUCCESS(Status))
            {
                goto Finish;
            }
        }
    }
    else if (ExistingRecord)
    {
        NtfsFileRecordDestroy(ExistingRecord);
        ExistingRecord = NULL;
    }

    RemainingNameLength = 0;
    NtfsCaptureTunnelName(VolCB, FileCB->FileRec, &FileCB->FileName, &OldTunnel);
    NtfsFindTunnelName(VolCB, NewParent->FileReference, &NewLeaf, IsDirectory, &NewTunnel);
    if (IsDirectory)
        NtfsForgetOpenParent(VolCB, FileCB->StreamCB->FileReference);
    Status = NtfsMasterFileTableRenameFileEx(NtfsVolumeGetMft(VolCB->DiskVolume), FileCB->FileName.Buffer, FileCB->FileName.Length / sizeof(WCHAR), NewName.Buffer, NewName.Length / sizeof(WCHAR),
                                             NewTunnel.Valid ? NewTunnel.ShortBuffer : NULL, NewTunnel.ShortName.Length / sizeof(WCHAR));
    if (!NT_SUCCESS(Status))
    {
        goto Finish;
    }
    NtfsAddTunnelName(VolCB, &OldTunnel);

    ASSERT(IsDirectory == !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY));
    NameFilter = IsDirectory ? FILE_NOTIFY_CHANGE_DIR_NAME : FILE_NOTIFY_CHANGE_FILE_NAME;
    NtfsUsnPostChange(VolCB, FileCB, USN_REASON_RENAME_OLD_NAME, NULL);
    if (Lcb)
    {
        SameParent = Lcb->ParentScb == &NewParent->NativeScb;
        NtfsReportNameChange(VolCB,
                             CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference,
                             &Lcb->FileName,
                             NameFilter,
                             SameParent ? FILE_ACTION_RENAMED_OLD_NAME : FILE_ACTION_REMOVED);
    }

    if (IsDirectory)
        NtfsEvictAllCachedRecords(VolCB);
    for (NameIndex = 0; NameIndex < RenamedCount; NameIndex++)
    {
        PFileContextBlock Other = RenamedFiles[NameIndex];
        PWCHAR OldBuffer = Other->FileName.Buffer;

        NtfsEvictCachedRecord(VolCB, OldBuffer, Other->FileName.Length / sizeof(WCHAR), FALSE);
        NtfsRecordNameMissing(VolCB, OldBuffer, Other->FileName.Length / sizeof(WCHAR));
        Other->FileName = RenamedNames[NameIndex];
        Other->NativeCcb.FileName = Other->FileName;
        RenamedNames[NameIndex].Buffer = NULL;
        if (OldBuffer != Other->InlineFileName)
            ExFreePoolWithTag(OldBuffer, TAG_NTFS);
    }
    if (Lcb)
    {
        PStreamContextBlock OldParent =
            CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb);

        RemoveEntryList(&Lcb->ParentEntry);
        RemoveEntryList(&CONTAINING_RECORD(Lcb, NTFS_LCB_ENTRY, Lcb)->HashEntry);
        if (!SameParent)
        {
            NtfsSetOpenParent(Lcb, OpenParent);
            OpenParent = NULL;
        }
        Lcb->ParentScb = &NewParent->NativeScb;
        InsertTailList(&NewParent->NativeScb.ChildLcbList, &Lcb->ParentEntry);
        ExFreePoolWithTag(Lcb->FileName.Buffer, TAG_NTFS);
        Lcb->FileName.Buffer = NewLeafBuffer;
        Lcb->FileName.Length = Lcb->FileName.MaximumLength = NewLeaf.Length;
        InsertTailList(NtfsLinkHashBucket(VolCB, Lcb->ParentScb, &Lcb->FileName),
                       &CONTAINING_RECORD(Lcb, NTFS_LCB_ENTRY, Lcb)->HashEntry);
        NewLeafBuffer = NULL;
        NewParent = NULL;
        NtfsDereferenceStreamContext(VolCB, OldParent);
        NtfsReportNameChange(VolCB,
                             CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference,
                             &Lcb->FileName,
                             NameFilter,
                             SameParent ? FILE_ACTION_RENAMED_NEW_NAME : FILE_ACTION_ADDED);
    }
    if (IsDirectory && FileCB->StreamCB)
    {
        PLIST_ENTRY Entry;

        for (Entry = FileCB->StreamCB->NativeScb.CcbList.Flink;
             Entry != &FileCB->StreamCB->NativeScb.CcbList;
             Entry = Entry->Flink)
        {
            PFileContextBlock Other =
                CONTAINING_RECORD(CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, StreamEntry),
                                  FileContextBlock,
                                  NativeCcb);

            if (Other->NotifyName.Buffer)
                (void)NtfsCaptureNotifyName(VolCB, Other);
        }
    }
    if (IsDirectory)
        NtfsForgetAllMissingNames(VolCB);
    else
        NtfsForgetMissingName(VolCB, NewName.Buffer, NewName.Length / sizeof(WCHAR));
    InterlockedIncrement(&VolCB->DirGeneration);
    InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), NewName.Buffer, NewName.Length / sizeof(WCHAR), TRUE, &RemainingNameLength, &RefreshedRecord);
    if (NT_SUCCESS(Status) && RemainingNameLength == 0)
    {
        Status = NtfsFileRecordRefresh(FileCB->FileRec, RefreshedRecord);
        NtfsFileRecordDestroy(RefreshedRecord);
        if (!NT_SUCCESS(Status))
        {
            goto Finish;
        }
        NtfsApplyTunnelTime(FileCB->FileRec, &NewTunnel);
    }
    else
    {
        if (RefreshedRecord)
            NtfsFileRecordDestroy(RefreshedRecord);
        DPRINT1("NtfsSetRenameInformation: renamed file but failed to refresh its record (0x%08lx, remaining %lu)\n", Status, RemainingNameLength);
    }
    NtfsUsnPostChange(VolCB, FileCB, USN_REASON_RENAME_NEW_NAME, NULL);

    Status = STATUS_SUCCESS;

Finish:
    NtfsReleaseOpenParent(OpenParent);
    NtfsFreeRenameNames(RenamedFiles, RenamedNames, RenamedCount);
    if (NewLeafBuffer)
        ExFreePoolWithTag(NewLeafBuffer, TAG_NTFS);
    if (NewParent)
        NtfsDereferenceStreamContext(VolCB, NewParent);
    ExFreePoolWithTag(NameBuffer, TAG_NTFS);
    return Status;
}

NTSTATUS
NtfsSetName(_Inout_ PNTFS_CHANGE Change)
{
    KPROCESSOR_MODE Mode = Change->Irp->RequestorMode;

    if (Change->Stack->Parameters.SetFile.FileInformationClass == FileLinkInformation)
        return NtfsSetLinkInformation(Change->VolCB, Change->FileCB, Change->Stack, Change->Buffer, Change->Length, Mode);
    return NtfsSetRenameInformation(Change->VolCB, Change->FileCB, Change->FileObject, Change->Stack, Change->Buffer,
                                    Change->Length, Mode);
}
