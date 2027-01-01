/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep a dirty block cached after a failed or superseded eviction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cachedisk.h"

static TEST_DISK A, B;

static VOID Update(TEST_DISK *Disk)
{
    Disk->OnWrite = NULL;
    HOST_CHECK(WriteBlock(Disk, 0, 8) == STATUS_SUCCESS);
}

int main(void)
{
    MountDisk(&A);
    MountDisk(&B);
    B.Volatile[0] = 11;
    /* Both places for block 0 hold data the disk does not have yet */
    HOST_CHECK(WriteBlock(&A, 0, 7) == STATUS_SUCCESS && WriteBlock(&A, NTFS_CACHE_SETS, 9) == STATUS_SUCCESS);
    HOST_CHECK(A.Writes == 0 && A.Device.ReferenceCount == 2 && NtfsCacheDirtyCount == 2);

    /* The disk refuses the old block */
    A.WriteStatus = STATUS_DISK_FULL;
    HOST_CHECK(ReadBlock(&B, 0) == 11 && A.Writes == 1);
    HOST_CHECK(IsCached(&A, 0) && !IsCached(&B, 0) && ReadBlock(&A, 0) == 7 && NtfsCacheDirtyCount == 2);

    /* The old block changes while it is written */
    A.WriteStatus = STATUS_SUCCESS;
    A.OnWrite = Update;
    HOST_CHECK(ReadBlock(&B, 0) == 11 && A.Writes == 2 && A.Volatile[0] == 7);
    HOST_CHECK(IsCached(&A, 0) && !IsCached(&B, 0) && ReadBlock(&A, 0) == 8 && NtfsCacheDirtyCount == 2);
    HOST_CHECK(A.Device.ReferenceCount == 2 && B.Device.ReferenceCount == 0);

    HOST_CHECK(ReadBlock(&B, 0) == 11 && A.Writes == 3 && A.Volatile[0] == 8);
    HOST_CHECK(!IsCached(&A, 0) && IsCached(&B, 0) && NtfsCacheDirtyCount == 1);
    HOST_CHECK(A.Device.ReferenceCount == 1 && B.Device.ReferenceCount == 1);
    HOST_CHECK(ReadBlock(&A, NTFS_CACHE_SETS) == 9 && A.Volatile[NTFS_CACHE_SETS] == 0);

    /* The clean one of the two goes next, with no write */
    HOST_CHECK(ReadBlock(&A, 0) == 8 && A.Writes == 3);
    HOST_CHECK(IsCached(&A, NTFS_CACHE_SETS) && IsCached(&A, 0) && !IsCached(&B, 0) && B.Device.ReferenceCount == 0);
    HOST_CHECK(WriteBlock(&A, 0, 10) == STATUS_SUCCESS && NtfsDiskFlushVolumeKm(&A.Device) == STATUS_SUCCESS);
    HOST_CHECK(WriteBlock(&A, 0, 12) == STATUS_SUCCESS && A.Writes == 5);
    HOST_CHECK(ReadBlock(&B, 0) == 11 && A.Writes == 5);
    HOST_CHECK(IsCached(&A, 0) && IsCached(&B, 0) && !IsCached(&A, NTFS_CACHE_SETS));

    /* Nothing starts the lazy writer again after the unload */
    HostExpireTimer(&NtfsCacheLazyTimer);
    HostRunDpc(&NtfsCacheLazyDpc);
    HOST_CHECK(HostRunWorkItems() == 1 && A.Volatile[0] == 12 && NtfsCacheDirtyCount == 0);
    HOST_CHECK(NtfsDiskUnloadKm() == STATUS_SUCCESS);
    HOST_CHECK(WriteBlock(&A, 0, 13) == STATUS_SUCCESS && !HostTimerSet(&NtfsCacheLazyTimer));
    return HOST_CHECK_DONE();
}
