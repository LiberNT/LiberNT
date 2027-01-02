/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests served without an IRP, and the stream locks the cache and memory managers take
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

static
BOOLEAN
NtfsShareStream(_In_ PERESOURCE Stream,
                _In_ BOOLEAN Wait)
{
    BOOLEAN Held;

    ASSERT(Stream != NULL);
    FsRtlEnterFileSystem();
    Held = ExAcquireResourceSharedLite(Stream, Wait);
    if (!Held)
        FsRtlExitFileSystem();
    ASSERT(Held || !Wait);
    return Held;
}

static
VOID
NtfsLeaveStream(_In_ PERESOURCE Stream)
{
    ExReleaseResourceLite(Stream);
    FsRtlExitFileSystem();
}

/*
 * The cache manager only needs the size of the stream to stand still. The paging
 * I/O it starts takes PagingIoResource by itself, so shared access is enough.
 */
BOOLEAN
NTAPI
NtfsAcqReadAhead(PVOID Context,
                 BOOLEAN Wait)
{
    return NtfsShareStream(NtfsGetMainResource((PFileContextBlock)Context), Wait);
}

VOID
NTAPI
NtfsRelReadAhead(PVOID Context)
{
    NtfsLeaveStream(NtfsGetMainResource((PFileContextBlock)Context));
}

BOOLEAN
NTAPI
NtfsAcqLazyWrite(PVOID Context,
                 BOOLEAN Wait)
{
    BOOLEAN Held = NtfsShareStream(NtfsGetMainResource((PFileContextBlock)Context), Wait);

    /* The writes that follow on this thread belong to the cache manager */
    if (Held)
        IoSetTopLevelIrp((PIRP)FSRTL_CACHE_TOP_LEVEL_IRP);
    return Held;
}

VOID
NTAPI
NtfsRelLazyWrite(PVOID Context)
{
    IoSetTopLevelIrp(NULL);
    NtfsLeaveStream(NtfsGetMainResource((PFileContextBlock)Context));
}

static
VOID
NTAPI
NtfsLockForSection(_In_ PFILE_OBJECT FileObject)
{
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);

    if (!FileCB)
        return;
    FsRtlEnterFileSystem();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
}

static
VOID
NTAPI
NtfsUnlockForSection(_In_ PFILE_OBJECT FileObject)
{
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);

    if (FileCB)
        NtfsLeaveStream(NtfsGetMainResource(FileCB));
}

static
BOOLEAN
NtfsStreamTakesFastRead(_In_ PVolumeContextBlock VolCB,
                        _In_ PStreamContextBlock StreamCB)
{
    return !ReadBooleanAcquire(&VolCB->Dismounted) &&
           !FsRtlAreThereCurrentFileLocks(&StreamCB->FileLock) &&
           FsRtlOplockIsFastIoPossible(&StreamCB->Oplock);
}

BOOLEAN
NTAPI
NtfsFastIoRead(_In_ PFILE_OBJECT FileObject,
               _In_ PLARGE_INTEGER FileOffset,
               _In_ ULONG Length,
               _In_ BOOLEAN Wait,
               _In_ ULONG LockKey,
               _Out_ PVOID Buffer,
               _Out_ PIO_STATUS_BLOCK IoStatus,
               _In_ PDEVICE_OBJECT DeviceObject)
{
    PVolumeContextBlock VolCB = (PVolumeContextBlock)DeviceObject->DeviceExtension;
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);
    PStreamContextBlock StreamCB = FileCB ? FileCB->StreamCB : NULL;
    BOOLEAN Served = FALSE;
    NTSTATUS Status;

    if (!StreamCB || FileObject->FsContext != StreamCB || !FileCB->FileRec || FileCB->IsVolumeOpen)
        return FALSE;
    if (ReadBooleanAcquire(&VolCB->Dismounted) || !NtfsShareStream(&StreamCB->MainResource, Wait))
        return FALSE;

    /* Whatever was true before the wait for the stream has to be asked again */
    if (NtfsStreamTakesFastRead(VolCB, StreamCB))
    {
        Status = NtfsFileRecordCheckDurableState(FileCB->FileRec);
        if (NT_SUCCESS(Status))
        {
            Served = FsRtlCopyRead(FileObject, FileOffset, Length, Wait, LockKey, Buffer, IoStatus, DeviceObject);
        }
        else
        {
            IoStatus->Status = Status;
            IoStatus->Information = 0;
            Served = TRUE;
        }
    }

    NtfsLeaveStream(&StreamCB->MainResource);
    return Served;
}

static
BOOLEAN
NTAPI
NtfsFastIoQueryOpen(_Inout_ PIRP Irp,
                    _Out_ PFILE_NETWORK_OPEN_INFORMATION NetworkInformation,
                    _In_ PDEVICE_OBJECT DeviceObject)
{
    return NtfsQueryOpen(DeviceObject, Irp, NetworkInformation);
}

/* A request without a routine here is sent as an IRP */
FAST_IO_DISPATCH FastIoDispatch =
{
    .SizeOfFastIoDispatch = sizeof(FAST_IO_DISPATCH),
    .FastIoRead = NtfsFastIoRead,
    .AcquireFileForNtCreateSection = NtfsLockForSection,
    .ReleaseFileForNtCreateSection = NtfsUnlockForSection,
    .FastIoQueryOpen = NtfsFastIoQueryOpen,
};
