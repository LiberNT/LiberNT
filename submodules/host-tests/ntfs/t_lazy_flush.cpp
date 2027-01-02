/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Let other volumes make progress when a background write fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cachedisk.h"

#define FAILED_BLOCKS 64
#define HEALTHY_BATCH 8

static TEST_DISK Failing, Healthy;
static NTSTATUS NestedStatus;

static VOID RunLazyWriter(VOID)
{
    HOST_CHECK(HostTimerSet(&NtfsCacheLazyTimer) && KeReadStateEvent(&NtfsCacheLazyIdle));
    HostExpireTimer(&NtfsCacheLazyTimer);
    HostRunDpc(&NtfsCacheLazyDpc);
    HOST_CHECK(!KeReadStateEvent(&NtfsCacheLazyIdle));
    HOST_CHECK(HostRunWorkItems() == 1 && KeReadStateEvent(&NtfsCacheLazyIdle));
}

/* The disk of one volume is a file on another one */
static VOID FlushOther(TEST_DISK *Disk)
{
    Disk->OnWrite = NULL;
    NestedStatus = NtfsCacheFlushSome(1);
}

int main(void)
{
    ULONG Block, Batch;

    MountDisk(&Failing);
    MountDisk(&Healthy);
    for (Block = 0; Block < FAILED_BLOCKS; Block++)
        HOST_CHECK(WriteBlock(&Failing, Block, 5) == STATUS_SUCCESS);
    HOST_CHECK(WriteBlock(&Healthy, Block, 6) == STATUS_SUCCESS && NtfsCacheDirtyCount == FAILED_BLOCKS + 1);
    HOST_CHECK(NtfsCacheFlushSome(0) == STATUS_SUCCESS && !Failing.Writes && !Healthy.Writes);

    /* A disk that refuses its writes cannot keep the others waiting forever */
    Failing.WriteStatus = STATUS_DISK_FULL;
    for (Batch = 1; Batch <= HEALTHY_BATCH; Batch++)
    {
        RunLazyWriter();
        HOST_CHECK_MSG(Healthy.Writes == (Batch == HEALTHY_BATCH), "batch %u, healthy writes %u", Batch,
                       Healthy.Writes);
        HOST_CHECK(NtfsCacheDirtyCount == (ULONG)FAILED_BLOCKS + (Batch < HEALTHY_BATCH));
        if (Batch == 1)
        {
            HOST_CHECK(Failing.BlocksWritten == NTFS_CACHE_DIRTY_SLICE);
            HOST_CHECK(Failing.Writes == NTFS_CACHE_DIRTY_SLICE / NTFS_CACHE_WRITEBACK_RUN);
        }
    }
    HOST_CHECK(Healthy.Volatile[FAILED_BLOCKS] == 6 && Failing.Volatile[0] == 0);

    Failing.BlocksWritten = 0;
    Failing.WriteStatus = STATUS_SUCCESS;
    RunLazyWriter();
    HOST_CHECK(Failing.BlocksWritten == FAILED_BLOCKS && NtfsCacheDirtyCount == 0);
    for (Block = 0; Block < FAILED_BLOCKS; Block++)
        HOST_CHECK(Failing.Volatile[Block] == 5);
    HOST_CHECK(!HostTimerSet(&NtfsCacheLazyTimer));
    NtfsDiskReleaseKm(&Failing.Device);
    NtfsDiskReleaseKm(&Healthy.Device);
    HOST_CHECK(!Failing.Device.ReferenceCount && !Healthy.Device.ReferenceCount);

    Healthy.Writes = 0;
    HOST_CHECK(WriteBlock(&Healthy, 0, 7) == STATUS_SUCCESS && WriteBlock(&Failing, 0, 8) == STATUS_SUCCESS);
    Failing.WriteStatus = STATUS_DISK_FULL;
    Healthy.OnWrite = FlushOther;
    HOST_CHECK(NtfsCacheFlushSome(1) == STATUS_SUCCESS && NestedStatus == STATUS_DISK_FULL);
    HOST_CHECK(Healthy.Writes == 1 && Healthy.Volatile[0] == 7 && NtfsCacheDirtyCount == 1);
    HOST_CHECK(ReadBlock(&Failing, 0) == 8 && Failing.Volatile[0] == 5);

    Failing.Writes = 0;
    HOST_CHECK(NtfsCacheFlushSome(2) == STATUS_DISK_FULL);
    HOST_CHECK(Failing.Writes == 1 && NtfsCacheDirtyCount == 1 && NtfsCacheProbe(&Failing.Device, 0)->Dirty);
    Failing.WriteStatus = STATUS_SUCCESS;
    HOST_CHECK(NtfsCacheFlushSome(2) == STATUS_SUCCESS);
    HOST_CHECK(Failing.Writes == 2 && !NtfsCacheDirtyCount && Failing.Device.ReferenceCount == 1);
    HOST_CHECK(WriteBlock(&Failing, 0, 10) == STATUS_SUCCESS);

    /* Unloading waits for the lazy writer, stops it and writes what is left */
    HOST_CHECK(NtfsDiskUnloadKm() == STATUS_SUCCESS && Failing.Volatile[0] == 10 && NtfsCacheDirtyCount == 0);
    HOST_CHECK(!HostTimerSet(&NtfsCacheLazyTimer));
    HOST_CHECK(WriteBlock(&Failing, 0, 9) == STATUS_SUCCESS && !HostTimerSet(&NtfsCacheLazyTimer));
    return HOST_CHECK_DONE();
}
