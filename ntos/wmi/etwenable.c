/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Event tracing provider enabling, periodic capture state and profile sources
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <wmistr.h>
#include <ntwmi.h>
#include "wmip.h"
#include "wmipriv.h"

#define NDEBUG
#include <debug.h>

#define ETWP_ENABLE_TAG 'EwtE'

typedef struct _ETWP_ENABLE_ENTRY
{
    LIST_ENTRY Link;
    GUID ProviderId;
    ETW_SESSION_ENABLE Session;
} ETWP_ENABLE_ENTRY, *PETWP_ENABLE_ENTRY;

typedef struct _ETWP_PERIODIC_CAPTURE
{
    KTIMER Timer;
    KDPC Dpc;
    WORK_QUEUE_ITEM WorkItem;
    EX_RUNDOWN_REF Rundown;
    volatile LONG WorkQueued;
    ULONG LoggerId;
    ULONG ProviderCount;
    GUID Providers[ETW_PERIODIC_CAPTURE_MAXIMUM_PROVIDERS];
} ETWP_PERIODIC_CAPTURE, *PETWP_PERIODIC_CAPTURE;

static LIST_ENTRY EtwpEnableList = { &EtwpEnableList, &EtwpEnableList };
static EX_PUSH_LOCK EtwpEnableLock;
static FAST_MUTEX EtwpPeriodicMutex;
static PETWP_PERIODIC_CAPTURE EtwpPeriodicCaptures[MAXLOGGERS];

VOID
EtwpInitializeEnable(VOID)
{
    ExInitializePushLock(&EtwpEnableLock);
    ExInitializeFastMutex(&EtwpPeriodicMutex);
}

static
PETWP_ENABLE_ENTRY
EtwpFindEnable(
    _In_ LPCGUID ProviderId,
    _In_ ULONG LoggerId,
    _Out_opt_ PULONG SessionCount)
{
    PETWP_ENABLE_ENTRY Enable, Found = NULL;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = EtwpEnableList.Flink; Entry != &EtwpEnableList; Entry = Entry->Flink)
    {
        Enable = CONTAINING_RECORD(Entry, ETWP_ENABLE_ENTRY, Link);
        if (!IsEqualGUID(&Enable->ProviderId, ProviderId))
            continue;
        Count++;
        if (Enable->Session.LoggerId == LoggerId)
            Found = Enable;
    }
    if (SessionCount)
        *SessionCount = Count;
    return Found;
}

ULONG
EtwpLookupEnables(
    _In_ LPCGUID ProviderId,
    _Out_writes_to_(Capacity, return) PETW_SESSION_ENABLE Sessions,
    _In_ ULONG Capacity)
{
    PETWP_ENABLE_ENTRY Enable;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&EtwpEnableLock);
    for (Entry = EtwpEnableList.Flink; Entry != &EtwpEnableList && Count < Capacity; Entry = Entry->Flink)
    {
        Enable = CONTAINING_RECORD(Entry, ETWP_ENABLE_ENTRY, Link);
        if (IsEqualGUID(&Enable->ProviderId, ProviderId))
            Sessions[Count++] = Enable->Session;
    }
    ExReleasePushLockShared(&EtwpEnableLock);
    KeLeaveCriticalRegion();
    return Count;
}

static
VOID
EtwpDeliverControl(
    _In_ LPCGUID ProviderId,
    _In_ ULONG ControlCode,
    _In_ const ETW_SESSION_ENABLE *Session)
{
    PAGED_CODE();

    EtwpEnableProvider(ProviderId, NULL, ControlCode, Session->LoggerId, Session->Level,
                       Session->MatchAnyKeyword, Session->MatchAllKeyword, NULL);
    EtwpNotifyRegistrations(ProviderId, ControlCode, Session);
}

static
BOOLEAN
EtwpIsEnabledInLogger(
    _In_ LPCGUID ProviderId,
    _In_ ULONG LoggerId,
    _Out_ PETW_SESSION_ENABLE Session)
{
    PETWP_ENABLE_ENTRY Enable;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&EtwpEnableLock);
    Enable = EtwpFindEnable(ProviderId, LoggerId, NULL);
    if (Enable)
        *Session = Enable->Session;
    ExReleasePushLockShared(&EtwpEnableLock);
    KeLeaveCriticalRegion();
    return Enable != NULL;
}

NTSTATUS
EtwpEnableGuid(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ETW_ENABLE_GUID_INFO Info;
    ETW_SESSION_ENABLE Session;
    PETWP_ENABLE_ENTRY Enable, NewEnable = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG LoggerId, SessionCount;

    PAGED_CODE();

    if (!InBuffer || InBufferLen != sizeof(Info))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(InBuffer, sizeof(Info), sizeof(ULONG));
        RtlCopyMemory(&Info, InBuffer, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Info.ControlCode != EVENT_CONTROL_CODE_ENABLE_PROVIDER &&
        Info.ControlCode != EVENT_CONTROL_CODE_DISABLE_PROVIDER &&
        Info.ControlCode != EVENT_CONTROL_CODE_CAPTURE_STATE)
    {
        return STATUS_INVALID_PARAMETER;
    }

    LoggerId = EtwpLoggerIdFromTraceHandle(Info.TraceHandle);
    if (LoggerId == 0 || LoggerId >= MAXLOGGERS || (ULONG64)LoggerId != Info.TraceHandle)
        return STATUS_INVALID_PARAMETER;
    Status = EtwpQueryLoggerById(LoggerId, NULL, NULL);
    if (NT_SUCCESS(Status))
        Status = EtwpCheckControlAccess(PreviousMode, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Session, sizeof(Session));
    Session.LoggerId = LoggerId;
    Session.Level = Info.Level;
    Session.MatchAnyKeyword = Info.MatchAnyKeyword;
    Session.MatchAllKeyword = Info.MatchAllKeyword;

    if (Info.ControlCode == EVENT_CONTROL_CODE_ENABLE_PROVIDER)
    {
        NewEnable = ExAllocatePoolZero(PagedPool, sizeof(*NewEnable), ETWP_ENABLE_TAG);
        if (!NewEnable)
            return STATUS_INSUFFICIENT_RESOURCES;
        NewEnable->ProviderId = Info.ProviderId;
        NewEnable->Session = Session;
    }

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpEnableLock);
    Enable = EtwpFindEnable(&Info.ProviderId, LoggerId, &SessionCount);
    ASSERT(SessionCount <= ETW_MAX_SESSIONS_PER_PROVIDER);
    if (Info.ControlCode == EVENT_CONTROL_CODE_ENABLE_PROVIDER)
    {
        if (Enable)
        {
            Enable->Session = Session;
        }
        else if (SessionCount == ETW_MAX_SESSIONS_PER_PROVIDER)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            InsertTailList(&EtwpEnableList, &NewEnable->Link);
            NewEnable = NULL;
        }
    }
    else if (Info.ControlCode == EVENT_CONTROL_CODE_DISABLE_PROVIDER && Enable)
    {
        RemoveEntryList(&Enable->Link);
    }
    else if (Info.ControlCode == EVENT_CONTROL_CODE_CAPTURE_STATE && Enable)
    {
        Session = Enable->Session;
    }
    ExReleasePushLockExclusive(&EtwpEnableLock);
    KeLeaveCriticalRegion();

    if (NewEnable)
        ExFreePoolWithTag(NewEnable, ETWP_ENABLE_TAG);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Info.ControlCode == EVENT_CONTROL_CODE_DISABLE_PROVIDER && Enable)
        ExFreePoolWithTag(Enable, ETWP_ENABLE_TAG);
    if (Info.ControlCode != EVENT_CONTROL_CODE_ENABLE_PROVIDER && !Enable)
        return STATUS_SUCCESS;

    EtwpDeliverControl(&Info.ProviderId, Info.ControlCode, &Session);
    if (Info.Timeout != 0)
        return EtwpWaitForRegistrations(&Info.ProviderId, Info.Timeout, PreviousMode);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
EtwpPeriodicCaptureWorker(
    _In_ PVOID Context)
{
    PETWP_PERIODIC_CAPTURE Capture = Context;
    ETW_SESSION_ENABLE Session;
    ULONG Index;

    PAGED_CODE();
    ASSERT(ReadAcquire(&Capture->WorkQueued) == 1);
    ASSERT(Capture->ProviderCount <= ETW_PERIODIC_CAPTURE_MAXIMUM_PROVIDERS);

    for (Index = 0; Index < Capture->ProviderCount; Index++)
    {
        if (EtwpIsEnabledInLogger(&Capture->Providers[Index], Capture->LoggerId, &Session))
            EtwpDeliverControl(&Capture->Providers[Index], EVENT_CONTROL_CODE_CAPTURE_STATE, &Session);
    }

    InterlockedExchange(&Capture->WorkQueued, 0);
    KeMemoryBarrier();
    ExReleaseRundownProtection(&Capture->Rundown);
}

static
VOID
NTAPI
EtwpPeriodicCaptureDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PETWP_PERIODIC_CAPTURE Capture = Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(Capture != NULL);
    if (InterlockedCompareExchange(&Capture->WorkQueued, 1, 0) != 0)
        return;
    if (!ExAcquireRundownProtection(&Capture->Rundown))
    {
        InterlockedExchange(&Capture->WorkQueued, 0);
        return;
    }
    ExQueueWorkItem(&Capture->WorkItem, DelayedWorkQueue);
}

static
VOID
EtwpStopPeriodicCapture(
    _In_ PETWP_PERIODIC_CAPTURE Capture)
{
    PAGED_CODE();

    KeCancelTimer(&Capture->Timer);
    KeFlushQueuedDpcs();
    ExWaitForRundownProtectionRelease(&Capture->Rundown);
    ASSERT(ReadAcquire(&Capture->WorkQueued) == 0);
    ExFreePoolWithTag(Capture, ETWP_ENABLE_TAG);
}

NTSTATUS
EtwpSetPeriodicCapture(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETWP_PERIODIC_CAPTURE Capture = NULL, Previous;
    ETW_PERIODIC_CAPTURE_INFO Header;
    LARGE_INTEGER DueTime;
    ULONG LoggerId;
    NTSTATUS Status;

    PAGED_CODE();

    if (!InBuffer || InBufferLen < FIELD_OFFSET(ETW_PERIODIC_CAPTURE_INFO, Providers))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(InBuffer, InBufferLen, sizeof(ULONG));
        RtlCopyMemory(&Header, InBuffer, FIELD_OFFSET(ETW_PERIODIC_CAPTURE_INFO, Providers));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Header.ProviderCount > ETW_PERIODIC_CAPTURE_MAXIMUM_PROVIDERS ||
        InBufferLen != FIELD_OFFSET(ETW_PERIODIC_CAPTURE_INFO, Providers) + Header.ProviderCount * sizeof(GUID) ||
        (Header.ProviderCount != 0 && Header.FrequencyInSeconds < ETW_PERIODIC_CAPTURE_MINIMUM_SECONDS))
    {
        return STATUS_INVALID_PARAMETER;
    }

    LoggerId = EtwpLoggerIdFromTraceHandle(Header.TraceHandle);
    if (LoggerId == 0 || LoggerId >= MAXLOGGERS || (ULONG64)LoggerId != Header.TraceHandle)
        return STATUS_INVALID_HANDLE;
    Status = EtwpQueryLoggerById(LoggerId, NULL, NULL);
    if (NT_SUCCESS(Status))
        Status = EtwpCheckControlAccess(PreviousMode, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Header.ProviderCount != 0)
    {
        Capture = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Capture), ETWP_ENABLE_TAG);
        if (!Capture)
            return STATUS_INSUFFICIENT_RESOURCES;
        _SEH2_TRY
        {
            RtlCopyMemory(Capture->Providers, ((PETW_PERIODIC_CAPTURE_INFO)InBuffer)->Providers,
                          Header.ProviderCount * sizeof(GUID));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ExFreePoolWithTag(Capture, ETWP_ENABLE_TAG);
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
        Capture->LoggerId = LoggerId;
        Capture->ProviderCount = Header.ProviderCount;
        KeInitializeTimerEx(&Capture->Timer, NotificationTimer);
        KeInitializeDpc(&Capture->Dpc, EtwpPeriodicCaptureDpc, Capture);
        ExInitializeWorkItem(&Capture->WorkItem, EtwpPeriodicCaptureWorker, Capture);
        ExInitializeRundownProtection(&Capture->Rundown);
    }

    ExAcquireFastMutex(&EtwpPeriodicMutex);
    Previous = EtwpPeriodicCaptures[LoggerId];
    EtwpPeriodicCaptures[LoggerId] = Capture;
    if (Capture)
    {
        DueTime.QuadPart = -(LONGLONG)Header.FrequencyInSeconds * 10 * 1000 * 1000;
        KeSetTimerEx(&Capture->Timer, DueTime, (LONG)(Header.FrequencyInSeconds * 1000), &Capture->Dpc);
    }
    ExReleaseFastMutex(&EtwpPeriodicMutex);

    if (Previous)
        EtwpStopPeriodicCapture(Previous);
    return STATUS_SUCCESS;
}

VOID
EtwpLoggerStopped(
    _In_ ULONG LoggerId)
{
    PETWP_PERIODIC_CAPTURE Capture;
    PETWP_ENABLE_ENTRY Enable;
    LIST_ENTRY Removed;
    PLIST_ENTRY Entry, Next;

    PAGED_CODE();
    ASSERT(LoggerId < MAXLOGGERS);

    ExAcquireFastMutex(&EtwpPeriodicMutex);
    Capture = EtwpPeriodicCaptures[LoggerId];
    EtwpPeriodicCaptures[LoggerId] = NULL;
    ExReleaseFastMutex(&EtwpPeriodicMutex);
    if (Capture)
        EtwpStopPeriodicCapture(Capture);

    InitializeListHead(&Removed);
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpEnableLock);
    for (Entry = EtwpEnableList.Flink; Entry != &EtwpEnableList; Entry = Next)
    {
        Next = Entry->Flink;
        Enable = CONTAINING_RECORD(Entry, ETWP_ENABLE_ENTRY, Link);
        if (Enable->Session.LoggerId == LoggerId)
        {
            RemoveEntryList(&Enable->Link);
            InsertTailList(&Removed, &Enable->Link);
        }
    }
    ExReleasePushLockExclusive(&EtwpEnableLock);
    KeLeaveCriticalRegion();

    while (!IsListEmpty(&Removed))
    {
        Enable = CONTAINING_RECORD(RemoveHeadList(&Removed), ETWP_ENABLE_ENTRY, Link);
        EtwpDeliverControl(&Enable->ProviderId, EVENT_CONTROL_CODE_DISABLE_PROVIDER, &Enable->Session);
        ExFreePoolWithTag(Enable, ETWP_ENABLE_TAG);
    }
}

NTSTATUS
EtwpQueryProfileSources(
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ETW_PROFILE_SOURCE_ENTRY Entries[ProfileMaximum];
    HAL_PROFILE_SOURCE_INFORMATION_EX Information;
    ULONG Count = 0, Size, Returned;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Source;

    PAGED_CODE();

    for (Source = 0; Source < ProfileMaximum; Source++)
    {
        RtlZeroMemory(&Information, sizeof(Information));
        Information.Source = (KPROFILE_SOURCE)Source;
        Returned = 0;
        if (!NT_SUCCESS(HalQuerySystemInformation(HalProfileSourceInformation, sizeof(Information), &Information, &Returned)) ||
            Returned < sizeof(Information) || !Information.Supported)
        {
            continue;
        }
        Entries[Count].Source = Source;
        Entries[Count].MinInterval = (ULONG)Information.MinInterval;
        Entries[Count].MaxInterval = (ULONG)Information.MaxInterval;
        Entries[Count].Interval = (ULONG)Information.Interval;
        Count++;
    }

    Size = Count * sizeof(ETW_PROFILE_SOURCE_ENTRY);
    if (Size > OutBufferLen || (Size && !OutBuffer))
        Status = STATUS_BUFFER_TOO_SMALL;
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            if (ReturnSize)
                ProbeForWriteUlong(ReturnSize);
            if (NT_SUCCESS(Status) && Size)
                ProbeForWrite(OutBuffer, Size, sizeof(ULONG));
        }
        if (NT_SUCCESS(Status) && Size)
            RtlCopyMemory(OutBuffer, Entries, Size);
        if (ReturnSize)
            *ReturnSize = Size;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}
