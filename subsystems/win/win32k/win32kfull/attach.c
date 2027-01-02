/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AttachThreadInput: threads joined into one input queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_ATTACH
{
    LIST_ENTRY Link;
    PW32K_THREAD From;
    PW32K_THREAD To;
} W32K_ATTACH, *PW32K_ATTACH;

typedef struct _W32K_ATTACH_SESSION
{
    LIST_ENTRY W32kAttachments;
    ULONG W32kAttachmentCount;
} W32K_ATTACH_SESSION;

static
VOID
NTAPI
W32kInitializeAttachSession(
    _Inout_ PVOID Part)
{
    W32K_ATTACH_SESSION *Session = Part;

    InitializeListHead(&Session->W32kAttachments);
}

W32K_DEFINE_SESSION_PART(W32kAttachSession, W32K_ATTACH_SESSION, W32kInitializeAttachSession);

#define W32kAttachSessionOf() W32K_FULL_SESSION(W32kAttachSession, W32K_ATTACH_SESSION)
#define W32kAttachments (W32kAttachSessionOf()->W32kAttachments)
#define W32kAttachmentCount (W32kAttachSessionOf()->W32kAttachmentCount)

static
PW32K_INPUT_QUEUE
W32kAttachedInput(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);

    return (Queue != NULL) ? Queue->Input : NULL;
}

static
BOOLEAN
W32kThreadListed(
    _In_reads_(Count) PW32K_THREAD *Threads,
    _In_ ULONG Count,
    _In_ PW32K_THREAD W32Thread)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Threads[Index] == W32Thread)
            return TRUE;
    }
    return FALSE;
}

static
ULONG
W32kCollectAttached(
    _In_ PW32K_THREAD Start,
    _Out_writes_to_(Capacity, return) PW32K_THREAD *Threads,
    _In_ ULONG Capacity)
{
    PW32K_ATTACH Attach;
    PW32K_THREAD Other;
    PLIST_ENTRY Link;
    ULONG Count = 1;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Capacity >= W32kAttachmentCount + 1);

    Threads[0] = Start;
    for (Index = 0; Index < Count; Index++)
    {
        for (Link = W32kAttachments.Flink; Link != &W32kAttachments; Link = Link->Flink)
        {
            Attach = CONTAINING_RECORD(Link, W32K_ATTACH, Link);
            if (Attach->From == Threads[Index])
                Other = Attach->To;
            else if (Attach->To == Threads[Index])
                Other = Attach->From;
            else
                continue;
            if (W32kThreadListed(Threads, Count, Other))
                continue;
            ASSERT(Count < Capacity);
            Threads[Count++] = Other;
        }
    }
    return Count;
}

static
PW32K_THREAD *
W32kAllocThreadList(
    _Out_ PULONG Capacity)
{
    *Capacity = W32kAttachmentCount + 1;
    return ExAllocatePoolZero(PagedPool, *Capacity * sizeof(PW32K_THREAD), W32K_TAG_ATTACH);
}

static
VOID
W32kMoveThreadInput(
    _In_ PW32K_THREAD W32Thread,
    _Inout_ PW32K_INPUT_QUEUE To)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_INPUT_QUEUE From = Queue->Input;
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(From != NULL);
    ASSERT(From != To);
    ASSERT(From->Threads > 0);

    for (Link = From->Messages.Flink; Link != &From->Messages; Link = Next)
    {
        Next = Link->Flink;
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread != W32Thread)
            continue;
        RemoveEntryList(Link);
        InsertTailList(&To->Messages, Link);
    }
    From->CursorLevel -= Queue->CursorLevel;
    To->CursorLevel += Queue->CursorLevel;
    To->Threads++;
    Queue->Input = To;
    W32kKeyStateChanged();
    W32kReleaseInputQueue(From);
}

static
VOID
W32kMoveQueueWindow(
    _Inout_ PW32K_USER_OBJECT *From,
    _Inout_ PW32K_USER_OBJECT *To,
    _In_reads_(Count) PW32K_THREAD *Threads,
    _In_ ULONG Count)
{
    PW32K_WINDOW Window = (PW32K_WINDOW)*From;

    if (Window == NULL || !W32kThreadListed(Threads, Count, Window->Thread))
        return;
    W32kSetQueueWindow(To, Window);
    W32kSetQueueWindow(From, NULL);
}

static
BOOLEAN
W32kJoinInputs(
    _In_ PW32K_THREAD From,
    _In_ PW32K_THREAD To)
{
    PW32K_INPUT_QUEUE FromInput = W32kAttachedInput(From);
    PW32K_INPUT_QUEUE ToInput = W32kAttachedInput(To);
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PW32K_INPUT_QUEUE Keep;
    PW32K_INPUT_QUEUE Gone;
    PW32K_THREAD *Threads;
    ULONG Capacity;
    ULONG Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(FromInput != NULL);
    ASSERT(ToInput != NULL);

    if (FromInput == ToInput)
        return TRUE;
    if (FromInput == Foreground)
        Keep = FromInput;
    else if (ToInput == Foreground)
        Keep = ToInput;
    /* FIXME: which queue keeps its state when neither is the foreground queue is not settled by a Windows 11 run */
    else if (ToInput->Active != NULL || FromInput->Active == NULL)
        Keep = ToInput;
    else
        Keep = FromInput;
    Gone = (Keep == FromInput) ? ToInput : FromInput;
    ASSERT(Gone != Foreground);

    Threads = W32kAllocThreadList(&Capacity);
    if (Threads == NULL)
        return FALSE;
    Count = W32kCollectAttached((Gone == FromInput) ? From : To, Threads, Capacity);
    ASSERT(Count == (ULONG)Gone->Threads);
    W32kSetQueueWindow(&Gone->Active, NULL);
    W32kSetQueueWindow(&Gone->Focus, NULL);
    W32kSetQueueWindow(&Gone->Capture, NULL);
    W32kSetQueueWindow(&Gone->MenuOwner, NULL);
    W32kSetQueueWindow(&Gone->MoveSize, NULL);
    W32kResetQueueCaret(Gone);
    if (Keep->Cursor == NULL)
    {
        W32kSetQueueCursor(Keep, Gone->Cursor);
        if (W32kGetPointerQueue() == Keep)
            W32kRefreshScreenPointer(FALSE);
    }
    for (Index = 0; Index < Count; Index++)
    {
        ASSERT(W32kAttachedInput(Threads[Index]) == Gone);
        W32kMoveThreadInput(Threads[Index], Keep);
    }
    ExFreePoolWithTag(Threads, W32K_TAG_ATTACH);
    return TRUE;
}

static
VOID
W32kSplitInputs(
    _In_reads_(Count) PW32K_THREAD *Group,
    _In_ ULONG Count)
{
    PW32K_INPUT_QUEUE Input = W32kAttachedInput(Group[0]);
    PW32K_THREAD *Component;
    PW32K_INPUT_QUEUE New;
    PW32K_THREAD Keeper;
    BOOLEAN *Placed;
    ULONG Capacity;
    ULONG Members;
    ULONG Index;
    ULONG Member;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Count > 0);
    ASSERT(Input != NULL);

    Component = W32kAllocThreadList(&Capacity);
    Placed = ExAllocatePoolZero(PagedPool, Count * sizeof(BOOLEAN), W32K_TAG_ATTACH);
    if (Component == NULL || Placed == NULL)
    {
        /* FIXME: without memory the threads of a split stay on the queue they shared */
        if (Component != NULL)
            ExFreePoolWithTag(Component, W32K_TAG_ATTACH);
        if (Placed != NULL)
            ExFreePoolWithTag(Placed, W32K_TAG_ATTACH);
        return;
    }

    Keeper = Group[0];
    if (Input->Active != NULL && W32kThreadListed(Group, Count, ((PW32K_WINDOW)Input->Active)->Thread))
        Keeper = ((PW32K_WINDOW)Input->Active)->Thread;
    Members = W32kCollectAttached(Keeper, Component, Capacity);
    for (Index = 0; Index < Count; Index++)
        Placed[Index] = W32kThreadListed(Component, Members, Group[Index]);

    for (Index = 0; Index < Count; Index++)
    {
        if (Placed[Index])
            continue;
        Members = W32kCollectAttached(Group[Index], Component, Capacity);
        for (Member = 0; Member < Count; Member++)
        {
            if (W32kThreadListed(Component, Members, Group[Member]))
                Placed[Member] = TRUE;
        }
        New = W32kAllocInputQueue();
        /* FIXME: without memory this group of threads stays on the queue it shared */
        if (New == NULL)
            continue;
        ASSERT(New->Threads == 1);
        New->Threads = 0;
        RtlCopyMemory(New->KeyState, Input->KeyState, sizeof(New->KeyState));
        W32kMoveQueueWindow(&Input->Focus, &New->Focus, Component, Members);
        W32kMoveQueueWindow(&Input->Capture, &New->Capture, Component, Members);
        W32kMoveQueueWindow(&Input->MenuOwner, &New->MenuOwner, Component, Members);
        W32kMoveQueueWindow(&Input->MoveSize, &New->MoveSize, Component, Members);
        W32kMoveQueueWindow(&Input->Active, &New->Active, Component, Members);
        if (Input->Caret.Window != NULL &&
            W32kThreadListed(Component, Members, ((PW32K_WINDOW)Input->Caret.Window)->Thread))
        {
            W32kMoveQueueCaret(Input, New);
        }
        for (Member = 0; Member < Members; Member++)
        {
            ASSERT(W32kAttachedInput(Component[Member]) == Input);
            W32kMoveThreadInput(Component[Member], New);
        }
        ASSERT(New->Threads == (LONG)Members);
    }
    ExFreePoolWithTag(Placed, W32K_TAG_ATTACH);
    ExFreePoolWithTag(Component, W32K_TAG_ATTACH);
}

static
BOOLEAN
W32kAttachThreads(
    _In_ PW32K_THREAD From,
    _In_ PW32K_THREAD To)
{
    PW32K_ATTACH Attach;

    ASSERT(W32kIsUserLockedExclusive());

    Attach = ExAllocatePoolZero(PagedPool, sizeof(*Attach), W32K_TAG_ATTACH);
    if (Attach == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (!W32kJoinInputs(From, To))
    {
        ExFreePoolWithTag(Attach, W32K_TAG_ATTACH);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Attach->From = From;
    Attach->To = To;
    InsertTailList(&W32kAttachments, &Attach->Link);
    W32kAttachmentCount++;
    ASSERT(W32kAttachedInput(From) == W32kAttachedInput(To));
    return TRUE;
}

static
PW32K_ATTACH
W32kFindAttach(
    _In_ PW32K_THREAD From,
    _In_ PW32K_THREAD To)
{
    PW32K_ATTACH Attach;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());

    for (Link = W32kAttachments.Flink; Link != &W32kAttachments; Link = Link->Flink)
    {
        Attach = CONTAINING_RECORD(Link, W32K_ATTACH, Link);
        if ((Attach->From == From && Attach->To == To) || (Attach->From == To && Attach->To == From))
            return Attach;
    }
    return NULL;
}

static
BOOLEAN
W32kDetachThreads(
    _In_ PW32K_THREAD From,
    _In_ PW32K_THREAD To)
{
    PW32K_ATTACH Attach = W32kFindAttach(From, To);
    PW32K_THREAD *Group;
    ULONG Capacity;
    ULONG Count;

    ASSERT(W32kIsUserLockedExclusive());

    if (Attach == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    ASSERT(W32kAttachedInput(From) == W32kAttachedInput(To));

    Group = W32kAllocThreadList(&Capacity);
    if (Group == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Count = W32kCollectAttached(From, Group, Capacity);
    ASSERT(W32kThreadListed(Group, Count, To));
    ASSERT(Count == (ULONG)W32kAttachedInput(From)->Threads);
    RemoveEntryList(&Attach->Link);
    ExFreePoolWithTag(Attach, W32K_TAG_ATTACH);
    W32kAttachmentCount--;
    W32kSplitInputs(Group, Count);
    ExFreePoolWithTag(Group, W32K_TAG_ATTACH);
    return TRUE;
}

/* A child or an owned window of another thread's window shares the input of that thread for as long as it has it */
BOOLEAN
W32kJoinChildInput(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Parent)
{
    PW32K_THREAD From = Window->Thread;
    PW32K_THREAD To = Parent->Thread;
    PW32K_QUEUE FromQueue;
    PW32K_QUEUE ToQueue;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != Parent);

    if ((!(Window->Style & WS_CHILD) && Window->Owner != Parent) ||
        (Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
    {
        return TRUE;
    }
    if (From == NULL || To == NULL || From == To || From->Desktop != To->Desktop)
        return TRUE;
    FromQueue = W32kThreadQueue(From);
    ToQueue = W32kThreadQueue(To);
    if (FromQueue == NULL || ToQueue == NULL || FromQueue->Exiting || ToQueue->Exiting)
        return TRUE;
    if (!W32kAttachThreads(From, To))
        return FALSE;
    if (Window->Owner == Parent)
        Window->OwnerJoined = TRUE;
    else
        Window->ParentJoined = TRUE;
    return TRUE;
}

/* AttachThreadInput may have ended the join before the window goes */
VOID
W32kLeaveChildInput(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Parent)
{
    BOOLEAN Joined;

    ASSERT(W32kIsUserLockedExclusive());

    if (Parent == NULL)
        return;
    if (Window->Owner == Parent)
    {
        Joined = Window->OwnerJoined;
        Window->OwnerJoined = FALSE;
    }
    else
    {
        Joined = Window->ParentJoined;
        Window->ParentJoined = FALSE;
    }
    if (Joined && Window->Thread != NULL && Parent->Thread != NULL &&
        W32kFindAttach(Window->Thread, Parent->Thread) != NULL)
    {
        W32kDetachThreads(Window->Thread, Parent->Thread);
    }
}

VOID
W32kDetachExitingThread(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_ATTACH Attach;
    PW32K_THREAD *Group;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;
    ULONG Capacity;
    ULONG Removed = 0;
    ULONG Count;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Group = W32kAllocThreadList(&Capacity);
    Count = (Group != NULL) ? W32kCollectAttached(W32Thread, Group, Capacity) : 0;
    for (Link = W32kAttachments.Flink; Link != &W32kAttachments; Link = Next)
    {
        Next = Link->Flink;
        Attach = CONTAINING_RECORD(Link, W32K_ATTACH, Link);
        if (Attach->From != W32Thread && Attach->To != W32Thread)
            continue;
        RemoveEntryList(Link);
        ExFreePoolWithTag(Attach, W32K_TAG_ATTACH);
        W32kAttachmentCount--;
        Removed++;
    }
    if (Removed != 0 && Count > 1)
    {
        ASSERT(Group[0] == W32Thread);
        W32kSplitInputs(Group + 1, Count - 1);
    }
    /* FIXME: without memory the threads attached to an exiting thread stay on the queue they shared */
    if (Group != NULL)
        ExFreePoolWithTag(Group, W32K_TAG_ATTACH);
}

BOOL
APIENTRY
NtUserAttachThreadInput(
    _In_ DWORD IdAttach,
    _In_ DWORD IdAttachTo,
    _In_ BOOL Attach)
{
    PETHREAD Thread = NULL;
    PETHREAD ThreadTo = NULL;
    PW32K_THREAD From = NULL;
    PW32K_THREAD To = NULL;
    BOOL Result = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32kGetCurrentThread());
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    if (!NT_SUCCESS(W32kLookupSessionThread(IdAttach, &Thread)) ||
        !NT_SUCCESS(W32kLookupSessionThread(IdAttachTo, &ThreadTo)))
    {
        if (Thread != NULL)
            ObDereferenceObject(Thread);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    if (!PsIsThreadTerminating(Thread))
        From = PsGetThreadWin32Thread(Thread);
    if (!PsIsThreadTerminating(ThreadTo))
        To = PsGetThreadWin32Thread(ThreadTo);
    if (From == NULL || To == NULL || From == To || !NT_SUCCESS(W32kEnsureThreadState(From)) ||
        !NT_SUCCESS(W32kEnsureThreadState(To)) || W32kThreadQueue(From)->Exiting || W32kThreadQueue(To)->Exiting)
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    else if (From->Desktop != To->Desktop ||
             (Attach && (W32kIsLowerIntegrity(W32kGetCurrentThread(), From) || W32kIsLowerIntegrity(W32kGetCurrentThread(), To)) &&
              !W32kProcessHasUIAccess(PsGetCurrentProcess())))
        W32kSetLastError(ERROR_ACCESS_DENIED);
    else if (Attach)
        Result = W32kAttachThreads(From, To);
    else
        Result = W32kDetachThreads(From, To);
    W32kLeaveUser();

    ObDereferenceObject(ThreadTo);
    ObDereferenceObject(Thread);
    return Result;
}

/* FIXME: what a thread that waits for queue attaches waits for is not measured; the queue keeps the switch */
BOOL
APIENTRY
NtUserSetWaitForQueueAttach(
    _In_ BOOL Wait)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
        W32kThreadQueue(W32Thread)->WaitForQueueAttach = Wait != FALSE;
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* FIXME: the argument shape and what the merge settings select are not measured; a thread of the caller's process keeps the value */
BOOL
APIENTRY
NtUserSetThreadQueueMergeSetting(
    _In_ DWORD ThreadId,
    _In_ DWORD Setting)
{
    PETHREAD Thread = NULL;
    PW32K_THREAD Target = NULL;
    BOOL Result = FALSE;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kLookupSessionThread(ThreadId, &Thread)))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserExclusive();
    if (!PsIsThreadTerminating(Thread))
        Target = PsGetThreadWin32Thread(Thread);
    if (Target == NULL || !NT_SUCCESS(W32kEnsureThreadState(Target)))
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    else if (PsGetThreadProcess(Thread) != PsGetCurrentProcess())
        W32kSetLastError(ERROR_ACCESS_DENIED);
    else
    {
        W32kThreadQueue(Target)->QueueMergeSetting = Setting;
        Result = TRUE;
    }
    W32kLeaveUser();
    ObDereferenceObject(Thread);
    return Result;
}

/* FIXME: the argument shape and the input a blocked thread stops receiving are not measured; the queue keeps the switch */
BOOL
APIENTRY
NtUserSetThreadInputBlocked(
    _In_ DWORD ThreadId,
    _In_ BOOL Blocked)
{
    PETHREAD Thread = NULL;
    PW32K_THREAD Target = NULL;
    BOOL Result = FALSE;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kLookupSessionThread(ThreadId, &Thread)))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserExclusive();
    if (!PsIsThreadTerminating(Thread))
        Target = PsGetThreadWin32Thread(Thread);
    if (Target == NULL || !NT_SUCCESS(W32kEnsureThreadState(Target)))
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    else if (PsGetThreadProcess(Thread) != PsGetCurrentProcess())
        W32kSetLastError(ERROR_ACCESS_DENIED);
    else
    {
        W32kThreadQueue(Target)->InputBlocked = Blocked != FALSE;
        Result = TRUE;
    }
    W32kLeaveUser();
    ObDereferenceObject(Thread);
    return Result;
}

/* FIXME: the TSF event state bits are not measured; the calling thread's queue keeps them */
BOOL
APIENTRY
NtUserSetTSFEventState(
    _In_ DWORD State)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
        W32kThreadQueue(W32Thread)->TsfEventState = State;
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}
