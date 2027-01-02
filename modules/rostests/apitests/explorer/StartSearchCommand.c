/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Start menu search finds a program by its command name and runs it with Enter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <windows.h>
#include <tlhelp32.h>
#include <shlobj.h>
#include "../../../../base/shell/explorer/starttools.h"
#include <libernt/lnttheme.h>

typedef struct _FOUND { HWND Window; DWORD ProcessId; } FOUND;

static BOOL CALLBACK FindWinver(HWND Window, LPARAM Param)
{
    FOUND *Found = (FOUND *)Param;
    WCHAR Image[MAX_PATH];
    DWORD ProcessId = 0, Size = _countof(Image);
    HANDLE Process;
    if (!IsWindowVisible(Window))
        return TRUE;
    GetWindowThreadProcessId(Window, &ProcessId);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!Process)
        return TRUE;
    if (QueryFullProcessImageNameW(Process, 0, Image, &Size) && !lstrcmpiW(wcsrchr(Image, L'\\') ? wcsrchr(Image, L'\\') + 1 : Image, L"winver.exe"))
    {
        Found->Window = Window;
        Found->ProcessId = ProcessId;
    }
    CloseHandle(Process);
    return Found->Window == NULL;
}

static void Key(WORD VirtualKey, BOOL Up)
{
    INPUT Input = { INPUT_KEYBOARD };
    Input.ki.wVk = VirtualKey;
    Input.ki.dwFlags = (Up ? KEYEVENTF_KEYUP : 0) | (VirtualKey == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0);
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput of key %u failed: %lu\n", VirtualKey, GetLastError());
}

static HWND VisibleStartMenu(void)
{
    HWND Menu = FindWindowW(L"StartMenu2", NULL);

    return Menu && IsWindowVisible(Menu) ? Menu : NULL;
}

/* Polls for state the shell reaches on its own, up to the given bound */
static BOOL WaitFor(BOOL (*Condition)(PVOID), PVOID Context, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    while (!Condition(Context))
    {
        if (GetTickCount() - Start >= Timeout)
            return FALSE;
        Sleep(50);
    }
    return TRUE;
}

static BOOL StartMenuShown(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return VisibleStartMenu() != NULL;
}

static BOOL SearchBoxFocused(PVOID Context)
{
    HWND Menu = VisibleStartMenu();
    GUITHREADINFO Info = { sizeof(Info) };

    UNREFERENCED_PARAMETER(Context);
    if (!Menu || GetForegroundWindow() != Menu || !GetGUIThreadInfo(GetWindowThreadProcessId(Menu, NULL), &Info))
        return FALSE;
    return Info.hwndFocus && Info.hwndFocus == FindWindowExW(Menu, NULL, L"EDIT", NULL);
}

static BOOL SearchTextIs(PVOID Context)
{
    HWND Menu = VisibleStartMenu();
    HWND Edit = Menu ? FindWindowExW(Menu, NULL, L"EDIT", NULL) : NULL;
    WCHAR Text[32];

    if (!Edit)
        return FALSE;
    Text[0] = UNICODE_NULL;
    SendMessageTimeoutW(Edit, WM_GETTEXT, _countof(Text), (LPARAM)Text, SMTO_ABORTIFHUNG, 1000, NULL);
    return !lstrcmpiW(Text, (PCWSTR)Context);
}

static BOOL WinverShown(PVOID Context)
{
    FOUND *Found = Context;

    EnumWindows(FindWinver, (LPARAM)Found);
    return Found->Window != NULL;
}

START_TEST(StartSearchCommand)
{
    static const char Command[] = "winver";
    FOUND Found = { NULL, 0 };
    BOOL Shown = FALSE;
    int i;

    for (i = 0; i < 100 && !FindWindowW(L"Shell_TrayWnd", NULL); i++)
        Sleep(200);
    ok(FindWindowW(L"Shell_TrayWnd", NULL) != NULL, "the taskbar is not running\n");
    EnumWindows(FindWinver, (LPARAM)&Found);
    ok(Found.Window == NULL, "winver is already running\n");
    if (Found.Window)
        return;

    /* The Windows key is pressed again only while the menu stays hidden, so it never closes an open menu */
    for (i = 0; i < 5 && !Shown; i++)
    {
        Key(VK_LWIN, FALSE);
        Key(VK_LWIN, TRUE);
        Shown = WaitFor(StartMenuShown, NULL, 4000);
    }
    ok(Shown, "the Windows key did not open the Start menu\n");
    if (!Shown)
        return;
    ok(WaitFor(SearchBoxFocused, NULL, 10000), "the Start menu did not focus its search box\n");

    for (i = 0; Command[i]; i++)
    {
        Key((WORD)(Command[i] & ~0x20), FALSE);
        Key((WORD)(Command[i] & ~0x20), TRUE);
    }
    ok(WaitFor(SearchTextIs, (PVOID)L"winver", 10000), "the Start search box did not get the typed command\n");
    Key(VK_RETURN, FALSE);
    Key(VK_RETURN, TRUE);

    WaitFor(WinverShown, &Found, 30000);
    ok(Found.Window != NULL, "typing winver in the Start search and pressing Enter did not start winver.exe\n");
    if (Found.Window)
    {
        HANDLE Process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Found.ProcessId);
        PostMessageW(Found.Window, WM_CLOSE, 0, 0);
        if (Process)
        {
            if (WaitForSingleObject(Process, 5000) != WAIT_OBJECT_0)
                TerminateProcess(Process, 0);
            CloseHandle(Process);
        }
    }
}

static void TestSystemTools(void)
{
    static const char Data[] =
        "[Version]\r\nSignature=\"$Windows NT$\"\r\n"
        "[SystemToolsShortcuts]\r\n"
        "%SystemRoot%\\system32\\taskmgr.exe,Task Manager,Task Manager,0\r\n"
        "%SystemRoot%\\system32\\taskmgr.exe,Duplicate,Duplicate,0\r\n"
        "%SystemRoot%\\system32\\notepad.exe,Editor,Editor,0,,/test\r\n";
    WCHAR Temp[MAX_PATH], File[MAX_PATH], Path[MAX_PATH], Small[2];
    DWORD Size, Written;
    HANDLE Output;
    HINF Inf;
    BOOL Saved;

    Size = GetTempPathW(_countof(Temp), Temp);
    if (!Size || Size >= _countof(Temp) || !GetTempFileNameW(Temp, L"sm2", 0, File))
    {
        ok(0, "Cannot create a temporary shortcut list, error %lu\n", GetLastError());
        return;
    }
    Output = CreateFileW(File, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    Saved = Output != INVALID_HANDLE_VALUE &&
            WriteFile(Output, Data, sizeof(Data) - 1, &Written, NULL) && Written == sizeof(Data) - 1;
    if (Output != INVALID_HANDLE_VALUE)
        CloseHandle(Output);
    ok(Saved, "Cannot write shortcut definitions\n");
    if (Saved)
    {
        Inf = SetupOpenInfFileW(File, NULL, INF_STYLE_WIN4, NULL);
        ok(Inf != INVALID_HANDLE_VALUE, "Cannot read shortcut definitions, error %lu\n", GetLastError());
        if (Inf != INVALID_HANDLE_VALUE)
        {
            ok(!StartFindSystemTool(Inf, L"", Path, _countof(Path)), "An empty search selected a tool\n");
            ok(!StartFindSystemTool(Inf, L"WinV", Path, _countof(Path)), "An unlisted program matched WinV\n");
            ok(!StartFindSystemTool(Inf, L"notep", Path, _countof(Path)), "A command with arguments matched notep\n");
            ok(!StartFindSystemTool(Inf, L"task", Small, _countof(Small)), "Accepted a truncated command path\n");
            ok(StartFindSystemTool(Inf, L"TaSk", Path, _countof(Path)) &&
               !lstrcmpiW(PathFindFileNameW(Path), L"taskmgr.exe"), "Missing Task Manager without a shortcut\n");
            SetupCloseInfFile(Inf);
        }
    }
    ok(DeleteFileW(File), "Cannot remove the temporary shortcut list, error %lu\n", GetLastError());
}

static BOOL CALLBACK CloseStartedWindow(HWND Window, LPARAM Param)
{
    DWORD ProcessId;

    if (GetWindowThreadProcessId(Window, &ProcessId) && ProcessId == (DWORD)Param && IsWindowVisible(Window))
        PostMessageW(Window, WM_CLOSE, 0, 0);
    return TRUE;
}

static BOOL FindProgram(PCWSTR Name, DWORD Parent, DWORD *ProcessId)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Error;

    *ProcessId = 0;
    if (Snapshot == INVALID_HANDLE_VALUE)
        return FALSE;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if ((!Parent || Entry.th32ParentProcessID == Parent) && !lstrcmpiW(Entry.szExeFile, Name))
            {
                *ProcessId = Entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(Snapshot, &Entry));
    }
    Error = GetLastError();
    CloseHandle(Snapshot);
    return *ProcessId || Error == ERROR_NO_MORE_FILES;
}

static void TestSearchPrefix(HWND Tray, PCWSTR Prefix, PCWSTR Name, BOOL Launch)
{
    HWND Menu, Edit;
    DWORD Shell, ProcessId;
    BOOL Read;

    Read = FindProgram(Name, 0, &ProcessId);
    ok(Read, "Cannot check for an existing %ls\n", Name);
    if (!Read)
        return;
    if (ProcessId)
    {
        skip("%ls is already running\n", Name);
        return;
    }

    if (!GetWindowThreadProcessId(Tray, &Shell))
    {
        ok(0, "Cannot identify the shell process\n");
        return;
    }
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    Menu = VisibleStartMenu();
    if (!Menu)
        Menu = FindWindowW(L"PlasmaKickoff", NULL);
    Edit = Menu ? FindWindowExW(Menu, NULL, L"EDIT", NULL) : NULL;
    ok(Edit && IsWindowVisible(Edit), "Start did not open its search box for %ls\n", Prefix);
    if (!Edit || !IsWindowVisible(Edit))
        return;

    if (!SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)Prefix))
    {
        ok(0, "Cannot enter %ls\n", Prefix);
        SendMessageW(Tray, WM_USER + 260, 0, 0);
        return;
    }
    SendMessageW(Edit, WM_KEYDOWN, VK_RETURN, 0);
    Read = FindProgram(Name, Shell, &ProcessId);
    ok(Read, "Cannot enumerate processes after entering %ls\n", Prefix);
    if (Read)
        ok(!!ProcessId == Launch, "Enter on %ls %ls %ls\n", Prefix, ProcessId ? L"started" : L"did not start", Name);
    if (ProcessId)
    {
        HANDLE Process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, ProcessId);
        ok(Process != NULL, "Cannot open %ls process %lu, error %lu\n", Name, ProcessId, GetLastError());
        if (Process)
        {
            DWORD Result = WaitForInputIdle(Process, 5000);

            ok(Result == 0, "WaitForInputIdle for %ls returned %lu, error %lu\n", Name, Result,
               Result == WAIT_FAILED ? GetLastError() : 0);
            EnumWindows(CloseStartedWindow, ProcessId);
            Result = WaitForSingleObject(Process, 5000);
            ok(Result == WAIT_OBJECT_0, "%ls did not exit after %ls, wait returned %lu\n", Name, Prefix, Result);
            CloseHandle(Process);
        }
    }
    else if (IsWindowVisible(Menu))
        SendMessageW(Tray, WM_USER + 260, 0, 0);
}

static BOOL TaskManagerShortcut(_Out_writes_(MAX_PATH) PWSTR Folder, _Out_writes_(MAX_PATH) PWSTR Title)
{
    WCHAR Command[MAX_PATH];
    INFCONTEXT Context;
    BOOL Found = FALSE;
    HINF Inf = SetupOpenInfFileW(L"shortcuts.inf", NULL, INF_STYLE_WIN4, NULL);

    if (Inf == INVALID_HANDLE_VALUE)
        return FALSE;
    if (SetupFindFirstLineW(Inf, L"ShortcutFolders", L"SystemToolsShortcuts", &Context) &&
        SetupGetStringFieldW(&Context, 2, Folder, MAX_PATH, NULL) &&
        SetupFindFirstLineW(Inf, L"SystemToolsShortcuts", NULL, &Context))
    {
        do
        {
            if (SetupGetStringFieldW(&Context, 1, Command, _countof(Command), NULL) &&
                !lstrcmpiW(PathFindFileNameW(Command), L"taskmgr.exe"))
            {
                Found = SetupGetStringFieldW(&Context, 2, Title, MAX_PATH, NULL);
                break;
            }
        } while (SetupFindNextLine(&Context, &Context));
    }
    SetupCloseInfFile(Inf);
    return Found;
}

static void TestMissingShortcut(HWND Tray)
{
    static const int Roots[] = {CSIDL_PROGRAMS, CSIDL_COMMON_PROGRAMS};
    WCHAR Folder[MAX_PATH], Title[MAX_PATH], Root[MAX_PATH], Path[MAX_PATH];
    HANDLE Links[_countof(Roots)] = {0};
    FILE_BASIC_INFO Original[_countof(Roots)], Hidden = {0}, Current;
    DWORD Index;

    if (!TaskManagerShortcut(Folder, Title))
    {
        ok(0, "Cannot find the Task Manager shortcut in shortcuts.inf\n");
        return;
    }
    for (Index = 0; Index < _countof(Roots); Index++)
    {
        HANDLE Link;
        DWORD Error;

        if (FAILED(SHGetFolderPathW(NULL, Roots[Index], NULL, SHGFP_TYPE_CURRENT, Root)) ||
            FAILED(StringCchPrintfW(Path, _countof(Path), L"%s\\%s\\%s.lnk", Root, Folder, Title)))
        {
            ok(0, "Cannot locate the Programs folder %d\n", Roots[Index]);
            break;
        }
        Link = CreateFileW(Path, FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (Link == INVALID_HANDLE_VALUE)
        {
            Error = GetLastError();
            if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
                continue;
            ok(0, "Cannot open %ls, error %lu\n", Path, Error);
            break;
        }
        if (!GetFileInformationByHandleEx(Link, FileBasicInfo, &Original[Index], sizeof(Original[Index])) ||
            (Original[Index].FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        {
            ok(0, "Cannot inspect shortcut %ls\n", Path);
            CloseHandle(Link);
            break;
        }
        if (Original[Index].FileAttributes & FILE_ATTRIBUTE_HIDDEN)
        {
            CloseHandle(Link);
            continue;
        }

        /* Start rebuilds its tree on each popup and excludes hidden entries. */
        Hidden.FileAttributes = (Original[Index].FileAttributes & ~FILE_ATTRIBUTE_NORMAL) | FILE_ATTRIBUTE_HIDDEN;
        if (!SetFileInformationByHandle(Link, FileBasicInfo, &Hidden, sizeof(Hidden)))
        {
            ok(0, "Cannot hide %ls, error %lu\n", Path, GetLastError());
            CloseHandle(Link);
            break;
        }
        Links[Index] = Link;
        if (!GetFileInformationByHandleEx(Link, FileBasicInfo, &Current, sizeof(Current)) ||
            !(Current.FileAttributes & FILE_ATTRIBUTE_HIDDEN))
        {
            ok(0, "Shortcut %ls is still visible\n", Path);
            break;
        }
    }
    if (Index == _countof(Roots))
    {
        TestSearchPrefix(Tray, Title, L"taskmgr.exe", FALSE);
        TestSearchPrefix(Tray, L"TaSk", L"taskmgr.exe", TRUE);
    }
    for (Index = 0; Index < _countof(Roots); Index++)
    {
        if (!Links[Index])
            continue;
        if (!SetFileInformationByHandle(Links[Index], FileBasicInfo, &Original[Index], sizeof(Original[Index])))
            ok(0, "Cannot restore the Task Manager shortcut in folder %d, error %lu\n", Roots[Index], GetLastError());
        else
            ok(GetFileInformationByHandleEx(Links[Index], FileBasicInfo, &Current, sizeof(Current)) &&
               Current.FileAttributes == Original[Index].FileAttributes,
               "Task Manager shortcut attributes changed in folder %d\n", Roots[Index]);
        CloseHandle(Links[Index]);
    }
}

START_TEST(StartSearchPrefix)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);

    TestSystemTools();
    if (!Tray || !FindWindowW(L"StartMenu2", NULL))
    {
        skip("Requires the LiberNT Start menu\n");
        return;
    }

    TestSearchPrefix(Tray, L"WinV", L"winver.exe", FALSE);
    TestSearchPrefix(Tray, L"Settings", L"SystemSettings.exe", TRUE);
    TestSearchPrefix(Tray, L"SystemSettings", L"SystemSettings.exe", TRUE);
    TestMissingShortcut(Tray);
}

static HWND OpenStartMenu(void)
{
    BOOL Shown = FALSE;
    int i;

    for (i = 0; i < 5 && !Shown; i++)
    {
        Key(VK_LWIN, FALSE);
        Key(VK_LWIN, TRUE);
        Shown = WaitFor(StartMenuShown, NULL, 4000);
    }
    return Shown ? VisibleStartMenu() : NULL;
}

/* The search field's empty area shows the field's own fill, never the menu's glass behind it */
START_TEST(StartSearchField)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };
    HWND Menu, Edit;
    RECT Box;
    POINT Origin;
    HDC Screen, Memory;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    LONG Darkest = 255, X, Y;

    if (!pApply || !pClear || !pFlush)
    {
        skip("The theme engine or DWM is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Menu = OpenStartMenu();
    ok(Menu != NULL, "the Windows key did not open the Start menu\n");
    if (!Menu)
        goto Done;
    ok(WaitFor(SearchBoxFocused, NULL, 10000), "the Start menu did not focus its search box\n");
    Edit = FindWindowExW(Menu, NULL, L"EDIT", NULL);
    ok(Edit != NULL && GetWindowRect(Edit, &Box), "the Start search box is missing\n");
    if (!Edit)
        goto Close;
    RedrawWindow(Edit, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(Edit, WM_NULL, 0, 0);
    ok(pFlush() == S_OK, "The painted frame could not be flushed\n");
    Origin.x = Box.left;
    Origin.y = Box.top;
    OffsetRect(&Box, -Box.left, -Box.top);
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateCompatibleBitmap(Screen, Box.right, Box.bottom);
    ok(Memory != NULL && Bitmap != NULL, "The screen copy could not be created\n");
    Old = SelectObject(Memory, Bitmap);
    ok(BitBlt(Memory, 0, 0, Box.right, Box.bottom, Screen, Origin.x, Origin.y, SRCCOPY), "The screen could not be read\n");
    for (Y = 0; Y < Box.bottom; Y++)
    {
        for (X = Box.right / 2; X < Box.right - 2; X += 7)
        {
            COLORREF Pixel = GetPixel(Memory, X, Y);

            Darkest = min(Darkest, min(GetRValue(Pixel), min(GetGValue(Pixel), GetBValue(Pixel))));
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    ok(Darkest >= 250, "The empty Start search field shows %ld at its darkest instead of its white fill\n", Darkest);
Close:
    Key(VK_ESCAPE, FALSE);
    Key(VK_ESCAPE, TRUE);
Done:
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
