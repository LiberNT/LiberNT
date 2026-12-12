/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Model framework allocation failures for production GENET callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t NTSTATUS;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef struct { uint8_t Address[6]; } NET_ADAPTER_LINK_LAYER_ADDRESS;
#define static_assert _Static_assert
#define FIELD_OFFSET(type, member) offsetof(type, member)
#include "registers.h"
typedef unsigned char BOOLEAN;
typedef uintptr_t PFN_NUMBER;
typedef void *NETADAPTER, *NETPACKETQUEUE, *WDFOBJECT, *WDFDEVICE, *WDFMEMORY;
typedef void *WDFINTERRUPT, *NET_FRAGMENT_RETURN_CONTEXT_HANDLE;
typedef int NETRXQUEUE_INIT, NET_EXTENSION_QUERY, WDF_POWER_DEVICE_STATE;
typedef union {
    struct { uint32_t LowPart; int32_t HighPart; };
    int64_t QuadPart;
} PHYSICAL_ADDRESS;
typedef struct { PFN_NUMBER Pfn; } MDL;
typedef struct { ULONG NumberOfElements, BeginIndex, NextIndex, EndIndex; } NET_RING;
typedef struct { NET_RING Packet, Fragment; } NET_RING_COLLECTION;
typedef struct {
    void *ParentObject;
    void (*EvtCleanupCallback)(WDFOBJECT);
} WDF_OBJECT_ATTRIBUTES;
typedef struct {
    void (*EvtStart)(NETPACKETQUEUE);
    void (*EvtStop)(NETPACKETQUEUE);
} NET_PACKET_QUEUE_CONFIG;
typedef struct {
    void *virtualAddress;
    struct { MDL mdl; PFN_NUMBER pfns[2]; } rxMdl;
    uint64_t logicalAddress;
} GenetRxBuffer;
typedef struct { void *wdfTimer; } GenetTimer;
typedef struct GenetAdapter GenetAdapter;
typedef struct {
    GenetAdapter *adapter;
    NETPACKETQUEUE netTxQueue;
    const NET_RING_COLLECTION *rings;
} GenetTxQueue;
typedef struct {
    GenetAdapter *adapter;
    WDFINTERRUPT wdfInterrupt;
    LONG txNotify, rxNotify;
    ULONG savedStatus;
} GenetInterrupt;
typedef struct {
    GenetAdapter *adapter;
    NETPACKETQUEUE netRxQueue;
    ULONG queueId, numDescs, numBuffers, curFreeBuffer;
    int virtualAddressExtension, returnContextExtension;
    const NET_RING_COLLECTION *rings;
    GenetRxBuffer *buffers, **freeBuffers, **descBuffers;
} GenetRxQueue;
struct GenetAdapter {
    NETADAPTER netAdapter;
    void *registers;
    GenetTimer *timer;
    GenetInterrupt *interrupt;
    GenetTxQueue *txQueue;
    GenetRxQueue *rxQueue;
    void *lock;
};
typedef struct { GenetAdapter *adapter; } GenetDevice;

#include "genet-constants.inc"

#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES (-5)
#define NT_SUCCESS(status) ((status) >= 0)
#define NT_FRE_ASSERT assert
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define UNREFERENCED_PARAMETER(value) (void)(value)
#define TraceInfo(...) ((void)0)
#define TraceError(...) ((void)0)
#define NonPagedPoolNx 0
#define MmCached 0
#define PAGE_SHIFT 12
#define WDF_OBJECT_ATTRIBUTES_INIT(p) memset((p), 0, sizeof(*(p)))
#define WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(p, t) WDF_OBJECT_ATTRIBUTES_INIT(p)
#define NET_PACKET_QUEUE_CONFIG_INIT(p, ...) memset((p), 0, sizeof(*(p)))
#define NET_EXTENSION_QUERY_INIT(p, ...) (*(p) = 0)
#define NetRxQueueGetExtension(q, query, extension) (*(extension) = *(query))
#define GenetRxQueueStart UnusedQueueCallback
#define GenetGetTxQueueContext(q) ((GenetTxQueue *)(q))
#define GenetGetRxQueueContext(q) ((GenetRxQueue *)(q))
#define GenetGetInterruptContext(i) ((GenetInterrupt *)(i))
#define GenetGetAdapterContext(a) ((GenetAdapter *)(a))
#define GenetGetDeviceContext(d) ((GenetDevice *)(d))
#define NetRxQueueInitGetQueueId(q) ((ULONG)*(q))
#define NetRxQueueGetRingCollection(q) (&Rings)
#define NetRingCollectionGetFragmentRing(r) ((NET_RING *)&(r)->Fragment)
#define NetRingCollectionGetPacketRing(r) ((NET_RING *)&(r)->Packet)
#define MmInitializeMdl(m, p, n) ((m)->Pfn = (uintptr_t)(p) >> PAGE_SHIFT)
#define MmBuildMdlForNonPagedPool(m) ((void)(m))
#define MmGetMdlPfnArray(m) (&(m)->Pfn)
#define MmGetMdlByteOffset(m) 0

static NET_RING_COLLECTION Rings = {.Fragment = {.NumberOfElements = 3}};
static NET_RING_COLLECTION TxRings;
static GenetRxQueue Queue;
static GenetTxQueue TxQueue;
static GenetInterrupt Interrupt;
static void *Metadata[3], *Packets[BG_NUM_BDS * 2 + 3];
static unsigned MetadataCalls, PacketCalls, Allocated, Freed, Errors;
static unsigned TimerStarts, PhyConfigurations;
static int MetadataFailure, PacketFailure;
static NTSTATUS PhyStatus;
static unsigned Irql, Flushes, TxNotifications, RxNotifications;
static unsigned PendingDpc, ReceivingStop;
static ULONG TxControl = GENET_RING_DMA_EN, MacCommand = BG_UMAC_CMD_TX_EN;

static void GenetInterruptDpc(WDFINTERRUPT, WDFOBJECT);
static LONG InterlockedExchange(volatile LONG *Value, LONG NewValue)
{
    LONG Old = *Value;
    *Value = NewValue;
    return Old;
}
static unsigned KeGetCurrentIrql(void) { return Irql; }
static void WdfSpinLockAcquire(void *Lock) { assert(Lock && Irql == 0); Irql = 2; }
static void WdfSpinLockRelease(void *Lock) { assert(Lock && Irql == 2); Irql = 0; }
static void WdfInterruptAcquireLock(WDFINTERRUPT Object)
{
    assert(Object && Irql == 2);
    Irql = 3;
}
static void WdfInterruptReleaseLock(WDFINTERRUPT Object)
{
    assert(Object && Irql == 3);
    Irql = 2;
}
static void KeStallExecutionProcessor(unsigned Microseconds) { (void)Microseconds; }
static ULONG ReadRegister(const char *Name)
{
    return strcmp(Name, "TDMA.Regs.Ctrl") == 0 ? TxControl : MacCommand;
}
static void WriteRegister(const char *Name, ULONG Value)
{
    if (strcmp(Name, "TDMA.Regs.Ctrl") == 0)
        TxControl = Value;
    if (strcmp(Name, "UMAC.Cmd") == 0)
        MacCommand = Value;
}
#define GRD(a, r) ReadRegister(#r)
#define GWR(a, r, v) WriteRegister(#r, (v))

static void NetTxQueueNotifyMoreCompletedPacketsAvailable(NETPACKETQUEUE Object)
{
    assert(Object == &TxQueue);
    ++TxNotifications;
}
static void NetRxQueueNotifyMoreReceivedPacketsAvailable(NETPACKETQUEUE Object)
{
    assert(Object == &Queue);
    ++RxNotifications;
}
static void KeFlushQueuedDpcs(void)
{
    unsigned PreviousIrql = Irql;
    if (Irql != PASSIVE_LEVEL) {
        fprintf(stderr, "DPC flush called while a spin lock is held\n");
        ++Errors;
    }
    if (ReceivingStop && Queue.curFreeBuffer != 0) {
        fprintf(stderr, "Receive buffers recycled before DPC drain\n");
        ++Errors;
    }
    ++Flushes;
    if (PendingDpc) {
        PendingDpc = 0;
        Irql = 2;
        GenetInterruptDpc(&Interrupt, NULL);
        Irql = PreviousIrql;
    }
}

static void UnusedQueueCallback(NETPACKETQUEUE QueueObject)
{
    (void)QueueObject;
    abort();
}

static NTSTATUS NetRxQueueCreate(NETRXQUEUE_INIT *Init,
    WDF_OBJECT_ATTRIBUTES *Attributes, NET_PACKET_QUEUE_CONFIG *Config,
    NETPACKETQUEUE *Result)
{
    (void)Init; (void)Attributes; (void)Config;
    memset(&Queue, 0, sizeof(Queue));
    *Result = &Queue;
    return STATUS_SUCCESS;
}

static NTSTATUS WdfMemoryCreate(WDF_OBJECT_ATTRIBUTES *Attributes, int Pool,
    int Tag, size_t Size, WDFMEMORY *Memory, void **Buffer)
{
    (void)Attributes; (void)Pool; (void)Tag;
    if (++MetadataCalls == (unsigned)MetadataFailure)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Buffer = malloc(Size);
    assert(*Buffer != NULL && MetadataCalls <= 3);
    memset(*Buffer, 0xa5, Size);
    *Memory = Metadata[MetadataCalls - 1] = *Buffer;
    return STATUS_SUCCESS;
}

static void *MmAllocateContiguousMemorySpecifyCache(size_t Size,
    PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
    int Cache)
{
    (void)Low; (void)Boundary; (void)Cache;
    if (High.QuadPart != -1) {
        if (!Errors)
            fprintf(stderr, "Receive allocator lost the high address bits\n");
        ++Errors;
    }
    if (++PacketCalls == (unsigned)PacketFailure)
        return NULL;
    assert(Allocated < sizeof(Packets) / sizeof(Packets[0]));
    void *Buffer = malloc(Size);
    assert(Buffer != NULL);
    Packets[Allocated++] = Buffer;
    return Buffer;
}

static void MmFreeContiguousMemory(void *Buffer)
{
    unsigned Index;
    for (Index = 0; Index < Allocated; ++Index) {
        if (Packets[Index] == Buffer) {
            free(Buffer);
            Packets[Index] = NULL;
            ++Freed;
            return;
        }
    }
    if (!Errors)
        fprintf(stderr, "Cleanup tried to free an unowned receive buffer\n");
    ++Errors;
}

static void GenetMacInitialize(GenetAdapter *Adapter) { (void)Adapter; }
static void GenetSetMacAddressFilters(GenetAdapter *Adapter) { (void)Adapter; }
static NTSTATUS GenetPhyInitialize(GenetAdapter *Adapter)
{
    (void)Adapter;
    return PhyStatus;
}
static void GenetMacPhyConfigure(GenetAdapter *Adapter)
{
    (void)Adapter;
    ++PhyConfigurations;
}
static void WdfTimerStart(void *Timer, int DueTime)
{
    (void)Timer; (void)DueTime;
    ++TimerStarts;
}

#include "genet-under-test.inc"

#undef GWR
#define GWR(a, r, v) (((GenetRegisters *)(a)->registers)->r = (v))
#include "genet-filter-under-test.inc"

int main(int Argc, char **Argv)
{
    GenetTimer Timer = {0};
    GenetAdapter Adapter = {.timer = &Timer, .registers = &Queue};
    GenetDevice Device = {.adapter = &Adapter};
    NETRXQUEUE_INIT Init = 0;
    NTSTATUS Status, Expected;
    unsigned Index;

    assert(Argc == 3);
    MetadataFailure = atoi(Argv[1]);
    PacketFailure = atoi(Argv[2]);
    if (MetadataFailure == -7) {
        const NET_ADAPTER_LINK_LAYER_ADDRESS Addresses[] = {
            {{0xff, 0xff, 0xff, 0xff, 0xff, 0xff}},
            {{0x02, 0x11, 0x80, 0x22, 0x33, 0x44}},
            {{0x01, 0x00, 0x5e, 0x02, 0x03, 0x04}},
        };
        const ULONG ExpectedWords[][2] = {
            {0xffff, 0xffffffff}, {0x0211, 0x80223344}, {0x0100, 0x5e020304},
        };
        GenetRegisters Registers = {0};
        unsigned Address, Filter, Word;
        Adapter.registers = &Registers;
        for (Address = 0; Address < sizeof(Addresses) / sizeof(Addresses[0]); ++Address) {
            for (Filter = 0; Filter < BG_UMAC_MAX_MAC_FILTERS; Filter += BG_UMAC_MAX_MAC_FILTERS - 1) {
                ULONG Flags = 0x20;
                for (Word = 0; Word < BG_UMAC_MAX_MAC_FILTERS * 2; ++Word)
                    Registers.UMAC.MDF_Addr[Word] = 0x12345678;
                GenetSetOneMacAddressFilter(&Adapter, Filter, &Addresses[Address], &Flags);
                assert(Flags == (0x20 | (1u << (BG_UMAC_MAX_MAC_FILTERS - 1 - Filter))));
                for (Word = 0; Word < BG_UMAC_MAX_MAC_FILTERS * 2; ++Word) {
                    ULONG ExpectedWord = Word / 2 == Filter ? ExpectedWords[Address][Word % 2] : 0x12345678;
                    assert(Registers.UMAC.MDF_Addr[Word] == ExpectedWord);
                }
            }
        }
        return 0;
    }
    if (MetadataFailure <= -3) {
        GenetRxBuffer Buffers[2] = {0};
        GenetRxBuffer *FreeBuffers[2], *Descriptors[2] = {&Buffers[0], &Buffers[1]};
        Adapter.lock = &Adapter;
        Adapter.netAdapter = &Adapter;
        Adapter.interrupt = &Interrupt;
        Adapter.txQueue = &TxQueue;
        Adapter.rxQueue = &Queue;
        Interrupt.adapter = &Adapter;
        Interrupt.wdfInterrupt = &Interrupt;
        Interrupt.txNotify = Interrupt.rxNotify = TRUE;
        Interrupt.savedStatus = BG_INTR_TXDMA_DONE | BG_INTR_RXDMA_DONE;
        TxQueue.adapter = &Adapter;
        TxQueue.netTxQueue = &TxQueue;
        TxQueue.rings = &TxRings;
        TxRings.Packet.BeginIndex = 3;
        TxRings.Packet.NextIndex = 1;
        TxRings.Packet.EndIndex = 2;
        TxRings.Fragment = TxRings.Packet;
        Queue.adapter = &Adapter;
        Queue.netRxQueue = &Queue;
        Queue.numBuffers = Queue.numDescs = 2;
        Queue.freeBuffers = FreeBuffers;
        Queue.descBuffers = Descriptors;
        PendingDpc = 1;
        if (MetadataFailure == -3) {
            GenetTxQueueSetNotificationEnabled(&TxQueue, FALSE);
            GenetRxQueueSetNotificationEnabled(&Queue, FALSE);
            assert(Flushes == 0 && PendingDpc == 1);
        } else if (MetadataFailure == -6) {
            ReceivingStop = 1;
            GenetRxQueueStop(&Queue);
            assert(Flushes == 1 && RxNotifications == 0 && Queue.curFreeBuffer == 2);
            assert(Descriptors[0] == NULL && Descriptors[1] == NULL);
            Adapter.rxQueue = NULL;
            Interrupt.savedStatus = BG_INTR_RXDMA_DONE;
            GenetInterruptDpc(&Interrupt, NULL);
        } else {
            if (MetadataFailure == -4)
                GenetTxQueueCancel(&TxQueue);
            else
                GenetTxQueueStop(&TxQueue);
            assert((TxControl & GENET_RING_DMA_EN) == 0);
            assert((MacCommand & BG_UMAC_CMD_TX_EN) == 0);
            assert(TxRings.Packet.BeginIndex == TxRings.Packet.EndIndex);
            assert(TxRings.Packet.NextIndex == TxRings.Packet.EndIndex);
            assert(TxRings.Fragment.BeginIndex == TxRings.Fragment.EndIndex);
            assert(TxRings.Fragment.NextIndex == TxRings.Fragment.EndIndex);
            if (MetadataFailure == -5) {
                assert(Flushes == 1 && TxNotifications == 0 && RxNotifications == 1);
                Adapter.txQueue = NULL;
                Interrupt.savedStatus = BG_INTR_TXDMA_DONE;
                GenetInterruptDpc(&Interrupt, NULL);
            }
        }
        assert(Irql == PASSIVE_LEVEL);
        return Errors != 0;
    }
    if (MetadataFailure < 0) {
        PhyStatus = MetadataFailure == -1 ? -7 : STATUS_SUCCESS;
        Status = GenetD0Entry(&Device, 0);
        if (Status != PhyStatus || TimerStarts != (unsigned)NT_SUCCESS(PhyStatus) ||
            PhyConfigurations != (unsigned)NT_SUCCESS(PhyStatus)) {
            fprintf(stderr, "PHY initialization failure was not propagated\n");
            return 1;
        }
        return 0;
    }

    Status = GenetCreateRxQueue(&Adapter, &Init);
    Expected = (MetadataFailure || PacketFailure) ?
        STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS;
    assert(Status == Expected);
    GenetRxQueueCleanup(&Queue);
    GenetRxQueueCleanup(&Queue);
    if (Freed != Allocated) {
        fprintf(stderr, "Receive buffers leaked: allocated %u, freed %u\n",
                Allocated, Freed);
        ++Errors;
    }
    for (Index = 0; Index < 3; ++Index)
        free(Metadata[Index]);
    return Errors != 0;
}
