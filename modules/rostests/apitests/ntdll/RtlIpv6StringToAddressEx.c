/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the port parsing of RtlIpv6StringToAddressExW
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "precomp.h"

#include <winsock2.h>
#include <ws2ipdef.h>

START_TEST(RtlIpv6StringToAddressEx)
{
    static const struct
    {
        PCWSTR String;
        NTSTATUS Status;
        ULONG ScopeId;
        USHORT Port;
    } Tests[] =
    {
        { L"[::1]",             STATUS_SUCCESS,             0,  0 },
        { L"[::1]:",            STATUS_SUCCESS,             0,  0 },
        { L"[::1]:0",           STATUS_SUCCESS,             0,  0 },
        { L"[::1]:00",          STATUS_SUCCESS,             0,  0 },
        { L"[::1]:0x",          STATUS_SUCCESS,             0,  0 },
        { L"[::1%1]:",          STATUS_SUCCESS,             1,  0 },
        { L"[::1]:80",          STATUS_SUCCESS,             0,  80 },
        { L"[::1]:0x50",        STATUS_SUCCESS,             0,  80 },
        { L"[::1]:010",         STATUS_SUCCESS,             0,  8 },
        { L"[::1]:65535",       STATUS_SUCCESS,             0,  65535 },
        { L"[::1]:65536",       STATUS_INVALID_PARAMETER },
        { L"[::1]:4294967376",  STATUS_INVALID_PARAMETER },
        { L"[::1]:08",          STATUS_INVALID_PARAMETER },
        { L"[::1]:.",           STATUS_INVALID_PARAMETER },
        { L"[::1]:0xg",         STATUS_INVALID_PARAMETER },
        { L"[::1]: ",           STATUS_INVALID_PARAMETER },
        { L"[::1]x",            STATUS_INVALID_PARAMETER },
        { L"::1:",              STATUS_INVALID_PARAMETER },
    };
    IN6_ADDR Address;
    NTSTATUS Status;
    ULONG ScopeId;
    USHORT Port;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        ScopeId = 0xdeadbeef;
        Port = 0xbeef;
        Status = RtlIpv6StringToAddressExW(Tests[i].String, &Address, &ScopeId, &Port);
        ok(Status == Tests[i].Status, "%S: status 0x%lx\n", Tests[i].String, Status);
        if (NT_SUCCESS(Tests[i].Status) && NT_SUCCESS(Status))
        {
            ok(ScopeId == Tests[i].ScopeId, "%S: scope %lu\n", Tests[i].String, ScopeId);
            ok(Port == RtlUshortByteSwap(Tests[i].Port), "%S: port 0x%x\n", Tests[i].String, Port);
        }
    }
}
