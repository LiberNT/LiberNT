/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Completion ports and dispatch notifications of a window's thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>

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

#define TAG_COREMSG 'mcsU'

#define COREMSG_NOTIFICATION   0
#define COREMSG_COMPLETIONS    1
#define COREMSG_NO_RECORD      3
#define COREMSG_BAD_KEY        4
#define COREMSG_CONTEXT        8
#define COREMSG_RETRIEVED      ((WPARAM)0x80000000)
#define COREMSG_DRAIN_MARK     ((PVOID)(LONG_PTR)(LONG)0x80000001)

#define DISPATCH_SCHEDULED     2

typedef struct _COREMSG_WINDOW
{
    LIST_ENTRY Entry;
    HWND hWnd;
} COREMSG_WINDOW, *PCOREMSG_WINDOW;

static VOID
co_CoreMsgCallWindow(PWND Window, WPARAM wParam, LPARAM lParam)
{
    USER_REFERENCE_ENTRY Ref;

    ASSERT(Window->head.pti == PsGetCurrentThreadWin32Thread());

    UserRefObjectCo(Window, &Ref);
    co_IntCallWindowProc(Window->lpfnWndProc,
                         !Window->Unicode,
                         UserHMGetHandle(Window),
                         WM_DISPATCHNOTIFICATION,
                         wParam,
                         lParam,
                         -1);
    UserDerefObjectCo(Window);
}

static PCOREMSG_WINDOW
CoreMsgFindWindow(PTHREADINFO pti, HWND hWnd)
{
    PLIST_ENTRY Entry;

    for (Entry = pti->CompletionWindows.Flink; Entry != &pti->CompletionWindows; Entry = Entry->Flink)
    {
        PCOREMSG_WINDOW Item = CONTAINING_RECORD(Entry, COREMSG_WINDOW, Entry);

        if (Item->hWnd == hWnd)
            return Item;
    }
    return NULL;
}

VOID
CoreMsgInitThread(PTHREADINFO pti)
{
    InitializeListHead(&pti->CompletionWindows);
    InitializeListHead(&pti->DispatchNotifications);
}

static VOID
CoreMsgFreeList(PLIST_ENTRY Head)
{
    while (!IsListEmpty(Head))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(Head), COREMSG_WINDOW, Entry), TAG_COREMSG);
}

VOID
CoreMsgCleanupThread(PTHREADINFO pti)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Attributes = { FALSE, FALSE };

    if (!pti->CompletionWindows.Flink)
        return;

    CoreMsgFreeList(&pti->CompletionWindows);
    CoreMsgFreeList(&pti->DispatchNotifications);

    if (!pti->pCompletionPort)
        return;

    ObSetHandleAttributes(pti->hCompletionPortClient, &Attributes, UserMode);
    ObCloseHandle(pti->hCompletionPortClient, UserMode);
    ObCloseHandle(pti->hCompletionPort, KernelMode);
    ObDereferenceObject(pti->pCompletionPort);
    pti->hCompletionPortClient = pti->hCompletionPort = NULL;
    pti->pCompletionPort = NULL;
}

VOID
CoreMsgWindowDestroyed(PWND Window)
{
    PTHREADINFO pti = Window->head.pti;
    HWND hWnd = UserHMGetHandle(Window);
    PCOREMSG_WINDOW Item;

    Item = CoreMsgFindWindow(pti, hWnd);
    if (Item)
    {
        if (RemoveEntryList(&Item->Entry))
            pti->pClientInfo->CI_flags &= ~CI_ROS_COMPLETIONS;
        ExFreePoolWithTag(Item, TAG_COREMSG);
    }
}

/* TODO: where a 32-bit thread keeps its record is not known */
static PDISPATCHERRECORD
CoreMsgGetRecord(VOID)
{
    PDISPATCHERRECORD Record = NULL;
#ifdef _WIN64
    PTEB Teb = NtCurrentTeb();

    if (!Teb || PsGetCurrentProcessWow64Process())
        return NULL;

    _SEH2_TRY
    {
        Record = GetTebDispatcherRecord(Teb);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Record = NULL;
    }
    _SEH2_END;
#endif
    return Record;
}

BOOL
CoreMsgHasRecord(VOID)
{
    return CoreMsgGetRecord() != NULL;
}

/* The completion key is the address of a list entry in the process, the caller takes the entries off the list */
static UINT
CoreMsgPushCompletion(PVOID Key, PBOOLEAN WasEmpty)
{
    PDISPATCHERRECORD Record = CoreMsgGetRecord();
    PSINGLE_LIST_ENTRY Entry = Key, First = NULL;
    UINT Result = COREMSG_NO_RECORD;

    *WasEmpty = FALSE;
    if (!Record)
        return Result;

    _SEH2_TRY
    {
        ProbeForWrite(Record, sizeof(*Record), 1);
        First = Record->Completions.Next;
        Result = COREMSG_BAD_KEY;
        ProbeForWrite(Entry, sizeof(*Entry), 1);
        Entry->Next = First;
        Record->Completions.Next = Entry;
        Result = COREMSG_COMPLETIONS;
        *WasEmpty = (First == NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
    return Result;
}

static VOID
CoreMsgPostCompletions(PTHREADINFO pti, PWND Window)
{
    MSG Msg = { 0 };

    Msg.hwnd = UserHMGetHandle(Window);
    Msg.message = WM_DISPATCHNOTIFICATION;
    Msg.wParam = COREMSG_COMPLETIONS;
    Msg.time = EngGetTickCount32();
    Msg.pt = gpsi->ptCursor;
    MsqPostMessage(pti, &Msg, FALSE, QS_POSTMESSAGE, 0, 0);
}

static BOOL
co_CoreMsgDrainPort(PTHREADINFO pti, BOOL Announce)
{
    LARGE_INTEGER NoWait = { { 0 } };
    IO_STATUS_BLOCK IoStatus;
    PVOID Key, Context;
    PWND Window;
    BOOL Dispatched = FALSE;
    BOOLEAN WasEmpty;
    UINT Result;

    ASSERT(pti == PsGetCurrentThreadWin32Thread());

    while (pti->pCompletionPort && !IsListEmpty(&pti->CompletionWindows))
    {
        if (ZwRemoveIoCompletion(pti->hCompletionPort, &Key, &Context, &IoStatus, &NoWait) != STATUS_SUCCESS)
            break;

        if (Context == COREMSG_DRAIN_MARK)
            continue;

        Window = ValidateHwndNoErr(CONTAINING_RECORD(pti->CompletionWindows.Flink, COREMSG_WINDOW, Entry)->hWnd);
        if (!Window)
            break;

        Dispatched = TRUE;
        if (!Context)
        {
            Result = CoreMsgPushCompletion(Key, &WasEmpty);
            if (Result != COREMSG_COMPLETIONS)
                co_CoreMsgCallWindow(Window, Result, 0);
            else if (WasEmpty && Announce)
                CoreMsgPostCompletions(pti, Window);
            continue;
        }

        co_CoreMsgCallWindow(Window, COREMSG_CONTEXT, (LPARAM)Context);
        if (pti->pCompletionPort)
            IoSetIoCompletion(pti->pCompletionPort, NULL, COREMSG_DRAIN_MARK, STATUS_SUCCESS, 0, FALSE);
        break;
    }
    return Dispatched;
}

BOOL
CoreMsgDrainsCompletions(PTHREADINFO pti)
{
    return pti->pCompletionPort && !IsListEmpty(&pti->CompletionWindows);
}

BOOL
co_CoreMsgDrainCompletions(PTHREADINFO pti)
{
    return CoreMsgDrainsCompletions(pti) && co_CoreMsgDrainPort(pti, TRUE);
}

VOID
co_CoreMsgDispatchNotifications(PTHREADINFO pti)
{
    while (!IsListEmpty(&pti->DispatchNotifications))
    {
        PCOREMSG_WINDOW Item = CONTAINING_RECORD(RemoveHeadList(&pti->DispatchNotifications), COREMSG_WINDOW, Entry);
        PWND Window = ValidateHwndNoErr(Item->hWnd);

        ExFreePoolWithTag(Item, TAG_COREMSG);
        ClearMsgBitsMask(pti, QS_SENDMESSAGE);
        if (Window)
            co_CoreMsgCallWindow(Window, COREMSG_NOTIFICATION, 0);
    }
}

VOID
co_CoreMsgPostedRetrieved(PTHREADINFO pti, PMSG Msg)
{
    PWND Window = Msg->hwnd ? ValidateHwndNoErr(Msg->hwnd) : NULL;

    if (Msg->message != WM_DISPATCHNOTIFICATION || !Window || Window->head.pti != pti)
        return;

    co_CoreMsgCallWindow(Window, Msg->wParam, Msg->lParam);
    Msg->wParam |= COREMSG_RETRIEVED;
}

static NTSTATUS
CoreMsgCreatePort(PTHREADINFO pti)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Attributes = { FALSE, TRUE };
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Port, ClientPort;
    PVOID Object;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, &ObjectAttributes, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(Port, 0, NULL, KernelMode, &Object, NULL);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Port, KernelMode);
        return Status;
    }

    Status = ObOpenObjectByPointer(Object, 0, NULL, IO_COMPLETION_ALL_ACCESS, NULL, KernelMode, &ClientPort);
    if (NT_SUCCESS(Status))
    {
        Status = ObSetHandleAttributes(ClientPort, &Attributes, UserMode);
        if (!NT_SUCCESS(Status))
            ObCloseHandle(ClientPort, UserMode);
    }
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Object);
        ObCloseHandle(Port, KernelMode);
        return Status;
    }

    pti->hCompletionPort = Port;
    pti->hCompletionPortClient = ClientPort;
    pti->pCompletionPort = Object;
    return STATUS_SUCCESS;
}

HANDLE
APIENTRY
NtUserInitThreadCoreMessagingIocp2(
    _In_ HWND hWnd,
    _Out_ DWORD *Reserved)
{
    PTHREADINFO pti;
    PCOREMSG_WINDOW Item;
    PWND Window;
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Result = NULL;

    UserEnterExclusive();

    pti = PsGetCurrentThreadWin32Thread();
    Window = UserGetWindowObject(hWnd);
    if (!Window)
        goto Exit;

    if (Window->head.pti != pti)
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto Exit;
    }

    if (CoreMsgFindWindow(pti, hWnd))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit;
    }

    _SEH2_TRY
    {
        ProbeForWrite(Reserved, sizeof(*Reserved), sizeof(*Reserved));
        *Reserved = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit;
    }

    Item = ExAllocatePoolWithTag(PagedPool, sizeof(*Item), TAG_COREMSG);
    if (!Item)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto Exit;
    }

    if (!pti->pCompletionPort)
    {
        Status = CoreMsgCreatePort(pti);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Item, TAG_COREMSG);
            SetLastNtError(Status);
            goto Exit;
        }
    }

    Item->hWnd = hWnd;
    InsertTailList(&pti->CompletionWindows, &Item->Entry);
    pti->pClientInfo->CI_flags |= CI_ROS_COMPLETIONS;
    Result = pti->hCompletionPortClient;

Exit:
    UserLeave();
    return Result;
}

/* TODO: the meaning of Context and Count is unknown, no value of them changed anything on Windows 11 */
BOOL
APIENTRY
NtUserDrainThreadCoreMessagingCompletions2(
    _In_ HWND hWnd,
    _In_opt_ PVOID Context,
    _In_ DWORD Count)
{
    PTHREADINFO pti;
    BOOL Result = FALSE;

    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Count);

    UserEnterExclusive();

    pti = PsGetCurrentThreadWin32Thread();
    if (!UserGetWindowObject(hWnd))
        goto Exit;

    if (!pti->pCompletionPort)
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto Exit;
    }

    if (!CoreMsgFindWindow(pti, hWnd))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit;
    }

    co_CoreMsgDrainPort(pti, FALSE);
    Result = TRUE;

Exit:
    UserLeave();
    return Result;
}

/* TODO: the flags and the last two arguments are accepted without effect, as far as Windows 11 shows one */
DWORD
APIENTRY
NtUserScheduleDispatchNotification(
    _In_ HWND hWnd,
    _In_ LPARAM lParam,
    _In_ DWORD Flags,
    _In_ DWORD Reserved,
    _In_ DWORD Type)
{
    PCOREMSG_WINDOW Item;
    PTHREADINFO pti;
    PWND Window;
    DWORD Result = 0;

    UNREFERENCED_PARAMETER(lParam);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(Type);

    UserEnterExclusive();

    Window = UserGetWindowObject(hWnd);
    if (!Window)
        goto Exit;

    pti = Window->head.pti;
    if (pti->ppi != PsGetCurrentProcessWin32Process())
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto Exit;
    }

    Item = ExAllocatePoolWithTag(PagedPool, sizeof(*Item), TAG_COREMSG);
    if (!Item)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto Exit;
    }

    Item->hWnd = hWnd;
    InsertTailList(&pti->DispatchNotifications, &Item->Entry);
    MsqWakeQueue(pti, QS_SENDMESSAGE, TRUE);
    Result = DISPATCH_SCHEDULED;

Exit:
    UserLeave();
    return Result;
}

/* EOF */
