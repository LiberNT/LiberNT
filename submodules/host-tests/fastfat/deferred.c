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
static int retries, dirty_data, global_locks;
#define _In_
#define VcbGood 0
#define VCB_STATE_FLAG_SHUTDOWN 16
#define CONTAINING_RECORD(...) (&volume)
#define IoSetTopLevelIrp(...) ((void)0)
#define RtlZeroMemory(p,s) memset((p), 0, (s))
#define FatAcquireSharedGlobal(...) (++global_locks)
#define FatReleaseGlobal(...) (--global_locks)
#define FatRetryCleanVolume(...) (++retries)
#define CcIsThereDirtyData(...) (dirty_data)
#define FatUnpinRepinnedBcbs(...) ((void)0)
#define ExFreePool(...) ((void)0)
#define NOTHING ((void)0)
static int shutdown_during_flush;
static NTSTATUS flush(void)
{
    device_calls++;
    if (shutdown_during_flush)
        FatData.ShutdownStarted = 1;
    return device_status;
}
#undef FatFlushDevice
#define FatFlushDevice(...) flush()
#include "driver.inc"

int main(void)
{
    Packet work = {&volume};
    LIST_ENTRY entry = {&FatData.VcbQueue};
    reset();
    FatData.VcbQueue.Flink = &entry;
    dirty_data = 1;
    FatDeferredCleanVolume(&work);
    assert(retries == 1 && !device_calls && !marks && !ejects);
    dirty_data = 0;
    device_status = MediaError;
    FatDeferredCleanVolume(&work);
    assert(retries == 2 && device_calls == 1 && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    device_status = 0;
    FatDeferredCleanVolume(&work);
    assert(retries == 2 && device_calls == 2 && marks == 1 && ejects == 1);
    assert(!(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY));
    reset();
    FatData.ShutdownStarted = 1;
    FatDeferredCleanVolume(&work);
    assert(retries == 2 && !device_calls && !marks && !ejects && !vcb_locks);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    FatData.ShutdownStarted = 0;
    shutdown_during_flush = 1;
    device_status = MediaError;
    FatDeferredCleanVolume(&work);
    assert(device_calls == 1 && retries == 2 && !marks && !ejects);
    assert(volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY);
    reset();
    shutdown_during_flush = 0;
    FatData.ShutdownStarted = 0;
    volume.VcbState |= VCB_STATE_FLAG_SHUTDOWN;
    FatDeferredCleanVolume(&work);
    assert(retries == 2 && !device_calls && !marks && !ejects);
    FatData.VcbQueue.Flink = &FatData.VcbQueue;
    FatDeferredCleanVolume(&work);
    assert(!vcb_locks && !global_locks && !marks && !device_calls);
    return 0;
}
