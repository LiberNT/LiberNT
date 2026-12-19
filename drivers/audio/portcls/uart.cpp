/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Built-in miniport driver of an MPU-401 in its UART mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

/* The device has a data port, and after it one port for status and commands. A status bit that is clear means ready. */
#define UART_DATA           0
#define UART_STATUS         1
#define UART_NOT_WRITABLE   0x40
#define UART_NOT_READABLE   0x80
#define UART_RESET          0xFF
#define UART_ENTER          0x3F
#define UART_ACKNOWLEDGE    0xFE

#define UART_POLLS          200
#define UART_POLL_TIME      50
#define UART_RING_SIZE      1024
#define UART_RETRY          (-10000LL)

C_ASSERT((UART_RING_SIZE & (UART_RING_SIZE - 1)) == 0);

class CMiniportUart;

class CUartStream : public IMXF, public CUnknown
{
private:
    CReference<CMiniportUart> m_Miniport;
    CReference<IAllocatorMXF> m_Allocator;
    CReference<IMasterClock> m_Clock;
    CReference<IMXF> m_Output;
    BOOLEAN m_Capture;

    KSPIN_LOCK m_Lock;
    BOOLEAN m_Running;
    PDMUS_KERNEL_EVENT m_First;
    PDMUS_KERNEL_EVENT *m_Last;
    ULONG m_Written;
    KTIMER m_Timer;
    KDPC m_TimerDpc;

    static KDEFERRED_ROUTINE TimerDue;

    VOID Write();

public:
    DECLARE_STD_UNKNOWN();

    CUartStream(_In_opt_ PUNKNOWN OuterUnknown, _In_ CMiniportUart *Miniport, _In_ BOOLEAN Capture, _In_ PAllocatorMXF Allocator, _In_ PMASTERCLOCK Clock);
    ~CUartStream();

    BOOLEAN IsCapture() const
    {
        return m_Capture;
    }

    VOID Deliver(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length);

    IMP_IMXF;
};

class CMiniportUart : public IMiniportDMus, public CUnknown
{
private:
    PUCHAR m_Port;
    CReference<IPortDMus> m_PortDriver;
    CReference<IInterruptSync> m_Interrupt;
    CReference<IServiceGroup> m_Group;
    BOOLEAN m_OwnInterrupt;
    BOOLEAN m_Registered;

    /* The interrupt routine writes the ring and the service routine reads it */
    volatile ULONG m_Head;
    volatile ULONG m_Tail;
    UCHAR m_Ring[UART_RING_SIZE];

    /* Protects the streams, which do not hold a reference here */
    KSPIN_LOCK m_Lock;
    CUartStream *m_Streams[2];

    static NTSTATUS NTAPI Interrupt(_In_ IInterruptSync *InterruptSync, _In_ PVOID DynamicContext);

    BOOLEAN WaitFor(_In_ UCHAR Bit) const;
    NTSTATUS Command(_In_ UCHAR Value) const;

public:
    DECLARE_STD_UNKNOWN();

    CMiniportUart(_In_opt_ PUNKNOWN OuterUnknown);
    ~CMiniportUart();

    BOOLEAN WriteByte(_In_ UCHAR Value) const;
    VOID ForgetStream(_In_ CUartStream *Stream);

    IMP_IMiniportDMus;
};

CUartStream::CUartStream(
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ CMiniportUart *Miniport,
    _In_ BOOLEAN Capture,
    _In_ PAllocatorMXF Allocator,
    _In_ PMASTERCLOCK Clock)
    : CUnknown(OuterUnknown), m_Capture(Capture), m_Running(FALSE), m_First(NULL), m_Last(&m_First), m_Written(0)
{
    m_Miniport.Set(Miniport);
    m_Allocator.Set(Allocator);
    m_Clock.Set(Clock);
    KeInitializeSpinLock(&m_Lock);
    KeInitializeTimer(&m_Timer);
    KeInitializeDpc(&m_TimerDpc, TimerDue, this);
}

CUartStream::~CUartStream()
{
    PAGED_CODE();
    m_Miniport->ForgetStream(this);
    KeCancelTimer(&m_Timer);
    KeFlushQueuedDpcs();
    if (m_First != NULL)
        m_Allocator->PutMessage(m_First);
}

STDMETHODIMP_(NTSTATUS)
CUartStream::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    static const GUID EventFilter = { STATIC_IID_IMXF };

    return PcpQueryInterface<IMXF>(this, EventFilter, InterfaceId, Interface);
}

STDMETHODIMP_(NTSTATUS)
CUartStream::ConnectOutput(
    _In_ PMXF sinkMXF)
{
    PAGED_CODE();
    m_Output.Set(sinkMXF);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CUartStream::DisconnectOutput(
    _In_ PMXF sinkMXF)
{
    PAGED_CODE();
    if (m_Output.Get() != sinkMXF)
        return STATUS_INVALID_PARAMETER;

    /* The service routine may still be using it */
    m_Miniport->ForgetStream(this);
    m_Output.Clear();
    return STATUS_SUCCESS;
}

/* Events that are left when the stream stops are not played */
STDMETHODIMP_(NTSTATUS)
CUartStream::SetState(
    _In_ KSSTATE State)
{
    PDMUS_KERNEL_EVENT Old = NULL;

    PAGED_CODE();
    {
        CLockGuard Guard(&m_Lock);

        m_Running = State == KSSTATE_RUN;
        if (State == KSSTATE_STOP)
        {
            Old = m_First;
            m_First = NULL;
            m_Last = &m_First;
            m_Written = 0;
        }
        if (m_Running)
            Write();
    }
    if (Old != NULL)
        m_Allocator->PutMessage(Old);
    return STATUS_SUCCESS;
}

/* Called with the lock. The cable is slow, so the rest waits for a timer when the device is full. */
VOID
CUartStream::Write()
{
    PDMUS_KERNEL_EVENT Event;
    LARGE_INTEGER DueTime;

    while (m_Running && m_First != NULL)
    {
        Event = m_First;
        while (!PACKAGE_EVT(Event) && m_Written < Event->cbEvent)
        {
            if (!m_Miniport->WriteByte((SHORT_EVT(Event) ? Event->uData.abData : Event->uData.pbData)[m_Written]))
            {
                DueTime.QuadPart = UART_RETRY;
                KeSetTimer(&m_Timer, DueTime, &m_TimerDpc);
                return;
            }
            m_Written++;
        }
        m_First = Event->pNextEvt;
        if (m_First == NULL)
            m_Last = &m_First;
        m_Written = 0;

        /* The events of a package come next */
        if (PACKAGE_EVT(Event) && Event->uData.pPackageEvt != NULL)
        {
            PDMUS_KERNEL_EVENT Inner = Event->uData.pPackageEvt;

            while (Inner->pNextEvt != NULL)
                Inner = Inner->pNextEvt;
            Inner->pNextEvt = m_First;
            if (m_First == NULL)
                m_Last = &Inner->pNextEvt;
            m_First = Event->uData.pPackageEvt;
            Event->uData.pPackageEvt = NULL;
        }
        Event->pNextEvt = NULL;
        m_Allocator->PutMessage(Event);
    }
}

VOID
NTAPI
CUartStream::TimerDue(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    CUartStream *Stream = static_cast<CUartStream *>(DeferredContext);
    CLockGuard Guard(&Stream->m_Lock);

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    Stream->Write();
}

STDMETHODIMP_(NTSTATUS)
CUartStream::PutMessage(
    _In_ PDMUS_KERNEL_EVENT pDMKEvt)
{
    CLockGuard Guard(&m_Lock);

    if (pDMKEvt == NULL)
        return STATUS_SUCCESS;
    if (m_Capture)
        return STATUS_INVALID_DEVICE_REQUEST;
    *m_Last = pDMKEvt;
    while (pDMKEvt->pNextEvt != NULL)
        pDMKEvt = pDMKEvt->pNextEvt;
    m_Last = &pDMKEvt->pNextEvt;
    Write();
    return STATUS_SUCCESS;
}

/* The port driver splits the bytes into messages */
VOID
CUartStream::Deliver(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    PDMUS_KERNEL_EVENT Event;
    REFERENCE_TIME Time = 0;
    ULONG Part;

    if (!m_Running || !m_Output)
        return;
    m_Clock->GetTime(&Time);
    for (; Length != 0; Length -= Part, Data += Part)
    {
        Part = min(Length, sizeof(Event->uData.abData));
        if (!NT_SUCCESS(m_Allocator->GetMessage(&Event)))
            return;
        Event->cbEvent = static_cast<USHORT>(Part);
        Event->usChannelGroup = 1;
        Event->usFlags = DMUS_KEF_EVENT_INCOMPLETE;
        Event->ullPresTime100ns = Time;
        Event->ullBytePosition = kBytePositionNone;
        RtlCopyMemory(Event->uData.abData, Data, Part);
        m_Output->PutMessage(Event);
    }
}

CMiniportUart::CMiniportUart(
    _In_opt_ PUNKNOWN OuterUnknown)
    : CUnknown(OuterUnknown), m_Port(NULL), m_OwnInterrupt(FALSE), m_Registered(FALSE), m_Head(0), m_Tail(0)
{
    KeInitializeSpinLock(&m_Lock);
    m_Streams[0] = m_Streams[1] = NULL;
}

CMiniportUart::~CMiniportUart()
{
    PAGED_CODE();
    ASSERT(m_Streams[0] == NULL);
    ASSERT(m_Streams[1] == NULL);
    if (m_OwnInterrupt)
        m_Interrupt->Disconnect();
    if (m_Port != NULL)
        Command(UART_RESET);
}

STDMETHODIMP_(NTSTATUS)
CMiniportUart::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    static const GUID EventMiniport = { 0xc096df9d, 0xfb09, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };

    if (IsEqualGUIDAligned(InterfaceId, IID_IMiniport))
    {
        *Interface = static_cast<IMiniport *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    return PcpQueryInterface<IMiniportDMus>(this, EventMiniport, InterfaceId, Interface);
}

BOOLEAN
CMiniportUart::WaitFor(
    _In_ UCHAR Bit) const
{
    ULONG i;

    for (i = 0; i < UART_POLLS; i++)
    {
        if ((READ_PORT_UCHAR(m_Port + UART_STATUS) & Bit) == 0)
            return TRUE;
        KeStallExecutionProcessor(UART_POLL_TIME);
    }
    return FALSE;
}

/* A device that is in its UART mode already does not answer a reset */
NTSTATUS
CMiniportUart::Command(
    _In_ UCHAR Value) const
{
    if (!WaitFor(UART_NOT_WRITABLE))
        return STATUS_IO_DEVICE_ERROR;
    WRITE_PORT_UCHAR(m_Port + UART_STATUS, Value);
    while (WaitFor(UART_NOT_READABLE))
    {
        if (READ_PORT_UCHAR(m_Port + UART_DATA) == UART_ACKNOWLEDGE)
            return STATUS_SUCCESS;
    }
    return Value == UART_RESET ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
}

BOOLEAN
CMiniportUart::WriteByte(
    _In_ UCHAR Value) const
{
    if ((READ_PORT_UCHAR(m_Port + UART_STATUS) & UART_NOT_WRITABLE) != 0)
        return FALSE;
    WRITE_PORT_UCHAR(m_Port + UART_DATA, Value);
    return TRUE;
}

NTSTATUS
NTAPI
CMiniportUart::Interrupt(
    _In_ IInterruptSync *InterruptSync,
    _In_ PVOID DynamicContext)
{
    CMiniportUart *Miniport = static_cast<CMiniportUart *>(DynamicContext);
    ULONG Head = Miniport->m_Head, Reads;
    BOOLEAN Any = FALSE;
    UCHAR Byte;

    UNREFERENCED_PARAMETER(InterruptSync);

    /* A byte that has no room is read nevertheless, or the device would not stop */
    for (Reads = 0; Reads < UART_RING_SIZE && (READ_PORT_UCHAR(Miniport->m_Port + UART_STATUS) & UART_NOT_READABLE) == 0; Reads++)
    {
        Byte = READ_PORT_UCHAR(Miniport->m_Port + UART_DATA);
        Any = TRUE;
        if (Head - ReadULongAcquire(&Miniport->m_Tail) == UART_RING_SIZE)
            continue;
        Miniport->m_Ring[Head % UART_RING_SIZE] = Byte;
        Head++;
    }
    if (!Any)
        return STATUS_UNSUCCESSFUL;
    WriteULongRelease(&Miniport->m_Head, Head);
    if (Miniport->m_PortDriver)
        Miniport->m_PortDriver->Notify(Miniport->m_Group.Get());
    return STATUS_SUCCESS;
}

STDMETHODIMP_(void)
CMiniportUart::Service()
{
    ULONG Head, Tail, Part;
    CUartStream *Stream;
    CLockGuard Guard(&m_Lock);

    Stream = m_Streams[TRUE];
    Head = ReadULongAcquire(&m_Head);
    for (Tail = m_Tail; Tail != Head; Tail += Part)
    {
        Part = min(Head - Tail, UART_RING_SIZE - Tail % UART_RING_SIZE);
        if (Stream != NULL)
            Stream->Deliver(&m_Ring[Tail % UART_RING_SIZE], Part);
    }
    WriteULongRelease(&m_Tail, Tail);
}

STDMETHODIMP_(NTSTATUS)
CMiniportUart::Init(
    _In_opt_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList,
    _In_ PPORTDMUS Port,
    _Out_ PSERVICEGROUP *ServiceGroup)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource;
    NTSTATUS Status;

    PAGED_CODE();
    *ServiceGroup = NULL;
    Resource = ResourceList->FindTranslatedPort(0);
    if (Resource == NULL || Resource->u.Port.Length < UART_STATUS + 1)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    Status = PcNewServiceGroup(m_Group.Out(), NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    m_Port = static_cast<PUCHAR>(UlongToPtr(Resource->u.Port.Start.LowPart));
    Status = Command(UART_RESET);
    if (NT_SUCCESS(Status))
        Status = Command(UART_ENTER);
    if (!NT_SUCCESS(Status))
    {
        m_Port = NULL;
        return Status;
    }

    /* The adapter driver can have an interrupt that the device shares with the rest of the adapter */
    if (UnknownAdapter == NULL || !NT_SUCCESS(m_Interrupt.Query(UnknownAdapter, IID_IInterruptSync)))
    {
        (VOID)m_Interrupt.Detach();
        m_OwnInterrupt = ResourceList->NumberOfInterrupts() != 0;
        if (m_OwnInterrupt)
            Status = PcNewInterruptSync(m_Interrupt.Out(), NULL, ResourceList, 0, InterruptSyncModeNormal);
        if (!NT_SUCCESS(Status))
        {
            m_OwnInterrupt = FALSE;
            (VOID)m_Interrupt.Detach();
            return Status;
        }
    }
    m_PortDriver.Set(Port);
    if (m_Interrupt)
    {
        Status = m_Interrupt->RegisterServiceRoutine(Interrupt, this, FALSE);
        if (NT_SUCCESS(Status) && m_OwnInterrupt)
            Status = m_Interrupt->Connect();
        if (!NT_SUCCESS(Status))
        {
            m_OwnInterrupt = FALSE;
            return Status;
        }
        m_Registered = TRUE;
    }
    m_Group->AddRef();
    *ServiceGroup = m_Group.Get();
    return STATUS_SUCCESS;
}

VOID
CMiniportUart::ForgetStream(
    _In_ CUartStream *Stream)
{
    CLockGuard Guard(&m_Lock);

    if (m_Streams[Stream->IsCapture()] == Stream)
        m_Streams[Stream->IsCapture()] = NULL;
}

STDMETHODIMP_(NTSTATUS)
CMiniportUart::NewStream(
    _Out_ PMXF *MXF,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ POOL_TYPE PoolType,
    _In_ ULONG PinID,
    _In_ DMUS_STREAM_TYPE StreamType,
    _In_ PKSDATAFORMAT DataFormat,
    _Out_ PSERVICEGROUP *ServiceGroup,
    _In_ PAllocatorMXF AllocatorMXF,
    _In_ PMASTERCLOCK MasterClock,
    _Out_ PULONGLONG SchedulePreFetch)
{
    BOOLEAN Capture = StreamType == DMUS_STREAM_MIDI_CAPTURE;
    CUartStream *Stream;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(PinID);
    UNREFERENCED_PARAMETER(DataFormat);
    *ServiceGroup = NULL;
    *SchedulePreFetch = 0;
    if (StreamType != DMUS_STREAM_MIDI_RENDER && (!Capture || !m_Registered))
        return STATUS_INVALID_DEVICE_REQUEST;
    Stream = new(PoolType, PCP_TAG) CUartStream(OuterUnknown, this, Capture, AllocatorMXF, MasterClock);
    if (Stream != NULL)
    {
        CLockGuard Guard(&m_Lock);

        if (m_Streams[Capture] == NULL)
            m_Streams[Capture] = Stream;
        else
            Capture = 2;
    }
    Status = PcpReturnNew<CUartStream, IMXF>(Stream, Capture == 2 ? STATUS_DEVICE_BUSY : STATUS_SUCCESS, MXF);
    return Status;
}

static KSDATARANGE_MUSIC UartMidiRange =
{
    {
        {
            sizeof(KSDATARANGE_MUSIC), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_MIDI) },
            { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
        }
    },
    { STATICGUIDOF(KSMUSIC_TECHNOLOGY_PORT) }, 0, 0, 0xFFFF
};

static KSDATARANGE_MUSIC UartEventRange =
{
    {
        {
            sizeof(KSDATARANGE_MUSIC), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_DIRECTMUSIC) },
            { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
        }
    },
    { STATICGUIDOF(KSMUSIC_TECHNOLOGY_PORT) }, 0, 0, 0xFFFF
};

static KSDATARANGE UartCableRange =
{
    {
        sizeof(KSDATARANGE), 0, 0, 0, { STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC) }, { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_MIDI_BUS) },
        { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE) }
    }
};

static PKSDATARANGE UartStreamRanges[] = { &UartMidiRange.DataRange, &UartEventRange.DataRange };
static PKSDATARANGE UartCableRanges[] = { &UartCableRange };
static const GUID UartAudio = { STATICGUIDOF(KSCATEGORY_AUDIO) };
static const GUID UartSynthesizer = { STATICGUIDOF(KSNODETYPE_SYNTHESIZER) };
static const GUID UartOutName = { STATIC_KSAUDFNAME_DMUSIC_MPU_OUT };
static const GUID UartInName = { STATIC_KSAUDFNAME_DMUSIC_MPU_IN };

#define UART_PIN(Maximum, Ranges, Flow, Communication, Name) \
    { Maximum, Maximum, 0, NULL, { 0, NULL, 0, NULL, RTL_NUMBER_OF(Ranges), Ranges, Flow, Communication, &UartAudio, Name, { 0 } } }

/* The pins of the capture come last, so that a device without an interrupt can leave them out */
static PCPIN_DESCRIPTOR UartPins[] =
{
    UART_PIN(1, UartStreamRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, &UartOutName),
    UART_PIN(0, UartCableRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE, NULL),
    UART_PIN(0, UartCableRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE, NULL),
    UART_PIN(1, UartStreamRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK, &UartInName)
};

static PCNODE_DESCRIPTOR UartNodes[] =
{
    { 0, NULL, &UartSynthesizer, NULL }
};

static PCCONNECTION_DESCRIPTOR UartConnections[] =
{
    { PCFILTER_NODE, 0, 0, 1 },
    { 0, 0, PCFILTER_NODE, 1 },
    { PCFILTER_NODE, 2, PCFILTER_NODE, 3 }
};

static const GUID UartCategories[] = { { STATICGUIDOF(KSCATEGORY_AUDIO) }, { STATICGUIDOF(KSCATEGORY_RENDER) }, { STATICGUIDOF(KSCATEGORY_CAPTURE) } };

static PCFILTER_DESCRIPTOR UartRenderFilter =
{
    0, NULL, sizeof(PCPIN_DESCRIPTOR), 2, UartPins, sizeof(PCNODE_DESCRIPTOR), RTL_NUMBER_OF(UartNodes), UartNodes, 2, UartConnections, 2, UartCategories
};

static PCFILTER_DESCRIPTOR UartFilter =
{
    0, NULL, sizeof(PCPIN_DESCRIPTOR), 4, UartPins, sizeof(PCNODE_DESCRIPTOR), RTL_NUMBER_OF(UartNodes), UartNodes, 3, UartConnections, 3, UartCategories
};

STDMETHODIMP_(NTSTATUS)
CMiniportUart::GetDescription(
    _Out_ PPCFILTER_DESCRIPTOR *Description)
{
    PAGED_CODE();
    *Description = m_Registered ? &UartFilter : &UartRenderFilter;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMiniportUart::DataRangeIntersection(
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
    UNREFERENCED_PARAMETER(ResultantFormatLength);
    return STATUS_NOT_IMPLEMENTED;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewMiniport(
    _Out_ PMINIPORT *OutMiniport,
    _In_ REFCLSID ClassId)
{
    static const GUID EventUart = { 0xd3f0ce1c, 0xfffc, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };
    static const GUID EventUartCapture = { 0xd3f0ce1d, 0xfffc, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };
    BOOLEAN Uart;

    PAGED_CODE();
    *OutMiniport = NULL;
    Uart = IsEqualGUIDAligned(ClassId, CLSID_MiniportDriverUart) || IsEqualGUIDAligned(ClassId, EventUart) || IsEqualGUIDAligned(ClassId, EventUartCapture);

    /* TODO: CLSID_MiniportDriverFmSynth and CLSID_MiniportDriverFmSynthWithVol */
    if (!Uart)
        return STATUS_NOT_SUPPORTED;
    return PcpReturnNew<CMiniportUart, IMiniport>(new(NonPagedPoolNx, PCP_TAG) CMiniportUart(NULL), STATUS_SUCCESS, OutMiniport);
}
