/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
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
    KSTOPOLOGY_CONNECTION Connections[6];
} TEST_CONNECTIONS;

typedef struct
{
    KSMULTIPLE_ITEM Header;
    GUID Types[4];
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

/* A filter whose pins and nodes are connected as the test says. It has no physical connection to another filter */
typedef struct
{
    ULONG PinCount, NodeCount, ConnectionCount;
    const GUID *Nodes;
    const KSTOPOLOGY_CONNECTION *Connections;
    const KSPIN_DATAFLOW *DataFlows;
    const KSPIN_COMMUNICATION *Communications;
} TEST_FILTER;

static
MIXER_STATUS
Answer(
    PVOID Output,
    ULONG OutputSize,
    PULONG Returned,
    const VOID *Items,
    ULONG Count,
    ULONG ItemSize)
{
    PKSMULTIPLE_ITEM Header = Output;
    ULONG Size = sizeof(*Header) + Count * ItemSize;

    *Returned = Size;
    if (OutputSize < Size)
        return MM_STATUS_MORE_ENTRIES;
    Header->Size = Size;
    Header->Count = Count;
    RtlCopyMemory(Header + 1, Items, Count * ItemSize);
    return MM_STATUS_SUCCESS;
}

static
MIXER_STATUS
FilterControl(
    HANDLE Filter,
    ULONG Code,
    PVOID Input,
    ULONG InputSize,
    PVOID Output,
    ULONG OutputSize,
    PULONG Returned)
{
    static const KSDATARANGE_AUDIO Range =
    {
        { { sizeof(KSDATARANGE_AUDIO), 0, 0, 0, { STATIC_KSDATAFORMAT_TYPE_AUDIO }, { STATIC_KSDATAFORMAT_SUBTYPE_PCM },
            { STATIC_KSDATAFORMAT_SPECIFIER_WAVEFORMATEX } } }, 2, 16, 16, 48000, 48000
    };
    const TEST_FILTER *Test = Filter;
    PKSPROPERTY Property = Input;

    *Returned = 0;
    if (Code != IOCTL_KS_PROPERTY || InputSize < sizeof(*Property) || !(Property->Flags & KSPROPERTY_TYPE_GET))
        return MM_STATUS_UNSUCCESSFUL;
    if (IsEqualGUID(&Property->Set, &KSPROPSETID_Topology))
    {
        if (Property->Id == KSPROPERTY_TOPOLOGY_NODES)
            return Answer(Output, OutputSize, Returned, Test->Nodes, Test->NodeCount, sizeof(GUID));
        if (Property->Id == KSPROPERTY_TOPOLOGY_CONNECTIONS)
            return Answer(Output, OutputSize, Returned, Test->Connections, Test->ConnectionCount, sizeof(KSTOPOLOGY_CONNECTION));
    }
    if (IsEqualGUID(&Property->Set, &KSPROPSETID_Pin))
    {
        if (Property->Id == KSPROPERTY_PIN_CTYPES && OutputSize >= sizeof(ULONG))
        {
            *(PULONG)Output = Test->PinCount;
            *Returned = sizeof(ULONG);
            return MM_STATUS_SUCCESS;
        }
        if (Property->Id == KSPROPERTY_PIN_DATARANGES)
            return Answer(Output, OutputSize, Returned, &Range, 1, sizeof(Range));
        if (InputSize >= sizeof(KSP_PIN) && OutputSize >= sizeof(ULONG) && ((PKSP_PIN)Input)->PinId < Test->PinCount)
        {
            ULONG PinId = ((PKSP_PIN)Input)->PinId;

            *Returned = sizeof(ULONG);
            if (Property->Id == KSPROPERTY_PIN_DATAFLOW && Test->DataFlows)
            {
                *(PKSPIN_DATAFLOW)Output = Test->DataFlows[PinId];
                return MM_STATUS_SUCCESS;
            }
            if (Property->Id == KSPROPERTY_PIN_COMMUNICATION && Test->Communications)
            {
                *(PKSPIN_COMMUNICATION)Output = Test->Communications[PinId];
                return MM_STATUS_SUCCESS;
            }
            *Returned = 0;
        }
    }
    return MM_STATUS_UNSUCCESSFUL;
}

static MIXER_STATUS FilterOpen(LPWSTR Path, PHANDLE Filter)
{
    return MM_STATUS_UNSUCCESSFUL;
}

static MIXER_STATUS FilterClose(HANDLE Filter)
{
    return MM_STATUS_SUCCESS;
}

static MIXER_STATUS FilterOpenKey(HANDLE Key, LPWSTR SubKey, ULONG Access, PHANDLE OutKey)
{
    return MM_STATUS_UNSUCCESSFUL;
}

static MIXER_STATUS FilterQueryValue(HANDLE Key, LPWSTR Name, PVOID *Buffer, PULONG Length, PULONG Type)
{
    return MM_STATUS_UNSUCCESSFUL;
}

static MIXER_STATUS FilterEnumerate(PVOID EnumContext, ULONG Index, LPWSTR *Name, PHANDLE Filter, PHANDLE Key)
{
    static WCHAR FilterName[] = L"filter";

    if (Index != 0)
        return MM_STATUS_NO_MORE_DEVICES;
    *Name = FilterName;
    *Filter = EnumContext;
    *Key = EnumContext;
    return MM_STATUS_SUCCESS;
}

static
VOID
ExpectWaveDevices(
    const TEST_FILTER *Filter,
    ULONG ExpectedOut,
    ULONG ExpectedIn,
    ULONG ExpectedPin)
{
    MIXER_CONTEXT Mixer = { sizeof(Mixer), NULL, TestAlloc, FilterControl, TestFree, FilterOpen, FilterClose, TestCopy,
                            FilterOpenKey, FilterQueryValue, FilterClose, TestAlloc, TestFree };
    LPWSTR Path = NULL;
    ULONG Pin = ~0UL;

    ok_int(MMixerInitialize(&Mixer, FilterEnumerate, (PVOID)Filter), MM_STATUS_SUCCESS);
    ok(MMixerGetWaveOutCount(&Mixer) == ExpectedOut, "%lu wave out devices, expected %lu\n", MMixerGetWaveOutCount(&Mixer), ExpectedOut);
    ok(MMixerGetWaveInCount(&Mixer) == ExpectedIn, "%lu wave in devices, expected %lu\n", MMixerGetWaveInCount(&Mixer), ExpectedIn);
    if (!ExpectedOut && !ExpectedIn)
        return;
    ok_int(MMixerGetWaveConnector(&Mixer, 0, ExpectedIn != 0, &Path, &Pin), MM_STATUS_SUCCESS);
    ok(Pin == ExpectedPin, "the endpoint is at pin %lu, expected %lu\n", Pin, ExpectedPin);
    if (Path)
        TestFree(Path);
}

static
VOID
TestRenderConnector(VOID)
{
    /* the volume and mute nodes follow a bridge pin, as in a USB audio filter */
    static const GUID BridgedNodes[] =
    {
        { STATIC_KSNODETYPE_DAC }, { STATIC_KSNODETYPE_MUTE }, { STATIC_KSNODETYPE_VOLUME }, { STATIC_KSNODETYPE_SPEAKER }
    };
    static const KSTOPOLOGY_CONNECTION BridgedConnections[] =
    {
        { KSFILTER_NODE, 0, 0, 1 },
        { 0, 0, KSFILTER_NODE, 1 },
        { KSFILTER_NODE, 1, 1, 1 },
        { 1, 0, 2, 1 },
        { 2, 0, 3, 1 },
        { 3, 0, KSFILTER_NODE, 2 },
    };
    /* the nodes follow the converter directly */
    static const GUID DirectNodes[] = { { STATIC_KSNODETYPE_DAC }, { STATIC_KSNODETYPE_VOLUME } };
    static const KSTOPOLOGY_CONNECTION DirectConnections[] =
    {
        { KSFILTER_NODE, 0, 0, 1 },
        { 0, 0, 1, 1 },
        { 1, 0, KSFILTER_NODE, 1 },
    };
    static const TEST_FILTER Bridged =
        { 3, RTL_NUMBER_OF(BridgedNodes), RTL_NUMBER_OF(BridgedConnections), BridgedNodes, BridgedConnections };
    static const TEST_FILTER Direct =
        { 2, RTL_NUMBER_OF(DirectNodes), RTL_NUMBER_OF(DirectConnections), DirectNodes, DirectConnections };

    ExpectWaveDevices(&Bridged, 1, 0, 2);
    ExpectWaveDevices(&Direct, 1, 0, 1);
}

/* A filter that streams digital audio has no converter node: its streaming pin alone makes the device */
static
VOID
TestDigitalFilter(VOID)
{
    static const GUID MuteNode[] = { { STATIC_KSNODETYPE_MUTE } };
    static const KSTOPOLOGY_CONNECTION ThroughMute[] =
    {
        { KSFILTER_NODE, 0, 0, 1 },
        { 0, 0, KSFILTER_NODE, 1 },
    };
    static const KSTOPOLOGY_CONNECTION PinToPin[] =
    {
        { KSFILTER_NODE, 0, KSFILTER_NODE, 1 },
    };
    /* two branches that start at one node and meet again */
    static const GUID BranchNodes[] =
    {
        { STATIC_KSNODETYPE_SUM }, { STATIC_KSNODETYPE_VOLUME }, { STATIC_KSNODETYPE_MUTE }, { STATIC_KSNODETYPE_SUM }
    };
    static const KSTOPOLOGY_CONNECTION Branches[] =
    {
        { KSFILTER_NODE, 0, 0, 1 },
        { 0, 0, 1, 1 },
        { 0, 0, 2, 1 },
        { 1, 0, 3, 1 },
        { 2, 0, 3, 2 },
        { 3, 0, KSFILTER_NODE, 1 },
    };
    static const KSPIN_DATAFLOW Flows[] = { KSPIN_DATAFLOW_IN, KSPIN_DATAFLOW_OUT };
    static const KSPIN_COMMUNICATION Render[] = { KSPIN_COMMUNICATION_SINK, KSPIN_COMMUNICATION_NONE };
    static const KSPIN_COMMUNICATION RenderBridge[] = { KSPIN_COMMUNICATION_SINK, KSPIN_COMMUNICATION_BRIDGE };
    static const KSPIN_COMMUNICATION Capture[] = { KSPIN_COMMUNICATION_NONE, KSPIN_COMMUNICATION_SINK };
    static const KSPIN_COMMUNICATION Processor[] = { KSPIN_COMMUNICATION_SINK, KSPIN_COMMUNICATION_SOURCE };
    static const KSPIN_COMMUNICATION Jack[] = { KSPIN_COMMUNICATION_NONE, KSPIN_COMMUNICATION_NONE };
    static const TEST_FILTER RenderMute = { 2, 1, RTL_NUMBER_OF(ThroughMute), MuteNode, ThroughMute, Flows, Render };
    static const TEST_FILTER RenderBranches =
        { 2, RTL_NUMBER_OF(BranchNodes), RTL_NUMBER_OF(Branches), BranchNodes, Branches, Flows, Render };
    static const TEST_FILTER RenderPins = { 2, 0, RTL_NUMBER_OF(PinToPin), MuteNode, PinToPin, Flows, RenderBridge };
    static const TEST_FILTER CapturePins = { 2, 0, RTL_NUMBER_OF(PinToPin), MuteNode, PinToPin, Flows, Capture };
    static const TEST_FILTER ProcessorPins = { 2, 0, RTL_NUMBER_OF(PinToPin), MuteNode, PinToPin, Flows, Processor };
    static const TEST_FILTER JackPins = { 2, 0, RTL_NUMBER_OF(PinToPin), MuteNode, PinToPin, Flows, Jack };

    ExpectWaveDevices(&RenderMute, 1, 0, 1);
    ExpectWaveDevices(&RenderPins, 1, 0, 1);
    ExpectWaveDevices(&RenderBranches, 1, 0, 1);
    ExpectWaveDevices(&CapturePins, 0, 1, 0);
    ExpectWaveDevices(&ProcessorPins, 0, 0, 0);
    ExpectWaveDevices(&JackPins, 0, 0, 0);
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
    /* two branches that start at one node and meet again */
    static const KSTOPOLOGY_CONNECTION Branches[] =
    {
        { KSFILTER_NODE, 0, 0, 1 },
        { 0, 0, 1, 1 },
        { 0, 0, 2, 1 },
        { 1, 0, 3, 1 },
        { 2, 0, 3, 2 },
        { 3, 0, KSFILTER_NODE, 1 },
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

    Topology = BuildTopology(2, Branches, RTL_NUMBER_OF(Branches), 4);
    if (Topology)
    {
        ExpectWalk(Topology, 0, FALSE, 1);
        ExpectWalk(Topology, 1, TRUE, 0);
    }

    TestRenderConnector();
    TestDigitalFilter();
}
