/*
 * PROJECT:     LiberNT USB Audio Class 2 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The filter with the streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio2.hpp"

static const GUID TypeAudio = { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) };
static const GUID SpecifierWave = { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) };
static const GUID SubtypePcm = { STATIC_KSDATAFORMAT_SUBTYPE_PCM };
static const GUID SubtypeFloat = { STATIC_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT };
static const GUID SubtypeAc3 = { STATIC_KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_DIGITAL };
static const GUID SubtypeAac = { STATIC_KSDATAFORMAT_SUBTYPE_IEC61937_AAC };
static const GUID SubtypeDts = { STATIC_KSDATAFORMAT_SUBTYPE_IEC61937_DTS };
static const GUID SubtypeWmaPro = { STATIC_KSDATAFORMAT_SUBTYPE_IEC61937_WMA_PRO };
static const GUID CategoryAudio = { STATICGUIDOF(KSCATEGORY_AUDIO) };
static const GUID CategoryRender = { STATICGUIDOF(KSCATEGORY_RENDER) };
static const GUID CategoryCapture = { STATICGUIDOF(KSCATEGORY_CAPTURE) };
static const GUID CategoryRealtime = { STATIC_KSCATEGORY_REALTIME };
static const GUID NodeDac = { STATICGUIDOF(KSNODETYPE_DAC) };
static const GUID NodeAdc = { STATICGUIDOF(KSNODETYPE_ADC) };

static const KSDATARANGE AnalogRange =
{
    { sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG) }, { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) } }
};
static const PKSDATARANGE AnalogRanges[] = { const_cast<PKSDATARANGE>(&AnalogRange) };

#define PREFERRED_RATE 48000

/* A clock that can run at any rate between two ends offers these */
static const ULONG CommonRates[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000 };

typedef struct _TERMINAL
{
    PUA_ENTITY Entity;
    BOOLEAN Render;
    ULONG RateCount;
    ULONG Rates[MAXIMUM_RATES];
} TERMINAL, *PTERMINAL;

/* A wave format with its parts in one form */
typedef struct _WAVE
{
    GUID Subtype;
    ULONG Rate;
    ULONG Channels;
    ULONG ContainerBytes;
    ULONG ValidBits;
} WAVE, *PWAVE;

class CWave : public IMiniportWaveRT, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CWave);
    ~CWave();
    IMP_IMiniportWaveRT;

    NTSTATUS Prepare(_In_ CFunction *Function);

private:
    VOID ReadRates(_Inout_ PTERMINAL Terminal);
    ULONG FillRanges(_In_ const TERMINAL *Terminal, _Out_opt_ PKSDATARANGE_AUDIO Ranges, _Out_opt_ PKSDATARANGE *Pointers);
    VOID DescribeTerminal(_In_ ULONG Index, _In_ PKSDATARANGE *Ranges, _In_ ULONG RangeCount);
    const UA_SETTING *FindSetting(_In_ const TERMINAL *Terminal, _In_ const WAVE *Wave);

    CFunction *m_Function;
    ULONG m_TerminalCount;
    PTERMINAL m_Terminals;
    PPCPIN_DESCRIPTOR m_Pins;
    PPCNODE_DESCRIPTOR m_Nodes;
    PPCCONNECTION_DESCRIPTOR m_Connections;
    GUID m_Categories[4];
    PCFILTER_DESCRIPTOR m_Filter;
};

#pragma code_seg("PAGE")

static
const GUID *
SettingSubtype(
    _In_ const UA_SETTING *Setting)
{
    PAGED_CODE();
    switch (Setting->Encoding)
    {
        case UaPcm: return &SubtypePcm;
        case UaPcm8: return &SubtypePcm;
        case UaFloat: return &SubtypeFloat;
        case UaAc3: return &SubtypeAc3;
        case UaAacAdts: return &SubtypeAac;
        case UaDts: return &SubtypeDts;
        case UaWmaPro: return &SubtypeWmaPro;
        default: return NULL;
    }
}

EXTERN_C
BOOLEAN
IsOffered(
    _In_ const UA_SETTING *Setting)
{
    PAGED_CODE();
    return SettingSubtype(Setting) != NULL;
}

/* Samples of one byte are the same for programs, whatever the device makes of them */
static
BOOLEAN
IsSameFormat(
    _In_ const UA_SETTING *First,
    _In_ const UA_SETTING *Second)
{
    PAGED_CODE();
    return IsEqualGUIDAligned(*SettingSubtype(First), *SettingSubtype(Second)) && First->Channels == Second->Channels &&
           First->ContainerBytes == Second->ContainerBytes && First->ValidBits == Second->ValidBits;
}

STDMETHODIMP
CWave::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Object)
{
    PAGED_CODE();
    if (IsEqualGUIDAligned(InterfaceId, IID_IUnknown))
        *Object = static_cast<PUNKNOWN>(static_cast<PMINIPORTWAVERT>(this));
    else if (IsEqualGUIDAligned(InterfaceId, IID_IMiniport))
        *Object = static_cast<PMINIPORT>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IMiniportWaveRT))
        *Object = static_cast<PMINIPORTWAVERT>(this);
    else
        *Object = NULL;
    if (*Object == NULL)
        return STATUS_INVALID_PARAMETER;
    static_cast<PUNKNOWN>(*Object)->AddRef();
    return STATUS_SUCCESS;
}

CWave::~CWave()
{
    PAGED_CODE();
    if (m_Pins != NULL)
        ExFreePoolWithTag(m_Pins, UA_TAG);
    if (m_Terminals != NULL)
        ExFreePoolWithTag(m_Terminals, UA_TAG);
    if (m_Function != NULL)
        m_Function->Release();
}

/* The clock of the terminal says which rates there are; a range gives those that programs use */
VOID
CWave::ReadRates(
    _Inout_ PTERMINAL Terminal)
{
    PUA_ENTITY Clock = UaFindClock(m_Function->Usb(), Terminal->Entity->Clock);
    UA_RANGE Ranges[MAXIMUM_RATES];
    ULONG Count, i, j, Rate;

    PAGED_CODE();
    if (Clock == NULL || !NT_SUCCESS(UaReadClockRates(m_Function->Usb(), Clock->Id, Ranges, RTL_NUMBER_OF(Ranges), &Count)))
        return;
    ASSERT(Count <= RTL_NUMBER_OF(Ranges));
    for (i = 0; i < Count; i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(CommonRates) && Terminal->RateCount < MAXIMUM_RATES; j++)
        {
            Rate = Ranges[i].Minimum == Ranges[i].Maximum ? static_cast<ULONG>(Ranges[i].Minimum) : CommonRates[j];
            if (Rate < static_cast<ULONG>(Ranges[i].Minimum) || Rate > static_cast<ULONG>(Ranges[i].Maximum))
                continue;
            if (Ranges[i].Step > 1 && (Rate - Ranges[i].Minimum) % Ranges[i].Step != 0)
                continue;
            Terminal->Rates[Terminal->RateCount++] = Rate;
            if (Ranges[i].Minimum == Ranges[i].Maximum)
                break;
        }
    }

    /* Streams that share the clock all start with the rate that comes first, unless a program wants another one */
    for (i = 1; i < Terminal->RateCount; i++)
    {
        if (Terminal->Rates[i] != PREFERRED_RATE)
            continue;
        RtlMoveMemory(&Terminal->Rates[1], &Terminal->Rates[0], i * sizeof(Terminal->Rates[0]));
        Terminal->Rates[0] = PREFERRED_RATE;
    }
}

/* One data range for each format and rate that a setting can carry. Without arrays they are only counted */
ULONG
CWave::FillRanges(
    _In_ const TERMINAL *Terminal,
    _Out_opt_ PKSDATARANGE_AUDIO Ranges,
    _Out_opt_ PKSDATARANGE *Pointers)
{
    const UA_FUNCTION *Function = m_Function->Usb()->Function;
    const UA_SETTING *Setting;
    PKSDATARANGE_AUDIO Range;
    ULONG Count = 0, i, j;

    PAGED_CODE();
    for (i = 0; i < Function->SettingCount; i++)
    {
        Setting = &Function->Settings[i];
        if (Setting->Terminal != Terminal->Entity->Id || !IsOffered(Setting))
            continue;

        /* Settings that only differ in the size of their packets have their ranges together */
        for (j = 0; j < i && !(Function->Settings[j].Terminal == Setting->Terminal && IsOffered(&Function->Settings[j]) && IsSameFormat(&Function->Settings[j], Setting)); j++)
            ;
        if (j < i)
            continue;
        for (j = 0; j < Terminal->RateCount; j++)
        {
            const WAVE Wave = { *SettingSubtype(Setting), Terminal->Rates[j], Setting->Channels, Setting->ContainerBytes, Setting->ValidBits };

            if (FindSetting(Terminal, &Wave) == NULL)
                continue;
            if (Ranges != NULL && Pointers != NULL)
            {
                Range = &Ranges[Count];
                Range->DataRange.FormatSize = sizeof(*Range);
                Range->DataRange.SampleSize = Wave.Channels * Wave.ContainerBytes;
                Range->DataRange.MajorFormat = TypeAudio;
                Range->DataRange.SubFormat = Wave.Subtype;
                Range->DataRange.Specifier = SpecifierWave;
                Range->MaximumChannels = Wave.Channels;
                Range->MinimumBitsPerSample = Wave.ValidBits;
                Range->MaximumBitsPerSample = 8 * Wave.ContainerBytes;
                Range->MinimumSampleFrequency = Wave.Rate;
                Range->MaximumSampleFrequency = Wave.Rate;
                Pointers[Count] = &Range->DataRange;
            }
            Count++;
        }
    }
    return Count;
}

/* The setting with the smallest packets that carries a format */
const UA_SETTING *
CWave::FindSetting(
    _In_ const TERMINAL *Terminal,
    _In_ const WAVE *Wave)
{
    const UA_FUNCTION *Function = m_Function->Usb()->Function;
    const UA_SETTING *Setting, *Best = NULL;
    ULONG i;

    PAGED_CODE();
    for (i = 0; i < Terminal->RateCount && Terminal->Rates[i] != Wave->Rate; i++)
        ;
    if (i == Terminal->RateCount)
        return NULL;
    for (i = 0; i < Function->SettingCount; i++)
    {
        Setting = &Function->Settings[i];
        if (Setting->Terminal != Terminal->Entity->Id || !IsOffered(Setting) || !IsEqualGUIDAligned(*SettingSubtype(Setting), Wave->Subtype))
            continue;
        if (Setting->Channels != Wave->Channels || Setting->ContainerBytes != Wave->ContainerBytes || !UaSettingCarries(m_Function->Usb(), Setting, Wave->Rate))
            continue;

        /* Samples begin with their highest digit, so the device ignores digits that it does not have and takes missing ones for zero */
        if (Wave->ValidBits > 8 * Wave->ContainerBytes)
            continue;
        if (Best == NULL || Setting->MaximumPacket < Best->MaximumPacket)
            Best = Setting;
    }
    return Best;
}

VOID
CWave::DescribeTerminal(
    _In_ ULONG Index,
    _In_ PKSDATARANGE *Ranges,
    _In_ ULONG RangeCount)
{
    const TERMINAL *Terminal = &m_Terminals[Index];
    PPCPIN_DESCRIPTOR Stream = &m_Pins[STREAM_PIN(Index)];
    PKSPIN_DESCRIPTOR Inner = &m_Pins[INNER_PIN(Index)].KsPinDescriptor;
    const ULONG Source = Terminal->Render ? STREAM_PIN(Index) : INNER_PIN(Index), Sink = Terminal->Render ? INNER_PIN(Index) : STREAM_PIN(Index);

    PAGED_CODE();
    Stream->MaxGlobalInstanceCount = 1;
    Stream->MaxFilterInstanceCount = 1;
    Stream->KsPinDescriptor.DataRanges = Ranges;
    Stream->KsPinDescriptor.DataRangesCount = RangeCount;
    Stream->KsPinDescriptor.DataFlow = Terminal->Render ? KSPIN_DATAFLOW_IN : KSPIN_DATAFLOW_OUT;
    Stream->KsPinDescriptor.Communication = KSPIN_COMMUNICATION_SINK;
    Stream->KsPinDescriptor.Category = &CategoryAudio;
    Inner->DataRanges = const_cast<PKSDATARANGE *>(AnalogRanges);
    Inner->DataRangesCount = RTL_NUMBER_OF(AnalogRanges);
    Inner->DataFlow = Terminal->Render ? KSPIN_DATAFLOW_OUT : KSPIN_DATAFLOW_IN;
    Inner->Communication = KSPIN_COMMUNICATION_NONE;
    Inner->Category = &CategoryAudio;
    m_Nodes[Index].Type = Terminal->Render ? &NodeDac : &NodeAdc;
    m_Connections[2 * Index] = { PCFILTER_NODE, Source, Index, KSNODEPIN_STANDARD_IN };
    m_Connections[2 * Index + 1] = { Index, KSNODEPIN_STANDARD_OUT, PCFILTER_NODE, Sink };
}

NTSTATUS
CWave::Prepare(
    _In_ CFunction *Function)
{
    const UA_TOPOLOGY *Shape = Function->Topology();
    ULONG RangeCount = 0, Count, i;
    BOOLEAN Render = FALSE, Capture = FALSE;
    PKSDATARANGE_AUDIO Ranges;
    PKSDATARANGE *Pointers;

    PAGED_CODE();
    m_Function = Function;
    m_Function->AddRef();
    m_Terminals = static_cast<PTERMINAL>(ExAllocatePoolZero(NonPagedPoolNx, Shape->PinCount * sizeof(*m_Terminals), UA_TAG));
    if (m_Terminals == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; i < Shape->PinCount; i++)
    {
        PTERMINAL Terminal = &m_Terminals[m_TerminalCount];

        if (Shape->Pins[i].Kind != UaPinSound)
            continue;
        Terminal->Entity = Shape->Pins[i].Terminal;
        Terminal->Render = Shape->Pins[i].In;
        Render |= Terminal->Render;
        Capture |= !Terminal->Render;
        ReadRates(Terminal);
        RangeCount += FillRanges(Terminal, NULL, NULL);
        m_TerminalCount++;
    }
    if (RangeCount == 0)
        return STATUS_NOT_SUPPORTED;

    /* Arrays with the largest alignment come first */
    C_ASSERT(sizeof(PCPIN_DESCRIPTOR) % sizeof(PVOID) == 0);
    C_ASSERT(sizeof(KSDATARANGE_AUDIO) % sizeof(PVOID) == 0);
    C_ASSERT(sizeof(PCNODE_DESCRIPTOR) % sizeof(PVOID) == 0);
    m_Pins = static_cast<PPCPIN_DESCRIPTOR>(ExAllocatePoolZero(NonPagedPoolNx, RangeCount * (sizeof(*Ranges) + sizeof(*Pointers)) +
                                            m_TerminalCount * (2 * sizeof(*m_Pins) + sizeof(*m_Nodes) + 2 * sizeof(*m_Connections)), UA_TAG));
    if (m_Pins == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Ranges = reinterpret_cast<PKSDATARANGE_AUDIO>(m_Pins + 2 * m_TerminalCount);
    Pointers = reinterpret_cast<PKSDATARANGE *>(Ranges + RangeCount);
    m_Nodes = reinterpret_cast<PPCNODE_DESCRIPTOR>(Pointers + RangeCount);
    m_Connections = reinterpret_cast<PPCCONNECTION_DESCRIPTOR>(m_Nodes + m_TerminalCount);
    for (i = 0; i < m_TerminalCount; i++)
    {
        Count = FillRanges(&m_Terminals[i], Ranges, Pointers);
        ASSERT(Count <= RangeCount);
        DescribeTerminal(i, Pointers, Count);
        Ranges += Count;
        Pointers += Count;
        RangeCount -= Count;
    }
    ASSERT(RangeCount == 0);

    m_Categories[m_Filter.CategoryCount++] = CategoryAudio;
    m_Categories[m_Filter.CategoryCount++] = CategoryRealtime;
    if (Render)
        m_Categories[m_Filter.CategoryCount++] = CategoryRender;
    if (Capture)
        m_Categories[m_Filter.CategoryCount++] = CategoryCapture;
    m_Filter.Categories = m_Categories;
    m_Filter.PinSize = sizeof(*m_Pins);
    m_Filter.PinCount = 2 * m_TerminalCount;
    m_Filter.Pins = m_Pins;
    m_Filter.NodeSize = sizeof(*m_Nodes);
    m_Filter.NodeCount = m_TerminalCount;
    m_Filter.Nodes = m_Nodes;
    m_Filter.ConnectionCount = 2 * m_TerminalCount;
    m_Filter.Connections = m_Connections;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CWave::GetDescription(
    _Out_ PPCFILTER_DESCRIPTOR *Description)
{
    PAGED_CODE();
    *Description = &m_Filter;
    return STATUS_SUCCESS;
}

/* The wave format inside a data format; FALSE if it is none or its parts do not fit each other */
static
BOOLEAN
ReadWave(
    _In_ const KSDATAFORMAT *Format,
    _Out_ PWAVE Wave)
{
    const WAVEFORMATEX *Basic = reinterpret_cast<const WAVEFORMATEX *>(Format + 1);
    const WAVEFORMATEXTENSIBLE *Extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(Format + 1);

    PAGED_CODE();
    RtlZeroMemory(Wave, sizeof(*Wave));
    if (Format->FormatSize < sizeof(*Format) + sizeof(*Basic) || !IsEqualGUIDAligned(Format->MajorFormat, TypeAudio) || !IsEqualGUIDAligned(Format->Specifier, SpecifierWave))
        return FALSE;
    if (Basic->nChannels == 0 || Basic->nSamplesPerSec == 0 || Basic->wBitsPerSample == 0 || Basic->wBitsPerSample % 8 != 0 ||
        Basic->nBlockAlign != Basic->nChannels * (Basic->wBitsPerSample / 8))
    {
        return FALSE;
    }
    Wave->Rate = Basic->nSamplesPerSec;
    Wave->Channels = Basic->nChannels;
    Wave->ContainerBytes = Basic->wBitsPerSample / 8;
    Wave->ValidBits = Basic->wBitsPerSample;
    if (Basic->wFormatTag != WAVE_FORMAT_EXTENSIBLE)
    {
        Wave->Subtype = SubtypePcm;
        Wave->Subtype.Data1 = Basic->wFormatTag;
        return TRUE;
    }
    if (Format->FormatSize < sizeof(*Format) + sizeof(*Extensible) || Basic->cbSize < sizeof(*Extensible) - sizeof(*Basic))
        return FALSE;
    Wave->Subtype = Extensible->SubFormat;
    if (Extensible->Samples.wValidBitsPerSample != 0)
        Wave->ValidBits = Extensible->Samples.wValidBitsPerSample;
    return TRUE;
}

STDMETHODIMP_(NTSTATUS)
CWave::DataRangeIntersection(
    _In_ ULONG PinId,
    _In_ PKSDATARANGE DataRange,
    _In_ PKSDATARANGE MatchingDataRange,
    _In_ ULONG OutputBufferLength,
    _Out_writes_bytes_to_opt_(OutputBufferLength, *ResultantFormatLength) PVOID ResultantFormat,
    _Out_ PULONG ResultantFormatLength)
{
    const KSDATARANGE_AUDIO *Wanted = reinterpret_cast<const KSDATARANGE_AUDIO *>(DataRange), *Own = reinterpret_cast<const KSDATARANGE_AUDIO *>(MatchingDataRange);
    PKSDATAFORMAT Format = static_cast<PKSDATAFORMAT>(ResultantFormat);
    PWAVEFORMATEXTENSIBLE Wave = reinterpret_cast<PWAVEFORMATEXTENSIBLE>(Format + 1);
    const ULONG Size = sizeof(*Format) + sizeof(*Wave), Bytes = Own->DataRange.SampleSize;
    const UA_FUNCTION *Function = m_Function->Usb()->Function;
    const UA_SETTING *Setting = NULL;
    ULONG i;

    PAGED_CODE();
    *ResultantFormatLength = 0;
    if (PinId % 2 != 0 || PinId / 2 >= m_TerminalCount || DataRange->FormatSize < sizeof(*Wanted) || !IsEqualGUIDAligned(DataRange->Specifier, SpecifierWave))
        return STATUS_NO_MATCH;

    /* Every range has one rate */
    if (Own->MaximumSampleFrequency < Wanted->MinimumSampleFrequency || Own->MaximumSampleFrequency > Wanted->MaximumSampleFrequency ||
        Wanted->MaximumChannels < Own->MaximumChannels || Wanted->MaximumBitsPerSample < Own->MinimumBitsPerSample || Wanted->MinimumBitsPerSample > Own->MaximumBitsPerSample)
    {
        return STATUS_NO_MATCH;
    }
    *ResultantFormatLength = Size;
    if (OutputBufferLength == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (OutputBufferLength < Size)
        return STATUS_BUFFER_TOO_SMALL;

    for (i = 0; i < Function->SettingCount && Setting == NULL; i++)
    {
        if (Function->Settings[i].Terminal == m_Terminals[PinId / 2].Entity->Id && Function->Settings[i].Channels == Own->MaximumChannels)
            Setting = &Function->Settings[i];
    }
    ASSERT(Setting != NULL);
    RtlZeroMemory(Format, Size);
    Format->FormatSize = Size;
    Format->SampleSize = Bytes;
    Format->MajorFormat = TypeAudio;
    Format->SubFormat = Own->DataRange.SubFormat;
    Format->Specifier = SpecifierWave;
    Wave->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    Wave->Format.nChannels = static_cast<WORD>(Own->MaximumChannels);
    Wave->Format.nSamplesPerSec = Own->MaximumSampleFrequency;
    Wave->Format.wBitsPerSample = static_cast<WORD>(Own->MaximumBitsPerSample);
    Wave->Format.nBlockAlign = static_cast<WORD>(Bytes);
    Wave->Format.nAvgBytesPerSec = Wave->Format.nSamplesPerSec * Bytes;
    Wave->Format.cbSize = sizeof(*Wave) - sizeof(Wave->Format);
    Wave->Samples.wValidBitsPerSample = static_cast<WORD>(Own->MinimumBitsPerSample);
    Wave->dwChannelMask = Setting != NULL && Setting->ChannelMask != 0 ? Setting->ChannelMask : Own->MaximumChannels < 32 ? (1UL << Own->MaximumChannels) - 1 : 0;
    Wave->SubFormat = Own->DataRange.SubFormat;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CWave::Init(
    _In_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList,
    _In_ PPORTWAVERT Port)
{
    UNREFERENCED_PARAMETER(UnknownAdapter);
    UNREFERENCED_PARAMETER(ResourceList);
    UNREFERENCED_PARAMETER(Port);
    PAGED_CODE();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CWave::NewStream(
    _Out_ PMINIPORTWAVERTSTREAM *Stream,
    _In_ PPORTWAVERTSTREAM PortStream,
    _In_ ULONG Pin,
    _In_ BOOLEAN Capture,
    _In_ PKSDATAFORMAT DataFormat)
{
    const UA_SETTING *Setting;
    WAVE Wave;

    PAGED_CODE();
    *Stream = NULL;
    if (Pin % 2 != 0 || Pin / 2 >= m_TerminalCount || (Capture != FALSE) == (m_Terminals[Pin / 2].Render != FALSE))
        return STATUS_INVALID_PARAMETER;
    Setting = ReadWave(DataFormat, &Wave) ? FindSetting(&m_Terminals[Pin / 2], &Wave) : NULL;
    if (Setting == NULL)
        return STATUS_NO_MATCH;
    return CreateWaveStream(m_Function, Setting, Wave.Rate, PortStream, Stream);
}

/* The host controller has the only bus master, so no adapter object is needed */
STDMETHODIMP_(NTSTATUS)
CWave::GetDeviceDescription(
    _Out_ PDEVICE_DESCRIPTION DeviceDescription)
{
    PAGED_CODE();
    RtlZeroMemory(DeviceDescription, sizeof(*DeviceDescription));
    DeviceDescription->Version = DEVICE_DESCRIPTION_VERSION;
    DeviceDescription->Master = TRUE;
    DeviceDescription->ScatterGather = TRUE;
    DeviceDescription->Dma32BitAddresses = TRUE;
    DeviceDescription->Dma64BitAddresses = TRUE;
    DeviceDescription->InterfaceType = InterfaceTypeUndefined;
    DeviceDescription->MaximumLength = MAXULONG;
    return STATUS_SUCCESS;
}

NTSTATUS
CreateWaveMiniport(
    _In_ CFunction *Function,
    _Outptr_ PUNKNOWN *Miniport)
{
    CWave *Wave;
    NTSTATUS Status;

    PAGED_CODE();
    *Miniport = NULL;
    Wave = new (NonPagedPoolNx, UA_TAG) CWave(NULL);
    if (Wave == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Wave->AddRef();
    Status = Wave->Prepare(Function);
    if (!NT_SUCCESS(Status))
    {
        Wave->Release();
        return Status;
    }
    *Miniport = static_cast<PUNKNOWN>(static_cast<PMINIPORTWAVERT>(Wave));
    return STATUS_SUCCESS;
}

#pragma code_seg()
