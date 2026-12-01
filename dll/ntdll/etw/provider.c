/*
 * PROJECT:     LiberNT Native API DLL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Event Tracing for Windows user-mode provider registration
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include <ntdll.h>

#include <evntprov.h>
#include <ntwmi.h>
#include <ndk/sefuncs.h>

typedef struct _ETW_USER_PROVIDER
{
    LIST_ENTRY Entry;
    HANDLE RegistrationHandle;
    GUID ProviderId;
    PENABLECALLBACK EnableCallback;
    PVOID CallbackContext;
    PVOID ProviderTraits;
    ULONG ProviderTraitsLength;
    BOOLEAN TrackBinary;
    BOOLEAN UseDescriptorType;
    HANDLE WaitHandle;
    RTL_SRWLOCK RefreshLock;
    ULONG Sequence;
    ULONG CaptureSequence;
    BOOLEAN Enabled;
    UCHAR Level;
    ULONG LoggerId;
    ULONGLONG MatchAnyKeyword;
    ULONGLONG MatchAllKeyword;
} ETW_USER_PROVIDER, *PETW_USER_PROVIDER;

typedef struct _ETW_USER_EVENT
{
    EVENT_TRACE_HEADER Header;
    MOF_FIELD Fields[MAX_MOF_FIELDS];
} ETW_USER_EVENT, *PETW_USER_EVENT;

static const GUID EtwpNullSourceId;

static RTL_SRWLOCK EtwpProviderLock = RTL_SRWLOCK_INIT;
static LIST_ENTRY EtwpProviderList = {&EtwpProviderList, &EtwpProviderList};

static
PETW_USER_PROVIDER
EtwpFindProvider(
    _In_ REGHANDLE RegHandle)
{
    PLIST_ENTRY Link;
    PETW_USER_PROVIDER Provider;

    for (Link = EtwpProviderList.Flink; Link != &EtwpProviderList; Link = Link->Flink)
    {
        Provider = CONTAINING_RECORD(Link, ETW_USER_PROVIDER, Entry);
        if ((REGHANDLE)(ULONG_PTR)Provider == RegHandle) return Provider;
    }

    return NULL;
}

static
BOOLEAN
EtwpProviderWants(
    _In_ PETW_USER_PROVIDER Provider,
    _In_ UCHAR Level,
    _In_ ULONGLONG Keyword)
{
    if (!Provider->Enabled) return FALSE;
    if (Provider->Level != 0 && Level != 0 && Level > Provider->Level) return FALSE;
    if (Keyword == 0) return TRUE;
    if (Provider->MatchAnyKeyword != 0 && (Keyword & Provider->MatchAnyKeyword) == 0) return FALSE;
    if ((Keyword & Provider->MatchAllKeyword) != Provider->MatchAllKeyword) return FALSE;
    return TRUE;
}

static
VOID
EtwpRefreshProvider(
    _In_ PETW_USER_PROVIDER Provider)
{
    ETW_REGISTRATION_STATE State;
    PENABLECALLBACK Callback;
    ULONG64 Handle = (ULONG64)(ULONG_PTR)Provider->RegistrationHandle;
    ULONG Controls[2];
    ULONG Count = 0, Index, ReturnSize;
    PVOID Context;
    NTSTATUS Status;

    RtlAcquireSRWLockExclusive(&Provider->RefreshLock);
    Status = NtTraceControl(EtwQueryRegistrationStateCode, &Handle, sizeof(Handle), &State, sizeof(State), &ReturnSize);
    if (!NT_SUCCESS(Status))
    {
        RtlReleaseSRWLockExclusive(&Provider->RefreshLock);
        return;
    }

    RtlAcquireSRWLockExclusive(&EtwpProviderLock);
    if (State.Sequence != Provider->Sequence)
    {
        Provider->Sequence = State.Sequence;
        Provider->Enabled = State.Enabled != 0;
        Provider->Level = State.Level;
        Provider->LoggerId = State.LoggerId;
        Provider->MatchAnyKeyword = State.MatchAnyKeyword;
        Provider->MatchAllKeyword = State.MatchAllKeyword;
        Controls[Count++] = State.Enabled ? EVENT_CONTROL_CODE_ENABLE_PROVIDER : EVENT_CONTROL_CODE_DISABLE_PROVIDER;
    }
    if (State.CaptureSequence != Provider->CaptureSequence)
    {
        Provider->CaptureSequence = State.CaptureSequence;
        if (State.Enabled)
            Controls[Count++] = EVENT_CONTROL_CODE_CAPTURE_STATE;
    }
    Callback = Provider->EnableCallback;
    Context = Provider->CallbackContext;
    RtlReleaseSRWLockExclusive(&EtwpProviderLock);

    for (Index = 0; Index < Count && Callback; Index++)
        Callback(&EtwpNullSourceId, Controls[Index], State.Level, State.MatchAnyKeyword, State.MatchAllKeyword, NULL, Context);
    RtlReleaseSRWLockExclusive(&Provider->RefreshLock);
}

static
VOID
NTAPI
EtwpProviderWaitCallback(
    _In_ PVOID Context,
    _In_ BOOLEAN TimerOrWaitFired)
{
    UNREFERENCED_PARAMETER(TimerOrWaitFired);
    EtwpRefreshProvider(Context);
}

static
ULONG
EtwpWriteEvent(
    _In_ REGHANDLE RegHandle,
    _In_opt_ PCEVENT_DESCRIPTOR EventDescriptor,
    _In_ ULONG UserDataCount,
    _In_reads_opt_(UserDataCount) PEVENT_DATA_DESCRIPTOR UserData)
{
    PETW_USER_PROVIDER Provider;
    ETW_USER_EVENT Event;
    PUCHAR Joined = NULL;
    ULONG LoggerId = 0, FieldCount = 0, Index;
    ULONG64 Total = 0;
    BOOLEAN Wanted = FALSE;
    GUID ProviderId;
    NTSTATUS Status;

    RtlAcquireSRWLockShared(&EtwpProviderLock);
    Provider = EtwpFindProvider(RegHandle);
    if (Provider && EventDescriptor)
    {
        Wanted = EtwpProviderWants(Provider, EventDescriptor->Level, EventDescriptor->Keyword);
        LoggerId = Provider->LoggerId;
        ProviderId = Provider->ProviderId;
    }
    RtlReleaseSRWLockShared(&EtwpProviderLock);
    if (!Provider) return ERROR_INVALID_HANDLE;
    if (!EventDescriptor) return ERROR_INVALID_PARAMETER;
    if (UserDataCount && !UserData) return ERROR_INVALID_PARAMETER;
    if (!Wanted) return ERROR_SUCCESS;

    for (Index = 0; Index < UserDataCount; Index++)
        Total += UserData[Index].Size;
    if (Total > MAXUSHORT - sizeof(Event)) return ERROR_ARITHMETIC_OVERFLOW;

    RtlZeroMemory(&Event.Header, sizeof(Event.Header));
    if (UserDataCount > MAX_MOF_FIELDS)
    {
        Joined = RtlAllocateHeap(RtlGetProcessHeap(), 0, (SIZE_T)Total);
        if (!Joined && Total) return ERROR_NOT_ENOUGH_MEMORY;
        for (Index = 0, Total = 0; Index < UserDataCount; Index++)
        {
            RtlCopyMemory(Joined + Total, (PVOID)(ULONG_PTR)UserData[Index].Ptr, UserData[Index].Size);
            Total += UserData[Index].Size;
        }
        Event.Fields[0].DataPtr = (ULONG64)(ULONG_PTR)Joined;
        Event.Fields[0].Length = (ULONG)Total;
        Event.Fields[0].DataType = 0;
        FieldCount = Total ? 1 : 0;
    }
    else
    {
        for (Index = 0; Index < UserDataCount; Index++)
        {
            if (UserData[Index].Size == 0) continue;
            Event.Fields[FieldCount].DataPtr = UserData[Index].Ptr;
            Event.Fields[FieldCount].Length = UserData[Index].Size;
            Event.Fields[FieldCount].DataType = 0;
            FieldCount++;
        }
    }

    Event.Header.Size = (USHORT)(sizeof(Event.Header) + FieldCount * sizeof(MOF_FIELD));
    Event.Header.Flags = WNODE_FLAG_TRACED_GUID | WNODE_FLAG_USE_MOF_PTR;
    Event.Header.Guid = ProviderId;
    /* FIXME: the classic record keeps the opcode, level and version but not the event identifier, channel or activity */
    Event.Header.Class.Type = EventDescriptor->Opcode;
    Event.Header.Class.Level = EventDescriptor->Level;
    Event.Header.Class.Version = (USHORT)EventDescriptor->Id;
    Status = NtTraceEvent((HANDLE)(ULONG_PTR)LoggerId, ETW_NT_FLAGS_TRACE_HEADER, Event.Header.Size, &Event.Header);
    if (Joined) RtlFreeHeap(RtlGetProcessHeap(), 0, Joined);
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

static
ULONG
EtwpCreateActivityId(
    _Out_ GUID *ActivityId)
{
    ULARGE_INTEGER Time;
    ULONG Range;
    ULONG Sequence;
    UCHAR Seed[6];
    NTSTATUS Status;

    Status = NtAllocateUuids(&Time, &Range, &Sequence, Seed);
    if (!NT_SUCCESS(Status)) return RtlNtStatusToDosError(Status);

    ActivityId->Data1 = Time.LowPart;
    ActivityId->Data2 = (USHORT)Time.HighPart;
    ActivityId->Data3 = (USHORT)(((Time.HighPart >> 16) & 0x0fff) | 0x1000);
    ActivityId->Data4[0] = (UCHAR)(((Sequence >> 8) & 0x3f) | 0x80);
    ActivityId->Data4[1] = (UCHAR)Sequence;
    RtlCopyMemory(&ActivityId->Data4[2], Seed, sizeof(Seed));
    return ERROR_SUCCESS;
}

ULONG
WINAPI
EtwEventActivityIdControl(
    _In_ ULONG ControlCode,
    _Inout_ LPGUID ActivityId)
{
    GUID NewActivityId;
    GUID OldActivityId;
    ULONG Error;

    if (!ActivityId) return ERROR_INVALID_PARAMETER;

    switch (ControlCode)
    {
        case EVENT_ACTIVITY_CTRL_GET_ID:
            *ActivityId = NtCurrentTeb()->ActivityId;
            return ERROR_SUCCESS;

        case EVENT_ACTIVITY_CTRL_SET_ID:
            NtCurrentTeb()->ActivityId = *ActivityId;
            return ERROR_SUCCESS;

        case EVENT_ACTIVITY_CTRL_CREATE_ID:
            return EtwpCreateActivityId(ActivityId);

        case EVENT_ACTIVITY_CTRL_GET_SET_ID:
            OldActivityId = NtCurrentTeb()->ActivityId;
            NtCurrentTeb()->ActivityId = *ActivityId;
            *ActivityId = OldActivityId;
            return ERROR_SUCCESS;

        case EVENT_ACTIVITY_CTRL_CREATE_SET_ID:
            Error = EtwpCreateActivityId(&NewActivityId);
            if (Error != ERROR_SUCCESS) return Error;
            OldActivityId = NtCurrentTeb()->ActivityId;
            NtCurrentTeb()->ActivityId = NewActivityId;
            *ActivityId = OldActivityId;
            return ERROR_SUCCESS;

        default:
            return ERROR_INVALID_PARAMETER;
    }
}

BOOLEAN
WINAPI
EtwEventProviderEnabled(
    _In_ REGHANDLE RegHandle,
    _In_ UCHAR Level,
    _In_ ULONGLONG Keyword)
{
    PETW_USER_PROVIDER Provider;
    BOOLEAN Wanted = FALSE;

    RtlAcquireSRWLockShared(&EtwpProviderLock);
    Provider = EtwpFindProvider(RegHandle);
    if (Provider)
        Wanted = EtwpProviderWants(Provider, Level, Keyword);
    RtlReleaseSRWLockShared(&EtwpProviderLock);
    return Wanted;
}

BOOLEAN
WINAPI
EtwEventEnabled(
    _In_ REGHANDLE RegHandle,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor)
{
    if (!EventDescriptor) return FALSE;
    return EtwEventProviderEnabled(RegHandle, EventDescriptor->Level, EventDescriptor->Keyword);
}

ULONG
WINAPI
EtwEventRegister(
    _In_ LPCGUID ProviderId,
    _In_opt_ PENABLECALLBACK EnableCallback,
    _In_opt_ PVOID CallbackContext,
    _Out_ PREGHANDLE RegHandle)
{
    PETW_USER_PROVIDER Provider;
    ETW_REGISTER_GUID_INFO Info;
    ULONG64 Handle;
    ULONG ReturnSize;
    NTSTATUS Status;

    if (!ProviderId || !RegHandle || (!EnableCallback && CallbackContext)) return ERROR_INVALID_PARAMETER;

    Provider = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Provider));
    if (!Provider) return ERROR_NOT_ENOUGH_MEMORY;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.Guid = *ProviderId;
    Status = NtTraceControl(EtwRegisterGuidsCode, &Info, sizeof(Info), &Handle, sizeof(Handle), &ReturnSize);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Provider);
        return RtlNtStatusToDosError(Status);
    }

    Provider->RegistrationHandle = (HANDLE)(ULONG_PTR)Handle;
    Provider->ProviderId = *ProviderId;
    Provider->EnableCallback = EnableCallback;
    Provider->CallbackContext = CallbackContext;
    RtlInitializeSRWLock(&Provider->RefreshLock);
    RtlAcquireSRWLockExclusive(&EtwpProviderLock);
    InsertTailList(&EtwpProviderList, &Provider->Entry);
    RtlReleaseSRWLockExclusive(&EtwpProviderLock);

    Status = RtlRegisterWait(&Provider->WaitHandle, Provider->RegistrationHandle, EtwpProviderWaitCallback,
                             Provider, INFINITE, WT_EXECUTEDEFAULT);
    if (!NT_SUCCESS(Status))
    {
        RtlAcquireSRWLockExclusive(&EtwpProviderLock);
        RemoveEntryList(&Provider->Entry);
        RtlReleaseSRWLockExclusive(&EtwpProviderLock);
        NtClose(Provider->RegistrationHandle);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Provider);
        return RtlNtStatusToDosError(Status);
    }

    *RegHandle = (REGHANDLE)(ULONG_PTR)Provider;
    EtwpRefreshProvider(Provider);
    return ERROR_SUCCESS;
}

ULONG
WINAPI
EtwEventSetInformation(
    _In_ REGHANDLE RegHandle,
    _In_ EVENT_INFO_CLASS InformationClass,
    _In_reads_bytes_opt_(InformationLength) PVOID Information,
    _In_ ULONG InformationLength)
{
    PETW_USER_PROVIDER Provider;
    PVOID ProviderTraits = NULL;
    USHORT ProviderTraitsLength;
    ULONG NameIndex;
    ULONG Error = ERROR_SUCCESS;

    if (InformationClass >= MaxEventInfo) return ERROR_INVALID_PARAMETER;
    if (InformationClass == EventProviderSetReserved1) return ERROR_NOT_SUPPORTED;

    switch (InformationClass)
    {
        case EventProviderBinaryTrackInfo:
            if (Information || InformationLength) return ERROR_INVALID_PARAMETER;
            break;

        case EventProviderSetTraits:
            if (!Information || InformationLength < sizeof(USHORT) + 2) return ERROR_INVALID_PARAMETER;
            RtlCopyMemory(&ProviderTraitsLength, Information, sizeof(ProviderTraitsLength));
            if (ProviderTraitsLength != InformationLength) return ERROR_FILE_CORRUPT;
            for (NameIndex = sizeof(USHORT); NameIndex < InformationLength && ((PUCHAR)Information)[NameIndex]; NameIndex++) { }
            if (NameIndex == sizeof(USHORT) || NameIndex == InformationLength) return ERROR_FILE_CORRUPT;
            ProviderTraits = RtlAllocateHeap(RtlGetProcessHeap(), 0, InformationLength);
            if (!ProviderTraits) return ERROR_NOT_ENOUGH_MEMORY;
            RtlCopyMemory(ProviderTraits, Information, InformationLength);
            break;

        case EventProviderUseDescriptorType:
            if (!Information || InformationLength != sizeof(BOOLEAN)) return ERROR_INVALID_PARAMETER;
            break;

        default:
            return ERROR_INVALID_PARAMETER;
    }

    RtlAcquireSRWLockExclusive(&EtwpProviderLock);
    Provider = EtwpFindProvider(RegHandle);
    if (!Provider)
    {
        Error = ERROR_INVALID_HANDLE;
    }
    else if (InformationClass == EventProviderBinaryTrackInfo)
    {
        Provider->TrackBinary = TRUE;
    }
    else if (InformationClass == EventProviderSetTraits)
    {
        if (Provider->ProviderTraits) RtlFreeHeap(RtlGetProcessHeap(), 0, Provider->ProviderTraits);
        Provider->ProviderTraits = ProviderTraits;
        Provider->ProviderTraitsLength = InformationLength;
        ProviderTraits = NULL;
    }
    else
    {
        Provider->UseDescriptorType = *(PBOOLEAN)Information;
    }
    RtlReleaseSRWLockExclusive(&EtwpProviderLock);
    if (ProviderTraits) RtlFreeHeap(RtlGetProcessHeap(), 0, ProviderTraits);
    return Error;
}

ULONG
WINAPI
EtwEventUnregister(
    _In_ REGHANDLE RegHandle)
{
    PETW_USER_PROVIDER Provider;

    RtlAcquireSRWLockExclusive(&EtwpProviderLock);
    Provider = EtwpFindProvider(RegHandle);
    if (!Provider)
    {
        RtlReleaseSRWLockExclusive(&EtwpProviderLock);
        return ERROR_INVALID_HANDLE;
    }

    RemoveEntryList(&Provider->Entry);
    RtlReleaseSRWLockExclusive(&EtwpProviderLock);
    RtlDeregisterWaitEx(Provider->WaitHandle, INVALID_HANDLE_VALUE);
    NtClose(Provider->RegistrationHandle);
    if (Provider->ProviderTraits) RtlFreeHeap(RtlGetProcessHeap(), 0, Provider->ProviderTraits);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Provider);
    return ERROR_SUCCESS;
}

ULONG
WINAPI
EtwEventWrite(
    _In_ REGHANDLE RegHandle,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor,
    _In_ ULONG UserDataCount,
    _In_reads_opt_(UserDataCount) PEVENT_DATA_DESCRIPTOR UserData)
{
    return EtwpWriteEvent(RegHandle, EventDescriptor, UserDataCount, UserData);
}

ULONG
WINAPI
EtwEventWriteEx(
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
    UNREFERENCED_PARAMETER(ActivityId);
    UNREFERENCED_PARAMETER(RelatedActivityId);
    return EtwpWriteEvent(RegHandle, EventDescriptor, UserDataCount, UserData);
}

ULONG
WINAPI
EtwEventWriteString(
    _In_ REGHANDLE RegHandle,
    _In_ UCHAR Level,
    _In_ ULONGLONG Keyword,
    _In_ PCWSTR String)
{
    EVENT_DESCRIPTOR Descriptor;
    EVENT_DATA_DESCRIPTOR Data;

    if (!String)
    {
        PETW_USER_PROVIDER Provider;

        RtlAcquireSRWLockShared(&EtwpProviderLock);
        Provider = EtwpFindProvider(RegHandle);
        RtlReleaseSRWLockShared(&EtwpProviderLock);
        return Provider ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE;
    }
    RtlZeroMemory(&Descriptor, sizeof(Descriptor));
    Descriptor.Level = Level;
    Descriptor.Keyword = Keyword;
    Data.Ptr = (ULONG64)(ULONG_PTR)String;
    Data.Size = (ULONG)((wcslen(String) + 1) * sizeof(WCHAR));
    Data.Reserved = 0;
    return EtwpWriteEvent(RegHandle, &Descriptor, 1, &Data);
}

ULONG
WINAPI
EtwEventWriteTransfer(
    _In_ REGHANDLE RegHandle,
    _In_ PCEVENT_DESCRIPTOR EventDescriptor,
    _In_opt_ LPCGUID ActivityId,
    _In_opt_ LPCGUID RelatedActivityId,
    _In_ ULONG UserDataCount,
    _In_reads_opt_(UserDataCount) PEVENT_DATA_DESCRIPTOR UserData)
{
    UNREFERENCED_PARAMETER(ActivityId);
    UNREFERENCED_PARAMETER(RelatedActivityId);
    return EtwpWriteEvent(RegHandle, EventDescriptor, UserDataCount, UserData);
}

BOOLEAN
NTAPI
EtwCheckCoverage(
    _Inout_ PVOID CoveragePoint)
{
    UNREFERENCED_PARAMETER(CoveragePoint);

    return FALSE;
}
