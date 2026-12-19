/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Describes the audio function as a filter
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

static const struct
{
    const GUID *Type;
    const KSAUTOMATION_TABLE *Automation;
} NodeTypes[] =
{
    [UaNodeConverter] = { NULL, &ConverterAutomation },
    [UaNodeSum] = { &KSNODETYPE_SUMGuid, &ConverterAutomation },
    [UaNodeSelector] = { &KSNODETYPE_MUXGuid, &SelectorAutomation },
    [UaNodeTone] = { &KSNODETYPE_TONEGuid, &ToneAutomation },
    [UaNodeLoudness] = { &KSNODETYPE_LOUDNESSGuid, &LoudnessAutomation },
    [UaNodeAutomaticGain] = { &KSNODETYPE_AGCGuid, &AutomaticGainAutomation },
    [UaNodeVolume] = { &KSNODETYPE_VOLUMEGuid, &VolumeAutomation },
    [UaNodeMute] = { &KSNODETYPE_MUTEGuid, &MuteAutomation }
};

static KSDATARANGE AnalogRange =
{
    { sizeof(KSDATARANGE), 0, 0, 0, { STATIC_KSDATAFORMAT_TYPE_AUDIO }, { STATIC_KSDATAFORMAT_SUBTYPE_ANALOG }, { STATIC_KSDATAFORMAT_SPECIFIER_NONE } }
};
static KSDATARANGE PlugRange =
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
static PKSDATARANGE PlugRanges[] = { &PlugRange };
static PKSDATARANGE MidiRanges[] = { (PKSDATARANGE)&MidiRange };

static
BOOLEAN
IsOffered(
    _In_ const UA_SETTING *Setting)
{
    return SettingSubtype(Setting) != NULL;
}

/* Data ranges of a sound pin: one for each rate of each setting of its terminal. Without arrays they are only counted */
static
ULONG
FillRanges(
    _In_ const UA_FUNCTION *Function,
    _In_ UCHAR Terminal,
    _Out_opt_ PKSDATARANGE_AUDIO Ranges,
    _Out_opt_ PKSDATARANGE *Pointers)
{
    static const GUID TypeAudio = { STATIC_KSDATAFORMAT_TYPE_AUDIO };
    static const GUID SpecifierWave = { STATIC_KSDATAFORMAT_SPECIFIER_WAVEFORMATEX };
    const UA_SETTING *Setting;
    PKSDATARANGE_AUDIO Range;
    ULONG Count = 0, i, j;

    for (i = 0; i < Function->SettingCount; i++)
    {
        Setting = &Function->Settings[i];
        if (Setting->Terminal != Terminal || !IsOffered(Setting))
            continue;
        for (j = 0; j < max(Setting->RateCount, 1); j++, Count++)
        {
            if (Ranges == NULL || Pointers == NULL)
                continue;
            Range = &Ranges[Count];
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
            Pointers[Count] = (PKSDATARANGE)Range;
        }
    }
    return Count;
}

static
VOID
DescribePin(
    _Out_ PKSPIN_DESCRIPTOR_EX Descriptor,
    _In_ const UA_PIN *Pin,
    _Out_ PGUID Category)
{
    const ULONG Processing = KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING | KSPIN_FLAG_INITIATE_PROCESSING_ON_EVERY_ARRIVAL | KSPIN_FLAG_PROCESS_IN_RUN_STATE_ONLY;

    Descriptor->PinDescriptor.DataFlow = Pin->In ? KSPIN_DATAFLOW_IN : KSPIN_DATAFLOW_OUT;
    Descriptor->PinDescriptor.Communication = KSPIN_COMMUNICATION_BRIDGE;
    Descriptor->PinDescriptor.Category = &KSCATEGORY_AUDIOGuid;
    Descriptor->PinDescriptor.DataRangesCount = 1;
    switch (Pin->Kind)
    {
        case UaPinSound:
            Descriptor->Dispatch = &SoundPinDispatch;
            Descriptor->AutomationTable = &SoundPinAutomation;
            Descriptor->AllocatorFraming = &SoundFraming;
            Descriptor->IntersectHandler = IntersectSound;
            Descriptor->InstancesPossible = 1;

            /* The stream goes on with silence when no frame waits */
            Descriptor->Flags = Processing | KSPIN_FLAG_FRAMES_NOT_REQUIRED_FOR_PROCESSING;
            Descriptor->PinDescriptor.Communication = KSPIN_COMMUNICATION_SINK;
            break;

        case UaPinMidi:
            Descriptor->Dispatch = &MidiPinDispatch;
            Descriptor->AllocatorFraming = &MidiFraming;
            Descriptor->IntersectHandler = IntersectMidi;
            Descriptor->InstancesPossible = 1;
            Descriptor->Flags = Processing;
            Descriptor->PinDescriptor.Communication = KSPIN_COMMUNICATION_SINK;
            Descriptor->PinDescriptor.DataRanges = MidiRanges;
            break;

        case UaPinPlug:
            Descriptor->PinDescriptor.DataRanges = PlugRanges;
            break;

        case UaPinBridge:
            Descriptor->PinDescriptor.DataRanges = AnalogRanges;

            /* The category of a bridge is the type of its terminal, for which a range of identifiers is set aside */
            INIT_USB_TERMINAL(Category, Pin->Terminal->Kind);
            Descriptor->PinDescriptor.Category = Category;
            break;
    }
}

static
VOID
DescribeFilter(
    _Inout_ PTOPOLOGY Topology)
{
    const UA_TOPOLOGY *Shape = Topology->Shape;
    PKSFILTER_DESCRIPTOR Filter = &Topology->Filter;
    BOOLEAN Render = FALSE, Capture = FALSE;
    ULONG i;

    for (i = 0; i < Shape->PinCount; i++)
    {
        if (Shape->Pins[i].Kind != UaPinSound && Shape->Pins[i].Kind != UaPinMidi)
            continue;
        Render |= Shape->Pins[i].In;
        Capture |= !Shape->Pins[i].In;
    }
    Topology->Categories[Filter->CategoriesCount++] = KSCATEGORY_AUDIOGuid;
    if (Render)
        Topology->Categories[Filter->CategoriesCount++] = KSCATEGORY_RENDERGuid;
    if (Capture)
        Topology->Categories[Filter->CategoriesCount++] = KSCATEGORY_CAPTUREGuid;
    ASSERT(Filter->CategoriesCount <= RTL_NUMBER_OF(Topology->Categories));
    C_ASSERT(sizeof(UA_CONNECTION) == sizeof(KSTOPOLOGY_CONNECTION));
    C_ASSERT(FIELD_OFFSET(UA_CONNECTION, ToNode) == FIELD_OFFSET(KSTOPOLOGY_CONNECTION, ToNode));
    C_ASSERT(UA_FILTER == KSFILTER_NODE);
    Filter->Version = KSFILTER_DESCRIPTOR_VERSION;
    Filter->Categories = Topology->Categories;
    Filter->PinDescriptorsCount = Shape->PinCount;
    Filter->PinDescriptorSize = sizeof(*Topology->Pins);
    Filter->PinDescriptors = Topology->Pins;
    Filter->NodeDescriptorsCount = Shape->NodeCount;
    Filter->NodeDescriptorSize = sizeof(*Topology->Nodes);
    Filter->NodeDescriptors = Topology->Nodes;
    Filter->ConnectionsCount = Shape->ConnectionCount;
    Filter->Connections = (const KSTOPOLOGY_CONNECTION *)Shape->Connections;
}

NTSTATUS
CreateTopology(
    _In_ PUA_DEVICE Usb,
    _Outptr_ PTOPOLOGY *Topology)
{
    ULONG RangeCount = 0, i, Count;
    PKSDATARANGE_AUDIO Ranges;
    PKSDATARANGE *Pointers;
    PUA_TOPOLOGY Shape;
    PTOPOLOGY Result;
    PGUID Categories;
    NTSTATUS Status;

    PAGED_CODE();
    *Topology = NULL;
    Status = UaCreateTopology(Usb->Function, UA_TOPOLOGY_CONVERTERS | UA_TOPOLOGY_MIDI, IsOffered, &Shape);
    if (!NT_SUCCESS(Status))
        return Status;
    for (i = 0; i < Shape->PinCount; i++)
    {
        if (Shape->Pins[i].Kind == UaPinSound)
            RangeCount += FillRanges(Usb->Function, Shape->Pins[i].Terminal->Id, NULL, NULL);
    }

    /* Arrays with the largest alignment come first */
    C_ASSERT(sizeof(TOPOLOGY) % sizeof(PVOID) == 0);
    C_ASSERT(sizeof(KSPIN_DESCRIPTOR_EX) % sizeof(PVOID) == 0);
    C_ASSERT(sizeof(KSDATARANGE_AUDIO) % sizeof(PVOID) == 0);
    Result = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Result) + Shape->PinCount * (sizeof(KSPIN_DESCRIPTOR_EX) + sizeof(GUID)) +
                                Shape->NodeCount * sizeof(KSNODE_DESCRIPTOR) + RangeCount * (sizeof(KSDATARANGE_AUDIO) + sizeof(PKSDATARANGE)), UA_TAG);
    if (Result == NULL)
    {
        ExFreePoolWithTag(Shape, UA_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Result->Shape = Shape;
    Result->Pins = (PKSPIN_DESCRIPTOR_EX)(Result + 1);
    Ranges = (PKSDATARANGE_AUDIO)(Result->Pins + Shape->PinCount);
    Result->Nodes = (PKSNODE_DESCRIPTOR)(Ranges + RangeCount);
    Pointers = (PKSDATARANGE *)(Result->Nodes + Shape->NodeCount);
    Categories = (PGUID)(Pointers + RangeCount);

    for (i = 0; i < Shape->PinCount; i++)
    {
        DescribePin(&Result->Pins[i], &Shape->Pins[i], &Categories[i]);
        if (Shape->Pins[i].Kind != UaPinSound)
            continue;
        Count = FillRanges(Usb->Function, Shape->Pins[i].Terminal->Id, Ranges, Pointers);
        Result->Pins[i].PinDescriptor.DataRanges = Pointers;
        Result->Pins[i].PinDescriptor.DataRangesCount = Count;
        Ranges += Count;
        Pointers += Count;
    }
    for (i = 0; i < Shape->NodeCount; i++)
    {
        Result->Nodes[i].AutomationTable = NodeTypes[Shape->Nodes[i].Kind].Automation;
        Result->Nodes[i].Type = Shape->Nodes[i].Kind != UaNodeConverter ? NodeTypes[Shape->Nodes[i].Kind].Type :
                                Shape->Nodes[i].Entity->Type == UaInputTerminal ? &KSNODETYPE_DACGuid : &KSNODETYPE_ADCGuid;
        Result->Nodes[i].Name = Result->Nodes[i].Type;
    }
    DescribeFilter(Result);
    *Topology = Result;
    return STATUS_SUCCESS;
}

VOID
FreeTopology(
    _In_ PTOPOLOGY Topology)
{
    ExFreePoolWithTag(Topology->Shape, UA_TAG);
    ExFreePoolWithTag(Topology, UA_TAG);
}
