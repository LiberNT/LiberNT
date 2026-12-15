/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which font a task dialog gives its controls: the visual style's text font, never the message font
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>

typedef HRESULT(WINAPI *FN_TaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

typedef struct
{
    LOGFONTW Button;
    RECT Window;
    BOOL HasButton;
    BOOL Seen;
} FONT_RESULT;

static BOOL CALLBACK
FindButtonFont(HWND hwnd, LPARAM lParam)
{
    FONT_RESULT *Result = (FONT_RESULT *)lParam;
    WCHAR Class[16];
    HFONT Font;

    if (!Result->HasButton && GetClassNameW(hwnd, Class, ARRAYSIZE(Class)) && !lstrcmpiW(Class, L"Button") &&
        (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE))
    {
        Font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
        Result->HasButton = Font && GetObjectW(Font, sizeof(Result->Button), &Result->Button) == sizeof(LOGFONTW);
    }
    return TRUE;
}

static HRESULT CALLBACK
TaskDialogCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    if (uNotification == TDN_CREATED)
    {
        FONT_RESULT *Result = (FONT_RESULT *)lpRefData;

        GetWindowRect(hwnd, &Result->Window);
        EnumChildWindows(hwnd, FindButtonFont, (LPARAM)Result);
        Result->Seen = TRUE;
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return S_OK;
}

static VOID
RunTaskDialog(FN_TaskDialogIndirect pTaskDialogIndirect, FONT_RESULT *Result)
{
    TASKDIALOGCONFIG Config;
    int Button = 0;

    ZeroMemory(&Config, sizeof(Config));
    ZeroMemory(Result, sizeof(*Result));
    Config.cbSize = sizeof(Config);
    Config.pszWindowTitle = L"Fonts";
    Config.pszMainInstruction = L"Do you want to save changes to Untitled?";
    Config.pszContent = L"Your changes will be lost if you don't save them.";
    Config.dwCommonButtons = TDCBF_OK_BUTTON;
    Config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    Config.pfCallback = TaskDialogCallback;
    Config.lpCallbackData = (LONG_PTR)Result;
    ok(pTaskDialogIndirect(&Config, &Button, NULL, NULL) == S_OK, "The task dialog failed\n");
    ok(Result->Seen && Result->HasButton, "The task dialog showed no push button with a font\n");
}

static VOID
ExpectedFont(LOGFONTW *Font, INT Dpi)
{
    HTHEME Theme = OpenThemeData(NULL, L"TEXTSTYLE");
    HDC Screen = GetDC(NULL);
    BOOL Found = Theme && SUCCEEDED(GetThemeFont(Theme, Screen, TEXT_BODYTEXT, 0, TMT_FONT, Font));

    ReleaseDC(NULL, Screen);
    if (Theme)
        CloseThemeData(Theme);
    if (Found)
        return;
    ZeroMemory(Font, sizeof(*Font));
    Font->lfHeight = -MulDiv(9, Dpi, 72);
    lstrcpyW(Font->lfFaceName, L"Segoe UI");
}

static VOID
RestoreMetrics(const NONCLIENTMETRICSW *Saved, INT Minimum)
{
    NONCLIENTMETRICSW Metrics = *Saved;

    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0), "Restoring the message font failed\n");
    /* The reported caption width follows the caption height, only SM_CXMIN shows the stored one */
    Metrics.iCaptionWidth -= (GetSystemMetrics(SM_CXMIN) - Minimum) / 3;
    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0), "Restoring the caption width failed\n");
    ok(GetSystemMetrics(SM_CXMIN) == Minimum, "The minimum window width is %d instead of %d after the test\n",
       GetSystemMetrics(SM_CXMIN), Minimum);
}

static VOID
CheckDialogFont(FN_TaskDialogIndirect pTaskDialogIndirect, PCSTR Theme, INT Dpi)
{
    NONCLIENTMETRICSW Saved, Large;
    FONT_RESULT Normal, Big;
    LOGFONTW Expected;
    INT Minimum = GetSystemMetrics(SM_CXMIN);

    ExpectedFont(&Expected, Dpi);
    Saved.cbSize = sizeof(Saved);
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Saved), &Saved, 0), "SPI_GETNONCLIENTMETRICS failed\n");
    RunTaskDialog(pTaskDialogIndirect, &Normal);
    Large = Saved;
    Large.lfMessageFont.lfHeight = Saved.lfMessageFont.lfHeight * 2;
    lstrcpyW(Large.lfMessageFont.lfFaceName, L"Courier New");
    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Large), &Large, 0), "SPI_SETNONCLIENTMETRICS failed\n");
    RunTaskDialog(pTaskDialogIndirect, &Big);
    RestoreMetrics(&Saved, Minimum);
    ok(Normal.HasButton && !lstrcmpW(Normal.Button.lfFaceName, Expected.lfFaceName) &&
           Normal.Button.lfHeight == Expected.lfHeight,
       "%s: with the message font '%ls' %ld the task dialog's buttons use '%ls' %ld instead of '%ls' %ld\n", Theme,
       Saved.lfMessageFont.lfFaceName, Saved.lfMessageFont.lfHeight, Normal.Button.lfFaceName, Normal.Button.lfHeight,
       Expected.lfFaceName, Expected.lfHeight);
    ok(Big.HasButton && !lstrcmpW(Big.Button.lfFaceName, Expected.lfFaceName) && Big.Button.lfHeight == Expected.lfHeight,
       "%s: with the message font '%ls' %ld the task dialog's buttons use '%ls' %ld instead of '%ls' %ld\n", Theme,
       Large.lfMessageFont.lfFaceName, Large.lfMessageFont.lfHeight, Big.Button.lfFaceName, Big.Button.lfHeight,
       Expected.lfFaceName, Expected.lfHeight);
    ok(Big.Window.right - Big.Window.left == Normal.Window.right - Normal.Window.left &&
           Big.Window.bottom - Big.Window.top == Normal.Window.bottom - Normal.Window.top,
       "%s: a twice larger message font resized the task dialog from %ldx%ld to %ldx%ld\n", Theme,
       Normal.Window.right - Normal.Window.left, Normal.Window.bottom - Normal.Window.top,
       Big.Window.right - Big.Window.left, Big.Window.bottom - Big.Window.top);
}

static VOID
CheckBreezeFont(FN_TaskDialogIndirect pTaskDialogIndirect, INT Dpi)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    static const WCHAR Key[] = L"Software\\LiberNT\\Theme";
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Global[MAX_PATH], Font[MAX_PATH];
    DWORD Size = sizeof(Global);
    BOOL Had;
    LOGFONTW Theme;
    HTHEME Text;
    HDC Screen;
    PWSTR Comma;

    if (!pApply || !pClear)
    {
        skip("The LiberNT theme engine is not available\n");
        return;
    }
    Had = RegGetValueW(HKEY_CURRENT_USER, Key, L"GlobalTheme", RRF_RT_REG_SZ, NULL, Global, &Size) == ERROR_SUCCESS;
    ok(pApply(L"org.kde.breeze.desktop") == S_OK, "The Breeze global theme could not be applied\n");
    Size = sizeof(Font);
    ok(RegGetValueW(HKEY_CURRENT_USER, Key, L"Font", RRF_RT_REG_SZ, NULL, Font, &Size) == ERROR_SUCCESS &&
           (Comma = wcschr(Font, L',')) != NULL,
       "Breeze selected no font\n");
    Text = OpenThemeData(NULL, L"TEXTSTYLE");
    ok(Text != NULL, "Under Breeze the visual style has no TEXTSTYLE class\n");
    if (Text && (Comma = wcschr(Font, L',')) != NULL)
    {
        ZeroMemory(&Theme, sizeof(Theme));
        Screen = GetDC(NULL);
        ok(GetThemeFont(Text, Screen, TEXT_BODYTEXT, 0, TMT_FONT, &Theme) == S_OK &&
               !wcsncmp(Theme.lfFaceName, Font, Comma - Font) && !Theme.lfFaceName[Comma - Font] &&
               Theme.lfHeight == -MulDiv(_wtoi(Comma + 1), Dpi, 72),
           "Under Breeze the TEXTSTYLE body font is '%ls' %ld instead of the theme font '%ls'\n", Theme.lfFaceName,
           Theme.lfHeight, Font);
        ReleaseDC(NULL, Screen);
        CloseThemeData(Text);
        CheckDialogFont(pTaskDialogIndirect, "Breeze", Dpi);
    }
    if (Had)
        pApply(Global);
    else
        pClear();
}

START_TEST(TaskDialogFont)
{
    FN_TaskDialogIndirect pTaskDialogIndirect =
        (FN_TaskDialogIndirect)GetProcAddress(LoadLibraryW(L"comctl32.dll"), "TaskDialogIndirect");
    HDC Screen = GetDC(NULL);
    INT Dpi = GetDeviceCaps(Screen, LOGPIXELSY);

    ReleaseDC(NULL, Screen);
    if (!pTaskDialogIndirect)
    {
        skip("TaskDialogIndirect is not available\n");
        return;
    }
    CheckDialogFont(pTaskDialogIndirect, "default", Dpi);
    CheckBreezeFont(pTaskDialogIndirect, Dpi);
}
