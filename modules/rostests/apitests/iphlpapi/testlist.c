
#define STANDALONE
#include <apitest.h>

extern void func_AdapterMulticastList(void);
extern void func_AdapterPacketFilter(void);
extern void func_AdapterStart(void);
extern void func_AdapterGateways(void);
extern void func_AdapterGatewaysIpv6(void);
extern void func_ConvertIpv4MaskToLength(void);
extern void func_DeleteIpForwardEntry(void);
extern void func_GetBestRoute(void);
extern void func_GetExtendedTcpTable(void);
extern void func_GetExtendedUdpTable(void);
extern void func_GetIfEntry(void);
extern void func_GetIfStackTable(void);
extern void func_GetInterfaceDnsSettings(void);
extern void func_IfPacketCounters(void);
extern void func_GetInterfaceName(void);
extern void func_GetIpErrorString(void);
extern void func_GetIpForwardTable(void);
extern void func_GetIpNetEntry2(void);
extern void func_GetNetworkParams(void);
extern void func_GetOwnerModuleFromTcpEntry(void);
extern void func_GetOwnerModuleFromUdp6Entry(void);
extern void func_GetOwnerModuleFromUdpEntry(void);
extern void func_GetTcpStatistics(void);
extern void func_GetUdpStatistics(void);
extern void func_IcmpEchoTimeChange(void);
extern void func_IcmpRequestFlags(void);
extern void func_icmp(void);
extern void func_icmp_echo(void);
extern void func_icmp6_echo(void);
extern void func_IcmpReplyData(void);
extern void func_IcmpReplyFlags(void);
extern void func_InitializeIpInterfaceEntry(void);
extern void func_IpRenewAddress(void);
extern void func_IpconfigOutput(void);
extern void func_LoopbackInterface(void);
extern void func_NotifyIpInterfaceChange(void);
extern void func_SendARP(void);
extern void func_StableUnicastTable(void);
extern void func_TcpTableAccepted(void);
extern void func_UnicastIpAddressChange(void);
extern void func_UnicastIpAddressTimeChange(void);

extern void func_PacketFilter(void);
const struct test winetest_testlist[] =
{
    { "AdapterMulticastList",       func_AdapterMulticastList },
    { "AdapterPacketFilter",        func_AdapterPacketFilter },
    { "AdapterStart",               func_AdapterStart },
    { "AdapterGateways",            func_AdapterGateways },
    { "AdapterGatewaysIpv6",        func_AdapterGatewaysIpv6 },
    { "ConvertIpv4MaskToLength",    func_ConvertIpv4MaskToLength },
    { "DeleteIpForwardEntry",       func_DeleteIpForwardEntry },
    { "GetBestRoute",               func_GetBestRoute },
    { "GetExtendedTcpTable",        func_GetExtendedTcpTable },
    { "GetExtendedUdpTable",        func_GetExtendedUdpTable },
    { "GetIfEntry",                 func_GetIfEntry },
    { "GetIfStackTable",            func_GetIfStackTable },
    { "GetInterfaceDnsSettings",    func_GetInterfaceDnsSettings },
    { "IfPacketCounters",           func_IfPacketCounters },
    { "GetInterfaceName",           func_GetInterfaceName },
    { "GetIpErrorString",          func_GetIpErrorString },
    { "GetIpForwardTable",          func_GetIpForwardTable },
    { "GetIpNetEntry2",             func_GetIpNetEntry2 },
    { "GetNetworkParams",           func_GetNetworkParams },
    { "GetOwnerModuleFromTcpEntry", func_GetOwnerModuleFromTcpEntry },
    { "GetOwnerModuleFromUdp6Entry",  func_GetOwnerModuleFromUdp6Entry },
    { "GetOwnerModuleFromUdpEntry", func_GetOwnerModuleFromUdpEntry },
    { "GetTcpStatistics",           func_GetTcpStatistics },
    { "GetUdpStatistics",           func_GetUdpStatistics },
    { "IcmpEchoTimeChange",         func_IcmpEchoTimeChange },
    { "IcmpRequestFlags",           func_IcmpRequestFlags },
    { "icmp",                       func_icmp },
    { "icmp_echo",                  func_icmp_echo },
    { "icmp6_echo",                 func_icmp6_echo },
    { "IcmpReplyData", func_IcmpReplyData },
    { "IcmpReplyFlags",             func_IcmpReplyFlags },
    { "InitializeIpInterfaceEntry", func_InitializeIpInterfaceEntry },
    { "IpRenewAddress",            func_IpRenewAddress },
    { "IpconfigOutput",             func_IpconfigOutput },
    { "LoopbackInterface",          func_LoopbackInterface },
    { "NotifyIpInterfaceChange",    func_NotifyIpInterfaceChange },
    { "SendARP",                    func_SendARP },
    { "StableUnicastTable", func_StableUnicastTable },
    { "TcpTableAccepted",           func_TcpTableAccepted },
    { "UnicastIpAddressChange",     func_UnicastIpAddressChange },
    { "UnicastIpAddressTimeChange", func_UnicastIpAddressTimeChange },

    { "PacketFilter", func_PacketFilter },
    { 0, 0 }
};
