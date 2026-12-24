/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the Network Interface and Network Adapter performance objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <apitest.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>

typedef enum _VALUE
{
    BytesTotal,
    PacketsTotal,
    PacketsReceived,
    PacketsSent,
    Bandwidth,
    BytesReceived,
    UnicastReceived,
    NonUnicastReceived,
    ReceivedDiscarded,
    ReceivedErrors,
    ReceivedUnknown,
    BytesSent,
    UnicastSent,
    NonUnicastSent,
    OutboundDiscarded,
    OutboundErrors,
    QueueLength,
    OffloadedConnections,
    ActiveConnections,
    CoalescedPackets,
    CoalescingExceptions,
    AveragePacketSize,
    ValueCount
} VALUE;

typedef struct _COUNTER_ROW
{
    PCWSTR Name;
    DWORD Type;
    LONG Scale;
} COUNTER_ROW;

static const COUNTER_ROW Rows[] =
{
    { L"Bytes Total/sec", 0x10410500, -4 },
    { L"Packets/sec", 0x10410500, -1 },
    { L"Packets Received/sec", 0x10410500, -1 },
    { L"Packets Sent/sec", 0x10410500, -1 },
    { L"Current Bandwidth", 0x00010100, -6 },
    { L"Bytes Received/sec", 0x10410500, -4 },
    { L"Packets Received Unicast/sec", 0x10410500, -1 },
    { L"Packets Received Non-Unicast/sec", 0x10410500, -1 },
    { L"Packets Received Discarded", 0x00010100, 0 },
    { L"Packets Received Errors", 0x00010100, 0 },
    { L"Packets Received Unknown", 0x00010100, 0 },
    { L"Bytes Sent/sec", 0x10410500, -4 },
    { L"Packets Sent Unicast/sec", 0x10410500, -1 },
    { L"Packets Sent Non-Unicast/sec", 0x10410500, -1 },
    { L"Packets Outbound Discarded", 0x00010100, 0 },
    { L"Packets Outbound Errors", 0x00010100, 0 },
    { L"Output Queue Length", 0x00010100, 0 },
    { L"Offloaded Connections", 0x00010100, 0 },
    { L"TCP Active RSC Connections", 0x00010100, 0 },
    { L"TCP RSC Coalesced Packets/sec", 0x10410500, 0 },
    { L"TCP RSC Exceptions/sec", 0x10410500, 0 },
    { L"TCP RSC Average Packet Size", 0x00010100, 0 },
};

C_ASSERT(ARRAYSIZE(Rows) == ValueCount);

typedef struct _SAMPLES
{
    PDH_RAW_COUNTER_ITEM_W *Items;
    DWORD Count;
} SAMPLES;

static DWORD (WINAPI *pGetIfTable2)(MIB_IF_TABLE2 **);
static VOID (WINAPI *pFreeMibTable)(PVOID);

static VOID
MakeInstanceName(
    _In_ PCWSTR Description,
    _Out_ PWSTR Name)
{
    static const WCHAR From[] = L"()#/\\", To[] = L"[]___";
    PCWSTR Found;

    while (*Description != UNICODE_NULL)
    {
        Found = wcschr(From, *Description);
        *Name++ = Found != NULL ? To[Found - From] : *Description;
        Description++;
    }
    *Name = UNICODE_NULL;
}

static BOOL
IsListed(
    _In_ const MIB_IF_ROW2 *Row)
{
    return Row->Type != IF_TYPE_SOFTWARE_LOOPBACK && !Row->InterfaceAndOperStatusFlags.FilterInterface &&
           Row->OperStatus != IfOperStatusNotPresent;
}

static const MIB_IF_ROW2 *
FindRow(
    _In_ const MIB_IF_TABLE2 *Table,
    _In_ PCWSTR Instance)
{
    WCHAR Name[IF_MAX_STRING_SIZE + 1];
    ULONG i;

    for (i = 0; i < Table->NumEntries; i++)
    {
        if (!IsListed(&Table->Table[i]))
            continue;
        MakeInstanceName(Table->Table[i].Description, Name);
        if (wcscmp(Name, Instance) == 0)
            return &Table->Table[i];
    }
    return NULL;
}

static VOID
CheckRange(
    _In_ PCWSTR Instance,
    _In_ VALUE Value,
    _In_ LONGLONG Actual,
    _In_ ULONG64 Before,
    _In_ ULONG64 After)
{
    ok((ULONG64)Actual >= Before, "%ls: %ls %I64d, at least %I64u\n", Instance, Rows[Value].Name, Actual, Before);
    ok((ULONG64)Actual <= After, "%ls: %ls %I64d, at most %I64u\n", Instance, Rows[Value].Name, Actual, After);
}

static VOID
CheckInstance(
    _In_ const SAMPLES *Samples,
    _In_ DWORD Position,
    _In_ const MIB_IF_ROW2 *Before,
    _In_ const MIB_IF_ROW2 *After)
{
    PCWSTR Instance = Samples[0].Items[Position].szName;
    LONGLONG Values[ValueCount];
    DWORD i;

    for (i = 0; i < ValueCount; i++)
        Values[i] = Samples[i].Items[Position].RawValue.FirstValue;
    CheckRange(Instance, BytesReceived, Values[BytesReceived], Before->InOctets, After->InOctets);
    CheckRange(Instance, BytesSent, Values[BytesSent], Before->OutOctets, After->OutOctets);
    CheckRange(Instance, UnicastReceived, Values[UnicastReceived], Before->InUcastPkts, After->InUcastPkts);
    CheckRange(Instance, NonUnicastReceived, Values[NonUnicastReceived], Before->InNUcastPkts, After->InNUcastPkts);
    CheckRange(Instance, UnicastSent, Values[UnicastSent], Before->OutUcastPkts, After->OutUcastPkts);
    CheckRange(Instance, NonUnicastSent, Values[NonUnicastSent], Before->OutNUcastPkts, After->OutNUcastPkts);
    CheckRange(Instance, ReceivedDiscarded, Values[ReceivedDiscarded], Before->InDiscards, After->InDiscards);
    CheckRange(Instance, ReceivedErrors, Values[ReceivedErrors], Before->InErrors, After->InErrors);
    CheckRange(Instance, OutboundErrors, Values[OutboundErrors], Before->OutErrors, After->OutErrors);
    ok(Values[BytesTotal] == Values[BytesReceived] + Values[BytesSent], "%ls: %I64d bytes, %I64d and %I64d\n", Instance,
       Values[BytesTotal], Values[BytesReceived], Values[BytesSent]);
    ok(Values[PacketsReceived] == Values[UnicastReceived] + Values[NonUnicastReceived],
       "%ls: %I64d packets received, %I64d and %I64d\n", Instance, Values[PacketsReceived], Values[UnicastReceived],
       Values[NonUnicastReceived]);
    ok(Values[PacketsSent] == Values[UnicastSent] + Values[NonUnicastSent],
       "%ls: %I64d packets sent, %I64d and %I64d\n", Instance, Values[PacketsSent], Values[UnicastSent],
       Values[NonUnicastSent]);
    ok(Values[PacketsTotal] == Values[PacketsReceived] + Values[PacketsSent], "%ls: %I64d packets, %I64d and %I64d\n",
       Instance, Values[PacketsTotal], Values[PacketsReceived], Values[PacketsSent]);
    ok((ULONG64)Values[Bandwidth] == Before->TransmitLinkSpeed, "%ls: speed %I64d, expected %I64u\n", Instance,
       Values[Bandwidth], Before->TransmitLinkSpeed);
}

static VOID
TestObject(
    _In_ PCWSTR Object,
    _In_ BOOL Complete)
{
    PDH_HCOUNTER Counters[ValueCount] = { NULL };
    SAMPLES Samples[ValueCount] = { { NULL } };
    MIB_IF_TABLE2 *Before = NULL, *After = NULL;
    DWORD Size = 2048, InstanceSize = 0, Expected = 0, Found = 0, i;
    WCHAR List[2048], Path[256];
    PDH_COUNTER_INFO_W *Info;
    const MIB_IF_ROW2 *Old, *New;
    PCWSTR Name = List;
    PDH_STATUS Status;
    PDH_HQUERY Query;
    BYTE Buffer[2048];
    BOOL Ready = TRUE;

    List[0] = UNICODE_NULL;
    Status = PdhEnumObjectItemsW(NULL, NULL, Object, List, &Size, NULL, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Object, Status);
    if (Status != PDH_MORE_DATA)
        return;
    Status = PdhOpenQueryW(NULL, 0, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    for (i = 0; i < ValueCount; i++)
    {
        ok(wcscmp(Name, Rows[i].Name) == 0, "%ls: counter %lu is '%ls'\n", Object, i, Name);
        if (*Name != UNICODE_NULL)
            Name += wcslen(Name) + 1;
        swprintf(Path, ARRAYSIZE(Path), L"\\%ls(*)\\%ls", Object, Rows[i].Name);
        Status = PdhAddCounterW(Query, Path, 0, &Counters[i]);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        if (Status != ERROR_SUCCESS)
        {
            Ready = FALSE;
            continue;
        }
        Info = (PDH_COUNTER_INFO_W *)Buffer;
        Size = sizeof(Buffer);
        Status = PdhGetCounterInfoW(Counters[i], FALSE, &Size, Info);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        ok(Info->dwType == Rows[i].Type, "%ls: type 0x%lx\n", Path, Info->dwType);
        ok(Info->lDefaultScale == Rows[i].Scale, "%ls: scale %ld\n", Path, Info->lDefaultScale);
    }
    ok(*Name == UNICODE_NULL, "%ls: extra counter '%ls'\n", Object, Name);
    if (Ready)
    {
        ok(pGetIfTable2(&Before) == NO_ERROR, "no interface table\n");
        Status = PdhCollectQueryData(Query);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Object, Status);
        ok(pGetIfTable2(&After) == NO_ERROR, "no interface table\n");
        Ready = Before != NULL && After != NULL && Status == ERROR_SUCCESS;
    }
    for (i = 0; Ready && i < ValueCount; i++)
    {
        Size = 0;
        Status = PdhGetRawCounterArrayW(Counters[i], &Size, &Samples[i].Count, NULL);
        ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Rows[i].Name, Status);
        Samples[i].Items = malloc(Size);
        Status = PdhGetRawCounterArrayW(Counters[i], &Size, &Samples[i].Count, Samples[i].Items);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Rows[i].Name, Status);
        ok(Samples[i].Count == Samples[0].Count, "%ls: %lu instances, first counter %lu\n", Rows[i].Name,
           Samples[i].Count, Samples[0].Count);
        Ready = Status == ERROR_SUCCESS && Samples[i].Count == Samples[0].Count;
    }
    for (i = 0; Ready && i < Before->NumEntries; i++)
    {
        if (IsListed(&Before->Table[i]))
            Expected++;
    }
    for (i = 0; Ready && i < Samples[0].Count; i++)
    {
        Old = FindRow(Before, Samples[0].Items[i].szName);
        New = FindRow(After, Samples[0].Items[i].szName);
        if (Complete)
            ok(Old != NULL, "%ls: unexpected instance '%ls'\n", Object, Samples[0].Items[i].szName);
        if (Old == NULL || New == NULL)
            continue;
        Found++;
        CheckInstance(Samples, i, Old, New);
    }
    ok(Expected != 0, "no network card\n");
    ok(Found == Expected, "%ls: %lu cards, expected %lu\n", Object, Found, Expected);
    for (i = 0; i < ValueCount; i++)
        free(Samples[i].Items);
    if (Before != NULL)
        pFreeMibTable(Before);
    if (After != NULL)
        pFreeMibTable(After);
    PdhCloseQuery(Query);
}

START_TEST(NetworkData)
{
    HMODULE Module = LoadLibraryW(L"iphlpapi.dll");

    pGetIfTable2 = (PVOID)GetProcAddress(Module, "GetIfTable2");
    pFreeMibTable = (PVOID)GetProcAddress(Module, "FreeMibTable");
    if (pGetIfTable2 == NULL || pFreeMibTable == NULL)
    {
        skip("no interface table\n");
        return;
    }
    TestObject(L"Network Interface", TRUE);
    TestObject(L"Network Adapter", FALSE);
    FreeLibrary(Module);
}
