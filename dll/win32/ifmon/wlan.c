/*
 * PROJECT:     LiberNT Network Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display wireless LAN information
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "precomp.h"
#include "guid.h"
#include "resource.h"

#include <netioapi.h>
#include <wlanapi.h>

static DWORD
ListWlanInterfaces(HANDLE *Client, PWLAN_INTERFACE_INFO_LIST *Interfaces)
{
    DWORD Version, Error;

    Error = WlanOpenHandle(WLAN_API_VERSION_2_0, NULL, &Version, Client);
    if (Error == ERROR_SUCCESS)
    {
        Error = WlanEnumInterfaces(*Client, NULL, Interfaces);
        if (Error != ERROR_SUCCESS)
            WlanCloseHandle(*Client, NULL);
    }
    if (Error == ERROR_SERVICE_NOT_ACTIVE || Error == RPC_S_SERVER_UNAVAILABLE)
    {
        PrintMessageFromModule(hDllInstance, IDS_WLAN_SERVICE_STOPPED);
        return ERROR_SUPPRESS_OUTPUT;
    }
    return Error;
}

static VOID
GetWlanInterfaceRow(const WLAN_INTERFACE_INFO *Interface, MIB_IF_ROW2 *Row)
{
    ZeroMemory(Row, sizeof(*Row));
    if (ConvertInterfaceGuidToLuid(&Interface->InterfaceGuid, &Row->InterfaceLuid) != NO_ERROR ||
        GetIfEntry2(Row) != NO_ERROR)
        ZeroMemory(Row, sizeof(*Row));
}

static PCWSTR
GetWlanInterfaceName(const WLAN_INTERFACE_INFO *Interface, MIB_IF_ROW2 *Row)
{
    GetWlanInterfaceRow(Interface, Row);
    return Row->Alias[0] ? Row->Alias : Interface->strInterfaceDescription;
}

static VOID
PrintWlanInterface(const WLAN_INTERFACE_INFO *Interface)
{
    MIB_IF_ROW2 Row;
    WCHAR Guid[39] = L"";
    PWSTR State;
    UINT StateResource = IDS_WLAN_UNKNOWN_STATE;

    GetWlanInterfaceRow(Interface, &Row);
    StringFromGUID2(&Interface->InterfaceGuid, Guid, ARRAYSIZE(Guid));
    PrintMessageFromModule(hDllInstance, IDS_WLAN_INTERFACE,
                          Row.Alias[0] ? Row.Alias : Interface->strInterfaceDescription,
                          Interface->strInterfaceDescription, Guid);

    if (Row.PhysicalAddressLength == 6)
    {
        const UCHAR *Address = Row.PhysicalAddress;
        PrintMessageFromModule(hDllInstance, IDS_WLAN_PHYSICAL_ADDRESS,
                              Address[0], Address[1], Address[2], Address[3], Address[4], Address[5]);
    }

    if ((UINT)Interface->isState <= wlan_interface_state_authenticating)
        StateResource = IDS_WLAN_STATE_NOT_READY + Interface->isState;
    State = MakeString(hDllInstance, StateResource);
    if (State)
    {
        PrintMessageFromModule(hDllInstance, IDS_WLAN_STATE, State);
        FreeString(State);
    }
}

static DWORD WINAPI
ShowWlanInterfaces(LPCWSTR Machine, LPWSTR *Arguments, DWORD Index, DWORD Count,
                   DWORD Flags, LPCVOID Data, BOOL *Done)
{
    PWLAN_INTERFACE_INFO_LIST Interfaces;
    HANDLE Client;
    DWORD Error, i;

    if (Index != Count)
        return ERROR_SHOW_USAGE;

    Error = ListWlanInterfaces(&Client, &Interfaces);
    if (Error != ERROR_SUCCESS)
        return Error;

    if (!Interfaces->dwNumberOfItems)
        PrintMessageFromModule(hDllInstance, IDS_WLAN_NO_INTERFACE);
    else
        PrintMessageFromModule(hDllInstance, IDS_WLAN_INTERFACE_COUNT, Interfaces->dwNumberOfItems);
    for (i = 0; i < Interfaces->dwNumberOfItems; ++i)
        PrintWlanInterface(&Interfaces->InterfaceInfo[i]);

    WlanFreeMemory(Interfaces);
    WlanCloseHandle(Client, NULL);
    return ERROR_SUCCESS;
}

static VOID
PrintWlanProfileGroup(const WLAN_PROFILE_INFO_LIST *Profiles, BOOL GroupPolicy)
{
    DWORD i;
    BOOL Empty = TRUE;

    PrintMessageFromModule(hDllInstance, GroupPolicy ? IDS_WLAN_GROUP_PROFILES : IDS_WLAN_USER_PROFILES);
    for (i = 0; i < Profiles->dwNumberOfItems; ++i)
    {
        const WLAN_PROFILE_INFO *Profile = &Profiles->ProfileInfo[i];
        UINT Label;

        if (!!(Profile->dwFlags & WLAN_PROFILE_GROUP_POLICY) != GroupPolicy)
            continue;
        Empty = FALSE;
        if (GroupPolicy)
            Label = IDS_WLAN_GROUP_PROFILE;
        else
            Label = (Profile->dwFlags & WLAN_PROFILE_USER) ? IDS_WLAN_CURRENT_USER_PROFILE : IDS_WLAN_ALL_USER_PROFILE;
        PrintMessageFromModule(hDllInstance, Label, Profile->strProfileName);
    }
    if (Empty)
        PrintMessageFromModule(hDllInstance, IDS_WLAN_NO_PROFILES);
}

static DWORD WINAPI
ShowWlanProfiles(LPCWSTR Machine, LPWSTR *Arguments, DWORD Index, DWORD Count,
                 DWORD Flags, LPCVOID Data, BOOL *Done)
{
    static const WCHAR InterfaceTag[] = L"interface=";
    PWLAN_INTERFACE_INFO_LIST Interfaces;
    PCWSTR Wanted = NULL;
    HANDLE Client;
    DWORD Error, i;
    BOOL Found = FALSE;

    if (Index != Count)
    {
        LPCWSTR Argument = Arguments[Index];
        if (Index + 1 != Count || _wcsnicmp(Argument, InterfaceTag, ARRAYSIZE(InterfaceTag) - 1) ||
            !Argument[ARRAYSIZE(InterfaceTag) - 1])
            return ERROR_SHOW_USAGE;
        Wanted = Argument + ARRAYSIZE(InterfaceTag) - 1;
    }

    Error = ListWlanInterfaces(&Client, &Interfaces);
    if (Error != ERROR_SUCCESS)
        return Error;

    for (i = 0; i < Interfaces->dwNumberOfItems; ++i)
    {
        const WLAN_INTERFACE_INFO *Interface = &Interfaces->InterfaceInfo[i];
        PWLAN_PROFILE_INFO_LIST Profiles;
        MIB_IF_ROW2 Row;
        PCWSTR Name;

        Name = GetWlanInterfaceName(Interface, &Row);
        if (Wanted && _wcsicmp(Name, Wanted))
            continue;

        Found = TRUE;
        Error = WlanGetProfileList(Client, &Interface->InterfaceGuid, NULL, &Profiles);
        if (Error != ERROR_SUCCESS)
            break;

        PrintMessageFromModule(hDllInstance, IDS_WLAN_PROFILES_ON_INTERFACE, Name);
        PrintWlanProfileGroup(Profiles, TRUE);
        PrintWlanProfileGroup(Profiles, FALSE);
        WlanFreeMemory(Profiles);
    }
    if (!Found)
        PrintMessageFromModule(hDllInstance, Wanted ? IDS_WLAN_NO_SUCH_INTERFACE : IDS_WLAN_NO_INTERFACE);

    WlanFreeMemory(Interfaces);
    WlanCloseHandle(Client, NULL);
    return Error;
}

static DWORD WINAPI
ShowWlanAutoconfig(LPCWSTR Machine, LPWSTR *Arguments, DWORD Index, DWORD Count,
                   DWORD Flags, LPCVOID Data, BOOL *Done)
{
    PWLAN_INTERFACE_INFO_LIST Interfaces;
    HANDLE Client;
    DWORD Error, i;

    if (Index != Count)
    {
        PrintMessageFromModule(hDllInstance, IDS_WLAN_INVALID_PARAMETERS);
        return ERROR_SHOW_USAGE;
    }

    Error = ListWlanInterfaces(&Client, &Interfaces);
    if (Error != ERROR_SUCCESS)
        return Error;

    PrintMessageFromModule(hDllInstance, IDS_WLAN_SETTINGS_HEADER);
    for (i = 0; i < Interfaces->dwNumberOfItems; ++i)
    {
        const WLAN_INTERFACE_INFO *Interface = &Interfaces->InterfaceInfo[i];
        MIB_IF_ROW2 Row;
        PVOID Value;
        DWORD Size;
        PCWSTR Name;

        Error = WlanQueryInterface(Client, &Interface->InterfaceGuid, wlan_intf_opcode_autoconf_enabled,
                                   NULL, &Size, &Value, NULL);
        if (Error != ERROR_SUCCESS)
            break;
        if (Size != sizeof(BOOL))
            Error = ERROR_INVALID_DATA;
        else
        {
            Name = GetWlanInterfaceName(Interface, &Row);
            PrintMessageFromModule(hDllInstance, *(BOOL *)Value ? IDS_WLAN_AUTOCONFIG_ENABLED :
                                   IDS_WLAN_AUTOCONFIG_DISABLED, Name);
        }
        WlanFreeMemory(Value);
        if (Error != ERROR_SUCCESS)
            break;
    }

    WlanFreeMemory(Interfaces);
    WlanCloseHandle(Client, NULL);
    return Error;
}

static PCWSTR
WlanAuthenticationName(DOT11_AUTH_ALGORITHM Algorithm)
{
    static const PCWSTR Names[] = {
        L"Open", L"Shared", L"WPA-Enterprise", L"WPA-Personal", L"WPA-None",
        L"WPA2-Enterprise", L"WPA2-Personal", L"WPA3-Enterprise 192-bit",
        L"WPA3-Personal", L"OWE", L"WPA3-Enterprise"
    };
    UINT Index = (UINT)Algorithm - DOT11_AUTH_ALGO_80211_OPEN;

    return Index < ARRAYSIZE(Names) ? Names[Index] : L"Unknown";
}

static PCWSTR
WlanCipherName(DOT11_CIPHER_ALGORITHM Algorithm)
{
    switch (Algorithm)
    {
        case DOT11_CIPHER_ALGO_NONE: return L"None";
        case DOT11_CIPHER_ALGO_WEP:
        case DOT11_CIPHER_ALGO_WEP40:
        case DOT11_CIPHER_ALGO_WEP104: return L"WEP";
        case DOT11_CIPHER_ALGO_TKIP: return L"TKIP";
        case DOT11_CIPHER_ALGO_CCMP: return L"CCMP";
        case DOT11_CIPHER_ALGO_CCMP_256: return L"CCMP-256";
        case DOT11_CIPHER_ALGO_GCMP: return L"GCMP";
        case DOT11_CIPHER_ALGO_GCMP_256: return L"GCMP-256";
        default: return L"Unknown";
    }
}

static PCWSTR
WlanRadioTypeName(DOT11_PHY_TYPE Type)
{
    switch (Type)
    {
        case dot11_phy_type_fhss: return L"FHSS";
        case dot11_phy_type_dsss: return L"DSSS";
        case dot11_phy_type_irbaseband: return L"IR";
        case dot11_phy_type_ofdm: return L"802.11a";
        case dot11_phy_type_hrdsss: return L"802.11b";
        case dot11_phy_type_erp: return L"802.11g";
        case dot11_phy_type_ht: return L"802.11n";
        case dot11_phy_type_vht: return L"802.11ac";
        case dot11_phy_type_dmg: return L"802.11ad";
        case dot11_phy_type_he: return L"802.11ax";
        case dot11_phy_type_eht: return L"802.11be";
        default: return L"Unknown";
    }
}

static ULONG
WlanChannelNumber(ULONG Frequency)
{
    ULONG MHz;

    if (Frequency % 1000 != 0)
        return 0;
    MHz = Frequency / 1000;

    if (MHz == 2484)
        return 14;
    if (MHz == 5935)
        return 2;
    if (MHz >= 2412 && MHz <= 2472 && (MHz - 2407) % 5 == 0)
        return (MHz - 2407) / 5;
    if (MHz >= 4910 && MHz <= 4990 && MHz % 5 == 0)
        return (MHz - 4000) / 5;
    if (MHz >= 5005 && MHz <= 5895 && MHz % 5 == 0)
        return (MHz - 5000) / 5;
    if (MHz >= 5955 && MHz <= 7115 && MHz % 5 == 0)
        return (MHz - 5950) / 5;
    if (MHz >= 58320 && MHz <= 69120 && (MHz - 56160) % 2160 == 0)
        return (MHz - 56160) / 2160;
    return 0;
}

static VOID
FormatWlanSsid(const DOT11_SSID *Ssid, WCHAR Text[DOT11_SSID_MAX_LENGTH + 1])
{
    DWORD Count = min(Ssid->uSSIDLength, DOT11_SSID_MAX_LENGTH);
    INT Length = 0, i;

    if (Count)
        Length = MultiByteToWideChar(CP_UTF8, 0, (const CHAR *)Ssid->ucSSID, Count,
                                     Text, DOT11_SSID_MAX_LENGTH);
    for (i = 0; i < Length; ++i)
    {
        if (Text[i] < 0x20 || (Text[i] >= 0x7f && Text[i] <= 0x9f))
            Text[i] = L'?';
    }
    Text[Length] = UNICODE_NULL;
}

static DWORD
PrintWlanAccessPoints(HANDLE Client, const GUID *Interface, const WLAN_AVAILABLE_NETWORK *Network)
{
    const DWORD HeaderSize = FIELD_OFFSET(WLAN_BSS_LIST, wlanBssEntries);
    DOT11_SSID Ssid = Network->dot11Ssid;
    PWLAN_BSS_LIST List;
    DWORD Error, i;

    Error = WlanGetNetworkBssList(Client, Interface, &Ssid, Network->dot11BssType,
                                  Network->bSecurityEnabled, NULL, &List);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (List->dwTotalSize < HeaderSize ||
        List->dwNumberOfItems > (List->dwTotalSize - HeaderSize) / sizeof(WLAN_BSS_ENTRY))
    {
        WlanFreeMemory(List);
        return ERROR_INVALID_DATA;
    }
    for (i = 0; i < List->dwNumberOfItems; ++i)
    {
        const WLAN_BSS_ENTRY *Bss = &List->wlanBssEntries[i];
        const UCHAR *Address = Bss->dot11Bssid;
        ULONG Channel = WlanChannelNumber(Bss->ulChCenterFrequency);

        PrintMessageFromModule(hDllInstance, IDS_WLAN_BSSID_ENTRY, i + 1, Address[0], Address[1],
                               Address[2], Address[3], Address[4], Address[5]);
        PrintMessageFromModule(hDllInstance, IDS_WLAN_BSSID_DETAILS, Bss->uLinkQuality,
                               WlanRadioTypeName(Bss->dot11BssPhyType));
        if (Channel)
            PrintMessageFromModule(hDllInstance, IDS_WLAN_BSSID_CHANNEL, Channel);
        else if (Bss->ulChCenterFrequency)
            PrintMessageFromModule(hDllInstance, IDS_WLAN_BSSID_FREQUENCY, Bss->ulChCenterFrequency);
    }

    WlanFreeMemory(List);
    return ERROR_SUCCESS;
}

static DWORD
PrintWlanNetworks(HANDLE Client, const WLAN_INTERFACE_INFO *Interface, PCWSTR Name, BOOL Detailed)
{
    PWLAN_AVAILABLE_NETWORK_LIST List;
    DWORD Error, i;

    Error = WlanGetAvailableNetworkList(Client, &Interface->InterfaceGuid, 0, NULL, &List);
    if (Error != ERROR_SUCCESS)
        return Error;

    PrintMessageFromModule(hDllInstance, IDS_WLAN_NETWORKS_INTERFACE, Name, List->dwNumberOfItems);
    for (i = 0; i < List->dwNumberOfItems; ++i)
    {
        const WLAN_AVAILABLE_NETWORK *Network = &List->Network[i];
        WCHAR NameText[DOT11_SSID_MAX_LENGTH + 1];
        UINT TypeId = IDS_WLAN_NETWORK_UNKNOWN;
        PWSTR Type;

        FormatWlanSsid(&Network->dot11Ssid, NameText);
        if (Network->dot11BssType == dot11_BSS_type_infrastructure)
            TypeId = IDS_WLAN_NETWORK_INFRASTRUCTURE;
        else if (Network->dot11BssType == dot11_BSS_type_independent)
            TypeId = IDS_WLAN_NETWORK_ADHOC;
        Type = MakeString(hDllInstance, TypeId);
        if (!Type)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        PrintMessageFromModule(hDllInstance, IDS_WLAN_NETWORK_ENTRY, i + 1, NameText, Type,
                               WlanAuthenticationName(Network->dot11DefaultAuthAlgorithm),
                               WlanCipherName(Network->dot11DefaultCipherAlgorithm));
        FreeString(Type);

        if (Detailed)
        {
            Error = PrintWlanAccessPoints(Client, &Interface->InterfaceGuid, Network);
            if (Error != ERROR_SUCCESS)
                break;
        }
    }

    WlanFreeMemory(List);
    return Error;
}

static BOOL
ParseWlanNetworkOptions(LPWSTR *Arguments, DWORD Index, DWORD Count, PCWSTR *Interface, BOOL *Detailed)
{
    static const WCHAR InterfaceTag[] = L"interface=";
    static const WCHAR ModeTag[] = L"mode=";
    PCWSTR Mode = NULL;

    for (; Index < Count; ++Index)
    {
        PWSTR Argument = Arguments[Index];
        PWSTR Equals = wcschr(Argument, L'=');

        if (!_wcsnicmp(Argument, InterfaceTag, ARRAYSIZE(InterfaceTag) - 1))
        {
            if (*Interface)
                return FALSE;
            *Interface = Argument + ARRAYSIZE(InterfaceTag) - 1;
        }
        else if (!Equals || !_wcsnicmp(Argument, ModeTag, ARRAYSIZE(ModeTag) - 1))
        {
            if (Mode)
                return FALSE;
            Mode = Equals ? Equals + 1 : Argument;
        }
        else
        {
            *Equals = UNICODE_NULL;
            PrintMessageFromModule(hDllInstance, IDS_WLAN_INVALID_ARGUMENT, Argument);
            *Equals = L'=';
            return FALSE;
        }
    }
    if (!Mode)
        return TRUE;
    if (!_wcsicmp(Mode, L"bssid"))
        *Detailed = TRUE;
    else if (_wcsicmp(Mode, L"ssid"))
        return FALSE;
    return TRUE;
}

static DWORD WINAPI
ShowWlanNetworks(LPCWSTR Machine, LPWSTR *Arguments, DWORD Index, DWORD Count,
                 DWORD Flags, LPCVOID Data, BOOL *Done)
{
    PWLAN_INTERFACE_INFO_LIST Interfaces;
    PCWSTR Wanted = NULL;
    HANDLE Client;
    DWORD Error, i;
    BOOL Detailed = FALSE, Found = FALSE;

    if (!ParseWlanNetworkOptions(Arguments, Index, Count, &Wanted, &Detailed))
    {
        PrintMessageFromModule(hDllInstance, IDS_WLAN_INVALID_PARAMETERS);
        return ERROR_SHOW_USAGE;
    }

    Error = ListWlanInterfaces(&Client, &Interfaces);
    if (Error != ERROR_SUCCESS)
        return Error;

    for (i = 0; i < Interfaces->dwNumberOfItems; ++i)
    {
        const WLAN_INTERFACE_INFO *Interface = &Interfaces->InterfaceInfo[i];
        MIB_IF_ROW2 Row;
        PCWSTR Name = GetWlanInterfaceName(Interface, &Row);

        if (Wanted && _wcsicmp(Name, Wanted))
            continue;
        Found = TRUE;
        Error = PrintWlanNetworks(Client, Interface, Name, Detailed);
        if (Error != ERROR_SUCCESS)
            break;
    }
    if (!Found)
        PrintMessageFromModule(hDllInstance, Wanted ? IDS_WLAN_NO_SUCH_INTERFACE : IDS_WLAN_NO_INTERFACE);

    WlanFreeMemory(Interfaces);
    WlanCloseHandle(Client, NULL);
    return Error;
}

static CMD_ENTRY WlanShowCommands[] =
{
    {L"autoconfig", ShowWlanAutoconfig, IDS_HLP_WLAN_SHOW_AUTOCONFIG, IDS_HLP_WLAN_SHOW_AUTOCONFIG_EX, 0},
    {L"interfaces", ShowWlanInterfaces, IDS_HLP_WLAN_SHOW_INTERFACES, IDS_HLP_WLAN_SHOW_INTERFACES_EX, 0},
    {L"networks", ShowWlanNetworks, IDS_HLP_WLAN_SHOW_NETWORKS, IDS_HLP_WLAN_SHOW_NETWORKS_EX, 0},
    {L"profiles", ShowWlanProfiles, IDS_HLP_WLAN_SHOW_PROFILES, IDS_HLP_WLAN_SHOW_PROFILES_EX, 0}
};

static CMD_GROUP_ENTRY WlanGroups[] =
{
    {L"show", IDS_HLP_WLAN_SHOW, ARRAYSIZE(WlanShowCommands), 0, WlanShowCommands, NULL}
};

static DWORD WINAPI
StartWlanHelper(const GUID *Parent, DWORD Version)
{
    NS_CONTEXT_ATTRIBUTES Context = {0};

    Context.dwVersion = 1;
    Context.pwszContext = L"wlan";
    Context.guidHelper = GUID_IFMON_WLAN;
    Context.dwFlags = CMD_FLAG_LOCAL;
    Context.ulNumGroups = ARRAYSIZE(WlanGroups);
    Context.pCmdGroups = WlanGroups;
    return RegisterContext(&Context);
}

DWORD WINAPI
RegisterWlanHelper(VOID)
{
    NS_HELPER_ATTRIBUTES Helper = {0};

    Helper.dwVersion = 1;
    Helper.guidHelper = GUID_IFMON_WLAN;
    Helper.pfnStart = StartWlanHelper;
    return RegisterHelper(NULL, &Helper);
}
