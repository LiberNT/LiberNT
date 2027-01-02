
#define STANDALONE
#include <apitest.h>

extern void func_AsyncLookups(void);
extern void func_NameLookups(void);
extern void func_AsyncSelectThreads(void);
extern void func_BufferedRecv(void);
extern void func_EventSelectPending(void);
extern void func_SocketHandleInherit(void);
extern void func_OverlappedResultApc(void);
extern void func_PeerEnds(void);
extern void func_RefusedConnectClose(void);
extern void func_RefusedConnectPoll(void);
extern void func_ConnectPeerName(void);
extern void func_ConnectLocalAddress(void);
extern void func_ConnectionErrors(void);
extern void func_BusyLoopback(void);
extern void func_CloseCompletion(void);
extern void func_UdpDisconnect(void);
extern void func_DuplicateSocketInherit(void);
extern void func_GetAddrInfoEx(void);
extern void func_MulticastInterface(void);
extern void func_MulticastLoopback(void);
extern void func_AcceptNullAddress(void);
extern void func_Wsock32Options(void);
extern void func_SocketCreateFails(void);
extern void func_SocketTimeouts(void);
extern void func_AcceptBuffers(void);
extern void func_AcceptInherits(void);
extern void func_AddressStringErrors(void);
extern void func_BadPointers(void);
extern void func_ConnectMessages(void);
extern void func_OverlappedControls(void);
extern void func_OverlappedIoctl(void);
extern void func_SocketOptionValues(void);
extern void func_ProtocolOptions(void);
extern void func_HandleContexts(void);
extern void func_QosByName(void);
extern void func_SocketCalls(void);
extern void func_SocketMessages(void);
extern void func_SocketSelections(void);
extern void func_SocketShutdown(void);
extern void func_SocketStateErrors(void);
extern void func_SocketTransfers(void);
extern void func_BindSharing(void);
extern void func_ReuseDelivery(void);
extern void func_SelectManySockets(void);
extern void func_SelectWritable(void);
extern void func_SendAfterReset(void);
extern void func_SendBuffers(void);
extern void func_addresslistsort(void);
extern void func_afunix(void);
extern void func_bind(void);
extern void func_broadcast(void);
extern void func_close(void);
extern void func_close_inflight(void);
extern void func_connect_already(void);
extern void func_connect_any(void);
extern void func_connect_select(void);
extern void func_dualstack(void);
extern void func_dualstack_mapped(void);
extern void func_getaddrinfo(void);
extern void func_gethostbyaddr(void);
extern void func_gethostname(void);
extern void func_getnameinfo(void);
extern void func_getservbyname(void);
extern void func_getservbyport(void);
extern void func_ioctlsocket(void);
extern void func_LargeSend(void);
extern void func_memory(void);
extern void func_nonblocking(void);
extern void func_nostartup(void);
extern void func_open_osfhandle(void);
extern void func_pollable_event(void);
extern void func_loopback_pingpong(void);
extern void func_InterfaceList(void);
extern void func_LoopbackRange(void);
extern void func_recv(void);
extern void func_send(void);
extern void func_sendto_neighbor(void);
extern void func_mptcp(void);
extern void func_tcp_connected_options(void);
extern void func_tcp_failover(void);
extern void func_tcp_keepalive(void);
extern void func_tcp_nodelay(void);
extern void func_RioQuery(void);
extern void func_TransmitFile(void);
extern void func_TransmitPackets(void);
extern void func_udp_connreset(void);
extern void func_udp_firstsend(void);
extern void func_udp_queue(void);
extern void func_udp_quic(void);
extern void func_WSAAsync(void);
extern void func_WSAAsyncSelectOrder(void);
extern void func_loopback_fast_path(void);
extern void func_WSAIoctl(void);
extern void func_tcp_initial_rto(void);
extern void func_WSARecv(void);
extern void func_WSASendMsg(void);
extern void func_WSASendMsgAutoBind(void);
extern void func_WSABufferArray(void);
extern void func_WSAStartup(void);

const struct test winetest_testlist[] =
{
    { "AsyncLookups", func_AsyncLookups },
    { "NameLookups", func_NameLookups },
    { "AsyncSelectThreads", func_AsyncSelectThreads },
    { "BufferedRecv", func_BufferedRecv },
    { "EventSelectPending", func_EventSelectPending },
    { "SocketHandleInherit", func_SocketHandleInherit },
    { "OverlappedResultApc", func_OverlappedResultApc },
    { "PeerEnds", func_PeerEnds },
    { "RefusedConnectClose", func_RefusedConnectClose },
    { "RefusedConnectPoll", func_RefusedConnectPoll },
    { "ConnectPeerName", func_ConnectPeerName },
    { "ConnectLocalAddress", func_ConnectLocalAddress },
    { "ConnectionErrors", func_ConnectionErrors },
    { "BusyLoopback", func_BusyLoopback },
    { "CloseCompletion", func_CloseCompletion },
    { "UdpDisconnect", func_UdpDisconnect },
    { "DuplicateSocketInherit", func_DuplicateSocketInherit },
    { "GetAddrInfoEx", func_GetAddrInfoEx },
    { "MulticastInterface", func_MulticastInterface },
    { "MulticastLoopback", func_MulticastLoopback },
    { "AcceptNullAddress", func_AcceptNullAddress },
    { "Wsock32Options", func_Wsock32Options },
    { "SocketCreateFails", func_SocketCreateFails },
    { "SocketTimeouts", func_SocketTimeouts },
    { "AcceptBuffers", func_AcceptBuffers },
    { "AcceptInherits", func_AcceptInherits },
    { "AddressStringErrors", func_AddressStringErrors },
    { "BadPointers", func_BadPointers },
    { "ConnectMessages", func_ConnectMessages },
    { "OverlappedControls", func_OverlappedControls },
    { "OverlappedIoctl", func_OverlappedIoctl },
    { "SocketOptionValues", func_SocketOptionValues },
    { "ProtocolOptions", func_ProtocolOptions },
    { "HandleContexts", func_HandleContexts },
    { "QosByName", func_QosByName },
    { "SocketCalls", func_SocketCalls },
    { "SocketMessages", func_SocketMessages },
    { "SocketSelections", func_SocketSelections },
    { "SocketShutdown", func_SocketShutdown },
    { "SocketStateErrors", func_SocketStateErrors },
    { "SocketTransfers", func_SocketTransfers },
    { "BindSharing", func_BindSharing },
    { "ReuseDelivery", func_ReuseDelivery },
    { "SelectManySockets", func_SelectManySockets },
    { "SelectWritable", func_SelectWritable },
    { "SendAfterReset", func_SendAfterReset },
    { "SendBuffers", func_SendBuffers },
    { "addresslistsort", func_addresslistsort },
    { "afunix", func_afunix },
    { "bind", func_bind },
    { "broadcast", func_broadcast },
    { "close", func_close },
    { "close_inflight", func_close_inflight },
    { "connect_already", func_connect_already },
    { "connect_any", func_connect_any },
    { "connect_select", func_connect_select },
    { "dualstack", func_dualstack },
    { "dualstack_mapped", func_dualstack_mapped },
    { "getaddrinfo", func_getaddrinfo },
    { "gethostbyaddr", func_gethostbyaddr },
    { "gethostname", func_gethostname },
    { "getnameinfo", func_getnameinfo },
    { "getservbyname", func_getservbyname },
    { "getservbyport", func_getservbyport },
    { "ioctlsocket", func_ioctlsocket },
    { "LargeSend", func_LargeSend },
    { "memory", func_memory },
    { "nonblocking", func_nonblocking },
    { "nostartup", func_nostartup },
    { "open_osfhandle", func_open_osfhandle },
    { "pollable_event", func_pollable_event },
    { "loopback_pingpong", func_loopback_pingpong },
    { "InterfaceList", func_InterfaceList },
    { "LoopbackRange", func_LoopbackRange },
    { "recv", func_recv },
    { "send", func_send },
    { "sendto_neighbor", func_sendto_neighbor },
    { "mptcp", func_mptcp },
    { "tcp_connected_options", func_tcp_connected_options },
    { "tcp_failover", func_tcp_failover },
    { "tcp_keepalive", func_tcp_keepalive },
    { "tcp_nodelay", func_tcp_nodelay },
    { "udp_connreset", func_udp_connreset },
    { "udp_firstsend", func_udp_firstsend },
    { "udp_queue", func_udp_queue },
    { "udp_quic", func_udp_quic },
    { "WSAAsync", func_WSAAsync },
    { "WSAAsyncSelectOrder", func_WSAAsyncSelectOrder },
    { "loopback_fast_path", func_loopback_fast_path },
    { "WSAIoctl", func_WSAIoctl },
    { "tcp_initial_rto", func_tcp_initial_rto },
    { "WSARecv", func_WSARecv },
    { "RioQuery", func_RioQuery },
    { "TransmitFile", func_TransmitFile },
    { "TransmitPackets", func_TransmitPackets },
    { "WSASendMsg", func_WSASendMsg },
    { "WSASendMsgAutoBind", func_WSASendMsgAutoBind },
    { "WSABufferArray", func_WSABufferArray },
    { "WSAStartup", func_WSAStartup },
    { 0, 0 }
};

