/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the errors of the adapter list behind the list of all DNS servers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dnsapi/precomp.h"
#include <ws2ipdef.h>
#include <iphlpapi.h>
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <stdlib.h>
#include <string.h>

#define UNTOUCHED 0xCC

static int Outstanding;
static ULONG Calls, Resizes, ResizesWanted, AdapterCount;
static DWORD EnumerationError, AdapterError;

static void *TestAlloc(SIZE_T Size)
{
    void *Memory = malloc(Size);

    assert(Memory);
    memset(Memory, UNTOUCHED, Size);
    Outstanding++;
    return Memory;
}

static void TestFree(void *Memory)
{
    if (Memory)
        Outstanding--;
    free(Memory);
}

#undef GetProcessHeap
#undef HeapAlloc
#undef HeapReAlloc
#undef HeapFree
#define GetProcessHeap() NULL
#define HeapAlloc(Heap, Flags, Size) TestAlloc(Size)
#define HeapReAlloc(Heap, Flags, Memory, Size) realloc(Memory, Size)
#define HeapFree(Heap, Flags, Memory) TestFree(Memory)

ULONG WINAPI GetAdaptersAddresses(ULONG Family, ULONG Flags, PVOID Reserved, PIP_ADAPTER_ADDRESSES List, PULONG Size)
{
    ULONG Index;

    (void)Flags;
    assert(Family == AF_UNSPEC && !Reserved && List);
    Calls++;
    if (Resizes < ResizesWanted)
    {
        Resizes++;
        *Size *= 2;
        return ERROR_BUFFER_OVERFLOW;
    }
    if (EnumerationError)
        return EnumerationError;
    assert(*Size >= AdapterCount * sizeof(*List));
    memset(List, 0, AdapterCount * sizeof(*List));
    for (Index = 0; Index < AdapterCount; Index++)
    {
        List[Index].OperStatus = IfOperStatusUp;
        List[Index].IfType = IF_TYPE_ETHERNET_CSMACD;
        List[Index].AdapterName = Index ? "2" : "1";
        List[Index].Next = Index + 1 < AdapterCount ? &List[Index + 1] : NULL;
    }
    return ERROR_SUCCESS;
}

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCCH Source, int Length, LPWSTR Output, int Count)
{
    (void)CodePage; (void)Flags;
    assert(Length == -1 && Count >= 2);
    Output[0] = Source[0];
    Output[1] = 0;
    return 2;
}

typedef struct _DNS_SERVER_LIST *PTEST_SERVER_LIST;
static DNS_STATUS AppendAdapterDnsServers(PCWSTR AdapterName, USHORT Family, PTEST_SERVER_LIST List);

#include "all_dns_servers.h"

static DNS_STATUS AppendAdapterDnsServers(PCWSTR AdapterName, USHORT Family, PTEST_SERVER_LIST List)
{
    SOCKADDR_INET Address = {0};

    assert(Family == AF_INET);
    if (AdapterError)
        return AdapterError;
    List->First = List->Count;
    Address.Ipv4.sin_family = AF_INET;
    Address.Ipv4.sin_addr.s_addr = AdapterName[0];
    return AddDnsServer(List, &Address);
}

static void Check(ULONG Overflows, DWORD Error, DWORD ServerError, ULONG Adapters, DNS_STATUS Expected, ULONG Servers)
{
    union { DNS_ADDR_ARRAY Array; UCHAR Bytes[4096]; } Output;
    const DWORD Required = FIELD_OFFSET(DNS_ADDR_ARRAY, AddrArray[Servers]);
    DWORD Length;

    ResizesWanted = Overflows;
    EnumerationError = Error;
    AdapterError = ServerError;
    AdapterCount = Adapters;

    Calls = Resizes = 0;
    Length = 1234;
    HOST_CHECK(QueryDnsServerAddrArray(NULL, AF_INET, NULL, &Length) == Expected);
    HOST_CHECK(Length == (Expected ? 1234 : Required));
    HOST_CHECK(Calls == Overflows + 1);
    HOST_CHECK(Outstanding == 0);

    Calls = Resizes = 0;
    Length = sizeof(Output);
    memset(&Output, UNTOUCHED, sizeof(Output));
    HOST_CHECK(QueryDnsServerAddrArray(NULL, AF_INET, &Output.Array, &Length) == Expected);
    HOST_CHECK(Length == (Expected ? sizeof(Output) : Required));
    HOST_CHECK(Calls == Overflows + 1);
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(Expected ? Output.Bytes[0] == UNTOUCHED
                        : Output.Array.AddrCount == Servers && Output.Array.MaxCount == Servers);
}

int main(void)
{
    ULONG Overflows;

    for (Overflows = 0; Overflows < 3; Overflows++)
    {
        Check(Overflows, ERROR_SUCCESS, ERROR_SUCCESS, 2, ERROR_SUCCESS, 2);
        Check(Overflows, ERROR_NO_DATA, ERROR_SUCCESS, 0, ERROR_SUCCESS, 0);
        Check(Overflows, ERROR_NOT_ENOUGH_MEMORY, ERROR_SUCCESS, 0, ERROR_NOT_ENOUGH_MEMORY, 0);
        Check(Overflows, ERROR_INVALID_PARAMETER, ERROR_SUCCESS, 0, ERROR_INVALID_PARAMETER, 0);
        Check(Overflows, ERROR_SUCCESS, ERROR_NOT_ENOUGH_MEMORY, 2, ERROR_NOT_ENOUGH_MEMORY, 0);
    }
    return HOST_CHECK_DONE();
}
