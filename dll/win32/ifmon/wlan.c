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

        GetWlanInterfaceRow(Interface, &Row);
        Name = Row.Alias[0] ? Row.Alias : Interface->strInterfaceDescription;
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

static CMD_ENTRY WlanShowCommands[] =
{
    {L"interfaces", ShowWlanInterfaces, IDS_HLP_WLAN_SHOW_INTERFACES, IDS_HLP_WLAN_SHOW_INTERFACES_EX, 0},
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
