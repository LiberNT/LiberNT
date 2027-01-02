/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NUMA topology
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

static BOOL
BasepNumaError(DWORD Error)
{
    SetLastError(Error);
    return FALSE;
}

static BOOL
BasepQueryNodes(SYSTEM_INFORMATION_CLASS Class, PSYSTEM_NUMA_INFORMATION Nodes)
{
    NTSTATUS Status = NtQuerySystemInformation(Class, Nodes, sizeof(*Nodes), NULL);

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    ASSERT(Nodes->HighestNodeNumber < MAXIMUM_NUMA_NODES);
    return TRUE;
}

static BOOL
BasepNodeMask(ULONG Node, PULONGLONG Mask)
{
    SYSTEM_NUMA_INFORMATION Nodes;

    if (!BasepQueryNodes(SystemNumaProcessorMap, &Nodes))
        return FALSE;
    if (Node > Nodes.HighestNodeNumber || Node >= MAXIMUM_NUMA_NODES)
        return BasepNumaError(ERROR_INVALID_PARAMETER);
    *Mask = Nodes.ActiveProcessorsAffinityMask[Node];
    return TRUE;
}

BOOL
WINAPI
GetNumaHighestNodeNumber(PULONG HighestNodeNumber)
{
    SYSTEM_NUMA_INFORMATION Nodes;

    if (!BasepQueryNodes(SystemNumaProcessorMap, &Nodes))
        return FALSE;
    *HighestNodeNumber = Nodes.HighestNodeNumber;
    return TRUE;
}

BOOLEAN
WINAPI
BasepIsValidNumaNode(ULONG Node)
{
    ULONG Highest;

    return GetNumaHighestNodeNumber(&Highest) && Node <= Highest;
}

BOOL
WINAPI
GetNumaNodeProcessorMask(UCHAR Node, PULONGLONG ProcessorMask)
{
    return BasepNodeMask(Node, ProcessorMask);
}

BOOL
WINAPI
GetNumaNodeProcessorMaskEx(USHORT Node, PGROUP_AFFINITY ProcessorMask)
{
    ULONGLONG Mask;

    if (!BasepNodeMask(Node, &Mask))
        return FALSE;
    RtlZeroMemory(ProcessorMask, sizeof(*ProcessorMask));
    ProcessorMask->Mask = (KAFFINITY)Mask;
    return TRUE;
}

BOOL
WINAPI
GetNumaNodeProcessorMask2(USHORT NodeNumber,
                          PGROUP_AFFINITY ProcessorMasks,
                          USHORT ProcessorMaskCount,
                          PUSHORT RequiredMaskCount)
{
    ULONGLONG Mask;

    if (!BasepNodeMask(NodeNumber, &Mask))
        return FALSE;

    /* TODO: report nodes that span several processor groups; only group 0 exists */
    *RequiredMaskCount = Mask != 0;
    if (!Mask)
        return TRUE;
    if (!ProcessorMaskCount)
        return BasepNumaError(ERROR_INSUFFICIENT_BUFFER);
    RtlZeroMemory(ProcessorMasks, sizeof(*ProcessorMasks));
    ProcessorMasks->Mask = (KAFFINITY)Mask;
    return TRUE;
}

BOOL
WINAPI
GetNumaProcessorNodeEx(PPROCESSOR_NUMBER Processor, PUSHORT NodeNumber)
{
    SYSTEM_NUMA_INFORMATION Nodes;
    ULONG Node;

    *NodeNumber = MAXUSHORT;
    if (Processor->Group != 0 || Processor->Reserved != 0 || Processor->Number >= 64)
        return BasepNumaError(ERROR_INVALID_PARAMETER);
    if (!BasepQueryNodes(SystemNumaProcessorMap, &Nodes))
        return FALSE;

    for (Node = 0; Node <= Nodes.HighestNodeNumber && Node < MAXIMUM_NUMA_NODES; Node++)
    {
        if (Nodes.ActiveProcessorsAffinityMask[Node] & (1ULL << Processor->Number))
        {
            *NodeNumber = (USHORT)Node;
            return TRUE;
        }
    }
    return BasepNumaError(ERROR_INVALID_PARAMETER);
}

BOOL
WINAPI
GetNumaProcessorNode(UCHAR Processor, PUCHAR NodeNumber)
{
    PROCESSOR_NUMBER Number = { 0, Processor, 0 };
    USHORT Node;
    BOOL Found = GetNumaProcessorNodeEx(&Number, &Node);

    *NodeNumber = (UCHAR)Node;
    return Found;
}

BOOL
WINAPI
GetNumaAvailableMemoryNodeEx(USHORT Node, PULONGLONG AvailableBytes)
{
    SYSTEM_NUMA_INFORMATION Nodes;

    if (!BasepQueryNodes(SystemNumaAvailableMemory, &Nodes))
        return FALSE;
    if (Node > Nodes.HighestNodeNumber || Node >= MAXIMUM_NUMA_NODES)
        return BasepNumaError(ERROR_INVALID_PARAMETER);
    *AvailableBytes = Nodes.AvailableMemory[Node];
    return TRUE;
}

BOOL
WINAPI
GetNumaAvailableMemoryNode(UCHAR Node, PULONGLONG AvailableBytes)
{
    return GetNumaAvailableMemoryNodeEx(Node, AvailableBytes);
}

BOOL
WINAPI
GetNumaProximityNodeEx(ULONG ProximityId, PUSHORT NodeNumber)
{
    SYSTEM_NUMA_PROXIMITY_MAP Map;
    NTSTATUS Status;

    Map.NodeProximityId = ProximityId;
    Status = NtQuerySystemInformation(SystemNumaProximityNodeInformation, &Map, sizeof(Map), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *NodeNumber = Map.NodeNumber;
    return TRUE;
}

BOOL
WINAPI
GetNumaProximityNode(ULONG ProximityId, PUCHAR NodeNumber)
{
    USHORT Node;

    if (!GetNumaProximityNodeEx(ProximityId, &Node))
        return FALSE;
    *NodeNumber = (UCHAR)Node;
    return TRUE;
}

BOOL
WINAPI
GetNumaNodeNumberFromHandle(HANDLE hFile, PUSHORT NodeNumber)
{
    FILE_NUMA_NODE_INFORMATION Information;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    Status = NtQueryInformationFile(hFile, &Iosb, &Information, sizeof(Information), FileNumaNodeInformation);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *NodeNumber = Information.NodeNumber;
    return TRUE;
}
