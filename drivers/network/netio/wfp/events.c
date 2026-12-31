/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the last connections that a WFP filter dropped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wfp.h"

typedef struct _WFP_NET_EVENT_SLOT
{
    WFP_IOCTL_NET_EVENT Event;
    PUINT8 AppId;
} WFP_NET_EVENT_SLOT;

typedef struct _WFP_NET_EVENT_RING
{
    WFP_NET_EVENT_SLOT *Slots;
    ULONG Size;
    ULONG Next;
    ULONG Count;
} WFP_NET_EVENT_RING;

static WFP_NET_EVENT_SLOT WfpDroppedSlots[WFP_NET_EVENT_COUNT];
static WFP_NET_EVENT_SLOT WfpAllowedSlots[WFP_NET_ALLOWED_COUNT];
static WFP_NET_EVENT_RING WfpNetEvents[] =
{
    { WfpDroppedSlots, WFP_NET_EVENT_COUNT },
    { WfpAllowedSlots, WFP_NET_ALLOWED_COUNT },
};
static KSPIN_LOCK WfpNetEventLock;
static volatile LONG WfpAllowedCollectors;

VOID
WfpCollectAllowed(
    _In_ BOOLEAN Collect)
{
    LONG Collectors = Collect ? InterlockedIncrement(&WfpAllowedCollectors)
                              : InterlockedDecrement(&WfpAllowedCollectors);

    ASSERT(Collectors >= 0);
    UNREFERENCED_PARAMETER(Collectors);
}

VOID
WfpRecordEvent(
    _In_ BOOLEAN Allowed,
    _In_ UINT16 LayerId,
    _In_reads_(ValueCount) const FWPS_INCOMING_VALUE0 *Values,
    _In_ ULONG ValueCount,
    _In_opt_ const FWP_BYTE_BLOB *AppId,
    _In_opt_ PSID UserId,
    _In_opt_ HANDLE ProcessId,
    _In_ UINT64 FilterId)
{
    WFP_NET_EVENT_RING *Ring = &WfpNetEvents[Allowed ? WFP_NET_EVENT_ALLOWED : WFP_NET_EVENT_DROPPED];
    ULONG Flags;
    ULONG UserIdSize = 0;
    ULONG LocalAddress, RemoteAddress, LocalPort, RemotePort, Protocol;
    WFP_IOCTL_NET_EVENT *Event;
    BOOLEAN Version6 = FALSE;
    PUINT8 Path = NULL, Replaced;
    WFP_NET_EVENT_SLOT *Slot;
    KIRQL OldIrql;

    switch (LayerId)
    {
        case FWPS_LAYER_ALE_AUTH_CONNECT_V4:
            LocalAddress = FWPS_FIELD_ALE_AUTH_CONNECT_V4_IP_LOCAL_ADDRESS;
            RemoteAddress = FWPS_FIELD_ALE_AUTH_CONNECT_V4_IP_REMOTE_ADDRESS;
            LocalPort = FWPS_FIELD_ALE_AUTH_CONNECT_V4_IP_LOCAL_PORT;
            RemotePort = FWPS_FIELD_ALE_AUTH_CONNECT_V4_IP_REMOTE_PORT;
            Protocol = FWPS_FIELD_ALE_AUTH_CONNECT_V4_IP_PROTOCOL;
            Flags = FWPS_FIELD_ALE_AUTH_CONNECT_V4_FLAGS;
            break;

        case FWPS_LAYER_ALE_AUTH_RECV_ACCEPT_V4:
            LocalAddress = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V4_IP_LOCAL_ADDRESS;
            RemoteAddress = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V4_IP_REMOTE_ADDRESS;
            LocalPort = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V4_IP_LOCAL_PORT;
            RemotePort = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V4_IP_REMOTE_PORT;
            Protocol = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V4_IP_PROTOCOL;
            Flags = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V4_FLAGS;
            break;

        case FWPS_LAYER_ALE_AUTH_CONNECT_V6:
            LocalAddress = FWPS_FIELD_ALE_AUTH_CONNECT_V6_IP_LOCAL_ADDRESS;
            RemoteAddress = FWPS_FIELD_ALE_AUTH_CONNECT_V6_IP_REMOTE_ADDRESS;
            LocalPort = FWPS_FIELD_ALE_AUTH_CONNECT_V6_IP_LOCAL_PORT;
            RemotePort = FWPS_FIELD_ALE_AUTH_CONNECT_V6_IP_REMOTE_PORT;
            Protocol = FWPS_FIELD_ALE_AUTH_CONNECT_V6_IP_PROTOCOL;
            Flags = FWPS_FIELD_ALE_AUTH_CONNECT_V6_FLAGS;
            Version6 = TRUE;
            break;

        case FWPS_LAYER_ALE_AUTH_RECV_ACCEPT_V6:
            LocalAddress = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V6_IP_LOCAL_ADDRESS;
            RemoteAddress = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V6_IP_REMOTE_ADDRESS;
            LocalPort = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V6_IP_LOCAL_PORT;
            RemotePort = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V6_IP_REMOTE_PORT;
            Protocol = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V6_IP_PROTOCOL;
            Flags = FWPS_FIELD_ALE_AUTH_RECV_ACCEPT_V6_FLAGS;
            Version6 = TRUE;
            break;

        default:
            return;
    }

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(LocalAddress < ValueCount && RemoteAddress < ValueCount);
    ASSERT(LocalPort < ValueCount && RemotePort < ValueCount && Protocol < ValueCount);
    ASSERT(Flags < ValueCount);

    if (Allowed &&
        (ReadAcquire(&WfpAllowedCollectors) == 0 ||
         (Values[Flags].value.uint32 & FWP_CONDITION_FLAG_IS_REAUTHORIZE) ||
         (Values[Protocol].value.uint8 != IPPROTO_TCP && Values[Protocol].value.uint8 != IPPROTO_UDP)))
    {
        return;
    }

    /* WfpAuthorize supplies a stack copy only at PASSIVE_LEVEL. Both SID
     * routines are pageable, so finish inspecting it before raising IRQL. */
    if (UserId != NULL)
    {
        ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
        ASSERT(RtlValidSid(UserId));
        UserIdSize = RtlLengthSid(UserId);
        ASSERT(UserIdSize <= sizeof(Event->UserId));
    }

    if (AppId != NULL && AppId->data != NULL && AppId->size != 0)
    {
        Path = ExAllocatePoolWithTag(NonPagedPoolNx, AppId->size, WFP_TAG);
        if (Path != NULL)
            RtlCopyMemory(Path, AppId->data, AppId->size);
    }

    KeAcquireSpinLock(&WfpNetEventLock, &OldIrql);
    ASSERT(Ring->Next < Ring->Size);
    ASSERT(Ring->Count <= Ring->Size);
    Slot = &Ring->Slots[Ring->Next];
    Replaced = Slot->AppId;
    Slot->AppId = Path;
    Event = &Slot->Event;
    RtlZeroMemory(Event, sizeof(*Event));
    KeQuerySystemTime(&Event->TimeStamp);
    Event->FilterId = FilterId;
    Event->ProcessId = HandleToULong(ProcessId);
    Event->LayerId = LayerId;
    Event->Protocol = Values[Protocol].value.uint8;
    Event->LocalPort = Values[LocalPort].value.uint16;
    Event->RemotePort = Values[RemotePort].value.uint16;
    if (Version6)
    {
        Event->IpVersion = FWP_IP_VERSION_V6;
        RtlCopyMemory(Event->LocalAddress, Values[LocalAddress].value.byteArray16, sizeof(Event->LocalAddress));
        RtlCopyMemory(Event->RemoteAddress, Values[RemoteAddress].value.byteArray16, sizeof(Event->RemoteAddress));
    }
    else
    {
        Event->IpVersion = FWP_IP_VERSION_V4;
        RtlCopyMemory(Event->LocalAddress, &Values[LocalAddress].value.uint32, sizeof(UINT32));
        RtlCopyMemory(Event->RemoteAddress, &Values[RemoteAddress].value.uint32, sizeof(UINT32));
    }
    Event->AppIdSize = Path != NULL ? AppId->size : 0;
    if (UserId != NULL)
    {
        Event->UserIdSize = UserIdSize;
        RtlCopyMemory(Event->UserId, UserId, UserIdSize);
    }
    Ring->Next = (Ring->Next + 1) % Ring->Size;
    if (Ring->Count < Ring->Size)
        Ring->Count++;
    KeReleaseSpinLock(&WfpNetEventLock, OldIrql);

    if (Replaced != NULL)
        ExFreePoolWithTag(Replaced, WFP_TAG);
}

NTSTATUS
WfpReadNetEvents(
    _In_ ULONG Kind,
    _Out_writes_bytes_(Capacity) PWFP_IOCTL_NET_EVENTS Events,
    _In_ ULONG Capacity,
    _Out_ PULONG_PTR Information)
{
    ULONG Index, First, Size, Offset;
    WFP_NET_EVENT_RING *Ring;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    *Information = 0;
    if (Kind >= RTL_NUMBER_OF(WfpNetEvents))
        return STATUS_INVALID_PARAMETER;
    Ring = &WfpNetEvents[Kind];
    if (Capacity < FIELD_OFFSET(WFP_IOCTL_NET_EVENTS, Events[0]))
        return STATUS_BUFFER_TOO_SMALL;

    KeAcquireSpinLock(&WfpNetEventLock, &OldIrql);
    ASSERT(Ring->Count <= Ring->Size);
    First = (Ring->Next + Ring->Size - Ring->Count) % Ring->Size;
    Offset = FIELD_OFFSET(WFP_IOCTL_NET_EVENTS, Events[Ring->Count]);
    Size = Offset;
    for (Index = 0; Index < Ring->Count; Index++)
        Size += Ring->Slots[(First + Index) % Ring->Size].Event.AppIdSize;
    if (Size > Capacity)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        for (Index = 0; Index < Ring->Count; Index++)
        {
            const WFP_NET_EVENT_SLOT *Slot = &Ring->Slots[(First + Index) % Ring->Size];

            ASSERT((Slot->Event.AppIdSize != 0) == (Slot->AppId != NULL));
            Events->Events[Index] = Slot->Event;
            Events->Events[Index].AppIdOffset = Offset;
            if (Slot->AppId != NULL)
                RtlCopyMemory((PUINT8)Events + Offset, Slot->AppId, Slot->Event.AppIdSize);
            Offset += Slot->Event.AppIdSize;
        }
        ASSERT(Offset == Size);
        Events->Count = Ring->Count;
        Events->Reserved = 0;
        *Information = Size;
    }
    KeReleaseSpinLock(&WfpNetEventLock, OldIrql);

    return Status;
}
