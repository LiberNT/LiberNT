/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the push button sizes of message boxes and task dialogs in a comctl32 v6 process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>

typedef HRESULT(WINAPI *FN_TaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

typedef struct
{
    RECT Rects[4];
    SIZE Ideal[4];
    UINT Count;
    BOOL Seen;
} BUTTON_RESULT;

static BUTTON_RESULT s_Result;
static HHOOK s_Hook;

static BOOL CALLBACK
CollectButtonProc(HWND hwnd, LPARAM lParam)
{
    BUTTON_RESULT *Result = (BUTTON_RESULT *)lParam;
    WCHAR Class[16];

    if (Result->Count < ARRAYSIZE(Result->Rects) && GetClassNameW(hwnd, Class, ARRAYSIZE(Class)) &&
        !lstrcmpiW(Class, L"Button") && (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) &&
        (GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
    {
        GetWindowRect(hwnd, &Result->Rects[Result->Count]);
        SendMessageW(hwnd, BCM_GETIDEALSIZE, 0, (LPARAM)&Result->Ideal[Result->Count]);
        Result->Count++;
    }
    return TRUE;
}

static LRESULT CALLBACK
MessageBoxHook(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HCBT_ACTIVATE && !s_Result.Seen)
    {
        WCHAR Class[16];

        if (GetClassNameW((HWND)wParam, Class, ARRAYSIZE(Class)) && !lstrcmpW(Class, L"#32770"))
        {
            EnumChildWindows((HWND)wParam, CollectButtonProc, (LPARAM)&s_Result);
            s_Result.Seen = TRUE;
            PostMessageW((HWND)wParam, WM_COMMAND, IDNO, 0);
        }
    }
    return CallNextHookEx(s_Hook, nCode, wParam, lParam);
}

static HRESULT CALLBACK
TaskDialogCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    if (uNotification == TDN_CREATED)
    {
        BUTTON_RESULT *Result = (BUTTON_RESULT *)lpRefData;

        EnumChildWindows(hwnd, CollectButtonProc, (LPARAM)Result);
        Result->Seen = TRUE;
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return S_OK;
}

static VOID
CheckTaskDialog(FN_TaskDialogIndirect pTaskDialogIndirect, PCSTR Name, DWORD Common, const TASKDIALOG_BUTTON *Buttons,
                UINT Count, INT Dpi)
{
    TASKDIALOGCONFIG Config;
    BUTTON_RESULT Result;
    UINT i;
    int Button = 0;

    ZeroMemory(&Config, sizeof(Config));
    ZeroMemory(&Result, sizeof(Result));
    Config.cbSize = sizeof(Config);
    Config.pszWindowTitle = L"Heights";
    Config.pszMainInstruction = L"Do you want to save changes to Untitled?";
    Config.dwCommonButtons = Common;
    Config.pButtons = Buttons;
    Config.cButtons = Count;
    Config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    Config.pfCallback = TaskDialogCallback;
    Config.lpCallbackData = (LONG_PTR)&Result;
    ok(pTaskDialogIndirect(&Config, &Button, NULL, NULL) == S_OK, "The %s task dialog failed\n", Name);
    ok(Result.Seen && Result.Count >= 2, "The %s task dialog showed %u push buttons\n", Name, Result.Count);
    for (i = 0; i < Result.Count; i++)
    {
        LONG Width = Result.Rects[i].right - Result.Rects[i].left, Height = Result.Rects[i].bottom - Result.Rects[i].top;
        LONG Padded = Result.Ideal[i].cx + MulDiv(28, Dpi, 96);

        /* The visual style says how wide a short button is at least, and short buttons can get the width of the widest one */
        ok(Width >= Padded && Width >= MulDiv(68, Dpi, 96) && Width <= max(MulDiv(74, Dpi, 96), Padded) &&
           Height == MulDiv(23, Dpi, 96), "%s task dialog button %u is %ldx%ld, its ideal width is %ld\n", Name, i, Width, Height,
           Result.Ideal[i].cx);
        if (i > 0 && Result.Rects[i].top == Result.Rects[i - 1].top)
            ok(Result.Rects[i].left - Result.Rects[i - 1].right == MulDiv(6, Dpi, 96),
               "%s task dialog buttons %u and %u are %ld px apart instead of 6\n", Name, i - 1, i,
               Result.Rects[i].left - Result.Rects[i - 1].right);
    }
}

START_TEST(DialogButtonHeight)
{
    static const TASKDIALOG_BUTTON Long[] = { { 100, L"A much longer button label here" }, { 101, L"Go" } };
    FN_TaskDialogIndirect pTaskDialogIndirect =
        (FN_TaskDialogIndirect)GetProcAddress(LoadLibraryW(L"comctl32.dll"), "TaskDialogIndirect");
    HDC Screen = GetDC(NULL);
    INT Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    TEXTMETRICW Text;
    HGDIOBJ Old;
    HFONT Font;
    LONG Expected;
    UINT i;

    /* A dialog uses the message font one pixel smaller, and a button is 14 dialog units high */
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Metrics.lfMessageFont.lfHeight++;
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    Old = SelectObject(Screen, Font);
    ok(GetTextMetricsW(Screen, &Text), "GetTextMetrics failed, error %lu\n", GetLastError());
    SelectObject(Screen, Old);
    DeleteObject(Font);
    ReleaseDC(NULL, Screen);
    Expected = MulDiv(14, Text.tmHeight, 8);
    ZeroMemory(&s_Result, sizeof(s_Result));
    s_Hook = SetWindowsHookExW(WH_CBT, MessageBoxHook, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "The CBT hook could not be set, error %lu\n", GetLastError());
    MessageBoxW(NULL, L"Do you want to save changes to Untitled?", L"Heights", MB_YESNO | MB_ICONQUESTION);
    UnhookWindowsHookEx(s_Hook);
    ok(s_Result.Seen && s_Result.Count == 2, "The message box showed %u push buttons\n", s_Result.Count);
    for (i = 0; i < s_Result.Count; i++)
    {
        LONG Width = s_Result.Rects[i].right - s_Result.Rects[i].left;
        LONG Height = s_Result.Rects[i].bottom - s_Result.Rects[i].top;

        ok(Width == MulDiv(75, Dpi, 96) && Height == Expected, "Message box button %u is %ldx%ld instead of %dx%ld\n", i, Width,
           Height, MulDiv(75, Dpi, 96), Expected);
    }

    if (!pTaskDialogIndirect)
    {
        skip("TaskDialogIndirect is not available\n");
        return;
    }
    CheckTaskDialog(pTaskDialogIndirect, "Yes/No", TDCBF_YES_BUTTON | TDCBF_NO_BUTTON, NULL, 0, Dpi);
    CheckTaskDialog(pTaskDialogIndirect, "Retry/Cancel/Close",
                    TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON | TDCBF_CLOSE_BUTTON, NULL, 0, Dpi);
    CheckTaskDialog(pTaskDialogIndirect, "long label", 0, Long, ARRAYSIZE(Long), Dpi);
}
