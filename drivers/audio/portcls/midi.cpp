/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Port driver of MIDI and DirectMusic devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"
#include <dmusbuff.h>

#define MIDI_BUFFER_SIZE    PAGE_SIZE
#define MIDI_EVENTS_MAX     256
#define MIDI_CAPTURE_MAX    0x4000
#define MIDI_RETRY          (-10000LL)

/* Events of one stream; what is put into the allocator is free again */
class CMidiAllocator : public IAllocatorMXF, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CMidiAllocator);
    IMP_IAllocatorMXF;
};

STDMETHODIMP_(NTSTATUS)
CMidiAllocator::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    static const GUID EventFilter = { STATIC_IID_IMXF };
    static const GUID Allocator = { STATIC_IID_IAllocatorMXF };

    if (IsEqualGUIDAligned(InterfaceId, EventFilter))
    {
        *Interface = static_cast<IMXF *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    return PcpQueryInterface<IAllocatorMXF>(this, Allocator, InterfaceId, Interface);
}

STDMETHODIMP_(NTSTATUS)
CMidiAllocator::SetState(
    _In_ KSSTATE State)
{
    UNREFERENCED_PARAMETER(State);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMidiAllocator::ConnectOutput(
    _In_ PMXF sinkMXF)
{
    UNREFERENCED_PARAMETER(sinkMXF);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMidiAllocator::DisconnectOutput(
    _In_ PMXF sinkMXF)
{
    UNREFERENCED_PARAMETER(sinkMXF);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMidiAllocator::GetMessage(
    _Out_ PDMUS_KERNEL_EVENT *ppDMKEvt)
{
    PDMUS_KERNEL_EVENT Event;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    Event = static_cast<PDMUS_KERNEL_EVENT>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Event), PCP_TAG));
    *ppDMKEvt = Event;
    if (Event == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Event, sizeof(*Event));
    Event->cbStruct = sizeof(*Event);
    return STATUS_SUCCESS;
}

/* Takes a list of events, in which one event can hold others */
STDMETHODIMP_(NTSTATUS)
CMidiAllocator::PutMessage(
    _In_ PDMUS_KERNEL_EVENT pDMKEvt)
{
    PDMUS_KERNEL_EVENT Event, Next, Last;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    for (Event = pDMKEvt; Event != NULL; Event = Next)
    {
        Next = Event->pNextEvt;
        if (PACKAGE_EVT(Event) && Event->uData.pPackageEvt != NULL)
        {
            for (Last = Event->uData.pPackageEvt; Last->pNextEvt != NULL; Last = Last->pNextEvt)
                ;
            Last->pNextEvt = Next;
            Next = Event->uData.pPackageEvt;
        }
        else if (!PACKAGE_EVT(Event) && !SHORT_EVT(Event) && Event->uData.pbData != NULL)
        {
            ExFreePoolWithTag(Event->uData.pbData, PCP_TAG);
        }
        ExFreePoolWithTag(Event, PCP_TAG);
    }
    return STATUS_SUCCESS;
}

STDMETHODIMP_(USHORT)
CMidiAllocator::GetBufferSize()
{
    return MIDI_BUFFER_SIZE;
}

STDMETHODIMP_(NTSTATUS)
CMidiAllocator::GetBuffer(
    _Outptr_result_bytebuffer_(_Inexpressible_(GetBufferSize bytes)) PBYTE *ppBuffer)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    *ppBuffer = static_cast<PBYTE>(ExAllocatePoolWithTag(NonPagedPoolNx, MIDI_BUFFER_SIZE, PCP_TAG));
    return *ppBuffer != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

STDMETHODIMP_(NTSTATUS)
CMidiAllocator::PutBuffer(
    _In_ PBYTE pBuffer)
{
    ExFreePoolWithTag(pBuffer, PCP_TAG);
    return STATUS_SUCCESS;
}

class CMidiClock : public IMasterClock, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CMidiClock);

    IMP_IMasterClock
    {
        *pTime = static_cast<REFERENCE_TIME>(PcGetTimeInterval(0));
        return STATUS_SUCCESS;
    }
};

/* The official header does not publish an identifier for the interface of the clock */
STDMETHODIMP_(NTSTATUS)
CMidiClock::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    return CUnknown::NonDelegatingQueryInterface(InterfaceId, Interface);
}

class CPinMidi;

/* Where the miniport driver puts what its device has received; it can outlive the pin */
class CMidiCaptureSink : public IMXF, public CUnknown
{
private:
    CPinMidi *m_Pin;

public:
    DECLARE_STD_UNKNOWN();

    CMidiCaptureSink(_In_ CPinMidi *Pin) : CUnknown(NULL), m_Pin(Pin)
    {
    }

    ~CMidiCaptureSink()
    {
    }

    IMP_IMXF;
};

typedef struct _MIDI_CAPTURED
{
    LIST_ENTRY ListEntry;
    LONGLONG Time;
    ULONG Group;
    ULONG Length;
    ULONG Sent;
    UCHAR Data[ANYSIZE_ARRAY];
} MIDI_CAPTURED, *PMIDI_CAPTURED;

/* Splits the bytes of a cable into messages */
typedef struct _MIDI_PARSER
{
    UCHAR Status;
    UCHAR Needed;
    USHORT Count;
    LONGLONG Time;
    UCHAR Message[256];
} MIDI_PARSER, *PMIDI_PARSER;

class CPinMidi : public CPin
{
private:
    CReference<IMiniportMidiStream> m_MidiStream;
    CReference<IMXF> m_EventStream;
    CReference<CMidiAllocator> m_Allocator;
    CReference<CMidiClock> m_Clock;
    CReference<CMidiCaptureSink> m_Sink;
    CReference<IMiniportDMus> m_EventMiniport;
    CServiceMember<CPinMidi> m_Member;
    CPacketQueue m_Queue;
    BOOLEAN m_DirectMusic;
    ULONGLONG m_PreFetch;

    /* Protects everything below */
    KSPIN_LOCK m_DataLock;
    BOOLEAN m_Running;
    PDMUS_KERNEL_EVENT m_Events;    /* By time; only the first can be written in part */
    ULONG m_EventsCount;
    ULONG m_Written;
    LONGLONG m_LastTime;
    LIST_ENTRY m_Captured;
    ULONG m_CapturedBytes;
    MIDI_PARSER m_Parser;

    KTIMER m_Timer;
    KDPC m_TimerDpc;

    static KDEFERRED_ROUTINE TimerDue;

    NTSTATUS AddEvent(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length, _In_ ULONG Group, _In_ LONGLONG Time);
    VOID UnpackMidi(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length);
    VOID UnpackEvents(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length, _In_ LONGLONG Base);
    VOID Unpack();
    BOOLEAN WriteFirst();
    VOID Sequence();
    VOID Keep(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length, _In_ ULONG Group, _In_ LONGLONG Time);
    VOID Parse(_In_reads_bytes_(Length) const UCHAR *Data, _In_ ULONG Length, _In_ ULONG Group, _In_ LONGLONG Time);
    VOID Pack();
    VOID Discard();

protected:
    NTSTATUS SetStreamState(_In_ KSSTATE State);

    NTSTATUS SetStreamFormat(_In_ PKSDATAFORMAT Format)
    {
        return m_MidiStream ? m_MidiStream->SetFormat(Format) : STATUS_INVALID_DEVICE_REQUEST;
    }

public:
    CPinMidi(_In_ ULONG PinId, _In_ BOOLEAN Capture)
        : CPin(PinId, Capture), m_DirectMusic(FALSE), m_PreFetch(0), m_Running(FALSE), m_Events(NULL), m_EventsCount(0), m_Written(0), m_LastTime(0), m_CapturedBytes(0)
    {
        KeInitializeSpinLock(&m_DataLock);
        InitializeListHead(&m_Captured);
        KeInitializeTimer(&m_Timer);
        KeInitializeDpc(&m_TimerDpc, TimerDue, this);
    }

    ~CPinMidi();

    NTSTATUS Initialize(_In_opt_ PMINIPORTMIDI MidiMiniport, _In_opt_ PMINIPORTDMUS EventMiniport, _In_ PKSDATAFORMAT Format);
    VOID Service();
    VOID Receive(_In_ PDMUS_KERNEL_EVENT Events);

    PUNKNOWN MinorTarget() const
    {
        return m_MidiStream ? static_cast<PUNKNOWN>(m_MidiStream.Get()) : static_cast<PUNKNOWN>(m_EventStream.Get());
    }

    NTSTATUS Stream(_In_ PIRP Irp);

    VOID Flush()
    {
        m_Queue.Flush();
    }
};

STDMETHODIMP_(NTSTATUS)
CMidiCaptureSink::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    static const GUID EventFilter = { STATIC_IID_IMXF };

    return PcpQueryInterface<IMXF>(this, EventFilter, InterfaceId, Interface);
}

STDMETHODIMP_(NTSTATUS)
CMidiCaptureSink::SetState(
    _In_ KSSTATE State)
{
    UNREFERENCED_PARAMETER(State);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMidiCaptureSink::PutMessage(
    _In_ PDMUS_KERNEL_EVENT pDMKEvt)
{
    m_Pin->Receive(pDMKEvt);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMidiCaptureSink::ConnectOutput(
    _In_ PMXF sinkMXF)
{
    UNREFERENCED_PARAMETER(sinkMXF);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMidiCaptureSink::DisconnectOutput(
    _In_ PMXF sinkMXF)
{
    UNREFERENCED_PARAMETER(sinkMXF);
    return STATUS_SUCCESS;
}

NTSTATUS
CPinMidi::Initialize(
    _In_opt_ PMINIPORTMIDI MidiMiniport,
    _In_opt_ PMINIPORTDMUS EventMiniport,
    _In_ PKSDATAFORMAT Format)
{
    static const GUID DirectMusic = { STATICGUIDOF(KSDATAFORMAT_SUBTYPE_DIRECTMUSIC) };
    PSERVICEGROUP Group = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT((MidiMiniport == NULL) != (EventMiniport == NULL));
    m_DirectMusic = IsEqualGUIDAligned(Format->SubFormat, DirectMusic);
    m_Allocator.Set(new(NonPagedPoolNx, PCP_TAG) CMidiAllocator(NULL));
    m_Clock.Set(new(NonPagedPoolNx, PCP_TAG) CMidiClock(NULL));
    m_Sink.Set(new(NonPagedPoolNx, PCP_TAG) CMidiCaptureSink(this));
    if (!m_Allocator || !m_Clock || !m_Sink)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (MidiMiniport != NULL)
    {
        Status = MidiMiniport->NewStream(m_MidiStream.Out(), NULL, NonPagedPoolNx, m_PinId, m_Capture, Format, &Group);
        if (!NT_SUCCESS(Status))
            (VOID)m_MidiStream.Detach();
        return NT_SUCCESS(Status) ? m_Member.Join(Group, this) : Status;
    }
    m_EventMiniport.Set(EventMiniport);
    Status = EventMiniport->NewStream(m_EventStream.Out(), NULL, NonPagedPoolNx, m_PinId, m_Capture ? DMUS_STREAM_MIDI_CAPTURE : DMUS_STREAM_MIDI_RENDER, Format,
                                      &Group, m_Allocator.Get(), m_Clock.Get(), &m_PreFetch);
    if (!NT_SUCCESS(Status))
    {
        (VOID)m_EventStream.Detach();
        return Status;
    }
    Status = m_Member.Join(Group, this);
    if (NT_SUCCESS(Status))
        Status = m_EventStream->ConnectOutput(m_Capture ? static_cast<PMXF>(m_Sink.Get()) : static_cast<PMXF>(m_Allocator.Get()));
    return Status;
}

CPinMidi::~CPinMidi()
{
    PAGED_CODE();
    m_Member.Leave();
    KeCancelTimer(&m_Timer);
    KeFlushQueuedDpcs();
    if (m_EventStream)
        m_EventStream->DisconnectOutput(m_Capture ? static_cast<PMXF>(m_Sink.Get()) : static_cast<PMXF>(m_Allocator.Get()));
    Discard();
    m_Queue.Flush();
}

VOID
CPinMidi::Discard()
{
    PDMUS_KERNEL_EVENT Events;
    PMIDI_CAPTURED Captured;
    LIST_ENTRY Old;

    InitializeListHead(&Old);
    {
        CLockGuard Guard(&m_DataLock);

        Events = m_Events;
        m_Events = NULL;
        m_EventsCount = m_Written = 0;
        while (!IsListEmpty(&m_Captured))
            InsertTailList(&Old, RemoveHeadList(&m_Captured));
        m_CapturedBytes = 0;
        m_LastTime = 0;
        RtlZeroMemory(&m_Parser, sizeof(m_Parser));
    }
    if (Events != NULL)
        m_Allocator->PutMessage(Events);
    while (!IsListEmpty(&Old))
    {
        Captured = CONTAINING_RECORD(RemoveHeadList(&Old), MIDI_CAPTURED, ListEntry);
        ExFreePoolWithTag(Captured, PCP_TAG);
    }
}

/* Called with the lock. Events of the same time keep their order; more data than fits into a buffer becomes several events. */
NTSTATUS
CPinMidi::AddEvent(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _In_ ULONG Group,
    _In_ LONGLONG Time)
{
    PDMUS_KERNEL_EVENT Event, *Link;
    ULONG Part;
    NTSTATUS Status;

    while (Length != 0)
    {
        Part = min(Length, MIDI_BUFFER_SIZE);
        Status = m_Allocator->GetMessage(&Event);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Part > sizeof(PBYTE))
        {
            Status = m_Allocator->GetBuffer(&Event->uData.pbData);
            if (!NT_SUCCESS(Status))
            {
                m_Allocator->PutMessage(Event);
                return Status;
            }
        }
        Event->cbEvent = static_cast<USHORT>(Part);
        Event->usChannelGroup = static_cast<USHORT>(Group);
        Event->usFlags = Part == Length ? DMUS_KEF_EVENT_COMPLETE : DMUS_KEF_EVENT_INCOMPLETE;
        Event->ullPresTime100ns = Time;
        Event->ullBytePosition = kBytePositionNone;
        RtlCopyMemory(Part > sizeof(PBYTE) ? Event->uData.pbData : Event->uData.abData, Data, Part);
        for (Link = &m_Events; *Link != NULL && (*Link)->ullPresTime100ns <= Time; Link = &(*Link)->pNextEvt)
            ;

        /* Nothing goes before an event that has been written in part */
        if (Link == &m_Events && m_Written != 0)
            Link = &m_Events->pNextEvt;
        Event->pNextEvt = *Link;
        *Link = Event;
        m_EventsCount++;
        Data += Part;
        Length -= Part;
    }
    return STATUS_SUCCESS;
}

/* Every packet tells the milliseconds since the one before, and its data is filled up to four bytes */
VOID
CPinMidi::UnpackMidi(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    LONGLONG Now = static_cast<LONGLONG>(PcGetTimeInterval(0));
    KSMUSICFORMAT Format;

    while (Length >= sizeof(Format))
    {
        RtlCopyMemory(&Format, Data, sizeof(Format));
        Data += sizeof(Format);
        Length -= sizeof(Format);
        if (Format.ByteCount > Length)
            return;
        if (m_LastTime == 0)
            m_LastTime = Now;
        m_LastTime = max(m_LastTime + static_cast<LONGLONG>(Format.TimeDeltaMs) * 10000, Now);
        if (!NT_SUCCESS(AddEvent(Data, Format.ByteCount, 1, m_LastTime)))
            return;
        Format.ByteCount = min(ALIGN_UP_BY(Format.ByteCount, sizeof(ULONG)), Length);
        Data += Format.ByteCount;
        Length -= Format.ByteCount;
    }
}

VOID
CPinMidi::UnpackEvents(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _In_ LONGLONG Base)
{
    DMUS_EVENTHEADER Header;
    ULONG Size;

    while (Length >= sizeof(Header))
    {
        RtlCopyMemory(&Header, Data, sizeof(Header));
        if (Header.cbEvent > Length - sizeof(Header))
            return;
        if (!NT_SUCCESS(AddEvent(Data + sizeof(Header), Header.cbEvent, Header.dwChannelGroup, Base + Header.rtDelta)))
            return;
        Size = min(DMUS_EVENT_SIZE(Header.cbEvent), Length);
        Data += Size;
        Length -= Size;
    }
}

/* Called with the lock. A client that sends faster than the device plays waits for its requests */
VOID
CPinMidi::Unpack()
{
    PUCHAR Data;
    ULONG Length;
    PIRP Irp;

    while (m_EventsCount < MIDI_EVENTS_MAX && m_Queue.Peek(&Irp, &Data, &Length))
    {
        if (m_DirectMusic)
            UnpackEvents(Data, Length, CPacketQueue::GetTime(Irp));
        else
            UnpackMidi(Data, Length);
        m_Queue.Advance(Irp, Length, TRUE);
    }
}

/* Called with the lock; returns whether the device has taken the first event completely */
BOOLEAN
CPinMidi::WriteFirst()
{
    PDMUS_KERNEL_EVENT Event = m_Events;
    ULONG Written = 0;
    NTSTATUS Status;

    ASSERT(Event != NULL);
    if (m_MidiStream)
    {
        ASSERT(m_Written < Event->cbEvent);
        Status = m_MidiStream->Write((SHORT_EVT(Event) ? Event->uData.abData : Event->uData.pbData) + m_Written, Event->cbEvent - m_Written, &Written);
        ASSERT(Written <= Event->cbEvent - m_Written);
        m_Written += Written;
        if (NT_SUCCESS(Status) && m_Written < Event->cbEvent)
            return FALSE;
    }
    m_Events = Event->pNextEvt;
    m_EventsCount--;
    m_Written = 0;
    Event->pNextEvt = NULL;
    if (m_EventStream)
        m_EventStream->PutMessage(Event);
    else
        m_Allocator->PutMessage(Event);
    return TRUE;
}

/* Called with the lock */
VOID
CPinMidi::Sequence()
{
    LARGE_INTEGER DueTime;
    LONGLONG Now, Ahead;

    if (!m_Running)
        return;
    Unpack();
    DueTime.QuadPart = 0;
    while (m_Events != NULL && DueTime.QuadPart == 0)
    {
        Now = static_cast<LONGLONG>(PcGetTimeInterval(0));
        Ahead = m_Events->ullPresTime100ns - Now - static_cast<LONGLONG>(m_PreFetch & ~DONT_HOLD_FOR_SEQUENCING);
        if ((m_PreFetch & DONT_HOLD_FOR_SEQUENCING) == 0 && Ahead > 0)
            DueTime.QuadPart = -Ahead;
        else if (!WriteFirst())
            DueTime.QuadPart = MIDI_RETRY;
        else
            Unpack();
    }
    if (DueTime.QuadPart != 0)
        KeSetTimer(&m_Timer, DueTime, &m_TimerDpc);
}

VOID
NTAPI
CPinMidi::TimerDue(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    CPinMidi *Pin = static_cast<CPinMidi *>(DeferredContext);
    CLockGuard Guard(&Pin->m_DataLock);

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    Pin->Sequence();
}

/* Called with the lock. What nobody reads is lost once there is too much of it. */
VOID
CPinMidi::Keep(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _In_ ULONG Group,
    _In_ LONGLONG Time)
{
    PMIDI_CAPTURED Captured;

    if (Length == 0 || m_CapturedBytes + Length > MIDI_CAPTURE_MAX)
        return;
    Captured = static_cast<PMIDI_CAPTURED>(ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(MIDI_CAPTURED, Data) + Length, PCP_TAG));
    if (Captured == NULL)
        return;
    Captured->Time = Time;
    Captured->Group = Group;
    Captured->Length = Length;
    Captured->Sent = 0;
    RtlCopyMemory(Captured->Data, Data, Length);
    InsertTailList(&m_Captured, &Captured->ListEntry);
    m_CapturedBytes += Length;
}

static
UCHAR
MidiDataBytes(
    _In_ UCHAR Status)
{
    if (Status >= 0xF0)
        return Status == 0xF2 ? 2 : (Status == 0xF1 || Status == 0xF3) ? 1 : 0;
    return (Status & 0xE0) == 0xC0 ? 1 : 2;
}

/* Called with the lock. A clock byte can stand anywhere, and the status is left out when it does not change. */
VOID
CPinMidi::Parse(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _In_ ULONG Group,
    _In_ LONGLONG Time)
{
    UCHAR Byte;

    for (; Length != 0; Length--, Data++)
    {
        Byte = *Data;
        if (Byte >= 0xF8)
        {
            Keep(&Byte, 1, Group, Time);
            continue;
        }
        if ((Byte & 0x80) != 0)
        {
            if (m_Parser.Status == 0xF0 && Byte == 0xF7)
                m_Parser.Message[m_Parser.Count++] = Byte;
            if (m_Parser.Status == 0xF0)
                Keep(m_Parser.Message, m_Parser.Count, Group, m_Parser.Time);
            m_Parser.Count = 0;
            m_Parser.Status = Byte == 0xF7 ? 0 : Byte;
            if (Byte == 0xF7)
                continue;
            m_Parser.Needed = MidiDataBytes(Byte);
        }
        else if (m_Parser.Status == 0)
        {
            continue;
        }
        if (m_Parser.Count == 0)
        {
            m_Parser.Time = Time;
            if ((Byte & 0x80) == 0 && m_Parser.Status != 0xF0)
                m_Parser.Message[m_Parser.Count++] = m_Parser.Status;
        }
        m_Parser.Message[m_Parser.Count++] = Byte;
        if (m_Parser.Status == 0xF0 ? m_Parser.Count < sizeof(m_Parser.Message) - 1 : m_Parser.Count <= m_Parser.Needed)
            continue;
        Keep(m_Parser.Message, m_Parser.Count, Group, m_Parser.Time);
        m_Parser.Count = 0;
        if (m_Parser.Status > 0xF0)
            m_Parser.Status = 0;
    }
}

/* Called with the lock. A request does not wait until it is full, because the client wants to hear at once. */
VOID
CPinMidi::Pack()
{
    ULONG Length, Used, Part, HeaderSize = m_DirectMusic ? sizeof(DMUS_EVENTHEADER) : sizeof(KSMUSICFORMAT);
    PMIDI_CAPTURED Captured;
    DMUS_EVENTHEADER Header;
    KSMUSICFORMAT Format;
    LONGLONG Base;
    PUCHAR Data;
    PIRP Irp;

    while (!IsListEmpty(&m_Captured) && m_Queue.Peek(&Irp, &Data, &Length))
    {
        Base = CONTAINING_RECORD(m_Captured.Flink, MIDI_CAPTURED, ListEntry)->Time;
        CPacketQueue::SetTime(Irp, Base);
        Used = 0;
        while (!IsListEmpty(&m_Captured) && Length - Used > HeaderSize)
        {
            Captured = CONTAINING_RECORD(m_Captured.Flink, MIDI_CAPTURED, ListEntry);
            Part = min(Captured->Length - Captured->Sent, Length - Used - HeaderSize);
            if (Part < Captured->Length - Captured->Sent && Used != 0)
                break;
            if (m_DirectMusic)
            {
                Header.cbEvent = Part;
                Header.dwChannelGroup = Captured->Group;
                Header.rtDelta = Captured->Time - Base;
                Header.dwFlags = Captured->Data[0] == 0xF0 ? 0 : DMUS_EVENT_STRUCTURED;
                RtlCopyMemory(Data + Used, &Header, sizeof(Header));
            }
            else
            {
                Format.TimeDeltaMs = m_LastTime == 0 ? 0 : static_cast<ULONG>(max(Captured->Time - m_LastTime, 0) / 10000);
                Format.ByteCount = Part;
                RtlCopyMemory(Data + Used, &Format, sizeof(Format));
                m_LastTime = Captured->Time;
            }
            RtlCopyMemory(Data + Used + HeaderSize, Captured->Data + Captured->Sent, Part);
            Used = min(Used + (m_DirectMusic ? DMUS_EVENT_SIZE(Part) : HeaderSize + ALIGN_UP_BY(Part, sizeof(ULONG))), Length);
            Captured->Sent += Part;
            m_CapturedBytes -= Part;
            if (Captured->Sent == Captured->Length)
            {
                RemoveEntryList(&Captured->ListEntry);
                ExFreePoolWithTag(Captured, PCP_TAG);
            }
        }
        m_Queue.Advance(Irp, Used, TRUE);
        if (Used == 0)
            break;
    }
}

VOID
CPinMidi::Receive(
    _In_ PDMUS_KERNEL_EVENT Events)
{
    PDMUS_KERNEL_EVENT Event, Inner;
    const UCHAR *Data;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Events == NULL)
        return;
    {
        CLockGuard Guard(&m_DataLock);

        for (Event = Events; Event != NULL && m_Running; Event = Event->pNextEvt)
        {
            for (Inner = PACKAGE_EVT(Event) ? Event->uData.pPackageEvt : Event; Inner != NULL; Inner = PACKAGE_EVT(Event) ? Inner->pNextEvt : NULL)
            {
                if (PACKAGE_EVT(Inner))
                    continue;
                Data = SHORT_EVT(Inner) ? Inner->uData.abData : Inner->uData.pbData;
                if (INCOMPLETE_EVT(Inner))
                    Parse(Data, Inner->cbEvent, Inner->usChannelGroup, Inner->ullPresTime100ns);
                else
                    Keep(Data, Inner->cbEvent, Inner->usChannelGroup, Inner->ullPresTime100ns);
            }
        }
        Pack();
    }
    m_Allocator->PutMessage(Events);
}

VOID
CPinMidi::Service()
{
    UCHAR Buffer[64];
    ULONG Count;

    if (m_EventMiniport)
    {
        m_EventMiniport->Service();
        return;
    }
    CLockGuard Guard(&m_DataLock);

    if (!m_Capture)
    {
        Sequence();
        return;
    }
    for (Count = 0; NT_SUCCESS(m_MidiStream->Read(Buffer, sizeof(Buffer), &Count)) && Count != 0; Count = 0)
    {
        ASSERT(Count <= sizeof(Buffer));
        if (m_Running)
            Parse(Buffer, Count, 1, static_cast<LONGLONG>(PcGetTimeInterval(0)));
    }
    Pack();
}

NTSTATUS
CPinMidi::SetStreamState(
    _In_ KSSTATE State)
{
    NTSTATUS Status;

    if (State != KSSTATE_RUN)
    {
        {
            CLockGuard Guard(&m_DataLock);

            m_Running = FALSE;
        }
        KeCancelTimer(&m_Timer);
        KeFlushQueuedDpcs();
    }
    Status = m_MidiStream ? m_MidiStream->SetState(State) : m_EventStream->SetState(State);
    if (State == KSSTATE_STOP)
    {
        Discard();
        m_Queue.Flush();
    }
    if (State == KSSTATE_RUN && NT_SUCCESS(Status))
    {
        CLockGuard Guard(&m_DataLock);

        m_Running = TRUE;
        if (!m_Capture)
            Sequence();
    }
    return Status;
}

NTSTATUS
CPinMidi::Stream(
    _In_ PIRP Irp)
{
    BOOLEAN Write = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode == IOCTL_KS_WRITE_STREAM;
    ULONGLONG Bytes;
    NTSTATUS Status;
    BOOLEAN Late;

    PAGED_CODE();
    if (Write == m_Capture)
        return STATUS_INVALID_DEVICE_REQUEST;

    /* What comes while the pin stops is dropped */
    if (m_StreamState == KSSTATE_STOP)
        return State() == KSSTATE_STOP ? STATUS_INVALID_DEVICE_STATE : STATUS_SUCCESS;
    Status = m_Queue.Add(Irp, Write, &Bytes);
    if (!NT_SUCCESS(Status))
        return Status;
    {
        CLockGuard Guard(&m_DataLock);

        Late = m_StreamState == KSSTATE_STOP;
        if (!Late && m_Capture)
            Pack();
        else if (!Late)
            Sequence();
    }
    if (Late)
        m_Queue.Flush();
    return Status;
}

static const GUID PcpConnectionSet = { STATICGUIDOF(KSPROPSETID_Connection) };

static const KSPROPERTY_SET PcpMidiSets[] =
{
    { &PcpConnectionSet, RTL_NUMBER_OF(PcpConnectionItems), PcpConnectionItems, 0, NULL }
};

class CPortMidi : public IPortDMus, public CPortBase
{
private:
    /* Both interfaces have a method that differs only in what it returns, so one object cannot have both */
    class CMidiFace : public IPortMidi
    {
    private:
        CPortMidi *m_Port;

    public:
        CMidiFace(_In_ CPortMidi *Port) : m_Port(Port)
        {
        }

        STDMETHODIMP_(NTSTATUS) QueryInterface(_In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Interface)
        {
            return m_Port->QueryInterface(InterfaceId, Interface);
        }

        STDMETHODIMP_(ULONG) AddRef()
        {
            return m_Port->AddRef();
        }

        STDMETHODIMP_(ULONG) Release()
        {
            return m_Port->Release();
        }

        STDMETHODIMP_(NTSTATUS) Init(_In_ PDEVICE_OBJECT DeviceObject, _In_ PIRP Irp, _In_ PUNKNOWN UnknownMiniport, _In_opt_ PUNKNOWN UnknownAdapter,
                                     _In_ PRESOURCELIST ResourceList)
        {
            return m_Port->Init(DeviceObject, Irp, UnknownMiniport, UnknownAdapter, ResourceList);
        }

        STDMETHODIMP_(NTSTATUS) GetDeviceProperty(_In_ DEVICE_REGISTRY_PROPERTY DeviceProperty, _In_ ULONG BufferLength, _Out_ PVOID PropertyBuffer,
                                                  _Out_ PULONG ResultLength)
        {
            return m_Port->GetDeviceProperty(DeviceProperty, BufferLength, PropertyBuffer, ResultLength);
        }

        STDMETHODIMP_(NTSTATUS) NewRegistryKey(_Out_ PREGISTRYKEY *OutRegistryKey, _In_opt_ PUNKNOWN OuterUnknown, _In_ ULONG RegistryKeyType,
                                               _In_ ACCESS_MASK DesiredAccess, _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes, _In_opt_ ULONG CreateOptions,
                                               _Out_opt_ PULONG Disposition)
        {
            return m_Port->NewRegistryKey(OutRegistryKey, OuterUnknown, RegistryKeyType, DesiredAccess, ObjectAttributes, CreateOptions, Disposition);
        }

        STDMETHODIMP_(VOID) Notify(_In_opt_ PSERVICEGROUP ServiceGroup)
        {
            m_Port->Notify(ServiceGroup);
        }

        STDMETHODIMP_(void) RegisterServiceGroup(_In_ PSERVICEGROUP ServiceGroup)
        {
            m_Port->RegisterServiceGroup(ServiceGroup);
        }
    };

    CMidiFace m_Face;
    CReference<IMiniportMidi> m_MidiMiniport;
    CReference<IMiniportDMus> m_EventMiniport;
    CReference<IServiceGroup> m_Group;
    CServiceMember<CPortMidi> m_Member;

protected:
    NTSTATUS NewPin(_In_ ULONG PinId, _In_ PKSDATAFORMAT Format, _Outptr_ CPin **Pin);

    VOID GetPinSets(_Out_ PPCP_PROPERTY_SETS Sets) const
    {
        Sets->Count = RTL_NUMBER_OF(PcpMidiSets);
        Sets->Sets = PcpMidiSets;
    }

public:
    DECLARE_STD_UNKNOWN();

    CPortMidi(_In_opt_ PUNKNOWN OuterUnknown) : CPortBase(OuterUnknown), m_Face(this)
    {
    }

    ~CPortMidi()
    {
        m_Member.Leave();
    }

    VOID Service()
    {
        if (m_EventMiniport)
            m_EventMiniport->Service();
        else
            m_MidiMiniport->Service();
    }

    IMP_IPortDMus;
};

IMPLEMENT_PORT_BASICS(CPortMidi)

STDMETHODIMP_(NTSTATUS)
CPortMidi::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    static const GUID EventPort = { 0xc096df9c, 0xfb09, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };

    if (IsEqualGUIDAligned(InterfaceId, IID_IPortMidi))
        *Interface = static_cast<IPortMidi *>(&m_Face);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IPort) || IsEqualGUIDAligned(InterfaceId, EventPort))
        *Interface = static_cast<IPortDMus *>(this);
    else
        return QueryBase(InterfaceId, Interface);
    AddRef();
    return STATUS_SUCCESS;
}

/* The group can be registered before the miniport driver has been initialized, and it needs the notifications already then */
STDMETHODIMP_(void)
CPortMidi::RegisterServiceGroup(
    _In_ PSERVICEGROUP ServiceGroup)
{
    PAGED_CODE();
    m_Group.Set(ServiceGroup);
}

STDMETHODIMP_(void)
CPortMidi::Notify(
    _In_opt_ PSERVICEGROUP ServiceGroup)
{
    if (ServiceGroup != NULL)
        ServiceGroup->RequestService();
    else if (m_Group)
        m_Group->RequestService();
}

STDMETHODIMP_(NTSTATUS)
CPortMidi::Init(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PUNKNOWN UnknownMiniport,
    _In_opt_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList)
{
    static const GUID EventMiniport = { 0xc096df9d, 0xfb09, 0x11d1, { 0x81, 0xb0, 0x00, 0x60, 0x08, 0x33, 0x16, 0xc1 } };
    PSERVICEGROUP Group = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Irp);
    m_DeviceObject = DeviceObject;
    if (NT_SUCCESS(m_EventMiniport.Query(UnknownMiniport, EventMiniport)))
    {
        Status = m_EventMiniport->Init(UnknownAdapter, ResourceList, this, &Group);
    }
    else
    {
        (VOID)m_EventMiniport.Detach();
        Status = m_MidiMiniport.Query(UnknownMiniport, IID_IMiniportMidi);
        if (!NT_SUCCESS(Status))
        {
            (VOID)m_MidiMiniport.Detach();
            return Status;
        }
        Status = m_MidiMiniport->Init(UnknownAdapter, ResourceList, &m_Face, &Group);
    }
    if (NT_SUCCESS(Status))
    {
        if (Group != NULL)
            m_Group.Set(Group);
        Status = m_Member.Join(Group, this);
    }
    if (NT_SUCCESS(Status))
        Status = FinishInit(DeviceObject, UnknownMiniport, m_EventMiniport ? static_cast<PMINIPORT>(m_EventMiniport.Get()) : static_cast<PMINIPORT>(m_MidiMiniport.Get()));
    if (!NT_SUCCESS(Status))
    {
        m_Member.Leave();
        m_Group.Clear();
        m_EventMiniport.Clear();
        m_MidiMiniport.Clear();
    }
    return Status;
}

NTSTATUS
CPortMidi::NewPin(
    _In_ ULONG PinId,
    _In_ PKSDATAFORMAT Format,
    _Outptr_ CPin **Pin)
{
    static const GUID Music = { STATICGUIDOF(KSDATAFORMAT_TYPE_MUSIC) };
    CPinMidi *Object;
    NTSTATUS Status;

    PAGED_CODE();
    *Pin = NULL;

    /* TODO: the wave pin of a software synthesizer, DMUS_STREAM_WAVE_SINK */
    if (!IsEqualGUIDAligned(Format->MajorFormat, Music))
        return STATUS_NOT_SUPPORTED;
    Object = new(NonPagedPoolNx, PCP_TAG) CPinMidi(PinId, PinDescriptor(PinId)->DataFlow == KSPIN_DATAFLOW_OUT);
    if (Object == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = Object->Initialize(m_MidiMiniport.Get(), m_EventMiniport.Get(), Format);
    if (NT_SUCCESS(Status))
        *Pin = Object;
    else
        delete Object;
    return Status;
}

NTSTATUS
PcpNewPortMidi(
    _Outptr_ PPORT *Port)
{
    CPortMidi *Object = new(NonPagedPoolNx, PCP_TAG) CPortMidi(NULL);

    return PcpReturnNew<CPortMidi, IPort>(Object, STATUS_SUCCESS, Port);
}
