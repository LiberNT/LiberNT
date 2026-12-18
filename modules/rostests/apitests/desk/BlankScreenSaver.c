/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the blank screen saver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winnls.h>
#include <winuser.h>
#include <stdio.h>

#define SAVER_NAME L"Blank Screen Saver"

typedef struct _SEARCH
{
    DWORD Process;
    PCWSTR Class;
    HWND Window;
} SEARCH;

static WCHAR SaverPath[MAX_PATH];

static VOID CALLBACK
HandleEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
}

static BOOL CALLBACK
FindWindowOfProcess(HWND Window, LPARAM Parameter)
{
    SEARCH *Search = (SEARCH *)Parameter;
    WCHAR Class[64];
    DWORD Process;

    GetWindowThreadProcessId(Window, &Process);
    if (Process != Search->Process || !(GetWindowLongW(Window, GWL_STYLE) & WS_VISIBLE) ||
        !GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, Search->Class))
        return TRUE;
    Search->Window = Window;
    return FALSE;
}

static BOOL
WaitAndDispatch(HANDLE Process)
{
    DWORD Wait = MsgWaitForMultipleObjects(1, &Process, FALSE, INFINITE, QS_ALLINPUT);
    MSG Message;

    if (Wait != WAIT_OBJECT_0 && Wait != WAIT_OBJECT_0 + 1)
        ok(FALSE, "waiting returned %lu, error %lu\n", Wait, GetLastError());
    if (Wait != WAIT_OBJECT_0 + 1)
        return FALSE;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    return TRUE;
}

static VOID
StopSaver(HANDLE Process)
{
    TerminateProcess(Process, 0);
    CloseHandle(Process);
}

/* Every window the process shows wakes this thread, and so does the end of the process. */
static HWND
StartSaver(PCWSTR Arguments, HWND Parent, PCWSTR Class, PHANDLE Process)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Information;
    WCHAR Command[MAX_PATH + 32];
    SEARCH Search = { 0, Class };
    HWINEVENTHOOK Hook;
    BOOL Success;

    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\"%ls", SaverPath, Arguments);
    Success = CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Information);
    ok(Success, "starting %ls failed with %lu\n", Command, GetLastError());
    if (!Success)
        return NULL;
    Search.Process = Information.dwProcessId;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HandleEvent, Search.Process, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    Success = Hook && ResumeThread(Information.hThread) != (DWORD)-1;
    ok(Success, "%ls did not start, error %lu\n", Command, GetLastError());
    CloseHandle(Information.hThread);
    if (!Success)
    {
        if (Hook)
            UnhookWinEvent(Hook);
        StopSaver(Information.hProcess);
        return NULL;
    }
    do
    {
        if (Parent)
            EnumChildWindows(Parent, FindWindowOfProcess, (LPARAM)&Search);
        else
            EnumWindows(FindWindowOfProcess, (LPARAM)&Search);
    }
    while (!Search.Window && WaitAndDispatch(Information.hProcess));
    UnhookWinEvent(Hook);
    ok(Search.Window != NULL, "'%ls' shows no window of class %ls\n", Arguments, Class);
    if (!Search.Window)
    {
        StopSaver(Information.hProcess);
        return NULL;
    }
    *Process = Information.hProcess;
    return Search.Window;
}

static VOID
CheckExit(HANDLE Process, PCSTR Reason)
{
    DWORD Code = 0;

    while (WaitAndDispatch(Process));
    GetExitCodeProcess(Process, &Code);
    ok(Code == 1, "%s: the screen saver returned %lu\n", Reason, Code);
    StopSaver(Process);
}

/* A message that could not be posted closes nothing, so there is no end to wait for */
static VOID
CloseSaver(HANDLE Process, HWND Window, UINT Message, WPARAM WParam, PCSTR Reason)
{
    BOOL Posted = PostMessageW(Window, Message, WParam, 0);

    ok(Posted, "%s: posting the message failed with %lu\n", Reason, GetLastError());
    if (Posted)
        CheckExit(Process, Reason);
    else
        StopSaver(Process);
}

static VOID
TestStrings(BOOL English)
{
    static const struct { UINT Id; PCWSTR Text; } Strings[] =
    {
        { 1, L"Blank" }, { 100, SAVER_NAME }, { 101, L"No options" },
        { 102, L"This screen saver has no options that you can set." },
    };
    HMODULE Module = LoadLibraryExW(SaverPath, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    WCHAR Text[128];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Strings); ++Index)
    {
        Text[0] = 0;
        ok(LoadStringW(Module, Strings[Index].Id, Text, ARRAYSIZE(Text)) != 0, "string %u is missing\n", Strings[Index].Id);
        if (English)
            ok(!wcscmp(Text, Strings[Index].Text), "string %u is '%ls'\n", Strings[Index].Id, Text);
    }
    FreeLibrary(Module);
}

static VOID
TestFullScreen(BOOL English)
{
    static const struct { PCSTR Name; UINT Message; WPARAM WParam; } Closing[] =
    {
        { "key down", WM_KEYDOWN, VK_SPACE }, { "key up", WM_KEYUP, VK_SPACE }, { "button", WM_LBUTTONDOWN, 0 },
        { "close", WM_CLOSE, 0 }, { "system close", WM_SYSCOMMAND, SC_CLOSE }, { "deactivation", WM_ACTIVATEAPP, FALSE },
    };
    static const PCWSTR Arguments[] = { L" /s", L" -s", L" /S", L" /s", L" /p 0", L" /s" };
    WCHAR Text[64];
    HANDLE Process;
    HWND Window;
    ULONG Index;
    RECT Rect;

    for (Index = 0; Index < ARRAYSIZE(Closing); ++Index)
    {
        Window = StartSaver(Arguments[Index], NULL, SAVER_NAME, &Process);
        if (!Window)
            continue;
        if (!Index)
        {
            GetWindowTextW(Window, Text, ARRAYSIZE(Text));
            if (English)
                ok(!wcscmp(Text, SAVER_NAME), "the title is '%ls'\n", Text);
            ok(GetWindowLongW(Window, GWL_STYLE) == (LONG)(WS_POPUP | WS_VISIBLE | WS_CLIPSIBLINGS), "the style is %lx\n",
               GetWindowLongW(Window, GWL_STYLE));
            ok(GetWindowLongW(Window, GWL_EXSTYLE) == (WS_EX_TOPMOST | WS_EX_TOOLWINDOW), "the extended style is %lx\n",
               GetWindowLongW(Window, GWL_EXSTYLE));
            ok(GetClassLongPtrW(Window, GCLP_HBRBACKGROUND) == (ULONG_PTR)GetStockObject(BLACK_BRUSH), "the background is not black\n");
            GetWindowRect(Window, &Rect);
            ok(Rect.left == GetSystemMetrics(SM_XVIRTUALSCREEN) && Rect.top == GetSystemMetrics(SM_YVIRTUALSCREEN) &&
               Rect.right - Rect.left == GetSystemMetrics(SM_CXVIRTUALSCREEN) &&
               Rect.bottom - Rect.top == GetSystemMetrics(SM_CYVIRTUALSCREEN), "the window does not cover the screen\n");
        }
        CloseSaver(Process, Window, Closing[Index].Message, Closing[Index].WParam, Closing[Index].Name);
    }
}

static VOID
TestPreview(VOID)
{
    WCHAR Arguments[32];
    HWND Host, Window;
    BOOL Destroyed;
    HANDLE Process;
    RECT Rect;

    Host = CreateWindowW(L"Static", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 320, 240, NULL, NULL, NULL, NULL);
    _snwprintf(Arguments, ARRAYSIZE(Arguments), L" /p %lu", HandleToUlong(Host));
    Window = StartSaver(Arguments, Host, SAVER_NAME, &Process);
    if (!Window)
    {
        DestroyWindow(Host);
        return;
    }
    ok(GetParent(Window) == Host, "the parent is %p\n", GetParent(Window));
    ok(GetWindowLongW(Window, GWL_STYLE) == (WS_CHILD | WS_VISIBLE), "the style is %lx\n", GetWindowLongW(Window, GWL_STYLE));
    GetClientRect(Window, &Rect);
    ok(Rect.right == GetSystemMetrics(SM_CXVIRTUALSCREEN) && Rect.bottom == GetSystemMetrics(SM_CYVIRTUALSCREEN),
       "the preview is %ld x %ld\n", Rect.right, Rect.bottom);
    SendMessageW(Window, WM_KEYDOWN, VK_SPACE, 0);
    SendMessageW(Window, WM_NULL, 0, 0);
    ok(IsWindow(Window), "a key closed the preview\n");
    Destroyed = DestroyWindow(Host);
    ok(Destroyed, "DestroyWindow failed with %lu\n", GetLastError());
    if (Destroyed)
        CheckExit(Process, "preview");
    else
        StopSaver(Process);
}

static VOID
TestOptions(BOOL English)
{
    static const PCWSTR Arguments[] = { L"", L" /c", L" /c:0", L" /x" };
    WCHAR Text[64];
    HANDLE Process;
    HWND Window;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        Window = StartSaver(Arguments[Index], NULL, L"#32770", &Process);
        if (!Window)
            continue;
        GetWindowTextW(Window, Text, ARRAYSIZE(Text));
        if (English)
            ok(!wcscmp(Text, SAVER_NAME), "'%ls' shows '%ls'\n", Arguments[Index], Text);
        CloseSaver(Process, Window, WM_COMMAND, IDOK, "options");
    }
}

START_TEST(BlankScreenSaver)
{
    BOOL English = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;

    GetSystemDirectoryW(SaverPath, ARRAYSIZE(SaverPath) - 16);
    wcscat(SaverPath, L"\\scrnsave.scr");
    ok(GetFileAttributesW(SaverPath) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", SaverPath);
    if (GetFileAttributesW(SaverPath) == INVALID_FILE_ATTRIBUTES)
        return;
    TestStrings(English);
    TestFullScreen(English);
    TestPreview();
    TestOptions(English);
}
