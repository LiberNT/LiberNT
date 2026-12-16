/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input of a window that another thread sees first
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>

#define TAG_DELEGATE 'ldsU'

#define DELEGATE_INPUT_FLAGS (QS_MOUSE | QS_POINTER)
#define DELEGATE_HELD_LIMIT  10000

/* What the target thread says about a message */
#define DELEGATE_PASS 1
#define DELEGATE_DROP 2
#define DELEGATE_KEEP 3

/* The bits of a mouse message that are the state of the keys */
#define DELEGATE_KEY_STATE_MASK 0xFFFF

/*
 * A message waits in the queue of the target thread until that thread retrieves it. With a callback it is then Active
 * while the callback runs, and Held after that when the callback has not decided. Without one it stays in the queue,
 * as Returned, until the thread decides.
 */
typedef struct _DELEGATED_INPUT
{
    LIST_ENTRY Entry;
    LIST_ENTRY Active;
    LIST_ENTRY Held;
    PUSER_MESSAGE Returned;
    ULONG HeldCount;
    ULONG Serial;
    HWND hWnd;
    PTHREADINFO ptiTarget;
    PVOID pfnCallback;
    PVOID Context;
    UINT Flags;
} DELEGATED_INPUT, *PDELEGATED_INPUT;

static LIST_ENTRY gDelegatedInput = { &gDelegatedInput, &gDelegatedInput };
static ULONG gDelegatedInputSerial;

static PDELEGATED_INPUT
DelegateFindWindow(HWND hWnd)
{
    PLIST_ENTRY Entry;

    ASSERT(UserIsEntered());
    for (Entry = gDelegatedInput.Flink; Entry != &gDelegatedInput; Entry = Entry->Flink)
    {
        PDELEGATED_INPUT Item = CONTAINING_RECORD(Entry, DELEGATED_INPUT, Entry);

        if (Item->hWnd == hWnd)
            return Item;
    }
    return NULL;
}

static VOID
DelegateDropList(PLIST_ENTRY List)
{
    while (!IsListEmpty(List))
        MsqDestroyMessage(CONTAINING_RECORD(List->Flink, USER_MESSAGE, ListEntry));
}

/* Moves a message from the queue of the target thread to a list of the delegation */
static VOID
DelegateTakeFromQueue(PTHREADINFO pti, PUSER_MESSAGE Message, PLIST_ENTRY List)
{
    BOOLEAN Domain = UserDomainLockExclusive(DLT_POST);

    RemoveEntryList(&Message->ListEntry);
    UserDomainUnlockExclusive(DLT_POST, Domain);
    ClearMsgBitsMask(pti, Message->QS_Flags);
    InsertHeadList(List, &Message->ListEntry);
}

static VOID
DelegateFree(PDELEGATED_INPUT Item)
{
    PTHREADINFO pti = Item->ptiTarget;
    PLIST_ENTRY Entry, Next;

    ASSERT(UserIsEnteredExclusive());
    for (Entry = pti->PostedMessagesListHead.Flink; Entry != &pti->PostedMessagesListHead; Entry = Next)
    {
        PUSER_MESSAGE Message = CONTAINING_RECORD(Entry, USER_MESSAGE, ListEntry);

        Next = Entry->Flink;
        if (Message->dwQEvent == POSTEVENT_DELEGATED && Message->Msg.hwnd == Item->hWnd)
        {
            DelegateTakeFromQueue(pti, Message, &Item->Active);
        }
    }
    DelegateDropList(&Item->Active);
    DelegateDropList(&Item->Held);
    RemoveEntryList(&Item->Entry);
    ExFreePoolWithTag(Item, TAG_DELEGATE);
}

VOID
DelegateWindowDestroyed(PWND Window)
{
    PDELEGATED_INPUT Item = DelegateFindWindow(UserHMGetHandle(Window));

    if (Item)
        DelegateFree(Item);
}

VOID
DelegateThreadExit(PTHREADINFO pti)
{
    PLIST_ENTRY Entry, Next;

    for (Entry = gDelegatedInput.Flink; Entry != &gDelegatedInput; Entry = Next)
    {
        PDELEGATED_INPUT Item = CONTAINING_RECORD(Entry, DELEGATED_INPUT, Entry);

        Next = Entry->Flink;
        if (Item->ptiTarget == pti)
            DelegateFree(Item);
    }
}

static BOOLEAN
DelegateIsMouse(UINT Message)
{
    return Message >= WM_MOUSEFIRST && Message <= WM_MOUSELAST;
}

/* The message as the callback gets it and as the target thread names it */
static VOID
DelegateGetMessage(const USER_MESSAGE *Message, MSG *Msg)
{
    *Msg = Message->Msg;
    if (DelegateIsMouse(Msg->message))
        Msg->wParam = (Msg->wParam & ~(WPARAM)DELEGATE_KEY_STATE_MASK) | UserGetMouseButtonsState();
}

BOOLEAN
DelegatePointer(PWND Window, const MSG *Msg, LONG_PTR ExtraInfo, const INPUT_MESSAGE_SOURCE *Source)
{
    PDELEGATED_INPUT Item = DelegateFindWindow(UserHMGetHandle(Window));
    MSG Delegated = *Msg;

    if (!Item || !(Item->Flags & QS_POINTER))
        return FALSE;

    ASSERT(Msg->hwnd == Item->hWnd);
    MsqPostMessageEx(Item->ptiTarget, &Delegated, FALSE, QS_POINTER, POSTEVENT_DELEGATED, ExtraInfo, Source);
    return TRUE;
}

BOOLEAN
DelegateWantsPointer(PWND Window)
{
    PDELEGATED_INPUT Item = DelegateFindWindow(UserHMGetHandle(Window));

    return Item && (Item->Flags & QS_POINTER);
}

BOOLEAN
DelegateMouse(PWND Window, const MSG *Msg, LONG_PTR ExtraInfo, const INPUT_MESSAGE_SOURCE *Source)
{
    PDELEGATED_INPUT Item = DelegateFindWindow(UserHMGetHandle(Window));
    DWORD Bit = Msg->message == WM_MOUSEMOVE ? QS_MOUSEMOVE : QS_MOUSEBUTTON;
    MSG Delegated = *Msg;
    PUSER_MESSAGE Last;

    if (!Item || !(Item->Flags & Bit) || Msg->message == WM_MOUSEWHEEL || Msg->message == WM_MOUSEHWHEEL)
        return FALSE;
    if (Window->head.pti->MessageQueue->spwndCapture != Window && !RECTL_bPointInRect(&Window->rcClient, Msg->pt.x, Msg->pt.y))
        return FALSE;

    Delegated.hwnd = Item->hWnd;
    Delegated.lParam = MAKELPARAM(Msg->pt.x - Window->rcClient.left, Msg->pt.y - Window->rcClient.top);
    Last = Bit == QS_MOUSEMOVE ? MsqLastPostedMessage(Item->ptiTarget, Item->hWnd, WM_MOUSEMOVE) : NULL;
    if (Last && Last != Item->Returned)
    {
        Last->Msg = Delegated;
        Last->ExtraInfo = ExtraInfo;
        Last->Source = *Source;
        return TRUE;
    }
    MsqPostMessageEx(Item->ptiTarget, &Delegated, FALSE, Bit, POSTEVENT_DELEGATED, ExtraInfo, Source);
    return TRUE;
}

/* What was passed on to a window stays in the order in which it came */
static VOID
DelegateSortPassed(PTHREADINFO pti, HWND hWnd)
{
    PLIST_ENTRY Head = &pti->PostedMessagesListHead, Entry;
    PUSER_MESSAGE New, Message;
    BOOLEAN Domain;

    if (IsListEmpty(Head))
        return;
    New = CONTAINING_RECORD(Head->Blink, USER_MESSAGE, ListEntry);
    if (New->dwQEvent != POSTEVENT_PASSED || New->Msg.hwnd != hWnd)
        return;
    for (Entry = Head->Flink; Entry != &New->ListEntry; Entry = Entry->Flink)
    {
        Message = CONTAINING_RECORD(Entry, USER_MESSAGE, ListEntry);
        if (Message->dwQEvent == POSTEVENT_PASSED && Message->Msg.hwnd == hWnd &&
            (LONG)((ULONG)New->ExtraInfo - (ULONG)Message->ExtraInfo) < 0)
        {
            Domain = UserDomainLockExclusive(DLT_POST);
            RemoveEntryList(&New->ListEntry);
            InsertTailList(Entry, &New->ListEntry);
            UserDomainUnlockExclusive(DLT_POST, Domain);
            return;
        }
    }
}

static VOID
DelegateRemovePassed(PTHREADINFO pti, PUSER_MESSAGE Message)
{
    DWORD Bits = Message->QS_Flags;

    MsqDestroyMessage(Message);
    ClearMsgBitsMask(pti, Bits);
}

VOID
MsqRemovePassedMessage(PTHREADINFO pti, const MSG *Msg, LONG_PTR ExtraInfo)
{
    PLIST_ENTRY Entry;

    for (Entry = pti->PostedMessagesListHead.Flink; Entry != &pti->PostedMessagesListHead; Entry = Entry->Flink)
    {
        PUSER_MESSAGE Message = CONTAINING_RECORD(Entry, USER_MESSAGE, ListEntry);

        if (Message->dwQEvent == POSTEVENT_PASSED && Message->Msg.hwnd == Msg->hwnd && Message->Msg.message == Msg->message &&
            Message->Msg.wParam == Msg->wParam && Message->ExtraInfo == ExtraInfo)
        {
            DelegateRemovePassed(pti, Message);
            return;
        }
    }
}

/* Without its end a contact is nothing to the window, unless it has had the beginning already */
static VOID
DelegateDrop(PUSER_MESSAGE Message)
{
    PWND Window = ValidateHwndNoErr(Message->Msg.hwnd);

    if (Window && Message->Msg.message == WM_POINTERUP)
    {
        PTHREADINFO pti = Window->head.pti;
        PLIST_ENTRY Entry, Next;

        for (Entry = pti->PostedMessagesListHead.Flink; Entry != &pti->PostedMessagesListHead; Entry = Next)
        {
            PUSER_MESSAGE Passed = CONTAINING_RECORD(Entry, USER_MESSAGE, ListEntry);

            Next = Entry->Flink;
            if (Passed->dwQEvent == POSTEVENT_PASSED && Passed->Msg.hwnd == Message->Msg.hwnd &&
                GET_POINTERID_WPARAM(Passed->Msg.wParam) == GET_POINTERID_WPARAM(Message->Msg.wParam) &&
                Passed->Msg.message != WM_POINTERLEAVE)
            {
                DelegateRemovePassed(pti, Passed);
            }
        }
    }
    MsqDestroyMessage(Message);
}

static VOID
DelegateDropHeld(PDELEGATED_INPUT Item)
{
    while (!IsListEmpty(&Item->Held))
        DelegateDrop(CONTAINING_RECORD(Item->Held.Flink, USER_MESSAGE, ListEntry));
    Item->HeldCount = 0;
}

/* Gives a message to the window it was meant for */
static VOID
DelegatePass(PUSER_MESSAGE Message)
{
    PWND Window = ValidateHwndNoErr(Message->Msg.hwnd);
    BOOLEAN Mouse = DelegateIsMouse(Message->Msg.message);
    MSG Msg = Message->Msg;

    if (Window)
    {
        if (Mouse)
            Msg.lParam = MAKELPARAM(Msg.pt.x, Msg.pt.y);
        MsqPostMessageEx(Window->head.pti, &Msg, Mouse, Message->QS_Flags, Mouse ? 0 : POSTEVENT_PASSED, Message->ExtraInfo,
                         &Message->Source);
        if (!Mouse)
            DelegateSortPassed(Window->head.pti, Msg.hwnd);
    }
    MsqDestroyMessage(Message);
}

static VOID
DelegatePassHeld(PDELEGATED_INPUT Item)
{
    while (!IsListEmpty(&Item->Held))
        DelegatePass(CONTAINING_RECORD(Item->Held.Flink, USER_MESSAGE, ListEntry));
    Item->HeldCount = 0;
}

/*
 * The target thread retrieves a delegated message from its queue. Returns TRUE when the caller gets the message, and
 * FALSE when the callback has had it.
 */
BOOLEAN
co_DelegateRetrieve(PTHREADINFO pti, PUSER_MESSAGE Message, BOOLEAN Remove)
{
    PDELEGATED_INPUT Item = DelegateFindWindow(Message->Msg.hwnd);
    HWND hWnd = Message->Msg.hwnd;
    ULONG Serial;
    INT Result;
    MSG Msg;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(pti == PsGetCurrentThreadWin32Thread());
    ASSERT(Message->dwQEvent == POSTEVENT_DELEGATED);
    ASSERT(Item && Item->ptiTarget == pti);

    if (DelegateIsMouse(Message->Msg.message))
        pti->MessageQueue->ExtraInfo = Message->ExtraInfo;
    else
        pti->MessageQueue->PointerExtraInfo = Message->ExtraInfo;

    if (!Item->pfnCallback)
    {
        Item->Returned = Message;
        return TRUE;
    }
    if (!Remove)
        return TRUE;

    DelegateTakeFromQueue(pti, Message, &Item->Active);
    DelegateGetMessage(Message, &Msg);
    if (!RtlEqualMemory(&pti->ptLast, &Msg.pt, sizeof(Msg.pt)))
        pti->TIF_flags |= TIF_MSGPOSCHANGED;
    pti->timeLast = Msg.time;
    pti->ptLast = Msg.pt;
    Serial = Item->Serial;

    Result = co_IntCallDelegateProc(Item->pfnCallback, &Msg, Item->Context);

    /* The message went away with the window */
    Item = DelegateFindWindow(hWnd);
    if (!Item || Item->Serial != Serial)
        return FALSE;

    ASSERT(Item->Active.Flink == &Message->ListEntry);
    if (Result == DELEGATE_PASS)
    {
        DelegatePass(Message);
    }
    else if (Result == DELEGATE_DROP)
    {
        DelegateDrop(Message);
    }
    else
    {
        RemoveEntryList(&Message->ListEntry);
        InsertTailList(&Item->Held, &Message->ListEntry);
        if (++Item->HeldCount > DELEGATE_HELD_LIMIT)
        {
            MsqDestroyMessage(CONTAINING_RECORD(Item->Held.Flink, USER_MESSAGE, ListEntry));
            Item->HeldCount--;
        }
    }
    return FALSE;
}

static BOOLEAN
DelegateIsCurrent(PDELEGATED_INPUT Item, const MSG *Msg)
{
    PUSER_MESSAGE Message = Item->Returned;
    MSG Current;
    WPARAM Ignored;

    if (!IsListEmpty(&Item->Active))
        Message = CONTAINING_RECORD(Item->Active.Flink, USER_MESSAGE, ListEntry);
    if (!Message)
        return FALSE;

    Current = Message->Msg;
    Ignored = DelegateIsMouse(Current.message) ? DELEGATE_KEY_STATE_MASK : 0;
    return Current.hwnd == Msg->hwnd && Current.message == Msg->message && !((Current.wParam ^ Msg->wParam) & ~Ignored) &&
           (LONG)Current.lParam == (LONG)Msg->lParam && Current.time == Msg->time &&
           Current.pt.x == Msg->pt.x && Current.pt.y == Msg->pt.y;
}

/* Decides the messages that the target thread has had so far. The result of a callback decides the one it is called for. */
BOOL
NTAPI
NtUserHandleDelegatedInput(
    _In_opt_ const MSG *Message,
    _In_ UINT Action)
{
    PTHREADINFO pti;
    PLIST_ENTRY Entry;
    PDELEGATED_INPUT Item = NULL;
    PUSER_MESSAGE Returned;
    BOOLEAN Captured = FALSE, Target = FALSE;
    BOOL Result = FALSE;
    MSG Msg = { 0 };

    if (Action < DELEGATE_PASS || Action > DELEGATE_KEEP)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (Message)
    {
        _SEH2_TRY
        {
            ProbeForRead(Message, sizeof(*Message), 1);
            RtlCopyMemory(&Msg, Message, sizeof(Msg));
            Captured = TRUE;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Captured = FALSE;
        }
        _SEH2_END;
    }

    UserEnterExclusive();
    pti = PsGetCurrentThreadWin32Thread();

    for (Entry = gDelegatedInput.Flink; Entry != &gDelegatedInput; Entry = Entry->Flink)
    {
        Item = CONTAINING_RECORD(Entry, DELEGATED_INPUT, Entry);
        if (Item->ptiTarget != pti)
            continue;
        Target = TRUE;
        /* Keeping changes nothing, so it does not matter for which message it is */
        if (Action == DELEGATE_KEEP || (Captured && DelegateIsCurrent(Item, &Msg)))
            break;
    }

    if (!Target)
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto Exit;
    }
    if (Entry == &gDelegatedInput)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit;
    }

    Result = TRUE;
    if (Action == DELEGATE_KEEP)
        goto Exit;

    if (Action == DELEGATE_PASS)
        DelegatePassHeld(Item);
    else
        DelegateDropHeld(Item);

    Returned = Item->Returned;
    Item->Returned = NULL;
    if (Returned)
    {
        DelegateTakeFromQueue(pti, Returned, &Item->Active);
        if (Action == DELEGATE_PASS)
            DelegatePass(Returned);
        else
            DelegateDrop(Returned);
    }

Exit:
    UserLeave();
    return Result;
}

BOOL
APIENTRY
NtUserDelegateInput(
    _In_ DWORD ThreadId,
    _In_opt_ PVOID Callback,
    _In_opt_ PVOID Context,
    _In_ HWND hWnd,
    _In_ UINT Flags,
    _In_ ULONG Reserved)
{
    PTHREADINFO pti, ptiTarget;
    PDELEGATED_INPUT Item;
    PWND Window;
    BOOL Result = FALSE;

    UNREFERENCED_PARAMETER(Reserved);

    UserEnterExclusive();

    pti = PsGetCurrentThreadWin32Thread();
    Window = UserGetWindowObject(hWnd);
    if (!Window)
        goto Exit;

    if (!Flags || (Flags & ~DELEGATE_INPUT_FLAGS))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit;
    }

    ptiTarget = ThreadId ? IntTID2PTI(UlongToHandle(ThreadId)) : pti;
    if (!ptiTarget)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        goto Exit;
    }

    if (Window->head.pti != pti || ptiTarget == pti || ptiTarget->ppi != pti->ppi)
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto Exit;
    }

    Item = DelegateFindWindow(hWnd);
    if (Item)
    {
        BOOLEAN Same = Item->ptiTarget == ptiTarget && Item->pfnCallback == Callback && Item->Flags == Flags &&
                       !Item->Context && !Context;

        EngSetLastError(Same ? ERROR_ALREADY_REGISTERED : ERROR_ACCESS_DENIED);
        goto Exit;
    }

    Item = ExAllocatePoolWithTag(PagedPool, sizeof(*Item), TAG_DELEGATE);
    if (!Item)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto Exit;
    }

    RtlZeroMemory(Item, sizeof(*Item));
    InitializeListHead(&Item->Active);
    InitializeListHead(&Item->Held);
    Item->Serial = ++gDelegatedInputSerial;
    Item->hWnd = hWnd;
    Item->ptiTarget = ptiTarget;
    Item->pfnCallback = Callback;
    Item->Context = Context;
    Item->Flags = Flags;
    InsertTailList(&gDelegatedInput, &Item->Entry);
    Result = TRUE;

Exit:
    UserLeave();
    return Result;
}

/* EOF */
