/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for GetIfStackTable and GetInvertedIfStackTable
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

typedef DWORD (WINAPI *PFN_GET_IF_STACK_TABLE)(PMIB_IFSTACK_TABLE *);
typedef DWORD (WINAPI *PFN_GET_INVERTED_IF_STACK_TABLE)(PMIB_INVERTEDIFSTACK_TABLE *);

static BOOL
IsKnownInterface(PMIB_IF_TABLE2 Interfaces, NET_IFINDEX Index)
{
    ULONG i;

    if (Index == 0)
        return TRUE;
    for (i = 0; i < Interfaces->NumEntries; i++)
    {
        if (Interfaces->Table[i].InterfaceIndex == Index)
            return TRUE;
    }
    return FALSE;
}

START_TEST(GetIfStackTable)
{
    HMODULE Module = GetModuleHandleW(L"iphlpapi.dll");
    PFN_GET_IF_STACK_TABLE pGetIfStackTable;
    PFN_GET_INVERTED_IF_STACK_TABLE pGetInvertedIfStackTable;
    PMIB_IFSTACK_TABLE Table = (PMIB_IFSTACK_TABLE)(ULONG_PTR)0xdeadbeef;
    PMIB_INVERTEDIFSTACK_TABLE Inverted = (PMIB_INVERTEDIFSTACK_TABLE)(ULONG_PTR)0xdeadbeef;
    PMIB_IF_TABLE2 Interfaces = NULL;
    DWORD Error, InvertedError;
    ULONG i;

    pGetIfStackTable = (PFN_GET_IF_STACK_TABLE)GetProcAddress(Module, "GetIfStackTable");
    pGetInvertedIfStackTable = (PFN_GET_INVERTED_IF_STACK_TABLE)GetProcAddress(Module, "GetInvertedIfStackTable");
    ok(pGetIfStackTable != NULL, "GetIfStackTable is not exported\n");
    ok(pGetInvertedIfStackTable != NULL, "GetInvertedIfStackTable is not exported\n");
    if (!pGetIfStackTable || !pGetInvertedIfStackTable)
        return;

    ok_dec(pGetIfStackTable(NULL), ERROR_INVALID_PARAMETER);
    ok_dec(pGetInvertedIfStackTable(NULL), ERROR_INVALID_PARAMETER);

    Error = GetIfTable2(&Interfaces);
    ok_dec(Error, NO_ERROR);
    if (Error != NO_ERROR)
        return;

    Error = pGetIfStackTable(&Table);
    InvertedError = pGetInvertedIfStackTable(&Inverted);
    ok_dec(InvertedError, Error);
    if (Error == ERROR_NOT_FOUND)
    {
        ok(Table == (PMIB_IFSTACK_TABLE)(ULONG_PTR)0xdeadbeef, "Table is %p\n", Table);
        ok(Inverted == (PMIB_INVERTEDIFSTACK_TABLE)(ULONG_PTR)0xdeadbeef, "Inverted table is %p\n", Inverted);
        for (i = 0; i < Interfaces->NumEntries; i++)
        {
            ok(!Interfaces->Table[i].InterfaceAndOperStatusFlags.FilterInterface,
               "interface %lu is a filter but stacks on nothing\n", Interfaces->Table[i].InterfaceIndex);
        }
    }
    else
    {
        ok_dec(Error, NO_ERROR);
        if (Error == NO_ERROR && InvertedError == NO_ERROR)
        {
            ok(Table->NumEntries > 0, "the table is empty\n");
            ok_dec(Inverted->NumEntries, Table->NumEntries);
            for (i = 0; i < Table->NumEntries && i < Inverted->NumEntries; i++)
            {
                ok(IsKnownInterface(Interfaces, Table->Table[i].HigherLayerInterfaceIndex),
                   "row %lu: unknown higher interface %lu\n", i, Table->Table[i].HigherLayerInterfaceIndex);
                ok(IsKnownInterface(Interfaces, Table->Table[i].LowerLayerInterfaceIndex),
                   "row %lu: unknown lower interface %lu\n", i, Table->Table[i].LowerLayerInterfaceIndex);
            }
        }
        if (Error == NO_ERROR)
            FreeMibTable(Table);
        if (InvertedError == NO_ERROR)
            FreeMibTable(Inverted);
    }

    FreeMibTable(Interfaces);
}
