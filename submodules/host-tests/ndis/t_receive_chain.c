/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native receive ownership, fallback, partial returns and rundown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60thunk_rx.c"
#include "drivers/network/ndis/ndis/60protodata.c"
#include <hostrt.h>
#include <stdlib.h>

typedef struct _FRAME
{
    NET_BUFFER_LIST List;
    NET_BUFFER Buffer;
    NET_FRAME_TYPE Type;
    ULONG Returned;
} FRAME, *PFRAME;

#define FRAME_OF(Item) CONTAINING_RECORD(Item, FRAME, List)
#define NEXT(Frame) NET_BUFFER_LIST_NEXT_NBL(&(Frame)->List)
#define ADAPTER_REFERENCES ((LONG)(Ext.LifecycleRundown.Count / 2))

static LOGICAL_ADAPTER Device;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_PROTOCOL_DRIVER_BLOCK Protocol;
static NDIS6_PROTOCOL_BINDING Bindings[3];
static BOOLEAN Legacy, BlockAdapter, BlockBinding, NoStorage, Hold, Recycle;
static ULONG Clones, Calls, Returned, ReturnCalls, Reads;
static PNET_BUFFER_LIST Reserved, Held, Reenter;

static ULONG
BindingReferences(VOID)
{
    ULONG i, Count = 0;

    for (i = 0; i < RTL_NUMBER_OF(Bindings); i++)
        Count += (ULONG)(Bindings[i].RundownRef.Count / 2);
    return Count;
}

static VOID
InitializeFrame(PFRAME Frame, NET_FRAME_TYPE Type)
{
    RtlZeroMemory(Frame, sizeof(*Frame));
    NET_BUFFER_LIST_FIRST_NB(&Frame->List) = &Frame->Buffer;
    Frame->Type = Type;
}

/* Called between the snapshot of the bindings and the indication, so what closes then closes under the indication */
BOOLEAN
MiniHasReceiveBindings(PLOGICAL_ADAPTER Adapter)
{
    ULONG i;

    HOST_CHECK(Adapter == &Device && BindingReferences() >= RTL_NUMBER_OF(Bindings));
    if (BlockAdapter)
        Ext.LifecycleRundown.Count |= 1;
    for (i = 0; BlockBinding && i < RTL_NUMBER_OF(Bindings); i++)
        Bindings[i].Closing = TRUE;
    if (NoStorage)
        HostPoolFailAfter = 0;
    return Legacy;
}

PVOID NTAPI
NdisGetDataBuffer(PNET_BUFFER Buffer, ULONG Size, PVOID Storage, ULONG AlignMultiple, ULONG AlignOffset)
{
    PFRAME Frame = CONTAINING_RECORD(Buffer, FRAME, Buffer);

    Reads++;
    if (!Frame->Type)
        return NULL;
    memset(Storage, 0, Size);
    memcpy((PUCHAR)Storage + 12, &Frame->Type, sizeof(Frame->Type));
    return Storage;
}

PNET_BUFFER_LIST NTAPI
NdisAllocateCloneNetBufferList(PNET_BUFFER_LIST Original, NDIS_HANDLE ListPool, NDIS_HANDLE BufferPool, ULONG Flags)
{
    PFRAME Copy = malloc(sizeof(*Copy));

    HOST_CHECK(Flags == NDIS_CLONE_FLAGS_USE_ORIGINAL_MDLS);
    InitializeFrame(Copy, FRAME_OF(Original)->Type);
    Clones++;
    return &Copy->List;
}

VOID NTAPI NdisFreeCloneNetBufferList(PNET_BUFFER_LIST Clone, ULONG Flags) { free(FRAME_OF(Clone)); }
VOID NTAPI NdisCopyReceiveNetBufferListInfo(PNET_BUFFER_LIST Destination, const NET_BUFFER_LIST *Source) { }

VOID
Ndis6FilterDispatchReturn(PLOGICAL_ADAPTER Adapter, PNET_BUFFER_LIST Lists, ULONG Flags)
{
    HOST_CHECK(Flags == NDIS_RETURN_FLAGS_DISPATCH_LEVEL);
    ReturnCalls++;
    while (Lists)
    {
        PNET_BUFFER_LIST Next = NET_BUFFER_LIST_NEXT_NBL(Lists);

        HOST_CHECK(Lists->NdisReserved[0] == (Lists == Reserved ? (PVOID)Reserved : NULL));
        HOST_CHECK(!FRAME_OF(Lists)->Returned);
        FRAME_OF(Lists)->Returned = 1;
        if (Recycle)
            NET_BUFFER_LIST_NEXT_NBL(Lists) = Lists;
        Lists = Next;
        Returned++;
    }
    if (Reenter)
    {
        PNET_BUFFER_LIST Later = Reenter;

        Reenter = NULL;
        HOST_CHECK(ADAPTER_REFERENCES && BindingReferences());
        NdisReturnNetBufferLists(Bindings, Later, Flags);
        HOST_CHECK(ADAPTER_REFERENCES && BindingReferences());
    }
}

static VOID NTAPI
Receive(NDIS_HANDLE Context, PNET_BUFFER_LIST Lists, NDIS_PORT_NUMBER Port, ULONG Count, ULONG Flags)
{
    PNDIS6_PROTOCOL_BINDING Binding = Context;
    PNET_BUFFER_LIST Item;
    ULONG Size = 0;

    Calls++;
    HOST_CHECK(Port == 5 && BindingReferences() > 0);
    for (Item = Lists; Item; Item = NET_BUFFER_LIST_NEXT_NBL(Item))
    {
        NET_FRAME_TYPE Type = FRAME_OF(Item)->Type;

        HOST_CHECK(!Type || Type == 3 || Binding->FrameTypes[0] == Type);
        Size++;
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

static VOID
OpenBindings(VOID)
{
    ULONG i;

    Device.IsNdis6 = TRUE;
    Device.Ndis6Context = &Ext;
    Ext.LifecycleRundown.Count &= ~(ULONG_PTR)1;
    Protocol.Characteristics.ReceiveNetBufferListsHandler = Receive;
    KeInitializeSpinLock(&Ext.ProtocolBindingListLock);
    InitializeListHead(&Ext.ProtocolBindingList);
    for (i = 0; i < RTL_NUMBER_OF(Bindings); i++)
    {
        Bindings[i].Signature = NDIS6_PROTOCOL_BINDING_SIGNATURE;
        Bindings[i].DriverBlock = &Protocol;
        Bindings[i].Adapter = &Device;
        Bindings[i].ProtocolBindingContext = &Bindings[i];
        Bindings[i].State = NDIS6_PROTOCOL_STATE_RUNNING;
        Bindings[i].Closing = FALSE;
        Bindings[i].FrameTypeCount = i == 2 ? 1 : 2;
        Bindings[i].FrameTypes[0] = (NET_FRAME_TYPE)(1u << i);
        Bindings[i].FrameTypes[1] = 3;
        InsertTailList(&Ext.ProtocolBindingList, &Bindings[i].AdapterLink);
    }
}

static VOID
Exercise(ULONG Case)
{
    FRAME Frames[4];
    ULONG Flags = NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL, i;

    Calls = Clones = Returned = ReturnCalls = 0;
    Hold = Case == 1;
    Legacy = Case == 2;
    BlockAdapter = Case == 3;
    BlockBinding = Case == 4;
    NoStorage = Case == 5;
    if (Case == 6)
        Flags |= NDIS_RECEIVE_FLAGS_RESOURCES;
    OpenBindings();
    for (i = 0; i < RTL_NUMBER_OF(Frames); i++)
    {
        InitializeFrame(&Frames[i], 1);
        if (i)
            NEXT(&Frames[i - 1]) = &Frames[i].List;
    }
    if (Case == 7) Frames[1].Type = 2;
    if (Case == 8) Frames[2].Type = 3;
    if (Case == 9) Frames[3].Type = 8;
    if (Case == 12) Frames[0].Type = 0;
    if (Case == 11)
    {
        Reserved = &Frames[2].List;
        Reserved->NdisReserved[0] = Reserved;
    }
    Reads = 0;
    Ndis6FilterTerminalReceive(&Device, &Frames[0].List, 5, Case == 10 ? 3 : 4, Flags);
    if (Case <= 1)
    {
        HOST_CHECK(Reads == RTL_NUMBER_OF(Frames));
        HOST_CHECK(Calls == 1 && Clones == 0);
        if (Hold)
        {
            HOST_CHECK(Held == &Frames[0].List && !Returned && BindingReferences() == 1 && ADAPTER_REFERENCES == 1);
            NEXT(&Frames[1]) = NULL;
            Reenter = &Frames[2].List;
            NdisReturnNetBufferLists(Bindings, &Frames[0].List, 1);
        }
        HOST_CHECK(ReturnCalls == (Hold ? 2 : 1));
    }
    else if (Case == 6)
        HOST_CHECK(!Returned && Calls == 4 && Clones == 4 && NEXT(&Frames[0]) == &Frames[1].List);
    else if (Case == 3 || Case == 4)
        HOST_CHECK(!Calls);
    else
        HOST_CHECK(Calls == (Case == 8 ? 5 : Case == 9 ? 3 : Case == 12 ? 6 : 4) && Clones == Calls);
    HOST_CHECK(Returned == (Case == 6 ? 0 : 4));
    HOST_CHECK(!ADAPTER_REFERENCES && !BindingReferences());
    HOST_CHECK(HostPoolAllocations == HostPoolFrees && HostPoolFailAfter == -1);
    Reserved = NULL;
}

static VOID
MixedReturns(VOID)
{
    FRAME Frames[5];
    PNET_BUFFER_LIST Clone;
    ULONG i;

    Hold = Recycle = TRUE;
    NoStorage = BlockAdapter = BlockBinding = Legacy = FALSE;
    Calls = Clones = Returned = ReturnCalls = 0;
    OpenBindings();
    for (i = 0; i < RTL_NUMBER_OF(Frames); i++)
        InitializeFrame(&Frames[i], 1);
    NEXT(&Frames[0]) = &Frames[1].List;
    NEXT(&Frames[2]) = &Frames[3].List;
    Ndis6FilterTerminalReceive(&Device, &Frames[0].List, 5, 2, 1);
    Ndis6FilterTerminalReceive(&Device, &Frames[2].List, 5, 2, 1);
    Legacy = TRUE;
    Ndis6FilterTerminalReceive(&Device, &Frames[4].List, 5, 1, 1);
    Legacy = FALSE;
    Clone = Held;
    HOST_CHECK(Clones == 1 && Calls == 3 && !Returned && Clone != &Frames[4].List);
    HOST_CHECK(ADAPTER_REFERENCES == 3 && BindingReferences() == 3);
    NEXT(&Frames[0]) = &Frames[2].List;
    NEXT(&Frames[3]) = Clone;
    NET_BUFFER_LIST_NEXT_NBL(Clone) = &Frames[1].List;
    NdisReturnNetBufferLists(Bindings, &Frames[0].List, 1);
    HOST_CHECK(!BindingReferences() && !ADAPTER_REFERENCES);
    HOST_CHECK(Returned == 5 && ReturnCalls == 4);
    for (i = 0; i < RTL_NUMBER_OF(Frames); i++)
        HOST_CHECK(Frames[i].Returned && NEXT(&Frames[i]) == &Frames[i].List);
}

int main(void)
{
    ULONG i;

    Ndis6RxInitializeLookasides();
    HostIrql = DISPATCH_LEVEL;
    for (i = 0; i <= 12; i++)
        Exercise(i);
    MixedReturns();
    return HOST_CHECK_DONE();
}
