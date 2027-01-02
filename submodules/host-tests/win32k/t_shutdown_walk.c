/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What applications are asked and told when csrss ends the session, and which processes end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "subsystems/win/win32k/winsrv/shutdown.c"
#include "subsystems/win/win32k/winsrv/blockscreen.c"
#include <hostcheck.h>

#define APP_PID 40
#define WINLOGON_PID 20
#define NEVER 0xFFFFFFFFULL
#define SCREEN_WINDOW ((HWND)(ULONG_PTR)0x900)

/* When the window answers after a question and what it answers; the messages stay unanswered with NEVER */
typedef struct { DWORD Pid, Tid; ULONGLONG QueryDelay; LRESULT QueryAnswer; ULONGLONG EndDelay; BOOL Hung; } FAKE_WINDOW;
typedef struct { BOOL Used; ULONGLONG At; HWND Window; ULONG_PTR Question; LRESULT Answer; } FAKE_REPLY;

HINSTANCE UserServerInstance;
static FAKE_WINDOW Windows[4];
static FAKE_REPLY Replies[16];
static ULONG WindowCount;
static ULONGLONG Clock, ExitAt, ClickAt;
static UINT ClickId;
static CHAR Log[256];
static BOOL WasEnded, ScreenOpen;
static ULONG Screens, Dereferences;
static LPARAM LastEndParam;
static PUSER_BLOCK_SCREEN OpenScreen;
static SENDASYNCPROC Receiver;

static HWND WindowOf(ULONG Index) { return (HWND)(ULONG_PTR)(0x100 + Index); }
static FAKE_WINDOW *FakeOf(HWND Window)
{
    ULONG Index = (ULONG)((ULONG_PTR)Window - 0x100);

    HOST_CHECK(Index < WindowCount);
    return &Windows[Index];
}
static VOID Note(CHAR Kind, HWND Window)
{
    size_t Length = strlen(Log);

    HOST_CHECK(Length + 4 < sizeof(Log));
    snprintf(Log + Length, sizeof(Log) - Length, "%s%c%u", Length ? " " : "", Kind, (unsigned)((ULONG_PTR)Window - 0x100));
}

ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }
BOOL WINAPI IsWindow(HWND Window) { return ExitAt > Clock; }
BOOL WINAPI IsHungAppWindow(HWND Window) { return FakeOf(Window)->Hung; }
BOOL WINAPI IsWindowVisible(HWND Window) { return FALSE; }
HWND WINAPI GetShellWindow(VOID) { return NULL; }
ULONG_PTR WINAPI GetClassLongPtrW(HWND Window, INT Index) { return 1; }
UINT WINAPI GetDpiForSystem(VOID) { return 96; }
INT WINAPI GetSystemMetrics(INT Index) { return 100; }
HCURSOR WINAPI LoadCursorW(HINSTANCE Instance, LPCWSTR Name) { return NULL; }
ATOM WINAPI RegisterClassW(const WNDCLASSW *Class) { return 1; }
BOOL WINAPI ShowWindow(HWND Window, INT Command) { return TRUE; }
BOOL WINAPI SetForegroundWindow(HWND Window) { return TRUE; }
LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index) { return (LONG_PTR)OpenScreen; }
HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return malloc(Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }

HWND WINAPI CreateWindowExW(DWORD ExStyle, LPCWSTR Class, LPCWSTR Name, DWORD Style, INT X, INT Y, INT Width, INT Height,
                            HWND Parent, HMENU Menu, HINSTANCE Instance, LPVOID Parameter)
{
    HOST_CHECK(!ScreenOpen);
    OpenScreen = Parameter;
    ScreenOpen = TRUE;
    Screens++;
    return SCREEN_WINDOW;
}

BOOL WINAPI DestroyWindow(HWND Window)
{
    HOST_CHECK(Window == SCREEN_WINDOW && ScreenOpen);
    ScreenOpen = FALSE;
    return TRUE;
}

BOOL WINAPI EnumWindows(WNDENUMPROC Procedure, LPARAM Parameter)
{
    ULONG Index;

    for (Index = 0; Index < WindowCount; Index++)
        if (!Procedure(WindowOf(Index), Parameter))
            return FALSE;
    return TRUE;
}

DWORD WINAPI GetWindowThreadProcessId(HWND Window, LPDWORD ProcessId)
{
    *ProcessId = FakeOf(Window)->Pid;
    return FakeOf(Window)->Tid;
}

BOOL WINAPI SendMessageCallbackW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, SENDASYNCPROC Callback, ULONG_PTR Data)
{
    FAKE_WINDOW *Fake = FakeOf(Window);
    BOOL Query = (Message == WM_QUERYENDSESSION);
    ULONGLONG Delay = Query ? Fake->QueryDelay : Fake->EndDelay;
    ULONG Index;

    HOST_CHECK(Query || Message == WM_ENDSESSION);
    Note(Query ? 'q' : WParam ? 'E' : 'c', Window);
    LastEndParam = LParam;
    Receiver = Callback;
    if (Delay == NEVER)
        return TRUE;
    for (Index = 0; Replies[Index].Used; Index++)
        HOST_CHECK(Index + 1 < ARRAYSIZE(Replies));
    Replies[Index] = (FAKE_REPLY){ TRUE, Clock + Delay, Window, Data, Query ? Fake->QueryAnswer : 0 };
    return TRUE;
}

DWORD WINAPI MsgWaitForMultipleObjectsEx(DWORD Count, const HANDLE *Handles, DWORD Timeout, DWORD Mask, DWORD Flags)
{
    ULONGLONG Next = Clock + Timeout;
    ULONG Index;

    HOST_CHECK(Count == 1 && Timeout != INFINITE);
    for (Index = 0; Index < ARRAYSIZE(Replies); Index++)
        if (Replies[Index].Used && Replies[Index].At < Next)
            Next = Replies[Index].At;
    if (ScreenOpen && ClickAt < Next)
        Next = ClickAt;
    if (ExitAt <= Next)
    {
        Clock = max(Clock, ExitAt);
        return WAIT_OBJECT_0;
    }
    if (Next == Clock + Timeout)
    {
        Clock = Next;
        return WAIT_TIMEOUT;
    }
    Clock = max(Clock, Next);
    return WAIT_OBJECT_0 + 1;
}

BOOL WINAPI PeekMessageW(LPMSG Message, HWND Window, UINT First, UINT Last, UINT Remove)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Replies); Index++)
    {
        if (!Replies[Index].Used || Replies[Index].At > Clock)
            continue;
        Replies[Index].Used = FALSE;
        Receiver(Replies[Index].Window, WM_NULL, Replies[Index].Question, Replies[Index].Answer);
    }
    if (ScreenOpen && ClickAt <= Clock)
    {
        ClickAt = NEVER;
        BlockWindowProc(SCREEN_WINDOW, WM_COMMAND, MAKEWPARAM(ClickId, BN_CLICKED), 0);
    }
    return FALSE;
}

NTSTATUS NTAPI NtTerminateProcess(HANDLE Process, NTSTATUS Status) { WasEnded = TRUE; return STATUS_SUCCESS; }
NTSTATUS NTAPI NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Timeout != NULL && Timeout->QuadPart < 0);
    return STATUS_SUCCESS;
}
VOID NTAPI CsrDereferenceProcess(PCSR_PROCESS Process) { Dereferences++; }

static VOID Reset(VOID)
{
    memset(Windows, 0, sizeof(Windows));
    memset(Replies, 0, sizeof(Replies));
    WindowCount = 0;
    Clock = 1000;
    ExitAt = ClickAt = NEVER;
    ClickId = IDCANCEL;
}

static VOID Add(DWORD Tid, ULONGLONG QueryDelay, LRESULT QueryAnswer)
{
    HOST_CHECK(WindowCount < ARRAYSIZE(Windows));
    Windows[WindowCount++] = (FAKE_WINDOW){ APP_PID, Tid, QueryDelay, QueryAnswer };
}

static ULONG RunAs(ULONG_PTR Pid, ULONG Flags, ULONG Action, ULONG ShutdownFlags, BOOL AutoEnd, BOOLEAN FirstPhase)
{
    USER_SHUTDOWN_WALK Walk = { Flags, Action };
    CSR_PROCESS Process = { { (HANDLE)Pid } };
    ULONG Result;

    Walk.Requester = (HANDLE)(ULONG_PTR)WINLOGON_PID;
    Walk.HungAppTimeout = 5000;
    Walk.WaitToKillAppTimeout = 20000;
    Walk.AutoEndTasks = AutoEnd;
    Process.ShutdownFlags = ShutdownFlags;
    Log[0] = 0;
    WasEnded = FALSE;
    Screens = Dereferences = 0;
    UserShutdownWalk = &Walk;
    Result = UserServerShutdownProcess(&Process, Flags, FirstPhase);
    UserShutdownWalk = NULL;
    HOST_CHECK_MSG(!ScreenOpen, "the question stays on the screen");
    HOST_CHECK_MSG(Dereferences == (Result == CsrShutdownNonCsrProcess ? 0 : 1), "the process reference is lost or kept");
    return Result;
}

static ULONG Run(ULONG Flags) { return RunAs(APP_PID, Flags, Flags, 0, FALSE, TRUE); }

static VOID Expect(ULONG Result, ULONG Wanted, const CHAR *Messages, BOOL Ends, ULONG Asked)
{
    HOST_CHECK_MSG(Result == Wanted, "result %u, wanted %u (%s)", Result, Wanted, Log);
    HOST_CHECK_MSG(strcmp(Log, Messages) == 0, "messages '%s', wanted '%s'", Log, Messages);
    HOST_CHECK_MSG(WasEnded == Ends, "the process %s", WasEnded ? "was ended" : "still runs");
    HOST_CHECK_MSG(Screens == Asked, "%u questions, wanted %u", Screens, Asked);
}

static VOID TestAgrees(VOID)
{
    Reset();
    Add(1, 10, 1);
    Add(1, 10, 1);
    Expect(Run(EWX_LOGOFF), CsrShutdownCsrProcess, "q0 q1 E0 E1", TRUE, 0);
    HOST_CHECK_MSG(LastEndParam == ENDSESSION_LOGOFF, "a logoff is told as a shutdown");
    HOST_CHECK(Clock < 2000);

    Reset();
    Add(1, 10, 1);
    Expect(RunAs(APP_PID, EWX_LOGOFF, EWX_SHUTDOWN | EWX_REBOOT, 0, FALSE, TRUE), CsrShutdownCsrProcess, "q0 E0", TRUE, 0);
    HOST_CHECK_MSG(LastEndParam == 0, "a restart is told as a logoff");

    Reset();
    Expect(Run(EWX_LOGOFF), CsrShutdownNonCsrProcess, "", FALSE, 0);
    Add(1, 10, 1);
    Expect(RunAs(APP_PID, EWX_LOGOFF, 0, 0, FALSE, FALSE), CsrShutdownNonCsrProcess, "", FALSE, 0);
}

static VOID TestRefuses(VOID)
{
    Reset();
    Add(1, 10, 1);
    Add(1, 10, 0);
    Add(1, 10, 1);
    Expect(Run(EWX_LOGOFF), CsrShutdownCancelled, "q0 q1 c0 c1", FALSE, 1);
    HOST_CHECK_MSG(Clock >= 61000, "the question ended after %u ms", (unsigned)Clock);

    Reset();
    Add(1, 10, 0);
    ClickAt = 3000;
    Expect(Run(EWX_LOGOFF), CsrShutdownCancelled, "q0 c0", FALSE, 1);
    HOST_CHECK(Clock < 4000);

    Reset();
    Add(1, 10, 0);
    Add(1, 10, 1);
    ClickAt = 3000;
    ClickId = BLOCK_ID_FORCE;
    Expect(Run(EWX_LOGOFF), CsrShutdownCsrProcess, "q0 E0 E1", TRUE, 1);

    Reset();
    Add(1, 10, 0);
    ExitAt = 9000;
    Expect(Run(EWX_LOGOFF), CsrShutdownCsrProcess, "q0", TRUE, 1);

    Reset();
    Add(1, 10, 0);
    Expect(RunAs(APP_PID, EWX_LOGOFF, 0, 0, TRUE, TRUE), CsrShutdownCsrProcess, "q0 E0", TRUE, 0);
    Reset();
    Add(1, 10, 0);
    Expect(Run(EWX_FORCEIFHUNG), CsrShutdownCancelled, "q0 c0", FALSE, 1);
}

static VOID TestSilent(VOID)
{
    Reset();
    Add(1, 10, 1);
    Add(2, NEVER, 0);
    Expect(Run(EWX_LOGOFF), CsrShutdownCancelled, "q0 q1 c0", FALSE, 1);

    Reset();
    Add(2, 20000, 1);
    Add(2, 10, 1);
    Expect(Run(EWX_LOGOFF), CsrShutdownCsrProcess, "q0 q1 E0 E1", TRUE, 1);

    Reset();
    Add(2, 20000, 0);
    Expect(Run(EWX_LOGOFF), CsrShutdownCancelled, "q0 c0", FALSE, 1);

    Reset();
    Add(2, NEVER, 0);
    Add(2, NEVER, 0);
    Add(1, 10, 1);
    Expect(Run(EWX_FORCEIFHUNG), CsrShutdownCsrProcess, "q0 q2 E2", TRUE, 0);
    HOST_CHECK(Clock < 7000);

    Reset();
    Add(2, NEVER, 0);
    Windows[0].Hung = TRUE;
    Expect(Run(EWX_FORCEIFHUNG), CsrShutdownCsrProcess, "", TRUE, 0);
    HOST_CHECK(Clock == 1000);

    /* The answer of a window given up on arrives while the next one is asked */
    Reset();
    Add(1, 10, 1);
    Add(2, 10, 1);
    Add(3, 10, 1);
    Windows[0].EndDelay = 20010;
    Windows[1].EndDelay = 30;
    Expect(Run(EWX_LOGOFF), CsrShutdownCsrProcess, "q0 q1 q2 E0 E1 E2", TRUE, 0);
    HOST_CHECK_MSG(Clock == 1030 + 20000 + 30, "a late answer counted for another window: %u", (unsigned)Clock);
}

static VOID TestOthers(VOID)
{
    Reset();
    Add(1, 10, 0);
    Expect(Run(EWX_FORCE), CsrShutdownCsrProcess, "", TRUE, 0);
    Expect(RunAs(APP_PID, EWX_LOGOFF, 0, CsrShutdownSystem, FALSE, TRUE), CsrShutdownNonCsrProcess, "", FALSE, 0);
    Expect(RunAs(APP_PID, EWX_FORCE, 0, CsrShutdownOther, FALSE, TRUE), CsrShutdownNonCsrProcess, "", FALSE, 0);
    Expect(RunAs(APP_PID, EWX_SHUTDOWN, 1, CsrShutdownSystem, FALSE, TRUE), CsrShutdownCsrProcess, "q0 E0", FALSE, 0);
    Expect(RunAs(WINLOGON_PID, EWX_SHUTDOWN | EWX_FORCE, 1, 0, FALSE, TRUE), CsrShutdownCsrProcess, "", FALSE, 0);
}

int main(void)
{
    TestAgrees();
    TestRefuses();
    TestSilent();
    TestOthers();
    return HOST_CHECK_DONE();
}
