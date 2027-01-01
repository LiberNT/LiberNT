/*
 * Win event hooks
 *
 * Copyright 2002 Alexandre Julliard
 * Copyright 2005 Dmitry Timoshkov
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "userp.h"

#define W32K_WINEVENT_VALID_FLAGS (WINEVENT_INCONTEXT | WINEVENT_SKIPOWNTHREAD | WINEVENT_SKIPOWNPROCESS)

typedef struct _W32K_WIN_EVENT_HOOK
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY Link;
    DWORD EventMin;
    DWORD EventMax;
    DWORD Flags;
    DWORD ProcessId;
    BOOLEAN HasTarget;
    BOOLEAN Unhooked;
    BOOLEAN Destroyed;
    LONG Calls;
    ULONG_PTR Proc;
    ULONG_PTR ModuleBase;
    UNICODE_STRING Module;
    PW32K_THREAD Thread;
    PW32K_THREAD Target;
    PW32K_DESKTOP Desktop;
} W32K_WIN_EVENT_HOOK, *PW32K_WIN_EVENT_HOOK;

typedef struct _W32K_WIN_EVENT_SESSION
{
    LIST_ENTRY W32kWinEventHooks;
} W32K_WIN_EVENT_SESSION;

W32K_DEFINE_SESSION_PART(W32kWinEventSession, W32K_WIN_EVENT_SESSION, NULL);

#define W32kWinEventSessionOf() W32K_FULL_SESSION(W32kWinEventSession, W32K_WIN_EVENT_SESSION)
#define W32kWinEventHooks (W32kWinEventSessionOf()->W32kWinEventHooks)

static
VOID
NTAPI
W32kWinEventHookCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_WIN_EVENT_HOOK Hook = (PW32K_WIN_EVENT_HOOK)Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Hook->Unhooked);
    ASSERT(Hook->Destroyed);
    ASSERT(Hook->Calls == 0);
    ASSERT(IsListEmpty(&Hook->Link));

    if (Hook->Module.Buffer != NULL)
        ExFreePoolWithTag(Hook->Module.Buffer, W32K_TAG_HOOK);
}

VOID
W32kInitializeWinEvents(VOID)
{
    InitializeListHead(&W32kWinEventHooks);
    W32kRegisterUserCleanup(W32kUserWinEventHook, W32kWinEventHookCleanup);
}

static
VOID
W32kUnlinkWinEventHook(
    _Inout_ PW32K_WIN_EVENT_HOOK Hook)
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
}

static
VOID
W32kUnhookWinEventHook(
    _Inout_ PW32K_WIN_EVENT_HOOK Hook)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kUnlinkWinEventHook(Hook);
    if (Hook->Destroyed)
        return;
    Hook->Destroyed = TRUE;
    W32kDestroyUserObject(Hook);
}

static
VOID
W32kEndWinEventCall(
    _Inout_ PW32K_WIN_EVENT_HOOK Hook)
{
    LONG Calls;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Hook->Calls > 0);

    Calls = --Hook->Calls;
    ASSERT(Calls >= 0);
    if (Calls == 0 && Hook->Unhooked)
    {
        RemoveEntryList(&Hook->Link);
        InitializeListHead(&Hook->Link);
    }
}

static
VOID
NTAPI
W32kReleaseWinEventCall(
    _In_ PVOID Object)
{
    PW32K_WIN_EVENT_HOOK Hook = Object;

    ASSERT(W32kIsUserLockedExclusive());

    W32kEndWinEventCall(Hook);
    W32kDereferenceUserObject(Hook);
}

VOID
W32kFreeThreadWinEvents(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_WIN_EVENT_HOOK Hook;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Link = W32kWinEventHooks.Flink; Link != &W32kWinEventHooks; Link = Next)
    {
        Next = Link->Flink;
        Hook = CONTAINING_RECORD(Link, W32K_WIN_EVENT_HOOK, Link);
        if (Hook->Thread == W32Thread)
            W32kUnhookWinEventHook(Hook);
        else if (Hook->Target == W32Thread)
            Hook->Target = NULL;
    }
}

static
BOOLEAN
W32kWinEventApplies(
    _In_ PW32K_WIN_EVENT_HOOK Hook,
    _In_ PW32K_THREAD W32Thread,
    _In_ PW32K_THREAD Source,
    _In_ DWORD Event)
{
    if (Hook->Unhooked || Hook->Proc == 0)
        return FALSE;
    if (Hook->Desktop != W32Thread->Desktop)
        return FALSE;
    if (Event < Hook->EventMin || Event > Hook->EventMax)
        return FALSE;
    if (Hook->ProcessId != 0 && Hook->ProcessId != HandleToUlong(PsGetProcessId(Source->Process->Process)))
        return FALSE;
    if (Hook->HasTarget && Hook->Target != Source)
        return FALSE;
    if ((Hook->Flags & WINEVENT_SKIPOWNPROCESS) && Hook->Thread->Process == Source->Process)
        return FALSE;
    if ((Hook->Flags & WINEVENT_SKIPOWNTHREAD) && Hook->Thread == Source)
        return FALSE;
    return TRUE;
}

static
VOID
W32kCallWinEventProc(
    _In_ PW32K_WIN_EVENT_HOOK Hook,
    _In_ const W32K_WIN_EVENT_RECORD *Record)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_WIN_EVENT_PARAMS Params;
    W32K_POOL_LOCK ParamsLock;
    BOOLEAN Remote;
    SIZE_T ModuleChars;
    SIZE_T Size;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Hook->Calls > 0);

    Remote = Hook->Thread->Process != W32Thread->Process && Hook->Module.Length != 0;
    ModuleChars = Remote ? Hook->Module.Length / sizeof(WCHAR) : 0;
    ASSERT(ModuleChars < MAX_PATH);
    Size = FIELD_OFFSET(W32K_WIN_EVENT_PARAMS, Module[ModuleChars + 1]);
    Params = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_HOOK);
    if (Params == NULL)
        return;
    Params->Event = Record->Event;
    Params->Window = Record->Window;
    Params->ObjectId = Record->ObjectId;
    Params->ChildId = Record->ChildId;
    Params->Handle = Hook->Header.Handle;
    Params->ThreadId = Record->ThreadId;
    Params->Time = Record->Time;
    Params->Proc = Remote ? Hook->Proc - Hook->ModuleBase : Hook->Proc;
    if (Remote)
        RtlCopyMemory(Params->Module, Hook->Module.Buffer, Hook->Module.Length);
    Params->Module[ModuleChars] = UNICODE_NULL;
    W32kPushPoolLock(Params, W32K_TAG_HOOK, &ParamsLock);
    W32kCallClient(W32kCallbackWinEventHook, Params, (ULONG)Size, NULL, NULL);
    W32kPopAndFreePoolLock(&ParamsLock);
}

static
VOID
W32kPostWinEvent(
    _In_ PW32K_WIN_EVENT_HOOK Hook,
    _In_ const W32K_WIN_EVENT_RECORD *Record)
{
    PW32K_QUEUE Owner = W32kThreadQueue(Hook->Thread);
    PW32K_SENT_MESSAGE Sent;

    ASSERT(W32kIsUserLockedExclusive());

    if (Owner == NULL || Owner->Exiting)
        return;
    Sent = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Sent), W32K_TAG_MESSAGE);
    if (Sent == NULL)
        return;
    Sent->Copy = ExAllocatePoolWithTag(PagedPool, sizeof(*Record), W32K_TAG_MESSAGE);
    if (Sent->Copy == NULL)
    {
        ExFreePoolWithTag(Sent, W32K_TAG_MESSAGE);
        return;
    }
    RtlCopyMemory(Sent->Copy, Record, sizeof(*Record));
    Sent->CopySize = sizeof(*Record);
    InitializeListHead(&Sent->SenderLink);
    InitializeListHead(&Sent->ResultLink);
    KeInitializeEvent(&Sent->Done, NotificationEvent, FALSE);
    Sent->Kind = W32kSentWinEvent;
    Sent->State = W32kSentQueued;
    Sent->References = 1;
    Sent->Receiver = Owner;
    Sent->Window = Record->Window;
    Sent->Message = Record->Event;
    W32kReferenceUserObject(Hook);
    Sent->Hook = Hook;
    InsertTailList(&Owner->WinEvents, &Sent->Link);
    W32kWakeQueue(Owner, QS_SENDMESSAGE);
}

VOID
W32kRunWinEventRequest(
    _In_ PVOID Object,
    _In_reads_bytes_(Size) PVOID Data,
    _In_ ULONG Size)
{
    PW32K_WIN_EVENT_HOOK Hook = Object;
    W32K_POOL_LOCK CallLock;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Size == sizeof(W32K_WIN_EVENT_RECORD));
    ASSERT(Hook->Thread == W32kGetCurrentThread());

    if (Hook->Unhooked)
        return;
    W32kReferenceUserObject(Hook);
    Hook->Calls++;
    W32kPushReleaseLock(Hook, W32kReleaseWinEventCall, &CallLock);
    W32kCallWinEventProc(Hook, Data);
    W32kPopAndFreePoolLock(&CallLock);
}

VOID
W32kNotifyWinEvent(
    _In_ DWORD Event,
    _In_opt_ PW32K_WINDOW Window,
    _In_ LONG ObjectId,
    _In_ LONG ChildId)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_THREAD Source;
    W32K_WIN_EVENT_RECORD Record;
    PW32K_WIN_EVENT_HOOK Hook;
    W32K_POOL_LOCK CallLock;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;
    BOOLEAN Ready = FALSE;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL || W32Thread->Desktop == NULL || IsListEmpty(&W32kWinEventHooks))
        return;

    Record.Event = Event;
    Record.Window = (Window != NULL) ? W32kWindowHandle(Window) : NULL;
    Record.ObjectId = ObjectId;
    Record.ChildId = ChildId;
    /* A new order comes from the thread that made it, everything else from the thread of the window */
    Source = (Event != EVENT_OBJECT_REORDER && Window != NULL && Window->Thread != NULL) ? Window->Thread : W32Thread;
    Record.ThreadId = W32kThreadId(Source);
    Record.Time = W32kGetTickCount();

    for (Link = W32kWinEventHooks.Flink; Link != &W32kWinEventHooks; Link = Next)
    {
        Hook = CONTAINING_RECORD(Link, W32K_WIN_EVENT_HOOK, Link);
        Next = Link->Flink;
        /* The callbacks may have ended the thread of the window */
        if (Source != W32Thread && (W32kValidateWindow(Record.Window) != Window || Window->Thread != Source))
            return;
        if (!W32kWinEventApplies(Hook, W32Thread, Source, Event))
            continue;
        if (!(Hook->Flags & WINEVENT_INCONTEXT))
        {
            W32kPostWinEvent(Hook, &Record);
            continue;
        }
        if (!Ready)
        {
            if (!NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
                return;
            Ready = TRUE;
        }
        W32kReferenceUserObject(Hook);
        Hook->Calls++;
        W32kPushReleaseLock(Hook, W32kReleaseWinEventCall, &CallLock);
        Record.Time = W32kGetTickCount();
        W32kCallWinEventProc(Hook, &Record);
        Next = Hook->Link.Flink;
        W32kPopAndFreePoolLock(&CallLock);
    }
}

static
NTSTATUS
W32kCaptureWinEventModule(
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
    if ((Captured.Length & 1) != 0 || Captured.Length >= MAX_PATH * sizeof(WCHAR))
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

HWINEVENTHOOK
NTAPI
NtUserSetWinEventHook(
    _In_ DWORD EventMin,
    _In_ DWORD EventMax,
    _In_opt_ HMODULE Instance,
    _In_opt_ PUNICODE_STRING UserModule,
    _In_ WINEVENTPROC Proc,
    _In_ DWORD ProcessId,
    _In_ DWORD ThreadId,
    _In_ DWORD Flags)
{
    PW32K_WIN_EVENT_HOOK Hook;
    PW32K_THREAD W32Thread;
    PW32K_THREAD Target = NULL;
    UNICODE_STRING Module;
    PETHREAD Thread;
    HANDLE Handle;
    NTSTATUS Status;
    DWORD Error = ERROR_SUCCESS;

    PAGED_CODE();

    if ((Flags & WINEVENT_INCONTEXT) && Instance == NULL)
    {
        W32kSetLastError(ERROR_HOOK_NEEDS_HMOD);
        return NULL;
    }
    if (EventMin > EventMax)
    {
        W32kSetLastError(ERROR_INVALID_HOOK_FILTER);
        return NULL;
    }
    if (Proc == NULL)
    {
        W32kSetLastError(ERROR_INVALID_FILTER_PROC);
        return NULL;
    }
    /* TODO: the flag bits beyond WINEVENT_INCONTEXT, WINEVENT_SKIPOWNTHREAD and WINEVENT_SKIPOWNPROCESS */
    Flags &= W32K_WINEVENT_VALID_FLAGS;

    Status = W32kCaptureWinEventModule((Flags & WINEVENT_INCONTEXT) ? UserModule : NULL, &Module);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        Error = RtlNtStatusToDosError(Status);
    }
    else if (ThreadId != 0)
    {
        if (!NT_SUCCESS(W32kLookupSessionThread(ThreadId, &Thread)))
        {
            Error = ERROR_INVALID_THREAD_ID;
        }
        else
        {
            if (!PsIsThreadTerminating(Thread))
                Target = PsGetThreadWin32Thread(Thread);
            ObDereferenceObject(Thread);
            if (Target == NULL)
                Error = ERROR_INVALID_THREAD_ID;
        }
    }
    if (Error != ERROR_SUCCESS)
    {
        W32kLeaveUser();
        if (Module.Buffer != NULL)
            ExFreePoolWithTag(Module.Buffer, W32K_TAG_HOOK);
        W32kSetLastError(Error);
        return NULL;
    }

    Hook = W32kCreateUserObject(W32kUserWinEventHook, sizeof(*Hook), W32Thread, &Handle);
    if (Hook == NULL)
    {
        W32kLeaveUser();
        if (Module.Buffer != NULL)
            ExFreePoolWithTag(Module.Buffer, W32K_TAG_HOOK);
        return NULL;
    }
    Hook->EventMin = EventMin;
    Hook->EventMax = EventMax;
    Hook->Flags = Flags;
    Hook->ProcessId = ProcessId;
    Hook->HasTarget = (Target != NULL);
    Hook->Target = Target;
    Hook->Proc = (ULONG_PTR)Proc;
    Hook->ModuleBase = (ULONG_PTR)Instance;
    Hook->Module = Module;
    Hook->Thread = W32Thread;
    Hook->Desktop = W32Thread->Desktop;
    InsertHeadList(&W32kWinEventHooks, &Hook->Link);
    W32kLeaveUser();
    return (HWINEVENTHOOK)Handle;
}

BOOL
NTAPI
NtUserUnhookWinEvent(
    _In_ HWINEVENTHOOK Handle)
{
    PW32K_WIN_EVENT_HOOK Hook;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Hook = W32kValidateUserHandle(Handle, W32kUserWinEventHook);
    if (Hook == NULL || Hook->Unhooked)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    ASSERT(!Hook->Destroyed);
    if (Hook->Thread != W32kGetCurrentThread())
    {
        W32kLeaveUser();
        /* FIXME: the error of an unhook from another thread than the one that set the hook is not settled */
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kUnhookWinEventHook(Hook);
    W32kLeaveUser();
    return TRUE;
}

VOID
NTAPI
NtUserNotifyWinEvent(
    _In_ DWORD Event,
    _In_ HWND Handle,
    _In_ LONG ObjectId,
    _In_ LONG ChildId)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return;
    }
    W32kThreadLock(Window, &Lock);
    W32kNotifyWinEvent(Event, Window, ObjectId, ChildId);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
}
