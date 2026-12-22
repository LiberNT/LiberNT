/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count work done finding dirty NTFS cache slots on two volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"
#include <stdint.h>
#include <string.h>

unsigned int HostChecks, HostCheckFailures;
#define _In_
#define _Inout_
#define _In_opt_
#define VOID void
#define ASSERT(c) do { if (!(c)) abort(); } while (0)
#define C_ASSERT(c) static_assert(c, #c)
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define NTFS_METADATA_BLOCK_SIZE 4096
#define NTFS_CACHE_EMPTY UINT64_MAX
#define KeGetCurrentThread() 1
#define ExAcquireFastMutex(m) do { ASSERT(!(m)->Owner); ++Locks; (m)->Owner = 1; } while (0)
#define ExReleaseFastMutex(m) do { ASSERT((m)->Owner); (m)->Owner = 0; } while (0)
#define ObReferenceObject(d) (++References, ++(d)->Refs)
#define ObDereferenceObject(d) (--(d)->Refs)
#define ObDereferenceObjectDeferDelete ObDereferenceObject
#define WriteULongRelease(p, n) (*(p) = (n))
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define max(a,b) ((a) > (b) ? (a) : (b))
typedef uint64_t ULONGLONG;
typedef uint32_t ULONG;
typedef unsigned char *PUCHAR;
typedef int NTSTATUS, BOOLEAN;
struct Device { unsigned Refs, Writes; };
typedef Device *PDEVICE_OBJECT;
static struct { int Owner; } NtfsCacheMutex;
static unsigned Locks, References;
static bool Fail;
static int NtfsCacheReady = 1;
static NTSTATUS NtfsCacheWriteBackRun(Device *, ULONGLONG, ULONG *);

#include "dirty_index.h"

static NTSTATUS NtfsCacheWriteBackRun(Device *Disk, ULONGLONG Block, ULONG *Written)
{
    ASSERT(!NtfsCacheMutex.Owner);
    ASSERT(Disk->Refs == NTFS_CACHE_SETS + 1);
    ++Disk->Writes;
    *Written = 1;
    if (Fail)
        return -1;
    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(NtfsCacheProbe(Disk, Block), FALSE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    return STATUS_SUCCESS;
}

int main()
{
    Device A = {NTFS_CACHE_SETS, 0}, B = {NTFS_CACHE_SETS, 0};
    NtfsCacheDiscardAll();
    for (ULONG i = 0; i < NTFS_CACHE_SETS; ++i)
    {
        NtfsCacheSlots[2 * i] = {i, NULL, &A, 1, FALSE};
        NtfsCacheSlots[2 * i + 1] = {i, NULL, &B, 1, FALSE};
    }

    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushAll(&A)));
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
    HOST_CHECK(Locks == 2 && References == 1);
    HOST_CHECK(!A.Writes && B.Writes == 1 && !NtfsCacheDirtyCount);

    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[31], TRUE);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[32], TRUE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    Fail = true;
    HOST_CHECK(!NT_SUCCESS(NtfsCacheFlushAll(&A)));
    HOST_CHECK(A.Writes == 1 && B.Writes == 1 && NtfsCacheDirtyCount == 2);
    Fail = false;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushAll(&A)));
    HOST_CHECK(A.Writes == 2 && B.Writes == 1 && NtfsCacheDirtyCount == 1);
    HOST_CHECK(NtfsCacheSlots[31].Dirty && !NtfsCacheSlots[32].Dirty);

    NtfsCacheInvalidateRange(&B, 15 * NTFS_CACHE_BLOCK_SIZE, NTFS_CACHE_BLOCK_SIZE);
    HOST_CHECK(!NtfsCacheDirtyCount && !NtfsCacheSlots[31].Owner);
    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(&NtfsCacheSlots[64], TRUE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushAll(NULL)));
    HOST_CHECK(A.Writes == 3 && B.Writes == 1 && !NtfsCacheDirtyCount);
    HOST_CHECK(A.Refs == NTFS_CACHE_SETS && B.Refs == NTFS_CACHE_SETS - 1);
    HOST_CHECK(!NtfsCacheMutex.Owner);
    return HOST_CHECK_DONE();
}
