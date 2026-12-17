/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Port driver of streams whose buffer the client and the device share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

/* What the port gives a stream of the miniport driver to allocate its buffer with */
class CPortWaveRTStream : public IPortWaveRTStream, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CPortWaveRTStream);

    STDMETHODIMP_(PMDL) AllocatePagesForMdl(_In_ PHYSICAL_ADDRESS HighAddress, _In_ SIZE_T TotalBytes);
    STDMETHODIMP_(PMDL) AllocateContiguousPagesForMdl(_In_ PHYSICAL_ADDRESS LowAddress, _In_ PHYSICAL_ADDRESS HighAddress, _In_ SIZE_T TotalBytes);
    STDMETHODIMP_(PVOID) MapAllocatedPages(_In_ PMDL MemoryDescriptorList, _In_ MEMORY_CACHING_TYPE CacheType);
    STDMETHODIMP_(VOID) UnmapAllocatedPages(_In_ PVOID BaseAddress, _In_ PMDL MemoryDescriptorList);
    STDMETHODIMP_(VOID) FreePagesFromMdl(_In_ PMDL MemoryDescriptorList);
    STDMETHODIMP_(ULONG) GetPhysicalPagesCount(_In_ PMDL MemoryDescriptorList);
#ifdef _MSC_VER
    STDMETHODIMP_(PHYSICAL_ADDRESS) GetPhysicalPageAddress(_In_ PMDL MemoryDescriptorList, _In_ ULONG Index);
#else
    using IPortWaveRTStream::GetPhysicalPageAddress;
    STDMETHODIMP_(PHYSICAL_ADDRESS *) GetPhysicalPageAddress(_Out_ PHYSICAL_ADDRESS *Result, _In_ PMDL MemoryDescriptorList, _In_ ULONG Index);
#endif
};

STDMETHODIMP_(NTSTATUS)
CPortWaveRTStream::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    return PcpQueryInterface<IPortWaveRTStream>(this, IID_IPortWaveRTStream, InterfaceId, Interface);
}

STDMETHODIMP_(PMDL)
CPortWaveRTStream::AllocatePagesForMdl(
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ SIZE_T TotalBytes)
{
    PHYSICAL_ADDRESS Low, Skip;

    PAGED_CODE();
    Low.QuadPart = Skip.QuadPart = 0;
    return MmAllocatePagesForMdlEx(Low, HighAddress, Skip, TotalBytes, MmCached, MM_ALLOCATE_FULLY_REQUIRED);
}

/* The memory manager hands out contiguous pieces whose size is a power of two */
STDMETHODIMP_(PMDL)
CPortWaveRTStream::AllocateContiguousPagesForMdl(
    _In_ PHYSICAL_ADDRESS LowAddress,
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ SIZE_T TotalBytes)
{
    PHYSICAL_ADDRESS Skip;

    PAGED_CODE();
    if (TotalBytes == 0 || TotalBytes > MAXLONG)
        return NULL;
    for (Skip.QuadPart = PAGE_SIZE; static_cast<ULONGLONG>(Skip.QuadPart) < TotalBytes; Skip.QuadPart <<= 1)
        ;
    return MmAllocatePagesForMdlEx(LowAddress, HighAddress, Skip, static_cast<SIZE_T>(Skip.QuadPart), MmCached,
                                   MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS);
}

STDMETHODIMP_(PVOID)
CPortWaveRTStream::MapAllocatedPages(
    _In_ PMDL MemoryDescriptorList,
    _In_ MEMORY_CACHING_TYPE CacheType)
{
    return MmMapLockedPagesSpecifyCache(MemoryDescriptorList, KernelMode, CacheType, NULL, FALSE, NormalPagePriority | MdlMappingNoExecute);
}

STDMETHODIMP_(VOID)
CPortWaveRTStream::UnmapAllocatedPages(
    _In_ PVOID BaseAddress,
    _In_ PMDL MemoryDescriptorList)
{
    MmUnmapLockedPages(BaseAddress, MemoryDescriptorList);
}

STDMETHODIMP_(VOID)
CPortWaveRTStream::FreePagesFromMdl(
    _In_ PMDL MemoryDescriptorList)
{
    PAGED_CODE();
    MmFreePagesFromMdl(MemoryDescriptorList);
    ExFreePool(MemoryDescriptorList);
}

STDMETHODIMP_(ULONG)
CPortWaveRTStream::GetPhysicalPagesCount(
    _In_ PMDL MemoryDescriptorList)
{
    return ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(MemoryDescriptorList), MmGetMdlByteCount(MemoryDescriptorList));
}

static
PHYSICAL_ADDRESS
PcpPageAddress(
    _In_ PMDL Mdl,
    _In_ ULONG Index)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = 0;
    if (Index < ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl)))
        Address.QuadPart = static_cast<LONGLONG>(MmGetMdlPfnArray(Mdl)[Index]) << PAGE_SHIFT;
    return Address;
}

#ifdef _MSC_VER
STDMETHODIMP_(PHYSICAL_ADDRESS)
CPortWaveRTStream::GetPhysicalPageAddress(
    _In_ PMDL MemoryDescriptorList,
    _In_ ULONG Index)
{
    return PcpPageAddress(MemoryDescriptorList, Index);
}
#else
STDMETHODIMP_(PHYSICAL_ADDRESS *)
CPortWaveRTStream::GetPhysicalPageAddress(
    _Out_ PHYSICAL_ADDRESS *Result,
    _In_ PMDL MemoryDescriptorList,
    _In_ ULONG Index)
{
    *Result = PcpPageAddress(MemoryDescriptorList, Index);
    return Result;
}
#endif

/* Memory of the device or of the buffer as one process sees it */
typedef struct _PCP_MAPPING
{
    LIST_ENTRY ListEntry;
    PMDL Mdl;
    BOOLEAN OwnMdl;
    PVOID Address;
    PEPROCESS Process;
} PCP_MAPPING, *PPCP_MAPPING;

typedef struct _PCP_NOTIFICATION
{
    LIST_ENTRY ListEntry;
    PKEVENT Event;
} PCP_NOTIFICATION, *PPCP_NOTIFICATION;

class CPinWaveRT : public CPin
{
private:
    CReference<IMiniportWaveRTStream> m_Stream;
    CReference<IMiniportWaveRTStreamNotification> m_Notification;
    CReference<IMiniportWaveRTInputStream> m_Input;
    CReference<IMiniportWaveRTOutputStream> m_Output;
    PMDL m_BufferMdl;
    ULONG m_BufferSize;
    BOOLEAN m_Notified;
    LIST_ENTRY m_Mappings;
    LIST_ENTRY m_Events;

    NTSTATUS Map(_In_ PMDL Mdl, _In_ BOOLEAN OwnMdl, _In_ MEMORY_CACHING_TYPE CacheType, _In_ KPROCESSOR_MODE Mode, _In_opt_ PVOID BaseAddress,
                 _In_ ULONG Priority, _Out_ PVOID *Address);
    VOID FreeBuffer();

protected:
    NTSTATUS SetStreamState(_In_ KSSTATE State)
    {
        return m_Stream->SetState(State);
    }

    NTSTATUS SetStreamFormat(_In_ PKSDATAFORMAT Format)
    {
        return m_Stream->SetFormat(Format);
    }

public:
    CPinWaveRT(_In_ ULONG PinId, _In_ BOOLEAN Capture) : CPin(PinId, Capture), m_BufferMdl(NULL), m_BufferSize(0), m_Notified(FALSE)
    {
        InitializeListHead(&m_Mappings);
        InitializeListHead(&m_Events);
    }

    ~CPinWaveRT();

    NTSTATUS Initialize(_In_ PMINIPORTWAVERT Miniport, _In_ PKSDATAFORMAT Format);

    PUNKNOWN MinorTarget() const
    {
        return m_Stream.Get();
    }

    NTSTATUS GetPosition(_Out_ PKSAUDIO_POSITION Position);

    NTSTATUS AllocateBuffer(_In_ PIRP Irp, _In_ const KSRTAUDIO_BUFFER_PROPERTY *Request, _Out_ PKSRTAUDIO_BUFFER Buffer);
    NTSTATUS MapRegister(_In_ PIRP Irp, _In_ const KSRTAUDIO_HWREGISTER_PROPERTY *Request, _Out_ PKSRTAUDIO_HWREGISTER Register);
    NTSTATUS SetNotification(_In_ PIRP Irp, _In_ HANDLE Handle, _In_ BOOLEAN Register);
    NTSTATUS StreamProperty(_In_ PIRP Irp, _In_ PKSIDENTIFIER Request, _Inout_ PVOID Data);
};

NTSTATUS
CPinWaveRT::Initialize(
    _In_ PMINIPORTWAVERT Miniport,
    _In_ PKSDATAFORMAT Format)
{
    CReference<IPortWaveRTStream> PortStream;
    NTSTATUS Status;

    PAGED_CODE();
    Status = PcpReturnNew<CPortWaveRTStream, IPortWaveRTStream>(new(NonPagedPoolNx, PCP_TAG) CPortWaveRTStream(NULL), STATUS_SUCCESS, PortStream.Out());
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Miniport->NewStream(m_Stream.Out(), PortStream.Get(), m_PinId, m_Capture, Format);
    if (!NT_SUCCESS(Status))
    {
        (VOID)m_Stream.Detach();
        return Status;
    }
    if (!NT_SUCCESS(m_Notification.Query(m_Stream.Get(), IID_IMiniportWaveRTStreamNotification)))
        (VOID)m_Notification.Detach();
    if (!NT_SUCCESS(m_Input.Query(m_Stream.Get(), IID_IMiniportWaveRTInputStream)))
        (VOID)m_Input.Detach();
    if (!NT_SUCCESS(m_Output.Query(m_Stream.Get(), IID_IMiniportWaveRTOutputStream)))
        (VOID)m_Output.Detach();
    return STATUS_SUCCESS;
}

CPinWaveRT::~CPinWaveRT()
{
    PPCP_NOTIFICATION Notification;

    PAGED_CODE();
    while (!IsListEmpty(&m_Events))
    {
        Notification = CONTAINING_RECORD(RemoveHeadList(&m_Events), PCP_NOTIFICATION, ListEntry);
        m_Notification->UnregisterNotificationEvent(Notification->Event);
        ObDereferenceObject(Notification->Event);
        ExFreePoolWithTag(Notification, PCP_TAG);
    }
    FreeBuffer();
}

/* The last handle can be closed by another process than the one that has the mapping */
VOID
CPinWaveRT::FreeBuffer()
{
    PPCP_MAPPING Mapping;
    KAPC_STATE ApcState;

    PAGED_CODE();
    while (!IsListEmpty(&m_Mappings))
    {
        Mapping = CONTAINING_RECORD(RemoveHeadList(&m_Mappings), PCP_MAPPING, ListEntry);
        if (Mapping->Process != NULL)
            KeStackAttachProcess(reinterpret_cast<PRKPROCESS>(Mapping->Process), &ApcState);
        MmUnmapLockedPages(Mapping->Address, Mapping->Mdl);
        if (Mapping->Process != NULL)
        {
            KeUnstackDetachProcess(&ApcState);
            ObDereferenceObject(Mapping->Process);
        }
        if (Mapping->OwnMdl)
            IoFreeMdl(Mapping->Mdl);
        ExFreePoolWithTag(Mapping, PCP_TAG);
    }
    if (m_BufferMdl == NULL)
        return;
    if (m_Notified)
        m_Notification->FreeBufferWithNotification(m_BufferMdl, m_BufferSize);
    else
        m_Stream->FreeAudioBuffer(m_BufferMdl, m_BufferSize);
    m_BufferMdl = NULL;
    m_BufferSize = 0;
}

NTSTATUS
CPinWaveRT::Map(
    _In_ PMDL Mdl,
    _In_ BOOLEAN OwnMdl,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ KPROCESSOR_MODE Mode,
    _In_opt_ PVOID BaseAddress,
    _In_ ULONG Priority,
    _Out_ PVOID *Address)
{
    PPCP_MAPPING Mapping;
    PVOID Mapped = NULL;

    PAGED_CODE();
    *Address = NULL;
    Mapping = static_cast<PPCP_MAPPING>(ExAllocatePoolWithTag(PagedPool, sizeof(*Mapping), PCP_TAG));
    if (Mapping == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        Mapped = MmMapLockedPagesSpecifyCache(Mdl, Mode, CacheType, Mode == UserMode ? BaseAddress : NULL, FALSE, Priority | MdlMappingNoExecute);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Mapped = NULL;
    }
    _SEH2_END;
    if (Mapped == NULL)
    {
        ExFreePoolWithTag(Mapping, PCP_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Mapping->Mdl = Mdl;
    Mapping->OwnMdl = OwnMdl;
    Mapping->Address = Mapped;
    Mapping->Process = NULL;
    if (Mode == UserMode)
    {
        Mapping->Process = IoGetCurrentProcess();
        ObReferenceObject(Mapping->Process);
    }
    InsertTailList(&m_Mappings, &Mapping->ListEntry);
    *Address = Mapped;
    return STATUS_SUCCESS;
}

/* A device counts bytes or whole bursts, a client counts samples */
NTSTATUS
CPinWaveRT::GetPosition(
    _Out_ PKSAUDIO_POSITION Position)
{
    ULONG BlockAlign;
    NTSTATUS Status;

    Position->PlayOffset = Position->WriteOffset = 0;
    if (m_BufferMdl == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (m_StreamState == KSSTATE_STOP)
        return STATUS_SUCCESS;
    Status = m_Stream->GetPosition(Position);
    if (!NT_SUCCESS(Status))
        return Status;
    BlockAlign = PcpBlockAlign(m_Format);
    Position->PlayOffset -= Position->PlayOffset % BlockAlign;
    Position->WriteOffset -= Position->WriteOffset % BlockAlign;
    return STATUS_SUCCESS;
}

NTSTATUS
CPinWaveRT::AllocateBuffer(
    _In_ PIRP Irp,
    _In_ const KSRTAUDIO_BUFFER_PROPERTY *Request,
    _Out_ PKSRTAUDIO_BUFFER Buffer)
{
    BOOLEAN Notify = Request->Property.Id == KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION;
    MEMORY_CACHING_TYPE CacheType = MmCached;
    ULONG Offset = 0;
    NTSTATUS Status;
    PVOID Address;

    PAGED_CODE();
    if (Notify && !m_Notification)
        return STATUS_NOT_SUPPORTED;
    Lock();
    if (m_BufferMdl != NULL)
    {
        Unlock();
        return STATUS_INVALID_DEVICE_STATE;
    }
    m_Notified = Notify;
    if (Notify)
        Status = m_Notification->AllocateBufferWithNotification(reinterpret_cast<const KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION *>(Request)->NotificationCount,
                                                                Request->RequestedBufferSize, &m_BufferMdl, &m_BufferSize, &Offset, &CacheType);
    else
        Status = m_Stream->AllocateAudioBuffer(Request->RequestedBufferSize, &m_BufferMdl, &m_BufferSize, &Offset, &CacheType);
    if (!NT_SUCCESS(Status))
    {
        m_BufferMdl = NULL;
        m_BufferSize = 0;
        Unlock();
        return Status;
    }
    Status = Map(m_BufferMdl, FALSE, CacheType, Irp->RequestorMode, Request->BaseAddress, NormalPagePriority, &Address);
    if (NT_SUCCESS(Status))
    {
        Buffer->BufferAddress = static_cast<PUCHAR>(Address) + Offset;
        Buffer->ActualBufferSize = m_BufferSize;
        Buffer->CallMemoryBarrier = CacheType == MmWriteCombined;
        Irp->IoStatus.Information = sizeof(*Buffer);
    }
    else
    {
        FreeBuffer();
    }
    Unlock();
    return Status;
}

/* The client reads a register of the device directly, and can only read */
NTSTATUS
CPinWaveRT::MapRegister(
    _In_ PIRP Irp,
    _In_ const KSRTAUDIO_HWREGISTER_PROPERTY *Request,
    _Out_ PKSRTAUDIO_HWREGISTER Register)
{
    NTSTATUS Status;
    PVOID Address;
    PMDL Mdl;

    PAGED_CODE();
    RtlZeroMemory(Register, sizeof(*Register));
    if (Request->Property.Id == KSPROPERTY_RTAUDIO_POSITIONREGISTER)
        Status = m_Stream->GetPositionRegister(Register);
    else
        Status = m_Stream->GetClockRegister(Register);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Irp->RequestorMode != KernelMode)
    {
        Mdl = IoAllocateMdl(Register->Register, Register->Width / 8, FALSE, FALSE, NULL);
        if (Mdl == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        MmBuildMdlForNonPagedPool(Mdl);
        Lock();
        Status = Map(Mdl, TRUE, MmNonCached, UserMode, Request->BaseAddress, NormalPagePriority | MdlMappingNoWrite, &Address);
        Unlock();
        if (!NT_SUCCESS(Status))
        {
            IoFreeMdl(Mdl);
            return Status;
        }
        Register->Register = Address;
    }
    Irp->IoStatus.Information = sizeof(*Register);
    return STATUS_SUCCESS;
}

NTSTATUS
CPinWaveRT::SetNotification(
    _In_ PIRP Irp,
    _In_ HANDLE Handle,
    _In_ BOOLEAN Register)
{
    PPCP_NOTIFICATION Notification, Found = NULL;
    PLIST_ENTRY Current;
    NTSTATUS Status;
    PKEVENT Event;

    PAGED_CODE();
    if (!m_Notification)
        return STATUS_NOT_SUPPORTED;
    Status = ObReferenceObjectByHandle(Handle, EVENT_MODIFY_STATE, *ExEventObjectType, Irp->RequestorMode, reinterpret_cast<PVOID *>(&Event), NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Notification = static_cast<PPCP_NOTIFICATION>(ExAllocatePoolWithTag(PagedPool, sizeof(*Notification), PCP_TAG));
    if (Notification == NULL)
    {
        ObDereferenceObject(Event);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Lock();
    for (Current = m_Events.Flink; Current != &m_Events && Found == NULL; Current = Current->Flink)
    {
        if (CONTAINING_RECORD(Current, PCP_NOTIFICATION, ListEntry)->Event == Event)
            Found = CONTAINING_RECORD(Current, PCP_NOTIFICATION, ListEntry);
    }
    if (Register)
        Status = Found == NULL ? m_Notification->RegisterNotificationEvent(Event) : STATUS_INVALID_PARAMETER;
    else
        Status = Found != NULL ? m_Notification->UnregisterNotificationEvent(Event) : STATUS_NOT_FOUND;
    if (Register && NT_SUCCESS(Status))
    {
        /* The reference that has just been taken belongs to the list now */
        Notification->Event = Event;
        InsertTailList(&m_Events, &Notification->ListEntry);
        Notification = NULL;
    }
    else
    {
        ObDereferenceObject(Event);
    }
    if (!Register && NT_SUCCESS(Status))
    {
        RemoveEntryList(&Found->ListEntry);
        ObDereferenceObject(Found->Event);
        ExFreePoolWithTag(Found, PCP_TAG);
    }
    Unlock();
    if (Notification != NULL)
        ExFreePoolWithTag(Notification, PCP_TAG);
    return Status;
}

NTSTATUS
CPinWaveRT::StreamProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PKSRTAUDIO_SETWRITEPACKET_INFO Write = static_cast<PKSRTAUDIO_SETWRITEPACKET_INFO>(Data);
    PKSRTAUDIO_GETREADPACKET_INFO Read = static_cast<PKSRTAUDIO_GETREADPACKET_INFO>(Data);
    NTSTATUS Status;

    switch (Request->Id)
    {
        case KSPROPERTY_RTAUDIO_BUFFER:
        case KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION:
            return AllocateBuffer(Irp, reinterpret_cast<const KSRTAUDIO_BUFFER_PROPERTY *>(Request), static_cast<PKSRTAUDIO_BUFFER>(Data));

        case KSPROPERTY_RTAUDIO_HWLATENCY:
            RtlZeroMemory(Data, sizeof(KSRTAUDIO_HWLATENCY));
            m_Stream->GetHWLatency(static_cast<PKSRTAUDIO_HWLATENCY>(Data));
            Irp->IoStatus.Information = sizeof(KSRTAUDIO_HWLATENCY);
            return STATUS_SUCCESS;

        case KSPROPERTY_RTAUDIO_POSITIONREGISTER:
        case KSPROPERTY_RTAUDIO_CLOCKREGISTER:
            return MapRegister(Irp, reinterpret_cast<const KSRTAUDIO_HWREGISTER_PROPERTY *>(Request), static_cast<PKSRTAUDIO_HWREGISTER>(Data));

        case KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT:
        case KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT:
            return SetNotification(Irp, reinterpret_cast<const KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY *>(Request)->NotificationEvent,
                                   Request->Id == KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT);

        case KSPROPERTY_RTAUDIO_QUERY_NOTIFICATION_SUPPORT:
            *static_cast<PBOOL>(Data) = m_Notification.Get() != NULL;
            Irp->IoStatus.Information = sizeof(BOOL);
            return STATUS_SUCCESS;

        case KSPROPERTY_RTAUDIO_PACKETCOUNT:
            if (!m_Output)
                return STATUS_NOT_SUPPORTED;
            Status = m_Output->GetPacketCount(static_cast<PULONG>(Data));
            Irp->IoStatus.Information = NT_SUCCESS(Status) ? sizeof(ULONG) : 0;
            return Status;

        case KSPROPERTY_RTAUDIO_PRESENTATION_POSITION:
            if (!m_Output)
                return STATUS_NOT_SUPPORTED;
            Status = m_Output->GetOutputStreamPresentationPosition(static_cast<PKSAUDIO_PRESENTATION_POSITION>(Data));
            Irp->IoStatus.Information = NT_SUCCESS(Status) ? sizeof(KSAUDIO_PRESENTATION_POSITION) : 0;
            return Status;

        case KSPROPERTY_RTAUDIO_GETREADPACKET:
            if (!m_Input)
                return STATUS_NOT_SUPPORTED;
            RtlZeroMemory(Read, sizeof(*Read));
            Status = m_Input->GetReadPacket(&Read->PacketNumber, &Read->Flags, &Read->PerformanceCounterValue, &Read->MoreData);
            Irp->IoStatus.Information = NT_SUCCESS(Status) ? sizeof(*Read) : 0;
            return Status;

        case KSPROPERTY_RTAUDIO_SETWRITEPACKET:
            return m_Output ? m_Output->SetWritePacket(Write->PacketNumber, Write->Flags, Write->EosPacketLength) : STATUS_NOT_SUPPORTED;
    }
    return STATUS_NOT_FOUND;
}

static
NTSTATUS
NTAPI
PcpRealTimeProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PAGED_CODE();
    return static_cast<CPinWaveRT *>(PcpFile(Irp)->Pin)->StreamProperty(Irp, Request, Data);
}

#define REALTIME_GET(Id, RequestType, DataType) \
    { Id, { PcpRealTimeProperty }, sizeof(RequestType), sizeof(DataType), { NULL }, NULL, 0, NULL, NULL, 0 }
#define REALTIME_EVENT(Id) \
    { Id, { PcpRealTimeProperty }, sizeof(KSRTAUDIO_NOTIFICATION_EVENT_PROPERTY), 0, { PcpRealTimeProperty }, NULL, 0, NULL, NULL, 0 }

static const KSPROPERTY_ITEM PcpRealTimeItems[] =
{
    REALTIME_GET(KSPROPERTY_RTAUDIO_BUFFER, KSRTAUDIO_BUFFER_PROPERTY, KSRTAUDIO_BUFFER),
    REALTIME_GET(KSPROPERTY_RTAUDIO_HWLATENCY, KSPROPERTY, KSRTAUDIO_HWLATENCY),
    REALTIME_GET(KSPROPERTY_RTAUDIO_POSITIONREGISTER, KSRTAUDIO_HWREGISTER_PROPERTY, KSRTAUDIO_HWREGISTER),
    REALTIME_GET(KSPROPERTY_RTAUDIO_CLOCKREGISTER, KSRTAUDIO_HWREGISTER_PROPERTY, KSRTAUDIO_HWREGISTER),
    REALTIME_GET(KSPROPERTY_RTAUDIO_BUFFER_WITH_NOTIFICATION, KSRTAUDIO_BUFFER_PROPERTY_WITH_NOTIFICATION, KSRTAUDIO_BUFFER),
    REALTIME_EVENT(KSPROPERTY_RTAUDIO_REGISTER_NOTIFICATION_EVENT),
    REALTIME_EVENT(KSPROPERTY_RTAUDIO_UNREGISTER_NOTIFICATION_EVENT),
    REALTIME_GET(KSPROPERTY_RTAUDIO_QUERY_NOTIFICATION_SUPPORT, KSPROPERTY, BOOL),
    REALTIME_GET(KSPROPERTY_RTAUDIO_PACKETCOUNT, KSPROPERTY, ULONG),
    REALTIME_GET(KSPROPERTY_RTAUDIO_PRESENTATION_POSITION, KSPROPERTY, KSAUDIO_PRESENTATION_POSITION),
    REALTIME_GET(KSPROPERTY_RTAUDIO_GETREADPACKET, KSPROPERTY, KSRTAUDIO_GETREADPACKET_INFO),
    { KSPROPERTY_RTAUDIO_SETWRITEPACKET, { NULL }, sizeof(KSPROPERTY), sizeof(KSRTAUDIO_SETWRITEPACKET_INFO), { PcpRealTimeProperty }, NULL, 0, NULL, NULL, 0 }
};

static const KSPROPERTY_ITEM PcpRealTimeAudioItems[] =
{
    { KSPROPERTY_AUDIO_POSITION, { PcpPositionProperty }, sizeof(KSPROPERTY), sizeof(KSAUDIO_POSITION), { NULL }, NULL, 0, NULL, NULL, 0 }
};

static const GUID PcpConnectionSet = { STATICGUIDOF(KSPROPSETID_Connection) };
static const GUID PcpRealTimeSet = { STATICGUIDOF(KSPROPSETID_RtAudio) };
static const GUID PcpAudioSet = { STATICGUIDOF(KSPROPSETID_Audio) };
static const GUID PcpContentSet = { STATICGUIDOF(KSPROPSETID_DrmAudioStream) };

static const KSPROPERTY_SET PcpRealTimeSets[] =
{
    { &PcpConnectionSet, RTL_NUMBER_OF(PcpConnectionItems), PcpConnectionItems, 0, NULL },
    { &PcpRealTimeSet, RTL_NUMBER_OF(PcpRealTimeItems), PcpRealTimeItems, 0, NULL },
    { &PcpAudioSet, RTL_NUMBER_OF(PcpRealTimeAudioItems), PcpRealTimeAudioItems, 0, NULL },
    { &PcpContentSet, RTL_NUMBER_OF(PcpContentItems), PcpContentItems, 0, NULL }
};

class CPortWaveRT : public IPortWaveRT, public CPortBase
{
private:
    CReference<IMiniportWaveRT> m_WaveMiniport;

protected:
    NTSTATUS NewPin(_In_ ULONG PinId, _In_ PKSDATAFORMAT Format, _Outptr_ CPin **Pin);

    VOID GetPinSets(_Out_ PPCP_PROPERTY_SETS Sets) const
    {
        Sets->Count = RTL_NUMBER_OF(PcpRealTimeSets);
        Sets->Sets = PcpRealTimeSets;
    }

    BOOLEAN HasSharedBuffer() const
    {
        return TRUE;
    }

    BOOLEAN IsWavePort() const
    {
        return TRUE;
    }

public:
    DECLARE_STD_UNKNOWN();

    CPortWaveRT(_In_opt_ PUNKNOWN OuterUnknown) : CPortBase(OuterUnknown)
    {
    }

    ~CPortWaveRT()
    {
    }

    IMP_IPortWaveRT;
};

IMPLEMENT_PORT_BASICS(CPortWaveRT)

STDMETHODIMP_(NTSTATUS)
CPortWaveRT::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!IsEqualGUIDAligned(InterfaceId, IID_IPort) && !IsEqualGUIDAligned(InterfaceId, IID_IPortWaveRT))
        return QueryBase(InterfaceId, Interface);
    *Interface = static_cast<IPortWaveRT *>(this);
    AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CPortWaveRT::Init(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PUNKNOWN UnknownMiniport,
    _In_opt_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList)
{
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Irp);
    Status = m_WaveMiniport.Query(UnknownMiniport, IID_IMiniportWaveRT);
    if (!NT_SUCCESS(Status))
    {
        (VOID)m_WaveMiniport.Detach();
        return Status;
    }
    m_DeviceObject = DeviceObject;
    Status = m_WaveMiniport->Init(UnknownAdapter, ResourceList, this);
    if (NT_SUCCESS(Status))
        Status = FinishInit(DeviceObject, UnknownMiniport, m_WaveMiniport.Get());
    if (!NT_SUCCESS(Status))
        m_WaveMiniport.Clear();
    return Status;
}

NTSTATUS
CPortWaveRT::NewPin(
    _In_ ULONG PinId,
    _In_ PKSDATAFORMAT Format,
    _Outptr_ CPin **Pin)
{
    CPinWaveRT *Object = new(NonPagedPoolNx, PCP_TAG) CPinWaveRT(PinId, PinDescriptor(PinId)->DataFlow == KSPIN_DATAFLOW_OUT);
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
PcpNewPortWaveRT(
    _Outptr_ PPORT *Port)
{
    CPortWaveRT *Object = new(NonPagedPoolNx, PCP_TAG) CPortWaveRT(NULL);

    return PcpReturnNew<CPortWaveRT, IPort>(Object, STATUS_SUCCESS, Port);
}
