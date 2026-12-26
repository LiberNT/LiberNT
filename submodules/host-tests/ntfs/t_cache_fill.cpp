/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reject stale metadata blocks read across a direct write
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
#include <stdint.h>
#include <string.h>
#define _In_
#define _Out_
#define _In_opt_
#define _Inout_
#define _In_reads_bytes_(n)
#define _Out_writes_bytes_(n)
#define VOID void
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define ASSERT(c) do { if (!(c)) abort(); } while (0)
#define C_ASSERT(c) static_assert(c, #c)
#define NTFS_METADATA_BLOCK_SIZE 4096
#define NTFS_CACHE_EMPTY UINT64_MAX
static int FailAllocation;
#define ExAllocatePoolUninitialized(pool, n, tag) (FailAllocation ? NULL : malloc(n))
#define ExFreePoolWithTag(p, tag) free(p)
#define RtlCopyMemory memcpy
#define ExAcquireFastMutex(m) (++Locked)
#define ExReleaseFastMutex(m) (--Locked)
#define ObReferenceObject(d) (++(d)->Refs)
#define ObDereferenceObject(d) (--(d)->Refs)
#define ObDereferenceObjectDeferDelete ObDereferenceObject
typedef int NTSTATUS, BOOLEAN;
typedef uint64_t ULONGLONG;
typedef uint32_t ULONG;
typedef unsigned char UCHAR, *PUCHAR;
struct Device { int Refs; };
typedef Device *PDEVICE_OBJECT;
static int Locked, NtfsCacheReady = 1;
enum { STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES = -1, STATUS_INVALID_PARAMETER = -2 };
#include <new>
#define NonPagedPool std::nothrow
#define min(a,b) ((a) < (b) ? (a) : (b))
#define max(a,b) ((a) > (b) ? (a) : (b))
#define ALIGN_UP_BY(v,a) (((v) + (a) - 1) & ~((a) - 1))
#define NTFS_CACHE_DIRTY_LIMIT 1280
#define NTFS_CACHE_DIRTY_SLICE 128
#define NtfsCacheFlushSome(n) abort()
#define NtfsCacheScheduleLazyWrite() ((void)0)
#define NtfsCacheWriteBackOne(d, b) (abort(), 0)
#define NtfsCacheFlushRange(d, o, n) STATUS_SUCCESS
static NTSTATUS ReadDisk(Device *, ULONGLONG, ULONG, PUCHAR);
static NTSTATUS NtfsWriteDiskRangeKm(Device *, ULONG, ULONGLONG, ULONG, PUCHAR);

#include "cache_fill.h"

static UCHAR Disk[NTFS_CACHE_BLOCK_SIZE];
static int ChangeDuringRead, DirectWrites, OtherWrites, FailRead, Nested;
static Device Other;
static NTSTATUS ReadDisk(Device *D, ULONGLONG Offset, ULONG Length, PUCHAR Out)
{
    if (Locked || Offset || Length != sizeof(Disk))
        abort();
    if (FailRead)
        return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(Out, Disk, Length);
    if (Nested)
    {
        UCHAR Value = 6;
        Nested = 0;
        HOST_CHECK(NtfsWriteVolumeContext(D, 512, 0, 1, &Value) == STATUS_SUCCESS);
    }
    if (ChangeDuringRead)
    {
        Disk[0] = (UCHAR)(10 - ChangeDuringRead);
        NtfsCacheUpdateRange(D, 0, 1, Disk);
        --ChangeDuringRead;
    }
    else if (OtherWrites)
    {
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
        NtfsCacheUpdateRange(D, NTFS_CACHE_SETS * NTFS_CACHE_BLOCK_SIZE, 1, Disk);
        NtfsCacheDiscardOwner(&Other);
        --OtherWrites;
    }
    return STATUS_SUCCESS;
}
static NTSTATUS NtfsWriteDiskRangeKm(Device *D, ULONG Sector, ULONGLONG Offset, ULONG Length, PUCHAR Data)
{
    if (Locked || Offset != 1 || Length != 1)
        abort();
    ++DirectWrites;
    Disk[1] = Data[0];
    NtfsCacheUpdateRange(D, Offset, Length, Data);
    return STATUS_SUCCESS;
}

int main()
{
    static Device D;
    static UCHAR Data[NTFS_CACHE_BLOCK_SIZE];
    UCHAR Bytes[2] = {0}, Write = 5;
    for (int Writing = 0; Writing <= 1; ++Writing)
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        NtfsCacheSlots[1].Tag = NTFS_CACHE_EMPTY;
        D.Refs = NtfsCacheDirtyCount = 0;
        Disk[0] = 1;
        Disk[1] = 2;
        ChangeDuringRead = Writing ? 2 : 1;
        NTSTATUS Status = Writing ? NtfsWriteVolumeContext(&D, 512, 1, 1, &Write)
                                  : NtfsReadVolumeContext(&D, 512, 0, 1, Bytes);
        HOST_CHECK(Status == STATUS_SUCCESS && !ChangeDuringRead && !Locked);
        HOST_CHECK(!DirectWrites && NtfsCacheDirtyCount == (ULONG)Writing);
        HOST_CHECK(Writing || (!NtfsCacheProbe(&D, 0) && !D.Refs));
        HOST_CHECK(NtfsReadVolumeContext(&D, 512, 0, 2, Bytes) == STATUS_SUCCESS);
        HOST_CHECK(Bytes[0] == 9 && Bytes[1] == (Writing ? 5 : 2));
        HOST_CHECK(NtfsCacheProbe(&D, 0) == &NtfsCacheSlots[0] && D.Refs == 1);
        HOST_CHECK(!Locked && NtfsCacheSlots[0].Dirty == Writing && NtfsCacheDirtyCount == (ULONG)Writing);
    }
    NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
    D.Refs = NtfsCacheDirtyCount = 0;
    OtherWrites = 4;
    Disk[0] = 9;
    DirectWrites = 0;
    HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
    HOST_CHECK(OtherWrites == 3 && !Locked && !DirectWrites);
    HOST_CHECK(Data[0] == 9 && Data[1] == Write && NtfsCacheDirtyCount == 1);
    OtherWrites = 0;
    for (int Attempt = 0; Attempt < 3; ++Attempt)
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        D.Refs = NtfsCacheDirtyCount = DirectWrites = 0;
        FailAllocation = Attempt == 0;
        FailRead = Attempt == 1;
        Nested = Attempt == 2;
        HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
        HOST_CHECK(!Locked && DirectWrites == (Attempt != 2));
        HOST_CHECK(NtfsCacheDirtyCount == (ULONG)(Attempt == 2) && D.Refs == (Attempt == 2));
        HOST_CHECK(Attempt == 2 ? Data[0] == 6 && Data[1] == Write : Disk[1] == Write);
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
    }
    return HOST_CHECK_DONE();
}
