/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Port driver of devices that repeat a buffer, which the port fills or empties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

/* How often the device reports, and how many of these intervals are written ahead of it */
#define CYCLIC_INTERVAL 10
#define CYCLIC_LEAD 3

class CPinWaveCyclic : public CPin
{
private:
    CReference<IMiniportWaveCyclicStream> m_Stream;
    CReference<IDmaChannel> m_Channel;
    CServiceMember<CPinWaveCyclic> m_Member;
    CPacketQueue m_Queue;
    CPacketQueue m_Playing; /* Requests whose data is in the buffer of the device. Each one is done when it has been played */

    /* Protects everything below, which the notification of the device changes too */
    KSPIN_LOCK m_DataLock;
    BOOLEAN m_Active;
    ULONG m_BlockAlign;
    ULONG m_Interval;
    ULONG m_BufferSize;
    ULONG m_Device;         /* Where the device was when it was last asked */
    ULONG m_Ahead;          /* Bytes of the client between the device and the place to go on at */
    ULONG m_Cursor;         /* Where the next bytes are written to, or read from */
    ULONGLONG m_Done;       /* Bytes that the device is through with */
    ULONGLONG m_Submitted;  /* Bytes that the client has sent or asked for */

    NTSTATUS DevicePosition(_Out_ PULONG Position);
    VOID Play(_In_ ULONG Position);
    VOID Record(_In_ ULONG Position);
    VOID Silence(_In_ ULONG Offset, _In_ ULONG Length);
    VOID Start();
    VOID Measure();

protected:
    NTSTATUS SetStreamState(_In_ KSSTATE State);
    NTSTATUS SetStreamFormat(_In_ PKSDATAFORMAT Format);

public:
    CPinWaveCyclic(_In_ ULONG PinId, _In_ BOOLEAN Capture)
        : CPin(PinId, Capture), m_Active(FALSE), m_BlockAlign(1), m_Interval(0), m_BufferSize(0), m_Device(0), m_Ahead(0), m_Cursor(0), m_Done(0), m_Submitted(0)
    {
        KeInitializeSpinLock(&m_DataLock);
    }

    ~CPinWaveCyclic()
    {
        m_Member.Leave();
        Flush();
    }

    NTSTATUS Initialize(_In_ PMINIPORTWAVECYCLIC Miniport, _In_ PKSDATAFORMAT Format);
    VOID Service();

    PUNKNOWN MinorTarget() const
    {
        return m_Stream.Get();
    }

    NTSTATUS GetPosition(_Out_ PKSAUDIO_POSITION Position);
    NTSTATUS Stream(_In_ PIRP Irp);

    VOID Flush()
    {
        m_Playing.Flush();
        m_Queue.Flush();
    }
};

NTSTATUS
CPinWaveCyclic::Initialize(
    _In_ PMINIPORTWAVECYCLIC Miniport,
    _In_ PKSDATAFORMAT Format)
{
    PSERVICEGROUP Group = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    Status = Miniport->NewStream(m_Stream.Out(), NULL, NonPagedPoolNx, m_PinId, m_Capture, Format, m_Channel.Out(), &Group);
    if (!NT_SUCCESS(Status))
    {
        (VOID)m_Stream.Detach();
        (VOID)m_Channel.Detach();
        return Status;
    }
    Status = m_Member.Join(Group, this);
    if (!NT_SUCCESS(Status))
        return Status;
    m_BlockAlign = PcpBlockAlign(Format);
    Measure();
    return m_BufferSize != 0 && m_Interval != 0 ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_STATE;
}

VOID
CPinWaveCyclic::Measure()
{
    ULONG Interval = 0;

    m_Stream->SetNotificationFreq(CYCLIC_INTERVAL, &Interval);
    m_BufferSize = m_Channel->BufferSize();
    m_BufferSize -= m_BufferSize % m_BlockAlign;
    m_Interval = min(Interval - Interval % m_BlockAlign, m_BufferSize / 2);
    m_Interval -= m_Interval % m_BlockAlign;
}

NTSTATUS
CPinWaveCyclic::DevicePosition(
    _Out_ PULONG Position)
{
    NTSTATUS Status;

    Status = m_Stream->GetPosition(Position);
    if (!NT_SUCCESS(Status))
        return Status;
    *Position %= m_BufferSize;
    *Position -= *Position % m_BlockAlign;
    return STATUS_SUCCESS;
}

VOID
CPinWaveCyclic::Silence(
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PUCHAR Buffer = static_cast<PUCHAR>(m_Channel->SystemAddress());
    ULONG First = min(Length, m_BufferSize - Offset);

    ASSERT(Offset < m_BufferSize);
    ASSERT(Length <= m_BufferSize);
    if (First != 0)
        m_Stream->Silence(Buffer + Offset, First);
    if (Length != First)
        m_Stream->Silence(Buffer, Length - First);
}

/* What is behind the last data is silent, in case the next data comes late */
VOID
CPinWaveCyclic::Play(
    _In_ ULONG Position)
{
    ULONG Passed = (Position + m_BufferSize - m_Device) % m_BufferSize, Lead, Length;
    PUCHAR Data;
    PIRP Irp;

    ASSERT(m_Ahead <= m_BufferSize);
    if (Passed > m_Ahead)
    {
        m_Done += m_Ahead;
        m_Ahead = 0;
        m_Cursor = Position;
    }
    else
    {
        m_Done += Passed;
        m_Ahead -= Passed;
    }
    m_Device = Position;
    m_Playing.Reach(m_Done);

    Lead = min(CYCLIC_LEAD * m_Interval, m_BufferSize - m_BlockAlign);
    while (m_Ahead < Lead && m_Queue.Peek(&Irp, &Data, &Length))
    {
        Length = min(Length, min(Lead - m_Ahead, m_BufferSize - m_Cursor));
        m_Channel->CopyTo(static_cast<PUCHAR>(m_Channel->SystemAddress()) + m_Cursor, Data, Length);
        m_Cursor = (m_Cursor + Length) % m_BufferSize;
        m_Ahead += Length;
        m_Queue.Advance(Irp, Length, FALSE, &m_Playing, m_Done + m_Ahead);
    }
    Silence(m_Cursor, min(CYCLIC_LEAD * m_Interval, m_BufferSize - m_Ahead));
}

/* When the client is too late, the oldest data is lost */
VOID
CPinWaveCyclic::Record(
    _In_ ULONG Position)
{
    ULONG Passed = (Position + m_BufferSize - m_Device) % m_BufferSize, Length;
    PUCHAR Data;
    PIRP Irp;

    m_Device = Position;
    m_Done += Passed;
    m_Ahead += Passed;
    if (m_Ahead >= m_BufferSize)
    {
        m_Ahead = m_BufferSize - m_BlockAlign;
        m_Cursor = (Position + m_BlockAlign) % m_BufferSize;
    }
    while (m_Ahead != 0 && m_Queue.Peek(&Irp, &Data, &Length))
    {
        Length = min(Length, min(m_Ahead, m_BufferSize - m_Cursor));
        m_Channel->CopyFrom(Data, static_cast<PUCHAR>(m_Channel->SystemAddress()) + m_Cursor, Length);
        m_Cursor = (m_Cursor + Length) % m_BufferSize;
        m_Ahead -= Length;
        m_Queue.Advance(Irp, Length, FALSE);
    }
}

VOID
CPinWaveCyclic::Service()
{
    CLockGuard Guard(&m_DataLock);
    ULONG Position;

    if (!m_Active || !NT_SUCCESS(DevicePosition(&Position)))
        return;
    if (m_Capture)
        Record(Position);
    else
        Play(Position);
}

VOID
CPinWaveCyclic::Start()
{
    CLockGuard Guard(&m_DataLock);
    ULONG Position;

    if (!NT_SUCCESS(DevicePosition(&Position)))
        Position = 0;
    m_Device = m_Cursor = Position;
    m_Ahead = 0;
    m_Active = TRUE;
    if (!m_Capture)
        Silence(0, m_BufferSize);
}

NTSTATUS
CPinWaveCyclic::SetStreamState(
    _In_ KSSTATE State)
{
    KSSTATE From = m_StreamState;
    NTSTATUS Status;

    if (State == KSSTATE_RUN)
        Service();
    Status = m_Stream->SetState(State);
    if (State == KSSTATE_PAUSE && From < State && NT_SUCCESS(Status))
        Start();
    if (State == KSSTATE_STOP)
    {
        {
            CLockGuard Guard(&m_DataLock);

            m_Active = FALSE;
            m_Device = m_Cursor = m_Ahead = 0;
            m_Done = m_Submitted = 0;
        }
        Flush();
    }
    return Status;
}

NTSTATUS
CPinWaveCyclic::SetStreamFormat(
    _In_ PKSDATAFORMAT Format)
{
    NTSTATUS Status;

    if (m_StreamState == KSSTATE_RUN)
        return STATUS_INVALID_DEVICE_STATE;
    Status = m_Stream->SetFormat(Format);
    if (NT_SUCCESS(Status))
    {
        CLockGuard Guard(&m_DataLock);

        m_BlockAlign = PcpBlockAlign(Format);
        Measure();
        m_Device = m_Cursor = m_Ahead = 0;
    }
    return Status;
}

NTSTATUS
CPinWaveCyclic::GetPosition(
    _Out_ PKSAUDIO_POSITION Position)
{
    CLockGuard Guard(&m_DataLock);
    ULONG Device, Passed = 0;

    if (m_Active && NT_SUCCESS(DevicePosition(&Device)))
        Passed = (Device + m_BufferSize - m_Device) % m_BufferSize;
    if (!m_Capture)
        Passed = min(Passed, m_Ahead);
    Position->PlayOffset = m_Done + Passed;
    Position->WriteOffset = m_Submitted;
    return STATUS_SUCCESS;
}

NTSTATUS
CPinWaveCyclic::Stream(
    _In_ PIRP Irp)
{
    BOOLEAN Write = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode == IOCTL_KS_WRITE_STREAM;
    ULONGLONG Bytes;
    NTSTATUS Status;
    BOOLEAN Late;

    if (Write == m_Capture)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (m_StreamState == KSSTATE_STOP)
        return STATUS_INVALID_DEVICE_STATE;
    Status = m_Queue.Add(Irp, Write, &Bytes);
    if (!NT_SUCCESS(Status))
        return Status;
    {
        CLockGuard Guard(&m_DataLock);

        Late = m_StreamState == KSSTATE_STOP;
        if (!Late)
            m_Submitted += Bytes;
    }
    if (Late)
        m_Queue.Flush();
    else
        Service();
    return Status;
}

static const KSPROPERTY_ITEM PcpPacketAudioItems[] =
{
    { KSPROPERTY_AUDIO_POSITION, { PcpPositionProperty }, sizeof(KSPROPERTY), sizeof(KSAUDIO_POSITION), { NULL }, NULL, 0, NULL, NULL, 0 }
};

static const GUID PcpConnectionSet = { STATICGUIDOF(KSPROPSETID_Connection) };
static const GUID PcpAudioSet = { STATICGUIDOF(KSPROPSETID_Audio) };
static const GUID PcpContentSet = { STATICGUIDOF(KSPROPSETID_DrmAudioStream) };

static const KSPROPERTY_SET PcpCyclicSets[] =
{
    { &PcpConnectionSet, RTL_NUMBER_OF(PcpConnectionItems), PcpConnectionItems, 0, NULL },
    { &PcpAudioSet, RTL_NUMBER_OF(PcpPacketAudioItems), PcpPacketAudioItems, 0, NULL },
    { &PcpContentSet, RTL_NUMBER_OF(PcpContentItems), PcpContentItems, 0, NULL }
};

class CPortWaveCyclic : public IPortWaveCyclic, public CPortBase
{
private:
    CReference<IMiniportWaveCyclic> m_WaveMiniport;

protected:
    NTSTATUS NewPin(_In_ ULONG PinId, _In_ PKSDATAFORMAT Format, _Outptr_ CPin **Pin);

    VOID GetPinSets(_Out_ PPCP_PROPERTY_SETS Sets) const
    {
        Sets->Count = RTL_NUMBER_OF(PcpCyclicSets);
        Sets->Sets = PcpCyclicSets;
    }

    BOOLEAN IsWavePort() const
    {
        return TRUE;
    }

public:
    DECLARE_STD_UNKNOWN();

    CPortWaveCyclic(_In_opt_ PUNKNOWN OuterUnknown) : CPortBase(OuterUnknown)
    {
    }

    ~CPortWaveCyclic()
    {
    }

    IMP_IPortWaveCyclic;
};

IMPLEMENT_PORT_BASICS(CPortWaveCyclic)

STDMETHODIMP_(NTSTATUS)
CPortWaveCyclic::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!IsEqualGUIDAligned(InterfaceId, IID_IPort) && !IsEqualGUIDAligned(InterfaceId, IID_IPortWaveCyclic))
        return QueryBase(InterfaceId, Interface);
    *Interface = static_cast<IPortWaveCyclic *>(this);
    AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CPortWaveCyclic::Init(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PUNKNOWN UnknownMiniport,
    _In_opt_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList)
{
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Irp);
    Status = m_WaveMiniport.Query(UnknownMiniport, IID_IMiniportWaveCyclic);
    if (!NT_SUCCESS(Status))
    {
        (VOID)m_WaveMiniport.Detach();
        return Status;
    }

    /* The miniport driver asks for its DMA channels while it is initialized */
    m_DeviceObject = DeviceObject;
    Status = m_WaveMiniport->Init(UnknownAdapter, ResourceList, this);
    if (NT_SUCCESS(Status))
        Status = FinishInit(DeviceObject, UnknownMiniport, m_WaveMiniport.Get());
    if (!NT_SUCCESS(Status))
        m_WaveMiniport.Clear();
    return Status;
}

STDMETHODIMP_(VOID)
CPortWaveCyclic::Notify(
    _In_ PSERVICEGROUP ServiceGroup)
{
    if (ServiceGroup != NULL)
        ServiceGroup->RequestService();
}

STDMETHODIMP_(NTSTATUS)
CPortWaveCyclic::NewSlaveDmaChannel(
    _Out_ PDMACHANNELSLAVE *DmaChannel,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_opt_ PRESOURCELIST ResourceList,
    _In_ ULONG DmaIndex,
    _In_ ULONG MaximumLength,
    _In_ BOOLEAN DemandMode,
    _In_ DMA_SPEED DmaSpeed)
{
    DEVICE_DESCRIPTION Description;
    PDMACHANNEL Channel;
    NTSTATUS Status;

    PAGED_CODE();
    *DmaChannel = NULL;
    Status = PcpDescribeSlave(&Description, ResourceList, DmaIndex, MaximumLength, DemandMode, DmaSpeed);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = PcNewDmaChannel(&Channel, OuterUnknown, NonPagedPoolNx, &Description, m_DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Channel->QueryInterface(PcpSlaveInterface, reinterpret_cast<PVOID *>(DmaChannel));
    Channel->Release();
    return Status;
}

STDMETHODIMP_(NTSTATUS)
CPortWaveCyclic::NewMasterDmaChannel(
    _Out_ PDMACHANNEL *DmaChannel,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_opt_ PRESOURCELIST ResourceList,
    _In_ ULONG MaximumLength,
    _In_ BOOLEAN Dma32BitAddresses,
    _In_ BOOLEAN Dma64BitAddresses,
    _In_ DMA_WIDTH DmaWidth,
    _In_ DMA_SPEED DmaSpeed)
{
    DEVICE_DESCRIPTION Description;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(ResourceList);
    PcpDescribeMaster(&Description, FALSE, Dma32BitAddresses, Dma64BitAddresses, FALSE, DmaWidth, DmaSpeed, MaximumLength, 0);
    return PcNewDmaChannel(DmaChannel, OuterUnknown, NonPagedPoolNx, &Description, m_DeviceObject);
}

NTSTATUS
CPortWaveCyclic::NewPin(
    _In_ ULONG PinId,
    _In_ PKSDATAFORMAT Format,
    _Outptr_ CPin **Pin)
{
    CPinWaveCyclic *Object = new(NonPagedPoolNx, PCP_TAG) CPinWaveCyclic(PinId, PinDescriptor(PinId)->DataFlow == KSPIN_DATAFLOW_OUT);
    NTSTATUS Status;

    PAGED_CODE();
    *Pin = Object;
    if (Object == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = Object->Initialize(m_WaveMiniport.Get(), Format);
    if (!NT_SUCCESS(Status))
    {
        delete Object;
        *Pin = NULL;
    }
    return Status;
}

NTSTATUS
PcpNewPortWaveCyclic(
    _Outptr_ PPORT *Port)
{
    CPortWaveCyclic *Object = new(NonPagedPoolNx, PCP_TAG) CPortWaveCyclic(NULL);

    return PcpReturnNew<CPortWaveCyclic, IPort>(Object, STATUS_SUCCESS, Port);
}
