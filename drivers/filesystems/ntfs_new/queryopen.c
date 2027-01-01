/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Answer an open that only asks for the attributes, sizes and times of a file
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

typedef struct _NTFS_QUERY_OPEN
{
    PVolumeContextBlock VolCB;
    PUNICODE_STRING Name;
    PIO_SECURITY_CONTEXT Security;
    ULONG Options;
    KPROCESSOR_MODE AccessMode;
    PFILE_NETWORK_OPEN_INFORMATION Information;
} NTFS_QUERY_OPEN, *PNTFS_QUERY_OPEN;

static
BOOLEAN
NtfsQueryOpenAnswerable(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ ULONG Options)
{
    ULONGLONG FileReference = NtfsFileRecordGetReference(File);
    BOOLEAN IsDirectory = NtfsIsDirectoryRecord(File);
    BOOLEAN Settled = TRUE;
    PLIST_ENTRY Bucket;
    PLIST_ENTRY Entry;

    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));

    if (NtfsFileRecordGetHeader(File)->BaseFileRecord != 0 || NtfsIsReservedFile(File) ||
        NtfsFileRecordGetAttribute(File, TypeReparsePoint, NULL) ||
        ((Options & FILE_DIRECTORY_FILE) && !IsDirectory) || ((Options & FILE_NON_DIRECTORY_FILE) && IsDirectory))
    {
        return FALSE;
    }

    NtfsLockStreamBucket(VolCB, FileReference);
    Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    for (Entry = Bucket->Flink; Settled && Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        Settled = Stream->FileReference != FileReference ||
                  (ReadAcquire(&Stream->UncleanCount) == 0 && !Stream->SizePending && !Stream->DeletePending &&
                   !Stream->Deleted && !Stream->Unlinked);
    }
    NtfsUnlockStreamBucket(VolCB, FileReference);
    return Settled;
}

static
BOOLEAN
NtfsQueryOpenFromRecord(
    _In_ PNTFS_QUERY_OPEN Query,
    _In_ PNtfsFileRecord File,
    _In_ BOOLEAN CachedOnly)
{
    PVolumeContextBlock VolCB = Query->VolCB;
    PFILE_NETWORK_OPEN_INFORMATION Information = Query->Information;
    BOOLEAN Directory = NtfsIsDirectoryRecord(File);
    NtfsFileBasicInformation Basic;
    PAttribute Data;

    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    ASSERT(CachedOnly || ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));

    if ((CachedOnly && NtfsFileRecordHasAttributeList(File)) ||
        !NtfsQueryOpenAnswerable(VolCB, File, Query->Options) ||
        !NT_SUCCESS(NtfsFileRecordGetBasicInformation(File, &Basic)) ||
        (Directory && !NtfsVolumeIsReadOnly(VolCB->DiskVolume) && NtfsFileRecordNamesAreOutdated(File)))
    {
        return FALSE;
    }

    Data = NtfsFileRecordGetAttribute(File, Directory ? TypeIndexAllocation : TypeData, Directory ? L"$I30" : NULL);
    Information->CreationTime.QuadPart = Basic.CreationTime;
    Information->LastAccessTime.QuadPart = Basic.LastAccessTime;
    Information->LastWriteTime.QuadPart = Basic.LastWriteTime;
    Information->ChangeTime.QuadPart = Basic.ChangeTime;
    Information->FileAttributes = Basic.FileAttributes;
    if (Data && Data->IsNonResident)
    {
        Information->EndOfFile.QuadPart = Data->NonResident.DataSize;
        Information->AllocationSize.QuadPart = NtfsAttributeGetPhysicalAllocationSize(Data);
    }
    else
    {
        Information->EndOfFile.QuadPart = Data ? Data->Resident.DataLength : 0;
        Information->AllocationSize.QuadPart = 0;
    }
    return NT_SUCCESS(NtfsCheckOpenAccess(NtfsVolumeGetMft(VolCB->DiskVolume), File, Query->Name, Query->Security,
                                          FILE_OPEN, FALSE, Query->AccessMode, CachedOnly));
}

/* Anything but a plain open of a full path for its attributes goes back to the create IRP */
static
BOOLEAN
NtfsIsQueryOpen(
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PIO_SECURITY_CONTEXT Security = IrpSp->Parameters.Create.SecurityContext;
    const ULONG Options = IrpSp->Parameters.Create.Options;
    PUNICODE_STRING Name;

    if (!FileObject || FileObject->RelatedFileObject)
        return FALSE;
    Name = &FileObject->FileName;
    if (!Name->Buffer || Name->Length < 2 * sizeof(WCHAR) || (Name->Length & (sizeof(WCHAR) - 1)) != 0 ||
        GetDisposition(Options) != FILE_OPEN || (Options & (FILE_OPEN_BY_FILE_ID | FILE_DELETE_ON_CLOSE)) ||
        (IrpSp->Flags & (SL_OPEN_TARGET_DIRECTORY | SL_OPEN_PAGING_FILE)) || !Security ||
        (Security->DesiredAccess & ~(FILE_READ_ATTRIBUTES | SYNCHRONIZE)) ||
        IoGetTransactionParameterBlock(FileObject))
    {
        return FALSE;
    }
    return Name->Buffer[0] == L'\\' && !NtfsEndsWithSeparator(Name) &&
           NtfsFindStreamPart(Name) == Name->Length / sizeof(WCHAR) && NT_SUCCESS(NtfsValidateCreateName(Name, FALSE));
}

static
BOOLEAN
NtfsQueryOpenShared(
    _In_ PNTFS_QUERY_OPEN Query)
{
    PVolumeContextBlock VolCB = Query->VolCB;
    PACCESS_STATE AccessState = Query->Security->AccessState;
    const USHORT Length = Query->Name->Length / sizeof(WCHAR);
    PNtfsCachedRecord CachedRecord = NULL;
    BOOLEAN Answered = FALSE;

    if ((AccessState && Query->AccessMode != KernelMode && !(AccessState->Flags & TOKEN_HAS_TRAVERSE_PRIVILEGE)) ||
        ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource))
    {
        return FALSE;
    }
    NtfsAcquireMetadataShared(VolCB);
    if (!NtfsIsNameKnownMissing(VolCB, Query->Name->Buffer, Length))
        CachedRecord = NtfsAcquireCachedRecord(VolCB, Query->Name->Buffer, Length);
    if (CachedRecord)
    {
        Answered = NtfsQueryOpenFromRecord(Query, CachedRecord->Record, TRUE);
        NtfsReleaseCachedRecord(VolCB, CachedRecord);
    }
    NtfsReleaseMetadataShared(VolCB);
    return Answered;
}

/* A record that the cache takes comes back in *CachedRecord, any other one belongs to the caller */
static
PNtfsFileRecord
NtfsReadQueriedRecord(
    _In_ PNTFS_QUERY_OPEN Query,
    _Outptr_result_maybenull_ PNtfsCachedRecord *CachedRecord)
{
    PVolumeContextBlock VolCB = Query->VolCB;
    const USHORT Length = Query->Name->Length / sizeof(WCHAR);
    PNtfsFileRecord File = NULL;
    ULONG RemainingLength = 0;
    NTSTATUS Status;

    *CachedRecord = NtfsAcquireCachedRecord(VolCB, Query->Name->Buffer, Length);
    if (*CachedRecord)
        return (*CachedRecord)->Record;
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), Query->Name->Buffer,
                                                         Length, TRUE, &RemainingLength, &File);
    if (!File)
        return NULL;
    if (!NT_SUCCESS(Status) || RemainingLength != 0)
    {
        NtfsFileRecordDestroy(File);
        return NULL;
    }
    if (NtfsIsDirectoryRecord(File))
        return File;
    *CachedRecord = NtfsCacheRecord(VolCB, Query->Name->Buffer, Length, File);
    if (*CachedRecord && (*CachedRecord)->Record != File)
    {
        NtfsFileRecordDestroy(File);
        File = (*CachedRecord)->Record;
    }
    return File;
}

static
BOOLEAN
NtfsQueryOpenExclusive(
    _In_ PNTFS_QUERY_OPEN Query)
{
    PVolumeContextBlock VolCB = Query->VolCB;
    PNtfsCachedRecord CachedRecord = NULL;
    PNtfsFileRecord File = NULL;
    BOOLEAN Answered = FALSE;

    NtfsAcquireMetadata(VolCB);
    if (NT_SUCCESS(NtfsCheckTraverseAccess(NtfsVolumeGetMft(VolCB->DiskVolume), Query->Name, 0, 0, FALSE,
                                           Query->Security->AccessState, Query->AccessMode)) &&
        !NtfsIsNameKnownMissing(VolCB, Query->Name->Buffer, Query->Name->Length / sizeof(WCHAR)))
    {
        File = NtfsReadQueriedRecord(Query, &CachedRecord);
    }
    if (File)
        Answered = NtfsQueryOpenFromRecord(Query, File, FALSE);
    if (CachedRecord)
        NtfsReleaseCachedRecord(VolCB, CachedRecord);
    else if (File)
        NtfsFileRecordDestroy(File);
    NtfsReleaseMetadata(VolCB);
    return Answered;
}

BOOLEAN
NtfsQueryOpen(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _Out_ PFILE_NETWORK_OPEN_INFORMATION NetworkInformation)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    NTFS_QUERY_OPEN Query;
    BOOLEAN Answered;

    ASSERT(IrpSp->MajorFunction == IRP_MJ_CREATE);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (VolumeDeviceObject == NtfsDiskFileSystemDeviceObject || !NtfsIsQueryOpen(IrpSp))
        return FALSE;
    Query.VolCB = VolumeDeviceObject->DeviceExtension;
    Query.Name = &IrpSp->FileObject->FileName;
    Query.Security = IrpSp->Parameters.Create.SecurityContext;
    Query.Options = IrpSp->Parameters.Create.Options;
    Query.AccessMode = (IrpSp->Flags & SL_FORCE_ACCESS_CHECK) ? UserMode : Irp->RequestorMode;
    Query.Information = NetworkInformation;
    if (ReadAcquire(&Query.VolCB->TxfRecoveryPending) || ReadAcquire(&Query.VolCB->TxfActiveCount) != 0 ||
        !NT_SUCCESS(NtfsQueryVolumeOpenState(Query.VolCB)))
    {
        return FALSE;
    }

    KeEnterCriticalRegion();
    Answered = NtfsQueryOpenShared(&Query) || NtfsQueryOpenExclusive(&Query);
    KeLeaveCriticalRegion();
    if (!Answered)
        return FALSE;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = FILE_OPENED;
    return TRUE;
}
