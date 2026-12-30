/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests WM_GETTITLEBARINFOEX pointer marshalling and geometry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "precomp.h"

typedef struct _TEST_TITLEBARINFOEX
{
    DWORD cbSize;
    RECT rcTitleBar;
    DWORD rgstate[CCHILDREN_TITLEBAR + 1];
    RECT rgrect[CCHILDREN_TITLEBAR + 1];
} TEST_TITLEBARINFOEX;

static const char TestClassName[] = "GetTitleBarInfoExTestClass";

static void
MakeWindowTitle(
    _Out_writes_(Length) char *Buffer,
    _In_ SIZE_T Length,
    _In_ DWORD ParentProcessId)
{
    _snprintf(Buffer, Length, "GetTitleBarInfoEx-%lu", ParentProcessId);
    Buffer[Length - 1] = '\0';
}

static LRESULT CALLBACK
TitleBarWindowProc(
    HWND hwnd,
    UINT message,
    WPARAM wParam,
    LPARAM lParam)
{
    if (message == WM_DESTROY)
    {
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcA(hwnd, message, wParam, lParam);
}

static void
RunChildProcess(
    _In_ DWORD ParentProcessId)
{
    WNDCLASSA WindowClass;
    char WindowTitle[64];
    MSG Message;
    HWND hwnd;

    ZeroMemory(&WindowClass, sizeof(WindowClass));
    WindowClass.lpfnWndProc = TitleBarWindowProc;
    WindowClass.hInstance = GetModuleHandleA(NULL);
    WindowClass.lpszClassName = TestClassName;
    if (!RegisterClassA(&WindowClass)) ExitProcess(2);

    MakeWindowTitle(WindowTitle, _countof(WindowTitle), ParentProcessId);
    hwnd = CreateWindowExA(WS_EX_CONTEXTHELP, TestClassName, WindowTitle, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 100, 100, 320, 200, NULL, NULL, WindowClass.hInstance, NULL);
    if (hwnd == NULL) ExitProcess(3);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    while (GetMessageA(&Message, NULL, 0, 0) > 0)
    {
        TranslateMessage(&Message);
        DispatchMessageA(&Message);
    }
}

static void
TestCrossProcessTitleBarInfo(void)
{
    TEST_TITLEBARINFOEX Info;
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOA StartupInfo;
    char Executable[MAX_PATH];
    char CommandLine[MAX_PATH + 128];
    char WindowTitle[64];
    DWORD_PTR MessageResult;
    DWORD ExitCode;
    DWORD WaitResult;
    DWORD Error;
    LRESULT SendResult;
    BOOL Result;
    HWND hwnd;
    UINT Index;

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    ZeroMemory(&ProcessInfo, sizeof(ProcessInfo));
    StartupInfo.cb = sizeof(StartupInfo);

    if (!GetModuleFileNameA(NULL, Executable, _countof(Executable)))
    {
        skip("GetModuleFileNameA failed, error %lu\n", GetLastError());
        return;
    }

    MakeWindowTitle(WindowTitle, _countof(WindowTitle), GetCurrentProcessId());
    sprintf(CommandLine, "\"%s\" GetTitleBarInfoEx child %lu", Executable, GetCurrentProcessId());
    Result = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo);
    ok(Result, "CreateProcessA failed, error %lu\n", GetLastError());
    if (!Result) return;

    hwnd = NULL;
    for (Index = 0; Index < 500 && hwnd == NULL; ++Index)
    {
        hwnd = FindWindowA(TestClassName, WindowTitle);
        if (hwnd == NULL && WaitForSingleObject(ProcessInfo.hProcess, 0) == WAIT_OBJECT_0) break;
        if (hwnd == NULL) Sleep(10);
    }

    ok(hwnd != NULL, "The child window was not created\n");
    if (hwnd != NULL)
    {
        memset(&Info, 0xcc, sizeof(Info));
        Info.cbSize = sizeof(Info);
        MessageResult = 0;
        SetLastError(0xdeadbeef);
        SendResult = SendMessageTimeoutA(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info, SMTO_ABORTIFHUNG, 5000, &MessageResult);
        ok(SendResult != 0, "SendMessageTimeoutA failed, error %lu\n", GetLastError());
        ok(MessageResult != 0, "WM_GETTITLEBARINFOEX returned %Iu\n", (size_t)MessageResult);
        if (SendResult != 0 && MessageResult != 0)
        {
            ok(Info.cbSize == sizeof(Info), "cbSize changed to %lu\n", Info.cbSize);
            ok(Info.rcTitleBar.right > Info.rcTitleBar.left && Info.rcTitleBar.bottom > Info.rcTitleBar.top, "The title-bar rectangle is empty: %ld,%ld-%ld,%ld\n", Info.rcTitleBar.left, Info.rcTitleBar.top, Info.rcTitleBar.right, Info.rcTitleBar.bottom);
            ok(!(Info.rgstate[4] & STATE_SYSTEM_INVISIBLE), "The context-help button is marked invisible, state %#lx\n", Info.rgstate[4]);
            ok(Info.rgrect[4].right > Info.rgrect[4].left && Info.rgrect[4].bottom > Info.rgrect[4].top, "The context-help rectangle is empty: %ld,%ld-%ld,%ld\n", Info.rgrect[4].left, Info.rgrect[4].top, Info.rgrect[4].right, Info.rgrect[4].bottom);
            ok(Info.rgrect[5].right > Info.rgrect[5].left && Info.rgrect[5].bottom > Info.rgrect[5].top, "The close-button rectangle is empty: %ld,%ld-%ld,%ld\n", Info.rgrect[5].left, Info.rgrect[5].top, Info.rgrect[5].right, Info.rgrect[5].bottom);
            ok(Info.rgrect[4].right <= Info.rgrect[5].left, "The context-help rectangle does not precede the close button\n");
        }

        memset(&Info, 0, sizeof(Info));
        Info.cbSize = sizeof(Info);
        SetLastError(0xdeadbeef);
        Result = PostMessageA(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
        Error = GetLastError();
        ok(!Result, "PostMessageA unexpectedly accepted a pointer-bearing message\n");
        ok(Error == ERROR_MESSAGE_SYNC_ONLY, "PostMessageA returned error %lu, expected ERROR_MESSAGE_SYNC_ONLY\n", Error);

        SetLastError(0xdeadbeef);
        Result = SendNotifyMessageA(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
        Error = GetLastError();
        ok(!Result, "SendNotifyMessageA unexpectedly accepted a pointer-bearing message\n");
        ok(Error == ERROR_MESSAGE_SYNC_ONLY, "SendNotifyMessageA returned error %lu, expected ERROR_MESSAGE_SYNC_ONLY\n", Error);

        PostMessageA(hwnd, WM_CLOSE, 0, 0);
    }

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, 5000);
    if (WaitResult == WAIT_TIMEOUT)
    {
        TerminateProcess(ProcessInfo.hProcess, 4);
        WaitForSingleObject(ProcessInfo.hProcess, 5000);
    }
    ok(WaitResult == WAIT_OBJECT_0, "The child process did not exit normally, wait result %#lx\n", WaitResult);
    if (GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode)) ok(ExitCode == 0, "The child process exited with code %lu\n", ExitCode);
    else ok(FALSE, "GetExitCodeProcess failed, error %lu\n", GetLastError());
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

static BOOL (WINAPI *pDwmDefWindowProc)(HWND, UINT, WPARAM, LPARAM, LRESULT *);
static BOOL (WINAPI *pIsThemeActive)(VOID);
static HRESULT (WINAPI *pSetWindowTheme)(HWND, PCWSTR, PCWSTR);
static HANDLE (WINAPI *pOpenThemeData)(HWND, PCWSTR);
static HRESULT (WINAPI *pCloseThemeData)(HANDLE);

static const struct
{
    UINT Index;
    LRESULT Hit;
    PCSTR Name;
} Buttons[] = { { 2, HTMINBUTTON, "minimize" }, { 3, HTMAXBUTTON, "maximize" }, { 5, HTCLOSE, "close" } };

static LRESULT CALLBACK
FrameWindowProc(
    HWND hwnd,
    UINT message,
    WPARAM wParam,
    LPARAM lParam)
{
    LRESULT Result;

    /* The frame that the compositor draws has its button hit tests there */
    if (pDwmDefWindowProc && pDwmDefWindowProc(hwnd, message, wParam, lParam, &Result))
        return Result;
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static HWND
CreateFrameWindow(
    _In_ BOOL Mirrored,
    _In_ BOOL Themed)
{
    HWND hwnd = CreateWindowExW(Mirrored ? WS_EX_LAYOUTRTL : 0, L"MirroredButtonsTestClass", NULL, WS_OVERLAPPEDWINDOW,
                                100, 100, 400, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    HANDLE Theme;
    BOOL HasTheme;

    ok(hwnd != NULL, "The window could not be created, error %lu\n", GetLastError());
    if (!hwnd)
        return NULL;
    if (!Themed)
        ok(pSetWindowTheme(hwnd, L"", L"") == S_OK, "SetWindowTheme failed\n");
    Theme = pOpenThemeData(hwnd, L"WINDOW");
    HasTheme = Theme != NULL;
    if (Theme)
        pCloseThemeData(Theme);
    ok(HasTheme == Themed, "The window has %s theme\n", HasTheme ? "a" : "no");
    if (HasTheme != Themed)
    {
        DestroyWindow(hwnd);
        return NULL;
    }
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    return hwnd;
}

static BOOL
GetButtons(
    _In_ HWND hwnd,
    _Out_ TEST_TITLEBARINFOEX *Info)
{
    BOOL Result;

    ZeroMemory(Info, sizeof(*Info));
    Info->cbSize = sizeof(*Info);
    Result = SendMessageW(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)Info) != 0;
    ok(Result, "WM_GETTITLEBARINFOEX failed\n");
    return Result;
}

static void
TestMirroredRectangles(
    _In_ HWND Plain,
    _In_ HWND Mirrored,
    _In_ BOOL Themed)
{
    TEST_TITLEBARINFOEX Info[2];
    RECT Frame;
    UINT i;

    if (!GetButtons(Plain, &Info[0]) || !GetButtons(Mirrored, &Info[1]))
        return;
    GetWindowRect(Mirrored, &Frame);
    for (i = 0; i < _countof(Buttons); i++)
    {
        const RECT *Left = &Info[0].rgrect[Buttons[i].Index], *Right = &Info[1].rgrect[Buttons[i].Index];

        ok(!IsRectEmpty(Left), "The %s button of a %s window is empty\n", Buttons[i].Name, Themed ? "themed" : "plain");
        ok(Right->left == Frame.left + Frame.right - Left->right && Right->right == Frame.left + Frame.right - Left->left,
           "The %s button of a %s window spans %ld to %ld, mirrored %ld to %ld\n", Buttons[i].Name,
           Themed ? "themed" : "plain", Left->left, Left->right, Right->left, Right->right);
    }
}

static void
TestMirroredHits(
    _In_ HWND Mirrored,
    _In_ BOOL Themed)
{
    TEST_TITLEBARINFOEX Info;
    UINT i;

    if (!GetButtons(Mirrored, &Info))
        return;
    for (i = 0; i < _countof(Buttons); i++)
    {
        const RECT *Rect = &Info.rgrect[Buttons[i].Index];
        LRESULT Hit = SendMessageW(Mirrored, WM_NCHITTEST, 0,
                                   MAKELPARAM((Rect->left + Rect->right) / 2, (Rect->top + Rect->bottom) / 2));

        /* Windows 11 answers HTCAPTION for the minimize and maximize buttons of a themed window */
        if (Themed && Buttons[i].Hit != HTCLOSE)
            trace("The middle of the mirrored %s button of a themed window hits %ld\n", Buttons[i].Name, (LONG)Hit);
        else
            ok(Hit == Buttons[i].Hit, "The middle of the mirrored %s button of a %s window hits %ld\n",
               Buttons[i].Name, Themed ? "themed" : "plain", (LONG)Hit);
    }
}

/* A mirrored window shows the buttons of a plain one the other way around, where a click has to find them */
static void
TestMirroredButtons(
    _In_ BOOL Themed)
{
    HWND Plain, Mirrored;

    if (Themed && !pIsThemeActive())
    {
        skip("No theme is active\n");
        return;
    }
    Plain = CreateFrameWindow(FALSE, Themed);
    Mirrored = CreateFrameWindow(TRUE, Themed);
    if (Plain && Mirrored)
    {
        TestMirroredRectangles(Plain, Mirrored, Themed);
        TestMirroredHits(Mirrored, Themed);
    }
    if (Mirrored)
        DestroyWindow(Mirrored);
    if (Plain)
        DestroyWindow(Plain);
}

static void
TestMirroredFrames(void)
{
    HMODULE Theme = LoadLibraryW(L"uxtheme.dll"), Dwm = LoadLibraryW(L"dwmapi.dll");
    WNDCLASSW WindowClass = { 0 };

    if (Dwm)
        pDwmDefWindowProc = (PVOID)GetProcAddress(Dwm, "DwmDefWindowProc");
    if (Theme)
    {
        pIsThemeActive = (PVOID)GetProcAddress(Theme, "IsThemeActive");
        pSetWindowTheme = (PVOID)GetProcAddress(Theme, "SetWindowTheme");
        pOpenThemeData = (PVOID)GetProcAddress(Theme, "OpenThemeData");
        pCloseThemeData = (PVOID)GetProcAddress(Theme, "CloseThemeData");
    }
    WindowClass.lpfnWndProc = FrameWindowProc;
    WindowClass.hInstance = GetModuleHandleW(NULL);
    WindowClass.lpszClassName = L"MirroredButtonsTestClass";
    ok(RegisterClassW(&WindowClass) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    ok(pIsThemeActive && pSetWindowTheme && pOpenThemeData && pCloseThemeData, "uxtheme lacks a function\n");
    if (pIsThemeActive && pSetWindowTheme && pOpenThemeData && pCloseThemeData)
    {
        TestMirroredButtons(TRUE);
        TestMirroredButtons(FALSE);
    }
}

START_TEST(GetTitleBarInfoEx)
{
    char **Arguments;
    int ArgumentCount;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    if (ArgumentCount >= 4 && !strcmp(Arguments[2], "child"))
    {
        RunChildProcess(strtoul(Arguments[3], NULL, 10));
        return;
    }

    TestCrossProcessTitleBarInfo();
    TestMirroredFrames();
}
