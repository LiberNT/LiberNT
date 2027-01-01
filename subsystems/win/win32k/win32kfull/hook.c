/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows hooks: SetWindowsHookEx chains and the calls into them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_HOOK_COUNT (WH_MAX - WH_MIN + 1)
#define W32K_HOOK_LIST(Id) (&W32kHookLists[(Id) - WH_MIN])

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

typedef struct _W32K_HOOK_SESSION
{
    LIST_ENTRY W32kHookLists[W32K_HOOK_COUNT];
    LIST_ENTRY W32kEndedTargetHooks;
} W32K_HOOK_SESSION;

W32K_DEFINE_SESSION_PART(W32kHookSession, W32K_HOOK_SESSION, NULL);

#define W32kHookSessionOf() W32K_FULL_SESSION(W32kHookSession, W32K_HOOK_SESSION)
#define W32kHookLists (W32kHookSessionOf()->W32kHookLists)
#define W32kEndedTargetHooks (W32kHookSessionOf()->W32kEndedTargetHooks)

static
BOOLEAN
W32kIsLowLevelHook(
    _In_ INT Id)
{
    return Id == WH_KEYBOARD_LL || Id == WH_MOUSE_LL;
}

static
BOOLEAN
W32kIsWindowProcHook(
    _In_ INT Id)
{
    return Id == WH_CALLWNDPROC || Id == WH_CALLWNDPROCRET;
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

/* A 32-bit process cannot load the module of a 64-bit hook, nor the other way round */
static
BOOLEAN
W32kIsOtherBitnessHook(
    _In_ PW32K_HOOK Hook,
    _In_ PW32K_THREAD W32Thread)
{
    if (Hook->Module.Length == 0 || Hook->Thread->Process == W32Thread->Process)
        return FALSE;
    return (PsGetProcessWow64Process(PsGetThreadProcess(Hook->Thread->Thread)) == NULL) !=
           (PsGetProcessWow64Process(PsGetThreadProcess(W32Thread->Thread)) == NULL);
}

static
BOOLEAN
W32kRunsOnHookThread(
    _In_ PW32K_HOOK Hook,
    _In_ PW32K_THREAD W32Thread)
{
    return W32kIsLowLevelHook(Hook->Id) || W32kIsOtherBitnessHook(Hook, W32Thread);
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
    if (Hook->Id != WH_KEYBOARD && Hook->Id != WH_MOUSE && W32kIsOtherBitnessHook(Hook, W32Thread))
        return FALSE;
    if (Global)
        return Hook->Desktop == W32Thread->Desktop &&
               (W32kIsLowLevelHook(Hook->Id) || !W32kIsLowerIntegrity(Hook->Thread, W32Thread));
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
    if (W32kIsWindowProcHook(Hook->Id))
        W32kPublishWindowProcHook(FALSE);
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
    const VOID *PreviousData;
    ULONG PreviousSize;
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
    Params->LParam = Data != NULL ? 0 : LParam;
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
    PreviousData = Queue->CurrentHookData;
    PreviousSize = Queue->CurrentHookSize;
    Queue->CurrentHook = Hook;
    Queue->CurrentHookData = Data;
    Queue->CurrentHookSize = Data != NULL ? Size : 0;
    W32kPushPoolLock(Params, W32K_TAG_HOOK, &ParamsLock);
    W32kPushReleaseLock(Hook, W32kReleaseHookCall, &HookLock);
    Status = W32kCallClient(W32kCallbackWindowsHook, Params, (ULONG)Total, &Output, &OutputLength);
    ASSERT(W32kThreadQueue(W32Thread) == Queue);
    Queue->CurrentHook = Previous;
    Queue->CurrentHookData = PreviousData;
    Queue->CurrentHookSize = PreviousSize;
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
    W32K_THREAD_LOCK DebugLock;
    DEBUGHOOKINFO Debug;
    LRESULT Result = 0;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Hook->Unhooked);

    /* WH_DEBUG runs before every other hook procedure, and a nonzero answer keeps that procedure from being called */
    if (Hook->Id != WH_DEBUG && W32kIsHooked(WH_DEBUG))
    {
        Debug.idThread = HandleToUlong(PsGetCurrentThreadId());
        /* FIXME: idThreadInstaller is the thread that installed the hook about to run until a Windows run tells which */
        Debug.idThreadInstaller = HandleToUlong(PsGetThreadId(Hook->Thread->Thread));
        Debug.lParam = LParam;
        Debug.wParam = WParam;
        Debug.code = Code;
        W32kThreadLock(Hook, &DebugLock);
        Result = W32kCallHooks(WH_DEBUG, HC_ACTION, (WPARAM)Hook->Id, (LPARAM)&Debug, &Debug, sizeof(Debug), NULL, 0);
        if (Result != 0 || Hook->Unhooked)
        {
            /* FIXME: a hook the debug hook refuses gives 0 without calling the rest of its chain */
            W32kThreadUnlock(&DebugLock);
            return 0;
        }
        W32kThreadUnlock(&DebugLock);
        Result = 0;
    }

    if (!W32kRunsOnHookThread(Hook, W32Thread) || Hook->Thread == W32Thread)
    {
        Status = W32kEnsureThreadState(W32Thread);
        if (!NT_SUCCESS(Status))
            return 0;
        return W32kCallHookHere(Hook, Code, WParam, LParam, Data, Size, DataUnicode, Reply, ReplySize);
    }

    ASSERT(Data != NULL || !W32kIsLowLevelHook(Hook->Id));
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status) || Owner == NULL || Owner->Exiting)
        return W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size, DataUnicode, NULL, 0);
    W32kThreadLock(Hook, &HookLock);
    Status = W32kSendHookRequest(Owner, Hook, Code, WParam, LParam, Data, Size, W32kGetLowLevelHooksTimeout(), &Result);
    if (Status == STATUS_TIMEOUT && !Hook->Unhooked)
    {
        /* A low-level hook that does not answer in time is removed and the event goes to the next hook */
        Result = W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size, DataUnicode, NULL, 0);
        if (W32kIsLowLevelHook(Hook->Id))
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
    _In_ LPARAM LParam,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PW32K_HOOK Hook = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsLowLevelHook(Hook->Id) || Hook->Id == WH_KEYBOARD || Hook->Id == WH_MOUSE);
    ASSERT(Hook->Thread == W32kGetCurrentThread());

    if (Data != NULL)
        LParam = (LPARAM)Data;
    if (Hook->Unhooked)
        return W32kCallNextHook(Hook, Code, WParam, LParam, Data, Size, TRUE, NULL, 0);
    return W32kCallHookHere(Hook, Code, WParam, LParam, Data, Size, TRUE, NULL, 0);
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
    _In_ SIZE_T Packed,
    _In_ BOOLEAN OtherThread,
    _In_ LRESULT Result)
{
    SIZE_T Header = (Id == WH_CALLWNDPROC) ? sizeof(CWPSTRUCT) : sizeof(CWPRETSTRUCT);
    SIZE_T Offset = Header;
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
    if (Packed != 0)
        Offset = ALIGN_UP_BY(Header, 16);
    if (Offset + Packed > MAXULONG)
        return;
    Buffer = ExAllocatePoolZero(PagedPool, Offset + Packed, W32K_TAG_HOOK);
    if (Buffer == NULL)
        return;
    if (Id == WH_CALLWNDPROC)
    {
        Cwp = (CWPSTRUCT *)Buffer;
        Cwp->lParam = Packed != 0 ? 0 : LParam;
        Cwp->wParam = WParam;
        Cwp->message = Message;
        Cwp->hwnd = W32kWindowHandle(Window);
    }
    else
    {
        Ret = (CWPRETSTRUCT *)Buffer;
        Ret->lResult = Result;
        Ret->lParam = Packed != 0 ? 0 : LParam;
        Ret->wParam = WParam;
        Ret->message = Message;
        Ret->hwnd = W32kWindowHandle(Window);
    }
    /* The text of a list comes to the sender only, a hook finds none after the call either */
    if (Packed != 0 && (Id == WH_CALLWNDPROC || (Message != CB_GETLBTEXT && Message != LB_GETTEXT)))
        W32kPack(Buffer + Offset, Packed, Message, WParam, LParam);
    if (Packed != 0 && Message == WM_COPYDATA &&
        !NT_SUCCESS(W32kPlaceCopyData((COPYDATASTRUCT *)(Buffer + Offset), (const COPYDATASTRUCT *)LParam, &Placed, &PlacedLock)))
    {
        ExFreePoolWithTag(Buffer, W32K_TAG_HOOK);
        return;
    }
    W32kPushPoolLock(Buffer, W32K_TAG_HOOK, &BufferLock);
    W32kCallHooks(Id, HC_ACTION, OtherThread ? 1 : 0, (LPARAM)Buffer, Buffer, (ULONG)(Offset + Packed), NULL, 0);
    W32kPopAndFreePoolLock(&BufferLock);
    W32kFreePlacedData(Placed, &PlacedLock);
}

BOOLEAN
W32kThreadOwnsHooks(
    _In_ PW32K_THREAD W32Thread)
{
    PLIST_ENTRY Link;
    PW32K_HOOK Hook;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < W32K_HOOK_COUNT; Index++)
    {
        for (Link = W32kHookLists[Index].Flink; Link != &W32kHookLists[Index]; Link = Link->Flink)
        {
            Hook = CONTAINING_RECORD(Link, W32K_HOOK, Link);
            if (Hook->Thread == W32Thread && !Hook->Unhooked)
                return TRUE;
        }
    }
    return FALSE;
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
    if ((Captured.Length & 1) != 0 || Captured.Length > Captured.MaximumLength)
        return STATUS_INVALID_PARAMETER;
    if (Captured.Length > MAX_PATH * sizeof(WCHAR))
        return STATUS_DLL_NOT_FOUND;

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
    if (*Target != NULL && ((*Target)->Process->Flags & W32K_PROCESS_CSRSS) &&
        (*Target)->Process != W32kGetCurrentProcess())
    {
        return ERROR_ACCESS_DENIED;
    }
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
    /* FIXME: the last error of a thread hook refused by UIPI is not measured yet; ERROR_ACCESS_DENIED stands in */
    if (Error == ERROR_SUCCESS && Target != NULL && W32kIsLowerIntegrity(W32Thread, Target))
        Error = ERROR_ACCESS_DENIED;
    /* TODO: a hook for a thread of another desktop */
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
    if (W32kIsWindowProcHook(Id))
        W32kPublishWindowProcHook(TRUE);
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

/* The low-level hook structures a 32-bit process hands back to CallNextHookEx: the winuser.h layouts with a 32-bit ULONG_PTR */
typedef struct _W32K_KBDLLHOOKSTRUCT32
{
    DWORD vkCode;
    DWORD scanCode;
    DWORD flags;
    DWORD time;
    ULONG dwExtraInfo;
} W32K_KBDLLHOOKSTRUCT32;

typedef struct _W32K_MSLLHOOKSTRUCT32
{
    POINT pt;
    DWORD mouseData;
    DWORD flags;
    DWORD time;
    ULONG dwExtraInfo;
} W32K_MSLLHOOKSTRUCT32;

C_ASSERT(sizeof(W32K_KBDLLHOOKSTRUCT32) == 20);
C_ASSERT(sizeof(W32K_MSLLHOOKSTRUCT32) == 24);

static
NTSTATUS
W32kCaptureLowLevelHookData(
    _In_ INT Id,
    _In_ LPARAM LParam,
    _Out_ PKBDLLHOOKSTRUCT Keyboard,
    _Out_ PMSLLHOOKSTRUCT Mouse)
{
    BOOLEAN Wow64 = PsGetProcessWow64Process(PsGetCurrentProcess()) != NULL;
    W32K_KBDLLHOOKSTRUCT32 Keyboard32;
    W32K_MSLLHOOKSTRUCT32 Mouse32;

    PAGED_CODE();
    ASSERT(Id == WH_KEYBOARD_LL || Id == WH_MOUSE_LL);

    _SEH2_TRY
    {
        if (Id == WH_KEYBOARD_LL && Wow64)
        {
            ProbeForRead((PVOID)LParam, sizeof(Keyboard32), sizeof(ULONG));
            RtlCopyMemory(&Keyboard32, (PVOID)LParam, sizeof(Keyboard32));
            Keyboard->vkCode = Keyboard32.vkCode;
            Keyboard->scanCode = Keyboard32.scanCode;
            Keyboard->flags = Keyboard32.flags;
            Keyboard->time = Keyboard32.time;
            Keyboard->dwExtraInfo = Keyboard32.dwExtraInfo;
        }
        else if (Id == WH_KEYBOARD_LL)
        {
            ProbeForRead((PVOID)LParam, sizeof(*Keyboard), sizeof(ULONG));
            RtlCopyMemory(Keyboard, (PVOID)LParam, sizeof(*Keyboard));
        }
        else if (Wow64)
        {
            ProbeForRead((PVOID)LParam, sizeof(Mouse32), sizeof(ULONG));
            RtlCopyMemory(&Mouse32, (PVOID)LParam, sizeof(Mouse32));
            Mouse->pt = Mouse32.pt;
            Mouse->mouseData = Mouse32.mouseData;
            Mouse->flags = Mouse32.flags;
            Mouse->time = Mouse32.time;
            Mouse->dwExtraInfo = Mouse32.dwExtraInfo;
        }
        else
        {
            ProbeForRead((PVOID)LParam, sizeof(*Mouse), sizeof(ULONG));
            RtlCopyMemory(Mouse, (PVOID)LParam, sizeof(*Mouse));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return STATUS_SUCCESS;
}

/*
 * The message and the data a window procedure hook of the calling thread passes on, as a copy for the next hook. The hook
 * got the data in one piece, so it comes back in one piece; NULL when the hook passes on something else.
 */
static
PVOID
W32kCaptureNextWndProcData(
    _In_ PW32K_QUEUE Queue,
    _In_ LPARAM LParam)
{
    SIZE_T Header = Queue->CurrentHook->Id == WH_CALLWNDPROC ? sizeof(CWPSTRUCT) : sizeof(CWPRETSTRUCT);
    SIZE_T Offset = ALIGN_UP_BY(Header, 16);
    const CWPSTRUCT *Given;
    CWPSTRUCT *Passed;
    PUCHAR Buffer;
    LPARAM Data;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->CurrentHook->Id == WH_CALLWNDPROC || Queue->CurrentHook->Id == WH_CALLWNDPROCRET);
    C_ASSERT(FIELD_OFFSET(CWPRETSTRUCT, lParam) == sizeof(LRESULT) + FIELD_OFFSET(CWPSTRUCT, lParam));
    C_ASSERT(FIELD_OFFSET(CWPRETSTRUCT, message) == sizeof(LRESULT) + FIELD_OFFSET(CWPSTRUCT, message));

    /* TODO: a 32-bit or an ANSI hook passes its own form of the data on without another copy */
    if (Queue->CurrentHookData == NULL || Queue->CurrentHookSize <= Offset || Queue->CurrentHook->Ansi ||
        PsGetCurrentProcessWow64Process() != NULL)
        return NULL;
    Buffer = ExAllocatePoolWithTag(PagedPool, Queue->CurrentHookSize, W32K_TAG_HOOK);
    if (Buffer == NULL)
        return NULL;
    Given = (const CWPSTRUCT *)((const UCHAR *)Queue->CurrentHookData + Header - sizeof(CWPSTRUCT));
    Passed = (CWPSTRUCT *)(Buffer + Header - sizeof(CWPSTRUCT));
    RtlZeroMemory(Buffer, Offset);
    _SEH2_TRY
    {
        ProbeForRead((PVOID)LParam, Header, sizeof(UCHAR));
        RtlCopyMemory(Buffer, (PVOID)LParam, Header);
        if (Passed->message != Given->message || Passed->lParam == 0)
        {
            Status = STATUS_NOT_FOUND;
            _SEH2_LEAVE;
        }
        Data = Passed->lParam;
        if (Passed->message == EM_GETSEL || Passed->message == SBM_GETRANGE || Passed->message == CB_GETEDITSEL)
            Data -= sizeof(DWORD);
        ProbeForRead((PVOID)Data, Queue->CurrentHookSize - Offset, sizeof(UCHAR));
        RtlCopyMemory(Buffer + Offset, (PVOID)Data, Queue->CurrentHookSize - Offset);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
        return Buffer;
    ExFreePoolWithTag(Buffer, W32K_TAG_HOOK);
    return NULL;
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
    W32K_POOL_LOCK NextLock;
    PVOID NextData = NULL;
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
    RtlZeroMemory(&Data, sizeof(Data));
    if (Size != 0)
        Status = W32kCaptureLowLevelHookData(Current->Id, LParam, &Data.Keyboard, &Data.Mouse);
    if (Current->Id == WH_CALLWNDPROC || Current->Id == WH_CALLWNDPROCRET)
        NextData = W32kCaptureNextWndProcData(Queue, LParam);
    if (NextData != NULL)
    {
        Size = Queue->CurrentHookSize;
        W32kPushPoolLock(NextData, W32K_TAG_HOOK, &NextLock);
        Result = W32kCallNextHook(Current, Code, WParam, (LPARAM)NextData, NextData, Size, TRUE, NULL, 0);
        W32kPopAndFreePoolLock(&NextLock);
    }
    else if (!NT_SUCCESS(Status))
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
