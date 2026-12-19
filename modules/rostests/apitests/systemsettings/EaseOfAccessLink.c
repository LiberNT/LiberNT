/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Ease of Access opens in Settings and that no access.cpl is installed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <winuser.h>
#include <shellapi.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <strsafe.h>

#define OPEN_LIMIT 30000

static VOID
CheckNoAccessCpl(VOID)
{
    WCHAR Path[MAX_PATH];
    DWORD Attributes, Error;
    HRESULT hr;
    UINT Length = GetSystemDirectoryW(Path, _countof(Path));

    ok(Length != 0 && Length < _countof(Path), "GetSystemDirectoryW returned %u\n", Length);
    if (!Length || Length >= _countof(Path))
        return;

    hr = StringCchCatW(Path, _countof(Path), L"\\access.cpl");
    ok(SUCCEEDED(hr), "Cannot build the access.cpl path, hr %#lx\n", hr);
    if (FAILED(hr))
        return;

    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES, "%ls is installed\n", Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
        ok(Error == ERROR_FILE_NOT_FOUND, "GetFileAttributesW(%ls) failed with error %lu\n", Path, Error);
}

#define ID_ICON_MOUSE (WM_APP + 0x4CE)

typedef enum
{
    MouseUri,
    AccessibilitySettings,
    EaseOfAccessCenter
} DESTINATION;

static BOOL Changed;

static VOID CALLBACK
OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Window && Object == OBJID_WINDOW && Child == CHILDID_SELF)
        Changed = TRUE;
}

static BOOL
IsAccessibilityPage(HWND Window)
{
    HWND Mouse = FindWindowExW(Window, NULL, L"Button", L"Mouse keys");
    HWND Sticky = FindWindowExW(Window, NULL, L"Button", L"Sticky keys");

    return Mouse && Sticky && (GetWindowLongW(Mouse, GWL_STYLE) & BS_TYPEMASK) == BS_CHECKBOX &&
           (GetWindowLongW(Sticky, GWL_STYLE) & BS_TYPEMASK) == BS_CHECKBOX;
}

static VOID
CheckAccessControls(HWND Window)
{
    HWND Show = FindWindowExW(Window, NULL, L"Button", L"Show sounds");
    HWND Choice = NULL;
    ACCESSTIMEOUT Timeout = { sizeof(Timeout) };
    BOOL Enabled, Success;

    ok(Show && IsWindowEnabled(Show), "Show sounds is missing or disabled\n");
    Success = SystemParametersInfoW(SPI_GETSHOWSOUNDS, 0, &Enabled, 0);
    ok(Success, "SPI_GETSHOWSOUNDS failed with %lu\n", GetLastError());
    if (Show && Success)
        ok(SendMessageW(Show, BM_GETCHECK, 0, 0) == (Enabled ? BST_CHECKED : BST_UNCHECKED), "Show sounds has the wrong state\n");

    while ((Choice = FindWindowExW(Window, Choice, L"ComboBox", NULL)) != NULL)
    {
        if (SendMessageW(Choice, CB_FINDSTRINGEXACT, -1, (LPARAM)L"Off") == 0 &&
            SendMessageW(Choice, CB_FINDSTRINGEXACT, -1, (LPARAM)L"5 minutes") == 1 &&
            SendMessageW(Choice, CB_FINDSTRINGEXACT, -1, (LPARAM)L"30 minutes") == 6)
            break;
    }
    ok(Choice && IsWindowEnabled(Choice), "Accessibility timeout choices are missing or disabled\n");
    Success = SystemParametersInfoW(SPI_GETACCESSTIMEOUT, sizeof(Timeout), &Timeout, 0);
    ok(Success, "SPI_GETACCESSTIMEOUT failed with %lu\n", GetLastError());
    if (Choice && Success)
    {
        LRESULT Selected = SendMessageW(Choice, CB_GETCURSEL, 0, 0);

        if (!(Timeout.dwFlags & ATF_TIMEOUTON))
            ok(Selected == 0, "Accessibility timeout should be off\n");
        else if (Selected >= 1 && Selected <= 6)
            ok(Timeout.iTimeOutMSec == Selected * 300000, "Wrong timeout for %lu ms\n", Timeout.iTimeOutMSec);
        else
            ok(Selected == 7, "Missing custom accessibility timeout\n");
    }
}

static BOOL CALLBACK
FindCenterTab(HWND Window, LPARAM Param)
{
    WCHAR Class[64], Title[64];

    if (GetClassNameW(Window, Class, _countof(Class)) && !wcscmp(Class, L"ShellTabWindowClass") &&
        GetWindowTextW(Window, Title, _countof(Title)) && !wcscmp(Title, L"Ease of Access Center"))
    {
        *(BOOL *)Param = TRUE;
        return FALSE;
    }
    return TRUE;
}

static HWND
FindDestination(DESTINATION Target)
{
    HWND Window;

    if (Target == EaseOfAccessCenter)
    {
        BOOL Found = FALSE;

        Window = FindWindowW(L"CabinetWClass", L"Ease of Access Center");
        if (Window)
            EnumChildWindows(Window, FindCenterTab, (LPARAM)&Found);
        return Found ? Window : NULL;
    }
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    if (Window)
        return IsAccessibilityPage(Window) ? Window : NULL;
    if (Target == MouseUri)
        return FindWindowW(L"ApplicationFrameWindow", L"Settings");
    return FindWindowW(L"#32770", L"Accessibility");
}

static HWND
WaitForDestination(DESTINATION Target)
{
    DWORD Start = GetTickCount(), Elapsed;
    HWND Window;
    MSG Message;

    Changed = TRUE;
    for (;;)
    {
        if (Changed)
        {
            Changed = FALSE;
            Window = FindDestination(Target);
            if (Window && IsWindowVisible(Window))
                return Window;
        }
        Elapsed = GetTickCount() - Start;
        if (Elapsed >= OPEN_LIMIT ||
            MsgWaitForMultipleObjects(0, NULL, FALSE, OPEN_LIMIT - Elapsed, QS_ALLINPUT) != WAIT_OBJECT_0)
            return NULL;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static BOOL
CheckDestination(PCSTR Route, DESTINATION Target, BOOL *NativeSettings)
{
    HWND Window = WaitForDestination(Target);
    HANDLE Process = NULL;
    DWORD Id, Wait;
    BOOL Matched, Closed;

    ok(Window != NULL, "%s did not open the requested page\n", Route);
    if (!Window)
        return FALSE;
    Matched = Window != FindWindowW(L"#32770", L"Accessibility");
    ok(Matched, "%s opened the old Accessibility applet\n", Route);
    if (NativeSettings)
    {
        *NativeSettings = Window == FindWindowW(L"LiberNTSettingsWindow", NULL);
        if (*NativeSettings)
            CheckAccessControls(Window);
    }
    if (!Matched || Window == FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        if (GetWindowThreadProcessId(Window, &Id))
            Process = OpenProcess(SYNCHRONIZE, FALSE, Id);
        ok(Process != NULL, "%s process cannot be opened, error %lu\n", Route, GetLastError());
    }
    Closed = PostMessageW(Window, WM_CLOSE, 0, 0);
    ok(Closed, "%s did not accept WM_CLOSE, error %lu\n", Route, GetLastError());
    if (Process)
    {
        Wait = Closed ? WaitForSingleObject(Process, OPEN_LIMIT) : WAIT_FAILED;
        CloseHandle(Process);
        ok(Wait == WAIT_OBJECT_0, "%s process did not exit, wait %lu\n", Route, Wait);
        Closed = Wait == WAIT_OBJECT_0;
    }
    return Closed;
}

static VOID
CheckLinks(VOID)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    HWND Tray;
    DWORD ShellId, TrayId;
    IOpenControlPanel *Panel;
    HWINEVENTHOOK Hook;
    HRESULT hr;
    BOOL Sent, NativeSettings = FALSE;

    if (FindWindowW(NULL, L"Settings") || FindWindowW(L"LiberNTSettingsWindow", NULL) ||
        FindWindowW(L"CabinetWClass", L"Ease of Access Center") || FindWindowW(L"#32770", L"Accessibility"))
    {
        skip("a Settings or Ease of Access window is already open\n");
        return;
    }
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed, error %lu\n", GetLastError());
    if (!Hook)
        return;

    Info.fMask = SEE_MASK_FLAG_NO_UI;
    Info.lpFile = L"ms-settings:easeofaccess-mouse";
    Info.nShow = SW_SHOWNORMAL;
    Sent = ShellExecuteExW(&Info);
    ok(Sent, "ShellExecuteEx(%ls) failed, error %lu\n", Info.lpFile, GetLastError());
    if (!Sent || !CheckDestination("Mouse URI", MouseUri, &NativeSettings))
        goto Done;

    hr = CoCreateInstance(&CLSID_OpenControlPanel, NULL, CLSCTX_INPROC_SERVER, &IID_IOpenControlPanel, (void **)&Panel);
    ok(hr == S_OK, "Creating OpenControlPanel failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IOpenControlPanel_Open(Panel, L"Microsoft.EaseOfAccessCenter", NULL, NULL);
        IOpenControlPanel_Release(Panel);
        ok(hr == S_OK, "Opening Microsoft.EaseOfAccessCenter failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr) && !CheckDestination("Control Panel", NativeSettings ? AccessibilitySettings : EaseOfAccessCenter, NULL))
            goto Done;
    }

    if (!NativeSettings)
    {
        skip("The LiberNT Mouse Keys tray callback is unavailable\n");
        goto Done;
    }
    Tray = FindWindowW(L"SystemTray_Main", NULL);
    Sent = Tray && GetWindowThreadProcessId(Tray, &TrayId) && GetWindowThreadProcessId(GetShellWindow(), &ShellId) &&
           TrayId == ShellId && PostMessageW(Tray, ID_ICON_MOUSE, ID_ICON_MOUSE, WM_LBUTTONDBLCLK);
    ok(Sent, "Cannot send the Mouse Keys double click to the shell\n");
    if (Sent)
        CheckDestination("Mouse Keys tray icon", AccessibilitySettings, NULL);

Done:
    ok(UnhookWinEvent(Hook), "UnhookWinEvent failed, error %lu\n", GetLastError());
}

START_TEST(EaseOfAccessLink)
{
    HRESULT hr;

    CheckNoAccessCpl();
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("English window and control names are required\n");
        return;
    }
    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckLinks();
        CoUninitialize();
    }
}
