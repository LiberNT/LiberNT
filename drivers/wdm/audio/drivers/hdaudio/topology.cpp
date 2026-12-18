/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Topology filter of an endpoint: connector, jacks, volume and mute
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hdadrv.h"

extern "C" {
#include <dev/sound/pci/hda/hda_reg.h>
}

#define HDA_NODE_VOLUME 0
#define HDA_NODE_MUTE 1

static const GUID HdaTopologyCategories[] = { { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_TOPOLOGY) } };

static KSDATARANGE HdaAnalogRange =
{
    { sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG) }, { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) } }
};
static PKSDATARANGE HdaAnalogRanges[] = { &HdaAnalogRange };

static const ULONG HdaColors[16] =
{
    0x000000, 0x000000, 0x808080, 0x0000ff, 0x00ff00, 0xff0000, 0xffa500, 0xffff00,
    0x800080, 0xffc0cb, 0x000000, 0x000000, 0x000000, 0x000000, 0xffffff, 0x000000
};

static EPcxConnectionType HdaConnectionType(ULONG Config)
{
    switch ((Config & HDA_CONFIG_DEFAULTCONF_CONNECTION_TYPE_MASK) >> HDA_CONFIG_DEFAULTCONF_CONNECTION_TYPE_SHIFT)
    {
    case 1: return eConnType3Point5mm;
    case 2: return eConnTypeQuarter;
    case 3: return eConnTypeAtapiInternal;
    case 4: return eConnTypeRCA;
    case 5: return eConnTypeOptical;
    case 6: return eConnTypeOtherDigital;
    case 7: return eConnTypeOtherAnalog;
    case 8: return eConnTypeMultichannelAnalogDIN;
    case 9: return eConnTypeXlrProfessional;
    case 10: return eConnTypeRJ11Modem;
    case 11: return eConnTypeCombination;
    default: return eConnTypeUnknown;
    }
}

static EPcxGeoLocation HdaGeoLocation(ULONG Config)
{
    ULONG Location = (Config & HDA_CONFIG_DEFAULTCONF_LOCATION_MASK) >> HDA_CONFIG_DEFAULTCONF_LOCATION_SHIFT;
    ULONG Gross = Location >> 4;
    ULONG Geometric = Location & 0xf;

    if (Geometric >= 1 && Geometric <= 6)
        return (EPcxGeoLocation)(eGeoLocRear + Geometric - 1);
    switch ((Gross << 4) | Geometric)
    {
    case 0x07: return eGeoLocRearPanel;
    case 0x08: return eGeoLocDrivebay;
    case 0x17: return eGeoLocRiser;
    case 0x18: return eGeoLocHDMI;
    case 0x19: return eGeoLocATAPI;
    case 0x37: return eGeoLocInsideMobileLid;
    case 0x38: return eGeoLocOutsideMobileLid;
    default: return eGeoLocNotApplicable;
    }
}

static EPxcPortConnection HdaPortConnection(ULONG Config)
{
    switch ((Config & HDA_CONFIG_DEFAULTCONF_CONNECTIVITY_MASK) >> HDA_CONFIG_DEFAULTCONF_CONNECTIVITY_SHIFT)
    {
    case 0: return ePortConnJack;
    case 2: return ePortConnIntegratedDevice;
    case 3: return ePortConnBothIntegratedAndJack;
    default: return ePortConnUnknown;
    }
}

static BOOLEAN HdaPinDetects(const HDACODEC_PIN *Pin)
{
    return HDA_PARAM_PIN_CAP_PRESENCE_DETECT_CAP(Pin->Capabilities) && !(HDA_CONFIG_DEFAULTCONF_MISC(Pin->Config) & 1);
}

class CHdaTopology : public CHdaObject<IMiniportTopology>
{
public:
    CHdaTopology(CHdaAdapter *Adapter, ULONG Index);
    ~CHdaTopology();

    STDMETHODIMP QueryInterface(REFIID Interface, PVOID *Object);
    IMP_IMiniportTopology;

    static NTSTATUS NTAPI PropertyVolume(PPCPROPERTY_REQUEST Request);
    static NTSTATUS NTAPI PropertyMute(PPCPROPERTY_REQUEST Request);
    static NTSTATUS NTAPI PropertyJack(PPCPROPERTY_REQUEST Request);
    static NTSTATUS NTAPI EventJack(PPCEVENT_REQUEST Request);

private:
    VOID BuildDescriptor();
    PHDA_ENDPOINT Endpoint() { return m_Adapter->Endpoint(m_Index); }
    ULONG Channels() { return max(Endpoint()->Info.MaxChannels, 1U); }
    static CHdaTopology *FromRequest(PUNKNOWN Target) { return static_cast<CHdaTopology *>(static_cast<IMiniportTopology *>(Target)); }

    CHdaAdapter *m_Adapter;
    ULONG m_Index;
    BOOLEAN m_Render;
    BOOLEAN m_HasAmplifier;
    PPORTTOPOLOGY m_Port;
    PCPIN_DESCRIPTOR m_Pins[2];
    PCNODE_DESCRIPTOR m_Nodes[2];
    PCCONNECTION_DESCRIPTOR m_Connections[3];
    PCFILTER_DESCRIPTOR m_Filter;
};

static PCPROPERTY_ITEM HdaVolumeProperties[] =
{
    { &KSPROPSETID_Audio, KSPROPERTY_AUDIO_VOLUMELEVEL, PCPROPERTY_ITEM_FLAG_GET | PCPROPERTY_ITEM_FLAG_SET | PCPROPERTY_ITEM_FLAG_BASICSUPPORT, CHdaTopology::PropertyVolume },
};
DEFINE_PCAUTOMATION_TABLE_PROP(HdaVolumeAutomation, HdaVolumeProperties);

static PCPROPERTY_ITEM HdaMuteProperties[] =
{
    { &KSPROPSETID_Audio, KSPROPERTY_AUDIO_MUTE, PCPROPERTY_ITEM_FLAG_GET | PCPROPERTY_ITEM_FLAG_SET | PCPROPERTY_ITEM_FLAG_BASICSUPPORT, CHdaTopology::PropertyMute },
};
DEFINE_PCAUTOMATION_TABLE_PROP(HdaMuteAutomation, HdaMuteProperties);

static PCPROPERTY_ITEM HdaJackProperties[] =
{
    { &KSPROPSETID_Jack, KSPROPERTY_JACK_DESCRIPTION, PCPROPERTY_ITEM_FLAG_GET | PCPROPERTY_ITEM_FLAG_BASICSUPPORT, CHdaTopology::PropertyJack },
    { &KSPROPSETID_Jack, KSPROPERTY_JACK_DESCRIPTION2, PCPROPERTY_ITEM_FLAG_GET | PCPROPERTY_ITEM_FLAG_BASICSUPPORT, CHdaTopology::PropertyJack },
};
static PCEVENT_ITEM HdaJackEvents[] =
{
    { &KSEVENTSETID_PinCapsChange, KSEVENT_PINCAPS_JACKINFOCHANGE, KSEVENT_TYPE_ENABLE | KSEVENT_TYPE_BASICSUPPORT, CHdaTopology::EventJack },
};
DEFINE_PCAUTOMATION_TABLE_PROP_EVENT(HdaJackAutomation, HdaJackProperties, HdaJackEvents);

CHdaTopology::CHdaTopology(CHdaAdapter *Adapter, ULONG Index)
    : m_Adapter(Adapter), m_Index(Index), m_Port(NULL)
{
    m_Adapter->AddRef();
    m_Render = Endpoint()->Info.Render != 0;
    m_HasAmplifier = Endpoint()->Info.MaximumQuarterDb > Endpoint()->Info.MinimumQuarterDb;
    BuildDescriptor();
}

CHdaTopology::~CHdaTopology()
{
    if (m_Port != NULL)
        m_Port->Release();
    m_Adapter->Release();
}

STDMETHODIMP CHdaTopology::QueryInterface(REFIID Interface, PVOID *Object)
{
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) || IsEqualGUIDAligned(Interface, IID_IMiniport) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportTopology))
    {
        *Object = static_cast<IMiniportTopology *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    *Object = NULL;
    return STATUS_INVALID_PARAMETER;
}

VOID CHdaTopology::BuildDescriptor()
{
    PCPIN_DESCRIPTOR *Bridge = &m_Pins[HDA_TOPO_PIN_BRIDGE];
    PCPIN_DESCRIPTOR *Connector = &m_Pins[HDA_TOPO_PIN_CONNECTOR];
    ULONG Source = m_Render ? HDA_TOPO_PIN_BRIDGE : HDA_TOPO_PIN_CONNECTOR;
    ULONG Sink = m_Render ? HDA_TOPO_PIN_CONNECTOR : HDA_TOPO_PIN_BRIDGE;

    Bridge->KsPinDescriptor.DataRangesCount = RTL_NUMBER_OF(HdaAnalogRanges);
    Bridge->KsPinDescriptor.DataRanges = HdaAnalogRanges;
    Bridge->KsPinDescriptor.DataFlow = m_Render ? KSPIN_DATAFLOW_IN : KSPIN_DATAFLOW_OUT;
    Bridge->KsPinDescriptor.Communication = KSPIN_COMMUNICATION_NONE;
    Bridge->KsPinDescriptor.Category = &KSCATEGORY_AUDIO;

    Connector->KsPinDescriptor.DataRangesCount = RTL_NUMBER_OF(HdaAnalogRanges);
    Connector->KsPinDescriptor.DataRanges = HdaAnalogRanges;
    Connector->KsPinDescriptor.DataFlow = m_Render ? KSPIN_DATAFLOW_OUT : KSPIN_DATAFLOW_IN;
    Connector->KsPinDescriptor.Communication = KSPIN_COMMUNICATION_NONE;
    Connector->KsPinDescriptor.Category = Endpoint()->ConnectorCategory;

    /* Every endpoint can be muted; the volume in front of that takes an amplifier */
    if (m_HasAmplifier)
    {
        m_Nodes[HDA_NODE_VOLUME].AutomationTable = &HdaVolumeAutomation;
        m_Nodes[HDA_NODE_VOLUME].Type = &KSNODETYPE_VOLUME;
        m_Nodes[HDA_NODE_VOLUME].Name = &KSAUDFNAME_MASTER_VOLUME;
        m_Connections[0] = { PCFILTER_NODE, Source, HDA_NODE_VOLUME, 1 };
        m_Connections[1] = { HDA_NODE_VOLUME, 0, HDA_NODE_MUTE, 1 };
        m_Connections[2] = { HDA_NODE_MUTE, 0, PCFILTER_NODE, Sink };
        m_Filter.ConnectionCount = 3;
    }
    else
    {
        m_Connections[0] = { PCFILTER_NODE, Source, 0, 1 };
        m_Connections[1] = { 0, 0, PCFILTER_NODE, Sink };
        m_Filter.ConnectionCount = 2;
    }
    m_Filter.NodeCount = m_Filter.ConnectionCount - 1;
    m_Nodes[m_Filter.NodeCount - 1].AutomationTable = &HdaMuteAutomation;
    m_Nodes[m_Filter.NodeCount - 1].Type = &KSNODETYPE_MUTE;
    m_Nodes[m_Filter.NodeCount - 1].Name = &KSAUDFNAME_MASTER_MUTE;

    m_Filter.Version = 0;
    m_Filter.AutomationTable = &HdaJackAutomation;
    m_Filter.PinSize = sizeof(PCPIN_DESCRIPTOR);
    m_Filter.PinCount = RTL_NUMBER_OF(m_Pins);
    m_Filter.Pins = m_Pins;
    m_Filter.NodeSize = sizeof(PCNODE_DESCRIPTOR);
    m_Filter.Nodes = m_Nodes;
    m_Filter.Connections = m_Connections;
    m_Filter.CategoryCount = RTL_NUMBER_OF(HdaTopologyCategories);
    m_Filter.Categories = HdaTopologyCategories;
}

STDMETHODIMP_(NTSTATUS) CHdaTopology::GetDescription(PPCFILTER_DESCRIPTOR *Description)
{
    *Description = &m_Filter;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaTopology::DataRangeIntersection(ULONG PinId, PKSDATARANGE DataRange, PKSDATARANGE MatchingDataRange,
                                                           ULONG OutputBufferLength, PVOID ResultantFormat, PULONG ResultantFormatLength)
{
    UNREFERENCED_PARAMETER(PinId);
    UNREFERENCED_PARAMETER(DataRange);
    UNREFERENCED_PARAMETER(MatchingDataRange);
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(ResultantFormat);
    UNREFERENCED_PARAMETER(ResultantFormatLength);
    return STATUS_NO_MATCH;
}

STDMETHODIMP_(NTSTATUS) CHdaTopology::Init(PUNKNOWN UnknownAdapter, PRESOURCELIST ResourceList, PPORTTOPOLOGY Port)
{
    PPORTEVENTS Events = NULL;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(UnknownAdapter);
    UNREFERENCED_PARAMETER(ResourceList);
    ASSERT(m_Port == NULL);
    m_Port = Port;
    m_Port->AddRef();
    Status = Port->QueryInterface(IID_IPortEvents, (PVOID *)&Events);
    if (NT_SUCCESS(Status))
        m_Adapter->SetTopologyEvents(m_Index, Events);
    m_Adapter->SetLevels(m_Index);
    return STATUS_SUCCESS;
}

static NTSTATUS HdaBasicSupport(PPCPROPERTY_REQUEST Request, ULONG Type, ULONG Channels, LONG Minimum, LONG Maximum, LONG Step)
{
    ULONG Flags = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
    ULONG Full = sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) + Channels * sizeof(KSPROPERTY_STEPPING_LONG);
    PKSPROPERTY_DESCRIPTION Description;
    PKSPROPERTY_MEMBERSHEADER Members;
    PKSPROPERTY_STEPPING_LONG Range;
    ULONG Channel;

    if (Request->ValueSize == 0)
    {
        Request->ValueSize = Full;
        return STATUS_BUFFER_OVERFLOW;
    }
    if (Request->ValueSize == sizeof(ULONG))
    {
        *(PULONG)Request->Value = Flags;
        return STATUS_SUCCESS;
    }
    if (Request->ValueSize < sizeof(KSPROPERTY_DESCRIPTION))
        return STATUS_BUFFER_TOO_SMALL;

    Description = (PKSPROPERTY_DESCRIPTION)Request->Value;
    Description->AccessFlags = Flags;
    Description->DescriptionSize = Full;
    Description->PropTypeSet.Set = KSPROPTYPESETID_General;
    Description->PropTypeSet.Id = Type;
    Description->PropTypeSet.Flags = 0;
    Description->MembersListCount = 1;
    Description->Reserved = 0;
    if (Request->ValueSize < Full)
    {
        Request->ValueSize = sizeof(KSPROPERTY_DESCRIPTION);
        return STATUS_SUCCESS;
    }

    Members = (PKSPROPERTY_MEMBERSHEADER)(Description + 1);
    Members->MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;
    Members->MembersSize = sizeof(KSPROPERTY_STEPPING_LONG);
    Members->MembersCount = Channels;
    Members->Flags = (Channels > 1) ? KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL : 0;
    Range = (PKSPROPERTY_STEPPING_LONG)(Members + 1);
    for (Channel = 0; Channel < Channels; Channel++)
    {
        Range[Channel].SteppingDelta = (ULONG)Step;
        Range[Channel].Reserved = 0;
        Range[Channel].Bounds.SignedMinimum = Minimum;
        Range[Channel].Bounds.SignedMaximum = Maximum;
    }
    Request->ValueSize = Full;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI CHdaTopology::PropertyVolume(PPCPROPERTY_REQUEST Request)
{
    CHdaTopology *This = FromRequest(Request->MajorTarget);
    PHDA_ENDPOINT Endpoint = This->Endpoint();
    LONG Minimum = Endpoint->Info.MinimumQuarterDb * HDA_QUARTER_DB;
    LONG Maximum = Endpoint->Info.MaximumQuarterDb * HDA_QUARTER_DB;
    LONG Step = Endpoint->Info.StepQuarterDb * HDA_QUARTER_DB;
    LONG Channel;
    ULONG Side;

    if (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
        return HdaBasicSupport(Request, VT_I4, This->Channels(), Minimum, Maximum, Step);
    if (Request->InstanceSize < sizeof(LONG) || Request->ValueSize < sizeof(LONG))
        return STATUS_BUFFER_TOO_SMALL;
    Channel = *(PLONG)Request->Instance;

    /* The channels together have no amplifier of their own */
    if (Channel == -1 && (Request->Verb & KSPROPERTY_TYPE_GET))
    {
        *(PLONG)Request->Value = 0;
        Request->ValueSize = sizeof(LONG);
        return STATUS_SUCCESS;
    }
    if (Channel < 0 || (ULONG)Channel >= This->Channels())
        return STATUS_INVALID_PARAMETER;
    Side = (ULONG)Channel & 1;

    if (Request->Verb & KSPROPERTY_TYPE_GET)
    {
        *(PLONG)Request->Value = Endpoint->Volume[Side];
        Request->ValueSize = sizeof(LONG);
        return STATUS_SUCCESS;
    }
    if (Request->Verb & KSPROPERTY_TYPE_SET)
    {
        LONG Value = *(PLONG)Request->Value;

        if (Value < Minimum || Value > Maximum)
            return STATUS_INVALID_PARAMETER;
        Endpoint->Volume[Side] = Value;
        return This->m_Adapter->SetLevels(This->m_Index);
    }
    return STATUS_INVALID_DEVICE_REQUEST;
}

NTSTATUS NTAPI CHdaTopology::PropertyMute(PPCPROPERTY_REQUEST Request)
{
    CHdaTopology *This = FromRequest(Request->MajorTarget);
    PHDA_ENDPOINT Endpoint = This->Endpoint();
    LONG Channel;
    ULONG Side;

    if (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
        return HdaBasicSupport(Request, VT_BOOL, This->Channels(), 0, 1, 1);
    if (Request->InstanceSize < sizeof(LONG) || Request->ValueSize < sizeof(BOOL))
        return STATUS_BUFFER_TOO_SMALL;
    Channel = *(PLONG)Request->Instance;
    if (Channel == -1 && (Request->Verb & KSPROPERTY_TYPE_SET))
        return STATUS_NOT_SUPPORTED;
    if (Channel < 0 || (ULONG)Channel >= This->Channels())
        return STATUS_INVALID_PARAMETER;
    Side = (ULONG)Channel & 1;

    if (Request->Verb & KSPROPERTY_TYPE_GET)
    {
        *(PBOOL)Request->Value = Endpoint->Mute[Side];
        Request->ValueSize = sizeof(BOOL);
        return STATUS_SUCCESS;
    }
    if (Request->Verb & KSPROPERTY_TYPE_SET)
    {
        Endpoint->Mute[Side] = *(PBOOL)Request->Value ? TRUE : FALSE;
        return This->m_Adapter->SetLevels(This->m_Index);
    }
    return STATUS_INVALID_DEVICE_REQUEST;
}

NTSTATUS NTAPI CHdaTopology::PropertyJack(PPCPROPERTY_REQUEST Request)
{
    CHdaTopology *This = FromRequest(Request->MajorTarget);
    PHDA_ENDPOINT Endpoint = This->Endpoint();
    ULONG Count = Endpoint->Info.PinCount;
    BOOLEAN Second = Request->PropertyItem->Id == KSPROPERTY_JACK_DESCRIPTION2;
    ULONG Item = Second ? sizeof(KSJACK_DESCRIPTION2) : sizeof(KSJACK_DESCRIPTION);
    ULONG Size = sizeof(KSMULTIPLE_ITEM) + Count * Item;
    PKSMULTIPLE_ITEM Multiple;
    BOOLEAN Display = (Endpoint->Info.Digital & (HDACODEC_DIGITAL_HDMI | HDACODEC_DIGITAL_DP)) != 0;
    ULONG Index, PinId;

    if (Request->InstanceSize < sizeof(ULONG))
        return STATUS_INVALID_PARAMETER;
    PinId = *(PULONG)Request->Instance;
    if (Request->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
    {
        if (Request->ValueSize < sizeof(ULONG))
            return STATUS_BUFFER_TOO_SMALL;
        *(PULONG)Request->Value = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT;
        Request->ValueSize = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (!(Request->Verb & KSPROPERTY_TYPE_GET))
        return STATUS_INVALID_DEVICE_REQUEST;
    if (PinId != HDA_TOPO_PIN_CONNECTOR)
        return PinId == HDA_TOPO_PIN_BRIDGE ? STATUS_NOT_SUPPORTED : STATUS_INVALID_PARAMETER;
    if (Request->ValueSize == 0)
    {
        Request->ValueSize = Size;
        return STATUS_BUFFER_OVERFLOW;
    }
    if (Request->ValueSize < Size)
        return STATUS_BUFFER_TOO_SMALL;

    Multiple = (PKSMULTIPLE_ITEM)Request->Value;
    Multiple->Size = Size;
    Multiple->Count = Count;
    for (Index = 0; Index < Count; Index++)
    {
        const HDACODEC_PIN *Pin = &Endpoint->Info.Pins[Index];

        if (Second)
        {
            PKSJACK_DESCRIPTION2 Jack = (PKSJACK_DESCRIPTION2)(Multiple + 1) + Index;

            Jack->DeviceStateInfo = 0;
            Jack->JackCapabilities = (HdaPinDetects(Pin) ? JACKDESC2_PRESENCE_DETECT_CAPABILITY : 0) |
                                     (Display ? JACKDESC2_DYNAMIC_FORMAT_CHANGE_CAPABILITY : 0);
        }
        else
        {
            PKSJACK_DESCRIPTION Jack = (PKSJACK_DESCRIPTION)(Multiple + 1) + Index;
            ULONG Location = (Pin->Config & HDA_CONFIG_DEFAULTCONF_LOCATION_MASK) >> HDA_CONFIG_DEFAULTCONF_LOCATION_SHIFT;
            INT Present = HdaPinDetects(Pin) ? This->m_Adapter->PinPresent(Pin->Node) : -1;

            /* Only analog outputs have a jack for each pair of speakers */
            Jack->ChannelMapping = 0;
            if (This->m_Render && Endpoint->Info.Digital == 0)
                Jack->ChannelMapping = (Index == 0) ? Endpoint->Info.ChannelMask : KSAUDIO_SPEAKER_STEREO;
            Jack->Color = HdaColors[(Pin->Config & HDA_CONFIG_DEFAULTCONF_COLOR_MASK) >> HDA_CONFIG_DEFAULTCONF_COLOR_SHIFT];
            Jack->ConnectionType = HdaConnectionType(Pin->Config);
            Jack->GeoLocation = HdaGeoLocation(Pin->Config);
            Jack->GenLocation = Display ? eGenLocPrimaryBox : (EPcxGenLocation)(Location >> 4);
            Jack->PortConnection = HdaPortConnection(Pin->Config);
            Jack->IsConnected = (Present != 0);
        }
    }
    Request->ValueSize = Size;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI CHdaTopology::EventJack(PPCEVENT_REQUEST Request)
{
    CHdaTopology *This = FromRequest(Request->MajorTarget);
    PPORTEVENTS Events = This->Endpoint()->TopologyEvents;

    if (Request->Verb == PCEVENT_VERB_ADD)
    {
        /* The node of a request to the filter is the pin that it names */
        if (Request->Node != HDA_TOPO_PIN_CONNECTOR)
            return STATUS_INVALID_PARAMETER;
        if (Events == NULL)
            return STATUS_NOT_SUPPORTED;
        Events->AddEventToEventList(Request->EventEntry);
        return STATUS_SUCCESS;
    }
    if (Request->Verb == PCEVENT_VERB_REMOVE || Request->Verb == PCEVENT_VERB_SUPPORT)
        return STATUS_SUCCESS;
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS HdaCreateTopologyMiniport(CHdaAdapter *Adapter, ULONG Index, PUNKNOWN *Miniport)
{
    CHdaTopology *Topology = new (NonPagedPool, HDA_POOL_TAG) CHdaTopology(Adapter, Index);

    *Miniport = NULL;
    if (Topology == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Miniport = static_cast<IMiniportTopology *>(Topology);
    return STATUS_SUCCESS;
}
