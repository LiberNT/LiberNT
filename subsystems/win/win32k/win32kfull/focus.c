/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Active, focus, capture and foreground windows of the input queues
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"
#include "arrange.h"

#define W32K_ACTIVATE_MINIMIZED 0x20
#define W32K_TAG_FOREGROUND_GRANT 'fC3W'

/* CONSOLECONTROL and CONSOLESETFOREGROUND of the console host */
#define W32K_CONSOLE_CONTROL_NOTIFY_APPLICATION 1
#define W32K_CONSOLE_CONTROL_SET_FOREGROUND 5
#define W32K_CONSOLE_CONTROL_SET_WINDOW_OWNER 6

typedef struct _W32K_CONSOLE_NOTIFY_APPLICATION
{
    ULONG ProcessId;
    ULONG Flags;
} W32K_CONSOLE_NOTIFY_APPLICATION;

typedef struct _W32K_CONSOLE_SET_WINDOW_OWNER
{
    HWND Window;
    ULONG ProcessId;
    ULONG ThreadId;
} W32K_CONSOLE_SET_WINDOW_OWNER;

typedef struct _W32K_CONSOLE_SET_FOREGROUND
{
    HANDLE Process;
    BOOL Foreground;
} W32K_CONSOLE_SET_FOREGROUND;

#define W32K_LAUNCH_DEPTH 8

typedef struct _W32K_PROCESS_MARK
{
    HANDLE ProcessId;
    LONGLONG CreateTime;
} W32K_PROCESS_MARK, *PW32K_PROCESS_MARK;

typedef struct _W32K_FOREGROUND_GRANT
{
    LIST_ENTRY Link;
    HANDLE ProcessId;
    LONGLONG CreateTime;
    BOOLEAN Allowed;
    BOOLEAN PassedOn;
    /* The console host of the process */
    W32K_PROCESS_MARK Host;
} W32K_FOREGROUND_GRANT, *PW32K_FOREGROUND_GRANT;

typedef struct _W32K_FOREGROUND_SESSION
{
    LIST_ENTRY W32kConsoleForegroundGrants;
    LIST_ENTRY W32kLaunchForegroundGrants;
    W32K_PROCESS_MARK W32kAllowedForeground;
    BOOLEAN W32kAllowAnyForeground;
    W32K_PROCESS_MARK W32kLastInputProcess;
    W32K_PROCESS_MARK W32kInputSender;
    ULONGLONG W32kInputSerial;
    W32K_PROCESS_MARK W32kThreadForeground;
    W32K_PROCESS_MARK W32kForegroundLock;
    HWND W32kFallbackForeground;
    BOOLEAN DesktopInFront;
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
#define W32kInputSender (W32kForegroundSessionOf()->W32kInputSender)
#define W32kInputSerial (W32kForegroundSessionOf()->W32kInputSerial)
#define W32kLastInputProcess (W32kForegroundSessionOf()->W32kLastInputProcess)
#define W32kThreadForeground (W32kForegroundSessionOf()->W32kThreadForeground)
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
    PW32K_FOREGROUND_GRANT Grant;
    PEPROCESS Process;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Target != NULL);
    ASSERT(Target->Process != NULL);

    Process = Target->Process->Process;
    W32kMarkProcess(&W32kLastInputProcess, Process);
    W32kMarkProcess(&W32kThreadForeground, Process);
    if (!W32kIsMarkedProcess(&W32kAllowedForeground, Process))
        W32kMarkProcess(&W32kAllowedForeground, NULL);
    W32kAllowAnyForeground = FALSE;
    /* The other programs lose the right they were started with */
    for (Entry = W32kLaunchForegroundGrants.Flink; Entry != &W32kLaunchForegroundGrants; Entry = Entry->Flink)
    {
        Grant = CONTAINING_RECORD(Entry, W32K_FOREGROUND_GRANT, Link);
        if (Grant->ProcessId != PsGetProcessId(Process) || Grant->CreateTime != PsGetProcessCreateTimeQuadPart(Process))
            Grant->Allowed = FALSE;
    }
    if (AltKey)
        W32kMarkProcess(&W32kForegroundLock, NULL);
}

/* The program that sent the last keyboard or mouse input may set the foreground window; input from a device ends that */
VOID
W32kNoteInputSender(
    _In_opt_ PEPROCESS Process)
{
    PW32K_DESKTOP Desktop = W32kGetInputDesktop();
    PW32K_FULL_DESKTOP Full = (Desktop != NULL) ? W32kFullDesktop(Desktop) : NULL;

    ASSERT(W32kIsUserLockedExclusive());

    W32kMarkProcess(&W32kInputSender, Process);
    W32kInputSerial++;
    ASSERT(W32kInputSerial != 0);
    if (Full != NULL)
        Full->InputSerial = W32kInputSerial;
}

/* Until the shown desktop gets input any program may set the foreground window, again when the last input went to another desktop */
static
BOOLEAN
W32kShownDesktopHadInput(VOID)
{
    PW32K_DESKTOP Desktop = W32kGetInputDesktop();
    PW32K_FULL_DESKTOP Full = (Desktop != NULL) ? W32kFullDesktop(Desktop) : NULL;

    ASSERT(W32kIsUserLockedExclusive());

    if (Full == NULL || W32kInputSerial == 0)
        return FALSE;
    ASSERT(Full->InputSerial <= W32kInputSerial);
    return Full->InputSerial == W32kInputSerial;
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
    PW32K_WINDOW Window = W32kGetForegroundWindow();

    if (Grant == NULL || Grant->CreateTime != PsGetProcessCreateTimeQuadPart(Process))
        return FALSE;
    /* The console may be in front before its host has read WM_SETFOCUS and granted the right */
    return Grant->Allowed ||
           (Window != NULL && Window->Thread != NULL && W32kIsMarkedProcess(&Grant->Host, Window->Thread->Process->Process));
}

static
NTSTATUS
W32kAddForegroundGrant(
    _In_ PLIST_ENTRY List,
    _In_ PEPROCESS Process)
{
    PW32K_FOREGROUND_GRANT Grant;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Grant = W32kFindForegroundGrant(List, PsGetProcessId(Process));
    if (Grant == NULL)
    {
        Grant = ExAllocatePoolZero(PagedPool, sizeof(*Grant), W32K_TAG_FOREGROUND_GRANT);
        if (Grant == NULL)
            return STATUS_NO_MEMORY;
        Grant->ProcessId = PsGetProcessId(Process);
        Grant->Allowed = TRUE;
        Grant->PassedOn = TRUE;
        InsertTailList(List, &Grant->Link);
    }
    Grant->CreateTime = PsGetProcessCreateTimeQuadPart(Process);
    return STATUS_SUCCESS;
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
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kPurgeForegroundGrants(&W32kConsoleForegroundGrants);
    Status = W32kAddForegroundGrant(&W32kConsoleForegroundGrants, Process);
    if (!NT_SUCCESS(Status))
        return Foreground ? Status : STATUS_SUCCESS;
    Grant = W32kFindForegroundGrant(&W32kConsoleForegroundGrants, PsGetProcessId(Process));
    ASSERT(Grant != NULL);
    Grant->Allowed = Foreground;
    W32kMarkProcess(&Grant->Host, PsGetCurrentProcess());
    return STATUS_SUCCESS;
}

static
PW32K_FOREGROUND_GRANT
W32kGetLaunchGrant(
    _In_ PEPROCESS Process,
    _In_opt_ PEPROCESS ForegroundProcess,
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

    if (Process == ForegroundProcess || W32kHasConsoleForeground(Process) ||
        W32kIsMarkedProcess(&W32kLastInputProcess, Process))
    {
        return TRUE;
    }
    if (Depth == W32K_LAUNCH_DEPTH)
        return FALSE;
    Grant = W32kGetLaunchGrant(Process, ForegroundProcess, Depth + 1);
    /* A program passes its launch right on even after it used the right itself */
    return Grant != NULL && Grant->PassedOn;
}

static
PW32K_FOREGROUND_GRANT
W32kGetLaunchGrant(
    _In_ PEPROCESS Process,
    _In_opt_ PEPROCESS ForegroundProcess,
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

    /* TODO: the launch right expires after the foreground lock time-out */
    if (ForegroundProcess == NULL)
    {
        Allowed = TRUE;
    }
    else if (NT_SUCCESS(PsLookupProcessByProcessId(PsGetProcessInheritedFromUniqueProcessId(Process), &Creator)))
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
    Grant->PassedOn = Allowed;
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
    PEPROCESS ForegroundProcess = NULL;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread->Process != NULL);

    Process = W32Thread->Process->Process;
    /* The desktop in front keeps the foreground like a window of another process */
    if (Foreground == NULL ? !W32kForegroundSessionOf()->DesktopInFront : Foreground->Active == NULL)
        return TRUE;
    if (Foreground == W32kThreadInput(W32Thread))
        return TRUE;
    if (W32kHasConsoleForeground(Process))
        return TRUE;
    if (Foreground != NULL)
    {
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
    }
    if (W32kAllowAnyForeground || W32kIsMarkedProcess(&W32kAllowedForeground, Process))
        return TRUE;
    if (W32kThreadQueue(W32Thread) != NULL && W32kThreadQueue(W32Thread)->ForegroundRight)
        return TRUE;
    if (W32kIsMarkedProcess(&W32kLastInputProcess, Process) || W32kIsMarkedProcess(&W32kInputSender, Process))
        return TRUE;
    if (!W32kShownDesktopHadInput())
        return TRUE;
    if (PsIsProcessBeingDebugged(Process) ||
        (ForegroundProcess != NULL && PsIsProcessBeingDebugged(ForegroundProcess)))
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
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    BOOLEAN Allowed = W32kMaySetForeground(W32Thread, TRUE);

    if (Allowed && Queue != NULL && Queue->Input != W32kGetForegroundInputQueue())
        Queue->ForegroundRight = FALSE;
    return Allowed;
}

/* A thread of the foreground process, or of the one with the last input unless it gave the right away, starts with one activation in the foreground */
BOOLEAN
W32kStartsInForeground(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_WINDOW Window = W32kGetForegroundWindow();
    PEPROCESS Process = W32Thread->Process->Process;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* Whether the process was started with the right is settled before any input can take it away */
    W32kGetLaunchGrant(Process, (Window != NULL && Window->Thread != NULL) ? Window->Thread->Process->Process : NULL, 0);
    if (W32kIsMarkedProcess(&W32kThreadForeground, Process))
        return TRUE;
    return Window != NULL && Window->Thread != NULL && Window->Thread->Process == W32Thread->Process;
}

/* The thread that shows another desktop may bring one window to the foreground, whatever input comes first */
VOID
W32kDesktopSwitchRight(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue != NULL)
        Queue->ForegroundRight = TRUE;
}

/* Hiding the active window of the foreground queue lets its thread take the foreground back once */
VOID
W32kGrantForegroundRight(
    _In_ PW32K_WINDOW Window)
{
    PW32K_QUEUE Queue = (Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue != NULL)
        Queue->ForegroundRight = TRUE;
}

/* The launch right of the process counts while another process has the foreground, like for an activation */
static
PW32K_FOREGROUND_GRANT
W32kThreadLaunchGrant(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_WINDOW Window = W32kGetForegroundWindow();
    PEPROCESS Process = W32Thread->Process->Process;
    PEPROCESS ForegroundProcess = (Window != NULL && Window->Thread != NULL) ? Window->Thread->Process->Process : NULL;
    PW32K_FOREGROUND_GRANT Grant;

    ASSERT(W32kIsUserLockedExclusive());

    if (ForegroundProcess == Process)
        Grant = W32kFindForegroundGrant(&W32kLaunchForegroundGrants, PsGetProcessId(Process));
    else
        Grant = W32kGetLaunchGrant(Process, ForegroundProcess, 0);
    return (Grant != NULL && Grant->CreateTime == PsGetProcessCreateTimeQuadPart(Process)) ? Grant : NULL;
}

/* The thread may still bring one window to the foreground: its own right, or the one its process was started with */
BOOLEAN
W32kHoldsForegroundRight(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_FOREGROUND_GRANT Grant;

    ASSERT(W32kIsUserLockedExclusive());

    if (Queue == NULL)
        return FALSE;
    if (Queue->ForegroundRight)
        return TRUE;
    Grant = W32kThreadLaunchGrant(W32Thread);
    return Grant != NULL && Grant->Allowed;
}

/* No other window of the thread is on the screen */
static
BOOLEAN
W32kIsOnlyShownWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Sibling;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    if (Window->Parent == NULL || !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
        return FALSE;
    for (Entry = Window->Parent->Children.Flink; Entry != &Window->Parent->Children; Entry = Entry->Flink)
    {
        Sibling = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Sibling != Window && Sibling->Thread == Window->Thread && (Sibling->Style & (WS_VISIBLE | WS_MINIMIZE)) == WS_VISIBLE)
            return FALSE;
    }
    return TRUE;
}

/* The thread that restores its only window may take the foreground with it */
BOOLEAN
W32kMayReturnToForeground(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Foreground = W32kGetForegroundWindow();

    ASSERT(W32kIsUserLocked());

    if (Foreground != NULL && Foreground->Thread != NULL &&
        W32kIsMarkedProcess(&W32kForegroundLock, Foreground->Thread->Process->Process))
    {
        return FALSE;
    }
    return Window->Thread != NULL && W32kIsOnlyShownWindow(Window);
}

/* A thread in the background that creates a visible window without activating it had its one window in front */
VOID
W32kSpendForegroundRight(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_FOREGROUND_GRANT Grant;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);

    if (Queue->Input == W32kGetForegroundInputQueue())
        return;
    Queue->ForegroundRight = FALSE;
    Grant = W32kThreadLaunchGrant(W32Thread);
    if (Grant != NULL)
        Grant->Allowed = FALSE;
    ASSERT(!W32kHoldsForegroundRight(W32Thread));
}

/* The right to one activation in the foreground: the thread's own, or the one its process was started with. AllowSetForegroundWindow
   gives none, it is for SetForegroundWindow. */
static
BOOLEAN
W32kUseForegroundRight(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_WINDOW Window = W32kGetForegroundWindow();
    PEPROCESS ForegroundProcess = NULL;
    PW32K_FOREGROUND_GRANT Grant;
    BOOLEAN Allowed;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);

    if (Window != NULL && Window->Thread != NULL)
    {
        ForegroundProcess = Window->Thread->Process->Process;
        if (W32kIsMarkedProcess(&W32kForegroundLock, ForegroundProcess) || W32kThreadInMenuLoop(Window->Thread))
            return FALSE;
    }
    Allowed = Queue->ForegroundRight;
    Queue->ForegroundRight = FALSE;
    Grant = W32kThreadLaunchGrant(W32Thread);
    if (Grant != NULL)
    {
        Allowed = Allowed || Grant->Allowed;
        Grant->Allowed = FALSE;
    }
    return Allowed;
}

/* A shown window takes the foreground for the foreground queue or with a right, and when none has it or is about to and the
   desktop was not put there */
static
BOOLEAN
W32kMayActivateInForeground(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_WINDOW Window = W32kGetForegroundWindow();
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();

    ASSERT(W32kIsUserLockedExclusive());

    if (Foreground != NULL && Foreground == W32kThreadInput(W32Thread))
        return TRUE;
    if (W32kUseForegroundRight(W32Thread))
        return TRUE;
    return Window == NULL && (Foreground == NULL || Foreground->Activating == NULL) && !W32kForegroundSessionOf()->DesktopInFront;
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
    _In_opt_ PW32K_WINDOW Window,
    _In_ BOOLEAN Deactivation)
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
    W32kRetargetKeys(Input);
    Input->FocusEmptied = Window == NULL && !Deactivation;

    /* The loss of the focus with the active window is not an event of its own */
    if (Window == NULL && !Deactivation)
        W32kNotifyWinEvent(EVENT_OBJECT_FOCUS, NULL, OBJID_CLIENT, CHILDID_SELF);
    if (W32kWindowAlive(Previous))
    {
        W32kSendMessage(Previous, WM_KILLFOCUS, (WPARAM)W32kWindowHandle(Window), 0, FALSE);
        if (W32kWindowAlive(Previous))
            W32kSendImeInternal(Previous, W32K_IME_INTERNAL_DEACTIVATE);
    }
    if (W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Focus == Window && Window->Thread == W32kGetCurrentThread() &&
        W32kOwnsKeyboardInput(Window->Thread))
    {
        W32kSyncForegroundLayout(Window->Thread);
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
    _In_opt_ PW32K_WINDOW Window,
    _In_ BOOLEAN Deactivation)
{
    W32K_POOL_LOCK InputLock;
    HWND Previous;

    W32kLockInputQueue(Input, &InputLock);
    Previous = W32kSetFocusWindowLocked(Input, Window, Deactivation);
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

/* The windows that got the foreground last and before that */
static HWND W32kLastForeground;
static HWND W32kPreviousForeground;

static
VOID
W32kRecordForeground(
    _In_ PW32K_WINDOW Window)
{
    HWND Handle = W32kWindowHandle(Window);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kWindowInput(Window) == W32kGetForegroundInputQueue());

    if (Handle == W32kLastForeground)
        return;
    W32kPreviousForeground = W32kLastForeground;
    W32kLastForeground = Handle;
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
    PW32K_WINDOW Target;
    HWND Handle = W32kWindowHandle(Window);
    HWND OldHandle;
    BOOLEAN Allowed = TRUE;
    BOOLEAN Refused = FALSE;
    BOOLEAN Gone = FALSE;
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

    /* The capture of a queue that lost the foreground ends before its window hears of the deactivation */
    if (Window == NULL && Input != W32kGetForegroundInputQueue() && W32kWindowAlive((PW32K_WINDOW)Input->Capture))
    {
        W32kSendMessage((PW32K_WINDOW)Input->Capture, WM_CANCELMODE, 0, 0, FALSE);
        Previous = (PW32K_WINDOW)Input->Active;
        if (Previous == NULL)
        {
            if (PreviousHandle != NULL)
                *PreviousHandle = NULL;
            return TRUE;
        }
    }

    /* A window that hides or destroys itself on WM_ACTIVATE does not start the same activation again */
    if (Window != NULL && Window->Activating)
    {
        if (PreviousHandle != NULL)
            *PreviousHandle = W32kWindowHandle(Previous);
        return TRUE;
    }

    if (Window != NULL)
    {
        W32kThreadLock(Window, &WindowLock);
        Window->Activating = TRUE;
        Allowed = W32kCbtActivateAllowed(Window, Mouse);
        Window->Activating = FALSE;
    }
    if (!Allowed)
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
    if (PreviousHandle != NULL)
        *PreviousHandle = W32kWindowHandle(Previous);
    if (Previous != NULL)
        W32kThreadLock(Previous, &PreviousLock);

    if (W32kWindowAlive(Previous))
    {
        /* The frame is told that it is minimized only when another window takes over */
        Refused = W32kSendMessage(Previous, WM_NCACTIVATE,
                                  MAKEWPARAM(FALSE, (Window != NULL && (Previous->Style & WS_MINIMIZE))
                                                        ? W32K_ACTIVATE_MINIMIZED
                                                        : 0),
                                  (LPARAM)Handle, FALSE) == 0 && W32kWindowAlive(Previous);
        if (W32kWindowAlive(Previous) && !Refused)
        {
            if (Window != NULL)
                Window->Activating = TRUE;
            W32kSendMessage(Previous, WM_ACTIVATE,
                            MAKEWPARAM(WA_INACTIVE, (Previous->Style & WS_MINIMIZE) ? W32K_ACTIVATE_MINIMIZED : 0),
                            (LPARAM)Handle, FALSE);
            if (Window != NULL)
                Window->Activating = FALSE;
        }
        Gone = !W32kWindowAlive(Previous);
    }
    if (Previous != NULL)
        W32kThreadUnlock(&PreviousLock);

    /* A window destroyed by its own deactivation leaves no active window, whatever a nested activation chose */
    if (Gone)
    {
        W32kSetQueueWindow(&Input->Active, NULL);
        W32kSetQueueWindow(&Input->Focus, NULL);
        W32kRetargetKeys(Input);
        W32kUpdateForegroundBoost();
    }
    if (Gone || Refused || (Window != NULL && !W32kWindowAlive(Window)))
    {
        if (PreviousHandle != NULL)
            *PreviousHandle = NULL;
        if (Window != NULL)
            W32kThreadUnlock(&WindowLock);
        return FALSE;
    }

    Previous = (PW32K_WINDOW)Input->Active;
    OldHandle = W32kWindowHandle(Previous);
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
    Input->PreviousActive = OldHandle;
    if (Handle != NULL && Input->Activating == Handle)
        Input->Activating = NULL;
    if (OldHandle == NULL)
        Input->FocusEmptied = FALSE;
    W32kRetargetKeys(Input);
    W32kRecordLastActivePopup(Window);
    W32kUpdateForegroundBoost();
    if (Input == W32kGetForegroundInputQueue() && Window != NULL)
        W32kRecordForeground(Window);
    Previous = NULL;
    if (W32kWindowAlive(Window))
    {
        /* Also for a window that becomes active in the background */
        W32kNotifyWinEvent(EVENT_SYSTEM_FOREGROUND, Window, OBJID_WINDOW, 0);
        if (W32kWindowAlive(Window) && Window == W32kGetForegroundWindow() && W32kIsTaskWindow(Window))
            W32kShellNotifyActivated(Window);
    }

    /* TODO: WM_QUERYNEWPALETTE to the activated window and WM_PALETTEISCHANGING to the others */
    /* The system places the active window at the top of the Z order, before WM_ACTIVATEAPP */
    if (W32kWindowAlive(Window))
    {
        W32kRaiseActiveWindow(Window);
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
        W32kSendMessage(Window, WM_NCACTIVATE,
                        MAKEWPARAM(Window == W32kGetForegroundWindow(),
                                   (Window->Style & WS_MINIMIZE) ? W32K_ACTIVATE_MINIMIZED : 0),
                        (LPARAM)OldHandle, FALSE);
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
        /* A minimized window is active without the focus */
        Target = (W32kWindowAlive(Window) && (Window->Style & WS_MINIMIZE)) ? NULL : Window;
        Focused = (PW32K_WINDOW)Input->Focus;
        if ((Focused != NULL || (Target != NULL && !Input->FocusEmptied)) &&
            (Focused == NULL || Window == NULL || W32kRootWindow(Focused) != Window))
            W32kSetFocusWindow(Input, Target, TRUE);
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
    {
        /* A window still waiting to be activated gets both messages */
        Active = W32kValidateWindow(Input->Activating);
        if (W32kWindowAlive(Active) && Active->Thread != NULL && W32kWindowInput(Active) == Input)
            W32kPostQueueEvent(Active->Thread, W32kQueueEventDeactivate, NULL, OtherThreadId);
        return;
    }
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

BOOLEAN
W32kPostWindowDestroy(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(Window->Thread != NULL);

    return W32kPostQueueEvent(Window->Thread, W32kQueueEventDestroyWindow, W32kWindowHandle(Window), 0);
}

static
BOOLEAN
W32kDeactivationFollows(
    _In_ PW32K_QUEUE Queue)
{
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = Queue->Events.Flink; Entry != &Queue->Events; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, W32K_QUEUE_EVENT, Link)->Type == W32kQueueEventDeactivate)
            return TRUE;
    }
    return FALSE;
}

/* The active window of a queue that comes back to the foreground stays active: its caption and its place change */
static
VOID
W32kReturnToForeground(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK WindowLock;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kWindowAlive(Window));

    W32kRecordForeground(Window);
    W32kThreadLock(Window, &WindowLock);
    W32kSendMessage(Window, WM_NCACTIVATE, TRUE, (LPARAM)W32kWindowHandle(Window), FALSE);
    if (W32kWindowAlive(Window))
        W32kRaiseActiveWindow(Window);
    W32kThreadUnlock(&WindowLock);
}

static
VOID
W32kRunDisplayEvent(
    _In_ PW32K_QUEUE Queue,
    _In_ const W32K_QUEUE_EVENT *Event)
{
    PW32K_WINDOW Window = W32kValidateWindow(Event->Window);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Event->Type == W32kQueueEventFollowDisplay || Event->Type == W32kQueueEventReturnToDisplay);

    if (!W32kWindowAlive(Window) || Window->Thread != Queue->Thread || !W32kIsTopLevelPlacement(Window))
        return;
    if (Event->Type == W32kQueueEventReturnToDisplay)
        W32kReturnToDisplay(Window);
    else
        W32kFollowDisplay(Window, Event->Distance);
}

/* A window moves with its display before it hears of the change, so that a place it then takes is kept */
VOID
W32kRunDisplayEvents(
    _Inout_ PW32K_QUEUE Queue,
    _In_ HWND Window)
{
    PW32K_QUEUE_EVENT Event;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Thread == W32kGetCurrentThread());

    Entry = Queue->Events.Flink;
    while (Entry != &Queue->Events)
    {
        Event = CONTAINING_RECORD(Entry, W32K_QUEUE_EVENT, Link);
        Entry = Entry->Flink;
        if (Event->Window != Window ||
            (Event->Type != W32kQueueEventFollowDisplay && Event->Type != W32kQueueEventReturnToDisplay))
        {
            continue;
        }
        RemoveEntryList(&Event->Link);
        W32kRunDisplayEvent(Queue, Event);
        ExFreePoolWithTag(Event, W32K_TAG_QUEUE_EVENT);
        /* The move calls the window, so the list may have changed */
        Entry = Queue->Events.Flink;
    }
}

VOID
W32kProcessQueueEvents(
    _Inout_ PW32K_QUEUE Queue)
{
    W32K_THREAD_LOCK Lock;
    PW32K_INPUT_QUEUE Input;
    PW32K_QUEUE_EVENT Event;
    PW32K_WINDOW Window;
    BOOLEAN Returns;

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
        else if (Event->Type == W32kQueueEventDestroyWindow)
        {
            Window = W32kValidateWindow(Event->Window);
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread)
            {
                W32kThreadLock(Window, &Lock);
                if (Window->DestroyFollowsParent)
                    W32kFinishWindowDestroy(Window);
                else
                    W32kDestroyWindow(Window);
                W32kThreadUnlock(&Lock);
            }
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
        else if (Event->Type == W32kQueueEventUpdateFrame)
        {
            Window = W32kValidateWindow(Event->Window);
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread &&
                !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
            {
                W32kThreadLock(Window, &Lock);
                W32kUpdateWindowFrame(Window, &Event->Frame);
                W32kThreadUnlock(&Lock);
            }
        }
        else if (Event->Type == W32kQueueEventArrange)
        {
            Window = W32kValidateWindow(Event->Window);
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread)
            {
                W32kThreadLock(Window, &Lock);
                W32kArrangeByKey(Window, Event->ArrangeKey);
                W32kThreadUnlock(&Lock);
            }
        }
        else if (Event->Type == W32kQueueEventFollowDisplay || Event->Type == W32kQueueEventReturnToDisplay)
        {
            W32kRunDisplayEvent(Queue, Event);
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
            Returns = Input->Activating == Event->Window && Window != NULL && (PW32K_WINDOW)Input->Active == Window;
            if (Returns)
                Input->Activating = NULL;
            if (W32kWindowAlive(Window) && Window->Thread == Queue->Thread && W32kWindowInput(Window) == Input &&
                (Input == W32kGetForegroundInputQueue() || W32kDeactivationFollows(Queue)) &&
                (Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD)
            {
                if (Returns && Window == W32kGetForegroundWindow())
                    W32kReturnToForeground(Window);
                else
                    W32kActivateLocked(Input, Window, FALSE, TRUE, Event->OtherThreadId, NULL);
            }
            /* The callbacks of the activation run with the window still on its way */
            if (Input->Activating == Event->Window && W32kWindowHandle((PW32K_WINDOW)Input->Active) != Event->Window)
                Input->Activating = NULL;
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

BOOLEAN
W32kSetForegroundOtherQueue(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = (Window->Flags & W32K_WINDOW_DESKTOP) ? NULL : W32kWindowInput(Window);
    PW32K_INPUT_QUEUE Previous = W32kGetForegroundInputQueue();
    DWORD PreviousThreadId = 0;
    W32K_THREAD_LOCK Lock;
    BOOLEAN Result;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kWindowAlive(Window));
    ASSERT((Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD);

    if (Input != NULL && Previous == Input && Input->Activating == NULL && (PW32K_WINDOW)Input->Active == Window)
        return TRUE;
    if (Previous != NULL && Previous != Input && Previous->Active != NULL)
        PreviousThreadId = W32kThreadId(((PW32K_WINDOW)Previous->Active)->Thread);
    W32kSetForegroundInputQueue(Input);
    if (Input != NULL)
        W32kForegroundSessionOf()->DesktopInFront = FALSE;
    W32kUpdateForegroundBoost();
    W32kThreadLock(Window, &Lock);
    if (Previous != NULL && Previous != Input)
        W32kDeactivateQueue(Previous, W32kThreadId(Window->Thread));
    if (Input == NULL && W32kGetForegroundInputQueue() == NULL)
        W32kForegroundSessionOf()->DesktopInFront = TRUE;
    if (!W32kWindowAlive(Window))
        Result = FALSE;
    else if (Input == NULL)
        Result = TRUE;
    else
    {
        Result = W32kPostQueueEvent(Window->Thread, W32kQueueEventActivate, W32kWindowHandle(Window), PreviousThreadId);
        if (Result)
            Input->Activating = W32kWindowHandle(Window);
    }
    W32kThreadUnlock(&Lock);
    return Result;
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
    W32K_PROCESS_MARK Locked = W32kForegroundLock;
    PW32K_WINDOW Foreground = W32kGetForegroundWindow();
    W32K_POOL_LOCK InputLock;
    W32K_THREAD_LOCK Lock;
    BOOLEAN Result;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);
    ASSERT(Window == NULL || W32kWindowInput(Window) == Input);

    W32kLockInputQueue(Input, &InputLock);
    if (Window != NULL)
        W32kThreadLock(Window, &Lock);

    if (Previous != Input && Previous != NULL && Previous->Active != NULL)
        PreviousThreadId = W32kThreadId(((PW32K_WINDOW)Previous->Active)->Thread);
    W32kSetForegroundInputQueue(Window != NULL ? Input : NULL);
    if (Window != NULL)
        W32kForegroundSessionOf()->DesktopInFront = FALSE;
    W32kUpdateForegroundBoost();
    if (Previous != Input && Previous != NULL)
        W32kDeactivateQueue(Previous, W32kThreadId(W32Thread));
    if (Previous != Input && W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Active == Window &&
        Window == W32kGetForegroundWindow())
        W32kReturnToForeground(Window);
    Result = W32kActivateLocked(Input, Window, Mouse, TRUE, PreviousThreadId, NULL);
    /* The lock holds during the callbacks, and a click ends it only when it moved the foreground */
    if (Mouse && Window != NULL && Window != Foreground && Window == W32kGetForegroundWindow() &&
        W32kForegroundLock.ProcessId == Locked.ProcessId && W32kForegroundLock.CreateTime == Locked.CreateTime)
    {
        W32kMarkProcess(&W32kForegroundLock, NULL);
    }
    if (Window != NULL)
        W32kThreadUnlock(&Lock);
    W32kUnlockInputQueue(&InputLock);
    return Result;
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

BOOLEAN
W32kActivateTopLevel(
    _In_ PW32K_THREAD W32Thread,
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Mouse,
    _In_ BOOLEAN Explicit)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);

    if (Explicit ? W32kCanSetForeground(W32Thread) : W32kMayActivateInForeground(W32Thread))
        return W32kSetForegroundLocked(W32Thread, Window, Mouse);
    W32kFlashRefusedForeground(Window);
    return W32kActivateLocked(Input, Window, Mouse, TRUE, 0, NULL);
}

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

/* Minimizing a window that is not the active one activates the window that was active before */
PW32K_WINDOW
W32kFindActiveAfterMinimize(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32kGetCurrentThread());
    PW32K_WINDOW Previous;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || (PW32K_WINDOW)Input->Active == Window || Window->Parent == NULL ||
        !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
    {
        return NULL;
    }
    Previous = W32kValidateWindow(Input->PreviousActive);
    if (Previous == NULL || Previous == Window || W32kWindowInput(Previous) != Input ||
        (Previous->ExStyle & WS_EX_TOOLWINDOW) || !W32kCanActivate(Previous))
    {
        return NULL;
    }
    ASSERT(Previous->Desktop == Window->Desktop);
    return Previous;
}

/* The first window that can be activated from Entry on, up to End */
static
PW32K_WINDOW
W32kFirstActivatable(
    _In_ PLIST_ENTRY Entry,
    _In_ PLIST_ENTRY End,
    _In_ BOOLEAN ToolWindows)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    for (; Entry != End; Entry = Entry->Flink)
    {
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if ((ToolWindows || !(Window->ExStyle & WS_EX_TOOLWINDOW)) && W32kCanActivate(Window))
            return Window;
    }
    return NULL;
}

/* The owner, else the next window below, else the first one from the top; a tool window only when there is no other */
/* A popup hands its activation to its owner before any other window */
static
PW32K_WINDOW
W32kActivatableOwner(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Owner;

    ASSERT(W32kIsUserLocked());

    if (!(Window->Style & WS_POPUP) || Window->Owner == NULL)
        return NULL;
    Owner = W32kRootWindow(Window->Owner);
    return W32kCanActivate(Owner) ? Owner : NULL;
}

static
PW32K_WINDOW
W32kFindWindowToActivate(
    _In_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Siblings;
    PW32K_WINDOW Other;
    ULONG Pass;

    ASSERT(W32kIsUserLocked());

    if (Window->Parent == NULL)
        return NULL;
    Siblings = &Window->Parent->Children;
    for (Pass = 0; Pass < 2; Pass++)
    {
        Other = W32kFirstActivatable(Window->SiblingLink.Flink, Siblings, Pass != 0);
        if (Other == NULL)
            Other = W32kFirstActivatable(Siblings->Flink, &Window->SiblingLink, Pass != 0);
        if (Other != NULL)
            return Other;
    }
    return NULL;
}

/* A hidden or destroyed foreground window gives the foreground back to the window that had it before, one step back only */
static
PW32K_WINDOW
W32kPreviousForegroundOf(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Previous;

    ASSERT(W32kIsUserLocked());

    if (W32kLastForeground != W32kWindowHandle(Window))
        return NULL;
    Previous = W32kValidateWindow(W32kPreviousForeground);
    if (Previous == NULL || Previous == Window || Previous->Desktop != Window->Desktop || Previous->Thread == NULL ||
        !W32kCanActivate(Previous) || (Previous->ExStyle & WS_EX_NOACTIVATE))
        return NULL;
    return Previous;
}

/* Who gets the foreground when the thread ends that holds it: the owner in another thread, or the window that had it before */
HWND
W32kForegroundAfterThread(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_WINDOW Foreground = W32kGetForegroundWindow();
    PW32K_WINDOW Next;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Foreground == NULL || Foreground->Thread != W32Thread)
        return NULL;
    Next = W32kActivatableOwner(Foreground);
    if (Next == NULL || Next->Thread == W32Thread)
        Next = W32kPreviousForegroundOf(Foreground);
    return (Next != NULL && Next->Thread != W32Thread) ? W32kWindowHandle(Next) : NULL;
}

/* The active window goes with its thread while another thread has children in it: that thread keeps the input queue, and
 * its first window that can be activated is the active one, without a message */
VOID
W32kPassInputToChildThread(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);
    PW32K_WINDOW Active;
    PW32K_WINDOW Child;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Top;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Active = (Input != NULL) ? (PW32K_WINDOW)Input->Active : NULL;
    if (Active == NULL || Active->Thread != W32Thread || Active->Parent == NULL)
        return;
    for (Entry = Active->Children.Flink; Entry != &Active->Children; Entry = Entry->Flink)
    {
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Child->Thread == NULL || Child->Thread == W32Thread || W32kWindowInput(Child) != Input)
            continue;
        for (Top = Active->Parent->Children.Flink; Top != &Active->Parent->Children; Top = Top->Flink)
        {
            Window = CONTAINING_RECORD(Top, W32K_WINDOW, SiblingLink);
            if (Window->Thread != Child->Thread || !W32kCanActivate(Window))
                continue;
            W32kSetQueueWindow(&Input->Active, Window);
            W32kSetQueueWindow(&Input->Focus, Window);
            return;
        }
    }
}

/* The windows of an ended thread are gone without a message; the other programs hear of the new foreground window */
VOID
W32kPassForegroundOn(
    _In_ PW32K_DESKTOP Desktop,
    _In_opt_ HWND Next)
{
    PW32K_WINDOW DesktopWindow;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;
    HWND Handle;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kGetForegroundWindow() != NULL || Desktop != W32kGetInputDesktop() || Desktop->FullState == NULL)
        return;
    Window = W32kValidateWindow(Next);
    if (Window == NULL || !W32kCanActivate(Window))
    {
        DesktopWindow = W32kGetDesktopWindow(Desktop);
        if (DesktopWindow == NULL)
            return;
        Window = W32kFirstActivatable(DesktopWindow->Children.Flink, &DesktopWindow->Children, FALSE);
        if (Window == NULL)
            Window = W32kFirstActivatable(DesktopWindow->Children.Flink, &DesktopWindow->Children, TRUE);
    }
    if (Window == NULL || Window->Thread == NULL)
        return;
    Input = W32kWindowInput(Window);
    if (Input == NULL || Input != W32kGetForegroundInputQueue())
    {
        W32kSetForegroundOtherQueue(Window);
        return;
    }
    /* The thread that goes shared its input queue with this window: the queue stays in the foreground */
    ASSERT(Input->Active == NULL);
    W32kSetQueueWindow(&Input->Active, Window);
    W32kSetQueueWindow(&Input->Focus, Window);
    Handle = W32kWindowHandle(Window);
    W32kSendNotifyMessage(Handle, WM_NCACTIVATE, TRUE, 0);
    W32kSendNotifyMessage(Handle, WM_ACTIVATE, WA_ACTIVE, 0);
    W32kSendNotifyMessage(Handle, WM_SETFOCUS, 0, 0);
}

/* The input goes to another desktop: its window that was in front comes back, else its first window */
VOID
W32kMoveForegroundToDesktop(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_WINDOW Foreground = W32kGetForegroundWindow();
    PW32K_FULL_DESKTOP Full = W32kFullDesktop(Desktop);
    PW32K_INPUT_QUEUE Previous;
    PW32K_WINDOW Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Full != NULL);

    if (Foreground != NULL && Foreground->Desktop == Desktop)
        return;
    if (Foreground != NULL && Foreground->Desktop != NULL && W32kFullDesktop(Foreground->Desktop) != NULL)
        W32kFullDesktop(Foreground->Desktop)->LeftForeground = W32kWindowHandle(Foreground);
    Window = W32kValidateWindow(Full->LeftForeground);
    Full->LeftForeground = NULL;
    if (!W32kCanActivate(Window) || Window->Desktop != Desktop || Window->Thread == NULL)
    {
        Window = NULL;
        if (Full->DesktopWindow != NULL)
        {
            Window = W32kFirstActivatable(Full->DesktopWindow->Children.Flink, &Full->DesktopWindow->Children, FALSE);
            if (Window != NULL && Window->Thread == NULL)
                Window = NULL;
        }
    }
    if (Window != NULL)
    {
        W32kSetForegroundOtherQueue(Window);
        return;
    }
    Previous = W32kGetForegroundInputQueue();
    W32kSetForegroundInputQueue(NULL);
    W32kUpdateForegroundBoost();
    if (Previous != NULL)
        W32kDeactivateQueue(Previous, 0);
}

VOID
W32kActivateOtherWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32Thread);
    W32K_POOL_LOCK InputLock;
    PW32K_WINDOW Foreground;
    PW32K_WINDOW Other;
    BOOLEAN Free;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || (PW32K_WINDOW)Input->Active != Window)
        return;
    Foreground = W32kGetForegroundWindow();
    /* A queue that was given the foreground keeps it until its thread activates the window, except from a minimized one */
    Free = W32kGetForegroundInputQueue() == NULL || ((Window->Style & WS_MINIMIZE) && Foreground == NULL);
    ASSERT(!Free || Foreground == NULL);
    Other = (Window->Style & WS_MINIMIZE) ? NULL : W32kActivatableOwner(Window);
    if (Other == NULL && Foreground == Window)
    {
        Other = W32kPreviousForegroundOf(Window);
        /* A minimized window hands over to the next one below it before it goes back to another queue or a tool window */
        if (Other != NULL && (Window->Style & WS_MINIMIZE) &&
            (W32kWindowInput(Other) != Input || (Other->ExStyle & WS_EX_TOOLWINDOW)))
        {
            Other = NULL;
        }
    }
    if (Other == NULL)
        Other = W32kFindWindowToActivate(Window);
    if (Other != NULL && W32kWindowInput(Other) != Input)
    {
        /* The foreground the window held passes to the other queue; otherwise only this queue goes inactive */
        if (Free || Foreground == Window)
        {
            W32kLockInputQueue(Input, &InputLock);
            W32kSetForegroundOtherQueue(Other);
            if (Free && W32kThreadInput(W32Thread) == Input && (PW32K_WINDOW)Input->Active == Window)
                W32kActivateLocked(Input, NULL, FALSE, TRUE, 0, NULL);
            W32kUnlockInputQueue(&InputLock);
            return;
        }
        Other = NULL;
    }
    /* In the background a window that is hidden or minimized stays active, without the focus */
    if (!Free && Foreground != Window)
        return;
    /* The thread keeps the foreground with its other window and has nothing to return to */
    if (Other != NULL)
        W32kThreadQueue(W32Thread)->ForegroundRight = FALSE;
    W32kSetForegroundLocked(W32Thread, Other, FALSE);
}

/*
 * A window destroyed while its queue has the foreground passes the activation on. Outside the foreground, or when it
 * refuses its deactivation, the queue is left with no active window, no focus and no caret, and nobody is told.
 */
VOID
W32kDeactivateDestroyedWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32kGetCurrentThread());

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || (PW32K_WINDOW)Input->Active != Window)
        return;
    if (Input == W32kGetForegroundInputQueue())
        W32kActivateOtherWindow(Window);
    if (!W32kWindowAlive(Window) || Input != W32kThreadInput(W32kGetCurrentThread()) ||
        (PW32K_WINDOW)Input->Active != Window || Input == W32kGetForegroundInputQueue())
        return;
    W32kSetQueueWindow(&Input->Active, NULL);
    W32kSetQueueWindow(&Input->Focus, NULL);
    W32kRetargetKeys(Input);
    if (Input->Caret.Window != NULL)
        W32kRemoveCaret(Input);
    else
        W32kNotifyWinEvent(EVENT_OBJECT_HIDE, NULL, OBJID_CARET, CHILDID_SELF);
}

VOID
W32kActivateShownWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    BOOLEAN Right;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD);

    if (Window->Thread == NULL)
        return;
    /* A window of another input queue comes to the foreground when the caller may set it, and stays inactive otherwise */
    if (W32Thread == NULL || W32kThreadInput(W32Thread) == NULL || W32kWindowInput(Window) != W32kThreadInput(W32Thread))
    {
        if (W32Thread != NULL && W32kThreadInput(W32Thread) != NULL && (Window->Style & WS_VISIBLE) &&
            !(Window->ExStyle & WS_EX_NOACTIVATE) && W32kMayActivateInForeground(W32Thread))
        {
            W32kSetForegroundOtherQueue(Window);
        }
        return;
    }
    /* A WS_EX_NOACTIVATE window becomes active among the windows of its queue and does not take the foreground */
    if ((Window->ExStyle & WS_EX_NOACTIVATE) && W32kHoldsForegroundRight(W32Thread) &&
        W32kThreadInput(W32Thread) != W32kGetForegroundInputQueue())
    {
        W32kActivateLocked(W32kThreadInput(W32Thread), Window, FALSE, TRUE, 0, NULL);
        W32kSpendForegroundRight(W32Thread);
        return;
    }
    /* A window that is not visible leaves the right for the next one */
    Right = W32kThreadQueue(W32Thread)->ForegroundRight && !(Window->Style & WS_VISIBLE);
    W32kActivateTopLevel(W32Thread, Window, FALSE, FALSE);
    if (Right)
        W32kThreadQueue(W32Thread)->ForegroundRight = TRUE;
}

/* The thread of a window that another one restored activates it when the other one may not set the foreground */
VOID
W32kActivateRestoredWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Window->Style & WS_MINIMIZE));

    if (Input == NULL || Input == W32kGetForegroundInputQueue() ||
        (W32Thread != NULL && Input == W32kThreadInput(W32Thread)))
    {
        return;
    }
    W32kPostQueueEvent(Window->Thread, W32kQueueEventActivateShown, W32kWindowHandle(Window), 0);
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
W32kPostArrangeEvent(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Vk)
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
    Event->Type = W32kQueueEventArrange;
    Event->Window = W32kWindowHandle(Window);
    Event->ArrangeKey = Vk;
    InsertTailList(&Queue->Events, &Event->Link);
    W32kWakeQueue(Queue, W32K_QS_EVENT);
    return TRUE;
}

BOOLEAN
W32kPostDisplayEvent(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Return,
    _In_ POINT Distance)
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
    Event->Type = Return ? W32kQueueEventReturnToDisplay : W32kQueueEventFollowDisplay;
    Event->Window = W32kWindowHandle(Window);
    Event->Distance = Distance;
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

VOID
W32kPostFrameChange(
    _In_ PW32K_WINDOW Window,
    _In_ const W32K_FRAME_CHANGE *Change)
{
    PW32K_QUEUE Queue;
    PW32K_QUEUE_EVENT Event;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || Window->Thread == NULL)
        return;
    Queue = W32kThreadQueue(Window->Thread);
    if (Queue == NULL || Queue->Exiting)
        return;
    Event = ExAllocatePoolZero(PagedPool, sizeof(*Event), W32K_TAG_QUEUE_EVENT);
    if (Event == NULL)
        return;
    Event->Type = W32kQueueEventUpdateFrame;
    Event->Window = W32kWindowHandle(Window);
    Event->Frame = *Change;
    InsertTailList(&Queue->Events, &Event->Link);
    W32kWakeQueue(Queue, W32K_QS_EVENT);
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
    return W32kActivateTopLevel(W32Thread, Window, Mouse, TRUE);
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
    W32K_THREAD_LOCK TopLock;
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
        return W32kSetFocusWindow(Input, NULL, FALSE);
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
            {
                /* The hook sees the focus change before the window turns out to have no window to activate */
                if (W32kCbtSetFocusAllowed(Window, (PW32K_WINDOW)Input->Focus))
                    W32kSetLastError(ERROR_INVALID_PARAMETER);
                return NULL;
            }
            break;
        }
        if (Parent->Flags & W32K_WINDOW_MESSAGE)
            return NULL;
        Top = Parent;
    }

    W32kThreadLock(Top, &TopLock);
    W32kThreadLock(Window, &Lock);
    if (!W32kCbtSetFocusAllowed(Window, (PW32K_WINDOW)Input->Focus) || !W32kWindowAlive(Window) ||
        W32kWindowInput(Window) != Input)
    {
        W32kThreadUnlock(&Lock);
        W32kThreadUnlock(&TopLock);
        return NULL;
    }
    /* The hook may have moved the window below another top-level window */
    if (!W32kWindowAlive(Top) || (Top != Window && !W32kIsChildOf(Window, Top)))
    {
        W32kThreadUnlock(&Lock);
        W32kThreadUnlock(&TopLock);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Active = (PW32K_WINDOW)Input->Active;
    if (Top != Active && Input != W32kGetForegroundInputQueue() && W32kUseForegroundRight(W32Thread) &&
        !W32kSetForegroundLocked(W32Thread, Top, FALSE))
    {
        W32kThreadUnlock(&Lock);
        W32kThreadUnlock(&TopLock);
        return NULL;
    }
    if (Top != (PW32K_WINDOW)Input->Active &&
        (!W32kActivateLocked(Input, Top, FALSE, FALSE, 0, NULL) || Top != (PW32K_WINDOW)Input->Active))
    {
        W32kThreadUnlock(&Lock);
        W32kThreadUnlock(&TopLock);
        return NULL;
    }
    if (!W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&Lock);
        W32kThreadUnlock(&TopLock);
        return NULL;
    }
    Previous = W32kSetFocusWindow(Input, Window, FALSE);
    W32kThreadUnlock(&Lock);
    W32kThreadUnlock(&TopLock);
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
    BOOLEAN MenuEnds = Input->MenuOwner != NULL && Window == NULL;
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
    /* Before any callback, so that later input for the same windows stays behind the click that ended the menu */
    if (MenuEnds && Previous->Thread != NULL && W32kThreadQueue(Previous->Thread) != NULL)
        W32kReplayMenuMouse(W32kThreadQueue(Previous->Thread), PreviousHandle);
    if (W32kWindowAlive(Previous) && !(Previous->Flags & W32K_WINDOW_DESTROYING))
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
        Window = W32kValidateWindowToChange(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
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
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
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
        Input = W32kThreadInput(W32kGetCurrentThread());
        if (!WasDisabled && W32kWindowAlive(Window) && Input != NULL && (PW32K_WINDOW)Input->Focus == Window)
            W32kSetFocus(NULL);
        if (!WasDisabled && W32kWindowAlive(Window))
        {
            Window->Style |= WS_DISABLED;
            W32kUpdateWindowView(Window);
            W32kNotifyWinEvent(EVENT_OBJECT_STATECHANGE, Window, OBJID_WINDOW, 0);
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
    BOOLEAN Right;

    PAGED_CODE();

    if (Handle == NULL)
        return NULL;
    Input = W32kEnterCurrentInput(&W32Thread);
    if (Input == NULL)
        return NULL;
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return NULL;
    }
    if ((Window->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
        Previous = W32kWindowHandle((PW32K_WINDOW)Input->Active);
    else if (W32kWindowInput(Window) == Input)
    {
        if ((PW32K_WINDOW)Input->Active != Window && Input != W32kGetForegroundInputQueue() &&
            W32kUseForegroundRight(W32Thread))
        {
            Previous = W32kWindowHandle((PW32K_WINDOW)Input->Active);
            /* A window that is not visible leaves the right for the next one */
            Right = !(Window->Style & WS_VISIBLE);
            if (!W32kSetForegroundLocked(W32Thread, Window, FALSE))
                Previous = NULL;
            if (Right)
                W32kThreadQueue(W32Thread)->ForegroundRight = TRUE;
        }
        else
        {
            W32kActivateLocked(Input, Window, FALSE, TRUE, 0, &Previous);
        }
    }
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
    /* A window comes to the foreground only on the desktop that is shown */
    if (Window->Desktop != W32kGetInputDesktop())
    {
        W32kLeaveUser();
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
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    HWND Handle = NULL;

    PAGED_CODE();

    W32kEnterUserShared();
    /* A thread of another desktop than the one shown sees no foreground window */
    if (W32Thread == NULL || W32Thread->Desktop == NULL || W32Thread->Desktop == W32kGetInputDesktop())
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
        Window = W32kValidateWindowToChange(Handle);
        if (Window == NULL)
        {
            W32kLeaveUser();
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
    {
        if (W32Thread == NULL || W32Thread->FullState == NULL)
            return 0;
        W32kEnterUserShared();
        Queue = W32kThreadQueue(W32Thread);
        Result = (Queue != NULL) ? W32kReceivedMessageFlags(Queue) : 0;
        W32kLeaveUser();
        return Result;
    }
    if (W32Thread == NULL)
        return 0;
    /* This call makes a GUI thread of the caller, and one comes with its default input context */
    if (W32Thread->FullState == NULL)
    {
        W32kEnterUserExclusive();
        W32kEnsureThreadState(W32Thread);
        W32kLeaveUser();
    }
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
    ULONG CaretDpi;
    ULONG CallerDpi;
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

    if (ThreadId == HandleToULong(PsGetCurrentThreadId()) && W32kGetCurrentThread() != NULL)
    {
        /* The caller gets its message queue here when it has none yet */
        W32kEnterUserExclusive();
        Status = W32kEnsureThreadState(W32kGetCurrentThread());
        W32kLeaveUser();
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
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
            CaretDpi = W32kWindowVirtualDpi((PW32K_WINDOW)Input->Caret.Window);
            CallerDpi = W32kCallerVirtualDpi();
            /* The caret is kept in the pixels of its window */
            if (CaretDpi != 0 && CallerDpi == 0)
                W32kDpiConvertClientRect((PW32K_WINDOW)Input->Caret.Window, &Info.rcCaret, CaretDpi, FALSE);
            else if (CaretDpi == 0 && CallerDpi != 0)
                W32kDpiConvertClientRect((PW32K_WINDOW)Input->Caret.Window, &Info.rcCaret, CallerDpi, TRUE);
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

static
NTSTATUS
W32kCaptureConsoleRequest(
    _Out_writes_bytes_(Size) PVOID Captured,
    _In_reads_bytes_opt_(Length) PVOID Information,
    _In_ ULONG Length,
    _In_ ULONG Size)
{
    if (Length != Size || Information == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(Information, Size, sizeof(ULONG));
        RtlCopyMemory(Captured, Information, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kNotifyConsoleApplication(
    _In_reads_bytes_opt_(Length) PVOID Information,
    _In_ ULONG Length)
{
    W32K_CONSOLE_NOTIFY_APPLICATION Captured;
    PEPROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCaptureConsoleRequest(&Captured, Information, Length, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.ProcessId == 0 || !NT_SUCCESS(PsLookupProcessByProcessId(UlongToHandle(Captured.ProcessId), &Process)))
        return STATUS_INVALID_CID;
    /* TODO: startup feedback of a new console application */
    ObDereferenceObject(Process);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kSetConsoleWindowOwner(
    _In_reads_bytes_opt_(Length) PVOID Information,
    _In_ ULONG Length)
{
    W32K_CONSOLE_SET_WINDOW_OWNER Captured;
    PW32K_WINDOW Window;
    PETHREAD Thread;
    NTSTATUS Status;
    BOOLEAN Valid;

    PAGED_CODE();

    Status = W32kCaptureConsoleRequest(&Captured, Information, Length, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.ProcessId == 0 || Captured.ThreadId == 0 ||
        !NT_SUCCESS(PsLookupThreadByThreadId(UlongToHandle(Captured.ThreadId), &Thread)))
    {
        return STATUS_ACCESS_DENIED;
    }
    Valid = PsGetThreadProcessId(Thread) == UlongToHandle(Captured.ProcessId) &&
            !PsGetProcessExitProcessCalled(PsGetThreadProcess(Thread));
    ObDereferenceObject(Thread);
    if (!Valid)
        return STATUS_ACCESS_DENIED;

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Captured.Window);
    if (Window == NULL || Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        Status = STATUS_ACCESS_DENIED;
    }
    else
    {
        Window->ConsoleProcessId = Captured.ProcessId;
        Window->ConsoleThreadId = Captured.ThreadId;
        W32kMarkConsoleWindow(&Window->Header);
    }
    W32kLeaveUser();
    return Status;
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

    if (Command == W32K_CONSOLE_CONTROL_NOTIFY_APPLICATION)
        return W32kNotifyConsoleApplication(Information, Length);
    if (Command == W32K_CONSOLE_CONTROL_SET_WINDOW_OWNER)
        return W32kSetConsoleWindowOwner(Information, Length);
    /* TODO: the caret information of a console */
    if (Command != W32K_CONSOLE_CONTROL_SET_FOREGROUND)
        return STATUS_INVALID_INFO_CLASS;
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
    W32kMarkProcess(&W32kThreadForeground, Process);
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
    BOOLEAN Allowed;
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
    if (LockCode == LSFW_LOCK)
        Allowed = W32kForegroundLock.ProcessId == NULL && W32kMaySetForeground(W32Thread, FALSE);
    else
        Allowed = W32kIsMarkedProcess(&W32kForegroundLock, W32Thread->Process->Process);
    if (Allowed)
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
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Previous;
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
    {
        W32kLeaveUser();
        return;
    }
    W32kThreadLock(Window, &Lock);
    /* Without the task switcher, the window that was in front goes behind all others */
    Previous = W32kGetForegroundWindow();
    if (!AltTab && Previous != NULL && Previous != Window && W32Thread != NULL && W32kThreadInput(W32Thread) != NULL &&
        W32kMaySetForeground(W32Thread, FALSE))
        W32kSendToBottom(Previous);
    if (W32kWindowAlive(Window))
        W32kSetForegroundWindowLocked(Window, FALSE);
    if (AltTab && W32kWindowAlive(Window) && (Window->Style & WS_MINIMIZE) && W32kWindowQueue(Window) != NULL)
        W32kPostMessage(W32kWindowQueue(Window), W32kWindowHandle(Window), WM_SYSCOMMAND, SC_RESTORE, 0);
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
    UNREFERENCED_PARAMETER(ProcessId);

    if (Policy == 0)
        return TRUE;
    W32kSetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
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
