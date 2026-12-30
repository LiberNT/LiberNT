/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native receive ownership, fallback, partial returns and rundown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

#define _In_
#define _Out_
#define _In_opt_
#define _In_reads_(n)
#define EXPORT
#define TRUE 1
#define FALSE 0
#define ASSERT HOST_CHECK
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MAXLONG INT32_MAX
#define NDIS6_RX_INLINE_BINDINGS 4
#define NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL 1
#define NDIS_RECEIVE_FLAGS_RESOURCES 2
#define NDIS_RETURN_FLAGS_DISPATCH_LEVEL 1
#define NDIS6_EXT(a) ((a)->Ext)
#define NET_BUFFER_LIST_NEXT_NBL(n) ((n)->Next)
#define NET_BUFFER_LIST_FIRST_NB(n) ((PNET_BUFFER)(n))
#define NET_BUFFER_NEXT_NB(n) NULL
#define ExFreePoolWithTag(p,t) abort()
#define KeGetCurrentIrql() 0
#define DISPATCH_LEVEL 2
#define InterlockedIncrement(x) (++*(x))
#define InterlockedDecrement(x) (--*(x))
#define InterlockedAdd(x,n) ((*(x)) += (n))
#define NdisCopyReceiveNetBufferListInfo(x,y) ((void)0)
#define NdisAllocateCloneNetBufferList(p,a,b,c) CloneList(p)
#define NdisFreeCloneNetBufferList(p,f) free(p)
#define ExAllocateFromNPagedLookasideList(l) Allocate(l)
#define ExFreeToNPagedLookasideList(l,p) free(p)
#define RtlCopyMemory memcpy
#define MiniHasReceiveBindings(a) Legacy
#define Ndis6RxBuildLegacyPacket(...) NULL
#define MiniIndicateReceivePacket(...) abort()
#define Ndis6RxFreeLegacyPacket(...) abort()
#define Ndis6RxIndicateLegacyBatch(...) abort()

typedef void VOID, *PVOID, *NDIS_HANDLE, *PNDIS_PACKET, *PNET_BUFFER, *PNDIS6_ADAPTER_EXT;
typedef int BOOLEAN, NPAGED_LOOKASIDE_LIST;
typedef unsigned char UCHAR, *PUCHAR;
typedef uint16_t NET_FRAME_TYPE;
typedef int32_t LONG;
typedef uint32_t ULONG, UINT, NDIS_PORT_NUMBER;
typedef size_t SIZE_T;
typedef struct { BOOLEAN IsNdis6; PNDIS6_ADAPTER_EXT Ext; } LOGICAL_ADAPTER, *PLOGICAL_ADAPTER;
typedef struct { PLOGICAL_ADAPTER Adapter; unsigned FrameTypeCount; NET_FRAME_TYPE FrameTypes[2]; } BINDING, *PNDIS6_PROTOCOL_BINDING;
typedef struct _NET_BUFFER_LIST
{
    struct _NET_BUFFER_LIST *Next;
    PVOID NdisReserved[2];
    unsigned Frame, Returned;
} NET_BUFFER_LIST, *PNET_BUFFER_LIST;
typedef struct
{
    PNDIS6_PROTOCOL_BINDING Binding;
    void (*ReceiveHandler)(NDIS_HANDLE, PNET_BUFFER_LIST, ULONG, ULONG, ULONG);
    NDIS_HANDLE Context;
} NDIS6_RX_BINDING_SNAPSHOT_ENTRY, *PNDIS6_RX_BINDING_SNAPSHOT_ENTRY;

#include "rx-types.h"
unsigned int HostChecks, HostCheckFailures;

static NPAGED_LOOKASIDE_LIST Ndis6RxParentLookaside, Ndis6RxNativeLookaside;
static int AdapterRefs, BindingRefs, Legacy, BlockAdapter, BlockBinding, NoStorage;
static unsigned Clones, Calls, Returned, ReturnCalls, Hold, Recycle, Reads;

static PUCHAR NdisGetDataBuffer(PNET_BUFFER Buffer, ULONG Size, PUCHAR Storage, ULONG Alignment, ULONG Offset)
{
    PNET_BUFFER_LIST List = Buffer;
    NET_FRAME_TYPE Type = List->Frame;

    Reads++;
    if (!Type)
        return NULL;
    memset(Storage, 0, Size);
    memcpy(Storage + 12, &Type, sizeof(Type));
    return Storage;
}
static PNET_BUFFER_LIST Reserved;
static BINDING Bindings[3];
static PNET_BUFFER_LIST Held, Reenter;
static NDIS6_RX_BINDING_SNAPSHOT_ENTRY Snapshot[3];

static PVOID Allocate(NPAGED_LOOKASIDE_LIST *List)
{
    if (NoStorage)
    {
        NoStorage--;
        return NULL;
    }
    return calloc(1, List == &Ndis6RxParentLookaside ? sizeof(NDIS6_RX_PARENT_CONTEXT) : sizeof(NDIS6_RX_NATIVE_CONTEXT));
}

static PNET_BUFFER_LIST CloneList(PNET_BUFFER_LIST Original)
{
    PNET_BUFFER_LIST Copy = calloc(1, sizeof(*Copy));
    if (!Copy)
        abort();
    Copy->Frame = Original->Frame;
    ++Clones;
    return Copy;
}

static BOOLEAN Ndis6ReferenceProtocolBinding(PNDIS6_PROTOCOL_BINDING Binding)
{
    if (BlockBinding)
        return FALSE;
    ++BindingRefs;
    return TRUE;
}

static VOID Ndis6DereferenceProtocolBinding(PNDIS6_PROTOCOL_BINDING Binding)
{
    --BindingRefs;
    HOST_CHECK(BindingRefs >= 0);
}

static BOOLEAN Ndis6ReferenceAdapterLifecycle(PLOGICAL_ADAPTER Adapter)
{
    if (BlockAdapter)
        return FALSE;
    ++AdapterRefs;
    return TRUE;
}

static VOID Ndis6DereferenceAdapterLifecycle(PLOGICAL_ADAPTER Adapter)
{
    --AdapterRefs;
    HOST_CHECK(AdapterRefs >= 0);
}

static PNDIS6_RX_BINDING_SNAPSHOT_ENTRY
Ndis6RxSnapshotNativeBindings(PNDIS6_ADAPTER_EXT Ext, PNDIS6_RX_BINDING_SNAPSHOT_ENTRY Storage, SIZE_T Capacity, SIZE_T *Count)
{
    *Count = ARRAYSIZE(Snapshot);
    for (unsigned i = 0; i < *Count; ++i)
        Storage[i] = Snapshot[i];
    BindingRefs += *Count;
    return Storage;
}

static void NdisReturnNetBufferLists(NDIS_HANDLE, PNET_BUFFER_LIST, ULONG);

static VOID Ndis6FilterDispatchReturn(PLOGICAL_ADAPTER Adapter, PNET_BUFFER_LIST Lists, ULONG Flags)
{
    HOST_CHECK(Flags == NDIS_RETURN_FLAGS_DISPATCH_LEVEL);
    ++ReturnCalls;
    while (Lists)
    {
        PNET_BUFFER_LIST Next = Lists->Next;
        HOST_CHECK(Lists->NdisReserved[0] == (Lists == Reserved ? (PVOID)Reserved : NULL));
        HOST_CHECK(!Lists->Returned);
        Lists->Returned = 1;
        if (Recycle)
            Lists->Next = Lists;
        Lists = Next;
        ++Returned;
    }
    if (Reenter)
    {
        PNET_BUFFER_LIST Later = Reenter;
        Reenter = NULL;
        HOST_CHECK(AdapterRefs && BindingRefs);
        NdisReturnNetBufferLists(Bindings, Later, Flags);
        HOST_CHECK(AdapterRefs && BindingRefs);
    }
}

#include "rx-terminal.h"
#include "rx-return.h"

static VOID Receive(NDIS_HANDLE Binding, PNET_BUFFER_LIST Lists, ULONG Port, ULONG Count, ULONG Flags)
{
    unsigned Size = 0;
    ++Calls;
    HOST_CHECK(Port == 5 && BindingRefs > 0);
    for (PNET_BUFFER_LIST Item = Lists; Item; Item = Item->Next)
    {
        HOST_CHECK(!Item->Frame || Item->Frame == 3 || ((BINDING *)Binding)->FrameTypes[0] == Item->Frame);
        ++Size;
    }
    HOST_CHECK(Size == Count);
    if (Flags & NDIS_RECEIVE_FLAGS_RESOURCES)
        return;
    if (Hold)
    {
        Held = Lists;
        return;
    }
    NdisReturnNetBufferLists(Binding, Lists, NDIS_RETURN_FLAGS_DISPATCH_LEVEL);
}

static void Exercise(unsigned Case)
{
    LOGICAL_ADAPTER Device = {TRUE, &Device};
    PLOGICAL_ADAPTER Adapter = (PLOGICAL_ADAPTER)&Device;
    NET_BUFFER_LIST Lists[4] = {0};
    ULONG Flags = NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL;

    Calls = Clones = Returned = ReturnCalls = 0;
    Hold = Case == 1;
    Legacy = Case == 2;
    BlockAdapter = Case == 3;
    BlockBinding = Case == 4;
    NoStorage = Case == 5;
    if (Case == 6)
        Flags |= NDIS_RECEIVE_FLAGS_RESOURCES;
    for (unsigned i = 0; i < ARRAYSIZE(Bindings); ++i)
    {
        Bindings[i].Adapter = Adapter;
        Bindings[i].FrameTypeCount = i == 2 ? 1 : 2;
        Bindings[i].FrameTypes[0] = 1u << i;
        Bindings[i].FrameTypes[1] = 3;
        Snapshot[i] = (NDIS6_RX_BINDING_SNAPSHOT_ENTRY){&Bindings[i], Receive, &Bindings[i]};
    }
    for (unsigned i = 0; i < ARRAYSIZE(Lists); ++i)
    {
        Lists[i].Frame = 1;
        if (i)
            Lists[i-1].Next = &Lists[i];
    }
    if (Case == 7) Lists[1].Frame = 2;
    if (Case == 8) Lists[2].Frame = 3;
    if (Case == 9) Lists[3].Frame = 8;
    if (Case == 12) Lists[0].Frame = 0;
    if (Case == 11)
    {
        Reserved = &Lists[2];
        Reserved->NdisReserved[0] = Reserved;
    }
    Reads = 0;
    Ndis6FilterTerminalReceive(Adapter, Lists, 5, Case == 10 ? 3 : 4, Flags);
    if (Case <= 1)
    {
        HOST_CHECK(Reads == ARRAYSIZE(Lists));
        HOST_CHECK(Calls == 1 && Clones == 0);
        if (Hold)
        {
            HOST_CHECK(Held == Lists && !Returned && BindingRefs == 1 && AdapterRefs == 1);
            Lists[1].Next = NULL;
            Reenter = &Lists[2];
            NdisReturnNetBufferLists(Bindings, Lists, 1);
        }
        HOST_CHECK(ReturnCalls == (Hold ? 2 : 1));
    }
    else if (Case == 6)
    {
        HOST_CHECK(!Returned && Calls == 4 && Clones == 4 && Lists[0].Next == &Lists[1]);
    }
    else if (Case == 3 || Case == 4)
        HOST_CHECK(!Calls);
    else
        HOST_CHECK(Calls == (Case == 8 ? 5 : Case == 9 ? 3 : Case == 12 ? 6 : 4) && Clones == Calls);
    HOST_CHECK(Returned == (Case == 6 ? 0 : 4));
    HOST_CHECK(!AdapterRefs && !BindingRefs);
    Reserved = NULL;
}

static void MixedReturns(void)
{
    LOGICAL_ADAPTER Adapter = {TRUE, &Adapter};
    NET_BUFFER_LIST Lists[5] = {0};
    PNET_BUFFER_LIST Clone;

    Hold = Recycle = 1;
    Calls = Clones = Returned = ReturnCalls = 0;
    for (unsigned i = 0; i < ARRAYSIZE(Bindings); ++i)
        Bindings[i].Adapter = &Adapter;
    for (unsigned i = 0; i < ARRAYSIZE(Lists); ++i)
        Lists[i].Frame = 1;
    Lists[0].Next = &Lists[1];
    Lists[2].Next = &Lists[3];
    Ndis6FilterTerminalReceive(&Adapter, Lists, 5, 2, 1);
    Ndis6FilterTerminalReceive(&Adapter, &Lists[2], 5, 2, 1);
    Legacy = TRUE;
    Ndis6FilterTerminalReceive(&Adapter, &Lists[4], 5, 1, 1);
    Legacy = FALSE;
    Clone = Held;
    HOST_CHECK(Clones == 1 && Calls == 3 && !Returned && Clone != &Lists[4]);
    HOST_CHECK(AdapterRefs == 3 && BindingRefs == 3);
    Lists[0].Next = &Lists[2];
    Lists[3].Next = Clone;
    Clone->Next = &Lists[1];
    NdisReturnNetBufferLists(Bindings, Lists, 1);
    HOST_CHECK(!BindingRefs && !AdapterRefs);
    HOST_CHECK(Returned == 5 && ReturnCalls == 4);
    for (unsigned i = 0; i < ARRAYSIZE(Lists); ++i)
        HOST_CHECK(Lists[i].Returned && Lists[i].Next == &Lists[i]);
}

int main(void)
{
    Exercise(0);
    if (HostCheckFailures)
        return HOST_CHECK_DONE();
    for (unsigned i = 1; i <= 12; ++i)
        Exercise(i);
    MixedReturns();
    return HOST_CHECK_DONE();
}
