/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A miniport can grow the 802.11 header of a sent frame in place
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 */

#include "drivers/network/nwifi/datapath.c"
#include <hostrt.h>

/* A QoS control field (2 bytes) and a CCMP header (8 bytes) */
#define TX_HEADER_GROWTH 10
#define FRAME_HEADERS (IEEE80211_MAC_HEADER_LEN + RFC1042_SNAP_HEADER_LEN)

static NWIFI_ADAPTER Adapter;
static PNET_BUFFER_LIST Sent;
static ULONG Sends;
static const UCHAR OurMac[] = {0x02, 1, 2, 3, 4, 5}, ApMac[] = {0x02, 6, 7, 8, 9, 10}, PeerMac[] = {0x02, 11, 12, 13, 14, 15};
static UCHAR Payload[ETH_MTU];

PVOID NwifiAllocate(SIZE_T Size)
{
    return calloc(1, Size);
}

VOID NwifiFree(PVOID Buffer)
{
    free(Buffer);
}

PMDL NTAPI NdisAllocateMdl(NDIS_HANDLE NdisHandle, PVOID VirtualAddress, UINT Length)
{
    PMDL Mdl = calloc(1, sizeof(*Mdl));

    (void)NdisHandle;
    Mdl->StartVa = PAGE_ALIGN(VirtualAddress);
    Mdl->ByteOffset = BYTE_OFFSET(VirtualAddress);
    Mdl->ByteCount = Length;
    Mdl->MappedSystemVa = VirtualAddress;
    Mdl->MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl;
}

VOID NTAPI NdisFreeMdl(PMDL Mdl)
{
    free(Mdl);
}

PNET_BUFFER_LIST NTAPI NdisAllocateNetBufferAndNetBufferList(NDIS_HANDLE PoolHandle, USHORT ContextSize, USHORT ContextBackFill,
                                                             PMDL MdlChain, ULONG DataOffset, SIZE_T DataLength)
{
    PNET_BUFFER_LIST Nbl = calloc(1, sizeof(*Nbl));
    PNET_BUFFER NetBuffer = calloc(1, sizeof(*NetBuffer));

    (void)PoolHandle;
    Nbl->Context = calloc(1, sizeof(*Nbl->Context) + ContextBackFill + ContextSize);
    Nbl->Context->Size = ContextBackFill + ContextSize;
    Nbl->Context->Offset = ContextBackFill;
    NET_BUFFER_LIST_FIRST_NB(Nbl) = NetBuffer;
    NET_BUFFER_FIRST_MDL(NetBuffer) = NET_BUFFER_CURRENT_MDL(NetBuffer) = MdlChain;
    NET_BUFFER_DATA_OFFSET(NetBuffer) = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer) = DataOffset;
    NET_BUFFER_DATA_LENGTH(NetBuffer) = (ULONG)DataLength;
    return Nbl;
}

VOID NTAPI NdisFreeNetBufferList(PNET_BUFFER_LIST NetBufferList)
{
    free(NET_BUFFER_LIST_FIRST_NB(NetBufferList));
    free(NetBufferList->Context);
    free(NetBufferList);
}

VOID NTAPI NdisFSendNetBufferLists(NDIS_HANDLE NdisFilterHandle, PNET_BUFFER_LIST NetBufferList, NDIS_PORT_NUMBER PortNumber,
                                   ULONG SendFlags)
{
    (void)NdisFilterHandle; (void)PortNumber; (void)SendFlags;
    Sent = NetBufferList;
    Sends++;
}

static VOID CheckFrame(const char *Name, PNET_BUFFER_LIST Nbl, USHORT EtherType, ULONG PayloadLength)
{
    PNET_BUFFER NetBuffer = NET_BUFFER_LIST_FIRST_NB(Nbl);
    PMDL Mdl = NET_BUFFER_CURRENT_MDL(NetBuffer);
    ULONG Offset = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer), Length = NET_BUFFER_DATA_LENGTH(NetBuffer);
    PUCHAR Frame = (PUCHAR)Mdl->MappedSystemVa + Offset;

    HOST_CHECK_MSG(Offset >= TX_HEADER_GROWTH, "%s: %lu bytes of headroom", Name, Offset);
    HOST_CHECK_MSG(Length == FRAME_HEADERS + PayloadLength, "%s: the frame has %lu bytes", Name, Length);
    HOST_CHECK_MSG(Offset + Length == MmGetMdlByteCount(Mdl), "%s: the MDL has %lu bytes", Name, MmGetMdlByteCount(Mdl));
    HOST_CHECK_MSG(Frame[0] == IEEE80211_FC0_TYPE_DATA && Frame[1] == IEEE80211_FC1_DIR_TODS,
                   "%s: frame control %02x %02x", Name, Frame[0], Frame[1]);
    HOST_CHECK_MSG(memcmp(Frame + 4, ApMac, 6) == 0 && memcmp(Frame + 10, OurMac, 6) == 0 && memcmp(Frame + 16, PeerMac, 6) == 0,
                   "%s: wrong addresses", Name);
    HOST_CHECK_MSG(Frame[FRAME_HEADERS - 2] == EtherType >> 8 && Frame[FRAME_HEADERS - 1] == (EtherType & 0xFF),
                   "%s: wrong EtherType", Name);
    HOST_CHECK_MSG(memcmp(Frame + FRAME_HEADERS, Payload, PayloadLength) == 0, "%s: wrong payload", Name);
}

static VOID Inject(const char *Name, ULONG PayloadLength)
{
    NDIS_STATUS Status;

    Sends = 0;
    Sent = NULL;
    Status = NwifiInjectL2Frame(&Adapter, (PUCHAR)PeerMac, 0x888E, Payload, PayloadLength, TRUE, NULL);
    HOST_CHECK_MSG(Status == NDIS_STATUS_SUCCESS && Sends == 1, "%s: status 0x%08lx, %lu sends", Name, (ULONG)Status, Sends);
    if (Sent != NULL)
        CheckFrame(Name, Sent, 0x888E, PayloadLength);
}

static VOID Translate(const char *Name, ULONG PayloadLength)
{
    static UCHAR Ethernet[ETH_MAX_FRAME];
    PNET_BUFFER_LIST Original, Nbl;

    memcpy(Ethernet, PeerMac, 6);
    memcpy(Ethernet + 6, OurMac, 6);
    Ethernet[12] = 0x08;
    Ethernet[13] = 0x00;
    memcpy(Ethernet + ETH_HEADER_LEN, Payload, PayloadLength);
    Original = NdisAllocateNetBufferAndNetBufferList(NULL, 0, 0, NdisAllocateMdl(NULL, Ethernet, ETH_HEADER_LEN + PayloadLength), 0,
                                                     ETH_HEADER_LEN + PayloadLength);
    Nbl = NwifiTranslateTxFrame(&Adapter, NET_BUFFER_LIST_FIRST_NB(Original), Original, ApMac);
    HOST_CHECK_MSG(Nbl != NULL, "%s: no frame", Name);
    if (Nbl != NULL)
        CheckFrame(Name, Nbl, 0x0800, PayloadLength);
}

int main(void)
{
    ULONG i;

    HostIrql = PASSIVE_LEVEL;
    for (i = 0; i < sizeof(Payload); i++)
        Payload[i] = (UCHAR)(i * 7 + 1);
    memcpy(Adapter.MacAddress, OurMac, 6);
    memcpy(Adapter.Bssid, ApMac, 6);

    Inject("EAPOL", 121);
    Inject("one byte", 1);
    Inject("full EAPOL", ETH_MTU);
    Translate("IPv4", 100);
    Translate("full IPv4", ETH_MTU);
    return HOST_CHECK_DONE();
}
