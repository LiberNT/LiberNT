/*
 * PROJECT:     LiberNT Windows Firewall service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decide when to ask about a listening program and what the answer allows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <winsock2.h>
#include <fwpmu.h>
#include <stdlib.h>

#include "mpssvc_policy.h"

static DWORD
MpsNotifyValue(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Profile,
    _In_ PCWSTR Name,
    _In_ DWORD Fallback)
{
    DWORD Value;
    DWORD Size = sizeof(Value);

    if (RegGetValueW(PolicyKey, Profile, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS)
        return Fallback;
    return Value;
}

static BOOL
MpsHasInboundRule(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Application)
{
    typedef struct
    {
        MPS_FIREWALL_RULE Rule;
        WCHAR Text[MPS_MAX_RULE_CHARS + 1];
        WCHAR Path[MPS_MAX_APP_PATH];
    } WORK;
    WORK *Work;
    HKEY Key;
    DWORD Index;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(PolicyKey, L"FirewallRules", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;

    Work = malloc(sizeof(*Work));
    for (Index = 0; Work != NULL && !Found; Index++)
    {
        WCHAR Name[128];
        DWORD NameLength = ARRAYSIZE(Name);
        DWORD Size = sizeof(Work->Text) - sizeof(WCHAR);
        DWORD Type, Length, Expanded;
        LONG Error;

        Error = RegEnumValueW(Key, Index, Name, &NameLength, NULL, &Type, (LPBYTE)Work->Text, &Size);
        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error != ERROR_SUCCESS)
            break;
        if (Type != REG_SZ)
            continue;

        Work->Text[Size / sizeof(WCHAR)] = UNICODE_NULL;
        Length = (DWORD)wcslen(Work->Text);
        if (MpsParseFirewallRule(Work->Text, Length, &Work->Rule) != ERROR_SUCCESS ||
            !Work->Rule.Inbound || !Work->Rule.HasApplication)
            continue;

        Expanded = ExpandEnvironmentStringsW(Work->Rule.Application, Work->Path, ARRAYSIZE(Work->Path));
        Found = Expanded != 0 && Expanded <= ARRAYSIZE(Work->Path) && !_wcsicmp(Work->Path, Application);
    }

    free(Work);
    RegCloseKey(Key);
    return Found;
}

ULONG
MpsGetNotificationProfiles(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Application,
    _In_ ULONG Profiles)
{
    static const struct
    {
        ULONG Profile;
        PCWSTR Key;
    } Keys[] =
    {
        { MPS_PROFILE_DOMAIN, L"DomainProfile" },
        { MPS_PROFILE_PRIVATE, L"StandardProfile" },
        { MPS_PROFILE_PUBLIC, L"PublicProfile" },
    };
    ULONG Index, Result = 0;

    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        if ((Profiles & Keys[Index].Profile) &&
            MpsNotifyValue(PolicyKey, Keys[Index].Key, L"EnableFirewall", 1) &&
            MpsNotifyValue(PolicyKey, Keys[Index].Key, L"DefaultInboundAction", 1) &&
            !MpsNotifyValue(PolicyKey, Keys[Index].Key, L"DoNotAllowExceptions", 0) &&
            !MpsNotifyValue(PolicyKey, Keys[Index].Key, L"DisableNotifications", 0))
        {
            Result |= Keys[Index].Profile;
        }
    }

    if (Result != 0 && MpsHasInboundRule(PolicyKey, Application))
        return 0;
    return Result;
}

static BOOL
MpsGetDosPath(
    _In_ PCWSTR Device,
    _Out_writes_(Capacity) PWSTR Path,
    _In_ DWORD Capacity)
{
    WCHAR Drive[] = L"A:", Target[MAX_PATH];
    size_t Length;

    for (; Drive[0] <= L'Z'; Drive[0]++)
    {
        if (!QueryDosDeviceW(Drive, Target, ARRAYSIZE(Target)))
            continue;
        Length = wcslen(Target);
        if (_wcsnicmp(Device, Target, Length) || Device[Length] != L'\\')
            continue;
        if (wcslen(Device + Length) + 3 > Capacity)
            return FALSE;
        wcscpy(Path, Drive);
        wcscat(Path, Device + Length);
        return TRUE;
    }
    return FALSE;
}

BOOL
MpsGetDroppedProgram(
    _In_ const FWPM_NET_EVENT0 *Event,
    _Out_writes_(Capacity) PWSTR Path,
    _In_ DWORD Capacity)
{
    const FWP_BYTE_BLOB *AppId = &Event->header.appId;
    PCWSTR Device = (PCWSTR)AppId->data;
    UINT16 Layer;

    if (Event->type != FWPM_NET_EVENT_TYPE_CLASSIFY_DROP || Event->header.ipProtocol != IPPROTO_UDP ||
        !(Event->header.flags & FWPM_NET_EVENT_FLAG_APP_ID_SET))
        return FALSE;
    Layer = Event->classifyDrop->layerId;
    if (Layer != MPS_LAYER_ALE_AUTH_RECV_ACCEPT_V4 && Layer != MPS_LAYER_ALE_AUTH_RECV_ACCEPT_V6)
        return FALSE;
    if (Device == NULL || AppId->size < sizeof(WCHAR) || AppId->size % sizeof(WCHAR) != 0 ||
        Device[AppId->size / sizeof(WCHAR) - 1] != UNICODE_NULL)
        return FALSE;
    return MpsGetDosPath(Device, Path, Capacity);
}

VOID
MpsGetAnswerProfiles(
    _In_ DWORD Answer,
    _In_ BOOL Administrator,
    _Out_ ULONG *Allow,
    _Out_ ULONG *Block)
{
    ULONG All = MPS_PROFILE_DOMAIN | MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC;

    *Allow = 0;
    *Block = 0;
    if (Answer != MPS_PROMPT_BLOCK && (Answer & ~All) != MPS_PROMPT_ALLOW)
        return;

    if (Answer != MPS_PROMPT_BLOCK && Administrator)
        *Allow = Answer & All;
    *Block = All & ~*Allow;
}
