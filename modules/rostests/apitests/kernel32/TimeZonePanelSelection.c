/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test selecting a time zone in the Date and Time applet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>
#include <commctrl.h>
#include <cpl.h>
#include <prsht.h>
#include <versionhelpers.h>

static HANDLE SheetReady, ZoneDialogReady;
static HWND Sheet, ZoneDialog;

static BOOL
EnableTimeZonePrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Enabled;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Enabled = LookupPrivilegeValueW(NULL, L"SeTimeZonePrivilege", &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

static LRESULT CALLBACK
ObserveDialogs(int Code, WPARAM wParam, LPARAM lParam)
{
    const CWPRETSTRUCT *Message = (const CWPRETSTRUCT *)lParam;
    WCHAR Class[16];

    if (Code == HC_ACTION && Message->message == WM_WINDOWPOSCHANGED &&
        IsWindowVisible(Message->hwnd) &&
        GetClassNameW(Message->hwnd, Class, ARRAYSIZE(Class)) && !lstrcmpW(Class, L"#32770"))
    {
        if (!Sheet && FindWindowExW(Message->hwnd, NULL, WC_TABCONTROLW, NULL))
        {
            Sheet = Message->hwnd;
            SetEvent(SheetReady);
        }
        else if (Sheet && !ZoneDialog && GetWindow(Message->hwnd, GW_OWNER) == Sheet)
        {
            ZoneDialog = Message->hwnd;
            SetEvent(ZoneDialogReady);
        }
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD WINAPI
RunApplet(PVOID Parameter)
{
    APPLET_PROC Applet = (APPLET_PROC)GetProcAddress((HMODULE)Parameter, "CPlApplet");
    HHOOK Hook;

    if (!Applet || !Applet(NULL, CPL_INIT, 0, 0))
        return 1;
    Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, ObserveDialogs, NULL, GetCurrentThreadId());
    if (Hook)
    {
        Applet(NULL, CPL_DBLCLK, 0, 0);
        UnhookWindowsHookEx(Hook);
    }
    Applet(NULL, CPL_EXIT, 0, 0);
    return Hook ? 0 : 1;
}

static BOOL CALLBACK
FindZoneButton(HWND Window, LPARAM Parameter)
{
    WCHAR Text[80];
    PWSTR Source, Destination = Text;

    if (!IsWindowVisible(Window) || !GetWindowTextW(Window, Text, ARRAYSIZE(Text)))
        return TRUE;
    for (Source = Text; *Source; ++Source)
    {
        if (*Source != L'&')
            *Destination++ = *Source;
    }
    *Destination = UNICODE_NULL;
    if (!wcsstr(Text, L"Change time zone") &&
        !wcsstr(Text, L"\x30be\x30fc\x30f3\x306e\x5909\x66f4"))
        return TRUE;
    *(HWND *)Parameter = Window;
    return FALSE;
}

static BOOL CALLBACK
FindCombo(HWND Window, LPARAM Parameter)
{
    WCHAR Class[16];

    if (!IsWindowVisible(Window) || !GetClassNameW(Window, Class, ARRAYSIZE(Class)) ||
        lstrcmpW(Class, L"ComboBox"))
        return TRUE;
    *(HWND *)Parameter = Window;
    return FALSE;
}

static BOOL
ReadZoneRow(HWND Combo, LRESULT Index, PWSTR Text, size_t Count)
{
    LRESULT Length = SendMessageW(Combo, CB_GETLBTEXTLEN, Index, 0);
    return Length > 0 && Length < Count &&
           SendMessageW(Combo, CB_GETLBTEXT, Index, (LPARAM)Text) != CB_ERR;
}

static BOOL
MatchesZoneRow(PCWSTR Text, PCWSTR English, PCWSTR Japanese)
{
    return wcsstr(Text, English) != NULL || (Japanese && wcsstr(Text, Japanese));
}

static BOOL
SelectTokyo(HWND Combo)
{
    WCHAR Text[256];
    LRESULT Index, Count = SendMessageW(Combo, CB_GETCOUNT, 0, 0);

    for (Index = 0; Index < Count; ++Index)
    {
        if (!ReadZoneRow(Combo, Index, Text, ARRAYSIZE(Text)) ||
            !MatchesZoneRow(Text, L"Tokyo", L"\x6771\x4eac"))
            continue;

        SendMessageW(Combo, CB_SETCURSEL, Index, 0);
        SendMessageW(GetParent(Combo), WM_COMMAND,
                     MAKEWPARAM(GetDlgCtrlID(Combo), CBN_SELCHANGE), (LPARAM)Combo);
        return TRUE;
    }
    return FALSE;
}

static BOOL
RunSelection(HMODULE Module, PCWSTR English, PCWSTR Japanese, PCWSTR WindowsFallback, BOOL ApplyTokyo)
{
    HANDLE Handles[2];
    DWORD Status;
    HWND Dialog = NULL, Combo = NULL, Change = NULL;
    BOOL Selected = FALSE;
    WCHAR Text[256] = L"";

    Sheet = ZoneDialog = NULL;
    SheetReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    ZoneDialogReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(SheetReady && ZoneDialogReady, "Creating applet events failed: %lu\n", GetLastError());
    if (!SheetReady || !ZoneDialogReady)
        goto Cleanup;
    Handles[0] = SheetReady;
    Handles[1] = CreateThread(NULL, 0, RunApplet, Module, 0, NULL);
    ok(Handles[1] != NULL, "Creating the applet thread failed: %lu\n", GetLastError());
    if (!Handles[1])
        goto Cleanup;

    Status = WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, INFINITE);
    ok(Status == WAIT_OBJECT_0, "The Date and Time applet did not open: %lu\n", Status);
    if (Status == WAIT_OBJECT_0)
    {
        Dialog = Sheet;
        EnumChildWindows(Sheet, FindZoneButton, (LPARAM)&Change);
        if (Change)
        {
            PostMessageW(Change, BM_CLICK, 0, 0);
            Handles[0] = ZoneDialogReady;
            Status = WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, INFINITE);
            ok(Status == WAIT_OBJECT_0, "The change time zone dialog did not open: %lu\n", Status);
            Dialog = ZoneDialog;
        }
        else
        {
            SendMessageW(Sheet, PSM_SETCURSEL, 1, 0);
        }

        if (Dialog)
            EnumChildWindows(Dialog, FindCombo, (LPARAM)&Combo);
        ok(Combo != NULL, "The time zone list did not open\n");
        if (Combo)
        {
            LRESULT Index = SendMessageW(Combo, CB_GETCURSEL, 0, 0);
            ok(Index != CB_ERR && ReadZoneRow(Combo, Index, Text, ARRAYSIZE(Text)) &&
               (MatchesZoneRow(Text, English, Japanese) ||
                (WindowsFallback && !IsReactOS() && broken(wcsstr(Text, WindowsFallback) != NULL))),
               "Expected initial selection %s, got %s\n", wine_dbgstr_w(English), wine_dbgstr_w(Text));
            if (ApplyTokyo)
            {
                Selected = SelectTokyo(Combo);
                ok(Selected, "Tokyo was absent from the time zone list\n");
            }
        }
        if (Selected)
            SendDlgItemMessageW(Dialog, IDOK, BM_CLICK, 0, 0);
        if (Dialog != Sheet && IsWindow(Dialog))
            PostMessageW(Dialog, WM_CLOSE, 0, 0);
        if (IsWindow(Sheet))
            PostMessageW(Sheet, WM_CLOSE, 0, 0);
    }

    WaitForSingleObject(Handles[1], INFINITE);
    CloseHandle(Handles[1]);

Cleanup:
    if (ZoneDialogReady)
        CloseHandle(ZoneDialogReady);
    if (SheetReady)
        CloseHandle(SheetReady);
    return Selected;
}

START_TEST(TimeZonePanelSelection)
{
    DYNAMIC_TIME_ZONE_INFORMATION Original, Current = { 0 };
    HMODULE Module;
    WCHAR Enable[2];

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_TIMEZONE_CPL", Enable, ARRAYSIZE(Enable)) != 1 ||
        Enable[0] != L'1')
    {
        skip("Set LIBERNT_TEST_TIMEZONE_CPL=1 and apply Korea Standard Time before running this test\n");
        return;
    }

    if (GetDynamicTimeZoneInformation(&Original) == TIME_ZONE_ID_INVALID ||
        lstrcmpW(Original.TimeZoneKeyName, L"Korea Standard Time"))
    {
        skip("Select Korea Standard Time before running this test\n");
        return;
    }
    Module = LoadLibraryExW(L"timedate.cpl", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ok(Module != NULL, "Loading timedate.cpl failed: %lu\n", GetLastError());
    if (!Module)
        return;

    if (RunSelection(Module, L"Seoul", L"\x30bd\x30a6\x30eb", NULL, TRUE))
    {
        ok(GetDynamicTimeZoneInformation(&Current) != TIME_ZONE_ID_INVALID,
           "GetDynamicTimeZoneInformation failed: %lu\n", GetLastError());
        ok(!lstrcmpW(Current.TimeZoneKeyName, L"Tokyo Standard Time"),
           "Applying Tokyo saved the key %s\n", wine_dbgstr_w(Current.TimeZoneKeyName));
        ok(Current.Bias == -540, "Applying Tokyo saved bias %ld\n", Current.Bias);
        ok(!Current.DynamicDaylightTimeDisabled, "Applying Tokyo disabled dynamic daylight saving time\n");
        RunSelection(Module, L"Tokyo", L"\x6771\x4eac", NULL, FALSE);
        if (EnableTimeZonePrivilege())
            ok(SetDynamicTimeZoneInformation(&Original), "Restoring the original time zone failed: %lu\n", GetLastError());
        else
            ok(FALSE, "Enabling SeTimeZonePrivilege for restoration failed: %lu\n", GetLastError());
    }
    FreeLibrary(Module);
}

static VOID
CheckLegacySelection(HMODULE Module, HKEY Key, const TIME_ZONE_INFORMATION *Legacy,
                     PCWSTR Expected, PCWSTR WindowsFallback)
{
    DYNAMIC_TIME_ZONE_INFORMATION Current = { 0 };
    LONG Status;

    if (!SetTimeZoneInformation(Legacy))
    {
        ok(FALSE, "Applying the legacy time zone failed: %lu\n", GetLastError());
        return;
    }
    Status = RegDeleteValueW(Key, L"TimeZoneKeyName");
    ok(Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND,
       "Removing the saved time-zone key returned %ld\n", Status);
    if (Status != ERROR_SUCCESS && Status != ERROR_FILE_NOT_FOUND)
        return;

    ok(GetDynamicTimeZoneInformation(&Current) != TIME_ZONE_ID_INVALID &&
       (!Current.TimeZoneKeyName[0] || !lstrcmpW(Current.TimeZoneKeyName, Legacy->StandardName)),
       "The legacy fixture gave dynamic key %s\n", wine_dbgstr_w(Current.TimeZoneKeyName));
    RunSelection(Module, Expected, NULL, WindowsFallback, FALSE);
}

START_TEST(TimeZonePanelLegacySelection)
{
    DYNAMIC_TIME_ZONE_INFORMATION Original;
    TIME_ZONE_INFORMATION Legacy = { 0 };
    HMODULE Module;
    HKEY Key;
    LONG Status;
    WCHAR Enable[2];

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_TIMEZONE_CPL_LEGACY", Enable, ARRAYSIZE(Enable)) != 1 ||
        Enable[0] != L'1')
    {
        skip("Set LIBERNT_TEST_TIMEZONE_CPL_LEGACY=1 in an elevated English test guest\n");
        return;
    }
    if (GetDynamicTimeZoneInformation(&Original) == TIME_ZONE_ID_INVALID || !Original.TimeZoneKeyName[0])
    {
        skip("Select a named time zone before running this test\n");
        return;
    }
    Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\TimeZoneInformation",
                           0, KEY_SET_VALUE, &Key);
    ok(Status == ERROR_SUCCESS, "Opening the current time-zone settings returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;

    Module = LoadLibraryExW(L"timedate.cpl", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ok(Module != NULL, "Loading timedate.cpl failed: %lu\n", GetLastError());
    if (Module)
    {
        if (EnableTimeZonePrivilege())
        {
            lstrcpyW(Legacy.StandardName, L"Coordinated Universal Time");
            lstrcpyW(Legacy.DaylightName, Legacy.StandardName);
            CheckLegacySelection(Module, Key, &Legacy, L"Coordinated Universal Time", NULL);

            ZeroMemory(&Legacy, sizeof(Legacy));
            Legacy.Bias = -345;
            Legacy.DaylightBias = -60;
            CheckLegacySelection(Module, Key, &Legacy, L"Kathmandu", L"International Date Line West");

            ok(SetDynamicTimeZoneInformation(&Original), "Restoring the original time zone failed: %lu\n", GetLastError());
        }
        else
            ok(FALSE, "Enabling SeTimeZonePrivilege failed: %lu\n", GetLastError());
        FreeLibrary(Module);
    }
    RegCloseKey(Key);
}
