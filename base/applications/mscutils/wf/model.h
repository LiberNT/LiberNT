/*
 * PROJECT:     LiberNT Windows Firewall console
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Move a firewall rule between its COM object and the rule dialog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <netfw.h>

typedef struct _WF_RULE
{
    WCHAR Name[256];
    WCHAR Description[512];
    WCHAR Program[MAX_PATH];
    WCHAR LocalPorts[512];
    WCHAR RemotePorts[512];
    WCHAR LocalAddresses[1024];
    WCHAR RemoteAddresses[1024];
    LONG Protocol;
    LONG Profiles;
    BOOL Enabled;
    NET_FW_ACTION Action;
    NET_FW_RULE_DIRECTION Direction;
} WF_RULE;

HRESULT
WfReadRule(
    _In_ INetFwRule *Rule,
    _Out_ WF_RULE *Data);

HRESULT
WfWriteRule(
    _In_ INetFwRule *Rule,
    _In_ const WF_RULE *Old,
    _In_ const WF_RULE *New);

HRESULT
WfChangeRule(
    _In_ INetFwRule *Rule,
    _In_ const WF_RULE *Old,
    _In_ const WF_RULE *New);

HRESULT
WfRemoveRule(
    _In_ INetFwRules *Rules,
    _In_ INetFwRule *Rule);
