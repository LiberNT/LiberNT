/*
 * PROJECT:     LiberNT USB Audio Class 2 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The filter with the terminals and the controls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio2.hpp"
#include <ntstrsafe.h>

#define MAXIMUM_JACKS 16

static const KSDATARANGE AnalogRange =
{
    { sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG) }, { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) } }
};
static const PKSDATARANGE AnalogRanges[] = { const_cast<PKSDATARANGE>(&AnalogRange) };
static const GUID AudioSet = { STATICGUIDOF(KSPROPSETID_Audio) };
static const GUID CategoryAudio = { STATICGUIDOF(KSCATEGORY_AUDIO) };
static const GUID Categories[] = { { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_TOPOLOGY) } };

class CTopology : public IMiniportTopology, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CTopology);
    ~CTopology();
    IMP_IMiniportTopology;

    NTSTATUS Prepare(_In_ CFunction *Function);
    static NTSTATUS NTAPI PropertyOfNode(_In_ PPCPROPERTY_REQUEST Request);
    static NTSTATUS NTAPI PropertyOfJack(_In_ PPCPROPERTY_REQUEST Request);

private:
    NTSTATUS Level(_In_ PPCPROPERTY_REQUEST Request, _In_ PUA_ENTITY Entity, _In_ UCHAR Selector);
    NTSTATUS Switch(_In_ PPCPROPERTY_REQUEST Request, _In_ PUA_ENTITY Entity, _In_ UCHAR Selector);
    NTSTATUS Source(_In_ PPCPROPERTY_REQUEST Request, _In_ PUA_ENTITY Entity);

    CFunction *m_Function;
    PPCPIN_DESCRIPTOR m_Pins;
    PPCNODE_DESCRIPTOR m_Nodes;
    PGUID m_PinCategories;
    PCFILTER_DESCRIPTOR m_Filter;
};

static const GUID JackSet = { STATICGUIDOF(KSPROPSETID_Jack) };
static const PCPROPERTY_ITEM JackItems[] =
{
    { &JackSet, KSPROPERTY_JACK_DESCRIPTION, KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT, CTopology::PropertyOfJack },
    { &JackSet, KSPROPERTY_JACK_DESCRIPTION2, KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT, CTopology::PropertyOfJack }
};
DEFINE_PCAUTOMATION_TABLE_PROP(FilterAutomation, JackItems);

/* Every node gets only the properties that fit its kind; the handler finds the control by the property */
#define NODE_ITEM(Id, Flags) { &AudioSet, Id, (Flags) | KSPROPERTY_TYPE_BASICSUPPORT, CTopology::PropertyOfNode }
#define READ_WRITE (KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET)
#define NODE_AUTOMATION(Name, ...) \
    static const PCPROPERTY_ITEM Name##Items[] = { __VA_ARGS__, NODE_ITEM(KSPROPERTY_AUDIO_CPU_RESOURCES, KSPROPERTY_TYPE_GET) }; \
    DEFINE_PCAUTOMATION_TABLE_PROP(Name##Automation, Name##Items)

NODE_AUTOMATION(Volume, NODE_ITEM(KSPROPERTY_AUDIO_VOLUMELEVEL, READ_WRITE));
NODE_AUTOMATION(Mute, NODE_ITEM(KSPROPERTY_AUDIO_MUTE, READ_WRITE));
NODE_AUTOMATION(AutomaticGain, NODE_ITEM(KSPROPERTY_AUDIO_AGC, READ_WRITE));
NODE_AUTOMATION(Loudness, NODE_ITEM(KSPROPERTY_AUDIO_LOUDNESS, READ_WRITE));
NODE_AUTOMATION(Selector, NODE_ITEM(KSPROPERTY_AUDIO_MUX_SOURCE, READ_WRITE));
NODE_AUTOMATION(Tone, NODE_ITEM(KSPROPERTY_AUDIO_BASS, READ_WRITE), NODE_ITEM(KSPROPERTY_AUDIO_MID, READ_WRITE), NODE_ITEM(KSPROPERTY_AUDIO_TREBLE, READ_WRITE),
                NODE_ITEM(KSPROPERTY_AUDIO_BASS_BOOST, READ_WRITE));
static const PCPROPERTY_ITEM PlainItems[] = { NODE_ITEM(KSPROPERTY_AUDIO_CPU_RESOURCES, KSPROPERTY_TYPE_GET) };
DEFINE_PCAUTOMATION_TABLE_PROP(PlainAutomation, PlainItems);

static const GUID NodeSum = { STATICGUIDOF(KSNODETYPE_SUM) };
static const GUID NodeSelector = { STATICGUIDOF(KSNODETYPE_MUX) };
static const GUID NodeTone = { STATICGUIDOF(KSNODETYPE_TONE) };
static const GUID NodeLoudness = { STATICGUIDOF(KSNODETYPE_LOUDNESS) };
static const GUID NodeAutomaticGain = { STATICGUIDOF(KSNODETYPE_AGC) };
static const GUID NodeVolume = { STATICGUIDOF(KSNODETYPE_VOLUME) };
static const GUID NodeMute = { STATICGUIDOF(KSNODETYPE_MUTE) };

static const struct
{
    const GUID *Type;
    const PCAUTOMATION_TABLE *Automation;
} NodeTypes[] =
{
    /* In the order of UA_NODE_KIND; the converters belong to the filters of the streams */
    { NULL, NULL },
    { &NodeSum, &PlainAutomation },
    { &NodeSelector, &SelectorAutomation },
    { &NodeTone, &ToneAutomation },
    { &NodeLoudness, &LoudnessAutomation },
    { &NodeAutomaticGain, &AutomaticGainAutomation },
    { &NodeVolume, &VolumeAutomation },
    { &NodeMute, &MuteAutomation }
};
C_ASSERT(RTL_NUMBER_OF(NodeTypes) == UaNodeMute + 1);

#pragma code_seg("PAGE")

STDMETHODIMP
CTopology::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Object)
{
    PAGED_CODE();
    if (IsEqualGUIDAligned(InterfaceId, IID_IUnknown))
        *Object = static_cast<PUNKNOWN>(static_cast<PMINIPORTTOPOLOGY>(this));
    else if (IsEqualGUIDAligned(InterfaceId, IID_IMiniport))
        *Object = static_cast<PMINIPORT>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IMiniportTopology))
        *Object = static_cast<PMINIPORTTOPOLOGY>(this);
    else
        *Object = NULL;
    if (*Object == NULL)
        return STATUS_INVALID_PARAMETER;
    static_cast<PUNKNOWN>(*Object)->AddRef();
    return STATUS_SUCCESS;
}

CTopology::~CTopology()
{
    PAGED_CODE();
    if (m_Pins != NULL)
        ExFreePoolWithTag(m_Pins, UA_TAG);
    if (m_Function != NULL)
        m_Function->Release();
}

NTSTATUS
CTopology::Prepare(
    _In_ CFunction *Function)
{
    const UA_TOPOLOGY *Shape = Function->Topology();
    ULONG i;

    PAGED_CODE();
    m_Function = Function;
    m_Function->AddRef();
    m_Pins = static_cast<PPCPIN_DESCRIPTOR>(ExAllocatePoolZero(NonPagedPoolNx, Shape->PinCount * (sizeof(PCPIN_DESCRIPTOR) + sizeof(GUID)) +
                                                               Shape->NodeCount * sizeof(PCNODE_DESCRIPTOR), UA_TAG));
    if (m_Pins == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    m_Nodes = reinterpret_cast<PPCNODE_DESCRIPTOR>(m_Pins + Shape->PinCount);
    m_PinCategories = reinterpret_cast<PGUID>(m_Nodes + Shape->NodeCount);
    for (i = 0; i < Shape->PinCount; i++)
    {
        PKSPIN_DESCRIPTOR Pin = &m_Pins[i].KsPinDescriptor;

        Pin->DataRanges = const_cast<PKSDATARANGE *>(AnalogRanges);
        Pin->DataRangesCount = RTL_NUMBER_OF(AnalogRanges);
        Pin->DataFlow = Shape->Pins[i].In ? KSPIN_DATAFLOW_IN : KSPIN_DATAFLOW_OUT;
        Pin->Communication = KSPIN_COMMUNICATION_NONE;
        Pin->Category = &CategoryAudio;
        if (Shape->Pins[i].Kind != UaPinBridge)
            continue;

        /* The category of a bridge is the type of its terminal, for which a range of identifiers is set aside */
        INIT_USB_TERMINAL(&m_PinCategories[i], Shape->Pins[i].Terminal->Kind);
        Pin->Category = &m_PinCategories[i];
    }
    for (i = 0; i < Shape->NodeCount; i++)
    {
        ASSERT(Shape->Nodes[i].Kind != UaNodeConverter);
        m_Nodes[i].AutomationTable = NodeTypes[Shape->Nodes[i].Kind].Automation;
        m_Nodes[i].Type = NodeTypes[Shape->Nodes[i].Kind].Type;
        m_Nodes[i].Name = m_Nodes[i].Type;
    }
    C_ASSERT(sizeof(UA_CONNECTION) == sizeof(PCCONNECTION_DESCRIPTOR));
    C_ASSERT(UA_FILTER == PCFILTER_NODE);
    m_Filter.AutomationTable = &FilterAutomation;
    m_Filter.PinSize = sizeof(*m_Pins);
    m_Filter.PinCount = Shape->PinCount;
    m_Filter.Pins = m_Pins;
    m_Filter.NodeSize = sizeof(*m_Nodes);
    m_Filter.NodeCount = Shape->NodeCount;
    m_Filter.Nodes = m_Nodes;
    m_Filter.ConnectionCount = Shape->ConnectionCount;
    m_Filter.Connections = reinterpret_cast<const PCCONNECTION_DESCRIPTOR *>(Shape->Connections);
    m_Filter.CategoryCount = RTL_NUMBER_OF(Categories);
    m_Filter.Categories = Categories;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CTopology::GetDescription(
    _Out_ PPCFILTER_DESCRIPTOR *Description)
{
    PAGED_CODE();
    *Description = &m_Filter;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CTopology::DataRangeIntersection(
    _In_ ULONG PinId,
    _In_ PKSDATARANGE DataRange,
    _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG OutputBufferLength,
    _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat,
    _Out_ PULONG ResultantFormatLength)
{
    UNREFERENCED_PARAMETER(PinId);
    UNREFERENCED_PARAMETER(DataRange);
    UNREFERENCED_PARAMETER(MatchingDataRange);
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(ResultantFormat);
    PAGED_CODE();
    *ResultantFormatLength = 0;
    return STATUS_NOT_IMPLEMENTED;
}

STDMETHODIMP_(NTSTATUS)
CTopology::Init(
    _In_opt_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList,
    _In_ PPORTTOPOLOGY Port)
{
    UNREFERENCED_PARAMETER(UnknownAdapter);
    UNREFERENCED_PARAMETER(ResourceList);
    UNREFERENCED_PARAMETER(Port);
    PAGED_CODE();
    return STATUS_SUCCESS;
}

static
NTSTATUS
DescribeValue(
    _In_ PPCPROPERTY_REQUEST Request,
    _In_ ULONG Type,
    _In_ ULONG Channels,
    _In_ const UA_RANGE *Range)
{
    PAGED_CODE();
    return UaDescribeProperty(Request->Value, Request->ValueSize, Type, Channels, Range, &Request->ValueSize);
}

NTSTATUS
CTopology::Level(
    _In_ PPCPROPERTY_REQUEST Request,
    _In_ PUA_ENTITY Entity,
    _In_ UCHAR Selector)
{
    const LONG Channel = Request->InstanceSize >= sizeof(LONG) ? *static_cast<PLONG>(Request->Instance) : 0;
    UA_RANGE Range;
    NTSTATUS Status;

    PAGED_CODE();
    if (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
    {
        Status = UaGetLevelRange(m_Function->Usb(), Entity, Selector, &Range);
        return NT_SUCCESS(Status) ? DescribeValue(Request, VT_I4, UaCountChannels(Entity, Selector), &Range) : Status;
    }
    if (Request->ValueSize < sizeof(LONG))
        return STATUS_BUFFER_TOO_SMALL;
    if (Request->Verb & KSPROPERTY_TYPE_SET)
        return UaSetLevel(m_Function->Usb(), Entity, Selector, Channel, *static_cast<PLONG>(Request->Value));
    Request->ValueSize = sizeof(LONG);
    return UaGetLevel(m_Function->Usb(), Entity, Selector, Channel, static_cast<PLONG>(Request->Value));
}

NTSTATUS
CTopology::Switch(
    _In_ PPCPROPERTY_REQUEST Request,
    _In_ PUA_ENTITY Entity,
    _In_ UCHAR Selector)
{
    const LONG Channel = Request->InstanceSize >= sizeof(LONG) ? *static_cast<PLONG>(Request->Instance) : 0;
    const UA_RANGE Range = { 0, 1, 1 };
    NTSTATUS Status;
    LONG Value;

    PAGED_CODE();
    if (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
        return DescribeValue(Request, VT_BOOL, UaCountChannels(Entity, Selector), &Range);
    if (Request->ValueSize < sizeof(BOOL))
        return STATUS_BUFFER_TOO_SMALL;
    if (Request->Verb & KSPROPERTY_TYPE_SET)
        return UaSetFeature(m_Function->Usb(), Entity, Selector, Channel, 1, *static_cast<PBOOL>(Request->Value) != FALSE);
    Status = UaGetFeature(m_Function->Usb(), Entity, Selector, Channel, 1, &Value);
    *static_cast<PBOOL>(Request->Value) = Value != 0;
    Request->ValueSize = sizeof(BOOL);
    return Status;
}

/* Both sides count the inputs of a selector from one */
NTSTATUS
CTopology::Source(
    _In_ PPCPROPERTY_REQUEST Request,
    _In_ PUA_ENTITY Entity)
{
    const UCHAR SelectorControl = 1;
    const UA_RANGE Range = { 1, Entity->SourceCount, 1 };
    PULONG Value = static_cast<PULONG>(Request->Value);
    NTSTATUS Status;
    LONG Selected;

    PAGED_CODE();
    if (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
        return DescribeValue(Request, VT_I4, 1, &Range);
    if (Request->ValueSize < sizeof(*Value))
        return STATUS_BUFFER_TOO_SMALL;
    if (Request->Verb & KSPROPERTY_TYPE_SET)
    {
        if (*Value < 1 || *Value > Entity->SourceCount)
            return STATUS_INVALID_PARAMETER;
        return UaSetControl(m_Function->Usb(), Entity->Id, SelectorControl, 0, 1, static_cast<LONG>(*Value));
    }
    Status = UaGetControl(m_Function->Usb(), Entity->Id, SelectorControl, 0, 1, &Selected);
    *Value = static_cast<UCHAR>(Selected);
    Request->ValueSize = sizeof(*Value);
    return Status;
}

NTSTATUS
NTAPI
CTopology::PropertyOfNode(
    _In_ PPCPROPERTY_REQUEST Request)
{
    CTopology *Topology = static_cast<CTopology *>(reinterpret_cast<PMINIPORTTOPOLOGY>(Request->MajorTarget));
    const UA_TOPOLOGY *Shape = Topology->m_Function->Topology();
    PUA_ENTITY Entity;

    PAGED_CODE();
    if (Request->Node >= Shape->NodeCount)
        return STATUS_INVALID_PARAMETER;
    Entity = Shape->Nodes[Request->Node].Entity;
    switch (Request->PropertyItem->Id)
    {
        case KSPROPERTY_AUDIO_VOLUMELEVEL: return Topology->Level(Request, Entity, UA_FEATURE_VOLUME);
        case KSPROPERTY_AUDIO_BASS: return Topology->Level(Request, Entity, UA_FEATURE_BASS);
        case KSPROPERTY_AUDIO_MID: return Topology->Level(Request, Entity, UA_FEATURE_MIDDLE);
        case KSPROPERTY_AUDIO_TREBLE: return Topology->Level(Request, Entity, UA_FEATURE_TREBLE);
        case KSPROPERTY_AUDIO_MUTE: return Topology->Switch(Request, Entity, UA_FEATURE_MUTE);
        case KSPROPERTY_AUDIO_AGC: return Topology->Switch(Request, Entity, UA_FEATURE_AUTOMATIC_GAIN);
        case KSPROPERTY_AUDIO_LOUDNESS: return Topology->Switch(Request, Entity, UA_FEATURE_LOUDNESS);
        case KSPROPERTY_AUDIO_BASS_BOOST: return Topology->Switch(Request, Entity, UA_FEATURE_BASS_BOOST);
        case KSPROPERTY_AUDIO_MUX_SOURCE: return Topology->Source(Request, Entity);
    }
    ASSERT(Request->PropertyItem->Id == KSPROPERTY_AUDIO_CPU_RESOURCES);
    if (Request->ValueSize < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    *static_cast<PULONG>(Request->Value) = (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT) ? KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT :
                                                                                             KSAUDIO_CPU_RESOURCES_NOT_HOST_CPU;
    Request->ValueSize = sizeof(ULONG);
    return STATUS_SUCCESS;
}

/* The vendor can describe the jacks of a terminal in the registry of the device, as T<terminal>_NrJacks and T<terminal>_J<jack>_<value> */
static
BOOLEAN
ReadJackValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _Out_ PULONG Value)
{
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Information = reinterpret_cast<PKEY_VALUE_PARTIAL_INFORMATION>(Buffer);
    UNICODE_STRING ValueName;
    ULONG Length;

    PAGED_CODE();
    RtlInitUnicodeString(&ValueName, Name);
    if (Key == NULL || !NT_SUCCESS(ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Buffer, sizeof(Buffer), &Length)) ||
        Information->Type != REG_DWORD || Information->DataLength != sizeof(*Value))
    {
        return FALSE;
    }
    RtlCopyMemory(Value, Information->Data, sizeof(*Value));
    return TRUE;
}

static
VOID
DescribeJack(
    _In_ HANDLE Key,
    _In_ const UA_ENTITY *Terminal,
    _In_ ULONG Number,
    _Out_ PKSJACK_DESCRIPTION Jack)
{
    static const struct
    {
        PCWSTR Name;
        ULONG Offset;
    } Values[] =
    {
        { L"ChannelMapping", FIELD_OFFSET(KSJACK_DESCRIPTION, ChannelMapping) },
        { L"ConnectorType", FIELD_OFFSET(KSJACK_DESCRIPTION, ConnectionType) },
        { L"GeoLocation", FIELD_OFFSET(KSJACK_DESCRIPTION, GeoLocation) },
        { L"GenLocation", FIELD_OFFSET(KSJACK_DESCRIPTION, GenLocation) },
        { L"PortConnection", FIELD_OFFSET(KSJACK_DESCRIPTION, PortConnection) },
        { L"Color", FIELD_OFFSET(KSJACK_DESCRIPTION, Color) }
    };
    WCHAR Name[48];
    ULONG i, Value;

    PAGED_CODE();
    C_ASSERT(sizeof(Jack->ConnectionType) == sizeof(Value));
    RtlZeroMemory(Jack, sizeof(*Jack));
    Jack->ChannelMapping = Terminal->ChannelMask != 0 ? Terminal->ChannelMask : KSAUDIO_SPEAKER_STEREO;
    Jack->PortConnection = ePortConnJack;
    for (i = 0; i < RTL_NUMBER_OF(Values); i++)
    {
        if (NT_SUCCESS(RtlStringCbPrintfW(Name, sizeof(Name), L"T%u_J%lu_%ls", Terminal->Id, Number, Values[i].Name)) && ReadJackValue(Key, Name, &Value))
            *reinterpret_cast<PULONG>(reinterpret_cast<PUCHAR>(Jack) + Values[i].Offset) = Value;
    }
}

/* A terminal without a connector control has only the jacks that the registry describes */
NTSTATUS
NTAPI
CTopology::PropertyOfJack(
    _In_ PPCPROPERTY_REQUEST Request)
{
    CTopology *Topology = static_cast<CTopology *>(reinterpret_cast<PMINIPORTTOPOLOGY>(Request->MajorTarget));
    CFunction *Function = Topology->m_Function;
    const UA_TOPOLOGY *Shape = Function->Topology();
    const ULONG Pin = Request->InstanceSize >= sizeof(ULONG) ? *static_cast<PULONG>(Request->Instance) : MAXULONG;
    const BOOLEAN Second = Request->PropertyItem->Id == KSPROPERTY_JACK_DESCRIPTION2;
    PKSMULTIPLE_ITEM Items = static_cast<PKSMULTIPLE_ITEM>(Request->Value);
    const UA_ENTITY *Terminal;
    ULONG Count, Size, i;
    WCHAR Name[16];
    HANDLE Key = NULL;
    BOOLEAN Connected;

    PAGED_CODE();
    if (Pin >= Shape->PinCount || Shape->Pins[Pin].Kind != UaPinBridge)
        return STATUS_NOT_FOUND;
    Terminal = Shape->Pins[Pin].Terminal;
    if (!NT_SUCCESS(IoOpenDeviceRegistryKey(Function->PhysicalDevice(), PLUGPLAY_REGKEY_DEVICE, KEY_READ, &Key)))
        Key = NULL;
    if (!NT_SUCCESS(RtlStringCbPrintfW(Name, sizeof(Name), L"T%u_NrJacks", Terminal->Id)) || !ReadJackValue(Key, Name, &Count) || Count > MAXIMUM_JACKS)
        Count = UaHasConnector(Terminal) ? 1 : 0;
    Size = sizeof(*Items) + Count * (Second ? sizeof(KSJACK_DESCRIPTION2) : sizeof(KSJACK_DESCRIPTION));
    if (Count == 0 || (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT) || Request->ValueSize < Size)
    {
        if (Key != NULL)
            ZwClose(Key);
        if (Count == 0)
            return STATUS_NOT_FOUND;
        if (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
        {
            if (Request->ValueSize < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            *static_cast<PULONG>(Request->Value) = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT;
            Request->ValueSize = sizeof(ULONG);
            return STATUS_SUCCESS;
        }
        if (Request->ValueSize != 0)
            return STATUS_BUFFER_TOO_SMALL;
        Request->ValueSize = Size;
        return STATUS_BUFFER_OVERFLOW;
    }

    Connected = UaIsConnected(Function->Usb(), Terminal);
    RtlZeroMemory(Items, Size);
    Items->Size = Size;
    Items->Count = Count;
    for (i = 0; i < Count; i++)
    {
        if (Second)
        {
            reinterpret_cast<PKSJACK_DESCRIPTION2>(Items + 1)[i].JackCapabilities = UaHasConnector(Terminal) ? JACKDESC2_PRESENCE_DETECT_CAPABILITY : 0;
            continue;
        }
        DescribeJack(Key, Terminal, i + 1, &reinterpret_cast<PKSJACK_DESCRIPTION>(Items + 1)[i]);
        reinterpret_cast<PKSJACK_DESCRIPTION>(Items + 1)[i].IsConnected = Connected;
    }
    if (Key != NULL)
        ZwClose(Key);
    Request->ValueSize = Size;
    return STATUS_SUCCESS;
}

/* TODO: tell programs when the device changes a volume, a mute or a jack by itself, which it reports by interrupt */
NTSTATUS
CreateTopologyMiniport(
    _In_ CFunction *Function,
    _Outptr_ PUNKNOWN *Miniport)
{
    CTopology *Topology;
    NTSTATUS Status;

    PAGED_CODE();
    *Miniport = NULL;
    Topology = new (NonPagedPoolNx, UA_TAG) CTopology(NULL);
    if (Topology == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Topology->AddRef();
    Status = Topology->Prepare(Function);
    if (!NT_SUCCESS(Status))
    {
        Topology->Release();
        return Status;
    }
    *Miniport = static_cast<PUNKNOWN>(static_cast<PMINIPORTTOPOLOGY>(Topology));
    return STATUS_SUCCESS;
}

#pragma code_seg()
