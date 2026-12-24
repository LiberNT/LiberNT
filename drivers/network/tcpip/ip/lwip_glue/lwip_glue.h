#ifndef _LWIP_GLUE_H_
#define _LWIP_GLUE_H_

#include <lwip/tcp.h>
#include <lwip/pbuf.h>
#include <lwip/ip_addr.h>
#include <tcpip.h>

#ifndef LWIP_TAG
    #define LWIP_TAG         'PIwl'
    #define LWIP_MESSAGE_TAG 'sMwl'
    #define LWIP_QUEUE_TAG   'uQwl'
#endif

typedef struct tcp_pcb* PTCP_PCB;

typedef struct _QUEUE_ENTRY
{
    struct pbuf *p;
    ULONG Offset;
    ULONG UrgentOffset;
    BOOLEAN Urgent;
    BOOLEAN Injected;
    LIST_ENTRY ListEntry;
} QUEUE_ENTRY, *PQUEUE_ENTRY;

BOOLEAN LibTCPCoreHeld(void);
PCONNECTION_ENDPOINT TCPReferenceWfpConnection(ULONG64 EndpointId);
VOID LibTCPWfpEstablish(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb, BOOLEAN Outbound);
VOID LibTCPWfpFlushInjections(PCONNECTION_ENDPOINT Connection, NTSTATUS Status);

typedef struct _LIBTCP_STATISTICS
{
    ULONG ActiveOpens;
    ULONG PassiveOpens;
    ULONG AttemptFails;
    ULONG EstablishedResets;
    ULONG CurrentEstablished;
    ULONG InSegments;
    ULONG OutSegments;
    ULONG RetransmittedSegments;
    ULONG InErrors;
    ULONG OutResets;
    ULONG Connections;
} LIBTCP_STATISTICS, *PLIBTCP_STATISTICS;

void        LibTCPGetStatistics(BOOLEAN Ip6, PLIBTCP_STATISTICS Statistics);
VOID        LibTCPPathMtuExceeded(PIP_INTERFACE Interface, ULONG Source, ULONG Destination, USHORT SourcePort,
                                  USHORT DestinationPort, ULONG Sequence, ULONG Mtu);
BOOLEAN     PmtuLower(PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Destination, ULONG Mtu);
ULONG       PmtuQuery(PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Destination, PBOOLEAN Raised);
ULONG       PmtuForDestination(IPv4_RAW_ADDRESS Destination, ULONG Default);
VOID        PathConfirmV4(IPv4_RAW_ADDRESS Destination);
VOID        LibIP6ConfirmPath(const ip6_addr_t *Destination);

struct lib_ip6_query
{
    ULONG TableId;
    PUCHAR Buffer;
    ULONG Length;
    ULONG Count;
    ULONG Needed;
    struct _IP6_STATISTICS *Statistics;
};

struct _IP6_INTERFACE_ROW;
struct _IP6_ADDRESS_SET;
struct _IP6_ROUTE_SET;
struct _IP6_INTERFACE_SET;
struct _IP6_NEIGHBOR_SET;
struct _IP6_BEST_ROUTE;

/* IP functions */
void LibIPInsertPacket(void *ifarg, const void *const data, const u32_t size);
void LibIP6NoteMulticastDestination(struct netif *netif, const ip6_addr_t *Address);
void LibIP6ForgetNetif(struct netif *netif);
void LibIPAddressToLwip(const IP_ADDRESS *Address, ip_addr_t *IpAddr);
void LibIPAddressFromLwip(const ip_addr_t *IpAddr, PIP_ADDRESS Address);
NTSTATUS LibIPInitialize(VOID);
NTSTATUS LibWorkerStatus(VOID);
VOID LibIP6Emit(struct lib_ip6_query *Query, const VOID *Row, ULONG Size);
BOOLEAN LibIP6NetifIsLoopback(struct netif *netif);
VOID LibIP6ConfigInit(VOID);
VOID LibIP6ConfigForgetNetif(struct netif *Netif);
VOID LibIP6QueryConfigRoutes(struct lib_ip6_query *Query, struct netif *Netif);
VOID LibIP6QueryDns(struct lib_ip6_query *Query);
VOID LibIP6DescribeInterface(struct netif *Netif, struct _IP6_INTERFACE_ROW *Row);
VOID LibIP6DescribeAddress(struct netif *Netif, const ip6_addr_t *Address, PULONG PrefixLength,
                           PULONG PrefixOrigin, PULONG SuffixOrigin, PBOOLEAN SkipAsSource);
NTSTATUS LibIP6SetAddress(struct _IP6_ADDRESS_SET *Request);
NTSTATUS LibIP6SetRoute(struct _IP6_ROUTE_SET *Request);
NTSTATUS LibIP6SetInterface(struct _IP6_INTERFACE_SET *Request);
VOID LibIP6CreateLinkLocal(struct netif *Netif);
NTSTATUS LibIP6SetNeighbor(struct _IP6_NEIGHBOR_SET *Request);
NTSTATUS LibIP6GetBestRoute(struct _IP6_BEST_ROUTE *Request);
NTSTATUS LibIP6RoutePktInfo(const ip6_addr_t *Source, ULONG Index, const ip6_addr_t *Destination, struct netif **Netif);
void LibIPShutdown(void);
LONGLONG LibSysNowToSystemTime(u32_t Tick);

#endif
