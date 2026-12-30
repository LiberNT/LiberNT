/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA transfers: the device gets the bytes of the buffer, and the buffer gets the bytes of the device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dmastubs.h"

#define CHUNKS 3
#define CHUNK_PAGES 8

typedef struct
{
    MDL Mdl;
    PFN_NUMBER Array[CHUNK_PAGES + 1];
    PUCHAR Memory;
    ULONG Pages;
} CHUNK;

typedef struct
{
    CHUNK Chunks[CHUNKS];
    ULONG ChunkCount, Bytes;
} BUFFER;

typedef struct
{
    PCSTR Name;
    ULONG Bits;
    BOOLEAN ScatterGather, System;
    ULONGLONG Highest;
} KIND;

static const KIND Kinds[] =
{
    {"64 bits, scatter/gather", 64, TRUE, FALSE, MAXULONGLONG},
    {"32 bits, scatter/gather", 32, TRUE, FALSE, 4 * GB - 1},
    {"24 bits, scatter/gather", 24, TRUE, FALSE, 16 * MB - 1},
    {"64 bits, one piece", 64, FALSE, FALSE, MAXULONGLONG},
    {"32 bits, one piece", 32, FALSE, FALSE, 4 * GB - 1},
    {"24 bits, one piece", 24, FALSE, FALSE, 16 * MB - 1},
    {"system", 24, FALSE, TRUE, 16 * MB - 1},
};

typedef struct
{
    const KIND *Kind;
    PDMA_ADAPTER Adapter;
    DEVICE_OBJECT Device;
    BUFFER Buffer;
    ULONG Offset, Length, Registers;
    BOOLEAN WriteToDevice;
    PVOID Base;
    ULONG Calls;
    PSCATTER_GATHER_LIST List;
    UCHAR ListBuffer[FIELD_OFFSET(SCATTER_GATHER_LIST, Elements[64])];
    DECLSPEC_ALIGN(16) UCHAR CallerBuffer[2048];
    UCHAR Expected[CHUNKS * CHUNK_PAGES * PAGE_SIZE], Before[CHUNKS * CHUNK_PAGES * PAGE_SIZE];
} TRANSFER;

static unsigned int Seed = 1;

static ULONG Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return ((Seed >> 8) & 0x7FFFFF) % Limit;
}

static BOOLEAN PageIsUsed(PFN_NUMBER Page)
{
    ULONG i;

    for (i = 0; i < PageCount; i++)
    {
        if (Pages[i].Page == Page)
            return TRUE;
    }
    return FALSE;
}

/* A run of adjacent pages somewhere: below 16 MB, below 4 GB, across it or above it */
static PFN_NUMBER ChooseRun(ULONG Length)
{
    PFN_NUMBER Page;
    ULONG i;

    do
    {
        switch (Random(4))
        {
            case 0:
                Page = 0x900 + Random(0x6E0);
                break;
            case 1:
                Page = 0x40000 + Random(0x1000);
                break;
            case 2:
                Page = 0x100000 - Random(Length + 1);
                break;
            default:
                Page = 0x180000 + Random(0x1000);
                break;
        }
        for (i = 0; i < Length && !PageIsUsed(Page + i); i++);
    } while (i < Length);
    return Page;
}

static VOID CreateBuffer(BUFFER *Buffer, ULONG ChunkCount, ULONG MaximumPages)
{
    ULONG i, Page, Run;

    memset(Buffer, 0, sizeof(*Buffer));
    Buffer->ChunkCount = ChunkCount;
    for (i = 0; i < ChunkCount; i++)
    {
        CHUNK *Chunk = &Buffer->Chunks[i];
        ULONG Offset = Random(2) ? Random(PAGE_SIZE) : 0;
        PFN_NUMBER First = 0;

        Chunk->Pages = 1 + Random(MaximumPages);
        Chunk->Memory = aligned_alloc(PAGE_SIZE, Chunk->Pages * PAGE_SIZE);
        for (Page = 0, Run = 0; Page < Chunk->Pages; Page++, Run--)
        {
            if (!Run)
            {
                Run = 1 + Random(Chunk->Pages - Page);
                First = ChooseRun(Run) - Page;
            }
            MmGetMdlPfnArray(&Chunk->Mdl)[Page] = First + Page;
            Pages[PageCount].Page = First + Page;
            Pages[PageCount++].Virtual = Chunk->Memory + Page * PAGE_SIZE;
        }

        Chunk->Mdl.Size = sizeof(Chunk->Mdl) + Chunk->Pages * sizeof(PFN_NUMBER);
        Chunk->Mdl.StartVa = (PVOID)(ULONG_PTR)(0x10000000 * (i + 1));
        Chunk->Mdl.ByteOffset = Offset;
        Chunk->Mdl.ByteCount = (Chunk->Pages - 1) * PAGE_SIZE + 1 + Random(PAGE_SIZE - Offset);
        /* An MDL inside of a chain may describe nothing */
        if (i != 0 && i + 1 < ChunkCount && Random(4) == 0)
            Chunk->Mdl.ByteCount = 0;
        Chunk->Mdl.MappedSystemVa = Chunk->Memory + Offset;
        Chunk->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA | MDL_PAGES_LOCKED;
        Chunk->Mdl.Next = i + 1 < ChunkCount ? &Buffer->Chunks[i + 1].Mdl : NULL;
        Buffer->Bytes += Chunk->Mdl.ByteCount;
    }
}

static VOID DeleteBuffer(BUFFER *Buffer)
{
    ULONG i;

    for (i = 0; i < Buffer->ChunkCount; i++)
        free(Buffer->Chunks[i].Memory);
}

static VOID CopyBuffer(BUFFER *Buffer, PUCHAR Bytes, BOOLEAN Store)
{
    ULONG i;

    for (i = 0; i < Buffer->ChunkCount; i++)
    {
        PMDL Mdl = &Buffer->Chunks[i].Mdl;

        if (Store)
            memcpy(Mdl->MappedSystemVa, Bytes, Mdl->ByteCount);
        else
            memcpy(Bytes, Mdl->MappedSystemVa, Mdl->ByteCount);
        Bytes += Mdl->ByteCount;
    }
}

static VOID Randomize(PUCHAR Bytes, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
        Bytes[i] = (UCHAR)Random(256);
}

/* The device moves the bytes of every element, and finds only addresses that it can reach */
static ULONG RunDevice(TRANSFER *Transfer, PSCATTER_GATHER_LIST List, ULONG Offset)
{
    ULONGLONG Boundary = Transfer->Kind->System ? 0x10000 : 4 * GB;
    ULONG i, j;

    HOST_CHECK_MSG(Transfer->Kind->ScatterGather || List->NumberOfElements == 1, "%s: %u elements", Transfer->Kind->Name,
                   List->NumberOfElements);
    for (i = 0; i < List->NumberOfElements; i++)
    {
        ULONGLONG Address = List->Elements[i].Address.QuadPart;
        ULONG Length = List->Elements[i].Length;

        HOST_CHECK_MSG(Length && Address + Length - 1 <= Transfer->Kind->Highest, "%s: element at %#llx, %#x bytes",
                       Transfer->Kind->Name, Address, Length);
        HOST_CHECK_MSG(Address / Boundary == (Address + Length - 1) / Boundary, "%s: element at %#llx, %#x bytes, crosses",
                       Transfer->Kind->Name, Address, Length);
        for (j = 0; j < Length; j++, Offset++)
        {
            PUCHAR Byte = PhysicalByte(Address + j);
            ULONG Left = min(Length - j, PAGE_SIZE - BYTE_OFFSET(Address + j));

            if (!Byte)
                HostFail("%s: no memory at %#llx", Transfer->Kind->Name, Address + j);
            if (Transfer->WriteToDevice)
            {
                HOST_CHECK_MSG(!memcmp(Byte, &Transfer->Expected[Offset], Left), "%s: the device gets wrong bytes at %#x",
                               Transfer->Kind->Name, Offset);
            }
            else
            {
                memcpy(Byte, &Transfer->Expected[Offset], Left);
            }
            j += Left - 1;
            Offset += Left - 1;
        }
    }
    return Offset;
}

static VOID CheckBuffer(TRANSFER *Transfer, ULONG Flushed)
{
    static UCHAR Now[CHUNKS * CHUNK_PAGES * PAGE_SIZE];
    ULONG End = Transfer->Offset + Flushed;

    CopyBuffer(&Transfer->Buffer, Now, FALSE);
    HOST_CHECK_MSG(!memcmp(Now, Transfer->Before, Transfer->Offset), "%s: bytes in front changed", Transfer->Kind->Name);
    HOST_CHECK_MSG(!memcmp(&Now[Transfer->Offset], &Transfer->Expected[Transfer->Offset], Flushed),
                   "%s: the buffer has wrong bytes (%u bytes from %#x)", Transfer->Kind->Name, Flushed, Transfer->Offset);
    if (Flushed == Transfer->Length)
        HOST_CHECK_MSG(!memcmp(&Now[End], &Transfer->Before[End], Transfer->Buffer.Bytes - End), "%s: bytes behind changed",
                       Transfer->Kind->Name);
}

static PMDL FindMdl(TRANSFER *Transfer, ULONG Offset, PULONG MdlOffset)
{
    PMDL Mdl = &Transfer->Buffer.Chunks[0].Mdl;

    for (; Offset >= Mdl->ByteCount; Mdl = Mdl->Next)
        Offset -= Mdl->ByteCount;
    *MdlOffset = Offset;
    return Mdl;
}

/* The registers for a part of the buffer: the pages of every MDL count for themselves */
static ULONG CountRegisters(TRANSFER *Transfer)
{
    ULONG Offset, Left = Transfer->Length, Count = 0;
    PMDL Mdl = FindMdl(Transfer, Transfer->Offset, &Offset);

    for (; Left; Mdl = Mdl->Next, Offset = 0)
    {
        ULONG Bytes = min(Left, Mdl->ByteCount - Offset);

        if (Bytes)
            Count += ADDRESS_AND_SIZE_TO_SPAN_PAGES((PUCHAR)MmGetMdlVirtualAddress(Mdl) + Offset, Bytes);
        Left -= Bytes;
    }
    return Count;
}

static VOID CreateTransfer(TRANSFER *Transfer, const KIND *Kind, PDMA_ADAPTER Adapter, BOOLEAN WriteToDevice, ULONG ChunkCount)
{
    memset(Transfer, 0, sizeof(*Transfer));
    Transfer->Kind = Kind;
    Transfer->Adapter = Adapter;
    Transfer->WriteToDevice = WriteToDevice;
    CreateBuffer(&Transfer->Buffer, ChunkCount, ChunkCount == 1 ? CHUNK_PAGES : 4);
    Randomize(Transfer->Before, Transfer->Buffer.Bytes);
    Randomize(Transfer->Expected, Transfer->Buffer.Bytes);
    CopyBuffer(&Transfer->Buffer, WriteToDevice ? Transfer->Expected : Transfer->Before, TRUE);
    if (Random(2))
        Transfer->Offset = Random(Transfer->Buffer.Bytes);
    Transfer->Length = Transfer->Buffer.Bytes - Transfer->Offset;
    if (Random(2))
        Transfer->Length = 1 + Random(Transfer->Length);
    Transfer->Registers = CountRegisters(Transfer);
}

static VOID DeleteTransfer(TRANSFER *Transfer)
{
    DeleteBuffer(&Transfer->Buffer);
}

static IO_ALLOCATION_ACTION NTAPI KeepRegisters(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    TRANSFER *Transfer = Context;

    Transfer->Base = MapRegisterBase;
    Transfer->Calls++;
    return Transfer->Kind->System ? KeepObject : DeallocateObjectKeepRegisters;
}

static VOID GetRegisters(TRANSFER *Transfer)
{
    HOST_CHECK(Transfer->Adapter->DmaOperations->AllocateAdapterChannel(Transfer->Adapter, &Transfer->Device, Transfer->Registers,
                                                                       KeepRegisters, Transfer) == STATUS_SUCCESS);
    HOST_CHECK(Transfer->Calls == 1);
}

static VOID GiveRegistersBack(TRANSFER *Transfer)
{
    if (Transfer->Kind->System)
        Transfer->Adapter->DmaOperations->FreeAdapterChannel(Transfer->Adapter);
    else
        Transfer->Adapter->DmaOperations->FreeMapRegisters(Transfer->Adapter, Transfer->Base, Transfer->Registers);
}

static VOID MapSimple(TRANSFER *Transfer)
{
    PSCATTER_GATHER_LIST List = (PSCATTER_GATHER_LIST)Transfer->ListBuffer;
    PMDL Mdl = &Transfer->Buffer.Chunks[0].Mdl;
    ULONG Done, Bytes;

    GetRegisters(Transfer);
    List->NumberOfElements = 0;
    for (Done = 0; Done < Transfer->Length; Done += Bytes)
    {
        PSCATTER_GATHER_ELEMENT Element = &List->Elements[List->NumberOfElements++];

        Bytes = Transfer->Length - Done;
        Element->Address = Transfer->Adapter->DmaOperations->MapTransfer(Transfer->Adapter, Mdl, Transfer->Base,
                                                                         (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Transfer->Offset + Done,
                                                                         &Bytes, Transfer->WriteToDevice);
        Element->Length = Bytes;
        if (!Bytes || Bytes > Transfer->Length - Done)
            HostFail("%s: %#x bytes of %#x mapped", Transfer->Kind->Name, Bytes, Transfer->Length - Done);
    }
    Transfer->List = List;
}

static VOID FinishSimple(TRANSFER *Transfer)
{
    PMDL Mdl = &Transfer->Buffer.Chunks[0].Mdl;
    ULONG Flushed = !Transfer->WriteToDevice && Random(3) == 0 ? 1 + Random(Transfer->Length) : Transfer->Length;

    HOST_CHECK(RunDevice(Transfer, Transfer->List, Transfer->Offset) == Transfer->Offset + Transfer->Length);
    HOST_CHECK(Transfer->Adapter->DmaOperations->FlushAdapterBuffers(Transfer->Adapter, Mdl, Transfer->Base,
                                                                    (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Transfer->Offset,
                                                                    Flushed, Transfer->WriteToDevice));
    if (!Transfer->WriteToDevice)
        CheckBuffer(Transfer, Flushed);
    GiveRegistersBack(Transfer);
}

static VOID NTAPI ListIsReady(PDEVICE_OBJECT DeviceObject, PIRP Irp, PSCATTER_GATHER_LIST ScatterGather, PVOID Context)
{
    TRANSFER *Transfer = Context;

    Transfer->List = ScatterGather;
    Transfer->Calls++;
}

static VOID MapList(TRANSFER *Transfer)
{
    ULONG Offset;
    PMDL Mdl = FindMdl(Transfer, Transfer->Offset, &Offset);

    HOST_CHECK(Transfer->Adapter->DmaOperations->GetScatterGatherList(Transfer->Adapter, &Transfer->Device, Mdl,
                                                                     (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Offset,
                                                                     Transfer->Length, ListIsReady, Transfer,
                                                                     Transfer->WriteToDevice) == STATUS_SUCCESS);
    HOST_CHECK(Transfer->Calls == 1);
}

static VOID FinishList(TRANSFER *Transfer)
{
    ULONG i, Offset = Transfer->Offset, Left = Transfer->Length;

    /* A device without scatter/gather gets one element for every MDL */
    for (i = 0; i < Transfer->List->NumberOfElements; i++)
    {
        SCATTER_GATHER_LIST *One = (PSCATTER_GATHER_LIST)Transfer->ListBuffer;

        One->NumberOfElements = 1;
        One->Elements[0] = Transfer->List->Elements[i];
        Left -= One->Elements[0].Length;
        Offset = RunDevice(Transfer, One, Offset);
    }
    HOST_CHECK(!Left);
    Transfer->Adapter->DmaOperations->PutScatterGatherList(Transfer->Adapter, Transfer->List, Transfer->WriteToDevice);
    if (!Transfer->WriteToDevice)
        CheckBuffer(Transfer, Transfer->Length);
}

static UCHAR Context[DMA_TRANSFER_CONTEXT_SIZE_V1];

/* The caller gets the list at once, and frees the channel itself */
static VOID MapSynchronous(TRANSFER *Transfer)
{
    PDMA_OPERATIONS Operations = Transfer->Adapter->DmaOperations;
    PMDL Mdl = &Transfer->Buffer.Chunks[0].Mdl;
    BOOLEAN CallerBuffer = Random(2);
    ULONG Allocated = HostPoolAllocations;
    NTSTATUS Status;

    Operations->InitializeDmaTransferContext(Transfer->Adapter, Context);
    if (CallerBuffer)
        Status = Operations->BuildScatterGatherListEx(Transfer->Adapter, &Transfer->Device, Context, Mdl, Transfer->Offset,
                                                      Transfer->Length, DMA_SYNCHRONOUS_CALLBACK, NULL, NULL, Transfer->WriteToDevice,
                                                      Transfer->CallerBuffer, sizeof(Transfer->CallerBuffer), NULL, NULL,
                                                      &Transfer->List);
    else
        Status = Operations->GetScatterGatherListEx(Transfer->Adapter, &Transfer->Device, Context, Mdl, Transfer->Offset,
                                                    Transfer->Length, DMA_SYNCHRONOUS_CALLBACK, NULL, NULL, Transfer->WriteToDevice,
                                                    NULL, NULL, &Transfer->List);
    if (Status != STATUS_SUCCESS || !Transfer->List)
        HostFail("%s: a list at once gave %#x", Transfer->Kind->Name, (unsigned)Status);
    HOST_CHECK(HostPoolAllocations - Allocated == !CallerBuffer);
    HOST_CHECK(CallerBuffer == ((PUCHAR)Transfer->List >= Transfer->CallerBuffer &&
                                (PUCHAR)Transfer->List < Transfer->CallerBuffer + sizeof(Transfer->CallerBuffer)));
    HOST_CHECK_MSG(!ChannelIsFree(Transfer->Adapter), "%s: the channel is free before the caller frees it", Transfer->Kind->Name);
    Operations->FreeAdapterObject(Transfer->Adapter, DeallocateObjectKeepRegisters);
    HOST_CHECK(ChannelIsFree(Transfer->Adapter));
}

static VOID MapExtended(TRANSFER *Transfer)
{
    PSCATTER_GATHER_LIST List = (PSCATTER_GATHER_LIST)Transfer->ListBuffer;
    ULONG Mapped = Transfer->Length, Offset;
    PMDL Mdl = FindMdl(Transfer, Transfer->Offset, &Offset);
    ULONG InMdl = min(Transfer->Length, Mdl->ByteCount - Offset);

    GetRegisters(Transfer);
    HOST_CHECK(Transfer->Adapter->DmaOperations->MapTransferEx(Transfer->Adapter, &Transfer->Buffer.Chunks[0].Mdl, Transfer->Base,
                                                              Transfer->Offset, 0, &Mapped, Transfer->WriteToDevice, List,
                                                              sizeof(Transfer->ListBuffer), NULL, NULL) == STATUS_SUCCESS);
    if (Transfer->Kind->ScatterGather)
        HOST_CHECK_MSG(Mapped == Transfer->Length, "%s: %#x bytes of %#x mapped", Transfer->Kind->Name, Mapped, Transfer->Length);
    else
        HOST_CHECK_MSG(Mapped == InMdl, "%s: %#x bytes mapped, the first MDL has %#x", Transfer->Kind->Name, Mapped, InMdl);
    Transfer->Length = Mapped;
    Transfer->List = List;
}

static VOID FinishExtended(TRANSFER *Transfer)
{
    HOST_CHECK(RunDevice(Transfer, Transfer->List, Transfer->Offset) == Transfer->Offset + Transfer->Length);
    HOST_CHECK(Transfer->Adapter->DmaOperations->FlushAdapterBuffersEx(Transfer->Adapter, &Transfer->Buffer.Chunks[0].Mdl,
                                                                      Transfer->Base, Transfer->Offset, Transfer->Length,
                                                                      Transfer->WriteToDevice) == STATUS_SUCCESS);
    if (!Transfer->WriteToDevice)
        CheckBuffer(Transfer, Transfer->Length);
    GiveRegistersBack(Transfer);
}

/* Two transfers are under way at the same time, and the map buffers are full of other bytes before each of them */
static VOID RunTransfers(ULONG Kind, ULONG ChunkCount, VOID (*Map)(TRANSFER *), VOID (*Finish)(TRANSFER *))
{
    static TRANSFER Transfers[2];
    PDMA_ADAPTER Adapters[2];
    DEVICE_DESCRIPTION Description;
    ULONG Round, i;

    InitializeDma();
    for (i = 0; i < 2; i++)
    {
        if (Kinds[Kind].System)
        {
            Description = SystemDescription(1 + i, 15 * PAGE_SIZE);
        }
        else
        {
            Description = MasterDescription(Kinds[Kind].Bits, Kinds[Kind].ScatterGather, 15 * PAGE_SIZE);
            if (Kinds[Kind].Bits == 24 && Kinds[Kind].ScatterGather)
            {
                Description.Version = DEVICE_DESCRIPTION_VERSION3;
                Description.DmaAddressWidth = 24;
            }
        }
        Adapters[i] = GetAdapter(Description, NULL);
    }

    HostIrql = DISPATCH_LEVEL;
    for (Round = 0; Round < 300 && HostCheckFailures < 8; Round++)
    {
        PageCount = 0;
        for (i = 0; i < BlockCount; i++)
        {
            if (Blocks[i].Virtual)
                memset(Blocks[i].Virtual, 0xCC, Blocks[i].Bytes);
        }
        for (i = 0; i < 2; i++)
            CreateTransfer(&Transfers[i], &Kinds[Kind], Adapters[i], Random(2), ChunkCount);
        for (i = 0; i < 2; i++)
            Map(&Transfers[i]);
        for (i = 0; i < 2; i++)
            Finish(&Transfers[i]);
        for (i = 0; i < 2; i++)
            DeleteTransfer(&Transfers[i]);
    }
    HOST_CHECK(ChannelIsFree(Adapters[0]) && ChannelIsFree(Adapters[1]));
}

static ULONG CurrentKind;

static VOID TestSimple(VOID)
{
    RunTransfers(CurrentKind, 1, MapSimple, FinishSimple);
}

static VOID TestList(VOID)
{
    RunTransfers(CurrentKind, 1, MapList, FinishList);
}

static VOID TestListOfChain(VOID)
{
    RunTransfers(CurrentKind, CHUNKS, MapList, FinishList);
}

static VOID TestSynchronousList(VOID)
{
    RunTransfers(CurrentKind, 1, MapSynchronous, FinishList);
}

static VOID TestSynchronousListOfChain(VOID)
{
    RunTransfers(CurrentKind, CHUNKS, MapSynchronous, FinishList);
}

static VOID TestExtended(VOID)
{
    RunTransfers(CurrentKind, 1, MapExtended, FinishExtended);
}

static VOID TestExtendedChain(VOID)
{
    RunTransfers(CurrentKind, CHUNKS, MapExtended, FinishExtended);
}

/* One page below 16 MB, then one above 4 GB, and so on */
static VOID DescribePages(BUFFER *Buffer, const PFN_NUMBER *Numbers, ULONG Count)
{
    CHUNK *Chunk = &Buffer->Chunks[0];
    ULONG i;

    memset(Buffer, 0, sizeof(*Buffer));
    Buffer->ChunkCount = 1;
    Buffer->Bytes = Count * PAGE_SIZE;
    Chunk->Pages = Count;
    Chunk->Memory = aligned_alloc(PAGE_SIZE, Count * PAGE_SIZE);
    memset(Chunk->Memory, 0x11, Count * PAGE_SIZE);
    Chunk->Mdl.StartVa = (PVOID)(ULONG_PTR)0x10000000;
    Chunk->Mdl.ByteCount = Count * PAGE_SIZE;
    Chunk->Mdl.MappedSystemVa = Chunk->Memory;
    Chunk->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA | MDL_PAGES_LOCKED;
    PageCount = 0;
    for (i = 0; i < Count; i++)
    {
        MmGetMdlPfnArray(&Chunk->Mdl)[i] = Numbers[i];
        Pages[PageCount].Page = Numbers[i];
        Pages[PageCount++].Virtual = Chunk->Memory + i * PAGE_SIZE;
    }
}

static VOID CheckRun(PCSTR Name, PDMA_ADAPTER Adapter, const PFN_NUMBER *Numbers, ULONG Count, ULONG Expected)
{
    ULONG Length = Count * PAGE_SIZE;
    PHYSICAL_ADDRESS Address;
    BUFFER Buffer;

    DescribePages(&Buffer, Numbers, Count);
    Address = IoMapTransfer((PADAPTER_OBJECT)Adapter, &Buffer.Chunks[0].Mdl, NULL,
                            MmGetMdlVirtualAddress(&Buffer.Chunks[0].Mdl), &Length, TRUE);
    HOST_CHECK_MSG(Length == Expected * PAGE_SIZE && Address.QuadPart == (LONGLONG)Numbers[0] << PAGE_SHIFT, "%s: %#x bytes at %#llx",
                   Name, Length, Address.QuadPart);
    DeleteBuffer(&Buffer);
}

static VOID TestWithoutRegisters(VOID)
{
    static const PFN_NUMBER Adjacent[] = {0x4000E, 0x4000F, 0x40010, 0x40011}, Broken[] = {0x500, 0x501, 0x503, 0x504};
    static const PFN_NUMBER Backwards[] = {0x501, 0x500}, Limit[] = {0xFFFFE, 0xFFFFF, 0x100000, 0x100001};
    PDMA_ADAPTER Adapter;

    InitializeDma();
    Adapter = GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), NULL);
    CheckRun("adjacent", Adapter, Adjacent, 4, 4);
    CheckRun("broken", Adapter, Broken, 4, 2);
    CheckRun("backwards", Adapter, Backwards, 2, 1);
    CheckRun("across 4 GB", Adapter, Limit, 4, 2);
    CheckRun("no adapter", NULL, Broken, 4, 2);
}

/* A bus master is not bound to 64 KB */
static VOID TestMasterBoundary(VOID)
{
    static const PFN_NUMBER Adjacent[] = {0x90E, 0x90F, 0x910, 0x911};
    TRANSFER Transfer = {.Registers = 4};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    ULONG Length = 4 * PAGE_SIZE, Kind;
    PHYSICAL_ADDRESS Address;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, Adjacent, 4);
    for (Kind = 1; Kind < RTL_NUMBER_OF(Kinds) - 1; Kind++)
    {
        Transfer.Kind = &Kinds[Kind];
        Transfer.Calls = 0;
        Transfer.Adapter = GetAdapter(MasterDescription(Kinds[Kind].Bits, Kinds[Kind].ScatterGather, 15 * PAGE_SIZE), NULL);
        GetRegisters(&Transfer);
        Length = 4 * PAGE_SIZE;
        Address = IoMapTransfer((PADAPTER_OBJECT)Transfer.Adapter, Mdl, Transfer.Base, MmGetMdlVirtualAddress(Mdl), &Length, FALSE);
        HOST_CHECK_MSG(Length == 4 * PAGE_SIZE && Address.QuadPart == 0x90E000, "%s: %#x bytes at %#llx", Kinds[Kind].Name, Length,
                       Address.QuadPart);
        GiveRegistersBack(&Transfer);
    }
}

static VOID TestNothingToDo(VOID)
{
    static const PFN_NUMBER Numbers[] = {0x180000, 0x180001};
    DEVICE_DESCRIPTION Description = SystemDescription(2, 15 * PAGE_SIZE);
    TRANSFER Transfer = {.Registers = 2, .Kind = &Kinds[6]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PSCATTER_GATHER_LIST List = (PSCATTER_GATHER_LIST)Transfer.ListBuffer;
    PDMA_OPERATIONS Operations;
    ULONG Length = 0;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, Numbers, 2);
    Transfer.Adapter = GetAdapter(Description, NULL);
    Operations = Transfer.Adapter->DmaOperations;
    GetRegisters(&Transfer);

    PortWriteCount = 0;
    Operations->MapTransfer(Transfer.Adapter, Mdl, Transfer.Base, MmGetMdlVirtualAddress(Mdl), &Length, TRUE);
    HOST_CHECK_MSG(!Length && !PortWriteCount, "an empty transfer writes %u ports", PortWriteCount);
    HOST_CHECK(Operations->FlushAdapterBuffers(Transfer.Adapter, Mdl, Transfer.Base, MmGetMdlVirtualAddress(Mdl), 0, FALSE));
    HOST_CHECK_MSG(!PortWriteCount, "an empty flush writes %u ports", PortWriteCount);

    List->NumberOfElements = 7;
    HOST_CHECK(Operations->MapTransferEx(Transfer.Adapter, Mdl, Transfer.Base, 0, 0, &Length, TRUE, List, sizeof(Transfer.ListBuffer),
                                         NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!List->NumberOfElements && !Length && !PortWriteCount);
    HOST_CHECK(Operations->FlushAdapterBuffersEx(Transfer.Adapter, NULL, Transfer.Base, 0, 0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!PortWriteCount);
    GiveRegistersBack(&Transfer);

    HOST_CHECK(IoFlushAdapterBuffers((PADAPTER_OBJECT)Transfer.Adapter, Mdl, NULL, MmGetMdlVirtualAddress(Mdl), PAGE_SIZE, FALSE));
    HOST_CHECK_MSG(PortWriteCount == 1, "a flush without registers writes %u ports", PortWriteCount);
}

static VOID TestExtendedParameters(VOID)
{
    static const PFN_NUMBER Numbers[] = {0x180000, 0x180002, 0x180004, 0x180006};
    TRANSFER Transfer = {.Registers = 4, .Kind = &Kinds[1]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PSCATTER_GATHER_LIST List = (PSCATTER_GATHER_LIST)Transfer.ListBuffer;
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Free;
    ULONG Length, First;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, Numbers, 4);
    Transfer.Adapter = GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    Free = GetAdapter(MasterDescription(64, TRUE, 15 * PAGE_SIZE), NULL);
    Operations = Transfer.Adapter->DmaOperations;
    GetRegisters(&Transfer);

#define MAP(Mdl, Offset, List, Size, Routine) \
    (Length = 4 * PAGE_SIZE, \
     Operations->MapTransferEx(Transfer.Adapter, Mdl, Transfer.Base, Offset, 0, &Length, FALSE, List, Size, Routine, NULL))
    HOST_CHECK(MAP(NULL, 0, List, sizeof(Transfer.ListBuffer), NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(MAP(Mdl, 4 * PAGE_SIZE, List, sizeof(Transfer.ListBuffer), NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(MAP(Mdl, 0, NULL, 0, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(MAP(Mdl, 0, List, FIELD_OFFSET(SCATTER_GATHER_LIST, Elements[1]) - 1, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(MAP(Mdl, 0, List, sizeof(Transfer.ListBuffer), (PDMA_COMPLETION_ROUTINE)Operations) == STATUS_NOT_SUPPORTED);

    /* Pages that the device cannot reach are one element, and a flush starts again with the first register */
    HOST_CHECK(MAP(Mdl, 0, List, FIELD_OFFSET(SCATTER_GATHER_LIST, Elements[2]), NULL) == STATUS_SUCCESS);
    First = List->Elements[0].Address.LowPart;
    HOST_CHECK(Length == 4 * PAGE_SIZE && List->NumberOfElements == 1 && List->Elements[0].Length == 4 * PAGE_SIZE);
    HOST_CHECK(Operations->FlushAdapterBuffersEx(Transfer.Adapter, Mdl, Transfer.Base, 0, 4 * PAGE_SIZE, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(MAP(Mdl, 0, List, sizeof(Transfer.ListBuffer), NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(List->Elements[0].Address.LowPart == First, "a flush does not reset the registers");

    HOST_CHECK(Operations->FlushAdapterBuffersEx(Transfer.Adapter, NULL, Transfer.Base, 0, PAGE_SIZE, FALSE) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Operations->FlushAdapterBuffersEx(Transfer.Adapter, Mdl, Transfer.Base, 4 * PAGE_SIZE, 1, FALSE) ==
               STATUS_INVALID_PARAMETER);
    HOST_CHECK(Operations->FlushAdapterBuffersEx(Transfer.Adapter, Mdl, NULL, 0, PAGE_SIZE, FALSE) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Operations->FlushAdapterBuffersEx(Free, Mdl, NULL, 0, PAGE_SIZE, FALSE) == STATUS_SUCCESS);

    Transfer.Adapter = Free;
    Transfer.Base = NULL;
    HOST_CHECK(MAP(Mdl, 0, List, FIELD_OFFSET(SCATTER_GATHER_LIST, Elements[2]), NULL) == STATUS_SUCCESS);
    HOST_CHECK(Length == 2 * PAGE_SIZE && List->NumberOfElements == 2 && List->Elements[1].Address.QuadPart == 0x180002000);
}

static VOID TestListParameters(VOID)
{
    static const KIND Kind = {"list", 32, TRUE, FALSE, 4 * GB - 1};
    static TRANSFER Transfer;
    UCHAR Buffer[1024];
    PSCATTER_GATHER_LIST Result = (PSCATTER_GATHER_LIST)1;
    ULONG Allocated, Freed, Size, Registers;
    PDMA_OPERATIONS Operations;
    PADAPTER_OBJECT Adapter;
    PMDL Mdl, Second;
    PUCHAR Va;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 2 * PAGE_SIZE), NULL);
    Operations = ((PDMA_ADAPTER)Adapter)->DmaOperations;
    Operations->InitializeDmaTransferContext((PDMA_ADAPTER)Adapter, Context);
    HostIrql = DISPATCH_LEVEL;
    Transfer.Kind = &Kind;
    Transfer.Adapter = (PDMA_ADAPTER)Adapter;
    CreateBuffer(&Transfer.Buffer, 2, 1);
    Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    Second = Mdl->Next;
    Va = MmGetMdlVirtualAddress(Mdl);

    HOST_CHECK(HalCalculateScatterGatherListSize(Adapter, Mdl, Va, Transfer.Buffer.Bytes + 1, &Size, &Registers) ==
               STATUS_INVALID_PARAMETER);
#define GET(Mdl, Va, Length) HalGetScatterGatherList(Adapter, &Transfer.Device, Mdl, Va, Length, ListIsReady, &Transfer, TRUE)
    HOST_CHECK(GET(Mdl, Va, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(GET(Mdl, Va - 1, 1) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(GET(Mdl, Va, Transfer.Buffer.Bytes + 1) == STATUS_INVALID_PARAMETER);
#define BUILD(Mdl, Offset, Routine, Completion) \
    Operations->BuildScatterGatherListEx((PDMA_ADAPTER)Adapter, &Transfer.Device, Context, Mdl, Offset, 1, 0, Routine, &Transfer, TRUE, \
                                         Buffer, sizeof(Buffer), Completion, NULL, NULL)
    HOST_CHECK(BUILD(Mdl, Transfer.Buffer.Bytes, ListIsReady, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(BUILD(NULL, 0, ListIsReady, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(BUILD(Mdl, 0, NULL, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(BUILD(Mdl, 0, ListIsReady, (PDMA_COMPLETION_ROUTINE)Operations) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!Transfer.Calls && ChannelIsFree((PDMA_ADAPTER)Adapter));

    /* The address lies in the second MDL of the chain */
    HOST_CHECK(GET(Mdl, MmGetMdlVirtualAddress(Second), 1) == STATUS_SUCCESS && Transfer.Calls == 1);
    HOST_CHECK(Transfer.List->NumberOfElements == 1 && Transfer.List->Elements[0].Length == 1);
    Operations->PutScatterGatherList((PDMA_ADAPTER)Adapter, Transfer.List, TRUE);

    HOST_CHECK(Operations->GetScatterGatherListEx((PDMA_ADAPTER)Adapter, &Transfer.Device, Context, Mdl, Mdl->ByteCount, 1, 0, ListIsReady,
                                                  &Transfer, TRUE, NULL, NULL, &Result) == STATUS_SUCCESS);
    HOST_CHECK(Transfer.Calls == 2 && Result == Transfer.List && Transfer.List->NumberOfElements == 1);
    Operations->PutScatterGatherList((PDMA_ADAPTER)Adapter, Transfer.List, TRUE);

    /* More pages than the adapter may have registers */
    DeleteBuffer(&Transfer.Buffer);
    {
        static const PFN_NUMBER Numbers[] = {0x180000, 0x180002, 0x180004, 0x180006};

        DescribePages(&Transfer.Buffer, Numbers, 4);
    }
    Allocated = HostPoolAllocations;
    Freed = HostPoolFrees;
    HOST_CHECK(GET(Mdl, MmGetMdlVirtualAddress(Mdl), 4 * PAGE_SIZE) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Transfer.Calls == 2 && HostPoolAllocations - Allocated == 1 && HostPoolFrees - Freed == 1);
    HOST_CHECK(ChannelIsFree((PDMA_ADAPTER)Adapter));
}

#define BUILD_NOW(Flags, Routine, Buffer, Size, Result) \
    Operations->BuildScatterGatherListEx(Adapter, &Transfer.Device, Context, Mdl, 0, 4 * PAGE_SIZE, Flags, Routine, &Transfer, FALSE, \
                                         Buffer, Size, NULL, NULL, Result)
#define GET_NOW(Flags, Routine, Result) \
    Operations->GetScatterGatherListEx(Adapter, &Transfer.Device, Context, Mdl, 0, 4 * PAGE_SIZE, Flags, Routine, &Transfer, FALSE, \
                                       NULL, NULL, Result)
static const PFN_NUMBER FarPages[] = {0x180000, 0x180002, 0x40000, 0x40001};

static VOID TestSynchronousParameters(VOID)
{
    static TRANSFER Transfer = {.Kind = &Kinds[1]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PSCATTER_GATHER_LIST List = NULL;
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter;
    ULONG Allocated, Freed;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, FarPages, 4);
    Adapter = Transfer.Adapter = GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;
    Operations->InitializeDmaTransferContext(Adapter, Context);
    Allocated = HostPoolAllocations;
    Freed = HostPoolFrees;

    HOST_CHECK(BUILD_NOW(0, NULL, Transfer.CallerBuffer, 2048, &List) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(BUILD_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, Transfer.CallerBuffer, 2048, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(BUILD_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, NULL, 0, &List) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(BUILD_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, Transfer.CallerBuffer, 64, &List) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(GET_NOW(0, NULL, &List) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(GET_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Operations->GetScatterGatherListEx(Adapter, &Transfer.Device, NULL, Mdl, 0, PAGE_SIZE, 0, ListIsReady, &Transfer, FALSE,
                                                  NULL, NULL, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!List && !Transfer.Calls && ChannelIsFree(Adapter));
    HOST_CHECK(HostPoolAllocations == Allocated);

    HostPoolFailAfter = 0;
    HOST_CHECK(GET_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, &List) == STATUS_INSUFFICIENT_RESOURCES && !List);
    HostPoolFailAfter = -1;
    HOST_CHECK(ChannelIsFree(Adapter));

    /* With a routine the channel is free after it, and the caller gets the same list */
    HOST_CHECK(GET_NOW(DMA_SYNCHRONOUS_CALLBACK, ListIsReady, &List) == STATUS_SUCCESS);
    HOST_CHECK(Transfer.Calls == 1 && List && List == Transfer.List && ChannelIsFree(Adapter));
    if (List)
        Operations->PutScatterGatherList(Adapter, List, FALSE);
    HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed);
}

static VOID TestSynchronousBusy(VOID)
{
    static TRANSFER Transfer = {.Kind = &Kinds[1]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PSCATTER_GATHER_LIST List = (PSCATTER_GATHER_LIST)1, First = NULL, Second = NULL;
    PDMA_OPERATIONS Operations;
    ULONG Allocated, Freed, Contiguous;
    PDMA_ADAPTER Adapter;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, FarPages, 4);
    Adapter = Transfer.Adapter = GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;
    Operations->InitializeDmaTransferContext(Adapter, Context);
    Allocated = HostPoolAllocations;
    Freed = HostPoolFrees;

    /* The channel is held by the first list until the caller frees it */
    HOST_CHECK(BUILD_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, Transfer.CallerBuffer, 2048, &First) == STATUS_SUCCESS && First);
    HOST_CHECK(GET_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, &List) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(!List, "a refused request leaves the list %p", List);
    HOST_CHECK(GET_NOW(DMA_SYNCHRONOUS_CALLBACK, ListIsReady, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(GET_NOW(0, ListIsReady, NULL) == STATUS_SUCCESS && !Transfer.Calls);
    Operations->FreeAdapterObject(Adapter, DeallocateObjectKeepRegisters);
    HOST_CHECK_MSG(Transfer.Calls == 1, "%u of one waiting requests got the channel", Transfer.Calls);
    if (Transfer.Calls)
        Operations->PutScatterGatherList(Adapter, Transfer.List, FALSE);

    /* The next list may come before the first one is given back */
    HOST_CHECK(GET_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, &Second) == STATUS_SUCCESS && Second && Second != First);
    Operations->FreeAdapterObject(Adapter, DeallocateObjectKeepRegisters);
    if (First)
        Operations->PutScatterGatherList(Adapter, First, FALSE);
    if (Second)
        Operations->PutScatterGatherList(Adapter, Second, FALSE);
    HOST_CHECK(ChannelIsFree(Adapter));
    HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed);

    /* No registers are left: the request does not wait for them */
    Contiguous = 0;
    ContiguousFailAfter = 0;
    while (GET_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, &List) == STATUS_SUCCESS && Contiguous < 1000)
    {
        Operations->FreeAdapterObject(Adapter, DeallocateObjectKeepRegisters);
        Contiguous++;
    }
    HOST_CHECK_MSG(Contiguous && Contiguous < 1000, "%u lists", Contiguous);
    HOST_CHECK(!List && ChannelIsFree(Adapter));
}

static ULONG Unmapped;

VOID NTAPI MmUnmapLockedPages(PVOID BaseAddress, PMDL Mdl)
{
    HOST_CHECK(BaseAddress == Mdl->MappedSystemVa && (Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA));
    Mdl->MdlFlags &= ~MDL_MAPPED_TO_SYSTEM_VA;
    Unmapped++;
}

static VOID CheckMappedMdl(PSCATTER_GATHER_LIST List, PMDL Mdl)
{
    ULONG i, Page;

    for (i = 0; i < List->NumberOfElements && Mdl; i++, Mdl = Mdl->Next)
    {
        ULONGLONG Address = List->Elements[i].Address.QuadPart;

        HOST_CHECK(MmGetMdlByteCount(Mdl) == List->Elements[i].Length && MmGetMdlByteOffset(Mdl) == BYTE_OFFSET(Address));
        HOST_CHECK((Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL)) == MDL_PAGES_LOCKED);
        for (Page = 0; Page < BYTES_TO_PAGES(BYTE_OFFSET(Address) + List->Elements[i].Length); Page++)
            HOST_CHECK(MmGetMdlPfnArray(Mdl)[Page] == (Address >> PAGE_SHIFT) + Page);
    }
    HOST_CHECK_MSG(i == List->NumberOfElements && !Mdl, "%u of %u elements have an MDL", i, List->NumberOfElements);
}

static VOID TestMdlOfList(VOID)
{
    static TRANSFER Transfer = {.Kind = &Kinds[1]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl, Mapped, Again;
    PSCATTER_GATHER_LIST List = NULL;
    PDMA_OPERATIONS Operations;
    ULONG Allocated, Freed, Bits, Fail;
    PDMA_ADAPTER Adapter;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, FarPages, 4);
    for (Bits = 64; Bits >= 32; Bits -= 32)
    {
        Adapter = Transfer.Adapter = GetAdapter(MasterDescription(Bits, TRUE, 15 * PAGE_SIZE), NULL);
        Operations = Adapter->DmaOperations;
        Operations->InitializeDmaTransferContext(Adapter, Context);
        Allocated = HostPoolAllocations;
        Freed = HostPoolFrees;
        Unmapped = 0;
        if (GET_NOW(DMA_SYNCHRONOUS_CALLBACK, NULL, &List) != STATUS_SUCCESS)
            HostFail("no list");
        Operations->FreeAdapterObject(Adapter, DeallocateObjectKeepRegisters);
        HOST_CHECK(Operations->BuildMdlFromScatterGatherList(Adapter, List, NULL, &Mapped) == STATUS_INVALID_PARAMETER);

        if (Bits == 64)
        {
            /* The device works in the buffer itself */
            Mapped = NULL;
            HOST_CHECK(Operations->BuildMdlFromScatterGatherList(Adapter, List, Mdl, &Mapped) == STATUS_SUCCESS && Mapped == Mdl);
            Operations->PutScatterGatherList(Adapter, List, FALSE);
            HOST_CHECK(HostPoolAllocations - Allocated == 1 && HostPoolFrees - Freed == 1);
            continue;
        }

        HOST_CHECK(List->NumberOfElements >= 2);
        for (Fail = 0; Fail < List->NumberOfElements; Fail++)
        {
            HostPoolFailAfter = Fail;
            HOST_CHECK(Operations->BuildMdlFromScatterGatherList(Adapter, List, Mdl, &Mapped) == STATUS_INSUFFICIENT_RESOURCES);
            HostPoolFailAfter = -1;
            HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed + 1);
        }

        Mapped = Again = NULL;
        HOST_CHECK(Operations->BuildMdlFromScatterGatherList(Adapter, List, Mdl, &Mapped) == STATUS_SUCCESS);
        if (!Mapped || Mapped == Mdl)
            HostFail("the list has no MDL of its own");
        CheckMappedMdl(List, Mapped);
        HOST_CHECK(Operations->BuildMdlFromScatterGatherList(Adapter, List, Mdl, &Again) == STATUS_SUCCESS && Again == Mapped);

        /* A driver has mapped one part; it goes together with the list */
        Mapped->MappedSystemVa = &Transfer;
        Mapped->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
        Operations->PutScatterGatherList(Adapter, List, FALSE);
        HOST_CHECK_MSG(Unmapped == 1, "%u parts unmapped", Unmapped);
        HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed);
    }
}

static VOID CheckRead(PCSTR Name, ULONG Kind, const PFN_NUMBER *Numbers, ULONG Count)
{
    TRANSFER Transfer = {.Registers = Count, .Kind = &Kinds[Kind]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PDMA_OPERATIONS Operations;
    ULONG Done, Length, i;

    HostIrql = PASSIVE_LEVEL;
    Transfer.Adapter = GetAdapter(MasterDescription(Kinds[Kind].Bits, Kinds[Kind].ScatterGather, 15 * PAGE_SIZE), NULL);
    Operations = Transfer.Adapter->DmaOperations;
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, Numbers, Count);
    GetRegisters(&Transfer);
    for (i = 0; i < Count; i++)
        memset(PhysicalByte(MmGetPhysicalAddress(((PROS_MAP_REGISTER_ENTRY)((ULONG_PTR)Transfer.Base & ~(ULONG_PTR)1))[i].VirtualAddress).QuadPart),
               0xCC, PAGE_SIZE);
    for (Done = 0; Done < Count * PAGE_SIZE; Done += Length)
    {
        PHYSICAL_ADDRESS Address;

        Length = Count * PAGE_SIZE - Done;
        Address = Operations->MapTransfer(Transfer.Adapter, Mdl, Transfer.Base, (PUCHAR)MmGetMdlVirtualAddress(Mdl) + Done, &Length,
                                          FALSE);
        for (i = 0; i < Length; i += PAGE_SIZE)
            memset(PhysicalByte(Address.QuadPart + i), 0x20 + (Done + i) / PAGE_SIZE, PAGE_SIZE);
    }
    Operations->FlushAdapterBuffers(Transfer.Adapter, Mdl, Transfer.Base, MmGetMdlVirtualAddress(Mdl), Count * PAGE_SIZE, FALSE);
    for (i = 0; i < Count; i++)
        HOST_CHECK_MSG(((PUCHAR)Mdl->MappedSystemVa)[i * PAGE_SIZE] == 0x20 + i, "%s: page %u has %#x", Name, i,
                       ((PUCHAR)Mdl->MappedSystemVa)[i * PAGE_SIZE]);
    GiveRegistersBack(&Transfer);
    DeleteBuffer(&Transfer.Buffer);
}

/* Only the pages that went through map buffers come from there */
static VOID TestFlushCopies(VOID)
{
    static const PFN_NUMBER Near[] = {0x920, 0x921}, NearFar[] = {0x920, 0x180000}, FarNear[] = {0x180000, 0x920};

    InitializeDma();
    CheckRead("one piece, reached directly", 4, Near, 2);
    CheckRead("one piece, near and far", 4, NearFar, 2);
    CheckRead("scatter/gather, reached directly", 1, Near, 2);
    CheckRead("scatter/gather, near and far", 1, NearFar, 2);
    CheckRead("scatter/gather, far and near", 1, FarNear, 2);
}

/* Two MDLs of one far page each */
static VOID CheckChain(ULONG Kind)
{
    static const PFN_NUMBER Numbers[] = {0x180000}, Others[] = {0x180002};
    static TRANSFER Transfer;
    static BUFFER Second;
    PSCATTER_GATHER_LIST List = (PSCATTER_GATHER_LIST)Transfer.ListBuffer;
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PDMA_OPERATIONS Operations;
    ULONG Length = 2 * PAGE_SIZE, i;

    InitializeDma();
    Transfer.Kind = &Kinds[Kind];
    Transfer.Registers = 2;
    Transfer.Adapter = GetAdapter(MasterDescription(Kinds[Kind].Bits, Kinds[Kind].ScatterGather, 15 * PAGE_SIZE), NULL);
    Operations = Transfer.Adapter->DmaOperations;
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Second, Others, 1);
    DescribePages(&Transfer.Buffer, Numbers, 1);
    Mdl->Next = &Second.Chunks[0].Mdl;
    GetRegisters(&Transfer);
    HOST_CHECK(Operations->MapTransferEx(Transfer.Adapter, Mdl, Transfer.Base, 0, 0, &Length, FALSE, List,
                                         sizeof(Transfer.ListBuffer), NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Length == (Kinds[Kind].ScatterGather ? 2 : 1) * PAGE_SIZE);
    for (i = 0; i < Length; i += PAGE_SIZE)
        memset(PhysicalByte(List->Elements[0].Address.QuadPart + i), 0x20 + i / PAGE_SIZE, PAGE_SIZE);
    HOST_CHECK(Operations->FlushAdapterBuffersEx(Transfer.Adapter, Mdl, Transfer.Base, 0, Length, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(*(PUCHAR)Mdl->MappedSystemVa == 0x20);
    if (Length > PAGE_SIZE)
        HOST_CHECK_MSG(*(PUCHAR)Second.Chunks[0].Mdl.MappedSystemVa == 0x21, "the second MDL gets %#x",
                       *(PUCHAR)Second.Chunks[0].Mdl.MappedSystemVa);
    GiveRegistersBack(&Transfer);
}

static VOID TestChain(VOID)
{
    CheckChain(1);
}

static VOID TestChainOnePiece(VOID)
{
    CheckChain(4);
}

/* A map in two calls uses the registers one after the other */
static VOID TestRegistersInOrder(VOID)
{
    static const PFN_NUMBER Numbers[] = {0x180000, 0x500, 0x180004, 0x180006};
    TRANSFER Transfer = {.Registers = 4, .Kind = &Kinds[1]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PUCHAR Va = MmGetMdlVirtualAddress(Mdl);
    PHYSICAL_ADDRESS First, Second, Third;
    ULONG Length = 4 * PAGE_SIZE;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, Numbers, 4);
    Va = MmGetMdlVirtualAddress(Mdl);
    Transfer.Adapter = GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    GetRegisters(&Transfer);
    First = IoMapTransfer((PADAPTER_OBJECT)Transfer.Adapter, Mdl, Transfer.Base, Va, &Length, FALSE);
    HOST_CHECK(Length == PAGE_SIZE);
    Length = 3 * PAGE_SIZE;
    Second = IoMapTransfer((PADAPTER_OBJECT)Transfer.Adapter, Mdl, Transfer.Base, Va + PAGE_SIZE, &Length, FALSE);
    HOST_CHECK(Length == PAGE_SIZE && Second.QuadPart == 0x500000);
    Length = 2 * PAGE_SIZE;
    Third = IoMapTransfer((PADAPTER_OBJECT)Transfer.Adapter, Mdl, Transfer.Base, Va + 2 * PAGE_SIZE, &Length, FALSE);
    HOST_CHECK_MSG(Length == 2 * PAGE_SIZE && Third.QuadPart == First.QuadPart + 2 * PAGE_SIZE, "%#x bytes at %#llx after %#llx",
                   Length, Third.QuadPart, First.QuadPart);
}

static BOOLEAN MappingFails;

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType,
                                         PVOID RequestedAddress, ULONG BugCheckOnFailure, ULONG Priority)
{
    HOST_CHECK(!BugCheckOnFailure && AccessMode == KernelMode);
    if (MappingFails)
        return NULL;
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}

static VOID TestMappingOfBuffer(VOID)
{
    static const PFN_NUMBER Numbers[] = {0x180000, 0x180002};
    TRANSFER Transfer = {.Registers = 2, .Kind = &Kinds[4]};
    PMDL Mdl = &Transfer.Buffer.Chunks[0].Mdl;
    PHYSICAL_ADDRESS Address;
    ULONG Length = 2 * PAGE_SIZE;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    DescribePages(&Transfer.Buffer, Numbers, 2);
    Mdl->MdlFlags = MDL_PAGES_LOCKED;
    Transfer.Adapter = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    GetRegisters(&Transfer);
    Address = IoMapTransfer((PADAPTER_OBJECT)Transfer.Adapter, Mdl, Transfer.Base, MmGetMdlVirtualAddress(Mdl), &Length, TRUE);
    HOST_CHECK(Length == 2 * PAGE_SIZE && *PhysicalByte(Address.QuadPart + PAGE_SIZE) == 0x11);

    Mdl->MdlFlags = MDL_PAGES_LOCKED;
    MappingFails = TRUE;
    EXPECT_BUGCHECK(IoMapTransfer((PADAPTER_OBJECT)Transfer.Adapter, Mdl, Transfer.Base, MmGetMdlVirtualAddress(Mdl), &Length, TRUE));
    HOST_CHECK(BugCheck[0] == HAL_MEMORY_ALLOCATION);
}

int main(void)
{
    static VOID (*const Cases[])(VOID) = {TestSimple, TestList, TestListOfChain, TestSynchronousList, TestSynchronousListOfChain,
                                          TestExtended, TestExtendedChain};
    static const PCSTR Names[] = {"map", "list", "list of a chain", "list at once", "list of a chain at once",
                                   "extended map", "extended map of a chain"};
    CHAR Name[96];
    ULONG i;

    for (CurrentKind = 0; CurrentKind < RTL_NUMBER_OF(Kinds); CurrentKind++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
        {
            snprintf(Name, sizeof(Name), "%s, %s", Kinds[CurrentKind].Name, Names[i]);
            RunCase(Name, Cases[i]);
        }
    }

    RUN_CASE(TestWithoutRegisters);
    RUN_CASE(TestMasterBoundary);
    RUN_CASE(TestNothingToDo);
    RUN_CASE(TestExtendedParameters);
    RUN_CASE(TestListParameters);
    RUN_CASE(TestSynchronousParameters);
    RUN_CASE(TestSynchronousBusy);
    RUN_CASE(TestMdlOfList);
    RUN_CASE(TestFlushCopies);
    RUN_CASE(TestChain);
    RUN_CASE(TestChainOnePiece);
    RUN_CASE(TestRegistersInOrder);
    RUN_CASE(TestMappingOfBuffer);
    return HOST_CHECK_DONE();
}
