/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A miniport retreats into the room before a sent 802.11 frame, and the filter releases all of it
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 */

#include "drivers/network/ndis/ndis/60nbl.c"
#include "drivers/network/nwifi/datapath.c"
#include <hostrt.h>

#define PAYLOAD_LENGTH 121
/* The room the filter leaves. A longer retreat still works, but NDIS has to add an MDL for it. */
#define TX_ROOM 64
#define FRAME_HEADERS (IEEE80211_MAC_HEADER_LEN + RFC1042_SNAP_HEADER_LEN)

static NWIFI_ADAPTER Adapter;
static PNET_BUFFER_LIST Sent;
static ULONG Sends, FilterAllocations, FilterFrees;
static const UCHAR OurMac[] = {0x02, 1, 2, 3, 4, 5}, ApMac[] = {0x02, 6, 7, 8, 9, 10}, PeerMac[] = {0x02, 11, 12, 13, 14, 15};
static UCHAR Payload[PAYLOAD_LENGTH];

PVOID NwifiAllocate(SIZE_T Size)
{
    PVOID Buffer = calloc(1, Size);

    if (Buffer != NULL)
        FilterAllocations++;
    return Buffer;
}

VOID NwifiFree(PVOID Buffer)
{
    if (Buffer != NULL)
    {
        free(Buffer);
        FilterFrees++;
    }
}

VOID NTAPI NdisFSendNetBufferLists(NDIS_HANDLE NdisFilterHandle, PNET_BUFFER_LIST NetBufferList, NDIS_PORT_NUMBER PortNumber,
                                   ULONG SendFlags)
{
    (void)NdisFilterHandle; (void)PortNumber; (void)SendFlags;
    Sent = NetBufferList;
    Sends++;
}

/* Fills the space a retreat gave, as a miniport that writes a longer header does */
static VOID WriteStart(PNET_BUFFER NetBuffer, ULONG Length)
{
    PMDL Mdl = NET_BUFFER_CURRENT_MDL(NetBuffer);
    ULONG Offset = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer);

    while (Length != 0 && Mdl != NULL)
    {
        ULONG MdlLength = MmGetMdlByteCount(Mdl);
        ULONG Chunk;
        PUCHAR Va;

        if (Offset > MdlLength)
        {
            HOST_CHECK_MSG(FALSE, "the retreated MDL offset is invalid");
            return;
        }
        if (Offset == MdlLength)
        {
            Mdl = Mdl->Next;
            Offset = 0;
            continue;
        }

        Va = (PUCHAR)MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority);
        HOST_CHECK_MSG(Va != NULL, "the retreated MDL is not mapped");
        if (Va == NULL)
            return;

        Chunk = MdlLength - Offset;
        if (Chunk > Length)
            Chunk = Length;
        memset(Va + Offset, 0xEE, Chunk);
        Length -= Chunk;
        Mdl = Mdl->Next;
        Offset = 0;
    }
    HOST_CHECK_MSG(Length == 0, "%lu retreated bytes could not be written", Length);
}

static VOID Retreat(const char *Name, ULONG Growth, BOOLEAN InPlace)
{
    ULONG Filter = FilterAllocations - FilterFrees;
    ULONG Pool = HostPoolAllocations - HostPoolFrees;
    ULONG PoolBefore;
    PNET_BUFFER NetBuffer;
    PMDL Mdl;
    ULONG Offset, Length;
    PUCHAR Frame;
    UCHAR Before[FRAME_HEADERS + PAYLOAD_LENGTH];
    NDIS_STATUS Status;

    Sends = 0;
    Sent = NULL;
    Status = NwifiInjectL2Frame(&Adapter, (PUCHAR)PeerMac, 0x888E, Payload, PAYLOAD_LENGTH, TRUE, NULL);
    HOST_CHECK_MSG(Status == NDIS_STATUS_SUCCESS && Sends == 1,
                   "%s: status 0x%08lx, %lu sends", Name, (ULONG)Status, Sends);
    if (Sent == NULL)
        return;

    NetBuffer = NET_BUFFER_LIST_FIRST_NB(Sent);
    Mdl = NET_BUFFER_CURRENT_MDL(NetBuffer);
    Offset = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer);
    Length = NET_BUFFER_DATA_LENGTH(NetBuffer);
    Frame = (PUCHAR)MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority) + Offset;
    if (Length != FRAME_HEADERS + PAYLOAD_LENGTH)
    {
        HOST_CHECK_MSG(FALSE, "%s: the frame has %lu bytes", Name, Length);
        return;
    }
    memcpy(Before, Frame, Length);

    PoolBefore = HostPoolAllocations;
    Status = NdisRetreatNetBufferDataStart(NetBuffer, Growth, 0, NULL);
    HOST_CHECK_MSG(Status == NDIS_STATUS_SUCCESS, "%s: retreat status 0x%08lx", Name, (ULONG)Status);
    if (Status != NDIS_STATUS_SUCCESS)
        return;
    HOST_CHECK_MSG(NET_BUFFER_DATA_LENGTH(NetBuffer) == Length + Growth,
                   "%s: retreated length is %lu", Name, NET_BUFFER_DATA_LENGTH(NetBuffer));
    if (NET_BUFFER_DATA_LENGTH(NetBuffer) != Length + Growth)
        return;

    if (InPlace)
    {
        HOST_CHECK_MSG(HostPoolAllocations == PoolBefore, "%s: the retreat allocated memory", Name);
        HOST_CHECK_MSG(NET_BUFFER_CURRENT_MDL(NetBuffer) == Mdl && NET_BUFFER_FIRST_MDL(NetBuffer) == Mdl,
                       "%s: the retreat replaced the MDL", Name);
        HOST_CHECK_MSG(NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer) == Offset - Growth,
                       "%s: retreated offset is %lu", Name, NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer));
    }
    else
    {
        HOST_CHECK_MSG(HostPoolAllocations > PoolBefore, "%s: the retreat allocated no memory", Name);
        HOST_CHECK_MSG(NET_BUFFER_FIRST_MDL(NetBuffer) != Mdl && NET_BUFFER_FIRST_MDL(NetBuffer)->Next == Mdl,
                       "%s: the retreat did not prepend an MDL", Name);
    }

    WriteStart(NetBuffer, Growth);
    HOST_CHECK_MSG(memcmp(Frame, Before, Length) == 0, "%s: the frame changed", Name);

    NdisAdvanceNetBufferDataStart(NetBuffer, Growth, TRUE, NULL);
    HOST_CHECK_MSG(NET_BUFFER_CURRENT_MDL(NetBuffer) == Mdl && NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer) == Offset,
                   "%s: advance did not restore the MDL position", Name);
    HOST_CHECK_MSG(NET_BUFFER_DATA_LENGTH(NetBuffer) == Length,
                   "%s: advanced length is %lu", Name, NET_BUFFER_DATA_LENGTH(NetBuffer));

    NET_BUFFER_LIST_STATUS(Sent) = NDIS_STATUS_SUCCESS;
    NwifiSendCompleteFromLower(&Adapter, Sent, 0);
    HOST_CHECK_MSG(FilterAllocations - FilterFrees == Filter, "%s: filter allocations were not released", Name);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Pool, "%s: pool allocations were not released", Name);
    HOST_CHECK_MSG(Adapter.PendingSends == 0, "%s: pending sends remain", Name);
}

int main(void)
{
    NET_BUFFER_LIST_POOL_PARAMETERS Parameters;
    ULONG i;

    HostIrql = PASSIVE_LEVEL;
    for (i = 0; i < sizeof(Payload); i++)
        Payload[i] = (UCHAR)(i * 7 + 1);
    memcpy(Adapter.MacAddress, OurMac, 6);
    memcpy(Adapter.Bssid, ApMac, 6);
    Adapter.FilterHandle = &Adapter;

    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Parameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Parameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Parameters.fAllocateNetBuffer = TRUE;
    Parameters.ContextSize = NWIFI_NBL_CONTEXT_SIZE;
    Parameters.PoolTag = 'tseT';
    Adapter.TxNblPool = NdisAllocateNetBufferListPool(NULL, &Parameters);
    HOST_CHECK(Adapter.TxNblPool != NULL);
    if (Adapter.TxNblPool == NULL)
        return HOST_CHECK_DONE();

    Retreat("QoS control and CCMP header", 10, TRUE);
    Retreat("the whole room", TX_ROOM, TRUE);
    Retreat("more than the room", TX_ROOM + 16, FALSE);
    Retreat("again", 10, TRUE);

    HOST_CHECK(Adapter.TxOk == 4);
    return HOST_CHECK_DONE();
}
