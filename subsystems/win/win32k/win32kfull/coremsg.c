/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Completion port and dispatch notifications of a message thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "userp.h"
#include <ndk/iofuncs.h>

NTKERNELAPI
NTSTATUS
NTAPI
IoSetIoCompletion(
    _In_ PVOID IoCompletion,
    _In_ PVOID KeyContext,
    _In_ PVOID ApcContext,
    _In_ NTSTATUS IoStatus,
    _In_ ULONG_PTR IoStatusInformation,
    _In_ BOOLEAN Quota);

#define W32K_WM_DISPATCHNOTIFICATION 0x0060
#define W32K_DISPATCH_NOTIFICATION 0
#define W32K_DISPATCH_COMPLETIONS 1
#define W32K_DISPATCH_NO_RECORD 3
#define W32K_DISPATCH_BAD_KEY 4
#define W32K_DISPATCH_CONTEXT 8
#define W32K_DISPATCH_RETRIEVED ((WPARAM)0x80000000)
#define W32K_DISPATCH_DRAIN_MARK ((PVOID)(LONG_PTR)(LONG)0x80000001)
#define W32K_DISPATCH_SCHEDULED 2

#define W32K_DISPATCHER_RECORD_SLOT (RTL_NUMBER_OF(((PTEB)NULL)->Win32ClientInfo) - 1)

C_ASSERT(W32K_CLIENT_INFO_OFFSET + sizeof(W32K_CLIENT_INFO) <= W32K_DISPATCHER_RECORD_SLOT * sizeof(ULONG_PTR));
C_ASSERT(sizeof(PVOID) != 8 || (offsetof(TEB, Win32ClientInfo) + 61 * sizeof(ULONG_PTR)) == 0x9E8);
C_ASSERT(W32K_DISPATCHER_RECORD_SLOT == 61);

typedef struct _W32K_DISPATCHER_RECORD
{
    PVOID Callback;
    SINGLE_LIST_ENTRY Completions;
} W32K_DISPATCHER_RECORD, *PW32K_DISPATCHER_RECORD;

typedef struct _W32K_COMPLETION_WINDOW
{
    LIST_ENTRY Link;
    HWND Window;
} W32K_COMPLETION_WINDOW, *PW32K_COMPLETION_WINDOW;

static
VOID
W32kCallDispatchNotification(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_THREAD_LOCK WindowLock;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Thread == W32kGetCurrentThread());

    W32kThreadLock(Window, &WindowLock);
    W32kCallWindowProc(Window, W32K_WM_DISPATCHNOTIFICATION, WParam, LParam, FALSE, FALSE, W32K_WMCHAR_MAP_NOMAPPING);
    W32kThreadUnlock(&WindowLock);
}

static
PW32K_COMPLETION_WINDOW
W32kFindCompletionWindow(
    _In_ PW32K_QUEUE Queue,
    _In_ HWND Window)
{
    PW32K_COMPLETION_WINDOW Item;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = Queue->CompletionWindows.Flink; Entry != &Queue->CompletionWindows; Entry = Entry->Flink)
    {
        Item = CONTAINING_RECORD(Entry, W32K_COMPLETION_WINDOW, Link);
        if (Item->Window == Window)
            return Item;
    }
    return NULL;
}

static
VOID
W32kFreeCompletionList(
    _Inout_ PLIST_ENTRY Head)
{
    while (!IsListEmpty(Head))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(Head), W32K_COMPLETION_WINDOW, Link), W32K_TAG_FULL);
}

VOID
W32kInitializeCompletions(
    _Out_ PW32K_QUEUE Queue)
{
    InitializeListHead(&Queue->CompletionWindows);
    InitializeListHead(&Queue->DispatchNotifications);
    Queue->CompletionPort = NULL;
    Queue->CompletionPortClient = NULL;
    Queue->CompletionObject = NULL;
}

/* A handle a program waits on belongs to its process; the program cannot close it */
NTSTATUS
W32kProtectClientHandle(
    _In_ HANDLE Handle)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Attributes;

    PAGED_CODE();

    Attributes.Inherit = FALSE;
    Attributes.ProtectFromClose = TRUE;
    return ObSetHandleAttributes(Handle, &Attributes, UserMode);
}

/* The program may have taken the protection away and reused the value for another object */
VOID
W32kCloseClientHandle(
    _In_ HANDLE Handle,
    _In_ PVOID Expected)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Attributes;
    PVOID Object;

    PAGED_CODE();
    ASSERT(Expected != NULL);

    if (!NT_SUCCESS(ObReferenceObjectByHandle(Handle, 0, NULL, UserMode, &Object, NULL)))
        return;
    if (Object == Expected)
    {
        Attributes.Inherit = FALSE;
        Attributes.ProtectFromClose = FALSE;
        ObSetHandleAttributes(Handle, &Attributes, UserMode);
        ObCloseHandle(Handle, UserMode);
    }
    ObDereferenceObject(Object);
}

VOID
W32kCloseCompletions(
    _Inout_ PW32K_QUEUE Queue)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kFreeCompletionList(&Queue->CompletionWindows);
    W32kFreeCompletionList(&Queue->DispatchNotifications);
    if (Queue->CompletionObject == NULL)
    {
        ASSERT(Queue->CompletionPort == NULL);
        ASSERT(Queue->CompletionPortClient == NULL);
        return;
    }
    ASSERT(Queue->Thread->Thread == PsGetCurrentThread());

    W32kCloseClientHandle(Queue->CompletionPortClient, Queue->CompletionObject);
    ObCloseHandle(Queue->CompletionPort, KernelMode);
    ObDereferenceObject(Queue->CompletionObject);
    Queue->CompletionPortClient = NULL;
    Queue->CompletionPort = NULL;
    Queue->CompletionObject = NULL;
}

VOID
W32kCompletionWindowDestroyed(
    _In_ PW32K_WINDOW Window)
{
    PW32K_COMPLETION_WINDOW Item;
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Thread == NULL)
        return;
    Queue = W32kThreadQueue(Window->Thread);
    if (Queue == NULL)
        return;
    Item = W32kFindCompletionWindow(Queue, W32kWindowHandle(Window));
    if (Item == NULL)
        return;
    RemoveEntryList(&Item->Link);
    ExFreePoolWithTag(Item, W32K_TAG_FULL);
}

BOOLEAN
W32kCompletionsActive(
    _In_ PW32K_QUEUE Queue)
{
    ASSERT(W32kIsUserLocked());

    return Queue->CompletionObject != NULL && !IsListEmpty(&Queue->CompletionWindows);
}

PVOID
W32kCompletionWaitObject(
    _In_ PW32K_QUEUE Queue)
{
    return W32kCompletionsActive(Queue) ? Queue->CompletionObject : NULL;
}

HANDLE
W32kCompletionWaitHandle(
    _In_ PW32K_QUEUE Queue)
{
    return W32kCompletionsActive(Queue) ? Queue->CompletionPortClient : NULL;
}

/* The record a message thread keeps in the last slot of TEB.Win32ClientInfo */
static
PW32K_DISPATCHER_RECORD
W32kDispatcherRecord(VOID)
{
    PW32K_DISPATCHER_RECORD Record = NULL;
    PTEB Teb = PsGetCurrentThreadTeb();

    if (Teb == NULL || PsIsSystemThread(PsGetCurrentThread()))
        return NULL;
    /* TODO: the record of a 32-bit thread under WoW64; such a thread drains as one without a record */
    if (PsGetCurrentProcessWow64Process() != NULL)
        return NULL;

    _SEH2_TRY
    {
        ProbeForRead(&Teb->Win32ClientInfo[W32K_DISPATCHER_RECORD_SLOT], sizeof(ULONG_PTR), sizeof(ULONG_PTR));
        Record = (PW32K_DISPATCHER_RECORD)Teb->Win32ClientInfo[W32K_DISPATCHER_RECORD_SLOT];
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Record = NULL;
    }
    _SEH2_END;
    return Record;
}

BOOLEAN
W32kHasDispatcherRecord(VOID)
{
    return W32kDispatcherRecord() != NULL;
}

/* The completion key is a list entry of the process; the thread takes the entries off the record's list itself */
static
WPARAM
W32kPushCompletion(
    _In_ PVOID Key,
    _Out_ PBOOLEAN WasEmpty)
{
    PW32K_DISPATCHER_RECORD Record = W32kDispatcherRecord();
    PSINGLE_LIST_ENTRY Entry = Key;
    PSINGLE_LIST_ENTRY First = NULL;
    WPARAM Result = W32K_DISPATCH_NO_RECORD;

    *WasEmpty = FALSE;
    if (Record == NULL)
        return Result;

    _SEH2_TRY
    {
        ProbeForWrite(Record, sizeof(*Record), 1);
        First = Record->Completions.Next;
        Result = W32K_DISPATCH_BAD_KEY;
        ProbeForWrite(Entry, sizeof(*Entry), 1);
        Entry->Next = First;
        Record->Completions.Next = Entry;
        Result = W32K_DISPATCH_COMPLETIONS;
        *WasEmpty = (First == NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    return Result;
}

static
BOOLEAN
W32kDrainPort(
    _Inout_ PW32K_QUEUE Queue,
    _In_ BOOLEAN Announce)
{
    LARGE_INTEGER NoWait;
    IO_STATUS_BLOCK IoStatus;
    PW32K_WINDOW Window;
    BOOLEAN Dispatched = FALSE;
    BOOLEAN WasEmpty;
    PVOID Key;
    PVOID Context;
    WPARAM Result;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    NoWait.QuadPart = 0;
    while (W32kCompletionsActive(Queue))
    {
        Window = W32kValidateWindow(CONTAINING_RECORD(Queue->CompletionWindows.Flink, W32K_COMPLETION_WINDOW, Link)->Window);
        if (Window == NULL)
            break;
        ASSERT(Window->Thread == Queue->Thread);
        if (ZwRemoveIoCompletion(Queue->CompletionPort, &Key, &Context, &IoStatus, &NoWait) != STATUS_SUCCESS)
            break;
        if (Context == W32K_DISPATCH_DRAIN_MARK)
            continue;

        Dispatched = TRUE;
        if (Context == NULL)
        {
            Result = W32kPushCompletion(Key, &WasEmpty);
            if (Result != W32K_DISPATCH_COMPLETIONS)
                W32kCallDispatchNotification(Window, Result, 0);
            else if (WasEmpty && Announce)
                W32kPostMessage(Queue, W32kWindowHandle(Window), W32K_WM_DISPATCHNOTIFICATION, W32K_DISPATCH_COMPLETIONS, 0);
            continue;
        }

        W32kCallDispatchNotification(Window, W32K_DISPATCH_CONTEXT, (LPARAM)Context);
        if (Queue->CompletionObject != NULL)
            IoSetIoCompletion(Queue->CompletionObject, NULL, W32K_DISPATCH_DRAIN_MARK, STATUS_SUCCESS, 0, FALSE);
        break;
    }
    return Dispatched;
}

BOOLEAN
W32kDrainCompletions(
    _Inout_ PW32K_QUEUE Queue)
{
    return W32kCompletionsActive(Queue) && W32kDrainPort(Queue, TRUE);
}

BOOLEAN
W32kNotificationsPending(
    _In_ PW32K_QUEUE Queue)
{
    ASSERT(W32kIsUserLocked());

    return !IsListEmpty(&Queue->DispatchNotifications);
}

VOID
W32kDispatchNotifications(
    _Inout_ PW32K_QUEUE Queue)
{
    PW32K_COMPLETION_WINDOW Item;
    PW32K_WINDOW Window;
    HWND Handle;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    while (!IsListEmpty(&Queue->DispatchNotifications))
    {
        Item = CONTAINING_RECORD(RemoveHeadList(&Queue->DispatchNotifications), W32K_COMPLETION_WINDOW, Link);
        Handle = Item->Window;
        ExFreePoolWithTag(Item, W32K_TAG_FULL);
        Window = W32kValidateWindow(Handle);
        if (Window != NULL && Window->Thread == Queue->Thread)
            W32kCallDispatchNotification(Window, W32K_DISPATCH_NOTIFICATION, 0);
    }
}

/* A posted WM_DISPATCHNOTIFICATION reaches the window procedure as it is retrieved, then comes back marked */
VOID
W32kDispatchNotificationRetrieved(
    _In_ PW32K_QUEUE Queue,
    _Inout_ PMSG Message)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    if (Message->message != W32K_WM_DISPATCHNOTIFICATION || Message->hwnd == NULL)
        return;
    Window = W32kValidateWindow(Message->hwnd);
    if (Window == NULL || Window->Thread != Queue->Thread)
        return;

    W32kCallDispatchNotification(Window, Message->wParam, Message->lParam);
    Message->wParam |= W32K_DISPATCH_RETRIEVED;
}

static
NTSTATUS
W32kCreateCompletionPort(
    _Inout_ PW32K_QUEUE Queue)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Port;
    HANDLE Client;
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->CompletionObject == NULL);

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, &ObjectAttributes, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(Port, IO_COMPLETION_ALL_ACCESS, NULL, KernelMode, &Object, NULL);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Port, KernelMode);
        return Status;
    }

    Status = ObOpenObjectByPointer(Object, 0, NULL, IO_COMPLETION_ALL_ACCESS, NULL, KernelMode, &Client);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Object);
        ObCloseHandle(Port, KernelMode);
        return Status;
    }

    Status = W32kProtectClientHandle(Client);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Client, UserMode);
        ObDereferenceObject(Object);
        ObCloseHandle(Port, KernelMode);
        return Status;
    }

    Queue->CompletionPort = Port;
    Queue->CompletionPortClient = Client;
    Queue->CompletionObject = Object;
    return STATUS_SUCCESS;
}

HANDLE
NTAPI
NtUserInitThreadCoreMessagingIocp2(
    _In_ HWND Handle,
    _Out_ DWORD *UserFlags)
{
    PW32K_COMPLETION_WINDOW Item;
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;
    PW32K_QUEUE Queue;
    HANDLE Result;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (Window->Thread != W32Thread)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    Queue = W32kThreadQueue(W32Thread);
    ASSERT(Queue != NULL);
    if (W32kFindCompletionWindow(Queue, Handle) != NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    _SEH2_TRY
    {
        ProbeForWrite(UserFlags, sizeof(*UserFlags), sizeof(*UserFlags));
        *UserFlags = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Item = ExAllocatePoolZero(PagedPool, sizeof(*Item), W32K_TAG_FULL);
    if (Item == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    if (Queue->CompletionObject == NULL)
    {
        Status = W32kCreateCompletionPort(Queue);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Item, W32K_TAG_FULL);
            W32kLeaveUser();
            W32kSetLastNtError(Status);
            return NULL;
        }
    }

    Item->Window = Handle;
    InsertTailList(&Queue->CompletionWindows, &Item->Link);
    Result = Queue->CompletionPortClient;
    ASSERT(W32kCompletionsActive(Queue));
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserDrainThreadCoreMessagingCompletions2(
    _In_ HWND Handle)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserExclusive();
    if (W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Queue = W32kThreadQueue(W32Thread);
    if (Queue == NULL || Queue->CompletionObject == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (W32kFindCompletionWindow(Queue, Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kDrainPort(Queue, FALSE);
    W32kLeaveUser();
    return TRUE;
}

ULONG_PTR
NTAPI
NtUserScheduleDispatchNotification(
    _In_ HWND Handle)
{
    PW32K_COMPLETION_WINDOW Item;
    PW32K_WINDOW Window;
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    Queue = W32kThreadQueue(Window->Thread);
    ASSERT(Queue != NULL);

    Item = ExAllocatePoolZero(PagedPool, sizeof(*Item), W32K_TAG_FULL);
    if (Item == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    Item->Window = Handle;
    InsertTailList(&Queue->DispatchNotifications, &Item->Link);
    W32kWakeQueue(Queue, QS_SENDMESSAGE);
    W32kLeaveUser();
    return W32K_DISPATCH_SCHEDULED;
}

/* FIXME: the argument shapes, results and last errors of the services below stand in until measured */
HANDLE
NTAPI
NtUserGetQueueIocp(VOID)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    HANDLE Result = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
    {
        Queue = W32kThreadQueue(W32Thread);
        if (Queue->CompletionObject == NULL)
            Status = W32kCreateCompletionPort(Queue);
        if (NT_SUCCESS(Status))
            Result = Queue->CompletionPortClient;
    }
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        W32kSetLastNtError(Status);
    return Result;
}

HANDLE
NTAPI
NtUserInitThreadCoreMessagingIocp(
    _In_ HWND Handle,
    _Out_ DWORD *UserFlags)
{
    return NtUserInitThreadCoreMessagingIocp2(Handle, UserFlags);
}

BOOL
NTAPI
NtUserDrainThreadCoreMessagingCompletions(VOID)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Queue = W32kThreadQueue(W32Thread);
    if (Queue == NULL || Queue->CompletionObject == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kDrainPort(Queue, FALSE);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserRemoveQueueCompletion(
    _In_ HWND Handle)
{
    PW32K_COMPLETION_WINDOW Item;
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Queue = W32kThreadQueue(W32Thread);
    Item = (Queue != NULL) ? W32kFindCompletionWindow(Queue, Handle) : NULL;
    if (Item == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    RemoveEntryList(&Item->Link);
    ExFreePoolWithTag(Item, W32K_TAG_FULL);
    W32kLeaveUser();
    return TRUE;
}
