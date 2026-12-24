
#include "precomp.h"

#include "lwip/pbuf.h"
#include "lwip/netifapi.h"
#include "lwip/ip.h"
#include "lwip/api.h"
#include "lwip/tcpip.h"
#include "lwip/ethip6.h"
#include "lwip/mld6.h"
#include "lwip/prot/ethernet.h"
#include <ipifcons.h>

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

    Address.Type = IP_ADDRESS_V4;
    Address.Address.IPv4Address = Destination->addr;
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

err_t
TCPSendDataCallback(struct netif *netif, struct pbuf *p, const ip4_addr_t *dest)
{
    NDIS_STATUS NdisStatus;
    PNEIGHBOR_CACHE_ENTRY NCE;
    IP_PACKET Packet;
    IP_ADDRESS RemoteAddress, LocalAddress;
    PIPv4_HEADER Header;
    ULONG Length;
    ULONG TotalLength;

    /* The caller frees the pbuf struct */

    if (p->len >= sizeof(IPv4_HEADER) && ((*(u8_t*)p->payload) & 0xF0) == 0x40)
    {
        Header = p->payload;

        LocalAddress.Type = IP_ADDRESS_V4;
        LocalAddress.Address.IPv4Address = Header->SrcAddr;

        RemoteAddress.Type = IP_ADDRESS_V4;
        RemoteAddress.Address.IPv4Address = Header->DstAddr;
    }
    else
    {
        return ERR_IF;
    }

    IPInitializePacket(&Packet, LocalAddress.Type);

    {
        PIP_INTERFACE SourceInterface, Constraint;
        USHORT Ports[2] = {0};
        UINT Offset = (Header->VerIHL & 15) * 4;
        ULONG Flow;

        if (Offset < sizeof(*Header) || Offset > p->tot_len)
            return ERR_IF;
        if (!(WN2H(Header->FlagsFragOfs) & (IPv4_MF_MASK | IPv4_FRAGOFS_MASK)) &&
            (Header->Protocol == IPPROTO_TCP || Header->Protocol == IPPROTO_UDP) &&
            pbuf_copy_partial(p, Ports, sizeof(Ports), (u16_t)Offset) != sizeof(Ports))
            return ERR_IF;
        SourceInterface = AddrLocateInterface(&LocalAddress);
        Constraint = SourceInterface && SourceInterface != Loopback && !SourceInterface->WeakHostSend ? SourceInterface : NULL;
        Flow = RouteFlowKey(LocalAddress.Address.IPv4Address, Header->Protocol, Ports[0], Ports[1]);
        NCE = RouteIPv4(&RemoteAddress, Constraint, Flow);
        if (SourceInterface)
            IPDereferenceInterface(SourceInterface);
    }
    if (!NCE)
    {
        return ERR_RTE;
    }

    NdisStatus = AllocatePacketWithBuffer(&Packet.NdisPacket, NULL, p->tot_len);
    if (NdisStatus != NDIS_STATUS_SUCCESS)
    {
        NBDereferenceNeighbor(NCE);
        return ERR_MEM;
    }

    GetDataPtr(Packet.NdisPacket, 0, (PCHAR*)&Packet.Header, &Packet.TotalSize);
    Packet.MappedHeader = TRUE;

    ASSERT(Packet.TotalSize == p->tot_len);

    TotalLength = p->tot_len;
    Length = 0;
    while (Length < TotalLength)
    {
        ASSERT(p->len <= TotalLength - Length);
        ASSERT(p->tot_len == TotalLength - Length);
        RtlCopyMemory((PCHAR)Packet.Header + Length, p->payload, p->len);
        Length += p->len;
        p = p->next;
    }
    ASSERT(Length == TotalLength);

    Packet.HeaderSize = (((PIPv4_HEADER)Packet.Header)->VerIHL & 15) * 4;
    Packet.TotalSize = TotalLength;
    Packet.SrcAddr = LocalAddress;
    Packet.DstAddr = RemoteAddress;

    NdisStatus = IPSendDatagram(&Packet, NCE);
    NBDereferenceNeighbor(NCE);
    if (!NT_SUCCESS(NdisStatus))
        return ERR_RTE;

    return 0;
}

static
VOID
TCPSetInterfaceLinkStatus(PIP_INTERFACE IF)
{
    ULONG OperationalStatus;

    GetInterfaceConnectionStatus(IF, &OperationalStatus);

    if (OperationalStatus == MIB_IF_OPER_STATUS_OPERATIONAL)
        netif_set_link_up(IF->TCPContext);
    else
        netif_set_link_down(IF->TCPContext);
}

static
VOID
TCPSetInterfaceIPInformation(PIP_INTERFACE IF)
{
    struct netif *Netif = IF->TCPContext;

    netif_set_up(Netif);
    if (!ip4_addr_isany_val(*netif_ip4_addr(Netif)))
        netif_set_default(Netif);
}

VOID
TCPUpdateInterfaceLinkStatus(PIP_INTERFACE IF)
{
    LOCK_TCPIP_CORE();
    TCPSetInterfaceLinkStatus(IF);
    UNLOCK_TCPIP_CORE();
}

err_t
TCPInterfaceInit(struct netif *netif)
{
    PIP_INTERFACE IF = netif->state;

    netif->hwaddr_len = IF->AddressLength;
    RtlCopyMemory(netif->hwaddr, IF->Address, netif->hwaddr_len);

    netif->output = TCPSendDataCallback;
    netif->mtu = IF->MTU;

    if (IF->AddressLength == ETH_HWADDR_LEN)
    {
        netif->output_ip6 = TCPEthIp6Output;
        netif->linkoutput = TCPLinkOutput;
        netif->mld_mac_filter = TCPMldMacFilter;
        netif->flags |= NETIF_FLAG_MLD6;
    }
    else
    {
        netif->output_ip6 = TCPLoopbackOutput6;
    }

    netif->name[0] = 'e';
    netif->name[1] = 'n';

    netif->flags |= NETIF_FLAG_BROADCAST;

    TCPSetInterfaceLinkStatus(IF);

    TCPSetInterfaceIPInformation(IF);

    return 0;
}

VOID
TCPRegisterInterface(PIP_INTERFACE IF)
{
    struct netif *Netif;
    ip4_addr_t ipaddr;
    ip4_addr_t netmask;
    ip4_addr_t gw;

    gw.addr = 0;
    ipaddr.addr = 0;
    netmask.addr = 0;

    LOCK_TCPIP_CORE();
    IF->TCPContext = netif_add(IF->TCPContext,
                               &ipaddr,
                               &netmask,
                               &gw,
                               IF,
                               TCPInterfaceInit,
                               tcpip_input);
    Netif = IF->TCPContext;
    if (!Netif)
    {
        UNLOCK_TCPIP_CORE();
        return;
    }

    if (IF->AddressLength == ETH_HWADDR_LEN)
    {
        ip6_addr_t AllNodes;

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
    LibIP6ForgetNetif(IF->TCPContext);
    LOCK_TCPIP_CORE();
    LibIP6ConfigForgetNetif(IF->TCPContext);
    netif_remove(IF->TCPContext);
    UNLOCK_TCPIP_CORE();
}

VOID
TCPUpdateInterfaceIPInformation(PIP_INTERFACE IF)
{
    LOCK_TCPIP_CORE();
    TCPSetInterfaceIPInformation(IF);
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
    ip4_addr_t ipaddr, netmask, gw;

    ipaddr.addr = Nte->Unicast.Address.IPv4Address;
    netmask.addr = Nte->Netmask.Address.IPv4Address;
    gw.addr = 0;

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
