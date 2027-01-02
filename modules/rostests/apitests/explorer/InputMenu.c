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

/* EnumEnabledLayoutOrTip of LiberNT never returns more */
#define PROFILE_LIMIT 64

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

typedef UINT (WINAPI *PFN_GETKEYBOARDLAYOUTLIST)(int, HKL *);

static PFN_INSTALLLAYOUTORTIP pInstallLayoutOrTip;
static PFN_ENUMENABLEDLAYOUTORTIP pEnumEnabledLayoutOrTip;
static PFN_GETKEYBOARDLAYOUTLIST pGetKeyboardLayoutList = GetKeyboardLayoutList;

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
CountLoaded(LANGID Language, UINT *InLanguage)
{
    HKL Layouts[64];
    UINT i, Count = pGetKeyboardLayoutList(ARRAYSIZE(Layouts), Layouts);

    *InLanguage = 0;
    for (i = 0; i < Count; ++i)
        *InLanguage += LOWORD(Layouts[i]) == Language;
    return Count > 0 && Count < ARRAYSIZE(Layouts);
}

static BOOL
CountProfiles(LANGID Language, UINT *Profiles, UINT *InLanguage)
{
    static LAYOUTORTIPPROFILE Buffer[PROFILE_LIMIT + 1];
    UINT i;

    *Profiles = pEnumEnabledLayoutOrTip(NULL, NULL, NULL, Buffer, ARRAYSIZE(Buffer));
    *InLanguage = 0;
    for (i = 0; i < *Profiles; ++i)
        *InLanguage += Buffer[i].langid == Language;
    return *Profiles > 0 && *Profiles < PROFILE_LIMIT;
}

static PCSTR
CheckStart(UINT *Profiles)
{
    UINT Enabled, Loaded;

    if (!CountProfiles(TEST_LANGUAGE, Profiles, &Enabled))
        return "The enabled languages are not known";
    if (!CountLoaded(TEST_LANGUAGE, &Loaded))
        return "The loaded layouts are not known";
    return Enabled || Loaded ? "The language is enabled or loaded already" : NULL;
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
    UINT Loaded;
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
        ok(CountLoaded(TEST_LANGUAGE, &Loaded) && Loaded, "The layout is not loaded\n");
    }
    UnhookWinEvent(Hook);
}

static VOID
TestWithProfile(HWND Indicator, HWND Window, HKL Default, UINT Profiles)
{
    HKL Previous = GetKeyboardLayout(0), Current = NULL;
    BOOL Installed;
    UINT Enabled, Loaded, Now;

    Installed = pInstallLayoutOrTip(TEST_LAYOUT, ILOT_NOAPPLYTOCURRENTSESSION);
    ok(Installed, "InstallLayoutOrTip failed: %lu\n", GetLastError());
    if (!Installed)
        return;

    ok(CountLoaded(TEST_LANGUAGE, &Loaded) && !Loaded, "InstallLayoutOrTip loaded the layout\n");
    TestMenu(Indicator, Window);

    ActivateKeyboardLayout(Previous, 0);
    SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &Default, 0);
    ok(pInstallLayoutOrTip(TEST_LAYOUT, ILOT_UNINSTALL), "Removing the layout failed: %lu\n", GetLastError());

    ok(CountProfiles(TEST_LANGUAGE, &Now, &Enabled) && Now == Profiles && !Enabled, "The profiles are not the same\n");
    ok(CountLoaded(TEST_LANGUAGE, &Loaded) && !Loaded, "The layout is still loaded\n");
    ok(GetKeyboardLayout(0) == Previous, "The thread has %p, not %p\n", GetKeyboardLayout(0), Previous);
    SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &Current, 0);
    ok(Current == Default, "The default is %p, not %p\n", Current, Default);
}

static PCSTR
TestIndicator(HWND Indicator)
{
    HKL Default = NULL;
    HWND Window;
    WNDCLASSW Class = {0};
    UINT Profiles;
    PCSTR Reason = CheckStart(&Profiles);

    if (Reason)
        return Reason;
    if (!SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &Default, 0) || !Default)
        return "The default layout is not known";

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
    return NULL;
}

static UINT FakeProfiles, FakeLoaded, InstallCalls;

static BOOL WINAPI
FakeInstall(PCWSTR Profile, DWORD Flags)
{
    ++InstallCalls;
    return FALSE;
}

static UINT WINAPI
FakeEnum(PCWSTR User, PCWSTR System, PCWSTR Software, LAYOUTORTIPPROFILE *Buffer, UINT Size)
{
    UINT i, Count = min(FakeProfiles, Size);

    ZeroMemory(Buffer, Size * sizeof(*Buffer));
    for (i = 0; i < Count; ++i)
        Buffer[i].langid = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    return Count;
}

static UINT WINAPI
FakeLayoutList(int Size, HKL *Buffer)
{
    UINT i, Count = min(FakeLoaded, (UINT)Size);

    for (i = 0; i < Count; ++i)
        Buffer[i] = (HKL)0x04090409;
    return Count;
}

static VOID
TestUnknownStart(VOID)
{
    static const struct
    {
        UINT Profiles, Loaded;
        BOOL Known;
    } Cases[] =
    {
        { 1, 1, TRUE }, { PROFILE_LIMIT - 1, 1, TRUE }, { PROFILE_LIMIT, 1, FALSE }, { 0, 1, FALSE },
        { 1, 63, TRUE }, { 1, 64, FALSE }, { 1, 0, FALSE },
    };
    PFN_INSTALLLAYOUTORTIP Install = pInstallLayoutOrTip;
    PFN_ENUMENABLEDLAYOUTORTIP Enum = pEnumEnabledLayoutOrTip;
    UINT i, Profiles;

    pInstallLayoutOrTip = FakeInstall;
    pEnumEnabledLayoutOrTip = FakeEnum;
    pGetKeyboardLayoutList = FakeLayoutList;
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        FakeProfiles = Cases[i].Profiles;
        FakeLoaded = Cases[i].Loaded;
        InstallCalls = 0;
        ok((CheckStart(&Profiles) == NULL) == Cases[i].Known, "%u profiles, %u layouts: known %d\n", FakeProfiles, FakeLoaded,
           !Cases[i].Known);
        if (Cases[i].Known)
            continue;
        ok(TestIndicator(NULL) != NULL, "%u profiles, %u layouts: the test ran\n", FakeProfiles, FakeLoaded);
        ok(!InstallCalls, "%u profiles, %u layouts: %u installs\n", FakeProfiles, FakeLoaded, InstallCalls);
    }
    pInstallLayoutOrTip = Install;
    pEnumEnabledLayoutOrTip = Enum;
    pGetKeyboardLayoutList = GetKeyboardLayoutList;
}

START_TEST(InputMenu)
{
    HWND Indicator = FindWindowW(L"Indicator", NULL);
    HMODULE Input = LoadLibraryW(L"input.dll");
    PCSTR Reason = "There is no input indicator";

    if (Input)
    {
        pInstallLayoutOrTip = (PFN_INSTALLLAYOUTORTIP)GetProcAddress(Input, "InstallLayoutOrTip");
        pEnumEnabledLayoutOrTip = (PFN_ENUMENABLEDLAYOUTORTIP)GetProcAddress(Input, "EnumEnabledLayoutOrTip");
    }
    if (Indicator && pInstallLayoutOrTip && pEnumEnabledLayoutOrTip)
    {
        TestUnknownStart();
        Reason = TestIndicator(Indicator);
    }
    if (Reason)
        skip("%s\n", Reason);

    if (Input)
        FreeLibrary(Input);
}
