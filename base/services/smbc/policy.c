/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the administrator allows for a server: unsigned sessions and guest logons
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windows.h>
#include <stdio.h>

#include "smbc.h"
#include "servers.h"

/* the group policy and the setting of Windows, in the order in which they count */
static const PCWSTR g_PolicyKeys[] =
{
    L"SOFTWARE\\Policies\\Microsoft\\Windows\\LanmanWorkstation",
    L"SYSTEM\\CurrentControlSet\\Services\\LanmanWorkstation\\Parameters",
};

static BOOL
SmbcPolicyValue(PCWSTR SubKey, PCWSTR Name, PBOOL Value)
{
    DWORD Type, Data, Size = sizeof(Data);
    BOOL Found;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SubKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    Found = RegQueryValueExW(Key, Name, NULL, &Type, (LPBYTE)&Data, &Size) == ERROR_SUCCESS && Type == REG_DWORD &&
            Size == sizeof(Data);
    RegCloseKey(Key);
    if (Found)
        *Value = Data != 0;
    return Found;
}

static BOOL
SmbcPolicyGlobal(PCWSTR Name, BOOL Default)
{
    BOOL Value = Default;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(g_PolicyKeys); i++)
        if (SmbcPolicyValue(g_PolicyKeys[i], Name, &Value))
            break;
    return Value;
}

/* Windows 11 requires signing and refuses guest logons unless it is told otherwise; the switches of one server
 * are LiberNT's own */
VOID
SmbcPolicyLoad(PCWSTR Server, PSMBC_POLICY Policy)
{
    WCHAR SubKey[SMBC_MAX_NAME + 64];
    BOOL Guest = FALSE;

    _snwprintf(SubKey, ARRAYSIZE(SubKey) - 1, SMBC_SERVERS_KEY L"\\%ls", Server);
    SubKey[ARRAYSIZE(SubKey) - 1] = 0;
    if (!SmbcPolicyValue(SubKey, L"SigningRequired", &Policy->Sign))
        Policy->Sign = SmbcPolicyGlobal(L"RequireSecuritySignature", TRUE);
    SmbcPolicyValue(SubKey, L"AllowGuest", &Guest);
    Policy->Guest = Guest || SmbcPolicyGlobal(L"AllowInsecureGuestAuth", FALSE);
    Policy->GuestUnsigned = Guest || !Policy->Sign;
}
