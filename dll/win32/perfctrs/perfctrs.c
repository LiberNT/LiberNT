/*
 * PROJECT:     LiberNT Network Performance Counters
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network Interface and Network Adapter performance objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <winperf.h>

#include <perfprov.h>

#define OBJECT_NETWORK_INTERFACE 510
#define OBJECT_NETWORK_ADAPTER 1820

typedef enum _NETWORK_VALUE
{
    NetworkBytes,
    NetworkPackets,
    NetworkPacketsReceived,
    NetworkPacketsSent,
    NetworkBandwidth,
    NetworkBytesReceived,
    NetworkUnicastReceived,
    NetworkNonUnicastReceived,
    NetworkReceivedDiscarded,
    NetworkReceivedErrors,
    NetworkReceivedUnknown,
    NetworkBytesSent,
    NetworkUnicastSent,
    NetworkNonUnicastSent,
    NetworkOutboundDiscarded,
    NetworkOutboundErrors,
    NetworkQueueLength,
    NetworkOffloadedConnections,
    NetworkCoalescingConnections,
    NetworkCoalescedPackets,
    NetworkCoalescingExceptions,
    NetworkCoalescedPacketSize,
    NetworkValueCount
} NETWORK_VALUE;

static const PERF_COUNTER_LAYOUT NetworkCounters[] =
{
    { 388, 513, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 8 },
    { 400, 515, -1, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 16 },
    { 266, 517, -1, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 24 },
    { 452, 519, -1, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 32 },
    { 520, 521, -6, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 40 },
    { 264, 523, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 48 },
    { 524, 525, -1, PERF_DETAIL_EXPERT, PERF_COUNTER_BULK_COUNT, 8, 56 },
    { 526, 527, -1, PERF_DETAIL_EXPERT, PERF_COUNTER_BULK_COUNT, 8, 64 },
    { 528, 529, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 72 },
    { 530, 531, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 80 },
    { 532, 533, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 88 },
    { 506, 535, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 96 },
    { 536, 537, -1, PERF_DETAIL_EXPERT, PERF_COUNTER_BULK_COUNT, 8, 104 },
    { 538, 539, -1, PERF_DETAIL_EXPERT, PERF_COUNTER_BULK_COUNT, 8, 112 },
    { 540, 541, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 120 },
    { 542, 543, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 128 },
    { 544, 545, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 136 },
    { 1596, 1597, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 144 },
    { 1598, 1599, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 152 },
    { 1600, 1601, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 160 },
    { 1602, 1603, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 168 },
    { 1604, 1605, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 176 },
};

C_ASSERT(ARRAYSIZE(NetworkCounters) == NetworkValueCount);

static const PERF_OBJECT_LAYOUT InterfaceLayout =
{
    OBJECT_NETWORK_INTERFACE, OBJECT_NETWORK_INTERFACE + 1, PERF_DETAIL_ADVANCED, 0, 192, ARRAYSIZE(NetworkCounters),
    NetworkCounters
};

static const PERF_OBJECT_LAYOUT AdapterLayout =
{
    OBJECT_NETWORK_ADAPTER, OBJECT_NETWORK_ADAPTER + 1, PERF_DETAIL_ADVANCED, 0, 192, ARRAYSIZE(NetworkCounters),
    NetworkCounters
};

static SIZE_T
GetInstanceName(
    _In_ const MIB_IF_ROW2 *Row,
    _Out_writes_(IF_MAX_STRING_SIZE + 1) PWSTR Name)
{
    SIZE_T i;

    for (i = 0; i < IF_MAX_STRING_SIZE && Row->Description[i] != UNICODE_NULL; i++)
    {
        switch (Row->Description[i])
        {
            case L'(':
                Name[i] = L'[';
                break;
            case L')':
                Name[i] = L']';
                break;
            case L'#':
            case L'/':
            case L'\\':
                Name[i] = L'_';
                break;
            default:
                Name[i] = Row->Description[i];
                break;
        }
    }
    Name[i] = UNICODE_NULL;
    return i;
}

static VOID
GetValues(
    _In_ const MIB_IF_ROW2 *Row,
    _Out_writes_(NetworkValueCount) PULONGLONG Values)
{
    ZeroMemory(Values, NetworkValueCount * sizeof(*Values));
    Values[NetworkBytesReceived] = Row->InOctets;
    Values[NetworkBytesSent] = Row->OutOctets;
    Values[NetworkBytes] = Row->InOctets + Row->OutOctets;
    Values[NetworkUnicastReceived] = Row->InUcastPkts;
    Values[NetworkNonUnicastReceived] = Row->InNUcastPkts;
    Values[NetworkPacketsReceived] = Row->InUcastPkts + Row->InNUcastPkts;
    Values[NetworkUnicastSent] = Row->OutUcastPkts;
    Values[NetworkNonUnicastSent] = Row->OutNUcastPkts;
    Values[NetworkPacketsSent] = Row->OutUcastPkts + Row->OutNUcastPkts;
    Values[NetworkPackets] = Values[NetworkPacketsReceived] + Values[NetworkPacketsSent];
    Values[NetworkBandwidth] = Row->TransmitLinkSpeed;
    Values[NetworkReceivedDiscarded] = Row->InDiscards;
    Values[NetworkReceivedErrors] = Row->InErrors;
    Values[NetworkReceivedUnknown] = Row->InUnknownProtos;
    Values[NetworkOutboundDiscarded] = Row->OutDiscards;
    Values[NetworkOutboundErrors] = Row->OutErrors;
    Values[NetworkQueueLength] = Row->OutQLen;
}

static VOID
WriteAdapters(
    _Inout_ PPERF_WRITER Writer,
    _In_ const PERF_OBJECT_LAYOUT *Layout,
    _In_ const MIB_IF_TABLE2 *Table)
{
    ULONGLONG Values[NetworkValueCount];
    WCHAR Name[IF_MAX_STRING_SIZE + 1];
    const MIB_IF_ROW2 *Row;
    SIZE_T Length;
    ULONG i;

    PerfBeginObject(Writer, Layout, 0, 0);
    for (i = 0; i < Table->NumEntries; i++)
    {
        Row = &Table->Table[i];
        if (Row->Type == IF_TYPE_SOFTWARE_LOOPBACK || Row->InterfaceAndOperStatusFlags.FilterInterface)
            continue;
        if (Layout == &InterfaceLayout && Row->OperStatus == IfOperStatusNotPresent)
            continue;
        Length = GetInstanceName(Row, Name);
        GetValues(Row, Values);
        PerfWriteInstance(Writer, Name, Length, 0, 0, Values);
    }
    PerfEndObject(Writer);
}

DWORD
WINAPI
OpenTcpIpPerformanceData(
    _In_opt_ LPWSTR DeviceNames)
{
    return ERROR_SUCCESS;
}

DWORD
WINAPI
CloseTcpIpPerformanceData(VOID)
{
    return ERROR_SUCCESS;
}

DWORD
WINAPI
CollectTcpIpPerformanceData(
    _In_opt_ LPWSTR Query,
    _Inout_ LPVOID *Data,
    _Inout_ LPDWORD TotalBytes,
    _Out_ LPDWORD ObjectCount)
{
    MIB_IF_TABLE2 *Table;
    BOOL Interfaces, Adapters;
    PERF_WRITER Writer;
    DWORD Status;

    if (Data == NULL || *Data == NULL || TotalBytes == NULL || ObjectCount == NULL)
        return ERROR_INVALID_PARAMETER;
    PerfInitializeWriter(&Writer, *Data, *TotalBytes);
    Interfaces = PerfIsObjectWanted(Query, OBJECT_NETWORK_INTERFACE);
    Adapters = PerfIsObjectWanted(Query, OBJECT_NETWORK_ADAPTER);
    if (Interfaces || Adapters)
    {
        Status = GetIfTable2(&Table);
        if (Status != ERROR_SUCCESS)
        {
            *TotalBytes = 0;
            *ObjectCount = 0;
            return Status;
        }
        if (Interfaces)
            WriteAdapters(&Writer, &InterfaceLayout, Table);
        if (Adapters)
            WriteAdapters(&Writer, &AdapterLayout, Table);
        FreeMibTable(Table);
    }
    return PerfFinishWriter(&Writer, Data, TotalBytes, ObjectCount);
}
