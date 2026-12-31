/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Text form of IPv4 and Ethernet addresses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winsock2.h>
#include <ws2ipdef.h>

START_TEST(RtlIpv4StringToAddressEx)
{
    static const struct
    {
        PCSTR String;
        BOOLEAN Strict;
        NTSTATUS PlainStatus;
        ULONG End;
        NTSTATUS Status;
        USHORT Port;
    } Tests[] =
    {
        { "1.2.3.4",            TRUE,  STATUS_SUCCESS,           7, STATUS_SUCCESS,           0 },
        { "1.2.3.4:80",         TRUE,  STATUS_SUCCESS,           7, STATUS_SUCCESS,           80 },
        { "1.2.3.4:010",        TRUE,  STATUS_SUCCESS,           7, STATUS_SUCCESS,           8 },
        { "1.2.3.4:0xff",       TRUE,  STATUS_SUCCESS,           7, STATUS_SUCCESS,           255 },
        { "1.2.3.4:00",         TRUE,  STATUS_SUCCESS,           7, STATUS_SUCCESS,           0 },
        { "1.2.3.4:0",          TRUE,  STATUS_SUCCESS,           7, STATUS_INVALID_PARAMETER },
        { "1.2.3.4:0x",         TRUE,  STATUS_SUCCESS,           7, STATUS_INVALID_PARAMETER },
        { "1.2.3.4:",           TRUE,  STATUS_SUCCESS,           7, STATUS_INVALID_PARAMETER },
        { "1.2.3.4:65536",      TRUE,  STATUS_SUCCESS,           7, STATUS_INVALID_PARAMETER },
        { "1.2.3.4:4294967376", TRUE,  STATUS_SUCCESS,           7, STATUS_INVALID_PARAMETER },
        { "1.2.3.4x",           TRUE,  STATUS_SUCCESS,           7, STATUS_INVALID_PARAMETER },
        { "1.2:80",             FALSE, STATUS_SUCCESS,           3, STATUS_SUCCESS,           80 },
        { "0x.1",               FALSE, STATUS_INVALID_PARAMETER, 3, STATUS_INVALID_PARAMETER },
        { "0x.1",               TRUE,  STATUS_INVALID_PARAMETER, 2, STATUS_INVALID_PARAMETER },
        { "1..2",               TRUE,  STATUS_INVALID_PARAMETER, 3, STATUS_INVALID_PARAMETER },
        { "1.2.3..4",           TRUE,  STATUS_INVALID_PARAMETER, 6, STATUS_INVALID_PARAMETER },
    };
    IN_ADDR Address;
    CHAR Long[220];
    NTSTATUS Status;
    USHORT Port;
    PCSTR End;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        End = NULL;
        Status = RtlIpv4StringToAddressA(Tests[i].String, Tests[i].Strict, &End, &Address);
        ok(Status == Tests[i].PlainStatus, "%s: status 0x%lx\n", Tests[i].String, Status);
        ok(End == Tests[i].String + Tests[i].End, "%s: ended at %d\n", Tests[i].String, (int)(End - Tests[i].String));

        Port = 0xbeef;
        Status = RtlIpv4StringToAddressExA(Tests[i].String, Tests[i].Strict, &Address, &Port);
        ok(Status == Tests[i].Status, "%s: extended status 0x%lx\n", Tests[i].String, Status);
        if (NT_SUCCESS(Tests[i].Status))
            ok(Port == RtlUshortByteSwap(Tests[i].Port), "%s: port 0x%x\n", Tests[i].String, Port);
    }

    memset(Long, '0', 200);
    strcpy(Long + 200, "1.2.3.4");
    Status = RtlIpv4StringToAddressA(Long, FALSE, &End, &Address);
    ok(Status == STATUS_SUCCESS && End == Long + 207, "Long text: status 0x%lx, ended at %d\n", Status, (int)(End - Long));
}

START_TEST(RtlEthernetAddress)
{
    static const struct
    {
        PCSTR String;
        NTSTATUS Status;
        ULONG End;
    } Tests[] =
    {
        { "00-1a-2B-3c-4D-5e",    STATUS_SUCCESS,           17 },
        { "00:1a:2B:3c:4D:5e",    STATUS_SUCCESS,           17 },
        { "00-1a:2B-3c-4D-5e ",   STATUS_SUCCESS,           17 },
        { "00-1a-2B-3c-4D-5e-66", STATUS_INVALID_PARAMETER, 17 },
        { "00-1a-2B-3c-4D-5e6",   STATUS_INVALID_PARAMETER, 17 },
        { "00-1a-2B-3c-4D",       STATUS_INVALID_PARAMETER, 14 },
        { "001a2B3c4D5e",         STATUS_INVALID_PARAMETER, 2 },
        { "0-1-2-3-4-5",          STATUS_INVALID_PARAMETER, 2 },
        { "00--2B-3c-4D-5e",      STATUS_INVALID_PARAMETER, 4 },
        { "00-1a-2B-3c-4D--",     STATUS_INVALID_PARAMETER, 15 },
        { "g0-1a-2B-3c-4D-5e",    STATUS_INVALID_PARAMETER, 0 },
        { "",                     STATUS_INVALID_PARAMETER, 0 },
    };
    static const UCHAR Expected[6] = { 0x00, 0x1a, 0x2b, 0x3c, 0x4d, 0x5e };
    NTSTATUS (NTAPI *FromA)(PCSTR, PCSTR *, PVOID);
    NTSTATUS (NTAPI *FromW)(PCWSTR, PCWSTR *, PVOID);
    PSTR (NTAPI *ToA)(const VOID *, PSTR);
    PWSTR (NTAPI *ToW)(const VOID *, PWSTR);
    HMODULE Module = GetModuleHandleW(L"ntdll.dll");
    WCHAR Wide[32], *WideEnd;
    CHAR Ansi[32], *AnsiEnd;
    UCHAR Address[8];
    PCWSTR EndW;
    PCSTR EndA;
    NTSTATUS Status;
    ULONG i, k;

    FromA = (PVOID)GetProcAddress(Module, "RtlEthernetStringToAddressA");
    FromW = (PVOID)GetProcAddress(Module, "RtlEthernetStringToAddressW");
    ToA = (PVOID)GetProcAddress(Module, "RtlEthernetAddressToStringA");
    ToW = (PVOID)GetProcAddress(Module, "RtlEthernetAddressToStringW");
    ok(FromA && FromW && ToA && ToW, "The functions are not exported\n");
    if (!FromA || !FromW || !ToA || !ToW)
        return;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        for (k = 0; k <= strlen(Tests[i].String); k++)
            Wide[k] = Tests[i].String[k];

        memset(Address, 0xcc, sizeof(Address));
        Status = FromA(Tests[i].String, &EndA, Address);
        ok(Status == Tests[i].Status, "'%s': ANSI status 0x%lx\n", Tests[i].String, Status);
        ok(EndA == Tests[i].String + Tests[i].End, "'%s': ANSI ended at %d\n", Tests[i].String, (int)(EndA - Tests[i].String));
        if (NT_SUCCESS(Tests[i].Status))
            ok(!memcmp(Address, Expected, 6) && Address[6] == 0xcc, "'%s': wrong ANSI address\n", Tests[i].String);
        else
            ok(Address[0] == 0xcc, "'%s': the address was written\n", Tests[i].String);

        memset(Address, 0xcc, sizeof(Address));
        Status = FromW(Wide, &EndW, Address);
        ok(Status == Tests[i].Status, "'%s': status 0x%lx\n", Tests[i].String, Status);
        ok(EndW == Wide + Tests[i].End, "'%s': ended at %d\n", Tests[i].String, (int)(EndW - Wide));
        if (NT_SUCCESS(Tests[i].Status))
            ok(!memcmp(Address, Expected, 6) && Address[6] == 0xcc, "'%s': wrong address\n", Tests[i].String);
    }

    AnsiEnd = ToA(Expected, Ansi);
    ok(!strcmp(Ansi, "00-1A-2B-3C-4D-5E") && AnsiEnd == Ansi + 17, "Got %s, end %d\n", Ansi, (int)(AnsiEnd - Ansi));
    WideEnd = ToW(Expected, Wide);
    ok(!wcscmp(Wide, L"00-1A-2B-3C-4D-5E") && WideEnd == Wide + 17, "Got %S, end %d\n", Wide, (int)(WideEnd - Wide));
}
