/*
 * PROJECT:     LiberNT Windows Firewall service
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Load firewall rules and translate them into WFP filters
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <winsock2.h>
#include <windows.h>
#include <initguid.h>
#include <fwpmu.h>
#include <fwpmk.h>

#include "mpssvc_policy.h"

#define MPS_WEIGHT_DEFAULT 0
#define MPS_WEIGHT_ALLOW 1
#define MPS_WEIGHT_BLOCK 2
#define MPS_WEIGHT_LOOPBACK 15

DWORD
MpsApplyFirewallRule(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ const MPS_FIREWALL_RULE *Rule)
{
    FWPM_FILTER0 Filter;
    FWPM_FILTER_CONDITION0 Conditions[4 + 2 * MPS_MAX_ADDRESSES + MPS_MAX_INTERFACES];
    FWP_RANGE0 LocalRange, RemoteRange;
    FWP_V4_ADDR_AND_MASK LocalV4[MPS_MAX_ADDRESSES], RemoteV4[MPS_MAX_ADDRESSES];
    FWP_BYTE_BLOB *AppId = NULL;
    UINT32 LocalCount, RemoteCount, LocalIndex, RemoteIndex;
    UINT32 ConditionCount, Index;
    DWORD Error;

    if (Engine == NULL || SubLayerKey == NULL || Rule == NULL)
        return ERROR_INVALID_PARAMETER;

    if (!Rule->Active)
        return ERROR_SUCCESS;

    if (Rule->Unsupported ||
        Rule->Action == MpsRuleActionBypass ||
        Rule->LocalPortCount > MPS_MAX_PORTS ||
        Rule->RemotePortCount > MPS_MAX_PORTS ||
        Rule->LocalAddressCount > MPS_MAX_ADDRESSES ||
        Rule->RemoteAddressCount > MPS_MAX_ADDRESSES ||
        Rule->InterfaceCount > MPS_MAX_INTERFACES ||
        (Rule->Protocol != 256 && Rule->Protocol > 255) ||
        ((Rule->LocalPortCount != 0 || Rule->RemotePortCount != 0) &&
         Rule->Protocol != 6 && Rule->Protocol != 17))
        return ERROR_NOT_SUPPORTED;

    Error = ERROR_SUCCESS;
    if (Rule->HasApplication)
    {
        WCHAR ExpandedApp[MPS_MAX_APP_PATH];
        DWORD ExpandedLength;

        ExpandedLength = ExpandEnvironmentStringsW(Rule->Application,
                                                   ExpandedApp,
                                                   ARRAYSIZE(ExpandedApp));
        if (ExpandedLength == 0 || ExpandedLength > ARRAYSIZE(ExpandedApp))
            return ERROR_NOT_SUPPORTED;

        Error = FwpmGetAppIdFromFileName0(ExpandedApp, &AppId);
        if (Error != ERROR_SUCCESS)
            return ERROR_NOT_SUPPORTED;
    }

    ZeroMemory(&Filter, sizeof(Filter));
    ZeroMemory(Conditions, sizeof(Conditions));
    Filter.displayData.name = L"LiberNT firewall rule";
    Filter.layerKey = Rule->Inbound ? FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4 :
                                      FWPM_LAYER_ALE_AUTH_CONNECT_V4;
    Filter.subLayerKey = *SubLayerKey;
    Filter.action.type = Rule->Action == MpsRuleActionBlock ? FWP_ACTION_BLOCK :
                                                              FWP_ACTION_PERMIT;
    Filter.weight.type = FWP_UINT8;
    Filter.weight.uint8 = Rule->Action == MpsRuleActionBlock ? MPS_WEIGHT_BLOCK : MPS_WEIGHT_ALLOW;
    Filter.filterCondition = Conditions;

    ConditionCount = 0;
    if (Rule->Protocol != 256)
    {
        Conditions[ConditionCount].fieldKey = FWPM_CONDITION_IP_PROTOCOL;
        Conditions[ConditionCount].matchType = FWP_MATCH_EQUAL;
        Conditions[ConditionCount].conditionValue.type = FWP_UINT8;
        Conditions[ConditionCount].conditionValue.uint8 = (UINT8)Rule->Protocol;
        ConditionCount++;
    }

    if (Rule->HasApplication)
    {
        Conditions[ConditionCount].fieldKey = FWPM_CONDITION_ALE_APP_ID;
        Conditions[ConditionCount].matchType = FWP_MATCH_EQUAL;
        Conditions[ConditionCount].conditionValue.type = FWP_BYTE_BLOB_TYPE;
        Conditions[ConditionCount].conditionValue.byteBlob = AppId;
        ConditionCount++;
    }

    for (Index = 0; Index < Rule->LocalAddressCount; Index++)
    {
        Conditions[ConditionCount].fieldKey = FWPM_CONDITION_IP_LOCAL_ADDRESS;
        Conditions[ConditionCount].matchType = FWP_MATCH_EQUAL;
        if (Rule->LocalAddresses[Index].Mask == 0xFFFFFFFF)
        {
            Conditions[ConditionCount].conditionValue.type = FWP_UINT32;
            Conditions[ConditionCount].conditionValue.uint32 = Rule->LocalAddresses[Index].Address;
        }
        else
        {
            LocalV4[Index].addr = Rule->LocalAddresses[Index].Address;
            LocalV4[Index].mask = Rule->LocalAddresses[Index].Mask;
            Conditions[ConditionCount].conditionValue.type = FWP_V4_ADDR_MASK;
            Conditions[ConditionCount].conditionValue.v4AddrMask = &LocalV4[Index];
        }
        ConditionCount++;
    }

    for (Index = 0; Index < Rule->RemoteAddressCount; Index++)
    {
        Conditions[ConditionCount].fieldKey = FWPM_CONDITION_IP_REMOTE_ADDRESS;
        Conditions[ConditionCount].matchType = FWP_MATCH_EQUAL;
        if (Rule->RemoteAddresses[Index].Mask == 0xFFFFFFFF)
        {
            Conditions[ConditionCount].conditionValue.type = FWP_UINT32;
            Conditions[ConditionCount].conditionValue.uint32 = Rule->RemoteAddresses[Index].Address;
        }
        else
        {
            RemoteV4[Index].addr = Rule->RemoteAddresses[Index].Address;
            RemoteV4[Index].mask = Rule->RemoteAddresses[Index].Mask;
            Conditions[ConditionCount].conditionValue.type = FWP_V4_ADDR_MASK;
            Conditions[ConditionCount].conditionValue.v4AddrMask = &RemoteV4[Index];
        }
        ConditionCount++;
    }

    for (Index = 0; Index < Rule->InterfaceCount; Index++)
    {
        Conditions[ConditionCount].fieldKey = FWPM_CONDITION_INTERFACE_INDEX;
        Conditions[ConditionCount].matchType = FWP_MATCH_EQUAL;
        Conditions[ConditionCount].conditionValue.type = FWP_UINT32;
        Conditions[ConditionCount].conditionValue.uint32 = Rule->Interfaces[Index];
        ConditionCount++;
    }

    Filter.numFilterConditions = ConditionCount;
    LocalCount = Rule->LocalPortCount == 0 ? 1 : Rule->LocalPortCount;
    RemoteCount = Rule->RemotePortCount == 0 ? 1 : Rule->RemotePortCount;

    if (LocalCount * RemoteCount > 64)
    {
        Error = ERROR_NOT_SUPPORTED;
        goto Exit;
    }

    for (LocalIndex = 0; LocalIndex < LocalCount; LocalIndex++)
    {
        for (RemoteIndex = 0; RemoteIndex < RemoteCount; RemoteIndex++)
        {
            UINT32 PortCondition = ConditionCount;
            UINT64 Id;

            if (Rule->LocalPortCount != 0)
            {
                Conditions[PortCondition].fieldKey = FWPM_CONDITION_IP_LOCAL_PORT;
                Conditions[PortCondition].matchType = FWP_MATCH_RANGE;
                Conditions[PortCondition].conditionValue.type = FWP_RANGE_TYPE;
                Conditions[PortCondition].conditionValue.rangeValue = &LocalRange;
                LocalRange.valueLow.type = FWP_UINT16;
                LocalRange.valueLow.uint16 = Rule->LocalPorts[LocalIndex].First;
                LocalRange.valueHigh.type = FWP_UINT16;
                LocalRange.valueHigh.uint16 = Rule->LocalPorts[LocalIndex].Last;
                PortCondition++;
            }

            if (Rule->RemotePortCount != 0)
            {
                Conditions[PortCondition].fieldKey = FWPM_CONDITION_IP_REMOTE_PORT;
                Conditions[PortCondition].matchType = FWP_MATCH_RANGE;
                Conditions[PortCondition].conditionValue.type = FWP_RANGE_TYPE;
                Conditions[PortCondition].conditionValue.rangeValue = &RemoteRange;
                RemoteRange.valueLow.type = FWP_UINT16;
                RemoteRange.valueLow.uint16 = Rule->RemotePorts[RemoteIndex].First;
                RemoteRange.valueHigh.type = FWP_UINT16;
                RemoteRange.valueHigh.uint16 = Rule->RemotePorts[RemoteIndex].Last;
                PortCondition++;
            }

            Filter.numFilterConditions = PortCondition;
            Error = FwpmFilterAdd0(Engine, &Filter, NULL, &Id);
            if (Error != ERROR_SUCCESS)
                goto Exit;

            if (Rule->LocalAddressCount == 0 && Rule->RemoteAddressCount == 0)
            {
                FWPM_FILTER0 Filter6 = Filter;

                Filter6.layerKey = Rule->Inbound ? FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6 :
                                                   FWPM_LAYER_ALE_AUTH_CONNECT_V6;
                Error = FwpmFilterAdd0(Engine, &Filter6, NULL, &Id);
                if (Error != ERROR_SUCCESS)
                    goto Exit;
            }
        }
    }

Exit:
    if (AppId != NULL)
        FwpmFreeMemory0((void **)&AppId);
    return Error;
}

DWORD
MpsAddFirewallSubLayer(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey)
{
    FWPM_SUBLAYER0 SubLayer;
    DWORD Error;

    if (Engine == NULL || SubLayerKey == NULL)
        return ERROR_INVALID_PARAMETER;

    ZeroMemory(&SubLayer, sizeof(SubLayer));
    SubLayer.subLayerKey = *SubLayerKey;
    SubLayer.displayData.name = L"Windows Defender Firewall Sublayer";
    SubLayer.weight = 0x8000;
    Error = FwpmSubLayerAdd0(Engine, &SubLayer, NULL);
    if (Error == (DWORD)FWP_E_ALREADY_EXISTS)
        Error = ERROR_SUCCESS;

    return Error;
}

DWORD
MpsAddLoopbackPermit(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey)
{
    FWPM_FILTER0 Filter;
    FWPM_FILTER_CONDITION0 Condition;
    UINT64 Id;
    DWORD Error;

    if (Engine == NULL || SubLayerKey == NULL)
        return ERROR_INVALID_PARAMETER;

    ZeroMemory(&Condition, sizeof(Condition));
    Condition.fieldKey = FWPM_CONDITION_FLAGS;
    Condition.matchType = FWP_MATCH_FLAGS_ALL_SET;
    Condition.conditionValue.type = FWP_UINT32;
    Condition.conditionValue.uint32 = FWP_CONDITION_FLAG_IS_LOOPBACK;

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.displayData.name = L"LiberNT firewall loopback";
    Filter.subLayerKey = *SubLayerKey;
    Filter.action.type = FWP_ACTION_PERMIT;
    Filter.weight.type = FWP_UINT8;
    Filter.weight.uint8 = MPS_WEIGHT_LOOPBACK;
    Filter.numFilterConditions = 1;
    Filter.filterCondition = &Condition;

    {
        const GUID *const Layers[] =
        {
            &FWPM_LAYER_ALE_AUTH_CONNECT_V4, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4,
            &FWPM_LAYER_ALE_AUTH_CONNECT_V6, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6
        };
        UINT32 Index;

        Error = ERROR_SUCCESS;
        for (Index = 0; Error == ERROR_SUCCESS && Index < ARRAYSIZE(Layers); Index++)
        {
            Filter.layerKey = *Layers[Index];
            Error = FwpmFilterAdd0(Engine, &Filter, NULL, &Id);
        }
    }
    return Error;
}

ULONG
MpsSelectInterfaces(
    _In_ ULONG RuleProfiles,
    _In_ ULONG ActiveProfiles,
    _In_opt_ const MPS_INTERFACES *Interfaces,
    _Out_writes_(MPS_MAX_INTERFACES) ULONG *Indexes,
    _Out_ BOOL *Restrict)
{
    ULONG Index, Count = 0;

    *Restrict = (ActiveProfiles & ~RuleProfiles) != 0;
    if (!*Restrict || Interfaces == NULL)
        return 0;
    for (Index = 0; Index < min(Interfaces->Count, MPS_MAX_INTERFACES); Index++)
    {
        if (Interfaces->Entries[Index].Profile & RuleProfiles & ActiveProfiles)
            Indexes[Count++] = Interfaces->Entries[Index].Index;
    }
    return Count;
}

static DWORD
MpsLoadRules(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ HKEY Key,
    _In_ ULONG Profiles,
    _In_opt_ const MPS_INTERFACES *Interfaces,
    _In_ ULONG Enabled,
    _In_ ULONG BlockAll)
{
    DWORD Error;
    DWORD ValueCount = 0;
    DWORD Index;

    if (Engine == NULL || SubLayerKey == NULL || Key == NULL)
        return ERROR_INVALID_PARAMETER;

    Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &ValueCount, NULL, NULL, NULL, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (ValueCount > 4096)
        return ERROR_BUFFER_OVERFLOW;

    Error = FwpmTransactionBegin0(Engine, 0);
    if (Error != ERROR_SUCCESS)
        return Error;

    for (Index = 0; Index < ValueCount; Index++)
    {
        WCHAR ValueName[128];
        WCHAR Text[MPS_MAX_RULE_CHARS + 1];
        DWORD NameLength = ARRAYSIZE(ValueName);
        DWORD DataSize = sizeof(Text);
        DWORD Type;
        SIZE_T CharacterCount, CharacterIndex;
        MPS_FIREWALL_RULE Rule;
        DWORD RuleError;

        Error = RegEnumValueW(Key, Index, ValueName, &NameLength, NULL, &Type, (LPBYTE)Text, &DataSize);
        if (Error == ERROR_NO_MORE_ITEMS)
        {
            Error = ERROR_SUCCESS;
            break;
        }
        if (Error == ERROR_MORE_DATA)
        {
            Error = ERROR_SUCCESS;
            continue;
        }
        if (Error != ERROR_SUCCESS)
            break;
        if (Type != REG_SZ || DataSize < sizeof(WCHAR) ||
            DataSize > sizeof(Text) || (DataSize % sizeof(WCHAR)) != 0)
            continue;

        CharacterCount = DataSize / sizeof(WCHAR);
        if (Text[CharacterCount - 1] != UNICODE_NULL)
            continue;
        for (CharacterIndex = 0; CharacterIndex + 1 < CharacterCount; CharacterIndex++)
        {
            if (Text[CharacterIndex] == UNICODE_NULL)
                break;
        }
        if (CharacterIndex + 1 < CharacterCount)
            continue;

        RuleError = MpsParseFirewallRule(Text, CharacterCount - 1, &Rule);
        if (RuleError != ERROR_SUCCESS)
            continue;
        if (Profiles == 0 && Rule.ProfileMask != 7)
            continue;
        if (Profiles != 0)
        {
            ULONG Mask = Rule.ProfileMask & Enabled;
            BOOL Restrict;

            if (Rule.Inbound && Rule.Action == MpsRuleActionAllow)
                Mask &= ~BlockAll;
            if (Mask == 0)
                continue;
            Rule.InterfaceCount = MpsSelectInterfaces(Mask, Profiles, Interfaces, Rule.Interfaces, &Restrict);
            if (Restrict && Rule.InterfaceCount == 0)
                continue;
        }
        RuleError = MpsApplyFirewallRule(Engine, SubLayerKey, &Rule);
        if (RuleError != ERROR_SUCCESS && RuleError != ERROR_NOT_SUPPORTED)
        {
            Error = RuleError;
            break;
        }
    }

    if (Error == ERROR_SUCCESS)
        Error = FwpmTransactionCommit0(Engine);
    if (Error != ERROR_SUCCESS)
        FwpmTransactionAbort0(Engine);

    return Error;
}

DWORD
MpsLoadFirewallRulesFromKey(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ HKEY Key)
{
    return MpsLoadRules(Engine, SubLayerKey, Key, 0, NULL, 0, 0);
}

static DWORD
MpsGetProfileValue(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Profile,
    _In_ PCWSTR Name,
    _In_ DWORD Default)
{
    DWORD Value;
    DWORD Size = sizeof(Value);

    if (RegGetValueW(PolicyKey, Profile, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS)
        return Default;
    return Value;
}

static DWORD
MpsAddDefaultBlock(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ const GUID *LayerKey)
{
    FWPM_FILTER0 Filter;
    UINT64 Id;

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.displayData.name = L"LiberNT firewall default action";
    Filter.layerKey = *LayerKey;
    Filter.subLayerKey = *SubLayerKey;
    Filter.action.type = FWP_ACTION_BLOCK;
    Filter.weight.type = FWP_UINT8;
    Filter.weight.uint8 = MPS_WEIGHT_DEFAULT;
    return FwpmFilterAdd0(Engine, &Filter, NULL, &Id);
}

static DWORD
MpsAddDefaultAction(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ const GUID *LayerKey,
    _In_ ULONG Blocking,
    _In_ ULONG Profiles,
    _In_opt_ const MPS_INTERFACES *Interfaces)
{
    FWPM_FILTER_CONDITION0 Conditions[MPS_MAX_INTERFACES];
    ULONG Indexes[MPS_MAX_INTERFACES];
    FWPM_FILTER0 Filter;
    ULONG Count, Index;
    BOOL Restrict;
    UINT64 Id;
    DWORD Error;

    if (Blocking == 0)
        return ERROR_SUCCESS;
    Error = MpsAddDefaultBlock(Engine, SubLayerKey, LayerKey);
    if (Error != ERROR_SUCCESS || (Profiles & ~Blocking) == 0)
        return Error;
    Count = MpsSelectInterfaces(Profiles & ~Blocking, Profiles, Interfaces, Indexes, &Restrict);
    if (Count == 0)
        return ERROR_SUCCESS;

    ZeroMemory(Conditions, sizeof(Conditions));
    for (Index = 0; Index < Count; Index++)
    {
        Conditions[Index].fieldKey = FWPM_CONDITION_INTERFACE_INDEX;
        Conditions[Index].matchType = FWP_MATCH_EQUAL;
        Conditions[Index].conditionValue.type = FWP_UINT32;
        Conditions[Index].conditionValue.uint32 = Indexes[Index];
    }
    ZeroMemory(&Filter, sizeof(Filter));
    Filter.displayData.name = L"LiberNT firewall default allow";
    Filter.layerKey = *LayerKey;
    Filter.subLayerKey = *SubLayerKey;
    Filter.action.type = FWP_ACTION_PERMIT;
    Filter.weight.type = FWP_UINT8;
    Filter.weight.uint8 = MPS_WEIGHT_ALLOW;
    Filter.numFilterConditions = Count;
    Filter.filterCondition = Conditions;
    return FwpmFilterAdd0(Engine, &Filter, NULL, &Id);
}

static DWORD
MpsAddDhcpPermit(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ const GUID *LayerKey,
    _In_ UINT16 ClientPort,
    _In_ UINT16 ServerPort)
{
    FWPM_FILTER0 Filter;
    FWPM_FILTER_CONDITION0 Conditions[3];
    UINT64 Id;

    ZeroMemory(Conditions, sizeof(Conditions));
    Conditions[0].fieldKey = FWPM_CONDITION_IP_PROTOCOL;
    Conditions[0].matchType = FWP_MATCH_EQUAL;
    Conditions[0].conditionValue.type = FWP_UINT8;
    Conditions[0].conditionValue.uint8 = IPPROTO_UDP;
    Conditions[1].fieldKey = FWPM_CONDITION_IP_LOCAL_PORT;
    Conditions[1].matchType = FWP_MATCH_EQUAL;
    Conditions[1].conditionValue.type = FWP_UINT16;
    Conditions[1].conditionValue.uint16 = ClientPort;
    Conditions[2].fieldKey = FWPM_CONDITION_IP_REMOTE_PORT;
    Conditions[2].matchType = FWP_MATCH_EQUAL;
    Conditions[2].conditionValue.type = FWP_UINT16;
    Conditions[2].conditionValue.uint16 = ServerPort;

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.displayData.name = L"LiberNT firewall DHCP";
    Filter.layerKey = *LayerKey;
    Filter.subLayerKey = *SubLayerKey;
    Filter.action.type = FWP_ACTION_PERMIT;
    Filter.weight.type = FWP_UINT8;
    Filter.weight.uint8 = MPS_WEIGHT_ALLOW;
    Filter.numFilterConditions = ARRAYSIZE(Conditions);
    Filter.filterCondition = Conditions;
    return FwpmFilterAdd0(Engine, &Filter, NULL, &Id);
}

DWORD
MpsLoadFirewallPolicy(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles,
    _In_opt_ const MPS_INTERFACES *Interfaces)
{
    static const struct
    {
        ULONG Profile;
        PCWSTR Key;
    } ProfileKeys[] =
    {
        { MPS_PROFILE_DOMAIN, L"DomainProfile" },
        { MPS_PROFILE_PRIVATE, L"StandardProfile" },
        { MPS_PROFILE_PUBLIC, L"PublicProfile" },
    };
    ULONG EnabledProfiles = 0;
    ULONG BlockInbound = 0, BlockOutbound = 0, BlockAll = 0;
    HKEY RulesKey;
    DWORD Error = ERROR_SUCCESS;
    UINT32 Index;

    if (Engine == NULL || SubLayerKey == NULL || PolicyKey == NULL)
        return ERROR_INVALID_PARAMETER;

    for (Index = 0; Index < ARRAYSIZE(ProfileKeys); Index++)
    {
        PCWSTR Key = ProfileKeys[Index].Key;

        if (!(Profiles & ProfileKeys[Index].Profile) ||
            !MpsGetProfileValue(PolicyKey, Key, L"EnableFirewall", TRUE))
            continue;

        EnabledProfiles |= ProfileKeys[Index].Profile;
        if (MpsGetProfileValue(PolicyKey, Key, L"DefaultInboundAction", 1))
            BlockInbound |= ProfileKeys[Index].Profile;
        if (MpsGetProfileValue(PolicyKey, Key, L"DefaultOutboundAction", 0))
            BlockOutbound |= ProfileKeys[Index].Profile;
        if (MpsGetProfileValue(PolicyKey, Key, L"DoNotAllowExceptions", 0))
            BlockAll |= ProfileKeys[Index].Profile;
    }

    if (EnabledProfiles == 0)
        return ERROR_SUCCESS;

    BlockInbound |= BlockAll;
    Error = MpsAddDefaultAction(Engine, SubLayerKey, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4, BlockInbound, Profiles,
                                Interfaces);
    if (Error == ERROR_SUCCESS && BlockInbound)
        Error = MpsAddDhcpPermit(Engine, SubLayerKey, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4, 68, 67);
    if (Error == ERROR_SUCCESS)
        Error = MpsAddDefaultAction(Engine, SubLayerKey, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6, BlockInbound, Profiles,
                                    Interfaces);
    if (Error == ERROR_SUCCESS && BlockInbound)
        Error = MpsAddDhcpPermit(Engine, SubLayerKey, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V6, 546, 547);
    if (Error == ERROR_SUCCESS)
        Error = MpsAddDefaultAction(Engine, SubLayerKey, &FWPM_LAYER_ALE_AUTH_CONNECT_V4, BlockOutbound, Profiles,
                                    Interfaces);
    if (Error == ERROR_SUCCESS)
        Error = MpsAddDefaultAction(Engine, SubLayerKey, &FWPM_LAYER_ALE_AUTH_CONNECT_V6, BlockOutbound, Profiles,
                                    Interfaces);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = RegOpenKeyExW(PolicyKey, L"FirewallRules", 0, KEY_QUERY_VALUE, &RulesKey);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
    Error = MpsLoadRules(Engine, SubLayerKey, RulesKey, Profiles, Interfaces, EnabledProfiles, BlockAll);
    RegCloseKey(RulesKey);
    return Error;
}
