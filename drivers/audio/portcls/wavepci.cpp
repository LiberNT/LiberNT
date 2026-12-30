/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Port driver of devices that read and write the memory of the client directly
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

class CPinWavePci;

/* One frame of a request, with the pieces that the device sees of it */
typedef struct _PCI_FRAME
{
    LIST_ENTRY ListEntry;
    struct _PCI_REQUEST *Request;
    PKSSTREAM_HEADER Header;
    PMDL Mdl;
    PUCHAR Data;
    ULONG Length;
    PSCATTER_GATHER_LIST List;
    ULONG Taken;            /* Pieces that the device has got */
    ULONG Released;         /* Pieces that it has given back */
    ULONG TakenBytes;
    BOOLEAN Ended;          /* The device wants no more pieces */
} PCI_FRAME, *PPCI_FRAME;

typedef struct _PCI_REQUEST
{
    LIST_ENTRY ListEntry;
    PIRP Irp;
    ULONG FramesLeft;
    ULONG FramesCount;
    NTSTATUS Status;
    LONG Building;          /* Frames whose addresses are being looked up */
    KEVENT Built;
    PCI_FRAME Frames[ANYSIZE_ARRAY];
} PCI_REQUEST, *PPCI_REQUEST;

/* A piece that the device has; they come back in the order in which they were taken */
typedef struct _PCI_MAPPING
{
    LIST_ENTRY ListEntry;
    PVOID Tag;
    PPCI_FRAME Frame;
} PCI_MAPPING, *PPCI_MAPPING;

#define PCI_REQUEST_OF(Irp) (*reinterpret_cast<PPCI_REQUEST *>(&(Irp)->Tail.Overlay.DriverContext[0]))
#define PCI_PIN_OF(Irp)     (*reinterpret_cast<CPinWavePci **>(&(Irp)->Tail.Overlay.DriverContext[1]))

/* What the miniport driver gets to take its pieces from; it can outlive the pin */
class CPortWavePciStream : public IPortWavePciStream, public IPreFetchOffset, public CUnknown
{
private:
    CPinWavePci *m_Pin;

public:
    DECLARE_STD_UNKNOWN();

    CPortWavePciStream(_In_ CPinWavePci *Pin) : CUnknown(NULL), m_Pin(Pin)
    {
    }

    ~CPortWavePciStream()
    {
    }

    STDMETHODIMP_(NTSTATUS) GetMapping(_In_ PVOID Tag, _Out_ PPHYSICAL_ADDRESS PhysicalAddress, _Out_ PVOID *VirtualAddress, _Out_ PULONG ByteCount, _Out_ PULONG Flags);
    STDMETHODIMP_(NTSTATUS) ReleaseMapping(_In_ PVOID Tag);
    STDMETHODIMP_(NTSTATUS) TerminatePacket();
    IMP_IPreFetchOffset;
};

class CPinWavePci : public CPin
{
private:
    CReference<IMiniportWavePciStream> m_Stream;
    CReference<CPortWavePciStream> m_PortStream;
    CReference<IDmaChannel> m_Channel;
    CServiceMember<CPinWavePci> m_Member;

    KSPIN_LOCK m_DataLock;
    LIST_ENTRY m_Requests;
    LIST_ENTRY m_Frames;        /* In order, with pieces that nobody has taken yet */
    LIST_ENTRY m_Mappings;
    BOOLEAN m_Waiting;
    ULONG m_PreFetch;
    ULONGLONG m_Submitted;

    static DRIVER_LIST_CONTROL ListReady;
    static DRIVER_CANCEL Cancel;

    VOID FreeRequest(_In_ _Post_invalid_ PPCI_REQUEST Request);
    VOID EndFrame(_In_ PPCI_FRAME Frame, _Inout_ PLIST_ENTRY Done);
    VOID Revoke(_In_opt_ PPCI_REQUEST Only, _In_ NTSTATUS Status);
    VOID CompleteRequests(_Inout_ PLIST_ENTRY Done);

protected:
    NTSTATUS SetStreamState(_In_ KSSTATE State);

    NTSTATUS SetStreamFormat(_In_ PKSDATAFORMAT Format)
    {
        return m_StreamState == KSSTATE_RUN ? STATUS_INVALID_DEVICE_STATE : m_Stream->SetFormat(Format);
    }

public:
    CPinWavePci(_In_ ULONG PinId, _In_ BOOLEAN Capture)
        : CPin(PinId, Capture), m_Waiting(FALSE), m_PreFetch(0), m_Submitted(0)
    {
        KeInitializeSpinLock(&m_DataLock);
        InitializeListHead(&m_Requests);
        InitializeListHead(&m_Frames);
        InitializeListHead(&m_Mappings);
    }

    ~CPinWavePci();

    NTSTATUS Initialize(_In_ PMINIPORTWAVEPCI Miniport, _In_ PKSDATAFORMAT Format);

    VOID Service()
    {
        m_Stream->Service();
    }

    PUNKNOWN MinorTarget() const
    {
        return m_Stream.Get();
    }

    NTSTATUS GetPosition(_Out_ PKSAUDIO_POSITION Position);
    NTSTATUS GetFraming(_In_ PIRP Irp, _Out_ PKSALLOCATOR_FRAMING Framing);
    NTSTATUS Stream(_In_ PIRP Irp);
    VOID Flush();

    /* For the miniport driver, through the stream object */
    NTSTATUS TakeMapping(_In_ PVOID Tag, _Out_ PPHYSICAL_ADDRESS PhysicalAddress, _Out_ PVOID *VirtualAddress, _Out_ PULONG ByteCount, _Out_ PULONG Flags);
    NTSTATUS GiveMapping(_In_ PVOID Tag);
    NTSTATUS EndPacket();

    VOID SetPreFetch(_In_ ULONG Offset)
    {
        m_PreFetch = Offset;
    }
};

STDMETHODIMP_(NTSTATUS)
CPortWavePciStream::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (IsEqualGUIDAligned(InterfaceId, IID_IPreFetchOffset))
    {
        *Interface = static_cast<IPreFetchOffset *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    return PcpQueryInterface<IPortWavePciStream>(this, IID_IPortWavePciStream, InterfaceId, Interface);
}

STDMETHODIMP_(NTSTATUS)
CPortWavePciStream::GetMapping(
    _In_ PVOID Tag,
    _Out_ PPHYSICAL_ADDRESS PhysicalAddress,
    _Out_ PVOID *VirtualAddress,
    _Out_ PULONG ByteCount,
    _Out_ PULONG Flags)
{
    return m_Pin->TakeMapping(Tag, PhysicalAddress, VirtualAddress, ByteCount, Flags);
}

STDMETHODIMP_(NTSTATUS)
CPortWavePciStream::ReleaseMapping(
    _In_ PVOID Tag)
{
    return m_Pin->GiveMapping(Tag);
}

STDMETHODIMP_(NTSTATUS)
CPortWavePciStream::TerminatePacket()
{
    return m_Pin->EndPacket();
}

STDMETHODIMP_(VOID)
CPortWavePciStream::SetPreFetchOffset(
    _In_ ULONG PreFetchOffset)
{
    m_Pin->SetPreFetch(PreFetchOffset);
}

NTSTATUS
CPinWavePci::Initialize(
    _In_ PMINIPORTWAVEPCI Miniport,
    _In_ PKSDATAFORMAT Format)
{
    PSERVICEGROUP Group = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    m_PortStream.Set(new(NonPagedPoolNx, PCP_TAG) CPortWavePciStream(this));
    if (!m_PortStream)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = Miniport->NewStream(m_Stream.Out(), NULL, NonPagedPoolNx, m_PortStream.Get(), m_PinId, m_Capture, Format, m_Channel.Out(), &Group);
    if (!NT_SUCCESS(Status))
    {
        (VOID)m_Stream.Detach();
        (VOID)m_Channel.Detach();
        return Status;
    }
    return m_Member.Join(Group, this);
}

CPinWavePci::~CPinWavePci()
{
    PAGED_CODE();
    m_Member.Leave();
    if (m_Stream)
        Flush();
    ASSERT(IsListEmpty(&m_Requests));
    ASSERT(IsListEmpty(&m_Frames));
    ASSERT(IsListEmpty(&m_Mappings));
}

VOID
CPinWavePci::FreeRequest(
    _In_ _Post_invalid_ PPCI_REQUEST Request)
{
    PDMA_ADAPTER Adapter = reinterpret_cast<PDMA_ADAPTER>(m_Channel->GetAdapterObject());
    KIRQL OldIrql;
    ULONG i;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (i = 0; i < Request->FramesCount; i++)
    {
        if (Request->Frames[i].List != NULL)
            Adapter->DmaOperations->PutScatterGatherList(Adapter, Request->Frames[i].List, !m_Capture);
    }
    KeLowerIrql(OldIrql);
    ExFreePoolWithTag(Request, PCP_TAG);
}

/* The lock is not held: a completed request can bring the next one at once */
VOID
CPinWavePci::CompleteRequests(
    _Inout_ PLIST_ENTRY Done)
{
    PPCI_REQUEST Request;
    NTSTATUS Status;
    PIRP Irp;

    while (!IsListEmpty(Done))
    {
        Request = CONTAINING_RECORD(RemoveHeadList(Done), PCI_REQUEST, ListEntry);
        Irp = Request->Irp;
        Status = Request->Status;
        FreeRequest(Request);
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = m_Capture && NT_SUCCESS(Status) ? PcpOutputLength(Irp) : 0;
        IoCompleteRequest(Irp, IO_SOUND_INCREMENT);
    }
}

/* Called with the lock */
VOID
CPinWavePci::EndFrame(
    _In_ PPCI_FRAME Frame,
    _Inout_ PLIST_ENTRY Done)
{
    PPCI_REQUEST Request = Frame->Request;

    ASSERT(Frame->Released == Frame->Taken);
    if (m_Capture)
        Frame->Header->DataUsed = Frame->TakenBytes;
    ASSERT(Request->FramesLeft != 0);
    if (--Request->FramesLeft != 0)
        return;

    /* A request that is being canceled is finished by its cancel routine */
    if (IoSetCancelRoutine(Request->Irp, NULL) == NULL)
        return;
    RemoveEntryList(&Request->ListEntry);
    InsertTailList(Done, &Request->ListEntry);
}

NTSTATUS
CPinWavePci::TakeMapping(
    _In_ PVOID Tag,
    _Out_ PPHYSICAL_ADDRESS PhysicalAddress,
    _Out_ PVOID *VirtualAddress,
    _Out_ PULONG ByteCount,
    _Out_ PULONG Flags)
{
    PPCI_MAPPING Mapping;
    PPCI_FRAME Frame;
    ULONG Length;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    PhysicalAddress->QuadPart = 0;
    *VirtualAddress = NULL;
    *ByteCount = *Flags = 0;
    Mapping = static_cast<PPCI_MAPPING>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Mapping), PCP_TAG));
    if (Mapping == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    {
        CLockGuard Guard(&m_DataLock);

        if (!IsListEmpty(&m_Frames))
        {
            Frame = CONTAINING_RECORD(m_Frames.Flink, PCI_FRAME, ListEntry);
            if (Frame->List != NULL)
            {
                ASSERT(Frame->Taken < Frame->List->NumberOfElements);
                Length = min(Frame->List->Elements[Frame->Taken].Length, Frame->Length - Frame->TakenBytes);
                *PhysicalAddress = Frame->List->Elements[Frame->Taken].Address;
                *VirtualAddress = Frame->Data + Frame->TakenBytes;
                *ByteCount = Length;
                Frame->Taken++;
                Frame->TakenBytes += Length;
                if (Frame->Taken == Frame->List->NumberOfElements || Frame->TakenBytes == Frame->Length)
                {
                    *Flags = TRUE;
                    Frame->Ended = TRUE;
                    RemoveEntryList(&Frame->ListEntry);
                }
                Mapping->Tag = Tag;
                Mapping->Frame = Frame;
                InsertTailList(&m_Mappings, &Mapping->ListEntry);
                return STATUS_SUCCESS;
            }
        }
        m_Waiting = TRUE;
    }
    ExFreePoolWithTag(Mapping, PCP_TAG);
    return STATUS_NOT_FOUND;
}

NTSTATUS
CPinWavePci::GiveMapping(
    _In_ PVOID Tag)
{
    PPCI_MAPPING Mapping = NULL;
    PLIST_ENTRY Current;
    LIST_ENTRY Done;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    InitializeListHead(&Done);
    {
        CLockGuard Guard(&m_DataLock);

        for (Current = m_Mappings.Flink; Current != &m_Mappings && Mapping == NULL; Current = Current->Flink)
        {
            if (CONTAINING_RECORD(Current, PCI_MAPPING, ListEntry)->Tag == Tag)
                Mapping = CONTAINING_RECORD(Current, PCI_MAPPING, ListEntry);
        }
        if (Mapping == NULL)
            return STATUS_NOT_FOUND;
        RemoveEntryList(&Mapping->ListEntry);
        Mapping->Frame->Released++;
        if (Mapping->Frame->Ended && Mapping->Frame->Released == Mapping->Frame->Taken)
            EndFrame(Mapping->Frame, &Done);
    }
    ExFreePoolWithTag(Mapping, PCP_TAG);
    CompleteRequests(&Done);
    return STATUS_SUCCESS;
}

/* A recording that ends in the middle of a frame leaves the rest of it empty */
NTSTATUS
CPinWavePci::EndPacket()
{
    PPCI_FRAME Frame;
    LIST_ENTRY Done;

    InitializeListHead(&Done);
    {
        CLockGuard Guard(&m_DataLock);

        if (IsListEmpty(&m_Frames))
            return STATUS_SUCCESS;
        Frame = CONTAINING_RECORD(m_Frames.Flink, PCI_FRAME, ListEntry);
        if (Frame->Taken == 0)
            return STATUS_SUCCESS;
        Frame->Ended = TRUE;
        RemoveEntryList(&Frame->ListEntry);
        if (Frame->Released == Frame->Taken)
            EndFrame(Frame, &Done);
    }
    CompleteRequests(&Done);
    return STATUS_SUCCESS;
}

/* Takes back what the device has of one request, or of all of them, and finishes these requests */
VOID
CPinWavePci::Revoke(
    _In_opt_ PPCI_REQUEST Only,
    _In_ NTSTATUS Status)
{
    PVOID First = NULL, Last = NULL;
    PLIST_ENTRY Current, Next;
    LIST_ENTRY Done, Revoked;
    PPCI_REQUEST Request;
    PPCI_MAPPING Mapping;
    ULONG Count, i;
    BOOLEAN Any = FALSE;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    InitializeListHead(&Done);
    InitializeListHead(&Revoked);
    {
        CLockGuard Guard(&m_DataLock);

        for (Current = m_Mappings.Flink; Current != &m_Mappings; Current = Next)
        {
            Next = Current->Flink;
            Mapping = CONTAINING_RECORD(Current, PCI_MAPPING, ListEntry);
            if (Only != NULL && Mapping->Frame->Request != Only)
                continue;
            if (!Any)
                First = Mapping->Tag;
            Last = Mapping->Tag;
            Any = TRUE;
            RemoveEntryList(Current);
            InsertTailList(&Revoked, Current);
        }
        for (Current = m_Requests.Flink; Current != &m_Requests; Current = Next)
        {
            Next = Current->Flink;
            Request = CONTAINING_RECORD(Current, PCI_REQUEST, ListEntry);
            if (Only != NULL && Request != Only)
                continue;

            for (i = 0; i < Request->FramesCount; i++)
            {
                if (!Request->Frames[i].Ended)
                    RemoveEntryList(&Request->Frames[i].ListEntry);
                Request->Frames[i].Ended = TRUE;
            }
            if (Only == NULL && IoSetCancelRoutine(Request->Irp, NULL) == NULL)
                continue;
            Request->Status = Status;
            RemoveEntryList(Current);
            InsertTailList(&Done, Current);
        }
    }

    /* The device must not use the memory any more when the request is complete */
    if (Any)
        m_Stream->RevokeMappings(First, Last, &Count);
    while (!IsListEmpty(&Revoked))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Revoked), PCI_MAPPING, ListEntry), PCP_TAG);
    CompleteRequests(&Done);
}

VOID
NTAPI
CPinWavePci::Cancel(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    PCI_PIN_OF(Irp)->Revoke(PCI_REQUEST_OF(Irp), STATUS_CANCELLED);
}

VOID
CPinWavePci::Flush()
{
    PAGED_CODE();
    Revoke(NULL, STATUS_CANCELLED);
}

VOID
NTAPI
CPinWavePci::ListReady(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PIRP Irp,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ PVOID Context)
{
    PPCI_FRAME Frame = static_cast<PPCI_FRAME>(Context);
    PPCI_REQUEST Request = Frame->Request;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    ASSERT(ScatterGather->NumberOfElements != 0);
    Frame->List = ScatterGather;
    if (InterlockedDecrement(&Request->Building) == 0)
        KeSetEvent(&Request->Built, IO_NO_INCREMENT, FALSE);
}

NTSTATUS
CPinWavePci::Stream(
    _In_ PIRP Irp)
{
    BOOLEAN Write = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode == IOCTL_KS_WRITE_STREAM;
    PDMA_ADAPTER Adapter = reinterpret_cast<PDMA_ADAPTER>(m_Channel->GetAdapterObject());
    ULONG Length = PcpOutputLength(Irp), Count = 0, Offset, i;
    PKSSTREAM_HEADER Header;
    PPCI_REQUEST Request;
    BOOLEAN Waiting = FALSE, Late;
    ULONGLONG Bytes = 0;
    NTSTATUS Status;
    KIRQL OldIrql;
    PMDL Mdl;

    PAGED_CODE();
    if (Write == m_Capture)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (m_StreamState == KSSTATE_STOP && State() == KSSTATE_STOP)
        return STATUS_INVALID_DEVICE_STATE;
    Status = KsProbeStreamIrp(Irp, KSPROBE_ALLOCATEMDL | KSPROBE_PROBEANDLOCK | KSPROBE_SYSTEMADDRESS | (Write ? KSPROBE_STREAMWRITE : KSPROBE_STREAMREAD),
                              sizeof(KSSTREAM_HEADER));
    if (!NT_SUCCESS(Status) || Length == 0)
        return Status;
    for (Offset = 0; Offset < Length; Offset += Header->Size)
    {
        Header = reinterpret_cast<PKSSTREAM_HEADER>(static_cast<PUCHAR>(Irp->AssociatedIrp.SystemBuffer) + Offset);
        if ((Write ? Header->DataUsed : Header->FrameExtent) != 0)
            Count++;
    }
    Irp->IoStatus.Information = Write ? 0 : Length;
    if (Count == 0)
        return STATUS_SUCCESS;

    Request = static_cast<PPCI_REQUEST>(ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(PCI_REQUEST, Frames) + Count * sizeof(PCI_FRAME), PCP_TAG));
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Request, FIELD_OFFSET(PCI_REQUEST, Frames) + Count * sizeof(PCI_FRAME));
    Request->Irp = Irp;
    Request->FramesCount = Request->FramesLeft = Count;
    Mdl = Irp->MdlAddress;
    for (Offset = i = 0; Offset < Length; Offset += Header->Size)
    {
        Header = reinterpret_cast<PKSSTREAM_HEADER>(static_cast<PUCHAR>(Irp->AssociatedIrp.SystemBuffer) + Offset);
        if ((Write ? Header->DataUsed : Header->FrameExtent) == 0)
        {
            if (Header->FrameExtent != 0)
                Mdl = Mdl->Next;
            continue;
        }
        ASSERT(i < Count);
        ASSERT(Mdl != NULL);
        Request->Frames[i].Request = Request;
        Request->Frames[i].Header = Header;
        Request->Frames[i].Mdl = Mdl;
        Request->Frames[i].Length = Write ? Header->DataUsed : Header->FrameExtent;
        Request->Frames[i].Data = static_cast<PUCHAR>(MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute));
        Bytes += Request->Frames[i].Length;
        Mdl = Mdl->Next;
        i++;
    }
    ASSERT(i == Count);

    /* The addresses come at once unless the system is short of map registers; the count holds one more than there are frames */
    KeInitializeEvent(&Request->Built, NotificationEvent, FALSE);
    Request->Building = Count + 1;
    for (i = 0; i < Count && NT_SUCCESS(Status); i++)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        Status = Adapter->DmaOperations->GetScatterGatherList(Adapter, Port()->DeviceObject(), Request->Frames[i].Mdl, MmGetMdlVirtualAddress(Request->Frames[i].Mdl),
                                                              Request->Frames[i].Length, ListReady, &Request->Frames[i], Write);
        KeLowerIrql(OldIrql);
    }
    if (!NT_SUCCESS(Status))
        i--;
    if (InterlockedExchangeAdd(&Request->Building, -static_cast<LONG>(1 + Count - i)) != static_cast<LONG>(1 + Count - i))
        KeWaitForSingleObject(&Request->Built, Executive, KernelMode, FALSE, NULL);
    ASSERT(Request->Building == 0);
    if (!NT_SUCCESS(Status))
    {
        FreeRequest(Request);
        return Status;
    }

    PCI_REQUEST_OF(Irp) = Request;
    PCI_PIN_OF(Irp) = this;
    {
        CLockGuard Guard(&m_DataLock);

        Late = m_StreamState == KSSTATE_STOP;
        if (!Late)
        {
            IoMarkIrpPending(Irp);
            InsertTailList(&m_Requests, &Request->ListEntry);
            for (i = 0; i < Count; i++)
            {
                ASSERT(Request->Frames[i].List != NULL);
                InsertTailList(&m_Frames, &Request->Frames[i].ListEntry);
            }
            m_Submitted += Bytes;
            Waiting = m_Waiting;
            m_Waiting = FALSE;
            IoSetCancelRoutine(Irp, Cancel);
            if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL)
                Status = STATUS_CANCELLED;
        }
    }
    if (Late)
    {
        /* What comes while the pin stops is dropped */
        FreeRequest(Request);
        return STATUS_SUCCESS;
    }
    if (Status == STATUS_CANCELLED)
        Revoke(Request, STATUS_CANCELLED);
    else if (Waiting)
        m_Stream->MappingAvailable();
    return STATUS_PENDING;
}

NTSTATUS
CPinWavePci::SetStreamState(
    _In_ KSSTATE State)
{
    NTSTATUS Status;

    /* The device has to be done with the memory of the clients before it stops */
    if (State == KSSTATE_STOP)
        Flush();
    Status = m_Stream->SetState(State);
    if (State == KSSTATE_STOP)
    {
        ASSERT(IsListEmpty(&m_Mappings));
        ASSERT(IsListEmpty(&m_Frames));
        m_Submitted = 0;
        m_Waiting = FALSE;
    }
    return Status;
}

NTSTATUS
CPinWavePci::GetPosition(
    _Out_ PKSAUDIO_POSITION Position)
{
    ULONGLONG Play = 0;
    NTSTATUS Status;

    Status = m_Stream->GetPosition(&Play);
    if (!NT_SUCCESS(Status))
        return Status;
    {
        CLockGuard Guard(&m_DataLock);

        Position->PlayOffset = m_Capture ? Play : min(Play, m_Submitted);
        Position->WriteOffset = max(m_Submitted, Position->PlayOffset + m_PreFetch);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
CPinWavePci::GetFraming(
    _In_ PIRP Irp,
    _Out_ PKSALLOCATOR_FRAMING Framing)
{
    NTSTATUS Status;

    RtlZeroMemory(Framing, sizeof(*Framing));
    Status = m_Stream->GetAllocatorFraming(Framing);
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? sizeof(*Framing) : 0;
    return Status;
}

static
NTSTATUS
NTAPI
PcpFramingProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Request);
    return static_cast<CPinWavePci *>(PcpFile(Irp)->Pin)->GetFraming(Irp, static_cast<PKSALLOCATOR_FRAMING>(Data));
}

static const KSPROPERTY_ITEM PcpPciConnectionItems[] =
{
    DEFINE_KSPROPERTY_ITEM_CONNECTION_STATE(PcpConnectionProperty, PcpConnectionProperty),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_DATAFORMAT(PcpConnectionProperty, PcpConnectionProperty),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_PROPOSEDATAFORMAT(PcpConnectionProperty),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_ALLOCATORFRAMING(PcpFramingProperty)
};

static const KSPROPERTY_ITEM PcpPciAudioItems[] =
{
    { KSPROPERTY_AUDIO_POSITION, { PcpPositionProperty }, sizeof(KSPROPERTY), sizeof(KSAUDIO_POSITION), { NULL }, NULL, 0, NULL, NULL, 0 }
};

static const GUID PcpConnectionSet = { STATICGUIDOF(KSPROPSETID_Connection) };
static const GUID PcpAudioSet = { STATICGUIDOF(KSPROPSETID_Audio) };
static const GUID PcpContentSet = { STATICGUIDOF(KSPROPSETID_DrmAudioStream) };

static const KSPROPERTY_SET PcpPciSets[] =
{
    { &PcpConnectionSet, RTL_NUMBER_OF(PcpPciConnectionItems), PcpPciConnectionItems, 0, NULL },
    { &PcpAudioSet, RTL_NUMBER_OF(PcpPciAudioItems), PcpPciAudioItems, 0, NULL },
    { &PcpContentSet, RTL_NUMBER_OF(PcpContentItems), PcpContentItems, 0, NULL }
};

class CPortWavePci : public IPortWavePci, public CPortBase
{
private:
    CReference<IMiniportWavePci> m_WaveMiniport;
    CServiceMember<CPortWavePci> m_Member;

protected:
    NTSTATUS NewPin(_In_ ULONG PinId, _In_ PKSDATAFORMAT Format, _Outptr_ CPin **Pin);

    VOID GetPinSets(_Out_ PPCP_PROPERTY_SETS Sets) const
    {
        Sets->Count = RTL_NUMBER_OF(PcpPciSets);
        Sets->Sets = PcpPciSets;
    }

    BOOLEAN IsWavePort() const
    {
        return TRUE;
    }

public:
    DECLARE_STD_UNKNOWN();

    CPortWavePci(_In_opt_ PUNKNOWN OuterUnknown) : CPortBase(OuterUnknown)
    {
    }

    ~CPortWavePci()
    {
        m_Member.Leave();
    }

    VOID Service()
    {
        m_WaveMiniport->Service();
    }

    IMP_IPortWavePci;
};

IMPLEMENT_PORT_BASICS(CPortWavePci)

STDMETHODIMP_(NTSTATUS)
CPortWavePci::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!IsEqualGUIDAligned(InterfaceId, IID_IPort) && !IsEqualGUIDAligned(InterfaceId, IID_IPortWavePci))
        return QueryBase(InterfaceId, Interface);
    *Interface = static_cast<IPortWavePci *>(this);
    AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CPortWavePci::Init(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PUNKNOWN UnknownMiniport,
    _In_opt_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList)
{
    PSERVICEGROUP Group = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Irp);
    Status = m_WaveMiniport.Query(UnknownMiniport, IID_IMiniportWavePci);
    if (!NT_SUCCESS(Status))
    {
        (VOID)m_WaveMiniport.Detach();
        return Status;
    }
    m_DeviceObject = DeviceObject;
    Status = m_WaveMiniport->Init(UnknownAdapter, ResourceList, this, &Group);
    if (NT_SUCCESS(Status))
        Status = m_Member.Join(Group, this);
    if (NT_SUCCESS(Status))
        Status = FinishInit(DeviceObject, UnknownMiniport, m_WaveMiniport.Get());
    if (!NT_SUCCESS(Status))
    {
        m_Member.Leave();
        m_WaveMiniport.Clear();
    }
    return Status;
}

STDMETHODIMP_(VOID)
CPortWavePci::Notify(
    _In_ PSERVICEGROUP ServiceGroup)
{
    if (ServiceGroup != NULL)
        ServiceGroup->RequestService();
}

STDMETHODIMP_(NTSTATUS)
CPortWavePci::NewMasterDmaChannel(
    _Out_ PDMACHANNEL *DmaChannel,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ POOL_TYPE PoolType,
    _In_opt_ PRESOURCELIST ResourceList,
    _In_ BOOLEAN ScatterGather,
    _In_ BOOLEAN Dma32BitAddresses,
    _In_ BOOLEAN Dma64BitAddresses,
    _In_ BOOLEAN IgnoreCount,
    _In_ DMA_WIDTH DmaWidth,
    _In_ DMA_SPEED DmaSpeed,
    _In_ ULONG MaximumLength,
    _In_ ULONG DmaPort)
{
    DEVICE_DESCRIPTION Description;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(ResourceList);
    PcpDescribeMaster(&Description, ScatterGather, Dma32BitAddresses, Dma64BitAddresses, IgnoreCount, DmaWidth, DmaSpeed, MaximumLength, DmaPort);
    return PcNewDmaChannel(DmaChannel, OuterUnknown, PoolType, &Description, m_DeviceObject);
}

NTSTATUS
CPortWavePci::NewPin(
    _In_ ULONG PinId,
    _In_ PKSDATAFORMAT Format,
    _Outptr_ CPin **Pin)
{
    CPinWavePci *Object = new(NonPagedPoolNx, PCP_TAG) CPinWavePci(PinId, PinDescriptor(PinId)->DataFlow == KSPIN_DATAFLOW_OUT);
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
PcpNewPortWavePci(
    _Outptr_ PPORT *Port)
{
    CPortWavePci *Object = new(NonPagedPoolNx, PCP_TAG) CPortWavePci(NULL);

    return PcpReturnNew<CPortWavePci, IPort>(Object, STATUS_SUCCESS, Port);
}
