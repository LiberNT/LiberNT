/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows hooks: SetWindowsHookEx chains and the calls into them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_HOOK_COUNT (WH_MAX - WH_MIN + 1)
#define W32K_HOOK_LIST(Id) (&W32kHookLists[(Id) - WH_MIN])
/* TODO: the LowLevelHooksTimeout value of the user's Control Panel\Desktop key; the documented maximum is used */
#define W32K_LOW_LEVEL_HOOK_TIMEOUT 1000

typedef struct _W32K_HOOK
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY Link;
    INT Id;
    BOOLEAN Ansi;
    BOOLEAN Unhooked;
    LONG Calls;
    ULONG_PTR Proc;
    ULONG_PTR ModuleBase;
    UNICODE_STRING Module;
    PW32K_THREAD Thread;
    PW32K_THREAD Target;
    PW32K_DESKTOP Desktop;
} W32K_HOOK, *PW32K_HOOK;

static LIST_ENTRY W32kHookLists[W32K_HOOK_COUNT];

static
BOOLEAN
W32kIsLowLevelHook(
    _In_ INT Id)
{
    return Id == WH_KEYBOARD_LL || Id == WH_MOUSE_LL;
}

static
BOOLEAN
W32kIsGlobalOnlyHook(
    _In_ INT Id)
{
    return W32kIsLowLevelHook(Id) || Id == WH_JOURNALRECORD || Id == WH_JOURNALPLAYBACK || Id == WH_SYSMSGFILTER;
}

static
VOID
NTAPI
W32kHookCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_HOOK Hook = (PW32K_HOOK)Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Hook->Unhooked);
    ASSERT(Hook->Calls == 0);
    ASSERT(IsListEmpty(&Hook->Link));

    if (Hook->Module.Buffer != NULL)
        ExFreePoolWithTag(Hook->Module.Buffer, W32K_TAG_HOOK);
}

VOID
W32kInitializeHooks(VOID)
{
    ULONG Index;

    for (Index = 0; Index < W32K_HOOK_COUNT; Index++)
        InitializeListHead(&W32kHookLists[Index]);
    W32kRegisterUserCleanup(W32kUserHook, W32kHookCleanup);
}

static
BOOLEAN
W32kHookApplies(
    _In_ PW32K_HOOK Hook,
    _In_ PW32K_THREAD W32Thread,
    _In_ BOOLEAN Global)
{
    if (Hook->Unhooked)
        return FALSE;
    if (Global)
        return Hook->Target == NULL && Hook->Desktop == W32Thread->Desktop;
    return Hook->Target == W32Thread;
}

static
PW32K_HOOK
W32kFindHook(
    _In_ INT Id,
    _In_ PW32K_THREAD W32Thread,
    _In_opt_ PLIST_ENTRY After,
    _In_ BOOLEAN Global)
{
    PLIST_ENTRY Head = W32K_HOOK_LIST(Id);
    PLIST_ENTRY Link;
    PW32K_HOOK Hook;

    ASSERT(W32kIsUserLockedExclusive());

    for (Link = (After != NULL) ? After->Flink : Head->Flink; Link != Head; Link = Link->Flink)
    {
        Hook = CONTAINING_RECORD(Link, W32K_HOOK, Link);
        if (W32kHookApplies(Hook, W32Thread, Global))
            return Hook;
    }
    return NULL;
}

static
PW32K_HOOK
W32kNextHook(
    _In_ PW32K_HOOK Hook,
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_HOOK Next;

    ASSERT(!IsListEmpty(&Hook->Link));

    if (Hook->Target == NULL)
        return W32kFindHook(Hook->Id, W32Thread, &Hook->Link, TRUE);
    Next = W32kFindHook(Hook->Id, W32Thread, &Hook->Link, FALSE);
    return (Next != NULL) ? Next : W32kFindHook(Hook->Id, W32Thread, NULL, TRUE);
}

static
VOID
W32kUnhook(
    _Inout_ PW32K_HOOK Hook)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Hook->Unhooked)
        return;
    Hook->Unhooked = TRUE;
    if (Hook->Calls == 0)
    {
        RemoveEntryList(&Hook->Link);
        InitializeListHead(&Hook->Link);
    }
    W32kDestroyUserObject(Hook);
}

static
VOID
W32kEndHookCall(
    _Inout_ PW32K_HOOK Hook)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Hook->Calls > 0);

    if (--Hook->Calls == 0 && Hook->Unhooked)
    {
        RemoveEntryList(&Hook->Link);
        InitializeListHead(&Hook->Link);
    }
}

static
LRESULT
W32kCallHookHere(
    _Inout_ PW32K_HOOK Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_HOOK_PARAMS Params;
    PW32K_HOOK Previous;
    BOOLEAN Remote = (Hook->Thread->Process != W32Thread->Process) && Hook->Module.Length != 0;
    SIZE_T ModuleChars = Remote ? Hook->Module.Length / sizeof(WCHAR) : 0;
    SIZE_T Offset = FIELD_OFFSET(W32K_HOOK_PARAMS, Module[ModuleChars + 1]);
    SIZE_T Total;
    PVOID Output;
    ULONG OutputLength;
    LRESULT Result = 0;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(!Hook->Unhooked);

    if (Data != NULL)
        Offset = (Offset + 15) & ~(SIZE_T)15;
    Total = Offset + ((Data != NULL) ? Size : 0);
    Params = ExAllocatePoolZero(PagedPool, Total, W32K_TAG_HOOK);
    if (Params == NULL)
        return 0;

    Params->Proc = Remote ? Hook->Proc - Hook->ModuleBase : Hook->Proc;
    Params->Handle = Hook->Header.Handle;
    Params->ProcessId = HandleToUlong(PsGetThreadProcessId(Hook->Thread->Thread));
    Params->ThreadId = HandleToUlong(PsGetThreadId(Hook->Thread->Thread));
    Params->Id = Hook->Id;
    Params->Code = Code;
    Params->WParam = WParam;
    Params->LParam = LParam;
    Params->PrevUnicode = !Hook->Ansi;
    Params->NextUnicode = !Hook->Ansi;
    if (Remote)
        RtlCopyMemory(Params->Module, Hook->Module.Buffer, Hook->Module.Length);
    Params->Module[ModuleChars] = UNICODE_NULL;
    if (Data != NULL)
        RtlCopyMemory((PUCHAR)Params + Offset, Data, Size);

    W32kReferenceUserObject(Hook);
    Hook->Calls++;
    Previous = Queue->CurrentHook;
    Queue->CurrentHook = Hook;
    Status = W32kCallClient(W32kCallbackWindowsHook, Params, (ULONG)Total, &Output, &OutputLength);
    ASSERT(W32kThreadQueue(W32Thread) == Queue);
    Queue->CurrentHook = Previous;
    W32kEndHookCall(Hook);
    W32kDereferenceUserObject(Hook);
    ExFreePoolWithTag(Params, W32K_TAG_HOOK);

    if (NT_SUCCESS(Status) && Output != NULL && OutputLength >= sizeof(LRESULT))
    {
        _SEH2_TRY
        {
            ProbeForRead(Output, sizeof(LRESULT), sizeof(UCHAR));
            Result = *(LRESULT *)Output;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = 0;
        }
        _SEH2_END;
    }
    return Result;
}

static
LRESULT
W32kCallHook(
    _Inout_ PW32K_HOOK Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size);

static
LRESULT
W32kCallNextHook(
    _In_ PW32K_HOOK Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PW32K_HOOK Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (IsListEmpty(&Hook->Link))
        return 0;
    Next = W32kNextHook(Hook, W32kGetCurrentThread());
    if (Next == NULL)
        return 0;
    return W32kCallHook(Next, Code, WParam, LParam, Data, Size);
}

static
LRESULT
W32kCallHook(
    _Inout_ PW32K_HOOK Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Owner = W32kThreadQueue(Hook->Thread);
    LRESULT Result = 0;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Hook->Unhooked);

    if (!W32kIsLowLevelHook(Hook->Id) || Hook->Thread == W32Thread)
    {
        Status = W32kEnsureThreadState(W32Thread);
        if (!NT_SUCCESS(Status))
            return 0;
        return W32kCallHookHere(Hook, Code, WParam, LParam, Data, Size);
    }

    ASSERT(Data != NULL);
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status) || Owner == NULL || Owner->Exiting)
        return W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size);
    W32kReferenceUserObject(Hook);
    Status = W32kSendHookRequest(Owner, Hook, Code, WParam, Data, Size, W32K_LOW_LEVEL_HOOK_TIMEOUT, &Result);
    if (Status == STATUS_TIMEOUT && !Hook->Unhooked)
    {
        /* A low-level hook that does not answer in time is removed and the event goes to the next hook */
        Result = W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size);
        W32kUnhook(Hook);
    }
    else if (!NT_SUCCESS(Status))
    {
        Result = W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size);
    }
    W32kDereferenceUserObject(Hook);
    return Result;
}

LRESULT
W32kRunHookRequest(
    _In_ PVOID Object,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_reads_bytes_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PW32K_HOOK Hook = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsLowLevelHook(Hook->Id));
    ASSERT(Hook->Thread == W32kGetCurrentThread());

    if (Hook->Unhooked)
        return W32kCallNextHook(Hook, Code, WParam, (LPARAM)Data, Data, Size);
    return W32kCallHookHere(Hook, Code, WParam, (LPARAM)Data, Data, Size);
}

VOID
W32kReleaseHookRequest(
    _In_ PVOID Object)
{
    ASSERT(W32kIsUserLockedExclusive());
    W32kDereferenceUserObject(Object);
}

LRESULT
W32kCallLowLevelHook(
    _In_ INT Id,
    _In_ WPARAM WParam,
    _In_reads_bytes_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_HOOK Hook;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsLowLevelHook(Id));

    if (W32Thread == NULL)
        return 0;
    Hook = W32kFindHook(Id, W32Thread, NULL, TRUE);
    if (Hook == NULL)
        return 0;
    return W32kCallHook(Hook, HC_ACTION, WParam, (LPARAM)Data, Data, Size);
}

VOID
W32kFreeThreadHooks(
    _In_ PW32K_THREAD W32Thread)
{
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;
    PW32K_HOOK Hook;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < W32K_HOOK_COUNT; Index++)
    {
        for (Link = W32kHookLists[Index].Flink; Link != &W32kHookLists[Index]; Link = Next)
        {
            Next = Link->Flink;
            Hook = CONTAINING_RECORD(Link, W32K_HOOK, Link);
            if (Hook->Thread == W32Thread || Hook->Target == W32Thread)
                W32kUnhook(Hook);
        }
    }
}

static
NTSTATUS
W32kCaptureHookModule(
    _In_opt_ PUNICODE_STRING UserModule,
    _Out_ PUNICODE_STRING Module)
{
    UNICODE_STRING Captured;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlInitEmptyUnicodeString(Module, NULL, 0);
    if (UserModule == NULL)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead(UserModule, sizeof(*UserModule), sizeof(ULONG));
        Captured = *UserModule;
        if (Captured.Length != 0)
            ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.Length == 0)
        return STATUS_SUCCESS;
    if ((Captured.Length & 1) != 0 || Captured.Length > MAX_PATH * sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;

    Module->Buffer = ExAllocatePoolWithTag(PagedPool, Captured.Length, W32K_TAG_HOOK);
    if (Module->Buffer == NULL)
        return STATUS_NO_MEMORY;
    _SEH2_TRY
    {
        RtlCopyMemory(Module->Buffer, Captured.Buffer, Captured.Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Module->Buffer, W32K_TAG_HOOK);
        RtlInitEmptyUnicodeString(Module, NULL, 0);
        return Status;
    }
    Module->Length = Module->MaximumLength = Captured.Length;
    return STATUS_SUCCESS;
}

static
DWORD
W32kResolveHookTarget(
    _In_ DWORD ThreadId,
    _Out_ PW32K_THREAD *Target)
{
    PETHREAD Thread;

    *Target = NULL;
    if (!NT_SUCCESS(W32kLookupSessionThread(ThreadId, &Thread)))
        return ERROR_INVALID_PARAMETER;
    if (!PsIsThreadTerminating(Thread))
        *Target = PsGetThreadWin32Thread(Thread);
    ObDereferenceObject(Thread);
    return (*Target != NULL) ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
}

HHOOK
APIENTRY
NtUserSetWindowsHookEx(
    _In_opt_ HINSTANCE Instance,
    _In_opt_ PUNICODE_STRING UserModule,
    _In_ DWORD ThreadId,
    _In_ INT Id,
    _In_ HOOKPROC Proc,
    _In_ BOOL Ansi)
{
    PW32K_THREAD W32Thread;
    PW32K_THREAD Target = NULL;
    UNICODE_STRING Module;
    PW32K_HOOK Hook;
    HANDLE Handle;
    NTSTATUS Status;
    DWORD Error = ERROR_SUCCESS;

    PAGED_CODE();

    if (Id < WH_MIN || Id > WH_MAX)
    {
        W32kSetLastError(ERROR_INVALID_HOOK_FILTER);
        return NULL;
    }
    if (Proc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_FILTER_PROC);
        return NULL;
    }
    if (Id == WH_JOURNALRECORD || Id == WH_JOURNALPLAYBACK)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    if (ThreadId != 0 && W32kIsGlobalOnlyHook(Id))
    {
        W32kSetLastError(ERROR_GLOBAL_ONLY_HOOK);
        return NULL;
    }

    Status = W32kCaptureHookModule(UserModule, &Module);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
        Error = RtlNtStatusToDosError(Status);
    else if (ThreadId != 0)
        Error = W32kResolveHookTarget(ThreadId, &Target);
    if (Error == ERROR_SUCCESS && Instance == NULL && !W32kIsLowLevelHook(Id) &&
        (Target == NULL || Target->Process != W32Thread->Process))
        Error = ERROR_HOOK_NEEDS_HMOD;
    /* TODO: a hook for a thread of another desktop, and the UIPI check of the target */
    if (Error != ERROR_SUCCESS)
    {
        W32kLeaveUser();
        if (Module.Buffer != NULL)
            ExFreePoolWithTag(Module.Buffer, W32K_TAG_HOOK);
        W32kSetLastError(Error);
        return NULL;
    }

    Hook = W32kCreateUserObject(W32kUserHook, sizeof(*Hook), W32Thread, &Handle);
    if (Hook == NULL)
    {
        W32kLeaveUser();
        if (Module.Buffer != NULL)
            ExFreePoolWithTag(Module.Buffer, W32K_TAG_HOOK);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Hook->Id = Id;
    Hook->Ansi = Ansi != FALSE;
    Hook->Proc = (ULONG_PTR)Proc;
    Hook->ModuleBase = (ULONG_PTR)Instance;
    Hook->Module = Module;
    Hook->Thread = W32Thread;
    Hook->Target = Target;
    Hook->Desktop = (Target == NULL) ? W32Thread->Desktop : NULL;
    InsertHeadList(W32K_HOOK_LIST(Id), &Hook->Link);
    /* TODO: calls of the WH_CBT, WH_GETMESSAGE, WH_CALLWNDPROC(RET), WH_KEYBOARD, WH_MOUSE, WH_MSGFILTER, WH_SYSMSGFILTER, WH_SHELL, WH_FOREGROUNDIDLE and WH_DEBUG hooks */
    W32kLeaveUser();
    return (HHOOK)Handle;
}

BOOL
APIENTRY
NtUserUnhookWindowsHookEx(
    _In_ HHOOK Handle)
{
    PW32K_HOOK Hook;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Hook = W32kValidateUserHandle(Handle, W32kUserHook);
    if (Hook == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HOOK_HANDLE);
        return FALSE;
    }
    ASSERT(!Hook->Unhooked);
    W32kUnhook(Hook);
    W32kLeaveUser();
    return TRUE;
}

LRESULT
APIENTRY
NtUserCallNextHookEx(
    _In_opt_ HHOOK Handle,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    PW32K_HOOK Current;
    union
    {
        KBDLLHOOKSTRUCT Keyboard;
        MSLLHOOKSTRUCT Mouse;
    } Data;
    ULONG Size = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    LRESULT Result;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Handle);

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    Current = (Queue != NULL) ? Queue->CurrentHook : NULL;
    if (Current == NULL)
    {
        W32kLeaveUser();
        return 0;
    }
    if (Current->Id == WH_KEYBOARD_LL)
        Size = sizeof(Data.Keyboard);
    else if (Current->Id == WH_MOUSE_LL)
        Size = sizeof(Data.Mouse);
    if (Size != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead((PVOID)LParam, Size, sizeof(ULONG));
            RtlCopyMemory(&Data, (PVOID)LParam, Size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    /* TODO: the data of the other hook types is passed on as the caller's pointer, so only a hook of the same process can read it */
    /* TODO: a WoW64 caller passes the 32-bit layouts of KBDLLHOOKSTRUCT and MSLLHOOKSTRUCT */
    if (!NT_SUCCESS(Status))
        Result = 0;
    else
        Result = W32kCallNextHook(Current, Code, WParam, LParam, (Size != 0) ? &Data : NULL, Size);
    W32kLeaveUser();
    return Result;
}
