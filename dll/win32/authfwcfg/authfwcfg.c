/*
 * PROJECT:     LiberNT Firewall NetSh Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     netsh advfirewall context
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <oleauto.h>
#include <netfw.h>
#include <netsh.h>
#include <netsh_undoc.h>

#include "resource.h"

DEFINE_GUID(GUID_AUTHFW_ADVFIREWALL, 0x6a1c4b0e, 0x3f7a, 0x4a55, 0x9b, 0x0d, 0x2c, 0x61, 0x8e, 0x5a, 0x71, 0x33);
DEFINE_GUID(GUID_AUTHFW_FIREWALL, 0x1d8f2a94, 0x70c6, 0x4e1b, 0xa5, 0x42, 0x97, 0x3e, 0x0b, 0x64, 0xd8, 0x20);

#define FIREWALL_POLICY_KEY L"SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\FirewallPolicy\\"
#define ALL_PROFILES (NET_FW_PROFILE2_DOMAIN | NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_PUBLIC)

static const struct
{
    LONG Profile;
    PCWSTR Name;
    PCWSTR Key;
} Profiles[] =
{
    { NET_FW_PROFILE2_DOMAIN, L"Domain", FIREWALL_POLICY_KEY L"DomainProfile" },
    { NET_FW_PROFILE2_PRIVATE, L"Private", FIREWALL_POLICY_KEY L"StandardProfile" },
    { NET_FW_PROFILE2_PUBLIC, L"Public", FIREWALL_POLICY_KEY L"PublicProfile" },
};

static DWORD
Report(HRESULT hr)
{
    if (SUCCEEDED(hr))
        PrintMessage(L"Ok.\n\n");
    else if (hr == E_ACCESSDENIED)
        PrintMessage(L"The requested operation requires elevation.\n\n");
    else
        PrintMessage(L"The operation failed with error 0x%08lx.\n\n", hr);
    return SUCCEEDED(hr) ? ERROR_SUCCESS : ERROR_SUPPRESS_OUTPUT;
}

static HRESULT
OpenPolicy(INetFwPolicy2 **Policy)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
        return hr;
    return CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwPolicy2, (void **)Policy);
}

static HRESULT
SelectProfiles(INetFwPolicy2 *Policy, PCWSTR Command, LONG *Selected)
{
    if (MatchToken(Command, L"allprofiles"))
        *Selected = ALL_PROFILES;
    else if (MatchToken(Command, L"domainprofile"))
        *Selected = NET_FW_PROFILE2_DOMAIN;
    else if (MatchToken(Command, L"privateprofile"))
        *Selected = NET_FW_PROFILE2_PRIVATE;
    else if (MatchToken(Command, L"publicprofile"))
        *Selected = NET_FW_PROFILE2_PUBLIC;
    else
        return INetFwPolicy2_get_CurrentProfileTypes(Policy, Selected);
    return S_OK;
}

static HRESULT
SetFirewallPolicy(INetFwPolicy2 *Policy, NET_FW_PROFILE_TYPE2 Profile, NET_FW_ACTION Inbound,
                  VARIANT_BOOL BlockAll, NET_FW_ACTION Outbound)
{
    HRESULT hr = INetFwPolicy2_put_DefaultInboundAction(Policy, Profile, Inbound);

    if (SUCCEEDED(hr))
        hr = INetFwPolicy2_put_BlockAllInboundTraffic(Policy, Profile, BlockAll);
    if (SUCCEEDED(hr))
        hr = INetFwPolicy2_put_DefaultOutboundAction(Policy, Profile, Outbound);
    return hr;
}

static BOOL
ParsePolicy(PCWSTR Value, NET_FW_ACTION *Inbound, VARIANT_BOOL *BlockAll, NET_FW_ACTION *Outbound)
{
    PCWSTR Comma = wcschr(Value, L',');
    SIZE_T Length;

    if (!Comma)
        return FALSE;
    Length = Comma - Value + 1;

    *Inbound = NET_FW_ACTION_BLOCK;
    *BlockAll = VARIANT_FALSE;
    *Outbound = NET_FW_ACTION_ALLOW;

    if (!_wcsnicmp(Value, L"blockinboundalways,", Length))
        *BlockAll = VARIANT_TRUE;
    else if (!_wcsnicmp(Value, L"allowinbound,", Length))
        *Inbound = NET_FW_ACTION_ALLOW;
    else if (_wcsnicmp(Value, L"blockinbound,", Length))
        return FALSE;

    if (!_wcsicmp(Comma + 1, L"blockoutbound"))
        *Outbound = NET_FW_ACTION_BLOCK;
    else if (_wcsicmp(Comma + 1, L"allowoutbound"))
        return FALSE;
    return TRUE;
}

static LONG
GetLogDword(PCWSTR Key, PCWSTR Name, DWORD Fallback)
{
    DWORD Value, Size = sizeof(Value);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, Key, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS)
        return Fallback;
    return Value;
}

static DWORD
SetLogging(PCWSTR Command, PCWSTR Setting, PCWSTR Value)
{
    PCWSTR Name = NULL;
    INetFwPolicy2 *Policy;
    DWORD Number = 0, Error = ERROR_SUCCESS, Type = REG_DWORD, Size = sizeof(Number);
    const void *Data = &Number;
    LONG Selected;
    UINT32 Index;
    PWSTR End;
    HRESULT hr;

    if (MatchToken(Setting, L"droppedconnections") || MatchToken(Setting, L"allowedconnections"))
    {
        Name = MatchToken(Setting, L"droppedconnections") ? L"LogDroppedPackets" : L"LogSuccessfulConnections";
        if (MatchToken(Value, L"enable"))
            Number = 1;
        else if (!MatchToken(Value, L"disable") && !MatchToken(Value, L"notconfigured"))
            return ERROR_INVALID_SYNTAX;
    }
    else if (MatchToken(Setting, L"maxfilesize"))
    {
        Name = L"LogFileSize";
        Number = wcstoul(Value, &End, 10);
        if (*End || Number < 1 || Number > 32767)
            return ERROR_INVALID_SYNTAX;
    }
    else if (MatchToken(Setting, L"filename"))
    {
        Name = L"LogFilePath";
        Type = REG_EXPAND_SZ;
        Data = Value;
        Size = (DWORD)(wcslen(Value) + 1) * sizeof(WCHAR);
    }
    else
    {
        return ERROR_INVALID_SYNTAX;
    }

    hr = OpenPolicy(&Policy);
    if (FAILED(hr))
        return Report(hr);
    hr = SelectProfiles(Policy, Command, &Selected);
    INetFwPolicy2_Release(Policy);

    for (Index = 0; SUCCEEDED(hr) && Index < ARRAYSIZE(Profiles); Index++)
    {
        WCHAR Key[256];

        if (!(Selected & Profiles[Index].Profile))
            continue;
        _snwprintf(Key, ARRAYSIZE(Key), L"%s\\Logging", Profiles[Index].Key);
        Key[ARRAYSIZE(Key) - 1] = UNICODE_NULL;
        Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, Name, Type, Data, Size);
        if (Error != ERROR_SUCCESS)
            hr = HRESULT_FROM_WIN32(Error);
    }
    return Report(hr);
}

static VOID
ShowLogging(const WCHAR *ProfileName, PCWSTR ProfileKey)
{
    WCHAR Key[256], Path[MAX_PATH];
    DWORD Size = sizeof(Path);

    _snwprintf(Key, ARRAYSIZE(Key), L"%s\\Logging", ProfileKey);
    Key[ARRAYSIZE(Key) - 1] = UNICODE_NULL;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"LogFilePath", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                     NULL, Path, &Size) != ERROR_SUCCESS)
        lstrcpynW(Path, L"%systemroot%\\system32\\LogFiles\\Firewall\\pfirewall.log", ARRAYSIZE(Path));

    PrintMessage(L"\n%s Profile Settings:\n", ProfileName);
    PrintMessage(L"----------------------------------------------------------------------\n");
    PrintMessage(L"LogAllowedConnections                 %s\n",
                 GetLogDword(Key, L"LogSuccessfulConnections", 0) ? L"Enable" : L"Disable");
    PrintMessage(L"LogDroppedConnections                 %s\n",
                 GetLogDword(Key, L"LogDroppedPackets", 0) ? L"Enable" : L"Disable");
    PrintMessage(L"FileName                              %s\n", Path);
    PrintMessage(L"MaxFileSize                           %ld\n", GetLogDword(Key, L"LogFileSize", 4096));
}

static DWORD WINAPI
SetProfileCommand(LPCWSTR Machine, LPWSTR *argv, DWORD Current, DWORD Count, DWORD Flags, LPCVOID Data, BOOL *Done)
{
    NET_FW_ACTION Inbound = NET_FW_ACTION_BLOCK, Outbound = NET_FW_ACTION_ALLOW;
    VARIANT_BOOL State = VARIANT_FALSE, BlockAll = VARIANT_FALSE;
    INetFwPolicy2 *Policy;
    BOOL SetState;
    LONG Selected;
    HRESULT hr;
    UINT32 Index;

    if (Count == Current + 3 && MatchToken(argv[Current], L"logging"))
        return SetLogging(argv[Current - 1], argv[Current + 1], argv[Current + 2]);
    if (Count != Current + 2)
        return ERROR_SHOW_USAGE;

    SetState = MatchToken(argv[Current], L"state");
    if (SetState)
    {
        if (!_wcsicmp(argv[Current + 1], L"on"))
            State = VARIANT_TRUE;
        else if (_wcsicmp(argv[Current + 1], L"off"))
            return ERROR_INVALID_SYNTAX;
    }
    else if (!MatchToken(argv[Current], L"firewallpolicy") ||
             !ParsePolicy(argv[Current + 1], &Inbound, &BlockAll, &Outbound))
    {
        return ERROR_INVALID_SYNTAX;
    }

    hr = OpenPolicy(&Policy);
    if (FAILED(hr))
        return Report(hr);

    hr = SelectProfiles(Policy, argv[Current - 1], &Selected);
    for (Index = 0; SUCCEEDED(hr) && Index < ARRAYSIZE(Profiles); Index++)
    {
        if (!(Selected & Profiles[Index].Profile))
            continue;
        if (SetState)
            hr = INetFwPolicy2_put_FirewallEnabled(Policy, Profiles[Index].Profile, State);
        else
            hr = SetFirewallPolicy(Policy, Profiles[Index].Profile, Inbound, BlockAll, Outbound);
    }

    INetFwPolicy2_Release(Policy);
    return Report(hr);
}

static DWORD WINAPI
ShowProfileCommand(LPCWSTR Machine, LPWSTR *argv, DWORD Current, DWORD Count, DWORD Flags, LPCVOID Data, BOOL *Done)
{
    INetFwPolicy2 *Policy;
    LONG Selected;
    HRESULT hr;
    UINT32 Index;
    BOOL Logging;

    Logging = Count == Current + 1 && MatchToken(argv[Current], L"logging");
    if (Count != Current && !Logging)
        return ERROR_SHOW_USAGE;

    hr = OpenPolicy(&Policy);
    if (FAILED(hr))
        return Report(hr);

    hr = SelectProfiles(Policy, argv[Current - 1], &Selected);
    for (Index = 0; SUCCEEDED(hr) && Index < ARRAYSIZE(Profiles); Index++)
    {
        NET_FW_PROFILE_TYPE2 Profile = Profiles[Index].Profile;
        NET_FW_ACTION Inbound, Outbound;
        VARIANT_BOOL State, BlockAll;

        if (!(Selected & Profile))
            continue;
        if (Logging)
        {
            ShowLogging(Profiles[Index].Name, Profiles[Index].Key);
            continue;
        }

        hr = INetFwPolicy2_get_FirewallEnabled(Policy, Profile, &State);
        if (SUCCEEDED(hr))
            hr = INetFwPolicy2_get_DefaultInboundAction(Policy, Profile, &Inbound);
        if (SUCCEEDED(hr))
            hr = INetFwPolicy2_get_BlockAllInboundTraffic(Policy, Profile, &BlockAll);
        if (SUCCEEDED(hr))
            hr = INetFwPolicy2_get_DefaultOutboundAction(Policy, Profile, &Outbound);
        if (FAILED(hr))
            break;

        PrintMessage(L"\n%s Profile Settings:\n", Profiles[Index].Name);
        PrintMessage(L"----------------------------------------------------------------------\n");
        PrintMessage(L"State                                 %s\n", State ? L"ON" : L"OFF");
        PrintMessage(L"Firewall Policy                       %s,%s\n",
                     BlockAll ? L"BlockInboundAlways" :
                     Inbound == NET_FW_ACTION_BLOCK ? L"BlockInbound" : L"AllowInbound",
                     Outbound == NET_FW_ACTION_BLOCK ? L"BlockOutbound" : L"AllowOutbound");
    }

    INetFwPolicy2_Release(Policy);
    return Report(hr);
}

static DWORD WINAPI
ResetCommand(LPCWSTR Machine, LPWSTR *argv, DWORD Current, DWORD Count, DWORD Flags, LPCVOID Data, BOOL *Done)
{
    INetFwPolicy2 *Policy;
    HRESULT hr;

    if (Count != Current)
        return ERROR_SHOW_USAGE;

    hr = OpenPolicy(&Policy);
    if (SUCCEEDED(hr))
    {
        hr = INetFwPolicy2_RestoreLocalFirewallDefaults(Policy);
        INetFwPolicy2_Release(Policy);
    }
    return Report(hr);
}

static PCWSTR
ArgumentValue(PCWSTR Argument, PCWSTR Name)
{
    SIZE_T Length = wcslen(Name);

    if (_wcsnicmp(Argument, Name, Length) || Argument[Length] != L'=')
        return NULL;
    return Argument + Length + 1;
}

static HRESULT
PutString(INetFwRule *Rule, HRESULT (STDMETHODCALLTYPE *Put)(INetFwRule *, BSTR), PCWSTR Value)
{
    BSTR String;
    HRESULT hr;

    if (!Value)
        return S_OK;
    String = SysAllocString(Value);
    if (!String)
        return E_OUTOFMEMORY;
    hr = Put(Rule, String);
    SysFreeString(String);
    return hr;
}

static BOOL
ParseProtocol(PCWSTR Value, LONG *Protocol)
{
    PWSTR End;

    if (!_wcsicmp(Value, L"tcp"))
        *Protocol = NET_FW_IP_PROTOCOL_TCP;
    else if (!_wcsicmp(Value, L"udp"))
        *Protocol = NET_FW_IP_PROTOCOL_UDP;
    else if (!_wcsicmp(Value, L"any"))
        *Protocol = NET_FW_IP_PROTOCOL_ANY;
    else
    {
        *Protocol = wcstol(Value, &End, 10);
        return *Value && !*End && *Protocol >= 0 && *Protocol <= 255;
    }
    return TRUE;
}

static BOOL
ParseProfiles(PCWSTR Value, LONG *Selected)
{
    *Selected = 0;
    if (!_wcsicmp(Value, L"any"))
    {
        *Selected = ALL_PROFILES;
        return TRUE;
    }

    while (*Value)
    {
        SIZE_T Length = wcscspn(Value, L",");
        UINT32 Index;

        for (Index = 0; Index < ARRAYSIZE(Profiles); Index++)
        {
            if (wcslen(Profiles[Index].Name) == Length && !_wcsnicmp(Value, Profiles[Index].Name, Length))
                break;
        }
        if (Index == ARRAYSIZE(Profiles))
            return FALSE;
        *Selected |= Profiles[Index].Profile;
        Value += Length;
        if (*Value == L',')
            Value++;
    }
    return *Selected != 0;
}

static DWORD WINAPI
AddRuleCommand(LPCWSTR Machine, LPWSTR *argv, DWORD Current, DWORD Count, DWORD Flags, LPCVOID Data, BOOL *Done)
{
    PCWSTR Name = NULL, Program = NULL, LocalPorts = NULL, RemotePorts = NULL;
    PCWSTR LocalAddresses = NULL, RemoteAddresses = NULL, Value;
    LONG Protocol = NET_FW_IP_PROTOCOL_ANY, Selected = ALL_PROFILES;
    NET_FW_RULE_DIRECTION Direction = NET_FW_RULE_DIR_IN;
    NET_FW_ACTION Action = NET_FW_ACTION_ALLOW;
    VARIANT_BOOL Enabled = VARIANT_TRUE;
    BOOL HasDirection = FALSE, HasAction = FALSE;
    INetFwPolicy2 *Policy = NULL;
    INetFwRules *Rules = NULL;
    INetFwRule *Rule = NULL;
    HRESULT hr;

    for (; Current < Count; Current++)
    {
        PCWSTR Argument = argv[Current];

        if ((Value = ArgumentValue(Argument, L"name")))
            Name = Value;
        else if ((Value = ArgumentValue(Argument, L"program")))
            Program = Value;
        else if ((Value = ArgumentValue(Argument, L"localport")))
            LocalPorts = Value;
        else if ((Value = ArgumentValue(Argument, L"remoteport")))
            RemotePorts = Value;
        else if ((Value = ArgumentValue(Argument, L"localip")))
            LocalAddresses = Value;
        else if ((Value = ArgumentValue(Argument, L"remoteip")))
            RemoteAddresses = Value;
        else if ((Value = ArgumentValue(Argument, L"dir")))
        {
            HasDirection = TRUE;
            if (!_wcsicmp(Value, L"out"))
                Direction = NET_FW_RULE_DIR_OUT;
            else if (_wcsicmp(Value, L"in"))
                return ERROR_INVALID_SYNTAX;
        }
        else if ((Value = ArgumentValue(Argument, L"action")))
        {
            HasAction = TRUE;
            if (!_wcsicmp(Value, L"block"))
                Action = NET_FW_ACTION_BLOCK;
            else if (_wcsicmp(Value, L"allow"))
                return ERROR_INVALID_SYNTAX;
        }
        else if ((Value = ArgumentValue(Argument, L"enable")))
        {
            if (!_wcsicmp(Value, L"no"))
                Enabled = VARIANT_FALSE;
            else if (_wcsicmp(Value, L"yes"))
                return ERROR_INVALID_SYNTAX;
        }
        else if ((Value = ArgumentValue(Argument, L"protocol")))
        {
            if (!ParseProtocol(Value, &Protocol))
                return ERROR_INVALID_SYNTAX;
        }
        else if ((Value = ArgumentValue(Argument, L"profile")))
        {
            if (!ParseProfiles(Value, &Selected))
                return ERROR_INVALID_SYNTAX;
        }
        else
            return ERROR_INVALID_SYNTAX;
    }

    if (!Name || !*Name || !HasDirection || !HasAction)
        return ERROR_SHOW_USAGE;

    hr = OpenPolicy(&Policy);
    if (SUCCEEDED(hr))
        hr = INetFwPolicy2_get_Rules(Policy, &Rules);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Rule);
    if (SUCCEEDED(hr))
        hr = PutString(Rule, Rule->lpVtbl->put_Name, Name);
    if (SUCCEEDED(hr))
        hr = INetFwRule_put_Protocol(Rule, Protocol);
    if (SUCCEEDED(hr))
        hr = PutString(Rule, Rule->lpVtbl->put_LocalPorts, LocalPorts);
    if (SUCCEEDED(hr))
        hr = PutString(Rule, Rule->lpVtbl->put_RemotePorts, RemotePorts);
    if (SUCCEEDED(hr))
        hr = PutString(Rule, Rule->lpVtbl->put_LocalAddresses, LocalAddresses);
    if (SUCCEEDED(hr))
        hr = PutString(Rule, Rule->lpVtbl->put_RemoteAddresses, RemoteAddresses);
    if (SUCCEEDED(hr))
        hr = PutString(Rule, Rule->lpVtbl->put_ApplicationName, Program);
    if (SUCCEEDED(hr))
        hr = INetFwRule_put_Direction(Rule, Direction);
    if (SUCCEEDED(hr))
        hr = INetFwRule_put_Action(Rule, Action);
    if (SUCCEEDED(hr))
        hr = INetFwRule_put_Profiles(Rule, Selected);
    if (SUCCEEDED(hr))
        hr = INetFwRule_put_Enabled(Rule, Enabled);
    if (SUCCEEDED(hr))
        hr = INetFwRules_Add(Rules, Rule);

    if (Rule)
        INetFwRule_Release(Rule);
    if (Rules)
        INetFwRules_Release(Rules);
    if (Policy)
        INetFwPolicy2_Release(Policy);
    return Report(hr);
}

static DWORD WINAPI
DeleteRuleCommand(LPCWSTR Machine, LPWSTR *argv, DWORD Current, DWORD Count, DWORD Flags, LPCVOID Data, BOOL *Done)
{
    INetFwPolicy2 *Policy = NULL;
    INetFwRules *Rules = NULL;
    INetFwRule *Rule;
    DWORD Deleted = 0;
    PCWSTR Name;
    BSTR String;
    HRESULT hr;

    if (Count != Current + 1 || !(Name = ArgumentValue(argv[Current], L"name")) || !*Name)
        return ERROR_SHOW_USAGE;

    String = SysAllocString(Name);
    if (!String)
        return Report(E_OUTOFMEMORY);

    hr = OpenPolicy(&Policy);
    if (SUCCEEDED(hr))
        hr = INetFwPolicy2_get_Rules(Policy, &Rules);
    while (SUCCEEDED(hr) && SUCCEEDED(INetFwRules_Item(Rules, String, &Rule)))
    {
        INetFwRule_Release(Rule);
        hr = INetFwRules_Remove(Rules, String);
        if (SUCCEEDED(hr))
            Deleted++;
    }

    SysFreeString(String);
    if (Rules)
        INetFwRules_Release(Rules);
    if (Policy)
        INetFwPolicy2_Release(Policy);

    if (SUCCEEDED(hr) && !Deleted)
    {
        PrintMessage(L"No rules match the specified criteria.\n\n");
        return ERROR_SUPPRESS_OUTPUT;
    }
    if (SUCCEEDED(hr))
        PrintMessage(L"\nDeleted %lu rule(s).\n", Deleted);
    return Report(hr);
}

static void
ShowString(INetFwRule *Rule, HRESULT (STDMETHODCALLTYPE *Get)(INetFwRule *, BSTR *), PCWSTR Label)
{
    BSTR String = NULL;

    if (Get(Rule, &String) == S_OK && String && *String)
        PrintMessage(L"%-38s%s\n", Label, String);
    SysFreeString(String);
}

static BOOL
ShowRule(INetFwRule *Rule, PCWSTR Filter)
{
    NET_FW_RULE_DIRECTION Direction;
    NET_FW_ACTION Action;
    VARIANT_BOOL Enabled;
    LONG Protocol, Selected;
    BSTR Name = NULL;
    WCHAR Text[64] = L"";
    UINT32 Index;
    BOOL Match;

    if (FAILED(INetFwRule_get_Name(Rule, &Name)) || !Name)
        return FALSE;
    Match = !_wcsicmp(Filter, L"all") || !_wcsicmp(Filter, Name);
    if (Match &&
        SUCCEEDED(INetFwRule_get_Enabled(Rule, &Enabled)) &&
        SUCCEEDED(INetFwRule_get_Direction(Rule, &Direction)) &&
        SUCCEEDED(INetFwRule_get_Profiles(Rule, &Selected)) &&
        SUCCEEDED(INetFwRule_get_Protocol(Rule, &Protocol)) &&
        SUCCEEDED(INetFwRule_get_Action(Rule, &Action)))
    {
        for (Index = 0; Index < ARRAYSIZE(Profiles); Index++)
        {
            if (!(Selected & Profiles[Index].Profile))
                continue;
            if (*Text)
                wcscat(Text, L",");
            wcscat(Text, Profiles[Index].Name);
        }

        PrintMessage(L"\nRule Name:                            %s\n", Name);
        PrintMessage(L"----------------------------------------------------------------------\n");
        PrintMessage(L"Enabled:                              %s\n", Enabled ? L"Yes" : L"No");
        PrintMessage(L"Direction:                            %s\n", Direction == NET_FW_RULE_DIR_OUT ? L"Out" : L"In");
        PrintMessage(L"Profiles:                             %s\n", Text);
        ShowString(Rule, Rule->lpVtbl->get_ApplicationName, L"Program:");
        ShowString(Rule, Rule->lpVtbl->get_LocalAddresses, L"LocalIP:");
        ShowString(Rule, Rule->lpVtbl->get_RemoteAddresses, L"RemoteIP:");
        if (Protocol == NET_FW_IP_PROTOCOL_ANY)
            PrintMessage(L"Protocol:                             Any\n");
        else if (Protocol == NET_FW_IP_PROTOCOL_TCP)
            PrintMessage(L"Protocol:                             TCP\n");
        else if (Protocol == NET_FW_IP_PROTOCOL_UDP)
            PrintMessage(L"Protocol:                             UDP\n");
        else
            PrintMessage(L"Protocol:                             %ld\n", Protocol);
        ShowString(Rule, Rule->lpVtbl->get_LocalPorts, L"LocalPort:");
        ShowString(Rule, Rule->lpVtbl->get_RemotePorts, L"RemotePort:");
        PrintMessage(L"Action:                               %s\n",
                     Action == NET_FW_ACTION_BLOCK ? L"Block" : L"Allow");
    }
    SysFreeString(Name);
    return Match;
}

static DWORD WINAPI
ShowRuleCommand(LPCWSTR Machine, LPWSTR *argv, DWORD Current, DWORD Count, DWORD Flags, LPCVOID Data, BOOL *Done)
{
    INetFwPolicy2 *Policy = NULL;
    INetFwRules *Rules = NULL;
    IUnknown *Unknown = NULL;
    IEnumVARIANT *Enum = NULL;
    DWORD Shown = 0;
    PCWSTR Name;
    VARIANT Item;
    ULONG Fetched;
    HRESULT hr;

    if (Count != Current + 1 || !(Name = ArgumentValue(argv[Current], L"name")) || !*Name)
        return ERROR_SHOW_USAGE;

    hr = OpenPolicy(&Policy);
    if (SUCCEEDED(hr))
        hr = INetFwPolicy2_get_Rules(Policy, &Rules);
    if (SUCCEEDED(hr))
        hr = INetFwRules_get__NewEnum(Rules, &Unknown);
    if (SUCCEEDED(hr))
        hr = IUnknown_QueryInterface(Unknown, &IID_IEnumVARIANT, (void **)&Enum);

    VariantInit(&Item);
    while (SUCCEEDED(hr) && IEnumVARIANT_Next(Enum, 1, &Item, &Fetched) == S_OK)
    {
        INetFwRule *Rule;

        if (V_VT(&Item) == VT_DISPATCH &&
            SUCCEEDED(IDispatch_QueryInterface(V_DISPATCH(&Item), &IID_INetFwRule, (void **)&Rule)))
        {
            if (ShowRule(Rule, Name))
                Shown++;
            INetFwRule_Release(Rule);
        }
        VariantClear(&Item);
    }

    if (Enum)
        IEnumVARIANT_Release(Enum);
    if (Unknown)
        IUnknown_Release(Unknown);
    if (Rules)
        INetFwRules_Release(Rules);
    if (Policy)
        INetFwPolicy2_Release(Policy);

    if (SUCCEEDED(hr) && !Shown)
    {
        PrintMessage(L"No rules match the specified criteria.\n\n");
        return ERROR_SUPPRESS_OUTPUT;
    }
    return Report(hr);
}

static CMD_ENTRY TopCommands[] =
{
    { L"reset", ResetCommand, IDS_HLP_RESET, IDS_HLP_RESET_EX, 0 }
};

#define PROFILE_COMMANDS(Handler, Short, Long) \
    { L"allprofiles", Handler, Short, Long, 0 }, \
    { L"domainprofile", Handler, Short, Long, 0 }, \
    { L"privateprofile", Handler, Short, Long, 0 }, \
    { L"publicprofile", Handler, Short, Long, 0 }, \
    { L"currentprofile", Handler, Short, Long, 0 }

static CMD_ENTRY SetCommands[] =
{
    PROFILE_COMMANDS(SetProfileCommand, IDS_HLP_PROFILE_SET, IDS_HLP_PROFILE_SET_EX)
};

static CMD_ENTRY ShowCommands[] =
{
    PROFILE_COMMANDS(ShowProfileCommand, IDS_HLP_PROFILE_SHOW, IDS_HLP_PROFILE_SHOW_EX)
};

static CMD_GROUP_ENTRY ProfileGroups[] =
{
    { L"set", IDS_HLP_SET, ARRAYSIZE(SetCommands), 0, SetCommands, NULL },
    { L"show", IDS_HLP_SHOW, ARRAYSIZE(ShowCommands), 0, ShowCommands, NULL }
};

static CMD_ENTRY AddRuleCommands[] =
{
    { L"rule", AddRuleCommand, IDS_HLP_RULE_ADD, IDS_HLP_RULE_ADD_EX, 0 }
};

static CMD_ENTRY DeleteRuleCommands[] =
{
    { L"rule", DeleteRuleCommand, IDS_HLP_RULE_DELETE, IDS_HLP_RULE_DELETE_EX, 0 }
};

static CMD_ENTRY ShowRuleCommands[] =
{
    { L"rule", ShowRuleCommand, IDS_HLP_RULE_SHOW, IDS_HLP_RULE_SHOW_EX, 0 }
};

static CMD_GROUP_ENTRY RuleGroups[] =
{
    { L"add", IDS_HLP_ADD, ARRAYSIZE(AddRuleCommands), 0, AddRuleCommands, NULL },
    { L"delete", IDS_HLP_DELETE, ARRAYSIZE(DeleteRuleCommands), 0, DeleteRuleCommands, NULL },
    { L"show", IDS_HLP_SHOW, ARRAYSIZE(ShowRuleCommands), 0, ShowRuleCommands, NULL }
};

static DWORD WINAPI
AdvFirewallStart(const GUID *Parent, DWORD Version)
{
    NS_CONTEXT_ATTRIBUTES Context;

    ZeroMemory(&Context, sizeof(Context));
    Context.dwVersion = 1;
    Context.pwszContext = L"advfirewall";
    Context.guidHelper = GUID_AUTHFW_ADVFIREWALL;
    Context.ulNumTopCmds = ARRAYSIZE(TopCommands);
    Context.pTopCmds = TopCommands;
    Context.ulNumGroups = ARRAYSIZE(ProfileGroups);
    Context.pCmdGroups = ProfileGroups;
    return RegisterContext(&Context);
}

static DWORD WINAPI
FirewallStart(const GUID *Parent, DWORD Version)
{
    NS_CONTEXT_ATTRIBUTES Context;

    ZeroMemory(&Context, sizeof(Context));
    Context.dwVersion = 1;
    Context.pwszContext = L"firewall";
    Context.guidHelper = GUID_AUTHFW_FIREWALL;
    Context.ulNumGroups = ARRAYSIZE(RuleGroups);
    Context.pCmdGroups = RuleGroups;
    return RegisterContext(&Context);
}

DWORD WINAPI
InitHelperDll(DWORD Version, PVOID Reserved)
{
    NS_HELPER_ATTRIBUTES Helper;
    DWORD Error;

    ZeroMemory(&Helper, sizeof(Helper));
    Helper.dwVersion = 1;
    Helper.guidHelper = GUID_AUTHFW_ADVFIREWALL;
    Helper.pfnStart = AdvFirewallStart;
    Error = RegisterHelper(NULL, &Helper);
    if (Error != ERROR_SUCCESS)
        return Error;

    Helper.guidHelper = GUID_AUTHFW_FIREWALL;
    Helper.pfnStart = FirewallStart;
    return RegisterHelper(&GUID_AUTHFW_ADVFIREWALL, &Helper);
}
