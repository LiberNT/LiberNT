/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Competing PCI root registrations and translated bridge windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
#define ExAllocatePoolWithTag(pool, size, tag) malloc(size)
#define ExFreePoolWithTag(p, tag) free(p)
#define RtlCopyMemory memcpy
#define ReadPointerAcquire(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define InterlockedCompareExchangePointer(p, val, old) __sync_val_compare_and_swap(p, old, val)
#define ANYSIZE_ARRAY 1
#define SIZE_T size_t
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
#define CHECK(x) do { ++Checks; if (!(x)) { ++Failures; printf("Failed line %d: %s\n", __LINE__, #x); } } while (0)

#include "root_types.h"
#include "../../../sdk/include/libernt/hal/pciwindows.h"
static void CompetingWriter(void);
#include "roots.h"

static HAL_ACPI_PCI_ROOT_INFO Second;
static BOOLEAN Pending;
static ULONG Failures, Checks;

static void
CompetingWriter(void)
{
    if (!Pending)
        return;
    Pending = FALSE;
    PHYSICAL_ADDRESS Address = {0x10ff}, Result;
    ULONG Io = 1;

    CHECK(HalpPciResolveSegment(0x80, TRUE) == 3);
    CHECK(HalpTranslateBusAddress(PCIBus, 0x380, Address, &Io, &Result) && !Io && Result.QuadPart == 0x800010ff);
    HalpConfigurePciRootBridge(&Second);
}

static void
TestSegments(void)
{
    HAL_ACPI_PCI_WINDOW Window = {.Base = 0x1000, .Limit = 0x1fff, .Translation = 0x100000};
    HAL_ACPI_PCI_ROOT_INFO Root = {.Windows = &Window, .WindowCount = 1};
    PHYSICAL_ADDRESS Address = {0x1fff}, Result;
    ULONG Space = 0;

    HalpConfigurePciRootBridge(&Root);
    Root.Segment = MAXUSHORT;
    Window.Translation = 0x200000;
    HalpConfigurePciRootBridge(&Root);
    CHECK(HalTranslateBusAddress(PCIBus, 0, Address, &Space, &Result) && Result.QuadPart == 0x101fff);
    CHECK(HalTranslateBusAddress(PCIBus, 0xffff00, Address, &Space, &Result) && Result.QuadPart == 0x201fff);
    CHECK(HalTranslateBusAddress(PCIBus, 0x100, Address, &Space, &Result) && Result.QuadPart == Address.QuadPart);
    Address.QuadPart = 0x4000;
    CHECK(HalTranslateBusAddress(PCIBus, 0, Address, &Space, &Result) && Result.QuadPart == 0x2000);
    CHECK(HalTranslateBusAddress(PCIBus, 0xffff00, Address, &Space, &Result) && Result.QuadPart == Address.QuadPart);
    CHECK(HalTranslateBusAddress(PCIBus, 0x900, Address, &Space, &Result) && Result.QuadPart == 0x9000);
}

int main(void)
{
    HAL_ACPI_PCI_ROOT_INFO Info = {.Segment = 3, .BusRangePresent = TRUE, .BusStart = 0x80, .BusEnd = 0x8f,
                                   .ConfigSpaceBase = 0x100000000, .ConfigSpaceBasePresent = TRUE};
    PHYSICAL_ADDRESS BusAddress = {0x10ff}, Physical;
    HAL_ACPI_PCI_WINDOW Windows[40] = {0};
    ULONG Min, Max, Io = 1;
    ULONGLONG Base;

    CHECK(!HalpPciQueryRootBusRange(&Min, &Max) && !Min && !Max);
    HalpPciAddBootWindow(0, 0, 0x7f, 0x4000, 0x2000, 0x2000, FALSE);
    HalpPciAddBootWindow(0, 0, 0x7f, 0, MAXULONGLONG, 2, FALSE);
    HalpPciAddBootWindow(9, 0, 0x7f, 0x4000, 0x9000, 0x2000, FALSE);
    HalpPciAddBootWindow(9, 0xc0, 0xcf, 0x4000, 0xb000, 0x2000, FALSE);
    CHECK(HalpPciWindowCount == 3);
    BusAddress.QuadPart = 0x4000;
    Io = 0;
    CHECK(HalpTranslateBusAddress(PCIBus, 0xc1, BusAddress, &Io, &Physical) && Physical.QuadPart == 0xb000);
    CHECK(HalpTranslateBusAddress(PCIBus, 1, BusAddress, &Io, &Physical) && Physical.QuadPart == 0x2000);
    CHECK(HalpTranslateBusAddress(PCIBus, 0x9c1, BusAddress, &Io, &Physical) && Physical.QuadPart == 0xb000);
    CHECK(HalpTranslateBusAddress(PCIBus, 0x8c1, BusAddress, &Io, &Physical) && Physical.QuadPart == 0x4000);
    BusAddress.QuadPart = 0x10ff;
    Io = 1;

    Info.Windows = Windows;
    Info.WindowCount = RTL_NUMBER_OF(Windows);
    for (ULONG I = 0; I < Info.WindowCount; ++I)
    {
        Windows[I].Io = !(I & 1);
        Windows[I].Base = 0x1000 + I * 0x200;
        Windows[I].Limit = Windows[I].Base + 0xff;
        Windows[I].Translation = 0x80000000ULL + ((ULONGLONG)I << 32);
    }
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
    CHECK(HalpTranslateBusAddress(PCIBus, 0x388, BusAddress, &Io, &Physical));
    CHECK(!Io && Physical.QuadPart == 0x800010ff);
    Io = 1;
    CHECK(HalpTranslateBusAddress(PCIBus, 0x88, BusAddress, &Io, &Physical));
    CHECK(!Io && Physical.QuadPart == 0x800010ff);
    Io = 1;
    BusAddress.QuadPart++;
    CHECK(!HalpTranslateBusAddress(PCIBus, 0x388, BusAddress, &Io, &Physical));
    CHECK(Io && Physical.QuadPart == BusAddress.QuadPart);
    CHECK(HalpPciFindRoot(3, 0x80, NULL, &Base) && Base == Info.ConfigSpaceBase);
    CHECK(!HalpPciFindRoot(MAXUSHORT, 0x80, NULL, &Base));
    Info.ConfigSpaceBase = 0x200000000;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpPciRootCount == 2 && HalpPciWindowCount == 3);
    memset(Windows, 0, sizeof(Windows));
    for (ULONG I = 0; I < Info.WindowCount; ++I)
    {
        Io = !(I & 1);
        BusAddress.QuadPart = 0x10ff + I * 0x200;
        CHECK(HalpTranslateBusAddress(PCIBus, 0x4a2, BusAddress, &Io, &Physical));
        CHECK(!Io && (ULONGLONG)Physical.QuadPart == 0x800010ffULL + ((ULONGLONG)I << 32) + I * 0x200ULL);
        Io = !(I & 1);
        CHECK(HalpTranslateBusAddress(PCIBus, 0xa2, BusAddress, &Io, &Physical));
        CHECK(!Io && (ULONGLONG)Physical.QuadPart == 0x800010ffULL + ((ULONGLONG)I << 32) + I * 0x200ULL);
    }
    Info.Windows = NULL;
    Info.WindowCount = 0;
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
    TestSegments();
    for (ULONG i = 0; i < HALP_MAX_PCI_ROOTS; ++i)
    {
        Info.Segment = i;
        HalpConfigurePciRootBridge(&Info);
    }
    CHECK(HalpPciRootCount == HALP_MAX_PCI_ROOTS && !HalpPciRootLock);
    CHECK(!HalpPciFindRoot(HALP_MAX_PCI_ROOTS - 1, 1, NULL, &Base));
    CHECK(HalpPciFindRoot(0, 1, NULL, &Base));
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
