/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Let other volumes make progress when a background write fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
#define _In_
#define ASSERT(c) do { if (!(c)) abort(); } while (0)
#define _In_opt_
#define NTAPI
#define VOID void
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define NT_SUCCESS(s) ((s) >= 0)
#define max(a,b) ((a) > (b) ? (a) : (b))
typedef unsigned long long ULONGLONG;
typedef unsigned long ULONG;
typedef int BOOLEAN, NTSTATUS;
typedef void *PVOID;
typedef struct { int Error, Attempts, References; } Device, *PDEVICE_OBJECT;
typedef struct { ULONGLONG Tag; BOOLEAN Dirty; Device *Owner; } NTFS_CACHE_SLOT;
enum { NTFS_CACHE_SLOTS = 4, NTFS_CACHE_DIRTY_SLICE = 1, NTFS_CACHE_LAZY_DIVISOR = 8,
       STATUS_SUCCESS = 0, NTFS_CACHE_EMPTY = -1, IO_NO_INCREMENT = 0, FALSE = 0 };
static NTFS_CACHE_SLOT NtfsCacheSlots[NTFS_CACHE_SLOTS];
static ULONG NtfsCacheDirtyCount;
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
static NTSTATUS NtfsCacheWriteBackRun(Device *Owner, ULONGLONG Block, ULONG *Written)
{
    if (Locked || Owner->References < 1 || Block >= NTFS_CACHE_SLOTS)
        abort();
    ++Owner->Attempts;
    if (Overlap)
    {
        Overlap = 0;
        NestedStatus = NtfsCacheFlushSome(1);
    }
    *Written = 1;
    if (!Owner->Error)
    {
        NtfsCacheSlots[Block].Dirty = 0;
        --NtfsCacheDirtyCount;
    }
    return Owner->Error;
}

#include "lazy_flush.h"

int main(void)
{
    static Device Failing = {-1}, Healthy = {0};
    NtfsCacheSlots[0] = (NTFS_CACHE_SLOT){0, 1, &Failing};
    NtfsCacheSlots[3] = (NTFS_CACHE_SLOT){3, 1, &Healthy};
    NtfsCacheDirtyCount = 2;
    HOST_CHECK(NtfsCacheFlushSome(0) == STATUS_SUCCESS);
    HOST_CHECK(!Failing.Attempts && !Healthy.Attempts);
    NtfsCacheLazyWorker(NULL);
    HOST_CHECK(Failing.Attempts == 1 && !Healthy.Attempts && Scheduled == 1);
    NtfsCacheLazyWorker(NULL);
    HOST_CHECK(Healthy.Attempts == 1 && !NtfsCacheSlots[3].Dirty);
    HOST_CHECK(NtfsCacheSlots[0].Dirty && NtfsCacheDirtyCount == 1 && Scheduled == 2);
    Failing.Error = 0;
    NtfsCacheLazyWorker(NULL);
    HOST_CHECK(Failing.Attempts == 2 && !NtfsCacheSlots[0].Dirty);
    HOST_CHECK(!NtfsCacheDirtyCount && Scheduled == 2);
    HOST_CHECK(!Locked && !Failing.References && !Healthy.References);
    Failing.Error = -1;
    Healthy.Attempts = 0;
    NtfsCacheSlots[0].Dirty = NtfsCacheSlots[3].Dirty = 1;
    NtfsCacheDirtyCount = 2;
    Overlap = 1;
    HOST_CHECK(NtfsCacheFlushSome(1) == STATUS_SUCCESS);
    HOST_CHECK(NestedStatus == -1 && NtfsCacheSlots[0].Dirty);
    HOST_CHECK(Healthy.Attempts == 1 && !NtfsCacheSlots[3].Dirty);
    HOST_CHECK(!Failing.References && !Healthy.References && !Locked);
    return HOST_CHECK_DONE();
}
