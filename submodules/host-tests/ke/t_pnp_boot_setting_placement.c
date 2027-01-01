/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A boot setting only keeps a conflicting address when its requirement has one legal placement
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresource.c"
#include <hostrt.h>

ULONG64 MmGetPhysicalAddressLimit(VOID) { return 0x1000000000ULL; }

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
    HOST_CHECK(IopRequirementHasSinglePlacement(&FixedMemory));

    /* One descriptor, but 0x30000000..0x30100000 offers 0x30000000, 0x30008000, ..., 0x300F8000. */
    FlexibleMemory = Memory(0x30000000, 0x300FFFFF, 0x8000, 0x8000);
    HOST_CHECK(!IopRequirementHasSinglePlacement(&FlexibleMemory));

    /* A range larger than the length can still have one aligned placement. */
    OneAlignedMemory = Memory(0x1000, 0x2000, 0x100, 0x1000);
    HOST_CHECK(IopRequirementHasSinglePlacement(&OneAlignedMemory));

    FixedPort = Port(0x1000, 0x10FF, 0x100, 0x100);
    HOST_CHECK(IopRequirementHasSinglePlacement(&FixedPort));
    FlexiblePort = Port(0x1000, 0x20FF, 0x100, 0x100);
    HOST_CHECK(!IopRequirementHasSinglePlacement(&FlexiblePort));

    memset(&InterruptOne, 0, sizeof(InterruptOne));
    InterruptOne.Type = CmResourceTypeInterrupt;
    InterruptOne.u.Interrupt.MinimumVector = 0x40;
    InterruptOne.u.Interrupt.MaximumVector = 0x40;
    HOST_CHECK(IopRequirementHasSinglePlacement(&InterruptOne));
    InterruptMany = InterruptOne;
    InterruptMany.u.Interrupt.MaximumVector = 0x41;
    HOST_CHECK(!IopRequirementHasSinglePlacement(&InterruptMany));

    memset(&DmaOne, 0, sizeof(DmaOne));
    DmaOne.Type = CmResourceTypeDma;
    DmaOne.u.Dma.MinimumChannel = 1;
    DmaOne.u.Dma.MaximumChannel = 1;
    HOST_CHECK(IopRequirementHasSinglePlacement(&DmaOne));
    DmaMany = DmaOne;
    DmaMany.u.Dma.MaximumChannel = 2;
    HOST_CHECK(!IopRequirementHasSinglePlacement(&DmaMany));

    return HOST_CHECK_DONE();
}
