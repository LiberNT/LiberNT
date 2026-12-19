/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Veto orderly removal on failed writeback and unwind the owned volume lock
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "fixture.h"
#include <string.h>

typedef Flags IRP_CONTEXT;
typedef struct entry { struct entry *Flink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { PVCB Vcb; } Packet, *PCLEAN_AND_DIRTY_VOLUME_PACKET;
static struct { LIST_ENTRY VcbQueue; int ShutdownStarted; } FatData;
static LIST_ENTRY worker_entry;
static Packet worker_packet = {&volume};
static int locked, releases, purges, dismounts, vpb_refs, global_locks;
static int worker_retries, dirty_data;
static NTSTATUS lock_status, flush_exception;
#define FatVcbAcquiredExclusive(...) (vcb_locks > 0)
#define FatCloseEaFile(...) ((void)0)
#define CcPurgeCacheSection(...) (++purges)
#define FatPurgeReferencedFileObjects(...) (++purges)
#define FatAcquireExclusiveGlobal(...) (++global_locks)
#define FatAcquireSharedGlobal(...) (++global_locks)
#define FatReleaseGlobal(...) (--global_locks)
#define FatPnpAdjustVpbRefCount(c,n) (vpb_refs += (n))
#define FatLockVolumeInternal(...) (lock_status ? lock_status : (locked=1, STATUS_SUCCESS))
#define FatUnlockVolumeInternal(...) (assert(locked), locked=0, ++releases)
#define KeInitializeEvent(...) ((void)0)
#define KeWaitForSingleObject(...) ((void)0)
#define IoSetCompletionRoutine(...) ((void)0)
#define IoCallDriver(d,i) (++lower_calls, (i)->IoStatus.Status=completion_status, lower_status)
#define FatCheckForDismount(...) (++dismounts, locked=0, TRUE)
#define _In_
#define VcbGood 0
#define VCB_STATE_FLAG_SHUTDOWN 16
#define CONTAINING_RECORD(...) (&volume)
#define RtlZeroMemory(p,s) memset((p), 0, (s))
#define FatRetryCleanVolume(...) (++worker_retries)
#define CcIsThereDirtyData(...) (dirty_data)
#define FatUnpinRepinnedBcbs(...) ((void)0)
#define NOTHING ((void)0)
static NTSTATUS flush_device(void)
{
    ++device_calls;
    if (flush_exception)
        host_seh_raise(flush_exception);
    return device_status;
}
#undef FatFlushDevice
#define FatFlushDevice(...) flush_device()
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
static void reset_orderly(void)
{
    reset();
    locked = releases = purges = dismounts = vpb_refs = global_locks = 0;
    worker_retries = dirty_data = 0;
    lock_status = flush_exception = 0;
    FatData.ShutdownStarted = 0;
    worker_entry.Flink = &FatData.VcbQueue;
    FatData.VcbQueue.Flink = &worker_entry;
    volume.VcbCondition = VcbGood;
}
static NTSTATUS run_worker_catching(void)
{
    static volatile NTSTATUS caught;
    caught = 0;
    _SEH2_TRY {
        FatDeferredCleanVolume(&worker_packet);
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        caught = _SEH2_GetExceptionCode();
    } _SEH2_END;
    return caught;
}
static void assert_worker_balanced(int frees)
{
    assert(!vcb_locks);
    assert(!global_locks);
    assert(!top_level_irp);
    assert(pool_frees == frees && last_pool_free == &worker_packet);
}
int main(void)
{
    static volatile NTSTATUS caught;

    reset_orderly();
    flush_exception = MediaError;
    _SEH2_TRY {
        query();
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        caught = _SEH2_GetExceptionCode();
    } _SEH2_END;
    assert(caught == MediaError);
    assert(!global_locks && !vcb_locks && !locked && releases == 1 && !vpb_refs);
    assert(!purges && !dismounts && !lower_calls);

    reset_orderly();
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

    reset_orderly();
    flush_exception = MediaError;
    assert(run_worker_catching() == 0);
    assert(worker_retries == 1 && device_calls == 1);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    assert_worker_balanced(1);
    flush_exception = 0;
    device_status = MediaError;
    device_calls = 0;
    assert(query() == MediaError && !locked && releases == 1);
    assert(device_calls == 1 && !purges && !dismounts && !lower_calls);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    device_status = 0;
    assert(query() == 0 && !locked && releases == 1 && dismounts == 1);
    assert(marks == 1 && ejects == 1 && !(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));

    reset_orderly();
    flush_exception = STATUS_ACCESS_VIOLATION;
    assert(run_worker_catching() == STATUS_ACCESS_VIOLATION);
    assert(device_calls == 1 && !worker_retries && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    assert_worker_balanced(1);
    return 0;
}
