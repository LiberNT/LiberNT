/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the network classes of the root/StandardCimv2 namespace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <ip2string.h>
#include <setupapi.h>
#include <devguid.h>
#include <cfgmgr32.h>
#include "wmitest.h"

typedef struct _NET_PROPERTY
{
    const WCHAR *Name;
    CIMTYPE Type;
} NET_PROPERTY;

typedef struct _NET_CLASS
{
    const WCHAR *Name;
    const NET_PROPERTY *Properties;
    ULONG Count;
} NET_CLASS;

static const NET_PROPERTY PropertiesNetIPAddress[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"CommunicationStatus", CIM_UINT16 },
    { L"DetailedStatus", CIM_UINT16 },
    { L"HealthState", CIM_UINT16 },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"OperatingStatus", CIM_UINT16 },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PrimaryStatus", CIM_UINT16 },
    { L"Status", CIM_STRING },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"EnabledDefault", CIM_UINT16 },
    { L"EnabledState", CIM_UINT16 },
    { L"OtherEnabledState", CIM_STRING },
    { L"RequestedState", CIM_UINT16 },
    { L"TimeOfLastStateChange", CIM_DATETIME },
    { L"TransitioningToState", CIM_UINT16 },
    { L"CreationClassName", CIM_STRING },
    { L"SystemCreationClassName", CIM_STRING },
    { L"SystemName", CIM_STRING },
    { L"NameFormat", CIM_STRING },
    { L"OtherTypeDescription", CIM_STRING },
    { L"ProtocolIFType", CIM_UINT16 },
    { L"ProtocolType", CIM_UINT16 },
    { L"Address", CIM_STRING },
    { L"AddressOrigin", CIM_UINT16 },
    { L"AddressType", CIM_UINT16 },
    { L"IPv4Address", CIM_STRING },
    { L"IPv6Address", CIM_STRING },
    { L"IPVersionSupport", CIM_UINT16 },
    { L"PrefixLength", CIM_UINT8 },
    { L"SubnetMask", CIM_STRING },
    { L"AddressFamily", CIM_UINT16 },
    { L"AddressState", CIM_UINT16 },
    { L"InterfaceAlias", CIM_STRING },
    { L"InterfaceIndex", CIM_UINT32 },
    { L"IPAddress", CIM_STRING },
    { L"PreferredLifetime", CIM_DATETIME },
    { L"PrefixOrigin", CIM_UINT16 },
    { L"SkipAsSource", CIM_BOOLEAN },
    { L"Store", CIM_UINT8 },
    { L"SuffixOrigin", CIM_UINT16 },
    { L"Type", CIM_UINT8 },
    { L"ValidLifetime", CIM_DATETIME }
};

static const NET_PROPERTY PropertiesNetIPInterface[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"CommunicationStatus", CIM_UINT16 },
    { L"DetailedStatus", CIM_UINT16 },
    { L"HealthState", CIM_UINT16 },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"OperatingStatus", CIM_UINT16 },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PrimaryStatus", CIM_UINT16 },
    { L"Status", CIM_STRING },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"EnabledDefault", CIM_UINT16 },
    { L"EnabledState", CIM_UINT16 },
    { L"OtherEnabledState", CIM_STRING },
    { L"RequestedState", CIM_UINT16 },
    { L"TimeOfLastStateChange", CIM_DATETIME },
    { L"TransitioningToState", CIM_UINT16 },
    { L"CreationClassName", CIM_STRING },
    { L"SystemCreationClassName", CIM_STRING },
    { L"SystemName", CIM_STRING },
    { L"NameFormat", CIM_STRING },
    { L"OtherTypeDescription", CIM_STRING },
    { L"ProtocolIFType", CIM_UINT16 },
    { L"ProtocolType", CIM_UINT16 },
    { L"AliasAddresses", CIM_STRING|CIM_FLAG_ARRAY },
    { L"GroupAddresses", CIM_STRING|CIM_FLAG_ARRAY },
    { L"LANID", CIM_STRING },
    { L"LANType", CIM_UINT16 },
    { L"MACAddress", CIM_STRING },
    { L"MaxDataSize", CIM_UINT32 },
    { L"OtherLANType", CIM_STRING },
    { L"AddressFamily", CIM_UINT16 },
    { L"AdvertiseDefaultRoute", CIM_UINT8 },
    { L"AdvertisedRouterLifetime", CIM_DATETIME },
    { L"Advertising", CIM_UINT8 },
    { L"AutomaticMetric", CIM_UINT8 },
    { L"BaseReachableTime", CIM_UINT32 },
    { L"ClampMss", CIM_UINT8 },
    { L"CompartmentId", CIM_UINT32 },
    { L"ConnectionState", CIM_UINT8 },
    { L"CurrentHopLimit", CIM_UINT32 },
    { L"DadRetransmitTime", CIM_UINT32 },
    { L"DadTransmits", CIM_UINT32 },
    { L"Dhcp", CIM_UINT8 },
    { L"DirectedMacWolPattern", CIM_UINT8 },
    { L"EcnMarking", CIM_UINT8 },
    { L"ForceArpNdWolPattern", CIM_UINT8 },
    { L"Forwarding", CIM_UINT8 },
    { L"IgnoreDefaultRoutes", CIM_UINT8 },
    { L"InterfaceAlias", CIM_STRING },
    { L"InterfaceIndex", CIM_UINT32 },
    { L"InterfaceMetric", CIM_UINT32 },
    { L"IsolationId", CIM_UINT32 },
    { L"LowestIfNetLuid", CIM_UINT64 },
    { L"ManagedAddressConfiguration", CIM_UINT8 },
    { L"NeighborDiscoverySupported", CIM_UINT8 },
    { L"NeighborUnreachabilityDetection", CIM_UINT8 },
    { L"NlMtu", CIM_UINT32 },
    { L"OtherStatefulConfiguration", CIM_UINT8 },
    { L"ReachableTime", CIM_UINT32 },
    { L"RetransmitTime", CIM_UINT32 },
    { L"RouterDiscovery", CIM_UINT8 },
    { L"Store", CIM_UINT8 },
    { L"WeakHostReceive", CIM_UINT8 },
    { L"WeakHostSend", CIM_UINT8 }
};

static const NET_PROPERTY PropertiesNetRoute[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"AdminDistance", CIM_UINT16 },
    { L"DestinationAddress", CIM_STRING },
    { L"IsStatic", CIM_BOOLEAN },
    { L"RouteMetric", CIM_UINT16 },
    { L"TypeOfRoute", CIM_UINT16 },
    { L"AddressFamily", CIM_UINT16 },
    { L"CompartmentId", CIM_UINT32 },
    { L"DestinationPrefix", CIM_STRING },
    { L"InterfaceAlias", CIM_STRING },
    { L"InterfaceIndex", CIM_UINT32 },
    { L"InterfaceMetric", CIM_UINT32 },
    { L"NextHop", CIM_STRING },
    { L"PreferredLifetime", CIM_DATETIME },
    { L"Protocol", CIM_UINT16 },
    { L"Publish", CIM_UINT8 },
    { L"State", CIM_UINT8 },
    { L"Store", CIM_UINT8 },
    { L"ValidLifetime", CIM_DATETIME }
};

static const NET_PROPERTY PropertiesNetTCPConnection[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"CommunicationStatus", CIM_UINT16 },
    { L"DetailedStatus", CIM_UINT16 },
    { L"HealthState", CIM_UINT16 },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"OperatingStatus", CIM_UINT16 },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PrimaryStatus", CIM_UINT16 },
    { L"Status", CIM_STRING },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"EnabledDefault", CIM_UINT16 },
    { L"EnabledState", CIM_UINT16 },
    { L"OtherEnabledState", CIM_STRING },
    { L"RequestedState", CIM_UINT16 },
    { L"TimeOfLastStateChange", CIM_DATETIME },
    { L"TransitioningToState", CIM_UINT16 },
    { L"AggregationBehavior", CIM_UINT16 },
    { L"Directionality", CIM_UINT16 },
    { L"CreationTime", CIM_DATETIME },
    { L"LocalAddress", CIM_STRING },
    { L"LocalPort", CIM_UINT16 },
    { L"OwningProcess", CIM_UINT32 },
    { L"AppliedSetting", CIM_UINT8 },
    { L"OffloadState", CIM_UINT8 },
    { L"RemoteAddress", CIM_STRING },
    { L"RemotePort", CIM_UINT16 },
    { L"State", CIM_UINT8 }
};

static const NET_PROPERTY PropertiesNetUDPEndpoint[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"CommunicationStatus", CIM_UINT16 },
    { L"DetailedStatus", CIM_UINT16 },
    { L"HealthState", CIM_UINT16 },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"OperatingStatus", CIM_UINT16 },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PrimaryStatus", CIM_UINT16 },
    { L"Status", CIM_STRING },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"EnabledDefault", CIM_UINT16 },
    { L"EnabledState", CIM_UINT16 },
    { L"OtherEnabledState", CIM_STRING },
    { L"RequestedState", CIM_UINT16 },
    { L"TimeOfLastStateChange", CIM_DATETIME },
    { L"TransitioningToState", CIM_UINT16 },
    { L"AggregationBehavior", CIM_UINT16 },
    { L"Directionality", CIM_UINT16 },
    { L"CreationTime", CIM_DATETIME },
    { L"LocalAddress", CIM_STRING },
    { L"LocalPort", CIM_UINT16 },
    { L"OwningProcess", CIM_UINT32 }
};

static const NET_PROPERTY PropertiesNetNeighbor[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"CommunicationStatus", CIM_UINT16 },
    { L"DetailedStatus", CIM_UINT16 },
    { L"HealthState", CIM_UINT16 },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"OperatingStatus", CIM_UINT16 },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PrimaryStatus", CIM_UINT16 },
    { L"Status", CIM_STRING },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"EnabledDefault", CIM_UINT16 },
    { L"EnabledState", CIM_UINT16 },
    { L"OtherEnabledState", CIM_STRING },
    { L"RequestedState", CIM_UINT16 },
    { L"TimeOfLastStateChange", CIM_DATETIME },
    { L"TransitioningToState", CIM_UINT16 },
    { L"CreationClassName", CIM_STRING },
    { L"SystemCreationClassName", CIM_STRING },
    { L"SystemName", CIM_STRING },
    { L"AccessContext", CIM_UINT16 },
    { L"AccessInfo", CIM_STRING },
    { L"InfoFormat", CIM_UINT16 },
    { L"OtherAccessContext", CIM_STRING },
    { L"OtherInfoFormatDescription", CIM_STRING },
    { L"AddressFamily", CIM_UINT16 },
    { L"InterfaceAlias", CIM_STRING },
    { L"InterfaceIndex", CIM_UINT32 },
    { L"IPAddress", CIM_STRING },
    { L"LinkLayerAddress", CIM_STRING },
    { L"State", CIM_UINT8 },
    { L"Store", CIM_UINT8 }
};

static const NET_PROPERTY PropertiesDNSClientServerAddress[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"CommunicationStatus", CIM_UINT16 },
    { L"DetailedStatus", CIM_UINT16 },
    { L"HealthState", CIM_UINT16 },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"OperatingStatus", CIM_UINT16 },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PrimaryStatus", CIM_UINT16 },
    { L"Status", CIM_STRING },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"EnabledDefault", CIM_UINT16 },
    { L"EnabledState", CIM_UINT16 },
    { L"OtherEnabledState", CIM_STRING },
    { L"RequestedState", CIM_UINT16 },
    { L"TimeOfLastStateChange", CIM_DATETIME },
    { L"TransitioningToState", CIM_UINT16 },
    { L"CreationClassName", CIM_STRING },
    { L"SystemCreationClassName", CIM_STRING },
    { L"SystemName", CIM_STRING },
    { L"AccessContext", CIM_UINT16 },
    { L"AccessInfo", CIM_STRING },
    { L"InfoFormat", CIM_UINT16 },
    { L"OtherAccessContext", CIM_STRING },
    { L"OtherInfoFormatDescription", CIM_STRING },
    { L"AddressFamily", CIM_UINT16 },
    { L"InterfaceAlias", CIM_STRING },
    { L"InterfaceIndex", CIM_UINT32 },
    { L"ServerAddresses", CIM_STRING|CIM_FLAG_ARRAY }
};

static const NET_PROPERTY PropertiesNetAdapter[] =
{
    { L"Caption", CIM_STRING },
    { L"Description", CIM_STRING },
    { L"ElementName", CIM_STRING },
    { L"InstanceID", CIM_STRING },
    { L"CommunicationStatus", CIM_UINT16 },
    { L"DetailedStatus", CIM_UINT16 },
    { L"HealthState", CIM_UINT16 },
    { L"InstallDate", CIM_DATETIME },
    { L"Name", CIM_STRING },
    { L"OperatingStatus", CIM_UINT16 },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PrimaryStatus", CIM_UINT16 },
    { L"Status", CIM_STRING },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"EnabledDefault", CIM_UINT16 },
    { L"EnabledState", CIM_UINT16 },
    { L"OtherEnabledState", CIM_STRING },
    { L"RequestedState", CIM_UINT16 },
    { L"TimeOfLastStateChange", CIM_DATETIME },
    { L"TransitioningToState", CIM_UINT16 },
    { L"AdditionalAvailability", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"Availability", CIM_UINT16 },
    { L"CreationClassName", CIM_STRING },
    { L"DeviceID", CIM_STRING },
    { L"ErrorCleared", CIM_BOOLEAN },
    { L"ErrorDescription", CIM_STRING },
    { L"IdentifyingDescriptions", CIM_STRING|CIM_FLAG_ARRAY },
    { L"LastErrorCode", CIM_UINT32 },
    { L"MaxQuiesceTime", CIM_UINT64 },
    { L"OtherIdentifyingInfo", CIM_STRING|CIM_FLAG_ARRAY },
    { L"PowerManagementCapabilities", CIM_UINT16|CIM_FLAG_ARRAY },
    { L"PowerManagementSupported", CIM_BOOLEAN },
    { L"PowerOnHours", CIM_UINT64 },
    { L"StatusInfo", CIM_UINT16 },
    { L"SystemCreationClassName", CIM_STRING },
    { L"SystemName", CIM_STRING },
    { L"TotalPowerOnHours", CIM_UINT64 },
    { L"MaxSpeed", CIM_UINT64 },
    { L"OtherPortType", CIM_STRING },
    { L"PortType", CIM_UINT16 },
    { L"RequestedSpeed", CIM_UINT64 },
    { L"Speed", CIM_UINT64 },
    { L"UsageRestriction", CIM_UINT16 },
    { L"ActiveMaximumTransmissionUnit", CIM_UINT64 },
    { L"AutoSense", CIM_BOOLEAN },
    { L"FullDuplex", CIM_BOOLEAN },
    { L"LinkTechnology", CIM_UINT16 },
    { L"NetworkAddresses", CIM_STRING|CIM_FLAG_ARRAY },
    { L"OtherLinkTechnology", CIM_STRING },
    { L"OtherNetworkPortType", CIM_STRING },
    { L"PermanentAddress", CIM_STRING },
    { L"PortNumber", CIM_UINT16 },
    { L"SupportedMaximumTransmissionUnit", CIM_UINT64 },
    { L"AdminLocked", CIM_BOOLEAN },
    { L"ComponentID", CIM_STRING },
    { L"ConnectorPresent", CIM_BOOLEAN },
    { L"DeviceName", CIM_STRING },
    { L"DeviceWakeUpEnable", CIM_BOOLEAN },
    { L"DriverDate", CIM_STRING },
    { L"DriverDateData", CIM_UINT64 },
    { L"DriverDescription", CIM_STRING },
    { L"DriverMajorNdisVersion", CIM_UINT8 },
    { L"DriverMinorNdisVersion", CIM_UINT8 },
    { L"DriverName", CIM_STRING },
    { L"DriverProvider", CIM_STRING },
    { L"DriverVersionString", CIM_STRING },
    { L"EndPointInterface", CIM_BOOLEAN },
    { L"HardwareInterface", CIM_BOOLEAN },
    { L"Hidden", CIM_BOOLEAN },
    { L"HigherLayerInterfaceIndices", CIM_UINT32|CIM_FLAG_ARRAY },
    { L"IMFilter", CIM_BOOLEAN },
    { L"InterfaceAdminStatus", CIM_UINT32 },
    { L"InterfaceDescription", CIM_STRING },
    { L"InterfaceGuid", CIM_STRING },
    { L"InterfaceIndex", CIM_UINT32 },
    { L"InterfaceName", CIM_STRING },
    { L"InterfaceOperationalStatus", CIM_UINT32 },
    { L"InterfaceType", CIM_UINT32 },
    { L"iSCSIInterface", CIM_BOOLEAN },
    { L"LowerLayerInterfaceIndices", CIM_UINT32|CIM_FLAG_ARRAY },
    { L"MajorDriverVersion", CIM_UINT16 },
    { L"MediaConnectState", CIM_UINT32 },
    { L"MediaDuplexState", CIM_UINT32 },
    { L"MinorDriverVersion", CIM_UINT16 },
    { L"MtuSize", CIM_UINT32 },
    { L"NdisMedium", CIM_UINT32 },
    { L"NdisPhysicalMedium", CIM_UINT32 },
    { L"NetLuid", CIM_UINT64 },
    { L"NetLuidIndex", CIM_UINT32 },
    { L"NotUserRemovable", CIM_BOOLEAN },
    { L"OperationalStatusDownDefaultPortNotAuthenticated", CIM_BOOLEAN },
    { L"OperationalStatusDownInterfacePaused", CIM_BOOLEAN },
    { L"OperationalStatusDownLowPowerState", CIM_BOOLEAN },
    { L"OperationalStatusDownMediaDisconnected", CIM_BOOLEAN },
    { L"PnPDeviceID", CIM_STRING },
    { L"PromiscuousMode", CIM_BOOLEAN },
    { L"ReceiveLinkSpeed", CIM_UINT64 },
    { L"State", CIM_UINT32 },
    { L"TransmitLinkSpeed", CIM_UINT64 },
    { L"Virtual", CIM_BOOLEAN },
    { L"VlanID", CIM_UINT16 },
    { L"WdmInterface", CIM_BOOLEAN }
};

static const NET_CLASS Classes[] =
{
    { L"MSFT_NetIPAddress", PropertiesNetIPAddress, ARRAYSIZE(PropertiesNetIPAddress) },
    { L"MSFT_NetIPInterface", PropertiesNetIPInterface, ARRAYSIZE(PropertiesNetIPInterface) },
    { L"MSFT_NetRoute", PropertiesNetRoute, ARRAYSIZE(PropertiesNetRoute) },
    { L"MSFT_NetTCPConnection", PropertiesNetTCPConnection, ARRAYSIZE(PropertiesNetTCPConnection) },
    { L"MSFT_NetUDPEndpoint", PropertiesNetUDPEndpoint, ARRAYSIZE(PropertiesNetUDPEndpoint) },
    { L"MSFT_NetNeighbor", PropertiesNetNeighbor, ARRAYSIZE(PropertiesNetNeighbor) },
    { L"MSFT_DNSClientServerAddress", PropertiesDNSClientServerAddress, ARRAYSIZE(PropertiesDNSClientServerAddress) },
    { L"MSFT_NetAdapter", PropertiesNetAdapter, ARRAYSIZE(PropertiesNetAdapter) }
};

static IWbemServices *Services;

static
VOID
EncodeKey(const WCHAR *Text, WCHAR *Key, SIZE_T Count)
{
    SIZE_T Index;

    for (Index = 0; Text[Index] && Index + 1 < Count; Index++)
        Key[Index] = Text[Index] + 10;
    Key[Index] = 0;
}

static
VOID
AddressText(const SOCKADDR_INET *Address, BOOL Scope, WCHAR *Text, ULONG Count)
{
    ULONG Length = Count;

    Text[0] = 0;
    if (Address->si_family == AF_INET)
        RtlIpv4AddressToStringExW(&Address->Ipv4.sin_addr, 0, Text, &Length);
    else
        RtlIpv6AddressToStringExW(&Address->Ipv6.sin6_addr, Scope ? Address->Ipv6.sin6_scope_id : 0, 0, Text, &Length);
}

static
ULONG
Family(ADDRESS_FAMILY Value)
{
    return Value == AF_INET6 ? 23 : 2;
}

static
IWbemClassObject **
Instances(const WCHAR *Query, ULONG *Count)
{
    IWbemClassObject **Objects = NULL, *Object;
    IEnumWbemClassObject *Enum = NULL;
    BSTR Language = SysAllocString(L"WQL"), Text = SysAllocString(Query);
    ULONG Returned;
    HRESULT hr;

    *Count = 0;
    hr = IWbemServices_ExecQuery(Services, Language, Text, WBEM_FLAG_FORWARD_ONLY, NULL, &Enum);
    ok(hr == S_OK, "%ls: 0x%08lx\n", Query, hr);
    SysFreeString(Language);
    SysFreeString(Text);
    if (FAILED(hr))
        return NULL;
    while (IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Returned) == S_OK && Returned)
    {
        IWbemClassObject **Grown = realloc(Objects, (*Count + 1) * sizeof(*Objects));

        if (!Grown)
        {
            IWbemClassObject_Release(Object);
            break;
        }
        Objects = Grown;
        Objects[*Count] = Object;
        (*Count)++;
    }
    IEnumWbemClassObject_Release(Enum);
    return Objects;
}

static
VOID
FreeInstances(IWbemClassObject **Objects, ULONG Count)
{
    while (Count)
    {
        Count--;
        IWbemClassObject_Release(Objects[Count]);
    }
    free(Objects);
}

static
IWbemClassObject *
FindObject(IWbemClassObject **Objects, ULONG Count, const WCHAR *Name, const WCHAR *Value)
{
    WCHAR Text[256];
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (WmiGetString(Objects[Index], Name, Text, ARRAYSIZE(Text)) && !wcscmp(Text, Value))
            return Objects[Index];
    }
    return NULL;
}

static
VOID
CheckNumber(IWbemClassObject *Object, const WCHAR *Context, const WCHAR *Name, LONGLONG Expected)
{
    VARIANT Value;
    LONGLONG Actual = -1;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, NULL, NULL);
    ok(hr == S_OK, "%ls.%ls: 0x%08lx\n", Context, Name, hr);
    if (FAILED(hr))
        return;
    switch (V_VT(&Value))
    {
        case VT_UI1:
            Actual = V_UI1(&Value);
            break;
        case VT_I2:
            Actual = (USHORT)V_I2(&Value);
            break;
        case VT_I4:
            Actual = (ULONG)V_I4(&Value);
            break;
        case VT_BOOL:
            Actual = V_BOOL(&Value) ? 1 : 0;
            break;
        case VT_BSTR:
            Actual = _wcstoui64(V_BSTR(&Value), NULL, 10);
            break;
        default:
            ok(0, "%ls.%ls: type %u\n", Context, Name, V_VT(&Value));
            break;
    }
    ok(Actual == Expected, "%ls.%ls: %I64d, expected %I64d\n", Context, Name, Actual, Expected);
    VariantClear(&Value);
}

static
VOID
CheckText(IWbemClassObject *Object, const WCHAR *Context, const WCHAR *Name, const WCHAR *Expected)
{
    WCHAR Text[256] = L"(none)";

    ok(WmiGetString(Object, Name, Text, ARRAYSIZE(Text)), "%ls.%ls: no text\n", Context, Name);
    ok(!wcscmp(Text, Expected), "%ls.%ls: '%ls', expected '%ls'\n", Context, Name, Text, Expected);
}

static
VOID
CheckInterval(IWbemClassObject *Object, const WCHAR *Context, const WCHAR *Name, ULONG Seconds)
{
    WCHAR Text[64] = L"", Expected[32];

    ok(WmiGetString(Object, Name, Text, ARRAYSIZE(Text)), "%ls.%ls: no text\n", Context, Name);
    ok(wcslen(Text) == 25, "%ls.%ls: '%ls'\n", Context, Name, Text);
    ok(!wcscmp(Text + 14, L".000000:000"), "%ls.%ls: '%ls'\n", Context, Name, Text);
    if (Seconds != INFINITE)
        return;
    wcscpy(Expected, L"99999999235959.000000:000");
    ok(!wcscmp(Text, Expected), "%ls.%ls: '%ls'\n", Context, Name, Text);
}

static
VOID
TestShape(VOID)
{
    ULONG Class, Index;

    for (Class = 0; Class < ARRAYSIZE(Classes); Class++)
    {
        IWbemClassObject *Object = NULL;
        SAFEARRAY *Names = NULL;
        LONG Lower = 0, Upper = -1;
        HRESULT hr;

        hr = WmiGetObject(Services, Classes[Class].Name, &Object);
        ok(hr == S_OK, "%ls: 0x%08lx\n", Classes[Class].Name, hr);
        if (FAILED(hr))
            continue;
        for (Index = 0; Index < Classes[Class].Count; Index++)
        {
            const NET_PROPERTY *Property = &Classes[Class].Properties[Index];
            CIMTYPE Type = 0;

            hr = IWbemClassObject_Get(Object, Property->Name, 0, NULL, &Type, NULL);
            ok(hr == S_OK, "%ls.%ls: 0x%08lx\n", Classes[Class].Name, Property->Name, hr);
            ok(Type == Property->Type, "%ls.%ls: type 0x%lx, expected 0x%lx\n", Classes[Class].Name, Property->Name,
               Type, Property->Type);
        }
        hr = IWbemClassObject_GetNames(Object, NULL, WBEM_FLAG_NONSYSTEM_ONLY, NULL, &Names);
        ok(hr == S_OK, "%ls: names 0x%08lx\n", Classes[Class].Name, hr);
        if (SUCCEEDED(hr))
        {
            SafeArrayGetLBound(Names, 1, &Lower);
            SafeArrayGetUBound(Names, 1, &Upper);
            ok(Upper - Lower + 1 == (LONG)Classes[Class].Count, "%ls: %ld properties, expected %lu\n",
               Classes[Class].Name, Upper - Lower + 1, Classes[Class].Count);
            SafeArrayDestroy(Names);
        }
        IWbemClassObject_Release(Object);
    }
}

static
VOID
TestAddresses(VOID)
{
    MIB_UNICASTIPADDRESS_TABLE *Table = NULL;
    IWbemClassObject **Objects, *Object;
    WCHAR Text[INET6_ADDRSTRLEN + 16], Key[INET6_ADDRSTRLEN + 48], Encoded[INET6_ADDRSTRLEN + 48];
    ULONG Count, Index;

    ok_long(GetUnicastIpAddressTable(AF_UNSPEC, &Table), NO_ERROR);
    Objects = Instances(L"SELECT * FROM MSFT_NetIPAddress", &Count);
    if (!Table || !Objects)
    {
        FreeInstances(Objects, Count);
        if (Table)
            FreeMibTable(Table);
        return;
    }
    ok(Count == Table->NumEntries, "%lu addresses, expected %lu\n", Count, Table->NumEntries);
    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        const MIB_UNICASTIPADDRESS_ROW *Row = &Table->Table[Index];

        AddressText(&Row->Address, TRUE, Text, ARRAYSIZE(Text));
        Object = FindObject(Objects, Count, L"IPAddress", Text);
        ok(Object != NULL, "%ls: missing\n", Text);
        if (!Object)
            continue;
        swprintf(Key, ARRAYSIZE(Key), L"%s++%lu++1++1", Text, Row->InterfaceIndex);
        EncodeKey(Key, Encoded, ARRAYSIZE(Encoded));
        CheckText(Object, Text, L"Name", Encoded);
        CheckText(Object, Text, Row->Address.si_family == AF_INET ? L"IPv4Address" : L"IPv6Address", Text);
        WmiCheckEmpty(Object, Row->Address.si_family == AF_INET ? L"IPv6Address" : L"IPv4Address", CIM_STRING);
        CheckText(Object, Text, L"CreationClassName", L"");
        CheckText(Object, Text, L"SystemName", L"");
        CheckNumber(Object, Text, L"InterfaceIndex", Row->InterfaceIndex);
        CheckNumber(Object, Text, L"AddressFamily", Family(Row->Address.si_family));
        CheckNumber(Object, Text, L"PrefixLength", Row->OnLinkPrefixLength);
        CheckNumber(Object, Text, L"PrefixOrigin", Row->PrefixOrigin);
        CheckNumber(Object, Text, L"SuffixOrigin", Row->SuffixOrigin);
        CheckNumber(Object, Text, L"AddressState", Row->DadState);
        CheckNumber(Object, Text, L"SkipAsSource", Row->SkipAsSource ? 1 : 0);
        CheckNumber(Object, Text, L"Type", 1);
        CheckNumber(Object, Text, L"Store", 1);
        CheckNumber(Object, Text, L"ProtocolIFType", 4096);
        CheckNumber(Object, Text, L"AddressOrigin", 0);
        CheckNumber(Object, Text, L"EnabledDefault", 2);
        CheckNumber(Object, Text, L"RequestedState", 12);
        CheckNumber(Object, Text, L"TransitioningToState", 12);
        CheckInterval(Object, Text, L"ValidLifetime", Row->ValidLifetime);
        CheckInterval(Object, Text, L"PreferredLifetime", Row->PreferredLifetime);
        WmiCheckEmpty(Object, L"Caption", CIM_STRING);
        WmiCheckEmpty(Object, L"EnabledState", CIM_UINT16);
    }
    FreeInstances(Objects, Count);
    FreeMibTable(Table);
    Objects = Instances(L"SELECT * FROM MSFT_NetIPAddress WHERE IPAddress = '127.0.0.1'", &Count);
    ok(Count == 1, "%lu loopback addresses\n", Count);
    if (Count)
    {
        CheckNumber(Objects[0], L"127.0.0.1", L"PrefixLength", 8);
        CheckInterval(Objects[0], L"127.0.0.1", L"ValidLifetime", INFINITE);
    }
    FreeInstances(Objects, Count);
}

static
IP_ADAPTER_ADDRESSES *
Adapters(VOID)
{
    IP_ADAPTER_ADDRESSES *List = NULL;
    ULONG Size = 0x4000, Status;

    for (;;)
    {
        List = malloc(Size);
        if (!List)
            return NULL;
        Status = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_ALL_INTERFACES, NULL, List, &Size);
        if (Status == ERROR_SUCCESS)
            return List;
        free(List);
        if (Status != ERROR_BUFFER_OVERFLOW)
            return NULL;
    }
}

static
VOID
TestInterfaces(VOID)
{
    IP_ADAPTER_ADDRESSES *List = Adapters(), *Adapter;
    MIB_IPINTERFACE_TABLE *Table = NULL;
    IWbemClassObject **Objects, *Object;
    WCHAR Key[48], Encoded[48];
    ULONG Count, Index;

    ok_long(GetIpInterfaceTable(AF_UNSPEC, &Table), NO_ERROR);
    Objects = Instances(L"SELECT * FROM MSFT_NetIPInterface", &Count);
    if (!Table || !Objects)
    {
        FreeInstances(Objects, Count);
        if (Table)
            FreeMibTable(Table);
        free(List);
        return;
    }
    ok(Count == Table->NumEntries, "%lu interfaces, expected %lu\n", Count, Table->NumEntries);
    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        const MIB_IPINTERFACE_ROW *Row = &Table->Table[Index];

        swprintf(Key, ARRAYSIZE(Key), L"%lu++%lu++1", Row->InterfaceIndex, Family(Row->Family));
        EncodeKey(Key, Encoded, ARRAYSIZE(Encoded));
        Object = FindObject(Objects, Count, L"Name", Encoded);
        ok(Object != NULL, "%ls: missing\n", Key);
        if (!Object)
            continue;
        CheckNumber(Object, Key, L"InterfaceIndex", Row->InterfaceIndex);
        CheckNumber(Object, Key, L"AddressFamily", Family(Row->Family));
        CheckNumber(Object, Key, L"InterfaceMetric", Row->Metric);
        CheckNumber(Object, Key, L"NlMtu", Row->NlMtu);
        CheckNumber(Object, Key, L"Forwarding", Row->ForwardingEnabled ? 1 : 0);
        CheckNumber(Object, Key, L"Advertising", Row->AdvertisingEnabled ? 1 : 0);
        CheckNumber(Object, Key, L"AutomaticMetric", Row->UseAutomaticMetric ? 1 : 0);
        CheckNumber(Object, Key, L"ConnectionState", Row->Connected ? 1 : 0);
        CheckNumber(Object, Key, L"DadTransmits", Row->DadTransmits);
        CheckNumber(Object, Key, L"BaseReachableTime", Row->BaseReachableTime);
        CheckNumber(Object, Key, L"RetransmitTime", Row->RetransmitTime);
        CheckNumber(Object, Key, L"RouterDiscovery", Row->RouterDiscoveryBehavior);
        CheckNumber(Object, Key, L"WeakHostSend", Row->WeakHostSend ? 1 : 0);
        CheckNumber(Object, Key, L"WeakHostReceive", Row->WeakHostReceive ? 1 : 0);
        CheckNumber(Object, Key, L"NeighborDiscoverySupported", Row->SupportsNeighborDiscovery ? 1 : 0);
        CheckNumber(Object, Key, L"ManagedAddressConfiguration", Row->ManagedAddressConfigurationSupported ? 1 : 0);
        CheckNumber(Object, Key, L"OtherStatefulConfiguration", Row->OtherStatefulConfigurationSupported ? 1 : 0);
        CheckNumber(Object, Key, L"IgnoreDefaultRoutes", Row->DisableDefaultRoutes ? 1 : 0);
        CheckNumber(Object, Key, L"Store", 1);
        CheckNumber(Object, Key, L"CompartmentId", 1);
        for (Adapter = List; Adapter && Adapter->IfIndex != Row->InterfaceIndex; Adapter = Adapter->Next);
        ok(Adapter != NULL, "%ls: no adapter\n", Key);
        if (Adapter)
            CheckNumber(Object, Key, L"Dhcp", (Adapter->Flags & IP_ADAPTER_DHCP_ENABLED) ? 1 : 0);
    }
    FreeInstances(Objects, Count);
    FreeMibTable(Table);
    free(List);
}

static
VOID
TestRoutes(VOID)
{
    MIB_IPFORWARD_TABLE2 *Table = NULL;
    IWbemClassObject **Objects, *Object;
    WCHAR Prefix[INET6_ADDRSTRLEN + 8], Hop[INET6_ADDRSTRLEN + 16], Key[2 * INET6_ADDRSTRLEN + 48];
    WCHAR Encoded[2 * INET6_ADDRSTRLEN + 48];
    ULONG Count, Index;

    ok_long(GetIpForwardTable2(AF_UNSPEC, &Table), NO_ERROR);
    Objects = Instances(L"SELECT * FROM MSFT_NetRoute", &Count);
    if (!Table || !Objects)
    {
        FreeInstances(Objects, Count);
        if (Table)
            FreeMibTable(Table);
        return;
    }
    ok(Count == Table->NumEntries, "%lu routes, expected %lu\n", Count, Table->NumEntries);
    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        const MIB_IPFORWARD_ROW2 *Row = &Table->Table[Index];
        SIZE_T Length;

        AddressText(&Row->DestinationPrefix.Prefix, FALSE, Prefix, ARRAYSIZE(Prefix));
        Length = wcslen(Prefix);
        swprintf(Prefix + Length, ARRAYSIZE(Prefix) - Length, L"/%u", Row->DestinationPrefix.PrefixLength);
        AddressText(&Row->NextHop, FALSE, Hop, ARRAYSIZE(Hop));
        swprintf(Key, ARRAYSIZE(Key), L"%s++%lu++%s++1", Prefix, Row->InterfaceIndex, Hop);
        EncodeKey(Key, Encoded, ARRAYSIZE(Encoded));
        Object = FindObject(Objects, Count, L"InstanceID", Encoded);
        ok(Object != NULL, "%ls: missing\n", Key);
        if (!Object)
            continue;
        CheckText(Object, Key, L"DestinationPrefix", Prefix);
        CheckText(Object, Key, L"NextHop", Hop);
        CheckNumber(Object, Key, L"InterfaceIndex", Row->InterfaceIndex);
        CheckNumber(Object, Key, L"AddressFamily", Family(Row->DestinationPrefix.Prefix.si_family));
        CheckNumber(Object, Key, L"RouteMetric", Row->Metric);
        CheckNumber(Object, Key, L"Protocol", Row->Protocol);
        CheckNumber(Object, Key, L"Publish", Row->Publish ? 1 : 0);
        CheckNumber(Object, Key, L"TypeOfRoute", 3);
        CheckNumber(Object, Key, L"State", 0);
        CheckNumber(Object, Key, L"Store", 1);
        CheckNumber(Object, Key, L"CompartmentId", 1);
        CheckInterval(Object, Key, L"ValidLifetime", Row->ValidLifetime);
    }
    FreeInstances(Objects, Count);
    FreeMibTable(Table);
}

static
VOID
TestNeighbors(VOID)
{
    IWbemClassObject **Objects;
    WCHAR Address[INET6_ADDRSTRLEN + 16], Key[INET6_ADDRSTRLEN + 32], Encoded[INET6_ADDRSTRLEN + 32], Link[64];
    ULONG Count, Index;

    Objects = Instances(L"SELECT * FROM MSFT_NetNeighbor", &Count);
    ok(Count > 0, "no neighbors\n");
    for (Index = 0; Index < Count; Index++)
    {
        LONG Interface = WmiGetLong(Objects[Index], L"InterfaceIndex", -1);
        SIZE_T Length;

        ok(WmiGetString(Objects[Index], L"IPAddress", Address, ARRAYSIZE(Address)), "%lu: no address\n", Index);
        swprintf(Key, ARRAYSIZE(Key), L"%s++%ld++1", Address, Interface);
        EncodeKey(Key, Encoded, ARRAYSIZE(Encoded));
        CheckText(Objects[Index], Key, L"Name", Encoded);
        ok(WmiGetString(Objects[Index], L"LinkLayerAddress", Link, ARRAYSIZE(Link)), "%ls: no link address\n", Key);
        Length = wcslen(Link);
        ok(Length == 0 || Length % 3 == 2, "%ls: link address '%ls'\n", Key, Link);
        ok(wcsspn(Link, L"0123456789ABCDEF-") == Length, "%ls: link address '%ls'\n", Key, Link);
        CheckNumber(Objects[Index], Key, L"EnabledState", 5);
        CheckNumber(Objects[Index], Key, L"Store", 1);
    }
    FreeInstances(Objects, Count);
}

static
VOID
TestTransport(BOOL Tcp)
{
    const WCHAR *Class = Tcp ? L"MSFT_NetTCPConnection" : L"MSFT_NetUDPEndpoint";
    SOCKADDR_IN Address = { 0 };
    IWbemClassObject **Objects;
    WCHAR Query[128], Key[64];
    int Size = sizeof(Address);
    ULONG Count;
    SOCKET Socket;

    Socket = socket(AF_INET, Tcp ? SOCK_STREAM : SOCK_DGRAM, 0);
    ok(Socket != INVALID_SOCKET, "socket: %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return;
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok_int(bind(Socket, (SOCKADDR *)&Address, sizeof(Address)), 0);
    ok_int(getsockname(Socket, (SOCKADDR *)&Address, &Size), 0);
    if (Tcp)
        ok_int(listen(Socket, 1), 0);
    swprintf(Query, ARRAYSIZE(Query), L"SELECT * FROM %s WHERE LocalPort = %u", Class, ntohs(Address.sin_port));
    Objects = Instances(Query, &Count);
    ok(Count == 1, "%ls: %lu rows\n", Class, Count);
    if (Count == 1)
    {
        if (Tcp)
            swprintf(Key, ARRAYSIZE(Key), L"127.0.0.1++%u++0.0.0.0++0", ntohs(Address.sin_port));
        else
            swprintf(Key, ARRAYSIZE(Key), L"127.0.0.1++%u", ntohs(Address.sin_port));
        CheckText(Objects[0], Class, L"InstanceID", Key);
        CheckText(Objects[0], Class, L"LocalAddress", L"127.0.0.1");
        CheckNumber(Objects[0], Class, L"LocalPort", ntohs(Address.sin_port));
        CheckNumber(Objects[0], Class, L"OwningProcess", GetCurrentProcessId());
        CheckNumber(Objects[0], Class, L"EnabledDefault", 2);
        CheckNumber(Objects[0], Class, L"RequestedState", 5);
        if (Tcp)
        {
            CheckText(Objects[0], Class, L"RemoteAddress", L"0.0.0.0");
            CheckNumber(Objects[0], Class, L"RemotePort", 0);
            CheckNumber(Objects[0], Class, L"State", MIB_TCP_STATE_LISTEN);
            CheckNumber(Objects[0], Class, L"OffloadState", 0);
        }
    }
    FreeInstances(Objects, Count);
    closesocket(Socket);
    Objects = Instances(Query, &Count);
    ok(Count == 0, "%ls: %lu rows after close\n", Class, Count);
    FreeInstances(Objects, Count);
}

static
VOID
TestDnsServers(VOID)
{
    MIB_IPINTERFACE_TABLE *Table = NULL;
    IWbemClassObject **Objects;
    WCHAR Name[16], System[16], Found[16];
    ULONG Count, Index, Row;

    ok_long(GetIpInterfaceTable(AF_UNSPEC, &Table), NO_ERROR);
    Objects = Instances(L"SELECT * FROM MSFT_DNSClientServerAddress", &Count);
    if (!Table || !Objects)
    {
        FreeInstances(Objects, Count);
        if (Table)
            FreeMibTable(Table);
        return;
    }
    ok(Count == Table->NumEntries, "%lu DNS rows, expected %lu\n", Count, Table->NumEntries);
    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        swprintf(Name, ARRAYSIZE(Name), L"%lu", Table->Table[Index].InterfaceIndex);
        swprintf(System, ARRAYSIZE(System), L"%lu", Family(Table->Table[Index].Family));
        for (Row = 0; Row < Count; Row++)
        {
            if (WmiGetString(Objects[Row], L"Name", Found, ARRAYSIZE(Found)) && !wcscmp(Found, Name) &&
                WmiGetString(Objects[Row], L"SystemName", Found, ARRAYSIZE(Found)) && !wcscmp(Found, System))
            {
                break;
            }
        }
        ok(Row < Count, "%ls/%ls: missing\n", Name, System);
        if (Row == Count)
            continue;
        CheckNumber(Objects[Row], Name, L"InterfaceIndex", Table->Table[Index].InterfaceIndex);
        CheckNumber(Objects[Row], Name, L"AddressFamily", Family(Table->Table[Index].Family));
        CheckNumber(Objects[Row], Name, L"EnabledState", 5);
        CheckText(Objects[Row], Name, L"CreationClassName", L"");
    }
    FreeInstances(Objects, Count);
    FreeMibTable(Table);
}

static
BOOL
ReadText(HKEY Key, const WCHAR *Name, WCHAR *Text, DWORD Count)
{
    DWORD Size = Count * sizeof(WCHAR);

    Text[0] = 0;
    if (RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, Text, &Size))
    {
        Text[0] = 0;
        return FALSE;
    }
    return TRUE;
}

static
VOID
CheckDriver(IWbemClassObject *Object, const WCHAR *Guid)
{
    HDEVINFO Devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    WCHAR Instance[40], Text[MAX_PATH], Image[MAX_PATH], Expected[MAX_PATH], Device[MAX_DEVICE_ID_LEN];
    SP_DEVINFO_DATA Info = { sizeof(Info) };
    ULONGLONG Date = 0;
    SYSTEMTIME Time;
    FILETIME File;
    UINT Major, Minor;
    DWORD Index, Size;
    HKEY Key = INVALID_HANDLE_VALUE, Service;

    ok(Devices != INVALID_HANDLE_VALUE, "%ls: no device list\n", Guid);
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, &Info); Index++)
    {
        Key = SetupDiOpenDevRegKey(Devices, &Info, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        if (Key == INVALID_HANDLE_VALUE)
            continue;
        if (ReadText(Key, L"NetCfgInstanceId", Instance, ARRAYSIZE(Instance)) && !_wcsicmp(Instance, Guid))
            break;
        RegCloseKey(Key);
        Key = INVALID_HANDLE_VALUE;
    }
    ok(Key != INVALID_HANDLE_VALUE, "%ls: no driver key\n", Guid);
    if (Key == INVALID_HANDLE_VALUE)
    {
        SetupDiDestroyDeviceInfoList(Devices);
        return;
    }
    ok(ReadText(Key, L"MatchingDeviceId", Text, ARRAYSIZE(Text)), "%ls: no matching id\n", Guid);
    _wcsupr(Text);
    CheckText(Object, Guid, L"ComponentID", Text);
    ok(SetupDiGetDeviceInstanceIdW(Devices, &Info, Device, ARRAYSIZE(Device), NULL), "%ls: no instance id\n", Guid);
    CheckText(Object, Guid, L"PnPDeviceID", Device);
    ok(ReadText(Key, L"ProviderName", Text, ARRAYSIZE(Text)), "%ls: no provider\n", Guid);
    CheckText(Object, Guid, L"DriverProvider", Text);
    ok(ReadText(Key, L"DriverVersion", Text, ARRAYSIZE(Text)), "%ls: no version\n", Guid);
    CheckText(Object, Guid, L"DriverVersionString", Text);
    ok(swscanf(Text, L"%u.%u", &Major, &Minor) == 2, "%ls: version '%ls'\n", Guid, Text);
    CheckNumber(Object, Guid, L"MajorDriverVersion", Major);
    CheckNumber(Object, Guid, L"MinorDriverVersion", Minor);
    Size = sizeof(Date);
    ok(!RegGetValueW(Key, NULL, L"DriverDateData", RRF_RT_REG_BINARY, NULL, &Date, &Size), "%ls: no date\n", Guid);
    CheckNumber(Object, Guid, L"DriverDateData", Date);
    File.dwLowDateTime = (DWORD)Date;
    File.dwHighDateTime = (DWORD)(Date >> 32);
    ok(FileTimeToSystemTime(&File, &Time), "%ls: date %I64u\n", Guid, Date);
    swprintf(Text, ARRAYSIZE(Text), L"%04u-%02u-%02u", Time.wYear, Time.wMonth, Time.wDay);
    CheckText(Object, Guid, L"DriverDate", Text);
    RegCloseKey(Key);
    ok(SetupDiGetDeviceRegistryPropertyW(Devices, &Info, SPDRP_SERVICE, NULL, (BYTE *)Text, sizeof(Text), NULL),
       "%ls: no service\n", Guid);
    swprintf(Expected, ARRAYSIZE(Expected), L"SYSTEM\\CurrentControlSet\\Services\\%s", Text);
    ok_long(RegOpenKeyExW(HKEY_LOCAL_MACHINE, Expected, 0, KEY_QUERY_VALUE, &Service), ERROR_SUCCESS);
    ok(ReadText(Service, L"ImagePath", Image, ARRAYSIZE(Image)), "%ls: no image path\n", Guid);
    RegCloseKey(Service);
    if (Image[0] == L'\\')
        wcscpy(Expected, Image);
    else
        swprintf(Expected, ARRAYSIZE(Expected), L"\\SystemRoot\\%s", Image);
    CheckText(Object, Guid, L"DriverName", Expected);
    SetupDiDestroyDeviceInfoList(Devices);
}

static
VOID
TestAdapters(VOID)
{
    MIB_IF_TABLE2 *Table = NULL;
    IWbemClassObject **Objects;
    WCHAR Guid[40], Text[64];
    ULONG Count, Index, Row;

    ok_long(GetIfTable2(&Table), NO_ERROR);
    Objects = Instances(L"SELECT * FROM MSFT_NetAdapter", &Count);
    if (!Table || !Objects)
    {
        FreeInstances(Objects, Count);
        if (Table)
            FreeMibTable(Table);
        return;
    }
    for (Row = 0; Row < Count; Row++)
    {
        LONG Interface = WmiGetLong(Objects[Row], L"InterfaceIndex", -1);

        for (Index = 0; Index < Table->NumEntries && Table->Table[Index].InterfaceIndex != (ULONG)Interface; Index++);
        ok(Index < Table->NumEntries, "adapter %ld: no interface\n", Interface);
        if (Index == Table->NumEntries)
            continue;
        StringFromGUID2(&Table->Table[Index].InterfaceGuid, Guid, ARRAYSIZE(Guid));
        CheckText(Objects[Row], Guid, L"InstanceID", Guid);
        CheckText(Objects[Row], Guid, L"DeviceID", Guid);
        CheckText(Objects[Row], Guid, L"Name", Table->Table[Index].Alias);
        CheckText(Objects[Row], Guid, L"InterfaceDescription", Table->Table[Index].Description);
        CheckText(Objects[Row], Guid, L"CreationClassName", L"MSFT_NetAdapter");
        CheckText(Objects[Row], Guid, L"SystemCreationClassName", L"CIM_NetworkPort");
        swprintf(Text, ARRAYSIZE(Text), L"\\Device\\%s", Guid);
        CheckText(Objects[Row], Guid, L"DeviceName", Text);
        CheckNumber(Objects[Row], Guid, L"InterfaceType", Table->Table[Index].Type);
        CheckNumber(Objects[Row], Guid, L"MtuSize", Table->Table[Index].Mtu);
        CheckNumber(Objects[Row], Guid, L"NetLuid", Table->Table[Index].InterfaceLuid.Value);
        CheckNumber(Objects[Row], Guid, L"HardwareInterface", 1);
        ok(Table->Table[Index].InterfaceAndOperStatusFlags.HardwareInterface, "%ls: not hardware\n", Guid);
        CheckDriver(Objects[Row], Guid);
    }
    FreeInstances(Objects, Count);
    FreeMibTable(Table);
}

START_TEST(NetClass)
{
    WSADATA Data;
    HRESULT hr;

    ok_int(WSAStartup(MAKEWORD(2, 2), &Data), 0);
    hr = WmiInitialize();
    ok(hr == S_OK, "initialize: 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\StandardCimv2", &hr);
    ok(Services != NULL, "connect: 0x%08lx\n", hr);
    if (Services)
    {
        TestShape();
        TestAddresses();
        TestInterfaces();
        TestRoutes();
        TestNeighbors();
        TestTransport(TRUE);
        TestTransport(FALSE);
        TestDnsServers();
        TestAdapters();
        IWbemServices_Release(Services);
    }
    CoUninitialize();
    WSACleanup();
}
