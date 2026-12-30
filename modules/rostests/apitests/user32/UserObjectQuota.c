/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the limit of USER objects per process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>
#include <imm.h>

static HWND Window;

static VOID CALLBACK
TimerProc(HWND hwnd, UINT Message, UINT_PTR Id, DWORD Time)
{
}

static LRESULT CALLBACK
HookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static VOID CALLBACK
EventProc(HWINEVENTHOOK Hook, DWORD Event, HWND hwnd, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
}

static HANDLE CreateThreadTimer(void) { return (HANDLE)SetTimer(NULL, 0, USER_TIMER_MAXIMUM, TimerProc); }
static BOOL DestroyThreadTimer(HANDLE Object) { return KillTimer(NULL, (UINT_PTR)Object); }
static HANDLE CreateWindowTimer(void) { return (HANDLE)SetTimer(Window, 77, USER_TIMER_MAXIMUM, NULL); }
static BOOL DestroyWindowTimer(HANDLE Object) { return KillTimer(Window, 77); }
static HANDLE CreatePopup(void) { return CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL); }
static HANDLE CreateEdit(void) { return CreateWindowExW(0, L"EDIT", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL); }
static HANDLE CreateAnsiEdit(void) { return CreateWindowExA(0, "EDIT", "", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL); }
static HANDLE CreateInputContext(void) { return ImmCreateContext(); }
static HANDLE CreateBarMenu(void) { return CreateMenu(); }
static HANDLE CreateContextMenu(void) { return CreatePopupMenu(); }
static HANDLE CreateThreadHook(void) { return SetWindowsHookExW(WH_GETMESSAGE, HookProc, NULL, GetCurrentThreadId()); }
static HANDLE CreatePositions(void) { return BeginDeferWindowPos(1); }

static HANDLE
CreateBlankCursor(void)
{
    static const BYTE Mask[8];

    return CreateCursor(NULL, 0, 0, 8, 8, Mask, Mask);
}

static HANDLE
CreateBlankIcon(void)
{
    static const BYTE Mask[8];

    return CreateIcon(NULL, 8, 8, 1, 1, Mask, Mask);
}

static HANDLE
CreateAccelerators(void)
{
    ACCEL Accelerator = { FVIRTKEY, 'A', 1 };

    return CreateAcceleratorTableW(&Accelerator, 1);
}

static HANDLE
CreateEventHook(void)
{
    return SetWinEventHook(EVENT_MIN, EVENT_MIN, NULL, EventProc, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
}

static const struct
{
    const char *Name;
    HANDLE (*Create)(void);
    BOOL (*Destroy)(HANDLE);
} Types[] =
{
    { "thread timer", CreateThreadTimer, DestroyThreadTimer },
    { "window timer", CreateWindowTimer, DestroyWindowTimer },
    { "window", CreatePopup, (BOOL (*)(HANDLE))DestroyWindow },
    { "edit control", CreateEdit, (BOOL (*)(HANDLE))DestroyWindow },
    { "ANSI edit control", CreateAnsiEdit, (BOOL (*)(HANDLE))DestroyWindow },
    { "input context", CreateInputContext, (BOOL (*)(HANDLE))ImmDestroyContext },
    { "menu", CreateBarMenu, (BOOL (*)(HANDLE))DestroyMenu },
    { "popup menu", CreateContextMenu, (BOOL (*)(HANDLE))DestroyMenu },
    { "cursor", CreateBlankCursor, (BOOL (*)(HANDLE))DestroyCursor },
    { "icon", CreateBlankIcon, (BOOL (*)(HANDLE))DestroyIcon },
    { "accelerator table", CreateAccelerators, (BOOL (*)(HANDLE))DestroyAcceleratorTable },
    { "hook", CreateThreadHook, (BOOL (*)(HANDLE))UnhookWindowsHookEx },
    { "event hook", CreateEventHook, (BOOL (*)(HANDLE))UnhookWinEvent },
    { "window position list", CreatePositions, (BOOL (*)(HANDLE))EndDeferWindowPos },
};

static DWORD
CountObjects(void)
{
    return GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
}

static DWORD
ReadQuota(void)
{
    DWORD Quota = 0, Size = sizeof(Quota);
    LSTATUS Status = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Windows",
                                  L"USERProcessHandleQuota", RRF_RT_REG_DWORD, NULL, &Quota, &Size);

    ok(Status == ERROR_SUCCESS, "USERProcessHandleQuota could not be read, error %ld\n", Status);
    return Quota;
}

static void
TestOneOfEach(DWORD Expected)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        HANDLE Object;
        DWORD Error, Count = CountObjects();

        winetest_push_context("%s", Types[i].Name);
        SetLastError(0xdeadbeef);
        Object = Types[i].Create();
        Error = GetLastError();
        if (Expected)
        {
            ok(Object == NULL, "an object was created above the limit\n");
            ok(Error == Expected, "error %lu instead of %lu\n", Error, Expected);
            ok(CountObjects() == Count, "%lu objects instead of %lu\n", CountObjects(), Count);
        }
        else
        {
            ok(Object != NULL, "no object was created, error %lu\n", Error);
            ok(CountObjects() == Count + 1, "%lu objects instead of %lu\n", CountObjects(), Count + 1);
        }
        if (Object)
        {
            ok(Types[i].Destroy(Object), "the object was not destroyed, error %lu\n", GetLastError());
            ok(CountObjects() == Count, "%lu objects are left instead of %lu\n", CountObjects(), Count);
        }
        winetest_pop_context();
    }
}

static void
TestOtherProcess(void)
{
    char Command[MAX_PATH + 32];
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup = { sizeof(Startup) };
    char **Arguments;
    BOOL Created;

    winetest_get_mainargs(&Arguments);
    sprintf(Command, "\"%s\" UserObjectQuota child", Arguments[0]);
    Created = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Created, "CreateProcess failed with %lu\n", GetLastError());
    if (Created)
    {
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}

static void
TestFailedTimers(void)
{
    UINT i, Timers = 0;

    for (i = 0; i < 0x10000 && Timers == 0; i++)
    {
        if (CreateThreadTimer())
            Timers++;
    }
    ok(Timers == 0, "%u timers were created above the limit\n", Timers);
}

static void
TestHugePositionList(void)
{
    DWORD Count = CountObjects();
    HDWP Positions = BeginDeferWindowPos(MAXLONG);

    ok(Positions == NULL, "a list of %d positions was created\n", MAXLONG);
    if (Positions)
        EndDeferWindowPos(Positions);
    ok(CountObjects() == Count, "%lu objects instead of %lu\n", CountObjects(), Count);
}

static DWORD WINAPI
LeaveObject(PVOID Create)
{
    return ((HANDLE (*)(void))Create)() != NULL;
}

static void
TestThreadEnd(HANDLE (*Create)(void), const char *Name, DWORD Left)
{
    DWORD Created = FALSE, Count = CountObjects();
    HANDLE Thread = CreateThread(NULL, 0, LeaveObject, Create, 0, NULL);

    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Created);
    CloseHandle(Thread);
    ok(Created, "%s: the thread created nothing\n", Name);
    ok(CountObjects() == Count + Left, "%s: %ld objects are left after the thread instead of %lu\n", Name,
       (LONG)(CountObjects() - Count), Left);
}

static LRESULT CALLBACK
OwnProcedure(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* Each other form of a window procedure is an object that stays longer than the window */
static void
TestCallProcedures(void)
{
    WNDCLASSW Class = { 0 };
    DWORD Count;
    HWND Popup;

    Class.lpfnWndProc = OwnProcedure;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"UserObjectQuotaProcedure";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());
    Popup = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    Count = CountObjects();
    ok(Popup != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (!Popup)
        return;
    SetWindowLongPtrA(Popup, GWLP_WNDPROC, (LONG_PTR)DefWindowProcA);
    ok(CountObjects() == Count + 1, "%lu objects instead of %lu\n", CountObjects(), Count + 1);
    GetWindowLongPtrW(Popup, GWLP_WNDPROC);
    ok(CountObjects() == Count + 2, "%lu objects instead of %lu\n", CountObjects(), Count + 2);
    GetWindowLongPtrW(Popup, GWLP_WNDPROC);
    ok(CountObjects() == Count + 2, "%lu objects instead of %lu\n", CountObjects(), Count + 2);
    DestroyWindow(Popup);
    ok(CountObjects() == Count + 1, "%lu objects instead of %lu\n", CountObjects(), Count + 1);
    ok(UnregisterClassW(Class.lpszClassName, Class.hInstance), "UnregisterClass failed with %lu\n", GetLastError());
    ok(CountObjects() == Count - 1, "%lu objects instead of %lu\n", CountObjects(), Count - 1);
}

static HANDLE ThreadStarted, ThreadContinue;

static DWORD WINAPI
LookForInputContext(PVOID Parameter)
{
    HWND Popup;
    HIMC Context = NULL;

    ok(IsGUIThread(TRUE), "IsGUIThread failed with %lu\n", GetLastError());
    SetEvent(ThreadStarted);
    WaitForSingleObject(ThreadContinue, INFINITE);
    Popup = CreatePopup();
    ok(Popup != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Popup)
    {
        Context = ImmGetContext(Popup);
        if (Context)
            ImmReleaseContext(Popup, Context);
        DestroyWindow(Popup);
    }
    return Context != NULL;
}

/* A thread that starts at the limit goes on without a default input context, also when there is room later */
static void
TestInputContextOfThread(HMENU *Menus, DWORD *Created)
{
    DWORD i, Found, Count = CountObjects();
    HANDLE Thread;

    ThreadStarted = CreateEventW(NULL, FALSE, FALSE, NULL);
    ThreadContinue = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(ThreadStarted && ThreadContinue, "CreateEvent failed with %lu\n", GetLastError());
    Thread = CreateThread(NULL, 0, LookForInputContext, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(ThreadStarted, INFINITE);
        ok(CountObjects() == Count + (Menus ? 0 : 1), "%lu objects instead of %lu\n", CountObjects(), Count + (Menus ? 0 : 1));
        for (i = 0; Menus && i < 100 && *Created; i++)
            DestroyMenu(Menus[--*Created]);
        SetEvent(ThreadContinue);
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Found);
        CloseHandle(Thread);
        ok(Found == !Menus, "an input context was %sfound\n", Found ? "" : "not ");
    }
    CloseHandle(ThreadStarted);
    CloseHandle(ThreadContinue);
}

START_TEST(UserObjectQuota)
{
    char **Arguments;
    DWORD Quota, Start, Error, i, Created;
    HMENU *Menus;

    Window = CreatePopup();
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (winetest_get_mainargs(&Arguments) > 2)
    {
        TestOneOfEach(ERROR_SUCCESS);
        DestroyWindow(Window);
        return;
    }

    TestOneOfEach(ERROR_SUCCESS);
    TestThreadEnd(CreateThreadTimer, "timer", 0);
    TestThreadEnd(CreateBarMenu, "menu", 1);
    TestThreadEnd(CreatePositions, "window position list", 0);

    TestHugePositionList();
    TestCallProcedures();
    TestInputContextOfThread(NULL, NULL);

    Quota = ReadQuota();
    Start = CountObjects();
    Menus = HeapAlloc(GetProcessHeap(), 0, (Quota + 1) * sizeof(*Menus));
    ok(Menus != NULL, "out of memory\n");
    if (Menus)
    {
        SetLastError(0xdeadbeef);
        for (Created = 0; Created <= Quota; Created++)
        {
            Menus[Created] = CreateMenu();
            if (!Menus[Created])
                break;
        }
        Error = GetLastError();
        ok(Created == Quota - Start, "%lu menus were created instead of %lu\n", Created, Quota - Start);
        ok(Error == ERROR_NO_MORE_USER_HANDLES, "error %lu\n", Error);
        ok(CountObjects() == Quota, "%lu objects instead of %lu\n", CountObjects(), Quota);
        TestOneOfEach(ERROR_NO_MORE_USER_HANDLES);
        TestFailedTimers();
        TestOtherProcess();
        if (Created)
            ok(DestroyMenu(Menus[--Created]), "DestroyMenu failed with %lu\n", GetLastError());
        TestOneOfEach(ERROR_SUCCESS);
        Menus[Created] = CreateMenu();
        ok(Menus[Created] != NULL, "CreateMenu failed with %lu\n", GetLastError());
        if (Menus[Created])
            Created++;
        TestInputContextOfThread(Menus, &Created);
        for (i = 0; i < Created; i++)
            DestroyMenu(Menus[i]);
        ok(CountObjects() == Start, "%lu objects are left instead of %lu\n", CountObjects(), Start);
        HeapFree(GetProcessHeap(), 0, Menus);
    }
    DestroyWindow(Window);
}
