
list(APPEND SOURCE
    AsyncLookups.c
    NameLookups.c
    AsyncSelectThreads.c
    BufferedRecv.c
    EventSelectPending.c
    SocketHandleInherit.c
    OverlappedResultApc.c
    PeerEnds.c
    RefusedConnectClose.c
    RefusedConnectPoll.c
    ConnectPeerName.c
    ConnectLocalAddress.c
    ConnectionErrors.c
    BusyLoopback.c
    CloseCompletion.c
    UdpDisconnect.c
    DuplicateSocketInherit.c
    GetAddrInfoEx.c
    MulticastInterface.c
    MulticastLoopback.c
    AcceptNullAddress.c
    Wsock32Options.c
    SocketCreateFails.c
    SocketTimeouts.c
    AcceptBuffers.c
    AcceptInherits.c
    AddressStringErrors.c
    BadPointers.c
    ConnectMessages.c
    OverlappedControls.c
    OverlappedIoctl.c
    SocketOptionValues.c
    ProtocolOptions.c
    HandleContexts.c
    QosByName.c
    SocketCalls.c
    SocketMessages.c
    SocketSelections.c
    SocketShutdown.c
    SocketStateErrors.c
    SocketTransfers.c
    BindSharing.c
    ReuseDelivery.c
    addresslistsort.c
    afunix.c
    bind.c
    broadcast.c
    close.c
    close_inflight.c
    connect_already.c
    connect_any.c
    connect_select.c
    dualstack.c
    dualstack_mapped.c
    getaddrinfo.c
    gethostbyaddr.c
    gethostname.c
    getnameinfo.c
    getservbyname.c
    getservbyport.c
    helpers.c
    loopback_pingpong.c
    InterfaceList.c
    LoopbackRange.c
    memory.c
    ioctlsocket.c
    LargeSend.c
    nonblocking.c
    nostartup.c
    open_osfhandle.c
    pollable_event.c
    recv.c
    SelectManySockets.c
    SelectWritable.c
    SendAfterReset.c
    SendBuffers.c
    send.c
    sendto_neighbor.c
    mptcp.c
    tcp_connected_options.c
    tcp_failover.c
    tcp_keepalive.c
    tcp_nodelay.c
    RioQuery.c
    TransmitFile.c
    TransmitPackets.c
    udp_connreset.c
    udp_firstsend.c
    udp_queue.c
    udp_quic.c
    WSAAsync.c
    WSAAsyncSelectOrder.c
    WSAIoctl.c
    WSARecv.c
    WSASendMsg.c
    WSASendMsgAutoBind.c
    WSAStartup.c)

list(APPEND PCH_SKIP_SOURCE
    testlist.c)

add_executable(ws2_32_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE})

target_link_libraries(ws2_32_apitest wine ${PSEH_LIB})
set_module_type(ws2_32_apitest win32cui)
add_importlibs(ws2_32_apitest advapi32 iphlpapi user32 ws2_32 msvcrt kernel32 ntdll)
add_pch(ws2_32_apitest ws2_32.h "${PCH_SKIP_SOURCE}")
add_rostests_file(TARGET ws2_32_apitest)

# A program that does not import ws2_32, so that the library can be unloaded
add_executable(ws2_32_unload_apitest LibraryUnload.c unload_testlist.c)
target_link_libraries(ws2_32_unload_apitest wine ${PSEH_LIB})
set_module_type(ws2_32_unload_apitest win32cui)
add_importlibs(ws2_32_unload_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET ws2_32_unload_apitest)
