/*
 * PROJECT:     LiberNT Windows Firewall service
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firewall policy rule and WFP translation interface
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#pragma once

#include <windows.h>

#define MPS_MAX_RULE_CHARS 4096
#define MPS_MAX_PORTS 16
#define MPS_MAX_APP_PATH 1024
#define MPS_MAX_ADDRESSES 16
#define MPS_MAX_INTERFACES 16

typedef struct _MPS_INTERFACES
{
    ULONG Count;
    struct
    {
        ULONG Profile;
        ULONG Index;
    } Entries[MPS_MAX_INTERFACES];
} MPS_INTERFACES;

typedef struct _MPS_PORT_RANGE
{
    USHORT First;
    USHORT Last;
} MPS_PORT_RANGE;

typedef struct _MPS_V4_SUBNET
{
    UINT32 Address;
    UINT32 Mask;
} MPS_V4_SUBNET;

typedef enum _MPS_RULE_ACTION
{
    MpsRuleActionAllow,
    MpsRuleActionBlock,
    MpsRuleActionBypass
} MPS_RULE_ACTION;

typedef struct _MPS_FIREWALL_RULE
{
    BOOL Active;
    BOOL Inbound;
    BOOL HasAction;
    BOOL HasDirection;
    BOOL HasActive;
    BOOL HasProtocol;
    BOOL HasProfile;
    BOOL HasApplication;
    BOOL HasService;
    BOOL Unsupported;
    MPS_RULE_ACTION Action;
    UINT32 Protocol;
    UINT32 ProfileMask;
    UINT32 LocalAddressCount;
    UINT32 RemoteAddressCount;
    MPS_V4_SUBNET LocalAddresses[MPS_MAX_ADDRESSES];
    MPS_V4_SUBNET RemoteAddresses[MPS_MAX_ADDRESSES];
    UINT32 LocalPortCount;
    UINT32 RemotePortCount;
    MPS_PORT_RANGE LocalPorts[MPS_MAX_PORTS];
    MPS_PORT_RANGE RemotePorts[MPS_MAX_PORTS];
    WCHAR Application[MPS_MAX_APP_PATH];
    UINT32 InterfaceCount;
    ULONG Interfaces[MPS_MAX_INTERFACES];
} MPS_FIREWALL_RULE;

DWORD
MpsParseFirewallRule(
    _In_reads_(TextLength) PCWSTR Text,
    _In_ SIZE_T TextLength,
    _Out_ MPS_FIREWALL_RULE *Rule);

DWORD
MpsApplyFirewallRule(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ const MPS_FIREWALL_RULE *Rule);

DWORD
MpsAddFirewallSubLayer(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey);

DWORD
MpsAddLoopbackPermit(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey);

DWORD
MpsLoadFirewallRulesFromKey(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ HKEY Key);

#define MPS_PROFILE_DOMAIN 1
#define MPS_PROFILE_PRIVATE 2
#define MPS_PROFILE_PUBLIC 4

#define MPS_LAYER_ALE_AUTH_RECV_ACCEPT_V4 44
#define MPS_LAYER_ALE_AUTH_RECV_ACCEPT_V6 46
#define MPS_LAYER_ALE_AUTH_CONNECT_V4 48
#define MPS_LAYER_ALE_AUTH_CONNECT_V6 50

#define MPS_PROMPT_ALLOW 0x100
#define MPS_PROMPT_BLOCK 0x200

ULONG
MpsGetNotificationProfiles(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Application,
    _In_ ULONG Profiles);

VOID
MpsGetAnswerProfiles(
    _In_ DWORD Answer,
    _In_ BOOL Administrator,
    _Out_ ULONG *Allow,
    _Out_ ULONG *Block);

HANDLE
MpsScanListeners(
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles);

VOID
MpsFinishPrompt(VOID);

int
MpsRunPrompt(
    _In_ ULONG Profiles,
    _In_ PCWSTR Path);

ULONG
MpsSelectInterfaces(
    _In_ ULONG RuleProfiles,
    _In_ ULONG ActiveProfiles,
    _In_opt_ const MPS_INTERFACES *Interfaces,
    _Out_writes_(MPS_MAX_INTERFACES) ULONG *Indexes,
    _Out_ BOOL *Restrict);

DWORD
MpsLoadFirewallPolicy(
    _In_ HANDLE Engine,
    _In_ const GUID *SubLayerKey,
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles,
    _In_opt_ const MPS_INTERFACES *Interfaces);

struct FWPM_NET_EVENT0_;

typedef struct _MPS_LOG_STREAM
{
    UINT64 Time;
    UINT32 Count;
} MPS_LOG_STREAM;

typedef struct _MPS_LOG_POSITION
{
    MPS_LOG_STREAM Drops;
    MPS_LOG_STREAM Allowed;
    VOID (*Dropped)(HKEY PolicyKey, ULONG Profiles, const struct FWPM_NET_EVENT0_ *Event);
} MPS_LOG_POSITION;

BOOL
MpsFormatEvent(
    _In_ const struct FWPM_NET_EVENT0_ *Event,
    _In_ DWORD ProcessId,
    _Out_writes_z_(Size) char *Line,
    _In_ size_t Size);

BOOL
MpsAppendLog(
    _In_ PCWSTR Path,
    _In_ const char *Line,
    _In_ DWORD MaximumKilobytes);

BOOL
MpsGetDroppedProgram(
    _In_ const struct FWPM_NET_EVENT0_ *Event,
    _Out_writes_(Capacity) PWSTR Path,
    _In_ DWORD Capacity);

VOID
MpsAskAboutProgram(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Path,
    _In_ DWORD Session,
    _In_ ULONG Profiles);

ULONG
MpsGetEventProfiles(
    _In_opt_ const MPS_INTERFACES *Interfaces,
    _In_ ULONG InterfaceIndex,
    _In_ ULONG ActiveProfiles);

ULONG
MpsFindEventInterface(
    _In_ const struct FWPM_NET_EVENT0_ *Event);

DWORD
MpsGetEndpointSession(
    _In_ const struct FWPM_NET_EVENT0_ *Event);

VOID
MpsCollectAllowed(
    _In_ HANDLE Engine,
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles);

VOID
MpsLogEvents(
    _In_ HANDLE Engine,
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles,
    _In_opt_ const MPS_INTERFACES *Interfaces,
    _Inout_ MPS_LOG_POSITION *Position);
