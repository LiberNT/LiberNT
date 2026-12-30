/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A boot setting only keeps a conflicting address when its requirement has one legal placement
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char BOOLEAN, UCHAR;
typedef unsigned short USHORT;
typedef unsigned long ULONG, *PULONG;
typedef unsigned long long ULONGLONG, *PULONGLONG;
typedef long long LONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER;

#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _Inout_
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define CM_RESOURCE_DMA_V3 0x00000001
#define min(a, b) ((a) < (b) ? (a) : (b))
#define ASSERT(e) do { if (!(e)) { Failures++; printf("ASSERT %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

typedef enum {
    CmResourceTypeNull = 0,
    CmResourceTypePort,
    CmResourceTypeInterrupt,
    CmResourceTypeMemory,
    CmResourceTypeDma,
    CmResourceTypeDeviceSpecific,
    CmResourceTypeBusNumber,
    CmResourceTypeMemoryLarge,
    CmResourceTypeDevicePrivate,
    CmResourceTypeConfigData,
    CmResourceTypeConnection
} CM_RESOURCE_TYPE;

typedef struct {
    LARGE_INTEGER MinimumAddress;
    LARGE_INTEGER MaximumAddress;
    ULONG Length;
    ULONG Alignment;
} IO_RESOURCE_PORT, IO_RESOURCE_MEMORY;

typedef struct {
    ULONG MinimumVector;
    ULONG MaximumVector;
} IO_RESOURCE_INTERRUPT;

typedef struct {
    ULONG MinimumChannel;
    ULONG MaximumChannel;
} IO_RESOURCE_DMA;

typedef struct {
    ULONG MinBusNumber;
    ULONG MaxBusNumber;
    ULONG Length;
} IO_RESOURCE_BUS;

typedef struct _IO_RESOURCE_DESCRIPTOR {
    UCHAR Option;
    UCHAR Type;
    UCHAR ShareDisposition;
    UCHAR Spare1;
    USHORT Flags;
    USHORT Spare2;
    union {
        IO_RESOURCE_PORT Port;
        IO_RESOURCE_MEMORY Memory;
        IO_RESOURCE_INTERRUPT Interrupt;
        IO_RESOURCE_DMA Dma;
        IO_RESOURCE_BUS BusNumber;
    } u;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR;

static int Failures;

static ULONGLONG MmGetPhysicalAddressLimit(void)
{
    return 0x1000000000ULL;
}

static ULONGLONG RtlIoDecodeMemIoResource(PIO_RESOURCE_DESCRIPTOR Requirement,
                                          PULONGLONG Alignment,
                                          PULONGLONG Minimum,
                                          PULONGLONG Maximum)
{
    (void)Requirement;
    (void)Alignment;
    (void)Minimum;
    (void)Maximum;
    return 0;
}

#include "pnp_boot_placement.h"

#define CHECK(e) do { if (!(e)) { Failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

static IO_RESOURCE_DESCRIPTOR Memory(ULONGLONG Min, ULONGLONG Max, ULONG Length, ULONG Alignment)
{
    IO_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypeMemory;
    Descriptor.u.Memory.MinimumAddress.QuadPart = (LONGLONG)Min;
    Descriptor.u.Memory.MaximumAddress.QuadPart = (LONGLONG)Max;
    Descriptor.u.Memory.Length = Length;
    Descriptor.u.Memory.Alignment = Alignment;
    return Descriptor;
}

static IO_RESOURCE_DESCRIPTOR Port(ULONGLONG Min, ULONGLONG Max, ULONG Length, ULONG Alignment)
{
    IO_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypePort;
    Descriptor.u.Port.MinimumAddress.QuadPart = (LONGLONG)Min;
    Descriptor.u.Port.MaximumAddress.QuadPart = (LONGLONG)Max;
    Descriptor.u.Port.Length = Length;
    Descriptor.u.Port.Alignment = Alignment;
    return Descriptor;
}

int main(void)
{
    IO_RESOURCE_DESCRIPTOR FixedMemory, FlexibleMemory, FixedPort, FlexiblePort;
    IO_RESOURCE_DESCRIPTOR OneAlignedMemory, InterruptOne, InterruptMany, DmaOne, DmaMany;

    /* The PNP0D10 xHCI _CRS: one fixed 32 KB window. */
    FixedMemory = Memory(0x30000000, 0x30007FFF, 0x8000, 0x8000);
    CHECK(IopRequirementHasSinglePlacement(&FixedMemory));

    /* One descriptor, but 0x30000000..0x30100000 offers 0x30000000, 0x30008000, ..., 0x300F8000. */
    FlexibleMemory = Memory(0x30000000, 0x300FFFFF, 0x8000, 0x8000);
    CHECK(!IopRequirementHasSinglePlacement(&FlexibleMemory));

    /* A range larger than the length can still have one aligned placement. */
    OneAlignedMemory = Memory(0x1000, 0x2000, 0x100, 0x1000);
    CHECK(IopRequirementHasSinglePlacement(&OneAlignedMemory));

    FixedPort = Port(0x1000, 0x10FF, 0x100, 0x100);
    CHECK(IopRequirementHasSinglePlacement(&FixedPort));
    FlexiblePort = Port(0x1000, 0x20FF, 0x100, 0x100);
    CHECK(!IopRequirementHasSinglePlacement(&FlexiblePort));

    memset(&InterruptOne, 0, sizeof(InterruptOne));
    InterruptOne.Type = CmResourceTypeInterrupt;
    InterruptOne.u.Interrupt.MinimumVector = 0x40;
    InterruptOne.u.Interrupt.MaximumVector = 0x40;
    CHECK(IopRequirementHasSinglePlacement(&InterruptOne));
    InterruptMany = InterruptOne;
    InterruptMany.u.Interrupt.MaximumVector = 0x41;
    CHECK(!IopRequirementHasSinglePlacement(&InterruptMany));

    memset(&DmaOne, 0, sizeof(DmaOne));
    DmaOne.Type = CmResourceTypeDma;
    DmaOne.u.Dma.MinimumChannel = 1;
    DmaOne.u.Dma.MaximumChannel = 1;
    CHECK(IopRequirementHasSinglePlacement(&DmaOne));
    DmaMany = DmaOne;
    DmaMany.u.Dma.MaximumChannel = 2;
    CHECK(!IopRequirementHasSinglePlacement(&DmaMany));

    if (Failures)
    {
        printf("pnp_boot_setting_placement: %d failure(s)\n", Failures);
        return 1;
    }
    printf("pnp_boot_setting_placement: PASS\n");
    return 0;
}
