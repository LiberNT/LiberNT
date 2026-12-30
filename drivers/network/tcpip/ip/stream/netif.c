/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dual-stack network interface registration and routed stream output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lwip/tcpip.h>
#include "../../../inet/mptcp_tcp.h"
#include "lwip/ethip6.h"
#include "lwip/mld6.h"
#include "lwip/prot/ethernet.h"


static
VOID
TCPLinkOutputComplete(
    PVOID Context,
    PNDIS_PACKET NdisPacket,
    NDIS_STATUS NdisStatus)
{
    FreeNdisPacket(NdisPacket);
}

static
err_t
TCPLinkOutput(struct netif *netif, struct pbuf *p)
{
    PIP_INTERFACE IF = netif->state;
    struct eth_hdr Header;
    PNDIS_PACKET NdisPacket;
    NDIS_STATUS NdisStatus;
    PCHAR Data;
    UINT Size;
    u16_t Length;

    if (p->tot_len <= SIZEOF_ETH_HDR)
        return ERR_ARG;

    if (pbuf_copy_partial(p, &Header, SIZEOF_ETH_HDR, 0) != SIZEOF_ETH_HDR ||
        Header.type != PP_HTONS(ETHTYPE_IPV6))
        return ERR_ARG;

    Length = p->tot_len - SIZEOF_ETH_HDR;

    NdisStatus = AllocatePacketWithBuffer(&NdisPacket, NULL, Length);
    if (NdisStatus != NDIS_STATUS_SUCCESS)
        return ERR_MEM;

    GetDataPtr(NdisPacket, 0, &Data, &Size);
    if (pbuf_copy_partial(p, Data, Length, SIZEOF_ETH_HDR) != Length)
    {
        FreeNdisPacket(NdisPacket);
        return ERR_BUF;
    }

    PC(NdisPacket)->DLComplete = TCPLinkOutputComplete;

    (*IF->Transmit)(IF->Context, NdisPacket, 0, Header.dest.addr, LAN_PROTO_IPv6);

    return ERR_OK;
}

static
err_t
TCPMldMacFilter(struct netif *netif, const ip6_addr_t *group, enum netif_mac_filter_action action)
{
    PIP_INTERFACE IF = netif->state;
    const u8_t *GroupBytes = (const u8_t *)&group->addr[3];
    UCHAR Address[ETH_HWADDR_LEN];

    Address[0] = 0x33;
    Address[1] = 0x33;
    Address[2] = GroupBytes[0];
    Address[3] = GroupBytes[1];
    Address[4] = GroupBytes[2];
    Address[5] = GroupBytes[3];

    if (LANUpdateMulticastList(IF->Context, Address, action == NETIF_ADD_MAC_FILTER) != NDIS_STATUS_SUCCESS)
        return ERR_IF;

    return ERR_OK;
}

static
err_t
TCPEthIp6Output(struct netif *netif, struct pbuf *p, const ip6_addr_t *dest)
{
    if (ip6_addr_ismulticast(dest))
        LibIP6NoteMulticastDestination(netif, dest);
    return ethip6_output(netif, p, dest);
}

static
err_t
TCPLoopbackOutput6(struct netif *netif, struct pbuf *p, const ip6_addr_t *dest)
{
    return ERR_RTE;
}

struct netif *
LibIP4FallbackRoute(const ip4_addr_t *Destination)
{
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    struct netif *Netif;
    IP_ADDRESS Address;

    LWIP_ASSERT_CORE_LOCKED();
    if ((netif_default && netif_is_up(netif_default) && netif_is_link_up(netif_default) &&
         !ip4_addr_isany_val(*netif_ip4_addr(netif_default)) &&
         !ip4_addr_isloopback(netif_ip4_addr(netif_default))) ||
        ip4_addr_ismulticast(Destination) || Destination->addr == IPADDR_BROADCAST ||
        ip4_addr_isany_val(*Destination) || ip4_addr_isloopback(Destination))
        return NULL;

    AddrInitIPv4(&Address, Destination->addr);
    Neighbor = RouterGetRoute(&Address);
    if (!Neighbor)
        return NULL;

    NETIF_FOREACH(Netif)
    {
        if (Netif->state == Neighbor->Interface && netif_is_up(Netif) &&
            netif_is_link_up(Netif) && !ip4_addr_isany_val(*netif_ip4_addr(Netif)))
            break;
    }
    NBDereferenceNeighbor(Neighbor);
    return Netif;
}

static VOID TCPSelectDefaultInterface(VOID);

err_t
TCPSendDataCallback(struct netif *Netif, struct pbuf *Buffer, const ip4_addr_t *Destination)
{
    IP_PACKET Packet;
    PIPv4_HEADER Header;
    UINT Size;
    USHORT Ports[2] = {0};
    ULONGLONG PathId;
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    NTSTATUS Status;
    err_t Error = ERR_BUF;

    LWIP_ASSERT_CORE_LOCKED();
    ASSERT(Netif != NULL);
    ASSERT(Destination != NULL);
    if (!Buffer || Buffer->tot_len < sizeof(IPv4_HEADER))
        return ERR_ARG;
    IPInitializePacket(&Packet, IP_ADDRESS_V4);
    Packet.TotalSize = Buffer->tot_len;
    Status = AllocatePacketWithBuffer(&Packet.NdisPacket, NULL, Packet.TotalSize);
    if (!NT_SUCCESS(Status))
        return ERR_MEM;
    GetDataPtr(Packet.NdisPacket, 0, (PCHAR *)&Header, &Size);
    if (!Header || Size != Packet.TotalSize ||
        pbuf_copy_partial(Buffer, Header, Buffer->tot_len, 0) != Buffer->tot_len)
        goto Fail;
    Packet.Header = Header;
    Packet.MappedHeader = TRUE;
    Packet.HeaderSize = (Header->VerIHL & 15) * 4;
    if ((Header->VerIHL >> 4) != 4 || Packet.HeaderSize < sizeof(*Header) ||
        Packet.HeaderSize > Size || WN2H(Header->TotalLength) != Size)
        goto Fail;
    Packet.Position = Packet.HeaderSize;
    Packet.Data = (PUCHAR)Header + Packet.Position;
    AddrInitIPv4(&Packet.SrcAddr, Header->SrcAddr);
    AddrInitIPv4(&Packet.DstAddr, Header->DstAddr);
    if (!(WN2H(Header->FlagsFragOfs) & (IPv4_MF_MASK | IPv4_FRAGOFS_MASK)) &&
        (Header->Protocol == IPPROTO_TCP || Header->Protocol == IPPROTO_UDP))
    {
        if (Size - Packet.Position < sizeof(Ports))
            goto Fail;
        RtlCopyMemory(Ports, Packet.Data, sizeof(Ports));
    }
    Neighbor = RouteTransportIPv4(&Packet.DstAddr, Header->SrcAddr, Header->Protocol, Ports[0], Ports[1]);
    if (!Neighbor)
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_outnoroutes);
        Error = ERR_RTE;
        goto Fail;
    }
    Status = IPSendDatagramOnPath(&Packet, Neighbor, &PathId);
    if (NT_SUCCESS(Status))
        Buffer->path_id = PathId;
    NBDereferenceNeighbor(Neighbor);
    return NT_SUCCESS(Status) ? ERR_OK : (Status == STATUS_INSUFFICIENT_RESOURCES ? ERR_MEM : ERR_IF);

Fail:
    Packet.Free(&Packet);
    return Error;
}

int
MpTcpSource(struct tcp_pcb *Owner, const ip_addr_t *Remote, ip_addr_t *Local)
{
    struct netif *Netif;

    LWIP_ASSERT_CORE_LOCKED();
    if (Owner->netif_idx != NETIF_NO_INDEX || ip_addr_isloopback(&Owner->local_ip))
        return 0;
    if (IP_IS_V6(Remote))
    {
        const ip_addr_t *Source;

        if (ip6_addr_islinklocal(ip_2_ip6(Remote)) || ip6_addr_isipv4mappedipv6(ip_2_ip6(Remote)))
            return 0;
        Netif = ip6_route(IP6_ADDR_ANY6, ip_2_ip6(Remote));
        if (!Netif || !netif_is_up(Netif) || !netif_is_link_up(Netif))
            return 0;
        Source = ip6_select_source_address(Netif, ip_2_ip6(Remote));
        if (!Source || ip_addr_isloopback(Source) || ip6_addr_islinklocal(ip_2_ip6(Source)))
            return 0;
        *Local = *Source;
        return 1;
    }
    else
    {
        IP_ADDRESS Destination, Address;
        PNEIGHBOR_CACHE_ENTRY Neighbor;
        BOOLEAN Selected;

        LibIPAddressFromLwip(Remote, &Destination);
        Neighbor = RouteIPv4(&Destination, NULL, 0);
        if (!Neighbor)
            return 0;
        Netif = Neighbor->Interface->TCPContext;
        Selected = Netif && netif_is_up(Netif) && netif_is_link_up(Netif) &&
                   !ip4_addr_isbroadcast(ip_2_ip4(Remote), Netif) &&
                   GetInterfaceSourceAddress(Neighbor->Interface, &Destination, &Neighbor->Address, &Address);
        NBDereferenceNeighbor(Neighbor);
        if (!Selected)
            return 0;
        LibIPAddressToLwip(&Address, Local);
        return !ip_addr_isloopback(Local) && !ip_addr_cmp(Local, Remote);
    }
}

static u32_t
InterfaceIndex(struct netif *Netif)
{
    PLIST_ENTRY Entry;
    KIRQL Irql;
    u32_t Index = 0;

    LWIP_ASSERT_CORE_LOCKED();
    if (Netif->state)
        return ((PIP_INTERFACE)Netif->state)->Index;
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->TCPContext == Netif)
        {
            Index = Nte->Interface->Index;
            break;
        }
    }
    KeReleaseSpinLock(&NetTableListLock, Irql);
    return Index;
}

int
MpTcpAlternate(struct tcp_pcb *Owner, unsigned Position, ip_addr_t *Local, u32_t Interface)
{
    struct netif *Netif;

    LWIP_ASSERT_CORE_LOCKED();
    if (Owner->netif_idx != NETIF_NO_INDEX || ip_addr_isloopback(&Owner->local_ip))
        return 0;
    NETIF_FOREACH(Netif)
    {
        if (!netif_is_up(Netif) || !netif_is_link_up(Netif) || !Netif->hwaddr_len ||
            (Interface && InterfaceIndex(Netif) != Interface))
            continue;
        if (IP_IS_V4_VAL(Owner->local_ip))
        {
            const ip_addr_t *Candidate = netif_ip_addr4(Netif);

            if (!ip_addr_isany(Candidate) && !ip_addr_isloopback(Candidate) &&
                (Interface || !ip_addr_cmp(Candidate, &Owner->local_ip)) && !Position--)
            {
                *Local = *Candidate;
                return 1;
            }
        }
        else
        {
            for (unsigned i = 0; i < LWIP_IPV6_NUM_ADDRESSES; ++i)
            {
                const ip_addr_t *Candidate = netif_ip_addr6(Netif, i);

                if (!ip6_addr_ispreferred(netif_ip6_addr_state(Netif, i)) ||
                    ip6_addr_islinklocal(ip_2_ip6(Candidate)) || ip_addr_isloopback(Candidate) ||
                    (!Interface && ip_addr_cmp(Candidate, &Owner->local_ip)))
                    continue;
                if (!Position--)
                {
                    *Local = *Candidate;
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* IPv4 aliases have no netif state pointer, so identify their link through the NTE. */
static BOOLEAN
OnInterface(struct netif *Netif, PIP_INTERFACE Interface)
{
    PLIST_ENTRY Entry;
    KIRQL Irql;
    BOOLEAN Found = FALSE;

    LWIP_ASSERT_CORE_LOCKED();
    if (Netif->state)
        return Netif->state == Interface;
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface == Interface && Nte->TCPContext == Netif)
        {
            Found = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&NetTableListLock, Irql);
    return Found;
}

static VOID
UpdateCarrier(PIP_INTERFACE Interface)
{
    struct netif *Netif;
    BOOLEAN Up;

    LWIP_ASSERT_CORE_LOCKED();
    Up = !Interface->AddressLength || IsInterfaceOperational(Interface);
    NETIF_FOREACH(Netif)
    {
        if (!OnInterface(Netif, Interface))
            continue;
        if (Up)
            netif_set_link_up(Netif);
        else
            netif_set_link_down(Netif);
        MpTcpLinkState(netif_ip_addr4(Netif), Up);
        for (unsigned i = 0; i < LWIP_IPV6_NUM_ADDRESSES; ++i)
            if (ip6_addr_isvalid(netif_ip6_addr_state(Netif, i)))
                MpTcpLinkState(netif_ip_addr6(Netif, i), Up);
    }
}

VOID
TCPUpdateInterfaceLinkStatus(PIP_INTERFACE Interface)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    LOCK_TCPIP_CORE();
    UpdateCarrier(Interface);
    UNLOCK_TCPIP_CORE();
}

VOID
TCPUpdateInterfaceIPInformation(PIP_INTERFACE Interface)
{
    ip4_addr_t Address, Mask;
    struct netif *Netif;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    LOCK_TCPIP_CORE();
    Netif = Interface->TCPContext;
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    Address.addr = Interface->Unicast.Address.IPv4Address;
    Mask.addr = Interface->Netmask.Address.IPv4Address;
    KeReleaseSpinLock(&NetTableListLock, Irql);
    netif_set_addr(Netif, &Address, &Mask, IP4_ADDR_ANY4);
    netif_set_up(Netif);
    if (!ip4_addr_isany_val(Address))
        netif_set_default(Netif);
    else
        TCPSelectDefaultInterface();
    UNLOCK_TCPIP_CORE();
}

err_t
TCPInterfaceInit(struct netif *Netif)
{
    PIP_INTERFACE Interface = Netif->state;

    LWIP_ASSERT_CORE_LOCKED();
    if (Interface->AddressLength > sizeof(Netif->hwaddr) ||
        (Interface->AddressLength && !Interface->Address))
        return ERR_ARG;
    Netif->output = TCPSendDataCallback;
    Netif->mtu = (u16_t)min(Interface->MTU, MAXUSHORT);
    Netif->hwaddr_len = (u8_t)Interface->AddressLength;
    Netif->name[0] = Interface->AddressLength ? 'e' : 'l';
    Netif->name[1] = Interface->AddressLength ? 'n' : 'o';
    Netif->flags = NETIF_FLAG_BROADCAST;
    if (Netif->hwaddr_len == ETH_HWADDR_LEN)
    {
        RtlCopyMemory(Netif->hwaddr, Interface->Address, Netif->hwaddr_len);
        Netif->output_ip6 = TCPEthIp6Output;
        Netif->linkoutput = TCPLinkOutput;
        Netif->mld_mac_filter = TCPMldMacFilter;
        Netif->flags |= NETIF_FLAG_MLD6;
    }
    else
        Netif->output_ip6 = TCPLoopbackOutput6;
    return ERR_OK;
}

VOID
TCPRegisterInterface(PIP_INTERFACE IF)
{
    struct netif *Netif;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(IF->TCPContext);
    LOCK_TCPIP_CORE();
    Netif = netif_add(IF->TCPContext, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IF, TCPInterfaceInit, tcpip_input);
    if (!Netif)
    {
        IF->TCPContext = NULL;
        UNLOCK_TCPIP_CORE();
        return;
    }
    UpdateCarrier(IF);
    if (IF->AddressLength == ETH_HWADDR_LEN)
    {
        ip6_addr_t AllNodes = {0};

        ip6_addr_set_allnodes_linklocal(&AllNodes);
        TCPMldMacFilter(Netif, &AllNodes, NETIF_ADD_MAC_FILTER);
        LibIP6CreateLinkLocal(Netif);
        netif_set_ip6_autoconfig_enabled(Netif, 1);
    }
    else
    {
        ip6_addr_t LoopbackAddress;
        s8_t Index;

        ip6_addr_set_loopback(&LoopbackAddress);
        if (netif_add_ip6_address(Netif, &LoopbackAddress, &Index) == ERR_OK)
            netif_ip6_addr_set_state(Netif, Index, IP6_ADDR_PREFERRED);
    }

    netif_set_up(Netif);
    UNLOCK_TCPIP_CORE();
}

VOID
TCPUnregisterInterface(PIP_INTERFACE IF)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    LibIP6ForgetNetif(IF->TCPContext);
    LOCK_TCPIP_CORE();
    LibIP6ConfigForgetNetif(IF->TCPContext);
    netif_remove(IF->TCPContext);
    TCPSelectDefaultInterface();
    UNLOCK_TCPIP_CORE();
}

static
err_t
TCPAliasInterfaceInit(struct netif *netif)
{
    PIP_INTERFACE IF = netif->state;

    netif->output = TCPSendDataCallback;
    netif->output_ip6 = TCPLoopbackOutput6;
    netif->mtu = IF->MTU;
    netif->name[0] = 'e';
    netif->name[1] = 'a';
    netif->flags |= NETIF_FLAG_BROADCAST | NETIF_FLAG_LINK_UP;

    return ERR_OK;
}

static
VOID
TCPSelectDefaultInterface(VOID)
{
    struct netif *Netif, *Alias = NULL, *Other = NULL;

    if (netif_default && netif_is_up(netif_default) && !ip4_addr_isany_val(*netif_ip4_addr(netif_default)))
        return;

    NETIF_FOREACH(Netif)
    {
        if (!netif_is_up(Netif) || ip4_addr_isany_val(*netif_ip4_addr(Netif)))
            continue;
        if (Netif->state && Netif->hwaddr_len)
        {
            netif_set_default(Netif);
            return;
        }
        if (!Netif->state && !Alias)
            Alias = Netif;
        else if (!Other)
            Other = Netif;
    }

    if (Alias)
        netif_set_default(Alias);
    else if (Other)
        netif_set_default(Other);
}

struct tcp_address_msg
{
    PIP_NTE Nte;
    struct netif *Alias;
};

static
void
TCPAddInterfaceAddressCallback(void *arg)
{
    struct tcp_address_msg *msg = arg;
    PIP_NTE Nte = msg->Nte;
    PIP_INTERFACE IF = Nte->Interface;
    struct netif *Netif = IF->TCPContext;
    ip4_addr_t ipaddr, netmask, gw = {0};

    ipaddr.addr = Nte->Unicast.Address.IPv4Address;
    netmask.addr = Nte->Netmask.Address.IPv4Address;

    if (ip4_addr_isany_val(*netif_ip4_addr(Netif)))
    {
        netif_set_addr(Netif, &ipaddr, &netmask, &gw);
        netif_set_up(Netif);
        netif_set_default(Netif);
        Nte->TCPContext = Netif;
        return;
    }

    if (!msg->Alias)
        return;

    netmask.addr = 0xFFFFFFFF;
    if (!netif_add(msg->Alias, &ipaddr, &netmask, &gw, IF, TCPAliasInterfaceInit, tcpip_input))
        return;

    msg->Alias->state = NULL;
    netif_set_up(msg->Alias);
    Nte->TCPContext = msg->Alias;
    msg->Alias = NULL;
    TCPSelectDefaultInterface();
}

VOID
TCPAddInterfaceAddress(PIP_NTE Nte)
{
    struct tcp_address_msg msg;

    msg.Nte = Nte;
    msg.Alias = ExAllocatePoolZero(NonPagedPool, sizeof(struct netif), NTE_TAG);

    (void)tcpip_callback_wait(TCPAddInterfaceAddressCallback, &msg);

    if (msg.Alias)
        ExFreePoolWithTag(msg.Alias, NTE_TAG);
}

static
void
TCPRemoveInterfaceAddressCallback(void *arg)
{
    struct tcp_address_msg *msg = arg;
    PIP_NTE Nte = msg->Nte;
    struct netif *Netif = Nte->TCPContext;

    if (!Netif)
        return;

    Nte->TCPContext = NULL;

    if (Netif == Nte->Interface->TCPContext)
    {
        netif_set_addr(Netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
    }
    else
    {
        netif_remove(Netif);
        msg->Alias = Netif;
    }

    TCPSelectDefaultInterface();
}

VOID
TCPRemoveInterfaceAddress(PIP_NTE Nte)
{
    struct tcp_address_msg msg;

    msg.Nte = Nte;
    msg.Alias = NULL;

    (void)tcpip_callback_wait(TCPRemoveInterfaceAddressCallback, &msg);

    if (msg.Alias)
        ExFreePoolWithTag(msg.Alias, NTE_TAG);
}
