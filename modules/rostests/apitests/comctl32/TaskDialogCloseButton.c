/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the close button of a task dialog that cannot be cancelled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>

typedef HRESULT (WINAPI *FN_TaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

typedef struct CLOSE_RESULT
{
    BOOL Created;
    LONG Style;
    DWORD CloseState;
} CLOSE_RESULT;

static HRESULT CALLBACK
CloseCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    CLOSE_RESULT *Result = (CLOSE_RESULT *)lpRefData;
    TITLEBARINFO Info;

    if (uNotification == TDN_CREATED)
    {
        Result->Created = TRUE;
        Result->Style = GetWindowLongW(hwnd, GWL_STYLE);
        ZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        if (GetTitleBarInfo(hwnd, &Info))
            Result->CloseState = Info.rgstate[5];
        else
            Result->CloseState = ~0u;
        PostMessageW(hwnd, TDM_CLICK_BUTTON, IDOK, 0);
    }
    return S_OK;
}

static void TestClose(FN_TaskDialogIndirect pTaskDialogIndirect, TASKDIALOG_FLAGS Flags,
                      TASKDIALOG_COMMON_BUTTON_FLAGS Buttons, const TASKDIALOG_BUTTON *Custom, UINT CustomCount,
                      BOOL Closable, const char *Name)
{
    TASKDIALOGCONFIG Config;
    CLOSE_RESULT Result;
    int Button = 0;
    HRESULT hr;

    ZeroMemory(&Config, sizeof(Config));
    ZeroMemory(&Result, sizeof(Result));
    Config.cbSize = sizeof(Config);
    Config.dwFlags = Flags;
    Config.dwCommonButtons = Buttons;
    Config.pButtons = Custom;
    Config.cButtons = CustomCount;
    Config.pszWindowTitle = L"Close button";
    Config.pszContent = L"Content";
    Config.pfCallback = CloseCallback;
    Config.lpCallbackData = (LONG_PTR)&Result;

    hr = pTaskDialogIndirect(&Config, &Button, NULL, NULL);
    ok(hr == S_OK, "%s: TaskDialogIndirect returned 0x%08lx\n", Name, hr);
    ok(Result.Created, "%s: the dialog was not created\n", Name);
    ok(Button == IDOK, "%s: Button = %d\n", Name, Button);
    ok(!!(Result.Style & WS_SYSMENU) == Closable, "%s: style 0x%08lx\n", Name, Result.Style);
    ok(!!(Result.CloseState & STATE_SYSTEM_INVISIBLE) == !Closable, "%s: close button state 0x%lx\n", Name,
       Result.CloseState);
}

START_TEST(TaskDialogCloseButton)
{
    static const TASKDIALOG_BUTTON Cancel[] = { { IDCANCEL, L"Stop" } };
    FN_TaskDialogIndirect pTaskDialogIndirect;
    HMODULE hComctl32 = LoadLibraryW(L"comctl32.dll");

    pTaskDialogIndirect = (FN_TaskDialogIndirect)GetProcAddress(hComctl32, "TaskDialogIndirect");
    if (!pTaskDialogIndirect)
    {
        skip("TaskDialogIndirect is not available\n");
        return;
    }
    TestClose(pTaskDialogIndirect, 0, TDCBF_OK_BUTTON, NULL, 0, FALSE, "OK");
    TestClose(pTaskDialogIndirect, TDF_ALLOW_DIALOG_CANCELLATION, TDCBF_OK_BUTTON, NULL, 0, TRUE, "OK, cancellation");
    TestClose(pTaskDialogIndirect, 0, TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON, NULL, 0, TRUE, "OK and Cancel");
    TestClose(pTaskDialogIndirect, 0, TDCBF_OK_BUTTON, Cancel, ARRAYSIZE(Cancel), TRUE, "OK and custom IDCANCEL");
}
