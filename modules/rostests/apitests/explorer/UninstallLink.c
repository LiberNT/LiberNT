/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Uninstall in the Start menus opens the page of the app in Settings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <libernt/lnttheme.h>
#include "../../../../base/shell/explorer/uninstlink.h"
#include "../../../../base/applications/systemsettings/resource.h"

#define STAGE_TIMEOUT 20000
#define TWM_OPENSTARTMENU (WM_USER + 260)
#define START_UNINSTALL 0x7005
#define KICKOFF_MANAGE 0x305

#define APP_KEY L"LiberNT Uninstall {link} test"
#define APP_NAME L"Qzvlink 4.2"
#define OTHER_KEY L"LiberNT Uninstall other test"
#define SHORTCUT L"Qzvlink"

static WCHAR AppFolder[MAX_PATH], AppProgram[MAX_PATH];

static void
SetText(PCWSTR Key, PCWSTR Value, PCWSTR Text)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, _countof(Path), L"%s\\%s", UNINSTALL_APPS, Key);
    if (Text)
        ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, Path, Value, REG_SZ, Text, (lstrlenW(Text) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
    else
        ok_long(RegDeleteKeyValueW(HKEY_CURRENT_USER, Path, Value), ERROR_SUCCESS);
}

static void
SetFlag(PCWSTR Key, PCWSTR Value, DWORD Data)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, _countof(Path), L"%s\\%s", UNINSTALL_APPS, Key);
    ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, Path, Value, REG_DWORD, &Data, sizeof(Data)), ERROR_SUCCESS);
}

static void
RemoveApp(PCWSTR Key)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, _countof(Path), L"%s\\%s", UNINSTALL_APPS, Key);
    RegDeleteTreeW(HKEY_CURRENT_USER, Path);
}

static void
AddApps(void)
{
    SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, AppFolder);
    PathAppendW(AppFolder, L"LiberNT Uninstall link test");
    StringCchPrintfW(AppProgram, _countof(AppProgram), L"%s\\program.exe", AppFolder);
    RemoveApp(APP_KEY);
    RemoveApp(OTHER_KEY);
    SetText(APP_KEY, L"DisplayName", APP_NAME);
    SetText(APP_KEY, L"UninstallString", L"cmd.exe /c exit");
    SetText(OTHER_KEY, L"DisplayName", L"Qzvother");
    SetText(OTHER_KEY, L"UninstallString", L"cmd.exe /c exit");
}

static BOOL
Finds(PCWSTR Target, PCWSTR Name, PCWSTR Product, PCWSTR Expected)
{
    WCHAR Key[256] = L"";
    BOOL Found = UninstallFindApp(Target, Name, Product, Key, _countof(Key));

    return Expected ? Found && !lstrcmpiW(Key, Expected) : !Found;
}

START_TEST(UninstallMatch)
{
    WCHAR Text[MAX_PATH * 2], Windows[MAX_PATH], Programs[MAX_PATH], Link[256], Small[40];

    AddApps();

    ok(Finds(AppProgram, SHORTCUT, NULL, NULL), "An app was found without anything that ties it to the program\n");
    ok(Finds(NULL, APP_NAME, NULL, APP_KEY), "The app was not found by its exact name\n");
    ok(Finds(NULL, L"Qzvlink 4", NULL, NULL), "Part of a name selected an app\n");
    ok(Finds(NULL, NULL, OTHER_KEY, OTHER_KEY), "The app was not found by its product code\n");

    StringCchPrintfW(Text, _countof(Text), L"\"%s\",0", AppProgram);
    SetText(APP_KEY, L"DisplayIcon", Text);
    ok(Finds(AppProgram, SHORTCUT, NULL, APP_KEY), "The app was not found by its icon\n");
    ok(Finds(AppProgram, L"Qzvother", NULL, APP_KEY), "The name won over the program\n");
    SetText(APP_KEY, L"DisplayIcon", NULL);

    SetText(APP_KEY, L"InstallLocation", AppFolder);
    ok(Finds(AppProgram, SHORTCUT, NULL, APP_KEY), "The app was not found by its folder\n");
    StringCchPrintfW(Text, _countof(Text), L"%s\\plugin", AppFolder);
    SetText(OTHER_KEY, L"InstallLocation", Text);
    ok(Finds(AppProgram, SHORTCUT, NULL, APP_KEY), "A folder below the program's was taken\n");
    StringCchCatW(Text, _countof(Text), L"\\tool.exe");
    ok(Finds(Text, SHORTCUT, NULL, OTHER_KEY), "The closest folder did not win\n");
    StringCchPrintfW(Text, _countof(Text), L"%s 2\\program.exe", AppFolder);
    ok(Finds(Text, SHORTCUT, NULL, NULL), "A folder whose name only starts the same matched\n");
    SetText(OTHER_KEY, L"InstallLocation", NULL);

    SetText(APP_KEY, L"InstallLocation", NULL);
    StringCchPrintfW(Text, _countof(Text), L"\"%s\\uninstall.exe\" /S", AppFolder);
    SetText(APP_KEY, L"UninstallString", Text);
    ok(Finds(AppProgram, SHORTCUT, NULL, APP_KEY), "The app was not found by its quoted uninstaller\n");
    StringCchPrintfW(Text, _countof(Text), L"%s\\uninstall.exe /S", AppFolder);
    SetText(APP_KEY, L"UninstallString", Text);
    ok(Finds(AppProgram, SHORTCUT, NULL, APP_KEY), "The app was not found by its unquoted uninstaller\n");

    SetFlag(APP_KEY, L"NoRemove", 1);
    ok(Finds(AppProgram, SHORTCUT, NULL, NULL), "An app that cannot be removed was offered\n");
    SetFlag(APP_KEY, L"NoRemove", 0);
    SetFlag(APP_KEY, L"SystemComponent", 1);
    ok(Finds(AppProgram, SHORTCUT, NULL, NULL), "A hidden component was offered\n");
    SetFlag(APP_KEY, L"SystemComponent", 0);
    SetText(APP_KEY, L"ParentKeyName", OTHER_KEY);
    ok(Finds(AppProgram, SHORTCUT, NULL, NULL), "A part of another app was offered\n");
    SetText(APP_KEY, L"ParentKeyName", NULL);
    SetText(APP_KEY, L"ReleaseType", L"Hotfix");
    ok(Finds(AppProgram, SHORTCUT, NULL, NULL), "An update was offered\n");
    SetText(APP_KEY, L"ReleaseType", NULL);
    ok(Finds(AppProgram, SHORTCUT, NULL, APP_KEY), "The app was not offered again\n");

    GetWindowsDirectoryW(Windows, _countof(Windows));
    SetText(OTHER_KEY, L"InstallLocation", Windows);
    StringCchPrintfW(Text, _countof(Text), L"%s\\system32\\notepad.exe", Windows);
    ok(Finds(Text, SHORTCUT, NULL, NULL), "An app claimed the programs of the system\n");
    SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, SHGFP_TYPE_CURRENT, Programs);
    SetText(OTHER_KEY, L"InstallLocation", Programs);
    StringCchPrintfW(Text, _countof(Text), L"%s\\Qzv\\program.exe", Programs);
    ok(Finds(Text, SHORTCUT, NULL, NULL), "An app claimed every program\n");
    Programs[3] = UNICODE_NULL;
    SetText(OTHER_KEY, L"InstallLocation", Programs);
    ok(Finds(Text, SHORTCUT, NULL, NULL), "An app claimed the whole drive\n");

    ok(UninstallPageLink(L"{A} b?\x00E9", Link, _countof(Link)), "No link was made\n");
    ok(!lstrcmpiW(Link, L"ms-settings:appsfeatures-app?%7BA%7D%20b%3F%C3%A9"), "The link is %ls\n", Link);
    ok(!UninstallPageLink(L"A key that does not fit", Small, _countof(Small)), "A link was cut short\n");

    RemoveApp(APP_KEY);
    RemoveApp(OTHER_KEY);
}

static HWND Popup, Settings;

static BOOL
HasClass(HWND Window, PCWSTR Class)
{
    WCHAR Name[64];

    return GetClassNameW(Window, Name, _countof(Name)) && !lstrcmpW(Name, Class);
}

static void CALLBACK
OnPopup(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Window && HasClass(Window, L"#32768"))
        Popup = Window;
}

static void CALLBACK
OnShow(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Window && Object == OBJID_WINDOW && HasClass(Window, L"LiberNTSettingsWindow"))
        Settings = Window;
}

static BOOL
WaitForWindow(HWND *Window)
{
    ULONGLONG End = GetTickCount64() + STAGE_TIMEOUT, Now;
    MSG Message;

    while (!*Window && (Now = GetTickCount64()) < End)
    {
        MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(End - Now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return *Window != NULL;
}

static int
CountButtons(HWND Window, HMODULE Module, UINT Id)
{
    WCHAR Caption[80];
    HWND Child = NULL;
    int Count = 0;

    ok(LoadStringW(Module, Id, Caption, _countof(Caption)) != 0, "Settings has no string %u\n", Id);
    while ((Child = FindWindowExW(Window, Child, L"Button", Caption)) != NULL)
        Count++;
    return Count;
}

static void
CheckSettings(HMODULE Module, PCWSTR Menu)
{
    HANDLE Process;
    DWORD ProcessId = 0;
    int Count;

    ok(WaitForWindow(&Settings), "%ls: Uninstall did not open Settings\n", Menu);
    if (!Settings)
        return;
    GetWindowThreadProcessId(Settings, &ProcessId);
    Process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION | PROCESS_TERMINATE, FALSE, ProcessId);
    ok(Process != NULL, "%ls: cannot open Settings, error %lu\n", Menu, GetLastError());
    if (!Process)
        return;
    ok_long(WaitForInputIdle(Process, STAGE_TIMEOUT), 0);
    Count = CountButtons(Settings, Module, IDS_UNINSTALL);
    ok(Count == 1, "%ls: Settings shows %d apps to uninstall instead of the one chosen\n", Menu, Count);
    Count = CountButtons(Settings, Module, IDS_MODIFY);
    ok(Count == 1, "%ls: Settings does not show the app that was chosen\n", Menu);
    PostMessageW(Settings, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(Process, STAGE_TIMEOUT) != WAIT_OBJECT_0)
    {
        ok(0, "%ls: Settings did not close\n", Menu);
        TerminateProcess(Process, 1);
    }
    CloseHandle(Process);
}

static void
TestMenu(HWND Tray, HMODULE Module, PCWSTR Class, UINT Command)
{
    HWINEVENTHOOK PopupHook, ShowHook;
    HWND Start, Edit;
    HMENU Menu;
    int Count;
    BOOL Offered;

    Popup = Settings = NULL;
    SendMessageW(Tray, TWM_OPENSTARTMENU, 0, 0);
    Start = FindWindowW(Class, NULL);
    ok(Start && IsWindowVisible(Start), "%ls did not open\n", Class);
    if (!Start || !IsWindowVisible(Start))
        return;
    Edit = FindWindowExW(Start, NULL, L"EDIT", NULL);
    ok(Edit != NULL, "%ls has no search box\n", Class);
    PopupHook = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART, NULL, OnPopup, 0, 0, WINEVENT_OUTOFCONTEXT);
    ShowHook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, OnShow, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(PopupHook && ShowHook, "Cannot follow the windows of the shell\n");

    SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)SHORTCUT);
    PostMessageW(Edit, WM_KEYDOWN, VK_APPS, 1);
    ok(WaitForWindow(&Popup), "%ls: the menu of the app did not open\n", Class);
    if (Popup)
    {
        Menu = (HMENU)SendMessageW(Popup, MN_GETHMENU, 0, 0);
        Count = GetMenuItemCount(Menu);
        Offered = Count > 0 && GetMenuItemID(Menu, Count - 1) == Command;
        ok(Offered, "%ls: the menu of the app does not end with Uninstall\n", Class);
        if (Offered)
        {
            PostMessageW(Popup, WM_KEYDOWN, VK_UP, 1);
            PostMessageW(Popup, WM_KEYDOWN, VK_RETURN, 1);
            CheckSettings(Module, Class);
        }
        else
            PostMessageW(Popup, WM_KEYDOWN, VK_ESCAPE, 1);
    }
    UnhookWinEvent(PopupHook);
    UnhookWinEvent(ShowHook);
    SendMessageW(Start, WM_NULL, 0, 0);
    if (IsWindowVisible(Start))
        SendMessageW(Tray, TWM_OPENSTARTMENU, 0, 0);
}

static BOOL
SaveShortcut(PCWSTR File)
{
    IShellLinkW *Link;
    IPersistFile *Persist;
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&Link);

    if (FAILED(hr))
        return FALSE;
    hr = IShellLinkW_SetPath(Link, AppProgram);
    if (SUCCEEDED(hr))
        hr = IShellLinkW_QueryInterface(Link, &IID_IPersistFile, (void **)&Persist);
    if (SUCCEEDED(hr))
    {
        hr = IPersistFile_Save(Persist, File, TRUE);
        IPersistFile_Release(Persist);
    }
    IShellLinkW_Release(Link);
    return SUCCEEDED(hr);
}

START_TEST(StartUninstall)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll"), Module;
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    WCHAR Path[MAX_PATH], File[MAX_PATH], Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);

    GetWindowsDirectoryW(Path, _countof(Path));
    PathAppendW(Path, L"ImmersiveControlPanel\\SystemSettings.exe");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!Tray || !FindWindowW(L"StartMenu2", NULL) || !Module || !pApply || !pClear || FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        skip("Requires the LiberNT Start menu, theme engine and a closed Settings\n");
        return;
    }
    CoInitialize(NULL);
    AddApps();
    SetText(APP_KEY, L"InstallLocation", AppFolder);
    SetText(APP_KEY, L"ModifyPath", L"cmd.exe /c exit");
    GetSystemDirectoryW(Path, _countof(Path));
    PathAppendW(Path, L"winver.exe");
    CreateDirectoryW(AppFolder, NULL);
    ok(CopyFileW(Path, AppProgram, FALSE), "Cannot copy a program, error %lu\n", GetLastError());
    SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, SHGFP_TYPE_CURRENT, File);
    PathAppendW(File, SHORTCUT L".lnk");
    ok(SaveShortcut(File), "Cannot save the shortcut\n");

    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) != ERROR_SUCCESS)
        Previous[0] = UNICODE_NULL;
    ok(pClear() == S_OK, "The default theme could not be applied\n");
    TestMenu(Tray, Module, L"StartMenu2", START_UNINSTALL);
    ok(pApply(L"org.kde.breeze.desktop") == S_OK, "The Breeze global theme could not be applied\n");
    TestMenu(Tray, Module, L"PlasmaKickoff", KICKOFF_MANAGE);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();

    ok(DeleteFileW(File), "Cannot remove the shortcut, error %lu\n", GetLastError());
    ok(DeleteFileW(AppProgram), "Cannot remove the program, error %lu\n", GetLastError());
    ok(RemoveDirectoryW(AppFolder), "Cannot remove the folder, error %lu\n", GetLastError());
    RemoveApp(APP_KEY);
    RemoveApp(OTHER_KEY);
    FreeLibrary(Module);
    CoUninitialize();
}
