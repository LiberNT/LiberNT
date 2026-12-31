/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the window title of a task dialog after page navigation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>

typedef HRESULT (WINAPI *FN_TaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

typedef struct NAVIGATE_STATE
{
    TASKDIALOGCONFIG *Next;
    BOOL Navigated;
    WCHAR Title[MAX_PATH];
} NAVIGATE_STATE;

static HRESULT CALLBACK
NavigateCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    NAVIGATE_STATE *State = (NAVIGATE_STATE *)lpRefData;

    if (uNotification == TDN_CREATED)
    {
        SendMessageW(hwnd, TDM_NAVIGATE_PAGE, 0, (LPARAM)State->Next);
    }
    else if (uNotification == TDN_NAVIGATED)
    {
        State->Navigated = TRUE;
        GetWindowTextW(hwnd, State->Title, ARRAYSIZE(State->Title));
        PostMessageW(hwnd, TDM_CLICK_BUTTON, IDOK, 0);
    }
    return S_OK;
}

static void TestNavigate(FN_TaskDialogIndirect pTaskDialogIndirect, PCWSTR Title, PCWSTR Expected, const char *Name)
{
    TASKDIALOGCONFIG Config, Next;
    NAVIGATE_STATE State;
    int Button = 0;
    HRESULT hr;

    ZeroMemory(&State, sizeof(State));
    ZeroMemory(&Config, sizeof(Config));
    Config.cbSize = sizeof(Config);
    Config.pszWindowTitle = L"First";
    Config.pszContent = L"Content";
    Config.pfCallback = NavigateCallback;
    Config.lpCallbackData = (LONG_PTR)&State;
    Next = Config;
    Next.pszWindowTitle = Title;
    Next.pszContent = L"Next page";
    State.Next = &Next;

    hr = pTaskDialogIndirect(&Config, &Button, NULL, NULL);
    ok(hr == S_OK, "%s: TaskDialogIndirect returned 0x%08lx\n", Name, hr);
    ok(State.Navigated, "%s: the dialog did not navigate\n", Name);
    ok(Button == IDOK, "%s: Button = %d\n", Name, Button);
    ok(!wcscmp(State.Title, Expected), "%s: title %s, expected %s\n", Name, wine_dbgstr_w(State.Title),
       wine_dbgstr_w(Expected));
}

START_TEST(TaskDialogNavigate)
{
    FN_TaskDialogIndirect pTaskDialogIndirect;
    HMODULE hComctl32 = LoadLibraryW(L"comctl32.dll");
    WCHAR Path[MAX_PATH], *Exe;

    pTaskDialogIndirect = (FN_TaskDialogIndirect)GetProcAddress(hComctl32, "TaskDialogIndirect");
    if (!pTaskDialogIndirect)
    {
        skip("TaskDialogIndirect is not available\n");
        return;
    }
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Exe = wcsrchr(Path, L'\\');
    Exe = Exe ? Exe + 1 : Path;

    TestNavigate(pTaskDialogIndirect, L"Second", L"Second", "string");
    TestNavigate(pTaskDialogIndirect, NULL, Exe, "no title");
    TestNavigate(pTaskDialogIndirect, MAKEINTRESOURCEW(0xfff0), Exe, "missing resource");
}
