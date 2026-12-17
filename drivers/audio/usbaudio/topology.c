/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Presents the audio function as a filter with pins and nodes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio.h"

#define GUID_OF(Name) static const GUID Name##Guid = { STATIC_##Name }
GUID_OF(KSCATEGORY_AUDIO);
GUID_OF(KSCATEGORY_RENDER);
GUID_OF(KSCATEGORY_CAPTURE);
GUID_OF(KSNODETYPE_DAC);
GUID_OF(KSNODETYPE_ADC);
GUID_OF(KSNODETYPE_SUM);
GUID_OF(KSNODETYPE_MUX);
GUID_OF(KSNODETYPE_TONE);
GUID_OF(KSNODETYPE_LOUDNESS);
GUID_OF(KSNODETYPE_AGC);
GUID_OF(KSNODETYPE_VOLUME);
GUID_OF(KSNODETYPE_MUTE);

#define CONTROL(Selector) (1UL << ((Selector) - 1))

/* Nodes that a feature unit can have, in the order in which the signal goes through them */
static const struct
{
    ULONG Controls;
    NODE_KIND Kind;
} FeatureNodes[] =
{
    { CONTROL(UA_FEATURE_BASS) | CONTROL(UA_FEATURE_MIDDLE) | CONTROL(UA_FEATURE_TREBLE) | CONTROL(UA_FEATURE_BASS_BOOST), NodeTone },
    { CONTROL(UA_FEATURE_LOUDNESS), NodeLoudness },
    { CONTROL(UA_FEATURE_AUTOMATIC_GAIN), NodeAutomaticGain },
    { CONTROL(UA_FEATURE_VOLUME), NodeVolume },
    { CONTROL(UA_FEATURE_MUTE), NodeMute }
};

static const struct
{
    const GUID *Type;
    const KSAUTOMATION_TABLE *Automation;
} NodeTypes[] =
{
    [NodeConverter] = { NULL, &ConverterAutomation },
    [NodeSum] = { &KSNODETYPE_SUMGuid, &ConverterAutomation },
    [NodeSelector] = { &KSNODETYPE_MUXGuid, &SelectorAutomation },
    [NodeTone] = { &KSNODETYPE_TONEGuid, &ToneAutomation },
    [NodeLoudness] = { &KSNODETYPE_LOUDNESSGuid, &LoudnessAutomation },
    [NodeAutomaticGain] = { &KSNODETYPE_AGCGuid, &AutomaticGainAutomation },
    [NodeVolume] = { &KSNODETYPE_VOLUMEGuid, &VolumeAutomation },
    [NodeMute] = { &KSNODETYPE_MUTEGuid, &MuteAutomation }
};

static KSDATARANGE AnalogRange =
{
    { sizeof(KSDATARANGE), 0, 0, 0, { STATIC_KSDATAFORMAT_TYPE_AUDIO }, { STATIC_KSDATAFORMAT_SUBTYPE_ANALOG }, { STATIC_KSDATAFORMAT_SPECIFIER_NONE } }
};
static KSDATARANGE CableRange =
{
    { sizeof(KSDATARANGE), 0, 0, 0, { STATIC_KSDATAFORMAT_TYPE_MUSIC }, { STATIC_KSDATAFORMAT_SUBTYPE_MIDI_BUS }, { STATIC_KSDATAFORMAT_SPECIFIER_NONE } }
};
static KSDATARANGE_MUSIC MidiRange =
{
    { { sizeof(KSDATARANGE_MUSIC), 0, 0, 0, { STATIC_KSDATAFORMAT_TYPE_MUSIC }, { STATIC_KSDATAFORMAT_SUBTYPE_MIDI }, { STATIC_KSDATAFORMAT_SPECIFIER_NONE } } },
    { STATIC_KSMUSIC_TECHNOLOGY_PORT },
    0,
    0,
    0xFFFF
};
static PKSDATARANGE AnalogRanges[] = { &AnalogRange };
static PKSDATARANGE CableRanges[] = { &CableRange };
static PKSDATARANGE MidiRanges[] = { (PKSDATARANGE)&MidiRange };

/* Counts first and writes then, with the same code: what has no array yet is only counted */
typedef struct _BUILDER
{
    PUA_FUNCTION Function;
    TOPOLOGY Counted;
    PTOPOLOGY Topology;
    ULONG RangeCount;
    PKSDATARANGE_AUDIO Ranges;
    PKSDATARANGE *RangePointers;
    PGUID PinCategories;
} BUILDER, *PBUILDER;

/* The first and the last node of an entity; an entity without nodes passes the signal on */
static
ULONG
FindNode(
    _In_ const TOPOLOGY *Topology,
    _In_ const UA_ENTITY *Entity,
    _In_ BOOLEAN Last)
{
    ULONG Found = KSFILTER_NODE, i;

    for (i = 0; i < Topology->NodeCount; i++)
    {
        if (Topology->Nodes[i].Entity == Entity)
        {
            Found = i;
            if (!Last)
                break;
        }
    }
    return Found;
}

static
ULONG
FindPin(
    _In_ const TOPOLOGY *Topology,
    _In_ const UA_ENTITY *Terminal)
{
    ULONG i;

    for (i = 0; i < Topology->PinCount; i++)
    {
        if (Topology->Pins[i].Kind != PinMidi && Topology->Pins[i].Terminal == Terminal)
            return i;
    }
    return MAXULONG;
}

static
VOID
AddNode(
    _Inout_ PBUILDER Builder,
    _In_ NODE_KIND Kind,
    _In_ PUA_ENTITY Entity)
{
    PTOPOLOGY Topology = Builder->Topology;

    if (Topology->Nodes != NULL)
    {
        Topology->Nodes[Topology->NodeCount].Kind = Kind;
        Topology->Nodes[Topology->NodeCount].Entity = Entity;
        Topology->NodeDescriptors[Topology->NodeCount].AutomationTable = NodeTypes[Kind].Automation;
        Topology->NodeDescriptors[Topology->NodeCount].Type = Kind != NodeConverter ? NodeTypes[Kind].Type :
                                                              Entity->Type == UaInputTerminal ? &KSNODETYPE_DACGuid : &KSNODETYPE_ADCGuid;
        Topology->NodeDescriptors[Topology->NodeCount].Name = Topology->NodeDescriptors[Topology->NodeCount].Type;
    }
    Topology->NodeCount++;
}

static
VOID
AddConnection(
    _Inout_ PBUILDER Builder,
    _In_ ULONG FromNode,
    _In_ ULONG FromPin,
    _In_ ULONG ToNode,
    _In_ ULONG ToPin)
{
    PTOPOLOGY Topology = Builder->Topology;
    const KSTOPOLOGY_CONNECTION Connection = { FromNode, FromPin, ToNode, ToPin };

    if (Topology->Connections != NULL)
        Topology->Connections[Topology->ConnectionCount] = Connection;
    Topology->ConnectionCount++;
}

static
BOOLEAN
HasSetting(
    _In_ const UA_FUNCTION *Function,
    _In_ UCHAR Terminal)
{
    ULONG i;

    for (i = 0; i < Function->SettingCount; i++)
    {
        if (Function->Settings[i].Terminal == Terminal && SettingSubtype(&Function->Settings[i]) != NULL)
            return TRUE;
    }
    return FALSE;
}

/* One data range for each rate of each setting of the terminal */
static
VOID
AddRanges(
    _Inout_ PBUILDER Builder,
    _In_ UCHAR Terminal,
    _Inout_opt_ PKSPIN_DESCRIPTOR Pin)
{
    static const GUID TypeAudio = { STATIC_KSDATAFORMAT_TYPE_AUDIO };
    static const GUID SpecifierWave = { STATIC_KSDATAFORMAT_SPECIFIER_WAVEFORMATEX };
    const UA_SETTING *Setting;
    PKSDATARANGE_AUDIO Range;
    ULONG i, j;

    if (Pin != NULL)
        Pin->DataRanges = &Builder->RangePointers[Builder->RangeCount];
    for (i = 0; i < Builder->Function->SettingCount; i++)
    {
        Setting = &Builder->Function->Settings[i];
        if (Setting->Terminal != Terminal || SettingSubtype(Setting) == NULL)
            continue;
        for (j = 0; j < max(Setting->RateCount, 1); j++, Builder->RangeCount++)
        {
            if (Pin == NULL)
                continue;
            Range = &Builder->Ranges[Builder->RangeCount];
            Range->DataRange.FormatSize = sizeof(*Range);
            Range->DataRange.SampleSize = (ULONG)Setting->Channels * Setting->ContainerBytes;
            Range->DataRange.MajorFormat = TypeAudio;
            Range->DataRange.SubFormat = *SettingSubtype(Setting);
            Range->DataRange.Specifier = SpecifierWave;
            Range->MaximumChannels = Setting->Channels;
            Range->MinimumBitsPerSample = 8UL * Setting->ContainerBytes;
            Range->MaximumBitsPerSample = 8UL * Setting->ContainerBytes;
            Range->MinimumSampleFrequency = UaReadRate(Setting->Rates + 3 * j);
            Range->MaximumSampleFrequency = Setting->RateCount != 0 ? Range->MinimumSampleFrequency : UaReadRate(Setting->Rates + 3);
            Builder->RangePointers[Builder->RangeCount] = (PKSDATARANGE)Range;
            Pin->DataRangesCount++;
        }
    }
}

static
VOID
AddPin(
    _Inout_ PBUILDER Builder,
    _In_ PIN_KIND Kind,
    _In_opt_ PUA_ENTITY Terminal,
    _In_opt_ const UA_CABLE *Cable,
    _In_ KSPIN_DATAFLOW DataFlow)
{
    PTOPOLOGY Topology = Builder->Topology;
    PKSPIN_DESCRIPTOR_EX Pin = NULL;

    if (Topology->Pins != NULL)
    {
        Topology->Pins[Topology->PinCount].Kind = Kind;
        Topology->Pins[Topology->PinCount].Terminal = Terminal;
        Topology->Pins[Topology->PinCount].Cable = Cable;
        Pin = &Topology->PinDescriptors[Topology->PinCount];
        Pin->PinDescriptor.DataFlow = DataFlow;
        Pin->PinDescriptor.Category = &KSCATEGORY_AUDIOGuid;
        Pin->PinDescriptor.Communication = Kind == PinBridge ? KSPIN_COMMUNICATION_BRIDGE : KSPIN_COMMUNICATION_SINK;
    }
    if (Kind == PinSound)
        AddRanges(Builder, Terminal->Id, Pin != NULL ? &Pin->PinDescriptor : NULL);
    if (Pin != NULL && Kind == PinSound)
    {
        Pin->Dispatch = &SoundPinDispatch;
        Pin->AutomationTable = &SoundPinAutomation;
        Pin->AllocatorFraming = &SoundFraming;
        Pin->IntersectHandler = IntersectSound;
        Pin->InstancesPossible = 1;
        Pin->Flags = KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING | KSPIN_FLAG_INITIATE_PROCESSING_ON_EVERY_ARRIVAL | KSPIN_FLAG_PROCESS_IN_RUN_STATE_ONLY |
                     KSPIN_FLAG_FRAMES_NOT_REQUIRED_FOR_PROCESSING;
    }
    else if (Pin != NULL && Kind == PinMidi)
    {
        Pin->Dispatch = &MidiPinDispatch;
        Pin->AllocatorFraming = &MidiFraming;
        Pin->IntersectHandler = IntersectMidi;
        Pin->InstancesPossible = 1;
        Pin->Flags = KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING | KSPIN_FLAG_INITIATE_PROCESSING_ON_EVERY_ARRIVAL | KSPIN_FLAG_PROCESS_IN_RUN_STATE_ONLY;
        Pin->PinDescriptor.DataRanges = MidiRanges;
        Pin->PinDescriptor.DataRangesCount = RTL_NUMBER_OF(MidiRanges);
    }
    else if (Pin != NULL)
    {
        Pin->PinDescriptor.DataRanges = Terminal != NULL ? AnalogRanges : CableRanges;
        Pin->PinDescriptor.DataRangesCount = 1;

        /* The category of a bridge is the type of its terminal, for which a range of identifiers is set aside */
        if (Terminal != NULL)
        {
            INIT_USB_TERMINAL(&Builder->PinCategories[Topology->PinCount], Terminal->Kind);
            Pin->PinDescriptor.Category = &Builder->PinCategories[Topology->PinCount];
        }
    }
    Topology->PinCount++;
}

static
VOID
AddFeatureNodes(
    _Inout_ PBUILDER Builder,
    _In_ PUA_ENTITY Entity)
{
    ULONG Controls = 0, i;

    for (i = 0; i <= Entity->Channels; i++)
        Controls |= Entity->Controls[i];
    for (i = 0; i < RTL_NUMBER_OF(FeatureNodes); i++)
    {
        if (Controls & FeatureNodes[i].Controls)
            AddNode(Builder, FeatureNodes[i].Kind, Entity);
    }
}

/* Where the signal behind an entity comes out; units without nodes are passed by way of their first input */
static
BOOLEAN
FindOutput(
    _In_ PBUILDER Builder,
    _In_ UCHAR Id,
    _Out_ PULONG Node,
    _Out_ PULONG Pin)
{
    PUA_ENTITY Entity;
    ULONG i;

    for (i = 0; i <= Builder->Function->EntityCount; i++)
    {
        Entity = UaFindEntity(Builder->Function, Id);
        if (Entity == NULL)
            return FALSE;
        *Node = FindNode(Builder->Topology, Entity, TRUE);
        *Pin = KSNODEPIN_STANDARD_OUT;
        if (*Node != KSFILTER_NODE)
            return TRUE;
        if (Entity->Type == UaInputTerminal)
        {
            *Pin = FindPin(Builder->Topology, Entity);
            return *Pin != MAXULONG;
        }
        if (Entity->SourceCount == 0)
            return FALSE;
        Id = Entity->Sources[0];
    }
    return FALSE;
}

static
VOID
ConnectEntity(
    _Inout_ PBUILDER Builder,
    _In_ PUA_ENTITY Entity)
{
    PTOPOLOGY Topology = Builder->Topology;
    ULONG First = FindNode(Topology, Entity, FALSE), Last = FindNode(Topology, Entity, TRUE), Pin = FindPin(Topology, Entity), Node, NodePin, i;

    if (Entity->Type == UaInputTerminal)
    {
        if (First != KSFILTER_NODE)
            AddConnection(Builder, KSFILTER_NODE, Pin, First, KSNODEPIN_STANDARD_IN);
        return;
    }

    /* The nodes of one feature unit follow each other */
    for (i = First; First != KSFILTER_NODE && i < Last; i++)
        AddConnection(Builder, i, KSNODEPIN_STANDARD_OUT, i + 1, KSNODEPIN_STANDARD_IN);
    if (Entity->Type == UaOutputTerminal && Pin == MAXULONG)
        return;
    if (Entity->Type == UaOutputTerminal && Last != KSFILTER_NODE)
        AddConnection(Builder, Last, KSNODEPIN_STANDARD_OUT, KSFILTER_NODE, Pin);
    if (First == KSFILTER_NODE && Entity->Type != UaOutputTerminal)
        return;
    for (i = 0; i < Entity->SourceCount; i++)
    {
        if (FindOutput(Builder, Entity->Sources[i], &Node, &NodePin))
            AddConnection(Builder, Node, NodePin, First, First != KSFILTER_NODE ? KSNODEPIN_STANDARD_IN + i : Pin);
    }
}

static
VOID
Build(
    _Inout_ PBUILDER Builder)
{
    PUA_FUNCTION Function = Builder->Function;
    PTOPOLOGY Topology = Builder->Topology;
    KSPIN_DATAFLOW DataFlow;
    PUA_ENTITY Entity;
    ULONG i, First;

    Topology->PinCount = 0;
    Topology->NodeCount = 0;
    Topology->ConnectionCount = 0;
    Builder->RangeCount = 0;
    for (i = 0; i < Function->EntityCount; i++)
    {
        Entity = &Function->Entities[i];
        DataFlow = Entity->Type == UaInputTerminal ? KSPIN_DATAFLOW_IN : KSPIN_DATAFLOW_OUT;
        switch (Entity->Type)
        {
            case UaInputTerminal:
            case UaOutputTerminal:
                if (Entity->Kind != UA_TERMINAL_STREAMING)
                {
                    AddPin(Builder, PinBridge, Entity, NULL, DataFlow);
                }
                else if (HasSetting(Function, Entity->Id))
                {
                    AddPin(Builder, PinSound, Entity, NULL, DataFlow);
                    AddNode(Builder, NodeConverter, Entity);
                }
                break;

            case UaMixerUnit:
                /* TODO: the levels of mixers that can be programmed; every input is mixed as the device has it */
                AddNode(Builder, NodeSum, Entity);
                break;

            case UaSelectorUnit:
                AddNode(Builder, NodeSelector, Entity);
                break;

            case UaFeatureUnit:
                AddFeatureNodes(Builder, Entity);
                break;

            default:
                /* TODO: controls of processing, effect and extension units */
                break;
        }
    }

    /* Every MIDI cable has a pin for the programs and one for the plug */
    for (i = 0; i < Function->CableCount; i++)
    {
        First = Topology->PinCount;
        DataFlow = Function->Cables[i].Input ? KSPIN_DATAFLOW_OUT : KSPIN_DATAFLOW_IN;
        AddPin(Builder, PinMidi, NULL, &Function->Cables[i], DataFlow);
        AddPin(Builder, PinBridge, NULL, &Function->Cables[i], DataFlow == KSPIN_DATAFLOW_IN ? KSPIN_DATAFLOW_OUT : KSPIN_DATAFLOW_IN);
        AddConnection(Builder, KSFILTER_NODE, DataFlow == KSPIN_DATAFLOW_IN ? First : First + 1, KSFILTER_NODE, DataFlow == KSPIN_DATAFLOW_IN ? First + 1 : First);
    }
    if (Topology->Nodes == NULL)
        return;
    for (i = 0; i < Function->EntityCount; i++)
    {
        if (Function->Entities[i].Type <= UaFeatureUnit)
            ConnectEntity(Builder, &Function->Entities[i]);
    }
}

static
VOID
DescribeFilter(
    _Inout_ PTOPOLOGY Topology)
{
    PKSFILTER_DESCRIPTOR Filter = &Topology->Filter;
    BOOLEAN Render = FALSE, Capture = FALSE;
    ULONG i;

    for (i = 0; i < Topology->PinCount; i++)
    {
        if (Topology->Pins[i].Kind == PinBridge)
            continue;
        if (Topology->PinDescriptors[i].PinDescriptor.DataFlow == KSPIN_DATAFLOW_IN)
            Render = TRUE;
        else
            Capture = TRUE;
    }
    Topology->Categories[Filter->CategoriesCount++] = KSCATEGORY_AUDIOGuid;
    if (Render)
        Topology->Categories[Filter->CategoriesCount++] = KSCATEGORY_RENDERGuid;
    if (Capture)
        Topology->Categories[Filter->CategoriesCount++] = KSCATEGORY_CAPTUREGuid;
    ASSERT(Filter->CategoriesCount <= RTL_NUMBER_OF(Topology->Categories));
    Filter->Version = KSFILTER_DESCRIPTOR_VERSION;
    Filter->ReferenceGuid = NULL;
    Filter->Categories = Topology->Categories;
    Filter->PinDescriptorsCount = Topology->PinCount;
    Filter->PinDescriptorSize = sizeof(*Topology->PinDescriptors);
    Filter->PinDescriptors = Topology->PinDescriptors;
    Filter->NodeDescriptorsCount = Topology->NodeCount;
    Filter->NodeDescriptorSize = sizeof(*Topology->NodeDescriptors);
    Filter->NodeDescriptors = Topology->NodeDescriptors;
    Filter->ConnectionsCount = Topology->ConnectionCount;
    Filter->Connections = Topology->Connections;
}

NTSTATUS
CreateTopology(
    _In_ PUA_DEVICE Usb,
    _Outptr_ PTOPOLOGY *Topology)
{
    BUILDER Builder = { .Function = Usb->Function };
    ULONG Pins, Nodes, Connections, Ranges, i;
    PTOPOLOGY Result;
    PUCHAR Next;
    SIZE_T Size;

    PAGED_CODE();
    *Topology = NULL;
    Builder.Topology = &Builder.Counted;
    Build(&Builder);
    Pins = Builder.Counted.PinCount;
    Nodes = Builder.Counted.NodeCount;
    Ranges = Builder.RangeCount;
    if (Pins == 0)
        return STATUS_NOT_SUPPORTED;

    /* Every source of an entity makes one connection at most, and so does every node and every cable */
    Connections = Nodes + Builder.Counted.ConnectionCount;
    for (i = 0; i < Usb->Function->EntityCount; i++)
        Connections += 1UL + Usb->Function->Entities[i].SourceCount;

    Size = sizeof(*Result) + Pins * (sizeof(KSPIN_DESCRIPTOR_EX) + sizeof(PIN) + sizeof(GUID)) + Nodes * (sizeof(KSNODE_DESCRIPTOR) + sizeof(NODE)) +
           Ranges * (sizeof(KSDATARANGE_AUDIO) + sizeof(PKSDATARANGE)) + Connections * sizeof(KSTOPOLOGY_CONNECTION);
    Result = ExAllocatePoolZero(NonPagedPoolNx, Size, UA_TAG);
    if (Result == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    /* Arrays with the largest alignment come first */
    Next = (PUCHAR)(Result + 1);
    Result->PinDescriptors = (PKSPIN_DESCRIPTOR_EX)Next;
    Next += Pins * sizeof(KSPIN_DESCRIPTOR_EX);
    Builder.Ranges = (PKSDATARANGE_AUDIO)Next;
    Next += Ranges * sizeof(KSDATARANGE_AUDIO);
    Result->NodeDescriptors = (PKSNODE_DESCRIPTOR)Next;
    Next += Nodes * sizeof(KSNODE_DESCRIPTOR);
    Result->Pins = (PPIN)Next;
    Next += Pins * sizeof(PIN);
    Result->Nodes = (PNODE)Next;
    Next += Nodes * sizeof(NODE);
    Builder.RangePointers = (PKSDATARANGE *)Next;
    Next += Ranges * sizeof(PKSDATARANGE);
    Builder.PinCategories = (PGUID)Next;
    Next += Pins * sizeof(GUID);
    Result->Connections = (PKSTOPOLOGY_CONNECTION)Next;
    Next += Connections * sizeof(KSTOPOLOGY_CONNECTION);
    ASSERT(Next == (PUCHAR)Result + Size);
    C_ASSERT(sizeof(KSPIN_DESCRIPTOR_EX) % sizeof(PVOID) == 0);
    C_ASSERT(sizeof(KSDATARANGE_AUDIO) % TYPE_ALIGNMENT(KSDATARANGE_AUDIO) == 0);

    Builder.Topology = Result;
    Build(&Builder);
    ASSERT(Result->PinCount == Pins);
    ASSERT(Result->NodeCount == Nodes);
    ASSERT(Builder.RangeCount == Ranges);
    ASSERT(Result->ConnectionCount <= Connections);
    DescribeFilter(Result);
    *Topology = Result;
    return STATUS_SUCCESS;
}

VOID
FreeTopology(
    _In_ PTOPOLOGY Topology)
{
    ExFreePoolWithTag(Topology, UA_TAG);
}
