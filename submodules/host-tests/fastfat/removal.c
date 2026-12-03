/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Veto orderly removal on failed writeback and unwind the owned volume lock
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "fixture.h"

static int locked, releases, purges, dismounts, vpb_refs, global_locks;
static NTSTATUS lock_status;
#define FatVcbAcquiredExclusive(...) (vcb_locks > 0)
#define FatCloseEaFile(...) ((void)0)
#define CcPurgeCacheSection(...) (++purges)
#define FatPurgeReferencedFileObjects(...) (++purges)
#define FatAcquireExclusiveGlobal(...) (++global_locks)
#define FatReleaseGlobal(...) (--global_locks)
#define FatPnpAdjustVpbRefCount(c,n) (vpb_refs += (n))
#define FatLockVolumeInternal(...) (lock_status ? lock_status : (locked=1, STATUS_SUCCESS))
#define FatUnlockVolumeInternal(...) (assert(locked), locked=0, ++releases)
#define KeInitializeEvent(...) ((void)0)
#define KeWaitForSingleObject(...) ((void)0)
#define IoSetCompletionRoutine(...) ((void)0)
#define IoCallDriver(d,i) (++lower_calls, (i)->IoStatus.Status=completion_status, lower_status)
#define FatCheckForDismount(...) (++dismounts, TRUE)
#include "driver.inc"
static NTSTATUS query(void)
{
    const int previous = completions;
    global_locks = 1;
    NTSTATUS status = FatPnpQueryRemove(&context, &request, &volume);
    assert(completions == previous + 1 && request.IoStatus.Status == status);
    assert(!vpb_refs && !global_locks);
    return status;
}
int main(void)
{
    reset();
    lock_status = Busy;
    locked = 1;
    assert(query() == Busy && locked && !releases && !software_calls);
    lock_status = 0;
    locked = 0;
    software_status = DirectoryError;
    assert(query() == DirectoryError && !locked && releases == 1);
    assert(!purges && !dismounts && !lower_calls && !marks && !ejects);
    software_status = 0;
    device_status = MediaError;
    assert(query() == MediaError && !locked && releases == 2);
    assert(!purges && !dismounts && !lower_calls && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);

    device_status = 0;
    lower_status = STATUS_PENDING;
    completion_status = Busy;
    assert(query() == Busy && !locked && releases == 3 && !dismounts);
    completion_status = 0;
    assert(query() == 0 && dismounts == 1);
    assert(marks == 1 && ejects == 1 && !(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));

    reset();
    vcb_locks = 1;
    purges = 0;
    FatFlushAndCleanVolume(&context, &request, &volume, NoFlush);
    assert(purges && !software_calls && !device_calls && !marks);
    purges = 0;
    software_status = MediaError;
    FatFlushAndCleanVolume(&context, &request, &volume, FlushAndInvalidate);
    assert(purges && !marks && !ejects);
    return 0;
}
