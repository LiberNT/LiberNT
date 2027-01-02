/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WaveRT filter and stream of an endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hdadrv.h"

#define HDA_PREFERRED_RATE 48000
#define HDA_PREFERRED_CHANNELS 2

const GUID HdaCategoryRealtime = { STATIC_KSCATEGORY_REALTIME };
static const GUID HdaCategoriesRender[] = { { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_RENDER) }, { STATIC_KSCATEGORY_REALTIME } };
static const GUID HdaCategoriesCapture[] = { { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_CAPTURE) }, { STATIC_KSCATEGORY_REALTIME } };

static KSDATARANGE HdaBridgeRange =
{
    { sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG) }, { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) } }
};
static PKSDATARANGE HdaBridgeRanges[] = { &HdaBridgeRange };

static ULONG HdaValidBits(const HDACODEC_ENDPOINT *Endpoint, ULONG ContainerBits)
{
    if (ContainerBits == 16)
        return Endpoint->Supports16Bit ? 16 : 0;
    if (ContainerBits == 32)
        return Endpoint->ContainerBits32ValidBits;
    return 0;
}

static BOOLEAN HdaRateSupported(const HDACODEC_ENDPOINT *Endpoint, ULONG Rate)
{
    ULONG Index;

    for (Index = 0; Index < Endpoint->RateCount; Index++)
    {
        if (Endpoint->Rates[Index] == Rate)
            return TRUE;
    }
    return FALSE;
}

BOOLEAN HdaFormatSupported(const HDACODEC_ENDPOINT *Endpoint, const WAVEFORMATEX *Format)
{
    ULONG ValidBits = Format->wBitsPerSample;

    if (Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        const WAVEFORMATEXTENSIBLE *Extensible = (const WAVEFORMATEXTENSIBLE *)Format;

        if (Format->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX) ||
            !IsEqualGUIDAligned(Extensible->SubFormat, KSDATAFORMAT_SUBTYPE_PCM))
            return FALSE;
        ValidBits = Extensible->Samples.wValidBitsPerSample;
    }
    else if (Format->wFormatTag != WAVE_FORMAT_PCM)
    {
        return FALSE;
    }

    if (Format->nChannels == 0 || Format->nChannels > Endpoint->MaxChannels)
        return FALSE;
    if (ValidBits == 0 || ValidBits > HdaValidBits(Endpoint, Format->wBitsPerSample))
        return FALSE;
    if (!HdaRateSupported(Endpoint, Format->nSamplesPerSec))
        return FALSE;
    if (Format->nBlockAlign != Format->nChannels * Format->wBitsPerSample / 8 ||
        Format->nAvgBytesPerSec != Format->nSamplesPerSec * Format->nBlockAlign)
        return FALSE;
    return TRUE;
}

static const WAVEFORMATEX *HdaWaveFormat(PKSDATAFORMAT DataFormat)
{
    if (DataFormat->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX) ||
        !IsEqualGUIDAligned(DataFormat->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !IsEqualGUIDAligned(DataFormat->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX))
        return NULL;
    const WAVEFORMATEX *Format = &((PKSDATAFORMAT_WAVEFORMATEX)DataFormat)->WaveFormatEx;
    if (Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        DataFormat->FormatSize < sizeof(KSDATAFORMAT) + sizeof(WAVEFORMATEXTENSIBLE))
        return NULL;
    return Format;
}

/* The stream */

class CHdaWaveRTStream : public CHdaObject<IMiniportWaveRTStreamNotification>
{
public:
    CHdaWaveRTStream(CHdaAdapter *Adapter, ULONG Index, BOOLEAN Capture, PPORTWAVERTSTREAM PortStream);
    ~CHdaWaveRTStream();

    STDMETHODIMP QueryInterface(REFIID Interface, PVOID *Object);
    IMP_IMiniportWaveRTStream;
    IMP_IMiniportWaveRTStreamNotification;

    NTSTATUS Init(const WAVEFORMATEX *Format);

private:
    NTSTATUS SetEngineState(HDAUDIO_STREAM_STATE State);
    NTSTATUS ResetEngine();
    VOID ReleaseBuffer();
    ULONG WriteOffset(ULONG PlayOffset);

    CHdaAdapter *m_Adapter;
    ULONG m_Index;
    BOOLEAN m_Capture;
    PPORTWAVERTSTREAM m_PortStream;
    HANDLE m_Engine;
    PMDL m_Mdl;
    SIZE_T m_BufferSize;
    BOOLEAN m_Notifying;
    UCHAR m_StreamId;
    ULONG m_FifoSize;
    PULONG m_Position;
    KSSTATE m_State;
    HDAUDIO_STREAM_STATE m_EngineState;
    BOOLEAN m_CodecRunning;
    BOOLEAN m_Captured;
    union
    {
        WAVEFORMATEX Ex;
        WAVEFORMATEXTENSIBLE Extensible;
    } m_Format;
};

CHdaWaveRTStream::CHdaWaveRTStream(CHdaAdapter *Adapter, ULONG Index, BOOLEAN Capture, PPORTWAVERTSTREAM PortStream)
    : m_Adapter(Adapter), m_Index(Index), m_Capture(Capture), m_PortStream(PortStream), m_Engine(NULL), m_Mdl(NULL),
      m_BufferSize(0), m_Notifying(FALSE), m_StreamId(0), m_FifoSize(0), m_Position(NULL), m_State(KSSTATE_STOP),
      m_EngineState(ResetState), m_CodecRunning(FALSE), m_Captured(FALSE)
{
    m_Adapter->AddRef();
    m_PortStream->AddRef();
    RtlZeroMemory(&m_Format, sizeof(m_Format));
}

CHdaWaveRTStream::~CHdaWaveRTStream()
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    NTSTATUS Status;

    if (m_CodecRunning)
        m_Adapter->StopStream(m_Index);
    ReleaseBuffer();
    if (m_Engine != NULL)
    {
        Status = Bus->FreeDmaEngine(Bus->Context, m_Engine);
        if (!NT_SUCCESS(Status))
            DPRINT1("hdaudio: DMA engine of endpoint %lu not freed (0x%08lx)\n", m_Index, Status);
    }
    m_PortStream->Release();
    m_Adapter->Release();
}

STDMETHODIMP CHdaWaveRTStream::QueryInterface(REFIID Interface, PVOID *Object)
{
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) || IsEqualGUIDAligned(Interface, IID_IMiniportWaveRTStream) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportWaveRTStreamNotification))
    {
        *Object = static_cast<IMiniportWaveRTStreamNotification *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    *Object = NULL;
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS CHdaWaveRTStream::Init(const WAVEFORMATEX *Format)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    HDAUDIO_STREAM_FORMAT StreamFormat;
    HDAUDIO_CONVERTER_FORMAT Converter;
    NTSTATUS Status;

    RtlCopyMemory(&m_Format, Format, Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? sizeof(WAVEFORMATEXTENSIBLE) : sizeof(WAVEFORMATEX));
    StreamFormat.SampleRate = Format->nSamplesPerSec;
    StreamFormat.ContainerSize = Format->wBitsPerSample;
    StreamFormat.ValidBitsPerSample = (Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE) ? m_Format.Extensible.Samples.wValidBitsPerSample : Format->wBitsPerSample;
    StreamFormat.NumberOfChannels = Format->nChannels;
    if (m_Capture)
        Status = Bus->AllocateCaptureDmaEngine(Bus->Context, m_Adapter->CodecAddress(), &StreamFormat, &m_Engine, &Converter);
    else
        Status = Bus->AllocateRenderDmaEngine(Bus->Context, &StreamFormat, FALSE, &m_Engine, &Converter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("hdaudio: no DMA engine for endpoint %lu (0x%08lx)\n", m_Index, Status);
        m_Engine = NULL;
        return Status;
    }
    Status = Bus->GetLinkPositionRegister(Bus->Context, m_Engine, &m_Position);
    if (!NT_SUCCESS(Status))
        m_Position = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS CHdaWaveRTStream::SetEngineState(HDAUDIO_STREAM_STATE State)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    NTSTATUS Status;

    if (m_EngineState == State)
        return STATUS_SUCCESS;
    ASSERT(m_EngineState == PauseState || State == PauseState);
    Status = Bus->SetDmaEngineState(Bus->Context, State, 1, &m_Engine);
    if (NT_SUCCESS(Status))
        m_EngineState = State;
    return Status;
}

NTSTATUS CHdaWaveRTStream::ResetEngine()
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (m_EngineState == RunState)
        Status = SetEngineState(PauseState);
    if (NT_SUCCESS(Status))
        Status = SetEngineState(ResetState);
    return Status;
}

VOID CHdaWaveRTStream::ReleaseBuffer()
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    NTSTATUS Status;

    if (m_Mdl == NULL)
        return;
    Status = ResetEngine();
    if (!NT_SUCCESS(Status))
        DPRINT1("hdaudio: DMA engine of endpoint %lu not reset (0x%08lx)\n", m_Index, Status);
    if (m_Notifying)
        Status = Bus->FreeDmaBufferWithNotification(Bus->Context, m_Engine, m_Mdl, m_BufferSize);
    else
        Status = Bus->FreeDmaBuffer(Bus->Context, m_Engine);
    if (!NT_SUCCESS(Status))
        DPRINT1("hdaudio: DMA buffer of endpoint %lu not freed (0x%08lx)\n", m_Index, Status);
    m_Mdl = NULL;
    m_BufferSize = 0;
    m_Notifying = FALSE;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::AllocateAudioBuffer(ULONG RequestedSize, PMDL *AudioBufferMdl, ULONG *ActualSize,
                                                             ULONG *OffsetFromFirstPage, MEMORY_CACHING_TYPE *CacheType)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    NTSTATUS Status;

    if (m_Mdl != NULL || m_State != KSSTATE_STOP)
        return STATUS_INVALID_DEVICE_STATE;
    Status = Bus->AllocateDmaBuffer(Bus->Context, m_Engine, RequestedSize, &m_Mdl, &m_BufferSize, &m_StreamId, &m_FifoSize);
    if (!NT_SUCCESS(Status))
    {
        m_Mdl = NULL;
        return Status;
    }
    ASSERT(m_BufferSize <= MAXULONG);
    *AudioBufferMdl = m_Mdl;
    *ActualSize = (ULONG)m_BufferSize;
    *OffsetFromFirstPage = 0;
    *CacheType = MmCached;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(VOID) CHdaWaveRTStream::FreeAudioBuffer(PMDL AudioBufferMdl, ULONG BufferSize)
{
    UNREFERENCED_PARAMETER(BufferSize);
    ASSERT(AudioBufferMdl == m_Mdl);
    ASSERT(!m_Notifying);
    ReleaseBuffer();
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::AllocateBufferWithNotification(ULONG NotificationCount, ULONG RequestedSize, PMDL *AudioBufferMdl,
                                                                        ULONG *ActualSize, ULONG *OffsetFromFirstPage, MEMORY_CACHING_TYPE *CacheType)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    SIZE_T Offset = 0;
    NTSTATUS Status;

    if (m_Mdl != NULL || m_State != KSSTATE_STOP)
        return STATUS_INVALID_DEVICE_STATE;
    if (NotificationCount != 1 && NotificationCount != 2)
        return STATUS_INVALID_PARAMETER;
    Status = Bus->AllocateDmaBufferWithNotification(Bus->Context, m_Engine, NotificationCount, RequestedSize, &m_Mdl, &m_BufferSize,
                                                    &Offset, &m_StreamId, &m_FifoSize);
    if (!NT_SUCCESS(Status))
    {
        m_Mdl = NULL;
        return Status;
    }
    ASSERT(m_BufferSize <= MAXULONG);
    ASSERT(Offset < PAGE_SIZE);
    m_Notifying = TRUE;
    *AudioBufferMdl = m_Mdl;
    *ActualSize = (ULONG)m_BufferSize;
    *OffsetFromFirstPage = (ULONG)Offset;
    *CacheType = MmCached;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(VOID) CHdaWaveRTStream::FreeBufferWithNotification(PMDL AudioBufferMdl, ULONG BufferSize)
{
    UNREFERENCED_PARAMETER(BufferSize);
    ASSERT(AudioBufferMdl == m_Mdl);
    ASSERT(m_Notifying);
    ReleaseBuffer();
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::RegisterNotificationEvent(PKEVENT NotificationEvent)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();

    if (!m_Notifying)
        return STATUS_INVALID_DEVICE_STATE;
    return Bus->RegisterNotificationEvent(Bus->Context, m_Engine, NotificationEvent);
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::UnregisterNotificationEvent(PKEVENT NotificationEvent)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();

    /* PortCls frees the buffer of a closed pin before it unregisters the events */
    return Bus->UnregisterNotificationEvent(Bus->Context, m_Engine, NotificationEvent);
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::SetFormat(PKSDATAFORMAT DataFormat)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    const WAVEFORMATEX *Format = HdaWaveFormat(DataFormat);
    HDAUDIO_STREAM_FORMAT StreamFormat;
    HDAUDIO_CONVERTER_FORMAT Converter;
    SIZE_T CopySize;
    NTSTATUS Status;

    if (Format == NULL || !HdaFormatSupported(&m_Adapter->Endpoint(m_Index)->Info, Format))
        return STATUS_INVALID_PARAMETER;

    CopySize = Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? sizeof(WAVEFORMATEXTENSIBLE) : sizeof(WAVEFORMATEX);
    if (RtlEqualMemory(Format, &m_Format, CopySize))
        return STATUS_SUCCESS;

    if (m_State != KSSTATE_STOP || m_Mdl != NULL || m_Engine == NULL)
        return STATUS_INVALID_DEVICE_STATE;

    StreamFormat.SampleRate = Format->nSamplesPerSec;
    StreamFormat.ContainerSize = Format->wBitsPerSample;
    StreamFormat.ValidBitsPerSample = (Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
        ? ((const WAVEFORMATEXTENSIBLE *)Format)->Samples.wValidBitsPerSample
        : Format->wBitsPerSample;
    StreamFormat.NumberOfChannels = Format->nChannels;

    Status = Bus->ChangeBandwidthAllocation(Bus->Context, m_Engine, &StreamFormat, &Converter);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&m_Format, sizeof(m_Format));
    RtlCopyMemory(&m_Format, Format, CopySize);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::SetState(KSSTATE State)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (State == m_State)
        return STATUS_SUCCESS;

    switch (State)
    {
    case KSSTATE_STOP:
        Status = ResetEngine();
        if (NT_SUCCESS(Status) && m_CodecRunning)
        {
            m_Adapter->StopStream(m_Index);
            m_CodecRunning = FALSE;
        }
        break;

    case KSSTATE_ACQUIRE:
    case KSSTATE_PAUSE:
        if (m_State == KSSTATE_STOP && m_Mdl == NULL)
            return STATUS_INVALID_DEVICE_STATE;
        if (m_State == KSSTATE_RUN)
            Status = SetEngineState(PauseState);
        break;

    case KSSTATE_RUN:
        if (m_Mdl == NULL || m_StreamId == 0)
            return STATUS_INVALID_DEVICE_STATE;
        Status = SetEngineState(PauseState);
        if (NT_SUCCESS(Status) && !m_CodecRunning)
        {
            Status = m_Adapter->StartStream(m_Index, m_StreamId, &m_Format.Ex);
            m_CodecRunning = NT_SUCCESS(Status);
        }
        if (NT_SUCCESS(Status))
            Status = SetEngineState(RunState);
        break;

    default:
        return STATUS_INVALID_PARAMETER;
    }

    if (NT_SUCCESS(Status))
    {
        m_State = State;
        if (State == KSSTATE_STOP || State == KSSTATE_ACQUIRE)
            m_Captured = FALSE;
    }
    else
    {
        DPRINT1("hdaudio: endpoint %lu did not go from state %d to %d (0x%08lx)\n", m_Index, m_State, State, Status);
        if (m_EngineState == PauseState)
            m_State = KSSTATE_PAUSE;
    }
    ASSERT((m_State == KSSTATE_RUN) == (m_EngineState == RunState));
    ASSERT(m_State != KSSTATE_RUN || m_CodecRunning);
    ASSERT(m_State != KSSTATE_STOP || m_EngineState == ResetState);
    ASSERT(m_State != KSSTATE_STOP || !m_CodecRunning);
    return Status;
}

/* What the FIFO holds lies ahead of the link on render and behind it on capture */
ULONG CHdaWaveRTStream::WriteOffset(ULONG PlayOffset)
{
    ULONG Size = (ULONG)m_BufferSize, Fifo;

    ASSERT(PlayOffset < Size);
    Fifo = min(m_FifoSize, Size - 1);
    if (!m_Capture)
        return (PlayOffset + Fifo) % Size;
    if (PlayOffset > Fifo)
        m_Captured = TRUE;
    return m_Captured ? (PlayOffset + Size - Fifo) % Size : 0;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::GetPosition(PKSAUDIO_POSITION Position)
{
    ULONG Offset;

    Position->PlayOffset = 0;
    Position->WriteOffset = 0;
    /* A paused stream reports 0 too, although it goes on from where it was */
    if (m_State != KSSTATE_RUN || m_Position == NULL || m_BufferSize == 0)
        return STATUS_SUCCESS;

    Offset = READ_REGISTER_ULONG(m_Position) % (ULONG)m_BufferSize;
    Position->PlayOffset = Offset;
    Position->WriteOffset = WriteOffset(Offset);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(VOID) CHdaWaveRTStream::GetHWLatency(KSRTAUDIO_HWLATENCY *Latency)
{
    Latency->FifoSize = m_FifoSize;
    Latency->ChipsetDelay = 0;
    Latency->CodecDelay = 0;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::GetPositionRegister(KSRTAUDIO_HWREGISTER *Register)
{
    if (Register == NULL)
        return STATUS_INVALID_PARAMETER;
    if (m_Position == NULL)
        return STATUS_NOT_SUPPORTED;

    Register->Register = m_Position;
    Register->Width = 32;
    Register->Numerator = 0;
    Register->Denominator = 0;
    Register->Accuracy = m_FifoSize;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRTStream::GetClockRegister(KSRTAUDIO_HWREGISTER *Register)
{
    PHDAUDIO_BUS_INTERFACE_V2 Bus = m_Adapter->Bus();
    PULONG WallClock = NULL;

    if (Register == NULL)
        return STATUS_INVALID_PARAMETER;

    Bus->GetWallClockRegister(Bus->Context, &WallClock);
    if (WallClock == NULL)
        return STATUS_NOT_SUPPORTED;

    Register->Register = WallClock;
    Register->Width = 32;
    Register->Numerator = 24000000;
    Register->Denominator = 1;
    Register->Accuracy = 1;
    return STATUS_SUCCESS;
}

/* The filter */

class CHdaWaveRT : public CHdaObject<IMiniportWaveRT>
{
public:
    CHdaWaveRT(CHdaAdapter *Adapter, ULONG Index);
    ~CHdaWaveRT();

    STDMETHODIMP QueryInterface(REFIID Interface, PVOID *Object);
    IMP_IMiniportWaveRT;

private:
    VOID BuildDescriptor();

    CHdaAdapter *m_Adapter;
    ULONG m_Index;
    BOOLEAN m_Render;
    PPORTWAVERT m_Port;
    ULONG m_RangeCount;
    KSDATARANGE_AUDIO m_Ranges[HDA_MAX_DATA_RANGES];
    PKSDATARANGE m_RangePointers[HDA_MAX_DATA_RANGES];
    PCPIN_DESCRIPTOR m_Pins[2];
    PCNODE_DESCRIPTOR m_Nodes[1];
    PCCONNECTION_DESCRIPTOR m_Connections[2];
    PCFILTER_DESCRIPTOR m_Filter;
};

CHdaWaveRT::CHdaWaveRT(CHdaAdapter *Adapter, ULONG Index)
    : m_Adapter(Adapter), m_Index(Index), m_Port(NULL), m_RangeCount(0)
{
    m_Adapter->AddRef();
    m_Render = m_Adapter->Endpoint(Index)->Info.Render != 0;
    BuildDescriptor();
}

CHdaWaveRT::~CHdaWaveRT()
{
    if (m_Port != NULL)
        m_Port->Release();
    m_Adapter->Release();
}

STDMETHODIMP CHdaWaveRT::QueryInterface(REFIID Interface, PVOID *Object)
{
    if (IsEqualGUIDAligned(Interface, IID_IUnknown) || IsEqualGUIDAligned(Interface, IID_IMiniport) ||
        IsEqualGUIDAligned(Interface, IID_IMiniportWaveRT))
    {
        *Object = static_cast<IMiniportWaveRT *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    *Object = NULL;
    return STATUS_INVALID_PARAMETER;
}

VOID CHdaWaveRT::BuildDescriptor()
{
    const HDACODEC_ENDPOINT *Info = &m_Adapter->Endpoint(m_Index)->Info;
    ULONG Rate, Container;
    PCPIN_DESCRIPTOR *Stream = &m_Pins[HDA_WAVE_PIN_STREAM];
    PCPIN_DESCRIPTOR *Bridge = &m_Pins[HDA_WAVE_PIN_BRIDGE];

    for (Rate = 0; Rate < Info->RateCount; Rate++)
    {
        for (Container = 16; Container <= 32; Container += 16)
        {
            ULONG ValidBits = HdaValidBits(Info, Container);
            PKSDATARANGE_AUDIO Range;

            if (ValidBits == 0 || m_RangeCount >= HDA_MAX_DATA_RANGES)
                continue;
            Range = &m_Ranges[m_RangeCount];
            Range->DataRange.FormatSize = sizeof(KSDATARANGE_AUDIO);
            Range->DataRange.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
            Range->DataRange.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
            Range->DataRange.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
            Range->MaximumChannels = Info->MaxChannels;
            Range->MinimumBitsPerSample = Container == 16 ? 16 : min(ValidBits, 24UL);
            Range->MaximumBitsPerSample = Container == 16 ? 16 : ValidBits;
            Range->MinimumSampleFrequency = Info->Rates[Rate];
            Range->MaximumSampleFrequency = Info->Rates[Rate];
            m_RangePointers[m_RangeCount] = &Range->DataRange;
            m_RangeCount++;
        }
    }

    Stream->MaxGlobalInstanceCount = 1;
    Stream->MaxFilterInstanceCount = 1;
    Stream->MinFilterInstanceCount = 0;
    Stream->KsPinDescriptor.DataRangesCount = m_RangeCount;
    Stream->KsPinDescriptor.DataRanges = m_RangePointers;
    Stream->KsPinDescriptor.DataFlow = m_Render ? KSPIN_DATAFLOW_IN : KSPIN_DATAFLOW_OUT;
    Stream->KsPinDescriptor.Communication = KSPIN_COMMUNICATION_SINK;
    Stream->KsPinDescriptor.Category = &KSCATEGORY_AUDIO;

    Bridge->KsPinDescriptor.DataRangesCount = RTL_NUMBER_OF(HdaBridgeRanges);
    Bridge->KsPinDescriptor.DataRanges = HdaBridgeRanges;
    Bridge->KsPinDescriptor.DataFlow = m_Render ? KSPIN_DATAFLOW_OUT : KSPIN_DATAFLOW_IN;
    Bridge->KsPinDescriptor.Communication = KSPIN_COMMUNICATION_NONE;
    Bridge->KsPinDescriptor.Category = &KSCATEGORY_AUDIO;

    m_Nodes[0].Type = m_Render ? &KSNODETYPE_DAC : &KSNODETYPE_ADC;
    m_Connections[0] = { PCFILTER_NODE, static_cast<ULONG>(m_Render ? HDA_WAVE_PIN_STREAM : HDA_WAVE_PIN_BRIDGE), 0, 1 };
    m_Connections[1] = { 0, 0, PCFILTER_NODE, static_cast<ULONG>(m_Render ? HDA_WAVE_PIN_BRIDGE : HDA_WAVE_PIN_STREAM) };

    m_Filter.Version = 0;
    m_Filter.AutomationTable = NULL;
    m_Filter.PinSize = sizeof(PCPIN_DESCRIPTOR);
    m_Filter.PinCount = RTL_NUMBER_OF(m_Pins);
    m_Filter.Pins = m_Pins;
    m_Filter.NodeSize = sizeof(PCNODE_DESCRIPTOR);
    m_Filter.NodeCount = RTL_NUMBER_OF(m_Nodes);
    m_Filter.Nodes = m_Nodes;
    m_Filter.ConnectionCount = RTL_NUMBER_OF(m_Connections);
    m_Filter.Connections = m_Connections;
    m_Filter.CategoryCount = m_Render ? RTL_NUMBER_OF(HdaCategoriesRender) : RTL_NUMBER_OF(HdaCategoriesCapture);
    m_Filter.Categories = m_Render ? HdaCategoriesRender : HdaCategoriesCapture;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRT::GetDescription(PPCFILTER_DESCRIPTOR *Description)
{
    *Description = &m_Filter;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRT::DataRangeIntersection(ULONG PinId, PKSDATARANGE DataRange, PKSDATARANGE MatchingDataRange,
                                                         ULONG OutputBufferLength, PVOID ResultantFormat, PULONG ResultantFormatLength)
{
    PKSDATARANGE_AUDIO Ours = (PKSDATARANGE_AUDIO)MatchingDataRange;
    PKSDATARANGE_AUDIO Theirs = (PKSDATARANGE_AUDIO)DataRange;
    const HDACODEC_ENDPOINT *Info = &m_Adapter->Endpoint(m_Index)->Info;
    PKSDATAFORMAT_WAVEFORMATEXTENSIBLE Result = (PKSDATAFORMAT_WAVEFORMATEXTENSIBLE)ResultantFormat;
    ULONG Channels, Bits, Container, Rate;

    if (PinId != HDA_WAVE_PIN_STREAM)
        return STATUS_NO_MATCH;
    if (!IsEqualGUIDAligned(DataRange->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) &&
        !IsEqualGUIDAligned(DataRange->MajorFormat, KSDATAFORMAT_TYPE_WILDCARD))
        return STATUS_NO_MATCH;
    if (!IsEqualGUIDAligned(DataRange->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) &&
        !IsEqualGUIDAligned(DataRange->SubFormat, KSDATAFORMAT_SUBTYPE_WILDCARD))
        return STATUS_NO_MATCH;
    if (!IsEqualGUIDAligned(DataRange->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) &&
        !IsEqualGUIDAligned(DataRange->Specifier, KSDATAFORMAT_SPECIFIER_WILDCARD))
        return STATUS_NO_MATCH;

    Channels = Ours->MaximumChannels;
    Bits = Ours->MaximumBitsPerSample;
    Rate = Ours->MaximumSampleFrequency;
    if (DataRange->FormatSize >= sizeof(KSDATARANGE_AUDIO))
    {
        if (Theirs->MaximumChannels != (ULONG)-1)
            Channels = min(Channels, Theirs->MaximumChannels);
        if (Theirs->MaximumBitsPerSample < Ours->MinimumBitsPerSample || Theirs->MinimumBitsPerSample > Ours->MaximumBitsPerSample ||
            Theirs->MaximumSampleFrequency < Ours->MinimumSampleFrequency || Theirs->MinimumSampleFrequency > Ours->MaximumSampleFrequency)
            return STATUS_NO_MATCH;
        Bits = min(Bits, Theirs->MaximumBitsPerSample);
    }
    if (Channels == 0)
        return STATUS_NO_MATCH;
    if (Channels >= HDA_PREFERRED_CHANNELS && Info->MaxChannels >= HDA_PREFERRED_CHANNELS)
        Channels = HDA_PREFERRED_CHANNELS;
    if (Rate != HDA_PREFERRED_RATE && HdaRateSupported(Info, HDA_PREFERRED_RATE) && Ours->MinimumSampleFrequency <= HDA_PREFERRED_RATE &&
        Ours->MaximumSampleFrequency >= HDA_PREFERRED_RATE)
        Rate = HDA_PREFERRED_RATE;
    Container = (Bits <= 16) ? 16 : 32;

    *ResultantFormatLength = sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE);
    if (OutputBufferLength == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (OutputBufferLength < sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE))
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Result, sizeof(*Result));
    Result->DataFormat.FormatSize = sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE);
    Result->DataFormat.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
    Result->DataFormat.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    Result->DataFormat.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
    Result->WaveFormatExt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    Result->WaveFormatExt.Format.nChannels = (WORD)Channels;
    Result->WaveFormatExt.Format.nSamplesPerSec = Rate;
    Result->WaveFormatExt.Format.wBitsPerSample = (WORD)Container;
    Result->WaveFormatExt.Format.nBlockAlign = (WORD)(Channels * Container / 8);
    Result->WaveFormatExt.Format.nAvgBytesPerSec = Rate * Result->WaveFormatExt.Format.nBlockAlign;
    Result->WaveFormatExt.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    Result->WaveFormatExt.Samples.wValidBitsPerSample = (WORD)Bits;
    Result->WaveFormatExt.dwChannelMask = (Channels == 2) ? KSAUDIO_SPEAKER_STEREO : (Channels == Info->MaxChannels ? Info->ChannelMask : 0);
    Result->WaveFormatExt.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    Result->DataFormat.SampleSize = Result->WaveFormatExt.Format.nBlockAlign;
    ASSERT(HdaFormatSupported(Info, &Result->WaveFormatExt.Format));
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRT::Init(PUNKNOWN UnknownAdapter, PRESOURCELIST ResourceList, PPORTWAVERT Port)
{
    UNREFERENCED_PARAMETER(UnknownAdapter);
    UNREFERENCED_PARAMETER(ResourceList);
    ASSERT(m_Port == NULL);
    m_Port = Port;
    m_Port->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRT::NewStream(PMINIPORTWAVERTSTREAM *Stream, PPORTWAVERTSTREAM PortStream, ULONG Pin, BOOLEAN Capture,
                                             PKSDATAFORMAT DataFormat)
{
    const WAVEFORMATEX *Format = HdaWaveFormat(DataFormat);
    CHdaWaveRTStream *NewStream;
    NTSTATUS Status;

    *Stream = NULL;
    if (Pin != HDA_WAVE_PIN_STREAM || Capture != (BOOLEAN)!m_Render)
        return STATUS_INVALID_PARAMETER;
    if (Format == NULL || !HdaFormatSupported(&m_Adapter->Endpoint(m_Index)->Info, Format))
        return STATUS_NO_MATCH;

    NewStream = new (NonPagedPool, HDA_POOL_TAG) CHdaWaveRTStream(m_Adapter, m_Index, Capture, PortStream);
    if (NewStream == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NewStream->Init(Format);
    if (!NT_SUCCESS(Status))
    {
        NewStream->Release();
        return Status;
    }
    *Stream = static_cast<IMiniportWaveRTStreamNotification *>(NewStream);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CHdaWaveRT::GetDeviceDescription(PDEVICE_DESCRIPTION DeviceDescription)
{
    RtlZeroMemory(DeviceDescription, sizeof(*DeviceDescription));
    DeviceDescription->Version = DEVICE_DESCRIPTION_VERSION;
    DeviceDescription->Master = TRUE;
    DeviceDescription->ScatterGather = TRUE;
    DeviceDescription->Dma32BitAddresses = TRUE;
    DeviceDescription->InterfaceType = PCIBus;
    DeviceDescription->MaximumLength = MAXULONG;
    return STATUS_SUCCESS;
}

NTSTATUS HdaCreateWaveRTMiniport(CHdaAdapter *Adapter, ULONG Index, PUNKNOWN *Miniport)
{
    CHdaWaveRT *WaveRT = new (NonPagedPool, HDA_POOL_TAG) CHdaWaveRT(Adapter, Index);

    *Miniport = NULL;
    if (WaveRT == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Miniport = static_cast<IMiniportWaveRT *>(WaveRT);
    return STATUS_SUCCESS;
}
