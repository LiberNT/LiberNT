
list(APPEND SOURCE
    AdapterMulticastList.c
    AdapterPacketFilter.c
    AdapterStart.c
    AdapterGateways.c
    ConvertIpv4MaskToLength.c
    DeleteIpForwardEntry.c
    GetBestRoute.c
    GetExtendedTcpTable.c
    GetExtendedUdpTable.c
    GetIfEntry.c
    GetIfStackTable.c
    GetInterfaceDnsSettings.c
    GetInterfaceName.c
    GetIpErrorString.c
    GetIpForwardTable.c
    GetIpNetEntry2.c
    GetNetworkParams.c
    GetOwnerModuleFromTcpEntry.c
    GetOwnerModuleFromUdp6Entry.c
    GetOwnerModuleFromUdpEntry.c
    GetTcpStatistics.c
    GetUdpStatistics.c
    IcmpEchoTimeChange.c
    IcmpReplyData.c
    IcmpRequestFlags.c
    IfPacketCounters.c
    icmp.c
    icmp_echo.c
    icmp6_echo.c
    IcmpReplyFlags.c
    InitializeIpInterfaceEntry.c
    IpRenewAddress.c
    IpconfigOutput.c
    LoopbackInterface.c
    NotifyIpInterfaceChange.c
    PacketFilter.c
    SendARP.c
    StableUnicastTable.c
    TcpTableAccepted.c
    UnicastIpAddressChange.c
    UnicastIpAddressTimeChange.c
    testlist.c)

add_executable(iphlpapi_apitest ${SOURCE})
target_link_libraries(iphlpapi_apitest wine ${PSEH_LIB})
set_module_type(iphlpapi_apitest win32cui)
add_importlibs(iphlpapi_apitest iphlpapi ws2_32 setupapi advapi32 ole32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET iphlpapi_apitest)
