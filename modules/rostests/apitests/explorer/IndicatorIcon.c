/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the input indicator knows whether its icon is in the taskbar
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <undocshell.h>

#define ILOT_UNINSTALL               0x00000001
#define ILOT_NOAPPLYTOCURRENTSESSION 0x00000020

/* Private values of the input indicator */
#define WM_WINDOW_ACTIVATE   (WM_USER + 10300)
#define LANGUAGE_ICON        223

/* Only a failure reaches this limit: it ends the test instead of blocking it */
#define WAIT_LIMIT 10000

#define TEST_LANGUAGE MAKELANGID(LANG_DANISH, SUBLANG_DANISH_DENMARK)
#define TEST_LAYOUT   L"0406:00000406"

typedef struct
{
    DWORD dwProfileType;
    LANGID langid;
    CLSID clsid;
    GUID guidProfile;
    GUID catid;
    DWORD dwSubstituteLayout;
    DWORD dwFlags;
    WCHAR szId[MAX_PATH];
} LAYOUTORTIPPROFILE;

typedef BOOL (WINAPI *PFN_INSTALLLAYOUTORTIP)(PCWSTR, DWORD);
typedef UINT (WINAPI *PFN_ENUMENABLEDLAYOUTORTIP)(PCWSTR, PCWSTR, PCWSTR, LAYOUTORTIPPROFILE *, UINT);

static PFN_INSTALLLAYOUTORTIP pInstallLayoutOrTip;
static PFN_ENUMENABLEDLAYOUTORTIP pEnumEnabledLayoutOrTip;
static HWND Indicator, AppWindow;
static BOOL IconPresent, Enabled, DeclineModify, UpdateDuringModify;
static DWORD ChangeDuring = MAXDWORD;
static UINT RepeatedAdds;

static VOID
SetEnabled(BOOL Enable)
{
    DWORD Flags = ILOT_NOAPPLYTOCURRENTSESSION | (Enable ? 0 : ILOT_UNINSTALL);

    if (pInstallLayoutOrTip(TEST_LAYOUT, Flags))
        Enabled = Enable;
    ok(Enabled == Enable, "InstallLayoutOrTip(%d) failed: %lu\n", Enable, GetLastError());
}

static VOID
UpdateIndicator(VOID)
{
    DWORD_PTR Result;

    ok(SendMessageTimeoutW(Indicator, WM_WINDOW_ACTIVATE, (WPARAM)AppWindow, 0, SMTO_NORMAL, WAIT_LIMIT, &Result),
       "The indicator does not answer: %lu\n", GetLastError());
}

static BOOL
HandleIcon(DWORD Message)
{
    BOOL Result = (Message == NIM_ADD) != IconPresent;

    if (Message == NIM_ADD && IconPresent)
        ++RepeatedAdds;
    if (Message == NIM_ADD || Message == NIM_DELETE)
        IconPresent = Message == NIM_ADD;
    if (Message == NIM_MODIFY && DeclineModify)
    {
        DeclineModify = FALSE;
        Result = FALSE;
    }

    if (Message == NIM_MODIFY && UpdateDuringModify)
    {
        UpdateDuringModify = FALSE;
        UpdateIndicator();
    }
    if (Message == ChangeDuring)
    {
        ChangeDuring = MAXDWORD;
        SetEnabled(!Enabled);
        UpdateIndicator();
    }
    return Result;
}

static LRESULT CALLBACK
TrayProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const COPYDATASTRUCT *Copy = (const COPYDATASTRUCT *)lParam;
    const TRAYNOTIFYDATAW *Data;

    if (Message != WM_COPYDATA)
        return DefWindowProcW(Window, Message, wParam, lParam);
    if ((HWND)wParam != Indicator || Copy->dwData != TABDMC_NOTIFY || Copy->cbData < sizeof(*Data))
        return FALSE;
    Data = (const TRAYNOTIFYDATAW *)Copy->lpData;
    return Data->nid.uID == LANGUAGE_ICON && HandleIcon(Data->dwMessage);
}

static VOID
TestNextUpdate(PCSTR Case)
{
    RepeatedAdds = 0;
    UpdateIndicator();
    ok(IconPresent == Enabled, "%s, after the next update: icon %d, language %d\n", Case, IconPresent, Enabled);
    ok(!RepeatedAdds, "%s: the indicator added its icon again\n", Case);
}

static VOID
TestFailedModify(VOID)
{
    DeclineModify = TRUE;
    UpdateIndicator();
    ok(!DeclineModify, "The indicator did not change its icon\n");
    DeclineModify = FALSE;
    TestNextUpdate("Declined change");

    IconPresent = FALSE;
    UpdateDuringModify = TRUE;
    RepeatedAdds = 0;
    UpdateIndicator();
    ok(!UpdateDuringModify, "The indicator did not change its icon\n");
    UpdateDuringModify = FALSE;
    ok(IconPresent, "The indicator did not add its lost icon\n");
    ok(!RepeatedAdds, "The indicator added its lost icon %u times too often\n", RepeatedAdds);
    TestNextUpdate("Lost icon");
}

static VOID
TestChange(PCSTR Case, DWORD During, BOOL Enable)
{
    SetEnabled(Enable);
    ChangeDuring = During;
    UpdateIndicator();
    ok(ChangeDuring == MAXDWORD, "%s: the indicator did not send message %lu\n", Case, During);
    ChangeDuring = MAXDWORD;
    ok(IconPresent == Enabled, "%s: icon %d, language %d\n", Case, IconPresent, Enabled);
    TestNextUpdate(Case);
}

static VOID
TestWithTray(HWND Tray)
{
    ok(FindWindowW(L"Shell_TrayWnd", NULL) == Tray, "Another taskbar is in front\n");
    if (FindWindowW(L"Shell_TrayWnd", NULL) != Tray)
        return;

    SetEnabled(TRUE);
    UpdateIndicator();
    ok(IconPresent, "The indicator did not add its icon\n");

    TestFailedModify();
    TestChange("Enabled during the removal", NIM_DELETE, FALSE);

    DeclineModify = TRUE;
    TestChange("Disabled during a declined change", NIM_MODIFY, TRUE);
    DeclineModify = FALSE;

    SetEnabled(FALSE);
    UpdateIndicator();
    ok(!IconPresent, "The indicator did not remove its icon\n");

    TestChange("Disabled during the addition", NIM_ADD, TRUE);

    if (Enabled)
    {
        SetEnabled(FALSE);
        UpdateIndicator();
    }
}

static BOOL
IsOnlyLanguage(VOID)
{
    static LAYOUTORTIPPROFILE Profiles[2];

    return pEnumEnabledLayoutOrTip(NULL, NULL, NULL, Profiles, ARRAYSIZE(Profiles)) == 1 &&
           Profiles[0].langid != TEST_LANGUAGE && GetKeyboardLayoutList(0, NULL) == 1;
}

START_TEST(IndicatorIcon)
{
    HMODULE Input = LoadLibraryW(L"input.dll");
    HINSTANCE Instance = GetModuleHandleW(NULL);
    WNDCLASSW Class = {0};
    HWND Tray;

    if (Input)
    {
        pInstallLayoutOrTip = (PFN_INSTALLLAYOUTORTIP)GetProcAddress(Input, "InstallLayoutOrTip");
        pEnumEnabledLayoutOrTip = (PFN_ENUMENABLEDLAYOUTORTIP)GetProcAddress(Input, "EnumEnabledLayoutOrTip");
    }
    Indicator = FindWindowW(L"Indicator", NULL);
    if (!Indicator || !pInstallLayoutOrTip || !pEnumEnabledLayoutOrTip || !IsOnlyLanguage())
    {
        skip("This needs the input indicator and only one enabled language\n");
        if (Input)
            FreeLibrary(Input);
        return;
    }

    AppWindow = CreateWindowExW(0, L"Static", L"IndicatorIcon", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, NULL,
                                NULL, Instance, NULL);
    Class.lpfnWndProc = TrayProc;
    Class.hInstance = Instance;
    Class.lpszClassName = L"Shell_TrayWnd";
    RegisterClassW(&Class);
    Tray = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 1, 1, NULL,
                           NULL, Instance, NULL);
    ok(AppWindow && Tray, "CreateWindowExW failed: %lu\n", GetLastError());
    if (AppWindow && Tray)
        TestWithTray(Tray);

    DestroyWindow(Tray);
    DestroyWindow(AppWindow);
    UnregisterClassW(Class.lpszClassName, Instance);
    FreeLibrary(Input);
}
