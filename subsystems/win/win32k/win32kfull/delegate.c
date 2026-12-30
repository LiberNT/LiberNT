/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Delegated input: the input of a window that another thread sees first, and the shell's handwriting delegation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_DELEGATE_FLAGS (QS_MOUSE | QS_POINTER)
#define W32K_DELEGATE_HELD_LIMIT 10000
#define W32K_DELEGATE_KEY_STATE_MASK 0xFFFF

/* What the target thread says about a message */
#define W32K_DELEGATE_PASS 1
#define W32K_DELEGATE_DROP 2
#define W32K_DELEGATE_KEEP 3

/*
 * A message waits in the queue of the target thread until that thread retrieves it. With a callback it is Active while
 * the callback runs, and Held after that when the callback has not decided. Without one it stays in the queue, as
 * Returned, until the thread decides.
 */
typedef struct _W32K_DELEGATION
{
    LIST_ENTRY Link;
    LIST_ENTRY Active;
    LIST_ENTRY Held;
    PW32K_INPUT_MESSAGE Returned;
    ULONG HeldCount;
    ULONG Serial;
    HWND Window;
    PW32K_THREAD Target;
    PVOID Callback;
    PVOID Context;
    ULONG Flags;
} W32K_DELEGATION, *PW32K_DELEGATION;

typedef struct _W32K_DELEGATE_SESSION
{
    LIST_ENTRY Delegations;
    ULONG Serial;
} W32K_DELEGATE_SESSION, *PW32K_DELEGATE_SESSION;

static
VOID
NTAPI
W32kInitializeDelegateSession(
    _Inout_ PVOID Part)
{
    PW32K_DELEGATE_SESSION Session = Part;

    InitializeListHead(&Session->Delegations);
}

W32K_DEFINE_SESSION_PART(W32kDelegateSession, W32K_DELEGATE_SESSION, W32kInitializeDelegateSession);

#define W32kDelegateSessionOf() W32K_FULL_SESSION(W32kDelegateSession, W32K_DELEGATE_SESSION)

static
PW32K_DELEGATION
W32kFindDelegation(
    _In_ HWND Window)
{
    PLIST_ENTRY Head = &W32kDelegateSessionOf()->Delegations;
    PW32K_DELEGATION Item;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Item = CONTAINING_RECORD(Link, W32K_DELEGATION, Link);
        if (Item->Window == Window)
            return Item;
    }
    return NULL;
}

static
BOOLEAN
W32kIsMouseMessage(
    _In_ UINT Message)
{
    return Message >= WM_MOUSEFIRST && Message <= WM_MOUSELAST;
}

static
VOID
W32kFreeDelegatedList(
    _Inout_ PLIST_ENTRY List)
{
    while (!IsListEmpty(List))
        W32kFreeInputMessage(CONTAINING_RECORD(List->Flink, W32K_INPUT_MESSAGE, Link));
}

/* Moves a message from the queue of the target thread to a list of the delegation */
static
VOID
W32kTakeDelegated(
    _In_ PW32K_DELEGATION Item,
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Delegated == W32kInputDelegated);
    ASSERT(Entry->Thread == Item->Target);
    ASSERT(!Entry->Busy);

    if (Item->Returned == Entry)
        Item->Returned = NULL;
    RemoveEntryList(&Entry->Link);
    InsertHeadList(&Item->Active, &Entry->Link);
    W32kRefreshQueueBits(W32kThreadQueue(Item->Target));
}

/* A message that leaves the queue of the target thread undecided */
VOID
W32kForgetDelegatedMessage(
    _In_ PW32K_INPUT_MESSAGE Entry)
{
    PW32K_DELEGATION Item;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Delegated == W32kInputDelegated);

    Item = W32kFindDelegation(Entry->Message.hwnd);
    if (Item != NULL && Item->Returned == Entry)
        Item->Returned = NULL;
}

static
VOID
W32kFreeDelegation(
    _Inout_ PW32K_DELEGATION Item)
{
    PW32K_QUEUE Queue = W32kThreadQueue(Item->Target);
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue != NULL)
    {
        ASSERT(Queue->Input != NULL);
        for (Link = Queue->Input->Messages.Flink; Link != &Queue->Input->Messages; Link = Next)
        {
            Next = Link->Flink;
            Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
            if (Entry->Delegated == W32kInputDelegated && Entry->Message.hwnd == Item->Window)
                W32kFreeInputMessage(Entry);
        }
        W32kRefreshQueueBits(Queue);
    }
    ASSERT(Item->Returned == NULL);
    W32kFreeDelegatedList(&Item->Active);
    W32kFreeDelegatedList(&Item->Held);
    RemoveEntryList(&Item->Link);
    ExFreePoolWithTag(Item, W32K_TAG_FULL);
}

VOID
W32kDelegateWindowDestroyed(
    _In_ HWND Window)
{
    PW32K_DELEGATION Item = W32kFindDelegation(Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Item != NULL)
        W32kFreeDelegation(Item);
}

VOID
W32kDelegateThreadExit(
    _In_ PW32K_THREAD W32Thread)
{
    PLIST_ENTRY Head = &W32kDelegateSessionOf()->Delegations;
    PW32K_DELEGATION Item;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    for (Link = Head->Flink; Link != Head; Link = Next)
    {
        Next = Link->Flink;
        Item = CONTAINING_RECORD(Link, W32K_DELEGATION, Link);
        if (Item->Target == W32Thread)
            W32kFreeDelegation(Item);
    }
}

static
VOID
W32kPostDelegated(
    _In_ PW32K_DELEGATION Item,
    _In_ const MSG *Message,
    _In_ LPARAM ExtraInfo,
    _In_ ULONG WakeBit,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_QUEUE Queue = W32kThreadQueue(Item->Target);
    PW32K_INPUT_MESSAGE Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->hwnd == Item->Window);
    ASSERT(WakeBit == QS_POINTER || WakeBit == QS_MOUSEMOVE || WakeBit == QS_MOUSEBUTTON);

    if (Queue == NULL || Queue->Exiting)
        return;
    ASSERT(Queue->Input != NULL);
    Entry = ExAllocatePoolZero(PagedPool, sizeof(*Entry), W32K_TAG_INPUT_MESSAGE);
    if (Entry == NULL)
        return;
    Entry->Thread = Item->Target;
    Entry->Message = *Message;
    Entry->ExtraInfo = ExtraInfo;
    Entry->WakeBit = WakeBit;
    Entry->Translated = TRUE;
    Entry->Delegated = W32kInputDelegated;
    Entry->Source = *Source;
    InsertTailList(&Queue->Input->Messages, &Entry->Link);
    W32kWakeQueue(Queue, WakeBit);
}

BOOLEAN
W32kDelegatesPointer(
    _In_ PW32K_WINDOW Window)
{
    PW32K_DELEGATION Item = W32kFindDelegation(W32kWindowHandle(Window));

    return Item != NULL && (Item->Flags & QS_POINTER) != 0;
}

/* FALSE when the window gets its pointer messages itself */
BOOLEAN
W32kDelegatePointer(
    _In_ PW32K_WINDOW Window,
    _In_ const MSG *Message,
    _In_ LPARAM FrameId,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_DELEGATION Item = W32kFindDelegation(W32kWindowHandle(Window));

    if (Item == NULL || !(Item->Flags & QS_POINTER))
        return FALSE;
    if (Source->originId != IMO_INJECTED || W32kInjectedInputAllowed(Window))
        W32kPostDelegated(Item, Message, FrameId, QS_POINTER, Source);
    return TRUE;
}

/* FALSE when the window gets this mouse message itself */
BOOLEAN
W32kDelegateMouse(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ DWORD Time,
    _In_ POINT Point,
    _In_ LPARAM ExtraInfo,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_DELEGATION Item = W32kFindDelegation(W32kWindowHandle(Window));
    ULONG WakeBit = (Message == WM_MOUSEMOVE) ? QS_MOUSEMOVE : QS_MOUSEBUTTON;
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);
    PW32K_INPUT_MESSAGE Last;
    PW32K_QUEUE Queue;
    MSG Delegated;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsMouseMessage(Message));
    ASSERT(Message != WM_MOUSEWHEEL);
    ASSERT(Message != WM_MOUSEHWHEEL);

    if (Item == NULL || !(Item->Flags & WakeBit))
        return FALSE;
    if ((Input == NULL || (PW32K_WINDOW)Input->Capture != Window) &&
        (Point.x < Window->ClientRect.left || Point.x >= Window->ClientRect.right || Point.y < Window->ClientRect.top ||
         Point.y >= Window->ClientRect.bottom))
        return FALSE;
    if (Source->originId == IMO_INJECTED && !W32kInjectedInputAllowed(Window))
        return TRUE;

    Delegated.hwnd = Item->Window;
    Delegated.message = Message;
    Delegated.wParam = WParam;
    Delegated.lParam = MAKELPARAM((WORD)(Point.x - Window->ClientRect.left), (WORD)(Point.y - Window->ClientRect.top));
    Delegated.time = Time;
    Delegated.pt = Point;
    Queue = W32kThreadQueue(Item->Target);
    if (WakeBit == QS_MOUSEMOVE && Queue != NULL && !IsListEmpty(&Queue->Input->Messages))
    {
        Last = CONTAINING_RECORD(Queue->Input->Messages.Blink, W32K_INPUT_MESSAGE, Link);
        if (Last->Delegated == W32kInputDelegated && Last->WakeBit == QS_MOUSEMOVE && Last->Message.hwnd == Item->Window &&
            Last != Item->Returned)
        {
            Last->Message = Delegated;
            Last->ExtraInfo = ExtraInfo;
            Last->Source = *Source;
            return TRUE;
        }
    }
    W32kPostDelegated(Item, &Delegated, ExtraInfo, WakeBit, Source);
    return TRUE;
}

/* What was passed on to a window stays in the order in which the input came */
static
VOID
W32kSortPassed(
    _In_ PW32K_INPUT_QUEUE Input,
    _Inout_ PW32K_INPUT_MESSAGE New)
{
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(New->Delegated == W32kInputPassed);

    for (Link = Input->Messages.Flink; Link != &New->Link; Link = Link->Flink)
    {
        ASSERT(Link != &Input->Messages);
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Delegated == W32kInputPassed && Entry->Message.hwnd == New->Message.hwnd &&
            (LONG)((ULONG)New->ExtraInfo - (ULONG)Entry->ExtraInfo) < 0)
        {
            RemoveEntryList(&New->Link);
            InsertTailList(Link, &New->Link);
            return;
        }
    }
}

/* Gives a message to the window it was meant for */
static
VOID
W32kPassDelegated(
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    PW32K_WINDOW Window = W32kValidateWindow(Entry->Message.hwnd);
    BOOLEAN Mouse = W32kIsMouseMessage(Entry->Message.message);
    PW32K_INPUT_MESSAGE Passed;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window != NULL && Window->Thread != NULL && W32kWindowInput(Window) != NULL)
    {
        Passed = W32kPostInputMessage(Window, Entry->Message.message, Entry->Message.wParam,
                                      Mouse ? 0 : Entry->Message.lParam, Entry->Message.time, Entry->Message.pt,
                                      Entry->ExtraInfo, 0, Entry->WakeBit, &Entry->Source);
        if (Passed != NULL && !Mouse)
        {
            Passed->Translated = TRUE;
            Passed->Delegated = W32kInputPassed;
            W32kSortPassed(W32kWindowInput(Window), Passed);
        }
    }
    W32kFreeInputMessage(Entry);
}

/* Without its end a contact is nothing to the window, unless it has had the beginning already */
static
VOID
W32kDropDelegated(
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    PW32K_WINDOW Window = W32kValidateWindow(Entry->Message.hwnd);
    PW32K_QUEUE Queue = (Window != NULL && Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;
    UINT32 PointerId = GET_POINTERID_WPARAM(Entry->Message.wParam);
    PW32K_INPUT_MESSAGE Passed;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue != NULL && Entry->Message.message == WM_POINTERUP)
    {
        for (Link = Queue->Input->Messages.Flink; Link != &Queue->Input->Messages; Link = Next)
        {
            Next = Link->Flink;
            Passed = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
            if (Passed->Delegated == W32kInputPassed && Passed->Message.hwnd == Entry->Message.hwnd &&
                GET_POINTERID_WPARAM(Passed->Message.wParam) == PointerId && Passed->Message.message != WM_POINTERLEAVE)
            {
                W32kFreeInputMessage(Passed);
            }
        }
        W32kRefreshQueueBits(Queue);
    }
    W32kFreeInputMessage(Entry);
}

static
VOID
W32kDecideDelegated(
    _Inout_ PW32K_INPUT_MESSAGE Entry,
    _In_ ULONG Action)
{
    ASSERT(Action == W32K_DELEGATE_PASS || Action == W32K_DELEGATE_DROP);

    if (Action == W32K_DELEGATE_PASS)
        W32kPassDelegated(Entry);
    else
        W32kDropDelegated(Entry);
}

static
VOID
W32kDecideHeld(
    _Inout_ PW32K_DELEGATION Item,
    _In_ ULONG Action)
{
    while (!IsListEmpty(&Item->Held))
    {
        ASSERT(Item->HeldCount > 0);
        Item->HeldCount--;
        W32kDecideDelegated(CONTAINING_RECORD(Item->Held.Flink, W32K_INPUT_MESSAGE, Link), Action);
    }
    ASSERT(Item->HeldCount == 0);
}

static
INT
W32kCallDelegateProc(
    _In_ const W32K_DELEGATION *Item,
    _In_ const MSG *Message)
{
    W32K_DELEGATE_PROC_PARAMS Params;
    ULONG OutputLength = 0;
    PVOID Output = NULL;
    INT Result = 0;
    NTSTATUS Status;

    ASSERT(Item->Callback != NULL);

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Callback = (ULONG_PTR)Item->Callback;
    Params.Context = (ULONG_PTR)Item->Context;
    Params.Window = (ULONG_PTR)Message->hwnd;
    Params.WParam = Message->wParam;
    Params.LParam = (ULONG_PTR)Message->lParam;
    Params.Message = Message->message;
    Params.Time = Message->time;
    Params.Point = Message->pt;
    Status = W32kCallClient(W32kCallbackDelegateProc, &Params, sizeof(Params), &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    if (!NT_SUCCESS(Status) || Output == NULL || OutputLength != sizeof(Result))
        return 0;
    _SEH2_TRY
    {
        ProbeForRead(Output, sizeof(Result), sizeof(UCHAR));
        RtlCopyMemory(&Result, Output, sizeof(Result));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = 0;
    }
    _SEH2_END;
    return Result;
}

/* The target thread retrieves a delegated message. TRUE when the caller gets it, FALSE when the callback has had it */
BOOLEAN
W32kRetrieveDelegated(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_MESSAGE Entry,
    _In_ BOOLEAN Remove)
{
    PW32K_DELEGATION Item = W32kFindDelegation(Entry->Message.hwnd);
    HWND Window = Entry->Message.hwnd;
    PW32K_INPUT_MESSAGE Oldest;
    MSG Message;
    ULONG Serial;
    INT Result;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Delegated == W32kInputDelegated);
    ASSERT(Entry->Thread == Queue->Thread);
    ASSERT(Item != NULL);
    ASSERT(Item->Target == Queue->Thread);

    if (Entry->WakeBit == QS_POINTER)
    {
        Queue->PointerFrameId = Entry->ExtraInfo;
        Queue->MessageExtra = 0;
    }
    else
    {
        Queue->MessageExtra = Entry->ExtraInfo;
    }
    Queue->MessageSource = Entry->Source;
    if (Item->Callback == NULL)
    {
        Item->Returned = Entry;
        return TRUE;
    }
    if (!Remove)
        return TRUE;

    W32kTakeDelegated(Item, Entry);
    Message = Entry->Message;
    if (Entry->WakeBit != QS_POINTER)
        Message.wParam = (Message.wParam & ~(WPARAM)W32K_DELEGATE_KEY_STATE_MASK) | W32kMouseKeyFlags();
    Queue->MessageTime = Message.time;
    Queue->MessagePos = MAKELONG(Message.pt.x, Message.pt.y);
    W32kPublishMessageState(Queue);
    Serial = Item->Serial;

    Result = W32kCallDelegateProc(Item, &Message);

    /* The message went away with the window or its delegation */
    Item = W32kFindDelegation(Window);
    if (Item == NULL || Item->Serial != Serial)
        return FALSE;

    ASSERT(Item->Active.Flink == &Entry->Link);
    if (Result == W32K_DELEGATE_PASS || Result == W32K_DELEGATE_DROP)
    {
        W32kDecideDelegated(Entry, (ULONG)Result);
        return FALSE;
    }
    RemoveEntryList(&Entry->Link);
    InsertTailList(&Item->Held, &Entry->Link);
    Item->HeldCount++;
    if (Item->HeldCount > W32K_DELEGATE_HELD_LIMIT)
    {
        Oldest = CONTAINING_RECORD(Item->Held.Flink, W32K_INPUT_MESSAGE, Link);
        Item->HeldCount--;
        W32kFreeInputMessage(Oldest);
    }
    return FALSE;
}

BOOL
APIENTRY
NtUserDelegateInput(
    _In_ DWORD ThreadId,
    _In_opt_ PVOID Callback,
    _In_opt_ PVOID Context,
    _In_ HWND Handle,
    _In_ ULONG Flags,
    _In_ ULONG Reserved)
{
    PW32K_THREAD Caller;
    PW32K_THREAD Target;
    PW32K_DELEGATION Item;
    PW32K_WINDOW Window;
    PETHREAD Thread = NULL;
    DWORD Error = ERROR_SUCCESS;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Reserved);
    if (ThreadId != 0 && !NT_SUCCESS(PsLookupThreadByThreadId(UlongToHandle(ThreadId), &Thread)))
        Thread = NULL;

    W32kEnterUserExclusive();
    Caller = W32kGetCurrentThread();
    Window = W32kValidateWindow(Handle);
    if (ThreadId == 0)
        Target = Caller;
    else
        Target = (Thread != NULL) ? PsGetThreadWin32Thread(Thread) : NULL;
    if (Window == NULL)
    {
        Error = ERROR_INVALID_WINDOW_HANDLE;
    }
    else if (Flags == 0 || (Flags & ~W32K_DELEGATE_FLAGS) || Target == NULL || W32kThreadQueue(Target) == NULL)
    {
        Error = ERROR_INVALID_PARAMETER;
    }
    else if (Window->Thread != Caller || Target == Caller || Target->Process != Caller->Process)
    {
        Error = ERROR_ACCESS_DENIED;
    }
    else if ((Item = W32kFindDelegation(Handle)) != NULL)
    {
        /* Only the very same once more, and without a context, is told apart */
        if (Item->Target == Target && Item->Callback == Callback && Item->Flags == Flags && Item->Context == NULL && Context == NULL)
            Error = ERROR_ALREADY_REGISTERED;
        else
            Error = ERROR_ACCESS_DENIED;
    }
    else if ((Item = ExAllocatePoolZero(PagedPool, sizeof(*Item), W32K_TAG_FULL)) == NULL)
    {
        Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    else
    {
        InitializeListHead(&Item->Active);
        InitializeListHead(&Item->Held);
        Item->Serial = ++W32kDelegateSessionOf()->Serial;
        Item->Window = Handle;
        Item->Target = Target;
        Item->Callback = Callback;
        Item->Context = Context;
        Item->Flags = Flags;
        InsertTailList(&W32kDelegateSessionOf()->Delegations, &Item->Link);
    }
    W32kLeaveUser();
    if (Thread != NULL)
        ObDereferenceObject(Thread);
    if (Error != ERROR_SUCCESS)
        W32kSetLastError(Error);
    return Error == ERROR_SUCCESS;
}

/* FIXME: the arguments are not measured, and a delegation ends only with its window or its target thread */
BOOL
APIENTRY
NtUserUndelegateInput(
    _In_ HWND Source,
    _In_ DWORD Flags)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    W32kEnterUserShared();
    Window = W32kValidateWindow(Source);
    W32kLeaveUser();
    W32kSetLastError(Window == NULL ? ERROR_INVALID_WINDOW_HANDLE : ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: the captured pointers are not handed to the target; the target is checked and the call accepted */
BOOL
APIENTRY
NtUserDelegateCapturePointers(
    _In_ HWND Target,
    _In_reads_opt_(Count) const UINT32 *PointerIds,
    _In_ ULONG Count)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(PointerIds);
    if (Count != 0 && PointerIds == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    Window = W32kValidateWindow(Target);
    W32kLeaveUser();
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
W32kIsCurrentDelegated(
    _In_ const W32K_DELEGATION *Item,
    _In_ const MSG *Message)
{
    const W32K_INPUT_MESSAGE *Entry = Item->Returned;
    WPARAM Ignored;

    if (!IsListEmpty(&Item->Active))
        Entry = CONTAINING_RECORD(Item->Active.Flink, W32K_INPUT_MESSAGE, Link);
    if (Entry == NULL)
        return FALSE;
    Ignored = W32kIsMouseMessage(Entry->Message.message) ? W32K_DELEGATE_KEY_STATE_MASK : 0;
    return Entry->Message.hwnd == Message->hwnd && Entry->Message.message == Message->message &&
           !((Entry->Message.wParam ^ Message->wParam) & ~Ignored) &&
           (LONG)Entry->Message.lParam == (LONG)Message->lParam && Entry->Message.time == Message->time &&
           Entry->Message.pt.x == Message->pt.x && Entry->Message.pt.y == Message->pt.y;
}

/* Decides the messages the target thread has had so far. The result of a callback decides the one it is called for */
BOOL
APIENTRY
NtUserHandleDelegatedInput(
    _In_opt_ const MSG *Message,
    _In_ ULONG Action)
{
    PLIST_ENTRY Head;
    PLIST_ENTRY Link;
    PW32K_DELEGATION Item = NULL;
    PW32K_DELEGATION Found = NULL;
    PW32K_INPUT_MESSAGE Returned;
    PW32K_THREAD Caller;
    BOOLEAN Captured = FALSE;
    BOOLEAN Target = FALSE;
    MSG Copy;

    PAGED_CODE();

    if (Action < W32K_DELEGATE_PASS || Action > W32K_DELEGATE_KEEP)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    RtlZeroMemory(&Copy, sizeof(Copy));
    if (Message != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(Message, sizeof(*Message), sizeof(UCHAR));
            RtlCopyMemory(&Copy, Message, sizeof(Copy));
            Captured = TRUE;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Captured = FALSE;
        }
        _SEH2_END;
    }

    W32kEnterUserExclusive();
    Caller = W32kGetCurrentThread();
    Head = &W32kDelegateSessionOf()->Delegations;
    for (Link = Head->Flink; Link != Head && Found == NULL; Link = Link->Flink)
    {
        Item = CONTAINING_RECORD(Link, W32K_DELEGATION, Link);
        if (Item->Target != Caller)
            continue;
        Target = TRUE;
        /* Keeping changes nothing, so it does not matter for which message it is */
        if (Action == W32K_DELEGATE_KEEP || (Captured && W32kIsCurrentDelegated(Item, &Copy)))
            Found = Item;
    }
    if (Found != NULL && Action != W32K_DELEGATE_KEEP)
    {
        W32kDecideHeld(Found, Action);
        Returned = Found->Returned;
        if (Returned != NULL)
        {
            W32kTakeDelegated(Found, Returned);
            ASSERT(Found->Returned == NULL);
            W32kDecideDelegated(Returned, Action);
        }
    }
    W32kLeaveUser();
    if (Found == NULL)
        W32kSetLastError(Target ? ERROR_INVALID_PARAMETER : ERROR_ACCESS_DENIED);
    return Found != NULL;
}

static
BOOL
W32kSetHandwritingTarget(
    _In_ HWND SourceHandle,
    _In_opt_ HWND TargetHandle)
{
    PW32K_WINDOW Source;

    W32kEnterUserExclusive();
    Source = W32kValidateWindow(SourceHandle);
    if (Source == NULL || (TargetHandle != NULL && W32kValidateWindow(TargetHandle) == NULL))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Source->Thread == NULL || Source->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (TargetHandle == SourceHandle)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (TargetHandle == NULL && Source->HandwritingTarget == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    Source->HandwritingTarget = TargetHandle;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: pen input over the source window is not handed to the handwriting window; the delegation is only kept */
/* FIXME: the third argument is not measured and is ignored */
BOOL
APIENTRY
NtUserShellHandwritingDelegateInput(
    _In_ HWND Source,
    _In_ HWND Target,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    if (Target == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return W32kSetHandwritingTarget(Source, Target);
}

BOOL
APIENTRY
NtUserShellHandwritingUndelegateInput(
    _In_ HWND Source,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    return W32kSetHandwritingTarget(Source, NULL);
}

/* TODO: no pen input is ever delegated to the handwriting window, so there is none to handle */
BOOL
APIENTRY
NtUserShellHandwritingHandleDelegatedInput(
    _In_ DWORD Option,
    _Inout_opt_ PMSG Message)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Option);
    UNREFERENCED_PARAMETER(Message);
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: the direct manipulation hook loaded into processes that take manipulation input; there is none */
/* FIXME: the x64 argument table holds no count for this service, so the arguments are not measured */
BOOL
APIENTRY
NtUserRegisterDManipHook(
    _In_opt_ PVOID Module,
    _In_opt_ PVOID InitFunction)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Module);
    UNREFERENCED_PARAMETER(InitFunction);
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the direct manipulation hook loaded into processes that take manipulation input; none is registered */
BOOL
APIENTRY
NtUserGetDManipHookInitFunction(
    _Out_opt_ PVOID *Module,
    _Out_opt_ PVOID *InitFunction)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Module);
    UNREFERENCED_PARAMETER(InitFunction);
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}
