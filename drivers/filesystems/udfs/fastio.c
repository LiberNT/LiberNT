/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Fast I/O and the cache manager's callbacks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

static
BOOLEAN
NTAPI
UdfsFastIoCheckIfPossible(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Wait,
    _In_ ULONG LockKey,
    _In_ BOOLEAN CheckForReadOperation,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PUDFS_FCB Fcb = FileObject->FsContext;
    LARGE_INTEGER LargeLength;

    UNREFERENCED_PARAMETER(Wait);
    UNREFERENCED_PARAMETER(IoStatus);
    UNREFERENCED_PARAMETER(DeviceObject);

    if (Fcb == NULL || Fcb->Directory || Fcb->Volume || !CheckForReadOperation || Fcb->Vcb->Dismounted) return FALSE;

    LargeLength.QuadPart = Length;
    return FsRtlFastCheckLockForRead(&Fcb->FileLock, FileOffset, &LargeLength, LockKey, FileObject, PsGetCurrentProcess());
}

static
BOOLEAN
NTAPI
UdfsFastIoRead(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Wait,
    _In_ ULONG LockKey,
    _Out_ PVOID Buffer,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PUDFS_FCB Fcb = FileObject->FsContext;

    if (Fcb == NULL || Fcb->Directory || Fcb->Volume || Fcb->Vcb->Dismounted) return FALSE;
    return FsRtlCopyRead(FileObject, FileOffset, Length, Wait, LockKey, Buffer, IoStatus, DeviceObject);
}

static
BOOLEAN
NTAPI
UdfsFastIoWrite(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Wait,
    _In_ ULONG LockKey,
    _In_ PVOID Buffer,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(FileOffset);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Wait);
    UNREFERENCED_PARAMETER(LockKey);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(IoStatus);
    UNREFERENCED_PARAMETER(DeviceObject);
    return FALSE;
}

static
VOID
NTAPI
UdfsAcquireForCreateSection(
    _In_ PFILE_OBJECT FileObject)
{
    PUDFS_FCB Fcb = FileObject->FsContext;

    ASSERT(Fcb != NULL && Fcb->Signature == UDFS_FCB_SIGNATURE);
    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&Fcb->MainResource, TRUE);
}

static
VOID
NTAPI
UdfsReleaseForCreateSection(
    _In_ PFILE_OBJECT FileObject)
{
    PUDFS_FCB Fcb = FileObject->FsContext;

    ExReleaseResourceLite(&Fcb->MainResource);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
NTAPI
UdfsAcquireForCcFlush(
    _In_ PFILE_OBJECT FileObject,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PUDFS_FCB Fcb = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&Fcb->PagingIoResource, TRUE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
UdfsReleaseForCcFlush(
    _In_ PFILE_OBJECT FileObject,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PUDFS_FCB Fcb = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    ExReleaseResourceLite(&Fcb->PagingIoResource);
    KeLeaveCriticalRegion();
    return STATUS_SUCCESS;
}

static
BOOLEAN
NTAPI
UdfsAcquireForLazyWrite(
    _In_ PVOID Context,
    _In_ BOOLEAN Wait)
{
    PUDFS_FCB Fcb = Context;

    if (!ExAcquireResourceSharedLite(&Fcb->PagingIoResource, Wait)) return FALSE;
    IoSetTopLevelIrp((PIRP)FSRTL_CACHE_TOP_LEVEL_IRP);
    return TRUE;
}

static
VOID
NTAPI
UdfsReleaseFromLazyWrite(
    _In_ PVOID Context)
{
    PUDFS_FCB Fcb = Context;

    IoSetTopLevelIrp(NULL);
    ExReleaseResourceLite(&Fcb->PagingIoResource);
}

static
BOOLEAN
NTAPI
UdfsAcquireForReadAhead(
    _In_ PVOID Context,
    _In_ BOOLEAN Wait)
{
    PUDFS_FCB Fcb = Context;

    if (!ExAcquireResourceSharedLite(&Fcb->MainResource, Wait)) return FALSE;
    IoSetTopLevelIrp((PIRP)FSRTL_CACHE_TOP_LEVEL_IRP);
    return TRUE;
}

static
VOID
NTAPI
UdfsReleaseFromReadAhead(
    _In_ PVOID Context)
{
    PUDFS_FCB Fcb = Context;

    IoSetTopLevelIrp(NULL);
    ExReleaseResourceLite(&Fcb->MainResource);
}

VOID
UdfsInitializeFastIo(
    _Out_ PFAST_IO_DISPATCH Dispatch,
    _Out_ PCACHE_MANAGER_CALLBACKS Callbacks)
{
    RtlZeroMemory(Dispatch, sizeof(*Dispatch));
    Dispatch->SizeOfFastIoDispatch = sizeof(*Dispatch);
    Dispatch->FastIoCheckIfPossible = UdfsFastIoCheckIfPossible;
    Dispatch->FastIoRead = UdfsFastIoRead;
    Dispatch->FastIoWrite = UdfsFastIoWrite;
    Dispatch->AcquireFileForNtCreateSection = UdfsAcquireForCreateSection;
    Dispatch->ReleaseFileForNtCreateSection = UdfsReleaseForCreateSection;
    Dispatch->AcquireForCcFlush = UdfsAcquireForCcFlush;
    Dispatch->ReleaseForCcFlush = UdfsReleaseForCcFlush;
    Dispatch->MdlRead = FsRtlMdlReadDev;
    Dispatch->MdlReadComplete = FsRtlMdlReadCompleteDev;

    Callbacks->AcquireForLazyWrite = UdfsAcquireForLazyWrite;
    Callbacks->ReleaseFromLazyWrite = UdfsReleaseFromLazyWrite;
    Callbacks->AcquireForReadAhead = UdfsAcquireForReadAhead;
    Callbacks->ReleaseFromReadAhead = UdfsReleaseFromReadAhead;
}
