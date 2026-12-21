/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Active, focus, capture and foreground windows of the input queues
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_ACTIVATE_MINIMIZED 0x20
#define W32K_TAG_FOREGROUND_GRANT 'fC3W'

/* CONSOLECONTROL and CONSOLESETFOREGROUND of the console host */
#define W32K_CONSOLE_CONTROL_SET_FOREGROUND 5

typedef struct _W32K_CONSOLE_SET_FOREGROUND
{
    HANDLE Process;
    BOOL Foreground;
} W32K_CONSOLE_SET_FOREGROUND;

typedef struct _W32K_FOREGROUND_GRANT
{
    LIST_ENTRY Link;
    HANDLE ProcessId;
    LONGLONG CreateTime;
    BOOLEAN Allowed;
} W32K_FOREGROUND_GRANT, *PW32K_FOREGROUND_GRANT;

#define W32K_LAUNCH_DEPTH 8

typedef struct _W32K_PROCESS_MARK
{
    HANDLE ProcessId;
    LONGLONG CreateTime;
} W32K_PROCESS_MARK, *PW32K_PROCESS_MARK;

typedef struct _W32K_FOREGROUND_SESSION
{
    LIST_ENTRY W32kConsoleForegroundGrants;
    LIST_ENTRY W32kLaunchForegroundGrants;
    W32K_PROCESS_MARK W32kAllowedForeground;
    BOOLEAN W32kAllowAnyForeground;
    W32K_PROCESS_MARK W32kLastInputProcess;
    W32K_PROCESS_MARK W32kForegroundLock;
    HWND W32kFallbackForeground;
} W32K_FOREGROUND_SESSION;

static
VOID
NTAPI
W32kInitializeForegroundSession(
    _Inout_ PVOID Part)
{
    W32K_FOREGROUND_SESSION *Session = Part;

    InitializeListHead(&Session->W32kConsoleForegroundGrants);
    InitializeListHead(&Session->W32kLaunchForegroundGrants);
}

W32K_DEFINE_SESSION_PART(W32kForegroundSession, W32K_FOREGROUND_SESSION, W32kInitializeForegroundSession);

#define W32kForegroundSessionOf() W32K_FULL_SESSION(W32kForegroundSession, W32K_FOREGROUND_SESSION)
#define W32kConsoleForegroundGrants (W32kForegroundSessionOf()->W32kConsoleForegroundGrants)
#define W32kLaunchForegroundGrants (W32kForegroundSessionOf()->W32kLaunchForegroundGrants)
#define W32kAllowedForeground (W32kForegroundSessionOf()->W32kAllowedForeground)
#define W32kAllowAnyForeground (W32kForegroundSessionOf()->W32kAllowAnyForeground)
#define W32kLastInputProcess (W32kForegroundSessionOf()->W32kLastInputProcess)
#define W32kForegroundLock (W32kForegroundSessionOf()->W32kForegroundLock)

BOOLEAN NTAPI PsIsProcessBeingDebugged(_In_ PEPROCESS Process);

static
VOID
W32kMarkProcess(
    _Out_ PW32K_PROCESS_MARK Mark,
    _In_opt_ PEPROCESS Process)
{
    Mark->ProcessId = (Process != NULL) ? PsGetProcessId(Process) : NULL;
    Mark->CreateTime = (Process != NULL) ? PsGetProcessCreateTimeQuadPart(Process) : 0;
}

static
BOOLEAN
W32kIsMarkedProcess(
    _In_ const W32K_PROCESS_MARK *Mark,
    _In_ PEPROCESS Process)
{
    return Mark->ProcessId != NULL && Mark->ProcessId == PsGetProcessId(Process) &&
           Mark->CreateTime == PsGetProcessCreateTimeQuadPart(Process);
}

VOID
W32kForegroundInputEvent(
    _In_ PW32K_THREAD Target,
    _In_ BOOLEAN AltKey)
{
    PEPROCESS Process;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Target != NULL);
    ASSERT(Target->Process != NULL);

    Process = Target->Process->Process;
    W32kMarkProcess(&W32kLastInputProcess, Process);
    if (!W32kIsMarkedProcess(&W32kAllowedForeground, Process))
        W32kMarkProcess(&W32kAllowedForeground, NULL);
    W32kAllowAnyForeground = FALSE;
    if (AltKey)
        W32kMarkProcess(&W32kForegroundLock, NULL);
}

PW32K_INPUT_QUEUE
W32kThreadInput(
    _In_opt_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;

    return (Queue != NULL) ? Queue->Input : NULL;
}

PW32K_INPUT_QUEUE
W32kWindowInput(
    _In_ PW32K_WINDOW Window)
{
    return W32kThreadInput(Window->Thread);
}

static
DWORD
W32kThreadId(
    _In_opt_ PW32K_THREAD W32Thread)
{
    return (W32Thread != NULL) ? HandleToUlong(PsGetThreadId(W32Thread->Thread)) : 0;
}

BOOLEAN
W32kWindowAlive(
    _In_opt_ PW32K_WINDOW Window)
{
    return Window != NULL && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED);
}

PW32K_WINDOW
W32kRootWindow(
    _In_ PW32K_WINDOW Window)
{
    while (Window->Parent != NULL && !(Window->Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
        Window = Window->Parent;
    return Window;
}

PW32K_WINDOW
W32kGetForegroundWindow(VOID)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();

    ASSERT(W32kIsUserLocked());
    return (Foreground != NULL) ? (PW32K_WINDOW)Foreground->Active : NULL;
}

static
PW32K_FOREGROUND_GRANT
W32kFindForegroundGrant(
    _In_ PLIST_ENTRY List,
    _In_ HANDLE ProcessId)
{
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
    {
        PW32K_FOREGROUND_GRANT Grant = CONTAINING_RECORD(Entry, W32K_FOREGROUND_GRANT, Link);

        if (Grant->ProcessId == ProcessId)
            return Grant;
    }
    return NULL;
}

static
BOOLEAN
W32kHasConsoleForeground(
    _In_ PEPROCESS Process)
{
    PW32K_FOREGROUND_GRANT Grant = W32kFindForegroundGrant(&W32kConsoleForegroundGrants, PsGetProcessId(Process));

    return Grant != NULL && Grant->CreateTime == PsGetProcessCreateTimeQuadPart(Process);
}

static
VOID
W32kPurgeForegroundGrants(
    _In_ PLIST_ENTRY List)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    PEPROCESS Process;
    BOOLEAN Live;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = List->Flink; Entry != List; Entry = Next)
    {
        PW32K_FOREGROUND_GRANT Grant = CONTAINING_RECORD(Entry, W32K_FOREGROUND_GRANT, Link);

        Next = Entry->Flink;
        Live = FALSE;
        if (NT_SUCCESS(PsLookupProcessByProcessId(Grant->ProcessId, &Process)))
        {
            Live = PsGetProcessCreateTimeQuadPart(Process) == Grant->CreateTime &&
                   PsGetProcessExitStatus(Process) == STATUS_PENDING;
            ObDereferenceObject(Process);
        }
        if (!Live)
        {
            RemoveEntryList(&Grant->Link);
            ExFreePoolWithTag(Grant, W32K_TAG_FOREGROUND_GRANT);
        }
    }
}

static
NTSTATUS
W32kSetConsoleForeground(
    _In_ PEPROCESS Process,
    _In_ BOOLEAN Foreground)
{
    PW32K_FOREGROUND_GRANT Grant;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kPurgeForegroundGrants(&W32kConsoleForegroundGrants);
    Grant = W32kFindForegroundGrant(&W32kConsoleForegroundGrants, PsGetProcessId(Process));
    if (!Foreground)
    {
        if (Grant != NULL)
        {
            RemoveEntryList(&Grant->Link);
            ExFreePoolWithTag(Grant, W32K_TAG_FOREGROUND_GRANT);
        }
        return STATUS_SUCCESS;
    }
    if (Grant == NULL)
    {
        Grant = ExAllocatePoolWithTag(PagedPool, sizeof(*Grant), W32K_TAG_FOREGROUND_GRANT);
        if (Grant == NULL)
            return STATUS_NO_MEMORY;
        Grant->ProcessId = PsGetProcessId(Process);
        Grant->Allowed = TRUE;
        InsertTailList(&W32kConsoleForegroundGrants, &Grant->Link);
    }
    Grant->CreateTime = PsGetProcessCreateTimeQuadPart(Process);
    return STATUS_SUCCESS;
}

static
PW32K_FOREGROUND_GRANT
W32kGetLaunchGrant(
    _In_ PEPROCESS Process,
    _In_ PEPROCESS ForegroundProcess,
    _In_ ULONG Depth);

static
BOOLEAN
W32kProcessHoldsForeground(
    _In_ PEPROCESS Process,
    _In_ PEPROCESS ForegroundProcess,
    _In_ ULONG Depth)
{
    PW32K_FOREGROUND_GRANT Grant;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Depth <= W32K_LAUNCH_DEPTH);

    if (Process == ForegroundProcess || W32kHasConsoleForeground(Process))
        return TRUE;
    if (Depth == W32K_LAUNCH_DEPTH)
        return FALSE;
    Grant = W32kGetLaunchGrant(Process, ForegroundProcess, Depth + 1);
    return Grant != NULL && Grant->Allowed;
}

static
PW32K_FOREGROUND_GRANT
W32kGetLaunchGrant(
    _In_ PEPROCESS Process,
    _In_ PEPROCESS ForegroundProcess,
    _In_ ULONG Depth)
{
    LONGLONG CreateTime = PsGetProcessCreateTimeQuadPart(Process);
    PW32K_FOREGROUND_GRANT Grant;
    BOOLEAN Allowed = FALSE;
    PEPROCESS Creator;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Depth <= W32K_LAUNCH_DEPTH);

    Grant = W32kFindForegroundGrant(&W32kLaunchForegroundGrants, PsGetProcessId(Process));
    if (Grant != NULL && Grant->CreateTime == CreateTime)
        return Grant;

    /* FIXME: Windows records the creator's right when the process is created (SetProcessLaunchForegroundPolicy); it is taken here when the process first asks */
    /* TODO: the launch right expires after the foreground lock time-out */
    if (NT_SUCCESS(PsLookupProcessByProcessId(PsGetProcessInheritedFromUniqueProcessId(Process), &Creator)))
    {
        if (PsGetProcessCreateTimeQuadPart(Creator) <= CreateTime && PsGetProcessExitStatus(Creator) == STATUS_PENDING)
            Allowed = W32kProcessHoldsForeground(Creator, ForegroundProcess, Depth);
        ObDereferenceObject(Creator);
    }

    W32kPurgeForegroundGrants(&W32kLaunchForegroundGrants);
    Grant = W32kFindForegroundGrant(&W32kLaunchForegroundGrants, PsGetProcessId(Process));
    if (Grant == NULL)
    {
        Grant = ExAllocatePoolWithTag(PagedPool, sizeof(*Grant), W32K_TAG_FOREGROUND_GRANT);
        if (Grant == NULL)
            return NULL;
        Grant->ProcessId = PsGetProcessId(Process);
        InsertTailList(&W32kLaunchForegroundGrants, &Grant->Link);
    }
    Grant->CreateTime = CreateTime;
    Grant->Allowed = Allowed;
    return Grant;
}

static
BOOLEAN
W32kMaySetForeground(
    _In_ PW32K_THREAD W32Thread,
    _In_ BOOLEAN Consume)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PW32K_FOREGROUND_GRANT Grant;
    PW32K_WINDOW Window;
    PEPROCESS Process;
    PEPROCESS ForegroundProcess;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread->Process != NULL);

    Process = W32Thread->Process->Process;
    if (Foreground == NULL || Foreground->Active == NULL)
        return TRUE;
    if (Foreground == W32kThreadInput(W32Thread))
        return TRUE;
    if (W32kHasConsoleForeground(Process))
        return TRUE;
    Window = (PW32K_WINDOW)Foreground->Active;
    if (Window->Thread == NULL)
        return TRUE;
    ForegroundProcess = Window->Thread->Process->Process;
    if (W32kIsMarkedProcess(&W32kForegroundLock, ForegroundProcess))
        return FALSE;
    /* No other process takes the foreground while the foreground thread runs a menu */
    if (W32kThreadInMenuLoop(Window->Thread))
        return FALSE;
    if (ForegroundProcess == Process)
        return TRUE;
    if (W32kAllowAnyForeground || W32kIsMarkedProcess(&W32kAllowedForeground, Process))
        return TRUE;
    if (W32kIsMarkedProcess(&W32kLastInputProcess, Process))
        return TRUE;
    if (PsIsProcessBeingDebugged(Process) || PsIsProcessBeingDebugged(ForegroundProcess))
        return TRUE;
    /* SPI_SETFOREGROUNDLOCKTIMEOUT: past this time after the last input any process may take the foreground */
    if (W32kGetTickCount() - W32kGetLastInputTime() >= W32kGetSystemParameterLocked(SPI_GETFOREGROUNDLOCKTIMEOUT))
        return TRUE;
    Grant = W32kGetLaunchGrant(Process, ForegroundProcess, 0);
    if (Grant != NULL && Grant->Allowed)
    {
        if (Consume)
            Grant->Allowed = FALSE;
        return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kCanSetForeground(
    _In_ PW32K_THREAD W32Thread)
{
    return W32kMaySetForeground(W32Thread, TRUE);
}

static
VOID
W32kSendActivateApp(
    _In_ PW32K_DESKTOP Desktop,
    _In_ PW32K_THREAD W32Thread,
    _In_ BOOLEAN Activate,
    _In_ DWORD OtherThreadId)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    W32K_POOL_LOCK HandlesLock;
    HWND *Handles;
    ULONG Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (Window == NULL || Window->Thread != W32Thread)
            continue;
        W32kThreadLock(Window, &Lock);
        W32kSendMessage(Window, WM_ACTIVATEAPP, Activate, OtherThreadId, FALSE);
        W32kThreadUnlock(&Lock);
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
}

static
HWND
W32kSetFocusWindowLocked(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Previous = (PW32K_WINDOW)Input->Focus;
    HWND PreviousHandle = W32kWindowHandle(Previous);
    W32K_THREAD_LOCK PreviousLock;
    W32K_THREAD_LOCK WindowLock;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window == NULL || W32kWindowInput(Window) == Input);

    if (Previous == Window)
        return PreviousHandle;

    if (Previous != NULL)
        W32kThreadLock(Previous, &PreviousLock);
    if (Window != NULL)
        W32kThreadLock(Window, &WindowLock);
    W32kSetQueueWindow(&Input->Focus, Window);

    if (W32kWindowAlive(Previous))
    {
        W32kSendMessage(Previous, WM_KILLFOCUS, (WPARAM)W32kWindowHandle(Window), 0, FALSE);
        if (W32kWindowAlive(Previous))
            W32kSendImeInternal(Previous, W32K_IME_INTERNAL_DEACTIVATE);
    }
    if (W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Focus == Window)
    {
        W32kSendImeInternal(Window, W32K_IME_INTERNAL_ACTIVATE);
        if (W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Focus == Window)
            W32kNotifyWinEvent(EVENT_OBJECT_FOCUS, Window, OBJID_CLIENT, 0);
        if (W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Focus == Window)
            W32kSendMessage(Window, WM_SETFOCUS, (WPARAM)PreviousHandle, 0, FALSE);
    }

    if (Window != NULL)
        W32kThreadUnlock(&WindowLock);
    if (Previous != NULL)
        W32kThreadUnlock(&PreviousLock);
    return PreviousHandle;
}

static
HWND
W32kSetFocusWindow(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PW32K_WINDOW Window)
{
    W32K_POOL_LOCK InputLock;
    HWND Previous;

    W32kLockInputQueue(Input, &InputLock);
    Previous = W32kSetFocusWindowLocked(Input, Window);
    W32kUnlockInputQueue(&InputLock);
    return Previous;
}

static
BOOLEAN
W32kCbtActivateAllowed(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Mouse)
{
    CBTACTIVATESTRUCT Activate;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kIsHooked(WH_CBT))
        return TRUE;
    Activate.fMouse = Mouse;
    Activate.hWndActive = W32kWindowHandle(Window);
    if (W32kCallHooks(WH_CBT, HCBT_ACTIVATE, (WPARAM)Activate.hWndActive, (LPARAM)&Activate, &Activate, sizeof(Activate),
                      NULL, 0) != 0)
        return FALSE;
    return W32kWindowAlive(Window);
}

static
BOOLEAN
W32kCbtSetFocusAllowed(
    _In_opt_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Previous)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kIsHooked(WH_CBT))
        return TRUE;
    return W32kCallHooks(WH_CBT, HCBT_SETFOCUS, (WPARAM)W32kWindowHandle(Window), (LPARAM)W32kWindowHandle(Previous), NULL,
                         0, NULL, 0) == 0;
}

/* GetLastActivePopup: the window and each of its owners remember the window activated last among them */
static
VOID
W32kRecordLastActivePopup(
    _In_opt_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Owner;
    HWND Handle;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL)
        return;
    Handle = W32kWindowHandle(Window);
    for (Owner = Window; Owner != NULL; Owner = Owner->Owner)
    {
        if (Owner->LastActivePopup == Handle)
            continue;
        Owner->LastActivePopup = Handle;
        W32kUpdateWindowView(Owner);
    }
}

static
BOOLEAN
W32kActivateInputLocked(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PW32K_WINDOW Window,
    _In_ BOOLEAN Mouse,
    _In_ BOOLEAN Focus,
    _In_ DWORD OtherThreadId,
    _Out_opt_ HWND *PreviousHandle)
{
    PW32K_WINDOW Previous = (PW32K_WINDOW)Input->Active;
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    W32K_THREAD_LOCK PreviousLock;
    W32K_THREAD_LOCK WindowLock;
    PW32K_THREAD OldThread;
    PW32K_THREAD NewThread;
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW Focused;
    HWND Handle = W32kWindowHandle(Window);
    HWND OldHandle;
    DWORD OldThreadId;
    DWORD NewThreadId;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window == NULL || W32kWindowInput(Window) == Input);
    ASSERT(Window == NULL || (Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD);

    if (Previous == Window)
    {
        if (PreviousHandle != NULL)
            *PreviousHandle = Handle;
        return TRUE;
    }

    if (Window != NULL)
        W32kThreadLock(Window, &WindowLock);
    if (Window != NULL && !W32kCbtActivateAllowed(Window, Mouse))
    {
        if (PreviousHandle != NULL)
            *PreviousHandle = W32kWindowHandle((PW32K_WINDOW)Input->Active);
        W32kThreadUnlock(&WindowLock);
        return FALSE;
    }
    Previous = (PW32K_WINDOW)Input->Active;
    if (Previous == Window)
    {
        if (PreviousHandle != NULL)
            *PreviousHandle = Handle;
        if (Window != NULL)
            W32kThreadUnlock(&WindowLock);
        return TRUE;
    }
    if (Previous != NULL)
        W32kThreadLock(Previous, &PreviousLock);

    if (W32kWindowAlive(Previous))
    {
        W32kSendMessage(Previous, WM_NCACTIVATE, FALSE, (LPARAM)Handle, FALSE);
        if (W32kWindowAlive(Previous))
            W32kSendMessage(Previous, WM_ACTIVATE,
                            MAKEWPARAM(WA_INACTIVE, (Previous->Style & WS_MINIMIZE) ? W32K_ACTIVATE_MINIMIZED : 0),
                            (LPARAM)Handle, FALSE);
    }
    if (Previous != NULL)
        W32kThreadUnlock(&PreviousLock);

    if (Window != NULL && !W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&WindowLock);
        return FALSE;
    }

    Previous = (PW32K_WINDOW)Input->Active;
    OldHandle = W32kWindowHandle(Previous);
    if (PreviousHandle != NULL)
        *PreviousHandle = OldHandle;
    if (Previous == Window)
    {
        if (Window != NULL)
            W32kThreadUnlock(&WindowLock);
        return TRUE;
    }
    OldThread = (Previous != NULL) ? Previous->Thread : NULL;
    NewThread = (Window != NULL) ? Window->Thread : NULL;
    OldThreadId = W32kThreadId(OldThread);
    NewThreadId = W32kThreadId(NewThread);
    Desktop = (W32Thread != NULL) ? W32Thread->Desktop : NULL;
    W32kSetQueueWindow(&Input->Active, Window);
    W32kRecordLastActivePopup(Window);
    W32kUpdateForegroundBoost();
    Previous = NULL;
    if (W32kWindowAlive(Window) && Window == W32kGetForegroundWindow())
    {
        W32kNotifyWinEvent(EVENT_SYSTEM_FOREGROUND, Window, OBJID_WINDOW, 0);
        if (W32kWindowAlive(Window) && W32kIsTaskWindow(Window))
            W32kShellNotifyActivated(Window);
    }

    /* TODO: WM_QUERYNEWPALETTE to the activated window and WM_PALETTEISCHANGING to the others */
    /* The system places the active window at the top of the Z order, before WM_ACTIVATEAPP */
    if (W32kWindowAlive(Window))
    {
        /* FIXME: Windows raises the activated window itself without SWP_NOACTIVATE */
        W32kSetWindowPos(Window, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    }
    if (OldThread != NewThread && Desktop != NULL)
    {
        if (OldThread != NULL)
            W32kSendActivateApp(Desktop, OldThread, FALSE, NewThread != NULL ? NewThreadId : OtherThreadId);
        if (NewThread != NULL)
            W32kSendActivateApp(Desktop, NewThread, TRUE, OldThread != NULL ? OldThreadId : OtherThreadId);
    }

    if (W32kWindowAlive(Window))
    {
        W32kSendMessage(Window, WM_NCACTIVATE, Window == W32kGetForegroundWindow(), (LPARAM)OldHandle, FALSE);
        if (W32kWindowAlive(Window))
            W32kSendMessage(Window, WM_ACTIVATE,
                            MAKEWPARAM(Mouse ? WA_CLICKACTIVE : WA_ACTIVE,
                                       (Window->Style & WS_MINIMIZE) ? W32K_ACTIVATE_MINIMIZED : 0),
                            (LPARAM)OldHandle, FALSE);
        if (W32kWindowAlive(Window) && Window == W32kGetForegroundWindow())
            W32kStopFlashOnForeground(Window);
    }

    if (Focus && (PW32K_WINDOW)Input->Active == Window)
    {
        Focused = (PW32K_WINDOW)Input->Focus;
        if ((Focused == NULL || Window == NULL || W32kRootWindow(Focused) != Window) &&
            W32kCbtSetFocusAllowed(Window, Focused) && (PW32K_WINDOW)Input->Active == Window)
            W32kSetFocusWindow(Input, Window);
    }

    if (Window != NULL)
        W32kThreadUnlock(&WindowLock);
    return TRUE;
}

static
BOOLEAN
W32kActivateLocked(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PW32K_WINDOW Window,
    _In_ BOOLEAN Mouse,
    _In_ BOOLEAN Focus,
    _In_ DWORD OtherThreadId,
    _Out_opt_ HWND *PreviousHandle)
{
    W32K_POOL_LOCK InputLock;
    BOOLEAN Result;

    W32kLockInputQueue(Input, &InputLock);
    Result = W32kActivateInputLocked(Input, Window, Mouse, Focus, OtherThreadId, PreviousHandle);
    W32kUnlockInputQueue(&InputLock);
    return Result;
}

static
BOOLEAN
W32kPostQueueEvent(
    _In_ PW32K_THREAD W32Thread,
    _In_ W32K_QUEUE_EVENT_TYPE Type,
    _In_opt_ HWND Window,
    _In_ DWORD OtherThreadId)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_QUEUE_EVENT Event;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Type == W32kQueueEventDeactivate || Window != NULL);
    ASSERT(Type != W32kQueueEventShowWindow);
    ASSERT(Type != W32kQueueEventSetWindowPos);

    if (Queue == NULL || Queue->Exiting)
        return FALSE;
    Event = ExAllocatePoolZero(PagedPool, sizeof(*Event), W32K_TAG_QUEUE_EVENT);
    if (Event == NULL)
        return FALSE;
    Event->Type = Type;
    Event->Window = Window;
    Event->OtherThreadId = OtherThreadId;
    InsertTailList(&Queue->Events, &Event->Link);
    W32kWakeQueue(Queue, W32K_QS_EVENT);
    return TRUE;
}

static
VOID
W32kDeactivateQueue(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_ DWORD OtherThreadId)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_WINDOW Active = (PW32K_WINDOW)Input->Active;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != W32kGetForegroundInputQueue());

    if (Active == NULL)
        return;
    if (W32Thread != NULL && W32kThreadInput(W32Thread) == Input)
        W32kActivateLocked(Input, NULL, FALSE, TRUE, OtherThreadId, NULL);
    else
        W32kPostQueueEvent(Active->Thread, W32kQueueEventDeactivate, NULL, OtherThreadId);
}

BOOLEAN
W32kPostQueueImeDestroy(
    _In_ PW32K_THREAD W32Thread,
    _In_ HWND ImeWindow)
{
    return W32kPostQueueEvent(W32Thread, W32kQueueEventDestroyImeWindow, ImeWindow, 0);
}

VOID
W32kProcessQueueEvents(
    _Inout_ PW32K_QUEUE Queue)
{
    W32K_THREAD_LOCK Lock;
    PW32K_INPUT_QUEUE Input;
    PW32K_QUEUE_EVENT Event;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    while (!IsListEmpty(&Queue->Events))
    {
        Input = Queue->Input;
        ASSERT(Input != NULL);
        Event = CONTAINING_RECORD(RemoveHeadList(&Queue->Events), W32K_QUEUE_EVENT, Link);
        if (Event->Type == W32kQueueEventDeactivate)
        {
            if (Input != W32kGetForegroundInputQueue() && Input->Active != NULL)
                W32kActivateLocked(Input, NULL, FALSE, TRUE, Event->OtherThreadId, NULL);
        }
        else if (Event->Type == W32kQueueEventDestroyImeWindow)
        {
            W32kDestroyQueueImeWindow(Queue, Event->Window);
        }
        else if (Event->Type == W32kQueueEventSetWindowPos)
        {
            Window = W32kValidateWindow(Event->Window);
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread &&
                !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
            {
                W32kThreadLock(Window, &Lock);
                W32kSetWindowPos(Window, Event->Position.hwndInsertAfter, Event->Position.x, Event->Position.y,
                                 Event->Position.cx, Event->Position.cy, Event->Position.flags & ~SWP_ASYNCWINDOWPOS);
                W32kThreadUnlock(&Lock);
            }
        }
        else if (Event->Type == W32kQueueEventActivateShown)
        {
            Window = W32kValidateWindow(Event->Window);
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread && (Window->Style & WS_VISIBLE) &&
                (Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD)
            {
                W32kThreadLock(Window, &Lock);
                W32kActivateShownWindow(Window);
                W32kThreadUnlock(&Lock);
            }
        }
        else if (Event->Type == W32kQueueEventShowWindow)
        {
            Window = W32kValidateWindow(Event->Window);
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread &&
                !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
            {
                W32kThreadLock(Window, &Lock);
                W32kShowWindow(Window, Event->ShowCommand);
                W32kThreadUnlock(&Lock);
            }
        }
        else
        {
            ASSERT(Event->Type == W32kQueueEventActivate);
            Window = W32kValidateWindow(Event->Window);
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread && W32kWindowInput(Window) == Input &&
                Input == W32kGetForegroundInputQueue() && (Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD)
                W32kActivateLocked(Input, Window, FALSE, TRUE, Event->OtherThreadId, NULL);
        }
        ExFreePoolWithTag(Event, W32K_TAG_QUEUE_EVENT);
    }
    Queue->WakeBits &= ~W32K_QS_EVENT;
}

VOID
W32kFreeQueueEvents(
    _Inout_ PW32K_QUEUE Queue)
{
    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&Queue->Events))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Queue->Events), W32K_QUEUE_EVENT, Link),
                          W32K_TAG_QUEUE_EVENT);
    Queue->WakeBits &= ~W32K_QS_EVENT;
}

static
BOOLEAN
W32kSetForegroundOtherQueue(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);
    PW32K_INPUT_QUEUE Previous = W32kGetForegroundInputQueue();
    DWORD PreviousThreadId = 0;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);
    ASSERT(W32kWindowAlive(Window));
    ASSERT((Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD);

    if (Previous != NULL && Previous != Input && Previous->Active != NULL)
        PreviousThreadId = W32kThreadId(((PW32K_WINDOW)Previous->Active)->Thread);
    W32kSetForegroundInputQueue(Input);
    W32kUpdateForegroundBoost();
    if (Previous != NULL && Previous != Input)
        W32kDeactivateQueue(Previous, W32kThreadId(Window->Thread));
    if (!W32kWindowAlive(Window))
        return FALSE;
    return W32kPostQueueEvent(Window->Thread, W32kQueueEventActivate, W32kWindowHandle(Window), PreviousThreadId);
}

static
BOOLEAN
W32kSetForegroundLocked(
    _In_ PW32K_THREAD W32Thread,
    _In_opt_ PW32K_WINDOW Window,
    _In_ BOOLEAN Mouse)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);
    PW32K_INPUT_QUEUE Previous = W32kGetForegroundInputQueue();
    DWORD PreviousThreadId = 0;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);
    ASSERT(Window == NULL || W32kWindowInput(Window) == Input);

    if (Previous != Input && Previous != NULL && Previous->Active != NULL)
        PreviousThreadId = W32kThreadId(((PW32K_WINDOW)Previous->Active)->Thread);
    if (Mouse)
        W32kMarkProcess(&W32kForegroundLock, NULL);
    W32kSetForegroundInputQueue(Window != NULL ? Input : NULL);
    W32kUpdateForegroundBoost();
    if (Previous != Input && Previous != NULL)
        W32kDeactivateQueue(Previous, W32kThreadId(W32Thread));
    return W32kActivateLocked(Input, Window, Mouse, TRUE, PreviousThreadId, NULL);
}

/* A window that may not take the foreground has its taskbar button flashed instead */
static
VOID
W32kFlashRefusedForeground(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Root = W32kRootWindow(Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Root != NULL)
        W32kFlashTaskButton(Root);
}

static
BOOLEAN
W32kActivateTopLevel(
    _In_ PW32K_THREAD W32Thread,
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Mouse)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);

    if (W32kCanSetForeground(W32Thread))
        return W32kSetForegroundLocked(W32Thread, Window, Mouse);
    W32kFlashRefusedForeground(Window);
    return W32kActivateLocked(Input, Window, Mouse, TRUE, 0, NULL);
}

static
BOOLEAN
W32kCanActivate(
    _In_opt_ PW32K_WINDOW Window)
{
    if (!W32kWindowAlive(Window))
        return FALSE;
    if (!(Window->Style & WS_VISIBLE))
        return FALSE;
    if ((Window->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
        return FALSE;
    if (Window->Style & WS_MINIMIZE)
        return FALSE;
    return !(Window->Style & WS_DISABLED);
}

static
PW32K_WINDOW
W32kFindWindowToActivate(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Desktop;
    PW32K_WINDOW Other;
    PLIST_ENTRY Entry;

    if ((Window->Style & WS_POPUP) && Window->Owner != NULL)
    {
        Other = W32kRootWindow(Window->Owner);
        if (W32kCanActivate(Other))
            return Other;
    }
    if (Window->Parent == NULL)
        return NULL;
    for (Entry = Window->SiblingLink.Flink; Entry != &Window->Parent->Children; Entry = Entry->Flink)
    {
        Other = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (W32kCanActivate(Other))
            return Other;
    }
    Desktop = W32kGetDesktopWindow(Window->Desktop);
    if (Desktop == NULL)
        return NULL;
    for (Entry = Desktop->Children.Flink; Entry != &Desktop->Children; Entry = Entry->Flink)
    {
        Other = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Other == Window)
            break;
        if (W32kCanActivate(Other))
            return Other;
    }
    return NULL;
}

VOID
W32kActivateOtherWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);
    PW32K_WINDOW Foreground;
    PW32K_WINDOW Other;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || (PW32K_WINDOW)Input->Active != Window)
        return;
    Other = W32kFindWindowToActivate(Window);
    Foreground = W32kGetForegroundWindow();
    if (Other != NULL && W32kWindowInput(Other) != Input)
    {
        /* The foreground the window held passes to the other queue; otherwise only this queue goes inactive */
        if (Foreground == NULL || Foreground == Window)
        {
            W32kSetForegroundOtherQueue(Other);
            if ((PW32K_WINDOW)Input->Active == Window)
                W32kActivateLocked(Input, NULL, FALSE, TRUE, 0, NULL);
            return;
        }
        Other = NULL;
    }
    if (Foreground == NULL || Foreground == Window)
        W32kSetForegroundLocked(W32Thread, Other, FALSE);
    else
        W32kActivateLocked(Input, Other, FALSE, TRUE, 0, NULL);
}

VOID
W32kActivateShownWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD);

    if (Window->Thread == NULL || (Window->Style & WS_MINIMIZE))
        return;
    /* The thread of another input queue activates the window itself, with its own foreground rights */
    if (W32Thread == NULL || W32kWindowInput(Window) != W32kThreadInput(W32Thread))
    {
        W32kPostQueueEvent(Window->Thread, W32kQueueEventActivateShown, W32kWindowHandle(Window), 0);
        return;
    }
    W32kActivateTopLevel(W32Thread, Window, FALSE);
}

BOOLEAN
W32kPostShowWindowEvent(
    _In_ PW32K_WINDOW Window,
    _In_ INT Command)
{
    PW32K_QUEUE Queue;
    PW32K_QUEUE_EVENT Event;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || Window->Thread == NULL)
        return FALSE;
    Queue = W32kThreadQueue(Window->Thread);
    if (Queue == NULL || Queue->Exiting)
        return FALSE;
    Event = ExAllocatePoolZero(PagedPool, sizeof(*Event), W32K_TAG_QUEUE_EVENT);
    if (Event == NULL)
        return FALSE;
    Event->Type = W32kQueueEventShowWindow;
    Event->Window = W32kWindowHandle(Window);
    Event->ShowCommand = Command;
    InsertTailList(&Queue->Events, &Event->Link);
    W32kWakeQueue(Queue, W32K_QS_EVENT);
    return TRUE;
}

BOOLEAN
W32kPostWindowPosEvent(
    _In_ PW32K_WINDOW Window,
    _In_ const WINDOWPOS *Position)
{
    PW32K_QUEUE Queue;
    PW32K_QUEUE_EVENT Event;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Position->hwnd == W32kWindowHandle(Window));

    if (!W32kWindowAlive(Window) || Window->Thread == NULL)
        return FALSE;
    Queue = W32kThreadQueue(Window->Thread);
    if (Queue == NULL || Queue->Exiting)
        return FALSE;
    Event = ExAllocatePoolZero(PagedPool, sizeof(*Event), W32K_TAG_QUEUE_EVENT);
    if (Event == NULL)
        return FALSE;
    Event->Type = W32kQueueEventSetWindowPos;
    Event->Window = Position->hwnd;
    Event->Position = *Position;
    InsertTailList(&Queue->Events, &Event->Link);
    W32kWakeQueue(Queue, W32K_QS_EVENT);
    return TRUE;
}

BOOLEAN
W32kSetForegroundWindowLocked(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Mouse)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || (Window->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
        return FALSE;
    if (W32Thread == NULL || W32kThreadInput(W32Thread) == NULL)
        return FALSE;
    if (W32kWindowInput(Window) != W32kThreadInput(W32Thread))
        return W32kCanSetForeground(W32Thread) && W32kSetForegroundOtherQueue(Window);
    return W32kActivateTopLevel(W32Thread, Window, Mouse);
}

static
VOID
W32kRevertInputFocus(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Parent;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if ((PW32K_WINDOW)Input->Active == Window)
        W32kActivateOtherWindow(Window);
    if ((PW32K_WINDOW)Input->Focus != Window)
        return;
    Parent = Window->Parent;
    if (Parent != NULL && (Parent->Flags & W32K_WINDOW_DESKTOP))
        Parent = NULL;
    W32kSetFocus(Parent);
}

VOID
W32kRevertFocus(
    _In_ PW32K_WINDOW Window)
{
    W32K_POOL_LOCK InputLock;
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || Input != W32kThreadInput(W32kGetCurrentThread()))
        return;
    W32kLockInputQueue(Input, &InputLock);
    W32kRevertInputFocus(Input, Window);
    W32kUnlockInputQueue(&InputLock);
}

VOID
W32kReleaseWindowInput(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL)
        return;
    if ((PW32K_WINDOW)Input->Active == Window)
        W32kSetQueueWindow(&Input->Active, NULL);
    if ((PW32K_WINDOW)Input->Focus == Window)
        W32kSetQueueWindow(&Input->Focus, NULL);
    if ((PW32K_WINDOW)Input->Capture == Window)
        W32kSetQueueWindow(&Input->Capture, NULL);
    if ((PW32K_WINDOW)Input->MenuOwner == Window)
        W32kSetQueueWindow(&Input->MenuOwner, NULL);
    if ((PW32K_WINDOW)Input->MoveSize == Window)
        W32kSetQueueWindow(&Input->MoveSize, NULL);
    if ((PW32K_WINDOW)Input->Caret.Window == Window)
        W32kResetQueueCaret(Input);
}

static
HWND
W32kSetInputFocus(
    _In_ PW32K_THREAD W32Thread,
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Top;
    PW32K_WINDOW Parent;
    PW32K_WINDOW Active;
    HWND Previous;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);

    Previous = W32kWindowHandle((PW32K_WINDOW)Input->Focus);
    if (Window == NULL)
    {
        if (Previous == NULL)
            return NULL;
        if (!W32kCbtSetFocusAllowed(NULL, (PW32K_WINDOW)Input->Focus))
            return NULL;
        return W32kSetFocusWindow(Input, NULL);
    }

    if ((PW32K_WINDOW)Input->Focus == Window)
        return Previous;
    if ((Window->Flags & W32K_WINDOW_DESKTOP) || W32kWindowInput(Window) != Input)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    Top = Window;
    for (;;)
    {
        if (Top->Style & (WS_MINIMIZE | WS_DISABLED))
            return NULL;
        if (!(Top->Style & WS_CHILD))
            break;
        Parent = Top->Parent;
        if (Parent == NULL || (Parent->Flags & W32K_WINDOW_DESKTOP))
        {
            if ((Top->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
                return NULL;
            break;
        }
        if (Parent->Flags & W32K_WINDOW_MESSAGE)
            return NULL;
        Top = Parent;
    }

    W32kThreadLock(Window, &Lock);
    if (!W32kCbtSetFocusAllowed(Window, (PW32K_WINDOW)Input->Focus) || !W32kWindowAlive(Window) ||
        W32kWindowInput(Window) != Input)
    {
        W32kThreadUnlock(&Lock);
        return NULL;
    }
    Active = (PW32K_WINDOW)Input->Active;
    if (Active == NULL && !W32kActivateTopLevel(W32Thread, Top, FALSE))
    {
        W32kThreadUnlock(&Lock);
        return NULL;
    }
    if (Top != (PW32K_WINDOW)Input->Active &&
        (!W32kActivateLocked(Input, Top, FALSE, FALSE, 0, NULL) || Top != (PW32K_WINDOW)Input->Active))
    {
        W32kThreadUnlock(&Lock);
        return NULL;
    }
    if (!W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&Lock);
        return NULL;
    }
    Previous = W32kSetFocusWindow(Input, Window);
    W32kThreadUnlock(&Lock);
    return Previous;
}

HWND
W32kSetFocus(
    _In_opt_ PW32K_WINDOW Window)
{
    W32K_POOL_LOCK InputLock;
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);
    HWND Previous;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);

    W32kLockInputQueue(Input, &InputLock);
    Previous = W32kSetInputFocus(W32Thread, Input, Window);
    W32kUnlockInputQueue(&InputLock);
    return Previous;
}

HWND
W32kSetCaptureModeLocked(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PW32K_WINDOW Window,
    _In_ ULONG Mode)
{
    PW32K_WINDOW Previous = (PW32K_WINDOW)Input->Capture;
    HWND PreviousHandle = W32kWindowHandle(Previous);
    HWND Handle = W32kWindowHandle(Window);
    W32K_THREAD_LOCK WindowLock;
    W32K_THREAD_LOCK Lock;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window == NULL || W32kWindowInput(Window) == Input);
    ASSERT((Mode & ~(GUI_INMENUMODE | GUI_INMOVESIZE)) == 0);
    ASSERT(Input->MenuOwner == NULL || Input->MenuOwner == Input->Capture);
    ASSERT(Input->MoveSize == NULL || Input->MoveSize == Input->Capture);

    if (Input->MenuOwner != NULL && !(Mode & GUI_INMENUMODE))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    if (Previous != NULL)
        W32kThreadLock(Previous, &Lock);
    if (Window != NULL)
        W32kThreadLock(Window, &WindowLock);
    W32kSetQueueWindow(&Input->Capture, Window);
    W32kSetQueueWindow(&Input->MenuOwner, (Mode & GUI_INMENUMODE) ? Window : NULL);
    W32kSetQueueWindow(&Input->MoveSize, (Mode & GUI_INMOVESIZE) ? Window : NULL);
    if (W32kWindowAlive(Previous))
        W32kNotifyWinEvent(EVENT_SYSTEM_CAPTUREEND, Previous, OBJID_WINDOW, 0);
    if (W32kWindowAlive(Window))
        W32kNotifyWinEvent(EVENT_SYSTEM_CAPTURESTART, Window, OBJID_WINDOW, 0);
    if (W32kWindowAlive(Previous))
        W32kSendMessage(Previous, WM_CAPTURECHANGED, 0, (LPARAM)Handle, FALSE);
    if (Window != NULL)
        W32kThreadUnlock(&WindowLock);
    if (Previous != NULL)
        W32kThreadUnlock(&Lock);
    return PreviousHandle;
}

HWND
W32kSetCaptureLocked(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_opt_ PW32K_WINDOW Window)
{
    return W32kSetCaptureModeLocked(Input, Window, 0);
}

static
PW32K_INPUT_QUEUE
W32kEnterCurrentInput(
    _Out_ PW32K_THREAD *W32Thread)
{
    *W32Thread = W32kGetCurrentThread();
    if (*W32Thread == NULL)
        return NULL;
    W32kEnterUserExclusive();
    if (!NT_SUCCESS(W32kEnsureThreadState(*W32Thread)))
    {
        W32kLeaveUser();
        return NULL;
    }
    ASSERT(W32kThreadInput(*W32Thread) != NULL);
    return W32kThreadInput(*W32Thread);
}

HWND
APIENTRY
NtUserSetFocus(
    _In_opt_ HWND Handle)
{
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window = NULL;
    HWND Previous = NULL;

    PAGED_CODE();

    if (W32kEnterCurrentInput(&W32Thread) == NULL)
        return NULL;
    if (Handle != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return NULL;
        }
    }
    Previous = W32kSetFocus(Window);
    W32kLeaveUser();
    return Previous;
}

BOOL
NTAPI
NtUserEnableWindow(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;
    BOOL WasDisabled;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    if (Enable)
    {
        WasDisabled = (Window->Style & WS_DISABLED) != 0;
        if (WasDisabled)
        {
            Window->Style &= ~WS_DISABLED;
            W32kUpdateWindowView(Window);
            W32kNotifyWinEvent(EVENT_OBJECT_STATECHANGE, Window, OBJID_WINDOW, 0);
            if (W32kWindowAlive(Window))
                W32kSendMessage(Window, WM_ENABLE, TRUE, 0, FALSE);
        }
    }
    else
    {
        W32kSendMessage(Window, WM_CANCELMODE, 0, 0, FALSE);
        WasDisabled = (Window->Style & WS_DISABLED) != 0;
        if (!WasDisabled && W32kWindowAlive(Window))
        {
            Window->Style |= WS_DISABLED;
            W32kUpdateWindowView(Window);
            W32kNotifyWinEvent(EVENT_OBJECT_STATECHANGE, Window, OBJID_WINDOW, 0);
            Input = W32kThreadInput(W32kGetCurrentThread());
            if (Input != NULL && (PW32K_WINDOW)Input->Focus == Window)
                W32kSetFocus(NULL);
            if (W32kWindowAlive(Window))
                W32kSendMessage(Window, WM_ENABLE, FALSE, 0, FALSE);
        }
    }
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return WasDisabled;
}

BOOLEAN
W32kActivateForMouse(
    _In_ PW32K_WINDOW Top)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kWindowAlive(Top));
    ASSERT((Top->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD);

    if (W32Thread == NULL || W32kThreadInput(W32Thread) == NULL)
        return TRUE;
    Input = W32kWindowInput(Top);
    if (Input == NULL)
        return TRUE;
    if (!W32kCanActivate(Top))
        return FALSE;
    if (Input != W32kThreadInput(W32Thread))
        return W32kSetForegroundOtherQueue(Top);
    return W32kSetForegroundLocked(W32Thread, Top, TRUE);
}

HWND
APIENTRY
NtUserSetActiveWindow(
    _In_opt_ HWND Handle)
{
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;
    HWND Previous = NULL;

    PAGED_CODE();

    if (Handle == NULL)
        return NULL;
    Input = W32kEnterCurrentInput(&W32Thread);
    if (Input == NULL)
        return NULL;
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if ((Window->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
        Previous = W32kWindowHandle((PW32K_WINDOW)Input->Active);
    else if (W32kWindowInput(Window) == Input)
        W32kActivateLocked(Input, Window, FALSE, TRUE, 0, &Previous);
    W32kLeaveUser();
    return Previous;
}

BOOL
APIENTRY
NtUserSetForegroundWindow(
    _In_ HWND Handle)
{
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;
    BOOL Result = FALSE;

    PAGED_CODE();

    if (W32kEnterCurrentInput(&W32Thread) == NULL)
        return FALSE;
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (!W32kCanSetForeground(W32Thread))
    {
        W32kFlashRefusedForeground(Window);
        W32kLeaveUser();
        return FALSE;
    }
    if (W32kWindowInput(Window) == W32kThreadInput(W32Thread))
    {
        if ((Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD)
            Result = W32kSetForegroundLocked(W32Thread, Window, FALSE);
    }
    else if ((Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD)
    {
        Result = W32kSetForegroundOtherQueue(Window);
    }
    W32kLeaveUser();
    return Result;
}

/* FIXME: what the application form changes in the foreground rules is not measured; SetForegroundWindow's rules apply */
BOOL
APIENTRY
NtUserSetForegroundWindowForApplication(
    _In_ HWND Handle)
{
    PAGED_CODE();
    return NtUserSetForegroundWindow(Handle);
}

/* FIXME: the broker rights that let a broker hand the foreground over are not measured; SetForegroundWindow's rules apply */
BOOL
APIENTRY
NtUserSetBrokeredForeground(
    _In_ HWND Handle)
{
    PAGED_CODE();
    return NtUserSetForegroundWindow(Handle);
}

/* FIXME: the argument is not measured: a process id stands in, and the rules of SetForegroundWindow for the calling thread answer */
BOOL
APIENTRY
NtUserCanBrokerForceForeground(
    _In_ DWORD ProcessId)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    BOOLEAN Result;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(ProcessId);
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Result = W32kMaySetForeground(W32Thread, FALSE);
    W32kLeaveUser();
    return Result;
}

/* TODO: the fallback window takes the foreground when the foreground window goes away; it is only kept */
/* FIXME: the arguments are not measured: the window and whether it is set or cleared stand in */
BOOL
APIENTRY
NtUserSetFallbackForeground(
    _In_opt_ HWND Handle,
    _In_ BOOL Set)
{
    W32K_FOREGROUND_SESSION *Session;
    PW32K_WINDOW Window = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (Handle != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
    }
    Session = W32kForegroundSessionOf();
    if (Set && Window != NULL)
        Session->W32kFallbackForeground = Handle;
    else if (Handle == NULL || Session->W32kFallbackForeground == Handle)
        Session->W32kFallbackForeground = NULL;
    W32kLeaveUser();
    return TRUE;
}

HWND
APIENTRY
NtUserGetForegroundWindow(VOID)
{
    HWND Handle;

    PAGED_CODE();

    W32kEnterUserShared();
    Handle = W32kWindowHandle(W32kGetForegroundWindow());
    W32kLeaveUser();
    return Handle;
}

HWND
APIENTRY
NtUserSetCapture(
    _In_opt_ HWND Handle)
{
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window = NULL;
    HWND Previous = NULL;

    PAGED_CODE();

    Input = W32kEnterCurrentInput(&W32Thread);
    if (Input == NULL)
        return NULL;
    if (Handle != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return NULL;
        }
    }
    if (Window == NULL || W32kWindowInput(Window) == Input)
        Previous = W32kSetCaptureLocked(Input, Window);
    W32kLeaveUser();
    return Previous;
}

BOOL
APIENTRY
NtUserReleaseCapture(VOID)
{
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    BOOL Result = TRUE;

    PAGED_CODE();

    Input = W32kEnterCurrentInput(&W32Thread);
    if (Input == NULL)
        return FALSE;
    if (Input->MenuOwner != NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        Result = FALSE;
    }
    else if (Input->Capture != NULL)
    {
        W32kSetCaptureLocked(Input, NULL);
    }
    W32kLeaveUser();
    return Result;
}

static
ULONG
W32kReadReceiveFlags(VOID)
{
    PTEB Teb = PsGetCurrentThreadTeb();
    ULONG Flags = 0;

    if (Teb == NULL || PsIsSystemThread(PsGetCurrentThread()))
        return 0;
    _SEH2_TRY
    {
        Flags = ((PW32K_THREAD_INFO)Teb->Win32ClientInfo)->ReceiveFlags;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Flags = 0;
    }
    _SEH2_END;
    return Flags;
}

ULONG_PTR
APIENTRY
NtUserGetThreadState(
    _In_ ULONG Class)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input;
    PW32K_QUEUE Queue;
    ULONG_PTR Result = 0;

    PAGED_CODE();

    if (Class == W32kThreadStateInSendMessage)
        return W32kReadReceiveFlags();
    if (W32Thread == NULL)
        return 0;
    if (Class == W32kThreadStateDefaultInputContext)
    {
        W32kEnterUserExclusive();
        if (NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
            Result = (ULONG_PTR)W32kDefaultInputContext(W32Thread);
        W32kLeaveUser();
        return Result;
    }

    W32kEnterUserShared();
    Queue = W32kThreadQueue(W32Thread);
    Input = (Queue != NULL) ? Queue->Input : NULL;
    switch (Class)
    {
        case W32kThreadStateFocusWindow:
            Result = (ULONG_PTR)W32kWindowHandle(Input != NULL ? (PW32K_WINDOW)Input->Focus : NULL);
            break;
        case W32kThreadStateActiveWindow:
            Result = (ULONG_PTR)W32kWindowHandle(Input != NULL ? (PW32K_WINDOW)Input->Active : NULL);
            break;
        case W32kThreadStateCaptureWindow:
            Result = (ULONG_PTR)W32kWindowHandle(Input != NULL ? (PW32K_WINDOW)Input->Capture : NULL);
            break;
        case W32kThreadStateDefaultImeWindow:
            Result = (ULONG_PTR)W32kDefaultImeWindow(W32Thread);
            break;
        case W32kThreadStateInputState:
            Result = (Queue != NULL) && (Queue->WakeBits & (QS_KEY | QS_MOUSEBUTTON)) != 0;
            break;
        case W32kThreadStateCursor:
            Result = (ULONG_PTR)((Input != NULL && Input->Cursor != NULL) ? Input->Cursor->Handle : NULL);
            break;
        case W32kThreadStateExtraInfo:
            Result = (Queue != NULL) ? (ULONG_PTR)Queue->MessageExtra : 0;
            break;
        case W32kThreadStateMessageTime:
            Result = (Queue != NULL) ? Queue->MessageTime : 0;
            break;
        case W32kThreadStateIsForeground:
            Result = (Input != NULL && Input == W32kGetForegroundInputQueue());
            break;
        default:
            break;
    }
    W32kLeaveUser();
    return Result;
}

BOOL
APIENTRY
NtUserGetGUIThreadInfo(
    _In_ DWORD ThreadId,
    _Inout_ PGUITHREADINFO UserInfo)
{
    PW32K_INPUT_QUEUE Input = NULL;
    PW32K_THREAD W32Thread;
    GUITHREADINFO Info;
    PETHREAD Thread = NULL;
    NTSTATUS Status;
    DWORD Size = 0;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(DWORD));
        Size = UserInfo->cbSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_NOACCESS);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Size != sizeof(Info))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (ThreadId != 0)
    {
        Status = W32kLookupSessionThread(ThreadId, &Thread);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    W32kEnterUserShared();
    if (Thread != NULL)
    {
        W32Thread = PsIsThreadTerminating(Thread) ? NULL : PsGetThreadWin32Thread(Thread);
        Input = W32kThreadInput(W32Thread);
        if (Input == NULL)
        {
            W32kLeaveUser();
            ObDereferenceObject(Thread);
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }
    else
    {
        Input = W32kGetForegroundInputQueue();
    }

    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    if (Input != NULL)
    {
        Info.hwndActive = W32kWindowHandle((PW32K_WINDOW)Input->Active);
        Info.hwndFocus = W32kWindowHandle((PW32K_WINDOW)Input->Focus);
        Info.hwndCapture = W32kWindowHandle((PW32K_WINDOW)Input->Capture);
        Info.hwndMenuOwner = W32kWindowHandle((PW32K_WINDOW)Input->MenuOwner);
        Info.hwndMoveSize = W32kWindowHandle((PW32K_WINDOW)Input->MoveSize);
        if (Input->MenuOwner != NULL)
            Info.flags |= GUI_INMENUMODE | W32kThreadMenuModes(((PW32K_WINDOW)Input->MenuOwner)->Thread);
        if (Input->MoveSize != NULL)
            Info.flags |= GUI_INMOVESIZE;
        /* TODO: whether a drop-down menu of the menu bar sets GUI_POPUPMENUMODE too */
        if (Input->Caret.Window != NULL)
        {
            Info.hwndCaret = W32kWindowHandle((PW32K_WINDOW)Input->Caret.Window);
            Info.rcCaret = Input->Caret.Rect;
            if (Input->Caret.Hide == 0)
                Info.flags |= GUI_CARETBLINKING;
        }
    }
    W32kLeaveUser();
    if (Thread != NULL)
        ObDereferenceObject(Thread);

    _SEH2_TRY
    {
        RtlCopyMemory(UserInfo, &Info, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_NOACCESS);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

NTSTATUS
APIENTRY
NtUserConsoleControl(
    _In_ ULONG Command,
    _In_reads_bytes_(Length) PVOID Information,
    _In_ ULONG Length)
{
    W32K_CONSOLE_SET_FOREGROUND Captured;
    PEPROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();

    if (Command != W32K_CONSOLE_CONTROL_SET_FOREGROUND)
    {
        /* TODO: ConsoleNotifyConsoleApplication, ConsoleSetCaretInfo, ConsoleSetWindowOwner and ConsoleEndTask */
        return STATUS_NOT_IMPLEMENTED;
    }
    if (Length != sizeof(Captured))
        return STATUS_INFO_LENGTH_MISMATCH;
    _SEH2_TRY
    {
        ProbeForRead(Information, sizeof(Captured), sizeof(ULONG));
        RtlCopyMemory(&Captured, Information, sizeof(Captured));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    /* FIXME: any process may grant itself the right; only a console host should be able to */
    Status = ObReferenceObjectByHandle(Captured.Process, PROCESS_SET_INFORMATION, *PsProcessType, UserMode,
                                       (PVOID *)&Process, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    W32kEnterUserExclusive();
    Status = W32kSetConsoleForeground(Process, Captured.Foreground != FALSE);
    W32kLeaveUser();
    ObDereferenceObject(Process);
    return Status;
}

BOOL
APIENTRY
NtUserAllowSetForegroundWindow(
    _In_ DWORD ProcessId)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PEPROCESS Process = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (ProcessId != ASFW_ANY)
    {
        Status = PsLookupProcessByProcessId(UlongToHandle(ProcessId), &Process);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }
    W32kEnterUserExclusive();
    if (!W32kMaySetForeground(W32Thread, FALSE))
    {
        W32kLeaveUser();
        if (Process != NULL)
            ObDereferenceObject(Process);
        /* FIXME: the last error of a refused grant is not measured yet; ERROR_ACCESS_DENIED stands in */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kAllowAnyForeground = (Process == NULL);
    W32kMarkProcess(&W32kAllowedForeground, Process);
    W32kLeaveUser();
    if (Process != NULL)
        ObDereferenceObject(Process);
    return TRUE;
}

BOOL
APIENTRY
NtUserLockSetForegroundWindow(
    _In_ UINT LockCode)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_WINDOW Foreground;
    BOOL Result = FALSE;

    PAGED_CODE();
    if (LockCode != LSFW_LOCK && LockCode != LSFW_UNLOCK)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Foreground = W32kGetForegroundWindow();
    if (Foreground != NULL && Foreground->Thread != NULL && Foreground->Thread->Process == W32Thread->Process)
    {
        W32kMarkProcess(&W32kForegroundLock, LockCode == LSFW_LOCK ? W32Thread->Process->Process : NULL);
        Result = TRUE;
    }
    W32kLeaveUser();
    if (!Result)
    {
        /* FIXME: the last error when the caller is not the foreground process is not measured yet; ERROR_ACCESS_DENIED stands in */
        W32kSetLastError(ERROR_ACCESS_DENIED);
    }
    return Result;
}

VOID
NTAPI
NtUserSwitchToThisWindow(
    _In_ HWND Handle,
    _In_ BOOL AltTab)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(AltTab);
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
    {
        W32kLeaveUser();
        return;
    }
    W32kThreadLock(Window, &Lock);
    /* FIXME: whether a switch made by the task switcher overrides the foreground lock */
    if (Window->Style & WS_MINIMIZE)
    {
        if (Window->Thread == W32kGetCurrentThread())
            W32kShowWindow(Window, SW_RESTORE);
        else
            W32kPostShowWindowEvent(Window, SW_RESTORE);
    }
    if (W32kWindowAlive(Window))
        W32kSetForegroundWindowLocked(Window, FALSE);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
}

BOOL
NTAPI
NtUserGetAltTabInfo(
    _In_opt_ HWND Handle,
    _In_ INT Item,
    _Inout_ PALTTABINFO UserInfo,
    _Out_writes_opt_(TextLength) LPWSTR UserText,
    _In_ UINT TextLength,
    _In_ BOOL Ansi)
{
    UINT Size;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Item);
    UNREFERENCED_PARAMETER(UserText);
    UNREFERENCED_PARAMETER(TextLength);
    UNREFERENCED_PARAMETER(Ansi);

    if (UserInfo == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        Size = UserInfo->cbSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Size != sizeof(ALTTABINFO))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* TODO: the legacy application-switching window of win32k; until it exists no window is one, so every call fails */
    /* FIXME: the last error of a window that is not the switching window stands in until measured */
    W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return FALSE;
}

/* FIXME: the argument shape stands in until measured */
BOOL
APIENTRY
NtUserCanCurrentThreadChangeForeground(VOID)
{
    PW32K_THREAD W32Thread;
    BOOL Allowed;

    PAGED_CODE();

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Allowed = W32Thread != NULL && W32Thread->Process != NULL && W32kMaySetForeground(W32Thread, FALSE);
    W32kLeaveUser();
    return Allowed;
}

/* FIXME: the argument shape stands in until measured */
VOID
APIENTRY
NtUserZapActiveAndFocus(VOID)
{
    W32K_POOL_LOCK InputLock;
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;

    PAGED_CODE();

    Input = W32kEnterCurrentInput(&W32Thread);
    if (Input == NULL)
        return;
    W32kLockInputQueue(Input, &InputLock);
    W32kSetQueueWindow(&Input->Active, NULL);
    W32kSetQueueWindow(&Input->Focus, NULL);
    W32kUnlockInputQueue(&InputLock);
    W32kLeaveUser();
}

/* FIXME: the argument shape and the rights it needs stand in until measured */
BOOL
APIENTRY
NtUserClearForeground(VOID)
{
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    BOOL Cleared = FALSE;

    PAGED_CODE();

    Input = W32kEnterCurrentInput(&W32Thread);
    if (Input == NULL)
        return FALSE;
    if (W32kGetForegroundInputQueue() == Input)
    {
        W32kSetForegroundInputQueue(NULL);
        W32kUpdateForegroundBoost();
        W32kDeactivateQueue(Input, 0);
        Cleared = TRUE;
    }
    W32kLeaveUser();
    return Cleared;
}

/* FIXME: the argument shape and the policies stand in until measured; a nonzero policy grants the launched process the foreground */
BOOL
APIENTRY
NtUserSetProcessLaunchForegroundPolicy(
    _In_ DWORD ProcessId,
    _In_ DWORD Policy)
{
    if (Policy == 0)
        return TRUE;
    return NtUserAllowSetForegroundWindow(ProcessId);
}

/* The creator's launch right is recorded when the process is created instead of when it first asks */
/* FIXME: what Data and Flags carry and who may notify are not measured; SeTcbPrivilege stands in for the creating server */
/* FIXME: the creator process stands in for the parent thread */
BOOL
APIENTRY
NtUserNotifyProcessCreate(
    _In_ DWORD ProcessId,
    _In_ DWORD ParentThreadId,
    _In_ DWORD Data,
    _In_ DWORD Flags)
{
    PW32K_INPUT_QUEUE Foreground;
    PW32K_WINDOW Window;
    PEPROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(ParentThreadId);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Flags);
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Status = PsLookupProcessByProcessId(UlongToHandle(ProcessId), &Process);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Foreground = W32kGetForegroundInputQueue();
    if (Foreground != NULL && Foreground->Active != NULL)
    {
        Window = (PW32K_WINDOW)Foreground->Active;
        if (Window->Thread != NULL)
            (VOID)W32kGetLaunchGrant(Process, Window->Thread->Process->Process, 0);
    }
    W32kLeaveUser();
    ObDereferenceObject(Process);
    return TRUE;
}
