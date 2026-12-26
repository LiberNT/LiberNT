/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv6 addresses written as names below ipv6-literal.net, for paths that may not have a colon
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

/* "fe80--1s4.ipv6-literal.net" is fe80::1%4. Windows 11 compares the letters as they are. */
static inline BOOL
Ipv6LiteralToAddress(_In_ PCWSTR Name, _Out_ PIN6_ADDR Address, _Out_ PULONG ScopeId)
{
    static const WCHAR Suffix[] = L".ipv6-literal.net";
    const SIZE_T SuffixLength = ARRAYSIZE(Suffix) - 1;
    WCHAR Text[INET6_ADDRSTRLEN];
    SIZE_T Length = wcslen(Name), i;
    USHORT Port;

    if (Length != 0 && Name[Length - 1] == L'.')
        Length--;
    if (Length <= SuffixLength || wcsncmp(Name + Length - SuffixLength, Suffix, SuffixLength) != 0)
        return FALSE;
    Length -= SuffixLength;
    if (Length >= ARRAYSIZE(Text))
        return FALSE;
    for (i = 0; i < Length; i++)
        Text[i] = Name[i] == L'-' ? L':' : Name[i] == L's' ? L'%' : Name[i];
    Text[Length] = UNICODE_NULL;
    return NT_SUCCESS(RtlIpv6StringToAddressExW(Text, Address, ScopeId, &Port));
}
