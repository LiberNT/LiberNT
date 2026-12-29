/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Let other volumes make progress when a background write fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"
#include <stdint.h>
#include <string.h>

unsigned int HostChecks, HostCheckFailures;
#define _In_
#define _Out_
#define ASSERT(c) do { if (!(c)) abort(); } while (0)
#define C_ASSERT(c) _Static_assert(c, #c)
#define _In_opt_
#define NTAPI
#define VOID void
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define NT_SUCCESS(s) ((s) >= 0)
#define max(a,b) ((a) > (b) ? (a) : (b))
#define NTFS_METADATA_BLOCK_SIZE 4096
#define NTFS_CACHE_EMPTY UINT64_MAX
#define ExAllocatePoolUninitialized(pool, n, tag) malloc(n)
#define ExFreePoolWithTag(p, tag) free(p)
#define RtlCopyMemory memcpy
#define KeGetCurrentIrql() 0
#define NtfsCacheWriteBackOne(d, b) (abort(), 0)
typedef uint64_t ULONGLONG;
typedef uint32_t ULONG, *PULONG;
typedef unsigned char *PUCHAR;
typedef int BOOLEAN, NTSTATUS;
typedef void *PVOID;
typedef struct { int Error, Attempts, References; ULONG AttemptedBlocks; } Device, *PDEVICE_OBJECT;
typedef Device *NTFS_CACHE_WRITER;
#define NtfsCacheBeginWriteback(d, w) (*(w) = (d))
#define NtfsCacheEndWriteback(w) ASSERT((*(w))->References > 0)
enum { STATUS_SUCCESS = 0, DISPATCH_LEVEL = 2, FALSE = 0 };
static int NtfsCacheReady = 1, Locked, Scheduled;
#define ExAcquireFastMutex(m) (++Locked)
#define ExReleaseFastMutex(m) (--Locked)
#define ObReferenceObject(d) (++(d)->References)
#define ObDereferenceObject(d) (--(d)->References)
#define InterlockedExchange(p, v) ((void)0)
#define KeSetEvent(e, b, w) ((void)0)
static void NtfsCacheScheduleLazyWrite(void) { ++Scheduled; }

static int Overlap;
static NTSTATUS NestedStatus;
static NTSTATUS NtfsCacheFlushSome(ULONG Budget);
static NTSTATUS WriteDisk(Device *Owner, ULONGLONG Offset, ULONG Length, PUCHAR Data)
{
    ASSERT(!Locked && Owner->References >= 2);
    ASSERT(Data && Offset % NTFS_METADATA_BLOCK_SIZE == 0);
    Owner->AttemptedBlocks += Length / NTFS_METADATA_BLOCK_SIZE;
    ++Owner->Attempts;
    if (Overlap)
    {
        Overlap = 0;
        NestedStatus = NtfsCacheFlushSome(1);
    }
    return Owner->Error;
}

#include "lazy_flush.h"

int main(void)
{
    enum { FailedBlocks = 64, HealthyBatch = 8 };
    static Device Failing = { .Error = -1 }, Healthy;
    static unsigned char Data[FailedBlocks + 1][NTFS_CACHE_BLOCK_SIZE];
    for (size_t Block = 0; Block <= FailedBlocks; ++Block)
    {
        Device *Owner = Block == FailedBlocks ? &Healthy : &Failing;
        NtfsCacheSlots[Block * NTFS_CACHE_WAYS] = (NTFS_CACHE_SLOT){Block, Data[Block], Owner, 1, 1};
    }
    NtfsCacheDirtyCount = FailedBlocks + 1;
    HOST_CHECK(NtfsCacheFlushSome(0) == STATUS_SUCCESS);
    HOST_CHECK(!Failing.Attempts && !Healthy.Attempts);
    for (int Batch = 1; Batch <= HealthyBatch; ++Batch)
    {
        NtfsCacheLazyWorker(NULL);
        HOST_CHECK_MSG(Healthy.Attempts == (Batch == HealthyBatch),
                       "batch %d, healthy writes %d", Batch, Healthy.Attempts);
        HOST_CHECK(NtfsCacheDirtyCount == (ULONG)FailedBlocks + (Batch < HealthyBatch));
        HOST_CHECK(Scheduled == Batch);
        if (Batch == 1)
        {
            HOST_CHECK(Failing.AttemptedBlocks == NTFS_CACHE_DIRTY_SLICE);
            HOST_CHECK(Failing.Attempts == NTFS_CACHE_DIRTY_SLICE / NTFS_CACHE_WRITEBACK_RUN);
        }
    }
    Failing.AttemptedBlocks = 0;
    Failing.Error = 0;
    NtfsCacheLazyWorker(NULL);
    HOST_CHECK(Failing.AttemptedBlocks == FailedBlocks && !NtfsCacheSlots[0].Dirty);
    HOST_CHECK(!NtfsCacheDirtyCount && Scheduled == HealthyBatch);
    HOST_CHECK(!Locked && !Failing.References && !Healthy.References);
    Failing.Error = -1;
    Healthy.Attempts = 0;
    NtfsCacheSlots[0] = (NTFS_CACHE_SLOT){0, Data[0], &Healthy, 1, 1};
    NtfsCacheSlots[1] = (NTFS_CACHE_SLOT){0, Data[1], &Failing, 1, 1};
    NtfsCacheDirtyCount = 2;
    Overlap = 1;
    HOST_CHECK(NtfsCacheFlushSome(1) == STATUS_SUCCESS);
    HOST_CHECK(NestedStatus == -1 && NtfsCacheSlots[1].Dirty);
    HOST_CHECK(Healthy.Attempts == 1 && !NtfsCacheSlots[0].Dirty);
    HOST_CHECK(!Failing.References && !Healthy.References && !Locked);
    return HOST_CHECK_DONE();
}
