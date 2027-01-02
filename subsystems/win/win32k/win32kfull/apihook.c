/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The user API hook: the module each GUI process of the session loads to take over default window behaviour
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_API_HOOK 'hA3W'

typedef enum _W32K_API_HOOK_FLAVOR
{
    W32kApiHookNative,
    W32kApiHookWow64,
    W32kApiHookFlavorCount
} W32K_API_HOOK_FLAVOR;

typedef struct _W32K_API_HOOK_SESSION
{
    UNICODE_STRING Module[W32kApiHookFlavorCount];
    UNICODE_STRING Function[W32kApiHookFlavorCount];
    PW32K_PROCESS Owner;
    ULONG Generation;
} W32K_API_HOOK_SESSION, *PW32K_API_HOOK_SESSION;

W32K_DEFINE_SESSION_PART(W32kApiHookSession, W32K_API_HOOK_SESSION, NULL);

static
PW32K_API_HOOK_SESSION
W32kApiHookState(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32K_FULL_SESSION(W32kApiHookSession, W32K_API_HOOK_SESSION);
}

static
VOID
W32kFreeApiHookName(
    _Inout_ PUNICODE_STRING Name)
{
    if (Name->Buffer != NULL)
        ExFreePoolWithTag(Name->Buffer, W32K_TAG_API_HOOK);
    RtlInitEmptyUnicodeString(Name, NULL, 0);
}

static
NTSTATUS
W32kCaptureApiHookName(
    _In_opt_ PUNICODE_STRING UserName,
    _Out_ PUNICODE_STRING Name)
{
    UNICODE_STRING Local;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    RtlInitEmptyUnicodeString(Name, NULL, 0);
    if (UserName == NULL)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead(UserName, sizeof(*UserName), sizeof(ULONG));
        Local = *UserName;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Local.Length == 0 || (Local.Length & 1) != 0 || Local.Buffer == NULL ||
        Local.Length > (MAX_PATH - 1) * sizeof(WCHAR))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Name->Buffer = ExAllocatePoolWithTag(PagedPool, Local.Length, W32K_TAG_API_HOOK);
    if (Name->Buffer == NULL)
        return STATUS_NO_MEMORY;
    _SEH2_TRY
    {
        ProbeForRead(Local.Buffer, Local.Length, sizeof(WCHAR));
        RtlCopyMemory(Name->Buffer, Local.Buffer, Local.Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kFreeApiHookName(Name);
        return Status;
    }
    Name->Length = Name->MaximumLength = Local.Length;
    if (wcsnlen(Name->Buffer, Name->Length / sizeof(WCHAR)) != Name->Length / sizeof(WCHAR))
    {
        W32kFreeApiHookName(Name);
        return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

static
VOID
W32kAdvanceApiHookGeneration(
    _Inout_ PW32K_API_HOOK_SESSION State)
{
    ASSERT(W32kIsUserLockedExclusive());

    State->Generation++;
    if (State->Generation == 0)
        State->Generation = 1;
}

static
VOID
W32kClearApiHookLocked(
    _Inout_ PW32K_API_HOOK_SESSION State)
{
    ULONG Flavor;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->Owner != NULL);

    for (Flavor = 0; Flavor < W32kApiHookFlavorCount; Flavor++)
    {
        W32kFreeApiHookName(&State->Module[Flavor]);
        W32kFreeApiHookName(&State->Function[Flavor]);
    }
    State->Owner = NULL;
    W32kAdvanceApiHookGeneration(State);
}

BOOL
APIENTRY
NtUserRegisterUserApiHook(
    _In_ PUNICODE_STRING UserModule,
    _In_ PUNICODE_STRING UserFunction,
    _In_opt_ PUNICODE_STRING UserWowModule,
    _In_opt_ PUNICODE_STRING UserWowFunction)
{
    UNICODE_STRING Module[W32kApiHookFlavorCount];
    UNICODE_STRING Function[W32kApiHookFlavorCount];
    PW32K_API_HOOK_SESSION State;
    PW32K_PROCESS W32Process;
    NTSTATUS Status;
    ULONG Flavor;
    BOOL Result = FALSE;

    PAGED_CODE();

    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* FIXME: the right Windows 11 requires of the caller is not measured; the TCB privilege stands in */
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (UserModule == NULL || UserFunction == NULL || (UserWowModule == NULL) != (UserWowFunction == NULL))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    RtlZeroMemory(Module, sizeof(Module));
    RtlZeroMemory(Function, sizeof(Function));
    Status = W32kCaptureApiHookName(UserModule, &Module[W32kApiHookNative]);
    if (NT_SUCCESS(Status))
        Status = W32kCaptureApiHookName(UserFunction, &Function[W32kApiHookNative]);
    if (NT_SUCCESS(Status))
        Status = W32kCaptureApiHookName(UserWowModule, &Module[W32kApiHookWow64]);
    if (NT_SUCCESS(Status))
        Status = W32kCaptureApiHookName(UserWowFunction, &Function[W32kApiHookWow64]);

    if (NT_SUCCESS(Status))
    {
        W32kEnterUserExclusive();
        State = W32kApiHookState();
        if (State->Owner == NULL)
        {
            for (Flavor = 0; Flavor < W32kApiHookFlavorCount; Flavor++)
            {
                ASSERT(State->Module[Flavor].Buffer == NULL);
                ASSERT(State->Function[Flavor].Buffer == NULL);
                State->Module[Flavor] = Module[Flavor];
                State->Function[Flavor] = Function[Flavor];
                RtlInitEmptyUnicodeString(&Module[Flavor], NULL, 0);
                RtlInitEmptyUnicodeString(&Function[Flavor], NULL, 0);
            }
            State->Owner = W32Process;
            W32kAdvanceApiHookGeneration(State);
            Result = TRUE;
        }
        W32kLeaveUser();
        /* FIXME: the error Windows 11 reports while another hook is registered is not measured */
        if (!Result)
            W32kSetLastError(ERROR_ACCESS_DENIED);
    }
    else
    {
        W32kSetLastNtError(Status);
    }

    for (Flavor = 0; Flavor < W32kApiHookFlavorCount; Flavor++)
    {
        W32kFreeApiHookName(&Module[Flavor]);
        W32kFreeApiHookName(&Function[Flavor]);
    }
    return Result;
}

BOOL
APIENTRY
NtUserUnregisterUserApiHook(VOID)
{
    PW32K_API_HOOK_SESSION State;
    PW32K_PROCESS W32Process;
    BOOL Result = FALSE;

    PAGED_CODE();

    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserExclusive();
    State = W32kApiHookState();
    if (State->Owner != NULL && State->Owner == W32Process)
    {
        W32kClearApiHookLocked(State);
        Result = TRUE;
    }
    W32kLeaveUser();
    /* FIXME: the error Windows 11 reports to a process that registered no hook is not measured */
    if (!Result)
        W32kSetLastError(ERROR_ACCESS_DENIED);
    return Result;
}

static
VOID
NTAPI
W32kEndApiHookLoad(
    _In_ PVOID Object)
{
    PW32K_FULL_PROCESS FullProcess = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(FullProcess->ApiHookLoading);

    FullProcess->ApiHookLoading = FALSE;
}

/* Brings the hook loaded in the calling process in line with the one registered, once per registration */
BOOLEAN
W32kLoadUserApiHook(
    _In_ PW32K_THREAD W32Thread)
{
    W32K_LOAD_API_HOOK_MODULE_PARAMS Params;
    W32K_POOL_LOCK LoadLock;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_API_HOOK_SESSION State;
    W32K_API_HOOK_FLAVOR Flavor;
    PVOID Output;
    ULONG OutputLength;
    ULONG Generation;
    BOOLEAN Wanted;
    BOOL Loaded = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread == W32kGetCurrentThread());

    if (!NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
        return FALSE;
    FullProcess = W32kFullProcess(W32Thread->Process);
    ASSERT(FullProcess != NULL);
    State = W32kApiHookState();
    if (FullProcess->ApiHookLoading || FullProcess->ApiHookGeneration == State->Generation)
        return FullProcess->ApiHookLoaded;

    Generation = State->Generation;
    Flavor = PsGetProcessWow64Process(W32Thread->Process->Process) != NULL ? W32kApiHookWow64 : W32kApiHookNative;
    Wanted = State->Owner != NULL && State->Module[Flavor].Length != 0 &&
             !(W32Thread->Process->Flags & W32K_PROCESS_CSRSS);
    if (!Wanted && !FullProcess->ApiHookLoaded)
    {
        FullProcess->ApiHookGeneration = Generation;
        return FALSE;
    }

    RtlZeroMemory(&Params, sizeof(Params));
    if (Wanted)
    {
        ASSERT(State->Module[Flavor].Length < sizeof(Params.Module));
        ASSERT(State->Function[Flavor].Length < sizeof(Params.Function));
        RtlCopyMemory(Params.Module, State->Module[Flavor].Buffer, State->Module[Flavor].Length);
        RtlCopyMemory(Params.Function, State->Function[Flavor].Buffer, State->Function[Flavor].Length);
    }

    FullProcess->ApiHookLoading = TRUE;
    W32kPushReleaseLock(FullProcess, W32kEndApiHookLoad, &LoadLock);
    Status = W32kCallClient(W32kCallbackLoadApiHookModule, &Params, sizeof(Params), &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kFullProcess(W32Thread->Process) == FullProcess);
    W32kPopAndFreePoolLock(&LoadLock);
    ASSERT(!FullProcess->ApiHookLoading);

    if (NT_SUCCESS(Status) && Output != NULL && OutputLength >= sizeof(BOOL))
    {
        _SEH2_TRY
        {
            ProbeForRead(Output, sizeof(BOOL), sizeof(UCHAR));
            Loaded = *(volatile BOOL *)Output;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Loaded = FALSE;
        }
        _SEH2_END;
    }
    FullProcess->ApiHookLoaded = Wanted && Loaded;
    FullProcess->ApiHookGeneration = Generation;
    return FullProcess->ApiHookLoaded;
}

BOOL
APIENTRY
NtUserLoadUserApiHook(VOID)
{
    PW32K_THREAD W32Thread;
    BOOLEAN Loaded;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Loaded = W32kLoadUserApiHook(W32Thread);
    W32kLeaveUser();
    return Loaded;
}

/* The hook lives as long as the process that registered it */
VOID
W32kApiHookProcessExit(
    _In_ PW32K_PROCESS W32Process)
{
    PW32K_API_HOOK_SESSION State;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    State = W32kApiHookState();
    if (State->Owner == W32Process)
        W32kClearApiHookLocked(State);
    ASSERT(State->Owner != W32Process);
}
