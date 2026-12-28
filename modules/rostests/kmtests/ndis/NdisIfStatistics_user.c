/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count miniport statistics queries made by one interface API call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <newdev.h>
#include <winioctl.h>
#include <wine/test.h>
#include "NdisSgDma.h"
#include "NdisIfStatistics.h"

static HANDLE Device;
static ULONG Buffer[65536];

static BOOL
Install(VOID)
{
    WCHAR Path[MAX_PATH], *Name;
    DWORD Length, One = 1, Error;
    HKEY Key;
    BOOL Installed, Reboot = FALSE;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Name = Length && Length < ARRAYSIZE(Path) ? wcsrchr(Path, L'\\') : NULL;
    if (!Name || Name - Path + ARRAYSIZE(L"\\kmtest_ndissg.inf") > ARRAYSIZE(Path))
        return FALSE;
    wcscpy(Name + 1, L"kmtest_ndissg.inf");
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error)
        return FALSE;
    Error = RegSetValueExW(Key, IF_STATS_MODE, 0, REG_DWORD, (BYTE *)&One, sizeof(One));
    Installed = !Error && UpdateDriverForPlugAndPlayDevicesW(NULL, NDISSG_HARDWARE_ID, Path, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
    if (!Installed)
        trace("Miniport installation failed %lu\n", Error ? Error : GetLastError());
    if (!Error)
        RegDeleteValueW(Key, IF_STATS_MODE);
    RegCloseKey(Key);
    return Installed && !Reboot;
}

static BOOL
Sample(IF_STATS_COUNTS *Counts)
{
    DWORD Size = 0;
    BOOL Success = DeviceIoControl(Device, IF_STATS_SAMPLE, NULL, 0, Counts, sizeof(*Counts), &Size, NULL);

    ok(Success && Size == sizeof(*Counts), "Sample failed %lu, %lu bytes\n", GetLastError(), Size);
    return Success && Size == sizeof(*Counts);
}

static VOID
Check(const char *Name, DWORD Error, ULONG Limit)
{
    IF_STATS_COUNTS Counts;

    if (!Sample(&Counts))
        return;
    trace("%s status %lu stats %lu txerr %lu rxerr %lu txok %lu rxok %lu other %lu workers %lu/%lu\n",
          Name, Error, Counts.Statistics, Counts.XmitError, Counts.RcvError, Counts.XmitOk, Counts.RcvOk,
          Counts.Other, Counts.WorkerStatistics, Counts.WorkerOther);
    ok(Error == NO_ERROR, "%s returned %lu\n", Name, Error);
    ok(Counts.Statistics <= Limit && !Counts.XmitError && !Counts.RcvError && !Counts.XmitOk && !Counts.RcvOk && !Counts.Other,
       "%s queried statistics %lu times, errors %lu/%lu, successful packets %lu/%lu, other %lu\n",
       Name, Counts.Statistics, Counts.XmitError, Counts.RcvError, Counts.XmitOk, Counts.RcvOk, Counts.Other);
}

#define MEASURE(Name, Limit, Call) do { \
    if (!Sample(&Discard)) return; \
    Error = (Call); \
    Check(Name, Error, Limit); \
} while (0)

static VOID CALLBACK
Changed(PVOID Context, PMIB_IPINTERFACE_ROW Row, MIB_NOTIFICATION_TYPE Type)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Row);
    UNREFERENCED_PARAMETER(Type);
}

static PMIB_IF_ROW2
FindRow(PMIB_IF_TABLE2 Table)
{
    static const BYTE Address[] = IF_STATS_MAC;
    ULONG i;

    for (i = 0; i < Table->NumEntries; ++i)
    {
        PMIB_IF_ROW2 Row = &Table->Table[i];
        if (Row->PhysicalAddressLength == sizeof(Address) && !memcmp(Row->PhysicalAddress, Address, sizeof(Address)))
            return Row;
    }
    return NULL;
}

static VOID
CheckErrors(const char *Name, ULONG64 In, ULONG64 Out, BOOL Legacy, BOOL Statistics)
{
    ULONG64 Rx = !Statistics ? 0 : Legacy ? (ULONG)IF_STATS_RX : IF_STATS_RX;
    ULONG64 Tx = !Statistics ? 0 : Legacy ? (ULONG)IF_STATS_TX : IF_STATS_TX;

    ok(In == Rx, "%s received errors %I64u expected %I64u\n", Name, In, Rx);
    ok(Out == Tx, "%s transmitted errors %I64u expected %I64u\n", Name, Out, Tx);
}

static VOID
Measure(const MIB_IF_ROW2 *Adapter, SOCKET Socket)
{
    DWORD Error, Size, Count, i;
    MIB_IFROW Entry = {0};
    MIB_IF_ROW2 Row = {0};
    PMIB_IFTABLE Table = (PMIB_IFTABLE)Buffer;
    PMIB_IF_TABLE2 Table2 = NULL;
    PMIB_IF_ROW2 Found;
    IF_STATS_COUNTS Discard;
    NET_LUID Luid = Adapter->InterfaceLuid, Result;
    NET_IFINDEX Index = Adapter->InterfaceIndex, Converted;
    WCHAR Alias[IF_MAX_STRING_SIZE + 1], Name[IF_MAX_STRING_SIZE + 1];
    CHAR Ansi[IF_MAX_STRING_SIZE + 1];
    GUID Guid = Adapter->InterfaceGuid;
    HANDLE Handle = NULL;
    OVERLAPPED Change = {0};
    static const char *Levels[] = {"GetIfTable2Ex normal", "GetIfTable2Ex raw", "GetIfTable2Ex no statistics"};

    Size = sizeof(Buffer);
    MEASURE("GetAdaptersAddresses", 0, GetAdaptersAddresses(AF_UNSPEC, 0, NULL, (PIP_ADAPTER_ADDRESSES)Buffer, &Size));
    Size = sizeof(Buffer);
    MEASURE("GetAdaptersInfo", 0, GetAdaptersInfo((PIP_ADAPTER_INFO)Buffer, &Size));
    Size = 0;
    if (!Sample(&Discard))
        return;
    Error = GetIfTable(NULL, &Size, FALSE);
    Check("GetIfTable size", Error == ERROR_INSUFFICIENT_BUFFER && Size ? NO_ERROR : ERROR_INVALID_DATA, 0);
    Size = sizeof(Buffer);
    MEASURE("GetIfTable", 1, GetIfTable(Table, &Size, FALSE));
    if (!Error)
    {
        for (i = 0; i < Table->dwNumEntries && Table->table[i].dwIndex != Index; ++i)
            ;
        ok(i < Table->dwNumEntries, "Test adapter missing from GetIfTable\n");
        if (i < Table->dwNumEntries)
            CheckErrors("GetIfTable", Table->table[i].dwInErrors, Table->table[i].dwOutErrors, TRUE, TRUE);
    }
    Entry.dwIndex = Index;
    MEASURE("GetIfEntry", 1, GetIfEntry(&Entry));
    ok(Entry.dwIndex == Index, "GetIfEntry returned index %lu\n", Entry.dwIndex);
    if (!Error)
        CheckErrors("GetIfEntry", Entry.dwInErrors, Entry.dwOutErrors, TRUE, TRUE);
    MEASURE("GetIfTable2", 1, GetIfTable2(&Table2));
    if (!Error)
    {
        Found = FindRow(Table2);
        ok(Found != NULL, "Test adapter missing from GetIfTable2\n");
        if (Found)
            CheckErrors("GetIfTable2", Found->InErrors, Found->OutErrors, FALSE, TRUE);
        FreeMibTable(Table2);
    }
    for (i = 0; i < ARRAYSIZE(Levels); ++i)
    {
        BOOL Statistics = i != MibIfTableNormalWithoutStatistics;
        MEASURE(Levels[i], Statistics, GetIfTable2Ex((MIB_IF_TABLE_LEVEL)i, &Table2));
        if (!Error)
        {
            Found = FindRow(Table2);
            ok(Found != NULL, "Test adapter missing from %s\n", Levels[i]);
            if (Found)
                CheckErrors(Levels[i], Found->InErrors, Found->OutErrors, FALSE, Statistics);
            FreeMibTable(Table2);
        }
    }
    Row.InterfaceIndex = Index;
    MEASURE("GetIfEntry2", 1, GetIfEntry2(&Row));
    ok(Row.InterfaceIndex == Index && Row.InterfaceLuid.Value == Luid.Value, "Wrong interface row\n");
    if (!Error)
        CheckErrors("GetIfEntry2", Row.InErrors, Row.OutErrors, FALSE, TRUE);
    Row.InterfaceLuid = Luid;
    MEASURE("GetIfEntry2Ex no statistics", 0, GetIfEntry2Ex(MibIfTableNormalWithoutStatistics, &Row));
    ok(Row.InterfaceIndex == Index && Row.InterfaceLuid.Value == Luid.Value, "Wrong interface row\n");
    Size = sizeof(Buffer);
    if (!Error)
        CheckErrors("GetIfEntry2Ex no statistics", Row.InErrors, Row.OutErrors, FALSE, FALSE);
    MEASURE("GetIpAddrTable", 0, GetIpAddrTable((PMIB_IPADDRTABLE)Buffer, &Size, FALSE));
    MEASURE("GetBestInterface", 0, GetBestInterface(htonl(INADDR_LOOPBACK), &Converted));
    MEASURE("GetNumberOfInterfaces", 0, GetNumberOfInterfaces(&Count));
    MEASURE("IndexToLuid", 0, ConvertInterfaceIndexToLuid(Index, &Result));
    MEASURE("LuidToIndex", 0, ConvertInterfaceLuidToIndex(&Luid, &Converted));
    MEASURE("GuidToLuid", 0, ConvertInterfaceGuidToLuid(&Guid, &Result));
    MEASURE("LuidToGuid", 0, ConvertInterfaceLuidToGuid(&Luid, &Guid));
    MEASURE("LuidToAlias", 0, ConvertInterfaceLuidToAlias(&Luid, Alias, ARRAYSIZE(Alias)));
    if (!Error)
        MEASURE("AliasToLuid", 0, ConvertInterfaceAliasToLuid(Alias, &Result));
    MEASURE("LuidToNameA", 0, ConvertInterfaceLuidToNameA(&Luid, Ansi, ARRAYSIZE(Ansi)));
    if (!Error)
        MEASURE("NameToLuidA", 0, ConvertInterfaceNameToLuidA(Ansi, &Result));
    MEASURE("LuidToNameW", 0, ConvertInterfaceLuidToNameW(&Luid, Name, ARRAYSIZE(Name)));
    if (!Error)
        MEASURE("NameToLuidW", 0, ConvertInterfaceNameToLuidW(Name, &Result));
    MEASURE("NotifyIpInterfaceChange", 0, NotifyIpInterfaceChange(AF_UNSPEC, Changed, NULL, FALSE, &Handle));
    if (!Error)
        ok(!CancelMibChangeNotify2(Handle), "Cannot cancel interface notification\n");
    Change.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Change.hEvent != NULL, "Cannot create notification event\n");
    if (Change.hEvent)
    {
        Handle = NULL;
        if (Sample(&Discard))
        {
            Error = NotifyAddrChange(&Handle, &Change);
            Check("NotifyAddrChange", Error == ERROR_IO_PENDING ? NO_ERROR : Error, 0);
            if (Error == ERROR_IO_PENDING)
            {
                CancelIPChangeNotify(&Change);
                WaitForSingleObject(Change.hEvent, INFINITE);
            }
        }
        CloseHandle(Change.hEvent);
    }
    MEASURE("SIO_GET_INTERFACE_LIST", 0, WSAIoctl(Socket, SIO_GET_INTERFACE_LIST, NULL, 0, Buffer, sizeof(Buffer), &Size, NULL, NULL) ? WSAGetLastError() : NO_ERROR);
}

START_TEST(NdisIfStatistics)
{
    WSADATA Data;
    SOCKET Socket;
    PMIB_IF_TABLE2 Table;
    PMIB_IF_ROW2 Adapter;
    DWORD Error;
    BOOL Installed = Install();

    ok(Installed, "Cannot install the test miniport on QEMU edu\n");
    if (!Installed)
        return;
    Device = CreateFileW(L"\\\\.\\KmNdisStats", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "Opening miniport control failed %lu\n", GetLastError());
    if (Device == INVALID_HANDLE_VALUE)
        return;
    Error = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Error, "WSAStartup returned %lu\n", Error);
    if (!Error)
    {
        Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        ok(Socket != INVALID_SOCKET, "Socket failed %d\n", WSAGetLastError());
        Error = GetIfTable2Ex(MibIfTableNormalWithoutStatistics, &Table);
        ok(!Error, "Interface discovery returned %lu\n", Error);
        if (!Error)
        {
            Adapter = FindRow(Table);
            ok(Adapter != NULL, "Test adapter missing from %lu interfaces\n", Table->NumEntries);
            if (Adapter)
            {
                trace("%lu interfaces, test index %lu\n", Table->NumEntries, Adapter->InterfaceIndex);
                Measure(Adapter, Socket);
            }
            FreeMibTable(Table);
        }
        if (Socket != INVALID_SOCKET)
            closesocket(Socket);
        WSACleanup();
    }
    CloseHandle(Device);
}
