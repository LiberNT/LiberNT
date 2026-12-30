/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A binding cannot close, and so its miniport cannot be halted for a sleep, while one of its frames is below or its sender is still inside
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60protodata.c"
#include "drivers/network/ndis/ndis/60thunk_tx.c"
#include <hostrt.h>

#define FRAMES 4

static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Miniport;
static NDIS6_PROTOCOL_DRIVER_BLOCK Protocol;
static NDIS6_PROTOCOL_BINDING Binding;
static NET_BUFFER_LIST Frames[FRAMES];
static PNET_BUFFER_LIST Below[FRAMES];
static ULONG BelowCount, Sent, Done, Refused, Order, PauseAt, CloseAt;
static BOOLEAN Inside;

static ULONG Holders(VOID)
{
    return (ULONG)(Binding.RundownRef.Count / 2);
}

/* What a close waits for: every frame below holds the binding, and the sender as long as it is inside */
static VOID Held(VOID)
{
    HOST_CHECK_MSG(Holders() == BelowCount + (Inside ? 1 : 0), "%u holders, %u frames below, sender inside %d", Holders(), BelowCount, Inside);
    HOST_CHECK_MSG(Ext.TxInFlightCount == (LONG)BelowCount, "%d frames counted, %u below", (int)Ext.TxInFlightCount, BelowCount);
}

static VOID CompleteOne(VOID)
{
    PNET_BUFFER_LIST Frame = Below[--BelowCount];

    NET_BUFFER_LIST_STATUS(Frame) = NDIS_STATUS_SUCCESS;
    BelowCount++;
    NdisMSendNetBufferListsComplete(&Adapter, Frame, 0);
    BelowCount--;
    Held();
}

VOID Ndis6FilterDispatchSend(PLOGICAL_ADAPTER To, PNET_BUFFER_LIST Frame, NDIS_PORT_NUMBER Port, ULONG Flags)
{
    Ndis6FilterTerminalSend(To, Frame, Port, Flags);
}

VOID Ndis6FilterDispatchSendComplete(PLOGICAL_ADAPTER From, PNET_BUFFER_LIST Frame, ULONG Flags)
{
    Ndis6FilterTerminalSendComplete(From, Frame, Flags);
}

static VOID NTAPI MiniportSend(NDIS_HANDLE Context, PNET_BUFFER_LIST Frame, NDIS_PORT_NUMBER Port, ULONG Flags)
{
    (void)Port; (void)Flags;
    HOST_CHECK(Context == (NDIS_HANDLE)&Miniport && Ext.TxAccepting);
    Below[BelowCount++] = Frame;
    Held();
    if (Order & (1 << Sent))
        CompleteOne();
    Sent++;
    if (Sent == PauseAt)
        Ext.TxAccepting = FALSE;
    if (Sent == CloseAt)
        InterlockedExchange(&Binding.Closing, TRUE);
}

static VOID NTAPI ProtocolDone(NDIS_HANDLE Context, PNET_BUFFER_LIST Frame, ULONG Flags)
{
    (void)Flags;
    HOST_CHECK(Context == (NDIS_HANDLE)&Protocol);
    HOST_CHECK_MSG(Holders() != 0, "the protocol gets a frame of a binding that nobody holds");
    if (NET_BUFFER_LIST_STATUS(Frame) == NDIS_STATUS_SUCCESS)
        Done++;
    else
    {
        HOST_CHECK(NET_BUFFER_LIST_STATUS(Frame) == NDIS_STATUS_PAUSED || NET_BUFFER_LIST_STATUS(Frame) == NDIS_STATUS_CLOSING);
        Refused++;
    }
}

static VOID Send(ULONG Count)
{
    ULONG i;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Ext, sizeof(Ext));
    RtlZeroMemory(&Binding, sizeof(Binding));
    RtlZeroMemory(Frames, sizeof(Frames));
    Adapter.IsNdis6 = TRUE;
    Adapter.Ndis6Context = &Ext;
    Ext.DriverBlock = &Miniport;
    Ext.MiniportAdapterContext = &Miniport;
    KeInitializeSpinLock(&Ext.TxLookupLock);
    KeInitializeEvent(&Ext.TxDrainEvent, NotificationEvent, TRUE);
    InitializeListHead(&Ext.InFlightNblsTx);
    Ext.TxAccepting = TRUE;
    Miniport.Characteristics.SendNetBufferListsHandler = MiniportSend;
    Protocol.Characteristics.SendNetBufferListsCompleteHandler = ProtocolDone;
    Binding.Signature = NDIS6_PROTOCOL_BINDING_SIGNATURE;
    Binding.State = NDIS6_PROTOCOL_STATE_RUNNING;
    Binding.Adapter = &Adapter;
    Binding.DriverBlock = &Protocol;
    Binding.ProtocolBindingContext = &Protocol;
    ExInitializeRundownProtection(&Binding.RundownRef);
    BelowCount = Sent = Done = Refused = 0;
    for (i = 0; i + 1 < Count; i++)
        NET_BUFFER_LIST_NEXT_NBL(&Frames[i]) = &Frames[i + 1];

    Inside = TRUE;
    NdisSendNetBufferLists(&Binding, &Frames[0], 0, 0);
    Inside = FALSE;
    Held();
    HOST_CHECK(Sent == (PauseAt < CloseAt ? min(PauseAt, Count) : min(CloseAt, Count)));
    while (BelowCount != 0)
        CompleteOne();
    HOST_CHECK_MSG(Done == Sent && Done + Refused == Count, "%u frames: %u sent, %u done, %u refused", Count, Sent, Done, Refused);
    HOST_CHECK(Holders() == 0 && Ext.TxInFlightCount == 0 && KeReadStateEvent(&Ext.TxDrainEvent));
}

int main(void)
{
    ULONG Count;

    for (Count = 1; Count <= FRAMES; Count++)
        for (Order = 0; Order < (1u << Count); Order++)
            for (PauseAt = 1; PauseAt <= Count + 1; PauseAt++)
                for (CloseAt = 1; CloseAt <= Count + 1; CloseAt++)
                    Send(Count);
    return HOST_CHECK_DONE();
}
