/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ports of the system DMA controllers, in the order in which a transfer needs them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dmastubs.h"

static const UCHAR PagePorts[8] = {0x87, 0x83, 0x81, 0x82, 0, 0x8B, 0x89, 0x8A};

static struct
{
    MDL Mdl;
    PFN_NUMBER Array[2];
} Buffer;
static UCHAR Memory[2 * PAGE_SIZE] __attribute__((aligned(4096)));
static PVOID Base;

static VOID DescribeBuffer(PFN_NUMBER First, PFN_NUMBER Second)
{
    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Mdl.StartVa = (PVOID)(ULONG_PTR)0x10000000;
    Buffer.Mdl.ByteCount = 2 * PAGE_SIZE;
    Buffer.Mdl.MappedSystemVa = Memory;
    Buffer.Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA | MDL_PAGES_LOCKED;
    MmGetMdlPfnArray(&Buffer.Mdl)[0] = First;
    MmGetMdlPfnArray(&Buffer.Mdl)[1] = Second;
}

static IO_ALLOCATION_ACTION NTAPI KeepChannel(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    Base = MapRegisterBase;
    return KeepObject;
}

static VOID TakeChannel(PDMA_ADAPTER Adapter)
{
    static DEVICE_OBJECT Device;

    HostIrql = DISPATCH_LEVEL;
    HOST_CHECK(Adapter->DmaOperations->AllocateAdapterChannel(Adapter, &Device, 3, KeepChannel, NULL) == STATUS_SUCCESS && Base);
}

static VOID CheckPorts(PCSTR Name, ULONG Count, const USHORT (*Expected)[2])
{
    ULONG i;

    HOST_CHECK_MSG(PortWriteCount == Count, "%s: %u port writes, not %u", Name, PortWriteCount, Count);
    for (i = 0; i < Count && i < PortWriteCount; i++)
    {
        HOST_CHECK_MSG(PortWrites[i].Port == Expected[i][0] && PortWrites[i].Value == Expected[i][1],
                       "%s: write %u is %#x to port %#x, not %#x to %#x", Name, i, PortWrites[i].Value, PortWrites[i].Port,
                       Expected[i][1], Expected[i][0]);
    }
    HOST_CHECK(!LocksHeld);
}

static VOID CheckTransfer(ULONG Channel, BOOLEAN Demand, BOOLEAN AutoInitialize, BOOLEAN WriteToDevice)
{
    DEVICE_DESCRIPTION Description = SystemDescription(Channel, 2 * PAGE_SIZE);
    ULONG Controller = Channel < 4 ? 0 : 0xC0, Step = Channel < 4 ? 1 : 2, Length = 0x1000;
    ULONG Mode = (Channel & 3) | (Demand ? 0 : 0x40) | (AutoInitialize ? 0x10 : 0) | (WriteToDevice ? 8 : 4);
    ULONG Offset = 0x3010 / Step, Count = 0x1000 / Step - 1;
    PDMA_ADAPTER Adapter;
    PHYSICAL_ADDRESS Address;
    CHAR Name[96];

    snprintf(Name, sizeof(Name), "channel %u, demand %u, automatic %u, write %u", Channel, Demand, AutoInitialize, WriteToDevice);
    Description.DemandMode = Demand;
    Description.AutoInitialize = AutoInitialize;
    PortWriteCount = 0;
    HostIrql = PASSIVE_LEVEL;
    Adapter = GetAdapter(Description, NULL);
    HOST_CHECK_MSG(Adapter && !PortWriteCount, "%s: %u port writes for an adapter", Name, PortWriteCount);
    TakeChannel(Adapter);

    DescribeBuffer(0x923, 0x924);
    PortWriteCount = 0;
    Address = IoMapTransfer((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, (PUCHAR)Buffer.Mdl.StartVa + 0x10, &Length, WriteToDevice);
    HOST_CHECK(Address.QuadPart == 0x923010 && Length == 0x1000);
    {
        const USHORT Expected[][2] =
        {
            {Controller + 0xC * Step, 0},
            {Controller + 0xB * Step, Mode},
            {Controller + 2 * (Channel & 3) * Step, Offset & 0xFF},
            {Controller + 2 * (Channel & 3) * Step, Offset >> 8},
            {PagePorts[Channel], 0x92},
            {Controller + (2 * (Channel & 3) + 1) * Step, Count & 0xFF},
            {Controller + (2 * (Channel & 3) + 1) * Step, Count >> 8},
            {Controller + 0xA * Step, Channel & 3},
        };
        CheckPorts(Name, RTL_NUMBER_OF(Expected), Expected);
    }

    PortWriteCount = 0;
    HOST_CHECK(IoFlushAdapterBuffers((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, (PUCHAR)Buffer.Mdl.StartVa + 0x10, Length,
                                     WriteToDevice));
    {
        const USHORT Expected[][2] = {{Controller + 0xA * Step, (Channel & 3) | 4}};
        CheckPorts(Name, 1, Expected);
    }
    IoFreeAdapterChannel((PADAPTER_OBJECT)Adapter);
}

static VOID TestTransfers(VOID)
{
    ULONG Channel, Options;

    InitializeDma();
    HOST_CHECK(!PortWriteCount);
    for (Channel = 0; Channel < 8; Channel++)
    {
        for (Options = 0; Options < 8 && Channel != 4; Options++)
            CheckTransfer(Channel, Options & 1, (Options >> 1) & 1, (Options >> 2) & 1);
    }
}

static VOID TestCascade(VOID)
{
    DEVICE_DESCRIPTION Description;
    PDMA_ADAPTER Adapter;
    ULONG Channel, Registers;

    InitializeDma();
    for (Channel = 0; Channel < 8; Channel++)
    {
        const USHORT Expected[][2] = {{Channel < 4 ? 0xB : 0xD6, 0xC0 | (Channel & 3)}, {Channel < 4 ? 0xA : 0xD4, Channel & 3}};

        Description = SystemDescription(Channel, 2 * PAGE_SIZE);
        Description.Master = TRUE;
        Description.DmaWidth = Width16Bits;
        PortWriteCount = 0;
        Adapter = GetAdapter(Description, &Registers);
        HOST_CHECK_MSG((Adapter != NULL) == (Channel != 4), "channel %u: adapter %p", Channel, Adapter);
        if (Channel == 4)
            HOST_CHECK(!PortWriteCount);
        else
            CheckPorts("cascade", 2, Expected);
    }

    TakeChannel(Adapter);
    DescribeBuffer(0x923, 0x924);
    PortWriteCount = 0;
    Registers = PAGE_SIZE;
    IoMapTransfer((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, Buffer.Mdl.StartVa, &Registers, TRUE);
    IoFlushAdapterBuffers((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, Buffer.Mdl.StartVa, Registers, TRUE);
    HOST_CHECK_MSG(!PortWriteCount, "a transfer of a bus master writes %u ports", PortWriteCount);
}

static ULONG ReadCounter(ULONG Channel, const UCHAR *Input, ULONG Count)
{
    PDMA_ADAPTER Adapter = GetAdapter(SystemDescription(Channel, PAGE_SIZE), NULL);
    ULONG Result;

    memcpy(PortInput, Input, Count);
    PortInputCount = Count;
    PortInputRead = 0;
    PortInputPort = Channel < 4 ? 2 * Channel + 1 : 0xC0 + 2 * (2 * (Channel - 4) + 1);
    PortWriteCount = 0;
    Result = Adapter->DmaOperations->ReadDmaCounter(Adapter);
    HOST_CHECK_MSG(PortInputRead == Count, "channel %u: %u reads, not %u", Channel, PortInputRead, Count);
    HOST_CHECK(PortWriteCount == Count / 2 && PortWrites[0].Port == (Channel < 4 ? 0xC : 0xD8));
    HOST_CHECK(!LocksHeld);
    PortInputCount = 0;
    return Result;
}

static VOID TestCounter(VOID)
{
    static const UCHAR Still[] = {0x34, 0x12, 0x34, 0x12}, Moving[] = {0x00, 0x13, 0xFE, 0x12, 0xFD, 0x12};
    static const UCHAR Done[] = {0xFF, 0xFF, 0xFF, 0xFF}, Low[] = {0x34, 0x12, 0x30, 0x12};
    ULONG Count;

    InitializeDma();
    HOST_CHECK((Count = ReadCounter(2, Still, 4)) == 0x1235);
    HOST_CHECK_MSG((Count = ReadCounter(2, Moving, 6)) == 0x12FE, "%#x", Count);
    HOST_CHECK((Count = ReadCounter(1, Low, 4)) == 0x1231);
    HOST_CHECK((Count = ReadCounter(3, Done, 4)) == 0);
    HOST_CHECK((Count = ReadCounter(5, Still, 4)) == 0x246A);
    HOST_CHECK((Count = ReadCounter(7, Done, 4)) == 0);
}

/* A device that ignores the count may send less: the rest of the buffer becomes zero, not what was there before */
static VOID CheckIgnoreCount(BOOLEAN IgnoreCount, ULONG Version)
{
    DEVICE_DESCRIPTION Description = SystemDescription(2, 2 * PAGE_SIZE);
    ULONG Length = 0x1800, i, Wrong = 0;
    PHYSICAL_ADDRESS Address;
    PDMA_ADAPTER Adapter;
    UCHAR Expected;

    Description.IgnoreCount = IgnoreCount;
    Description.Version = Version;
    HostIrql = PASSIVE_LEVEL;
    Adapter = GetAdapter(Description, NULL);
    TakeChannel(Adapter);
    DescribeBuffer(0x180000, 0x180002);
    memset(Memory, 0x77, sizeof(Memory));
    Address = IoMapTransfer((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, (PUCHAR)Buffer.Mdl.StartVa + 0x100, &Length, TRUE);
    IoFlushAdapterBuffers((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, (PUCHAR)Buffer.Mdl.StartVa + 0x100, Length, TRUE);
    memset(Memory, 0x33, sizeof(Memory));

    Address = IoMapTransfer((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, (PUCHAR)Buffer.Mdl.StartVa + 0x100, &Length, FALSE);
    HOST_CHECK(Length == 0x1800);
    Expected = IgnoreCount && Version ? 0 : 0x77;
    for (i = 0; i < Length; i++)
        Wrong += *PhysicalByte(Address.QuadPart + i) != Expected;
    HOST_CHECK_MSG(!Wrong, "ignore count %u, version %u: %u bytes are not %#x", IgnoreCount, Version, Wrong, Expected);
    *PhysicalByte(Address.QuadPart) = 0x99;

    IoFlushAdapterBuffers((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, (PUCHAR)Buffer.Mdl.StartVa + 0x100, Length, FALSE);
    HOST_CHECK(Memory[0xFF] == 0x33 && Memory[0x100] == 0x99 && Memory[0x101] == Expected && Memory[0x18FF] == Expected &&
               Memory[0x1900] == 0x33);
    IoFreeAdapterChannel((PADAPTER_OBJECT)Adapter);
}

static VOID TestIgnoreCount(VOID)
{
    InitializeDma();
    CheckIgnoreCount(TRUE, DEVICE_DESCRIPTION_VERSION1);
    CheckIgnoreCount(FALSE, DEVICE_DESCRIPTION_VERSION1);
    CheckIgnoreCount(TRUE, DEVICE_DESCRIPTION_VERSION);
}

static VOID TestExtendedTransfer(VOID)
{
    const USHORT Stop[][2] = {{0xA, 6}};
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter, Master;
    ULONG Length = 2 * PAGE_SIZE;
    SCATTER_GATHER_LIST *List = calloc(1, 256);

    InitializeDma();
    Adapter = GetAdapter(SystemDescription(2, 2 * PAGE_SIZE), NULL);
    Master = GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;
    TakeChannel(Adapter);
    DescribeBuffer(0x90F, 0x910);

    PortWriteCount = 0;
    HOST_CHECK(Operations->MapTransferEx(Adapter, &Buffer.Mdl, Base, 0, 0, &Length, TRUE, NULL, 0, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Length == 2 * PAGE_SIZE && PortWriteCount == 8, "%#x bytes, %u port writes", Length, PortWriteCount);
    HOST_CHECK_MSG(PortWrites[4].Value != 0x90, "a transfer crosses 64 KB");
    PortWriteCount = 0;
    HOST_CHECK(Operations->FlushAdapterBuffersEx(Adapter, &Buffer.Mdl, Base, 0, Length, TRUE) == STATUS_SUCCESS);
    CheckPorts("flush", 1, Stop);

    PortWriteCount = 0;
    Length = PAGE_SIZE;
    HOST_CHECK(Operations->MapTransferEx(Adapter, &Buffer.Mdl, Base, 0, 0, &Length, TRUE, List, 256, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(List->NumberOfElements == 1 && List->Elements[0].Address.QuadPart == 0x90F000 && PortWriteCount == 8);

    PortWriteCount = 0;
    HOST_CHECK(Operations->CancelMappedTransfer(Adapter, NULL) == STATUS_SUCCESS);
    CheckPorts("cancel", 1, Stop);
    PortWriteCount = 0;
    HOST_CHECK(Operations->CancelMappedTransfer(Master, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!PortWriteCount);
    HOST_CHECK(Operations->ConfigureAdapterChannel(Adapter, 0, NULL) == STATUS_NOT_IMPLEMENTED);
}

/* Both kinds of adapters take turns: a system channel serves the description it was asked for last */
static VOID TestChangedDescription(VOID)
{
    DEVICE_DESCRIPTION Description = SystemDescription(1, 2 * PAGE_SIZE);
    PDMA_ADAPTER Adapter;
    ULONG Length = PAGE_SIZE;

    InitializeDma();
    Description.Master = Description.Dma32BitAddresses = TRUE;
    HOST_CHECK(GetAdapter(Description, NULL) != NULL);
    Adapter = GetAdapter(SystemDescription(1, 2 * PAGE_SIZE), NULL);
    TakeChannel(Adapter);
    DescribeBuffer(0x180000, 0x180002);
    PortWriteCount = 0;
    HOST_CHECK(IoMapTransfer((PADAPTER_OBJECT)Adapter, &Buffer.Mdl, Base, Buffer.Mdl.StartVa, &Length, TRUE).QuadPart <= 0xFFFFFF);
    HOST_CHECK(PortWriteCount == 8);
}

int main(void)
{
    RUN_CASE(TestTransfers);
    RUN_CASE(TestCascade);
    RUN_CASE(TestCounter);
    RUN_CASE(TestIgnoreCount);
    RUN_CASE(TestExtendedTransfer);
    RUN_CASE(TestChangedDescription);
    return HOST_CHECK_DONE();
}
