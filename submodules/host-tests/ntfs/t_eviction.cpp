/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep a dirty block cached after a failed or superseded eviction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
#include <stdint.h>
#include <string.h>
#define _In_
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
#define ExAllocatePoolUninitialized(pool, n, tag) malloc(n)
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
struct NTFS_CACHE_WRITER {};
static NTSTATUS WriteDisk(Device *, ULONGLONG, ULONG, PUCHAR);
static void NtfsCacheBeginWriteback(Device *, NTFS_CACHE_WRITER *) {}
static void NtfsCacheEndWriteback(NTFS_CACHE_WRITER *) {}

#include "eviction.h"

static Device A, B;
static int Writes;
static NTSTATUS WriteDisk(Device *D, ULONGLONG Offset, ULONG Size, PUCHAR Bytes)
{
    if (Locked || D != &A || Offset || Size != NTFS_CACHE_BLOCK_SIZE || *Bytes != (Writes == 2 ? 8 : 7))
        abort();
    ++Writes;
    if (Writes == 1)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Writes == 2)
    {
        *NtfsCacheSlots[0].Data = 8;
        ++NtfsCacheSlots[0].Generation;
    }
    return STATUS_SUCCESS;
}

int main()
{
    static UCHAR First[NTFS_CACHE_BLOCK_SIZE] = {7}, Second[NTFS_CACHE_BLOCK_SIZE] = {9};
    static UCHAR Incoming[NTFS_CACHE_BLOCK_SIZE] = {11};
    NtfsCacheSlots[0] = {0, First, &A, 1, TRUE};
    NtfsCacheSlots[1] = {NTFS_CACHE_SETS, Second, &A, 1, TRUE};
    A.Refs = NtfsCacheDirtyCount = 2;
    for (int Attempt = 1; Attempt <= 2; ++Attempt)
    {
        NtfsCacheInstall(&B, 0, Incoming);
        HOST_CHECK(Writes == Attempt && !Locked && A.Refs == 2 && !B.Refs);
        HOST_CHECK(NtfsCacheProbe(&A, 0) == &NtfsCacheSlots[0] && !NtfsCacheProbe(&B, 0));
        HOST_CHECK(NtfsCacheSlots[0].Dirty && *First == (Attempt == 1 ? 7 : 8) && NtfsCacheDirtyCount == 2);
    }
    NtfsCacheInstall(&B, 0, Incoming);
    HOST_CHECK(Writes == 3 && !Locked && A.Refs == 1 && B.Refs == 1);
    HOST_CHECK(!NtfsCacheProbe(&A, 0) && NtfsCacheProbe(&B, 0) == &NtfsCacheSlots[0]);
    HOST_CHECK(!NtfsCacheSlots[0].Dirty && *First == 11 && NtfsCacheDirtyCount == 1);
    HOST_CHECK(NtfsCacheSlots[1].Dirty && *Second == 9);
    return HOST_CHECK_DONE();
}
