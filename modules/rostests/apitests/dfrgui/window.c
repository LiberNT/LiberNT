/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the window of the drive optimizer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnls.h>
#include <winuser.h>
#include <commctrl.h>
#include <stdio.h>

typedef struct _SEARCH
{
    DWORD Process;
    HWND Window;
} SEARCH;

static const struct
{
    UINT Id;
    PCWSTR Class;
    PCWSTR Text;
} Controls[] =
{
    { 1054, L"Static", L"You can optimize your drives to help your computer run more efficiently, or analyze them to find out if "
                       L"they need to be optimized. Only drives on or connected to your computer are shown.\n" },
    { 1108, L"Static", NULL },
    { 1113, L"SysListView32", NULL },
    { 1114, L"Button", L" Advanced View" },
    { 1104, L"Button", L"Analyze" },
    { 1001, L"Button", L"Optimize" },
    { 1110, L"Static", NULL },
    { 1027, L"Static", NULL },
    { 1025, L"Static", NULL },
    { 1026, L"Static", NULL },
    { 1002, L"Button", NULL },
    { 1101, L"Static", NULL },
    { 1170, L"Button", L"Close" },
};

static VOID CALLBACK
HandleEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
}

static BOOL CALLBACK
FindDialog(HWND Window, LPARAM Parameter)
{
    SEARCH *Search = (SEARCH *)Parameter;
    WCHAR Class[16];
    DWORD Process;

    GetWindowThreadProcessId(Window, &Process);
    if (Process != Search->Process || !IsWindowVisible(Window) || !GetClassNameW(Window, Class, ARRAYSIZE(Class)) ||
        wcscmp(Class, L"#32770"))
        return TRUE;
    Search->Window = Window;
    return FALSE;
}

/* Every window the process shows wakes this thread, and so does the end of the process. */
static HWND
WaitForDialog(HANDLE Process, DWORD ProcessId)
{
    SEARCH Search = { ProcessId };
    MSG Message;

    for (;;)
    {
        EnumWindows(FindDialog, (LPARAM)&Search);
        if (Search.Window || MsgWaitForMultipleObjects(1, &Process, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0)
            return Search.Window;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static VOID
ReadText(HWND Window, PWSTR Text, ULONG Count)
{
    ULONG Read, Written;

    Text[0] = 0;
    SendMessageW(Window, WM_GETTEXT, Count, (LPARAM)Text);
    for (Read = Written = 0; Text[Read]; ++Read)
    {
        if (Text[Read] != L'&')
            Text[Written++] = Text[Read];
    }
    Text[Written] = 0;
}

static VOID
TestWindow(HWND Dialog)
{
    BOOL English = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
    WCHAR Text[256], Class[32];
    HWND Control, List;
    ULONG Index;
    LRESULT Value;

    if (English)
    {
        ReadText(Dialog, Text, ARRAYSIZE(Text));
        ok(!wcscmp(Text, L"Optimize Drives"), "the title is '%ls'\n", Text);
    }
    for (Index = 0; Index < ARRAYSIZE(Controls); ++Index)
    {
        Control = GetDlgItem(Dialog, Controls[Index].Id);
        ok(Control != NULL, "control %u is missing\n", Controls[Index].Id);
        if (!Control)
            continue;
        GetClassNameW(Control, Class, ARRAYSIZE(Class));
        ok(!_wcsicmp(Class, Controls[Index].Class), "control %u is a %ls\n", Controls[Index].Id, Class);
        ok(IsWindowVisible(Control), "control %u is hidden\n", Controls[Index].Id);
        if (!English || !Controls[Index].Text)
            continue;
        ReadText(Control, Text, ARRAYSIZE(Text));
        ok(!wcscmp(Text, Controls[Index].Text), "control %u says '%ls'\n", Controls[Index].Id, Text);
    }
    List = GetDlgItem(Dialog, 1113);
    Value = SendMessageW((HWND)SendMessageW(List, LVM_GETHEADER, 0, 0), HDM_GETITEMCOUNT, 0, 0);
    ok(Value == 4, "the list has %Id columns\n", (INT_PTR)Value);
    Value = SendMessageW(List, LVM_GETITEMCOUNT, 0, 0);
    ok(Value >= 1, "the list has %Id drives\n", (INT_PTR)Value);
    Value = SendMessageW(List, LVM_GETSELECTEDCOUNT, 0, 0);
    ok(Value == 1, "%Id drives are selected\n", (INT_PTR)Value);
}

START_TEST(window)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 16];
    HWINEVENTHOOK Hook;
    HWND Dialog;
    DWORD Result;
    BOOL Success;

    GetSystemDirectoryW(Command, MAX_PATH);
    wcscat(Command, L"\\dfrgui.exe");
    Success = CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process);
    ok(Success, "starting %ls failed with %lu\n", Command, GetLastError());
    if (!Success)
        return;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HandleEvent, Process.dwProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    ResumeThread(Process.hThread);
    Dialog = Hook ? WaitForDialog(Process.hProcess, Process.dwProcessId) : NULL;
    ok(Dialog != NULL, "the window did not open\n");
    if (Dialog)
    {
        TestWindow(Dialog);
        PostMessageW(Dialog, WM_SYSCOMMAND, SC_CLOSE, 0);
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Result);
        ok(Result == 0, "dfrgui returned %lu\n", Result);
    }
    else
    {
        TerminateProcess(Process.hProcess, 1);
    }
    if (Hook)
        UnhookWinEvent(Hook);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
