/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     How a driver says it has events to give and writes them when somebody is listening
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <ntwmi.h>
#include "wmip.h"
#include "wmipriv.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

#define ETWP_PROVIDER_TAG 'PwtE'

#define ETWP_PROVIDER_SLOTS 512

/* A registration's number is odd while it is live and even while it is not */
#define ETWP_COOKIE_IS_LIVE(c) (((c) & 1) != 0)

/* The most traits a registration will keep on a provider's behalf */
#define ETWP_TRAITS_MAX 1024

typedef struct _ETWP_PROVIDER
{
    volatile ULONG Cookie;
    ULONG Slot;
    GUID ProviderId;
    GUID SourceId;
    PETWENABLECALLBACK EnableCallback;
    PVOID CallbackContext;
    ULONG ClassicType;
    PVOID Traits;
    ULONG TraitsLength;
    BOOLEAN DescriptorTypeInUse;

    /* What the sessions listening to this provider have asked for */
    volatile LONG Sessions;
    ETW_SESSION_ENABLE Combined;
    struct
    {
        volatile ULONG LoggerId;
        volatile ULONG Level;
        volatile ULONGLONG MatchAnyKeyword;
        volatile ULONGLONG MatchAllKeyword;
    } Listeners[ETW_MAX_SESSIONS_PER_PROVIDER];
} ETWP_PROVIDER, *PETWP_PROVIDER;

typedef struct _ETWP_PROVIDER_BLOCK
{
    struct _ETWP_PROVIDER_BLOCK *Next;
    PETWP_PROVIDER Slots[ETWP_PROVIDER_SLOTS];
} ETWP_PROVIDER_BLOCK, *PETWP_PROVIDER_BLOCK;

/* The first block of slots; a full block is chained to another, and none is ever freed */
static ETWP_PROVIDER_BLOCK EtwpProviderBlock;
static EX_PUSH_LOCK EtwpProviderLock;
static ULONG EtwpProviderCookieSeed = 1;

/* How many registrations any session is listening to at all */
static volatile LONG EtwpListeningCount;

#define ETWP_ACTIVITY_ID_PROCESSOR_SHIFT 48

static ULONG64 EtwpActivityIdBase;
static volatile LONG64 EtwpActivityIdCounters[KE_MAXIMUM_PROCESSORS];

/* PRIVATE FUNCTIONS **********************************************************/

/* Where a slot lives, or NULL past the last block */
static
PETWP_PROVIDER *
EtwpSlotAddress(
    _In_ ULONG Slot)
{
    PETWP_PROVIDER_BLOCK Block = &EtwpProviderBlock;

    while (Slot >= ETWP_PROVIDER_SLOTS)
    {
        Block = ReadPointerAcquire((PVOID volatile *)&Block->Next);
        if (Block == NULL) return NULL;

        Slot -= ETWP_PROVIDER_SLOTS;
    }

    return &Block->Slots[Slot];
}

static
PETWP_PROVIDER
EtwpProviderFromHandle(
    _In_ REGHANDLE RegHandle)
{
    PETWP_PROVIDER *Entry;
    PETWP_PROVIDER Provider;
    ULONG Cookie = (ULONG)(RegHandle >> 32);
    ULONG Slot = (ULONG)(RegHandle & MAXULONG);

    if (!ETWP_COOKIE_IS_LIVE(Cookie)) return NULL;

    Entry = EtwpSlotAddress(Slot);
    if (Entry == NULL) return NULL;

    Provider = ReadPointerAcquire((PVOID volatile *)Entry);
    if (Provider == NULL) return NULL;

    if (ReadULongNoFence(&Provider->Cookie) != Cookie) return NULL;

    return Provider;
}

/* The handle that names a registration */
static
REGHANDLE
EtwpHandleFromProvider(
    _In_ PETWP_PROVIDER Provider)
{
    return ((REGHANDLE)ReadULongNoFence(&Provider->Cookie) << 32) |
           (REGHANDLE)Provider->Slot;
}

static
BOOLEAN
EtwpListenerWants(
    _In_ PETWP_PROVIDER Provider,
    _In_ ULONG Index,
    _In_ UCHAR Level,
    _In_ ULONGLONG Keyword)
{
    ULONGLONG MatchAny;
    ULONGLONG MatchAll;
    ULONG Wanted;

    ASSERT(Index < ETW_MAX_SESSIONS_PER_PROVIDER);
    if (ReadULongAcquire(&Provider->Listeners[Index].LoggerId) == 0) return FALSE;

    /* A session that named no level takes every level */
    Wanted = ReadULongNoFence(&Provider->Listeners[Index].Level);
    if (Wanted != 0 && Level != 0 && Level > (UCHAR)Wanted) return FALSE;

    /* An event that names no keyword is not filtered by keyword */
    if (Keyword == 0) return TRUE;

    MatchAny = ReadULong64NoFence(&Provider->Listeners[Index].MatchAnyKeyword);
    MatchAll = ReadULong64NoFence(&Provider->Listeners[Index].MatchAllKeyword);
    if (MatchAny != 0 && (Keyword & MatchAny) == 0) return FALSE;
    if ((Keyword & MatchAll) != MatchAll) return FALSE;
    return TRUE;
}

static
VOID
EtwpRecombine(
    _Inout_ PETWP_PROVIDER Provider)
{
    ETW_SESSION_ENABLE Session;
    ULONG Listener;
    BOOLEAN First = TRUE;

    RtlZeroMemory(&Provider->Combined, sizeof(Provider->Combined));
    for (Listener = 0; Listener < ETW_MAX_SESSIONS_PER_PROVIDER; Listener++)
    {
        if (Provider->Listeners[Listener].LoggerId == 0) continue;
        RtlZeroMemory(&Session, sizeof(Session));
        Session.LoggerId = Provider->Listeners[Listener].LoggerId;
        Session.Level = (UCHAR)Provider->Listeners[Listener].Level;
        Session.MatchAnyKeyword = Provider->Listeners[Listener].MatchAnyKeyword;
        Session.MatchAllKeyword = Provider->Listeners[Listener].MatchAllKeyword;
        EtwCombineSessionFilter(&Provider->Combined, &Session, First);
        First = FALSE;
    }
}

static
BOOLEAN
EtwpSetListener(
    _Inout_ PETWP_PROVIDER Provider,
    _In_ ULONG LoggerId,
    _In_ UCHAR Level,
    _In_ ULONGLONG MatchAnyKeyword,
    _In_ ULONGLONG MatchAllKeyword)
{
    ULONG Listener;
    BOOLEAN NewListener;

    ASSERT(LoggerId != 0);
    for (Listener = 0; Listener < ETW_MAX_SESSIONS_PER_PROVIDER; Listener++)
    {
        if (Provider->Listeners[Listener].LoggerId == LoggerId) break;
    }
    if (Listener == ETW_MAX_SESSIONS_PER_PROVIDER)
    {
        for (Listener = 0; Listener < ETW_MAX_SESSIONS_PER_PROVIDER; Listener++)
        {
            if (Provider->Listeners[Listener].LoggerId == 0) break;
        }
    }
    if (Listener == ETW_MAX_SESSIONS_PER_PROVIDER) return FALSE;

    NewListener = (Provider->Listeners[Listener].LoggerId == 0);
    WriteULongNoFence(&Provider->Listeners[Listener].Level, Level);
    WriteULong64NoFence(&Provider->Listeners[Listener].MatchAnyKeyword, MatchAnyKeyword);
    WriteULong64NoFence(&Provider->Listeners[Listener].MatchAllKeyword, MatchAllKeyword);
    WriteULongRelease(&Provider->Listeners[Listener].LoggerId, LoggerId);
    if (NewListener && InterlockedIncrement(&Provider->Sessions) == 1)
        InterlockedIncrement(&EtwpListeningCount);
    EtwpRecombine(Provider);
    return NewListener;
}

static
BOOLEAN
EtwpIsEnabled(
    _In_ PETWP_PROVIDER Provider,
    _In_ UCHAR Level,
    _In_ ULONGLONG Keyword)
{
    if (ReadNoFence(&Provider->Sessions) == 0) return FALSE;

    return EtwSessionFilterWants(&Provider->Combined, Level, Keyword);
}

static
VOID
EtwpRetireProvider(
    _In_ PETWP_PROVIDER Provider)
{
    PVOID Traits;

    if (ReadNoFence(&Provider->Sessions) != 0)
    {
        InterlockedDecrement(&EtwpListeningCount);
    }

    WriteULongNoFence(&Provider->Cookie, Provider->Cookie + 1);

    Provider->EnableCallback = NULL;
    Provider->CallbackContext = NULL;
    Provider->ClassicType = 0;
    Provider->DescriptorTypeInUse = FALSE;
    Provider->Sessions = 0;
    RtlZeroMemory(&Provider->Combined, sizeof(Provider->Combined));
    RtlZeroMemory((PVOID)Provider->Listeners, sizeof(Provider->Listeners));

    Traits = Provider->Traits;
    Provider->Traits = NULL;
    Provider->TraitsLength = 0;

    RtlZeroMemory(&Provider->ProviderId, sizeof(Provider->ProviderId));
    RtlZeroMemory(&Provider->SourceId, sizeof(Provider->SourceId));

    if (Traits != NULL) ExFreePoolWithTag(Traits, ETWP_PROVIDER_TAG);
}

static
NTSTATUS
EtwpClaimProvider(
    _Outptr_ PETWP_PROVIDER *Claimed)
{
    PETWP_PROVIDER_BLOCK Block = &EtwpProviderBlock;
    PETWP_PROVIDER_BLOCK Next;
    PETWP_PROVIDER Provider;
    ULONG Base = 0;
    ULONG i;

    *Claimed = NULL;

    for (;;)
    {
        for (i = 0; i < ETWP_PROVIDER_SLOTS; i++)
        {
            Provider = Block->Slots[i];

            if (Provider == NULL)
            {
                Provider = ExAllocatePoolZero(NonPagedPoolNx,
                                              sizeof(ETWP_PROVIDER),
                                              ETWP_PROVIDER_TAG);
                if (Provider == NULL) return STATUS_INSUFFICIENT_RESOURCES;

                Provider->Slot = Base + i;
                Provider->Cookie = EtwpProviderCookieSeed++ * 2;

                WritePointerRelease((PVOID volatile *)&Block->Slots[i],
                                    Provider);
            }
            else if (ETWP_COOKIE_IS_LIVE(Provider->Cookie))
            {
                continue;
            }

            WriteULongNoFence(&Provider->Cookie, Provider->Cookie + 1);

            *Claimed = Provider;
            return STATUS_SUCCESS;
        }

        Next = Block->Next;

        if (Next == NULL)
        {
            Next = ExAllocatePoolZero(NonPagedPoolNx,
                                      sizeof(ETWP_PROVIDER_BLOCK),
                                      ETWP_PROVIDER_TAG);
            if (Next == NULL) return STATUS_INSUFFICIENT_RESOURCES;

            WritePointerRelease((PVOID volatile *)&Block->Next, Next);
        }

        Block = Next;
        Base += ETWP_PROVIDER_SLOTS;
    }
}

/* Does the work both ways of registering, which differ only in the type */
static
NTSTATUS
EtwpRegisterProvider(
    _In_ LPCGUID ProviderId,
    _In_ ULONG ClassicType,
    _In_opt_ PETWENABLECALLBACK EnableCallback,
    _In_opt_ PVOID CallbackContext,
    _Out_ PREGHANDLE RegHandle)
{
    ETW_SESSION_ENABLE Sessions[ETW_MAX_SESSIONS_PER_PROVIDER];
    PETWP_PROVIDER Provider;
    ULONG SessionCount, Index;
    NTSTATUS Status;

    PAGED_CODE();

    if (ProviderId == NULL || RegHandle == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    *RegHandle = 0;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpProviderLock);

    Status = EtwpClaimProvider(&Provider);

    if (NT_SUCCESS(Status))
    {
        Provider->ProviderId = *ProviderId;
        Provider->ClassicType = ClassicType;
        Provider->EnableCallback = EnableCallback;
        Provider->CallbackContext = CallbackContext;

        *RegHandle = EtwpHandleFromProvider(Provider);
    }

    ExReleasePushLockExclusive(&EtwpProviderLock);
    KeLeaveCriticalRegion();

    if (!NT_SUCCESS(Status))
        return Status;

    SessionCount = EtwpLookupEnables(ProviderId, Sessions, ETW_MAX_SESSIONS_PER_PROVIDER);
    ASSERT(SessionCount <= ETW_MAX_SESSIONS_PER_PROVIDER);
    for (Index = 0; Index < SessionCount; Index++)
    {
        BOOLEAN Added;

        KeEnterCriticalRegion();
        ExAcquirePushLockExclusive(&EtwpProviderLock);
        if (EtwpProviderFromHandle(*RegHandle) != Provider)
        {
            ExReleasePushLockExclusive(&EtwpProviderLock);
            KeLeaveCriticalRegion();
            break;
        }
        Added = EtwpSetListener(Provider, Sessions[Index].LoggerId, Sessions[Index].Level,
                                Sessions[Index].MatchAnyKeyword, Sessions[Index].MatchAllKeyword);
        ExReleasePushLockExclusive(&EtwpProviderLock);
        KeLeaveCriticalRegion();

        if (Added && EnableCallback != NULL)
        {
            EnableCallback(&Provider->SourceId, EVENT_CONTROL_CODE_ENABLE_PROVIDER, Provider->Combined.Level,
                           Provider->Combined.MatchAnyKeyword, Provider->Combined.MatchAllKeyword, NULL, CallbackContext);
        }
    }
    return Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
NTAPI
EtwpInitializeProviders(VOID)
{
    LARGE_INTEGER Time;
    ULONG Index;

    PAGED_CODE();

    ExInitializePushLock(&EtwpProviderLock);

    KeQuerySystemTime(&Time);
    EtwpActivityIdBase = Time.QuadPart & ((1ULL << ETWP_ACTIVITY_ID_PROCESSOR_SHIFT) - 1);
    for (Index = 0; Index < RTL_NUMBER_OF(EtwpActivityIdCounters); Index++)
        EtwpActivityIdCounters[Index] = Time.QuadPart;
}

VOID
NTAPI
EtwpCreateActivityId(
    _Out_ PGUID ActivityId)
{
    ULONG Processor = KeGetCurrentProcessorNumberEx(NULL);
    ULONG64 Id[2];

    Id[0] = EtwpActivityIdBase | ((ULONG64)Processor << ETWP_ACTIVITY_ID_PROCESSOR_SHIFT);
    Id[1] = InterlockedExchangeAdd64(&EtwpActivityIdCounters[Processor], 1) + 1;
    C_ASSERT(sizeof(Id) == sizeof(*ActivityId));
    RtlCopyMemory(ActivityId, Id, sizeof(Id));
}

VOID
NTAPI
EtwpEnableProvider(
    _In_ LPCGUID ProviderId,
    _In_opt_ LPCGUID SourceId,
    _In_ ULONG ControlCode,
    _In_ ULONG LoggerId,
    _In_ UCHAR Level,
    _In_ ULONGLONG MatchAnyKeyword,
    _In_ ULONGLONG MatchAllKeyword,
    _In_opt_ PEVENT_FILTER_DESCRIPTOR FilterData)
{
    PETWENABLECALLBACK Callback;
    PETWP_PROVIDER *Entry;
    PETWP_PROVIDER Provider;
    ETW_SESSION_ENABLE Combined;
    PVOID Context;
    GUID Source;
    ULONG Slot;
    ULONG Listener;
    BOOLEAN Notify;

    PAGED_CODE();

    if (ProviderId == NULL) return;

    for (Slot = 0; ; Slot++)
    {
        KeEnterCriticalRegion();
        ExAcquirePushLockExclusive(&EtwpProviderLock);

        Entry = EtwpSlotAddress(Slot);

        if (Entry == NULL)
        {
            ExReleasePushLockExclusive(&EtwpProviderLock);
            KeLeaveCriticalRegion();
            break;
        }

        Provider = *Entry;

        if (Provider == NULL ||
            !ETWP_COOKIE_IS_LIVE(Provider->Cookie) ||
            !IsEqualGUID(&Provider->ProviderId, ProviderId))
        {
            ExReleasePushLockExclusive(&EtwpProviderLock);
            KeLeaveCriticalRegion();
            continue;
        }

        if (SourceId != NULL) Provider->SourceId = *SourceId;

        for (Listener = 0; Listener < ETW_MAX_SESSIONS_PER_PROVIDER; Listener++)
        {
            if (Provider->Listeners[Listener].LoggerId == LoggerId) break;
        }

        Notify = FALSE;
        if (ControlCode == EVENT_CONTROL_CODE_ENABLE_PROVIDER)
        {
            Notify = EtwpSetListener(Provider, LoggerId, Level, MatchAnyKeyword, MatchAllKeyword) ||
                     Listener < ETW_MAX_SESSIONS_PER_PROVIDER;
        }
        else if (ControlCode == EVENT_CONTROL_CODE_DISABLE_PROVIDER &&
                 Listener < ETW_MAX_SESSIONS_PER_PROVIDER)
        {
            WriteULongRelease(&Provider->Listeners[Listener].LoggerId, 0);
            WriteULongNoFence(&Provider->Listeners[Listener].Level, 0);
            WriteULong64NoFence(&Provider->Listeners[Listener].MatchAnyKeyword, 0);
            WriteULong64NoFence(&Provider->Listeners[Listener].MatchAllKeyword, 0);

            ASSERT(ReadNoFence(&Provider->Sessions) > 0);
            if (InterlockedDecrement(&Provider->Sessions) == 0)
                InterlockedDecrement(&EtwpListeningCount);
            else
                ControlCode = EVENT_CONTROL_CODE_ENABLE_PROVIDER;
            EtwpRecombine(Provider);
            Notify = TRUE;
        }
        else if (ControlCode == EVENT_CONTROL_CODE_CAPTURE_STATE)
        {
            Notify = Listener < ETW_MAX_SESSIONS_PER_PROVIDER;
        }

        Callback = Provider->EnableCallback;
        Context = Provider->CallbackContext;
        Source = Provider->SourceId;
        Combined = Provider->Combined;

        ExReleasePushLockExclusive(&EtwpProviderLock);
        KeLeaveCriticalRegion();

        if (Notify && Callback != NULL)
        {
            Callback(&Source,
                     ControlCode,
                     Combined.Level,
                     Combined.MatchAnyKeyword,
                     Combined.MatchAllKeyword,
                     FilterData,
                     Context);
        }
    }
}

ULONG
EtwpCollectKernelProviderGuids(
    _Out_writes_opt_(Capacity) GUID *Guids,
    _In_ ULONG Capacity)
{
    PETWP_PROVIDER_BLOCK Block;
    PETWP_PROVIDER Provider;
    ULONG Count = 0;
    ULONG Index;
    ULONG i;

    PAGED_CODE();
    ASSERT(Guids != NULL || Capacity == 0);

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&EtwpProviderLock);

    for (Block = &EtwpProviderBlock; Block != NULL; Block = ReadPointerAcquire((PVOID volatile *)&Block->Next))
    {
        for (i = 0; i < ETWP_PROVIDER_SLOTS; i++)
        {
            Provider = ReadPointerAcquire((PVOID volatile *)&Block->Slots[i]);
            if (Provider == NULL || !ETWP_COOKIE_IS_LIVE(ReadULongNoFence(&Provider->Cookie)))
                continue;
            for (Index = 0; Index < Count && Index < Capacity; Index++)
            {
                if (IsEqualGUID(&Guids[Index], &Provider->ProviderId))
                    break;
            }
            if (Index < Count && Index < Capacity)
                continue;
            if (Count < Capacity)
                Guids[Count] = Provider->ProviderId;
            Count++;
        }
    }

    ExReleasePushLockShared(&EtwpProviderLock);
    KeLeaveCriticalRegion();
    return Count;
}

NTSTATUS
NTAPI
EtwRegister(
    _In_ LPCGUID ProviderId,
    _In_opt_ PETWENABLECALLBACK EnableCallback,
    _In_opt_ PVOID CallbackContext,
    _Out_ PREGHANDLE RegHandle)
{
    PAGED_CODE();

    return EtwpRegisterProvider(ProviderId,
                                0,
                                EnableCallback,
                                CallbackContext,
                                RegHandle);
}

NTSTATUS
NTAPI
EtwRegisterClassicProvider(
    _In_ LPCGUID ProviderId,
    _In_ ULONG Type,
    _In_opt_ PETWENABLECALLBACK EnableCallback,
    _In_opt_ PVOID CallbackContext,
    _Out_ PREGHANDLE RegHandle)
{
    PAGED_CODE();

    /* TODO: the pre-enable type, which is told about a session before it starts */
    return EtwpRegisterProvider(ProviderId,
                                Type,
                                EnableCallback,
                                CallbackContext,
                                RegHandle);
}

NTSTATUS
NTAPI
EtwUnregister(
    _In_ REGHANDLE RegHandle)
{
    PETWP_PROVIDER Provider;
    NTSTATUS Status;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpProviderLock);

    Provider = EtwpProviderFromHandle(RegHandle);

    if (Provider == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        EtwpRetireProvider(Provider);
        Status = STATUS_SUCCESS;
    }

    ExReleasePushLockExclusive(&EtwpProviderLock);
    KeLeaveCriticalRegion();

    return Status;
}

BOOLEAN
NTAPI
EtwEventEnabled(
    _In_ REGHANDLE RegHandle,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor)
{
    PETWP_PROVIDER Provider;

    if (ReadNoFence(&EtwpListeningCount) == 0) return FALSE;

    if (EventDescriptor == NULL) return FALSE;

    Provider = EtwpProviderFromHandle(RegHandle);
    if (Provider == NULL) return FALSE;

    return EtwpIsEnabled(Provider,
                         EventDescriptor->Level,
                         EventDescriptor->Keyword);
}

/* Whether anything of this importance carrying these keywords would reach anybody */
BOOLEAN
NTAPI
EtwProviderEnabled(
    _In_ REGHANDLE RegHandle,
    _In_ UCHAR Level,
    _In_ ULONGLONG Keyword)
{
    PETWP_PROVIDER Provider;

    if (ReadNoFence(&EtwpListeningCount) == 0) return FALSE;

    Provider = EtwpProviderFromHandle(RegHandle);
    if (Provider == NULL) return FALSE;

    return EtwpIsEnabled(Provider, Level, Keyword);
}

/* Logs an event of a registration somebody is listening to */
static
NTSTATUS
EtwpLogEvent(
    _In_ PETWP_PROVIDER Provider,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor,
    _In_opt_ LPCGUID ActivityId,
    _In_opt_ LPCGUID RelatedActivityId,
    _In_ BOOLEAN StringOnly,
    _In_ ULONG UserDataCount,
    _In_reads_opt_(UserDataCount) PEVENT_DATA_DESCRIPTOR UserData)
{
    struct
    {
        ETW_EVENT_WRITE_INFO Info;
        ETW_EVENT_DATA More[ETW_EVENT_WRITE_MAX_DATA - 1];
    } Event;
    const GUID *Current;
    NTSTATUS Status, Result = STATUS_SUCCESS;
    ULONG LoggerId;
    ULONG Listener;
    ULONG Index;

    C_ASSERT(sizeof(EVENT_DESCRIPTOR) == sizeof(ETW_EVENT_DESCRIPTOR_DATA));
    C_ASSERT(sizeof(EVENT_DATA_DESCRIPTOR) == sizeof(ETW_EVENT_DATA));

    if (UserDataCount > ETW_EVENT_WRITE_MAX_DATA) return STATUS_INVALID_PARAMETER;
    if (UserDataCount != 0 && UserData == NULL) return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(&Event.Info, FIELD_OFFSET(ETW_EVENT_WRITE_INFO, Data));
    Event.Info.ProviderId = Provider->ProviderId;
    RtlCopyMemory(&Event.Info.Descriptor, EventDescriptor, sizeof(Event.Info.Descriptor));
    if (ActivityId != NULL)
    {
        Event.Info.ActivityId = *ActivityId;
    }
    else
    {
        Current = PsGetCurrentThread()->ActivityId;
        if (Current != NULL) Event.Info.ActivityId = *Current;
    }
    if (RelatedActivityId != NULL)
    {
        Event.Info.RelatedActivityId = *RelatedActivityId;
        Event.Info.Flags |= ETW_EVENT_WRITE_RELATED_ACTIVITY;
    }
    if (StringOnly) Event.Info.Flags |= ETW_EVENT_WRITE_STRING_ONLY;
    Event.Info.DataCount = UserDataCount;
    for (Index = 0; Index < UserDataCount; Index++)
    {
        Event.Info.Data[Index].Ptr = UserData[Index].Ptr;
        Event.Info.Data[Index].Size = UserData[Index].Size;
        Event.Info.Data[Index].Reserved = 0;
    }

    for (Listener = 0; Listener < ETW_MAX_SESSIONS_PER_PROVIDER; Listener++)
    {
        if (!EtwpListenerWants(Provider, Listener, EventDescriptor->Level, EventDescriptor->Keyword)) continue;
        LoggerId = ReadULongAcquire(&Provider->Listeners[Listener].LoggerId);
        if (LoggerId == 0) continue;
        Status = EtwpTraceEventRecord((HANDLE)(ULONG_PTR)LoggerId,
                                      FIELD_OFFSET(ETW_EVENT_WRITE_INFO, Data) + UserDataCount * sizeof(ETW_EVENT_DATA),
                                      &Event.Info,
                                      KernelMode);
        if (!NT_SUCCESS(Status) && NT_SUCCESS(Result)) Result = Status;
    }
    return Result;
}

NTSTATUS
NTAPI
EtwWriteTransfer(
    _In_ REGHANDLE RegHandle,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor,
    _In_opt_ LPCGUID ActivityId,
    _In_opt_ LPCGUID RelatedActivityId,
    _In_ ULONG UserDataCount,
    _In_reads_opt_(UserDataCount) PEVENT_DATA_DESCRIPTOR UserData)
{
    PETWP_PROVIDER Provider;

    if (EventDescriptor == NULL) return STATUS_INVALID_PARAMETER;

    if (UserDataCount > MAX_EVENT_DATA_DESCRIPTORS)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Provider = EtwpProviderFromHandle(RegHandle);
    if (Provider == NULL) return STATUS_INVALID_HANDLE;

    if (!EtwpIsEnabled(Provider,
                       EventDescriptor->Level,
                       EventDescriptor->Keyword))
    {
        return STATUS_SUCCESS;
    }

    return EtwpLogEvent(Provider, EventDescriptor, ActivityId, RelatedActivityId, FALSE, UserDataCount, UserData);
}

/* Writes an event that belongs to no activity in particular */
NTSTATUS
NTAPI
EtwWrite(
    _In_ REGHANDLE RegHandle,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor,
    _In_opt_ LPCGUID ActivityId,
    _In_ ULONG UserDataCount,
    _In_reads_opt_(UserDataCount) PEVENT_DATA_DESCRIPTOR UserData)
{
    return EtwWriteTransfer(RegHandle,
                            EventDescriptor,
                            ActivityId,
                            NULL,
                            UserDataCount,
                            UserData);
}

NTSTATUS
NTAPI
EtwWriteEx(
    _In_ REGHANDLE RegHandle,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor,
    _In_ ULONG64 Filter,
    _In_ ULONG Flags,
    _In_opt_ LPCGUID ActivityId,
    _In_opt_ LPCGUID RelatedActivityId,
    _In_ ULONG UserDataCount,
    _In_reads_opt_(UserDataCount) PEVENT_DATA_DESCRIPTOR UserData)
{
    UNREFERENCED_PARAMETER(Filter);
    UNREFERENCED_PARAMETER(Flags);

    /* TODO: leave out the sessions Filter names, and those excluding EVENT_WRITE_FLAG_INPRIVATE events, once an enable records its session */
    return EtwWriteTransfer(RegHandle,
                            EventDescriptor,
                            ActivityId,
                            RelatedActivityId,
                            UserDataCount,
                            UserData);
}

/* Writes a bare string, like a debug print that goes to the trace */
NTSTATUS
NTAPI
EtwWriteString(
    _In_ REGHANDLE RegHandle,
    _In_ UCHAR Level,
    _In_ ULONGLONG Keyword,
    _In_opt_ LPCGUID ActivityId,
    _In_ PCWSTR String)
{
    EVENT_DESCRIPTOR EventDescriptor;
    EVENT_DATA_DESCRIPTOR Data;
    PETWP_PROVIDER Provider;

    Provider = EtwpProviderFromHandle(RegHandle);
    if (Provider == NULL) return STATUS_INVALID_HANDLE;

    if (String == NULL) return STATUS_INVALID_PARAMETER;

    if (!EtwpIsEnabled(Provider, Level, Keyword)) return STATUS_SUCCESS;

    RtlZeroMemory(&EventDescriptor, sizeof(EventDescriptor));
    EventDescriptor.Level = Level;
    EventDescriptor.Keyword = Keyword;

    EventDataDescCreate(&Data,
                        String,
                        (ULONG)((wcslen(String) + 1) * sizeof(WCHAR)));

    return EtwpLogEvent(Provider, &EventDescriptor, ActivityId, NULL, TRUE, 1, &Data);
}

NTSTATUS
NTAPI
EtwActivityIdControl(
    _In_ ULONG ControlCode,
    _Inout_updates_bytes_(sizeof(GUID)) LPGUID ActivityId)
{
    PETHREAD Thread = PsGetCurrentThread();
    const GUID *Current;

    if (ActivityId == NULL) return STATUS_INVALID_PARAMETER;

    if (ControlCode == EVENT_ACTIVITY_CTRL_CREATE_ID)
    {
        EtwpCreateActivityId(ActivityId);
        return STATUS_SUCCESS;
    }

    if (ControlCode == EVENT_ACTIVITY_CTRL_GET_ID)
    {
        Current = Thread->ActivityId;

        if (Current != NULL)
        {
            *ActivityId = *Current;
        }
        else
        {
            RtlZeroMemory(ActivityId, sizeof(*ActivityId));
        }

        return STATUS_SUCCESS;
    }

    if (ControlCode != EVENT_ACTIVITY_CTRL_SET_ID &&
        ControlCode != EVENT_ACTIVITY_CTRL_GET_SET_ID &&
        ControlCode != EVENT_ACTIVITY_CTRL_CREATE_SET_ID)
    {
        return STATUS_INVALID_PARAMETER;
    }

    /*
     * TODO: room on the thread for the identifier it is told to carry, which
     * the thread's own teardown lets go of again
     */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
EtwSetInformation(
    _In_ REGHANDLE RegHandle,
    _In_ EVENT_INFO_CLASS InformationClass,
    _In_opt_ PVOID EventInformation,
    _In_ ULONG InformationLength)
{
    PETWP_PROVIDER Provider;
    NTSTATUS Status;
    PVOID Traits = NULL;
    PVOID Replaced;

    PAGED_CODE();

    if (InformationClass == EventProviderSetTraits)
    {
        if (EventInformation == NULL || InformationLength == 0 ||
            InformationLength > ETWP_TRAITS_MAX)
        {
            return STATUS_INVALID_PARAMETER;
        }

        Traits = ExAllocatePoolZero(NonPagedPoolNx,
                                    InformationLength,
                                    ETWP_PROVIDER_TAG);
        if (Traits == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        RtlCopyMemory(Traits, EventInformation, InformationLength);
    }

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpProviderLock);

    Provider = EtwpProviderFromHandle(RegHandle);

    if (Provider == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else if (InformationClass == EventProviderSetTraits)
    {
        Replaced = Provider->Traits;
        Provider->Traits = Traits;
        Provider->TraitsLength = InformationLength;
        Traits = Replaced;
        Status = STATUS_SUCCESS;
    }
    else if (InformationClass == EventProviderUseDescriptorType)
    {
        if (EventInformation == NULL || InformationLength != sizeof(BOOLEAN))
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            Provider->DescriptorTypeInUse = *(PBOOLEAN)EventInformation;
            Status = STATUS_SUCCESS;
        }
    }
    else if (InformationClass == EventProviderBinaryTrackInfo)
    {
        /* TODO: record which image a registration's events came out of */
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }

    ExReleasePushLockExclusive(&EtwpProviderLock);
    KeLeaveCriticalRegion();

    if (Traits != NULL) ExFreePoolWithTag(Traits, ETWP_PROVIDER_TAG);

    return Status;
}

NTSTATUS
NTAPI
EtwTelemetryCoverageReport(
    _In_opt_ PVOID CoverageReport)
{
    UNREFERENCED_PARAMETER(CoverageReport);

    /* TODO: the shape of a coverage report and who it is handed to */
    return STATUS_NOT_SUPPORTED;
}

/* EOF */
