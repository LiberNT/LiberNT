/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count work done finding dirty NTFS cache slots on two volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cachedisk.h"

static TEST_DISK A, B;
static ULONG Locks;

extern "C" VOID NTAPI ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    KIRQL OldIrql = KfRaiseIrql(APC_LEVEL);
    ExAcquireFastMutexUnsafe(Mutex);
    Mutex->OldIrql = OldIrql;
    if (Mutex == &NtfsCacheMutex)
        ++Locks;
}

int main()
{
    MountDisk(&A);
    MountDisk(&B);
    for (size_t i = 0; i < NTFS_CACHE_SETS; ++i)
    {
        HOST_CHECK(ReadBlock(&A, i) == 0);
        HOST_CHECK(ReadBlock(&B, i) == 0);
    }

    Locks = References = 0;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushAll(&A.Device)));
    printf("clean locks=%u references=%u\n", Locks, References);
    HOST_CHECK(Locks == 1 && !References && !A.Writes && !B.Writes);

    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[NTFS_CACHE_SLOTS - 1], TRUE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    Locks = References = 0;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushSome(0)));
    HOST_CHECK(!Locks && !References && NtfsCacheDirtyCount == 1);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushSome(1)));
    printf("one dirty slot locks=%u references=%u\n", Locks, References);
    HOST_CHECK(Locks == 5 && References == 2);
    HOST_CHECK(!A.Writes && B.Writes == 1 && !NtfsCacheDirtyCount);

    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[31], TRUE);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[32], TRUE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    A.WriteStatus = STATUS_DISK_FULL;
    HOST_CHECK(!NT_SUCCESS(NtfsCacheFlushAll(&A.Device)));
    HOST_CHECK(A.Writes == 1 && B.Writes == 1 && NtfsCacheDirtyCount == 2);
    A.WriteStatus = STATUS_SUCCESS;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushAll(&A.Device)));
    HOST_CHECK(A.Writes == 2 && B.Writes == 1 && NtfsCacheDirtyCount == 1);
    HOST_CHECK(NtfsCacheSlots[31].Dirty && !NtfsCacheSlots[32].Dirty);

    NtfsCacheInvalidateRange(&B.Device, 15 * NTFS_CACHE_BLOCK_SIZE, NTFS_CACHE_BLOCK_SIZE);
    HOST_CHECK(!NtfsCacheDirtyCount && !NtfsCacheSlots[31].Owner);
    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[64], TRUE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushAll(NULL)));
    HOST_CHECK(A.Writes == 3 && B.Writes == 1 && !NtfsCacheDirtyCount);
    HOST_CHECK(A.Device.ReferenceCount == NTFS_CACHE_SETS && B.Device.ReferenceCount == NTFS_CACHE_SETS - 1);
    HOST_CHECK(!NtfsCacheMutex.Owner);

    unsigned Wrong = 0;
    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[NTFS_CACHE_SLOTS - 1], TRUE);
    for (ULONG i = 32; i < NTFS_CACHE_SLOTS - 1; ++i)
    {
        NtfsCacheSetDirtyLocked(&NtfsCacheSlots[i], TRUE);
        Wrong += NtfsCacheNextDirtyLocked(0) != i || NtfsCacheNextDirtyLocked(i) != i;
        Wrong += NtfsCacheNextDirtyLocked(i + 1) != NTFS_CACHE_SLOTS - 1;
        NtfsCacheSetDirtyLocked(&NtfsCacheSlots[i], FALSE);
    }
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[NTFS_CACHE_SLOTS - 1], FALSE);
    HOST_CHECK(!Wrong && NtfsCacheNextDirtyLocked(0) == NTFS_CACHE_SLOTS);
    ExReleaseFastMutex(&NtfsCacheMutex);
    NtfsDiskReleaseKm(&A.Device);
    NtfsDiskReleaseKm(&B.Device);
    HOST_CHECK(!A.Device.ReferenceCount && !B.Device.ReferenceCount);
    return HOST_CHECK_DONE();
}
