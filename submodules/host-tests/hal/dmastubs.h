/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory with physical addresses, objects and ports for the DMA code of the HAL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hal.h>
#include <hostrt.h>
#include <setjmp.h>
#include <sys/wait.h>
#include <unistd.h>

static UCHAR TestReadPort(ULONG_PTR Port);
static VOID TestWritePort(ULONG_PTR Port, UCHAR Value);

#undef READ_PORT_UCHAR
#undef WRITE_PORT_UCHAR
#define READ_PORT_UCHAR(p) TestReadPort((ULONG_PTR)(p))
#define WRITE_PORT_UCHAR(p, v) TestWritePort((ULONG_PTR)(p), v)

#include "hal/halx86/generic/dma.c"
#include "hal/halx86/generic/dmamap.c"
#include "hal/halx86/generic/dmaxfer.c"
#include "hal/halx86/generic/dmaisa.c"
#include "hal/halx86/generic/dmabuf.c"
#include "hal/halx86/generic/dmareq.c"
#include "hal/halx86/generic/dmasg.c"

#define MB 0x100000ULL
#define GB 0x40000000ULL

/* A case runs in a process of its own, so that it starts with an empty HAL and can fail alone */
#define RUN_CASE(Case) RunCase(#Case, Case)

static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Pipe[2], Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(Pipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        exit(write(Pipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }

    close(Pipe[1]);
    waitpid(Child, &Status, 0);
    if (read(Pipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(Pipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

/* Memory: every block has a physical address, and pages that are not adjacent there are not adjacent here */
#define MAXIMUM_BLOCKS 4096

typedef struct
{
    PUCHAR Virtual;
    ULONGLONG Physical;
    SIZE_T Bytes;
    BOOLEAN Contiguous;
    BOOLEAN Mapped;
} TEST_BLOCK;

static TEST_BLOCK Blocks[MAXIMUM_BLOCKS];
static ULONG BlockCount, ContiguousCalls;
static LONG ContiguousFailAfter = -1;
static SIZE_T ContiguousLargest = MAXULONG_PTR;
static ULONGLONG RamSize = 8 * GB;
static ULONGLONG NextLow = 2 * MB, NextMiddle = 64 * MB, NextHigh = 5 * GB;
static struct
{
    ULONGLONG Lowest, Highest, Boundary;
    SIZE_T Bytes;
    ULONG Protect;
} LastContiguous;

static TEST_BLOCK *AddBlock(ULONGLONG Physical, SIZE_T Bytes)
{
    TEST_BLOCK *Block = NULL;
    ULONG i;

    for (i = 0; i < BlockCount && !Block; i++)
    {
        if (!Blocks[i].Virtual)
            Block = &Blocks[i];
    }
    if (!Block)
    {
        if (BlockCount == MAXIMUM_BLOCKS)
            HostFail("too many memory blocks");
        Block = &Blocks[BlockCount++];
    }

    Block->Virtual = aligned_alloc(PAGE_SIZE, ROUND_TO_PAGES(Bytes));
    memset(Block->Virtual, 0xCC, ROUND_TO_PAGES(Bytes));
    Block->Physical = Physical;
    Block->Bytes = Bytes;
    Block->Contiguous = Block->Mapped = FALSE;
    return Block;
}

static VOID RemoveBlock(TEST_BLOCK *Block)
{
    free(Block->Virtual);
    memset(Block, 0, sizeof(*Block));
}

static TEST_BLOCK *FindVirtual(PVOID Address)
{
    ULONG i;

    for (i = 0; i < BlockCount; i++)
    {
        if (Blocks[i].Virtual && (PUCHAR)Address >= Blocks[i].Virtual && (PUCHAR)Address < Blocks[i].Virtual + Blocks[i].Bytes)
            return &Blocks[i];
    }
    return NULL;
}

/* Pages of a buffer that is one piece in virtual memory only */
#define MAXIMUM_PAGES 512

static struct
{
    PUCHAR Virtual;
    PFN_NUMBER Page;
} Pages[MAXIMUM_PAGES];
static ULONG PageCount;

static PUCHAR PhysicalByte(ULONGLONG Address)
{
    ULONG i;

    for (i = 0; i < PageCount; i++)
    {
        if (Pages[i].Page == Address >> PAGE_SHIFT)
            return Pages[i].Virtual + BYTE_OFFSET(Address);
    }
    for (i = 0; i < BlockCount; i++)
    {
        if (Blocks[i].Virtual && Address >= Blocks[i].Physical && Address < Blocks[i].Physical + Blocks[i].Bytes)
            return Blocks[i].Virtual + (Address - Blocks[i].Physical);
    }
    return NULL;
}

static ULONG ContiguousBlocks(VOID)
{
    ULONG Count = 0, i;

    for (i = 0; i < BlockCount; i++)
        Count += Blocks[i].Virtual && Blocks[i].Contiguous;
    return Count;
}

static PVOID AllocateContiguous(SIZE_T Bytes, ULONGLONG Lowest, ULONGLONG Highest, ULONGLONG Boundary, ULONG Protect)
{
    ULONGLONG *Next, Address;
    TEST_BLOCK *Block;

    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        HostFail("contiguous memory at IRQL %u", KeGetCurrentIrql());
    ContiguousCalls++;
    LastContiguous.Lowest = Lowest;
    LastContiguous.Highest = Highest;
    LastContiguous.Boundary = Boundary;
    LastContiguous.Bytes = Bytes;
    LastContiguous.Protect = Protect;

    if (ContiguousFailAfter == 0 || !Bytes || Bytes > ContiguousLargest || (Boundary && Bytes > Boundary))
        return NULL;
    if (ContiguousFailAfter > 0)
        ContiguousFailAfter--;

    Next = Highest < MAXULONG ? &NextLow : (Highest < 5 * GB ? &NextMiddle : &NextHigh);
    Address = max(*Next, ROUND_TO_PAGES(Lowest));
    if (Boundary && Address / Boundary != (Address + Bytes - 1) / Boundary)
        Address = (Address / Boundary + 1) * Boundary;
    if (Address + Bytes - 1 > Highest)
        return NULL;
    *Next = Address + ROUND_TO_PAGES(Bytes);

    Block = AddBlock(Address, Bytes);
    Block->Contiguous = TRUE;
    return Block->Virtual;
}

PVOID NTAPI MmAllocateContiguousNodeMemory(SIZE_T NumberOfBytes, PHYSICAL_ADDRESS LowestAcceptableAddress,
                                           PHYSICAL_ADDRESS HighestAcceptableAddress, PHYSICAL_ADDRESS BoundaryAddressMultiple,
                                           ULONG Protect, NODE_REQUIREMENT PreferredNode)
{
    if (PreferredNode != MM_ANY_NODE_OK)
        return NULL;
    return AllocateContiguous(NumberOfBytes, LowestAcceptableAddress.QuadPart, HighestAcceptableAddress.QuadPart,
                              BoundaryAddressMultiple.QuadPart, Protect);
}

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T NumberOfBytes, PHYSICAL_ADDRESS LowestAcceptableAddress,
                                                   PHYSICAL_ADDRESS HighestAcceptableAddress,
                                                   PHYSICAL_ADDRESS BoundaryAddressMultiple, MEMORY_CACHING_TYPE CacheType)
{
    return AllocateContiguous(NumberOfBytes, LowestAcceptableAddress.QuadPart, HighestAcceptableAddress.QuadPart,
                              BoundaryAddressMultiple.QuadPart,
                              CacheType == MmCached ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE | PAGE_NOCACHE);
}

VOID NTAPI MmFreeContiguousMemory(PVOID BaseAddress)
{
    TEST_BLOCK *Block = FindVirtual(BaseAddress);

    if (!Block || !Block->Contiguous || Block->Virtual != BaseAddress)
        HostFail("%p is no contiguous memory", BaseAddress);
    RemoveBlock(Block);
}

VOID NTAPI MmFreeContiguousMemorySpecifyCache(PVOID BaseAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    TEST_BLOCK *Block = FindVirtual(BaseAddress);

    if (Block && Block->Bytes != NumberOfBytes)
        HostFail("%p has %zu bytes, not %zu", BaseAddress, (size_t)Block->Bytes, (size_t)NumberOfBytes);
    MmFreeContiguousMemory(BaseAddress);
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID BaseAddress)
{
    TEST_BLOCK *Block = FindVirtual(BaseAddress);
    PHYSICAL_ADDRESS Address;

    if (!Block)
        HostFail("%p has no physical address", BaseAddress);
    Address.QuadPart = Block->Physical + ((PUCHAR)BaseAddress - Block->Virtual);
    return Address;
}

static BOOLEAN NoMemoryRanges;

PPHYSICAL_MEMORY_RANGE NTAPI MmGetPhysicalMemoryRanges(VOID)
{
    PPHYSICAL_MEMORY_RANGE Ranges;

    if (NoMemoryRanges)
        return NULL;
    Ranges = ExAllocatePoolWithTag(NonPagedPool, 3 * sizeof(*Ranges), 'tseT');
    if (!Ranges)
        return NULL;
    memset(Ranges, 0, 3 * sizeof(*Ranges));
    Ranges[0].BaseAddress.QuadPart = PAGE_SIZE;
    Ranges[0].NumberOfBytes.QuadPart = min(RamSize, 3 * GB) - PAGE_SIZE;
    if (RamSize > 3 * GB)
    {
        Ranges[1].BaseAddress.QuadPart = 4 * GB;
        Ranges[1].NumberOfBytes.QuadPart = RamSize - 3 * GB;
    }
    return Ranges;
}

static ULONG IoMappings;
static BOOLEAN IoMappingFails;
static VOID (*OnIoMapping)(VOID);

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    TEST_BLOCK *Block;
    VOID (*Hook)(VOID) = OnIoMapping;

    if (IoMappingFails)
        return NULL;
    IoMappings++;
    OnIoMapping = NULL;
    if (Hook)
        Hook();
    Block = AddBlock(PhysicalAddress.QuadPart, NumberOfBytes);
    Block->Mapped = TRUE;
    return Block->Virtual;
}

VOID NTAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes)
{
    TEST_BLOCK *Block = FindVirtual(BaseAddress);

    if (!Block || !Block->Mapped || Block->Bytes != NumberOfBytes)
        HostFail("%p is no mapping of %zu bytes", BaseAddress, (size_t)NumberOfBytes);
    IoMappings--;
    RemoveBlock(Block);
}

static ULONGLONG LoaderBuffer;

ULONG64 NTAPI HalpAllocPhysicalMemory(PLOADER_PARAMETER_BLOCK LoaderBlock, ULONG64 MaxAddress, PFN_NUMBER PageCount,
                                      BOOLEAN Aligned)
{
    HOST_CHECK(MaxAddress == 16 * MB && PageCount == 16 && Aligned);
    return LoaderBuffer;
}

/* Spin locks: how many are held, and what another processor does as soon as one is free */
static ULONG LocksHeld;
static VOID (*OnLockReleased)(VOID);

VOID FASTCALL KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        HostFail("spin lock %p acquired below DISPATCH_LEVEL", SpinLock);
    if (*SpinLock)
        HostFail("spin lock %p acquired while held", SpinLock);
    *SpinLock = 1;
    LocksHeld++;
}

VOID FASTCALL KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock)
{
    VOID (*Hook)(VOID) = OnLockReleased;

    if (!*SpinLock)
        HostFail("spin lock %p released while free", SpinLock);
    *SpinLock = 0;
    LocksHeld--;
    if (Hook && !LocksHeld)
    {
        OnLockReleased = NULL;
        Hook();
    }
}

/* Objects: the memory is gone with the last reference */
#define MAXIMUM_OBJECTS 64

static struct
{
    PVOID Object;
    ULONG Size;
    LONG References;
    BOOLEAN Open;
} Objects[MAXIMUM_OBJECTS];
static ULONG ObjectCount;
static NTSTATUS CreateStatus, InsertStatus;
POBJECT_TYPE NTSYSAPI IoAdapterObjectType;

static ULONG FindObject(PVOID Object)
{
    ULONG i;

    for (i = 0; i < ObjectCount; i++)
    {
        if (Objects[i].Object == Object && Objects[i].References)
            return i;
    }
    HostFail("%p is no object", Object);
}

static ULONG LiveObjects(VOID)
{
    ULONG Count = 0, i;

    for (i = 0; i < ObjectCount; i++)
        Count += Objects[i].References != 0;
    return Count;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    return ++Objects[FindObject(Object)].References;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    ULONG Index = FindObject(Object);

    if (--Objects[Index].References == 0)
    {
        memset(Object, 0xDD, Objects[Index].Size);
        free(Object);
    }
    return Objects[Index].References;
}

NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES ObjectAttributes,
                              KPROCESSOR_MODE AccessMode, PVOID ParseContext, ULONG ObjectSize, ULONG PagedPoolCharge,
                              ULONG NonPagedPoolCharge, PVOID *Object)
{
    HOST_CHECK(ObjectAttributes->Attributes == (OBJ_KERNEL_HANDLE | OBJ_PERMANENT));
    if (!NT_SUCCESS(CreateStatus))
        return CreateStatus;
    if (ObjectCount == MAXIMUM_OBJECTS)
        HostFail("too many objects");
    *Object = malloc(ObjectSize);
    memset(*Object, 0xA5, ObjectSize);
    Objects[ObjectCount].Object = *Object;
    Objects[ObjectCount].Size = ObjectSize;
    Objects[ObjectCount++].References = 1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObInsertObject(PVOID Object, PACCESS_STATE PassedAccessState, ACCESS_MASK DesiredAccess,
                              ULONG ObjectPointerBias, PVOID *NewObject, PHANDLE Handle)
{
    if (!NT_SUCCESS(InsertStatus))
    {
        ObfDereferenceObject(Object);
        return InsertStatus;
    }
    Objects[FindObject(Object)].Open = TRUE;
    *Handle = UlongToHandle(FindObject(Object) + 1);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    ULONG Index = HandleToUlong(Handle) - 1;

    HOST_CHECK(Index < ObjectCount && Objects[Index].Open);
    Objects[Index].Open = FALSE;
    ObfDereferenceObject(Objects[Index].Object);
    return STATUS_SUCCESS;
}

/* The kernel's side */
static HAL_DISPATCH TestDispatchTable;
PHAL_DISPATCH HalDispatchTable = &TestDispatchTable;
ULONG HalpBusType;

NTSTATUS NTAPI IoAllocateAdapterChannel(PADAPTER_OBJECT AdapterObject, PDEVICE_OBJECT DeviceObject, ULONG NumberOfMapRegisters,
                                        PDRIVER_CONTROL ExecutionRoutine, PVOID Context)
{
    PWAIT_CONTEXT_BLOCK Wcb = &DeviceObject->Queue.Wcb;

    Wcb->DeviceObject = DeviceObject;
    Wcb->CurrentIrp = DeviceObject->CurrentIrp;
    Wcb->DeviceContext = Context;
    return HalAllocateAdapterChannel(AdapterObject, Wcb, NumberOfMapRegisters, ExecutionRoutine);
}

/* Ports: the writes in order, and the values that reads get; without any a transfer is at its end */
static struct
{
    USHORT Port;
    UCHAR Value;
} PortWrites[64];
static ULONG PortWriteCount;
static UCHAR PortInput[64];
static ULONG PortInputCount, PortInputRead;
static USHORT PortInputPort;

static VOID TestWritePort(ULONG_PTR Port, UCHAR Value)
{
    if (PortWriteCount < RTL_NUMBER_OF(PortWrites))
    {
        PortWrites[PortWriteCount].Port = (USHORT)Port;
        PortWrites[PortWriteCount].Value = Value;
    }
    PortWriteCount++;
}

static UCHAR TestReadPort(ULONG_PTR Port)
{
    if (!PortInputCount)
        return 0xFF;
    HOST_CHECK(Port == PortInputPort);
    if (PortInputRead == PortInputCount)
        HostFail("port %#x is read too often", (unsigned)Port);
    return PortInput[PortInputRead++];
}

/* A bug check ends the call that caused it */
static jmp_buf BugCheckReturn;
static BOOLEAN BugCheckExpected;
static ULONG_PTR BugCheck[5];

DECLSPEC_NORETURN VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    if (!BugCheckExpected)
        HostFail("bug check %#x (%#lx, %#lx, %#lx, %#lx)", Code, (long)P1, (long)P2, (long)P3, (long)P4);
    BugCheck[0] = Code;
    BugCheck[1] = P1;
    BugCheck[2] = P2;
    BugCheck[3] = P3;
    BugCheck[4] = P4;
    longjmp(BugCheckReturn, 1);
}

#define EXPECT_BUGCHECK(Call) do \
{ \
    memset(BugCheck, 0, sizeof(BugCheck)); \
    BugCheckExpected = TRUE; \
    if (!setjmp(BugCheckReturn)) \
        Call; \
    BugCheckExpected = FALSE; \
} while (0)

/* Adapters */
static DEVICE_DESCRIPTION MasterDescription(ULONG AddressBits, BOOLEAN ScatterGather, ULONG MaximumLength)
{
    DEVICE_DESCRIPTION Description = {0};

    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.ScatterGather = ScatterGather;
    Description.Dma32BitAddresses = AddressBits >= 32;
    Description.Dma64BitAddresses = AddressBits >= 64;
    Description.InterfaceType = PCIBus;
    Description.MaximumLength = MaximumLength;
    return Description;
}

static DEVICE_DESCRIPTION SystemDescription(ULONG Channel, ULONG MaximumLength)
{
    DEVICE_DESCRIPTION Description = {0};

    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.InterfaceType = Isa;
    Description.DmaChannel = Channel;
    Description.DmaWidth = Channel < 4 ? Width8Bits : Width16Bits;
    Description.DmaSpeed = Compatible;
    Description.MaximumLength = MaximumLength;
    return Description;
}

static PDMA_ADAPTER GetAdapter(DEVICE_DESCRIPTION Description, PULONG Registers)
{
    ULONG Count = 0x55;
    PDMA_ADAPTER Adapter = HalGetDmaAdapter(NULL, &Description, &Count);

    if (Registers)
        *Registers = Count;
    return Adapter;
}

static VOID InitializeDma(VOID)
{
    HostIrql = PASSIVE_LEVEL;
    HalpInitDma();
}

/* A channel is free when a request that must not wait gets it */
static BOOLEAN ChannelIsFree(PDMA_ADAPTER Adapter)
{
    UCHAR Context[DMA_TRANSFER_CONTEXT_SIZE_V1];
    static DEVICE_OBJECT Device;
    extern IO_ALLOCATION_ACTION NTAPI ReleaseChannel(PDEVICE_OBJECT, PIRP, PVOID, PVOID);
    KIRQL OldIrql;
    NTSTATUS Status;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Adapter->DmaOperations->InitializeDmaTransferContext(Adapter, Context);
    Status = Adapter->DmaOperations->AllocateAdapterChannelEx(Adapter, &Device, Context, 0, DMA_SYNCHRONOUS_CALLBACK,
                                                              ReleaseChannel, NULL, NULL);
    KeLowerIrql(OldIrql);
    return NT_SUCCESS(Status);
}

IO_ALLOCATION_ACTION NTAPI ReleaseChannel(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    return DeallocateObject;
}
