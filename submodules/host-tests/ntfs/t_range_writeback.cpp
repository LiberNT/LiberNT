/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise NTFS range writeback with a recording disk
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"
#include <stdint.h>
#include <string.h>

unsigned int HostChecks, HostCheckFailures;
#define _In_
#define _Out_
#define _Inout_
#define ASSERT(c) do { if (!(c)) abort(); } while (0)
#define C_ASSERT(c) static_assert(c, #c)
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define NTFS_METADATA_BLOCK_SIZE 4096
#define NTFS_CACHE_EMPTY UINT64_MAX
#define KeGetCurrentIrql() 0
#define KeGetCurrentThread() 1
#define ExAcquireFastMutex(m) do { ASSERT(!(m)->Owner); (m)->Owner = 1; } while (0)
#define ExReleaseFastMutex(m) do { ASSERT((m)->Owner); (m)->Owner = 0; } while (0)
#define ObReferenceObject(d) (++(d)->Refs)
#define ObDereferenceObject(d) (--(d)->Refs)
#define ExAllocatePoolUninitialized(p, n, t) Allocate(n)
#define ExFreePoolWithTag(p, t) free(p)
#define RtlCopyMemory memcpy
#define ReadULongAcquire(p) (*(p))
#define min(a,b) ((a) < (b) ? (a) : (b))
typedef uint64_t ULONGLONG;
typedef uint32_t ULONG, *PULONG;
typedef unsigned char UCHAR, *PUCHAR;
typedef size_t SIZE_T;
typedef int NTSTATUS, BOOLEAN;
struct Device { int Refs; };
typedef Device *PDEVICE_OBJECT;
struct NTFS_CACHE_WRITER { Device *Disk; };
static void NtfsCacheBeginWriteback(Device *Disk, NTFS_CACHE_WRITER *Writer)
{
    Writer->Disk = Disk;
}
static void NtfsCacheEndWriteback(NTFS_CACHE_WRITER *Writer)
{
    ASSERT(Writer->Disk->Refs == 1);
}
enum { STATUS_SUCCESS, DISPATCH_LEVEL = 2, STATUS_INSUFFICIENT_RESOURCES = -1 };
static struct { int Owner; } NtfsCacheMutex;
static int NtfsCacheReady = 1;
static Device A = {1}, B = {1};
static ULONG Calls, Bytes;
static bool FailDisk, FailLarge, Redirty;
static NTSTATUS WriteDisk(Device *, ULONGLONG, ULONG, PUCHAR);
static void *Allocate(SIZE_T Size)
{
    return FailLarge && Size > NTFS_METADATA_BLOCK_SIZE ? NULL : malloc(Size);
}

struct _NTFS_CACHE_SLOT;
static void NtfsCacheSetDirtyLocked(_NTFS_CACHE_SLOT *Slot, BOOLEAN Dirty);

#include "range_writeback.h"

static void NtfsCacheSetDirtyLocked(NTFS_CACHE_SLOT *Slot, BOOLEAN Dirty)
{
    ASSERT(NtfsCacheMutex.Owner);
    ASSERT(Slot->Dirty != Dirty);
    Slot->Dirty = Dirty;
    if (Dirty)
        ++NtfsCacheDirtyCount;
    else
        --NtfsCacheDirtyCount;
}

static NTSTATUS WriteDisk(Device *Disk, ULONGLONG Offset, ULONG Length, PUCHAR Buffer)
{
    ASSERT(!NtfsCacheMutex.Owner && Disk == &A && Disk->Refs == 2);
    ASSERT(Length && !(Length % NTFS_CACHE_BLOCK_SIZE));
    ASSERT(Length <= NTFS_CACHE_WRITEBACK_RUN * NTFS_CACHE_BLOCK_SIZE);
    ++Calls;
    Bytes += Length;
    for (ULONG i = 0; i < Length; i += NTFS_CACHE_BLOCK_SIZE)
    {
        auto Slot = NtfsCacheProbe(Disk, (Offset + i) >> NTFS_CACHE_BLOCK_SHIFT);
        ASSERT(Slot && Slot->Dirty && !memcmp(Slot->Data, Buffer + i, NTFS_CACHE_BLOCK_SIZE));
    }
    if (FailDisk)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Redirty)
    {
        auto Slot = NtfsCacheProbe(Disk, Offset >> NTFS_CACHE_BLOCK_SHIFT);
        ++Slot->Generation;
        ++Slot->Data[0];
        Redirty = false;
    }
    return STATUS_SUCCESS;
}

static void Prepare(ULONG Count)
{
    static UCHAR Data[128][NTFS_CACHE_BLOCK_SIZE];
    ASSERT(Count <= 128);
    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheDirtyCount = 0;
    memset(NtfsCacheSlots, 0, sizeof(NtfsCacheSlots));
    for (ULONG i = 0; i < Count; ++i)
    {
        memset(Data[i], i, sizeof(Data[i]));
        auto Slot = &NtfsCacheSlots[(SIZE_T)i * NTFS_CACHE_WAYS];
        *Slot = {i, Data[i], &A, 1, FALSE};
        NtfsCacheSetDirtyLocked(Slot, TRUE);
    }
    ExReleaseFastMutex(&NtfsCacheMutex);
    Calls = Bytes = 0;
}

int main()
{
    const ULONG Block = NTFS_CACHE_BLOCK_SIZE;
    const ULONG Large = (NTFS_CACHE_SLOTS + 1) * Block;
    Prepare(128);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A, 0, 128 * Block)));
    printf("contiguous calls=%u bytes=%u\n", Calls, Bytes);
    HOST_CHECK(Calls == 8 && Bytes == 128 * Block && !NtfsCacheDirtyCount);

    Prepare(128);
    FailDisk = true;
    HOST_CHECK(!NT_SUCCESS(NtfsCacheFlushRange(&A, 0, Large)));
    printf("failed calls=%u bytes=%u\n", Calls, Bytes);
    HOST_CHECK(Calls == 1 && Bytes == 16 * Block && NtfsCacheDirtyCount == 128);
    FailDisk = false;
    Calls = Bytes = 0;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A, 0, Large)));
    HOST_CHECK(Calls == 8 && Bytes == 128 * Block && !NtfsCacheDirtyCount);

    Prepare(4);
    Redirty = true;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A, Block + 1, Block)));
    HOST_CHECK(Calls == 1 && Bytes == 2 * Block && NtfsCacheDirtyCount == 3);
    HOST_CHECK(NtfsCacheProbe(&A, 1)->Dirty && NtfsCacheProbe(&A, 1)->Data[0] == 2);
    HOST_CHECK(!NtfsCacheProbe(&A, 2)->Dirty && NtfsCacheProbe(&A, 3)->Dirty);

    Prepare(4);
    NtfsCacheProbe(&A, 1)->Owner = &B;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A, 0, 4 * Block)));
    HOST_CHECK(Calls == 2 && Bytes == 3 * Block && NtfsCacheProbe(&B, 1)->Dirty);
    Prepare(4);
    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheSetDirtyLocked(NtfsCacheProbe(&A, 2), FALSE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A, 0, 4 * Block)));
    HOST_CHECK(Calls == 2 && Bytes == 3 * Block && !NtfsCacheDirtyCount);

    Prepare(4);
    FailLarge = true;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A, 0, 4 * Block)));
    HOST_CHECK(Calls == 4 && !NtfsCacheDirtyCount);
    HOST_CHECK(!NtfsCacheMutex.Owner && A.Refs == 1 && B.Refs == 1);
    return HOST_CHECK_DONE();
}
