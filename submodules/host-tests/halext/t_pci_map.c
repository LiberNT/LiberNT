/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise the ECAM mapping cache at raised IRQL and force a competing installation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stddef.h>

typedef void *PVOID;
typedef uint8_t *PUCHAR, KIRQL;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef uint32_t ULONG, KSPIN_LOCK;
typedef int32_t LONG;
typedef size_t SIZE_T;
typedef struct { LONGLONG QuadPart; } PHYSICAL_ADDRESS;

#define ASSERT assert
#define _In_
#define MmNonCached 0
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() Irql
#define ReadAcquire(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define WriteRelease(p, v) __atomic_store_n(p, v, __ATOMIC_RELEASE)
#define KeAcquireSpinLock(p, old) do { assert(!*(p)); *(p) = 1; *(old) = Irql; } while (0)
#define KeReleaseSpinLock(p, old) do { assert(*(p) && (old) == Irql); *(p) = 0; } while (0)

static KIRQL Irql;
static PUCHAR MmMapIoSpace(PHYSICAL_ADDRESS Base, SIZE_T Size, ULONG Cache);
static void MmUnmapIoSpace(PVOID Mapping, SIZE_T Size);

#include "pci_map.h"

static uint8_t Winner[HALP_ECAM_BUS_SIZE], Loser[HALP_ECAM_BUS_SIZE];
static ULONG Maps, Unmaps;
static int Compete, Fail;

static PUCHAR
MmMapIoSpace(PHYSICAL_ADDRESS Base, SIZE_T Size, ULONG Cache)
{
    assert(!HalpEcamLock && Irql <= DISPATCH_LEVEL && Cache == MmNonCached);
    assert(Size == HALP_ECAM_BUS_SIZE && !(Base.QuadPart % Size));
    Maps++;
    if (Fail)
        return NULL;
    if (Compete)
    {
        Compete = 0;
        PVOID Installed = HalpMapConfigSpace(Base);
        assert(Installed == Winner);
        return Loser;
    }
    return Winner;
}

static void
MmUnmapIoSpace(PVOID Mapping, SIZE_T Size)
{
    assert(!HalpEcamLock && Size == HALP_ECAM_BUS_SIZE && Mapping == Loser);
    Unmaps++;
}

int main(void)
{
    PHYSICAL_ADDRESS Page = {0x123fff000};
    PVOID Result;

    Irql = DISPATCH_LEVEL + 1;
    Result = HalpMapConfigSpace(Page);
    assert(!Result && !Maps);
    Irql = 0;
    Fail = 1;
    Result = HalpMapConfigSpace(Page);
    assert(!Result && Maps == 1 && !HalpEcamBusCount);
    Fail = 0;
    Compete = 1;
    Result = HalpMapConfigSpace(Page);
    assert(Result == Winner + 0xff000 && Maps == 3 && Unmaps == 1);
    assert(HalpEcamBusCount == 1 && HalpEcamBuses[0].Physical == 0x123f00000);
    Irql = DISPATCH_LEVEL + 1;
    Page.QuadPart -= 4096;
    Result = HalpMapConfigSpace(Page);
    assert(Result == Winner + 0xfe000 && Maps == 3 && Unmaps == 1);
    assert(!HalpEcamLock);
    return 0;
}
