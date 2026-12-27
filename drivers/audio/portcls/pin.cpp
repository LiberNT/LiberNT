/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The part of a stream that does not depend on the kind of port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

CPin::CPin(
    _In_ ULONG PinId,
    _In_ BOOLEAN Capture)
    : m_FilterFile(NULL), m_State(KSSTATE_STOP), m_PinId(PinId), m_Capture(Capture), m_StreamState(KSSTATE_STOP), m_Format(NULL)
{
    RtlZeroMemory(&m_File, sizeof(m_File));
    InitializeListHead(&m_ListEntry);
    ExInitializeFastMutex(&m_Mutex);
}

CPin::~CPin()
{
    ASSERT(m_State == KSSTATE_STOP);
    if (m_Format != NULL)
        ExFreePoolWithTag(m_Format, PCP_TAG);
}

VOID
CPin::Lock()
{
    PcpLock(&m_Mutex);
}

VOID
CPin::Unlock()
{
    PcpUnlock(&m_Mutex);
}

/* A miniport driver sees every state on the way; on the way down nothing can hold the stream up */
NTSTATUS
CPin::MoveStream(
    _In_ KSSTATE Target)
{
    BOOLEAN Up;
    KSSTATE Next;
    NTSTATUS Status;

    while (m_StreamState != Target)
    {
        Up = Target > m_StreamState;
        Next = static_cast<KSSTATE>(Up ? m_StreamState + 1 : m_StreamState - 1);

        /* On the way down the state comes first: what is sent while the pin stops must not wait in it for ever */
        if (!Up)
        {
            m_StreamState = Next;
            KeMemoryBarrier();
        }
        Status = SetStreamState(Next);
        if (!NT_SUCCESS(Status) && Up)
            return Status;
        m_StreamState = Next;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
CPin::SetState(
    _In_ KSSTATE State)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    if (State < KSSTATE_STOP || State > KSSTATE_RUN)
        return STATUS_INVALID_PARAMETER;
    Lock();
    if (State > m_State && Port()->IsStopped())
        Status = STATUS_DEVICE_NOT_READY;
    else if (Port()->IsSuspended())
        Status = MoveStream(min(State, m_StreamState));
    else
        Status = MoveStream(State);
    if (NT_SUCCESS(Status))
        m_State = State;
    else
        MoveStream(min(m_State, m_StreamState));
    Unlock();
    return Status;
}

/* A stream that plays is held where it is, and goes on when the device is back */
VOID
CPin::Suspend()
{
    Lock();
    MoveStream(min(m_StreamState, KSSTATE_PAUSE));
    Unlock();
}

VOID
CPin::Resume()
{
    Lock();
    if (!Port()->IsStopped())
        MoveStream(m_State);
    Unlock();
}

NTSTATUS
PcpCopyFormat(
    _In_reads_bytes_(Length) const KSDATAFORMAT *Format,
    _In_ ULONG Length,
    _Outptr_ PKSDATAFORMAT *Copy)
{
    *Copy = NULL;
    if (Length < sizeof(*Format) || Format->FormatSize < sizeof(*Format) || Format->FormatSize > Length)
        return STATUS_INVALID_PARAMETER;
    *Copy = static_cast<PKSDATAFORMAT>(ExAllocatePoolWithTag(NonPagedPoolNx, Format->FormatSize, PCP_TAG));
    if (*Copy == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*Copy, Format, Format->FormatSize);
    return STATUS_SUCCESS;
}

NTSTATUS
CPin::SetFormat(
    _In_reads_bytes_(Length) PKSDATAFORMAT Format,
    _In_ ULONG Length)
{
    PKSDATAFORMAT Copy;
    NTSTATUS Status;

    PAGED_CODE();
    Status = PcpCopyFormat(Format, Length, &Copy);
    if (!NT_SUCCESS(Status))
        return Status;
    Lock();
    Status = SetStreamFormat(Copy);
    if (NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(m_Format, PCP_TAG);
        m_Format = Copy;
    }
    Unlock();
    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Copy, PCP_TAG);
    return Status;
}

NTSTATUS
CPin::GetFormat(
    _In_ PIRP Irp,
    _Out_opt_ PVOID Data)
{
    NTSTATUS Status;

    PAGED_CODE();
    Lock();
    Status = PcpReturnData(Irp, Data, m_Format, m_Format->FormatSize);
    Unlock();
    return Status;
}

NTSTATUS
CPin::SetContentId(
    _In_ const KSDRMAUDIOSTREAM_CONTENTID *Content)
{
    CReference<IDrmAudioStream> Stream;
    NTSTATUS Status;

    PAGED_CODE();
    Status = Stream.Query(MinorTarget(), IID_IDrmAudioStream);
    if (!NT_SUCCESS(Status))
    {
        (VOID)Stream.Detach();
        return STATUS_NOT_IMPLEMENTED;
    }
    return Stream->SetContentId(Content->ContentId, &Content->DrmRights);
}

NTSTATUS
NTAPI
PcpConnectionProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    BOOLEAN Get = (Request->Flags & KSPROPERTY_TYPE_GET) != 0;
    CPin *Pin = PcpFile(Irp)->Pin;

    PAGED_CODE();
    ASSERT(Pin != NULL);
    switch (Request->Id)
    {
        case KSPROPERTY_CONNECTION_STATE:
            if (!Get)
                return Pin->SetState(*static_cast<PKSSTATE>(Data));
            *static_cast<PKSSTATE>(Data) = Pin->State();
            Irp->IoStatus.Information = sizeof(KSSTATE);
            return STATUS_SUCCESS;

        case KSPROPERTY_CONNECTION_DATAFORMAT:
            return Get ? Pin->GetFormat(Irp, Data) : Pin->SetFormat(static_cast<PKSDATAFORMAT>(Data), PcpOutputLength(Irp));

        case KSPROPERTY_CONNECTION_PROPOSEDATAFORMAT:
            return Pin->Port()->CheckFormat(Pin->PinId(), static_cast<PKSDATAFORMAT>(Data), PcpOutputLength(Irp));
    }
    return STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
PcpPositionProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    CPin *Pin = PcpFile(Irp)->Pin;
    NTSTATUS Status;

    if ((Request->Flags & KSPROPERTY_TYPE_SET) != 0)
        return Pin->SetPosition(static_cast<PKSAUDIO_POSITION>(Data));
    Status = Pin->GetPosition(static_cast<PKSAUDIO_POSITION>(Data));
    if (NT_SUCCESS(Status))
        Irp->IoStatus.Information = sizeof(KSAUDIO_POSITION);
    return Status;
}

NTSTATUS
NTAPI
PcpContentProperty(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);
    if (Irp->RequestorMode != KernelMode)
        return STATUS_INVALID_DEVICE_REQUEST;
    return PcpFile(Irp)->Pin->SetContentId(static_cast<const KSDRMAUDIOSTREAM_CONTENTID *>(Data));
}

const KSPROPERTY_ITEM PcpConnectionItems[3] =
{
    DEFINE_KSPROPERTY_ITEM_CONNECTION_STATE(PcpConnectionProperty, PcpConnectionProperty),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_DATAFORMAT(PcpConnectionProperty, PcpConnectionProperty),
    DEFINE_KSPROPERTY_ITEM_CONNECTION_PROPOSEDATAFORMAT(PcpConnectionProperty)
};

const KSPROPERTY_ITEM PcpContentItems[1] =
{
    { KSPROPERTY_DRMAUDIOSTREAM_CONTENTID, { NULL }, sizeof(KSP_DRMAUDIOSTREAM_CONTENTID), sizeof(KSDRMAUDIOSTREAM_CONTENTID), { PcpContentProperty },
      NULL, 0, NULL, NULL, 0 }
};
