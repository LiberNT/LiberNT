/*
 * PROJECT:     LiberNT USB Audio Class 2 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sound streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio2.hpp"

/* A device that refuses this many transfers in a row has stopped working */
#define MAXIMUM_FAILURES 16

/* Larger buffers than this are not needed for anything */
#define MAXIMUM_BUFFER 0x1000000

#define MAXIMUM_EVENTS 4
#define HUNDRED_NANOSECONDS_PER_MILLISECOND 10000

/* Length of one transfer, and the number of them that the host controller has at a time. Short ones let programs work with short periods */
#define TRANSFER_MILLISECONDS 2
#define TRANSFERS 8
C_ASSERT(TRANSFERS <= UA_MAXIMUM_TRANSFERS);
#define ALL_TRANSFERS ((1UL << TRANSFERS) - 1)

/* The program and the driver share a ring. Whenever the device is through with a transfer, the next one takes a piece out of the ring or adds one to it, so the
   ring moves as steadily as the hardware position of a card does. The transfers that wait in between only add to the latency: a stream starts with silent ones */
class CWaveStream : public IMiniportWaveRTStreamNotification, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CWaveStream);
    ~CWaveStream();
    IMP_IMiniportWaveRTStream;
    IMP_IMiniportWaveRTStreamNotification;

    NTSTATUS Prepare(_In_ CFunction *Function, _In_ const UA_SETTING *Setting, _In_ ULONG Rate, _In_ PPORTWAVERTSTREAM PortStream);

private:
    static UA_COMPLETED Completed;
    ULONG TransferBytes() const { return m_Rate * TRANSFER_MILLISECONDS / 1000 * m_FrameBytes; }
    NTSTATUS AllocateRing(_In_ ULONG Parts, _In_ ULONG Requested, _Out_ PMDL *Mdl, _Out_ PULONG Size, _Out_ PULONG Offset, _Out_ MEMORY_CACHING_TYPE *CacheType);
    VOID FreeRing();
    VOID Start();
    VOID Pause();
    VOID Pump();
    VOID Serve(_Inout_ PUA_TRANSFER Transfer);
    VOID CopyRing(_Inout_updates_bytes_(Length) PUCHAR Data, _In_ ULONG Length);

    CFunction *m_Function;
    PPORTWAVERTSTREAM m_PortStream;
    const UA_SETTING *m_Setting;
    ULONG m_Rate;
    ULONG m_FrameBytes;
    BOOLEAN m_HoldsRate;
    KSSTATE m_State;
    PUA_PIPE m_Pipe;

    PMDL m_Mdl;
    PUCHAR m_Ring;
    ULONG m_RingBytes;
    /* The program is told whenever this much has moved; zero: it does not want to know */
    ULONG m_PartBytes;

    KSPIN_LOCK m_Lock;
    BOOLEAN m_Running;
    /* One processor at a time hands transfers out, in their order; a stop waits for it */
    BOOLEAN m_Pumping;
    KEVENT m_Quiet;
    ULONG m_Failures;
    /* Transfers that are not under way, one bit for each, the one whose turn it is, and how many still go without data */
    ULONG m_Free;
    ULONG m_Next;
    ULONG m_Silent;
    /* Bytes that have gone through the ring, and the size and time of the last piece */
    ULONGLONG m_Moved;
    ULONG m_Piece;
    LARGE_INTEGER m_PieceTime;
    ULONGLONG m_Reported;
    PKEVENT m_Events[MAXIMUM_EVENTS];
};

VOID
CWaveStream::CopyRing(
    _Inout_updates_bytes_(Length) PUCHAR Data,
    _In_ ULONG Length)
{
    ULONG Offset = static_cast<ULONG>(m_Moved % m_RingBytes), Count, i;
    const BOOLEAN Signed = m_Setting->Encoding == UaPcm && m_Setting->ContainerBytes == 1;

    while (Length != 0)
    {
        Count = min(Length, m_RingBytes - Offset);
        if (m_Setting->Input)
        {
            /* Samples of one byte are unsigned in Windows */
            for (i = 0; Signed && i < Count; i++)
                Data[i] ^= 0x80;
            RtlCopyMemory(m_Ring + Offset, Data, Count);
        }
        else
        {
            RtlCopyMemory(Data, m_Ring + Offset, Count);
            for (i = 0; Signed && i < Count; i++)
                Data[i] ^= 0x80;
        }
        Data += Count;
        Length -= Count;
        Offset = 0;
    }
}

/* Moves one piece between the ring and a transfer. Only the one who pumps comes here */
VOID
CWaveStream::Serve(
    _Inout_ PUA_TRANSFER Transfer)
{
    ULONGLONG Parts;
    KIRQL OldIrql;
    ULONG i;

    if (!m_Setting->Input)
        UaPrepareTransfer(Transfer);
    if (m_Silent != 0)
    {
        m_Silent--;
        if (!m_Setting->Input)
            RtlFillMemory(Transfer->Buffer, Transfer->Bytes, m_Setting->Encoding == UaPcm8 ? 0x80 : 0);
        return;
    }
    ASSERT(Transfer->Bytes % m_FrameBytes == 0);
    CopyRing(Transfer->Buffer, Transfer->Bytes);

    KeAcquireSpinLock(&m_Lock, &OldIrql);
    Parts = m_PartBytes != 0 ? m_Moved / m_PartBytes : 0;
    m_Moved += Transfer->Bytes;
    m_Piece = Transfer->Bytes;
    m_PieceTime = KeQueryPerformanceCounter(NULL);
    for (i = 0; m_PartBytes != 0 && m_Moved / m_PartBytes != Parts && i < MAXIMUM_EVENTS; i++)
    {
        if (m_Events[i] != NULL)
            KeSetEvent(m_Events[i], EVENT_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&m_Lock, OldIrql);
}

VOID
CWaveStream::Pump()
{
    PUA_TRANSFER Transfer;
    KIRQL OldIrql;

    KeAcquireSpinLock(&m_Lock, &OldIrql);
    if (m_Pumping)
    {
        /* The one who is at it sees the new transfer before it leaves */
        KeReleaseSpinLock(&m_Lock, OldIrql);
        return;
    }
    m_Pumping = TRUE;
    KeClearEvent(&m_Quiet);
    while (m_Running && m_Failures < MAXIMUM_FAILURES && (m_Free & (1UL << m_Next)))
    {
        Transfer = &m_Pipe->Transfers[m_Next];
        m_Free &= ~(1UL << m_Next);
        m_Next = (m_Next + 1) % TRANSFERS;
        KeReleaseSpinLock(&m_Lock, OldIrql);
        Serve(Transfer);
        if (!UaSubmitTransfer(Transfer))
        {
            KeAcquireSpinLock(&m_Lock, &OldIrql);
            m_Free |= 1UL << (Transfer - m_Pipe->Transfers);
            break;
        }
        KeAcquireSpinLock(&m_Lock, &OldIrql);
    }
    m_Pumping = FALSE;
    KeSetEvent(&m_Quiet, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&m_Lock, OldIrql);
}

VOID
CWaveStream::Completed(
    _In_ PVOID Context,
    _In_ PUA_TRANSFER Transfer)
{
    CWaveStream *Stream = static_cast<CWaveStream *>(Context);
    const ULONG Index = static_cast<ULONG>(Transfer - Transfer->Pipe->Transfers);
    KIRQL OldIrql;

    ASSERT(Index < TRANSFERS);
    KeAcquireSpinLock(&Stream->m_Lock, &OldIrql);
    ASSERT(!(Stream->m_Free & (1UL << Index)));
    Stream->m_Free |= 1UL << Index;
    Stream->m_Failures = NT_SUCCESS(Transfer->Status) ? 0 : Stream->m_Failures + 1;
    KeReleaseSpinLock(&Stream->m_Lock, OldIrql);
    Stream->Pump();
}

/* The position goes on evenly while the next piece of the ring waits for its transfer. It enters a part of the ring together with the signal for this part and
   never earlier, because the program takes a part that the position has left for free */
STDMETHODIMP_(NTSTATUS)
CWaveStream::GetPosition(
    _Out_ PKSAUDIO_POSITION Position)
{
    LARGE_INTEGER Frequency, Now;
    ULONGLONG Reached, Limit;
    KIRQL OldIrql;

    KeAcquireSpinLock(&m_Lock, &OldIrql);
    Now = KeQueryPerformanceCounter(&Frequency);
    Reached = m_Moved;
    if (!m_Setting->Input && m_Running && m_Piece != 0)
    {
        Limit = m_Moved + m_Piece;
        if (m_PartBytes != 0)
            Limit = min(Limit, (m_Moved / m_PartBytes + 1) * m_PartBytes);
        Reached += static_cast<ULONGLONG>(Now.QuadPart - m_PieceTime.QuadPart) * m_Rate / static_cast<ULONGLONG>(Frequency.QuadPart) * m_FrameBytes;
        Reached = min(Reached, Limit - m_FrameBytes);
    }
    m_Reported = max(m_Reported, Reached);
    Reached = m_Reported;
    KeReleaseSpinLock(&m_Lock, OldIrql);
    Position->PlayOffset = m_RingBytes != 0 ? Reached % m_RingBytes : 0;
    Position->WriteOffset = Position->PlayOffset;
    return STATUS_SUCCESS;
}

#pragma code_seg("PAGE")

STDMETHODIMP
CWaveStream::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Object)
{
    PAGED_CODE();
    if (IsEqualGUIDAligned(InterfaceId, IID_IUnknown))
        *Object = static_cast<PUNKNOWN>(static_cast<PMINIPORTWAVERTSTREAMNOTIFICATION>(this));
    else if (IsEqualGUIDAligned(InterfaceId, IID_IMiniportWaveRTStream))
        *Object = static_cast<PMINIPORTWAVERTSTREAM>(this);
    else if (IsEqualGUIDAligned(InterfaceId, IID_IMiniportWaveRTStreamNotification))
        *Object = static_cast<PMINIPORTWAVERTSTREAMNOTIFICATION>(this);
    else
        *Object = NULL;
    if (*Object == NULL)
        return STATUS_INVALID_PARAMETER;
    static_cast<PUNKNOWN>(*Object)->AddRef();
    return STATUS_SUCCESS;
}

CWaveStream::~CWaveStream()
{
    PAGED_CODE();
    if (m_Setting != NULL)
        SetState(KSSTATE_STOP);
    FreeRing();
    if (m_HoldsRate)
        m_Function->ReleaseRate();
    if (m_PortStream != NULL)
        m_PortStream->Release();
    if (m_Function != NULL)
        m_Function->Release();
}

NTSTATUS
CWaveStream::Prepare(
    _In_ CFunction *Function,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate,
    _In_ PPORTWAVERTSTREAM PortStream)
{
    NTSTATUS Status;

    PAGED_CODE();
    m_Function = Function;
    m_Function->AddRef();
    m_PortStream = PortStream;
    m_PortStream->AddRef();
    m_Setting = Setting;
    m_Rate = Rate;
    m_FrameBytes = static_cast<ULONG>(Setting->Channels) * Setting->ContainerBytes;
    m_State = KSSTATE_STOP;
    m_Free = ALL_TRANSFERS;
    KeInitializeSpinLock(&m_Lock);
    KeInitializeEvent(&m_Quiet, NotificationEvent, TRUE);
    Status = m_Function->HoldRate(Rate);
    m_HoldsRate = NT_SUCCESS(Status);
    return Status;
}

STDMETHODIMP_(NTSTATUS)
CWaveStream::SetFormat(
    _In_ PKSDATAFORMAT DataFormat)
{
    UNREFERENCED_PARAMETER(DataFormat);
    PAGED_CODE();

    /* TODO: change the format of a stream that exists; programs open a new one */
    return STATUS_NOT_SUPPORTED;
}

/* Every part of the ring lasts longer than one transfer, so that the program always has time for the part that is not in use */
NTSTATUS
CWaveStream::AllocateRing(
    _In_ ULONG Parts,
    _In_ ULONG Requested,
    _Out_ PMDL *Mdl,
    _Out_ PULONG Size,
    _Out_ PULONG Offset,
    _Out_ MEMORY_CACHING_TYPE *CacheType)
{
    const ULONG Pieces = max(Parts, 2UL), Smallest = TransferBytes() + 8 * m_FrameBytes;
    PHYSICAL_ADDRESS Highest;
    ULONG Piece;

    PAGED_CODE();
    *Mdl = NULL;
    *Size = 0;
    *Offset = 0;
    *CacheType = MmCached;
    if (m_Mdl != NULL || m_State != KSSTATE_STOP)
        return STATUS_INVALID_DEVICE_STATE;
    if (Requested > MAXIMUM_BUFFER)
        return STATUS_INVALID_PARAMETER;
    Piece = max(Requested / Pieces, Smallest);
    Piece -= Piece % m_FrameBytes;
    ASSERT(Piece != 0);
    Highest.QuadPart = -1;
    m_Mdl = m_PortStream->AllocatePagesForMdl(Highest, Pieces * Piece);
    if (m_Mdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (MmGetMdlByteCount(m_Mdl) >= Pieces * Piece)
        m_Ring = static_cast<PUCHAR>(m_PortStream->MapAllocatedPages(m_Mdl, MmCached));
    if (m_Ring == NULL)
    {
        FreeRing();
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    m_RingBytes = Pieces * Piece;
    m_PartBytes = Parts != 0 ? m_RingBytes / Parts : 0;
    RtlFillMemory(m_Ring, m_RingBytes, m_Setting->ContainerBytes == 1 ? 0x80 : 0);
    *Mdl = m_Mdl;
    *Size = m_RingBytes;
    return STATUS_SUCCESS;
}

VOID
CWaveStream::FreeRing()
{
    PAGED_CODE();
    ASSERT(m_State == KSSTATE_STOP);
    if (m_Ring != NULL)
        m_PortStream->UnmapAllocatedPages(m_Ring, m_Mdl);
    if (m_Mdl != NULL)
        m_PortStream->FreePagesFromMdl(m_Mdl);
    m_Ring = NULL;
    m_Mdl = NULL;
    m_RingBytes = 0;
    m_PartBytes = 0;
}

STDMETHODIMP_(NTSTATUS)
CWaveStream::AllocateAudioBuffer(
    _In_ ULONG RequestedSize,
    _Out_ PMDL *AudioBufferMdl,
    _Out_ ULONG *ActualSize,
    _Out_ ULONG *OffsetFromFirstPage,
    _Out_ MEMORY_CACHING_TYPE *CacheType)
{
    PAGED_CODE();
    return AllocateRing(0, RequestedSize, AudioBufferMdl, ActualSize, OffsetFromFirstPage, CacheType);
}

STDMETHODIMP_(VOID)
CWaveStream::FreeAudioBuffer(
    _In_opt_ PMDL AudioBufferMdl,
    _In_ ULONG BufferSize)
{
    UNREFERENCED_PARAMETER(BufferSize);
    PAGED_CODE();
    ASSERT(AudioBufferMdl == m_Mdl);
    FreeRing();
}

STDMETHODIMP_(NTSTATUS)
CWaveStream::AllocateBufferWithNotification(
    _In_ ULONG NotificationCount,
    _In_ ULONG RequestedSize,
    _Out_ PMDL *AudioBufferMdl,
    _Out_ ULONG *ActualSize,
    _Out_ ULONG *OffsetFromFirstPage,
    _Out_ MEMORY_CACHING_TYPE *CacheType)
{
    PAGED_CODE();
    if (NotificationCount != 1 && NotificationCount != 2)
        return STATUS_INVALID_PARAMETER;
    return AllocateRing(NotificationCount, RequestedSize, AudioBufferMdl, ActualSize, OffsetFromFirstPage, CacheType);
}

STDMETHODIMP_(VOID)
CWaveStream::FreeBufferWithNotification(
    _In_ PMDL AudioBufferMdl,
    _In_ ULONG BufferSize)
{
    UNREFERENCED_PARAMETER(BufferSize);
    PAGED_CODE();
    ASSERT(AudioBufferMdl == m_Mdl);
    FreeRing();
}

STDMETHODIMP_(VOID)
CWaveStream::GetHWLatency(
    _Out_ KSRTAUDIO_HWLATENCY *Latency)
{
    PAGED_CODE();

    /* One transfer takes data out of the ring while the others are on their way to the device */
    Latency->FifoSize = TransferBytes();
    Latency->ChipsetDelay = m_Setting->Input ? 0 : (TRANSFERS - 1) * TRANSFER_MILLISECONDS * HUNDRED_NANOSECONDS_PER_MILLISECOND;
    Latency->CodecDelay = 0;
}

/* A USB device has no registers that a program could read */
STDMETHODIMP_(NTSTATUS)
CWaveStream::GetPositionRegister(
    _Out_ KSRTAUDIO_HWREGISTER *Register)
{
    UNREFERENCED_PARAMETER(Register);
    PAGED_CODE();
    return STATUS_NOT_SUPPORTED;
}

STDMETHODIMP_(NTSTATUS)
CWaveStream::GetClockRegister(
    _Out_ KSRTAUDIO_HWREGISTER *Register)
{
    UNREFERENCED_PARAMETER(Register);
    PAGED_CODE();
    return STATUS_NOT_SUPPORTED;
}

#pragma code_seg()

/* The lock keeps these two resident */
STDMETHODIMP_(NTSTATUS)
CWaveStream::RegisterNotificationEvent(
    _In_ PKEVENT NotificationEvent)
{
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;
    KIRQL OldIrql;
    ULONG i;

    KeAcquireSpinLock(&m_Lock, &OldIrql);
    for (i = 0; i < MAXIMUM_EVENTS && !NT_SUCCESS(Status); i++)
    {
        if (m_Events[i] != NULL)
            continue;
        m_Events[i] = NotificationEvent;
        Status = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&m_Lock, OldIrql);
    return Status;
}

STDMETHODIMP_(NTSTATUS)
CWaveStream::UnregisterNotificationEvent(
    _In_ PKEVENT NotificationEvent)
{
    NTSTATUS Status = STATUS_NOT_FOUND;
    KIRQL OldIrql;
    ULONG i;

    KeAcquireSpinLock(&m_Lock, &OldIrql);
    for (i = 0; i < MAXIMUM_EVENTS && !NT_SUCCESS(Status); i++)
    {
        if (m_Events[i] != NotificationEvent)
            continue;
        m_Events[i] = NULL;
        Status = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&m_Lock, OldIrql);
    return Status;
}

VOID
CWaveStream::Start()
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&m_Lock, &OldIrql);
    ASSERT(!m_Running);
    ASSERT(!m_Pumping);
    ASSERT(m_Free == ALL_TRANSFERS);
    m_Next = 0;
    m_Silent = m_Setting->Input ? TRANSFERS : TRANSFERS - 1;
    m_Failures = 0;
    m_Piece = 0;
    m_PieceTime = KeQueryPerformanceCounter(NULL);
    m_Running = TRUE;
    KeReleaseSpinLock(&m_Lock, OldIrql);
    UaStartPipe(m_Pipe);
    Pump();
}

VOID
CWaveStream::Pause()
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&m_Lock, &OldIrql);
    m_Running = FALSE;
    KeReleaseSpinLock(&m_Lock, OldIrql);
    KeWaitForSingleObject(&m_Quiet, Executive, KernelMode, FALSE, NULL);

    /* What the device has been given is played to its end */
    UaStopPipe(m_Pipe, m_Setting->Input);
    ASSERT(m_Free == ALL_TRANSFERS);
}

STDMETHODIMP_(NTSTATUS)
CWaveStream::SetState(
    _In_ KSSTATE State)
{
    NTSTATUS Status;
    KIRQL OldIrql;

    if (State == m_State)
        return STATUS_SUCCESS;
    if (State != KSSTATE_STOP && m_Mdl == NULL)
        return STATUS_INVALID_DEVICE_STATE;
    if (m_State == KSSTATE_RUN)
        Pause();
    if (State == KSSTATE_STOP && m_Pipe != NULL)
    {
        UaClosePipe(m_Pipe);
        m_Pipe = NULL;
        KeAcquireSpinLock(&m_Lock, &OldIrql);
        m_Moved = 0;
        m_Reported = 0;
        m_Piece = 0;
        KeReleaseSpinLock(&m_Lock, OldIrql);
    }
    if (State != KSSTATE_STOP && m_Pipe == NULL)
    {
        Status = UaOpenPipe(m_Function->Usb(), m_Setting, m_Rate, TRANSFERS, TRANSFER_MILLISECONDS, Completed, this, &m_Pipe);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    m_State = State;
    if (State == KSSTATE_RUN)
        Start();
    return STATUS_SUCCESS;
}

NTSTATUS
CreateWaveStream(
    _In_ CFunction *Function,
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate,
    _In_ PPORTWAVERTSTREAM PortStream,
    _Outptr_ PMINIPORTWAVERTSTREAM *Stream)
{
    CWaveStream *NewStream;
    NTSTATUS Status;

    *Stream = NULL;
    NewStream = new (NonPagedPoolNx, UA_TAG) CWaveStream(NULL);
    if (NewStream == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    NewStream->AddRef();
    Status = NewStream->Prepare(Function, Setting, Rate, PortStream);
    if (!NT_SUCCESS(Status))
    {
        NewStream->Release();
        return Status;
    }
    *Stream = static_cast<PMINIPORTWAVERTSTREAM>(static_cast<PMINIPORTWAVERTSTREAMNOTIFICATION>(NewStream));
    return STATUS_SUCCESS;
}
