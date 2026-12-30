/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the names of the software loopback interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdlib.h>
#include <string.h>

#define LOOPBACK_ALIAS L"Loopback Pseudo-Interface 1"
#define LOOPBACK_DESCRIPTION L"Software Loopback Interface 1"

START_TEST(LoopbackInterface)
{
    PMIB_IF_TABLE2 Table = NULL;
    PMIB_IF_ROW2 Loopback = NULL;
    PIP_ADAPTER_ADDRESSES Addresses, Adapter;
    MIB_IF_ROW2 Entry;
    WCHAR Alias[NDIS_IF_MAX_STRING_SIZE + 1];
    NET_LUID Luid;
    ULONG Index, Size, Found = 0;
    DWORD Result;

    Result = GetIfTable2(&Table);
    ok(Result == NO_ERROR, "GetIfTable2 returned %lu\n", Result);
    if (Result != NO_ERROR)
        return;
    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        if (Table->Table[Index].Type == IF_TYPE_SOFTWARE_LOOPBACK)
        {
            Loopback = &Table->Table[Index];
            Found++;
        }
    }
    ok(Found == 1, "%lu loopback interfaces\n", Found);
    if (!Loopback)
    {
        FreeMibTable(Table);
        return;
    }
    ok(!wcscmp(Loopback->Alias, LOOPBACK_ALIAS), "Alias is '%ls'\n", Loopback->Alias);
    ok(!wcscmp(Loopback->Description, LOOPBACK_DESCRIPTION), "Description is '%ls'\n", Loopback->Description);

    ZeroMemory(&Entry, sizeof(Entry));
    Entry.InterfaceLuid = Loopback->InterfaceLuid;
    Result = GetIfEntry2(&Entry);
    ok(Result == NO_ERROR, "GetIfEntry2 returned %lu\n", Result);
    ok(!wcscmp(Entry.Alias, LOOPBACK_ALIAS), "GetIfEntry2 alias is '%ls'\n", Entry.Alias);
    ok(!wcscmp(Entry.Description, LOOPBACK_DESCRIPTION), "GetIfEntry2 description is '%ls'\n", Entry.Description);

    Alias[0] = 0;
    Result = ConvertInterfaceLuidToAlias(&Loopback->InterfaceLuid, Alias, ARRAYSIZE(Alias));
    ok(Result == NO_ERROR, "ConvertInterfaceLuidToAlias returned %lu\n", Result);
    ok(!wcscmp(Alias, LOOPBACK_ALIAS), "ConvertInterfaceLuidToAlias gave '%ls'\n", Alias);
    Luid.Value = 0;
    Result = ConvertInterfaceAliasToLuid(LOOPBACK_ALIAS, &Luid);
    ok(Result == NO_ERROR, "ConvertInterfaceAliasToLuid returned %lu\n", Result);
    ok(Luid.Value == Loopback->InterfaceLuid.Value, "ConvertInterfaceAliasToLuid gave %I64x instead of %I64x\n",
       Luid.Value, Loopback->InterfaceLuid.Value);

    Size = 0;
    Result = GetAdaptersAddresses(AF_UNSPEC, 0, NULL, NULL, &Size);
    ok(Result == ERROR_BUFFER_OVERFLOW, "GetAdaptersAddresses returned %lu\n", Result);
    Addresses = malloc(Size);
    if (Addresses)
    {
        Result = GetAdaptersAddresses(AF_UNSPEC, 0, NULL, Addresses, &Size);
        ok(Result == NO_ERROR, "GetAdaptersAddresses returned %lu\n", Result);
        Found = 0;
        for (Adapter = Result == NO_ERROR ? Addresses : NULL; Adapter; Adapter = Adapter->Next)
        {
            if (Adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK)
                continue;
            ok(!wcscmp(Adapter->FriendlyName, LOOPBACK_ALIAS), "FriendlyName is '%ls'\n", Adapter->FriendlyName);
            ok(!wcscmp(Adapter->Description, LOOPBACK_DESCRIPTION), "Adapter description is '%ls'\n",
               Adapter->Description);
            Found++;
        }
        ok(Found == 1, "GetAdaptersAddresses gave %lu loopback adapters\n", Found);
        free(Addresses);
    }

    FreeMibTable(Table);
}
