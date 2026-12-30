/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winlogon starts the user's shell while the desktop compositor's process is still being created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval winlogon_timeval
#include "base/system/winlogon/sas.c"
#if __has_include("base/system/winlogon/compositor.c")
#include "base/system/winlogon/compositor.c"
#endif
#undef timeval

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define SAS_WINDOW ((HWND)0x5A5)
#define USER_TOKEN ((HANDLE)0x100)
#define TOKEN_COPY ((HANDLE)0x200)
#define PROCESS_BASE 0x1000
#define THREAD_BASE 0x2000
#define MAX_PENDING 8
#define COMPOSITOR_TIMER 2

typedef struct _POSTED_MESSAGE
{
    UINT Message;
    WPARAM wParam;
    LPARAM lParam;
} POSTED_MESSAGE;

static unsigned Checks, Failures;
static WLSESSION TestSession;
PWLSESSION WLSession = &TestSession;

static LPTHREAD_START_ROUTINE Work[MAX_PENDING];
static PVOID WorkContext[MAX_PENDING];
static POSTED_MESSAGE Messages[MAX_PENDING];
static int WorkCount, WorkDone, MessageCount, MessageDone;
static int Creations, CreationsBeforeShell, Shells, Tokens, Environments, ProcessHandles, ThreadHandles;
static int Waits, Unwaits, EndedProcesses;
static HANDLE LastWaitProcess, LastEnded;
static DWORD ExitCode;
static BOOL CreationWorks, QueueWorks, PostWorks, TimerSet;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}
const char *wine_dbgstr_wn(const WCHAR *String, int Count) { return ""; }
NTSTATUS NTAPI RtlAdjustPrivilege(ULONG Privilege, BOOLEAN Enable, BOOLEAN Client, PBOOLEAN Old) { *Old = TRUE; return STATUS_SUCCESS; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes) { return calloc(1, Bytes); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
DWORD WINAPI GetLastError(VOID) { return 0; }
DWORD WINAPI GetTickCount(VOID) { return 0; }
LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Desired, PHKEY Result) { return ERROR_FILE_NOT_FOUND; }
BOOL WINAPI ImpersonateLoggedOnUser(HANDLE Token) { return TRUE; }
BOOL WINAPI RevertToSelf(VOID) { return TRUE; }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL ManualReset, BOOL InitialState, LPCWSTR Name) { return (HANDLE)0x300; }
BOOL WINAPI ResetEvent(HANDLE Event) { return TRUE; }
BOOL WINAPI PeekMessageW(LPMSG Msg, HWND Window, UINT First, UINT Last, UINT Remove) { return FALSE; }
DWORD WINAPI MsgWaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout, DWORD Mask) { return WAIT_OBJECT_0; }
LONG_PTR WINAPI GetWindowLongPtrA(HWND Window, INT Index) { return (LONG_PTR)&TestSession; }
LRESULT WINAPI DefWindowProcA(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam) { return 0; }

UINT_PTR WINAPI SetTimer(HWND Window, UINT_PTR Id, UINT Elapse, TIMERPROC Procedure)
{
    CHECK(Window == SAS_WINDOW);
    if (Id == COMPOSITOR_TIMER)
        TimerSet = TRUE;
    return Id;
}

BOOL WINAPI KillTimer(HWND Window, UINT_PTR Id)
{
    CHECK(Window == SAS_WINDOW);
    if (Id == COMPOSITOR_TIMER)
        TimerSet = FALSE;
    return TRUE;
}

UINT WINAPI GetSystemDirectoryW(LPWSTR Buffer, UINT Size)
{
    static const WCHAR Directory[] = { 'C', ':', '\\', 'S', 0 };

    memcpy(Buffer, Directory, sizeof(Directory));
    return ARRAYSIZE(Directory) - 1;
}

BOOL WINAPI CreateEnvironmentBlock(LPVOID *Environment, HANDLE Token, BOOL Inherit)
{
    Environments++;
    *Environment = malloc(1);
    return TRUE;
}

BOOL WINAPI DestroyEnvironmentBlock(LPVOID Environment)
{
    Environments--;
    free(Environment);
    return TRUE;
}

BOOL WINAPI DuplicateTokenEx(HANDLE Token, DWORD Access, LPSECURITY_ATTRIBUTES Attributes, SECURITY_IMPERSONATION_LEVEL Level,
                             TOKEN_TYPE Type, PHANDLE Copy)
{
    CHECK(Token == USER_TOKEN);
    Tokens++;
    *Copy = TOKEN_COPY;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    ULONG_PTR Value = (ULONG_PTR)Handle;

    if (Handle == TOKEN_COPY)
        Tokens--;
    else if (Value >= THREAD_BASE)
        ThreadHandles--;
    else if (Value >= PROCESS_BASE)
        ProcessHandles--;
    return TRUE;
}

BOOL WINAPI CreateProcessAsUserW(HANDLE Token, LPCWSTR Application, LPWSTR CommandLine, LPSECURITY_ATTRIBUTES ProcessAttributes,
                                 LPSECURITY_ATTRIBUTES ThreadAttributes, BOOL Inherit, DWORD Flags, LPVOID Environment,
                                 LPCWSTR Directory, LPSTARTUPINFOW StartupInfo, LPPROCESS_INFORMATION Information)
{
    CHECK(Token == TOKEN_COPY && Tokens >= 1);
    CHECK(Environment != NULL && Environments >= 1);
    Creations++;
    if (Shells == 0)
        CreationsBeforeShell++;
    if (!CreationWorks)
        return FALSE;
    Information->hProcess = (HANDLE)(ULONG_PTR)(PROCESS_BASE + Creations);
    Information->hThread = (HANDLE)(ULONG_PTR)(THREAD_BASE + Creations);
    ProcessHandles++;
    ThreadHandles++;
    return TRUE;
}

BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD Code)
{
    CHECK(Process == TestSession.DwmProcess && Process != NULL);
    *Code = ExitCode;
    return TRUE;
}

BOOL WINAPI TerminateProcess(HANDLE Process, UINT Code)
{
    EndedProcesses++;
    LastEnded = Process;
    return TRUE;
}

BOOL WINAPI QueueUserWorkItem(LPTHREAD_START_ROUTINE Function, PVOID Context, ULONG Flags)
{
    if (!QueueWorks || WorkCount == MAX_PENDING)
        return FALSE;
    CHECK(Flags & WT_EXECUTELONGFUNCTION);
    Work[WorkCount] = Function;
    WorkContext[WorkCount++] = Context;
    return TRUE;
}

BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    CHECK(Window == SAS_WINDOW);
    if (!PostWorks || MessageCount == MAX_PENDING)
        return FALSE;
    Messages[MessageCount].Message = Message;
    Messages[MessageCount].wParam = wParam;
    Messages[MessageCount++].lParam = lParam;
    return TRUE;
}

BOOL WINAPI RegisterWaitForSingleObject(PHANDLE Wait, HANDLE Process, WAITORTIMERCALLBACK Callback, PVOID Context,
                                        ULONG Milliseconds, ULONG Flags)
{
    Waits++;
    LastWaitProcess = Process;
    *Wait = (HANDLE)0x400;
    return TRUE;
}

BOOL WINAPI UnregisterWaitEx(HANDLE Wait, HANDLE Completion)
{
    Unwaits++;
    return TRUE;
}

static BOOL WINAPI ActivateShell(PVOID Context, PWSTR Desktop, PWSTR Script, PVOID Environment)
{
    Shells++;
    return TRUE;
}

static VOID RunOneWork(VOID)
{
    int Item = WorkDone;

    CHECK(Item < WorkCount);
    if (Item == WorkCount)
        return;
    WorkDone++;
    Work[Item](WorkContext[Item]);
}

static VOID RunWork(VOID)
{
    while (WorkDone < WorkCount)
        RunOneWork();
}

static VOID RunMessages(VOID)
{
    while (MessageDone < MessageCount)
    {
        POSTED_MESSAGE Message = Messages[MessageDone++];

        SASWindowProc(SAS_WINDOW, Message.Message, Message.wParam, Message.lParam);
    }
}

static VOID Tick(VOID)
{
    CHECK(TimerSet);
    if (TimerSet)
        SASWindowProc(SAS_WINDOW, WM_TIMER, COMPOSITOR_TIMER, 0);
}

static VOID SignIn(BOOL Works)
{
    memset(&TestSession, 0, sizeof(TestSession));
    TestSession.SASWindow = SAS_WINDOW;
    TestSession.UserToken = USER_TOKEN;
    TestSession.LogonState = STATE_LOGGED_ON;
    TestSession.Gina.Functions.WlxActivateUserShell = ActivateShell;
    WorkCount = WorkDone = MessageCount = MessageDone = 0;
    Creations = CreationsBeforeShell = Shells = 0;
    Waits = Unwaits = EndedProcesses = 0;
    LastWaitProcess = LastEnded = NULL;
    CreationWorks = Works;
    ExitCode = 1;
    QueueWorks = PostWorks = TRUE;
    CHECK(StartUserShell(&TestSession));
}

static VOID CheckReleased(int Processes)
{
    CHECK(Tokens == 0);
    CHECK(Environments == 0);
    CHECK(ThreadHandles == 0);
    CHECK(ProcessHandles == Processes);
}

/* Nothing of a case is left when the next one starts */
static VOID SignOut(VOID)
{
    StopDesktopCompositorWatch(&TestSession);
    CHECK(WorkDone == WorkCount);
    CHECK(MessageDone == MessageCount);
    CHECK(TestSession.DwmProcess == NULL && TestSession.DwmWait == NULL);
    CHECK(Waits == Unwaits);
    CHECK(!TimerSet);
    CheckReleased(0);
}

static HANDLE Process(int Creation)
{
    return (HANDLE)(ULONG_PTR)(PROCESS_BASE + Creation);
}

int main(void)
{
    /* The shell comes up while the compositor's process is still being created */
    SignIn(TRUE);
    CHECK(Shells == 1);
    CHECK(CreationsBeforeShell == 0);
    RestartDesktopCompositor(&TestSession);
    CHECK(WorkCount == 1);
    RunWork();
    RunMessages();
    CHECK(Creations == 1);
    CHECK(TestSession.DwmProcess == Process(1));
    CHECK(Waits == 1 && LastWaitProcess == Process(1));
    CHECK(!TimerSet);
    CheckReleased(1);

    /* It is started again after it exits */
    SASWindowProc(SAS_WINDOW, WL_WM_DWM_EXITED, TestSession.DwmGeneration, 0);
    CHECK(TestSession.DwmProcess == NULL && Unwaits == 1);
    CheckReleased(0);
    Tick();
    RunWork();
    RunMessages();
    CHECK(Creations == 2 && Waits == 2 && TestSession.DwmProcess == Process(2));
    CheckReleased(1);
    SignOut();

    /* One that says the display cannot be composed is left alone until the next request */
    SignIn(TRUE);
    RunWork();
    RunMessages();
    ExitCode = DWM_E_COMPOSITIONDISABLED;
    SASWindowProc(SAS_WINDOW, WL_WM_DWM_EXITED, TestSession.DwmGeneration, 0);
    CHECK(TestSession.DwmProcess == NULL && Unwaits == 1 && !TimerSet && WorkCount == 1);
    CheckReleased(0);
    RestartDesktopCompositor(&TestSession);
    CHECK(WorkCount == 2);
    RunWork();
    RunMessages();
    CHECK(TestSession.DwmProcess == Process(2));
    SignOut();

    /* An exit of an earlier compositor does not touch the current one */
    SignIn(TRUE);
    RunWork();
    RunMessages();
    SASWindowProc(SAS_WINDOW, WL_WM_DWM_EXITED, TestSession.DwmGeneration - 1, 0);
    CHECK(TestSession.DwmProcess == Process(1) && Unwaits == 0 && !TimerSet);
    SignOut();

    /* A compositor that appears after the user signed out is ended */
    SignIn(TRUE);
    StopDesktopCompositorWatch(&TestSession);
    CHECK(!TimerSet);
    RunWork();
    RunMessages();
    CHECK(TestSession.DwmProcess == NULL && Waits == 0);
    CHECK(EndedProcesses == 1 && LastEnded == Process(1));
    SignOut();

    /* So is one whose message the session has not seen when the user signs out */
    SignIn(TRUE);
    RunWork();
    StopDesktopCompositorWatch(&TestSession);
    CHECK(EndedProcesses == 1 && LastEnded == Process(1));
    RunMessages();
    CHECK(TestSession.DwmProcess == NULL && Waits == 0 && EndedProcesses == 1);
    SignOut();

    /* The next user gets a compositor although the first one is still being created */
    SignIn(TRUE);
    StopDesktopCompositorWatch(&TestSession);
    RestartDesktopCompositor(&TestSession);
    CHECK(WorkCount == 2 && Tokens == 2 && Environments == 2);
    RunOneWork();
    RunMessages();
    CHECK(TestSession.DwmProcess == NULL && EndedProcesses == 1 && LastEnded == Process(1));
    CHECK(TimerSet && Tokens == 1 && Environments == 1);
    RunOneWork();
    RunMessages();
    CHECK(TestSession.DwmProcess == Process(2) && EndedProcesses == 1 && Waits == 1);
    CheckReleased(1);
    SignOut();

    /* A creation that fails leaves the session able to try again */
    SignIn(FALSE);
    RunWork();
    RunMessages();
    CHECK(Shells == 1 && Creations == 1 && TestSession.DwmProcess == NULL && Waits == 0);
    CheckReleased(0);
    CreationWorks = TRUE;
    RestartDesktopCompositor(&TestSession);
    RunWork();
    RunMessages();
    CHECK(TestSession.DwmProcess == Process(2));
    CheckReleased(1);
    SignOut();

    /* So does a work item that cannot be queued */
    SignIn(TRUE);
    StopDesktopCompositorWatch(&TestSession);
    RunWork();
    RunMessages();
    QueueWorks = FALSE;
    RestartDesktopCompositor(&TestSession);
    CHECK(WorkCount == 1 && !TimerSet);
    CheckReleased(0);
    QueueWorks = TRUE;
    RestartDesktopCompositor(&TestSession);
    CHECK(WorkCount == 2);
    RunWork();
    RunMessages();
    CHECK(TestSession.DwmProcess == Process(2));
    SignOut();

    /* The timer finds a compositor whose message was lost, and waits while there is none yet */
    SignIn(TRUE);
    PostWorks = FALSE;
    Tick();
    CHECK(TimerSet && WorkCount == 1 && TestSession.DwmProcess == NULL);
    RunWork();
    CHECK(MessageCount == 0 && TestSession.DwmProcess == NULL);
    Tick();
    CHECK(TestSession.DwmProcess == Process(1) && Waits == 1 && EndedProcesses == 0);
    CHECK(WorkCount == 1 && !TimerSet);
    CheckReleased(1);
    SignOut();

    /* So does the next request for a compositor */
    SignIn(TRUE);
    PostWorks = FALSE;
    RunWork();
    PostWorks = TRUE;
    RestartDesktopCompositor(&TestSession);
    CHECK(TestSession.DwmProcess == Process(1) && WorkCount == 1 && Waits == 1);
    SignOut();

    /* A creation that failed and whose message was lost is tried again */
    SignIn(FALSE);
    PostWorks = FALSE;
    RunWork();
    CreationWorks = PostWorks = TRUE;
    Tick();
    CHECK(WorkCount == 2);
    RunWork();
    RunMessages();
    CHECK(TestSession.DwmProcess == Process(2) && Waits == 1);
    SignOut();

    /* A lost message of an earlier user's compositor does not touch the next one */
    SignIn(TRUE);
    PostWorks = FALSE;
    StopDesktopCompositorWatch(&TestSession);
    RestartDesktopCompositor(&TestSession);
    RunOneWork();
    CHECK(EndedProcesses == 1 && LastEnded == Process(1));
    Tick();
    CHECK(TestSession.DwmProcess == NULL && WorkCount == 2);
    RunOneWork();
    Tick();
    CHECK(TestSession.DwmProcess == Process(2) && EndedProcesses == 1 && Waits == 1);
    SignOut();

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
