/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Settings app shows the whole prompt above an input box
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

#define FIRST_LABEL 100
#define FIRST_EDIT  200

static DWORD ProcessId;
static HWND Dialog;

static VOID
CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[16];
    DWORD Owner = 0;

    if (!Window || Object != OBJID_WINDOW || Child != CHILDID_SELF || Dialog)
        return;
    GetWindowThreadProcessId(Window, &Owner);
    if (Owner == ProcessId && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"#32770"))
        Dialog = Window;
}

static VOID
WaitForDialog(HANDLE Process)
{
    MSG Message;

    /* Either the dialog shows or the process ends without one. */
    while (!Dialog && MsgWaitForMultipleObjects(1, &Process, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static VOID
CheckPrompt(VOID)
{
    HWND Label = GetDlgItem(Dialog, FIRST_LABEL), Edit = GetDlgItem(Dialog, FIRST_EDIT), Ok = GetDlgItem(Dialog, IDOK);
    RECT LabelRect, EditRect, OkRect, Client, Needed;
    WCHAR Text[512] = L"";
    HFONT Font;
    HGDIOBJ Old;
    HDC Dc;

    ok(Label && Edit && Ok, "label %p, edit %p, OK button %p\n", Label, Edit, Ok);
    if (!Label || !Edit || !Ok)
        return;

    SendMessageW(Label, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text);
    ok(Text[0] != UNICODE_NULL, "the prompt is empty\n");
    GetWindowRect(Label, &LabelRect);
    GetWindowRect(Edit, &EditRect);
    GetWindowRect(Ok, &OkRect);
    GetClientRect(Dialog, &Client);
    MapWindowPoints(Dialog, NULL, (POINT *)&Client, 2);

    Dc = GetDC(NULL);
    Font = CreateFontW(-MulDiv(9, GetDeviceCaps(Dc, LOGPIXELSY), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");
    Old = SelectObject(Dc, Font);
    SetRect(&Needed, 0, 0, LabelRect.right - LabelRect.left, 0);
    DrawTextW(Dc, Text, -1, &Needed, DT_CALCRECT | DT_WORDBREAK | DT_EXPANDTABS);
    SelectObject(Dc, Old);
    DeleteObject(Font);
    ReleaseDC(NULL, Dc);

    ok(LabelRect.bottom - LabelRect.top >= Needed.bottom, "the prompt needs %ld pixels and has %ld: '%ls'\n",
       Needed.bottom, LabelRect.bottom - LabelRect.top, Text);
    ok(EditRect.top >= LabelRect.bottom, "the box at %ld covers the prompt, which ends at %ld\n", EditRect.top,
       LabelRect.bottom);
    ok(OkRect.top >= EditRect.bottom, "the OK button at %ld covers the box, which ends at %ld\n", OkRect.top,
       EditRect.bottom);
    ok(OkRect.bottom <= Client.bottom, "the OK button ends at %ld, the dialog at %ld\n", OkRect.bottom, Client.bottom);
}

START_TEST(InputPrompt)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 96];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWINEVENTHOOK Hook;
    DWORD ExitCode = 0;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose bootloader \"Network update mode\" on", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start, error %lu\n", GetLastError());
        return;
    }

    ProcessId = Info.dwProcessId;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, ProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed, error %lu\n", GetLastError());
    ResumeThread(Info.hThread);
    if (Hook)
        WaitForDialog(Info.hProcess);

    if (Dialog)
    {
        CheckPrompt();
        PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    }

    if (Hook)
        UnhookWinEvent(Hook);
    else
        TerminateProcess(Info.hProcess, 1);
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &ExitCode);
    if (!Dialog && ExitCode == 1)
        skip("this build or language has no such switch\n");
    else
        ok(Dialog && ExitCode == 0, "dialog %p, systemsettings.exe ended with %lu\n", Dialog, ExitCode);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}
