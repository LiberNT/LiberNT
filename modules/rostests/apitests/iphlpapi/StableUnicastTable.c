/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test NotifyStableUnicastIpAddressTable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

typedef NETIO_STATUS (NETIOAPI_API_ *PNOTIFY_STABLE)(ADDRESS_FAMILY, PMIB_UNICASTIPADDRESS_TABLE *, PSTABLE_UNICAST_IPADDRESS_TABLE_CALLBACK, PVOID, HANDLE *);

static LONG Calls;

static VOID NETIOAPI_API_
Callback(PVOID Context, PMIB_UNICASTIPADDRESS_TABLE Table)
{
    InterlockedIncrement(&Calls);
    if (Table != NULL)
        FreeMibTable(Table);
    SetEvent(Context);
}

static BOOL
HasRow(const MIB_UNICASTIPADDRESS_TABLE *Table, const MIB_UNICASTIPADDRESS_ROW *Row)
{
    ULONG i;

    for (i = 0; i < Table->NumEntries; i++)
    {
        if (Table->Table[i].InterfaceLuid.Value == Row->InterfaceLuid.Value && !memcmp(&Table->Table[i].Address, &Row->Address, sizeof(Row->Address)))
            return TRUE;
    }
    return FALSE;
}

static void
CheckFamily(PNOTIFY_STABLE NotifyStable, ADDRESS_FAMILY Family, HANDLE Event)
{
    PMIB_UNICASTIPADDRESS_TABLE Table = NULL, Plain = NULL;
    HANDLE Handle = (HANDLE)0x1234;
    ULONG Status, i;

    Status = NotifyStable(Family, &Table, Callback, Event, &Handle);
    ok(Status == NO_ERROR, "Family %u: status %lu\n", Family, Status);
    ok(Handle == NULL, "Family %u: handle %p\n", Family, Handle);
    ok(Table != NULL, "Family %u: no table\n", Family);
    if (Status == NO_ERROR && Table != NULL)
    {
        Status = GetUnicastIpAddressTable(Family, &Plain);
        ok(Status == NO_ERROR, "Family %u: status %lu\n", Family, Status);
        ok(Table->NumEntries != 0, "Family %u: empty table\n", Family);
        ok(Table->NumEntries == Plain->NumEntries, "Family %u: %lu entries, expected %lu\n", Family, Table->NumEntries, Plain->NumEntries);
        for (i = 0; i < Table->NumEntries; i++)
        {
            ok(Family == AF_UNSPEC || Table->Table[i].Address.si_family == Family, "Family %u: entry %lu has family %u\n", Family, i, Table->Table[i].Address.si_family);
            ok(HasRow(Plain, &Table->Table[i]), "Family %u: entry %lu is unknown\n", Family, i);
        }
        FreeMibTable(Plain);
        FreeMibTable(Table);
    }
    ok(Calls == 0, "Family %u: callback was called\n", Family);
}

START_TEST(StableUnicastTable)
{
    PMIB_UNICASTIPADDRESS_TABLE Table = NULL;
    PNOTIFY_STABLE NotifyStable;
    HANDLE Event, Handle = NULL;
    ULONG Status;

    NotifyStable = (PNOTIFY_STABLE)GetProcAddress(GetModuleHandleW(L"iphlpapi.dll"), "NotifyStableUnicastIpAddressTable");
    ok(NotifyStable != NULL, "NotifyStableUnicastIpAddressTable is missing\n");
    if (NotifyStable == NULL)
        return;
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);

    CheckFamily(NotifyStable, AF_UNSPEC, Event);
    CheckFamily(NotifyStable, AF_INET, Event);
    CheckFamily(NotifyStable, AF_INET6, Event);

    Status = NotifyStable(AF_IPX, &Table, Callback, Event, &Handle);
    ok(Status == ERROR_INVALID_PARAMETER, "Status %lu\n", Status);
    Status = NotifyStable(AF_UNSPEC, NULL, Callback, Event, &Handle);
    ok(Status == ERROR_INVALID_PARAMETER, "Status %lu\n", Status);
    Status = NotifyStable(AF_UNSPEC, &Table, NULL, Event, &Handle);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    ok(Table != NULL, "No table\n");
    if (Table != NULL)
        FreeMibTable(Table);
    Table = NULL;
    Status = NotifyStable(AF_UNSPEC, &Table, Callback, Event, NULL);
    ok(Status == ERROR_INVALID_PARAMETER, "Status %lu\n", Status);
    CloseHandle(Event);
}
