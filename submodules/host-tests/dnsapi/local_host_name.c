/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the local host name match of the DNS API
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/dnsapi/precomp.h"
#undef RtlGetProcessHeap
#define RtlGetProcessHeap() NULL
#include "dll/win32/dnsapi/query.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <string.h>

static const WCHAR *HostName = L"pi";
static const WCHAR *DomainName = L"lan";
static unsigned NetworkParamsCalls, NameCalls;
BOOL WINAPI GetComputerNameExW(COMPUTER_NAME_FORMAT format, WCHAR *name, DWORD *length)
{
    const WCHAR *value = format == ComputerNameDnsHostname ? HostName : DomainName;

    NameCalls++;
    assert(format == ComputerNameDnsHostname || format == ComputerNameDnsDomain);
    if (wcslen(value) >= *length)
        return FALSE;
    wcscpy(name, value);
    *length = (DWORD)wcslen(value);
    return TRUE;
}

DWORD WINAPI GetNetworkParams(PFIXED_INFO info, PULONG size)
{
    NetworkParamsCalls++;
    return ERROR_NOT_SUPPORTED;
}

int main(void)
{
    HOST_CHECK(IsLocalHostName(L"pi"));
    HOST_CHECK(IsLocalHostName(L"PI"));
    HOST_CHECK(IsLocalHostName(L"pi."));
    HOST_CHECK(IsLocalHostName(L"pi.lan"));
    HOST_CHECK(IsLocalHostName(L"Pi.Lan."));
    HOST_CHECK(!IsLocalHostName(L"other"));
    HOST_CHECK(!IsLocalHostName(L"pi.other"));
    HOST_CHECK(!IsLocalHostName(L"lan"));
    HOST_CHECK(!IsLocalHostName(L""));
    HOST_CHECK(!IsLocalHostName(L"."));

    DomainName = L"";
    HOST_CHECK(IsLocalHostName(L"pi"));
    HOST_CHECK(!IsLocalHostName(L"pi.lan"));

    HOST_CHECK(NameCalls != 0);
    HOST_CHECK(NetworkParamsCalls == 0);
    return HOST_CHECK_DONE();
}
