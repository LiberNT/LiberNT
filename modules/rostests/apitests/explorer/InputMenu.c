/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the menu of the input indicator switches to a layout that is not loaded yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

#define ILOT_UNINSTALL               0x00000001
#define ILOT_NOAPPLYTOCURRENTSESSION 0x00000020

/* Private messages of the input indicator */
#define WM_WINDOW_ACTIVATE (WM_USER + 10300)
#define WM_NOTIFYICONMSG   0x8064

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

static HWND MenuWindow;
static HKL NewLayout;

static VOID CALLBACK
MenuOpened(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    MenuWindow = Window;
}

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INPUTLANGCHANGE)
        NewLayout = (HKL)lParam;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
IsLoaded(LANGID Language)
{
    HKL Layouts[64];
    int i, Count = GetKeyboardLayoutList(ARRAYSIZE(Layouts), Layouts);

    for (i = 0; i < Count; ++i)
    {
        if (LOWORD(Layouts[i]) == Language)
            return TRUE;
    }
    return FALSE;
}

static UINT
CountProfiles(LANGID Language, UINT *InLanguage)
{
    static LAYOUTORTIPPROFILE Profiles[128];
    UINT i, Count = pEnumEnabledLayoutOrTip(NULL, NULL, NULL, Profiles, ARRAYSIZE(Profiles));

    *InLanguage = 0;
    for (i = 0; i < Count; ++i)
        *InLanguage += Profiles[i].langid == Language;
    return Count < ARRAYSIZE(Profiles) ? Count : 0;
}

static BOOL
WaitUntilSet(const VOID *Value)
{
    ULONGLONG Limit = GetTickCount64() + WAIT_LIMIT, Now;
    MSG Msg;

    while (!*(PVOID const volatile *)Value && (Now = GetTickCount64()) < Limit)
    {
        MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(Limit - Now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    return *(PVOID const *)Value != NULL;
}

static VOID
ChooseLanguage(HWND Indicator)
{
    WCHAR Language[80], Text[200];
    DWORD_PTR Menu = 0;
    int i, Count, Item = -1;

    SendMessageTimeoutW(MenuWindow, MN_GETHMENU, 0, 0, SMTO_ABORTIFHUNG, WAIT_LIMIT, &Menu);
    Count = GetMenuItemCount((HMENU)Menu);
    GetLocaleInfoW(TEST_LANGUAGE, LOCALE_SLANGUAGE, Language, ARRAYSIZE(Language));
    for (i = 0; i < Count && Item < 0; ++i)
    {
        if (GetMenuStringW((HMENU)Menu, i, Text, ARRAYSIZE(Text), MF_BYPOSITION) && wcsstr(Text, Language))
            Item = i;
    }
    ok(Item >= 0, "%ls is not one of the %d items\n", Language, Count);
    for (i = 0; i <= Item; ++i)
        PostMessageW(Indicator, WM_KEYDOWN, VK_DOWN, 0);
    PostMessageW(Indicator, WM_KEYDOWN, Item >= 0 ? VK_RETURN : VK_ESCAPE, 0);
}

static VOID
TestMenu(HWND Indicator, HWND Window)
{
    DWORD_PTR Result;
    DWORD Process = 0;
    HWINEVENTHOOK Hook;

    GetWindowThreadProcessId(Indicator, &Process);
    Hook = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART, NULL, MenuOpened, Process, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    ok(SendMessageTimeoutW(Indicator, WM_WINDOW_ACTIVATE, (WPARAM)Window, 0, SMTO_ABORTIFHUNG, WAIT_LIMIT, &Result),
       "The indicator does not answer: %lu\n", GetLastError());

    AllowSetForegroundWindow(Process);
    PostMessageW(Indicator, WM_NOTIFYICONMSG, 0, WM_LBUTTONUP);
    ok(WaitUntilSet(&MenuWindow), "The menu did not open\n");
    if (MenuWindow)
    {
        NewLayout = NULL;
        ChooseLanguage(Indicator);
        ok(WaitUntilSet(&NewLayout), "The window did not get another layout\n");
        ok(LOWORD(NewLayout) == TEST_LANGUAGE, "The window got %p\n", NewLayout);
        ok(LOWORD(GetKeyboardLayout(0)) == TEST_LANGUAGE, "The thread has %p\n", GetKeyboardLayout(0));
        ok(IsLoaded(TEST_LANGUAGE), "The layout is not loaded\n");
    }
    UnhookWinEvent(Hook);
}

static VOID
TestWithProfile(HWND Indicator, HWND Window, HKL Default, UINT Profiles)
{
    HKL Previous = GetKeyboardLayout(0), Current = NULL;
    BOOL Installed;
    UINT InLanguage;

    Installed = pInstallLayoutOrTip(TEST_LAYOUT, ILOT_NOAPPLYTOCURRENTSESSION);
    ok(Installed, "InstallLayoutOrTip failed: %lu\n", GetLastError());
    if (!Installed)
        return;

    ok(!IsLoaded(TEST_LANGUAGE), "InstallLayoutOrTip loaded the layout\n");
    TestMenu(Indicator, Window);

    ActivateKeyboardLayout(Previous, 0);
    SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &Default, 0);
    ok(pInstallLayoutOrTip(TEST_LAYOUT, ILOT_UNINSTALL), "Removing the layout failed: %lu\n", GetLastError());

    ok(CountProfiles(TEST_LANGUAGE, &InLanguage) == Profiles && !InLanguage, "The profiles are not the same\n");
    ok(!IsLoaded(TEST_LANGUAGE), "The layout is still loaded\n");
    ok(GetKeyboardLayout(0) == Previous, "The thread has %p, not %p\n", GetKeyboardLayout(0), Previous);
    SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &Current, 0);
    ok(Current == Default, "The default is %p, not %p\n", Current, Default);
}

static VOID
TestIndicator(HWND Indicator)
{
    HKL Default = NULL;
    HWND Window;
    WNDCLASSW Class = {0};
    UINT InLanguage, Profiles = CountProfiles(TEST_LANGUAGE, &InLanguage);

    if (!Profiles)
    {
        skip("The enabled languages are not known\n");
        return;
    }
    if (InLanguage || IsLoaded(TEST_LANGUAGE))
    {
        skip("The language is enabled or loaded already\n");
        return;
    }
    if (!SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &Default, 0) || !Default)
    {
        skip("The default layout is not known: %lu\n", GetLastError());
        return;
    }

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"InputMenuTest";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"InputMenu", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Window)
    {
        SetForegroundWindow(Window);
        TestWithProfile(Indicator, Window, Default, Profiles);
        DestroyWindow(Window);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

START_TEST(InputMenu)
{
    HWND Indicator = FindWindowW(L"Indicator", NULL);
    HMODULE Input = LoadLibraryW(L"input.dll");

    if (Input)
    {
        pInstallLayoutOrTip = (PFN_INSTALLLAYOUTORTIP)GetProcAddress(Input, "InstallLayoutOrTip");
        pEnumEnabledLayoutOrTip = (PFN_ENUMENABLEDLAYOUTORTIP)GetProcAddress(Input, "EnumEnabledLayoutOrTip");
    }
    if (Indicator && pInstallLayoutOrTip && pEnumEnabledLayoutOrTip)
        TestIndicator(Indicator);
    else
        skip("There is no input indicator\n");

    if (Input)
        FreeLibrary(Input);
}
