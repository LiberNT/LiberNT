/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cleanup and close of file objects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

NTSTATUS
NTAPI
UdfsDispatchCleanup(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUDFS_FCB Fcb = FileObject->FsContext;
    PUDFS_CCB Ccb = FileObject->FsContext2;
    PUDFS_VCB Vcb;

    PAGED_CODE();

    if (UdfsIsFsDevice(DeviceObject) || Fcb == NULL) return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);

    ASSERT(Fcb->Signature == UDFS_FCB_SIGNATURE);
    ASSERT(Ccb != NULL && Ccb->Signature == UDFS_CCB_SIGNATURE);
    Vcb = Fcb->Vcb;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
    ExAcquireResourceExclusiveLite(&Fcb->MainResource, TRUE);

    if (Fcb->Directory) FsRtlNotifyCleanup(Vcb->NotifySync, &Vcb->DirNotifyList, Ccb);
    if (!Fcb->Directory && !Fcb->Volume) FsRtlFastUnlockAll(&Fcb->FileLock, FileObject, IoGetRequestorProcess(Irp), NULL);

    IoRemoveShareAccess(FileObject, &Fcb->ShareAccess);

    if (Vcb->Locked && Vcb->LockFileObject == FileObject)
    {
        Vcb->Locked = FALSE;
        Vcb->LockFileObject = NULL;
        Vcb->Vpb->Flags &= ~VPB_LOCKED;
    }

    ASSERT(Fcb->OpenHandles > 0 && Vcb->OpenHandles > 0);
    Fcb->OpenHandles--;
    Vcb->OpenHandles--;

    ExReleaseResourceLite(&Fcb->MainResource);
    ExReleaseResourceLite(&Vcb->Resource);
    CcUninitializeCacheMap(FileObject, NULL, NULL);
    KeLeaveCriticalRegion();

    FileObject->Flags |= FO_CLEANUP_COMPLETE;
    return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);
}

NTSTATUS
NTAPI
UdfsDispatchClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUDFS_FCB Fcb = FileObject->FsContext;
    PUDFS_CCB Ccb = FileObject->FsContext2;

    if (UdfsIsFsDevice(DeviceObject) || Fcb == NULL) return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);

    ASSERT(Fcb->Signature == UDFS_FCB_SIGNATURE);

    if (Ccb != NULL)
    {
        ASSERT(Ccb->Signature == UDFS_CCB_SIGNATURE);
        if (Ccb->SearchPattern.Buffer != NULL) ExFreePoolWithTag(Ccb->SearchPattern.Buffer, TAG_UDFS);
        Ccb->Signature = 0;
        ExFreePoolWithTag(Ccb, TAG_UDFS);
        FileObject->FsContext2 = NULL;
    }

    KeEnterCriticalRegion();
    UdfsDereferenceFcb(Fcb);
    KeLeaveCriticalRegion();

    return UdfsCompleteRequest(Irp, STATUS_SUCCESS, 0);
}
