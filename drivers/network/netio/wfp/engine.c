/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Filtering Platform filter engine: sessions, objects and classification
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wfp.h"

#define WFP_MAX_MATCHES 16

typedef struct _WFP_MATCH
{
    PWFP_FILTER Filter;
    PWFP_FLOW_CONTEXT FlowContext;
    UINT64 Context;
    BOOLEAN Call;
} WFP_MATCH, *PWFP_MATCH;

typedef enum _WFP_ENUM_KIND
{
    WfpEnumFilter,
    WfpEnumCallout,
    WfpEnumSubLayer
} WFP_ENUM_KIND;

typedef struct _WFP_ENUM
{
    LIST_ENTRY Link;
    PWFP_SESSION Owner;
    WFP_ENUM_KIND Kind;
    ULONG Count;
    ULONG Next;
    UINT64 Ids[ANYSIZE_ARRAY];
} WFP_ENUM, *PWFP_ENUM;

typedef struct _WFP_GENERAL_CONTEXT
{
    LIST_ENTRY Link;
    PWFP_SESSION Owner;
    UCHAR State;
    ULONG Length;
    WFP_IOCTL_GENERAL_CONTEXT Data;
} WFP_GENERAL_CONTEXT, *PWFP_GENERAL_CONTEXT;

C_ASSERT(FIELD_OFFSET(WFP_GENERAL_CONTEXT, Link) == 0);
C_ASSERT(FIELD_OFFSET(WFP_GENERAL_CONTEXT, Data) >= FIELD_OFFSET(WFP_IOCTL_BLOCK, Data));
C_ASSERT(FIELD_OFFSET(WFP_PROVIDER, Link) == 0);
C_ASSERT(FIELD_OFFSET(WFP_PROVIDER, Data) >= FIELD_OFFSET(WFP_IOCTL_BLOCK, Data));
C_ASSERT(sizeof(WFP_IOCTL_PROVIDER) == sizeof(GUID) + 5 * sizeof(ULONG));
C_ASSERT(sizeof(WFP_IOCTL_GENERAL_CONTEXT) == 72);

typedef struct _WFP_BIND_CLASSIFICATION
{
    LIST_ENTRY Link;
    LONG References;
    BOOLEAN Active;
    BOOLEAN Writable;
    BOOLEAN Applied;
    BOOLEAN ApplyValid;
    UINT64 FilterId;
    UINT64 WritableHandle;
    UINT32 Rights;
    struct _WFP_BIND_CLASSIFICATION *Previous;
    FWPS_BIND_REQUEST0 Original;
    FWPS_BIND_REQUEST0 Modified;
    SOCKADDR_STORAGE AppliedAddress;
} WFP_BIND_CLASSIFICATION, *PWFP_BIND_CLASSIFICATION;

static LIST_ENTRY WfpBindRequests = { &WfpBindRequests, &WfpBindRequests };
typedef struct _WFP_CLASSIFY_HANDLE
{
    LIST_ENTRY Link;
    UINT64 Id;
    PWFP_BIND_CLASSIFICATION Request;
} WFP_CLASSIFY_HANDLE, *PWFP_CLASSIFY_HANDLE;

static LIST_ENTRY WfpClassifyHandles = { &WfpClassifyHandles, &WfpClassifyHandles };
static UINT64 WfpNextClassifyId;
static const UCHAR WfpUnavailableBindContext = 0;

static const GUID WfpUniversalSubLayerKey =
    { 0xeebecc03, 0xced4, 0x4380, { 0x81, 0x9a, 0x27, 0x34, 0x39, 0x7b, 0x2b, 0x74 } };

KSPIN_LOCK WfpLock;
LIST_ENTRY WfpCallouts = { &WfpCallouts, &WfpCallouts };
LONG WfpLayerFilters[WFP_MAX_LAYERS];
NDIS_HANDLE WfpNblPool;

static LIST_ENTRY WfpSessions = { &WfpSessions, &WfpSessions };
static LIST_ENTRY WfpProviders = { &WfpProviders, &WfpProviders };
static LIST_ENTRY WfpGeneralContexts = { &WfpGeneralContexts, &WfpGeneralContexts };
static LIST_ENTRY WfpSubLayers = { &WfpSubLayers, &WfpSubLayers };
static LIST_ENTRY WfpFilters = { &WfpFilters, &WfpFilters };
static LIST_ENTRY WfpEnums = { &WfpEnums, &WfpEnums };
static WFP_SUBLAYER WfpUniversalSubLayer;
static KSEMAPHORE WfpTransactionLock;
static LONG WfpInitState;
static UINT32 WfpNextCalloutId;
static UINT64 WfpNextSubLayerId;
static UINT64 WfpNextFilterId;
static UINT64 WfpNextContextId;
static UINT64 WfpFilterSequence;

static
VOID
WfpDelay(VOID)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = -10 * 1000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

VOID
WfpInitialize(VOID)
{
    NET_BUFFER_LIST_POOL_PARAMETERS Parameters;
    KIRQL OldIrql;

    if (InterlockedCompareExchange(&WfpInitState, 1, 0) != 0)
    {
        while (WfpInitState != 2)
        {
            WfpDelay();
        }
        return;
    }

    KeInitializeSemaphore(&WfpTransactionLock, 1, 1);

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Parameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Parameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    Parameters.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    Parameters.fAllocateNetBuffer = TRUE;
    Parameters.PoolTag = WFP_TAG;
    WfpNblPool = NdisAllocateNetBufferListPool(NULL, &Parameters);

    WfpUniversalSubLayer.Key = WfpUniversalSubLayerKey;
    /* TODO: the built-in universal sublayer has no display data */
    KeAcquireSpinLock(&WfpLock, &OldIrql);
    WfpUniversalSubLayer.Id = ++WfpNextSubLayerId;
    InsertTailList(&WfpSubLayers, &WfpUniversalSubLayer.Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);

    InterlockedExchange(&WfpInitState, 2);
}

static
BOOLEAN
WfpFindLayer(
    _In_ const GUID *Key,
    _Out_ PUINT16 LayerId)
{
    static const GUID Zero;
    ULONG Index;

    if (IsEqualGUID(Key, &Zero))
    {
        return FALSE;
    }

    for (Index = 0; Index < WfpLayerCount; Index++)
    {
        if (IsEqualGUID(Key, &WfpLayers[Index].Key))
        {
            *LayerId = (UINT16)Index;
            return TRUE;
        }
    }
    return FALSE;
}

static
BOOLEAN
WfpFindField(
    _In_ UINT16 LayerId,
    _In_ const GUID *Key,
    _Out_ PUINT16 FieldId)
{
    static const GUID Zero;
    const WFP_LAYER *Layer = &WfpLayers[LayerId];
    ULONG Index;

    if (IsEqualGUID(Key, &Zero))
    {
        return FALSE;
    }

    for (Index = 0; Index < Layer->FieldCount; Index++)
    {
        if (IsEqualGUID(Key, &Layer->Fields[Index]))
        {
            *FieldId = (UINT16)Index;
            return TRUE;
        }
    }
    return FALSE;
}

static
PWFP_SESSION
WfpFindSessionLocked(
    _In_ HANDLE Handle)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpSessions.Flink; Entry != &WfpSessions; Entry = Entry->Flink)
    {
        if (Entry == (PLIST_ENTRY)Handle)
        {
            return CONTAINING_RECORD(Entry, WFP_SESSION, Link);
        }
    }
    return NULL;
}

static
PWFP_SESSION
WfpFindSession(
    _In_ HANDLE Handle)
{
    PWFP_SESSION Session;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Session = WfpFindSessionLocked(Handle);
    KeReleaseSpinLock(&WfpLock, OldIrql);
    return Session;
}

static
PWFP_PROVIDER
WfpFindProviderLocked(
    _In_ const GUID *Key)
{
    PWFP_PROVIDER Provider;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpProviders.Flink; Entry != &WfpProviders; Entry = Entry->Flink)
    {
        Provider = CONTAINING_RECORD(Entry, WFP_PROVIDER, Link);
        if (IsEqualGUID(&Provider->Data.Key, Key) && !(Provider->State & WFP_STATE_DELETE_PENDING))
        {
            return Provider;
        }
    }
    return NULL;
}

static
PWFP_GENERAL_CONTEXT
WfpFindGeneralContextLocked(
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Entry = WfpGeneralContexts.Flink; Entry != &WfpGeneralContexts; Entry = Entry->Flink)
    {
        PWFP_GENERAL_CONTEXT Context = CONTAINING_RECORD(Entry, WFP_GENERAL_CONTEXT, Link);

        if (!(Context->State & WFP_STATE_DELETE_PENDING) &&
            (Key ? IsEqualGUID(&Context->Data.Key, Key) : Context->Data.Id == Id))
            return Context;
    }
    return NULL;
}

static
BOOLEAN
WfpGeneralContextInUseLocked(
    _In_ const WFP_GENERAL_CONTEXT *Context)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
    {
        PWFP_FILTER Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);

        if (!(Filter->State & WFP_STATE_DELETE_PENDING) && Filter->ProviderContext != NULL &&
            IsEqualGUID(&Filter->ProviderContext->Data.Key, &Context->Data.Key))
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
WfpProviderHasContextsLocked(
    _In_ const GUID *Key)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Entry = WfpGeneralContexts.Flink; Entry != &WfpGeneralContexts; Entry = Entry->Flink)
    {
        PWFP_GENERAL_CONTEXT Context = CONTAINING_RECORD(Entry, WFP_GENERAL_CONTEXT, Link);

        if (!(Context->State & WFP_STATE_DELETE_PENDING) && Context->Data.HasProvider &&
            IsEqualGUID(&Context->Data.ProviderKey, Key))
            return TRUE;
    }
    return FALSE;
}

static
VOID
WfpFinishContextsLocked(
    _In_ UCHAR RemoveState,
    _Inout_ PLIST_ENTRY FreeList)
{
    PLIST_ENTRY Entry, Next;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(RemoveState == WFP_STATE_UNCOMMITTED || RemoveState == WFP_STATE_DELETE_PENDING);
    for (Entry = WfpGeneralContexts.Flink; Entry != &WfpGeneralContexts; Entry = Next)
    {
        PWFP_GENERAL_CONTEXT Context = CONTAINING_RECORD(Entry, WFP_GENERAL_CONTEXT, Link);

        Next = Entry->Flink;
        ASSERT(!(Context->State & ~(WFP_STATE_UNCOMMITTED | WFP_STATE_DELETE_PENDING)));
        if (Context->State & RemoveState)
        {
            RemoveEntryList(Entry);
            InsertTailList(FreeList, Entry);
        }
        Context->State = 0;
    }
}

static
PWFP_SUBLAYER
WfpFindSubLayerLocked(
    _In_ const GUID *Key)
{
    PWFP_SUBLAYER SubLayer;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpSubLayers.Flink; Entry != &WfpSubLayers; Entry = Entry->Flink)
    {
        SubLayer = CONTAINING_RECORD(Entry, WFP_SUBLAYER, Link);
        if (IsEqualGUID(&SubLayer->Key, Key) && !(SubLayer->State & WFP_STATE_DELETE_PENDING))
        {
            return SubLayer;
        }
    }
    return NULL;
}

static
PWFP_CALLOUT
WfpFindCalloutByKeyLocked(
    _In_ const GUID *Key)
{
    PWFP_CALLOUT Callout;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpCallouts.Flink; Entry != &WfpCallouts; Entry = Entry->Flink)
    {
        Callout = CONTAINING_RECORD(Entry, WFP_CALLOUT, Link);
        if (IsEqualGUID(&Callout->Key, Key))
        {
            return Callout;
        }
    }
    return NULL;
}

PWFP_CALLOUT
WfpFindCalloutById(
    _In_ UINT32 Id)
{
    PWFP_CALLOUT Callout;
    PLIST_ENTRY Entry;

    for (Entry = WfpCallouts.Flink; Entry != &WfpCallouts; Entry = Entry->Flink)
    {
        Callout = CONTAINING_RECORD(Entry, WFP_CALLOUT, Link);
        if (Callout->Id == Id)
        {
            return Callout;
        }
    }
    return NULL;
}

static
BOOLEAN
WfpReleaseCalloutLocked(
    _In_ PWFP_CALLOUT Callout)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (--Callout->References != 0)
    {
        return FALSE;
    }
    RemoveEntryList(&Callout->Link);
    return TRUE;
}

VOID
WfpDereferenceCallout(
    _In_ PWFP_CALLOUT Callout)
{
    BOOLEAN Free;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Free = WfpReleaseCalloutLocked(Callout);
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (Free)
    {
        ASSERT(Callout->Management == NULL);
        ExFreePoolWithTag(Callout, WFP_TAG);
    }
}

static
VOID
WfpDereferenceFilter(
    _In_ PWFP_FILTER Filter)
{
    if (InterlockedDecrement(&Filter->References) != 0)
    {
        return;
    }

    if (Filter->Callout != NULL)
    {
        WfpDereferenceCallout(Filter->Callout);
    }
    ExFreePoolWithTag(Filter, WFP_TAG);
}

static
PWFP_BIND_CLASSIFICATION
WfpCreateBindRequest(
    _In_ const FWPS_BIND_REQUEST0 *Original,
    _In_opt_ PWFP_BIND_CLASSIFICATION Previous,
    _In_ UINT64 FilterId,
    _In_ UINT32 Rights)
{
    PWFP_BIND_CLASSIFICATION Request;
    KIRQL OldIrql;

    Request = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Request), WFP_TAG);
    if (Request == NULL)
        return NULL;

    Request->References = 1;
    Request->Active = TRUE;
    Request->Previous = Previous;
    if (Previous != NULL)
        InterlockedIncrement(&Previous->References);
    Request->Original = *Original;
    Request->FilterId = FilterId;
    Request->Rights = Rights;
    KeAcquireSpinLock(&WfpLock, &OldIrql);
    InsertTailList(&WfpBindRequests, &Request->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);
    return Request;
}

static
VOID
WfpDereferenceBindRequest(
    _In_opt_ PWFP_BIND_CLASSIFICATION Request)
{
    while (Request != NULL && InterlockedDecrement(&Request->References) == 0)
    {
        PWFP_BIND_CLASSIFICATION Previous = Request->Previous;

        ASSERT(!Request->Active);
        ExFreePoolWithTag(Request, WFP_TAG);
        Request = Previous;
    }
}

static
BOOLEAN
WfpEndBindRequest(
    _Inout_ PWFP_BIND_CLASSIFICATION Request,
    _Inout_ FWPS_BIND_REQUEST0 *BindRequest,
    _Inout_ FWPS_CLASSIFY_OUT0 *ClassifyOut,
    _In_ BOOLEAN Inspection)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    ASSERT(Request->Active);
    Request->Active = FALSE;
    RemoveEntryList(&Request->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);

    if (Inspection)
        return FALSE;

    if (Request->Writable && (!Request->Applied || !Request->ApplyValid))
    {
        ClassifyOut->actionType = FWP_ACTION_BLOCK;
        ClassifyOut->rights &= ~FWPS_RIGHT_ACTION_WRITE;
        return FALSE;
    }

    if (!Request->Applied || ClassifyOut->actionType != FWP_ACTION_PERMIT ||
        RtlEqualMemory(&Request->Original.localAddressAndPort, &Request->AppliedAddress,
                       sizeof(Request->AppliedAddress)))
        return FALSE;

    BindRequest->localAddressAndPort = Request->AppliedAddress;
    BindRequest->modifierFilterId = Request->FilterId;
    return TRUE;
}

NTSTATUS
NTAPI
FwpsAcquireClassifyHandle0(
    _In_ PVOID classifyContext,
    _In_ UINT32 flags,
    _Out_ UINT64 *classifyHandle)
{
    PWFP_CLASSIFY_HANDLE Handle;
    PWFP_BIND_CLASSIFICATION Request;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    if (flags != 0 || classifyContext == NULL || classifyHandle == NULL)
        return Status;
    if (classifyContext == &WfpUnavailableBindContext)
        return STATUS_INSUFFICIENT_RESOURCES;
    Handle = ExAllocatePoolUninitialized(NonPagedPoolNx, sizeof(*Handle), WFP_TAG);
    if (Handle == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpBindRequests.Flink; Entry != &WfpBindRequests; Entry = Entry->Flink)
    {
        Request = CONTAINING_RECORD(Entry, WFP_BIND_CLASSIFICATION, Link);
        if (Request == classifyContext && Request->Active)
        {
            InterlockedIncrement(&Request->References);
            Handle->Request = Request;
            Handle->Id = ++WfpNextClassifyId;
            InsertTailList(&WfpClassifyHandles, &Handle->Link);
            *classifyHandle = Handle->Id;
            Status = STATUS_SUCCESS;
            break;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Handle, WFP_TAG);
    return Status;
}

static
PWFP_CLASSIFY_HANDLE
WfpFindClassifyHandleLocked(_In_ UINT64 Id)
{
    PLIST_ENTRY Entry;

    for (Entry = WfpClassifyHandles.Flink; Entry != &WfpClassifyHandles; Entry = Entry->Flink)
    {
        PWFP_CLASSIFY_HANDLE Handle = CONTAINING_RECORD(Entry, WFP_CLASSIFY_HANDLE, Link);
        if (Handle->Id == Id)
            return Handle;
    }

    return NULL;
}

NTSTATUS
NTAPI
FwpsAcquireWritableLayerDataPointer0(
    _In_ UINT64 classifyHandle,
    _In_ UINT64 filterId,
    _In_ UINT32 flags,
    _Out_ PVOID *writableLayerData,
    _Inout_opt_ FWPS_CLASSIFY_OUT0 *classifyOut)
{
    PWFP_CLASSIFY_HANDLE Handle;
    PWFP_BIND_CLASSIFICATION Request;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_FWP_INVALID_PARAMETER;

    if (writableLayerData == NULL || flags != 0)
        return Status;
    *writableLayerData = NULL;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Handle = WfpFindClassifyHandleLocked(classifyHandle);
    if (Handle != NULL)
    {
        Request = Handle->Request;
        if (Request->Active && Request->FilterId == filterId && !Request->Writable &&
            (Request->Rights & FWPS_RIGHT_ACTION_WRITE) &&
            (classifyOut == NULL || (classifyOut->rights & FWPS_RIGHT_ACTION_WRITE)))
        {
            Request->Modified = Request->Original;
            Request->Writable = TRUE;
            Request->WritableHandle = classifyHandle;
            *writableLayerData = &Request->Modified;
            if (classifyOut != NULL)
            {
                classifyOut->actionType = FWP_ACTION_BLOCK;
                classifyOut->rights &= ~FWPS_RIGHT_ACTION_WRITE;
            }
            Status = STATUS_SUCCESS;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    return Status;
}

VOID
NTAPI
FwpsApplyModifiedLayerData0(
    _In_ UINT64 classifyHandle,
    _In_ PVOID modifiedLayerData,
    _In_ UINT32 flags)
{
    PWFP_CLASSIFY_HANDLE Handle;
    PWFP_BIND_CLASSIFICATION Request;
    KIRQL OldIrql;

    if (flags != 0)
        return;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Handle = WfpFindClassifyHandleLocked(classifyHandle);
    if (Handle != NULL)
    {
        Request = Handle->Request;
        if (Request->Active && Request->Writable && !Request->Applied &&
            Request->WritableHandle == classifyHandle && modifiedLayerData == &Request->Modified)
        {
            Request->Applied = TRUE;
            Request->ApplyValid = Request->Modified.portReservationToken == Request->Original.portReservationToken;
            Request->AppliedAddress = Request->Modified.localAddressAndPort;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
}

VOID
NTAPI
FwpsReleaseClassifyHandle0(
    _In_ UINT64 classifyHandle)
{
    PWFP_BIND_CLASSIFICATION Request = NULL;
    PWFP_CLASSIFY_HANDLE Handle = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Handle = WfpFindClassifyHandleLocked(classifyHandle);
    if (Handle != NULL)
    {
        RemoveEntryList(&Handle->Link);
        Request = Handle->Request;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (Handle != NULL)
        ExFreePoolWithTag(Handle, WFP_TAG);
    WfpDereferenceBindRequest(Request);
}

static
VOID
WfpNotifyFilter(
    _In_ PWFP_FILTER Filter,
    _In_ FWPS_CALLOUT_NOTIFY_TYPE Type,
    _In_opt_ const GUID *Key)
{
    PWFP_CALLOUT Callout = Filter->Callout;
    FWPS_CALLOUT_NOTIFY_FN0 NotifyFn = NULL;
    KIRQL OldIrql;

    if (Callout == NULL)
    {
        return;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    if (Callout->Registered && Callout->NotifyFn != NULL)
    {
        NotifyFn = Callout->NotifyFn;
        InterlockedIncrement(&Callout->Active);
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (NotifyFn == NULL)
    {
        return;
    }

    if (Type == FWPS_CALLOUT_NOTIFY_ADD_FILTER)
    {
        Filter->NotifyStatus = NotifyFn(Type, Key, &Filter->Runtime);
        Filter->Notified = NT_SUCCESS(Filter->NotifyStatus);
    }
    else if (Filter->Notified)
    {
        NotifyFn(Type, Key, &Filter->Runtime);
        Filter->Notified = FALSE;
    }
    InterlockedDecrement(&Callout->Active);
}

static
VOID
WfpWaitForCallout(
    _In_ PWFP_CALLOUT Callout)
{
    while (Callout->Active != 0)
    {
        WfpDelay();
    }
}

static
NTSTATUS
WfpCommit(VOID)
{
    PWFP_FILTER Filter, Added = NULL, Deleted = NULL, Next;
    PWFP_FILTER *Link, *DeletedTail = &Deleted;
    PWFP_PROVIDER Provider;
    PWFP_SUBLAYER SubLayer;
    PWFP_CALLOUT Callout;
    LIST_ENTRY FreeList;
    PLIST_ENTRY Entry, NextEntry;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    InitializeListHead(&FreeList);

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
    {
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if ((Filter->State & (WFP_STATE_UNCOMMITTED | WFP_STATE_DELETE_PENDING)) == WFP_STATE_UNCOMMITTED)
        {
            InterlockedIncrement(&Filter->References);
            for (Link = &Added; *Link != NULL; Link = &(*Link)->Next)
            {
                if ((*Link)->Runtime.filterId > Filter->Runtime.filterId)
                {
                    break;
                }
            }
            Filter->Next = *Link;
            *Link = Filter;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    for (Filter = Added; Filter != NULL; Filter = Filter->Next)
    {
        Filter->NotifyStatus = STATUS_SUCCESS;
        WfpNotifyFilter(Filter, FWPS_CALLOUT_NOTIFY_ADD_FILTER, &Filter->Key);
        if (!NT_SUCCESS(Filter->NotifyStatus))
        {
            Status = STATUS_FWP_CALLOUT_NOTIFICATION_FAILED;
        }
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if ((Filter->State & WFP_STATE_UNCOMMITTED) && !NT_SUCCESS(Filter->NotifyStatus))
        {
            Filter->State |= WFP_STATE_DELETE_PENDING;
        }

        if (Filter->State & WFP_STATE_DELETE_PENDING)
        {
            RemoveEntryList(&Filter->Link);
            if (!(Filter->State & WFP_STATE_UNCOMMITTED))
            {
                InterlockedDecrement(&WfpLayerFilters[Filter->LayerId]);
            }
            Filter->Next = NULL;
            *DeletedTail = Filter;
            DeletedTail = &Filter->Next;
        }
        else if (Filter->State & WFP_STATE_UNCOMMITTED)
        {
            Filter->State = 0;
            InterlockedIncrement(&WfpLayerFilters[Filter->LayerId]);
        }
    }

    for (Entry = WfpCallouts.Flink; Entry != &WfpCallouts; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Callout = CONTAINING_RECORD(Entry, WFP_CALLOUT, Link);
        if (Callout->State & WFP_STATE_DELETE_PENDING)
        {
            if (!(Callout->State & WFP_STATE_UNCOMMITTED))
            {
                WfpQueueCalloutChangeLocked(Callout, FWPM_CHANGE_DELETE);
            }
            Callout->State = 0;
            Callout->Added = FALSE;
            Callout->Owner = NULL;
            ASSERT(Callout->Management != NULL);
            ExFreePoolWithTag(Callout->Management, WFP_TAG);
            Callout->Management = NULL;
            if (WfpReleaseCalloutLocked(Callout))
            {
                InsertTailList(&FreeList, &Callout->Link);
            }
        }
        else
        {
            if (Callout->State & WFP_STATE_UNCOMMITTED)
            {
                WfpQueueCalloutChangeLocked(Callout, FWPM_CHANGE_ADD);
            }
            Callout->State = 0;
        }
    }

    for (Entry = WfpSubLayers.Flink; Entry != &WfpSubLayers; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        SubLayer = CONTAINING_RECORD(Entry, WFP_SUBLAYER, Link);
        if (SubLayer->State & WFP_STATE_DELETE_PENDING)
        {
            RemoveEntryList(&SubLayer->Link);
            InsertTailList(&FreeList, &SubLayer->Link);
        }
        SubLayer->State = 0;
    }

    WfpFinishContextsLocked(WFP_STATE_DELETE_PENDING, &FreeList);
    for (Entry = WfpProviders.Flink; Entry != &WfpProviders; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Provider = CONTAINING_RECORD(Entry, WFP_PROVIDER, Link);
        if (Provider->State & WFP_STATE_DELETE_PENDING)
        {
            RemoveEntryList(&Provider->Link);
            InsertTailList(&FreeList, &Provider->Link);
        }
        Provider->State = 0;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    for (Filter = Added; Filter != NULL; Filter = Next)
    {
        Next = Filter->Next;
        WfpDereferenceFilter(Filter);
    }

    for (Filter = Deleted; Filter != NULL; Filter = Next)
    {
        Next = Filter->Next;
        if (Filter->Callout != NULL)
        {
            WfpWaitForCallout(Filter->Callout);
        }
        WfpNotifyFilter(Filter, FWPS_CALLOUT_NOTIFY_DELETE_FILTER, NULL);
        WfpDereferenceFilter(Filter);
    }

    while (!IsListEmpty(&FreeList))
    {
        ExFreePoolWithTag(RemoveHeadList(&FreeList), WFP_TAG);
    }
    return Status;
}

static
VOID
WfpAbort(VOID)
{
    PWFP_FILTER Filter, Removed = NULL, Next;
    PWFP_PROVIDER Provider;
    PWFP_SUBLAYER SubLayer;
    PWFP_CALLOUT Callout;
    LIST_ENTRY FreeList;
    PLIST_ENTRY Entry, NextEntry;
    KIRQL OldIrql;

    InitializeListHead(&FreeList);

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (Filter->State & WFP_STATE_UNCOMMITTED)
        {
            RemoveEntryList(&Filter->Link);
            Filter->Next = Removed;
            Removed = Filter;
        }
        else
        {
            Filter->State = 0;
        }
    }

    for (Entry = WfpCallouts.Flink; Entry != &WfpCallouts; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Callout = CONTAINING_RECORD(Entry, WFP_CALLOUT, Link);
        if (Callout->State & WFP_STATE_UNCOMMITTED)
        {
            Callout->State = 0;
            Callout->Added = FALSE;
            Callout->Owner = NULL;
            ASSERT(Callout->Management != NULL);
            ExFreePoolWithTag(Callout->Management, WFP_TAG);
            Callout->Management = NULL;
            if (WfpReleaseCalloutLocked(Callout))
            {
                InsertTailList(&FreeList, &Callout->Link);
            }
        }
        else
        {
            Callout->State = 0;
        }
    }

    for (Entry = WfpSubLayers.Flink; Entry != &WfpSubLayers; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        SubLayer = CONTAINING_RECORD(Entry, WFP_SUBLAYER, Link);
        if (SubLayer->State & WFP_STATE_UNCOMMITTED)
        {
            RemoveEntryList(&SubLayer->Link);
            InsertTailList(&FreeList, &SubLayer->Link);
        }
        SubLayer->State = 0;
    }

    WfpFinishContextsLocked(WFP_STATE_UNCOMMITTED, &FreeList);
    for (Entry = WfpProviders.Flink; Entry != &WfpProviders; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Provider = CONTAINING_RECORD(Entry, WFP_PROVIDER, Link);
        if (Provider->State & WFP_STATE_UNCOMMITTED)
        {
            RemoveEntryList(&Provider->Link);
            InsertTailList(&FreeList, &Provider->Link);
        }
        Provider->State = 0;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    for (Filter = Removed; Filter != NULL; Filter = Next)
    {
        Next = Filter->Next;
        WfpDereferenceFilter(Filter);
    }

    while (!IsListEmpty(&FreeList))
    {
        ExFreePoolWithTag(RemoveHeadList(&FreeList), WFP_TAG);
    }
}

static
NTSTATUS
WfpAcquireTransaction(
    _In_ PWFP_SESSION Session)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    Timeout.QuadPart = -10000LL * Session->TransactionTimeout;
    Status = KeWaitForSingleObject(&WfpTransactionLock,
                                   Executive,
                                   KernelMode,
                                   FALSE,
                                   Session->TransactionTimeout != 0 ? &Timeout : NULL);
    return Status == STATUS_SUCCESS ? STATUS_SUCCESS : STATUS_FWP_TIMEOUT;
}

static
NTSTATUS
WfpBeginOperation(
    _In_ HANDLE EngineHandle,
    _Out_ PWFP_SESSION *Session,
    _Out_ PBOOLEAN Implicit)
{
    NTSTATUS Status;

    WfpInitialize();

    *Implicit = FALSE;
    *Session = WfpFindSession(EngineHandle);
    if (*Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    if ((*Session)->InTransaction)
    {
        return STATUS_SUCCESS;
    }

    Status = WfpAcquireTransaction(*Session);
    if (NT_SUCCESS(Status))
    {
        *Implicit = TRUE;
    }
    return Status;
}

static
NTSTATUS
WfpEndOperation(
    _In_ BOOLEAN Implicit,
    _In_ NTSTATUS Status)
{
    if (!Implicit)
    {
        return Status;
    }

    if (NT_SUCCESS(Status))
    {
        Status = WfpCommit();
    }
    else
    {
        WfpAbort();
    }
    KeReleaseSemaphore(&WfpTransactionLock, IO_NO_INCREMENT, 1, FALSE);
    return Status;
}

static
BOOLEAN
WfpSubLayerInUseLocked(
    _In_ PWFP_SUBLAYER SubLayer)
{
    PWFP_FILTER Filter;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
    {
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (Filter->SubLayer == SubLayer && !(Filter->State & WFP_STATE_DELETE_PENDING))
        {
            return TRUE;
        }
    }
    return FALSE;
}

NTSTATUS
NTAPI
FwpmEngineOpen0(
    _In_opt_ const wchar_t *serverName,
    _In_ UINT32 authnService,
    _In_opt_ SEC_WINNT_AUTH_IDENTITY_W *authIdentity,
    _In_opt_ const FWPM_SESSION0 *session,
    _Out_ HANDLE *engineHandle)
{
    PWFP_SESSION Session;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(authnService);
    UNREFERENCED_PARAMETER(authIdentity);

    if (engineHandle == NULL || serverName != NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    WfpInitialize();

    Session = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Session), WFP_TAG);
    if (Session == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Session, sizeof(*Session));
    if (session != NULL)
    {
        Session->Flags = session->flags;
        Session->TransactionTimeout = session->txnWaitTimeoutInMSec;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    InsertTailList(&WfpSessions, &Session->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);

    *engineHandle = Session;
    return STATUS_SUCCESS;
}

static
VOID
WfpFreeSessionEnums(
    _In_ PWFP_SESSION Session)
{
    PWFP_ENUM Enum;
    PLIST_ENTRY Entry, Next;
    LIST_ENTRY Closed;
    KIRQL OldIrql;

    InitializeListHead(&Closed);
    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpEnums.Flink; Entry != &WfpEnums; Entry = Next)
    {
        Next = Entry->Flink;
        Enum = CONTAINING_RECORD(Entry, WFP_ENUM, Link);
        if (Enum->Owner == Session)
        {
            RemoveEntryList(&Enum->Link);
            InsertTailList(&Closed, &Enum->Link);
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    while (!IsListEmpty(&Closed))
    {
        Entry = RemoveHeadList(&Closed);
        ExFreePoolWithTag(CONTAINING_RECORD(Entry, WFP_ENUM, Link), WFP_TAG);
    }
}

NTSTATUS
NTAPI
FwpmEngineClose0(
    _In_ HANDLE engineHandle)
{
    PWFP_SESSION Session;
    PWFP_PROVIDER Provider;
    PWFP_SUBLAYER SubLayer;
    PWFP_CALLOUT Callout;
    PWFP_FILTER Filter;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    KIRQL OldIrql;

    WfpInitialize();

    Session = WfpFindSession(engineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    if (Session->InTransaction)
    {
        WfpAbort();
        Session->InTransaction = FALSE;
        KeReleaseSemaphore(&WfpTransactionLock, IO_NO_INCREMENT, 1, FALSE);
    }

    if (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC)
    {
        Status = WfpAcquireTransaction(Session);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }

        KeAcquireSpinLock(&WfpLock, &OldIrql);
        for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
        {
            Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
            if (Filter->Owner == Session)
            {
                Filter->State |= WFP_STATE_DELETE_PENDING;
            }
        }
        for (Entry = WfpCallouts.Flink; Entry != &WfpCallouts; Entry = Entry->Flink)
        {
            Callout = CONTAINING_RECORD(Entry, WFP_CALLOUT, Link);
            if (Callout->Owner == Session && Callout->Added)
            {
                Callout->State |= WFP_STATE_DELETE_PENDING;
            }
        }
        for (Entry = WfpSubLayers.Flink; Entry != &WfpSubLayers; Entry = Entry->Flink)
        {
            SubLayer = CONTAINING_RECORD(Entry, WFP_SUBLAYER, Link);
            if (SubLayer->Owner == Session && !WfpSubLayerInUseLocked(SubLayer))
            {
                SubLayer->State |= WFP_STATE_DELETE_PENDING;
            }
        }
        for (Entry = WfpGeneralContexts.Flink; Entry != &WfpGeneralContexts; Entry = Entry->Flink)
        {
            PWFP_GENERAL_CONTEXT Context = CONTAINING_RECORD(Entry, WFP_GENERAL_CONTEXT, Link);

            if (Context->Owner == Session)
                Context->State |= WFP_STATE_DELETE_PENDING;
        }
        for (Entry = WfpProviders.Flink; Entry != &WfpProviders; Entry = Entry->Flink)
        {
            Provider = CONTAINING_RECORD(Entry, WFP_PROVIDER, Link);
            if (Provider->Owner == Session)
            {
                Provider->State |= WFP_STATE_DELETE_PENDING;
            }
        }
        KeReleaseSpinLock(&WfpLock, OldIrql);

        WfpCommit();
        KeReleaseSemaphore(&WfpTransactionLock, IO_NO_INCREMENT, 1, FALSE);
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    RemoveEntryList(&Session->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);
    WfpFreeSessionEnums(Session);
    ExFreePoolWithTag(Session, WFP_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FwpmTransactionBegin0(
    _In_ HANDLE engineHandle,
    _In_ UINT32 flags)
{
    PWFP_SESSION Session;
    NTSTATUS Status;

    WfpInitialize();

    Session = WfpFindSession(engineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }
    if (Session->InTransaction)
    {
        return STATUS_FWP_TXN_IN_PROGRESS;
    }

    Status = WfpAcquireTransaction(Session);
    if (NT_SUCCESS(Status))
    {
        Session->ReadOnly = (flags & FWPM_TXN_READ_ONLY) != 0;
        Session->InTransaction = TRUE;
    }
    return Status;
}

NTSTATUS
NTAPI
FwpmTransactionCommit0(
    _In_ HANDLE engineHandle)
{
    PWFP_SESSION Session;
    NTSTATUS Status;

    WfpInitialize();

    Session = WfpFindSession(engineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }
    if (!Session->InTransaction)
    {
        return STATUS_FWP_NO_TXN_IN_PROGRESS;
    }

    Status = WfpCommit();
    Session->InTransaction = FALSE;
    KeReleaseSemaphore(&WfpTransactionLock, IO_NO_INCREMENT, 1, FALSE);
    return Status;
}

NTSTATUS
NTAPI
FwpmTransactionAbort0(
    _In_ HANDLE engineHandle)
{
    PWFP_SESSION Session;

    WfpInitialize();

    Session = WfpFindSession(engineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }
    if (!Session->InTransaction)
    {
        return STATUS_FWP_NO_TXN_IN_PROGRESS;
    }

    WfpAbort();
    Session->InTransaction = FALSE;
    KeReleaseSemaphore(&WfpTransactionLock, IO_NO_INCREMENT, 1, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FwpmProviderAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_PROVIDER0 *provider,
    _In_opt_ PSECURITY_DESCRIPTOR sd)
{
    FWPM_PROVIDER0 Input;
    WFP_IOCTL_PROVIDER Header;
    ULONG Length;
    PWFP_PROVIDER Provider;
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(sd);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!provider)
        return STATUS_INVALID_PARAMETER;
    Input = *provider;
    if (!Input.displayData.name)
        return STATUS_FWP_NULL_DISPLAY_NAME;
    if (Input.providerData.size && !Input.providerData.data)
        return STATUS_FWP_NULL_POINTER;
    Length = WfpMeasureProvider(&Input, &Header);
    if (!Length || Length > MAXULONG - FIELD_OFFSET(WFP_PROVIDER, Data))
        return STATUS_INTEGER_OVERFLOW;

    Status = WfpBeginOperation(engineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (!Implicit && Session->ReadOnly)
        return STATUS_FWP_INCOMPATIBLE_TXN;
    Provider = ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(WFP_PROVIDER, Data) + Length, WFP_TAG);
    if (Provider == NULL)
    {
        return WfpEndOperation(Implicit, STATUS_INSUFFICIENT_RESOURCES);
    }

    ASSERT(Length >= sizeof(Provider->Data) + sizeof(WCHAR));
    Provider->Length = Length;
    WfpPackProvider(&Input, &Header, &Provider->Data);
    Provider->State = WFP_STATE_UNCOMMITTED;
    Provider->Owner = (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC) ? Session : NULL;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    if (WfpFindProviderLocked(&Provider->Data.Key) != NULL)
    {
        Status = STATUS_FWP_ALREADY_EXISTS;
    }
    else
    {
        InsertTailList(&WfpProviders, &Provider->Link);
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Provider, WFP_TAG);
    }
    return WfpEndOperation(Implicit, Status);
}

NTSTATUS
NTAPI
FwpmProviderDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    PWFP_PROVIDER Provider;
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (key == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WfpBeginOperation(engineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (!Implicit && Session->ReadOnly)
        return STATUS_FWP_INCOMPATIBLE_TXN;
    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Provider = WfpFindProviderLocked(key);
    if (Provider == NULL)
    {
        Status = STATUS_FWP_PROVIDER_NOT_FOUND;
    }
    else if (WfpProviderHasContextsLocked(key))
    {
        Status = STATUS_FWP_IN_USE;
    }
    else
    {
        Provider->State |= WFP_STATE_DELETE_PENDING;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    return WfpEndOperation(Implicit, Status);
}

NTSTATUS
WfpAddGeneralContext(
    _In_ HANDLE EngineHandle,
    _In_reads_bytes_(Length) const WFP_IOCTL_GENERAL_CONTEXT *Data,
    _In_ ULONG Length,
    _Out_ PUINT64 Id)
{
    static const GUID Zero = { 0 };
    PWFP_GENERAL_CONTEXT Context;
    PWFP_SESSION Session;
    PWFP_PROVIDER Provider;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Length > MAXULONG - FIELD_OFFSET(WFP_GENERAL_CONTEXT, Data) || !WfpValidContext(Data, Length))
        return STATUS_INVALID_PARAMETER;
    Status = WfpBeginOperation(EngineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Implicit && Session->ReadOnly)
        return STATUS_FWP_INCOMPATIBLE_TXN;
    if (Data->Flags & ~FWPM_PROVIDER_CONTEXT_FLAG_PERSISTENT)
        return WfpEndOperation(Implicit, STATUS_FWP_INVALID_FLAGS);
    if (Data->Flags & FWPM_PROVIDER_CONTEXT_FLAG_PERSISTENT)
        return WfpEndOperation(Implicit, (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC) ?
                               STATUS_FWP_LIFETIME_MISMATCH : STATUS_NOT_SUPPORTED);

    Context = ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(WFP_GENERAL_CONTEXT, Data) + Length, WFP_TAG);
    if (!Context)
        return WfpEndOperation(Implicit, STATUS_INSUFFICIENT_RESOURCES);
    Context->Owner = (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC) ? Session : NULL;
    Context->State = WFP_STATE_UNCOMMITTED;
    Context->Length = Length;
    RtlCopyMemory(&Context->Data, Data, Length);
    if (IsEqualGUID(&Context->Data.Key, &Zero))
    {
        Status = ExUuidCreate(&Context->Data.Key);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Context, WFP_TAG);
            return WfpEndOperation(Implicit, Status);
        }
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Provider = Data->HasProvider ? WfpFindProviderLocked(&Data->ProviderKey) : NULL;
    if (Data->HasProvider && !Provider)
        Status = STATUS_FWP_PROVIDER_NOT_FOUND;
    else if (Provider && Provider->Owner && Provider->Owner != Context->Owner)
        Status = STATUS_FWP_LIFETIME_MISMATCH;
    else if (WfpFindGeneralContextLocked(&Context->Data.Key, 0))
        Status = STATUS_FWP_ALREADY_EXISTS;
    else
    {
        Context->Data.Id = ++WfpNextContextId;
        ASSERT(Context->Data.Id != 0);
        *Id = Context->Data.Id;
        InsertTailList(&WfpGeneralContexts, &Context->Link);
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Context, WFP_TAG);
    return WfpEndOperation(Implicit, Status);
}

NTSTATUS
WfpGetProviderObject(
    _In_ HANDLE EngineHandle,
    _In_ BOOLEAN IsContext,
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id,
    _Out_writes_bytes_(Capacity) PVOID Buffer,
    _In_ ULONG Capacity,
    _Out_ PULONG Length)
{
    const VOID *Data = NULL;
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = WfpBeginOperation(EngineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
        return Status;
    KeAcquireSpinLock(&WfpLock, &OldIrql);
    if (IsContext)
    {
        PWFP_GENERAL_CONTEXT Context = WfpFindGeneralContextLocked(Key, Id);

        if (Context)
        {
            ASSERT(Context->Length >= sizeof(Context->Data));
            Data = &Context->Data;
            *Length = Context->Length;
        }
    }
    else
    {
        PWFP_PROVIDER Provider = WfpFindProviderLocked(Key);

        if (Provider)
        {
            ASSERT(Provider->Length >= sizeof(Provider->Data));
            Data = &Provider->Data;
            *Length = Provider->Length;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (Data)
    {
        /* The engine transaction excludes deletion while the file lock serializes this session. */
        ASSERT(Implicit || Session->InTransaction);
        if (Capacity < *Length)
            Status = STATUS_BUFFER_TOO_SMALL;
        else
            RtlCopyMemory(Buffer, Data, *Length);
    }
    else
    {
        Status = IsContext ? STATUS_FWP_PROVIDER_CONTEXT_NOT_FOUND : STATUS_FWP_PROVIDER_NOT_FOUND;
    }
    if (Implicit)
        KeReleaseSemaphore(&WfpTransactionLock, IO_NO_INCREMENT, 1, FALSE);
    return Status;
}

NTSTATUS
WfpDeleteGeneralContext(
    _In_ HANDLE EngineHandle,
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id)
{
    PWFP_GENERAL_CONTEXT Context;
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = WfpBeginOperation(EngineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Implicit && Session->ReadOnly)
        return STATUS_FWP_INCOMPATIBLE_TXN;
    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Context = WfpFindGeneralContextLocked(Key, Id);
    if (!Context)
        Status = STATUS_FWP_PROVIDER_CONTEXT_NOT_FOUND;
    else if (Context->Owner && Context->Owner != Session)
        Status = STATUS_FWP_WRONG_SESSION;
    else if (!Context->Owner && (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC))
        Status = STATUS_FWP_DYNAMIC_SESSION_IN_PROGRESS;
    else if (WfpGeneralContextInUseLocked(Context))
        Status = STATUS_FWP_IN_USE;
    else
        Context->State |= WFP_STATE_DELETE_PENDING;
    KeReleaseSpinLock(&WfpLock, OldIrql);
    return WfpEndOperation(Implicit, Status);
}

static
SIZE_T
WfpManagementSize(
    _In_ const FWPM_DISPLAY_DATA0 *DisplayData,
    _In_ const FWP_BYTE_BLOB *ProviderData)
{
    SIZE_T Size = 0;

    if (DisplayData->name != NULL)
    {
        Size += ALIGN_UP_BY((wcslen(DisplayData->name) + 1) * sizeof(WCHAR), sizeof(UINT64));
    }
    if (DisplayData->description != NULL)
    {
        Size += ALIGN_UP_BY((wcslen(DisplayData->description) + 1) * sizeof(WCHAR), sizeof(UINT64));
    }
    if (ProviderData->data != NULL && ProviderData->size != 0)
    {
        Size += ALIGN_UP_BY(ProviderData->size, sizeof(UINT64));
    }
    return Size;
}

static
VOID
WfpCopyManagementData(
    _In_opt_ PCWSTR Name,
    _In_opt_ PCWSTR Description,
    _In_ const FWP_BYTE_BLOB *Data,
    _Out_ FWPM_DISPLAY_DATA0 *DisplayCopy,
    _Out_ FWP_BYTE_BLOB *DataCopy,
    _Inout_ PUCHAR *Cursor)
{
    SIZE_T Length;

    ASSERT(((ULONG_PTR)*Cursor & (sizeof(UINT64) - 1)) == 0);

    DisplayCopy->name = NULL;
    DisplayCopy->description = NULL;
    DataCopy->size = 0;
    DataCopy->data = NULL;
    if (Name != NULL)
    {
        Length = (wcslen(Name) + 1) * sizeof(WCHAR);
        DisplayCopy->name = (PWSTR)*Cursor;
        RtlCopyMemory(*Cursor, Name, Length);
        *Cursor += ALIGN_UP_BY(Length, sizeof(UINT64));
    }
    if (Description != NULL)
    {
        Length = (wcslen(Description) + 1) * sizeof(WCHAR);
        DisplayCopy->description = (PWSTR)*Cursor;
        RtlCopyMemory(*Cursor, Description, Length);
        *Cursor += ALIGN_UP_BY(Length, sizeof(UINT64));
    }
    if (Data->data != NULL && Data->size != 0)
    {
        DataCopy->size = Data->size;
        DataCopy->data = *Cursor;
        RtlCopyMemory(*Cursor, Data->data, Data->size);
        *Cursor += ALIGN_UP_BY(Data->size, sizeof(UINT64));
    }
}

static
VOID
WfpFillManagement(
    _Out_ PWFP_MANAGEMENT Management,
    _Out_writes_bytes_(Size) PUCHAR Cursor,
    _In_ SIZE_T Size,
    _In_ const FWPM_DISPLAY_DATA0 *DisplayData,
    _In_ UINT32 Flags,
    _In_opt_ const GUID *ProviderKey,
    _In_ const FWP_BYTE_BLOB *ProviderData)
{
    FWPM_DISPLAY_DATA0 Display;
    PUCHAR End = Cursor + Size;

    ASSERT(Size == WfpManagementSize(DisplayData, ProviderData));

    RtlZeroMemory(Management, sizeof(*Management));
    Management->Flags = Flags;
    if (ProviderKey != NULL)
    {
        Management->HasProvider = TRUE;
        Management->ProviderKey = *ProviderKey;
    }
    WfpCopyManagementData(DisplayData->name, DisplayData->description, ProviderData,
                          &Display, &Management->ProviderData, &Cursor);
    Management->Name = Display.name;
    Management->Description = Display.description;
    ASSERT(Cursor == End);
}

static
SIZE_T
WfpManagementCopySize(
    _In_ const WFP_MANAGEMENT *Management)
{
    FWPM_DISPLAY_DATA0 Display;

    Display.name = Management->Name;
    Display.description = Management->Description;
    return (Management->HasProvider ? sizeof(GUID) : 0) + WfpManagementSize(&Display, &Management->ProviderData);
}

static
VOID
WfpCopyManagement(
    _In_ const WFP_MANAGEMENT *Management,
    _Out_ FWPM_DISPLAY_DATA0 *DisplayCopy,
    _Out_ GUID **ProviderKeyCopy,
    _Out_ FWP_BYTE_BLOB *DataCopy,
    _Inout_ PUCHAR *Cursor)
{
    C_ASSERT(sizeof(GUID) % sizeof(UINT64) == 0);

    *ProviderKeyCopy = NULL;
    if (Management->HasProvider)
    {
        *ProviderKeyCopy = (GUID *)*Cursor;
        **ProviderKeyCopy = Management->ProviderKey;
        *Cursor += sizeof(GUID);
    }
    WfpCopyManagementData(Management->Name, Management->Description, &Management->ProviderData,
                          DisplayCopy, DataCopy, Cursor);
}

NTSTATUS
NTAPI
FwpmSubLayerAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_SUBLAYER0 *subLayer,
    _In_opt_ PSECURITY_DESCRIPTOR sd)
{
    PWFP_SUBLAYER SubLayer;
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    NTSTATUS Status;
    SIZE_T Size;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(sd);

    if (subLayer == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WfpBeginOperation(engineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Size = WfpManagementSize(&subLayer->displayData, &subLayer->providerData);
    SubLayer = ExAllocatePoolWithTag(NonPagedPoolNx, ALIGN_UP_BY(sizeof(*SubLayer), sizeof(UINT64)) + Size, WFP_TAG);
    if (SubLayer == NULL)
    {
        return WfpEndOperation(Implicit, STATUS_INSUFFICIENT_RESOURCES);
    }

    RtlZeroMemory(SubLayer, sizeof(*SubLayer));
    WfpFillManagement(&SubLayer->Management,
                      (PUCHAR)SubLayer + ALIGN_UP_BY(sizeof(*SubLayer), sizeof(UINT64)),
                      Size,
                      &subLayer->displayData,
                      subLayer->flags,
                      subLayer->providerKey,
                      &subLayer->providerData);
    SubLayer->Key = subLayer->subLayerKey;
    SubLayer->Weight = subLayer->weight;
    SubLayer->State = WFP_STATE_UNCOMMITTED;
    SubLayer->Owner = (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC) ? Session : NULL;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    if (subLayer->providerKey != NULL && WfpFindProviderLocked(subLayer->providerKey) == NULL)
    {
        Status = STATUS_FWP_PROVIDER_NOT_FOUND;
    }
    else if (WfpFindSubLayerLocked(&SubLayer->Key) != NULL)
    {
        Status = STATUS_FWP_ALREADY_EXISTS;
    }
    else
    {
        SubLayer->Id = ++WfpNextSubLayerId;
        InsertTailList(&WfpSubLayers, &SubLayer->Link);
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(SubLayer, WFP_TAG);
    }
    return WfpEndOperation(Implicit, Status);
}

NTSTATUS
NTAPI
FwpmSubLayerDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    PWFP_SUBLAYER SubLayer;
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (key == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WfpBeginOperation(engineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    SubLayer = WfpFindSubLayerLocked(key);
    if (SubLayer == NULL)
    {
        Status = STATUS_FWP_SUBLAYER_NOT_FOUND;
    }
    else if (SubLayer == &WfpUniversalSubLayer)
    {
        Status = STATUS_FWP_BUILTIN_OBJECT;
    }
    else if (WfpSubLayerInUseLocked(SubLayer))
    {
        Status = STATUS_FWP_IN_USE;
    }
    else
    {
        SubLayer->State |= WFP_STATE_DELETE_PENDING;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    return WfpEndOperation(Implicit, Status);
}

NTSTATUS
NTAPI
FwpmCalloutAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_CALLOUT0 *callout,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT32 *id)
{
    PWFP_CALLOUT Callout, New;
    PWFP_MANAGEMENT Management;
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    UINT16 LayerId;
    NTSTATUS Status;
    SIZE_T Size;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(sd);

    if (callout == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WfpBeginOperation(engineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (!WfpFindLayer(&callout->applicableLayer, &LayerId))
    {
        return WfpEndOperation(Implicit, STATUS_FWP_LAYER_NOT_FOUND);
    }

    New = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*New), WFP_TAG);
    if (New == NULL)
    {
        return WfpEndOperation(Implicit, STATUS_INSUFFICIENT_RESOURCES);
    }
    RtlZeroMemory(New, sizeof(*New));
    New->Key = callout->calloutKey;

    Size = WfpManagementSize(&callout->displayData, &callout->providerData);
    Management = ExAllocatePoolWithTag(NonPagedPoolNx, ALIGN_UP_BY(sizeof(*Management), sizeof(UINT64)) + Size, WFP_TAG);
    if (Management == NULL)
    {
        ExFreePoolWithTag(New, WFP_TAG);
        return WfpEndOperation(Implicit, STATUS_INSUFFICIENT_RESOURCES);
    }
    WfpFillManagement(Management,
                      (PUCHAR)Management + ALIGN_UP_BY(sizeof(*Management), sizeof(UINT64)),
                      Size,
                      &callout->displayData,
                      callout->flags & ~FWPM_CALLOUT_FLAG_REGISTERED,
                      callout->providerKey,
                      &callout->providerData);

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Callout = WfpFindCalloutByKeyLocked(&callout->calloutKey);
    if (callout->providerKey != NULL && WfpFindProviderLocked(callout->providerKey) == NULL)
    {
        Status = STATUS_FWP_PROVIDER_NOT_FOUND;
    }
    else if (Callout != NULL && Callout->Added)
    {
        Status = STATUS_FWP_ALREADY_EXISTS;
    }
    else
    {
        if (Callout == NULL)
        {
            Callout = New;
            New = NULL;
            Callout->Id = ++WfpNextCalloutId;
            InsertTailList(&WfpCallouts, &Callout->Link);
        }
        Callout->References++;
        Callout->Added = TRUE;
        Callout->State = WFP_STATE_UNCOMMITTED;
        Callout->LayerId = LayerId;
        ASSERT(Callout->Management == NULL);
        Callout->Management = Management;
        Management = NULL;
        Callout->Owner = (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC) ? Session : NULL;
        if (id != NULL)
        {
            *id = Callout->Id;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    if (New != NULL)
    {
        ExFreePoolWithTag(New, WFP_TAG);
    }
    if (Management != NULL)
    {
        ExFreePoolWithTag(Management, WFP_TAG);
    }
    return WfpEndOperation(Implicit, Status);
}

static
NTSTATUS
WfpDeleteCallout(
    _In_ HANDLE EngineHandle,
    _In_opt_ const GUID *Key,
    _In_ UINT32 Id)
{
    PWFP_CALLOUT Callout;
    PWFP_SESSION Session;
    PWFP_FILTER Filter;
    PLIST_ENTRY Entry;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    Status = WfpBeginOperation(EngineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Callout = Key != NULL ? WfpFindCalloutByKeyLocked(Key) : WfpFindCalloutById(Id);
    if (Callout == NULL || !Callout->Added || (Callout->State & WFP_STATE_DELETE_PENDING))
    {
        Status = STATUS_FWP_CALLOUT_NOT_FOUND;
    }
    else
    {
        for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
        {
            Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
            if (Filter->Callout == Callout && !(Filter->State & WFP_STATE_DELETE_PENDING))
            {
                Status = STATUS_FWP_IN_USE;
                break;
            }
        }
        if (NT_SUCCESS(Status))
        {
            Callout->State |= WFP_STATE_DELETE_PENDING;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    return WfpEndOperation(Implicit, Status);
}

NTSTATUS
NTAPI
FwpmCalloutDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    if (key == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return WfpDeleteCallout(engineHandle, key, 0);
}

NTSTATUS
NTAPI
FwpmCalloutDeleteById0(
    _In_ HANDLE engineHandle,
    _In_ UINT32 id)
{
    return WfpDeleteCallout(engineHandle, NULL, id);
}

static
NTSTATUS
WfpValueSize(
    _In_ FWP_DATA_TYPE Type,
    _In_ const FWP_CONDITION_VALUE0 *Value,
    _Out_ PSIZE_T Size)
{
    NTSTATUS Status;
    SIZE_T Low, High;

    *Size = 0;
    switch (Type)
    {
        case FWP_EMPTY:
        case FWP_UINT8:
        case FWP_UINT16:
        case FWP_UINT32:
        case FWP_INT8:
        case FWP_INT16:
        case FWP_INT32:
        case FWP_FLOAT:
            return STATUS_SUCCESS;

        case FWP_UINT64:
        case FWP_INT64:
        case FWP_DOUBLE:
            *Size = sizeof(UINT64);
            break;

        case FWP_BYTE_ARRAY16_TYPE:
            *Size = sizeof(FWP_BYTE_ARRAY16);
            break;

        case FWP_BYTE_ARRAY6_TYPE:
            *Size = sizeof(FWP_BYTE_ARRAY6);
            break;

        case FWP_BYTE_BLOB_TYPE:
        case FWP_SECURITY_DESCRIPTOR_TYPE:
        case FWP_TOKEN_ACCESS_INFORMATION_TYPE:
            if (Value->byteBlob == NULL)
            {
                return STATUS_FWP_NULL_POINTER;
            }
            *Size = sizeof(FWP_BYTE_BLOB) + Value->byteBlob->size;
            break;

        case FWP_SID:
            if (Value->sid == NULL || !RtlValidSid(Value->sid))
            {
                return STATUS_FWP_NULL_POINTER;
            }
            *Size = RtlLengthSid(Value->sid);
            break;

        case FWP_UNICODE_STRING_TYPE:
            if (Value->unicodeString == NULL)
            {
                return STATUS_FWP_NULL_POINTER;
            }
            *Size = (wcslen(Value->unicodeString) + 1) * sizeof(WCHAR);
            break;

        case FWP_V4_ADDR_MASK:
            *Size = sizeof(FWP_V4_ADDR_AND_MASK);
            break;

        case FWP_V6_ADDR_MASK:
            *Size = sizeof(FWP_V6_ADDR_AND_MASK);
            break;

        case FWP_RANGE_TYPE:
            if (Value->rangeValue == NULL ||
                Value->rangeValue->valueLow.type >= FWP_SINGLE_DATA_TYPE_MAX ||
                Value->rangeValue->valueHigh.type >= FWP_SINGLE_DATA_TYPE_MAX)
            {
                return STATUS_FWP_INVALID_RANGE;
            }
            Status = WfpValueSize(Value->rangeValue->valueLow.type,
                                  (const FWP_CONDITION_VALUE0 *)&Value->rangeValue->valueLow,
                                  &Low);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            Status = WfpValueSize(Value->rangeValue->valueHigh.type,
                                  (const FWP_CONDITION_VALUE0 *)&Value->rangeValue->valueHigh,
                                  &High);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            *Size = sizeof(FWP_RANGE0) + ALIGN_UP_BY(Low, sizeof(UINT64)) + High;
            break;

        default:
            return STATUS_FWP_TYPE_MISMATCH;
    }

    if (Type != FWP_RANGE_TYPE && Value->uint64 == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }
    *Size = ALIGN_UP_BY(*Size, sizeof(UINT64));
    return STATUS_SUCCESS;
}

static
VOID
WfpCopyValue(
    _Out_ FWP_CONDITION_VALUE0 *Target,
    _In_ const FWP_CONDITION_VALUE0 *Source,
    _Inout_ PUCHAR *Cursor)
{
    FWP_BYTE_BLOB *Blob;
    FWP_RANGE0 *Range;
    SIZE_T Size;

    *Target = *Source;
    if (!NT_SUCCESS(WfpValueSize(Source->type, Source, &Size)) || Size == 0)
    {
        return;
    }

    Target->uint64 = (UINT64 *)*Cursor;
    switch (Source->type)
    {
        case FWP_BYTE_BLOB_TYPE:
        case FWP_SECURITY_DESCRIPTOR_TYPE:
        case FWP_TOKEN_ACCESS_INFORMATION_TYPE:
            Blob = (FWP_BYTE_BLOB *)*Cursor;
            Blob->size = Source->byteBlob->size;
            Blob->data = (UINT8 *)(Blob + 1);
            RtlCopyMemory(Blob->data, Source->byteBlob->data, Blob->size);
            *Cursor += Size;
            break;

        case FWP_SID:
            RtlCopyMemory(*Cursor, Source->sid, RtlLengthSid(Source->sid));
            *Cursor += Size;
            break;

        case FWP_UNICODE_STRING_TYPE:
            RtlCopyMemory(*Cursor, Source->unicodeString, (wcslen(Source->unicodeString) + 1) * sizeof(WCHAR));
            *Cursor += Size;
            break;

        case FWP_RANGE_TYPE:
            Range = (FWP_RANGE0 *)*Cursor;
            *Cursor += sizeof(FWP_RANGE0);
            WfpCopyValue((FWP_CONDITION_VALUE0 *)&Range->valueLow,
                         (const FWP_CONDITION_VALUE0 *)&Source->rangeValue->valueLow,
                         Cursor);
            WfpCopyValue((FWP_CONDITION_VALUE0 *)&Range->valueHigh,
                         (const FWP_CONDITION_VALUE0 *)&Source->rangeValue->valueHigh,
                         Cursor);
            *Cursor = (PUCHAR)Range + Size;
            break;

        case FWP_UINT64:
        case FWP_INT64:
        case FWP_DOUBLE:
            RtlCopyMemory(*Cursor, Source->uint64, sizeof(UINT64));
            *Cursor += Size;
            break;

        case FWP_BYTE_ARRAY16_TYPE:
            RtlCopyMemory(*Cursor, Source->byteArray16, sizeof(FWP_BYTE_ARRAY16));
            *Cursor += Size;
            break;

        case FWP_BYTE_ARRAY6_TYPE:
            RtlCopyMemory(*Cursor, Source->byteArray6, sizeof(FWP_BYTE_ARRAY6));
            *Cursor += Size;
            break;

        case FWP_V4_ADDR_MASK:
            RtlCopyMemory(*Cursor, Source->v4AddrMask, sizeof(FWP_V4_ADDR_AND_MASK));
            *Cursor += Size;
            break;

        default:
            RtlCopyMemory(*Cursor, Source->v6AddrMask, sizeof(FWP_V6_ADDR_AND_MASK));
            *Cursor += Size;
            break;
    }
}

static
BOOLEAN
WfpFilterPrecedes(
    _In_ PWFP_FILTER Filter,
    _In_ PWFP_FILTER Other)
{
    if (Filter->SubLayer == Other->SubLayer)
    {
        return Filter->Weight > Other->Weight;
    }
    if (Filter->SubLayer->Weight != Other->SubLayer->Weight)
    {
        return Filter->SubLayer->Weight > Other->SubLayer->Weight;
    }
    return (ULONG_PTR)Filter->SubLayer > (ULONG_PTR)Other->SubLayer;
}

static
VOID
WfpInsertFilterLocked(
    _In_ PWFP_FILTER Filter)
{
    PWFP_FILTER Other;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
    {
        Other = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (Other->LayerId == Filter->LayerId && WfpFilterPrecedes(Filter, Other))
        {
            break;
        }
    }
    InsertTailList(Entry, &Filter->Link);
}

NTSTATUS
NTAPI
FwpmFilterAdd0(
    _In_ HANDLE engineHandle,
    _In_ const FWPM_FILTER0 *filter,
    _In_opt_ PSECURITY_DESCRIPTOR sd,
    _Out_opt_ UINT64 *id)
{
    static const GUID Zero;
    PWFP_SESSION Session;
    PWFP_SUBLAYER SubLayer;
    PWFP_CALLOUT Callout = NULL;
    PWFP_GENERAL_CONTEXT Context = NULL;
    PWFP_FILTER Filter, Other;
    PLIST_ENTRY Entry;
    BOOLEAN Implicit, IsCallout;
    UINT16 LayerId, FieldId;
    SIZE_T Size, ValueSize, NameSize, DescriptionSize, DataSize;
    PUCHAR Cursor;
    UINT64 Weight;
    NTSTATUS Status;
    KIRQL OldIrql;
    ULONG Index;

    UNREFERENCED_PARAMETER(sd);

    if (filter == NULL || (filter->numFilterConditions != 0 && filter->filterCondition == NULL) ||
        (filter->providerData.size != 0 && filter->providerData.data == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }
    NameSize = filter->displayData.name != NULL ? (wcslen(filter->displayData.name) + 1) * sizeof(WCHAR) : 0;
    DescriptionSize = filter->displayData.description != NULL ?
                      (wcslen(filter->displayData.description) + 1) * sizeof(WCHAR) : 0;
    DataSize = filter->providerData.size;

    Status = WfpBeginOperation(engineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (!WfpFindLayer(&filter->layerKey, &LayerId))
    {
        return WfpEndOperation(Implicit, STATUS_FWP_LAYER_NOT_FOUND);
    }

    switch (filter->action.type)
    {
        case FWP_ACTION_BLOCK:
        case FWP_ACTION_PERMIT:
            IsCallout = FALSE;
            break;

        case FWP_ACTION_CALLOUT_TERMINATING:
        case FWP_ACTION_CALLOUT_INSPECTION:
        case FWP_ACTION_CALLOUT_UNKNOWN:
            IsCallout = TRUE;
            break;

        default:
            return WfpEndOperation(Implicit, STATUS_FWP_INVALID_ACTION_TYPE);
    }

    switch (filter->weight.type)
    {
        case FWP_EMPTY:
            Weight = (UINT64)filter->numFilterConditions << 32;
            break;

        case FWP_UINT8:
            if (filter->weight.uint8 > 15)
            {
                return WfpEndOperation(Implicit, STATUS_FWP_INVALID_WEIGHT);
            }
            Weight = ((UINT64)filter->weight.uint8 << 60) | ((UINT64)filter->numFilterConditions << 32);
            break;

        case FWP_UINT64:
            if (filter->weight.uint64 == NULL)
            {
                return WfpEndOperation(Implicit, STATUS_FWP_NULL_POINTER);
            }
            Weight = *filter->weight.uint64;
            break;

        default:
            return WfpEndOperation(Implicit, STATUS_FWP_INVALID_WEIGHT);
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    SubLayer = IsEqualGUID(&filter->subLayerKey, &Zero) ? &WfpUniversalSubLayer : WfpFindSubLayerLocked(&filter->subLayerKey);
    if (SubLayer == NULL)
    {
        Status = STATUS_FWP_SUBLAYER_NOT_FOUND;
    }
    else if (IsCallout)
    {
        Callout = WfpFindCalloutByKeyLocked(&filter->action.calloutKey);
        if (Callout == NULL || !Callout->Added || (Callout->State & WFP_STATE_DELETE_PENDING))
        {
            Callout = NULL;
            Status = STATUS_FWP_CALLOUT_NOT_FOUND;
        }
        else if (Callout->LayerId != LayerId)
        {
            Callout = NULL;
            Status = STATUS_FWP_INCOMPATIBLE_LAYER;
        }
        else
        {
            Callout->References++;
        }
    }
    if (NT_SUCCESS(Status) && filter->providerKey != NULL && WfpFindProviderLocked(filter->providerKey) == NULL)
    {
        Status = STATUS_FWP_PROVIDER_NOT_FOUND;
    }
    if (NT_SUCCESS(Status) && (filter->flags & FWPM_FILTER_FLAG_HAS_PROVIDER_CONTEXT))
    {
        Context = WfpFindGeneralContextLocked(&filter->providerContextKey, 0);
        if (Context == NULL)
        {
            Status = STATUS_FWP_PROVIDER_CONTEXT_NOT_FOUND;
        }
        else if (Context->Owner != NULL && Context->Owner != Session)
        {
            Status = STATUS_FWP_LIFETIME_MISMATCH;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    Size = sizeof(*Filter) + filter->numFilterConditions * sizeof(FWPS_FILTER_CONDITION0) +
           ALIGN_UP_BY(NameSize, sizeof(UINT64)) + ALIGN_UP_BY(DescriptionSize, sizeof(UINT64)) +
           ALIGN_UP_BY(DataSize, sizeof(UINT64));
    if (Context != NULL)
    {
        Size += WFP_CONTEXT_COPY_SIZE(Context->Length);
    }
    for (Index = 0; NT_SUCCESS(Status) && Index < filter->numFilterConditions; Index++)
    {
        if (!WfpFindField(LayerId, &filter->filterCondition[Index].fieldKey, &FieldId))
        {
            Status = STATUS_FWP_CONDITION_NOT_FOUND;
        }
        else if (filter->filterCondition[Index].matchType >= FWP_MATCH_TYPE_MAX)
        {
            Status = STATUS_FWP_MATCH_TYPE_MISMATCH;
        }
        else
        {
            Status = WfpValueSize(filter->filterCondition[Index].conditionValue.type,
                                  &filter->filterCondition[Index].conditionValue,
                                  &ValueSize);
            Size += ValueSize;
        }
    }

    Filter = NULL;
    if (NT_SUCCESS(Status))
    {
        Filter = ExAllocatePoolWithTag(NonPagedPoolNx, Size, WFP_TAG);
        if (Filter == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    if (!NT_SUCCESS(Status))
    {
        if (Callout != NULL)
        {
            WfpDereferenceCallout(Callout);
        }
        return WfpEndOperation(Implicit, Status);
    }

    RtlZeroMemory(Filter, Size);
    Filter->References = 1;
    Filter->Key = filter->filterKey;
    if (IsEqualGUID(&Filter->Key, &Zero))
    {
        ExUuidCreate(&Filter->Key);
    }
    Filter->LayerId = LayerId;
    Filter->State = WFP_STATE_UNCOMMITTED;
    Filter->Owner = (Session->Flags & FWPM_SESSION_FLAG_DYNAMIC) ? Session : NULL;
    Filter->SubLayer = SubLayer;
    Filter->Callout = Callout;
    Filter->Weight = Weight;
    Filter->Flags = filter->flags;
    Filter->Runtime.weight.type = FWP_UINT64;
    Filter->Runtime.weight.uint64 = &Filter->Weight;
    Filter->Runtime.subLayerWeight = SubLayer->Weight;
    Filter->Runtime.flags = (filter->flags & FWPM_FILTER_FLAG_CLEAR_ACTION_RIGHT) ? FWPS_FILTER_FLAG_CLEAR_ACTION_RIGHT : 0;
    Filter->Runtime.numFilterConditions = filter->numFilterConditions;
    Filter->Runtime.filterCondition = (FWPS_FILTER_CONDITION0 *)(Filter + 1);
    Filter->Runtime.action.type = filter->action.type;
    Filter->Runtime.action.calloutId = Callout != NULL ? Callout->Id : 0;
    Filter->Runtime.context = filter->rawContext;
    Filter->SubLayerKey = SubLayer->Key;
    if (filter->providerKey != NULL)
    {
        Filter->HasProvider = TRUE;
        Filter->ProviderKey = *filter->providerKey;
    }
    Filter->WeightType = filter->weight.type;
    if (filter->weight.type == FWP_UINT8)
    {
        Filter->WeightValue = filter->weight.uint8;
    }
    else if (filter->weight.type == FWP_UINT64)
    {
        Filter->WeightValue = *filter->weight.uint64;
    }

    Cursor = (PUCHAR)(Filter->Runtime.filterCondition + filter->numFilterConditions);
    for (Index = 0; Index < filter->numFilterConditions; Index++)
    {
        WfpFindField(LayerId, &filter->filterCondition[Index].fieldKey, &FieldId);
        Filter->Runtime.filterCondition[Index].fieldId = FieldId;
        Filter->Runtime.filterCondition[Index].matchType = filter->filterCondition[Index].matchType;
        WfpCopyValue(&Filter->Runtime.filterCondition[Index].conditionValue,
                     &filter->filterCondition[Index].conditionValue,
                     &Cursor);
    }
    Cursor = ALIGN_UP_POINTER_BY(Cursor, sizeof(UINT64));
    if (NameSize != 0)
    {
        Filter->Name = (PWSTR)Cursor;
        RtlCopyMemory(Cursor, filter->displayData.name, NameSize);
        Cursor += ALIGN_UP_BY(NameSize, sizeof(UINT64));
    }
    if (DescriptionSize != 0)
    {
        Filter->Description = (PWSTR)Cursor;
        RtlCopyMemory(Cursor, filter->displayData.description, DescriptionSize);
        Cursor += ALIGN_UP_BY(DescriptionSize, sizeof(UINT64));
    }
    if (DataSize != 0)
    {
        Filter->ProviderData.size = (UINT32)DataSize;
        Filter->ProviderData.data = Cursor;
        RtlCopyMemory(Cursor, filter->providerData.data, DataSize);
        Cursor += ALIGN_UP_BY(DataSize, sizeof(UINT64));
    }
    if (Context != NULL)
    {
        PWFP_CONTEXT_COPY ContextCopy = (PWFP_CONTEXT_COPY)Cursor;

        RtlCopyMemory(&ContextCopy->Data, &Context->Data, Context->Length);
        WfpUnpackContext(ContextCopy, Context->Length);
        Filter->ProviderContext = ContextCopy;
        Filter->Runtime.context = Context->Data.Id;
        if (Callout != NULL && (Callout->Management->Flags & FWPM_CALLOUT_FLAG_USES_PROVIDER_CONTEXT))
        {
            Filter->Runtime.providerContext = (FWPM_PROVIDER_CONTEXT0 *)&ContextCopy->Context;
        }
        Cursor += WFP_CONTEXT_COPY_SIZE(Context->Length);
    }
    ASSERT(Cursor <= (PUCHAR)Filter + Size);

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
    {
        Other = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (IsEqualGUID(&Other->Key, &Filter->Key) && !(Other->State & WFP_STATE_DELETE_PENDING))
        {
            Status = STATUS_FWP_ALREADY_EXISTS;
            break;
        }
    }
    if (NT_SUCCESS(Status))
    {
        Filter->Runtime.filterId = ++WfpNextFilterId;
        if (filter->weight.type != FWP_UINT64)
        {
            Filter->Weight |= 0xFFFFFFFF - (UINT32)++WfpFilterSequence;
        }
        WfpInsertFilterLocked(Filter);
        if (id != NULL)
        {
            *id = Filter->Runtime.filterId;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    if (!NT_SUCCESS(Status))
    {
        WfpDereferenceFilter(Filter);
    }
    return WfpEndOperation(Implicit, Status);
}

static
PWFP_FILTER
WfpFindFilterLocked(
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id)
{
    PWFP_FILTER Filter;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
    {
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (Filter->State & WFP_STATE_DELETE_PENDING)
        {
            continue;
        }
        if (Key != NULL ? IsEqualGUID(&Filter->Key, Key) : Filter->Runtime.filterId == Id)
        {
            return Filter;
        }
    }
    return NULL;
}

static
NTSTATUS
WfpDeleteFilter(
    _In_ HANDLE EngineHandle,
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id)
{
    PWFP_SESSION Session;
    PWFP_FILTER Filter;
    BOOLEAN Implicit;
    NTSTATUS Status;
    KIRQL OldIrql;

    Status = WfpBeginOperation(EngineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Filter = WfpFindFilterLocked(Key, Id);
    if (Filter == NULL)
    {
        Status = STATUS_FWP_FILTER_NOT_FOUND;
    }
    else
    {
        Filter->State |= WFP_STATE_DELETE_PENDING;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    return WfpEndOperation(Implicit, Status);
}

NTSTATUS
NTAPI
FwpmFilterDeleteByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key)
{
    if (key == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return WfpDeleteFilter(engineHandle, key, 0);
}

NTSTATUS
NTAPI
FwpmFilterDeleteById0(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id)
{
    return WfpDeleteFilter(engineHandle, NULL, id);
}

static
SIZE_T
WfpFilterCopySize(
    _In_ PWFP_FILTER Filter)
{
    SIZE_T Size, ValueSize;
    ULONG Index;

    Size = ALIGN_UP_BY(sizeof(FWPM_FILTER0), sizeof(UINT64)) + 2 * sizeof(UINT64) + sizeof(GUID) +
           Filter->Runtime.numFilterConditions * sizeof(FWPM_FILTER_CONDITION0);
    for (Index = 0; Index < Filter->Runtime.numFilterConditions; Index++)
    {
        WfpValueSize(Filter->Runtime.filterCondition[Index].conditionValue.type,
                     &Filter->Runtime.filterCondition[Index].conditionValue,
                     &ValueSize);
        Size += ValueSize;
    }
    if (Filter->Name != NULL)
    {
        Size += ALIGN_UP_BY((wcslen(Filter->Name) + 1) * sizeof(WCHAR), sizeof(UINT64));
    }
    if (Filter->Description != NULL)
    {
        Size += ALIGN_UP_BY((wcslen(Filter->Description) + 1) * sizeof(WCHAR), sizeof(UINT64));
    }
    return Size + ALIGN_UP_BY(Filter->ProviderData.size, sizeof(UINT64));
}

static
VOID
WfpBuildFilterCopy(
    _In_ PWFP_FILTER Filter,
    _Out_writes_bytes_(Size) FWPM_FILTER0 *Copy,
    _In_ SIZE_T Size)
{
    FWPM_FILTER_CONDITION0 *Conditions;
    PUCHAR Cursor;
    SIZE_T Length;
    ULONG Index;

    ASSERT(Size == WfpFilterCopySize(Filter));

    RtlZeroMemory(Copy, Size);
    Cursor = (PUCHAR)Copy + ALIGN_UP_BY(sizeof(*Copy), sizeof(UINT64));
    Copy->filterKey = Filter->Key;
    Copy->flags = Filter->Flags;
    Copy->layerKey = WfpLayers[Filter->LayerId].Key;
    Copy->subLayerKey = Filter->SubLayerKey;
    Copy->weight.type = Filter->WeightType;
    if (Filter->WeightType == FWP_UINT8)
    {
        Copy->weight.uint8 = (UINT8)Filter->WeightValue;
    }
    else if (Filter->WeightType == FWP_UINT64)
    {
        Copy->weight.uint64 = (UINT64 *)Cursor;
        *Copy->weight.uint64 = Filter->WeightValue;
    }
    Cursor += sizeof(UINT64);
    Copy->effectiveWeight.type = FWP_UINT64;
    Copy->effectiveWeight.uint64 = (UINT64 *)Cursor;
    *Copy->effectiveWeight.uint64 = Filter->Weight;
    Cursor += sizeof(UINT64);
    if (Filter->HasProvider)
    {
        Copy->providerKey = (GUID *)Cursor;
        *Copy->providerKey = Filter->ProviderKey;
    }
    Cursor += sizeof(GUID);
    Copy->action.type = Filter->Runtime.action.type;
    if (Filter->Callout != NULL)
    {
        Copy->action.calloutKey = Filter->Callout->Key;
    }
    if (Filter->ProviderContext != NULL)
    {
        Copy->providerContextKey = Filter->ProviderContext->Data.Key;
    }
    else
    {
        Copy->rawContext = Filter->Runtime.context;
    }
    Copy->filterId = Filter->Runtime.filterId;

    Copy->numFilterConditions = Filter->Runtime.numFilterConditions;
    Conditions = (FWPM_FILTER_CONDITION0 *)Cursor;
    Copy->filterCondition = Copy->numFilterConditions != 0 ? Conditions : NULL;
    Cursor = (PUCHAR)(Conditions + Copy->numFilterConditions);
    for (Index = 0; Index < Copy->numFilterConditions; Index++)
    {
        Conditions[Index].fieldKey = WfpLayers[Filter->LayerId].Fields[Filter->Runtime.filterCondition[Index].fieldId];
        Conditions[Index].matchType = Filter->Runtime.filterCondition[Index].matchType;
        WfpCopyValue(&Conditions[Index].conditionValue,
                     &Filter->Runtime.filterCondition[Index].conditionValue,
                     &Cursor);
    }

    Cursor = ALIGN_UP_POINTER_BY(Cursor, sizeof(UINT64));
    if (Filter->Name != NULL)
    {
        Length = (wcslen(Filter->Name) + 1) * sizeof(WCHAR);
        Copy->displayData.name = (PWSTR)Cursor;
        RtlCopyMemory(Cursor, Filter->Name, Length);
        Cursor += ALIGN_UP_BY(Length, sizeof(UINT64));
    }
    if (Filter->Description != NULL)
    {
        Length = (wcslen(Filter->Description) + 1) * sizeof(WCHAR);
        Copy->displayData.description = (PWSTR)Cursor;
        RtlCopyMemory(Cursor, Filter->Description, Length);
        Cursor += ALIGN_UP_BY(Length, sizeof(UINT64));
    }
    if (Filter->ProviderData.size != 0)
    {
        Copy->providerData.size = Filter->ProviderData.size;
        Copy->providerData.data = Cursor;
        RtlCopyMemory(Cursor, Filter->ProviderData.data, Filter->ProviderData.size);
        Cursor += ALIGN_UP_BY(Filter->ProviderData.size, sizeof(UINT64));
    }
    ASSERT(Cursor == (PUCHAR)Copy + Size);
}

NTSTATUS
WfpQueryFilter(
    _In_ HANDLE EngineHandle,
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id,
    _Out_ FWPM_FILTER0 **Result,
    _Out_ PSIZE_T Size)
{
    PWFP_FILTER Filter;
    FWPM_FILTER0 *Copy;
    KIRQL OldIrql;

    if (Result == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    *Result = NULL;
    *Size = 0;

    WfpInitialize();
    if (WfpFindSession(EngineHandle) == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Filter = WfpFindFilterLocked(Key, Id);
    if (Filter != NULL)
    {
        InterlockedIncrement(&Filter->References);
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (Filter == NULL)
    {
        return STATUS_FWP_FILTER_NOT_FOUND;
    }

    *Size = WfpFilterCopySize(Filter);
    Copy = ExAllocatePoolWithTag(NonPagedPoolNx, *Size, WFP_TAG);
    if (Copy == NULL)
    {
        WfpDereferenceFilter(Filter);
        *Size = 0;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    WfpBuildFilterCopy(Filter, Copy, *Size);
    WfpDereferenceFilter(Filter);
    *Result = Copy;
    return STATUS_SUCCESS;
}

static
NTSTATUS
WfpGetFilter(
    _In_ HANDLE EngineHandle,
    _In_opt_ const GUID *Key,
    _In_ UINT64 Id,
    _Out_ FWPM_FILTER0 **Result)
{
    SIZE_T Size;

    return WfpQueryFilter(EngineHandle, Key, Id, Result, &Size);
}

NTSTATUS
NTAPI
FwpmFilterGetByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Out_ FWPM_FILTER0 **filter)
{
    if (key == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return WfpGetFilter(engineHandle, key, 0, filter);
}

NTSTATUS
NTAPI
FwpmFilterGetById0(
    _In_ HANDLE engineHandle,
    _In_ UINT64 id,
    _Out_ FWPM_FILTER0 **filter)
{
    return WfpGetFilter(engineHandle, NULL, id, filter);
}

VOID
NTAPI
FwpmFreeMemory0(
    _Inout_ PVOID *p)
{
    if (p != NULL && *p != NULL)
    {
        ExFreePoolWithTag(*p, WFP_TAG);
        *p = NULL;
    }
}

static
BOOLEAN
WfpFilterMatchesEnumLocked(
    _In_ PWFP_FILTER Filter,
    _In_opt_ const FWPM_FILTER_ENUM_TEMPLATE0 *Template)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Filter->LayerId < WfpLayerCount);

    if (Filter->State & (WFP_STATE_DELETE_PENDING | WFP_STATE_UNCOMMITTED))
    {
        return FALSE;
    }
    if (Template == NULL)
    {
        return TRUE;
    }
    if (!IsEqualGUID(&WfpLayers[Filter->LayerId].Key, &Template->layerKey) ||
        (Template->flags & FWP_FILTER_ENUM_FLAG_BOOTTIME_ONLY))
    {
        return FALSE;
    }
    if ((Filter->Flags & FWPM_FILTER_FLAG_DISABLED) && !(Template->flags & FWP_FILTER_ENUM_FLAG_INCLUDE_DISABLED))
    {
        return FALSE;
    }
    if (Template->providerKey != NULL &&
        (!Filter->HasProvider || !IsEqualGUID(&Filter->ProviderKey, Template->providerKey)))
    {
        return FALSE;
    }
    if (Template->calloutKey != NULL &&
        (Filter->Callout == NULL || !IsEqualGUID(&Filter->Callout->Key, Template->calloutKey)))
    {
        return FALSE;
    }
    /* FIXME: the template conditions, enumType and the SORTED/BEST_TERMINATING_MATCH flags do not narrow the enumeration */
    return (Filter->Runtime.action.type & Template->actionMask) != 0;
}

static
PWFP_ENUM
WfpFindEnumLocked(
    _In_ PWFP_SESSION Session,
    _In_ HANDLE Handle,
    _In_ WFP_ENUM_KIND Kind)
{
    PWFP_ENUM Enum;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = WfpEnums.Flink; Entry != &WfpEnums; Entry = Entry->Flink)
    {
        Enum = CONTAINING_RECORD(Entry, WFP_ENUM, Link);
        if ((HANDLE)Enum == Handle)
        {
            return Enum->Owner == Session && Enum->Kind == Kind ? Enum : NULL;
        }
    }
    return NULL;
}

NTSTATUS
NTAPI
FwpmFilterCreateEnumHandle0(
    _In_ HANDLE engineHandle,
    _In_opt_ const FWPM_FILTER_ENUM_TEMPLATE0 *enumTemplate,
    _Out_ HANDLE *enumHandle)
{
    PWFP_ENUM Enum;
    PWFP_SESSION Session;
    PWFP_FILTER Filter;
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (enumHandle == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }
    *enumHandle = NULL;

    WfpInitialize();
    Session = WfpFindSession(engineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
    {
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (WfpFilterMatchesEnumLocked(Filter, enumTemplate))
        {
            Count++;
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    Enum = ExAllocatePoolWithTag(NonPagedPoolNx,
                                 FIELD_OFFSET(WFP_ENUM, Ids) + max(Count, 1UL) * sizeof(UINT64),
                                 WFP_TAG);
    if (Enum == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Enum->Owner = Session;
    Enum->Kind = WfpEnumFilter;
    Enum->Count = 0;
    Enum->Next = 0;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters && Enum->Count < Count; Entry = Entry->Flink)
    {
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (WfpFilterMatchesEnumLocked(Filter, enumTemplate))
        {
            Enum->Ids[Enum->Count++] = Filter->Runtime.filterId;
        }
    }
    if (WfpFindSessionLocked(engineHandle) != Session)
    {
        KeReleaseSpinLock(&WfpLock, OldIrql);
        ExFreePoolWithTag(Enum, WFP_TAG);
        return STATUS_INVALID_HANDLE;
    }
    InsertTailList(&WfpEnums, &Enum->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);

    ASSERT(Enum->Count <= Count);
    *enumHandle = (HANDLE)Enum;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FwpmFilterEnum0(
    _In_ HANDLE engineHandle,
    _In_ HANDLE enumHandle,
    _In_ UINT32 numEntriesRequested,
    _Outptr_result_buffer_(*numEntriesReturned) FWPM_FILTER0 ***entries,
    _Out_ UINT32 *numEntriesReturned)
{
    PWFP_FILTER *Filters = NULL;
    PWFP_ENUM Enum;
    PWFP_SESSION Session;
    PWFP_FILTER Filter;
    FWPM_FILTER0 **Array;
    PUCHAR Cursor;
    SIZE_T Size, Copy;
    ULONG Count = 0, Wanted, Index;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (entries == NULL || numEntriesReturned == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }
    *entries = NULL;
    *numEntriesReturned = 0;

    WfpInitialize();
    Session = WfpFindSession(engineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Enum = WfpFindEnumLocked(Session, enumHandle, WfpEnumFilter);
    if (Enum == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        ASSERT(Enum->Next <= Enum->Count);
        Wanted = min(numEntriesRequested, Enum->Count - Enum->Next);
        if (Wanted != 0)
        {
            Filters = ExAllocatePoolWithTag(NonPagedPoolNx, Wanted * sizeof(*Filters), WFP_TAG);
            if (Filters == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
        }
        while (Filters != NULL && Count < Wanted && Enum->Next < Enum->Count)
        {
            Filter = WfpFindFilterLocked(NULL, Enum->Ids[Enum->Next++]);
            if (Filter != NULL && !(Filter->State & WFP_STATE_UNCOMMITTED))
            {
                InterlockedIncrement(&Filter->References);
                Filters[Count++] = Filter;
            }
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (!NT_SUCCESS(Status) || Count == 0)
    {
        if (Filters != NULL)
        {
            ExFreePoolWithTag(Filters, WFP_TAG);
        }
        return Status;
    }

    Size = ALIGN_UP_BY(Count * sizeof(*Array), sizeof(UINT64));
    for (Index = 0; Index < Count; Index++)
    {
        Size += ALIGN_UP_BY(WfpFilterCopySize(Filters[Index]), sizeof(UINT64));
    }

    Array = ExAllocatePoolWithTag(NonPagedPoolNx, Size, WFP_TAG);
    if (Array == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        Cursor = (PUCHAR)Array + ALIGN_UP_BY(Count * sizeof(*Array), sizeof(UINT64));
        for (Index = 0; Index < Count; Index++)
        {
            Copy = WfpFilterCopySize(Filters[Index]);
            Array[Index] = (FWPM_FILTER0 *)Cursor;
            WfpBuildFilterCopy(Filters[Index], Array[Index], Copy);
            Cursor += ALIGN_UP_BY(Copy, sizeof(UINT64));
        }
        ASSERT(Cursor == (PUCHAR)Array + Size);
        *entries = Array;
        *numEntriesReturned = Count;
    }

    for (Index = 0; Index < Count; Index++)
    {
        WfpDereferenceFilter(Filters[Index]);
    }
    ExFreePoolWithTag(Filters, WFP_TAG);
    return Status;
}

static
NTSTATUS
WfpDestroyEnum(
    _In_ HANDLE EngineHandle,
    _In_ HANDLE EnumHandle,
    _In_ WFP_ENUM_KIND Kind)
{
    PWFP_ENUM Enum;
    PWFP_SESSION Session;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    WfpInitialize();
    Session = WfpFindSession(EngineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Enum = WfpFindEnumLocked(Session, EnumHandle, Kind);
    if (Enum != NULL)
    {
        RemoveEntryList(&Enum->Link);
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (Enum == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    ExFreePoolWithTag(Enum, WFP_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FwpmFilterDestroyEnumHandle0(
    _In_ HANDLE engineHandle,
    _Inout_ HANDLE enumHandle)
{
    return WfpDestroyEnum(engineHandle, enumHandle, WfpEnumFilter);
}

/* Hold the engine transaction across both passes so a deletion cannot
 * invalidate an ID between collecting it and copying its filter. */
NTSTATUS
WfpSnapshotFilters(
    _In_ HANDLE EngineHandle,
    _In_opt_ const FWPM_FILTER_ENUM_TEMPLATE0 *Template,
    _Outptr_result_buffer_(*Count) FWPM_FILTER0 ***Filters,
    _Out_ UINT32 *Count)
{
    PWFP_SESSION Session;
    BOOLEAN Implicit;
    HANDLE Enum;
    NTSTATUS Status, CloseStatus;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = WfpBeginOperation(EngineHandle, &Session, &Implicit);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Implicit || Session->InTransaction);
    Status = FwpmFilterCreateEnumHandle0(EngineHandle, Template, &Enum);
    if (NT_SUCCESS(Status))
    {
        Status = FwpmFilterEnum0(EngineHandle, Enum, MAXULONG, Filters, Count);
        CloseStatus = FwpmFilterDestroyEnumHandle0(EngineHandle, Enum);
        ASSERT(NT_SUCCESS(CloseStatus));
        if (NT_SUCCESS(Status) && !NT_SUCCESS(CloseStatus))
        {
            FwpmFreeMemory0((PVOID *)Filters);
            Status = CloseStatus;
        }
    }
    if (Implicit)
        KeReleaseSemaphore(&WfpTransactionLock, IO_NO_INCREMENT, 1, FALSE);
    return Status;
}

static
BOOLEAN
WfpCalloutMatchesEnumLocked(
    _In_ PWFP_CALLOUT Callout,
    _In_opt_ const FWPM_CALLOUT_ENUM_TEMPLATE0 *Template)
{
    static const GUID NullKey;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (!Callout->Added || (Callout->State & (WFP_STATE_DELETE_PENDING | WFP_STATE_UNCOMMITTED)))
    {
        return FALSE;
    }
    ASSERT(Callout->Management != NULL);
    ASSERT(Callout->LayerId < WfpLayerCount);
    if (Template == NULL)
    {
        return TRUE;
    }
    if (Template->providerKey != NULL &&
        (!Callout->Management->HasProvider || !IsEqualGUID(&Callout->Management->ProviderKey, Template->providerKey)))
    {
        return FALSE;
    }
    return IsEqualGUID(&Template->layerKey, &NullKey) || IsEqualGUID(&WfpLayers[Callout->LayerId].Key, &Template->layerKey);
}

static
BOOLEAN
WfpSubLayerMatchesEnumLocked(
    _In_ PWFP_SUBLAYER SubLayer,
    _In_opt_ const FWPM_SUBLAYER_ENUM_TEMPLATE0 *Template)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (SubLayer->State & (WFP_STATE_DELETE_PENDING | WFP_STATE_UNCOMMITTED))
    {
        return FALSE;
    }
    return Template == NULL ||
           Template->providerKey == NULL ||
           (SubLayer->Management.HasProvider && IsEqualGUID(&SubLayer->Management.ProviderKey, Template->providerKey));
}

static
ULONG
WfpCollectEnumLocked(
    _In_ WFP_ENUM_KIND Kind,
    _In_opt_ const VOID *Template,
    _Out_writes_opt_(Max) PUINT64 Ids,
    _In_ ULONG Max)
{
    PWFP_SUBLAYER SubLayer;
    PWFP_CALLOUT Callout;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Kind == WfpEnumCallout || Kind == WfpEnumSubLayer);

    if (Kind == WfpEnumCallout)
    {
        for (Entry = WfpCallouts.Flink; Entry != &WfpCallouts && (Ids == NULL || Count < Max); Entry = Entry->Flink)
        {
            Callout = CONTAINING_RECORD(Entry, WFP_CALLOUT, Link);
            if (WfpCalloutMatchesEnumLocked(Callout, Template))
            {
                if (Ids != NULL)
                {
                    Ids[Count] = Callout->Id;
                }
                Count++;
            }
        }
        return Count;
    }

    for (Entry = WfpSubLayers.Flink; Entry != &WfpSubLayers && (Ids == NULL || Count < Max); Entry = Entry->Flink)
    {
        SubLayer = CONTAINING_RECORD(Entry, WFP_SUBLAYER, Link);
        if (WfpSubLayerMatchesEnumLocked(SubLayer, Template))
        {
            if (Ids != NULL)
            {
                Ids[Count] = SubLayer->Id;
            }
            Count++;
        }
    }
    return Count;
}

static
PVOID
WfpFindEnumObjectLocked(
    _In_ WFP_ENUM_KIND Kind,
    _In_ UINT64 Id)
{
    PWFP_SUBLAYER SubLayer;
    PWFP_CALLOUT Callout;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Kind == WfpEnumCallout || Kind == WfpEnumSubLayer);

    if (Kind == WfpEnumCallout)
    {
        Callout = Id <= MAXUINT32 ? WfpFindCalloutById((UINT32)Id) : NULL;
        return Callout != NULL && WfpCalloutMatchesEnumLocked(Callout, NULL) ? Callout : NULL;
    }

    for (Entry = WfpSubLayers.Flink; Entry != &WfpSubLayers; Entry = Entry->Flink)
    {
        SubLayer = CONTAINING_RECORD(Entry, WFP_SUBLAYER, Link);
        if (SubLayer->Id == Id)
        {
            return WfpSubLayerMatchesEnumLocked(SubLayer, NULL) ? SubLayer : NULL;
        }
    }
    return NULL;
}

static
SIZE_T
WfpEnumEntrySizeLocked(
    _In_ WFP_ENUM_KIND Kind,
    _In_ PVOID Object)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Kind == WfpEnumCallout)
    {
        return ALIGN_UP_BY(sizeof(FWPM_CALLOUT0), sizeof(UINT64)) +
               WfpManagementCopySize(((PWFP_CALLOUT)Object)->Management);
    }
    ASSERT(Kind == WfpEnumSubLayer);
    return ALIGN_UP_BY(sizeof(FWPM_SUBLAYER0), sizeof(UINT64)) +
           WfpManagementCopySize(&((PWFP_SUBLAYER)Object)->Management);
}

static
VOID
WfpBuildEnumEntryLocked(
    _In_ WFP_ENUM_KIND Kind,
    _In_ PVOID Object,
    _Out_writes_bytes_(Size) PVOID Copy,
    _In_ SIZE_T Size)
{
    FWPM_SUBLAYER0 *SubLayerCopy;
    FWPM_CALLOUT0 *CalloutCopy;
    PWFP_SUBLAYER SubLayer;
    PWFP_CALLOUT Callout;
    PUCHAR Cursor;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Size == WfpEnumEntrySizeLocked(Kind, Object));

    RtlZeroMemory(Copy, Size);
    if (Kind == WfpEnumCallout)
    {
        Callout = Object;
        CalloutCopy = Copy;
        Cursor = (PUCHAR)Copy + ALIGN_UP_BY(sizeof(*CalloutCopy), sizeof(UINT64));
        CalloutCopy->calloutKey = Callout->Key;
        CalloutCopy->flags = Callout->Management->Flags | (Callout->Registered ? FWPM_CALLOUT_FLAG_REGISTERED : 0);
        CalloutCopy->applicableLayer = WfpLayers[Callout->LayerId].Key;
        CalloutCopy->calloutId = Callout->Id;
        WfpCopyManagement(Callout->Management, &CalloutCopy->displayData, &CalloutCopy->providerKey,
                          &CalloutCopy->providerData, &Cursor);
    }
    else
    {
        ASSERT(Kind == WfpEnumSubLayer);
        SubLayer = Object;
        SubLayerCopy = Copy;
        Cursor = (PUCHAR)Copy + ALIGN_UP_BY(sizeof(*SubLayerCopy), sizeof(UINT64));
        SubLayerCopy->subLayerKey = SubLayer->Key;
        SubLayerCopy->flags = SubLayer->Management.Flags;
        SubLayerCopy->weight = SubLayer->Weight;
        WfpCopyManagement(&SubLayer->Management, &SubLayerCopy->displayData, &SubLayerCopy->providerKey,
                          &SubLayerCopy->providerData, &Cursor);
    }
    ASSERT(Cursor == (PUCHAR)Copy + Size);
}

static
NTSTATUS
WfpGetCallout(
    _In_ HANDLE EngineHandle,
    _In_opt_ const GUID *Key,
    _In_ UINT32 Id,
    _Out_ FWPM_CALLOUT0 **Result)
{
    FWPM_CALLOUT0 *Copy = NULL;
    PWFP_CALLOUT Callout;
    NTSTATUS Status = STATUS_SUCCESS;
    SIZE_T Size;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Result == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }
    *Result = NULL;

    WfpInitialize();
    if (WfpFindSession(EngineHandle) == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Callout = Key != NULL ? WfpFindCalloutByKeyLocked(Key) : WfpFindCalloutById(Id);
    if (Callout == NULL || !Callout->Added || (Callout->State & WFP_STATE_DELETE_PENDING))
    {
        Status = STATUS_FWP_CALLOUT_NOT_FOUND;
    }
    else
    {
        Size = WfpEnumEntrySizeLocked(WfpEnumCallout, Callout);
        Copy = ExAllocatePoolWithTag(NonPagedPoolNx, Size, WFP_TAG);
        if (Copy == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            WfpBuildEnumEntryLocked(WfpEnumCallout, Callout, Copy, Size);
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    *Result = Copy;
    return Status;
}

NTSTATUS
NTAPI
FwpmCalloutGetByKey0(
    _In_ HANDLE engineHandle,
    _In_ const GUID *key,
    _Outptr_ FWPM_CALLOUT0 **callout)
{
    if (key == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }
    return WfpGetCallout(engineHandle, key, 0, callout);
}

NTSTATUS
NTAPI
FwpmCalloutGetById0(
    _In_ HANDLE engineHandle,
    _In_ UINT32 id,
    _Outptr_ FWPM_CALLOUT0 **callout)
{
    return WfpGetCallout(engineHandle, NULL, id, callout);
}

static
NTSTATUS
WfpCreateEnum(
    _In_ HANDLE EngineHandle,
    _In_ WFP_ENUM_KIND Kind,
    _In_opt_ const VOID *Template,
    _Out_ HANDLE *EnumHandle)
{
    PWFP_SESSION Session;
    PWFP_ENUM Enum;
    ULONG Count;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (EnumHandle == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }
    *EnumHandle = NULL;

    WfpInitialize();
    Session = WfpFindSession(EngineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Count = WfpCollectEnumLocked(Kind, Template, NULL, 0);
    KeReleaseSpinLock(&WfpLock, OldIrql);

    Enum = ExAllocatePoolWithTag(NonPagedPoolNx,
                                 FIELD_OFFSET(WFP_ENUM, Ids) + max(Count, 1UL) * sizeof(UINT64),
                                 WFP_TAG);
    if (Enum == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Enum->Owner = Session;
    Enum->Kind = Kind;
    Enum->Next = 0;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Enum->Count = WfpCollectEnumLocked(Kind, Template, Enum->Ids, Count);
    if (WfpFindSessionLocked(EngineHandle) != Session)
    {
        KeReleaseSpinLock(&WfpLock, OldIrql);
        ExFreePoolWithTag(Enum, WFP_TAG);
        return STATUS_INVALID_HANDLE;
    }
    InsertTailList(&WfpEnums, &Enum->Link);
    KeReleaseSpinLock(&WfpLock, OldIrql);

    ASSERT(Enum->Count <= Count);
    *EnumHandle = (HANDLE)Enum;
    return STATUS_SUCCESS;
}

static
NTSTATUS
WfpEnumObjects(
    _In_ HANDLE EngineHandle,
    _In_ HANDLE EnumHandle,
    _In_ WFP_ENUM_KIND Kind,
    _In_ UINT32 Requested,
    _Out_ PVOID **Entries,
    _Out_ UINT32 *Returned)
{
    PWFP_SESSION Session;
    PWFP_ENUM Enum;
    PVOID *Array = NULL;
    PVOID Object;
    PUCHAR Cursor;
    SIZE_T Size = 0, EntrySize;
    ULONG Count = 0, Index, End;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Entries == NULL || Returned == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }
    *Entries = NULL;
    *Returned = 0;

    WfpInitialize();
    Session = WfpFindSession(EngineHandle);
    if (Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Enum = WfpFindEnumLocked(Session, EnumHandle, Kind);
    if (Enum == NULL)
    {
        KeReleaseSpinLock(&WfpLock, OldIrql);
        return STATUS_INVALID_HANDLE;
    }

    ASSERT(Enum->Next <= Enum->Count);
    for (End = Enum->Next; End < Enum->Count && Count < Requested; End++)
    {
        Object = WfpFindEnumObjectLocked(Kind, Enum->Ids[End]);
        if (Object != NULL)
        {
            Size += ALIGN_UP_BY(WfpEnumEntrySizeLocked(Kind, Object), sizeof(UINT64));
            Count++;
        }
    }

    if (Count != 0)
    {
        Size += ALIGN_UP_BY(Count * sizeof(*Array), sizeof(UINT64));
        Array = ExAllocatePoolWithTag(NonPagedPoolNx, Size, WFP_TAG);
    }
    if (Count != 0 && Array == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else if (Count != 0)
    {
        Cursor = (PUCHAR)Array + ALIGN_UP_BY(Count * sizeof(*Array), sizeof(UINT64));
        Count = 0;
        for (Index = Enum->Next; Index < End; Index++)
        {
            Object = WfpFindEnumObjectLocked(Kind, Enum->Ids[Index]);
            if (Object != NULL)
            {
                EntrySize = WfpEnumEntrySizeLocked(Kind, Object);
                Array[Count++] = Cursor;
                WfpBuildEnumEntryLocked(Kind, Object, Cursor, EntrySize);
                Cursor += ALIGN_UP_BY(EntrySize, sizeof(UINT64));
            }
        }
        ASSERT(Cursor == (PUCHAR)Array + Size);
    }
    if (NT_SUCCESS(Status))
    {
        Enum->Next = End;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    if (NT_SUCCESS(Status) && Count != 0)
    {
        *Entries = Array;
        *Returned = Count;
    }
    return Status;
}

NTSTATUS
NTAPI
FwpmCalloutCreateEnumHandle0(
    _In_ HANDLE engineHandle,
    _In_opt_ const FWPM_CALLOUT_ENUM_TEMPLATE0 *enumTemplate,
    _Out_ HANDLE *enumHandle)
{
    return WfpCreateEnum(engineHandle, WfpEnumCallout, enumTemplate, enumHandle);
}

NTSTATUS
NTAPI
FwpmCalloutEnum0(
    _In_ HANDLE engineHandle,
    _In_ HANDLE enumHandle,
    _In_ UINT32 numEntriesRequested,
    _Outptr_result_buffer_(*numEntriesReturned) FWPM_CALLOUT0 ***entries,
    _Out_ UINT32 *numEntriesReturned)
{
    return WfpEnumObjects(engineHandle, enumHandle, WfpEnumCallout, numEntriesRequested,
                          (PVOID **)entries, numEntriesReturned);
}

NTSTATUS
NTAPI
FwpmCalloutDestroyEnumHandle0(
    _In_ HANDLE engineHandle,
    _Inout_ HANDLE enumHandle)
{
    return WfpDestroyEnum(engineHandle, enumHandle, WfpEnumCallout);
}

NTSTATUS
NTAPI
FwpmSubLayerCreateEnumHandle0(
    _In_ HANDLE engineHandle,
    _In_opt_ const FWPM_SUBLAYER_ENUM_TEMPLATE0 *enumTemplate,
    _Out_ HANDLE *enumHandle)
{
    return WfpCreateEnum(engineHandle, WfpEnumSubLayer, enumTemplate, enumHandle);
}

NTSTATUS
NTAPI
FwpmSubLayerEnum0(
    _In_ HANDLE engineHandle,
    _In_ HANDLE enumHandle,
    _In_ UINT32 numEntriesRequested,
    _Outptr_result_buffer_(*numEntriesReturned) FWPM_SUBLAYER0 ***entries,
    _Out_ UINT32 *numEntriesReturned)
{
    return WfpEnumObjects(engineHandle, enumHandle, WfpEnumSubLayer, numEntriesRequested,
                          (PVOID **)entries, numEntriesReturned);
}

NTSTATUS
NTAPI
FwpmSubLayerDestroyEnumHandle0(
    _In_ HANDLE engineHandle,
    _Inout_ HANDLE enumHandle)
{
    return WfpDestroyEnum(engineHandle, enumHandle, WfpEnumSubLayer);
}

static
NTSTATUS
WfpRegisterCallout(
    _In_ const GUID *Key,
    _In_ UINT32 Flags,
    _In_ UCHAR Version,
    _In_opt_ PVOID ClassifyFn,
    _In_opt_ FWPS_CALLOUT_NOTIFY_FN0 NotifyFn,
    _In_opt_ FWPS_CALLOUT_FLOW_DELETE_NOTIFY_FN0 FlowDeleteFn,
    _Out_opt_ UINT32 *CalloutId)
{
    PWFP_FILTER Filter, Existing = NULL, Next;
    PWFP_CALLOUT Callout, New;
    PLIST_ENTRY Entry;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    WfpInitialize();
    if (WfpNblPool == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    New = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*New), WFP_TAG);
    if (New == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(New, sizeof(*New));
    New->Key = *Key;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Callout = WfpFindCalloutByKeyLocked(Key);
    if (Callout != NULL && Callout->Registered)
    {
        Status = STATUS_FWP_ALREADY_EXISTS;
    }
    else
    {
        if (Callout == NULL)
        {
            Callout = New;
            New = NULL;
            Callout->Id = ++WfpNextCalloutId;
            InsertTailList(&WfpCallouts, &Callout->Link);
        }
        Callout->References++;
        Callout->Flags = Flags;
        Callout->Version = Version;
        Callout->ClassifyFn = ClassifyFn;
        Callout->NotifyFn = NotifyFn;
        Callout->FlowDeleteFn = FlowDeleteFn;
        Callout->Registered = TRUE;
        if (CalloutId != NULL)
        {
            *CalloutId = Callout->Id;
        }

        for (Entry = WfpFilters.Flink; Entry != &WfpFilters; Entry = Entry->Flink)
        {
            Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
            if (Filter->Callout == Callout && Filter->State == 0)
            {
                InterlockedIncrement(&Filter->References);
                Filter->Next = Existing;
                Existing = Filter;
            }
        }
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    if (New != NULL)
    {
        ExFreePoolWithTag(New, WFP_TAG);
    }

    for (Filter = Existing; Filter != NULL; Filter = Next)
    {
        Next = Filter->Next;
        WfpNotifyFilter(Filter, FWPS_CALLOUT_NOTIFY_ADD_FILTER, NULL);
        WfpDereferenceFilter(Filter);
    }
    return Status;
}

NTSTATUS
NTAPI
FwpsCalloutRegister0(
    _Inout_ void *deviceObject,
    _In_ const FWPS_CALLOUT0 *callout,
    _Out_opt_ UINT32 *calloutId)
{
    if (deviceObject == NULL || callout == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return WfpRegisterCallout(&callout->calloutKey,
                              callout->flags,
                              0,
                              callout->classifyFn,
                              callout->notifyFn,
                              callout->flowDeleteFn,
                              calloutId);
}

static
NTSTATUS
WfpRegisterCallout3(
    _Inout_ void *DeviceObject,
    _In_ const FWPS_CALLOUT3 *Callout,
    _In_ UCHAR Version,
    _Out_opt_ UINT32 *CalloutId)
{
    if (DeviceObject == NULL || Callout == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return WfpRegisterCallout(&Callout->calloutKey,
                              Callout->flags,
                              Version,
                              Callout->classifyFn,
                              (FWPS_CALLOUT_NOTIFY_FN0)Callout->notifyFn,
                              Callout->flowDeleteFn,
                              CalloutId);
}

NTSTATUS
NTAPI
FwpsCalloutRegister1(
    _Inout_ void *deviceObject,
    _In_ const FWPS_CALLOUT1 *callout,
    _Out_opt_ UINT32 *calloutId)
{
    return WfpRegisterCallout3(deviceObject, (const FWPS_CALLOUT3 *)callout, 1, calloutId);
}

NTSTATUS
NTAPI
FwpsCalloutRegister2(
    _Inout_ void *deviceObject,
    _In_ const FWPS_CALLOUT2 *callout,
    _Out_opt_ UINT32 *calloutId)
{
    return WfpRegisterCallout3(deviceObject, (const FWPS_CALLOUT3 *)callout, 2, calloutId);
}

NTSTATUS
NTAPI
FwpsCalloutRegister3(
    _Inout_ void *deviceObject,
    _In_ const FWPS_CALLOUT3 *callout,
    _Out_opt_ UINT32 *calloutId)
{
    return WfpRegisterCallout3(deviceObject, callout, 3, calloutId);
}

static
NTSTATUS
WfpUnregisterCallout(
    _In_opt_ const GUID *Key,
    _In_ UINT32 Id)
{
    PWFP_CALLOUT Callout;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    Callout = Key != NULL ? WfpFindCalloutByKeyLocked(Key) : WfpFindCalloutById(Id);
    if (Callout == NULL || !Callout->Registered)
    {
        Status = STATUS_FWP_CALLOUT_NOT_FOUND;
    }
    else if (Callout->FlowContexts != 0)
    {
        Status = STATUS_DEVICE_BUSY;
    }
    else
    {
        Callout->Registered = FALSE;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    WfpWaitForCallout(Callout);
    WfpDereferenceCallout(Callout);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FwpsCalloutUnregisterById0(
    _In_ const UINT32 calloutId)
{
    return WfpUnregisterCallout(NULL, calloutId);
}

NTSTATUS
NTAPI
FwpsCalloutUnregisterByKey0(
    _In_ const GUID *calloutKey)
{
    if (calloutKey == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return WfpUnregisterCallout(calloutKey, 0);
}

static
BOOLEAN
WfpNumber(
    _In_ FWP_DATA_TYPE Type,
    _In_ const FWP_CONDITION_VALUE0 *Value,
    _Out_ PUINT64 Number)
{
    switch (Type)
    {
        case FWP_UINT8:
            *Number = Value->uint8;
            return TRUE;

        case FWP_UINT16:
            *Number = Value->uint16;
            return TRUE;

        case FWP_UINT32:
            *Number = Value->uint32;
            return TRUE;

        case FWP_UINT64:
            *Number = *Value->uint64;
            return TRUE;

        default:
            return FALSE;
    }
}

static
SIZE_T
WfpBytes(
    _In_ FWP_DATA_TYPE Type,
    _In_ const FWP_CONDITION_VALUE0 *Value,
    _Out_ const UCHAR **Bytes)
{
    switch (Type)
    {
        case FWP_BYTE_ARRAY16_TYPE:
            *Bytes = Value->byteArray16->byteArray16;
            return sizeof(FWP_BYTE_ARRAY16);

        case FWP_BYTE_ARRAY6_TYPE:
            *Bytes = Value->byteArray6->byteArray6;
            return sizeof(FWP_BYTE_ARRAY6);

        case FWP_BYTE_BLOB_TYPE:
        case FWP_SECURITY_DESCRIPTOR_TYPE:
        case FWP_TOKEN_ACCESS_INFORMATION_TYPE:
            *Bytes = Value->byteBlob->data;
            return Value->byteBlob->size;

        case FWP_SID:
            *Bytes = (const UCHAR *)Value->sid;
            return FIELD_OFFSET(SID, SubAuthority[Value->sid->SubAuthorityCount]);

        case FWP_UNICODE_STRING_TYPE:
            *Bytes = (const UCHAR *)Value->unicodeString;
            return wcslen(Value->unicodeString) * sizeof(WCHAR);

        default:
            *Bytes = NULL;
            return 0;
    }
}

static
BOOLEAN
WfpCompare(
    _In_ const FWP_CONDITION_VALUE0 *Condition,
    _In_ const FWP_VALUE0 *Value,
    _Out_ PLONG Result)
{
    const FWP_CONDITION_VALUE0 *Incoming = (const FWP_CONDITION_VALUE0 *)Value;
    const UCHAR *Left, *Right;
    UINT64 A, B;
    SIZE_T LeftSize, RightSize, Index;

    if (WfpNumber(Value->type, Incoming, &A) && WfpNumber(Condition->type, Condition, &B))
    {
        *Result = A < B ? -1 : (A > B ? 1 : 0);
        return TRUE;
    }

    if (Value->type != Condition->type || Value->uint64 == NULL)
    {
        return FALSE;
    }

    LeftSize = WfpBytes(Value->type, Incoming, &Left);
    RightSize = WfpBytes(Condition->type, Condition, &Right);
    if (Left == NULL || Right == NULL)
    {
        return FALSE;
    }

    for (Index = 0; Index < min(LeftSize, RightSize); Index++)
    {
        if (Left[Index] != Right[Index])
        {
            *Result = Left[Index] < Right[Index] ? -1 : 1;
            return TRUE;
        }
    }
    *Result = LeftSize < RightSize ? -1 : (LeftSize > RightSize ? 1 : 0);
    return TRUE;
}

static
BOOLEAN
WfpMatchCondition(
    _In_ const FWPS_FILTER_CONDITION0 *Condition,
    _In_ const FWP_VALUE0 *Value)
{
    const FWP_CONDITION_VALUE0 *Incoming = (const FWP_CONDITION_VALUE0 *)Value;
    const FWP_V6_ADDR_AND_MASK *Mask6;
    LONG Result, High;
    UINT64 A, B;
    ULONG Index;
    BOOLEAN Equal;

    switch (Condition->matchType)
    {
        case FWP_MATCH_EQUAL:
        case FWP_MATCH_EQUAL_CASE_INSENSITIVE:
        case FWP_MATCH_NOT_EQUAL:
            if (Condition->conditionValue.type == FWP_V4_ADDR_MASK && Value->type == FWP_UINT32)
            {
                Equal = ((Value->uint32 ^ Condition->conditionValue.v4AddrMask->addr) &
                         Condition->conditionValue.v4AddrMask->mask) == 0;
            }
            else if (Condition->conditionValue.type == FWP_V6_ADDR_MASK && Value->type == FWP_BYTE_ARRAY16_TYPE)
            {
                Mask6 = Condition->conditionValue.v6AddrMask;
                Equal = Mask6->prefixLength <= 128;
                for (Index = 0; Equal && Index < Mask6->prefixLength; Index++)
                {
                    if ((Value->byteArray16->byteArray16[Index / 8] ^ Mask6->addr[Index / 8]) & (0x80 >> (Index % 8)))
                    {
                        Equal = FALSE;
                    }
                }
            }
            else if (WfpCompare(&Condition->conditionValue, Value, &Result))
            {
                Equal = (Result == 0);
            }
            else
            {
                return FALSE;
            }
            return Condition->matchType == FWP_MATCH_NOT_EQUAL ? !Equal : Equal;

        case FWP_MATCH_GREATER:
            return WfpCompare(&Condition->conditionValue, Value, &Result) && Result > 0;

        case FWP_MATCH_LESS:
            return WfpCompare(&Condition->conditionValue, Value, &Result) && Result < 0;

        case FWP_MATCH_GREATER_OR_EQUAL:
            return WfpCompare(&Condition->conditionValue, Value, &Result) && Result >= 0;

        case FWP_MATCH_LESS_OR_EQUAL:
            return WfpCompare(&Condition->conditionValue, Value, &Result) && Result <= 0;

        case FWP_MATCH_RANGE:
            if (Condition->conditionValue.type != FWP_RANGE_TYPE)
            {
                return FALSE;
            }
            return WfpCompare((const FWP_CONDITION_VALUE0 *)&Condition->conditionValue.rangeValue->valueLow, Value, &Result) &&
                   WfpCompare((const FWP_CONDITION_VALUE0 *)&Condition->conditionValue.rangeValue->valueHigh, Value, &High) &&
                   Result >= 0 && High <= 0;

        case FWP_MATCH_FLAGS_ALL_SET:
        case FWP_MATCH_FLAGS_ANY_SET:
        case FWP_MATCH_FLAGS_NONE_SET:
            if (!WfpNumber(Value->type, Incoming, &A) ||
                !WfpNumber(Condition->conditionValue.type, &Condition->conditionValue, &B))
            {
                return FALSE;
            }
            if (Condition->matchType == FWP_MATCH_FLAGS_ALL_SET)
            {
                return (A & B) == B;
            }
            return Condition->matchType == FWP_MATCH_FLAGS_ANY_SET ? (A & B) != 0 : (A & B) == 0;

        default:
            return FALSE;
    }
}

static
BOOLEAN
WfpMatchFilter(
    _In_ PWFP_FILTER Filter,
    _In_reads_(ValueCount) const FWPS_INCOMING_VALUE0 *Values,
    _In_ ULONG ValueCount)
{
    const FWPS_FILTER_CONDITION0 *Conditions = Filter->Runtime.filterCondition;
    ULONG Count = Filter->Runtime.numFilterConditions;
    ULONG Index, Other;
    BOOLEAN Matched;

    for (Index = 0; Index < Count; Index++)
    {
        for (Other = 0; Other < Index; Other++)
        {
            if (Conditions[Other].fieldId == Conditions[Index].fieldId)
            {
                break;
            }
        }
        if (Other != Index)
        {
            continue;
        }
        if (Conditions[Index].fieldId >= ValueCount)
        {
            return FALSE;
        }

        Matched = FALSE;
        for (Other = Index; !Matched && Other < Count; Other++)
        {
            if (Conditions[Other].fieldId == Conditions[Index].fieldId)
            {
                Matched = WfpMatchCondition(&Conditions[Other], &Values[Conditions[Index].fieldId].value);
            }
        }
        if (!Matched)
        {
            return FALSE;
        }
    }
    return TRUE;
}

static
VOID
WfpFinishMatch(
    _In_ PWFP_MATCH Match)
{
    PWFP_FLOW_CONTEXT FlowContext = Match->FlowContext;
    PWFP_CALLOUT Callout = Match->Filter->Callout;
    BOOLEAN Delete = FALSE;
    KIRQL OldIrql;

    if (Match->Call)
    {
        InterlockedDecrement(&Callout->Active);
    }

    if (FlowContext != NULL)
    {
        KeAcquireSpinLock(&WfpLock, &OldIrql);
        Delete = (--FlowContext->Active == 0 && FlowContext->Removed);
        KeReleaseSpinLock(&WfpLock, OldIrql);
        if (Delete)
        {
            WfpDeleteFlowContext(FlowContext);
        }
    }
    WfpDereferenceFilter(Match->Filter);
}

VOID
WfpClassify(
    _In_ UINT16 LayerId,
    _In_reads_(ValueCount) FWPS_INCOMING_VALUE0 *Values,
    _In_ ULONG ValueCount,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _In_ UINT64 FlowId,
    _In_opt_ PWFP_LAYER_DATA_ROUTINE LayerDataRoutine,
    _In_opt_ PVOID LayerDataContext,
    _Out_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    WfpClassifyInjected(LayerId,
                        Values,
                        ValueCount,
                        Metadata,
                        FlowId,
                        0,
                        LayerDataRoutine,
                        LayerDataContext,
                        ClassifyOut);
}

VOID
WfpClassifyInjected(
    _In_ UINT16 LayerId,
    _In_reads_(ValueCount) FWPS_INCOMING_VALUE0 *Values,
    _In_ ULONG ValueCount,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _In_ UINT64 FlowId,
    _In_ UINT32 InjectorCalloutId,
    _In_opt_ PWFP_LAYER_DATA_ROUTINE LayerDataRoutine,
    _In_opt_ PVOID LayerDataContext,
    _Out_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    WFP_MATCH Matches[WFP_MAX_MATCHES];
    ULONG InjectorWeight = MAXULONG;
    FWPS_INCOMING_VALUES0 Incoming;
    PWFP_SUBLAYER SubLayer = NULL;
    PWFP_CALLOUT Callout;
    PWFP_FILTER Filter;
    PWFP_MATCH Match;
    PLIST_ENTRY Entry;
    PVOID LayerData = LayerDataRoutine == NULL ? LayerDataContext : NULL;
    PWFP_BIND_CLASSIFICATION BindHistory = NULL;
    BOOLEAN Decided = FALSE, HaveData = FALSE;
    FWP_ACTION_TYPE Action = FWP_ACTION_PERMIT, Before;
    UINT32 Rights = FWPS_RIGHT_ACTION_WRITE, RightsBefore;
    ULONG Count = 0, Index;
    KIRQL OldIrql;

    RtlZeroMemory(ClassifyOut, sizeof(*ClassifyOut));
    ClassifyOut->actionType = FWP_ACTION_PERMIT;
    ClassifyOut->rights = FWPS_RIGHT_ACTION_WRITE;
    if (LayerId >= WFP_MAX_LAYERS || WfpLayerFilters[LayerId] == 0)
    {
        return;
    }

    KeAcquireSpinLock(&WfpLock, &OldIrql);
    for (Entry = WfpFilters.Flink; Entry != &WfpFilters && Count < WFP_MAX_MATCHES; Entry = Entry->Flink)
    {
        Filter = CONTAINING_RECORD(Entry, WFP_FILTER, Link);
        if (Filter->LayerId != LayerId || (Filter->State & WFP_STATE_UNCOMMITTED) ||
            (Filter->Flags & FWPM_FILTER_FLAG_DISABLED) || !WfpMatchFilter(Filter, Values, ValueCount))
        {
            continue;
        }

        if (InjectorCalloutId != 0 && Filter->Callout != NULL && Filter->Callout->Id == InjectorCalloutId)
        {
            ASSERT(Filter->SubLayer != NULL);
            InjectorWeight = Filter->SubLayer->Weight;
        }

        Match = &Matches[Count];
        Match->Filter = Filter;
        Match->FlowContext = NULL;
        Match->Context = 0;
        Match->Call = FALSE;
        Callout = Filter->Callout;
        if (Callout != NULL && Callout->Registered && Callout->ClassifyFn != NULL)
        {
            Match->FlowContext = WfpFindFlowContextLocked(FlowId, LayerId, Callout);
            if (Match->FlowContext == NULL && (Callout->Flags & FWP_CALLOUT_FLAG_CONDITIONAL_ON_FLOW))
            {
                continue;
            }
            if (Match->FlowContext != NULL)
            {
                Match->FlowContext->Active++;
                Match->Context = Match->FlowContext->Context;
            }
            Match->Call = TRUE;
            InterlockedIncrement(&Callout->Active);
        }
        InterlockedIncrement(&Filter->References);
        Count++;
    }
    KeReleaseSpinLock(&WfpLock, OldIrql);

    Incoming.layerId = LayerId;
    Incoming.valueCount = ValueCount;
    Incoming.incomingValue = Values;

    for (Index = 0; Index < Count; Index++)
    {
        Match = &Matches[Index];
        Filter = Match->Filter;
        if (Action == FWP_ACTION_BLOCK && (LayerId == FWPS_LAYER_STREAM_V4 || LayerId == FWPS_LAYER_STREAM_V6))
        {
            /* A blocked stream segment leaves the stream: no later callout inspects it */
            break;
        }
        if (InjectorCalloutId != 0 &&
            ((ULONG)Filter->SubLayer->Weight >= InjectorWeight ||
             (Filter->Callout != NULL && Filter->Callout->Id == InjectorCalloutId)))
        {
            continue;
        }
        if (Filter->SubLayer != SubLayer)
        {
            SubLayer = Filter->SubLayer;
            Decided = FALSE;
        }
        if (Decided)
        {
            continue;
        }

        if (Filter->Callout == NULL || !Match->Call)
        {
            Before = Filter->Runtime.action.type;
            if (Filter->Callout != NULL)
            {
                if (Before == FWP_ACTION_CALLOUT_INSPECTION)
                {
                    continue;
                }
                Before = (Filter->Flags & FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED) ? FWP_ACTION_PERMIT : FWP_ACTION_BLOCK;
            }

            if (Before == FWP_ACTION_BLOCK)
            {
                Action = FWP_ACTION_BLOCK;
                Rights &= ~FWPS_RIGHT_ACTION_WRITE;
                ClassifyOut->filterId = Filter->Runtime.filterId;
            }
            else if (Rights & FWPS_RIGHT_ACTION_WRITE)
            {
                Action = FWP_ACTION_PERMIT;
                ClassifyOut->filterId = Filter->Runtime.filterId;
                if (Filter->Runtime.flags & FWPS_FILTER_FLAG_CLEAR_ACTION_RIGHT)
                {
                    Rights &= ~FWPS_RIGHT_ACTION_WRITE;
                }
            }
            Decided = TRUE;
            continue;
        }

        if (!HaveData && LayerDataRoutine != NULL)
        {
            LayerData = LayerDataRoutine(LayerDataContext);
            HaveData = TRUE;
        }

        Callout = Filter->Callout;
        Before = Action;
        RightsBefore = Rights;
        ClassifyOut->actionType = 0;
        ClassifyOut->rights = Rights;
        if (Callout->Version == 0)
        {
            ((FWPS_CALLOUT_CLASSIFY_FN0)Callout->ClassifyFn)(&Incoming,
                                                             Metadata,
                                                             LayerData,
                                                             &Filter->Runtime,
                                                             Match->Context,
                                                             ClassifyOut);
        }
        else
        {
            PWFP_BIND_CLASSIFICATION Request = NULL;
            const VOID *ClassifyContext = NULL;
            PVOID CallbackData = LayerData;
            FWPS_BIND_REQUEST0 BindView;
            if ((LayerId == FWPS_LAYER_ALE_BIND_REDIRECT_V4 ||
                 LayerId == FWPS_LAYER_ALE_BIND_REDIRECT_V6) && LayerData != NULL)
            {
                BindView = *(FWPS_BIND_REQUEST0 *)LayerData;
                BindView.previousVersion = BindHistory ? &BindHistory->Original : NULL;
                CallbackData = &BindView;
                Request = WfpCreateBindRequest(&BindView, BindHistory,
                                               Filter->Runtime.filterId, RightsBefore);
                ClassifyContext = Request != NULL ? (const VOID *)Request : &WfpUnavailableBindContext;
            }
            ((FWPS_CALLOUT_CLASSIFY_FN3)Callout->ClassifyFn)(&Incoming,
                                                             Metadata,
                                                             CallbackData,
                                                             ClassifyContext,
                                                             (const FWPS_FILTER3 *)&Filter->Runtime,
                                                             Match->Context,
                                                             ClassifyOut);
            if (Request != NULL)
            {
                if (WfpEndBindRequest(Request, LayerData, ClassifyOut,
                                      Filter->Runtime.action.type == FWP_ACTION_CALLOUT_INSPECTION))
                {
                    WfpDereferenceBindRequest(BindHistory);
                    BindHistory = Request;
                }
                else
                    WfpDereferenceBindRequest(Request);
            }
        }

        if (LayerId == FWPS_LAYER_STREAM_V4 && WfpStreamDropped(Filter, LayerData))
        {
            Action = FWP_ACTION_BLOCK;
            Rights = 0;
            ClassifyOut->filterId = Filter->Runtime.filterId;
            break;
        }

        if (Filter->Runtime.action.type == FWP_ACTION_CALLOUT_INSPECTION)
        {
            continue;
        }

        if (ClassifyOut->actionType == FWP_ACTION_BLOCK)
        {
            Action = FWP_ACTION_BLOCK;
            Rights = (RightsBefore & FWPS_RIGHT_ACTION_WRITE) ? ClassifyOut->rights : 0;
            ClassifyOut->filterId = Filter->Runtime.filterId;
            Decided = TRUE;
        }
        else if (ClassifyOut->actionType == FWP_ACTION_PERMIT)
        {
            if (RightsBefore & FWPS_RIGHT_ACTION_WRITE)
            {
                Action = FWP_ACTION_PERMIT;
                Rights = ClassifyOut->rights;
                ClassifyOut->filterId = Filter->Runtime.filterId;
            }
            else
            {
                Action = Before;
            }
            Decided = TRUE;
        }
    }

    ClassifyOut->actionType = Action;
    ClassifyOut->rights = Rights;
    WfpDereferenceBindRequest(BindHistory);

    for (Index = 0; Index < Count; Index++)
    {
        WfpFinishMatch(&Matches[Index]);
    }
}
