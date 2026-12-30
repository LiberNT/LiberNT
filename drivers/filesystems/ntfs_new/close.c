/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Release the context of a file object at its last reference
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdClose)
#endif

static
VOID
NtfsCloseDirectory(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB)
{
    PNtfsDirectory Directory = FileCB->FileDir;

    ASSERT(Directory != NULL);
    NtfsAcquireMetadata(VolCB);
    if (!FileCB->FileDirDirect)
    {
        ExAcquireFastMutex(&VolCB->DirCacheMutex);
        if (FileCB->FileDirBorrowed)
        {
            ASSERT(VolCB->CachedDirBusy);
            VolCB->CachedDirBusy = FALSE;
            Directory = NULL;
        }
        ExReleaseFastMutex(&VolCB->DirCacheMutex);
    }
    if (Directory)
        NtfsDirectoryDestroy(Directory);
    NtfsRemoveOpenLink(VolCB, FileCB);
    NtfsReleaseMetadata(VolCB);
}

static
VOID
NtfsRetireFileContext(_In_ PVolumeContextBlock VolCB,
                      _In_ __drv_freesMem(Mem) PFileContextBlock FileCB)
{
    ASSERT(((ULONG_PTR)&FileCB->IdleLink & (MEMORY_ALLOCATION_ALIGNMENT - 1)) == 0);
    if (ExQueryDepthSList(&VolCB->IdleFcbList) < NTFS_MAX_IDLE_FCBS)
    {
        InterlockedPushEntrySList(&VolCB->IdleFcbList, &FileCB->IdleLink);
        return;
    }

    ExDeleteResourceLite(&FileCB->MainResource);
    ExDeleteResourceLite(&FileCB->PagingIoResource);
    ExFreePool(FileCB);
}

static
VOID
NtfsCloseFileContext(_In_ PVolumeContextBlock VolCB,
                     _Inout_ PFILE_OBJECT FileObject,
                     _In_ PFileContextBlock FileCB)
{
    if (FileObject->PrivateCacheMap)
        CcUninitializeCacheMap(FileObject, NULL, NULL);

    KeEnterCriticalRegion();
    if (FileCB->FileDir)
        NtfsCloseDirectory(VolCB, FileCB);
    else
        NtfsRemoveOpenLink(VolCB, FileCB);
    KeLeaveCriticalRegion();

    if (FileCB->StreamCB && ReadBooleanAcquire(&FileCB->StreamCB->Unlinked))
    {
        ASSERT(FileCB->FileRec != NULL);
        ASSERT(FileCB->FileName.Length != 0);
        if (FileCB->FileRec && FileCB->FileName.Length != 0)
            NtfsFinalizePendingDelete(VolCB, FileCB, FileObject, FALSE);
    }

    if (FileCB->CachedRecord)
        NtfsReleaseCachedRecord(VolCB, FileCB->CachedRecord);
    else if (FileCB->FileRec)
        NtfsFileRecordDestroy(FileCB->FileRec);

    if (FileCB->RequestedStream)
        ExFreePool(FileCB->RequestedStream);

    NtfsTxfReleaseFileContext(VolCB, FileCB);
    NtfsPagingFileClose(FileCB);

    if (FileCB->StreamCB)
        NtfsDereferenceStreamContext(VolCB, FileCB->StreamCB);

    if (FileCB->FileName.Buffer && FileCB->FileName.Buffer != FileCB->InlineFileName)
        ExFreePool(FileCB->FileName.Buffer);
    if (FileCB->DirSearchPattern.Buffer)
        ExFreePoolWithTag(FileCB->DirSearchPattern.Buffer, TAG_NTFS);
    if (FileCB->NotifyName.Buffer)
        ExFreePoolWithTag(FileCB->NotifyName.Buffer, TAG_NTFS);

    FileObject->FsContext = NULL;
    FileObject->FsContext2 = NULL;
    NtfsRetireFileContext(VolCB, FileCB);
}

_Function_class_(IRP_MJ_CLOSE)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdClose(_In_ PDEVICE_OBJECT VolumeDeviceObject,
             _Inout_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PFileContextBlock FileCB;

    PAGED_CODE();

    if (VolumeDeviceObject != NtfsDiskFileSystemDeviceObject)
    {
        FileCB = NtfsGetFileContext(FileObject);
        if (FileCB)
        {
            ASSERT(VolumeDeviceObject->DeviceExtension != NULL);
            NtfsCloseFileContext((PVolumeContextBlock)VolumeDeviceObject->DeviceExtension,
                                 FileObject,
                                 FileCB);
        }
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}
