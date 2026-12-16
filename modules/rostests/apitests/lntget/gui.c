/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests installing and uninstalling a package through the lntget catalog window
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>
#include <strsafe.h>
#include <string.h>

#define GUI_TIMEOUT (5 * 60 * 1000)
#define ID_INSTALL 1006
#define ID_LIST 1002
#define ID_CATEGORIES 1003
#define ID_OPERATION_TITLE 1011
#define ID_INSTALLED 1015
#define ID_INSTALLED_LIST 2001
#define ID_INSTALLED_STATUS 2002
#define ID_UNINSTALL 2003

typedef struct _FIND_WINDOW
{
    DWORD ProcessId;
    PCWSTR ClassName;
    HWND Owner;
    HWND Found;
} FIND_WINDOW;

static PCWSTR
GetTool(void)
{
    static WCHAR Tool[MAX_PATH];

    if (!Tool[0] && !GetEnvironmentVariableW(L"LNTGET_TOOL", Tool, _countof(Tool)))
        wcscpy(Tool, L"lntget.exe");
    return Tool;
}

static BOOL
RunTool(PCWSTR Arguments, DWORD *ExitCode)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR CommandLine[1024];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    BOOL Started;

    *ExitCode = 0xFFFFFFFF;
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" %s", GetTool(), Arguments);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = Startup.hStdOutput = Startup.hStdError =
        CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, OPEN_EXISTING, 0, NULL);
    Started = CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    if (Startup.hStdOutput != INVALID_HANDLE_VALUE)
        CloseHandle(Startup.hStdOutput);
    if (!Started)
        return FALSE;
    if (WaitForSingleObject(Process.hProcess, GUI_TIMEOUT) != WAIT_OBJECT_0)
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return TRUE;
}

static BOOL
JqInstalled(void)
{
    WCHAR Path[MAX_PATH], SubKey[256], Name[256];
    DWORD Index, Length, Size;
    HKEY Uninstall;
    BOOL Found = FALSE;

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Links\\jq.exe", Path, _countof(Path));
    if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
        return TRUE;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ, &Uninstall) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        Length = _countof(SubKey);
        if (RegEnumKeyExW(Uninstall, Index, SubKey, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Size = sizeof(Name);
        Found = RegGetValueW(Uninstall, SubKey, L"DisplayName", RRF_RT_REG_SZ, NULL, Name, &Size) == ERROR_SUCCESS &&
                !wcscmp(Name, L"jq");
    }
    RegCloseKey(Uninstall);
    return Found;
}

static BOOL
GetJqVersion(PWSTR Version, DWORD VersionLength)
{
    WCHAR SubKey[256], Name[256];
    DWORD Index, Length, Size;
    HKEY Uninstall;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ, &Uninstall) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        Length = _countof(SubKey);
        if (RegEnumKeyExW(Uninstall, Index, SubKey, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Size = sizeof(Name);
        if (RegGetValueW(Uninstall, SubKey, L"DisplayName", RRF_RT_REG_SZ, NULL, Name, &Size) != ERROR_SUCCESS || wcscmp(Name, L"jq"))
            continue;
        Size = VersionLength * sizeof(WCHAR);
        Found = RegGetValueW(Uninstall, SubKey, L"DisplayVersion", RRF_RT_REG_SZ, NULL, Version, &Size) == ERROR_SUCCESS;
    }
    RegCloseKey(Uninstall);
    return Found;
}

static BOOL
ArpViewHasPrefix(HKEY Root, REGSAM View, PCWSTR Prefix)
{
    WCHAR SubKey[256], Name[512];
    DWORD Index, Length, Size;
    HKEY Uninstall;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(Root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ | View, &Uninstall) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        Length = _countof(SubKey);
        if (RegEnumKeyExW(Uninstall, Index, SubKey, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Size = sizeof(Name);
        Found = RegGetValueW(Uninstall, SubKey, L"DisplayName", RRF_RT_REG_SZ, NULL, Name, &Size) == ERROR_SUCCESS &&
                !wcsncmp(Name, Prefix, wcslen(Prefix));
    }
    RegCloseKey(Uninstall);
    return Found;
}

static BOOL
SevenZipInstalled(void)
{
    return ArpViewHasPrefix(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"7-Zip") ||
           ArpViewHasPrefix(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, L"7-Zip") ||
           ArpViewHasPrefix(HKEY_CURRENT_USER, 0, L"7-Zip");
}

static DWORD
WaitForChild(DWORD ParentId, PCWSTR Name, DWORD Timeout)
{
    PROCESSENTRY32W Entry;
    DWORD Start = GetTickCount(), Found = 0;
    HANDLE Snapshot;
    BOOL More;

    while (!Found && GetTickCount() - Start <= Timeout)
    {
        Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (Snapshot == INVALID_HANDLE_VALUE)
            return 0;
        Entry.dwSize = sizeof(Entry);
        for (More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
        {
            if (Entry.th32ParentProcessID == ParentId && !_wcsicmp(Entry.szExeFile, Name))
                Found = Entry.th32ProcessID;
        }
        CloseHandle(Snapshot);
        if (!Found)
            Sleep(5);
    }
    return Found;
}

static ULONG
SuspendProcessThreads(DWORD ProcessId, BOOL Suspend)
{
    THREADENTRY32 Entry;
    HANDLE Snapshot, Thread;
    ULONG Count = 0;
    BOOL More;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    Entry.dwSize = sizeof(Entry);
    for (More = Thread32First(Snapshot, &Entry); More; More = Thread32Next(Snapshot, &Entry))
    {
        if (Entry.th32OwnerProcessID != ProcessId)
            continue;
        Thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, Entry.th32ThreadID);
        if (!Thread)
            continue;
        if ((Suspend ? SuspendThread(Thread) : ResumeThread(Thread)) != (DWORD)-1)
            Count++;
        CloseHandle(Thread);
    }
    CloseHandle(Snapshot);
    return Count;
}

static BOOL CALLBACK
FindWindowProc(HWND Window, LPARAM Parameter)
{
    FIND_WINDOW *Find = (FIND_WINDOW *)Parameter;
    WCHAR ClassName[64];
    DWORD ProcessId = 0;

    GetWindowThreadProcessId(Window, &ProcessId);
    if (ProcessId != Find->ProcessId || !IsWindowVisible(Window) ||
        !GetClassNameW(Window, ClassName, _countof(ClassName)) || wcscmp(ClassName, Find->ClassName) ||
        (Find->Owner && GetWindow(Window, GW_OWNER) != Find->Owner))
        return TRUE;
    Find->Found = Window;
    return FALSE;
}

static HWND
WaitForWindow(HANDLE Process, PCWSTR ClassName, HWND Owner, DWORD Timeout)
{
    FIND_WINDOW Find = { GetProcessId(Process), ClassName, Owner, NULL };
    DWORD Start = GetTickCount();

    for (;;)
    {
        EnumWindows(FindWindowProc, (LPARAM)&Find);
        if (Find.Found || GetTickCount() - Start > Timeout || WaitForSingleObject(Process, 0) == WAIT_OBJECT_0)
            return Find.Found;
        Sleep(200);
    }
}

static BOOL
WaitForText(HWND Window, PCWSTR Text, PWSTR Buffer, int BufferLength, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        Buffer[0] = L'\0';
        GetWindowTextW(Window, Buffer, BufferLength);
        if (wcsstr(Buffer, Text))
            return TRUE;
        if (GetTickCount() - Start > Timeout || !IsWindow(Window))
            return FALSE;
        Sleep(200);
    }
}

static BOOL
WaitForExactText(HWND Window, PCWSTR Text, PWSTR Buffer, int BufferLength, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        Buffer[0] = L'\0';
        GetWindowTextW(Window, Buffer, BufferLength);
        if (!wcscmp(Buffer, Text))
            return TRUE;
        if (GetTickCount() - Start > Timeout || !IsWindow(Window))
            return FALSE;
        Sleep(200);
    }
}

static BOOL
WaitForEnabled(HWND Window, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    while (!IsWindowEnabled(Window))
    {
        if (GetTickCount() - Start > Timeout)
            return FALSE;
        Sleep(200);
    }
    return TRUE;
}

static BOOL
WaitForInstalledState(BOOL Installed, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    while (JqInstalled() != Installed)
    {
        if (GetTickCount() - Start > Timeout)
            return FALSE;
        Sleep(500);
    }
    return TRUE;
}

static BOOL
ConfirmMessageBox(HANDLE Process, HWND Owner)
{
    HWND Box = WaitForWindow(Process, L"#32770", Owner, 30000);

    ok(Box != NULL, "no message box owned by %p\n", Owner);
    if (!Box)
        return FALSE;
    PostMessageW(Box, WM_COMMAND, IDOK, 0);
    return TRUE;
}

static int
SelectInstalledRow(HANDLE Process, HWND List, PCWSTR Name, BOOL Prefix)
{
    struct
    {
        LVFINDINFOW Find;
        LVITEMW Item;
        WCHAR Text[64];
    } Local, *Remote;
    int Row = -1;

    ZeroMemory(&Local, sizeof(Local));
    Remote = VirtualAllocEx(Process, NULL, sizeof(Local), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Remote != NULL, "VirtualAllocEx failed with %lu\n", GetLastError());
    if (!Remote)
        return -1;
    StringCchCopyW(Local.Text, _countof(Local.Text), Name);
    Local.Find.flags = Prefix ? LVFI_PARTIAL | LVFI_STRING : LVFI_STRING;
    Local.Find.psz = Remote->Text;
    Local.Item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    Local.Item.state = LVIS_SELECTED | LVIS_FOCUSED;
    if (WriteProcessMemory(Process, Remote, &Local, sizeof(Local), NULL))
    {
        Row = (int)SendMessageW(List, LVM_FINDITEMW, (WPARAM)-1, (LPARAM)&Remote->Find);
        if (Row >= 0)
            SendMessageW(List, LVM_SETITEMSTATE, Row, (LPARAM)&Remote->Item);
    }
    VirtualFreeEx(Process, Remote, 0, MEM_RELEASE);
    return Row;
}

static void
UninstallFromInstalledApps(HANDLE Process, HWND Catalog, HANDLE Lock)
{
    HWND Installed, List, Uninstall, Status;
    WCHAR Text[256];
    int Row;

    PostMessageW(Catalog, WM_COMMAND, ID_INSTALLED, 0);
    Installed = WaitForWindow(Process, L"LntGetInstalledApps", Catalog, 30000);
    ok(Installed != NULL, "the installed apps window did not open\n");
    if (!Installed)
        return;
    ok(!IsWindowEnabled(Catalog), "the catalog window stays enabled under the installed apps window\n");
    List = GetDlgItem(Installed, ID_INSTALLED_LIST);
    Uninstall = GetDlgItem(Installed, ID_UNINSTALL);
    Status = GetDlgItem(Installed, ID_INSTALLED_STATUS);
    ok(!IsWindowEnabled(Uninstall), "Uninstall is enabled with nothing selected\n");

    Row = SelectInstalledRow(Process, List, L"jq", FALSE);
    ok(Row >= 0, "jq is not in the installed apps list\n");
    if (Row < 0)
        goto Close;
    ok(SendMessageW(List, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED) == Row, "jq is not selected\n");
    ok(WaitForEnabled(Uninstall, 5000), "Uninstall stays disabled with jq selected\n");

    if (Lock)
        ok(WaitForSingleObject(Lock, 0) == WAIT_OBJECT_0, "cannot take the install lock\n");
    PostMessageW(Uninstall, BM_CLICK, 0, 0);
    if (!ConfirmMessageBox(Process, Installed))
    {
        if (Lock)
            ReleaseMutex(Lock);
        goto Close;
    }
    if (Lock)
    {
        ok(WaitForText(Status, L"Waiting for another install/uninstall to complete", Text, _countof(Text), GUI_TIMEOUT),
           "status is '%ls' while the install lock is held\n", Text);
        Sleep(3000);
        ok(JqInstalled(), "jq was uninstalled while the install lock was held\n");
        ok(ReleaseMutex(Lock), "cannot release the install lock: %lu\n", GetLastError());
    }
    ok(WaitForText(Status, L"jq was uninstalled.", Text, _countof(Text), GUI_TIMEOUT), "status is '%ls'\n", Text);
    ok(WaitForInstalledState(FALSE, 20000), "jq is still installed after the window uninstalled it\n");
    ok(SelectInstalledRow(Process, List, L"jq", FALSE) < 0, "jq is still listed after the uninstall\n");

Close:
    PostMessageW(Installed, WM_CLOSE, 0, 0);
    ok(WaitForSingleObject(Process, 0) == WAIT_TIMEOUT, "lntget exited when the installed apps window closed\n");
    ok(WaitForExactText(GetDlgItem(Catalog, ID_INSTALL), L"Install", Text, _countof(Text), 60000),
       "the action is '%ls' after the uninstall\n", Text);
}

START_TEST(gui)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR CommandLine[1024], OutputPath[MAX_PATH], Directory[MAX_PATH], Text[256];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, List, Install, Title;
    HANDLE File;
    DWORD ExitCode, Read = 0;
    char Output[4096];

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (JqInstalled())
    {
        skip("jq is already installed\n");
        return;
    }
    if (!RunTool(L"search --id jqlang.jq -e --source winget", &ExitCode) || ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n", ExitCode);
        return;
    }

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"lng", 0, OutputPath);
    File = CreateFileW(OutputPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls: %lu\n", OutputPath, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui jqlang.jq", GetTool());
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        CloseHandle(File);
        return;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);

    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);
    List = GetDlgItem(Catalog, ID_LIST);
    ok(SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) >= 1, "the search for jqlang.jq lists nothing\n");
    ok(SendMessageW(List, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED) == 0, "the first match is not selected\n");

    Install = GetDlgItem(Catalog, ID_INSTALL);
    ok(WaitForEnabled(Install, 30000), "Install stays disabled\n");
    GetWindowTextW(Install, Text, _countof(Text));
    ok(!wcscmp(Text, L"Install"), "the action is '%ls' before the installation\n", Text);
    PostMessageW(Install, BM_CLICK, 0, 0);
    Title = GetDlgItem(Catalog, ID_OPERATION_TITLE);
    ok(WaitForText(Title, L"Installation complete", Text, _countof(Text), GUI_TIMEOUT), "operation title is '%ls'\n", Text);
    ok(WaitForInstalledState(TRUE, 5000), "jq is not installed after the window installed it\n");
    ok(IsWindowEnabled(Install), "Install stays disabled after the installation\n");
    GetWindowTextW(Install, Text, _countof(Text));
    ok(!wcscmp(Text, L"Reinstall"), "the action is '%ls' after the installation\n", Text);

    if (JqInstalled())
        UninstallFromInstalledApps(Process.hProcess, Catalog, NULL);

    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "lntget gui returned 0x%08lx\n", ExitCode);
    CloseHandle(Process.hProcess);

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ReadFile(File, Output, sizeof(Output) - 1, &Read, NULL);
    Output[Read] = '\0';
    CloseHandle(File);
    ok(strstr(Output, "LNTGET_GUI_INSTALL_DONE id=jqlang.jq") != NULL, "output:\n%s\n", Output);
    ok(strstr(Output, "LNTGET_GUI_UNINSTALL_DONE id=") != NULL, "output:\n%s\n", Output);

    if (JqInstalled() && RunTool(L"uninstall --id jqlang.jq -e --source winget --silent --disable-interactivity", &ExitCode))
        trace("cleanup uninstall returned 0x%08lx\n", ExitCode);
}

START_TEST(guiuninstall)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR CommandLine[1024], OutputPath[MAX_PATH], Directory[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, Installed = NULL, List, Uninstall, Box;
    HANDLE File;
    DWORD ExitCode, Read = 0, Uninstaller = 0;
    char Output[4096];
    int Row;

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (SevenZipInstalled())
    {
        skip("7-Zip is already installed\n");
        return;
    }
    if (!RunTool(L"install --id 7zip.7zip -e --source winget --installer-type wix --silent --disable-interactivity", &ExitCode) ||
        ExitCode != 0 || !SevenZipInstalled())
    {
        skip("cannot install 7-Zip: 0x%08lx\n", ExitCode);
        return;
    }

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"lng", 0, OutputPath);
    File = CreateFileW(OutputPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls: %lu\n", OutputPath, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui", GetTool());
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        CloseHandle(File);
        goto Cleanup;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);

    PostMessageW(Catalog, WM_COMMAND, ID_INSTALLED, 0);
    Installed = WaitForWindow(Process.hProcess, L"LntGetInstalledApps", Catalog, 30000);
    ok(Installed != NULL, "the installed apps window did not open\n");
    if (!Installed)
        goto Close;
    List = GetDlgItem(Installed, ID_INSTALLED_LIST);
    Uninstall = GetDlgItem(Installed, ID_UNINSTALL);
    Row = SelectInstalledRow(Process.hProcess, List, L"7-Zip", TRUE);
    ok(Row >= 0, "7-Zip is not in the installed apps list\n");
    if (Row < 0 || !WaitForEnabled(Uninstall, 5000))
        goto Close;
    PostMessageW(Uninstall, BM_CLICK, 0, 0);
    Box = WaitForWindow(Process.hProcess, L"#32770", Installed, 30000);
    ok(Box != NULL, "no confirmation owned by the installed apps window\n");
    if (!Box)
        goto Close;
    PostMessageW(Box, WM_COMMAND, IDOK, 0);
    Uninstaller = WaitForChild(GetProcessId(Process.hProcess), L"msiexec.exe", 30000);
    ok(Uninstaller != 0, "the window started no uninstaller\n");
    if (!Uninstaller || !SuspendProcessThreads(Uninstaller, TRUE))
    {
        skip("cannot hold the uninstaller\n");
        Uninstaller = 0;
        goto Close;
    }
    PostMessageW(Installed, WM_CLOSE, 0, 0);
    Sleep(1000);
    ok(IsWindow(Installed), "the installed apps window closed while 7-Zip was uninstalling\n");
    PostMessageW(Catalog, WM_CLOSE, 0, 0);
    ok(WaitForSingleObject(Process.hProcess, 3000) == WAIT_TIMEOUT, "lntget exited while its uninstall was running\n");
    SuspendProcessThreads(Uninstaller, FALSE);
    goto Exit;

Close:
    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, GUI_TIMEOUT) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "lntget gui returned 0x%08lx\n", ExitCode);
    CloseHandle(Process.hProcess);

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ReadFile(File, Output, sizeof(Output) - 1, &Read, NULL);
    Output[Read] = '\0';
    CloseHandle(File);
    if (Installed)
    {
        ok(strstr(Output, "LNTGET_GUI_UNINSTALL_DONE id=") != NULL, "lntget exited before the uninstall finished:\n%s\n", Output);
        ok(!SevenZipInstalled(), "7-Zip is still installed after the window uninstalled it\n");
    }

Cleanup:
    if (SevenZipInstalled() && RunTool(L"uninstall --id 7zip.7zip -e --source winget --silent --disable-interactivity", &ExitCode))
        trace("cleanup uninstall returned 0x%08lx\n", ExitCode);
}

static BOOL
PingtInstalled(void)
{
    WCHAR Path[MAX_PATH];

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Links\\pingt.exe", Path, _countof(Path));
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL CALLBACK
AppendStaticTextProc(HWND Window, LPARAM Parameter)
{
    PWSTR Text = (PWSTR)Parameter;
    WCHAR ClassName[16], Part[1024];

    if (GetClassNameW(Window, ClassName, _countof(ClassName)) && !_wcsicmp(ClassName, L"Static") &&
        GetWindowTextW(Window, Part, _countof(Part)))
        StringCchCatW(Text, 4096, Part);
    return TRUE;
}

static HWND
WaitForAgreementPrompt(HANDLE Process, HWND Catalog, PWSTR Text)
{
    HWND Prompt = WaitForWindow(Process, L"#32770", Catalog, 60000);

    Text[0] = L'\0';
    if (Prompt)
        EnumChildWindows(Prompt, AppendStaticTextProc, (LPARAM)Text);
    return Prompt;
}

START_TEST(guiagreements)
{
    static WCHAR PromptText[4096];
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR CommandLine[1024], OutputPath[MAX_PATH], Directory[MAX_PATH], Text[256];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, Install, Title, Prompt;
    HANDLE File;
    DWORD ExitCode, Read = 0;
    char Output[4096];

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (PingtInstalled())
    {
        skip("Pingt is already installed\n");
        return;
    }
    if (!RunTool(L"search --id Speed-Soft.Pingt -e --source winget", &ExitCode) || ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n", ExitCode);
        return;
    }

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"lng", 0, OutputPath);
    File = CreateFileW(OutputPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls: %lu\n", OutputPath, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui Speed-Soft.Pingt", GetTool());
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        CloseHandle(File);
        return;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);
    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);

    Install = GetDlgItem(Catalog, ID_INSTALL);
    Title = GetDlgItem(Catalog, ID_OPERATION_TITLE);
    ok(WaitForEnabled(Install, 30000), "Install stays disabled\n");
    PostMessageW(Install, BM_CLICK, 0, 0);
    Prompt = WaitForAgreementPrompt(Process.hProcess, Catalog, PromptText);
    GetWindowTextW(Title, Text, _countof(Text));
    ok(Prompt != NULL, "no agreement prompt opened; operation title is '%ls'\n", Text);
    if (!Prompt)
        goto Close;
    ok(wcsstr(PromptText, L"https://www.speed-soft.de/go/pingt-license") != NULL, "the prompt does not show the agreement: '%ls'\n", PromptText);
    PostMessageW(Prompt, WM_COMMAND, IDNO, 0);
    ok(WaitForText(Title, L"Installation cancelled", Text, _countof(Text), 30000), "operation title is '%ls'\n", Text);
    ok(!PingtInstalled(), "Pingt was installed with its agreements declined\n");

    ok(WaitForEnabled(Install, 30000), "Install stays disabled after the agreements were declined\n");
    PostMessageW(Install, BM_CLICK, 0, 0);
    Prompt = WaitForAgreementPrompt(Process.hProcess, Catalog, PromptText);
    ok(Prompt != NULL, "no agreement prompt opened the second time\n");
    if (!Prompt)
        goto Close;
    PostMessageW(Prompt, WM_COMMAND, IDYES, 0);
    ok(WaitForText(Title, L"Installation complete", Text, _countof(Text), GUI_TIMEOUT), "operation title is '%ls'\n", Text);
    ok(PingtInstalled(), "Pingt is not installed after its agreements were accepted\n");

Close:
    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "lntget gui returned 0x%08lx\n", ExitCode);
    CloseHandle(Process.hProcess);

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ReadFile(File, Output, sizeof(Output) - 1, &Read, NULL);
    Output[Read] = '\0';
    CloseHandle(File);
    ok(strstr(Output, "LNTGET_GUI_INSTALL_DONE id=Speed-Soft.Pingt") != NULL, "output:\n%s\n", Output);

    if (PingtInstalled() && RunTool(L"uninstall --id Speed-Soft.Pingt -e --source winget", &ExitCode))
        ok(ExitCode == 0, "uninstall returned 0x%08lx\n", ExitCode);
}

static BOOL
ServiceFabricInstalled(void)
{
    return ArpViewHasPrefix(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"Microsoft Azure Service Fabric") ||
           ArpViewHasPrefix(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, L"Microsoft Azure Service Fabric");
}

START_TEST(dependencyagreements)
{
    static WCHAR PromptText[4096];
    WCHAR CommandLine[1024], Text[256];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, Install, Title, Prompt;
    SYSTEM_INFO System;
    DWORD ExitCode;

    GetNativeSystemInfo(&System);
    if (System.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_AMD64 &&
        System.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_ARM64)
    {
        skip("Microsoft.ServiceFabricSDK has only an x64 installer\n");
        return;
    }
    if (ServiceFabricInstalled())
    {
        skip("Service Fabric is already installed\n");
        return;
    }
    if (!RunTool(L"search --id Microsoft.ServiceFabricSDK -e --source winget", &ExitCode) || ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n", ExitCode);
        return;
    }

    ok(RunTool(L"install --id Microsoft.ServiceFabricSDK -e --source winget --silent --disable-interactivity", &ExitCode),
       "cannot start the install\n");
    ok(ExitCode != 0, "install without accepting the dependency agreements returned 0\n");
    ok(!ServiceFabricInstalled(), "Service Fabric was installed without accepting its agreements\n");

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }

    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui Microsoft.ServiceFabricSDK", GetTool());
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        return;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);
    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);

    Install = GetDlgItem(Catalog, ID_INSTALL);
    Title = GetDlgItem(Catalog, ID_OPERATION_TITLE);
    ok(WaitForEnabled(Install, 30000), "Install stays disabled\n");
    PostMessageW(Install, BM_CLICK, 0, 0);
    Prompt = WaitForAgreementPrompt(Process.hProcess, Catalog, PromptText);
    GetWindowTextW(Title, Text, _countof(Text));
    ok(Prompt != NULL, "no agreement prompt opened; operation title is '%ls'\n", Text);
    if (!Prompt)
        goto Close;
    ok(wcsstr(PromptText, L"(dependency)") != NULL, "the prompt does not name the dependency: '%ls'\n", PromptText);
    ok(wcsstr(PromptText, L"https://dotnet.microsoft.com/en-us/dotnet_library_license.htm") != NULL,
       "the prompt does not show the dependency agreement: '%ls'\n", PromptText);
    PostMessageW(Prompt, WM_COMMAND, IDNO, 0);
    ok(WaitForText(Title, L"Installation cancelled", Text, _countof(Text), 30000), "operation title is '%ls'\n", Text);
    ok(!ServiceFabricInstalled(), "Service Fabric was installed with its agreements declined\n");
    ok(WaitForEnabled(Install, 30000), "Install stays disabled after the agreements were declined\n");

Close:
    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "lntget gui returned 0x%08lx\n", ExitCode);
    CloseHandle(Process.hProcess);
}

START_TEST(guiupdate)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR CommandLine[1024], OutputPath[MAX_PATH], Directory[MAX_PATH], Text[256], Version[64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, Install, Title;
    HANDLE File;
    DWORD ExitCode, Read = 0;
    char Output[4096];

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (JqInstalled())
    {
        skip("jq is already installed\n");
        return;
    }
    if (!RunTool(L"install --id jqlang.jq -e --version 1.8.1 --source winget --silent --disable-interactivity", &ExitCode) ||
        ExitCode != 0 || !JqInstalled())
    {
        skip("cannot install jq 1.8.1: 0x%08lx\n", ExitCode);
        return;
    }
    ok(GetJqVersion(Version, _countof(Version)) && !wcscmp(Version, L"1.8.1"), "jq version is '%ls'\n", Version);

    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"lng", 0, OutputPath);
    File = CreateFileW(OutputPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls: %lu\n", OutputPath, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui jqlang.jq", GetTool());
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        CloseHandle(File);
        goto Cleanup;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);

    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);
    Install = GetDlgItem(Catalog, ID_INSTALL);
    ok(WaitForEnabled(Install, 30000), "Install stays disabled\n");
    ok(WaitForExactText(Install, L"Update", Text, _countof(Text), 30000), "the action is '%ls' with jq 1.8.1 installed\n", Text);
    PostMessageW(Install, BM_CLICK, 0, 0);
    Title = GetDlgItem(Catalog, ID_OPERATION_TITLE);
    ok(WaitForText(Title, L"Installation complete", Text, _countof(Text), GUI_TIMEOUT), "operation title is '%ls'\n", Text);
    ok(GetJqVersion(Version, _countof(Version)) && wcscmp(Version, L"1.8.1"), "jq version is '%ls' after the update\n", Version);
    ok(WaitForExactText(Install, L"Reinstall", Text, _countof(Text), 30000), "the action is '%ls' after the update\n", Text);

    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "lntget gui returned 0x%08lx\n", ExitCode);
    CloseHandle(Process.hProcess);

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ReadFile(File, Output, sizeof(Output) - 1, &Read, NULL);
    Output[Read] = '\0';
    CloseHandle(File);
    ok(strstr(Output, "LNTGET_GUI_INSTALL_DONE id=jqlang.jq") != NULL, "output:\n%s\n", Output);

Cleanup:
    if (JqInstalled() && RunTool(L"uninstall --id jqlang.jq -e --source winget --silent --disable-interactivity", &ExitCode))
        ok(ExitCode == 0, "cleanup uninstall returned 0x%08lx\n", ExitCode);
}

START_TEST(guiinstalllock)
{
    WCHAR CommandLine[1024], Text[256];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, Install, Title;
    HANDLE Lock;
    DWORD ExitCode;

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (JqInstalled())
    {
        skip("jq is already installed\n");
        return;
    }
    if (!RunTool(L"search --id jqlang.jq -e --source winget", &ExitCode) || ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n", ExitCode);
        return;
    }
    Lock = CreateMutexW(NULL, FALSE, L"WinGetCrossProcessInstallLock");
    ok(Lock != NULL, "CreateMutex failed with %lu\n", GetLastError());
    if (!Lock)
        return;

    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui jqlang.jq", GetTool());
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        CloseHandle(Lock);
        return;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);
    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);

    Install = GetDlgItem(Catalog, ID_INSTALL);
    Title = GetDlgItem(Catalog, ID_OPERATION_TITLE);
    ok(WaitForEnabled(Install, 30000), "Install stays disabled\n");
    ok(WaitForSingleObject(Lock, 0) == WAIT_OBJECT_0, "cannot take the install lock\n");
    PostMessageW(Install, BM_CLICK, 0, 0);
    ok(WaitForText(Title, L"Waiting to install jq", Text, _countof(Text), GUI_TIMEOUT),
       "operation title is '%ls' while the install lock is held\n", Text);
    Sleep(3000);
    ok(!JqInstalled(), "jq was installed while the install lock was held\n");
    ok(ReleaseMutex(Lock), "cannot release the install lock: %lu\n", GetLastError());
    ok(WaitForText(Title, L"Installation complete", Text, _countof(Text), GUI_TIMEOUT), "operation title is '%ls'\n", Text);
    ok(WaitForInstalledState(TRUE, 5000), "jq is not installed after the lock was released\n");

    if (JqInstalled())
        UninstallFromInstalledApps(Process.hProcess, Catalog, Lock);

    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "lntget gui returned 0x%08lx\n", ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Lock);

    if (JqInstalled() && RunTool(L"uninstall --id jqlang.jq -e --source winget --silent --disable-interactivity", &ExitCode))
        trace("cleanup uninstall returned 0x%08lx\n", ExitCode);
}

static BOOL
FrameworkInstalled(void)
{
    DWORD Release, Size = sizeof(Release);

    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\NET Framework Setup\\NDP\\v4\\Full", L"Release",
                        RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &Release, &Size) == ERROR_SUCCESS;
}

static void
InstallUnregistered(HANDLE Process, HWND Catalog)
{
    HWND Notice, Install, Title;
    WCHAR Text[256];

    Notice = WaitForWindow(Process, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);

    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);
    Install = GetDlgItem(Catalog, ID_INSTALL);
    ok(WaitForEnabled(Install, 30000), "Install stays disabled\n");
    GetWindowTextW(Install, Text, _countof(Text));
    ok(!wcscmp(Text, L"Install"), "the action is '%ls' before the installation\n", Text);
    PostMessageW(Install, BM_CLICK, 0, 0);

    /* The installer succeeds without installing anything: it takes the runtime for a part of the system. */
    Title = GetDlgItem(Catalog, ID_OPERATION_TITLE);
    ok(WaitForText(Title, L"Install", Text, _countof(Text), GUI_TIMEOUT), "operation title is '%ls'\n", Text);
    ok(WaitForEnabled(Install, GUI_TIMEOUT), "Install stays disabled after the installation\n");
    ok(!FrameworkInstalled(), "the installer registered .NET Framework 4\n");
    GetWindowTextW(Install, Text, _countof(Text));
    ok(!wcscmp(Text, L"Install"), "the action is '%ls' after the installation\n", Text);
    GetWindowTextW(Title, Text, _countof(Text));
    ok(!wcscmp(Text, L"Installer finished"), "operation title is '%ls'\n", Text);
    ok(wcsstr(Text, L"complete") == NULL, "operation title is '%ls'\n", Text);
}

START_TEST(guiunregistered)
{
    WCHAR CommandLine[1024];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog;
    DWORD ExitCode;

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (FrameworkInstalled())
    {
        skip(".NET Framework 4 is already installed\n");
        return;
    }
    if (!RunTool(L"search --id Microsoft.DotNet.Framework.Runtime -e --source winget", &ExitCode) || ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n", ExitCode);
        return;
    }

    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui Microsoft.DotNet.Framework.Runtime", GetTool());
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        return;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (Catalog)
    {
        InstallUnregistered(Process.hProcess, Catalog);
        PostMessageW(Catalog, WM_CLOSE, 0, 0);
    }
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    CloseHandle(Process.hProcess);
}

static UINT
CountButtonColorOutside(HWND List, HWND Button)
{
    COLORREF Accent;
    UINT Count = 0;
    RECT Rect;
    HDC Dc;
    int x, y;

    GetClientRect(Button, &Rect);
    Dc = GetDC(Button);
    Accent = GetPixel(Dc, Rect.right / 2, 3);
    ReleaseDC(Button, Dc);

    MapWindowPoints(Button, List, (POINT *)&Rect, 2);
    Dc = GetDC(List);
    for (y = Rect.top; y < Rect.bottom; y++)
    {
        for (x = 1; x <= 12; x++)
        {
            if (GetPixel(Dc, Rect.right - 1 + x, y) == Accent)
                Count++;
            if (GetPixel(Dc, Rect.left - x, y) == Accent)
                Count++;
        }
    }
    ReleaseDC(List, Dc);
    return Count;
}

START_TEST(guirow)
{
    WCHAR CommandLine[1024], Text[256];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, List, Install;
    DWORD ExitCode, Start;
    UINT Count;

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (!RunTool(L"search --id jqlang.jq -e --source winget", &ExitCode) || ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n", ExitCode);
        return;
    }
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui", GetTool());
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        return;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);
    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);

    List = GetDlgItem(Catalog, ID_LIST);
    Install = GetDlgItem(Catalog, ID_INSTALL);
    PostMessageW(List, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(120, 20));
    PostMessageW(List, WM_LBUTTONUP, 0, MAKELPARAM(120, 20));
    for (Start = GetTickCount(); !IsWindowVisible(Install) && GetTickCount() - Start < 30000;)
        Sleep(50);
    ok(IsWindowVisible(Install), "the selected package shows no Install button\n");
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    RedrawWindow(Install, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);

    Count = CountButtonColorOutside(List, Install);
    ok(Count == 0, "%u pixels of a second Install button show beside the real one\n", Count);

    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    CloseHandle(Process.hProcess);
}

static UINT
CountCornerColors(HWND Button)
{
    COLORREF Colors[36], Color;
    UINT Count = 0, i;
    HDC Dc;
    int x, y;

    Dc = GetDC(Button);
    for (y = 0; y < 6; y++)
    {
        for (x = 0; x < 6; x++)
        {
            Color = GetPixel(Dc, x, y);
            for (i = 0; i < Count && Colors[i] != Color; i++);
            if (i == Count)
                Colors[Count++] = Color;
        }
    }
    ReleaseDC(Button, Dc);
    return Count;
}

static void
CheckNativeBarHidden(HWND Window, PCSTR Name)
{
    RECT Region, Client;
    int Type;

    GetClientRect(Window, &Client);
    Type = GetWindowRgnBox(Window, &Region);
    ok(Type == SIMPLEREGION, "%s: the window region is %d\n", Name, Type);
    if (Type == SIMPLEREGION)
        ok(Region.right <= Client.right, "%s: the system scroll bar shows, region to %ld, client to %ld\n", Name, Region.right, Client.right);
}

START_TEST(guilook)
{
    WCHAR CommandLine[1024], Text[256];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Catalog, Notice, List, Categories, Install, Strip;
    SCROLLINFO Scroll = { sizeof(Scroll), SIF_ALL };
    DWORD ExitCode, Start;
    RECT Rect;
    UINT Count;

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget has no catalog window\n");
        return;
    }
    if (!RunTool(L"search --id jqlang.jq -e --source winget", &ExitCode) || ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n", ExitCode);
        return;
    }
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" gui", GetTool());
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
        return;
    }
    CloseHandle(Process.hThread);

    Catalog = WaitForWindow(Process.hProcess, L"LntGetCatalog", NULL, 60000);
    ok(Catalog != NULL, "the catalog window did not open\n");
    if (!Catalog)
        goto Exit;
    Notice = WaitForWindow(Process.hProcess, L"#32770", Catalog, 30000);
    ok(Notice != NULL, "the compatibility notice did not open\n");
    if (Notice)
        PostMessageW(Notice, WM_COMMAND, IDOK, 0);
    ok(WaitForText(Catalog, L" packages)", Text, _countof(Text), GUI_TIMEOUT), "catalog title is '%ls'\n", Text);

    List = GetDlgItem(Catalog, ID_LIST);
    Categories = GetDlgItem(Catalog, ID_CATEGORIES);
    Install = GetDlgItem(Catalog, ID_INSTALL);
    PostMessageW(List, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(120, 20));
    PostMessageW(List, WM_LBUTTONUP, 0, MAKELPARAM(120, 20));
    for (Start = GetTickCount(); !IsWindowVisible(Install) && GetTickCount() - Start < 30000;)
        Sleep(50);
    ok(IsWindowVisible(Install), "the selected package shows no Install button\n");
    RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    RedrawWindow(Install, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);

    Count = CountCornerColors(Install);
    ok(Count > 3, "the corner of the Install button has %u colors, so its edge is not smooth\n", Count);

    CheckNativeBarHidden(List, "packages");
    CheckNativeBarHidden(Categories, "categories");

    Strip = GetWindow(Catalog, GW_CHILD);
    while (Strip)
    {
        if (GetClassNameW(Strip, Text, _countof(Text)) && !wcscmp(Text, L"LntGetScrollStrip") && IsWindowVisible(Strip))
        {
            GetWindowRect(Strip, &Rect);
            MapWindowPoints(NULL, List, (POINT *)&Rect, 2);
            if (Rect.left > 0)
                break;
        }
        Strip = GetWindow(Strip, GW_HWNDNEXT);
    }
    ok(Strip != NULL, "the package list has no scroll bar\n");
    if (Strip)
    {
        GetClientRect(Strip, &Rect);
        SendMessageW(Strip, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Rect.right / 2, Rect.bottom - 2));
        SendMessageW(Strip, WM_LBUTTONUP, 0, MAKELPARAM(Rect.right / 2, Rect.bottom - 2));
        ok(GetScrollInfo(List, SB_VERT, &Scroll), "GetScrollInfo failed with %lu\n", GetLastError());
        ok(Scroll.nPos == max(1, (int)Scroll.nPage - 1), "a click below the thumb scrolls to %d, the page is %u\n", Scroll.nPos, Scroll.nPage);

        SendMessageW(Strip, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Rect.right / 2, 6));
        SendMessageW(Strip, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(Rect.right / 2, Rect.bottom + 100));
        SendMessageW(Strip, WM_LBUTTONUP, 0, MAKELPARAM(Rect.right / 2, Rect.bottom + 100));
        ok(GetScrollInfo(List, SB_VERT, &Scroll), "GetScrollInfo failed with %lu\n", GetLastError());
        ok(Scroll.nPos == Scroll.nMax - Scroll.nMin + 1 - (int)Scroll.nPage, "dragging to the end scrolls to %d of %d, the page is %u\n",
           Scroll.nPos, Scroll.nMax, Scroll.nPage);
    }
    PostMessageW(Catalog, WM_CLOSE, 0, 0);

Exit:
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "lntget did not exit after its window closed\n");
    TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    CloseHandle(Process.hProcess);
}
