/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the interfaces listing of the ipv4 context of netsh
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdio.h>
#include <string.h>

DWORD RunNetsh(PCWSTR Arguments, PCSTR Input, PSTR Output, DWORD OutputSize);

static CHAR Output[32 * 1024];

static
ULONG
CountLines(
    _In_ PCSTR Text)
{
    ULONG Lines = 0;

    for (Text = strstr(Text, "\r\n"); Text; Text = strstr(Text + 2, "\r\n"))
        Lines++;
    return Lines;
}

static
VOID
TestInterfaces(
    _In_ PCWSTR Arguments)
{
    PMIB_IPINTERFACE_TABLE Table = NULL;
    MIB_IF_ROW2 If;
    CHAR Line[400], Alias[300];
    ULONG Index, Listed = 0;
    DWORD Result;

    Result = RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(Result == 0, "netsh %ls returned %lu: '%s'\n", Arguments, Result, Output);
    if (Result != 0)
        return;

    Result = GetIpInterfaceTable(AF_INET, &Table);
    ok(Result == NO_ERROR, "GetIpInterfaceTable returned %lu\n", Result);
    if (Result != NO_ERROR)
        return;

    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        PMIB_IPINTERFACE_ROW Row = &Table->Table[Index];

        ZeroMemory(&If, sizeof(If));
        If.InterfaceIndex = Row->InterfaceIndex;
        if (GetIfEntry2(&If) != NO_ERROR)
            continue;
        WideCharToMultiByte(CP_UTF8, 0, If.Alias, -1, Alias, sizeof(Alias), NULL, NULL);
        _snprintf(Line, sizeof(Line), "%3lu  %10lu  %10lu  %-12s  %s\r\n", Row->InterfaceIndex, Row->Metric,
                  Row->NlMtu, Row->Connected ? "connected" : "disconnected", Alias);
        Line[sizeof(Line) - 1] = 0;
        ok(strstr(Output, Line) != NULL, "netsh %ls does not list '%s': '%s'\n", Arguments, Line, Output);
        Listed++;
    }
    ok(Listed > 0, "No IPv4 interface to compare\n");
    ok(CountLines(Output) == Listed + 4, "netsh %ls printed %lu lines for %lu interfaces: '%s'\n", Arguments,
       CountLines(Output), Listed, Output);
    FreeMibTable(Table);
}

START_TEST(ipv4)
{
    TestInterfaces(L"interface ipv4 show interfaces");
    TestInterfaces(L"interface ip show interfaces");
    TestInterfaces(L"interface ipv4 show interface");
}
