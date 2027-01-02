/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A started program may take the foreground, whether or not its creator has it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TEST_NAME "ForegroundLaunchTime"
#define TITLE_CREATOR L"ForegroundLaunchTime creator"

enum { EventReady, EventCreate, EventCreated, EventResume, EventCount };

static HANDLE s_Events[EventCount];

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void PumpUntil(HANDLE Object)
{
    while (MsgWaitForMultipleObjects(1, &Object, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();
    Pump();
}

static HWND CreateTestWindow(PCWSTR Title, int X)
{
    return CreateWindowExW(0, L"STATIC", Title, WS_OVERLAPPEDWINDOW, X, 100, 200, 100, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static void OpenEvents(DWORD Id)
{
    WCHAR Name[64];
    UINT i;

    for (i = 0; i < EventCount; i++)
    {
        wsprintfW(Name, L"ForegroundLaunchTime%u.%lu", i, Id);
        s_Events[i] = CreateEventW(NULL, FALSE, FALSE, Name);
        ok(s_Events[i] != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    }
}

static BOOL StartChild(PCSTR Mode, DWORD Id, DWORD Flags, PROCESS_INFORMATION *Process)
{
    STARTUPINFOA Start = { sizeof(Start) };
    char Path[MAX_PATH], Command[MAX_PATH + 64];

    GetModuleFileNameA(NULL, Path, _countof(Path));
    snprintf(Command, sizeof(Command), "\"%s\" " TEST_NAME " %s %lu", Path, Mode, Id);
    return CreateProcessA(NULL, Command, NULL, NULL, FALSE, Flags | CREATE_NO_WINDOW, NULL, NULL, &Start, Process);
}

static DWORD EndChild(PROCESS_INFORMATION *Process)
{
    DWORD Result = 0xdeadbeef;

    PumpUntil(Process->hProcess);
    GetExitCodeProcess(Process->hProcess, &Result);
    CloseHandle(Process->hThread);
    CloseHandle(Process->hProcess);
    return Result;
}

/* 1 when the program that was started last got the foreground, 0 when not */
static int RunLaunched(void)
{
    HWND Window = CreateTestWindow(L"ForegroundLaunchTime launched", 500);
    int Result;

    if (!Window)
        return 2;
    ShowWindow(Window, SW_SHOWNORMAL);
    SetForegroundWindow(Window);
    Pump();
    Result = GetForegroundWindow() == Window;
    DestroyWindow(Window);
    return Result;
}

static int RunCreator(DWORD Id)
{
    PROCESS_INFORMATION Launched = { 0 };
    HWND Window;

    OpenEvents(Id);
    Window = CreateTestWindow(TITLE_CREATOR, 300);
    /* The right this program was started with goes with its first activation */
    ShowWindow(Window, SW_SHOWNORMAL);
    SetForegroundWindow(Window);
    Pump();
    SetEvent(s_Events[EventReady]);
    PumpUntil(s_Events[EventCreate]);
    if (!StartChild("launched", Id, CREATE_SUSPENDED, &Launched))
        return 3;
    SetEvent(s_Events[EventCreated]);
    PumpUntil(s_Events[EventResume]);
    ResumeThread(Launched.hThread);
    return EndChild(&Launched);
}

static void InjectKey(void)
{
    INPUT Input[2] = { { 0 } };

    Input[0].type = INPUT_KEYBOARD;
    Input[0].ki.wVk = VK_F24;
    Input[1] = Input[0];
    Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    ok_int(SendInput(2, Input, sizeof(INPUT)), 2);
    while (GetAsyncKeyState(VK_F24) & 0x8000)
        Pump();
    Pump();
}

static void GiveForeground(HWND Window, HWND CreatorWindow)
{
    DWORD CreatorThread = GetWindowThreadProcessId(CreatorWindow, NULL);

    AttachThreadInput(GetCurrentThreadId(), CreatorThread, TRUE);
    SetForegroundWindow(Window);
    AttachThreadInput(GetCurrentThreadId(), CreatorThread, FALSE);
    Pump();
}

static void TestLaunch(BOOL CreatorFirst, BOOL CreatorLast)
{
    PROCESS_INFORMATION Creator = { 0 };
    HWND Window, CreatorWindow;
    DWORD Result;

    winetest_push_context("creator %d %d", CreatorFirst, CreatorLast);
    Window = CreateTestWindow(L"ForegroundLaunchTime main", 100);
    ShowWindow(Window, SW_SHOWNORMAL);
    SetForegroundWindow(Window);
    Pump();
    ok(GetForegroundWindow() == Window, "the main window is not in the foreground\n");
    ok(StartChild("creator", GetCurrentProcessId(), 0, &Creator), "CreateProcessA failed, error %lu\n", GetLastError());
    PumpUntil(s_Events[EventReady]);
    CreatorWindow = FindWindowW(L"STATIC", TITLE_CREATOR);
    ok(CreatorWindow != NULL, "no window of the creator\n");
    ok(GetForegroundWindow() == CreatorWindow, "the creator is not in the foreground\n");
    GiveForeground(CreatorFirst ? CreatorWindow : Window, CreatorWindow);
    InjectKey();
    ok(GetForegroundWindow() == (CreatorFirst ? CreatorWindow : Window), "wrong foreground window at the creation\n");

    SetEvent(s_Events[EventCreate]);
    PumpUntil(s_Events[EventCreated]);
    if (CreatorLast != CreatorFirst)
        GiveForeground(CreatorLast ? CreatorWindow : Window, CreatorWindow);
    ok(GetForegroundWindow() == (CreatorLast ? CreatorWindow : Window), "wrong foreground window at the start\n");
    SetEvent(s_Events[EventResume]);
    Result = EndChild(&Creator);
    ok(Result == 1, "the started program did not get the foreground, result %lu\n", Result);
    DestroyWindow(Window);
    winetest_pop_context();
}

static void TestBackgroundLauncher(void)
{
    PROCESS_INFORMATION Creator = { 0 }, Launched = { 0 };
    HWND Window, CreatorWindow;
    DWORD Result;

    Window = CreateTestWindow(L"ForegroundLaunchTime main", 100);
    ShowWindow(Window, SW_SHOWNORMAL);
    SetForegroundWindow(Window);
    Pump();
    ok(StartChild("creator", GetCurrentProcessId(), 0, &Creator), "CreateProcessA failed, error %lu\n", GetLastError());
    PumpUntil(s_Events[EventReady]);
    CreatorWindow = FindWindowW(L"STATIC", TITLE_CREATOR);
    InjectKey();
    ok(GetForegroundWindow() == CreatorWindow, "the creator is not in the foreground\n");
    ok(StartChild("launched", GetCurrentProcessId(), 0, &Launched), "CreateProcessA failed, error %lu\n", GetLastError());
    Result = EndChild(&Launched);
    ok(Result == 1, "the program started in the background did not get the foreground, result %lu\n", Result);
    GiveForeground(Window, CreatorWindow);
    SetEvent(s_Events[EventCreate]);
    PumpUntil(s_Events[EventCreated]);
    SetEvent(s_Events[EventResume]);
    EndChild(&Creator);
    DestroyWindow(Window);
}

START_TEST(ForegroundLaunchTime)
{
    char **Args;
    int Count = winetest_get_mainargs(&Args);
    DWORD Timeout = 0;
    UINT i;

    if (Count >= 4 && !strcmp(Args[2], "creator"))
        ExitProcess(RunCreator(strtoul(Args[3], NULL, 10)));
    if (Count >= 3 && !strcmp(Args[2], "launched"))
        ExitProcess(RunLaunched());

    OpenEvents(GetCurrentProcessId());
    ok(SystemParametersInfoW(SPI_GETFOREGROUNDLOCKTIMEOUT, 0, &Timeout, 0), "no lock time-out, error %lu\n", GetLastError());
    ok(Timeout > 60000, "the foreground lock time-out is %lu\n", Timeout);
    TestLaunch(TRUE, TRUE);
    TestLaunch(FALSE, FALSE);
    TestLaunch(TRUE, FALSE);
    TestLaunch(FALSE, TRUE);
    TestBackgroundLauncher();
    for (i = 0; i < EventCount; i++)
        CloseHandle(s_Events[i]);
}
