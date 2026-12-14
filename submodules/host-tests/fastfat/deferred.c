/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that deferred clean retries failed or outstanding writes
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "fixture.h"
#include <string.h>

typedef Flags IRP_CONTEXT;
typedef struct entry { struct entry *Flink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { PVCB Vcb; } Packet, *PCLEAN_AND_DIRTY_VOLUME_PACKET;
static struct { LIST_ENTRY VcbQueue; int ShutdownStarted; } FatData;
static LIST_ENTRY entry;
static Packet work = {&volume};
static int retries, dirty_data, global_locks;
static int cleanup_events, release_global_order, unpin_order, top_reset_order, pool_free_order;
#define _In_
#define VcbGood 0
#define VCB_STATE_FLAG_SHUTDOWN 16
#define CONTAINING_RECORD(...) (&volume)
#define RtlZeroMemory(p,s) memset((p), 0, (s))
#define FatAcquireSharedGlobal(...) (++global_locks)
#define FatReleaseGlobal(...) (--global_locks, release_global_order = ++cleanup_events)
#define FatRetryCleanVolume(...) (++retries)
#define CcIsThereDirtyData(...) (dirty_data)
#define NOTHING ((void)0)
static NTSTATUS flush_exception, unpin_exception;
static int shutdown_during_flush;
static NTSTATUS flush(void)
{
    device_calls++;
    if (shutdown_during_flush)
        FatData.ShutdownStarted = 1;
    if (flush_exception)
        host_seh_raise(flush_exception);
    return device_status;
}
static void unpin(void)
{
    unpin_order = ++cleanup_events;
    if (unpin_exception)
        host_seh_raise(unpin_exception);
}
static void set_top_level(PIRP irp)
{
    top_level_irp = irp;
    if (!irp)
        top_reset_order = ++cleanup_events;
}
static void free_pool(PVOID p)
{
    ++pool_frees;
    last_pool_free = p;
    pool_free_order = ++cleanup_events;
}
#undef FatFlushDevice
#define FatFlushDevice(...) flush()
#undef IoSetTopLevelIrp
#define IoSetTopLevelIrp(irp) set_top_level((PIRP)(irp))
#define FatUnpinRepinnedBcbs(...) unpin()
#undef ExFreePool
#define ExFreePool(p) free_pool(p)
#include "driver.inc"

static void reset_deferred(void)
{
    reset();
    retries = dirty_data = global_locks = 0;
    cleanup_events = release_global_order = unpin_order = top_reset_order = pool_free_order = 0;
    flush_exception = unpin_exception = 0;
    shutdown_during_flush = 0;
    FatData.ShutdownStarted = 0;
    entry.Flink = &FatData.VcbQueue;
    FatData.VcbQueue.Flink = &entry;
    volume.VcbCondition = VcbGood;
}

static void assert_balanced(void)
{
    assert(!vcb_locks);
    assert(!global_locks);
    assert(!top_level_irp);
    assert(pool_frees == 1 && last_pool_free == &work);
    assert(release_global_order == 1 && unpin_order == 2);
    assert(top_reset_order == 3 && pool_free_order == 4);
}

static NTSTATUS run_worker_catching(void)
{
    static volatile NTSTATUS caught;
    caught = 0;
    _SEH2_TRY {
        FatDeferredCleanVolume(&work);
    } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) {
        caught = _SEH2_GetExceptionCode();
    } _SEH2_END;
    return caught;
}

int main(void)
{
    reset_deferred();
    dirty_data = 1;
    assert(run_worker_catching() == 0);
    assert(retries == 1 && !device_calls && !marks && !ejects);
    assert_balanced();

    reset_deferred();
    device_status = MediaError;
    assert(run_worker_catching() == 0);
    assert(retries == 1 && device_calls == 1 && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    assert_balanced();

    reset_deferred();
    assert(run_worker_catching() == 0);
    assert(!retries && device_calls == 1 && marks == 1 && ejects == 1);
    assert(!(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    assert_balanced();

    reset_deferred();
    FatData.ShutdownStarted = 1;
    assert(run_worker_catching() == 0);
    assert(!retries && !device_calls && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    assert_balanced();

    reset_deferred();
    shutdown_during_flush = 1;
    device_status = MediaError;
    assert(run_worker_catching() == 0);
    assert(device_calls == 1 && !retries && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    assert_balanced();

    reset_deferred();
    shutdown_during_flush = 1;
    assert(run_worker_catching() == 0);
    assert(device_calls == 1 && marks == 1 && ejects == 1);
    assert(!(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    assert(!retries);
    assert_balanced();

    reset_deferred();
    volume.VcbState |= VCB_STATE_FLAG_SHUTDOWN;
    assert(run_worker_catching() == 0);
    assert(!retries && !device_calls && !marks && !ejects);
    assert_balanced();

    reset_deferred();
    FatData.VcbQueue.Flink = &FatData.VcbQueue;
    assert(run_worker_catching() == 0);
    assert(!retries && !device_calls && !marks && !ejects);
    assert_balanced();

    reset_deferred();
    flush_exception = MediaError;
    assert(run_worker_catching() == 0);
    assert(retries == 1 && device_calls == 1 && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    assert_balanced();

    reset_deferred();
    flush_exception = STATUS_ACCESS_VIOLATION;
    assert(run_worker_catching() == STATUS_ACCESS_VIOLATION);
    assert(device_calls == 1 && !retries && !marks && !ejects);
    assert_balanced();

    reset_deferred();
    unpin_exception = MediaError;
    assert(run_worker_catching() == 0);
    assert(!retries && device_calls == 1 && marks == 1 && ejects == 1);
    assert(!(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    assert_balanced();

    reset_deferred();
    unpin_exception = STATUS_ACCESS_VIOLATION;
    assert(run_worker_catching() == STATUS_ACCESS_VIOLATION);
    assert(device_calls == 1 && !retries && marks == 1 && ejects == 1);
    assert(!(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    assert_balanced();

    return 0;
}
