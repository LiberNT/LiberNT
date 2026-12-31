/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Map register pool of the x86 HAL: growth, parked requests and their adapters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #e); exit(1); } } while (0)
#define ASSERT CHECK
#define VOID void
#define NTAPI
#define IN
#define OUT
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _Acquires_lock_(l)
#define TRUE 1
#define FALSE 0
#define DPRINT(...)
#define PAGE_SIZE 4096u
#define PAGE_SHIFT 12
#define MAXULONG 0xffffffffu
#define BYTES_TO_PAGES(n) (((n) + PAGE_SIZE - 1) >> PAGE_SHIFT)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define MAP_BASE_SW_SG ((ULONG_PTR)1)

typedef void *PVOID, *PDEVICE_OBJECT, *PIRP;
typedef unsigned char BOOLEAN, KIRQL, *PKIRQL;
typedef int NTSTATUS, LONG, *PLONG, KEVENT;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef union
{
    struct
    {
        ULONG LowPart;
        LONG HighPart;
    };
    int64_t QuadPart;
} PHYSICAL_ADDRESS;
typedef struct _LIST_ENTRY
{
    struct _LIST_ENTRY *Flink, *Blink;
} LIST_ENTRY, *PLIST_ENTRY;
typedef struct
{
    BOOLEAN Held;
} KSPIN_LOCK;
typedef struct
{
    LIST_ENTRY DeviceListEntry;
    BOOLEAN Inserted;
} KDEVICE_QUEUE_ENTRY, *PKDEVICE_QUEUE_ENTRY;
typedef struct
{
    LIST_ENTRY DeviceListHead;
    BOOLEAN Busy;
} KDEVICE_QUEUE, *PKDEVICE_QUEUE;
typedef enum
{
    KeepObject = 1,
    DeallocateObject,
    DeallocateObjectKeepRegisters
} IO_ALLOCATION_ACTION;
typedef IO_ALLOCATION_ACTION (*PDRIVER_CONTROL)(PDEVICE_OBJECT, PIRP, PVOID, PVOID);
typedef struct
{
    KDEVICE_QUEUE_ENTRY WaitQueueEntry;
    PDRIVER_CONTROL DeviceRoutine;
    PVOID DeviceContext;
    ULONG NumberOfMapRegisters;
    PDEVICE_OBJECT DeviceObject;
    PIRP CurrentIrp;
} WAIT_CONTEXT_BLOCK, *PWAIT_CONTEXT_BLOCK;
typedef struct
{
    PVOID VirtualAddress;
    PHYSICAL_ADDRESS PhysicalAddress;
    ULONG Counter;
} ROS_MAP_REGISTER_ENTRY, *PROS_MAP_REGISTER_ENTRY;
typedef struct
{
    ULONG SizeOfBitMap;
    PULONG Buffer;
} RTL_BITMAP, *PRTL_BITMAP;
typedef struct _ADAPTER_OBJECT
{
    struct _ADAPTER_OBJECT *MasterAdapter;
    ULONG MapRegistersPerChannel;
    PROS_MAP_REGISTER_ENTRY MapRegisterBase;
    ULONG NumberOfMapRegisters;
    ULONG CommittedMapRegisters;
    PWAIT_CONTEXT_BLOCK CurrentWcb;
    KDEVICE_QUEUE ChannelWaitQueue;
    LIST_ENTRY AdapterQueue;
    KSPIN_LOCK SpinLock;
    PRTL_BITMAP MapRegisters;
    BOOLEAN NeedsMapRegisters;
    BOOLEAN MasterDevice;
    BOOLEAN ScatterGather;
    BOOLEAN Dma32BitAddresses;
    BOOLEAN Dma64BitAddresses;
} ADAPTER_OBJECT, *PADAPTER_OBJECT;
typedef struct
{
    void (*Routine)(PVOID);
    PVOID Parameter;
} WORK_QUEUE_ITEM;

static KIRQL Irql;
static BOOLEAN HalpEisaDma;
static ULONG HalpMapBufferSize;
static PHYSICAL_ADDRESS HalpMapBufferPhysicalAddress;
static BOOLEAN NoMemory;
static ULONG NextPhysical = 0x1000000;
static WORK_QUEUE_ITEM *Work[8];
static ULONG WorkCount;
static ADAPTER_OBJECT FreedMaster;
static PADAPTER_OBJECT Thief;
static ULONG Stolen = MAXULONG;

#define KeGetCurrentIrql() Irql
#define KeWaitForSingleObject(...) CHECK(Irql == PASSIVE_LEVEL)
#define KeSetEvent(...) ((void)0)
#define KfRaiseIrql(New) RaiseIrql(New)
#define KfLowerIrql(Old) (Irql = (Old))
#define NonPagedPool 0
#define MmNonCached 0
#define DelayedWorkQueue 1
#define ExAllocatePoolWithTag(t, n, g) ((void)(g), malloc(n))
#define ExFreePool free
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define KeInitializeSpinLock(l) ((l)->Held = FALSE)
#define ExInitializeWorkItem(w, r, p) ((w)->Routine = (r), (w)->Parameter = (p))
#define ExQueueWorkItem(w, q) QueueWork(w)
#define InterlockedExchange(p, v) __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST)
#define MmUnmapIoSpace(...) ((void)0)
#define MmFreeContiguousMemorySpecifyCache(...) ((void)0)

static void QueueWork(WORK_QUEUE_ITEM *Item)
{
    CHECK(WorkCount < 8);
    Work[WorkCount++] = Item;
}

static KIRQL RaiseIrql(KIRQL New)
{
    KIRQL Old = Irql;

    CHECK(New >= Old);
    Irql = New;
    return Old;
}

static void InitializeListHead(PLIST_ENTRY Head)
{
    Head->Flink = Head->Blink = Head;
}

static BOOLEAN IsListEmpty(PLIST_ENTRY Head)
{
    return Head->Flink == Head;
}

static void InsertBetween(PLIST_ENTRY Previous, PLIST_ENTRY Next, PLIST_ENTRY Entry)
{
    CHECK(Previous->Flink == Next && Next->Blink == Previous);
    CHECK(Entry != Previous && Entry != Next);
    Entry->Flink = Next;
    Entry->Blink = Previous;
    Previous->Flink = Next->Blink = Entry;
}

static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    InsertBetween(Head->Blink, Head, Entry);
}

static void InsertHeadList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    InsertBetween(Head, Head->Flink, Entry);
}

static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    CHECK(Entry != Head && Entry->Blink == Head && Entry->Flink->Blink == Entry);
    Head->Flink = Entry->Flink;
    Entry->Flink->Blink = Head;
    return Entry;
}

static BOOLEAN KeInsertDeviceQueue(PKDEVICE_QUEUE Queue, PKDEVICE_QUEUE_ENTRY Entry)
{
    Entry->Inserted = Queue->Busy;
    if (Queue->Busy)
        InsertTailList(&Queue->DeviceListHead, &Entry->DeviceListEntry);
    Queue->Busy = TRUE;
    return Entry->Inserted;
}

static PKDEVICE_QUEUE_ENTRY KeRemoveDeviceQueue(PKDEVICE_QUEUE Queue)
{
    CHECK(Queue->Busy);
    if (IsListEmpty(&Queue->DeviceListHead))
    {
        Queue->Busy = FALSE;
        return NULL;
    }
    return CONTAINING_RECORD(RemoveHeadList(&Queue->DeviceListHead), KDEVICE_QUEUE_ENTRY, DeviceListEntry);
}

static BOOLEAN RtlTestBit(PRTL_BITMAP Map, ULONG Bit)
{
    CHECK(Bit < Map->SizeOfBitMap);
    return (Map->Buffer[Bit / 32] >> (Bit % 32)) & 1;
}

static void RtlSetBit(PRTL_BITMAP Map, ULONG Bit)
{
    CHECK(Bit < Map->SizeOfBitMap);
    Map->Buffer[Bit / 32] |= 1u << (Bit % 32);
}

static void RtlClearBit(PRTL_BITMAP Map, ULONG Bit)
{
    CHECK(Bit < Map->SizeOfBitMap);
    Map->Buffer[Bit / 32] &= ~(1u << (Bit % 32));
}

static void RtlInitializeBitMap(PRTL_BITMAP Map, PULONG Buffer, ULONG Size)
{
    Map->Buffer = Buffer;
    Map->SizeOfBitMap = Size;
}

static void RtlSetAllBits(PRTL_BITMAP Map)
{
    memset(Map->Buffer, 0xFF, Map->SizeOfBitMap / 8);
}

static void RtlClearBits(PRTL_BITMAP Map, ULONG Bit, ULONG Count)
{
    while (Count--)
        RtlClearBit(Map, Bit++);
}

static BOOLEAN RtlAreBitsSet(PRTL_BITMAP Map, ULONG Bit, ULONG Count)
{
    while (Count--)
    {
        if (!RtlTestBit(Map, Bit++))
            return FALSE;
    }
    return TRUE;
}

static ULONG RtlFindClearBitsAndSet(PRTL_BITMAP Map, ULONG Count, ULONG Hint)
{
    ULONG Bit, Run = 0;

    CHECK(Hint == 0 && Count != 0);
    for (Bit = 0; Bit < Map->SizeOfBitMap; Bit++)
    {
        Run = RtlTestBit(Map, Bit) ? 0 : Run + 1;
        if (Run == Count)
        {
            while (Run--)
                RtlSetBit(Map, Bit - Run);
            return Bit + 1 - Count;
        }
    }
    return MAXULONG;
}

static void AcquireLock(KSPIN_LOCK *Lock, PKIRQL OldIrql)
{
    CHECK(Lock != &FreedMaster.SpinLock);
    CHECK(!Lock->Held);
    Lock->Held = TRUE;
    *OldIrql = RaiseIrql(DISPATCH_LEVEL);
}

/* Another processor takes the first free pair as soon as the pool lock is free */
static void ReleaseLock(KSPIN_LOCK *Lock, KIRQL OldIrql)
{
    CHECK(Lock->Held);
    if (Thief && Stolen == MAXULONG)
        Stolen = RtlFindClearBitsAndSet(Thief->MapRegisters, 2, 0);
    Lock->Held = FALSE;
    Irql = OldIrql;
}

#define KeAcquireSpinLock(l, o) AcquireLock(l, o)
#define KeReleaseSpinLock(l, o) ReleaseLock(l, o)

static struct
{
    char *Virtual;
    ULONG Bytes, Physical;
} Blocks[1024];
static ULONG BlockCount;

static PVOID MmAllocateContiguousMemorySpecifyCache(ULONG Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High,
                                                    PHYSICAL_ADDRESS Boundary, int CacheType)
{
    (void)Boundary;
    (void)CacheType;
    CHECK(Irql <= DISPATCH_LEVEL);
    CHECK(Low.QuadPart <= High.QuadPart);
    CHECK(BlockCount < 1024);
    if (NoMemory)
        return NULL;
    Blocks[BlockCount].Virtual = aligned_alloc(PAGE_SIZE, Bytes);
    Blocks[BlockCount].Bytes = Bytes;
    Blocks[BlockCount].Physical = NextPhysical;
    NextPhysical += Bytes + 0x5000;
    return Blocks[BlockCount++].Virtual;
}

static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Virtual)
{
    PHYSICAL_ADDRESS Physical;
    ULONG i;

    Physical.QuadPart = 0;
    for (i = 0; i < BlockCount; i++)
    {
        if ((char *)Virtual >= Blocks[i].Virtual && (char *)Virtual < Blocks[i].Virtual + Blocks[i].Bytes)
            Physical.QuadPart = Blocks[i].Physical + ((char *)Virtual - Blocks[i].Virtual);
    }
    CHECK(Physical.QuadPart != 0);
    return Physical;
}

static PHYSICAL_ADDRESS HalpGetAdapterMaximumPhysicalAddress(PADAPTER_OBJECT Adapter)
{
    PHYSICAL_ADDRESS Highest;

    Highest.QuadPart = Adapter->Dma32BitAddresses ? 0xFFFFFFFF : 0xFFFFFF;
    return Highest;
}

#include "dma_grow_item.h"

/* Another processor grows the same pool while this one maps the reserved buffer */
static ULONG ReservedMaps;
static PADAPTER_OBJECT OtherGrower;
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Physical, ULONG Bytes, int CacheType);
static PVOID MmAllocateContiguousMemorySpecifyCache(ULONG Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High,
                                                    PHYSICAL_ADDRESS Boundary, int CacheType);

VOID IoFreeAdapterChannel(PADAPTER_OBJECT AdapterObject);
VOID IoFreeMapRegisters(PADAPTER_OBJECT AdapterObject, PVOID MapRegisterBase, ULONG NumberOfMapRegisters);
#include "dma_map_registers_code.h"

static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Physical, ULONG Bytes, int CacheType)
{
    PADAPTER_OBJECT Other = OtherGrower;

    (void)CacheType;
    ReservedMaps++;
    OtherGrower = NULL;
    if (Other)
        CHECK(HalpGrowMapBuffers(Other, Bytes));
    CHECK(BlockCount < 1024);
    Blocks[BlockCount].Virtual = aligned_alloc(PAGE_SIZE, Bytes);
    Blocks[BlockCount].Bytes = Bytes;
    Blocks[BlockCount].Physical = Physical.LowPart;
    return Blocks[BlockCount++].Virtual;
}

#define REGISTERS 2
static ADAPTER_OBJECT Adapter;
static WAIT_CONTEXT_BLOCK Wcb;
static PVOID Bases[1024];
static ULONG Callbacks;
static IO_ALLOCATION_ACTION Action = DeallocateObjectKeepRegisters;

static IO_ALLOCATION_ACTION Callback(PDEVICE_OBJECT Device, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    (void)Device;
    (void)Irp;
    CHECK(Irql == DISPATCH_LEVEL);
    *(PVOID *)Context = MapRegisterBase;
    Callbacks++;
    return Action;
}

static void InitializeAdapter(PADAPTER_OBJECT Child, PADAPTER_OBJECT Master)
{
    memset(Child, 0, sizeof(*Child));
    Child->MasterAdapter = Master;
    Child->NeedsMapRegisters = Child->MasterDevice = TRUE;
    Child->Dma32BitAddresses = Child->Dma64BitAddresses = TRUE;
    Child->MapRegistersPerChannel = REGISTERS;
    InitializeListHead(&Child->ChannelWaitQueue.DeviceListHead);
}

static BOOLEAN Request(PADAPTER_OBJECT Child, PWAIT_CONTEXT_BLOCK Block, PVOID *Base)
{
    ULONG Before = Callbacks;

    Block->DeviceContext = Base;
    CHECK(HalAllocateAdapterChannel(Child, Block, REGISTERS, Callback) == STATUS_SUCCESS);
    CHECK(Irql == DISPATCH_LEVEL);
    return Callbacks == Before + 1;
}

static ULONG FreeRegisters(PADAPTER_OBJECT Master)
{
    ULONG Bit, Count = 0;

    for (Bit = 0; Bit < Master->MapRegisters->SizeOfBitMap; Bit++)
        Count += !RtlTestBit(Master->MapRegisters, Bit);
    return Count;
}

static void RunWorkers(void)
{
    while (WorkCount)
    {
        WORK_QUEUE_ITEM *Item = Work[--WorkCount];

        Irql = PASSIVE_LEVEL;
        Item->Routine(Item->Parameter);
        CHECK(Irql == PASSIVE_LEVEL);
        Irql = DISPATCH_LEVEL;
    }
}

static ULONG FillPool(void)
{
    ULONG Count = 0;

    NoMemory = TRUE;
    while (Request(&Adapter, &Wcb, &Bases[Count]))
        Count++;
    CHECK(WorkCount == 1);
    return Count;
}

int main(int argc, char **argv)
{
    PADAPTER_OBJECT Master;
    ULONG i, Round, Count, Pages = 0;

    CHECK(argc == 2);
    Master = HalpDmaAllocateMasterAdapter(TRUE);
    CHECK(Master != NULL);
    InitializeAdapter(&Adapter, Master);
    Irql = DISPATCH_LEVEL;

    if (!strcmp(argv[1], "grow"))
    {
        for (Round = 0; Round < 3; Round++)
        {
            Pages = BlockCount;
            Count = Round ? 1024 : 32;
            for (i = 0; i < Count; i++)
                CHECK(Request(&Adapter, &Wcb, &Bases[i]));
            for (i = 0; i < Count; i++)
                IoFreeMapRegisters(&Adapter, Bases[i], REGISTERS);
            CHECK(WorkCount == 0);
        }
        CHECK(Pages == BlockCount);
    }
    else if (!strcmp(argv[1], "parked"))
    {
        Count = FillPool();
        CHECK(Count == 8);
        CHECK(Callbacks == Count);
        NoMemory = FALSE;
        RunWorkers();
        CHECK(Callbacks == Count + 1);
        for (i = 0; i <= Count; i++)
            IoFreeMapRegisters(&Adapter, Bases[i], REGISTERS);
        CHECK(FreeRegisters(Master) >= 16 + REGISTERS);
    }
    else if (!strcmp(argv[1], "reserved_buffer"))
    {
        Master = HalpDmaAllocateMasterAdapter(FALSE);
        CHECK(Master != NULL && ReservedMaps == 0);
        HalpMapBufferPhysicalAddress.QuadPart = 0x10000;
        HalpMapBufferSize = 0x4000;
        OtherGrower = Master;
        CHECK(HalpGrowMapBuffers(Master, 0x4000));
        CHECK(ReservedMaps == 1);
        CHECK(HalpMapBufferSize == 0);
    }
    else if (!strcmp(argv[1], "adapter_gone"))
    {
        Count = FillPool();
        for (i = 0; i < Count; i++)
            IoFreeMapRegisters(&Adapter, Bases[i], REGISTERS);
        CHECK(Callbacks == Count + 1);
        IoFreeMapRegisters(&Adapter, Bases[Count], REGISTERS);
        InitializeAdapter(&FreedMaster, NULL);
        FreedMaster.MapRegisters = Master->MapRegisters;
        FreedMaster.NumberOfMapRegisters = Master->NumberOfMapRegisters;
        FreedMaster.MapRegisterBase = Master->MapRegisterBase;
        InitializeListHead(&FreedMaster.AdapterQueue);
        Adapter.MasterAdapter = &FreedMaster;
        NoMemory = FALSE;
        RunWorkers();
    }
    else
    {
        CHECK(!strcmp(argv[1], "free_once"));
        Count = FillPool();
        Action = DeallocateObject;
        Thief = Master;
        IoFreeMapRegisters(&Adapter, Bases[0], REGISTERS);
        CHECK(Callbacks == Count + 1);
        CHECK(Stolen != MAXULONG);
        CHECK(RtlAreBitsSet(Master->MapRegisters, Stolen, REGISTERS));
        CHECK(FreeRegisters(Master) == 0);
    }
    printf("ok\n");
    return 0;
}
