/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Veto orderly removal on failed writeback and unwind the owned volume lock
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "volume.h"

BOOLEAN FatCheckForDismount(PIRP_CONTEXT IrpContext, PVCB Vcb, BOOLEAN Force)
{
    (void)IrpContext;
    HOST_CHECK(Vcb == &Volume && Force && ExIsResourceAcquiredExclusiveLite(&Volume.Resource));
    HOST_CHECK(VolumeVpb.Flags & VPB_LOCKED);
    Dismounts++;
    VolumeVpb.Flags = 0;
    Volume.VcbState &= ~VCB_STATE_FLAG_LOCKED;
    ExReleaseResourceLite(&Volume.Resource);
    return TRUE;
}

static NTSTATUS QueryRemove(VOID)
{
    PIRP Irp = HostAllocateIrp(2);
    ULONG References = VolumeVpb.ReferenceCount;
    volatile NTSTATUS Status = STATUS_SUCCESS;
    volatile BOOLEAN Raised = FALSE;
    PIO_STACK_LOCATION Stack;

    Purges = Dismounts = PnpCalls = DeviceFlushes = CleanMarks = Ejects = Completions = 0;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_QUERY_REMOVE_DEVICE;
    ExAcquireResourceExclusiveLite(&FatData.Resource, TRUE);
    _SEH2_TRY
    {
        Status = FatPnpQueryRemove(&Context, Irp, &Volume);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
        Raised = TRUE;
    }
    _SEH2_END;
    HOST_CHECK(Completions == !Raised && (Raised || Irp->IoStatus.Status == Status));
    HOST_CHECK(VolumeVpb.ReferenceCount == References);
    CheckUnlocked();
    return Status;
}

static BOOLEAN Locked(VOID) { return (VolumeVpb.Flags & VPB_LOCKED) != 0; }

static VOID CheckVetoed(NTSTATUS Expected, ULONG Flushes, ULONG Sent)
{
    NTSTATUS Status = QueryRemove();

    HOST_CHECK_MSG(Status == Expected, "status %#x, expected %#x", Status, Expected);
    HOST_CHECK(!Locked() && Dismounts == 0 && DeviceFlushes == Flushes && PnpCalls == Sent);
}

int main(void)
{
    ResetVolume();
    WriteStatus = STATUS_IO_DEVICE_ERROR;
    CheckVetoed(STATUS_IO_DEVICE_ERROR, 1, 0);
    HOST_CHECK(CleanMarks == 0 && Ejects == 0 && (Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    FlushRaises = STATUS_ACCESS_VIOLATION;
    CheckVetoed(STATUS_ACCESS_VIOLATION, 1, 0);

    ResetVolume();
    VolumeVpb.Flags = VPB_LOCKED;
    HOST_CHECK(QueryRemove() == STATUS_ACCESS_DENIED && Locked() && CacheFlushes == 0 && Dismounts == 0);
    VolumeVpb.Flags = 0;
    VolumeVpb.ReferenceCount = 3;
    CheckVetoed(STATUS_ACCESS_DENIED, 0, 0);
    VolumeVpb.ReferenceCount = 0;

    RootStatus = STATUS_DISK_CORRUPT_ERROR;
    CheckVetoed(STATUS_DISK_CORRUPT_ERROR, 0, 0);
    HOST_CHECK(Purges == 0 && CleanMarks == 0 && Ejects == 0);
    RootStatus = STATUS_SUCCESS;
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    CheckVetoed(STATUS_IO_DEVICE_ERROR, 1, 0);
    HOST_CHECK(Purges == 0 && CleanMarks == 0 && Ejects == 0 && (Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    FlushStatus = STATUS_SUCCESS;

    PnpStatus = STATUS_DEVICE_BUSY;
    Pending = TRUE;
    CheckVetoed(STATUS_DEVICE_BUSY, 1, 1);
    HOST_CHECK(CleanMarks == 1 && Ejects == 1 && !(Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    PnpStatus = STATUS_SUCCESS;
    HOST_CHECK(QueryRemove() == STATUS_SUCCESS && Dismounts == 1 && PnpCalls == 1);

    ResetVolume();
    ExAcquireResourceExclusiveLite(&Volume.Resource, TRUE);
    HOST_CHECK(FatFlushAndCleanVolume(&Context, NULL, &Volume, NoFlush) == STATUS_SUCCESS);
    HOST_CHECK(Purges == 2 && CacheFlushes == 0 && DeviceFlushes == 0 && CleanMarks == 0);
    Purges = 0;
    RootStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(FatFlushAndCleanVolume(&Context, NULL, &Volume, FlushAndInvalidate) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Purges == 2 && DeviceFlushes == 1 && CleanMarks == 0 && Ejects == 0);
    ExReleaseResourceLite(&Volume.Resource);

    ResetVolume();
    FlushRaises = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(RunCleanWorker() == STATUS_SUCCESS && HostTimerSet(&Volume.CleanVolumeTimer) && DeviceFlushes == 1);
    HOST_CHECK(Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    FlushRaises = STATUS_SUCCESS;
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    CheckVetoed(STATUS_IO_DEVICE_ERROR, 1, 0);
    HOST_CHECK(Purges == 0 && (Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    FlushStatus = STATUS_SUCCESS;
    HOST_CHECK(QueryRemove() == STATUS_SUCCESS && Dismounts == 1 && CleanMarks == 1 && Ejects == 1);
    HOST_CHECK(!(Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY) && !HostTimerSet(&Volume.CleanVolumeTimer));
    return HOST_CHECK_DONE();
}
