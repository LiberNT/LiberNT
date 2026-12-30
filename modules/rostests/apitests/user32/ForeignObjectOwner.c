/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which program a hook or timer on another program's window counts for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* What Windows 11 does */
static const struct
{
    BOOL HookCountsForCaller;
    BOOL HookAllowedAtTargetLimit;
    BOOL TimerAllowed;
    DWORD TimerError;
} Expected = { TRUE, TRUE, FALSE, ERROR_ACCESS_DENIED };

static HANDLE Ready, Next;

static HANDLE
OpenStep(DWORD ProcessId, const char *Name)
{
    char Buffer[64];

    sprintf(Buffer, "ForeignObjectOwner-%s-%lu", Name, ProcessId);
    return CreateEventA(NULL, FALSE, FALSE, Buffer);
}

static void
GetChildTitle(DWORD ParentId, WCHAR Title[64])
{
    wsprintfW(Title, L"ForeignObjectOwner child of %lu", ParentId);
}

static DWORD
Count(HANDLE Process)
{
    return GetGuiResources(Process, GR_USEROBJECTS);
}

static void
Child(DWORD ParentId)
{
    WCHAR Title[64];
    HWND Window;
    DWORD Error;

    GetChildTitle(ParentId, Title);
    Window = CreateWindowExW(0, L"STATIC", Title, WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    Ready = OpenStep(ParentId, "Ready");
    Next = OpenStep(ParentId, "Next");
    SetEvent(Ready);
    WaitForSingleObject(Next, INFINITE);

    SetLastError(0xdeadbeef);
    while (CreateMenu())
        ;
    Error = GetLastError();
    ok(Error == ERROR_NO_MORE_USER_HANDLES, "the limit gave error %lu\n", Error);
    SetEvent(Ready);
    WaitForSingleObject(Next, INFINITE);
}

static void
TestHook(const PROCESS_INFORMATION *Process, BOOL Allowed)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    DWORD Own = Count(GetCurrentProcess()), Other = Count(Process->hProcess);
    HHOOK Hook;

    SetLastError(0xdeadbeef);
    Hook = SetWindowsHookExW(WH_GETMESSAGE, (HOOKPROC)GetProcAddress(Module, "DefWindowProcW"), Module, Process->dwThreadId);
    ok((Hook != NULL) == Allowed, "hook %p, error %lu\n", Hook, GetLastError());
    if (!Hook)
        return;
    ok(Count(GetCurrentProcess()) == Own + (Expected.HookCountsForCaller ? 1 : 0), "the caller has %lu objects, before %lu\n",
       Count(GetCurrentProcess()), Own);
    ok(Count(Process->hProcess) == Other + (Expected.HookCountsForCaller ? 0 : 1), "the hooked program has %lu objects, before %lu\n",
       Count(Process->hProcess), Other);
    ok(UnhookWindowsHookEx(Hook), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    ok(Count(GetCurrentProcess()) == Own, "the caller is left with %lu objects, before %lu\n", Count(GetCurrentProcess()), Own);
    ok(Count(Process->hProcess) == Other, "the hooked program is left with %lu objects, before %lu\n", Count(Process->hProcess), Other);
}

static void
TestTimer(const PROCESS_INFORMATION *Process, HWND Window)
{
    DWORD Own = Count(GetCurrentProcess()), Other = Count(Process->hProcess), Error;
    UINT_PTR Timer;

    SetLastError(0xdeadbeef);
    Timer = SetTimer(Window, 77, USER_TIMER_MAXIMUM, NULL);
    Error = GetLastError();
    ok((Timer != 0) == Expected.TimerAllowed, "timer %Iu, error %lu\n", Timer, Error);
    if (!Expected.TimerAllowed)
    {
        ok(Error == Expected.TimerError, "error %lu instead of %lu\n", Error, Expected.TimerError);
        ok(Count(GetCurrentProcess()) == Own, "the caller has %lu objects, before %lu\n", Count(GetCurrentProcess()), Own);
        ok(Count(Process->hProcess) == Other, "the window's program has %lu objects, before %lu\n", Count(Process->hProcess), Other);
    }
    if (Timer)
        KillTimer(Window, 77);
}

typedef struct
{
    HANDLE Ready, Leave;
    DWORD HookThread;
    HHOOK Hook;
    HWND Window;
} HELPER;

static UINT HookCalls;

static LRESULT CALLBACK
FilterProc(int Code, WPARAM wParam, LPARAM lParam)
{
    HookCalls++;
    return 0;
}

static DWORD WINAPI
HelperThread(PVOID Parameter)
{
    HELPER *Helper = Parameter;

    Helper->Window = CreateWindowExW(0, L"STATIC", NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    if (Helper->HookThread)
        Helper->Hook = SetWindowsHookExW(WH_MSGFILTER, FilterProc, NULL, Helper->HookThread);
    SetEvent(Helper->Ready);
    WaitForSingleObject(Helper->Leave, INFINITE);
    return 0;
}

static UINT
CallFilter(void)
{
    MSG Message = { 0 };

    HookCalls = 0;
    CallMsgFilterW(&Message, MSGF_USER);
    return HookCalls;
}

static void
TestThreads(void)
{
    HELPER Helper = { CreateEventW(NULL, FALSE, FALSE, NULL), CreateEventW(NULL, FALSE, FALSE, NULL) };
    DWORD Before = Count(GetCurrentProcess()), Objects;
    HANDLE Thread;
    HHOOK Hook;

    ok(Helper.Ready && Helper.Leave, "CreateEvent failed with %lu\n", GetLastError());

    winetest_push_context("the hooked thread ends");
    Thread = CreateThread(NULL, 0, HelperThread, &Helper, 0, NULL);
    WaitForSingleObject(Helper.Ready, INFINITE);
    Objects = Count(GetCurrentProcess());
    Hook = SetWindowsHookExW(WH_MSGFILTER, FilterProc, NULL, GetThreadId(Thread));
    ok(Hook != NULL, "SetWindowsHookEx failed with %lu\n", GetLastError());
    ok(Count(GetCurrentProcess()) == Objects + 1, "%lu objects, before %lu\n", Count(GetCurrentProcess()), Objects);
    ok(SetTimer(Helper.Window, 77, USER_TIMER_MAXIMUM, NULL) != 0, "SetTimer failed with %lu\n", GetLastError());
    ok(Count(GetCurrentProcess()) == Objects + 2, "%lu objects, before %lu\n", Count(GetCurrentProcess()), Objects);
    SetEvent(Helper.Leave);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(!UnhookWindowsHookEx(Hook), "the hook is still there\n");
    /* Windows 11 goes on counting a hook whose thread has ended */
    Objects = Count(GetCurrentProcess());
    ok(Objects == Before || broken(Objects == Before + 1), "%lu objects, before %lu\n", Objects, Before);
    Before = Objects;
    winetest_pop_context();

    winetest_push_context("the installing thread ends");
    Helper.HookThread = GetCurrentThreadId();
    Thread = CreateThread(NULL, 0, HelperThread, &Helper, 0, NULL);
    WaitForSingleObject(Helper.Ready, INFINITE);
    ok(Helper.Hook != NULL, "no hook\n");
    ok(CallFilter() == 1, "the hook was called %u times\n", HookCalls);
    SetEvent(Helper.Leave);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(CallFilter() == 0, "the hook was called %u times\n", HookCalls);
    ok(!UnhookWindowsHookEx(Helper.Hook), "the hook is still there\n");
    ok(Count(GetCurrentProcess()) == Before, "%lu objects, before %lu\n", Count(GetCurrentProcess()), Before);
    winetest_pop_context();

    CloseHandle(Helper.Ready);
    CloseHandle(Helper.Leave);
}

static void
TestHookedProgramEnds(const PROCESS_INFORMATION *Process)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    DWORD Own = Count(GetCurrentProcess()), Objects;
    HHOOK Hook;

    Hook = SetWindowsHookExW(WH_GETMESSAGE, (HOOKPROC)GetProcAddress(Module, "DefWindowProcW"), Module, Process->dwThreadId);
    ok(Hook != NULL, "SetWindowsHookEx failed with %lu\n", GetLastError());
    ok(Count(GetCurrentProcess()) == Own + 1, "%lu objects, before %lu\n", Count(GetCurrentProcess()), Own);
    SetEvent(Next);
    winetest_wait_child_process(Process->hProcess);
    ok(!UnhookWindowsHookEx(Hook), "the hook is still there\n");
    Objects = Count(GetCurrentProcess());
    ok(Objects == Own || broken(Objects == Own + 1), "%lu objects, before %lu\n", Objects, Own);
}

START_TEST(ForeignObjectOwner)
{
    char Command[MAX_PATH + 48];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char **Arguments;
    WCHAR Title[64];
    BOOL Created;
    HWND Window;

    if (winetest_get_mainargs(&Arguments) > 2)
    {
        Child(strtoul(Arguments[2], NULL, 10));
        return;
    }

    TestThreads();

    Ready = OpenStep(GetCurrentProcessId(), "Ready");
    Next = OpenStep(GetCurrentProcessId(), "Next");
    ok(Ready && Next, "CreateEvent failed with %lu\n", GetLastError());
    sprintf(Command, "\"%s\" ForeignObjectOwner %lu", Arguments[0], GetCurrentProcessId());
    Created = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Created, "CreateProcess failed with %lu\n", GetLastError());
    if (!Created)
        return;

    WaitForSingleObject(Ready, INFINITE);
    GetChildTitle(GetCurrentProcessId(), Title);
    Window = FindWindowW(L"Static", Title);
    ok(Window != NULL, "the child's window was not found\n");
    winetest_push_context("below the limit");
    TestHook(&Process, TRUE);
    TestTimer(&Process, Window);
    winetest_pop_context();

    SetEvent(Next);
    WaitForSingleObject(Ready, INFINITE);
    winetest_push_context("the other program is at its limit");
    TestHook(&Process, Expected.HookAllowedAtTargetLimit);
    TestTimer(&Process, Window);
    winetest_pop_context();

    TestHookedProgramEnds(&Process);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(Ready);
    CloseHandle(Next);
}
