/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the mixer library's walk of a KS filter topology
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <apitest.h>
#include <mmixer.h>

typedef struct _TOPOLOGY *PTOPOLOGY;

MIXER_STATUS MMixerCreateTopology(PMIXER_CONTEXT MixerContext, ULONG PinCount, PKSMULTIPLE_ITEM NodeConnections,
                                  PKSMULTIPLE_ITEM NodeTypes, PTOPOLOGY *OutTopology);
MIXER_STATUS MMixerAllocateTopologyPinArray(PMIXER_CONTEXT MixerContext, PTOPOLOGY Topology, PULONG *OutPins);
MIXER_STATUS MMixerGetAllUpOrDownstreamPinsFromPinIndex(PMIXER_CONTEXT MixerContext, PTOPOLOGY Topology, ULONG PinIndex,
                                                        ULONG bUpStream, PULONG OutPinsCount, PULONG OutPins);

static PVOID TestAlloc(ULONG NumberOfBytes)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, NumberOfBytes);
}

static VOID TestFree(PVOID Block)
{
    HeapFree(GetProcessHeap(), 0, Block);
}

static VOID TestCopy(PVOID Dst, PVOID Src, ULONG Length)
{
    RtlMoveMemory(Dst, Src, Length);
}

static MIXER_CONTEXT Context = { sizeof(MIXER_CONTEXT), NULL, TestAlloc, NULL, TestFree, NULL, NULL, TestCopy };

typedef struct
{
    KSMULTIPLE_ITEM Header;
    KSTOPOLOGY_CONNECTION Connections[3];
} TEST_CONNECTIONS;

typedef struct
{
    KSMULTIPLE_ITEM Header;
    GUID Types[2];
} TEST_NODE_TYPES;

static
VOID
ExpectWalk(
    PTOPOLOGY Topology,
    ULONG PinIndex,
    ULONG bUpStream,
    ULONG ExpectedPin)
{
    PULONG Pins = NULL;
    ULONG Count = 0;

    ok_int(MMixerAllocateTopologyPinArray(&Context, Topology, &Pins), MM_STATUS_SUCCESS);
    if (!Pins)
        return;
    ok_int(MMixerGetAllUpOrDownstreamPinsFromPinIndex(&Context, Topology, PinIndex, bUpStream, &Count, Pins), MM_STATUS_SUCCESS);
    ok(Count == 1, "pin %lu %s: %lu pins\n", PinIndex, bUpStream ? "upstream" : "downstream", Count);
    if (Count == 1)
        ok(Pins[0] == ExpectedPin, "pin %lu %s reaches pin %lu, expected %lu\n", PinIndex, bUpStream ? "upstream" : "downstream", Pins[0], ExpectedPin);
    TestFree(Pins);
}

static
PTOPOLOGY
BuildTopology(
    ULONG PinCount,
    const KSTOPOLOGY_CONNECTION *Connections,
    ULONG ConnectionCount,
    ULONG NodeCount)
{
    TEST_CONNECTIONS ConnectionList;
    TEST_NODE_TYPES NodeTypes;
    PTOPOLOGY Topology = NULL;
    ULONG Index;

    ZeroMemory(&ConnectionList, sizeof(ConnectionList));
    ZeroMemory(&NodeTypes, sizeof(NodeTypes));
    ConnectionList.Header.Count = ConnectionCount;
    ConnectionList.Header.Size = sizeof(KSMULTIPLE_ITEM) + ConnectionCount * sizeof(KSTOPOLOGY_CONNECTION);
    for (Index = 0; Index < ConnectionCount; Index++)
        ConnectionList.Connections[Index] = Connections[Index];
    NodeTypes.Header.Count = NodeCount;
    NodeTypes.Header.Size = sizeof(KSMULTIPLE_ITEM) + NodeCount * sizeof(GUID);
    for (Index = 0; Index < NodeCount; Index++)
        NodeTypes.Types[Index] = Index ? KSNODETYPE_MUTE : KSNODETYPE_VOLUME;

    ok_int(MMixerCreateTopology(&Context, PinCount, &ConnectionList.Header, &NodeTypes.Header, &Topology), MM_STATUS_SUCCESS);
    ok(Topology != NULL, "no topology\n");
    return Topology;
}

START_TEST(Topology)
{
    /* a bridge pin wired straight to the endpoint pin, as a jack-only topology filter is */
    static const KSTOPOLOGY_CONNECTION PinToPin[] =
    {
        { KSFILTER_NODE, 0, KSFILTER_NODE, 1 },
    };
    /* the same pins through a volume and a mute node */
    static const KSTOPOLOGY_CONNECTION ThroughNodes[] =
    {
        { KSFILTER_NODE, 0, 0, 1 },
        { 0, 0, 1, 1 },
        { 1, 0, KSFILTER_NODE, 1 },
    };
    /* a pin-to-pin link whose target pin is also reached from a node */
    static const KSTOPOLOGY_CONNECTION Mixed[] =
    {
        { KSFILTER_NODE, 2, KSFILTER_NODE, 1 },
        { KSFILTER_NODE, 0, 0, 1 },
        { 0, 0, KSFILTER_NODE, 1 },
    };
    PTOPOLOGY Topology;

    Topology = BuildTopology(2, PinToPin, RTL_NUMBER_OF(PinToPin), 0);
    if (Topology)
    {
        ExpectWalk(Topology, 0, FALSE, 1);
        ExpectWalk(Topology, 1, TRUE, 0);
    }

    Topology = BuildTopology(2, ThroughNodes, RTL_NUMBER_OF(ThroughNodes), 2);
    if (Topology)
    {
        ExpectWalk(Topology, 0, FALSE, 1);
        ExpectWalk(Topology, 1, TRUE, 0);
    }

    Topology = BuildTopology(3, Mixed, RTL_NUMBER_OF(Mixed), 1);
    if (Topology)
    {
        ExpectWalk(Topology, 2, FALSE, 1);
        ExpectWalk(Topology, 0, FALSE, 1);
    }
}
