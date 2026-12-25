/*
 * PROJECT:     LiberNT WMI provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network classes of the root/StandardCimv2 namespace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winsock2.h"
#include "ws2ipdef.h"
#include "iphlpapi.h"
#include "netioapi.h"
#include "ip2string.h"
#include "objbase.h"
#include "setupapi.h"
#include "devguid.h"
#include "cfgmgr32.h"
#include "wbemcli.h"

#include "wbemprox_private.h"

static const struct column WmiNetColumns_NetIPAddress[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CommunicationStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DetailedStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"HealthState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InstallDate", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Name", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"OperatingStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PrimaryStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Status", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"EnabledDefault", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"EnabledState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherEnabledState", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RequestedState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TimeOfLastStateChange", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"TransitioningToState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemCreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"NameFormat", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OtherTypeDescription", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ProtocolIFType", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"ProtocolType", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Address", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"AddressOrigin", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AddressType", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"IPv4Address", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"IPv6Address", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"IPVersionSupport", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"PrefixLength", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"SubnetMask", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"AddressFamily", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AddressState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InterfaceAlias", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceIndex", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"IPAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PreferredLifetime", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"PrefixOrigin", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"SkipAsSource", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"Store", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"SuffixOrigin", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Type", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"ValidLifetime", CIM_DATETIME|COL_FLAG_DYNAMIC }
};

static const struct column WmiNetColumns_NetIPInterface[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CommunicationStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DetailedStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"HealthState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InstallDate", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Name", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"OperatingStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PrimaryStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Status", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"EnabledDefault", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"EnabledState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherEnabledState", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RequestedState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TimeOfLastStateChange", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"TransitioningToState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemCreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"NameFormat", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OtherTypeDescription", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ProtocolIFType", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"ProtocolType", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AliasAddresses", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"GroupAddresses", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"LANID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"LANType", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"MACAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"MaxDataSize", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"OtherLANType", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"AddressFamily", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AdvertiseDefaultRoute", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"AdvertisedRouterLifetime", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Advertising", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"AutomaticMetric", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"BaseReachableTime", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"ClampMss", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"CompartmentId", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"ConnectionState", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"CurrentHopLimit", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"DadRetransmitTime", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"DadTransmits", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"Dhcp", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"DirectedMacWolPattern", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"EcnMarking", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"ForceArpNdWolPattern", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"Forwarding", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"IgnoreDefaultRoutes", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"InterfaceAlias", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceIndex", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"InterfaceMetric", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"IsolationId", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"LowestIfNetLuid", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"ManagedAddressConfiguration", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"NeighborDiscoverySupported", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"NeighborUnreachabilityDetection", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"NlMtu", CIM_UINT32 },
    { L"OtherStatefulConfiguration", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"ReachableTime", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"RetransmitTime", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"RouterDiscovery", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"Store", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"WeakHostReceive", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"WeakHostSend", CIM_UINT8|COL_FLAG_NULLABLE }
};

static const struct column WmiNetColumns_NetRoute[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"AdminDistance", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DestinationAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"IsStatic", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"RouteMetric", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TypeOfRoute", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AddressFamily", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CompartmentId", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"DestinationPrefix", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceAlias", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceIndex", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"InterfaceMetric", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"NextHop", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PreferredLifetime", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Protocol", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Publish", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"State", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"Store", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"ValidLifetime", CIM_DATETIME|COL_FLAG_DYNAMIC }
};

static const struct column WmiNetColumns_NetTCPConnection[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"CommunicationStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DetailedStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"HealthState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InstallDate", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Name", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OperatingStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PrimaryStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Status", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"EnabledDefault", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"EnabledState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherEnabledState", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RequestedState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TimeOfLastStateChange", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"TransitioningToState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AggregationBehavior", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Directionality", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CreationTime", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"LocalAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"LocalPort", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OwningProcess", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"AppliedSetting", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"OffloadState", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"RemoteAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RemotePort", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"State", CIM_UINT8|COL_FLAG_NULLABLE }
};

static const struct column WmiNetColumns_NetUDPEndpoint[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"CommunicationStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DetailedStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"HealthState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InstallDate", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Name", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OperatingStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PrimaryStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Status", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"EnabledDefault", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"EnabledState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherEnabledState", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RequestedState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TimeOfLastStateChange", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"TransitioningToState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AggregationBehavior", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Directionality", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CreationTime", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"LocalAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"LocalPort", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OwningProcess", CIM_UINT32|COL_FLAG_NULLABLE }
};

static const struct column WmiNetColumns_NetNeighbor[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CommunicationStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DetailedStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"HealthState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InstallDate", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Name", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"OperatingStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PrimaryStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Status", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"EnabledDefault", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"EnabledState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherEnabledState", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RequestedState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TimeOfLastStateChange", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"TransitioningToState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemCreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"AccessContext", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AccessInfo", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InfoFormat", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherAccessContext", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OtherInfoFormatDescription", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"AddressFamily", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InterfaceAlias", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceIndex", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"IPAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"LinkLayerAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"State", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"Store", CIM_UINT8|COL_FLAG_NULLABLE }
};

static const struct column WmiNetColumns_DNSClientServerAddress[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CommunicationStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DetailedStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"HealthState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InstallDate", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Name", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"OperatingStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PrimaryStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Status", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"EnabledDefault", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"EnabledState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherEnabledState", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RequestedState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TimeOfLastStateChange", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"TransitioningToState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemCreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"AccessContext", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AccessInfo", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InfoFormat", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherAccessContext", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OtherInfoFormatDescription", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"AddressFamily", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InterfaceAlias", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceIndex", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"ServerAddresses", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC }
};

static const struct column WmiNetColumns_NetAdapter[] =
{
    { L"Caption", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"Description", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ElementName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InstanceID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"CommunicationStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"DetailedStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"HealthState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"InstallDate", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"Name", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OperatingStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OperationalStatus", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PrimaryStatus", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"Status", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"StatusDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"AvailableRequestedStates", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"EnabledDefault", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"EnabledState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"OtherEnabledState", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"RequestedState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"TimeOfLastStateChange", CIM_DATETIME|COL_FLAG_DYNAMIC },
    { L"TransitioningToState", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"AdditionalAvailability", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"Availability", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"CreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"DeviceID", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"ErrorCleared", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"ErrorDescription", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"IdentifyingDescriptions", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"LastErrorCode", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MaxQuiesceTime", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"OtherIdentifyingInfo", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PowerManagementCapabilities", CIM_UINT16|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"PowerManagementSupported", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"PowerOnHours", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"StatusInfo", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"SystemCreationClassName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"SystemName", CIM_STRING|COL_FLAG_DYNAMIC|COL_FLAG_KEY },
    { L"TotalPowerOnHours", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"MaxSpeed", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"OtherPortType", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PortType", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"RequestedSpeed", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"Speed", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"UsageRestriction", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"ActiveMaximumTransmissionUnit", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"AutoSense", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"FullDuplex", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"LinkTechnology", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"NetworkAddresses", CIM_STRING|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"OtherLinkTechnology", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"OtherNetworkPortType", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PermanentAddress", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PortNumber", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"SupportedMaximumTransmissionUnit", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"AdminLocked", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"ComponentID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"ConnectorPresent", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"DeviceName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DeviceWakeUpEnable", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"DriverDate", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DriverDateData", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"DriverDescription", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DriverMajorNdisVersion", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"DriverMinorNdisVersion", CIM_UINT8|COL_FLAG_NULLABLE },
    { L"DriverName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DriverProvider", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"DriverVersionString", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"EndPointInterface", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"HardwareInterface", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"Hidden", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"HigherLayerInterfaceIndices", CIM_UINT32|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"IMFilter", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"InterfaceAdminStatus", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"InterfaceDescription", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceGuid", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceIndex", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"InterfaceName", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"InterfaceOperationalStatus", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"InterfaceType", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"iSCSIInterface", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"LowerLayerInterfaceIndices", CIM_UINT32|CIM_FLAG_ARRAY|COL_FLAG_DYNAMIC },
    { L"MajorDriverVersion", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"MediaConnectState", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MediaDuplexState", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"MinorDriverVersion", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"MtuSize", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"NdisMedium", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"NdisPhysicalMedium", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"NetLuid", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"NetLuidIndex", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"NotUserRemovable", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"OperationalStatusDownDefaultPortNotAuthenticated", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"OperationalStatusDownInterfacePaused", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"OperationalStatusDownLowPowerState", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"OperationalStatusDownMediaDisconnected", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"PnPDeviceID", CIM_STRING|COL_FLAG_DYNAMIC },
    { L"PromiscuousMode", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"ReceiveLinkSpeed", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"State", CIM_UINT32|COL_FLAG_NULLABLE },
    { L"TransmitLinkSpeed", CIM_UINT64|COL_FLAG_NULLABLE },
    { L"Virtual", CIM_BOOLEAN|COL_FLAG_NULLABLE },
    { L"VlanID", CIM_UINT16|COL_FLAG_NULLABLE },
    { L"WdmInterface", CIM_BOOLEAN|COL_FLAG_NULLABLE }
};

typedef struct _WMI_NET_ROW
{
    struct table *Table;
    UINT Row;
    BOOL Failed;
} WMI_NET_ROW;

static UINT
WmiNetRowSize(const struct table *Table)
{
    UINT Size = 0, Column;

    for (Column = 0; Column < Table->num_cols; Column++)
        Size += get_type_size(Table->columns[Column].type & COL_TYPE_MASK);
    return Size;
}

static LONGLONG
WmiNetEmptyValue(UINT Type)
{
    if ((Type & CIM_FLAG_ARRAY) || !(Type & COL_FLAG_NULLABLE))
        return 0;
    switch (Type & CIM_TYPE_MASK)
    {
        case CIM_BOOLEAN:
            return WBEMPROX_NULL_BOOLEAN;
        case CIM_UINT8:
            return WBEMPROX_NULL_UINT8;
        case CIM_UINT16:
            return WBEMPROX_NULL_UINT16;
        case CIM_UINT32:
            return WBEMPROX_NULL_UINT32;
        default:
            return ~0ll;
    }
}

static BOOL
WmiNetBeginRow(struct table *Table, UINT Row, WMI_NET_ROW *Entry)
{
    UINT Size = WmiNetRowSize(Table), Column;
    BYTE *Data;

    assert(Size);
    assert(Row <= Table->num_rows_allocated);
    if (Row == Table->num_rows_allocated)
    {
        UINT Count = max(Row * 2, 4);

        if (!(Data = realloc(Table->data, (SIZE_T)Count * Size)))
            return FALSE;
        Table->data = Data;
        Table->num_rows_allocated = Count;
    }
    memset(Table->data + (SIZE_T)Row * Size, 0, Size);
    for (Column = 0; Column < Table->num_cols; Column++)
    {
        const UINT Type = Table->columns[Column].type;
        HRESULT hr;

        if (Type & (CIM_FLAG_ARRAY | COL_FLAG_DYNAMIC))
            continue;
        hr = set_value(Table, Row, Column, WmiNetEmptyValue(Type), Type & COL_TYPE_MASK);
        assert(hr == S_OK);
    }
    Entry->Table = Table;
    Entry->Row = Row;
    Entry->Failed = FALSE;
    return TRUE;
}

static void
WmiNetSet(WMI_NET_ROW *Entry, const WCHAR *Name, LONGLONG Value)
{
    UINT Column;

    if (get_column_index(Entry->Table, Name, &Column) != S_OK)
    {
        assert(FALSE);
        Entry->Failed = TRUE;
        return;
    }
    assert(!(Entry->Table->columns[Column].type & COL_FLAG_DYNAMIC));
    if (set_value(Entry->Table, Entry->Row, Column, Value, Entry->Table->columns[Column].type & COL_TYPE_MASK) != S_OK)
        Entry->Failed = TRUE;
}

static void
WmiNetSetPointer(WMI_NET_ROW *Entry, const WCHAR *Name, void *Value)
{
    const struct column *Columns = Entry->Table->columns;
    BYTE *Field;
    UINT Column, Index;

    if (!Value)
    {
        Entry->Failed = TRUE;
        return;
    }
    if (get_column_index(Entry->Table, Name, &Column) != S_OK)
    {
        assert(FALSE);
        Entry->Failed = TRUE;
        free(Value);
        return;
    }
    assert(Columns[Column].type & COL_FLAG_DYNAMIC);
    Field = Entry->Table->data + (SIZE_T)Entry->Row * WmiNetRowSize(Entry->Table);
    for (Index = 0; Index < Column; Index++)
        Field += get_type_size(Columns[Index].type & COL_TYPE_MASK);
    assert(!*(void **)Field);
    *(void **)Field = Value;
}

static void
WmiNetSetText(WMI_NET_ROW *Entry, const WCHAR *Name, const WCHAR *Text)
{
    WmiNetSetPointer(Entry, Name, wcsdup(Text ? Text : L""));
}

static void
WmiNetSetKey(WMI_NET_ROW *Entry, const WCHAR *Name, const WCHAR *Text)
{
    WCHAR *Key = wcsdup(Text);
    WCHAR *Next;

    for (Next = Key; Next && *Next; Next++)
        *Next += 10;
    WmiNetSetPointer(Entry, Name, Key);
}

static void
WmiNetSetInterval(WMI_NET_ROW *Entry, const WCHAR *Name, ULONG Seconds)
{
    WCHAR *Text = malloc(26 * sizeof(WCHAR));

    if (!Text)
    {
        Entry->Failed = TRUE;
        return;
    }
    if (Seconds == INFINITE)
        wcscpy(Text, L"99999999235959.000000:000");
    else
        swprintf(Text, 26, L"%08lu%02lu%02lu%02lu.000000:000", Seconds / 86400, Seconds / 3600 % 24,
                 Seconds / 60 % 60, Seconds % 60);
    assert(wcslen(Text) == 25);
    WmiNetSetPointer(Entry, Name, Text);
}

static void
WmiNetSetTextArray(WMI_NET_ROW *Entry, const WCHAR *Name, WCHAR **Texts, UINT Count)
{
    struct array *Array = malloc(sizeof(*Array));

    if (!Array)
    {
        while (Count)
            free(Texts[--Count]);
        free(Texts);
        Entry->Failed = TRUE;
        return;
    }
    Array->elem_size = sizeof(*Texts);
    Array->count = Count;
    Array->ptr = Texts;
    WmiNetSetPointer(Entry, Name, Array);
}

static BOOL
WmiNetEndRow(WMI_NET_ROW *Entry, const struct expr *Condition, enum fill_status *Status)
{
    LONGLONG Value;
    UINT Type;
    HRESULT hr;

    if (Entry->Failed)
    {
        free_row_values(Entry->Table, Entry->Row);
        *Status = FILL_STATUS_FAILED;
        return FALSE;
    }
    if (!Condition)
        return TRUE;
    hr = eval_cond(Entry->Table, Entry->Row, Condition, &Value, &Type);
    if (hr != S_OK)
    {
        free_row_values(Entry->Table, Entry->Row);
        *Status = hr == WBEM_E_INVALID_QUERY ? FILL_STATUS_INVALID_QUERY : FILL_STATUS_FAILED;
        return FALSE;
    }
    *Status = FILL_STATUS_FILTERED;
    if (Value)
        return TRUE;
    free_row_values(Entry->Table, Entry->Row);
    return FALSE;
}

static enum fill_status
WmiNetFinish(struct table *Table, UINT Rows, enum fill_status Status)
{
    Table->num_rows = Rows;
    return Status;
}

static void
WmiNetAddressText(const SOCKADDR_INET *Address, BOOL Scope, WCHAR *Text, ULONG Size)
{
    ULONG Length = Size;

    assert(Size >= INET6_ADDRSTRLEN);
    Text[0] = 0;
    if (Address->si_family == AF_INET)
        RtlIpv4AddressToStringExW(&Address->Ipv4.sin_addr, 0, Text, &Length);
    else
        RtlIpv6AddressToStringExW(&Address->Ipv6.sin6_addr, Scope ? Address->Ipv6.sin6_scope_id : 0, 0, Text, &Length);
}

static void
WmiNetSetCommon(WMI_NET_ROW *Entry)
{
    WmiNetSet(Entry, L"EnabledDefault", 2);
    WmiNetSet(Entry, L"RequestedState", 12);
    WmiNetSet(Entry, L"TransitioningToState", 12);
    WmiNetSetText(Entry, L"CreationClassName", L"");
    WmiNetSetText(Entry, L"SystemCreationClassName", L"");
}

static void
WmiNetSetInterface(WMI_NET_ROW *Entry, const NET_LUID *Luid, NET_IFINDEX Index)
{
    WCHAR Alias[IF_MAX_STRING_SIZE + 1];

    if (ConvertInterfaceLuidToAlias(Luid, Alias, ARRAY_SIZE(Alias)))
        Alias[0] = 0;
    WmiNetSetText(Entry, L"InterfaceAlias", Alias);
    WmiNetSet(Entry, L"InterfaceIndex", Index);
}

static UINT16
WmiNetFamily(ADDRESS_FAMILY Family)
{
    return Family == AF_INET6 ? 23 : 2;
}

static enum fill_status
WmiFillNetIPAddress(struct table *Table, const struct expr *Condition)
{
    enum fill_status Status = FILL_STATUS_UNFILTERED;
    MIB_UNICASTIPADDRESS_TABLE *Addresses;
    WCHAR Text[INET6_ADDRSTRLEN + 16], Key[INET6_ADDRSTRLEN + 48];
    WMI_NET_ROW Entry;
    UINT Rows = 0;
    ULONG Index;

    if (GetUnicastIpAddressTable(AF_UNSPEC, &Addresses))
        return FILL_STATUS_FAILED;
    for (Index = 0; Index < Addresses->NumEntries; Index++)
    {
        const MIB_UNICASTIPADDRESS_ROW *Row = &Addresses->Table[Index];
        const BOOL Ipv6 = Row->Address.si_family == AF_INET6;

        if (!WmiNetBeginRow(Table, Rows, &Entry))
        {
            Status = FILL_STATUS_FAILED;
            break;
        }
        WmiNetAddressText(&Row->Address, TRUE, Text, ARRAY_SIZE(Text));
        swprintf(Key, ARRAY_SIZE(Key), L"%s++%lu++1++1", Text, Row->InterfaceIndex);
        WmiNetSetCommon(&Entry);
        WmiNetSetKey(&Entry, L"Name", Key);
        WmiNetSetText(&Entry, L"SystemName", L"");
        WmiNetSet(&Entry, L"ProtocolIFType", 4096);
        WmiNetSet(&Entry, L"AddressOrigin", 0);
        WmiNetSetText(&Entry, Ipv6 ? L"IPv6Address" : L"IPv4Address", Text);
        WmiNetSetText(&Entry, L"IPAddress", Text);
        WmiNetSet(&Entry, L"PrefixLength", Row->OnLinkPrefixLength);
        WmiNetSet(&Entry, L"AddressFamily", WmiNetFamily(Row->Address.si_family));
        WmiNetSet(&Entry, L"AddressState", Row->DadState);
        WmiNetSetInterface(&Entry, &Row->InterfaceLuid, Row->InterfaceIndex);
        WmiNetSetInterval(&Entry, L"PreferredLifetime", Row->PreferredLifetime);
        WmiNetSetInterval(&Entry, L"ValidLifetime", Row->ValidLifetime);
        WmiNetSet(&Entry, L"PrefixOrigin", Row->PrefixOrigin);
        WmiNetSet(&Entry, L"SuffixOrigin", Row->SuffixOrigin);
        WmiNetSet(&Entry, L"SkipAsSource", Row->SkipAsSource ? -1 : 0);
        WmiNetSet(&Entry, L"Store", 1);
        WmiNetSet(&Entry, L"Type", 1);
        if (WmiNetEndRow(&Entry, Condition, &Status))
            Rows++;
        else if (Status == FILL_STATUS_FAILED || Status == FILL_STATUS_INVALID_QUERY)
            break;
    }
    FreeMibTable(Addresses);
    return WmiNetFinish(Table, Rows, Status);
}

static IP_ADAPTER_ADDRESSES *
WmiNetAdapters(void)
{
    const ULONG Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_INCLUDE_ALL_INTERFACES;
    IP_ADAPTER_ADDRESSES *Adapters = NULL;
    ULONG Size = 0x4000, Status;

    for (;;)
    {
        if (!(Adapters = malloc(Size)))
            return NULL;
        Status = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, Adapters, &Size);
        if (Status == ERROR_SUCCESS)
            return Adapters;
        free(Adapters);
        if (Status != ERROR_BUFFER_OVERFLOW || !Size)
            return NULL;
    }
}

static enum fill_status
WmiFillNetIPInterface(struct table *Table, const struct expr *Condition)
{
    enum fill_status Status = FILL_STATUS_UNFILTERED;
    IP_ADAPTER_ADDRESSES *Adapters, *Adapter;
    MIB_IPINTERFACE_TABLE *Interfaces;
    WCHAR Key[48];
    WMI_NET_ROW Entry;
    UINT Rows = 0;
    ULONG Index;

    if (!(Adapters = WmiNetAdapters()))
        return FILL_STATUS_FAILED;
    if (GetIpInterfaceTable(AF_UNSPEC, &Interfaces))
    {
        free(Adapters);
        return FILL_STATUS_FAILED;
    }
    for (Index = 0; Index < Interfaces->NumEntries; Index++)
    {
        const MIB_IPINTERFACE_ROW *Row = &Interfaces->Table[Index];
        const UINT16 Family = WmiNetFamily(Row->Family);

        for (Adapter = Adapters; Adapter && Adapter->IfIndex != Row->InterfaceIndex; Adapter = Adapter->Next);

        if (!WmiNetBeginRow(Table, Rows, &Entry))
        {
            Status = FILL_STATUS_FAILED;
            break;
        }
        swprintf(Key, ARRAY_SIZE(Key), L"%lu++%u++1", Row->InterfaceIndex, Family);
        WmiNetSetCommon(&Entry);
        WmiNetSetKey(&Entry, L"Name", Key);
        WmiNetSetText(&Entry, L"SystemName", L"");
        WmiNetSet(&Entry, L"AddressFamily", Family);
        WmiNetSet(&Entry, L"AdvertiseDefaultRoute", Row->AdvertiseDefaultRoute ? 1 : 0);
        WmiNetSet(&Entry, L"Advertising", Row->AdvertisingEnabled ? 1 : 0);
        WmiNetSet(&Entry, L"AutomaticMetric", Row->UseAutomaticMetric ? 1 : 0);
        WmiNetSet(&Entry, L"BaseReachableTime", Row->BaseReachableTime);
        WmiNetSet(&Entry, L"CompartmentId", 1);
        WmiNetSet(&Entry, L"ConnectionState", Row->Connected ? 1 : 0);
        WmiNetSet(&Entry, L"DadTransmits", Row->DadTransmits);
        WmiNetSet(&Entry, L"Dhcp", Adapter && (Adapter->Flags & IP_ADAPTER_DHCP_ENABLED) ? 1 : 0);
        WmiNetSet(&Entry, L"Forwarding", Row->ForwardingEnabled ? 1 : 0);
        WmiNetSet(&Entry, L"IgnoreDefaultRoutes", Row->DisableDefaultRoutes ? 1 : 0);
        WmiNetSetInterface(&Entry, &Row->InterfaceLuid, Row->InterfaceIndex);
        WmiNetSet(&Entry, L"InterfaceMetric", Row->Metric);
        WmiNetSet(&Entry, L"ManagedAddressConfiguration", Row->ManagedAddressConfigurationSupported ? 1 : 0);
        WmiNetSet(&Entry, L"NeighborDiscoverySupported", Row->SupportsNeighborDiscovery ? 1 : 0);
        WmiNetSet(&Entry, L"NeighborUnreachabilityDetection", Row->UseNeighborUnreachabilityDetection ? 1 : 0);
        WmiNetSet(&Entry, L"NlMtu", Row->NlMtu);
        WmiNetSet(&Entry, L"OtherStatefulConfiguration", Row->OtherStatefulConfigurationSupported ? 1 : 0);
        WmiNetSet(&Entry, L"ReachableTime", Row->ReachableTime);
        WmiNetSet(&Entry, L"RetransmitTime", Row->RetransmitTime);
        WmiNetSet(&Entry, L"RouterDiscovery", Row->RouterDiscoveryBehavior);
        WmiNetSet(&Entry, L"Store", 1);
        WmiNetSet(&Entry, L"WeakHostReceive", Row->WeakHostReceive ? 1 : 0);
        WmiNetSet(&Entry, L"WeakHostSend", Row->WeakHostSend ? 1 : 0);
        if (WmiNetEndRow(&Entry, Condition, &Status))
            Rows++;
        else if (Status == FILL_STATUS_FAILED || Status == FILL_STATUS_INVALID_QUERY)
            break;
    }
    FreeMibTable(Interfaces);
    free(Adapters);
    return WmiNetFinish(Table, Rows, Status);
}

static ULONG
WmiNetInterfaceMetric(const MIB_IPINTERFACE_TABLE *Interfaces, NET_IFINDEX Index, ADDRESS_FAMILY Family)
{
    ULONG Entry;

    for (Entry = 0; Interfaces && Entry < Interfaces->NumEntries; Entry++)
    {
        if (Interfaces->Table[Entry].InterfaceIndex == Index && Interfaces->Table[Entry].Family == Family)
            return Interfaces->Table[Entry].Metric;
    }
    return WBEMPROX_NULL_UINT32;
}

static enum fill_status
WmiFillNetRoute(struct table *Table, const struct expr *Condition)
{
    enum fill_status Status = FILL_STATUS_UNFILTERED;
    MIB_IPINTERFACE_TABLE *Interfaces = NULL;
    MIB_IPFORWARD_TABLE2 *Routes;
    WCHAR Prefix[INET6_ADDRSTRLEN + 8], Hop[INET6_ADDRSTRLEN + 16], Key[2 * INET6_ADDRSTRLEN + 48];
    WMI_NET_ROW Entry;
    UINT Rows = 0;
    ULONG Index;

    if (GetIpForwardTable2(AF_UNSPEC, &Routes))
        return FILL_STATUS_FAILED;
    if (GetIpInterfaceTable(AF_UNSPEC, &Interfaces))
        Interfaces = NULL;
    for (Index = 0; Index < Routes->NumEntries; Index++)
    {
        const MIB_IPFORWARD_ROW2 *Row = &Routes->Table[Index];
        const ADDRESS_FAMILY Family = Row->DestinationPrefix.Prefix.si_family;
        UINT Length;

        if (!WmiNetBeginRow(Table, Rows, &Entry))
        {
            Status = FILL_STATUS_FAILED;
            break;
        }
        WmiNetAddressText(&Row->DestinationPrefix.Prefix, FALSE, Prefix, ARRAY_SIZE(Prefix));
        Length = (UINT)wcslen(Prefix);
        swprintf(Prefix + Length, ARRAY_SIZE(Prefix) - Length, L"/%u", Row->DestinationPrefix.PrefixLength);
        WmiNetAddressText(&Row->NextHop, FALSE, Hop, ARRAY_SIZE(Hop));
        swprintf(Key, ARRAY_SIZE(Key), L"%s++%lu++%s++1", Prefix, Row->InterfaceIndex, Hop);
        WmiNetSetKey(&Entry, L"InstanceID", Key);
        WmiNetSet(&Entry, L"RouteMetric", Row->Metric);
        WmiNetSet(&Entry, L"TypeOfRoute", 3);
        WmiNetSet(&Entry, L"AddressFamily", WmiNetFamily(Family));
        WmiNetSet(&Entry, L"CompartmentId", 1);
        WmiNetSetText(&Entry, L"DestinationPrefix", Prefix);
        WmiNetSetInterface(&Entry, &Row->InterfaceLuid, Row->InterfaceIndex);
        WmiNetSet(&Entry, L"InterfaceMetric", WmiNetInterfaceMetric(Interfaces, Row->InterfaceIndex, Family));
        WmiNetSetText(&Entry, L"NextHop", Hop);
        WmiNetSetInterval(&Entry, L"PreferredLifetime", Row->PreferredLifetime);
        WmiNetSet(&Entry, L"Protocol", Row->Protocol);
        WmiNetSet(&Entry, L"Publish", Row->Publish ? 1 : 0);
        WmiNetSet(&Entry, L"State", 0);
        WmiNetSet(&Entry, L"Store", 1);
        WmiNetSetInterval(&Entry, L"ValidLifetime", Row->ValidLifetime);
        if (WmiNetEndRow(&Entry, Condition, &Status))
            Rows++;
        else if (Status == FILL_STATUS_FAILED || Status == FILL_STATUS_INVALID_QUERY)
            break;
    }
    if (Interfaces)
        FreeMibTable(Interfaces);
    FreeMibTable(Routes);
    return WmiNetFinish(Table, Rows, Status);
}

static enum fill_status
WmiFillNetNeighbor(struct table *Table, const struct expr *Condition)
{
    enum fill_status Status = FILL_STATUS_UNFILTERED;
    MIB_IPNET_TABLE2 *Neighbors;
    WCHAR Text[INET6_ADDRSTRLEN + 16], Key[INET6_ADDRSTRLEN + 32], Link[3 * IF_MAX_PHYS_ADDRESS_LENGTH + 1];
    WMI_NET_ROW Entry;
    UINT Rows = 0;
    ULONG Index, Byte;

    if (GetIpNetTable2(AF_UNSPEC, &Neighbors))
        return FILL_STATUS_FAILED;
    for (Index = 0; Index < Neighbors->NumEntries; Index++)
    {
        const MIB_IPNET_ROW2 *Row = &Neighbors->Table[Index];
        const ULONG Length = min(Row->PhysicalAddressLength, IF_MAX_PHYS_ADDRESS_LENGTH);

        if (!WmiNetBeginRow(Table, Rows, &Entry))
        {
            Status = FILL_STATUS_FAILED;
            break;
        }
        WmiNetAddressText(&Row->Address, FALSE, Text, ARRAY_SIZE(Text));
        swprintf(Key, ARRAY_SIZE(Key), L"%s++%lu++1", Text, Row->InterfaceIndex);
        Link[0] = 0;
        for (Byte = 0; Byte < Length; Byte++)
            swprintf(Link + Byte * 3, ARRAY_SIZE(Link) - Byte * 3, Byte ? L"-%02X" : L"%02X", Row->PhysicalAddress[Byte]);
        WmiNetSetCommon(&Entry);
        WmiNetSetKey(&Entry, L"Name", Key);
        WmiNetSetText(&Entry, L"SystemName", L"");
        WmiNetSet(&Entry, L"EnabledState", 5);
        WmiNetSet(&Entry, L"AccessContext", 0);
        WmiNetSet(&Entry, L"AddressFamily", WmiNetFamily(Row->Address.si_family));
        WmiNetSetInterface(&Entry, &Row->InterfaceLuid, Row->InterfaceIndex);
        WmiNetSetText(&Entry, L"IPAddress", Text);
        WmiNetSetText(&Entry, L"LinkLayerAddress", Link);
        WmiNetSet(&Entry, L"State", Row->State);
        WmiNetSet(&Entry, L"Store", 1);
        if (WmiNetEndRow(&Entry, Condition, &Status))
            Rows++;
        else if (Status == FILL_STATUS_FAILED || Status == FILL_STATUS_INVALID_QUERY)
            break;
    }
    FreeMibTable(Neighbors);
    return WmiNetFinish(Table, Rows, Status);
}

static void *
WmiNetTransportTable(BOOL Tcp, ULONG Family)
{
    DWORD Size = 0, Status;
    void *Table = NULL;

    for (;;)
    {
        Status = Tcp ? GetExtendedTcpTable(Table, &Size, TRUE, Family, TCP_TABLE_OWNER_MODULE_ALL, 0)
                     : GetExtendedUdpTable(Table, &Size, TRUE, Family, UDP_TABLE_OWNER_MODULE, 0);
        if (Status == NO_ERROR)
            return Table;
        free(Table);
        Table = NULL;
        if (Status != ERROR_INSUFFICIENT_BUFFER || !Size || !(Table = malloc(Size)))
            return NULL;
    }
}

static void
WmiNetTransportText(ULONG Family, const void *Address, ULONG Scope, WCHAR *Text, ULONG Size)
{
    SOCKADDR_INET Socket = { 0 };

    Socket.si_family = (ADDRESS_FAMILY)Family;
    if (Family == AF_INET)
        memcpy(&Socket.Ipv4.sin_addr, Address, sizeof(Socket.Ipv4.sin_addr));
    else
    {
        memcpy(&Socket.Ipv6.sin6_addr, Address, sizeof(Socket.Ipv6.sin6_addr));
        Socket.Ipv6.sin6_scope_id = Scope;
    }
    WmiNetAddressText(&Socket, FALSE, Text, Size);
}

typedef struct _WMI_NET_ENDPOINT
{
    WCHAR Local[INET6_ADDRSTRLEN + 16];
    WCHAR Remote[INET6_ADDRSTRLEN + 16];
    USHORT LocalPort;
    USHORT RemotePort;
    DWORD State;
    DWORD Process;
    LONGLONG Created;
} WMI_NET_ENDPOINT;

static BOOL
WmiNetAddEndpoint(struct table *Table, BOOL Tcp, const WMI_NET_ENDPOINT *Endpoint, UINT *Rows,
                  const struct expr *Condition, enum fill_status *Status)
{
    WCHAR Key[2 * INET6_ADDRSTRLEN + 64];
    WMI_NET_ROW Entry;

    if (!WmiNetBeginRow(Table, *Rows, &Entry))
    {
        *Status = FILL_STATUS_FAILED;
        return FALSE;
    }
    if (Tcp)
        swprintf(Key, ARRAY_SIZE(Key), L"%s++%u++%s++%u", Endpoint->Local, Endpoint->LocalPort, Endpoint->Remote,
                 Endpoint->RemotePort);
    else
        swprintf(Key, ARRAY_SIZE(Key), L"%s++%u", Endpoint->Local, Endpoint->LocalPort);
    WmiNetSetText(&Entry, L"InstanceID", Key);
    WmiNetSet(&Entry, L"EnabledDefault", 2);
    WmiNetSet(&Entry, L"RequestedState", 5);
    WmiNetSet(&Entry, L"TransitioningToState", 12);
    if (Endpoint->Created)
        WmiNetSetPointer(&Entry, L"CreationTime", WmiFormatTime(Endpoint->Created));
    WmiNetSetText(&Entry, L"LocalAddress", Endpoint->Local);
    WmiNetSet(&Entry, L"LocalPort", Endpoint->LocalPort);
    WmiNetSet(&Entry, L"OwningProcess", Endpoint->Process);
    if (Tcp)
    {
        WmiNetSet(&Entry, L"OffloadState", 0);
        WmiNetSetText(&Entry, L"RemoteAddress", Endpoint->Remote);
        WmiNetSet(&Entry, L"RemotePort", Endpoint->RemotePort);
        WmiNetSet(&Entry, L"State", Endpoint->State);
    }
    if (WmiNetEndRow(&Entry, Condition, Status))
    {
        (*Rows)++;
        return TRUE;
    }
    return *Status != FILL_STATUS_FAILED && *Status != FILL_STATUS_INVALID_QUERY;
}

static enum fill_status
WmiFillTransport(struct table *Table, const struct expr *Condition, BOOL Tcp)
{
    static const ULONG Families[] = { AF_INET, AF_INET6 };
    enum fill_status Status = FILL_STATUS_UNFILTERED;
    WMI_NET_ENDPOINT Endpoint;
    UINT Rows = 0, Family;
    BOOL Continue = TRUE;
    ULONG Index;

    for (Family = 0; Continue && Family < ARRAY_SIZE(Families); Family++)
    {
        void *Entries = WmiNetTransportTable(Tcp, Families[Family]);
        ULONG Count;

        if (!Entries)
            return WmiNetFinish(Table, Rows, FILL_STATUS_FAILED);
        Count = *(const DWORD *)Entries;
        for (Index = 0; Continue && Index < Count; Index++)
        {
            memset(&Endpoint, 0, sizeof(Endpoint));
            if (Tcp && Families[Family] == AF_INET)
            {
                const MIB_TCPROW_OWNER_MODULE *Row = &((const MIB_TCPTABLE_OWNER_MODULE *)Entries)->table[Index];

                WmiNetTransportText(AF_INET, &Row->dwLocalAddr, 0, Endpoint.Local, ARRAY_SIZE(Endpoint.Local));
                WmiNetTransportText(AF_INET, &Row->dwRemoteAddr, 0, Endpoint.Remote, ARRAY_SIZE(Endpoint.Remote));
                Endpoint.LocalPort = ntohs((USHORT)Row->dwLocalPort);
                Endpoint.RemotePort = ntohs((USHORT)Row->dwRemotePort);
                Endpoint.State = Row->dwState;
                Endpoint.Process = Row->dwOwningPid;
                Endpoint.Created = Row->liCreateTimestamp.QuadPart;
            }
            else if (Tcp)
            {
                const MIB_TCP6ROW_OWNER_MODULE *Row = &((const MIB_TCP6TABLE_OWNER_MODULE *)Entries)->table[Index];

                WmiNetTransportText(AF_INET6, Row->ucLocalAddr, Row->dwLocalScopeId, Endpoint.Local,
                                    ARRAY_SIZE(Endpoint.Local));
                WmiNetTransportText(AF_INET6, Row->ucRemoteAddr, Row->dwRemoteScopeId, Endpoint.Remote,
                                    ARRAY_SIZE(Endpoint.Remote));
                Endpoint.LocalPort = ntohs((USHORT)Row->dwLocalPort);
                Endpoint.RemotePort = ntohs((USHORT)Row->dwRemotePort);
                Endpoint.State = Row->dwState;
                Endpoint.Process = Row->dwOwningPid;
                Endpoint.Created = Row->liCreateTimestamp.QuadPart;
            }
            else if (Families[Family] == AF_INET)
            {
                const MIB_UDPROW_OWNER_MODULE *Row = &((const MIB_UDPTABLE_OWNER_MODULE *)Entries)->table[Index];

                WmiNetTransportText(AF_INET, &Row->dwLocalAddr, 0, Endpoint.Local, ARRAY_SIZE(Endpoint.Local));
                Endpoint.LocalPort = ntohs((USHORT)Row->dwLocalPort);
                Endpoint.Process = Row->dwOwningPid;
                Endpoint.Created = Row->liCreateTimestamp.QuadPart;
            }
            else
            {
                const MIB_UDP6ROW_OWNER_MODULE *Row = &((const MIB_UDP6TABLE_OWNER_MODULE *)Entries)->table[Index];

                WmiNetTransportText(AF_INET6, Row->ucLocalAddr, Row->dwLocalScopeId, Endpoint.Local,
                                    ARRAY_SIZE(Endpoint.Local));
                Endpoint.LocalPort = ntohs((USHORT)Row->dwLocalPort);
                Endpoint.Process = Row->dwOwningPid;
                Endpoint.Created = Row->liCreateTimestamp.QuadPart;
            }
            Continue = WmiNetAddEndpoint(Table, Tcp, &Endpoint, &Rows, Condition, &Status);
        }
        free(Entries);
    }
    return WmiNetFinish(Table, Rows, Status);
}

static enum fill_status
WmiFillNetTCPConnection(struct table *Table, const struct expr *Condition)
{
    return WmiFillTransport(Table, Condition, TRUE);
}

static enum fill_status
WmiFillNetUDPEndpoint(struct table *Table, const struct expr *Condition)
{
    return WmiFillTransport(Table, Condition, FALSE);
}

static WCHAR **
WmiNetServers(const IP_ADAPTER_ADDRESSES *Adapter, ADDRESS_FAMILY Family, UINT *Count)
{
    const IP_ADAPTER_DNS_SERVER_ADDRESS *Server;
    WCHAR Text[INET6_ADDRSTRLEN + 16], **Servers;
    UINT Total = 0;

    *Count = 0;
    for (Server = Adapter ? Adapter->FirstDnsServerAddress : NULL; Server; Server = Server->Next)
        Total++;
    if (!(Servers = calloc(max(Total, 1), sizeof(*Servers))))
        return NULL;
    for (Server = Adapter ? Adapter->FirstDnsServerAddress : NULL; Server; Server = Server->Next)
    {
        const SOCKADDR *Address = Server->Address.lpSockaddr;

        if (!Address || Address->sa_family != Family)
            continue;
        WmiNetAddressText((const SOCKADDR_INET *)Address, FALSE, Text, ARRAY_SIZE(Text));
        if (!(Servers[*Count] = wcsdup(Text)))
        {
            while (*Count)
                free(Servers[--(*Count)]);
            free(Servers);
            return NULL;
        }
        (*Count)++;
    }
    assert(*Count <= Total);
    return Servers;
}

static enum fill_status
WmiFillDNSClientServerAddress(struct table *Table, const struct expr *Condition)
{
    enum fill_status Status = FILL_STATUS_UNFILTERED;
    MIB_IPINTERFACE_TABLE *Interfaces;
    IP_ADAPTER_ADDRESSES *Adapters = WmiNetAdapters(), *Adapter;
    WCHAR Text[16], **Servers;
    WMI_NET_ROW Entry;
    UINT Rows = 0, Count;
    ULONG Index;

    if (!Adapters)
        return FILL_STATUS_FAILED;
    if (GetIpInterfaceTable(AF_UNSPEC, &Interfaces))
    {
        free(Adapters);
        return FILL_STATUS_FAILED;
    }
    for (Index = 0; Index < Interfaces->NumEntries; Index++)
    {
        const MIB_IPINTERFACE_ROW *Row = &Interfaces->Table[Index];

        for (Adapter = Adapters; Adapter && Adapter->IfIndex != Row->InterfaceIndex; Adapter = Adapter->Next);
        if (!WmiNetBeginRow(Table, Rows, &Entry))
        {
            Status = FILL_STATUS_FAILED;
            break;
        }
        WmiNetSetCommon(&Entry);
        swprintf(Text, ARRAY_SIZE(Text), L"%lu", Row->InterfaceIndex);
        WmiNetSetText(&Entry, L"Name", Text);
        swprintf(Text, ARRAY_SIZE(Text), L"%u", WmiNetFamily(Row->Family));
        WmiNetSetText(&Entry, L"SystemName", Text);
        WmiNetSet(&Entry, L"EnabledState", 5);
        WmiNetSet(&Entry, L"AccessContext", 0);
        WmiNetSet(&Entry, L"AddressFamily", WmiNetFamily(Row->Family));
        WmiNetSetInterface(&Entry, &Row->InterfaceLuid, Row->InterfaceIndex);
        if (Adapter)
            WmiNetSetText(&Entry, L"ElementName", Adapter->FriendlyName);
        if ((Servers = WmiNetServers(Adapter, Row->Family, &Count)))
            WmiNetSetTextArray(&Entry, L"ServerAddresses", Servers, Count);
        else
            Entry.Failed = TRUE;
        if (WmiNetEndRow(&Entry, Condition, &Status))
            Rows++;
        else if (Status == FILL_STATUS_FAILED || Status == FILL_STATUS_INVALID_QUERY)
            break;
    }
    FreeMibTable(Interfaces);
    free(Adapters);
    return WmiNetFinish(Table, Rows, Status);
}

static void
WmiNetSetOneText(WMI_NET_ROW *Entry, const WCHAR *Name, const WCHAR *Text)
{
    WCHAR **Texts = malloc(sizeof(*Texts));

    if (!Texts || !(Texts[0] = wcsdup(Text)))
    {
        free(Texts);
        Entry->Failed = TRUE;
        return;
    }
    WmiNetSetTextArray(Entry, Name, Texts, 1);
}

static void
WmiNetHexAddress(const MIB_IF_ROW2 *Row, BOOL Permanent, WCHAR *Text)
{
    const UCHAR *Bytes = Permanent ? Row->PermanentPhysicalAddress : Row->PhysicalAddress;
    ULONG Index, Length = min(Row->PhysicalAddressLength, IF_MAX_PHYS_ADDRESS_LENGTH);

    Text[0] = 0;
    for (Index = 0; Index < Length; Index++)
        swprintf(Text + Index * 2, 3, L"%02X", Bytes[Index]);
}

typedef struct _WMI_NET_DRIVER
{
    WCHAR Component[MAX_DEVICE_ID_LEN];
    WCHAR Device[MAX_DEVICE_ID_LEN];
    WCHAR Version[64];
    WCHAR Provider[256];
    WCHAR Image[MAX_PATH];
    ULONGLONG Date;
} WMI_NET_DRIVER;

static BOOL
WmiNetReadText(HKEY Key, const WCHAR *Name, WCHAR *Text, DWORD Count)
{
    DWORD Size = Count * sizeof(WCHAR);

    assert(Count);
    Text[0] = 0;
    if (RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, Text, &Size))
    {
        Text[0] = 0;
        return FALSE;
    }
    return TRUE;
}

static VOID
WmiNetDriverImage(HDEVINFO Devices, SP_DEVINFO_DATA *Info, WMI_NET_DRIVER *Driver)
{
    WCHAR Service[MAX_PATH], Path[MAX_PATH], Image[MAX_PATH];
    HKEY Key;

    if (!SetupDiGetDeviceRegistryPropertyW(Devices, Info, SPDRP_SERVICE, NULL, (BYTE *)Service, sizeof(Service), NULL))
        return;
    swprintf(Path, ARRAY_SIZE(Path), L"SYSTEM\\CurrentControlSet\\Services\\%s", Service);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key))
        return;
    if (WmiNetReadText(Key, L"ImagePath", Image, ARRAY_SIZE(Image)) && Image[0])
    {
        if (Image[0] == L'\\')
            wcscpy(Driver->Image, Image);
        else
            swprintf(Driver->Image, ARRAY_SIZE(Driver->Image), L"\\SystemRoot\\%s", Image);
    }
    RegCloseKey(Key);
}

static BOOL
WmiNetDriver(const WCHAR *Guid, WMI_NET_DRIVER *Driver)
{
    HDEVINFO Devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    SP_DEVINFO_DATA Info;
    WCHAR Instance[40];
    BOOL Found = FALSE;
    DWORD Index;

    memset(Driver, 0, sizeof(*Driver));
    if (Devices == INVALID_HANDLE_VALUE)
        return FALSE;
    Info.cbSize = sizeof(Info);
    for (Index = 0; !Found && SetupDiEnumDeviceInfo(Devices, Index, &Info); Index++)
    {
        HKEY Key = SetupDiOpenDevRegKey(Devices, &Info, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        DWORD Size = sizeof(Driver->Date);

        if (Key == INVALID_HANDLE_VALUE)
            continue;
        if (WmiNetReadText(Key, L"NetCfgInstanceId", Instance, ARRAY_SIZE(Instance)) && !wcsicmp(Instance, Guid))
        {
            Found = TRUE;
            WmiNetReadText(Key, L"MatchingDeviceId", Driver->Component, ARRAY_SIZE(Driver->Component));
            wcsupr(Driver->Component);
            WmiNetReadText(Key, L"DriverVersion", Driver->Version, ARRAY_SIZE(Driver->Version));
            WmiNetReadText(Key, L"ProviderName", Driver->Provider, ARRAY_SIZE(Driver->Provider));
            if (RegGetValueW(Key, NULL, L"DriverDateData", RRF_RT_REG_BINARY, NULL, &Driver->Date, &Size) ||
                Size != sizeof(Driver->Date))
            {
                Driver->Date = 0;
            }
            if (!SetupDiGetDeviceInstanceIdW(Devices, &Info, Driver->Device, ARRAY_SIZE(Driver->Device), NULL))
                Driver->Device[0] = 0;
            WmiNetDriverImage(Devices, &Info, Driver);
        }
        RegCloseKey(Key);
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Found;
}

static VOID
WmiNetSetDriver(WMI_NET_ROW *Entry, const WCHAR *Guid)
{
    WMI_NET_DRIVER Driver;
    UINT Major = 0, Minor = 0;
    SYSTEMTIME Time;
    FILETIME File;
    WCHAR Text[16];

    if (!WmiNetDriver(Guid, &Driver))
        return;
    if (Driver.Component[0])
        WmiNetSetText(Entry, L"ComponentID", Driver.Component);
    if (Driver.Device[0])
        WmiNetSetText(Entry, L"PnPDeviceID", Driver.Device);
    if (Driver.Provider[0])
        WmiNetSetText(Entry, L"DriverProvider", Driver.Provider);
    if (Driver.Image[0])
        WmiNetSetText(Entry, L"DriverName", Driver.Image);
    if (Driver.Version[0])
    {
        WmiNetSetText(Entry, L"DriverVersionString", Driver.Version);
        if (swscanf(Driver.Version, L"%u.%u", &Major, &Minor) == 2)
        {
            WmiNetSet(Entry, L"MajorDriverVersion", Major);
            WmiNetSet(Entry, L"MinorDriverVersion", Minor);
        }
    }
    File.dwLowDateTime = (DWORD)Driver.Date;
    File.dwHighDateTime = (DWORD)(Driver.Date >> 32);
    if (Driver.Date && FileTimeToSystemTime(&File, &Time))
    {
        swprintf(Text, ARRAY_SIZE(Text), L"%04u-%02u-%02u", Time.wYear, Time.wMonth, Time.wDay);
        WmiNetSetText(Entry, L"DriverDate", Text);
        WmiNetSet(Entry, L"DriverDateData", Driver.Date);
    }
    /* TODO: DriverMajorNdisVersion and DriverMinorNdisVersion need the NDIS version the miniport registered */
}

static enum fill_status
WmiFillNetAdapter(struct table *Table, const struct expr *Condition)
{
    enum fill_status Status = FILL_STATUS_UNFILTERED;
    MIB_IF_TABLE2 *Interfaces;
    WCHAR Guid[40], Text[MAX_PATH], Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = ARRAY_SIZE(Computer);
    WMI_NET_ROW Entry;
    UINT Rows = 0;
    ULONG Index;

    if (!GetComputerNameW(Computer, &Length))
        Computer[0] = 0;
    if (GetIfTable2(&Interfaces))
        return FILL_STATUS_FAILED;
    for (Index = 0; Index < Interfaces->NumEntries; Index++)
    {
        const MIB_IF_ROW2 *Row = &Interfaces->Table[Index];

        if (!Row->InterfaceAndOperStatusFlags.HardwareInterface || Row->InterfaceAndOperStatusFlags.FilterInterface)
            continue;
        if (!WmiNetBeginRow(Table, Rows, &Entry))
        {
            Status = FILL_STATUS_FAILED;
            break;
        }
        StringFromGUID2(&Row->InterfaceGuid, Guid, ARRAY_SIZE(Guid));
        WmiNetSetText(&Entry, L"InstanceID", Guid);
        WmiNetSetText(&Entry, L"DeviceID", Guid);
        WmiNetSetText(&Entry, L"InterfaceGuid", Guid);
        swprintf(Text, ARRAY_SIZE(Text), L"\\Device\\%s", Guid);
        WmiNetSetText(&Entry, L"DeviceName", Text);
        WmiNetSetText(&Entry, L"Name", Row->Alias);
        WmiNetSetText(&Entry, L"CreationClassName", L"MSFT_NetAdapter");
        WmiNetSetText(&Entry, L"SystemCreationClassName", L"CIM_NetworkPort");
        WmiNetSetText(&Entry, L"SystemName", Computer);
        WmiNetSet(&Entry, L"EnabledDefault", 2);
        WmiNetSet(&Entry, L"EnabledState", Row->AdminStatus == NET_IF_ADMIN_STATUS_UP ? 5 : 6);
        WmiNetSet(&Entry, L"RequestedState", 12);
        WmiNetSet(&Entry, L"TransitioningToState", 12);
        WmiNetSet(&Entry, L"Speed", Row->ReceiveLinkSpeed);
        WmiNetSet(&Entry, L"ReceiveLinkSpeed", Row->ReceiveLinkSpeed);
        WmiNetSet(&Entry, L"TransmitLinkSpeed", Row->TransmitLinkSpeed);
        WmiNetSet(&Entry, L"ActiveMaximumTransmissionUnit", Row->Mtu);
        WmiNetSet(&Entry, L"MtuSize", Row->Mtu);
        WmiNetSet(&Entry, L"FullDuplex", Row->MediaConnectState == MediaConnectStateConnected ? -1 : 0);
        WmiNetHexAddress(Row, FALSE, Text);
        WmiNetSetOneText(&Entry, L"NetworkAddresses", Text);
        WmiNetHexAddress(Row, TRUE, Text);
        WmiNetSetText(&Entry, L"PermanentAddress", Text);
        WmiNetSet(&Entry, L"PortNumber", 0);
        WmiNetSet(&Entry, L"AdminLocked", 0);
        WmiNetSet(&Entry, L"ConnectorPresent", Row->InterfaceAndOperStatusFlags.ConnectorPresent ? -1 : 0);
        WmiNetSet(&Entry, L"EndPointInterface", Row->InterfaceAndOperStatusFlags.EndPointInterface ? -1 : 0);
        WmiNetSet(&Entry, L"HardwareInterface", -1);
        WmiNetSet(&Entry, L"Hidden", 0);
        WmiNetSet(&Entry, L"IMFilter", 0);
        WmiNetSet(&Entry, L"iSCSIInterface", 0);
        WmiNetSet(&Entry, L"NotUserRemovable", 0);
        WmiNetSet(&Entry, L"PromiscuousMode", 0);
        WmiNetSet(&Entry, L"Virtual", 0);
        WmiNetSet(&Entry, L"WdmInterface", 0);
        WmiNetSetText(&Entry, L"InterfaceDescription", Row->Description);
        WmiNetSetText(&Entry, L"DriverDescription", Row->Description);
        WmiNetSetDriver(&Entry, Guid);
        WmiNetSet(&Entry, L"InterfaceIndex", Row->InterfaceIndex);
        if (ConvertInterfaceLuidToNameW(&Row->InterfaceLuid, Text, ARRAY_SIZE(Text)) == NO_ERROR)
            WmiNetSetText(&Entry, L"InterfaceName", Text);
        WmiNetSet(&Entry, L"InterfaceAdminStatus", Row->AdminStatus);
        WmiNetSet(&Entry, L"InterfaceOperationalStatus", Row->OperStatus);
        WmiNetSet(&Entry, L"InterfaceType", Row->Type);
        WmiNetSet(&Entry, L"MediaConnectState", Row->MediaConnectState);
        WmiNetSet(&Entry, L"MediaDuplexState", Row->MediaConnectState == MediaConnectStateConnected ? 2 : 0);
        WmiNetSet(&Entry, L"NdisMedium", Row->MediaType);
        WmiNetSet(&Entry, L"NdisPhysicalMedium", Row->PhysicalMediumType);
        WmiNetSet(&Entry, L"NetLuid", Row->InterfaceLuid.Value);
        WmiNetSet(&Entry, L"NetLuidIndex", Row->InterfaceLuid.Info.NetLuidIndex);
        WmiNetSet(&Entry, L"OperationalStatusDownDefaultPortNotAuthenticated", 0);
        WmiNetSet(&Entry, L"OperationalStatusDownInterfacePaused", Row->InterfaceAndOperStatusFlags.Paused ? -1 : 0);
        WmiNetSet(&Entry, L"OperationalStatusDownLowPowerState", Row->InterfaceAndOperStatusFlags.LowPower ? -1 : 0);
        WmiNetSet(&Entry, L"OperationalStatusDownMediaDisconnected",
                  Row->MediaConnectState == MediaConnectStateDisconnected ? -1 : 0);
        /* TODO: HigherLayerInterfaceIndices and LowerLayerInterfaceIndices need GetIfStackTable */
        if (WmiNetEndRow(&Entry, Condition, &Status))
            Rows++;
        else if (Status == FILL_STATUS_FAILED || Status == FILL_STATUS_INVALID_QUERY)
            break;
    }
    FreeMibTable(Interfaces);
    return WmiNetFinish(Table, Rows, Status);
}

struct table WmiNetClasses[WMI_NET_CLASS_COUNT] =
{
    { L"MSFT_DNSClientServerAddress", ARRAY_SIZE(WmiNetColumns_DNSClientServerAddress), WmiNetColumns_DNSClientServerAddress, 0, 0, NULL, WmiFillDNSClientServerAddress },
    { L"MSFT_NetAdapter", ARRAY_SIZE(WmiNetColumns_NetAdapter), WmiNetColumns_NetAdapter, 0, 0, NULL, WmiFillNetAdapter },
    { L"MSFT_NetIPAddress", ARRAY_SIZE(WmiNetColumns_NetIPAddress), WmiNetColumns_NetIPAddress, 0, 0, NULL, WmiFillNetIPAddress },
    { L"MSFT_NetIPInterface", ARRAY_SIZE(WmiNetColumns_NetIPInterface), WmiNetColumns_NetIPInterface, 0, 0, NULL, WmiFillNetIPInterface },
    { L"MSFT_NetNeighbor", ARRAY_SIZE(WmiNetColumns_NetNeighbor), WmiNetColumns_NetNeighbor, 0, 0, NULL, WmiFillNetNeighbor },
    { L"MSFT_NetRoute", ARRAY_SIZE(WmiNetColumns_NetRoute), WmiNetColumns_NetRoute, 0, 0, NULL, WmiFillNetRoute },
    { L"MSFT_NetTCPConnection", ARRAY_SIZE(WmiNetColumns_NetTCPConnection), WmiNetColumns_NetTCPConnection, 0, 0, NULL, WmiFillNetTCPConnection },
    { L"MSFT_NetUDPEndpoint", ARRAY_SIZE(WmiNetColumns_NetUDPEndpoint), WmiNetColumns_NetUDPEndpoint, 0, 0, NULL, WmiFillNetUDPEndpoint },
};
