/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that closing a desktop destroys its desktop and message windows
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

typedef struct _DESKTOP_WINDOWS
{
    HDESK Desktop;
    HWND DesktopWindow;
    HWND MessageParent;
    BOOL Attached;
    HANDLE Ready;
    HANDLE Leave;
} DESKTOP_WINDOWS, *PDESKTOP_WINDOWS;

static DWORD WINAPI
QueryDesktopWindows(PVOID Parameter)
{
    PDESKTOP_WINDOWS Windows = Parameter;
    HWND Window;

    Windows->Attached = SetThreadDesktop(Windows->Desktop);
    if (!Windows->Attached)
        return 1;
    Windows->DesktopWindow = GetDesktopWindow();
    Window = CreateWindowExW(0, L"STATIC", L"DesktopCloseWindows", 0, 0, 0, 10, 10,
                             HWND_MESSAGE, NULL, NULL, NULL);
    if (Window)
    {
        Windows->MessageParent = GetAncestor(Window, GA_PARENT);
        DestroyWindow(Window);
    }
    if (Windows->Ready)
    {
        SetEvent(Windows->Ready);
        WaitForSingleObject(Windows->Leave, 10000);
    }
    return 0;
}

static BOOL
WindowAlive(HWND Window)
{
    SetLastError(0xdeadbeef);
    if (PostMessageW(Window, WM_NULL, 0, 0))
        return TRUE;
    return GetLastError() != ERROR_INVALID_WINDOW_HANDLE;
}

static BOOL
WaitWindowGone(HWND Window)
{
    DWORD Start = GetTickCount();

    while (WindowAlive(Window))
    {
        if (GetTickCount() - Start > 3000)
            return FALSE;
        Sleep(10);
    }
    return TRUE;
}

static HANDLE
StartChildOnDesktop(PCWSTR DesktopName)
{
    WCHAR WinStaName[64], FullName[160], CommandLine[MAX_PATH + 16];
    STARTUPINFOW StartupInfo = {sizeof(StartupInfo)};
    PROCESS_INFORMATION ProcessInfo;
    DWORD Length;

    if (!GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, WinStaName, sizeof(WinStaName), &Length))
        return NULL;
    swprintf(FullName, ARRAYSIZE(FullName), L"%s\\%s", WinStaName, DesktopName);
    Length = GetSystemDirectoryW(CommandLine, MAX_PATH);
    if (!Length || Length >= MAX_PATH)
        return NULL;
    wcscat(CommandLine, L"\\cmd.exe /c exit");
    StartupInfo.lpDesktop = FullName;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &StartupInfo, &ProcessInfo))
        return NULL;
    CloseHandle(ProcessInfo.hThread);
    return ProcessInfo.hProcess;
}

static VOID
TestCloseDesktop(UINT Round, HDESK InputDesktop, BOOL CloseInChild)
{
    DESKTOP_WINDOWS Windows = {0};
    WCHAR Name[64];
    HANDLE Thread, Child = NULL;

    swprintf(Name, ARRAYSIZE(Name), L"DesktopCloseWindows%lu_%u", GetCurrentProcessId(), Round);
    Windows.Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Windows.Desktop != NULL, "Round %u: CreateDesktopW failed: %lu\n", Round, GetLastError());
    if (!Windows.Desktop)
        return;

    Thread = CreateThread(NULL, 0, QueryDesktopWindows, &Windows, 0, NULL);
    ok(Thread != NULL, "Round %u: CreateThread failed: %lu\n", Round, GetLastError());
    if (Thread)
    {
        ok_long(WaitForSingleObject(Thread, 10000), WAIT_OBJECT_0);
        CloseHandle(Thread);
    }
    ok(Windows.Attached, "Round %u: SetThreadDesktop failed\n", Round);
    ok(Windows.DesktopWindow != NULL, "Round %u: no desktop window\n", Round);
    ok(Windows.MessageParent != NULL, "Round %u: no message window\n", Round);
    ok(Windows.DesktopWindow != GetDesktopWindow(), "Round %u: got the desktop window of the current desktop\n", Round);
    ok(WindowAlive(Windows.DesktopWindow), "Round %u: desktop window is gone before the desktop is closed\n", Round);
    ok(WindowAlive(Windows.MessageParent), "Round %u: message window is gone before the desktop is closed\n", Round);

    if (InputDesktop)
    {
        ok(SwitchDesktop(Windows.Desktop), "Round %u: SwitchDesktop failed: %lu\n", Round, GetLastError());
        Sleep(200);
        ok(SwitchDesktop(InputDesktop), "Round %u: SwitchDesktop back failed: %lu\n", Round, GetLastError());
        Sleep(200);
    }

    if (CloseInChild)
    {
        Child = StartChildOnDesktop(Name);
        ok(Child != NULL, "Round %u: CreateProcessW failed: %lu\n", Round, GetLastError());
    }
    ok(CloseDesktop(Windows.Desktop), "Round %u: CloseDesktop failed: %lu\n", Round, GetLastError());
    if (Child)
    {
        ok_long(WaitForSingleObject(Child, 10000), WAIT_OBJECT_0);
        CloseHandle(Child);
    }
    ok(WaitWindowGone(Windows.DesktopWindow), "Round %u: desktop window %p still exists after the desktop was closed\n",
       Round, Windows.DesktopWindow);
    ok(WaitWindowGone(Windows.MessageParent), "Round %u: message window %p still exists after the desktop was closed\n",
       Round, Windows.MessageParent);
}

static VOID
TestCloseWhileAttached(UINT Round)
{
    DESKTOP_WINDOWS Windows = {0};
    WCHAR Name[64];
    HANDLE Thread;

    swprintf(Name, ARRAYSIZE(Name), L"DesktopCloseWindows%lu_%u", GetCurrentProcessId(), Round);
    Windows.Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Windows.Desktop != NULL, "Round %u: CreateDesktopW failed: %lu\n", Round, GetLastError());
    if (!Windows.Desktop)
        return;
    Windows.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Windows.Leave = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, QueryDesktopWindows, &Windows, 0, NULL);
    ok(Thread != NULL, "Round %u: CreateThread failed: %lu\n", Round, GetLastError());
    if (!Thread)
    {
        CloseDesktop(Windows.Desktop);
        CloseHandle(Windows.Ready);
        CloseHandle(Windows.Leave);
        return;
    }
    ok_long(WaitForSingleObject(Windows.Ready, 10000), WAIT_OBJECT_0);
    ok(Windows.Attached, "Round %u: SetThreadDesktop failed\n", Round);
    ok(WindowAlive(Windows.DesktopWindow), "Round %u: desktop window is gone before the desktop is closed\n", Round);

    SetLastError(0xdeadbeef);
    ok(!CloseDesktop(Windows.Desktop), "Round %u: CloseDesktop closed a desktop another thread is on\n", Round);
    ok_long(GetLastError(), ERROR_BUSY);
    ok(WindowAlive(Windows.DesktopWindow), "Round %u: desktop window is gone while a thread is still on the desktop\n",
       Round);

    SetEvent(Windows.Leave);
    ok_long(WaitForSingleObject(Thread, 10000), WAIT_OBJECT_0);
    CloseHandle(Thread);
    ok(WindowAlive(Windows.DesktopWindow), "Round %u: desktop window is gone while the desktop is still open\n", Round);
    ok(CloseDesktop(Windows.Desktop), "Round %u: CloseDesktop failed once the thread left: %lu\n", Round, GetLastError());
    ok(WaitWindowGone(Windows.DesktopWindow), "Round %u: desktop window %p still exists after the desktop was closed\n",
       Round, Windows.DesktopWindow);
    ok(WaitWindowGone(Windows.MessageParent), "Round %u: message window %p still exists after the desktop was closed\n",
       Round, Windows.MessageParent);
    CloseHandle(Windows.Ready);
    CloseHandle(Windows.Leave);
}

static VOID
FlushClosedDesktops(UINT Round)
{
    DESKTOP_WINDOWS Windows = {0};
    WCHAR Name[64];
    HANDLE Thread;

    swprintf(Name, ARRAYSIZE(Name), L"DesktopCloseWindows%lu_%u_flush", GetCurrentProcessId(), Round);
    Windows.Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Windows.Desktop != NULL, "Round %u: CreateDesktopW failed: %lu\n", Round, GetLastError());
    if (!Windows.Desktop)
        return;
    Thread = CreateThread(NULL, 0, QueryDesktopWindows, &Windows, 0, NULL);
    ok(Thread != NULL, "Round %u: CreateThread failed: %lu\n", Round, GetLastError());
    if (Thread)
    {
        ok_long(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
        CloseHandle(Thread);
    }
    ok(Windows.Attached, "Round %u: SetThreadDesktop failed\n", Round);
    ok(CloseDesktop(Windows.Desktop), "Round %u: CloseDesktop failed: %lu\n", Round, GetLastError());
    while (Windows.Attached && WindowAlive(Windows.DesktopWindow))
        SwitchToThread();
}

typedef struct _CLOSE_INPUT_DESKTOP
{
    HDESK InputDesktop;
    UINT Round;
    HWND DesktopWindow;
    HWND MessageParent;
} CLOSE_INPUT_DESKTOP, *PCLOSE_INPUT_DESKTOP;

static DWORD WINAPI
CloseInputDesktop(PVOID Parameter)
{
    PCLOSE_INPUT_DESKTOP Close = Parameter;
    HDESK OldDesktop = GetThreadDesktop(GetCurrentThreadId()), Desktop;
    HWND Window;
    WCHAR Name[64];

    swprintf(Name, ARRAYSIZE(Name), L"DesktopCloseWindows%lu_%u", GetCurrentProcessId(), Close->Round);
    Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "Round %u: CreateDesktopW failed: %lu\n", Close->Round, GetLastError());
    if (!Desktop)
        return 1;

    ok(SetThreadDesktop(Desktop), "Round %u: SetThreadDesktop failed: %lu\n", Close->Round, GetLastError());
    ok(SwitchDesktop(Desktop), "Round %u: SwitchDesktop failed: %lu\n", Close->Round, GetLastError());
    Close->DesktopWindow = GetDesktopWindow();
    Window = CreateWindowExW(0, L"STATIC", L"DesktopCloseWindows", 0, 0, 0, 10, 10,
                             HWND_MESSAGE, NULL, NULL, NULL);
    ok(Window != NULL, "Round %u: CreateWindowExW failed: %lu\n", Close->Round, GetLastError());
    Close->MessageParent = GetAncestor(Window, GA_PARENT);
    ok(DestroyWindow(Window), "Round %u: DestroyWindow failed: %lu\n", Close->Round, GetLastError());

    ok(SetThreadDesktop(OldDesktop), "Round %u: SetThreadDesktop back failed: %lu\n", Close->Round, GetLastError());
    ok(CloseDesktop(Desktop), "Round %u: CloseDesktop failed: %lu\n", Close->Round, GetLastError());
    FlushClosedDesktops(Close->Round);
    ok(SwitchDesktop(Close->InputDesktop), "Round %u: SwitchDesktop back failed: %lu\n", Close->Round, GetLastError());
    return 0;
}

static VOID
TestCloseInputDesktop(UINT Round, HDESK InputDesktop)
{
    CLOSE_INPUT_DESKTOP Close = {InputDesktop, Round};
    HANDLE Thread;
    HWND Window;

    Thread = CreateThread(NULL, 0, CloseInputDesktop, &Close, 0, NULL);
    ok(Thread != NULL, "Round %u: CreateThread failed: %lu\n", Round, GetLastError());
    if (!Thread)
        return;
    ok_long(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
    CloseHandle(Thread);
    FlushClosedDesktops(Round);
    ok(!WindowAlive(Close.DesktopWindow), "Round %u: desktop window %p still exists after the input left it\n",
       Round, Close.DesktopWindow);
    ok(!WindowAlive(Close.MessageParent), "Round %u: message window %p still exists after the input left it\n",
       Round, Close.MessageParent);

    Window = CreateWindowExW(0, L"STATIC", L"DesktopCloseWindows", WS_POPUP | WS_VISIBLE, 0, 0, 100, 100,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "Round %u: CreateWindowExW failed: %lu\n", Round, GetLastError());
    ok(DestroyWindow(Window), "Round %u: DestroyWindow failed: %lu\n", Round, GetLastError());
}

static VOID
CheckInputDesktop(UINT Round, PCWSTR Expected)
{
    HDESK Desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    DWORD Error = GetLastError(), Size;
    WCHAR Name[64] = L"";

    /* Windows 11 refuses the access while it still moves the input */
    ok(Desktop != NULL || broken(Error == ERROR_ACCESS_DENIED), "Close %u: OpenInputDesktop failed: %lu\n", Round, Error);
    if (!Desktop)
        return;
    ok(GetUserObjectInformationW(Desktop, UOI_NAME, Name, sizeof(Name), &Size),
       "Close %u: GetUserObjectInformationW failed: %lu\n", Round, GetLastError());
    ok(!wcscmp(Name, Expected), "Close %u: the input is on '%ls' instead of '%ls'\n", Round, Name, Expected);
    CloseDesktop(Desktop);
}

typedef struct _DESKTOP_ORDER
{
    PCWSTR Names[2];
    UINT Position[2];
    UINT Count;
} DESKTOP_ORDER, *PDESKTOP_ORDER;

static BOOL CALLBACK
FindDesktop(PWSTR Name, LPARAM Parameter)
{
    PDESKTOP_ORDER Order = (PDESKTOP_ORDER)Parameter;
    UINT i;

    Order->Count++;
    for (i = 0; i < ARRAYSIZE(Order->Names); i++)
    {
        if (!wcscmp(Name, Order->Names[i]))
            Order->Position[i] = Order->Count;
    }
    return TRUE;
}

/* The input of a closed desktop goes to the newest desktop that is left */
static VOID
TestInputAfterClose(UINT Round, UINT First, HDESK InputDesktop)
{
    WCHAR Names[2][64];
    HDESK Desktops[2], Closed;
    DESKTOP_ORDER Order = {{Names[0], Names[1]}};
    UINT i;

    for (i = 0; i < ARRAYSIZE(Desktops); i++)
    {
        swprintf(Names[i], ARRAYSIZE(Names[i]), L"DesktopCloseWindows%lu_input%u_%u", GetCurrentProcessId(), Round, i);
        Desktops[i] = CreateDesktopW(Names[i], NULL, NULL, 0, GENERIC_ALL, NULL);
        ok(Desktops[i] != NULL, "Close %u: CreateDesktopW failed: %lu\n", Round, GetLastError());
    }
    ok(EnumDesktopsW(GetProcessWindowStation(), FindDesktop, (LPARAM)&Order), "Close %u: EnumDesktopsW failed: %lu\n",
       Round, GetLastError());
    ok(Order.Position[1] != 0 && Order.Position[1] < Order.Position[0],
       "Close %u: the newest desktop is number %u, the one before it number %u\n", Round, Order.Position[1], Order.Position[0]);
    ok(SwitchDesktop(Desktops[First]), "Close %u: SwitchDesktop failed: %lu\n", Round, GetLastError());
    ok(CloseDesktop(Desktops[First]), "Close %u: CloseDesktop failed: %lu\n", Round, GetLastError());

    SetLastError(0xdeadbeef);
    Closed = OpenDesktopW(Names[First], 0, FALSE, DESKTOP_READOBJECTS);
    ok(Closed == NULL, "Close %u: the closed desktop was opened again\n", Round);
    ok_long(GetLastError(), ERROR_FILE_NOT_FOUND);
    if (Closed)
        CloseDesktop(Closed);
    CheckInputDesktop(Round, Names[!First]);

    ok(SwitchDesktop(InputDesktop), "Close %u: SwitchDesktop back failed: %lu\n", Round, GetLastError());
    ok(CloseDesktop(Desktops[!First]), "Close %u: CloseDesktop failed: %lu\n", Round, GetLastError());
}

START_TEST(DesktopCloseWindows)
{
    HDESK InputDesktop;
    UINT Round;

    for (Round = 0; Round < 3; ++Round)
        TestCloseDesktop(Round, NULL, FALSE);
    for (Round = 6; Round < 9; ++Round)
        TestCloseDesktop(Round, NULL, TRUE);
    for (Round = 9; Round < 12; ++Round)
        TestCloseWhileAttached(Round);

    InputDesktop = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    ok(InputDesktop != NULL, "OpenInputDesktop failed: %lu\n", GetLastError());
    if (!InputDesktop)
        return;
    for (Round = 3; Round < 6; ++Round)
        TestCloseDesktop(Round, InputDesktop, FALSE);
    for (Round = 12; Round < 15; ++Round)
        TestCloseInputDesktop(Round, InputDesktop);
    TestInputAfterClose(0, 1, InputDesktop);
    TestInputAfterClose(1, 0, InputDesktop);
    CloseDesktop(InputDesktop);
}
