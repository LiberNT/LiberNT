/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The B1 policy: signing, guest and NTLM as one pure decision (plan B1,
 *              A5.2 step 6), and the registry values that feed it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The decision (SmbcPolicyDecide) is plain C over plain values: the host compiles this
 * file with SMBC_POLICY_HOST_TEST defined and runs the table of cases in
 * policy_test.c. The Windows part below reads the policy and the per-server switches:
 *   HKLM\SOFTWARE\LiberNT\SmbClient\Policy      RequireSecuritySignature, AllowInsecureGuestAuth,
 *                                                NtlmV2Only (REG_DWORD, absent = the default)
 *   HKLM\SOFTWARE\LiberNT\SmbClient\Servers\<server>   SigningRequired, AllowGuest (REG_DWORD)
 * Order of the lookup the decision ends: stored record > the prompt > the file account
 * of config.c (the fallback of last resort) > guest, and guest only when the server's
 * switch allows it or the user chose it under a policy that allows it.
 */
#include <stddef.h>
#include "policy.h"

int
SmbcPolicyDecide(const SMBC_POLICY_INPUT *In, SMBC_POLICY_DECISION *Out)
{
    if (In == NULL || Out == NULL)
        return -1;
    if (In->PromptResult < SMBC_PROMPT_NONE || In->PromptResult > SMBC_PROMPT_GUEST)
        return -1;
    if (In->PromptResult == SMBC_PROMPT_ANSWERED && !In->HaveCredentials)
        return -1;
    if (In->PromptResult == SMBC_PROMPT_GUEST && In->HaveCredentials)
        return -1;

    /* signing: the server's switch, else the policy, else the configuration file (required) */
    if (In->ServerSign >= 0)
        Out->Sign = In->ServerSign != 0;
    else if (In->PolicySign >= 0)
        Out->Sign = In->PolicySign != 0;
    else
        Out->Sign = In->ConfigSign != 0;

    /* NTLMv2 is the only dialect this client speaks; there is no NTLMv1 or LM path to refuse */
    Out->UseNtlmV2 = 1;

    Out->UseCredentials = 0;
    Out->AllowGuest = 0;
    Out->Deny = SMBC_POLICY_STATUS_SUCCESS;

    if (In->HaveCredentials)
    {
        Out->UseCredentials = 1;   /* a record, the prompt or the file: never guest behind a user's back */
    }
    else if (In->ServerGuest || (In->PolicyGuest && In->PromptResult == SMBC_PROMPT_GUEST))
    {
        Out->AllowGuest = 1;
    }
    else if (In->PromptResult == SMBC_PROMPT_CANCELLED)
    {
        Out->Deny = SMBC_POLICY_STATUS_CANCELLED;
    }
    else if (In->PromptResult == SMBC_PROMPT_GUEST)
    {
        Out->Deny = SMBC_POLICY_STATUS_NETWORK_ACCESS_DENIED; /* guest was asked for and refused */
    }
    else
    {
        Out->Deny = SMBC_POLICY_STATUS_LOGON_FAILURE;         /* credentials required */
    }
    return 0;
}

#ifndef SMBC_POLICY_HOST_TEST
/* ---- the registry values the decision is fed with --------------------------------------------- */

#include <windows.h>
#include <stdio.h>
#include "smbc.h"

#define SMBC_POLICY_KEY   L"SOFTWARE\\LiberNT\\SmbClient\\Policy"
#define SMBC_SERVERS_KEY  L"SOFTWARE\\LiberNT\\SmbClient\\Servers\\"

/* one REG_DWORD, or Default when the value is absent */
static int
SmbcPolicyValue(HKEY Root, PCWSTR SubKey, PCWSTR Name, int Default)
{
    HKEY Key;
    DWORD Type, Data = 0, Size = sizeof(Data);
    int Result = Default;

    if (RegOpenKeyExW(Root, SubKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return Default;
    if (RegQueryValueExW(Key, Name, NULL, &Type, (LPBYTE)&Data, &Size) == ERROR_SUCCESS &&
        Type == REG_DWORD && Size == sizeof(Data))
        Result = Data != 0;
    RegCloseKey(Key);
    return Result;
}

/* the input of the decision for one server: the policy values, the server's switch and
 * what the lookup found; the caller sets HaveCredentials and PromptResult */
VOID
SmbcPolicyLoad(PCWSTR Server, int ConfigSign, SMBC_POLICY_INPUT *In)
{
    WCHAR SubKey[SMBC_MAX_NAME + 64];

    RtlZeroMemory(In, sizeof(*In));
    In->ConfigSign = ConfigSign;
    In->PolicySign = SmbcPolicyValue(HKEY_LOCAL_MACHINE, SMBC_POLICY_KEY, L"RequireSecuritySignature", -1);
    In->PolicyGuest = SmbcPolicyValue(HKEY_LOCAL_MACHINE, SMBC_POLICY_KEY, L"AllowInsecureGuestAuth", 0);
    In->NtlmV2Only = SmbcPolicyValue(HKEY_LOCAL_MACHINE, SMBC_POLICY_KEY, L"NtlmV2Only", 1);

    _snwprintf(SubKey, ARRAYSIZE(SubKey) - 1, L"%s%s", SMBC_SERVERS_KEY, Server);
    SubKey[ARRAYSIZE(SubKey) - 1] = 0;
    In->ServerSign = SmbcPolicyValue(HKEY_LOCAL_MACHINE, SubKey, L"SigningRequired", -1);
    In->ServerGuest = SmbcPolicyValue(HKEY_LOCAL_MACHINE, SubKey, L"AllowGuest", 0);
}

#endif /* !SMBC_POLICY_HOST_TEST */
