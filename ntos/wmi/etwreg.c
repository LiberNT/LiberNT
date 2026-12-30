/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Event tracing provider registrations and trace GUID queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <wmistr.h>
#include <ntwmi.h>
#include "wmip.h"

#define NDEBUG
#include <debug.h>

#define ETWP_REG_TAG 'RwtE'

typedef struct _ETWP_REGISTRATION
{
    KEVENT Event;
    LIST_ENTRY Link;
    GUID Guid;
    ULONG ProcessId;
    HANDLE Handle;
    ULONG Flags;
    ULONG Posted;
    ULONG Completed;
    BOOLEAN Live;
    BOOLEAN Closed;
    KEVENT Idle;
    ETW_REGISTRATION_STATE State;
} ETWP_REGISTRATION, *PETWP_REGISTRATION;

C_ASSERT(FIELD_OFFSET(ETWP_REGISTRATION, Event) == 0);

static POBJECT_TYPE EtwpRegistrationObjectType;
static EX_PUSH_LOCK EtwpRegistrationLock;
static LIST_ENTRY EtwpRegistrationList;

static
BOOLEAN
EtwpIsRegistrationBusy(
    _In_ PETWP_REGISTRATION Registration)
{
    return Registration->Live && !Registration->Closed && !(Registration->Flags & ETW_REGISTRATION_FLAG_LEGACY) &&
           Registration->Completed != Registration->Posted;
}

static
VOID
EtwpUpdateRegistrationIdle(
    _Inout_ PETWP_REGISTRATION Registration)
{
    ASSERT((LONG)(Registration->Posted - Registration->Completed) >= 0);

    if (EtwpIsRegistrationBusy(Registration))
        KeClearEvent(&Registration->Idle);
    else
        KeSetEvent(&Registration->Idle, IO_NO_INCREMENT, FALSE);
}

static
VOID
EtwpUnlistRegistration(
    _Inout_ PETWP_REGISTRATION Registration)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpRegistrationLock);
    if (!Registration->Closed)
    {
        Registration->Closed = TRUE;
        RemoveEntryList(&Registration->Link);
        EtwpUpdateRegistrationIdle(Registration);
    }
    ExReleasePushLockExclusive(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();
}

static
VOID
NTAPI
EtwpCloseRegistration(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    PETWP_REGISTRATION Registration = Object;

    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(ProcessHandleCount);

    if (SystemHandleCount > 1)
        return;

    EtwpUnlistRegistration(Registration);
}

static
BOOLEAN
NTAPI
EtwpOkayToCloseRegistration(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETWP_REGISTRATION Registration = Object;

    UNREFERENCED_PARAMETER(PreviousMode);

    /* The registering process's own handle unlists the provider even while copies of it are still open */
    if (Process != NULL && Handle == Registration->Handle &&
        HandleToUlong(PsGetProcessId(Process)) == Registration->ProcessId)
    {
        EtwpUnlistRegistration(Registration);
    }
    return TRUE;
}

static
VOID
NTAPI
EtwpDeleteRegistration(
    _In_ PVOID Object)
{
    PETWP_REGISTRATION Registration = Object;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpRegistrationLock);
    if (!Registration->Closed)
        RemoveEntryList(&Registration->Link);
    ExReleasePushLockExclusive(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();
}

NTSTATUS
NTAPI
EtwpInitializeRegistrations(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"EtwRegistration");
    OBJECT_TYPE_INITIALIZER Initializer;

    ExInitializePushLock(&EtwpRegistrationLock);
    InitializeListHead(&EtwpRegistrationList);

    RtlZeroMemory(&Initializer, sizeof(Initializer));
    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK;
    Initializer.GenericMapping = WmipGenericMapping;
    Initializer.ValidAccessMask = WMIGUID_ALL_ACCESS;
    Initializer.PoolType = NonPagedPoolNx;
    Initializer.DefaultNonPagedPoolCharge = sizeof(ETWP_REGISTRATION);
    Initializer.CloseProcedure = EtwpCloseRegistration;
    Initializer.OkayToCloseProcedure = EtwpOkayToCloseRegistration;
    Initializer.DeleteProcedure = EtwpDeleteRegistration;

    return ObCreateObjectType(&Name, &Initializer, NULL, &EtwpRegistrationObjectType);
}

static
VOID
EtwpApplyRegistrationState(
    _Inout_ PETWP_REGISTRATION Registration,
    _In_ ULONG ControlCode,
    _In_ const ETW_SESSION_ENABLE *Session)
{
    PETW_REGISTRATION_STATE State = &Registration->State;
    PETW_ENABLE_NOTIFICATION Notification;
    ULONG Index;

    ASSERT(State->SessionCount <= ETW_MAX_SESSIONS_PER_PROVIDER);
    ASSERT(State->NotificationCount <= ETW_MAX_REGISTRATION_NOTIFICATIONS);

    for (Index = 0; Index < State->SessionCount; Index++)
    {
        if (State->Sessions[Index].LoggerId == Session->LoggerId)
            break;
    }

    if (ControlCode == EVENT_CONTROL_CODE_ENABLE_PROVIDER)
    {
        if (Index == State->SessionCount)
        {
            if (State->SessionCount == ETW_MAX_SESSIONS_PER_PROVIDER)
                return;
            State->SessionCount++;
        }
        State->Sessions[Index] = *Session;
    }
    else if (ControlCode == EVENT_CONTROL_CODE_DISABLE_PROVIDER)
    {
        if (Index == State->SessionCount)
            return;
        State->Sessions[Index] = State->Sessions[State->SessionCount - 1];
        RtlZeroMemory(&State->Sessions[State->SessionCount - 1], sizeof(State->Sessions[0]));
        State->SessionCount--;
        if (State->SessionCount != 0)
            ControlCode = EVENT_CONTROL_CODE_ENABLE_PROVIDER;
    }
    else
    {
        ASSERT(ControlCode == EVENT_CONTROL_CODE_CAPTURE_STATE);
        if (Index == State->SessionCount)
            return;
    }

    RtlZeroMemory(&State->Combined, sizeof(State->Combined));
    for (Index = 0; Index < State->SessionCount; Index++)
        EtwCombineSessionFilter(&State->Combined, &State->Sessions[Index], Index == 0);

    if (State->NotificationCount == ETW_MAX_REGISTRATION_NOTIFICATIONS)
    {
        RtlMoveMemory(&State->Notifications[0], &State->Notifications[1],
                      (ETW_MAX_REGISTRATION_NOTIFICATIONS - 1) * sizeof(State->Notifications[0]));
        State->NotificationCount--;
    }
    Notification = &State->Notifications[State->NotificationCount++];
    Notification->ControlCode = ControlCode;
    Notification->Reserved = 0;
    Notification->Session = State->Combined;
    Notification->Session.LoggerId = Session->LoggerId;
    Registration->Posted++;
    EtwpUpdateRegistrationIdle(Registration);
    KeSetEvent(&Registration->Event, IO_NO_INCREMENT, FALSE);
}

VOID
EtwpNotifyRegistrations(
    _In_ LPCGUID Guid,
    _In_ ULONG ControlCode,
    _In_ const ETW_SESSION_ENABLE *Session)
{
    PETWP_REGISTRATION Registration;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpRegistrationLock);
    for (Entry = EtwpRegistrationList.Flink; Entry != &EtwpRegistrationList; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, ETWP_REGISTRATION, Link);
        if (IsEqualGUID(&Registration->Guid, Guid))
            EtwpApplyRegistrationState(Registration, ControlCode, Session);
    }
    ExReleasePushLockExclusive(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();
}

NTSTATUS
EtwpRegisterGuid(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ETW_REGISTER_GUID_INFO Info;
    ETW_SESSION_ENABLE Sessions[ETW_MAX_SESSIONS_PER_PROVIDER];
    PETWP_REGISTRATION Registration;
    ULONG SessionCount, Index;
    HANDLE Handle;
    NTSTATUS Status;

    if (!InBuffer || InBufferLen != sizeof(Info) || !OutBuffer || OutBufferLen < sizeof(ULONG64))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(InBuffer, sizeof(Info), sizeof(ULONG));
            ProbeForWrite(OutBuffer, sizeof(ULONG64), sizeof(ULONG));
            if (ReturnSize)
                ProbeForWriteUlong(ReturnSize);
        }
        RtlCopyMemory(&Info, InBuffer, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Info.Flags & ~ETW_REGISTRATION_FLAG_LEGACY)
        return STATUS_INVALID_PARAMETER;

    Status = ObCreateObject(PreviousMode,
                            EtwpRegistrationObjectType,
                            NULL,
                            PreviousMode,
                            NULL,
                            sizeof(ETWP_REGISTRATION),
                            0,
                            0,
                            (PVOID *)&Registration);
    if (!NT_SUCCESS(Status))
        return Status;

    KeInitializeEvent(&Registration->Event, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Registration->Idle, NotificationEvent, TRUE);
    Registration->Guid = Info.Guid;
    Registration->ProcessId = HandleToUlong(PsGetCurrentProcessId());
    Registration->Flags = Info.Flags;
    Registration->Posted = 0;
    Registration->Completed = 0;
    Registration->Live = FALSE;
    Registration->Closed = FALSE;
    RtlZeroMemory(&Registration->State, sizeof(Registration->State));

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpRegistrationLock);
    InsertTailList(&EtwpRegistrationList, &Registration->Link);
    ExReleasePushLockExclusive(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();

    SessionCount = EtwpLookupEnables(&Info.Guid, Sessions, ETW_MAX_SESSIONS_PER_PROVIDER);
    ASSERT(SessionCount <= ETW_MAX_SESSIONS_PER_PROVIDER);
    if (SessionCount != 0)
    {
        KeEnterCriticalRegion();
        ExAcquirePushLockExclusive(&EtwpRegistrationLock);
        for (Index = 0; Index < SessionCount; Index++)
            EtwpApplyRegistrationState(Registration, EVENT_CONTROL_CODE_ENABLE_PROVIDER, &Sessions[Index]);
        ExReleasePushLockExclusive(&EtwpRegistrationLock);
        KeLeaveCriticalRegion();
    }

    Status = ObInsertObject(Registration, NULL, WMIGUID_ALL_ACCESS, 1, (PVOID *)&Registration, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpRegistrationLock);
    ASSERT(!Registration->Live);
    Registration->Live = TRUE;
    Registration->Handle = Handle;
    EtwpUpdateRegistrationIdle(Registration);
    ExReleasePushLockExclusive(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();
    ObDereferenceObject(Registration);

    _SEH2_TRY
    {
        *(PULONG64)OutBuffer = (ULONG64)(ULONG_PTR)Handle;
        if (ReturnSize)
            *ReturnSize = sizeof(ULONG64);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        ObCloseHandle(Handle, PreviousMode);

    return Status;
}

static
NTSTATUS
EtwpReturnBuffer(
    _In_reads_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    NTSTATUS Status = STATUS_SUCCESS;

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
            RtlCopyMemory(OutBuffer, Buffer, Size);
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

NTSTATUS
EtwpQueryRegistrationState(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ETW_REGISTRATION_STATE State;
    PETWP_REGISTRATION Registration;
    ULONG64 Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if (!InBuffer || InBufferLen != sizeof(ULONG64) || !OutBuffer || OutBufferLen < sizeof(State))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(InBuffer, sizeof(ULONG64), sizeof(ULONG));
        Handle = *(PULONG64)InBuffer;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Handle > (ULONG64)(ULONG_PTR)-1)
        return STATUS_INVALID_HANDLE;
    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Handle, 0, EtwpRegistrationObjectType, PreviousMode,
                                       (PVOID *)&Registration, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpRegistrationLock);
    State = Registration->State;
    State.Sequence = Registration->Posted;
    Registration->State.NotificationCount = 0;
    ExReleasePushLockExclusive(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();
    ObDereferenceObject(Registration);

    return EtwpReturnBuffer(&State, sizeof(State), OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
}

NTSTATUS
EtwpAckRegistrationState(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ETW_REGISTRATION_ACK Ack;
    PETWP_REGISTRATION Registration;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (!InBuffer || InBufferLen != sizeof(Ack))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(InBuffer, sizeof(Ack), sizeof(ULONG));
        RtlCopyMemory(&Ack, InBuffer, sizeof(Ack));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Ack.RegistrationHandle > (ULONG64)(ULONG_PTR)-1)
        return STATUS_INVALID_HANDLE;
    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Ack.RegistrationHandle, 0, EtwpRegistrationObjectType,
                                       PreviousMode, (PVOID *)&Registration, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpRegistrationLock);
    if ((LONG)(Registration->Posted - Ack.Sequence) < 0)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if ((LONG)(Ack.Sequence - Registration->Completed) > 0)
    {
        Registration->Completed = Ack.Sequence;
        EtwpUpdateRegistrationIdle(Registration);
    }
    ExReleasePushLockExclusive(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();
    ObDereferenceObject(Registration);
    return Status;
}

NTSTATUS
EtwpWaitForRegistrations(
    _In_ LPCGUID Guid,
    _In_ ULONG Timeout,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETWP_REGISTRATION Registration;
    PLIST_ENTRY Entry;
    LARGE_INTEGER Remaining;
    ULONGLONG Deadline = 0, Now;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Timeout != 0);

    if (Timeout != MAXULONG)
        Deadline = KeQueryInterruptTime() + (ULONGLONG)Timeout * 10000;

    for (;;)
    {
        Registration = NULL;
        KeEnterCriticalRegion();
        ExAcquirePushLockShared(&EtwpRegistrationLock);
        for (Entry = EtwpRegistrationList.Flink; Entry != &EtwpRegistrationList; Entry = Entry->Flink)
        {
            Registration = CONTAINING_RECORD(Entry, ETWP_REGISTRATION, Link);
            if (IsEqualGUID(&Registration->Guid, Guid) && EtwpIsRegistrationBusy(Registration) &&
                ObReferenceObjectSafe(Registration))
            {
                break;
            }
            Registration = NULL;
        }
        ExReleasePushLockShared(&EtwpRegistrationLock);
        KeLeaveCriticalRegion();

        if (!Registration)
            return STATUS_SUCCESS;

        if (Timeout == MAXULONG)
        {
            Status = KeWaitForSingleObject(&Registration->Idle, Executive, PreviousMode, FALSE, NULL);
        }
        else
        {
            Now = KeQueryInterruptTime();
            if (Now >= Deadline)
            {
                Status = STATUS_TIMEOUT;
            }
            else
            {
                Remaining.QuadPart = -(LONGLONG)(Deadline - Now);
                Status = KeWaitForSingleObject(&Registration->Idle, Executive, PreviousMode, FALSE, &Remaining);
            }
        }
        ObDereferenceObject(Registration);
        if (Status != STATUS_SUCCESS)
            return Status;
    }
}

NTSTATUS
EtwpEnumTraceGuidList(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETWP_REGISTRATION Registration;
    PLIST_ENTRY Entry;
    GUID *Guids = NULL;
    ULONG ProcessId = 0;
    ULONG Flags = 0;
    ULONG Count = 0;
    ULONG UserCount;
    ULONG KernelCount = 0;
    ULONG Collected;
    ULONG Index;
    ULONG k;
    GUID Guid;
    NTSTATUS Status;

    if (InBuffer)
    {
        if (InBufferLen != sizeof(ULONG))
            return STATUS_INVALID_PARAMETER;
        _SEH2_TRY
        {
            if (PreviousMode != KernelMode)
                ProbeForRead(InBuffer, sizeof(ULONG), sizeof(ULONG));
            Flags = *(PULONG)InBuffer;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else if (InBufferLen)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Flags & ~ETW_ENUM_GUIDS_CURRENT_PROCESS)
        return STATUS_INVALID_PARAMETER;
    if (Flags & ETW_ENUM_GUIDS_CURRENT_PROCESS)
        ProcessId = HandleToUlong(PsGetCurrentProcessId());

    if (!ProcessId)
        KernelCount = EtwpCollectKernelProviderGuids(NULL, 0);

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&EtwpRegistrationLock);

    for (Entry = EtwpRegistrationList.Flink; Entry != &EtwpRegistrationList; Entry = Entry->Flink)
        Count++;
    UserCount = Count;

    if (UserCount + KernelCount < UserCount)
    {
        ExReleasePushLockShared(&EtwpRegistrationLock);
        KeLeaveCriticalRegion();
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    if (UserCount + KernelCount)
    {
        Guids = ExAllocatePoolWithTag(PagedPool, (SIZE_T)(UserCount + KernelCount) * sizeof(GUID), ETWP_REG_TAG);
        if (!Guids)
        {
            ExReleasePushLockShared(&EtwpRegistrationLock);
            KeLeaveCriticalRegion();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    Count = 0;
    for (Entry = EtwpRegistrationList.Flink; Entry != &EtwpRegistrationList; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, ETWP_REGISTRATION, Link);
        if (ProcessId && Registration->ProcessId != ProcessId)
            continue;
        for (Index = 0; Index < Count; Index++)
        {
            if (IsEqualGUID(&Guids[Index], &Registration->Guid))
                break;
        }
        if (Index == Count)
            Guids[Count++] = Registration->Guid;
    }

    ExReleasePushLockShared(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();

    ASSERT(Count <= UserCount);
    if (KernelCount)
    {
        Collected = EtwpCollectKernelProviderGuids(Guids + UserCount, KernelCount);
        Collected = min(Collected, KernelCount);
        for (k = 0; k < Collected; k++)
        {
            Guid = Guids[UserCount + k];
            for (Index = 0; Index < Count; Index++)
            {
                if (IsEqualGUID(&Guids[Index], &Guid))
                    break;
            }
            if (Index == Count)
            {
                ASSERT(Count <= UserCount + k);
                Guids[Count++] = Guid;
            }
        }
    }

    Status = EtwpReturnBuffer(Guids, Count * sizeof(GUID), OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (Guids)
        ExFreePoolWithTag(Guids, ETWP_REG_TAG);
    return Status;
}

NTSTATUS
EtwpGetTraceGuidInfo(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETWP_REGISTRATION Registration;
    PTRACE_PROVIDER_INSTANCE_INFO Instance;
    PTRACE_GUID_INFO GuidInfo;
    PLIST_ENTRY Entry;
    GUID Guid;
    ULONG Count = 0;
    ULONG Size;
    NTSTATUS Status;

    if (!InBuffer || InBufferLen != sizeof(GUID))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(InBuffer, sizeof(GUID), sizeof(ULONG));
        RtlCopyMemory(&Guid, InBuffer, sizeof(GUID));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&EtwpRegistrationLock);

    for (Entry = EtwpRegistrationList.Flink; Entry != &EtwpRegistrationList; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, ETWP_REGISTRATION, Link);
        if (IsEqualGUID(&Registration->Guid, &Guid))
            Count++;
    }

    if (!Count)
    {
        ExReleasePushLockShared(&EtwpRegistrationLock);
        KeLeaveCriticalRegion();
        return STATUS_WMI_GUID_NOT_FOUND;
    }

    Size = sizeof(TRACE_GUID_INFO) + Count * sizeof(TRACE_PROVIDER_INSTANCE_INFO);
    GuidInfo = ExAllocatePoolZero(PagedPool, Size, ETWP_REG_TAG);
    if (!GuidInfo)
    {
        ExReleasePushLockShared(&EtwpRegistrationLock);
        KeLeaveCriticalRegion();
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    GuidInfo->InstanceCount = Count;
    Instance = (PTRACE_PROVIDER_INSTANCE_INFO)(GuidInfo + 1);
    for (Entry = EtwpRegistrationList.Flink; Entry != &EtwpRegistrationList; Entry = Entry->Flink)
    {
        Registration = CONTAINING_RECORD(Entry, ETWP_REGISTRATION, Link);
        if (!IsEqualGUID(&Registration->Guid, &Guid))
            continue;
        if (--Count)
            Instance->NextOffset = sizeof(TRACE_PROVIDER_INSTANCE_INFO);
        Instance->Pid = Registration->ProcessId;
        if (Registration->Flags & ETW_REGISTRATION_FLAG_LEGACY)
            Instance->Flags = TRACE_PROVIDER_FLAG_LEGACY;
        Instance++;
    }

    ExReleasePushLockShared(&EtwpRegistrationLock);
    KeLeaveCriticalRegion();

    Status = EtwpReturnBuffer(GuidInfo, Size, OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    ExFreePoolWithTag(GuidInfo, ETWP_REG_TAG);
    return Status;
}
