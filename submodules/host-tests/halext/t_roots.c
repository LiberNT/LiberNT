/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Competing PCI root registrations and translated bridge windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef void VOID;
typedef uint8_t UCHAR, BOOLEAN, KIRQL;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG, KSPIN_LOCK, INTERFACE_TYPE;
typedef int32_t LONG;
typedef uint64_t ULONG64, ULONGLONG, *PULONGLONG;
typedef int64_t LONG64, LONGLONG;
typedef struct { LONGLONG QuadPart; } PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_
#define _Out_
#define _Out_opt_
#define MAXUSHORT UINT16_MAX
#define MAXULONGLONG UINT64_MAX
#define MAXULONG UINT32_MAX
#define PCIBus 5
#define HalpAcpiMcfgAllocations NULL
#define HalpAcpiMcfgAllocationCount 0
#define ASSERT assert
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define DPRINT1(...) ((void)0)
#define ReadAcquire(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define WriteRelease(p, v) __atomic_store_n(p, v, __ATOMIC_RELEASE)
#define ReadAcquire64 ReadAcquire
#define WriteRelease64 WriteRelease
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define C_ASSERT(x) _Static_assert(x, #x)
#define PCI_EXTENDED_CONFIG_LENGTH 4096
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() 0
#define KeAcquireSpinLock(p, old) do { assert(!*(p)); *(p) = 1; *(old) = 0; } while (0)
#define KeReleaseSpinLock(p, old) do { assert(*(p) && !(old)); *(p) = 0; CompetingWriter(); } while (0)
#define CHECK(x) do { if (!(x)) { ++Failures; printf("Failed line %d: %s\n", __LINE__, #x); } } while (0)

#include "root_types.h"
static void CompetingWriter(void);
#include "roots.h"

static HAL_ACPI_PCI_ROOT_INFO Second;
static BOOLEAN Pending;
static ULONG Failures;

static void
CompetingWriter(void)
{
    if (!Pending)
        return;
    Pending = FALSE;
    HalpConfigurePciRootBridge(&Second);
}

int main(void)
{
    HAL_ACPI_PCI_ROOT_INFO Info = {.Segment = 3, .BusStart = 0x80, .BusEnd = 0x8f,
                                   .ConfigSpaceBase = 0x100000000, .ConfigSpaceBasePresent = TRUE};
    PHYSICAL_ADDRESS BusAddress = {0x10ff}, Physical;
    ULONG Min, Max, Io = 1;
    ULONGLONG Base;

    CHECK(!HalpPciQueryRootBusRange(&Min, &Max) && !Min && !Max);
    HalpPciAddBootWindow(0, 0x7f, 0x4000, 0x2000, 0x2000, FALSE);
    HalpPciAddBootWindow(0, 0x7f, 0, MAXULONGLONG, 2, FALSE);
    CHECK(HalpPciWindowCount == 1);

    Info.IoWindow.Present = Info.IoWindow.HasTranslation = TRUE;
    Info.IoWindow.Base = 0x1000;
    Info.IoWindow.Limit = 0x10ff;
    Info.IoWindow.Translation = 0x80000000;
    Second = Info;
    Second.Segment = 4;
    Second.BusStart = 0xa0;
    Second.BusEnd = 0xaf;
    Pending = TRUE;
    HalpConfigurePciRootBridge(&Info);
    CHECK(!Pending);
    CHECK(HalpPciQueryRootBusRange(&Min, &Max) && Min == 0x80 && Max == 0xaf);
    CHECK(HalpPciResolveSegment(0x80, TRUE) == 3);
    CHECK(HalpPciResolveSegment(0xaf, TRUE) == 4);
    CHECK(HalpTranslateBusAddress(PCIBus, 0x88, BusAddress, &Io, &Physical));
    CHECK(!Io && Physical.QuadPart == 0x800010ff);
    Io = 1;
    BusAddress.QuadPart++;
    CHECK(!HalpTranslateBusAddress(PCIBus, 0x88, BusAddress, &Io, &Physical));
    CHECK(Io && Physical.QuadPart == BusAddress.QuadPart);
    CHECK(HalpPciFindRoot(3, 0x80, NULL, &Base) && Base == Info.ConfigSpaceBase);
    CHECK(!HalpPciFindRoot(MAXUSHORT, 0x80, NULL, &Base));
    Info.ConfigSpaceBase = 0x200000000;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpPciRootCount == 2 && HalpPciWindowCount == 3);
    CHECK(HalpPciFindRoot(3, 0x8f, NULL, &Base) && Base == Info.ConfigSpaceBase);
    Info.ConfigSpaceBasePresent = FALSE;
    HalpConfigurePciRootBridge(&Info);
    CHECK(!HalpPciFindRoot(3, 0x8f, NULL, &Base));
    CHECK(HalpPciResolveSegment(0x88, FALSE) == 3);
    CHECK(HalpPciQueryRootBusRange(&Min, &Max) && Min == 0xa0 && Max == 0xaf);
    Info.ConfigSpaceBasePresent = TRUE;
    Info.Segment = 0x10007;
    Info.BusStart = Info.BusEnd = 1;
    HalpConfigurePciRootBridge(&Info);
    CHECK(!HalpPciResolveSegment(1, TRUE));
    Info.IoWindow.Present = FALSE;
    for (ULONG i = 0; i < HALP_MAX_PCI_ROOTS; ++i)
    {
        Info.Segment = i;
        HalpConfigurePciRootBridge(&Info);
    }
    CHECK(HalpPciRootCount == HALP_MAX_PCI_ROOTS && !HalpPciRootLock);
    CHECK(!HalpPciFindRoot(HALP_MAX_PCI_ROOTS - 1, 1, NULL, &Base));
    CHECK(HalpPciFindRoot(0, 1, NULL, &Base));
    return Failures != 0;
}
