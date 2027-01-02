/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Build the context of an open, let it in beside the other opens, and take it back when it fails
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

PFileContextBlock
NtfsAllocateFileContext(VOID)
{
    PFileContextBlock FileCB;

    FileCB = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*FileCB), TAG_NTFS);
    if (!FileCB)
        return NULL;
    if (!NT_SUCCESS(ExInitializeResourceLite(&FileCB->MainResource)))
    {
        ExFreePoolWithTag(FileCB, TAG_NTFS);
        return NULL;
    }
    if (!NT_SUCCESS(ExInitializeResourceLite(&FileCB->PagingIoResource)))
    {
        ExDeleteResourceLite(&FileCB->MainResource);
        ExFreePoolWithTag(FileCB, TAG_NTFS);
        return NULL;
    }
    NtfsSetupHeader(&FileCB->CommonFCBHeader, &FileCB->HeaderMutex, &FileCB->MainResource, &FileCB->PagingIoResource,
                    FastIoIsNotPossible);
    return FileCB;
}

VOID
NtfsFreeFileContext(
    _In_ PFileContextBlock FileCB)
{
    ExDeleteResourceLite(&FileCB->MainResource);
    ExDeleteResourceLite(&FileCB->PagingIoResource);
    ExFreePoolWithTag(FileCB, TAG_NTFS);
}

/* A closed context keeps its header and resources, which cost more to set up than the rest of an open */
static
PFileContextBlock
NtfsTakeFileContext(
    _Inout_ PVolumeContextBlock VolCB)
{
    PSLIST_ENTRY Idle = InterlockedPopEntrySList(&VolCB->IdleFcbList);
    PFileContextBlock FileCB;

    if (!Idle)
        return NtfsAllocateFileContext();
    FileCB = CONTAINING_RECORD(Idle, FileContextBlock, IdleLink);
    RtlZeroMemory((PUCHAR)FileCB + NTFS_FCB_PER_OPEN_OFFSET, sizeof(*FileCB) - NTFS_FCB_PER_OPEN_OFFSET);
    return FileCB;
}

static
NTSTATUS
NtfsShareRecord(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;

    if (Create->CachedRecord || NtfsIsDirectoryRecord(Create->File))
        return STATUS_SUCCESS;
    Create->CachedRecord = NtfsCacheRecord(Create->VolCB, Name->Buffer, Name->Length / sizeof(WCHAR), Create->File);
    if (!Create->CachedRecord)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Create->File != Create->CachedRecord->Record)
    {
        NtfsFileRecordDestroy(Create->File);
        Create->File = Create->CachedRecord->Record;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsStoreFileName(
    _In_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    PFileContextBlock FileCB = Create->FileCB;
    PWCHAR Buffer = FileCB->InlineFileName;

    if (Name->Length > sizeof(FileCB->InlineFileName))
        Buffer = ExAllocatePoolWithTag(PagedPool, Name->Length, TAG_NTFS);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Buffer, Name->Buffer, Name->Length);
    FileCB->FileName.Buffer = Buffer;
    FileCB->FileName.Length = FileCB->FileName.MaximumLength = Name->Length;
    return NtfsVolumeGetADSPreference(Create->VolCB->DiskVolume, Name, &FileCB->RequestedType,
                                      &FileCB->RequestedStream);
}

static
NTSTATUS
NtfsCheckNameAgain(
    _In_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileCB->FileName;
    PNtfsFileRecord File = NULL;
    ULONG RemainingLength = 0;
    NTSTATUS Status;

    Status = NtfsCheckTraverseAccess(Create->Mft, Name, Create->RelatedReference, Create->RelatedLength,
                                     Create->TargetDirectory, Create->Security->AccessState, Create->AccessMode);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Create->Mft, Name->Buffer, Name->Length / sizeof(WCHAR),
                                                             TRUE, &RemainingLength, &File);
    }
    if (NT_SUCCESS(Status))
    {
        if (!File || RemainingLength != 0 ||
            NtfsFileRecordGetReference(File) != NtfsFileRecordGetReference(Create->File))
        {
            Status = STATUS_OBJECT_NAME_NOT_FOUND;
        }
    }
    else if (NtfsIsNotFound(Status))
    {
        Status = NtfsTranslateNotFoundStatus(Create->Mft, Name);
    }
    if (File)
        NtfsFileRecordDestroy(File);
    return Status;
}

/* Another open changed the volume while the memory for this one was allocated */
static
NTSTATUS
NtfsCheckFileAgain(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PNtfsFileRecord File;
    NTSTATUS Status = STATUS_SUCCESS;

    NtfsUpgradeCreateMetadata(VolCB, &Create->SharedMetadata);
    if (!(Create->Options & FILE_OPEN_BY_FILE_ID))
        Status = NtfsCheckNameAgain(Create);
    if (NT_SUCCESS(Status))
        Status = NtfsRefreshDirectoryRecord(VolCB, Create->FileCB);
    if (NT_SUCCESS(Status) && !NtfsIsDirectoryRecord(Create->File))
    {
        Status = NtfsReadRecordAgain(VolCB, NtfsFileRecordGetReference(Create->File), FALSE, &File);
        if (NT_SUCCESS(Status))
            NtfsFileRecordDestroy(File);
        else if (Status == STATUS_NOT_FOUND)
            Status = STATUS_OBJECT_NAME_NOT_FOUND;
    }
    Create->Generation = VolCB->DirGeneration;
    return Status;
}

NTSTATUS
NtfsCreateFileContext(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB;
    NTSTATUS Status;

    Status = NtfsShareRecord(Create);
    if (!NT_SUCCESS(Status))
        return Status;
    Create->Generation = VolCB->DirGeneration;
    FileCB = NtfsTakeFileContext(VolCB);
    if (!FileCB)
        return STATUS_INSUFFICIENT_RESOURCES;
    Create->FileCB = FileCB;
    FileCB->CommonFCBHeader.IsFastIoPossible = FastIoIsPossible;
    Status = NtfsStoreFileName(Create);
    if (!NT_SUCCESS(Status))
        return Status;

    FileCB->FileRec = Create->File;
    FileCB->CachedRecord = Create->CachedRecord;
    if (Create->Generation != VolCB->DirGeneration)
        Status = NtfsCheckFileAgain(Create);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    FileCB->AutomaticTimestampMask = NTFS_AUTOMATIC_TIMESTAMP_FIELDS;
    FileCB->OpenGeneration = Create->Generation;
    FileCB->LastAccessStampPending = NtfsShouldStampLastAccess(FileCB);
    FileCB->CreateOptions = Create->Options;
    FileCB->PagingFileOpen = BooleanFlagOn(Create->IrpSp->Flags, SL_OPEN_PAGING_FILE);
    FileCB->ManageVolumeAccess = SeSinglePrivilegeCheck(SeExports->SeManageVolumePrivilege, Create->Irp->RequestorMode);
    FileCB->RestoreAccess = SeSinglePrivilegeCheck(SeExports->SeRestorePrivilege, Create->Irp->RequestorMode);
    if (Create->NamedStream)
    {
        Status = NtfsCheckNamedStreamDisposition(Create->File, FileCB->RequestedStream, Create->Disposition,
                                                 &Create->StreamFound);
    }
    return Status;
}

NTSTATUS
NtfsAttachStream(
    _Inout_ PNTFS_CREATE Create)
{
    PFileContextBlock FileCB = Create->FileCB;

    FileCB->StreamCB = NtfsReferenceStreamContext(Create->VolCB, Create->File, FileCB->RequestedType,
                                                  FileCB->RequestedStream);
    if (!FileCB->StreamCB)
        return STATUS_INSUFFICIENT_RESOURCES;
    return NtfsRegisterOpenLink(Create->VolCB, FileCB, Create->FileObject);
}

static
NTSTATUS
NtfsCheckSharing(
    _Inout_ PNTFS_CREATE Create,
    _In_ BOOLEAN Take)
{
    PFileContextBlock FileCB = Create->FileCB;
    PStreamContextBlock StreamCB = FileCB->StreamCB;
    NTSTATUS Status = STATUS_SHARING_VIOLATION;

    NtfsLockStreamBucket(Create->VolCB, StreamCB->FileReference);
    if (!StreamCB->PagingFile)
    {
        Status = Take ? NtfsTxfCheckOutsideOpen(Create->VolCB, FileCB, Create->IrpSp) : STATUS_SUCCESS;
        if (NT_SUCCESS(Status))
        {
            Status = IoCheckShareAccess(FileCB->DesiredAccess, Create->IrpSp->Parameters.Create.ShareAccess,
                                        Create->FileObject, &StreamCB->ShareAccess, Take);
        }
    }
    if (Take && NT_SUCCESS(Status))
    {
        FileCB->ShareAccessSet = TRUE;
        StreamCB->PagingFile = FileCB->PagingFileOpen;
        InterlockedIncrement(&StreamCB->UncleanCount);
    }
    NtfsUnlockStreamBucket(Create->VolCB, StreamCB->FileReference);
    return Status;
}

/* The main resource of the stream keeps a new image section out until the write access counts */
static
NTSTATUS
NtfsTakeShareAccess(
    _Inout_ PNTFS_CREATE Create)
{
    PFileContextBlock FileCB = Create->FileCB;
    PStreamContextBlock StreamCB = FileCB->StreamCB;
    BOOLEAN Writes = !Create->Directory && (FileCB->DesiredAccess & FILE_WRITE_DATA);
    NTSTATUS Status = STATUS_SUCCESS;

    KeEnterCriticalRegion();
    if (Writes)
    {
        ExAcquireResourceExclusiveLite(&StreamCB->MainResource, TRUE);
        if (!MmFlushImageSection(&StreamCB->SectionObjectPointers, MmFlushForWrite))
            Status = STATUS_SHARING_VIOLATION;
    }
    if (NT_SUCCESS(Status))
    {
        NtfsAcquireCreateMetadata(Create->VolCB, Create->SharedMetadata);
        if (FileCB->DeletePending || StreamCB->DeletePending || StreamCB->Deleted)
            Status = STATUS_DELETE_PENDING;
        else
            Status = NtfsCheckSharing(Create, TRUE);
        NtfsReleaseMetadata(Create->VolCB);
    }
    if (Writes)
        ExReleaseResourceLite(&StreamCB->MainResource);
    KeLeaveCriticalRegion();
    return Status;
}

NTSTATUS
NtfsAdmitOpen(
    _Inout_ PNTFS_CREATE Create)
{
    PFileContextBlock FileCB = Create->FileCB;
    PSECTION_OBJECT_POINTERS Sections = &FileCB->StreamCB->SectionObjectPointers;
    BOOLEAN DeleteOnClose = !!(Create->Options & FILE_DELETE_ON_CLOSE);
    LARGE_INTEGER ZeroSize = {{0, 0}};
    NTSTATUS Status;

    if (FileCB->StreamCB->DeletePending)
        return STATUS_DELETE_PENDING;
    Status = NtfsTxfCheckOpen(Create->VolCB, FileCB, Create->IrpSp, Create->TxfOpen);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Create->Directory &&
        ((FileCB->DesiredAccess & FILE_WRITE_DATA) || DeleteOnClose || Create->Disposition == FILE_OVERWRITE ||
         Create->Disposition == FILE_OVERWRITE_IF || (Create->NamedStream && Create->Disposition == FILE_SUPERSEDE)) &&
        !MmFlushImageSection(Sections, MmFlushForWrite))
    {
        return DeleteOnClose ? STATUS_CANNOT_DELETE : STATUS_SHARING_VIOLATION;
    }
    if (Create->Found && !Create->TargetDirectory && !Create->Directory)
    {
        /* TODO: honour FILE_OPEN_REQUIRING_OPLOCK */
        Create->OplockStatus = FsRtlCheckOplock(&FileCB->StreamCB->Oplock, Create->Irp, NULL, NULL, NULL);
        ASSERT(Create->OplockStatus != STATUS_PENDING);
        if (!NT_SUCCESS(Create->OplockStatus))
            return Create->OplockStatus;
    }
    if (NtfsReplacesFile(Create))
    {
        Status = NtfsCheckSharing(Create, FALSE);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!MmCanFileBeTruncated(Sections, &ZeroSize))
            return STATUS_USER_MAPPED_FILE;
    }
    return NtfsTakeShareAccess(Create);
}

/* One loaded tree is kept per volume; it is good as long as nothing on the volume changed */
static
BOOLEAN
NtfsBorrowDirectory(
    _Inout_ PVolumeContextBlock VolCB,
    _Inout_ PFileContextBlock FileCB)
{
    const USHORT Length = FileCB->FileName.Length;

    if ((FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID) || Length == 0)
        return FALSE;
    ExAcquireFastMutex(&VolCB->DirCacheMutex);
    if (VolCB->CachedDir && !VolCB->CachedDirBusy && VolCB->CachedDirGeneration == VolCB->DirGeneration &&
        VolCB->CachedDirPathLength == Length / sizeof(WCHAR) &&
        RtlEqualMemory(VolCB->CachedDirPath, FileCB->FileName.Buffer, Length))
    {
        FileCB->FileDir = VolCB->CachedDir;
        FileCB->FileDirBorrowed = TRUE;
        VolCB->CachedDirBusy = TRUE;
    }
    ExReleaseFastMutex(&VolCB->DirCacheMutex);
    return FileCB->FileDirBorrowed;
}

static
VOID
NtfsLendDirectory(
    _Inout_ PVolumeContextBlock VolCB,
    _Inout_ PFileContextBlock FileCB)
{
    const USHORT Length = FileCB->FileName.Length;
    PNtfsDirectory Evicted = NULL;

    if (FileCB->FileDirDirect || (FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID) || Length == 0 ||
        Length > sizeof(VolCB->CachedDirPath))
    {
        return;
    }
    ExAcquireFastMutex(&VolCB->DirCacheMutex);
    if (!VolCB->CachedDir || (!VolCB->CachedDirBusy && VolCB->CachedDirGeneration != VolCB->DirGeneration))
    {
        Evicted = VolCB->CachedDir;
        VolCB->CachedDir = FileCB->FileDir;
        VolCB->CachedDirGeneration = VolCB->DirGeneration;
        VolCB->CachedDirPathLength = Length / sizeof(WCHAR);
        RtlCopyMemory(VolCB->CachedDirPath, FileCB->FileName.Buffer, Length);
        VolCB->CachedDirBusy = TRUE;
        FileCB->FileDirBorrowed = TRUE;
    }
    ExReleaseFastMutex(&VolCB->DirCacheMutex);
    if (Evicted)
        NtfsDirectoryDestroy(Evicted);
}

static
NTSTATUS
NtfsLoadDirectory(
    _In_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB = Create->FileCB;
    PNtfsFileRecord Fresh;
    NTSTATUS Status;

    FileCB->FileDir = NtfsDirectoryCreate(VolCB->DiskVolume);
    if (!FileCB->FileDir)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Create->Generation != VolCB->DirGeneration)
    {
        Status = NtfsReadRecordAgain(VolCB, FileCB->StreamCB->FileReference, TRUE, &Fresh);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = NtfsFileRecordRefresh(FileCB->FileRec, Fresh);
        NtfsFileRecordDestroy(Fresh);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = NtfsDirectoryLoadForEnumeration(FileCB->FileDir, FileCB->FileRec);
    if (Status == STATUS_NOT_IMPLEMENTED)
        return NtfsDirectoryLoadDirectory(FileCB->FileDir, FileCB->FileRec);
    if (NT_SUCCESS(Status))
    {
        FileCB->FileDirDirect = TRUE;
        FileCB->DirRecordGeneration = VolCB->DirGeneration;
        FileCB->DirRecordCurrent = TRUE;
    }
    return Status;
}

NTSTATUS
NtfsLoadOpenDirectory(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Create->Directory)
        return STATUS_SUCCESS;
    KeEnterCriticalRegion();
    NtfsAcquireCreateMetadata(VolCB, Create->SharedMetadata);
    if (Create->Generation != VolCB->DirGeneration)
        NtfsUpgradeCreateMetadata(VolCB, &Create->SharedMetadata);
    if (!NtfsBorrowDirectory(VolCB, Create->FileCB))
    {
        Status = NtfsLoadDirectory(Create);
        if (NT_SUCCESS(Status))
            NtfsLendDirectory(VolCB, Create->FileCB);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

/* A volume lock or a dismount that came first keeps the handle from counting */
NTSTATUS
NtfsPublishHandle(
    _Inout_ PNTFS_CREATE Create)
{
    PFileContextBlock FileCB = Create->FileCB;
    PFILE_OBJECT FileObject = Create->FileObject;
    NtfsFileBasicInformation Basic;
    NTSTATUS Status;

    Status = NtfsAddOpenHandle(Create->VolCB);
    if (!NT_SUCCESS(Status))
        return Status;
    Create->Published = TRUE;
    if (!Create->Directory)
        FileObject->SectionObjectPointer = &FileCB->StreamCB->SectionObjectPointers;
    FileObject->FsContext = FileCB->StreamCB;
    FileObject->FsContext2 = FileCB;
    FileObject->Vpb = Create->VolumeDevice->Vpb;
    if (!Create->Found || Create->TargetDirectory || !(Create->Options & FILE_DELETE_ON_CLOSE))
        return STATUS_SUCCESS;

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&FileCB->StreamCB->MainResource, TRUE);
    NtfsAcquireMetadata(Create->VolCB);
    Status = NtfsRefreshDirectoryRecord(Create->VolCB, FileCB);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordGetBasicInformation(Create->File, &Basic);
    if (NT_SUCCESS(Status) && (Basic.FileAttributes & FILE_ATTRIBUTE_READONLY))
        Status = STATUS_CANNOT_DELETE;
    NtfsReleaseMetadata(Create->VolCB);
    ExReleaseResourceLite(&FileCB->StreamCB->MainResource);
    KeLeaveCriticalRegion();
    return Status;
}

static
VOID
NtfsDropShareAccess(
    _Inout_ PNTFS_CREATE Create)
{
    PFileContextBlock FileCB = Create->FileCB;

    if (!FileCB->ShareAccessSet)
        return;
    NtfsLockStreamBucket(Create->VolCB, FileCB->StreamCB->FileReference);
    IoRemoveShareAccess(Create->FileObject, &FileCB->StreamCB->ShareAccess);
    if (FileCB->PagingFileOpen)
        FileCB->StreamCB->PagingFile = FALSE;
    NtfsUnlockStreamBucket(Create->VolCB, FileCB->StreamCB->FileReference);
    FileCB->ShareAccessSet = FALSE;
    InterlockedDecrement(&FileCB->StreamCB->UncleanCount);
}

static
VOID
NtfsReturnDirectory(
    _Inout_ PVolumeContextBlock VolCB,
    _Inout_ PFileContextBlock FileCB)
{
    if (!FileCB->FileDir)
        return;
    if (!FileCB->FileDirBorrowed)
    {
        NtfsDirectoryDestroy(FileCB->FileDir);
        return;
    }
    ExAcquireFastMutex(&VolCB->DirCacheMutex);
    VolCB->CachedDirBusy = FALSE;
    ExReleaseFastMutex(&VolCB->DirCacheMutex);
}

VOID
NtfsUndoCreate(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB = Create->FileCB;

    if (Create->Published)
    {
        NtfsRemoveOpenHandle(VolCB);
        Create->FileObject->FsContext = NULL;
        Create->FileObject->FsContext2 = NULL;
        Create->FileObject->SectionObjectPointer = NULL;
        Create->FileObject->Vpb = NULL;
    }
    if (FileCB)
    {
        NtfsCleanupFailedCreate(VolCB, FileCB, Create->FileObject);
        FileCB->FileRec = NULL;
        NtfsRemoveOpenLink(VolCB, FileCB);
        NtfsReturnDirectory(VolCB, FileCB);
        if (FileCB->StreamCB)
        {
            NtfsDropShareAccess(Create);
            NtfsDereferenceStreamContext(VolCB, FileCB->StreamCB);
        }
        NtfsTxfReleaseFileContext(VolCB, FileCB);
        if (FileCB->RequestedStream)
            ExFreePool(FileCB->RequestedStream);
        if (FileCB->FileName.Buffer && FileCB->FileName.Buffer != FileCB->InlineFileName)
            ExFreePool(FileCB->FileName.Buffer);
        NtfsFreeFileContext(FileCB);
    }
    if (Create->CachedRecord)
        NtfsReleaseCachedRecord(VolCB, Create->CachedRecord);
    else if (Create->File)
        NtfsFileRecordDestroy(Create->File);
}
