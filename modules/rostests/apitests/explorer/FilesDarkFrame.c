/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window tells DWM whether its frame is dark
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);

static HWND ShownRoot;
static PCWSTR ExpectedTitle;

static VOID CALLBACK
TitleChanged(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32], Title[MAX_PATH];
    INT Length = lstrlenW(ExpectedTitle);

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (ShownRoot || Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpW(Class, L"CabinetWClass") || !GetWindowTextW(Window, Title, _countof(Title)) ||
        lstrlenW(Title) < Length ||
        CompareStringW(LOCALE_INVARIANT, 0, Title, Length, ExpectedTitle, Length) != CSTR_EQUAL ||
        (Title[Length] != UNICODE_NULL && Title[Length] != L' '))
        return;
    ShownRoot = Window;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static HWND
OpenFolder(PCWSTR Path, PCWSTR Name)
{
    INT_PTR Result;
    MSG Message;

    ShownRoot = NULL;
    ExpectedTitle = Name;
    Result = (INT_PTR)ShellExecuteW(NULL, L"open", L"explorer.exe", Path, NULL, SW_SHOWNORMAL);
    ok(Result > 32, "Explorer could not be started: %Id\n", Result);
    if (Result <= 32)
        return NULL;
    while (!ShownRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    return ShownRoot;
}

static VOID
CheckFrame(HWND Window, BOOL Expected, PCSTR Context)
{
    BOOL Dark = 0xCC;
    HRESULT hr;

    SendMessageW(Window, WM_NULL, 0, 0);
    hr = DwmGetWindowAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    ok(hr == S_OK, "%s: DwmGetWindowAttribute returned %08lx\n", Context, hr);
    ok(Dark == Expected, "%s: the dark frame attribute is %d, expected %d\n", Context, Dark, Expected);
}

START_TEST(FilesDarkFrame)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"", Temp[MAX_PATH], First[MAX_PATH], Second[MAX_PATH];
    DWORD Size = sizeof(Previous), Light = 1;
    HWND Live = NULL, Fresh = NULL;
    HWINEVENTHOOK Hook;

    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(First, L"%slntdark1", Temp);
    wsprintfW(Second, L"%slntdark2", Temp);
    CreateDirectoryW(First, NULL);
    CreateDirectoryW(Second, NULL);
    Hook = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The folder windows could not be watched\n");
    if (!Hook)
        goto Done;

    if (!pApply || !pClear)
    {
        Size = sizeof(Light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &Light, &Size);
        Live = OpenFolder(First, L"lntdark1");
        ok(Live != NULL, "The folder window did not open\n");
        if (Live)
            CheckFrame(Live, !Light, "Current mode");
        goto Done;
    }

    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Live = OpenFolder(First, L"lntdark1");
    ok(Live != NULL, "The first folder window did not open\n");
    if (!Live)
        goto Restore;
    CheckFrame(Live, FALSE, "Opened under the light theme");
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The Earzu Dark global theme could not be applied\n");
    CheckFrame(Live, TRUE, "Switched to the dark theme");
    Fresh = OpenFolder(Second, L"lntdark2");
    ok(Fresh != NULL, "The second folder window did not open\n");
    if (Fresh)
        CheckFrame(Fresh, TRUE, "Opened under the dark theme");
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied again\n");
    CheckFrame(Live, FALSE, "Switched back to the light theme");
    if (Fresh)
        CheckFrame(Fresh, FALSE, "Dark window switched to the light theme");

Restore:
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
Done:
    if (Live)
        PostMessageW(Live, WM_CLOSE, 0, 0);
    if (Fresh)
        PostMessageW(Fresh, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    RemoveDirectoryW(First);
    RemoveDirectoryW(Second);
}
