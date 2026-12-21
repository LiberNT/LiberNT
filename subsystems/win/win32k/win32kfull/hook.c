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
    BOOLEAN Global;
    BOOLEAN Unhooked;
    BOOLEAN Destroyed;
    LONG Calls;
    ULONG_PTR Proc;
    ULONG_PTR ModuleBase;
    UNICODE_STRING Module;
    PW32K_THREAD Thread;
    PW32K_THREAD Target;
    PW32K_DESKTOP Desktop;
} W32K_HOOK, *PW32K_HOOK;

static LIST_ENTRY W32kHookLists[W32K_HOOK_COUNT];
static LIST_ENTRY W32kEndedTargetHooks;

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
    ASSERT(Hook->Destroyed);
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
    InitializeListHead(&W32kEndedTargetHooks);
    W32kRegisterUserCleanup(W32kUserHook, W32kHookCleanup);
}

static
BOOLEAN
W32kHookApplies(
    _In_ PW32K_HOOK Hook,
    _In_ PW32K_THREAD W32Thread,
    _In_ BOOLEAN Global)
{
    if (Hook->Unhooked || Hook->Global != Global)
        return FALSE;
    if (Hook->Id == WH_KEYBOARD_LL && W32kRawKeyboardReceiver(Hook->Thread->Process))
        return FALSE;
    if (Global)
        return Hook->Desktop == W32Thread->Desktop;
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
W32kFirstHook(
    _In_ INT Id,
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_HOOK Hook = W32kFindHook(Id, W32Thread, NULL, FALSE);

    return (Hook != NULL) ? Hook : W32kFindHook(Id, W32Thread, NULL, TRUE);
}

BOOLEAN
W32kIsHooked(
    _In_ INT Id)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Id >= WH_MIN && Id <= WH_MAX);

    return W32Thread != NULL && W32kFirstHook(Id, W32Thread) != NULL;
}

static
PW32K_HOOK
W32kNextHook(
    _In_ PW32K_HOOK Hook,
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_HOOK Next;

    ASSERT(!IsListEmpty(&Hook->Link));

    if (Hook->Global)
        return W32kFindHook(Hook->Id, W32Thread, &Hook->Link, TRUE);
    Next = W32kFindHook(Hook->Id, W32Thread, &Hook->Link, FALSE);
    return (Next != NULL) ? Next : W32kFindHook(Hook->Id, W32Thread, NULL, TRUE);
}

static
VOID
W32kRemoveHookFromChain(
    _Inout_ PW32K_HOOK Hook)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Hook->Unhooked);
    ASSERT(Hook->Calls == 0);

    RemoveEntryList(&Hook->Link);
    if (Hook->Destroyed)
        InitializeListHead(&Hook->Link);
    else
        InsertTailList(&W32kEndedTargetHooks, &Hook->Link);
}

static
VOID
W32kUnlinkHook(
    _Inout_ PW32K_HOOK Hook)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Hook->Unhooked)
        return;
    Hook->Unhooked = TRUE;
    if (Hook->Calls == 0)
        W32kRemoveHookFromChain(Hook);
}

static
VOID
W32kUnhook(
    _Inout_ PW32K_HOOK Hook)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Hook->Destroyed)
        return;
    Hook->Destroyed = TRUE;
    if (!Hook->Unhooked)
    {
        W32kUnlinkHook(Hook);
    }
    else if (Hook->Calls == 0)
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
        W32kRemoveHookFromChain(Hook);
}

static
VOID
NTAPI
W32kReleaseHookCall(
    _In_ PVOID Object)
{
    PW32K_HOOK Hook = Object;

    ASSERT(W32kIsUserLockedExclusive());

    W32kEndHookCall(Hook);
    W32kDereferenceUserObject(Hook);
}

static
LRESULT
W32kCallHookHere(
    _Inout_ PW32K_HOOK Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _In_ BOOLEAN DataUnicode,
    _Out_writes_bytes_opt_(ReplySize) PVOID Reply,
    _In_ ULONG ReplySize)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_HOOK_PARAMS Params;
    W32K_POOL_LOCK ParamsLock;
    W32K_POOL_LOCK HookLock;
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
    Params->PrevUnicode = DataUnicode;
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
    W32kPushPoolLock(Params, W32K_TAG_HOOK, &ParamsLock);
    W32kPushReleaseLock(Hook, W32kReleaseHookCall, &HookLock);
    Status = W32kCallClient(W32kCallbackWindowsHook, Params, (ULONG)Total, &Output, &OutputLength);
    ASSERT(W32kThreadQueue(W32Thread) == Queue);
    Queue->CurrentHook = Previous;
    W32kPopAndFreePoolLock(&HookLock);
    W32kPopAndFreePoolLock(&ParamsLock);

    if (NT_SUCCESS(Status) && Output != NULL && OutputLength >= sizeof(LRESULT))
    {
        _SEH2_TRY
        {
            ProbeForRead(Output, OutputLength, sizeof(UCHAR));
            Result = *(LRESULT *)Output;
            if (Reply != NULL && OutputLength > sizeof(LRESULT))
                RtlCopyMemory(Reply, (PUCHAR)Output + sizeof(LRESULT), min(OutputLength - sizeof(LRESULT), ReplySize));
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
    _In_ ULONG Size,
    _In_ BOOLEAN DataUnicode,
    _Out_writes_bytes_opt_(ReplySize) PVOID Reply,
    _In_ ULONG ReplySize);

static
LRESULT
W32kCallNextHook(
    _In_ PW32K_HOOK Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _In_ BOOLEAN DataUnicode,
    _Out_writes_bytes_opt_(ReplySize) PVOID Reply,
    _In_ ULONG ReplySize)
{
    PW32K_HOOK Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (IsListEmpty(&Hook->Link))
        return 0;
    Next = W32kNextHook(Hook, W32kGetCurrentThread());
    if (Next == NULL)
        return 0;
    return W32kCallHook(Next, Code, WParam, LParam, Data, Size, DataUnicode, Reply, ReplySize);
}

static
LRESULT
W32kCallHook(
    _Inout_ PW32K_HOOK Hook,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _In_ BOOLEAN DataUnicode,
    _Out_writes_bytes_opt_(ReplySize) PVOID Reply,
    _In_ ULONG ReplySize)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Owner = W32kThreadQueue(Hook->Thread);
    W32K_THREAD_LOCK HookLock;
    LRESULT Result = 0;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Hook->Unhooked);

    if (!W32kIsLowLevelHook(Hook->Id) || Hook->Thread == W32Thread)
    {
        Status = W32kEnsureThreadState(W32Thread);
        if (!NT_SUCCESS(Status))
            return 0;
        return W32kCallHookHere(Hook, Code, WParam, LParam, Data, Size, DataUnicode, Reply, ReplySize);
    }

    ASSERT(Data != NULL);
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status) || Owner == NULL || Owner->Exiting)
        return W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size, DataUnicode, NULL, 0);
    W32kThreadLock(Hook, &HookLock);
    Status = W32kSendHookRequest(Owner, Hook, Code, WParam, Data, Size, W32K_LOW_LEVEL_HOOK_TIMEOUT, &Result);
    if (Status == STATUS_TIMEOUT && !Hook->Unhooked)
    {
        /* A low-level hook that does not answer in time is removed and the event goes to the next hook */
        Result = W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size, DataUnicode, NULL, 0);
        W32kUnhook(Hook);
    }
    else if (!NT_SUCCESS(Status))
    {
        Result = W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size, DataUnicode, NULL, 0);
    }
    W32kThreadUnlock(&HookLock);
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
        return W32kCallNextHook(Hook, Code, WParam, (LPARAM)Data, Data, Size, TRUE, NULL, 0);
    return W32kCallHookHere(Hook, Code, WParam, (LPARAM)Data, Data, Size, TRUE, NULL, 0);
}

VOID
W32kReleaseHookRequest(
    _In_ PVOID Object)
{
    ASSERT(W32kIsUserLockedExclusive());
    W32kDereferenceUserObject(Object);
}

LRESULT
W32kCallHooks(
    _In_ INT Id,
    _In_ INT Code,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _Out_writes_bytes_opt_(ReplySize) PVOID Reply,
    _In_ ULONG ReplySize)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_HOOK Hook;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Id >= WH_MIN && Id <= WH_MAX);
    ASSERT(Data != NULL || Size == 0);

    if (W32Thread == NULL)
        return 0;
    Hook = W32kFirstHook(Id, W32Thread);
    if (Hook == NULL)
        return 0;
    return W32kCallHook(Hook, Code, WParam, LParam, Data, Size, TRUE, Reply, ReplySize);
}

LRESULT
W32kCallLowLevelHook(
    _In_ INT Id,
    _In_ WPARAM WParam,
    _In_reads_bytes_(Size) PVOID Data,
    _In_ ULONG Size)
{
    ASSERT(W32kIsLowLevelHook(Id));

    return W32kCallHooks(Id, HC_ACTION, WParam, (LPARAM)Data, Data, Size, NULL, 0);
}

VOID
W32kCallWndProcHooks(
    _In_ INT Id,
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN KernelLParam,
    _In_ BOOLEAN OtherThread,
    _In_ LRESULT Result)
{
    SIZE_T Header = (Id == WH_CALLWNDPROC) ? sizeof(CWPSTRUCT) : sizeof(CWPRETSTRUCT);
    SIZE_T Offset = Header;
    SIZE_T Packed = 0;
    SIZE_T ReplySize;
    CWPRETSTRUCT *Ret;
    CWPSTRUCT *Cwp;
    PUCHAR Buffer;
    PVOID Placed = NULL;
    W32K_POOL_LOCK PlacedLock;
    W32K_POOL_LOCK BufferLock;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Id == WH_CALLWNDPROC || Id == WH_CALLWNDPROCRET);

    if (!W32kIsHooked(Id))
        return;
    if (KernelLParam && LParam != 0)
    {
        Packed = W32kPackedSize(Message, WParam, LParam, &ReplySize);
        if (Packed != 0)
            Offset = ALIGN_UP_BY(Header, 16);
    }
    if (Offset + Packed > MAXULONG)
        return;
    Buffer = ExAllocatePoolZero(PagedPool, Offset + Packed, W32K_TAG_HOOK);
    if (Buffer == NULL)
        return;
    if (Id == WH_CALLWNDPROC)
    {
        Cwp = (CWPSTRUCT *)Buffer;
        Cwp->lParam = LParam;
        Cwp->wParam = WParam;
        Cwp->message = Message;
        Cwp->hwnd = W32kWindowHandle(Window);
    }
    else
    {
        Ret = (CWPRETSTRUCT *)Buffer;
        Ret->lResult = Result;
        Ret->lParam = LParam;
        Ret->wParam = WParam;
        Ret->message = Message;
        Ret->hwnd = W32kWindowHandle(Window);
    }
    if (Packed != 0)
        W32kPack(Buffer + Offset, Packed, Message, WParam, LParam);
    if (Packed != 0 && Message == WM_COPYDATA &&
        !NT_SUCCESS(W32kPlaceCopyData((COPYDATASTRUCT *)(Buffer + Offset), (const COPYDATASTRUCT *)LParam, &Placed, &PlacedLock)))
    {
        ExFreePoolWithTag(Buffer, W32K_TAG_HOOK);
        return;
    }
    /* TODO: the data of a message sent with a user-mode pointer is passed as that pointer, which only a hook of the same process can read */
    W32kPushPoolLock(Buffer, W32K_TAG_HOOK, &BufferLock);
    W32kCallHooks(Id, HC_ACTION, OtherThread ? 1 : 0, (LPARAM)Buffer, Buffer, (ULONG)(Offset + Packed), NULL, 0);
    W32kPopAndFreePoolLock(&BufferLock);
    W32kFreePlacedData(Placed, &PlacedLock);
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
            if (Hook->Thread == W32Thread)
            {
                W32kUnhook(Hook);
            }
            else if (Hook->Target == W32Thread)
            {
                W32kUnlinkHook(Hook);
                Hook->Target = NULL;
            }
        }
    }
    for (Link = W32kEndedTargetHooks.Flink; Link != &W32kEndedTargetHooks; Link = Next)
    {
        Next = Link->Flink;
        Hook = CONTAINING_RECORD(Link, W32K_HOOK, Link);
        ASSERT(Hook->Unhooked);
        ASSERT(!Hook->Destroyed);
        ASSERT(Hook->Target == NULL);
        if (Hook->Thread == W32Thread)
            W32kUnhook(Hook);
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
    Hook->Global = (Target == NULL);
    Hook->Proc = (ULONG_PTR)Proc;
    Hook->ModuleBase = (ULONG_PTR)Instance;
    Hook->Module = Module;
    Hook->Thread = W32Thread;
    Hook->Target = Target;
    Hook->Desktop = (Target == NULL) ? W32Thread->Desktop : NULL;
    InsertHeadList(W32K_HOOK_LIST(Id), &Hook->Link);
    /* TODO: calls of the WH_SHELL, WH_FOREGROUNDIDLE and WH_DEBUG hooks, and the HCBT_MOVESIZE, HCBT_SYSCOMMAND, HCBT_KEYSKIPPED, HCBT_CLICKSKIPPED and HCBT_QS codes */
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
    ASSERT(!Hook->Destroyed);
    if (Hook->Unhooked)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kUnhook(Hook);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserUnhookWindowsHook(
    _In_ INT Id,
    _In_ HOOKPROC Proc)
{
    PW32K_THREAD W32Thread;
    PLIST_ENTRY Link;
    PW32K_HOOK Hook;

    PAGED_CODE();

    if (Id < WH_MIN || Id > WH_MAX)
    {
        W32kSetLastError(ERROR_HOOK_NOT_INSTALLED);
        return FALSE;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    for (Link = W32K_HOOK_LIST(Id)->Flink; Link != W32K_HOOK_LIST(Id); Link = Link->Flink)
    {
        Hook = CONTAINING_RECORD(Link, W32K_HOOK, Link);
        if (!Hook->Unhooked && Hook->Thread == W32Thread && Hook->Proc == (ULONG_PTR)Proc)
        {
            W32kUnhook(Hook);
            W32kLeaveUser();
            return TRUE;
        }
    }
    W32kLeaveUser();
    W32kSetLastError(ERROR_HOOK_NOT_INSTALLED);
    return FALSE;
}

BOOLEAN
W32kCallMsgFilter(
    _Inout_ PMSG Message,
    _In_ INT Code)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kCallHooks(WH_SYSMSGFILTER, Code, 0, (LPARAM)Message, Message, sizeof(*Message), Message,
                      sizeof(*Message)) != 0)
    {
        return TRUE;
    }
    return W32kCallHooks(WH_MSGFILTER, Code, 0, (LPARAM)Message, Message, sizeof(*Message), Message,
                         sizeof(*Message)) != 0;
}

BOOL
APIENTRY
NtUserCallMsgFilter(
    _Inout_ LPMSG UserMessage,
    _In_ INT Code)
{
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Result;
    MSG Message;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserMessage, sizeof(*UserMessage), sizeof(ULONG_PTR));
        Message = *UserMessage;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Result = W32kCallMsgFilter(&Message, Code);
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserMessage, sizeof(*UserMessage), sizeof(ULONG_PTR));
        *UserMessage = Message;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Result;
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
        Result = W32kCallNextHook(Current, Code, WParam, LParam, (Size != 0) ? &Data : NULL, Size, !Current->Ansi, NULL, 0);
    W32kLeaveUser();
    return Result;
}

HHOOK
APIENTRY
NtUserSetWindowsHookAW(
    _In_ INT Id,
    _In_ HOOKPROC Proc,
    _In_ BOOL Ansi)
{
    PAGED_CODE();

    return NtUserSetWindowsHookEx(NULL, NULL, HandleToULong(PsGetCurrentThreadId()), Id, Proc, Ansi);
}
