/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where a server is
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <string.h>
#include "servers.h"

/* a bracket, the address, and room for the other bracket */
#define SMBC_RESOLVE_CHARS (1 + SMBC_SERVER_NAME_MAX + 1)

/* Address is one behind its bracket, which it gets with the other one when the library needs them */
static BOOL
SmbcResolveTarget(PWSTR Address, PSTR Host, ULONG Size)
{
    PCWSTR Target = Address + 1, Colon = wcschr(Target, L':');

    /* libsmb2 takes what follows a colon for the port, so an IPv6 address goes in brackets */
    if (Target[0] != L'[' && Colon != NULL && wcschr(Colon + 1, L':') != NULL)
    {
        wcscat(Address, L"]");
        Target = Address;
    }
    return WideCharToMultiByte(CP_UTF8, 0, Target, -1, Host, Size, NULL, NULL) != 0;
}

BOOL
SmbcResolveServer(PCWSTR Name, PSTR Host, ULONG Size)
{
    WCHAR Address[SMBC_RESOLVE_CHARS] = L"[";
    struct addrinfo *Found = NULL;
    BOOL ByHand = FALSE, Known;

    if (WideCharToMultiByte(CP_UTF8, 0, Name, -1, Host, Size, NULL, NULL) == 0)
        return FALSE;
    Known = SmbcServersAddress(Name, Address + 1, SMBC_SERVER_NAME_MAX, &ByHand);
    /* the address may be the one of another computer by now: it is for a name that DNS and LLMNR do not know */
    if (!Known || !ByHand)
    {
        if (getaddrinfo(Host, NULL, NULL, &Found) == 0)
        {
            freeaddrinfo(Found);
            return TRUE;
        }
        SmbcDiscoveryFind(Name);
        if (!SmbcServersAddress(Name, Address + 1, SMBC_SERVER_NAME_MAX, &ByHand))
            return FALSE;
    }
    return SmbcResolveTarget(Address, Host, Size);
}

BOOL
SmbcResolveMoved(PCWSTR Name, PCSTR Tried, PSTR Host, ULONG Size)
{
    WCHAR Address[SMBC_RESOLVE_CHARS] = L"[", Found[SMBC_RESOLVE_CHARS] = L"[";
    CHAR Known[SMBC_RESOLVE_CHARS * 3];

    return SmbcServersAddress(Name, Address + 1, SMBC_SERVER_NAME_MAX, NULL) &&
           SmbcServersFound(Name, Found + 1, SMBC_SERVER_NAME_MAX) &&
           SmbcResolveTarget(Address, Known, sizeof(Known)) && strcmp(Known, Tried) == 0 &&
           SmbcResolveTarget(Found, Host, Size);
}
