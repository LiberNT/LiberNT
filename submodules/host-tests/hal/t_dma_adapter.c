/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA adapters: who gets one, with how many map registers, and how long it lives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dmastubs.h"

static VOID CheckRegisters(PCSTR Name, DEVICE_DESCRIPTION Description, ULONG Expected, BOOLEAN Needed)
{
    PVOID Base = (PVOID)1;
    ULONG Registers, Count;
    PDMA_ADAPTER Adapter = GetAdapter(Description, &Registers);

    HOST_CHECK_MSG(Adapter != NULL, "%s: no adapter", Name);
    if (!Adapter)
        return;

    HOST_CHECK_MSG(Registers == Expected, "%s: %u map registers, not %u", Name, Registers, Expected);
    Count = 1;
    Base = HalAllocateCrashDumpRegisters((PADAPTER_OBJECT)Adapter, &Count);
    HOST_CHECK_MSG((Base != NULL) == Needed, "%s: map registers are %sneeded", Name, Needed ? "" : "not ");
    IoFreeMapRegisters((PADAPTER_OBJECT)Adapter, Base, Count);
    Adapter->DmaOperations->PutDmaAdapter(Adapter);
}

static VOID TestMapRegisterCounts(VOID)
{
    DEVICE_DESCRIPTION Description;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;

    CheckRegisters("64 bits, scatter/gather", MasterDescription(64, TRUE, 8 * PAGE_SIZE), 9, FALSE);
    CheckRegisters("64 bits, scatter/gather, any length", MasterDescription(64, TRUE, MAXULONG), 0x80001, FALSE);
    CheckRegisters("64 bits, one piece", MasterDescription(64, FALSE, 8 * PAGE_SIZE), 9, TRUE);
    CheckRegisters("64 bits, one piece, one byte", MasterDescription(64, FALSE, 1), 2, TRUE);
    CheckRegisters("32 bits, scatter/gather", MasterDescription(32, TRUE, 8 * PAGE_SIZE), 9, TRUE);
    CheckRegisters("32 bits, scatter/gather, 1 MB", MasterDescription(32, TRUE, MB), 16, TRUE);
    CheckRegisters("24 bits, one piece", MasterDescription(24, FALSE, PAGE_SIZE + 1), 3, TRUE);

    Description = MasterDescription(64, TRUE, 8 * PAGE_SIZE);
    Description.InterfaceType = Internal;
    CheckRegisters("64 bits, not on PCI", Description, 9, FALSE);
    Description.InterfaceType = Isa;
    Description.DmaChannel = 8;
    CheckRegisters("64 bits, without a system channel", Description, 9, FALSE);

    Description = MasterDescription(24, TRUE, 8 * PAGE_SIZE);
    Description.Version = DEVICE_DESCRIPTION_VERSION3;
    Description.DmaAddressWidth = 64;
    CheckRegisters("version 3, 64 bits", Description, 9, FALSE);
    Description.DmaAddressWidth = 33;
    CheckRegisters("version 3, 33 bits of 9 GB", Description, 9, TRUE);
    Description.DmaAddressWidth = 34;
    CheckRegisters("version 3, 34 bits of 9 GB", Description, 9, FALSE);
    Description.DmaAddressWidth = 32;
    CheckRegisters("version 3, 32 bits", Description, 9, TRUE);
}

static VOID TestLittleMemory(VOID)
{
    RamSize = 2 * GB;
    InitializeDma();
    HostIrql = DISPATCH_LEVEL;

    CheckRegisters("32 bits of 2 GB", MasterDescription(32, TRUE, 64 * PAGE_SIZE), 65, FALSE);
    CheckRegisters("scatter/gather of 2 GB", MasterDescription(24, TRUE, 64 * PAGE_SIZE), 65, FALSE);
    CheckRegisters("one piece of 2 GB", MasterDescription(32, FALSE, 64 * PAGE_SIZE), 16, TRUE);
}

static VOID TestUnknownMemory(VOID)
{
    InitializeDma();
    HostIrql = DISPATCH_LEVEL;

    NoMemoryRanges = TRUE;
    CheckRegisters("32 bits, ranges unknown", MasterDescription(32, TRUE, 8 * PAGE_SIZE), 9, TRUE);
    CheckRegisters("64 bits, ranges unknown", MasterDescription(64, TRUE, 8 * PAGE_SIZE), 9, FALSE);
    NoMemoryRanges = FALSE;
    RamSize = 2 * GB;
    CheckRegisters("32 bits, ranges known again", MasterDescription(32, TRUE, 8 * PAGE_SIZE), 9, FALSE);
}

static VOID TestTable(VOID)
{
    PDMA_ADAPTER Adapter;
    PVOID *Entry;
    ULONG i;

    InitializeDma();
    Adapter = GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), NULL);
    HOST_CHECK(Adapter->Version == 1);
    HOST_CHECK(Adapter->Size >= sizeof(DMA_ADAPTER));
    HOST_CHECK(Adapter->DmaOperations->Size == FIELD_OFFSET(DMA_OPERATIONS, CreateCommonBufferFromMdl));
    Entry = (PVOID *)&Adapter->DmaOperations->PutDmaAdapter;
    for (i = 0; &Entry[i] < (PVOID *)&Adapter->DmaOperations->CreateCommonBufferFromMdl; i++)
        HOST_CHECK_MSG(Entry[i] != NULL, "operation %u is missing", i);
    HOST_CHECK(Adapter->DmaOperations->GetDmaAlignment(Adapter) == 1);
    Adapter->DmaOperations->PutDmaAdapter(Adapter);
    HOST_CHECK(LiveObjects() == 0);
}

static VOID CheckInfo(PCSTR Name, DEVICE_DESCRIPTION Description, ULONG Width, ULONG Counter, ULONG Limit, ULONG Flags)
{
    PDMA_ADAPTER Adapter = GetAdapter(Description, NULL);
    DMA_ADAPTER_INFO Info = {.Version = DMA_ADAPTER_INFO_VERSION1};

    HOST_CHECK(Adapter->DmaOperations->GetDmaAdapterInfo(Adapter, &Info) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Info.V1.DmaAddressWidth == Width, "%s: %u address bits", Name, Info.V1.DmaAddressWidth);
    HOST_CHECK_MSG(Info.V1.ReadDmaCounterAvailable == Counter, "%s: counter %u", Name, Info.V1.ReadDmaCounterAvailable);
    HOST_CHECK_MSG(Info.V1.ScatterGatherLimit == Limit, "%s: %#x elements", Name, Info.V1.ScatterGatherLimit);
    HOST_CHECK(Info.V1.MinimumTransferUnit == 1);
    HOST_CHECK_MSG(Info.V1.Flags == Flags, "%s: flags %#x", Name, Info.V1.Flags);
    Info.Version = DMA_ADAPTER_INFO_VERSION1 + 1;
    HOST_CHECK(Adapter->DmaOperations->GetDmaAdapterInfo(Adapter, &Info) == STATUS_NOT_SUPPORTED);
    Info.Version = 0;
    HOST_CHECK(Adapter->DmaOperations->GetDmaAdapterInfo(Adapter, &Info) == STATUS_NOT_SUPPORTED);
    Adapter->DmaOperations->PutDmaAdapter(Adapter);
}

static VOID TestInfo(VOID)
{
    DEVICE_DESCRIPTION Description = MasterDescription(24, TRUE, PAGE_SIZE);
    const ULONG Direct = ADAPTER_INFO_SYNCHRONOUS_CALLBACK | ADAPTER_INFO_API_BYPASS;

    InitializeDma();
    CheckInfo("64 bits", MasterDescription(64, TRUE, PAGE_SIZE), 64, 0, MAXULONG, Direct);
    CheckInfo("32 bits", MasterDescription(32, FALSE, PAGE_SIZE), 32, 0, MAXULONG, 0);
    CheckInfo("scatter/gather", Description, 32, 0, MAXULONG, 0);
    CheckInfo("24 bits", MasterDescription(24, FALSE, PAGE_SIZE), 24, 0, MAXULONG, 0);
    CheckInfo("system", SystemDescription(2, PAGE_SIZE), 24, 1, 1, 0);
    Description.Version = DEVICE_DESCRIPTION_VERSION3;
    Description.DmaAddressWidth = 40;
    CheckInfo("40 bits", Description, 40, 0, MAXULONG, Direct);
    Description.DmaAddressWidth = 0;
    CheckInfo("version 3 without a width", Description, 32, 0, MAXULONG, 0);
}

static VOID TestRefused(VOID)
{
    DEVICE_DESCRIPTION Description = MasterDescription(64, TRUE, PAGE_SIZE);
    ULONG Registers, Channel, Width;

    InitializeDma();

    Description.Version = DEVICE_DESCRIPTION_VERSION3 + 1;
    HOST_CHECK(!GetAdapter(Description, &Registers));
    HOST_CHECK_MSG(Registers == 0, "a refused adapter has %u map registers", Registers);

    for (Channel = 0; Channel < 10; Channel++)
    {
        for (Width = Width8Bits; Width <= Width32Bits; Width++)
        {
            BOOLEAN Valid = Channel < 4 ? Width == Width8Bits : Channel > 4 && Channel < 8 && Width == Width16Bits;
            PDMA_ADAPTER Adapter;

            if (Valid)
                continue;
            Description = SystemDescription(Channel, PAGE_SIZE);
            Description.DmaWidth = Width;
            PortWriteCount = 0;
            Adapter = GetAdapter(Description, &Registers);
            HOST_CHECK_MSG(!Adapter, "channel %u, width %u: an adapter", Channel, Width);
            HOST_CHECK_MSG(Adapter || Registers == 0, "channel %u, width %u: %u map registers", Channel, Width, Registers);
            HOST_CHECK_MSG(LiveObjects() == 0 && PortWriteCount == 0, "channel %u, width %u: %u objects, %u port writes",
                           Channel, Width, LiveObjects(), PortWriteCount);
        }
    }
}

static VOID TestRefusedOtherBus(VOID)
{
    DEVICE_DESCRIPTION Description = SystemDescription(12, PAGE_SIZE);

    InitializeDma();
    Description.InterfaceType = PCIBus;
    HOST_CHECK(!GetAdapter(Description, NULL));
}

static VOID TestSystemAdapterAfterRefusal(VOID)
{
    DEVICE_DESCRIPTION Description = SystemDescription(3, PAGE_SIZE);
    PDMA_ADAPTER Adapter;

    InitializeDma();
    Description.DmaWidth = Width16Bits;
    HOST_CHECK(!GetAdapter(Description, NULL));
    Adapter = GetAdapter(SystemDescription(3, PAGE_SIZE), NULL);
    HOST_CHECK(Adapter && Adapter->DmaOperations->GetDmaAlignment(Adapter) == 1);
}

static VOID TestSystemAdapterIsShared(VOID)
{
    ULONG Registers;
    PDMA_ADAPTER First, Second;

    InitializeDma();
    First = GetAdapter(SystemDescription(2, PAGE_SIZE), &Registers);
    HOST_CHECK(First && Registers == 2);
    Second = GetAdapter(SystemDescription(2, 4 * PAGE_SIZE), &Registers);
    HOST_CHECK(Second == First && Registers == 5);
    HOST_CHECK(GetAdapter(SystemDescription(2, PAGE_SIZE), &Registers) == First && Registers == 5);
    HOST_CHECK(GetAdapter(SystemDescription(1, PAGE_SIZE), &Registers) != First && Registers == 2);
    HOST_CHECK(LiveObjects() == 2);

    First->DmaOperations->PutDmaAdapter(First);
    First->DmaOperations->PutDmaAdapter(First);
    First->DmaOperations->PutDmaAdapter(First);
    HOST_CHECK_MSG(LiveObjects() == 2, "the adapter of a channel is gone, %u left", LiveObjects());
    Second = GetAdapter(SystemDescription(2, PAGE_SIZE), &Registers);
    HOST_CHECK(Second && Second->DmaOperations->GetDmaAlignment(Second) == 1);
    HOST_CHECK(ChannelIsFree(Second));
}

static VOID TestObjectFailures(VOID)
{
    ULONG Registers;

    InitializeDma();
    CreateStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(!GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), &Registers));
    HOST_CHECK(!GetAdapter(SystemDescription(2, PAGE_SIZE), &Registers));
    CreateStatus = STATUS_SUCCESS;
    InsertStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(!GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), &Registers));
    HOST_CHECK(!GetAdapter(SystemDescription(2, PAGE_SIZE), &Registers));
    HOST_CHECK(LiveObjects() == 0);
    InsertStatus = STATUS_SUCCESS;
    HOST_CHECK(GetAdapter(SystemDescription(2, PAGE_SIZE), &Registers) != NULL);
}

static VOID TestNoMapBuffers(VOID)
{
    ULONG Registers, Allocated = HostPoolAllocations, Freed = HostPoolFrees;

    ContiguousFailAfter = 0;
    InitializeDma();
    ContiguousFailAfter = -1;
    HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed);

    HOST_CHECK(!GetAdapter(MasterDescription(32, TRUE, PAGE_SIZE), &Registers));
    HOST_CHECK(!GetAdapter(MasterDescription(24, FALSE, PAGE_SIZE), &Registers));
    HOST_CHECK(!GetAdapter(SystemDescription(2, PAGE_SIZE), &Registers));
    HOST_CHECK(LiveObjects() == 0);
    HOST_CHECK(GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), &Registers) != NULL && Registers == 2);
}

static VOID TestNoPool(VOID)
{
    HostPoolFailAfter = 0;
    InitializeDma();
    HostPoolFailAfter = -1;
    HOST_CHECK(!GetAdapter(MasterDescription(24, FALSE, PAGE_SIZE), NULL));
    HOST_CHECK(GetAdapter(MasterDescription(32, FALSE, PAGE_SIZE), NULL) != NULL);
}

static VOID TestNarrowDevice(VOID)
{
    DEVICE_DESCRIPTION Description = MasterDescription(24, FALSE, PAGE_SIZE);
    PDMA_ADAPTER Adapter;
    PHYSICAL_ADDRESS Address;
    PVOID Buffer;

    InitializeDma();
    Description.Version = DEVICE_DESCRIPTION_VERSION3;
    Description.DmaAddressWidth = 20;
    HOST_CHECK(!GetAdapter(Description, NULL));

    Description.DmaAddressWidth = 30;
    Adapter = GetAdapter(Description, NULL);
    HOST_CHECK(Adapter != NULL);
    Buffer = Adapter->DmaOperations->AllocateCommonBuffer(Adapter, PAGE_SIZE, &Address, TRUE);
    HOST_CHECK(Buffer && LastContiguous.Highest == GB - 1);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
}

int main(void)
{
    RUN_CASE(TestMapRegisterCounts);
    RUN_CASE(TestLittleMemory);
    RUN_CASE(TestUnknownMemory);
    RUN_CASE(TestTable);
    RUN_CASE(TestInfo);
    RUN_CASE(TestRefused);
    RUN_CASE(TestRefusedOtherBus);
    RUN_CASE(TestSystemAdapterAfterRefusal);
    RUN_CASE(TestSystemAdapterIsShared);
    RUN_CASE(TestObjectFailures);
    RUN_CASE(TestNoMapBuffers);
    RUN_CASE(TestNoPool);
    RUN_CASE(TestNarrowDevice);
    return HOST_CHECK_DONE();
}
