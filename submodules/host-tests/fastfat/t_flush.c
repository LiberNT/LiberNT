/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve flush failures, retry allocation writes and gate clean volume transitions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "volume.h"

static TYPE_OF_OPEN OpenType;
static FILE_OBJECT FileObject;
static UCHAR Minor;

TYPE_OF_OPEN FatDecodeFileObject(PFILE_OBJECT Object, PVCB *Vcb, PFCB *Fcb, PCCB *Ccb)
{
    HOST_CHECK(Object == &FileObject);
    *Vcb = &Volume;
    *Fcb = OpenType == UserFileOpen ? &DataFile : &RootDirectory;
    *Ccb = NULL;
    return OpenType;
}

VOID FatUpdateDirentFromFcb(PIRP_CONTEXT IrpContext, PFILE_OBJECT Object, PFCB Fcb, PCCB Ccb)
{
    (void)IrpContext;
    HOST_CHECK(Object == &FileObject && Fcb == &DataFile && Ccb == NULL);
}

static NTSTATUS Flushed(TYPE_OF_OPEN Type)
{
    PIRP Irp = HostAllocateIrp(2);
    ULONG Before = Completions + HostCompletedIrps;
    volatile NTSTATUS Status = STATUS_SUCCESS;
    volatile BOOLEAN Raised = FALSE;
    PIO_STACK_LOCATION Stack;

    OpenType = Type;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_FLUSH_BUFFERS;
    Stack->MinorFunction = Minor;
    Stack->FileObject = &FileObject;
    _SEH2_TRY
    {
        Status = FatCommonFlushBuffers(&Context, Irp);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
        Raised = TRUE;
    }
    _SEH2_END;
    HOST_CHECK(Raised || Irp->IoStatus.Status == Status);
    HOST_CHECK_MSG(Raised || Completions + HostCompletedIrps > Before, "the flush never completed");
    CheckUnlocked();
    Context.Flags = IRP_CONTEXT_FLAG_WAIT;
    return Status;
}

int main(void)
{
    ResetVolume();
    DataFile.FcbState = FCB_STATE_FLUSH_FAT;
    RootStatus = STATUS_DISK_CORRUPT_ERROR;
    HOST_CHECK(Flushed(UserFileOpen) == STATUS_DISK_CORRUPT_ERROR);
    HOST_CHECK(CacheFlushes == 2 && FatFlushes == 1 && DeviceFlushes == 1);
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(Flushed(UserFileOpen) == STATUS_DISK_CORRUPT_ERROR);

    ResetVolume();
    DataFile.FcbState = FCB_STATE_FLUSH_FAT;
    FatStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(Flushed(UserFileOpen) == STATUS_IO_DEVICE_ERROR && DataFile.FcbState == FCB_STATE_FLUSH_FAT);
    FatStatus = STATUS_SUCCESS;
    HOST_CHECK(Flushed(UserFileOpen) == STATUS_SUCCESS && DataFile.FcbState == 0);
    HOST_CHECK(FatFlushes == 2 && DeviceFlushes == 2);
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(Flushed(UserFileOpen) == STATUS_IO_DEVICE_ERROR && FatFlushes == 2);
    FlushStatus = STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(Flushed(UserFileOpen) == STATUS_SUCCESS);

    ResetVolume();
    RootStatus = STATUS_DISK_CORRUPT_ERROR;
    HOST_CHECK(Flushed(UserVolumeOpen) == STATUS_DISK_CORRUPT_ERROR && CleanMarks == 0 && Ejects == 0);
    RootStatus = STATUS_SUCCESS;
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(Flushed(UserVolumeOpen) == STATUS_IO_DEVICE_ERROR && CleanMarks == 0 && Ejects == 0);
    HOST_CHECK(Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    FlushStatus = STATUS_SUCCESS;
    HOST_CHECK(Flushed(UserVolumeOpen) == STATUS_SUCCESS && CleanMarks == 1 && Ejects == 1);
    HOST_CHECK(!(Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    HOST_CHECK(CacheFlushes == 3 && FatFlushes == 3 && DeviceFlushes == 3);

    ResetVolume();
    Minor = IRP_MN_FLUSH_NO_SYNC;
    HOST_CHECK(Flushed(UserVolumeOpen) == STATUS_SUCCESS && CacheFlushes == 1);
    HOST_CHECK(DeviceFlushes == 0 && CleanMarks == 0 && Ejects == 0 && Completions == 1);
    Minor = 0;

    ResetVolume();
    WriteStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(Flushed(UserVolumeOpen) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(CleanMarks == 0 && Ejects == 0 && (Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));

    ResetVolume();
    FlushRaises = STATUS_ACCESS_VIOLATION;
    HOST_CHECK(Flushed(UserVolumeOpen) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(CacheFlushes == 1 && DeviceFlushes == 1 && CleanMarks == 0 && Completions == 0);
    return HOST_CHECK_DONE();
}
