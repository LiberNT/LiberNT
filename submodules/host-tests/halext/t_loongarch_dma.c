/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise resource pressure after a DMA request has been accepted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostrt.h>
#include <stdlib.h>
#include "la64_topology.h"
#define MAXULONG64 (~(ULONG64)0)

static ULONG Live, Attempts, Lists, Channels;
static BOOLEAN Deny;
static ULONG FailAt;
static UCHAR Memory[3 * PAGE_SIZE];
static KIRQL Irql;

static PVOID Allocate(SIZE_T Size)
{
    Attempts++;
    if (Deny || Attempts == FailAt)
        return NULL;
    Live++;
    return calloc(1, Size);
}

#undef ExAllocatePoolWithTag
#undef ExFreePoolWithTag
#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#undef KeRaiseIrql
#undef KeLowerIrql
#undef ASSERT
#define ASSERT(x) HOST_CHECK(x)
#define ExAllocatePoolWithTag(p, s, t) Allocate(s)
#define ExFreePoolWithTag(p, t) do { Live--; free(p); } while (0)
#define KeAcquireSpinLock(l, o) do { *(o) = Irql; Irql = DISPATCH_LEVEL; HOST_CHECK((*(l))++ == 0); } while (0)
#define KeReleaseSpinLock(l, o) do { HOST_CHECK(--(*(l)) == 0); Irql = (o); } while (0)
#define KeRaiseIrql(n, o) do { *(o) = Irql; Irql = (n); } while (0)
#define KeLowerIrql(n) (Irql = (n))
#define HalpLa64DmaSync(a, p, n) ((void)0)
#define HalpLa64DirectMap(p) (Memory + (p))
#include "la64_dma.h"

static HALP_LA64_DMA_ADAPTER Adapter;
static DEVICE_OBJECT Device;

static VOID NTAPI Ready(PDEVICE_OBJECT Object, PIRP Irp, PSCATTER_GATHER_LIST List, PVOID Context)
{
    HOST_CHECK(Irql == DISPATCH_LEVEL && !Adapter.Lock);
    HOST_CHECK(List->NumberOfElements == 1 && List->Elements[0].Length == 8);
    HOST_CHECK(List->Elements[0].Address.QuadPart == 4 && Memory[4] == 42);
    Lists++;
    HalpLa64PutScatterGatherList(&Adapter.Header, List, TRUE);
}

static VOID NTAPI Mixed(PDEVICE_OBJECT Object, PIRP Irp, PSCATTER_GATHER_LIST List, PVOID Context)
{
    HOST_CHECK(!Adapter.Lock && Irql == DISPATCH_LEVEL && List == Context);
    HOST_CHECK(List->NumberOfElements == 2);
    HOST_CHECK(List->Elements[0].Address.QuadPart == 0x1004 && List->Elements[0].Length == 8);
    HOST_CHECK(List->Elements[1].Address.QuadPart == 0x2003 && List->Elements[1].Length == 5);
    Memory[4] = 91;
    HalpLa64PutScatterGatherList(&Adapter.Header, List, FALSE);
}

static VOID NTAPI Direct(PDEVICE_OBJECT Object, PIRP Irp, PSCATTER_GATHER_LIST List, PVOID Context)
{
    HOST_CHECK(!Adapter.Lock && Irql == DISPATCH_LEVEL && List == Context);
    HOST_CHECK(List->NumberOfElements == 1 && List->Elements[0].Address.QuadPart == 0x2003);
    HOST_CHECK(Adapter.PoolFree == 1);
    HalpLa64PutScatterGatherList(&Adapter.Header, List, TRUE);
}

static IO_ALLOCATION_ACTION NTAPI Channel(PDEVICE_OBJECT Object, PIRP Irp, PVOID Base, PVOID Context)
{
    HALP_LA64_DMA_MAP *Map = Base;
    HOST_CHECK(Irql == DISPATCH_LEVEL && !Adapter.Lock);
    HOST_CHECK(Map->Count == 1 && Map->Entry[0].Page == 0);
    Channels++;
    HalpLa64ReleasePage(&Adapter, Map->Entry[0].Page);
    ExFreePoolWithTag(Map, HALP_LA64_DMA_TAG);
    return DeallocateObjectKeepRegisters;
}

int main(void)
{
    struct { MDL Mdl; PFN_NUMBER Page; } Data = {0};
    struct { MDL Mdl; PFN_NUMBER Page; } Other = {0};
    ULONG64 Storage[32];
    ULONG Before;
    Adapter.Signature = HALP_LA64_DMA_SIGNATURE;
    Adapter.Header.Size = sizeof(Adapter);
    Adapter.AddressBits = PAGE_SHIFT;
    Adapter.PoolPages = 1;
    InitializeListHead(&Adapter.Waiters);
    RtlInitializeBitMap(&Adapter.PoolMap, Adapter.PoolBits, 1);
    RtlSetBits(&Adapter.PoolMap, 0, 1);
    Data.Mdl.ByteOffset = 4;
    Data.Mdl.ByteCount = 8;
    Data.Page = 2;
    Memory[2 * PAGE_SIZE + 4] = 42;
    HOST_CHECK(HalpLa64StartList(&Adapter, &Device, &Data.Mdl, NULL, 8, Ready, NULL, TRUE, NULL, 0) == STATUS_SUCCESS);
    HOST_CHECK(HalpLa64StartChannel(&Adapter, &Device, 1, Channel, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!Lists && !Channels);
    Before = Attempts;
    Deny = TRUE;
    HalpLa64ReleasePage(&Adapter, 0);
    HalpLa64RunWaiters(&Adapter);
    HOST_CHECK(Attempts == Before);
    HOST_CHECK(Lists == 1 && Channels == 1);
    HOST_CHECK(IsListEmpty(&Adapter.Waiters) && Adapter.PoolFree == 1 && Live == 0);
    HOST_CHECK(HalpLa64StartList(&Adapter, &Device, &Data.Mdl, NULL, 8, Ready, NULL, TRUE, NULL, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Adapter.PoolFree == 1 && !Live && !Irql);
    Deny = FALSE;
    Adapter.PoolFree = 0;
    RtlSetBits(&Adapter.PoolMap, 0, 1);
    FailAt = Attempts + 2;
    HOST_CHECK(HalpLa64StartList(&Adapter, &Device, &Data.Mdl, NULL, 8, Ready, NULL, TRUE, NULL, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Live && IsListEmpty(&Adapter.Waiters));
    FailAt = Attempts + 2;
    HOST_CHECK(HalpLa64StartChannel(&Adapter, &Device, 1, Channel, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Live && IsListEmpty(&Adapter.Waiters));
    HalpLa64ReleasePage(&Adapter, 0);
    Adapter.AddressBits = 32;
    Adapter.Topology.WindowCount = 1;
    Adapter.PoolBus = Adapter.Topology.BusBase[0] = PAGE_SIZE;
    Adapter.Topology.Size[0] = 2ULL * PAGE_SIZE;
    Data.Mdl.Next = &Other.Mdl;
    Other.Page = 1;
    Other.Mdl.ByteOffset = 3;
    Other.Mdl.ByteCount = 5;
    Deny = TRUE;
    HOST_CHECK(HalpLa64StartList(&Adapter, &Device, &Data.Mdl, NULL, 13, Mixed, Storage, FALSE, Storage, 1) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(HalpLa64StartList(&Adapter, &Device, &Data.Mdl, NULL, 14, Mixed, Storage, FALSE, Storage, sizeof(Storage)) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalpLa64StartList(&Adapter, &Device, &Data.Mdl, NULL, 13, Mixed, Storage, FALSE, Storage, sizeof(Storage)) == STATUS_SUCCESS);
    HOST_CHECK(Memory[2 * PAGE_SIZE + 4] == 91 && Adapter.PoolFree == 1 && !Live && !Irql);
    HOST_CHECK(HalpLa64StartList(&Adapter, &Device, &Other.Mdl, NULL, 5, Direct, Storage, TRUE, Storage, sizeof(Storage)) == STATUS_SUCCESS);
    HOST_CHECK(HalpLa64ListSize(MAXULONG, NULL) == 0);
    return HOST_CHECK_DONE();
}
