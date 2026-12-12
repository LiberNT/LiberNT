/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the shell lists folders, resolves shortcuts, shows windows and fills file dialogs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include "appsmoke.h"

#include <objbase.h>
#include <ole2.h>
#include <winioctl.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <commctrl.h>
#include <dlgs.h>
#include <strsafe.h>

#define DIALOG_TICK 250
#define DIALOG_TICKS 60

typedef struct
{
    UINT Links;
    UINT Resolved;
} LINK_STATS;

typedef struct
{
    DWORD ProcessId;
    const WCHAR *Class;
    const HWND *Known;
    UINT KnownCount;
    HWND *Collected;
    UINT CollectedMax;
    UINT CollectedCount;
    HWND Found;
    const WCHAR *Title;
} WINDOW_SEARCH;

typedef struct
{
    BOOL Checked;
    UINT Ticks;
    UINT Items;
    UINT Places;
    WCHAR Folder[MAX_PATH];
} DIALOG_STATE;

static DIALOG_STATE g_Dialog;

static UINT CountItems(IShellFolder *Folder, UINT *Folders)
{
    IEnumIDList *Enum = NULL;
    LPITEMIDLIST Item;
    ULONG Attributes;
    UINT Count = 0;

    *Folders = 0;
    if (IShellFolder_EnumObjects(Folder, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN,
                                 &Enum) != S_OK || !Enum)
        return 0;

    while (IEnumIDList_Next(Enum, 1, &Item, NULL) == S_OK)
    {
        Attributes = SFGAO_FOLDER;
        if (SUCCEEDED(IShellFolder_GetAttributesOf(Folder, 1, (LPCITEMIDLIST *)&Item, &Attributes)) &&
            (Attributes & SFGAO_FOLDER))
            (*Folders)++;
        Count++;
        CoTaskMemFree(Item);
    }

    IEnumIDList_Release(Enum);
    return Count;
}

static void CheckLink(const WCHAR *File, LINK_STATS *Stats)
{
    WCHAR Raw[MAX_PATH] = L"", Target[MAX_PATH] = L"";
    IShellLinkW *Link = NULL;
    IPersistFile *Persist = NULL;
    DWORD Attributes;
    HRESULT Hr;

    Stats->Links++;
    Hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&Link);
    if (FAILED(Hr) || !Link)
        return;

    Hr = IShellLinkW_QueryInterface(Link, &IID_IPersistFile, (void **)&Persist);
    if (SUCCEEDED(Hr) && Persist)
    {
        Hr = IPersistFile_Load(Persist, File, STGM_READ);
        ok(Hr == S_OK, "Loading %ls returned %#lx\n", File, Hr);
        if (Hr == S_OK && IShellLinkW_GetPath(Link, Raw, ARRAYSIZE(Raw), NULL, SLGP_RAWPATH) == S_OK && Raw[0] &&
            ExpandEnvironmentStringsW(Raw, Target, ARRAYSIZE(Target)))
        {
            Attributes = GetFileAttributesW(Target);
            ok(Attributes != INVALID_FILE_ATTRIBUTES, "%ls points to %ls, which does not exist\n", File, Target);
            if (Attributes != INVALID_FILE_ATTRIBUTES)
                Stats->Resolved++;
        }
        IPersistFile_Release(Persist);
    }

    IShellLinkW_Release(Link);
}

static void ScanLinks(const WCHAR *Directory, UINT Depth, LINK_STATS *Stats)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    if (Depth > 4 || FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\*", Directory)))
        return;

    Find = FindFirstFileW(Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;

    do
    {
        if (!lstrcmpW(Data.cFileName, L".") || !lstrcmpW(Data.cFileName, L".."))
            continue;
        if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, Data.cFileName)))
            continue;
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            ScanLinks(Path, Depth + 1, Stats);
        else if (!lstrcmpiW(PathFindExtensionW(Data.cFileName), L".lnk"))
            CheckLink(Path, Stats);
    } while (FindNextFileW(Find, &Data));

    FindClose(Find);
}

static BOOL CALLBACK SearchWindowProc(HWND Window, LPARAM Param)
{
    WINDOW_SEARCH *Search = (WINDOW_SEARCH *)Param;
    WCHAR Class[64];
    DWORD ProcessId = 0;
    UINT Index;

    if (!IsWindowVisible(Window))
        return TRUE;

    GetWindowThreadProcessId(Window, &ProcessId);
    if (Search->ProcessId && ProcessId != Search->ProcessId)
        return TRUE;

    if (Search->Class && (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || lstrcmpiW(Class, Search->Class)))
        return TRUE;

    if (Search->Title)
    {
        WCHAR Title[MAX_PATH] = {0};

        GetWindowTextW(Window, Title, ARRAYSIZE(Title));
        if (!StrStrIW(Title, Search->Title))
            return TRUE;
    }

    if (Search->Collected)
    {
        if (Search->CollectedCount < Search->CollectedMax)
            Search->Collected[Search->CollectedCount++] = Window;
        return TRUE;
    }

    for (Index = 0; Index < Search->KnownCount; Index++)
    {
        if (Search->Known[Index] == Window)
            return TRUE;
    }

    Search->Found = Window;
    return FALSE;
}

static void CALLBACK WaitWindowEventProc(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child,
                                         DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static VOID CALLBACK WaitWindowExitProc(PVOID Context, BOOLEAN TimedOut)
{
    PostThreadMessageW((DWORD)(DWORD_PTR)Context, WM_NULL, 0, 0);
}

static HWND WaitWindow(WINDOW_SEARCH *Search, HANDLE Process)
{
    HWINEVENTHOOK Hook;
    HANDLE Wait = NULL;
    MSG Message;

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_NAMECHANGE, NULL, WaitWindowEventProc, Search->ProcessId, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    if (Hook && Process)
    {
        ok(RegisterWaitForSingleObject(&Wait, Process, WaitWindowExitProc, (PVOID)(DWORD_PTR)GetCurrentThreadId(),
                                       INFINITE, WT_EXECUTEONLYONCE),
           "RegisterWaitForSingleObject failed with %lu\n", GetLastError());
    }

    for (;;)
    {
        Search->Found = NULL;
        EnumWindows(SearchWindowProc, (LPARAM)Search);
        if (Search->Found || !Hook || (Process && !Wait))
            break;
        if (Process && WaitForSingleObject(Process, 0) == WAIT_OBJECT_0)
            break;
        if (GetMessageW(&Message, NULL, 0, 0) <= 0)
            break;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }

    if (Wait)
        UnregisterWaitEx(Wait, INVALID_HANDLE_VALUE);
    if (Hook)
        UnhookWinEvent(Hook);
    return Search->Found;
}

static HWND FindDesktopList(void)
{
    HWND Host = GetShellWindow(), View, Worker = NULL;

    View = Host ? FindWindowExW(Host, NULL, L"SHELLDLL_DefView", NULL) : NULL;
    while (!View && (Worker = FindWindowExW(NULL, Worker, L"WorkerW", NULL)))
        View = FindWindowExW(Worker, NULL, L"SHELLDLL_DefView", NULL);

    return View ? FindWindowExW(View, NULL, L"SysListView32", NULL) : NULL;
}

static void CheckProgramWindow(const WCHAR *Name)
{
    WINDOW_SEARCH Search = { 0 };
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HWND Window;

    if (!SearchPathW(NULL, Name, NULL, ARRAYSIZE(Path), Path, NULL))
    {
        skip("%ls is not installed\n", Name);
        return;
    }

    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        if (GetLastError() == ERROR_ELEVATION_REQUIRED)
            skip("%ls needs elevation\n", Name);
        else
            ok(FALSE, "Starting %ls failed with error %lu\n", Path, GetLastError());
        return;
    }

    Search.ProcessId = Process.dwProcessId;
    Window = WaitWindow(&Search, Process.hProcess);
    ok(Window != NULL, "%ls started but showed no window\n", Name);
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    /* TODO: close the program on a signal instead of terminating it after a fixed 3 s cleanup wait */
    if (WaitForSingleObject(Process.hProcess, 3000) != WAIT_OBJECT_0)
        TerminateProcess(Process.hProcess, 0);

    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void CheckFolderWindow(void)
{
    HWND Known[64], Window;
    WINDOW_SEARCH Search = { 0 };
    WCHAR WinDir[MAX_PATH], Command[2 * MAX_PATH + 16];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    GetWindowsDirectoryW(WinDir, ARRAYSIZE(WinDir));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\\explorer.exe\" \"%s\"", WinDir, WinDir);

    Search.Class = L"CabinetWClass";
    Search.Collected = Known;
    Search.CollectedMax = ARRAYSIZE(Known);
    EnumWindows(SearchWindowProc, (LPARAM)&Search);
    Search.Collected = NULL;
    Search.Known = Known;
    Search.KnownCount = Search.CollectedCount;

    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "Starting %ls failed with error %lu\n", Command, GetLastError());
        return;
    }

    Window = WaitWindow(&Search, NULL);
    ok(Window != NULL, "Opening %ls showed no folder window\n", WinDir);
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);

    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static BOOL QueryDialogItems(HWND Dialog, UINT *Items)
{
    IShellBrowser *Browser = (IShellBrowser *)SendMessageW(Dialog, WM_USER + 7, 0, 0);
    IShellView *View = NULL;
    IFolderView *FolderView = NULL;
    HWND List;
    int Count = 0;
    BOOL Known = FALSE;

    if (Browser && IShellBrowser_QueryActiveShellView(Browser, &View) == S_OK && View)
    {
        if (IShellView_QueryInterface(View, &IID_IFolderView, (void **)&FolderView) == S_OK && FolderView)
        {
            Known = IFolderView_ItemCount(FolderView, SVGIO_ALLVIEW, &Count) == S_OK;
            IFolderView_Release(FolderView);
        }
        IShellView_Release(View);
    }

    if (!Known)
    {
        List = FindWindowExW(Dialog, NULL, L"SHELLDLL_DefView", NULL);
        List = List ? FindWindowExW(List, NULL, L"SysListView32", NULL) : NULL;
        if (List)
        {
            Count = (int)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0);
            Known = TRUE;
        }
    }

    *Items = Count > 0 ? Count : 0;
    return Known;
}

static UINT_PTR CALLBACK DialogHook(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HWND Dialog = GetParent(Window);
    UINT Items = 0;

    UNREFERENCED_PARAMETER(lParam);

    if (Message == WM_INITDIALOG)
    {
        SetTimer(Window, 1, DIALOG_TICK, NULL);
        return 0;
    }

    if (Message != WM_TIMER || wParam != 1 || g_Dialog.Checked)
        return 0;

    g_Dialog.Ticks++;
    if (!(QueryDialogItems(Dialog, &Items) && Items > 0) && g_Dialog.Ticks < DIALOG_TICKS)
        return 0;

    KillTimer(Window, 1);
    g_Dialog.Checked = TRUE;
    g_Dialog.Items = Items;
    g_Dialog.Places = (UINT)SendDlgItemMessageW(Dialog, cmb2, CB_GETCOUNT, 0, 0);
    SendMessageW(Dialog, CDM_GETFOLDERPATH, ARRAYSIZE(g_Dialog.Folder), (LPARAM)g_Dialog.Folder);
    PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    return 0;
}

START_TEST(shell_namespace)
{
    static const struct
    {
        const CLSID *Clsid;
        const char *Name;
    } Classes[] =
    {
        { &CLSID_ShellDesktop, "CLSID_ShellDesktop" },
        { &CLSID_ShellFSFolder, "CLSID_ShellFSFolder" },
        { &CLSID_MyComputer, "CLSID_MyComputer" },
        { &CLSID_ShellLink, "CLSID_ShellLink" },
        { &CLSID_QueryAssociations, "CLSID_QueryAssociations" },
    };
    WCHAR WinDir[MAX_PATH], Path[MAX_PATH];
    IShellFolder *Desktop = NULL, *Folder;
    IUnknown *Unknown;
    LPITEMIDLIST Pidl;
    UINT Index, Count, Folders;
    HRESULT Hr;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Hr), "CoInitializeEx returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;

    for (Index = 0; Index < ARRAYSIZE(Classes); Index++)
    {
        Unknown = NULL;
        Hr = CoCreateInstance(Classes[Index].Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Unknown);
        ok(Hr == S_OK, "CoCreateInstance(%s) returned %#lx\n", Classes[Index].Name, Hr);
        if (Unknown)
            IUnknown_Release(Unknown);
    }

    Hr = SHGetDesktopFolder(&Desktop);
    ok(Hr == S_OK, "SHGetDesktopFolder returned %#lx\n", Hr);
    if (FAILED(Hr) || !Desktop)
    {
        CoUninitialize();
        return;
    }

    Count = CountItems(Desktop, &Folders);
    ok(Count > 0 && Folders > 0, "The desktop folder lists %u items, %u of them folders\n", Count, Folders);

    GetWindowsDirectoryW(WinDir, ARRAYSIZE(WinDir));
    Pidl = NULL;
    Hr = IShellFolder_ParseDisplayName(Desktop, NULL, NULL, WinDir, NULL, &Pidl, NULL);
    ok(Hr == S_OK, "ParseDisplayName(%ls) returned %#lx\n", WinDir, Hr);
    if (Hr == S_OK && Pidl)
    {
        Path[0] = UNICODE_NULL;
        ok(SHGetPathFromIDListW(Pidl, Path) && !lstrcmpiW(Path, WinDir), "The parsed item names %ls\n", Path);

        Folder = NULL;
        Hr = IShellFolder_BindToObject(Desktop, Pidl, NULL, &IID_IShellFolder, (void **)&Folder);
        ok(Hr == S_OK, "BindToObject(%ls) returned %#lx\n", WinDir, Hr);
        if (Hr == S_OK && Folder)
        {
            Count = CountItems(Folder, &Folders);
            ok(Count > 0 && Folders > 0, "%ls lists %u items, %u of them folders\n", WinDir, Count, Folders);
            IShellFolder_Release(Folder);
        }
        CoTaskMemFree(Pidl);
    }

    Pidl = NULL;
    Hr = SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &Pidl);
    ok(Hr == S_OK, "SHGetSpecialFolderLocation(CSIDL_DRIVES) returned %#lx\n", Hr);
    if (Hr == S_OK && Pidl)
    {
        Folder = NULL;
        Hr = IShellFolder_BindToObject(Desktop, Pidl, NULL, &IID_IShellFolder, (void **)&Folder);
        ok(Hr == S_OK, "BindToObject(CSIDL_DRIVES) returned %#lx\n", Hr);
        if (Hr == S_OK && Folder)
        {
            Count = CountItems(Folder, &Folders);
            ok(Count > 0, "The computer folder lists no item\n");
            IShellFolder_Release(Folder);
        }
        CoTaskMemFree(Pidl);
    }

    IShellFolder_Release(Desktop);
    CoUninitialize();
}

START_TEST(shell_links)
{
    static const struct
    {
        int Id;
        const char *Name;
        BOOL Programs;
    } Folders[] =
    {
        { CSIDL_COMMON_PROGRAMS, "CSIDL_COMMON_PROGRAMS", TRUE },
        { CSIDL_PROGRAMS, "CSIDL_PROGRAMS", TRUE },
        { CSIDL_COMMON_DESKTOPDIRECTORY, "CSIDL_COMMON_DESKTOPDIRECTORY", FALSE },
        { CSIDL_DESKTOPDIRECTORY, "CSIDL_DESKTOPDIRECTORY", FALSE },
    };
    LINK_STATS Programs = { 0 }, Desktop = { 0 };
    WCHAR Path[MAX_PATH];
    DWORD Attributes;
    HRESULT Hr;
    UINT Index;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Hr), "CoInitializeEx returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;

    for (Index = 0; Index < ARRAYSIZE(Folders); Index++)
    {
        Path[0] = UNICODE_NULL;
        Hr = SHGetFolderPathW(NULL, Folders[Index].Id, NULL, SHGFP_TYPE_CURRENT, Path);
        ok(Hr == S_OK, "SHGetFolderPathW(%s) returned %#lx\n", Folders[Index].Name, Hr);
        if (Hr != S_OK)
            continue;

        Attributes = GetFileAttributesW(Path);
        ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY),
           "%s is %ls, which is not a directory\n", Folders[Index].Name, Path);
        ScanLinks(Path, 0, Folders[Index].Programs ? &Programs : &Desktop);
    }

    ok(Programs.Links > 0, "The Start menu has no program shortcut\n");
    ok(Programs.Resolved > 0, "None of the %u Start menu shortcuts points to a program\n", Programs.Links);
    trace("Start menu: %u shortcuts, %u with a program; desktop: %u shortcuts, %u with a program\n",
          Programs.Links, Programs.Resolved, Desktop.Links, Desktop.Resolved);

    CoUninitialize();
}

START_TEST(shell_windows)
{
    static const WCHAR *const Programs[] = { L"winver.exe", L"charmap.exe", L"regedit.exe" };
    DWORD_PTR Count = 0;
    HWND List;
    UINT Index;

    if (!FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("No shell is running\n");
        return;
    }

    ok(GetShellWindow() != NULL, "The shell shows a taskbar but no desktop\n");
    List = FindDesktopList();
    ok(List != NULL, "The desktop has no icon view\n");
    if (List)
    {
        ok(SendMessageTimeoutW(List, LVM_GETITEMCOUNT, 0, 0, SMTO_ABORTIFHUNG, 5000, &Count) != 0,
           "The desktop icon view does not answer\n");
        ok(Count > 0, "The desktop shows no icon\n");
    }

    CheckFolderWindow();
    for (Index = 0; Index < ARRAYSIZE(Programs); Index++)
        CheckProgramWindow(Programs[Index]);
}

START_TEST(file_dialog)
{
    WCHAR File[MAX_PATH] = L"", WinDir[MAX_PATH];
    OPENFILENAMEW Open = { 0 };
    BOOL Chosen;
    DWORD Error;
    HRESULT Hr;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Hr), "CoInitializeEx returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;

    GetWindowsDirectoryW(WinDir, ARRAYSIZE(WinDir));
    ZeroMemory(&g_Dialog, sizeof(g_Dialog));

    Open.lStructSize = sizeof(Open);
    Open.lpstrFilter = L"All files\0*.*\0";
    Open.lpstrFile = File;
    Open.nMaxFile = ARRAYSIZE(File);
    Open.lpstrInitialDir = WinDir;
    Open.Flags = OFN_EXPLORER | OFN_ENABLEHOOK | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    Open.lpfnHook = DialogHook;

    Chosen = GetOpenFileNameW(&Open);
    Error = CommDlgExtendedError();
    ok(!Chosen && Error == 0, "GetOpenFileNameW returned %d with error %#lx\n", Chosen, Error);
    ok(g_Dialog.Checked, "The dialog never reached its hook\n");
    if (g_Dialog.Checked)
    {
        ok(!lstrcmpiW(g_Dialog.Folder, WinDir), "The dialog shows %ls\n", g_Dialog.Folder);
        ok(g_Dialog.Items > 0, "The dialog lists no file of %ls\n", WinDir);
        ok(g_Dialog.Places > 0, "The Look in list is empty\n");
    }

    CoUninitialize();
}

static HWND g_DialogRenameView;
static BOOL g_DialogRenameEditing, g_DialogRenameSave;

static BOOL CALLBACK FindLabelEdit(HWND Window, LPARAM Parameter)
{
    WCHAR Class[32], Text[32];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, ARRAYSIZE(Class)) &&
        !lstrcmpiW(Class, WC_EDITW) && GetWindowTextW(Window, Text, ARRAYSIZE(Text)) &&
        (!lstrcmpW(Text, L"DialogX") || !lstrcmpW(Text, L"DialogX.txt")))
    {
        *(BOOL *)Parameter = TRUE;
        return FALSE;
    }
    return TRUE;
}

static UINT_PTR CALLBACK DialogRenameHook(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HWND Dialog = GetParent(Window);

    UNREFERENCED_PARAMETER(lParam);
    if (Message == WM_INITDIALOG)
    {
        SetTimer(Window, 1, DIALOG_TICK, NULL);
        return 0;
    }
    if (Message != WM_TIMER || wParam != 1)
        return 0;

    if (!g_Dialog.Ticks++)
        SetWindowTextW(Dialog, g_DialogRenameSave ? L"Save - Right-click DialogX and choose Rename"
                                                 : L"Open - Right-click DialogX and choose Rename");
    if (!g_DialogRenameView)
    {
        IShellBrowser *Browser = (IShellBrowser *)SendMessageW(Dialog, WM_USER + 7, 0, 0);
        IShellView *View = NULL;
        if (Browser && IShellBrowser_QueryActiveShellView(Browser, &View) == S_OK)
        {
            IShellView_GetWindow(View, &g_DialogRenameView);
            IShellView_Release(View);
        }
    }
    if (g_DialogRenameView)
        EnumChildWindows(g_DialogRenameView, FindLabelEdit, (LPARAM)&g_DialogRenameEditing);
    if (g_DialogRenameEditing || g_Dialog.Ticks >= 4 * DIALOG_TICKS)
    {
        KillTimer(Window, 1);
        PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    }
    return 0;
}

static BOOL CreateRenameFixture(WCHAR *Directory, WCHAR *Original, const WCHAR *Name)
{
    WCHAR Temp[MAX_PATH];
    HANDLE Handle;
    DWORD Length = GetTempPathW(ARRAYSIZE(Temp), Temp);

    if (!Length || Length >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"rnt", 0, Directory))
    {
        skip("Cannot reserve a temporary folder\n");
        return FALSE;
    }

    if (!DeleteFileW(Directory) || !CreateDirectoryW(Directory, NULL))
    {
        skip("Cannot create the temporary folder\n");
        return FALSE;
    }

    if (SUCCEEDED(StringCchPrintfW(Original, MAX_PATH, L"%ls\\%ls", Directory, Name)))
    {
        Handle = CreateFileW(Original, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (Handle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(Handle);
            return TRUE;
        }
    }

    skip("Cannot create the temporary file\n");
    RemoveDirectoryW(Directory);
    return FALSE;
}

static void TestDialogRename(BOOL Save)
{
    WCHAR Directory[MAX_PATH], Original[MAX_PATH], File[MAX_PATH] = L"";
    OPENFILENAMEW Open = {0};
    HRESULT Hr;
    BOOL Chosen;
    DWORD Error;

    if (!winetest_interactive)
    {
        skip("Select Rename from the file context menu when running interactively\n");
        return;
    }
    if (!CreateRenameFixture(Directory, Original, L"DialogX.txt"))
        return;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Hr), "CoInitializeEx returned %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        ZeroMemory(&g_Dialog, sizeof(g_Dialog));
        g_DialogRenameEditing = FALSE;
        g_DialogRenameSave = Save;
        g_DialogRenameView = NULL;
        Open.lStructSize = sizeof(Open);
        Open.lpstrFilter = L"Text files\0*.txt\0";
        Open.lpstrFile = File;
        Open.nMaxFile = ARRAYSIZE(File);
        Open.lpstrInitialDir = Directory;
        Open.Flags = OFN_EXPLORER | OFN_ENABLEHOOK | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
        Open.lpfnHook = DialogRenameHook;

        Chosen = Save ? GetSaveFileNameW(&Open) : GetOpenFileNameW(&Open);
        Error = CommDlgExtendedError();
        ok(!Chosen && Error == 0, "The dialog returned %d with error %#lx\n", Chosen, Error);
        ok(g_DialogRenameView != NULL, "The dialog did not show a file view\n");
        ok(g_DialogRenameEditing, "Context-menu Rename did not open the fixture filename edit\n");
        CoUninitialize();
    }

    ok(DeleteFileW(Original), "The original file should still exist after cancelling\n");
    RemoveDirectoryW(Directory);
}

START_TEST(file_dialog_rename)
{
    TestDialogRename(FALSE);
}

START_TEST(file_dialog_save_rename)
{
    TestDialogRename(TRUE);
}

static BOOL PressFolderKey(HWND Window, WORD Key, BOOL Control)
{
    INPUT Events[4] = {0};
    UINT Index = Control ? 1 : 0;
    UINT Count = Control ? 4 : 2;

    if (GetForegroundWindow() != Window)
        return FALSE;

    if (Control)
    {
        Events[0].type = Events[3].type = INPUT_KEYBOARD;
        Events[0].ki.wVk = Events[3].ki.wVk = VK_CONTROL;
        Events[3].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    Events[Index].type = Events[Index + 1].type = INPUT_KEYBOARD;
    Events[Index].ki.wVk = Events[Index + 1].ki.wVk = Key;
    Events[Index + 1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (Key == VK_RIGHT)
    {
        Events[Index].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
        Events[Index + 1].ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    }
    return SendInput(Count, Events, sizeof(Events[0])) == Count;
}

typedef struct _RENAME_WATCH
{
    HWND Window;
    HWND Edit;
    BOOL Changed;
    BOOL Left;
    UINT KnownCount;
    HWND Known[32];
} RENAME_WATCH;

static RENAME_WATCH g_RenameWatch;

static BOOL CALLBACK CollectEditProc(HWND Window, LPARAM Param)
{
    WCHAR Class[32];

    if (GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !lstrcmpiW(Class, WC_EDITW) &&
        g_RenameWatch.KnownCount < ARRAYSIZE(g_RenameWatch.Known))
        g_RenameWatch.Known[g_RenameWatch.KnownCount++] = Window;
    return TRUE;
}

static BOOL IsKnownEdit(HWND Window)
{
    UINT Index;

    for (Index = 0; Index < g_RenameWatch.KnownCount; Index++)
    {
        if (g_RenameWatch.Known[Index] == Window)
            return TRUE;
    }
    return FALSE;
}

static void CALLBACK RenameEventProc(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child,
                                     DWORD Thread, DWORD Time)
{
    WCHAR Class[32];

    if (Event == EVENT_OBJECT_FOCUS)
    {
        if (Window && Window == g_RenameWatch.Edit)
            return;
        if (!g_RenameWatch.Edit && Window && IsChild(g_RenameWatch.Window, Window) && !IsKnownEdit(Window) &&
            GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !lstrcmpiW(Class, WC_EDITW))
            g_RenameWatch.Edit = Window;
        else if (g_RenameWatch.Edit)
            g_RenameWatch.Left = TRUE;
        else
            return;
    }
    else if (Event == EVENT_OBJECT_VALUECHANGE && Window && Window == g_RenameWatch.Edit && Object == OBJID_CLIENT)
    {
        g_RenameWatch.Changed = TRUE;
    }
    else
    {
        return;
    }
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL PumpRenameEvents(const BOOL *Done)
{
    MSG Message;

    while (!*Done && !g_RenameWatch.Left)
    {
        if (GetMessageW(&Message, NULL, 0, 0) <= 0)
            return FALSE;
        DispatchMessageW(&Message);
    }
    return *Done;
}

static BOOL ReadRenameText(WCHAR *Text, UINT Count)
{
    Text[0] = 0;
    return IsWindow(g_RenameWatch.Edit) &&
           SendMessageW(g_RenameWatch.Edit, WM_GETTEXT, Count, (LPARAM)Text) > 0;
}

static BOOL WaitRenameEdit(const WCHAR *BaseName, const WCHAR *FullName)
{
    WCHAR Text[MAX_PATH];
    MSG Message;

    while (!g_RenameWatch.Edit)
    {
        if (GetMessageW(&Message, NULL, 0, 0) <= 0)
            return FALSE;
        DispatchMessageW(&Message);
    }
    if (g_RenameWatch.Left || !ReadRenameText(Text, ARRAYSIZE(Text)))
    {
        trace("Explorer %p edit %p left %d\n", g_RenameWatch.Window, g_RenameWatch.Edit, g_RenameWatch.Left);
        return FALSE;
    }
    if (lstrcmpW(Text, BaseName) && lstrcmpW(Text, FullName))
    {
        trace("Explorer %p edit %p text %ls\n", g_RenameWatch.Window, g_RenameWatch.Edit, Text);
        return FALSE;
    }
    return TRUE;
}

static BOOL WaitRenameChange(const WCHAR *Original, const WCHAR *BaseName, const WCHAR *FullName)
{
    WCHAR Text[MAX_PATH] = L"";

    for (;;)
    {
        g_RenameWatch.Changed = FALSE;
        if (!PumpRenameEvents(&g_RenameWatch.Changed) || !ReadRenameText(Text, ARRAYSIZE(Text)))
        {
            trace("Explorer %p edit %p left %d text %ls\n", g_RenameWatch.Window, g_RenameWatch.Edit,
                  g_RenameWatch.Left, Text);
            return FALSE;
        }
        if (lstrcmpW(Text, Original))
            break;
    }
    if (lstrcmpW(Text, BaseName) && lstrcmpW(Text, FullName))
    {
        trace("Explorer %p edit %p text %ls\n", g_RenameWatch.Window, g_RenameWatch.Edit, Text);
        return FALSE;
    }
    return TRUE;
}

START_TEST(shell_rename_backspace)
{
    WCHAR Directory[MAX_PATH], Original[MAX_PATH];
    HWND Known[64], Window = NULL;
    WINDOW_SEARCH Search = {0};
    PIDLIST_ABSOLUTE Folder = NULL, File = NULL;
    PCUITEMID_CHILD Item;
    HRESULT Hr;
    BOOL Ready, Sent;
    HWINEVENTHOOK Hook;
    DWORD Thread, ProcessId = 0;

    if (!CreateRenameFixture(Directory, Original, L"LabelX.txt"))
        return;

    Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(Hr), "CoInitializeEx returned %#lx\n", Hr);
    if (FAILED(Hr))
        goto clean;

    Folder = ILCreateFromPathW(Directory);
    File = ILCreateFromPathW(Original);
    ok(Folder && File, "Cannot identify the temporary file and folder\n");
    if (!Folder || !File)
        goto release;

    Search.Class = L"CabinetWClass";
    Search.Collected = Known;
    Search.CollectedMax = ARRAYSIZE(Known);
    EnumWindows(SearchWindowProc, (LPARAM)&Search);
    Search.Collected = NULL;
    Search.Known = Known;
    Search.KnownCount = Search.CollectedCount;

    Item = ILFindLastID(File);
    Hr = SHOpenFolderAndSelectItems(Folder, 1, &Item, 0);
    ok(SUCCEEDED(Hr), "Opening Explorer with a selected file returned %#lx\n", Hr);
    if (FAILED(Hr))
        goto release;

    Window = WaitWindow(&Search, NULL);
    ok(Window != NULL, "The fixture folder did not open in a new window\n");
    if (!Window)
        goto release;

    ZeroMemory(&g_RenameWatch, sizeof(g_RenameWatch));
    g_RenameWatch.Window = Window;
    EnumChildWindows(Window, CollectEditProc, 0);
    Thread = GetWindowThreadProcessId(Window, &ProcessId);
    Hook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_VALUECHANGE, NULL, RenameEventProc, ProcessId, Thread,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    if (Hook)
    {
        SetForegroundWindow(Window);
        Sent = PressFolderKey(Window, 'A', TRUE) && PressFolderKey(Window, VK_F2, FALSE);
        ok(Sent, "Could not select the file and send F2 to the foreground Explorer window\n");
        Ready = Sent && WaitRenameEdit(L"LabelX", L"LabelX.txt");
        ok(Ready, "The selected file did not show its original filename in the edit\n");
        if (Ready)
        {
            WCHAR Before[MAX_PATH];

            Sent = ReadRenameText(Before, ARRAYSIZE(Before)) &&
                   PressFolderKey(Window, VK_RIGHT, FALSE) && PressFolderKey(Window, VK_BACK, FALSE);
            ok(Sent && WaitRenameChange(Before, L"Label", L"Label.txt"),
               "Backspace did not remove X from the active filename edit\n");
            PressFolderKey(Window, VK_ESCAPE, FALSE);
        }
        UnhookWinEvent(Hook);
    }

release:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    ILFree(File);
    ILFree(Folder);
    CoUninitialize();
clean:
    ok(DeleteFileW(Original), "The file should still exist after cancelling the edit\n");
    RemoveDirectoryW(Directory);
}

static BOOL CALLBACK FindFolderListProc(HWND Child, LPARAM Param)
{
    WCHAR Class[32];
    HWND Parent = GetParent(Child);

    if (!GetClassNameW(Child, Class, ARRAYSIZE(Class)) || lstrcmpW(Class, L"SysListView32"))
        return TRUE;
    if (!Parent || !GetClassNameW(Parent, Class, ARRAYSIZE(Class)) || lstrcmpW(Class, L"SHELLDLL_DefView"))
        return TRUE;
    *(HWND *)Param = Child;
    return FALSE;
}

START_TEST(shell_open_select)
{
    WCHAR Directory[MAX_PATH], First[MAX_PATH], Second[MAX_PATH];
    HWND Known[64], Window = NULL, List = NULL;
    WINDOW_SEARCH Search = {0};
    PIDLIST_ABSOLUTE Folder = NULL, File = NULL;
    PCUITEMID_CHILD Item;
    HANDLE Handle = INVALID_HANDLE_VALUE;
    HRESULT Hr;

    if (!CreateRenameFixture(Directory, First, L"OpenSelectA.txt"))
        return;
    if (SUCCEEDED(StringCchPrintfW(Second, ARRAYSIZE(Second), L"%ls\\OpenSelectB.txt", Directory)))
        Handle = CreateFileW(Second, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Cannot create the second file, error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(Handle);
        Hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        ok(SUCCEEDED(Hr), "CoInitializeEx returned %#lx\n", Hr);
        Folder = ILCreateFromPathW(Directory);
        File = ILCreateFromPathW(Second);
        ok(Folder && File, "Cannot identify the temporary files and folder\n");
        if (SUCCEEDED(Hr) && Folder && File)
        {
            Search.Class = L"CabinetWClass";
            Search.Collected = Known;
            Search.CollectedMax = ARRAYSIZE(Known);
            EnumWindows(SearchWindowProc, (LPARAM)&Search);
            Search.Collected = NULL;
            Search.Known = Known;
            Search.KnownCount = Search.CollectedCount;

            Item = ILFindLastID(File);
            Hr = SHOpenFolderAndSelectItems(Folder, 1, &Item, 0);
            ok(SUCCEEDED(Hr), "Opening Explorer with a selected file returned %#lx\n", Hr);
            if (SUCCEEDED(Hr))
                Window = WaitWindow(&Search, NULL);
            ok(Window != NULL, "The fixture folder did not open in a new window\n");
            if (Window)
                EnumChildWindows(Window, FindFolderListProc, (LPARAM)&List);
            ok(Window == NULL || List != NULL, "The folder window has no item view\n");
            if (List)
            {
                ok(SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) == 2, "The folder view does not list both files\n");
                ok(SendMessageW(List, LVM_GETSELECTEDCOUNT, 0, 0) == 1, "The folder view does not select one item\n");
                ok(SendMessageW(List, LVM_GETNEXTITEM, -1, LVNI_SELECTED) == 1,
                   "The folder view did not select the requested file\n");
                ok(SendMessageW(List, LVM_GETNEXTITEM, -1, LVNI_FOCUSED) == 1,
                   "The folder view did not focus the requested file\n");
            }
            if (Window)
                PostMessageW(Window, WM_CLOSE, 0, 0);
        }
        ILFree(File);
        ILFree(Folder);
        if (SUCCEEDED(Hr))
            CoUninitialize();
        ok(DeleteFileW(Second), "Cannot delete the second file, error %lu\n", GetLastError());
    }
    ok(DeleteFileW(First), "Cannot delete the first file, error %lu\n", GetLastError());
    RemoveDirectoryW(Directory);
}

static BOOL PressExplorerKey(HWND Window, WORD Key, WORD Modifier)
{
    INPUT Inputs[4] = {0};
    UINT Count = Modifier ? 4 : 2;
    UINT Index = Modifier ? 1 : 0;

    if (GetForegroundWindow() != Window)
        return FALSE;

    if (Modifier)
    {
        Inputs[0].type = Inputs[3].type = INPUT_KEYBOARD;
        Inputs[0].ki.wVk = Inputs[3].ki.wVk = Modifier;
        Inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    Inputs[Index].type = Inputs[Index + 1].type = INPUT_KEYBOARD;
    Inputs[Index].ki.wVk = Inputs[Index + 1].ki.wVk = Key;
    Inputs[Index + 1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (Key == VK_LEFT || Key == VK_UP)
    {
        Inputs[Index].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
        Inputs[Index + 1].ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    }
    return SendInput(Count, Inputs, sizeof(Inputs[0])) == Count;
}

static HWND OpenPasteFolder(const WCHAR *Path)
{
    WINDOW_SEARCH Search = {0};

    if ((INT_PTR)ShellExecuteW(NULL, L"open", Path, NULL, NULL, SW_SHOWNORMAL) <= 32)
        return NULL;
    Search.Class = L"CabinetWClass";
    Search.Title = PathFindFileNameW(Path);
    return WaitWindow(&Search, NULL);
}

static HRESULT GetShellFileData(HWND Owner, const WCHAR *Path, IDataObject **Data)
{
    PIDLIST_ABSOLUTE Pidl = NULL;
    PCUITEMID_CHILD Child;
    IShellFolder *Parent = NULL;
    HRESULT Hr;

    Hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    if (SUCCEEDED(Hr))
        Hr = SHBindToParent(Pidl, &IID_IShellFolder, (void **)&Parent, &Child);
    if (SUCCEEDED(Hr))
        Hr = IShellFolder_GetUIObjectOf(Parent, Owner, 1, &Child, &IID_IDataObject, NULL, (void **)Data);
    if (Parent) IShellFolder_Release(Parent);
    ILFree(Pidl);
    return Hr;
}

static HRESULT PutPasteClipboard(HWND Owner, const WCHAR *Path)
{
    IDataObject *Data = NULL;
    UINT Formats[] = {CF_HDROP, RegisterClipboardFormat(CFSTR_SHELLIDLIST),
                      RegisterClipboardFormat(CFSTR_PREFERREDDROPEFFECT)};
    HGLOBAL Handles[ARRAYSIZE(Formats)] = {NULL};
    FORMATETC Format = {0, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    DWORD *Effect;
    HRESULT Hr;
    UINT Index;

    Hr = GetShellFileData(Owner, Path, &Data);
    for (Index = 0; SUCCEEDED(Hr) && Index < 2; Index++)
    {
        STGMEDIUM Medium;
        Format.cfFormat = Formats[Index];
        Hr = IDataObject_GetData(Data, &Format, &Medium);
        if (SUCCEEDED(Hr))
        {
            Handles[Index] = OleDuplicateData(Medium.hGlobal, Format.cfFormat, GMEM_MOVEABLE);
            ReleaseStgMedium(&Medium);
            if (!Handles[Index]) Hr = E_OUTOFMEMORY;
        }
    }
    if (Data) IDataObject_Release(Data);
    if (FAILED(Hr)) goto done;

    Handles[2] = GlobalAlloc(GMEM_MOVEABLE, sizeof(*Effect));
    Effect = Handles[2] ? GlobalLock(Handles[2]) : NULL;
    if (!Effect)
    {
        Hr = E_OUTOFMEMORY;
        goto done;
    }
    *Effect = DROPEFFECT_COPY;
    GlobalUnlock(Handles[2]);

    if (!OpenClipboard(Owner))
    {
        Hr = CLIPBRD_E_CANT_OPEN;
        goto done;
    }
    if (CountClipboardFormats())
        Hr = S_FALSE;
    else if (!EmptyClipboard())
        Hr = CLIPBRD_E_CANT_EMPTY;
    else
    {
        for (Index = 0; Index < ARRAYSIZE(Formats); Index++)
        {
            if (!SetClipboardData(Formats[Index], Handles[Index]))
            {
                Hr = CLIPBRD_E_CANT_SET;
                EmptyClipboard();
                break;
            }
            Handles[Index] = NULL;
        }
    }
    CloseClipboard();
done:
    for (Index = 0; Index < ARRAYSIZE(Handles); Index++)
        if (Handles[Index]) GlobalFree(Handles[Index]);
    return Hr;
}

static BOOL ClickInPasteWindow(HWND Window, POINT Point)
{
    POINT Original;
    INPUT Click[2] = {0};
    BOOL Sent;

    if (GetAncestor(WindowFromPoint(Point), GA_ROOT) != Window || !GetCursorPos(&Original) ||
        !SetCursorPos(Point.x, Point.y))
        return FALSE;

    Click[0].type = Click[1].type = INPUT_MOUSE;
    Click[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Click[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    Sent = SendInput(ARRAYSIZE(Click), Click, sizeof(Click[0])) == ARRAYSIZE(Click);
    Sleep(100);
    SetCursorPos(Original.x, Original.y);
    return Sent && GetForegroundWindow() == Window;
}

static BOOL ActivatePasteWindow(HWND Window)
{
    POINT Title;
    RECT Bounds;

    if (GetForegroundWindow() == Window)
        return TRUE;
    if (SetForegroundWindow(Window))
    {
        Sleep(50);
        if (GetForegroundWindow() == Window)
            return TRUE;
    }
    if (!GetWindowRect(Window, &Bounds))
        return FALSE;

    Title.x = Bounds.left + 120;
    Title.y = Bounds.top + 24;
    return ClickInPasteWindow(Window, Title);
}

static BOOL FocusPasteList(HWND Window)
{
    POINT ListArea;
    RECT Bounds;

    if (!GetWindowRect(Window, &Bounds))
        return FALSE;
    ListArea.x = Bounds.left + (Bounds.right - Bounds.left) * 2 / 3;
    ListArea.y = Bounds.top + (Bounds.bottom - Bounds.top) * 2 / 3;
    return ClickInPasteWindow(Window, ListArea);
}

static BOOL WaitForParentTitle(HWND Window, const WCHAR *Parent, const WCHAR *Destination)
{
    DWORD Start = GetTickCount();
    PCWSTR ParentName = PathFindFileNameW(Parent);
    PCWSTR DestinationName = PathFindFileNameW(Destination);
    WCHAR Title[MAX_PATH] = {0};

    do
    {
        if (GetWindowTextW(Window, Title, ARRAYSIZE(Title)) &&
            StrStrIW(Title, ParentName) && !StrStrIW(Title, DestinationName))
            return TRUE;
        Sleep(15);
    } while (GetTickCount() - Start < 2000);
    return FALSE;
}

START_TEST(shell_clipboard_paste)
{
    static const char Content[] = "clipboard paste";
    WCHAR Temp[MAX_PATH], Root[MAX_PATH + 1] = {0}, Source[MAX_PATH], FileName[MAX_PATH];
    WCHAR Target[MAX_PATH], Copied[MAX_PATH];
    char Actual[sizeof(Content)];
    DWORD TempSize, Started, Bytes;
    HRESULT Hr;
    HWND ClipboardOwner = NULL, TargetWindow = NULL;
    HANDLE File = INVALID_HANDLE_VALUE, Oplock = INVALID_HANDLE_VALUE;
    OVERLAPPED Break = {0};
    BOOL Requested = FALSE, Sent = FALSE, CopiedFile = FALSE;
    SHFILEOPSTRUCTW Cleanup = {0};

    if (!winetest_interactive)
    {
        skip("The clipboard paste test needs interactive Explorer\n");
        return;
    }
    Hr = OleInitialize(NULL);
    ok(SUCCEEDED(Hr), "OleInitialize returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;

    TempSize = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!TempSize || TempSize >= ARRAYSIZE(Temp) - 60 ||
        !GetTempFileNameW(Temp, L"LCP", 0, Root) || !DeleteFileW(Root) || !CreateDirectoryW(Root, NULL))
    {
        ok(FALSE, "Could not create the paste fixture directory, error %lu\n", GetLastError());
        OleUninitialize();
        return;
    }
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%ls\\%ls-Target", Root, PathFindFileNameW(Root));
    PathCombineW(Source, Root, L"Payload");
    PathCombineW(FileName, Source, L"file.txt");
    PathCombineW(Copied, Target, L"Payload\\file.txt");
    if (!CreateDirectoryW(Source, NULL) || !CreateDirectoryW(Target, NULL))
    {
        ok(FALSE, "Could not create the paste folders, error %lu\n", GetLastError());
        goto done;
    }
    File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE || !WriteFile(File, Content, sizeof(Content), &Bytes, NULL) ||
        Bytes != sizeof(Content))
    {
        ok(FALSE, "Could not write the source file, error %lu\n", GetLastError());
        goto done;
    }
    CloseHandle(File);
    File = INVALID_HANDLE_VALUE;

    ClipboardOwner = CreateWindowExW(0, L"Static", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    Hr = ClipboardOwner ? PutPasteClipboard(ClipboardOwner, Source) : E_FAIL;
    if (Hr == S_FALSE)
    {
        skip("The clipboard is already in use\n");
        goto done;
    }
    ok(Hr == S_OK, "Could not put the source folder on the clipboard, hr %#lx\n", Hr);
    if (Hr != S_OK)
        goto done;
    TargetWindow = OpenPasteFolder(Target);
    if (!TargetWindow || !ActivatePasteWindow(TargetWindow) || !FocusPasteList(TargetWindow))
    {
        ok(FALSE, "Could not focus the destination view, window %p, foreground %p\n",
           TargetWindow, GetForegroundWindow());
        goto done;
    }
    Oplock = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    Break.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Oplock != INVALID_HANDLE_VALUE && Break.hEvent)
        Requested = !DeviceIoControl(Oplock, FSCTL_REQUEST_OPLOCK_LEVEL_1, NULL, 0, NULL, 0, &Bytes, &Break) &&
                    GetLastError() == ERROR_IO_PENDING;
    ok(Requested, "Could not arm the source file oplock, error %lu\n", GetLastError());
    if (!Requested)
        goto done;

    Sent = PressExplorerKey(TargetWindow, 'V', VK_CONTROL);
    ok(Sent, "Could not paste into the foreground destination\n");
    if (Sent)
    {
        DWORD Wait = WaitForSingleObject(Break.hEvent, 5000);
        BOOL Broken = Wait == WAIT_OBJECT_0 && GetOverlappedResult(Oplock, &Break, &Bytes, FALSE);
        ok(Broken, "The file copy did not break the source oplock, wait %#lx, error %lu\n", Wait, GetLastError());
        if (Broken)
        {
            BOOL Responded = ActivatePasteWindow(TargetWindow) && PressExplorerKey(TargetWindow, VK_UP, VK_MENU) &&
                             WaitForParentTitle(TargetWindow, Root, Target);
            ok(Responded, "The destination did not navigate while its file copy was waiting\n");
        }
    }

    CancelIo(Oplock);
    GetOverlappedResult(Oplock, &Break, &Bytes, TRUE);
    CloseHandle(Oplock);
    Oplock = INVALID_HANDLE_VALUE;
    if (Sent)
    {
        Started = GetTickCount();
        do
        {
            File = CreateFileW(Copied, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            if (File != INVALID_HANDLE_VALUE)
            {
                CopiedFile = ReadFile(File, Actual, sizeof(Actual), &Bytes, NULL) &&
                             Bytes == sizeof(Actual) && !memcmp(Content, Actual, sizeof(Content));
                CloseHandle(File);
                File = INVALID_HANDLE_VALUE;
            }
            if (!CopiedFile) Sleep(25);
        } while (!CopiedFile && GetTickCount() - Started < 5000);
        ok(CopiedFile, "The destination file was absent or changed after releasing the oplock\n");
    }

done:
    if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
    if (Oplock != INVALID_HANDLE_VALUE) CloseHandle(Oplock);
    if (Break.hEvent) CloseHandle(Break.hEvent);
    if (ClipboardOwner)
    {
        if (OpenClipboard(ClipboardOwner))
        {
            if (GetClipboardOwner() == ClipboardOwner)
                EmptyClipboard();
            CloseClipboard();
        }
        DestroyWindow(ClipboardOwner);
    }
    if (TargetWindow)
        PostMessageW(TargetWindow, WM_CLOSE, 0, 0);
    if (!Sent || CopiedFile)
    {
        Cleanup.wFunc = FO_DELETE;
        Cleanup.pFrom = Root;
        Cleanup.fFlags = FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI;
        SHFileOperationW(&Cleanup);
    }
    OleUninitialize();
}

static HRESULT PutAnsiPasteClipboard(HWND Owner, const WCHAR *Path)
{
    char Name[MAX_PATH];
    WCHAR RoundTrip[MAX_PATH];
    int Bytes = WideCharToMultiByte(CP_ACP, 0, Path, -1, Name, sizeof(Name), NULL, NULL);
    if (!Bytes || !MultiByteToWideChar(CP_ACP, 0, Name, Bytes, RoundTrip, ARRAYSIZE(RoundTrip)) ||
        lstrcmpW(RoundTrip, Path))
        return HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION);
    HGLOBAL Handle = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + Bytes + 1);
    DROPFILES *Drop = Handle ? GlobalLock(Handle) : NULL;
    if (!Drop)
    {
        GlobalFree(Handle);
        return E_OUTOFMEMORY;
    }
    Drop->pFiles = sizeof(*Drop);
    CopyMemory(Drop + 1, Name, Bytes);
    GlobalUnlock(Handle);
    if (!OpenClipboard(Owner))
    {
        GlobalFree(Handle);
        return CLIPBRD_E_CANT_OPEN;
    }
    HRESULT Hr = E_FAIL;
    if (EmptyClipboard() && SetClipboardData(CF_HDROP, Handle))
    {
        Handle = NULL;
        HGLOBAL Preferred = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        DWORD *Effect = Preferred ? GlobalLock(Preferred) : NULL;
        if (Effect)
        {
            *Effect = DROPEFFECT_COPY;
            GlobalUnlock(Preferred);
            if (SetClipboardData(RegisterClipboardFormat(CFSTR_PREFERREDDROPEFFECT), Preferred))
            {
                Preferred = NULL;
                Hr = S_OK;
            }
        }
        GlobalFree(Preferred);
    }
    CloseClipboard();
    GlobalFree(Handle);
    return Hr;
}

static HRESULT InvokePasteAndExit(const WCHAR *Root, BOOL Ansi)
{
    WCHAR Source[MAX_PATH], Target[MAX_PATH], Name[32];
    PIDLIST_ABSOLUTE Pidl;
    PCUITEMID_CHILD Child;
    IShellFolder *Parent, *Folder, *Desktop;
    IShellView *View;
    IContextMenu *Menu;
    IObjectWithSite *Site;
    CMINVOKECOMMANDINFO Command = {sizeof(Command)};
    HWINSTA Station;
    HDESK Desk;
    HMENU Popup;
    HWND Window;
    HRESULT Hr;

    if (!PathCombineW(Source, Root, L"Payload") || !PathCombineW(Target, Root, L"Target"))
        return E_FAIL;
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"Paste-%lu", GetCurrentProcessId());
    Station = CreateWindowStationW(Name, 0, WINSTA_ALL_ACCESS, NULL);
    if (!Station || !SetProcessWindowStation(Station))
        return HRESULT_FROM_WIN32(GetLastError());
    Desk = CreateDesktopW(L"Default", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!Desk || !SetThreadDesktop(Desk))
        return HRESULT_FROM_WIN32(GetLastError());

    Hr = OleInitialize(NULL);
    if (FAILED(Hr)) return Hr;
    Window = CreateWindowExW(0, L"Static", L"Paste", WS_POPUP, 0, 0, 20, 20, NULL, NULL, NULL, NULL);
    Popup = CreatePopupMenu();
    if (!Window || !Popup) return E_FAIL;
    Hr = Ansi ? PutAnsiPasteClipboard(Window, Source) : PutPasteClipboard(Window, Source);
    if (Hr != S_OK) return FAILED(Hr) ? Hr : E_UNEXPECTED;

    Hr = SHParseDisplayName(Target, NULL, &Pidl, 0, NULL);
    if (FAILED(Hr)) return Hr;
    Hr = SHGetDesktopFolder(&Desktop);
    if (FAILED(Hr)) return Hr;
    Hr = IShellFolder_BindToObject(Desktop, Pidl, NULL, &IID_IShellFolder, (void **)&Folder);
    if (FAILED(Hr)) return Hr;
    Hr = SHBindToParent(Pidl, &IID_IShellFolder, (void **)&Parent, &Child);
    if (FAILED(Hr)) return Hr;
    Hr = IShellFolder_GetUIObjectOf(Parent, Window, 1, &Child, &IID_IContextMenu, NULL, (void **)&Menu);
    if (FAILED(Hr)) return Hr;
    Hr = IContextMenu_QueryInterface(Menu, &IID_IObjectWithSite, (void **)&Site);
    if (FAILED(Hr)) return Hr;
    Hr = IShellFolder_CreateViewObject(Folder, Window, &IID_IShellView, (void **)&View);
    if (FAILED(Hr)) return Hr;
    Hr = IObjectWithSite_SetSite(Site, (IUnknown *)View);
    if (FAILED(Hr)) return Hr;
    Hr = IContextMenu_QueryContextMenu(Menu, Popup, 0, 1, 0x7fff, CMF_NORMAL);
    if (FAILED(Hr)) return Hr;
    Command.lpVerb = "paste";
    Command.hwnd = Window;
    Command.nShow = SW_SHOWNORMAL;
    return IContextMenu_InvokeCommand(Menu, &Command);
}

/* The caller may take long on a slow machine; it is waited for in slices that report progress, and only a hang ends it */
static BOOL RunPasteCaller(const char *Role, DWORD *ExitCode)
{
    char Path[MAX_PATH], Command[MAX_PATH + 128];
    STARTUPINFOA Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    DWORD Wait = WAIT_TIMEOUT;
    int Slice;

    *ExitCode = ~0u;
    if (!GetModuleFileNameA(NULL, Path, sizeof(Path)) ||
        FAILED(StringCchPrintfA(Command, ARRAYSIZE(Command), "\"%s\" shell_paste_lifetime %s", Path, Role)))
        return FALSE;
    fflush(stdout);
    if (!CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        *ExitCode = GetLastError();
        return FALSE;
    }
    for (Slice = 0; Slice < 12 && Wait == WAIT_TIMEOUT; Slice++)
    {
        Wait = WaitForSingleObject(Process.hProcess, 10000);
        if (Wait == WAIT_TIMEOUT)
            trace("The paste caller is still running\n");
    }
    if (Wait == WAIT_OBJECT_0)
    {
        GetExitCodeProcess(Process.hProcess, ExitCode);
    }
    else
    {
        TerminateProcess(Process.hProcess, WAIT_TIMEOUT);
        WaitForSingleObject(Process.hProcess, 10000);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Wait == WAIT_OBJECT_0;
}

static void CheckPasteLifetime(const WCHAR *Temp, BOOL Ansi)
{
    WCHAR Root[MAX_PATH + 1] = {0}, Source[MAX_PATH], Target[MAX_PATH], Path[MAX_PATH];
    DWORD ExitCode, Value, Bytes;
    char Role[64];
    UINT Index;
    HANDLE File;
    BOOL Ready = FALSE, Complete;
    SHFILEOPSTRUCTW Cleanup = {0};
    const char *Format = Ansi ? "ANSI CF_HDROP" : "shell ID list";

    if (!GetTempFileNameW(Temp, L"LPL", 0, Root) || !DeleteFileW(Root) || !CreateDirectoryW(Root, NULL))
    {
        skip("Could not create the private paste fixture\n");
        return;
    }
    if (!PathCombineW(Source, Root, L"Payload") || !PathCombineW(Target, Root, L"Target") ||
        !CreateDirectoryW(Source, NULL) || !CreateDirectoryW(Target, NULL))
        goto done;
    for (Index = 0; Index < 128; Index++)
    {
        if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\F%u", Source, Index)))
            goto done;
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE) goto done;
        Value = Index;
        Complete = WriteFile(File, &Value, sizeof(Value), &Bytes, NULL) && Bytes == sizeof(Value);
        CloseHandle(File);
        if (!Complete) goto done;
    }
    Ready = TRUE;
    StringCchPrintfA(Role, ARRAYSIZE(Role), "%s %ls", Ansi ? "ansi" : "invoke", PathFindFileNameW(Root));
    if (!RunPasteCaller(Role, &ExitCode))
    {
        ok(FALSE, "The %s paste caller hung or did not start (%#lx)\n", Format, ExitCode);
        goto done;
    }
    if (FAILED((HRESULT)ExitCode))
    {
        if (Ansi && ExitCode == (DWORD)HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION))
            skip("The temporary path cannot be represented in the ANSI code page\n");
        else
            ok(FALSE, "The %s paste caller returned %#lx\n", Format, ExitCode);
        goto done;
    }

    /* The copy belongs to the invoking process, so it is complete once that process is gone */
    for (Index = 0; Index < 128; Index++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\Payload\\F%u", Target, Index);
        File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE) break;
        Complete = ReadFile(File, &Value, sizeof(Value), &Bytes, NULL) && Bytes == sizeof(Value) && Value == Index;
        CloseHandle(File);
        if (!Complete) break;
    }
    ok(Index == 128, "%s file %u was absent or incomplete after the invoking process exited\n", Format, Index);

done:
    if (!Ready) skip("Could not populate the paste fixture\n");
    Cleanup.wFunc = FO_DELETE;
    Cleanup.pFrom = Root;
    Cleanup.fFlags = FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI;
    SHFileOperationW(&Cleanup);
}

START_TEST(shell_paste_lifetime)
{
    WCHAR Temp[MAX_PATH], Root[MAX_PATH];
    DWORD TempLength = GetTempPathW(ARRAYSIZE(Temp), Temp);
    char **Arguments;
    int ArgumentCount = winetest_get_mainargs(&Arguments);

    if (!TempLength || TempLength >= MAX_PATH - 48)
    {
        skip("No temporary directory for the paste fixture\n");
        return;
    }
    if ((AppSmokeIsRole("invoke") || AppSmokeIsRole("ansi")) && ArgumentCount == 4)
    {
        if (FAILED(StringCchPrintfW(Root, ARRAYSIZE(Root), L"%ls%hs", Temp, Arguments[3])))
            ExitProcess(E_FAIL);
        ExitProcess(InvokePasteAndExit(Root, AppSmokeIsRole("ansi")));
    }

    CheckPasteLifetime(Temp, FALSE);
    CheckPasteLifetime(Temp, TRUE);
}

#define DRAG_CAPTURE_WIDTH 192
#define DRAG_CAPTURE_HEIGHT 144

static BOOL CaptureDragArea(POINT Point, DWORD *Pixels)
{
    HDC Screen = GetDC(NULL);
    HDC Memory;
    HBITMAP Bitmap, OldBitmap;
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), DRAG_CAPTURE_WIDTH, -DRAG_CAPTURE_HEIGHT,
                        1, 32, BI_RGB}};
    DWORD *Bits;
    BOOL Captured = FALSE;

    if (!Screen)
        return FALSE;

    Memory = CreateCompatibleDC(Screen);
    if (Memory)
    {
        Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
        if (Bitmap)
        {
            OldBitmap = SelectObject(Memory, Bitmap);
            Captured = OldBitmap && BitBlt(Memory, 0, 0, DRAG_CAPTURE_WIDTH, DRAG_CAPTURE_HEIGHT,
                              Screen, Point.x - DRAG_CAPTURE_WIDTH / 2,
                              Point.y - DRAG_CAPTURE_HEIGHT / 2, SRCCOPY | CAPTUREBLT);
            if (Captured)
            {
                GdiFlush();
                memcpy(Pixels, Bits, sizeof(*Pixels) * DRAG_CAPTURE_WIDTH * DRAG_CAPTURE_HEIGHT);
            }
            if (OldBitmap)
                SelectObject(Memory, OldBitmap);
            DeleteObject(Bitmap);
        }
        DeleteDC(Memory);
    }
    ReleaseDC(NULL, Screen);
    return Captured;
}

static BOOL CheckDragPixels(POINT Origin, DWORD *Pixels, BOOL Visible, const char *Phase)
{
    static const POINT Samples[] = {{20,20}, {32,32}, {5,5}, {58,51}};
    const COLORREF Background = RGB(29,91,157);
    POINT Center = {Origin.x + DRAG_CAPTURE_WIDTH / 2, Origin.y + DRAG_CAPTURE_HEIGHT / 2};
    COLORREF Colors[ARRAYSIZE(Samples)] = {0};
    DWORD Started = GetTickCount();
    BOOL Captured, Foreground = FALSE, Clear = FALSE;

    do
    {
        AppSmokePumpMessages();
        Captured = CaptureDragArea(Center, Pixels);
        if (Captured)
        {
            for (UINT i = 0; i < ARRAYSIZE(Samples); ++i)
            {
                DWORD Pixel = Pixels[Samples[i].y * DRAG_CAPTURE_WIDTH + Samples[i].x];
                Colors[i] = RGB((Pixel >> 16) & 255, (Pixel >> 8) & 255, Pixel & 255);
            }
            /* The shell may blend the red foreground into the blue background. */
            Foreground = Visible ? GetRValue(Colors[0]) > GetBValue(Colors[0]) + 20 &&
                                   GetRValue(Colors[0]) >= GetRValue(Background) + 60 :
                                   Colors[0] == Background;
            Clear = Colors[1] == Background && Colors[2] == Background && Colors[3] == Background;
            if (Foreground && Clear)
                break;
        }
        Sleep(25);
    } while (GetTickCount() - Started < 1500);
    ok(Captured && Foreground, "%s: foreground %#lx, expected %s\n", Phase, Colors[0],
       Visible ? "red drag image" : "restored background");
    ok(Captured && Clear, "%s: hole %#lx, corners %#lx and %#lx, expected %#lx\n",
       Phase, Colors[1], Colors[2], Colors[3], Background);
    return Captured && Foreground && Clear;
}

START_TEST(shell_drag_pixels)
{
    enum { Side = 64 };
    WNDCLASSW Class = {0};
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), Side, -Side, 1, 32, BI_RGB}};
    SHDRAGIMAGE Image = {{Side, Side}, {0, 0}, NULL, RGB(255,0,255)};
    HWND Window = NULL;
    ATOM Atom = 0;
    IDragSourceHelper *Source = NULL;
    IDropTargetHelper *Target = NULL;
    IDataObject *Data = NULL;
    DWORD *Pixels = NULL, *Bits;
    WCHAR Path[MAX_PATH];
    POINT Origin = {36,36}, Moved;
    BOOL Entered = FALSE;
    HRESULT Hr;

    if (!winetest_interactive)
    {
        skip("Drag pixel sampling needs an interactive desktop\n");
        return;
    }
    Hr = OleInitialize(NULL);
    ok(SUCCEEDED(Hr), "OleInitialize returned %#lx\n", Hr);
    if (FAILED(Hr)) return;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"AppSmokeDragBackground";
    Class.hbrBackground = CreateSolidBrush(RGB(29,91,157));
    if (Class.hbrBackground)
        Atom = RegisterClassW(&Class);
    if (Atom)
        Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, Class.lpszClassName, NULL,
                                 WS_POPUP | WS_VISIBLE, 60, 60, 260, 200, NULL, NULL, Class.hInstance, NULL);
    Pixels = HeapAlloc(GetProcessHeap(), 0, DRAG_CAPTURE_WIDTH * DRAG_CAPTURE_HEIGHT * sizeof(*Pixels));
    ok(Window && Pixels, "Could not create drag background or capture buffer\n");
    if (!Window || !Pixels) goto done;
    UpdateWindow(Window);
    BOOL Located = ClientToScreen(Window, &Origin);
    ok(Located, "Could not locate drag background\n");
    if (!Located || !CheckDragPixels(Origin, Pixels, FALSE, "Before drag")) goto done;

    DWORD Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Hr = Length && Length < ARRAYSIZE(Path) ? GetShellFileData(Window, Path, &Data) : E_FAIL;
    if (SUCCEEDED(Hr))
        Hr = CoCreateInstance(&CLSID_DragDropHelper, NULL, CLSCTX_INPROC_SERVER, &IID_IDragSourceHelper, (void **)&Source);
    if (SUCCEEDED(Hr))
        Hr = CoCreateInstance(&CLSID_DragDropHelper, NULL, CLSCTX_INPROC_SERVER, &IID_IDropTargetHelper, (void **)&Target);
    ok(SUCCEEDED(Hr), "Could not create shell drag helpers or file data object, hr %#lx\n", Hr);
    if (FAILED(Hr)) goto done;
    Image.hbmpDragImage = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Image.hbmpDragImage != NULL, "Could not create drag bitmap\n");
    if (!Image.hbmpDragImage) goto done;
    for (int y = 0; y < Side; ++y)
        for (int x = 0; x < Side; ++x)
        {
            BOOL Box = x >= 14 && y >= 12 && x < 50 && y < 50;
            BOOL Hole = x >= 26 && y >= 25 && x < 38 && y < 39;
            Bits[y * Side + x] = Box && !Hole ? 0xffe23427 : 0x00ff00ff;
        }
    Hr = IDragSourceHelper_InitializeFromBitmap(Source, &Image, Data);
    ok(SUCCEEDED(Hr), "InitializeFromBitmap returned %#lx\n", Hr);
    if (FAILED(Hr)) goto done;
    Image.hbmpDragImage = NULL;

    Moved = Origin;
    Moved.x += Side + 8;
    for (UINT Pass = 0; Pass < 2; ++Pass)
    {
        Hr = IDropTargetHelper_DragEnter(Target, Window, Data, &Origin, DROPEFFECT_COPY);
        ok(SUCCEEDED(Hr), "DragEnter returned %#lx\n", Hr);
        if (FAILED(Hr)) break;
        Entered = TRUE;
        CheckDragPixels(Origin, Pixels, TRUE, "After DragEnter");
        Hr = IDropTargetHelper_DragOver(Target, &Moved, DROPEFFECT_COPY);
        ok(SUCCEEDED(Hr), "DragOver returned %#lx\n", Hr);
        CheckDragPixels(Origin, Pixels, FALSE, "Previous drag position");
        CheckDragPixels(Moved, Pixels, TRUE, Pass ? "Before Drop" : "Before DragLeave");
        Hr = Pass ? IDropTargetHelper_Drop(Target, Data, &Moved, DROPEFFECT_COPY) : IDropTargetHelper_DragLeave(Target);
        ok(SUCCEEDED(Hr), "%s returned %#lx\n", Pass ? "Drop" : "DragLeave", Hr);
        if (FAILED(Hr)) break;
        Entered = FALSE;
        CheckDragPixels(Moved, Pixels, FALSE, Pass ? "After Drop" : "After DragLeave");
    }
done:
    if (Entered) IDropTargetHelper_DragLeave(Target);
    if (Image.hbmpDragImage) DeleteObject(Image.hbmpDragImage);
    if (Target) IDropTargetHelper_Release(Target);
    if (Source) IDragSourceHelper_Release(Source);
    if (Data) IDataObject_Release(Data);
    if (Pixels) HeapFree(GetProcessHeap(), 0, Pixels);
    if (Window) DestroyWindow(Window);
    if (Atom) UnregisterClassW(Class.lpszClassName, Class.hInstance);
    else if (Class.hbrBackground) DeleteObject(Class.hbrBackground);
    OleUninitialize();
}

static BOOL FindSelectedDragItem(HWND Window, POINT Corner, POINT Focus, POINT *Point, DWORD *Pixels)
{
    const UINT Count = DRAG_CAPTURE_WIDTH * DRAG_CAPTURE_HEIGHT;
    POINT Center = {Corner.x + DRAG_CAPTURE_WIDTH / 2, Corner.y + DRAG_CAPTURE_HEIGHT / 2};
    LONG Top = -1, Bottom = -1, Left = DRAG_CAPTURE_WIDTH;

    if (!ClickInPasteWindow(Window, Focus))
        return FALSE;
    Sleep(200);
    if (!CaptureDragArea(Center, Pixels) ||
        !PressExplorerKey(Window, 'A', VK_CONTROL))
        return FALSE;
    Sleep(200);
    if (!CaptureDragArea(Center, Pixels + Count))
        return FALSE;

    for (LONG Y = 0; Y < DRAG_CAPTURE_HEIGHT; ++Y)
    {
        LONG First = DRAG_CAPTURE_WIDTH, Changed = 0;
        for (LONG X = 0; X < DRAG_CAPTURE_WIDTH; ++X)
        {
            UINT Index = Y * DRAG_CAPTURE_WIDTH + X;
            if ((Pixels[Index] ^ Pixels[Count + Index]) & 0xffffff)
            {
                First = min(First, X);
                ++Changed;
            }
        }
        if (Changed >= 32)
        {
            if (Top < 0)
                Top = Y;
            Bottom = Y;
            Left = min(Left, First);
        }
        else if (Top >= 0)
            break;
    }
    if (Top < 0 || Bottom - Top < 4)
        return FALSE;

    Point->x = Corner.x + Left + 12;
    Point->y = Corner.y + (Top + Bottom) / 2;
    return TRUE;
}

static BOOL CALLBACK FindDragFolderView(HWND Window, LPARAM Parameter)
{
    WCHAR Class[32];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, ARRAYSIZE(Class)) &&
        !lstrcmpW(Class, L"SHELLDLL_DefView"))
    {
        *(HWND *)Parameter = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL DragItemPoint(HWND Window, POINT *Point, DWORD *Pixels)
{
    HWND View = NULL;
    RECT Bounds;
    POINT Corner, Focus;

    EnumChildWindows(Window, FindDragFolderView, (LPARAM)&View);
    if (!View || !GetWindowRect(View, &Bounds) ||
        Bounds.right - Bounds.left < DRAG_CAPTURE_WIDTH || Bounds.bottom - Bounds.top < DRAG_CAPTURE_HEIGHT)
        return FALSE;

    Corner.x = Bounds.left;
    Corner.y = Bounds.top;
    Focus.x = Bounds.left + (Bounds.right - Bounds.left) * 2 / 3;
    Focus.y = Bounds.top + (Bounds.bottom - Bounds.top) / 2;
    return FindSelectedDragItem(Window, Corner, Focus, Point, Pixels) &&
           GetAncestor(WindowFromPoint(*Point), GA_ROOT) == Window;
}

static BOOL DragMouse(DWORD Flags)
{
    INPUT Input = {0};
    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = Flags;
    return SendInput(1, &Input, sizeof(Input)) == 1;
}

static BOOL DragControl(DWORD Flags)
{
    INPUT Input = {0};
    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = VK_CONTROL;
    Input.ki.dwFlags = Flags;
    return SendInput(1, &Input, sizeof(Input)) == 1;
}

static BOOL MoveDragPointer(POINT Source, POINT Target)
{
    for (LONG Step = 1; Step <= 12; ++Step)
    {
        if (!SetCursorPos(Source.x + (Target.x - Source.x) * Step / 12,
                          Source.y + (Target.y - Source.y) * Step / 12))
            return FALSE;
        Sleep(30);
    }
    return TRUE;
}

static BOOL DragPayloadMatches(const WCHAR *Path, const char *Payload, DWORD Size)
{
    char Bytes[64];
    DWORD Read;
    BOOL Match;
    HANDLE File;

    if (Size >= sizeof(Bytes))
        return FALSE;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Match = ReadFile(File, Bytes, sizeof(Bytes), &Read, NULL) && Read == Size &&
            !memcmp(Bytes, Payload, Size);
    CloseHandle(File);
    return Match;
}

START_TEST(shell_drag_preview)
{
    static const char Payload[] = "Explorer drag preview and copy\r\n";
    enum { PixelCount = DRAG_CAPTURE_WIDTH * DRAG_CAPTURE_HEIGHT };
    WCHAR Temp[MAX_PATH], Root[MAX_PATH + 1] = {0}, From[MAX_PATH], To[MAX_PATH];
    WCHAR Source[MAX_PATH], Copy[MAX_PATH];
    HWND SourceWindow = NULL, TargetWindow = NULL;
    DWORD *Pixels = NULL, Written, Started, Changed = 0, Magenta = 0;
    DWORD TempLength;
    HANDLE File;
    POINT Original, Start, End;
    RECT Work, Bounds;
    BOOL RootCreated = FALSE, PointerSaved = FALSE, LeftDown = FALSE, ControlDown = FALSE, Sent;
    SHFILEOPSTRUCTW Cleanup = {0};

    if (!winetest_interactive)
    {
        skip("The drag preview test needs interactive Explorer\n");
        return;
    }
    if (FAILED(OleInitialize(NULL)))
    {
        skip("Could not initialize Explorer automation\n");
        return;
    }

    TempLength = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!TempLength || TempLength >= ARRAYSIZE(Temp) - 60 ||
        !GetTempFileNameW(Temp, L"LDP", 0, Root) || !DeleteFileW(Root) || !CreateDirectoryW(Root, NULL))
    {
        skip("Could not create the private drag fixture\n");
        goto done;
    }
    RootCreated = TRUE;
    StringCchPrintfW(From, ARRAYSIZE(From), L"%ls\\%ls-From", Root, PathFindFileNameW(Root));
    StringCchPrintfW(To, ARRAYSIZE(To), L"%ls\\%ls-To", Root, PathFindFileNameW(Root));
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%ls\\Payload.txt", From);
    StringCchPrintfW(Copy, ARRAYSIZE(Copy), L"%ls\\Payload.txt", To);
    if (!CreateDirectoryW(From, NULL) || !CreateDirectoryW(To, NULL))
    {
        skip("Could not create the two drag folders\n");
        goto done;
    }

    File = CreateFileW(Source, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not create the drag source: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto done;
    Sent = WriteFile(File, Payload, sizeof(Payload) - 1, &Written, NULL) && Written == sizeof(Payload) - 1;
    ok(Sent, "Could not write the drag payload\n");
    CloseHandle(File);
    if (!Sent)
        goto done;

    SourceWindow = OpenPasteFolder(From);
    TargetWindow = OpenPasteFolder(To);
    if (!SourceWindow || !TargetWindow || SourceWindow == TargetWindow ||
        !SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0) ||
        Work.right - Work.left < 1000 || Work.bottom - Work.top < 550)
    {
        skip("Could not prepare two Explorer windows on the interactive desktop\n");
        goto done;
    }

    LONG Width = (Work.right - Work.left) / 2;
    LONG Height = Work.bottom - Work.top;
    ShowWindow(SourceWindow, SW_RESTORE);
    ShowWindow(TargetWindow, SW_RESTORE);
    SetWindowPos(SourceWindow, NULL, Work.left, Work.top, Width, Height, SWP_NOACTIVATE | SWP_NOZORDER);
    SetWindowPos(TargetWindow, NULL, Work.left + Width, Work.top, Width, Height, SWP_NOACTIVATE | SWP_NOZORDER);
    Sleep(600);

    if (!ActivatePasteWindow(SourceWindow))
    {
        skip("Could not activate the source Explorer window %p, foreground %p\n",
             SourceWindow, GetForegroundWindow());
        goto done;
    }
    Pixels = HeapAlloc(GetProcessHeap(), 0, sizeof(*Pixels) * PixelCount * 2);
    if (!Pixels || !DragItemPoint(SourceWindow, &Start, Pixels) || !GetWindowRect(TargetWindow, &Bounds))
    {
        skip("Could not locate the source item or destination window %p\n", TargetWindow);
        goto done;
    }
    End.x = Bounds.left + (Bounds.right - Bounds.left) * 3 / 4;
    End.y = Bounds.top + (Bounds.bottom - Bounds.top) / 2;
    PointerSaved = GetCursorPos(&Original);
    if (!PointerSaved || GetAncestor(WindowFromPoint(End), GA_ROOT) != TargetWindow ||
        !SetCursorPos(Start.x, Start.y) || !CaptureDragArea(End, Pixels))
    {
        skip("Could not capture the unobstructed destination\n");
        goto done;
    }

    trace("Explorer drag starts at %ld,%ld and ends at %ld,%ld\n", Start.x, Start.y, End.x, End.y);
    LeftDown = DragMouse(MOUSEEVENTF_LEFTDOWN);
    Sent = LeftDown && MoveDragPointer(Start, End);
    Sleep(650);
    Sent = Sent && CaptureDragArea(End, Pixels + PixelCount);
    if (Sent)
    {
        for (UINT Index = 0; Index < PixelCount; ++Index)
        {
            DWORD Before = Pixels[Index] & 0xffffff;
            DWORD During = Pixels[PixelCount + Index] & 0xffffff;
            if (Before != During)
            {
                ++Changed;
                if (During == 0xff00ff)
                    ++Magenta;
            }
        }
    }
    trace("Explorer drag changed %lu pixels, including %lu magenta\n", Changed, Magenta);
    ok(Sent && Changed >= 64, "Could not observe a visible file drag image, changed %lu pixels\n", Changed);
    if (Sent && Changed >= 64)
        ok(!Magenta, "Drag image introduced %lu magenta pixels\n", Magenta);

    Sent = PressExplorerKey(SourceWindow, VK_ESCAPE, 0);
    if (LeftDown)
        LeftDown = !DragMouse(MOUSEEVENTF_LEFTUP);
    Sleep(400);
    ok(Sent && !LeftDown && GetFileAttributesW(Copy) == INVALID_FILE_ATTRIBUTES,
       "Escape did not cancel the drag\n");
    if (!Sent || LeftDown || GetFileAttributesW(Copy) != INVALID_FILE_ATTRIBUTES)
        goto done;

    Sent = ActivatePasteWindow(SourceWindow) && SetCursorPos(Start.x, Start.y);
    ok(Sent, "Could not start the second drag in the source window\n");
    if (!Sent)
        goto done;
    LeftDown = DragMouse(MOUSEEVENTF_LEFTDOWN);
    Sent = LeftDown && MoveDragPointer(Start, End);
    if (Sent)
    {
        ControlDown = DragControl(0);
        Sent = ControlDown;
    }
    Sleep(300);
    if (LeftDown)
        LeftDown = !DragMouse(MOUSEEVENTF_LEFTUP);
    if (ControlDown)
        ControlDown = !DragControl(KEYEVENTF_KEYUP);
    ok(Sent && !LeftDown && !ControlDown, "Could not send the Ctrl-drag copy\n");
    Started = GetTickCount();
    while (GetFileAttributesW(Copy) == INVALID_FILE_ATTRIBUTES && GetTickCount() - Started < 5000)
        Sleep(50);
    ok(DragPayloadMatches(Copy, Payload, sizeof(Payload) - 1), "Dragged destination differs\n");
    ok(DragPayloadMatches(Source, Payload, sizeof(Payload) - 1), "Dragged source differs\n");

done:
    if (LeftDown)
        DragMouse(MOUSEEVENTF_LEFTUP);
    if (ControlDown)
        DragControl(KEYEVENTF_KEYUP);
    if (PointerSaved)
        SetCursorPos(Original.x, Original.y);
    if (Pixels)
        HeapFree(GetProcessHeap(), 0, Pixels);
    if (TargetWindow)
        PostMessageW(TargetWindow, WM_CLOSE, 0, 0);
    if (SourceWindow)
        PostMessageW(SourceWindow, WM_CLOSE, 0, 0);
    if (RootCreated)
    {
        Cleanup.wFunc = FO_DELETE;
        Cleanup.pFrom = Root;
        Cleanup.fFlags = FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI;
        SHFileOperationW(&Cleanup);
    }
    OleUninitialize();
}
