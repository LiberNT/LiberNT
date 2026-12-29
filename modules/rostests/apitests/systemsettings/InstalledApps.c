/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installed apps follows changes to uninstall registrations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include "resource.h"

#define STAGE_TIMEOUT 5000
#define UNINSTALL L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall"

static int
CountButtons(HWND Window, PCWSTR Caption)
{
    HWND Child = NULL;
    int Count = 0;

    while ((Child = FindWindowExW(Window, Child, L"Button", Caption)) != NULL)
        Count++;
    return Count;
}

static BOOL Tabbed;

static void CALLBACK
OnFocus(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Window && Object == OBJID_CLIENT)
        Tabbed = TRUE;
}

static DWORD
DispatchTab(HWND Window, const PROCESS_INFORMATION *Info)
{
    HWINEVENTHOOK Hook;
    MSG Message;
    DWORD Start, Elapsed, Result = WAIT_FAILED;

    Hook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, NULL, OnFocus,
                           Info->dwProcessId, Info->dwThreadId, WINEVENT_OUTOFCONTEXT);
    if (!Hook)
        return WAIT_FAILED;
    Tabbed = FALSE;
    Start = GetTickCount();
    if (PostMessageW(Window, WM_KEYDOWN, VK_TAB, 1))
    {
        while (!Tabbed)
        {
            Elapsed = GetTickCount() - Start;
            if (Elapsed >= STAGE_TIMEOUT)
            {
                Result = WAIT_TIMEOUT;
                break;
            }
            Result = MsgWaitForMultipleObjectsEx(1, &Info->hProcess, STAGE_TIMEOUT - Elapsed,
                                                 QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (Result != WAIT_OBJECT_0 + 1)
                break;
            if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
    }
    UnhookWinEvent(Hook);
    return Tabbed ? WAIT_OBJECT_0 + 1 : Result;
}

START_TEST(InstalledApps)
{
    static const WCHAR Name[] = L"LiberNT InstalledApps test";
    static const WCHAR Command[] = L"cmd.exe /c exit";
    WCHAR Path[MAX_PATH], Args[MAX_PATH * 2], Key[64], Caption[80];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    HKEY Parent, App;
    HWND Window = NULL;
    HMODULE Module;
    DWORD Disposition, ParentDisposition, Result, Pid = 0;
    HANDLE Change;
    LONG Error;
    int Before = 0;

    wsprintfW(Key, L"LiberNT_InstalledApps_%lu", GetCurrentProcessId());
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (Module && LoadStringW(Module, IDS_UNINSTALL, Caption, _countof(Caption)) &&
        !FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        wsprintfW(Args, L"\"%s\" ms-settings:appsfeatures", Path);
        ok(CreateProcessW(Path, Args, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info),
           "Cannot start Settings: %lu\n", GetLastError());
        if (Info.hProcess)
        {
            Result = WaitForInputIdle(Info.hProcess, STAGE_TIMEOUT);
            ok(!Result, "Settings input idle wait returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
            if (Result)
                goto cleanup;
            Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
            GetWindowThreadProcessId(Window, &Pid);
            ok(Pid == Info.dwProcessId, "No Settings window for %lu\n", Info.dwProcessId);
            if (Pid != Info.dwProcessId)
            {
                Window = NULL;
                goto cleanup;
            }
        }
    }
    else
        skip("Requires an available LiberNT Settings window\n");
    if (Window)
        Before = CountButtons(Window, Caption);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Parent, &ParentDisposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        goto cleanup;
    trace("Uninstall root after launch: %s\n", ParentDisposition == REG_CREATED_NEW_KEY ? "REG_CREATED_NEW_KEY" : "REG_OPENED_EXISTING_KEY");
    Error = RegCreateKeyExW(Parent, Key, 0, NULL, 0, KEY_WRITE, NULL, &App, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error || Disposition != REG_CREATED_NEW_KEY)
    {
        if (!Error)
        {
            RegCloseKey(App);
            skip("The private application key already exists\n");
        }
        goto close_parent;
    }
    ok_long(RegSetValueExW(App, L"DisplayName", 0, REG_SZ, (const BYTE *)Name, sizeof(Name)), ERROR_SUCCESS);
    ok_long(RegSetValueExW(App, L"UninstallString", 0, REG_SZ, (const BYTE *)Command, sizeof(Command)), ERROR_SUCCESS);
    RegCloseKey(App);
    if (Window)
    {
        Result = DispatchTab(Window, &Info);
        ok(Result == WAIT_OBJECT_0 + 1, "Focus wait after installation returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
        if (Result != WAIT_OBJECT_0 + 1)
        {
            RegDeleteKeyW(Parent, Key);
            goto close_parent;
        }
        ok_int(CountButtons(Window, Caption), Before + 1);
    }
    Change = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Change != NULL, "CreateEvent failed: %lu\n", GetLastError());
    ok_long(RegNotifyChangeKeyValue(Parent, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                                   Change, TRUE), ERROR_SUCCESS);
    ok_long(RegDeleteKeyW(Parent, Key), ERROR_SUCCESS);
    ok_long(WaitForSingleObject(Change, 0), WAIT_OBJECT_0);
    Error = RegOpenKeyExW(Parent, Key, 0, KEY_READ, &App);
    ok_long(Error, ERROR_FILE_NOT_FOUND);
    if (!Error)
        RegCloseKey(App);
    if (Window)
    {
        Result = DispatchTab(Window, &Info);
        ok(Result == WAIT_OBJECT_0 + 1, "Focus wait after removal returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
        ok_int(CountButtons(Window, Caption), Before);
    }
    if (Change)
        CloseHandle(Change);
close_parent:
    RegCloseKey(Parent);
    if (ParentDisposition == REG_CREATED_NEW_KEY)
        RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL);

cleanup:
    if (Module)
        FreeLibrary(Module);
    if (Info.hProcess)
    {
        if (Window)
            PostMessageW(Window, WM_CLOSE, 0, 0);
        Result = WaitForSingleObject(Info.hProcess, Window ? STAGE_TIMEOUT : 0);
        if (Window)
            ok(Result == WAIT_OBJECT_0, "Settings close wait returned %lu (timeout %u)\n", Result, WAIT_TIMEOUT);
        if (Result != WAIT_OBJECT_0)
            ok(TerminateProcess(Info.hProcess, 1), "TerminateProcess failed: %lu\n", GetLastError());
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
}

static BOOL
OpenPage(PCWSTR Program, PCWSTR Link, PROCESS_INFORMATION *Info, HWND *Window)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Args[MAX_PATH * 2];
    DWORD Pid = 0;

    wsprintfW(Args, L"\"%s\" %s", Program, Link);
    ok(CreateProcessW(Program, Args, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Info), "Cannot start Settings: %lu\n", GetLastError());
    if (!Info->hProcess)
        return FALSE;
    ok_long(WaitForInputIdle(Info->hProcess, STAGE_TIMEOUT), 0);
    *Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    GetWindowThreadProcessId(*Window, &Pid);
    ok(Pid == Info->dwProcessId, "No Settings window for %lu\n", Info->dwProcessId);
    return Pid == Info->dwProcessId;
}

static void
ClosePage(PROCESS_INFORMATION *Info, HWND Window)
{
    if (!Info->hProcess)
        return;
    PostMessageW(Window, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(Info->hProcess, STAGE_TIMEOUT) != WAIT_OBJECT_0)
    {
        ok(0, "Settings did not close\n");
        TerminateProcess(Info->hProcess, 1);
    }
    CloseHandle(Info->hThread);
    CloseHandle(Info->hProcess);
    ZeroMemory(Info, sizeof(*Info));
}

START_TEST(InstalledAppLink)
{
    static const PCWSTR Keys[] = { L"{LiberNT} app \x00E9 link", L"LiberNT other link" };
    static const PCWSTR Names[] = { L"Qzvpage", L"Qzvother" };
    static const WCHAR Command[] = L"cmd.exe /c exit";
    WCHAR Program[MAX_PATH], Path[MAX_PATH], Uninstall[80], Modify[80];
    PROCESS_INFORMATION Info = { 0 };
    HWND Window = NULL, Search;
    HMODULE Module;
    int i;

    GetWindowsDirectoryW(Program, _countof(Program));
    lstrcatW(Program, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    Module = LoadLibraryExW(Program, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!Module || FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        skip("Requires an available LiberNT Settings window\n");
        return;
    }
    ok(LoadStringW(Module, IDS_UNINSTALL, Uninstall, _countof(Uninstall)) && LoadStringW(Module, IDS_MODIFY, Modify, _countof(Modify)),
       "Cannot read the captions\n");
    for (i = 0; i < 2; i++)
    {
        wsprintfW(Path, L"%s\\%s", UNINSTALL, Keys[i]);
        ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, Path, L"DisplayName", REG_SZ, Names[i], (lstrlenW(Names[i]) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
        ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, Path, L"UninstallString", REG_SZ, Command, sizeof(Command)), ERROR_SUCCESS);
        if (i == 0)
            ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, Path, L"ModifyPath", REG_SZ, Command, sizeof(Command)), ERROR_SUCCESS);
    }

    if (OpenPage(Program, L"ms-settings:appsfeatures-app?%7BLiberNT%7D%20app%20%C3%A9%20link", &Info, &Window))
    {
        ok_int(CountButtons(Window, Uninstall), 1);
        ok_int(CountButtons(Window, Modify), 1);
        wsprintfW(Path, L"%s\\%s", UNINSTALL, Keys[0]);
        ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, Path), ERROR_SUCCESS);
        ok(DispatchTab(Window, &Info) == WAIT_OBJECT_0 + 1, "Settings did not take the key after the removal\n");
        ok(CountButtons(Window, Modify) == 0, "The removed app is still shown\n");
        ok(CountButtons(Window, Uninstall) >= 1, "Settings did not go back to the list\n");
    }
    ClosePage(&Info, Window);

    if (OpenPage(Program, L"ms-settings:appsfeatures-app?LiberNT%20other%20link", &Info, &Window))
    {
        ok_int(CountButtons(Window, Uninstall), 1);
        ok_int(CountButtons(Window, Modify), 0);
    }
    ClosePage(&Info, Window);

    if (OpenPage(Program, L"ms-settings:about", &Info, &Window))
    {
        Search = FindWindowExW(Window, NULL, L"Edit", NULL);
        ok(Search != NULL, "Settings has no search box\n");
        ok_int(CountButtons(Window, Uninstall), 0);
        SendMessageW(Search, WM_SETTEXT, 0, (LPARAM)Names[1]);
        SendMessageW(Search, WM_KEYDOWN, VK_RETURN, 1);
        ok_int(CountButtons(Window, Uninstall), 1);
    }
    ClosePage(&Info, Window);

    for (i = 0; i < 2; i++)
    {
        wsprintfW(Path, L"%s\\%s", UNINSTALL, Keys[i]);
        RegDeleteTreeW(HKEY_CURRENT_USER, Path);
    }
    FreeLibrary(Module);
}

#define GUID_LENGTH 39

static const PCWSTR PackageQueries[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'Qzvproduct')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('Main', '', '', '', 0, 1, 'TARGETDIR', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('Main', 'Main')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 800)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 1000)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 1400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 1500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 1600)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 1800)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 6100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 6300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 6400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 6600)"
};

static BOOL
NewCode(WCHAR Code[GUID_LENGTH])
{
    GUID Guid;

    return SUCCEEDED(CoCreateGuid(&Guid)) && StringFromGUID2(&Guid, Code, GUID_LENGTH);
}

static UINT
RunQuery(MSIHANDLE Database, PCWSTR Query)
{
    MSIHANDLE View;
    UINT Error = MsiDatabaseOpenViewW(Database, Query, &View);

    if (!Error)
    {
        Error = MsiViewExecute(View, 0);
        MsiCloseHandle(View);
    }
    return Error;
}

static BOOL
CreatePackage(PCWSTR Path, PCWSTR Product)
{
    WCHAR Component[GUID_LENGTH], Revision[GUID_LENGTH], Query[256];
    MSIHANDLE Database, Summary;
    UINT Error, i;

    if (!NewCode(Component) || !NewCode(Revision) || MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_CREATE, &Database) != ERROR_SUCCESS)
        return FALSE;
    for (i = 0, Error = ERROR_SUCCESS; i < _countof(PackageQueries) && !Error; i++)
        Error = RunQuery(Database, PackageQueries[i]);
    if (!Error)
    {
        wsprintfW(Query, L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '%s')", Product);
        Error = RunQuery(Database, Query);
    }
    if (!Error)
    {
        wsprintfW(Query, L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('Main', '%s', 'TARGETDIR', 0, '', '')", Component);
        Error = RunQuery(Database, Query);
    }
    if (!Error)
        Error = MsiGetSummaryInformationW(Database, NULL, 4, &Summary);
    if (!Error)
    {
        Error = MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, L"Intel;1033");
        if (!Error)
            Error = MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, Revision);
        if (!Error)
            Error = MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL);
        if (!Error)
            Error = MsiSummaryInfoSetPropertyW(Summary, PID_WORDCOUNT, VT_I4, 2, NULL, NULL);
        if (!Error)
            Error = MsiSummaryInfoPersist(Summary);
        MsiCloseHandle(Summary);
    }
    if (!Error)
        Error = MsiDatabaseCommit(Database);
    MsiCloseHandle(Database);
    return !Error;
}

static HWND Confirmation;

static void CALLBACK
OnConfirmation(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[16];

    if (Object == OBJID_WINDOW && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"#32770"))
        Confirmation = Window;
}

static BOOL
Confirm(HWND Window, PCWSTR Caption, const PROCESS_INFORMATION *Info)
{
    HWINEVENTHOOK Hook;
    MSG Message;
    DWORD Start = GetTickCount(), Elapsed;

    Confirmation = NULL;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, OnConfirmation, Info->dwProcessId, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed\n");
    PostMessageW(FindWindowExW(Window, NULL, L"Button", Caption), BM_CLICK, 0, 0);
    while (Hook && !Confirmation && (Elapsed = GetTickCount() - Start) < STAGE_TIMEOUT &&
           MsgWaitForMultipleObjectsEx(1, &Info->hProcess, STAGE_TIMEOUT - Elapsed, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 + 1)
    {
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    UnhookWinEvent(Hook);
    return Confirmation && PostMessageW(Confirmation, TDM_CLICK_BUTTON, IDOK, 0);
}

/* Returns after the command that Settings started has ended */
static void
PressUninstall(HWND Window, PCWSTR Caption, const PROCESS_INFORMATION *Info)
{
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT Association;
    LPOVERLAPPED Process;
    ULONG_PTR Key;
    DWORD Event, Started = 0;
    BOOL Ended = FALSE;
    HANDLE Job;

    ok_int(CountButtons(Window, Caption), 1);
    Job = CreateJobObjectW(NULL, NULL);
    Association.CompletionKey = NULL;
    Association.CompletionPort = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    ok(SetInformationJobObject(Job, JobObjectAssociateCompletionPortInformation, &Association, sizeof(Association)) &&
       AssignProcessToJobObject(Job, Info->hProcess), "Cannot follow the processes of Settings: %lu\n", GetLastError());
    if (Confirm(Window, Caption, Info))
    {
        while (!Ended && GetQueuedCompletionStatus(Association.CompletionPort, &Event, &Key, &Process, 3 * STAGE_TIMEOUT))
        {
            if (Event == JOB_OBJECT_MSG_NEW_PROCESS && !Started && PtrToUlong(Process) != Info->dwProcessId)
                Started = PtrToUlong(Process);
            else if ((Event == JOB_OBJECT_MSG_EXIT_PROCESS || Event == JOB_OBJECT_MSG_ABNORMAL_EXIT_PROCESS) && Started)
                Ended = PtrToUlong(Process) == Started;
        }
        ok(Ended, "The uninstall command %s\n", Started ? "did not end" : "did not start");
    }
    else
    {
        ok(0, "Settings did not ask for a confirmation\n");
    }
    CloseHandle(Association.CompletionPort);
    CloseHandle(Job);
}

static BOOL
CreateOwnDirectory(PWSTR Directory)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length = GetTempPathW(_countof(Temp), Temp);

    return Length && Length < _countof(Temp) && GetTempFileNameW(Temp, L"qzv", 0, Directory) &&
           DeleteFileW(Directory) && CreateDirectoryW(Directory, NULL);
}

static void
UninstallProduct(PCWSTR Program, PCWSTR Caption, PCWSTR Package, PCWSTR Product)
{
    PROCESS_INFORMATION Info = { 0 };
    WCHAR Link[80];
    HWND Window = NULL;
    UINT Error;

    Error = MsiInstallProductW(Package, L"");
    ok_int(Error, ERROR_SUCCESS);
    if (Error)
        return;
    wsprintfW(Link, L"ms-settings:appsfeatures-app?%%7B%.36s%%7D", Product + 1);
    if (OpenPage(Program, Link, &Info, &Window))
        PressUninstall(Window, Caption, &Info);
    ClosePage(&Info, Window);
    ok_int(MsiQueryProductStateW(Product), INSTALLSTATE_UNKNOWN);
    if (MsiQueryProductStateW(Product) != INSTALLSTATE_UNKNOWN)
        ok_int(MsiConfigureProductW(Product, 0, INSTALLSTATE_ABSENT), ERROR_SUCCESS);
}

static void
RunRegisteredCommand(PCWSTR Program, PCWSTR Caption, PCWSTR Mark, HKEY Parent, PCWSTR Name, PCWSTR Link, DWORD WindowsInstaller)
{
    static const WCHAR DisplayName[] = L"Qzvcommand";
    WCHAR Command[MAX_PATH + 32];
    PROCESS_INFORMATION Info = { 0 };
    HWND Window = NULL;
    DWORD Disposition;
    HKEY App;
    LONG Error;

    Error = RegCreateKeyExW(Parent, Name, 0, NULL, 0, KEY_WRITE, NULL, &App, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        return;
    ok_long(Disposition, REG_CREATED_NEW_KEY);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(App);
        return;
    }
    wsprintfW(Command, L"cmd.exe /c md \"%s\"", Mark);
    ok_long(RegSetValueExW(App, L"DisplayName", 0, REG_SZ, (const BYTE *)DisplayName, sizeof(DisplayName)), ERROR_SUCCESS);
    ok_long(RegSetValueExW(App, L"UninstallString", 0, REG_SZ, (const BYTE *)Command, (lstrlenW(Command) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
    ok_long(RegSetValueExW(App, L"WindowsInstaller", 0, REG_DWORD, (const BYTE *)&WindowsInstaller, sizeof(WindowsInstaller)), ERROR_SUCCESS);
    RegCloseKey(App);
    if (OpenPage(Program, Link, &Info, &Window))
        PressUninstall(Window, Caption, &Info);
    ClosePage(&Info, Window);
    ok(RemoveDirectoryW(Mark), "%ls: the registered command did not run\n", Name);
    ok_long(RegDeleteKeyW(Parent, Name), ERROR_SUCCESS);
}

START_TEST(InstalledAppUninstall)
{
    WCHAR Program[MAX_PATH], Directory[MAX_PATH], Path[MAX_PATH + 16], Caption[80];
    WCHAR Product[GUID_LENGTH], Code[GUID_LENGTH], Name[GUID_LENGTH + 8], Link[80];
    INSTALLUILEVEL Level;
    DWORD Disposition;
    HMODULE Module;
    BOOL Created;
    HKEY Parent;
    LONG Error;

    GetWindowsDirectoryW(Program, _countof(Program));
    lstrcatW(Program, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    Module = LoadLibraryExW(Program, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!Module || !LoadStringW(Module, IDS_UNINSTALL, Caption, _countof(Caption)) || FindWindowW(L"LiberNTSettingsWindow", NULL))
    {
        skip("Requires an available LiberNT Settings window\n");
        if (Module)
            FreeLibrary(Module);
        return;
    }
    FreeLibrary(Module);
    if (!NewCode(Product) || !NewCode(Code) || !CreateOwnDirectory(Directory))
    {
        ok(0, "Cannot create a private directory: %lu\n", GetLastError());
        return;
    }

    wsprintfW(Path, L"%s\\product.msi", Directory);
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    Created = CreatePackage(Path, Product);
    ok(Created, "Cannot create the package\n");
    if (Created)
        UninstallProduct(Program, Caption, Path, Product);
    MsiSetInternalUI(Level, NULL);
    DeleteFileW(Path);
    if (!Created)
        goto cleanup;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Parent, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        goto cleanup;
    wsprintfW(Path, L"%s\\flag", Directory);
    wsprintfW(Name, L"LiberNT%s", Code);
    wsprintfW(Link, L"ms-settings:appsfeatures-app?LiberNT%%7B%.36s%%7D", Code + 1);
    RunRegisteredCommand(Program, Caption, Path, Parent, Name, Link, 1);
    wsprintfW(Path, L"%s\\code", Directory);
    wsprintfW(Link, L"ms-settings:appsfeatures-app?%%7B%.36s%%7D", Code + 1);
    RunRegisteredCommand(Program, Caption, Path, Parent, Code, Link, 0);
    RegCloseKey(Parent);
    if (Disposition == REG_CREATED_NEW_KEY)
        RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL);

cleanup:
    ok(RemoveDirectoryW(Directory), "Cannot remove %ls: %lu\n", Directory, GetLastError());
}

static HKEY TestRoot;
static LSTATUS DeleteStatus, NotifyStatus;

static LSTATUS WINAPI
DeleteBeforeNotify(HKEY Key, BOOL Subtree, DWORD Filter, HANDLE Event, BOOL Async)
{
    if (!Subtree)
        return RegNotifyChangeKeyValue(Key, Subtree, Filter, Event, Async);

    DeleteStatus = RegDeleteKeyW(TestRoot, UNINSTALL);
    NotifyStatus = RegNotifyChangeKeyValue(Key, Subtree, Filter, Event, Async);
    return NotifyStatus;
}

#define RegNotifyChangeKeyValue DeleteBeforeNotify
#include "appwatch.h"
#undef RegNotifyChangeKeyValue

START_TEST(AppWatch)
{
    WCHAR Path[96];
    DWORD Disposition;
    HKEY Key, Watch;
    HANDLE Event;
    LSTATUS Status;

    wsprintfW(Path, L"Software\\LiberNTAppWatch%lu", GetCurrentProcessId());
    Status = RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &TestRoot, &Disposition);
    ok(Status == ERROR_SUCCESS, "Creating test root returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(Disposition == REG_CREATED_NEW_KEY, "Test root already exists\n");
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(TestRoot);
        return;
    }

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed, error %lu\n", GetLastError());
    if (!Event)
        goto Cleanup;
    Status = RegCreateKeyExW(TestRoot, UNINSTALL, 0, NULL, 0, KEY_READ, NULL, &Key, NULL);
    ok(Status == ERROR_SUCCESS, "Creating child returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        goto Cleanup;
    RegCloseKey(Key);

    Watch = WatchApps(TestRoot, 0, Event);
    ok(DeleteStatus == ERROR_SUCCESS, "Deleting child returned %ld\n", DeleteStatus);
    ok(NotifyStatus == ERROR_KEY_DELETED, "Notification on deleted key returned %ld\n", NotifyStatus);
    ok(Watch != NULL, "No watch left after deletion\n");
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "Event already signaled\n");
    Status = RegCreateKeyExW(TestRoot, UNINSTALL, 0, NULL, 0, KEY_READ, NULL, &Key, NULL);
    ok(Status == ERROR_SUCCESS, "Recreating child returned %ld\n", Status);
    if (Status == ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "Missed replacement key\n");
    }
    if (Watch)
        RegCloseKey(Watch);

Cleanup:
    if (Event)
        CloseHandle(Event);
    RegCloseKey(TestRoot);
    Status = RegDeleteTreeW(HKEY_CURRENT_USER, Path);
    ok(Status == ERROR_SUCCESS, "Removing test root returned %ld\n", Status);
}
