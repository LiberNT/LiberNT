/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pass the full byte range to Cc after large unaligned writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
#include <stdint.h>
#define ASSERT(c) do { if (!(c)) abort(); } while (0)
#define _In_
#define _In_opt_
#define TRUE 1
#define FALSE 0
#define PAGE_SIZE UINT64_C(4096)
#define ROUND_TO_PAGES(n) (((n) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1))
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG;
typedef int64_t LONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { int *SectionObjectPointer; } File, *PFILE_OBJECT;
typedef int *PFileContextBlock;
#define NtfsGetPagingIoResource(f) (f)
#define KeEnterCriticalRegion() (++Region)
#define KeLeaveCriticalRegion() (--Region)
#define ExAcquireResourceExclusiveLite(r, w) (++*(r))
#define ExReleaseResourceLite(r) (--*(r))
static int Region, Paging, Calls;
static uint64_t Start, End;
static BOOLEAN PurgeResult = TRUE;
static BOOLEAN CcPurgeCacheSection(int *Sections, PLARGE_INTEGER Offset, ULONG Length, int Flags)
{
    if (Sections != &Region || Region != 1 || Paging != 1 || Flags)
        abort();
    ++Calls;
    Start = Offset ? Offset->QuadPart : 0;
    End = Offset && Length ? Start + Length : UINT64_MAX;
    if (End != UINT64_MAX)
    {
        End = ROUND_TO_PAGES(End);
        Start &= ~(uint64_t)(PAGE_SIZE - 1);
    }
    return PurgeResult;
}

#include "purge.h"

int main(void)
{
    File F = {0};
    LARGE_INTEGER Offset = { PAGE_SIZE - 1 };
    HOST_CHECK(NtfsPurgeStreamCache(&Paging, &F, &Offset, 1));
    HOST_CHECK(!Calls);
    F.SectionObjectPointer = &Region;
    HOST_CHECK(NtfsPurgeStreamCache(&Paging, &F, &Offset, UINT32_MAX));
    HOST_CHECK(Calls == 1 && !Start && End == (UINT64_C(1) << 32U) + PAGE_SIZE);
    NtfsPurgeStreamCache(&Paging, &F, &Offset, 2);
    HOST_CHECK(Calls == 2 && !Start && End == UINT64_C(2) * PAGE_SIZE);
    NtfsPurgeStreamCache(&Paging, &F, NULL, 0);
    HOST_CHECK(Calls == 3 && !Start && End == UINT64_MAX);
    HOST_CHECK(!Region && !Paging);
    PurgeResult = FALSE;
    HOST_CHECK(!NtfsPurgeStreamCache(&Paging, &F, &Offset, 2));
    HOST_CHECK(Calls == 4 && !Region && !Paging);
    return HOST_CHECK_DONE();
}
