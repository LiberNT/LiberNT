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
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <commctrl.h>
#include <dlgs.h>
#include <strsafe.h>

#define SHELL_WINDOW_BUDGET 20000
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

static HWND WaitWindow(WINDOW_SEARCH *Search, HANDLE Process, DWORD BudgetMs)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        Search->Found = NULL;
        EnumWindows(SearchWindowProc, (LPARAM)Search);
        if (Search->Found)
            return Search->Found;
        if (GetTickCount() - Start >= BudgetMs)
            return NULL;
        if (Process && WaitForSingleObject(Process, 1) == WAIT_OBJECT_0)
            return NULL;
        if (!Process)
            Sleep(1);
    }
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
    Window = WaitWindow(&Search, Process.hProcess, SHELL_WINDOW_BUDGET);
    ok(Window != NULL, "%ls started but showed no window\n", Name);
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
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

    Window = WaitWindow(&Search, NULL, SHELL_WINDOW_BUDGET);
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

static BOOL WaitRenameText(HWND Window, const WCHAR *BaseName, const WCHAR *FullName)
{
    GUITHREADINFO Info = {sizeof(Info)};
    DWORD Thread = GetWindowThreadProcessId(Window, NULL);
    DWORD Start = GetTickCount();
    DWORD_PTR Length;
    WCHAR Class[32] = L"", Text[MAX_PATH] = L"";

    do
    {
        if (GetGUIThreadInfo(Thread, &Info) && Info.hwndActive == Window &&
            IsChild(Window, Info.hwndFocus) &&
            GetClassNameW(Info.hwndFocus, Class, ARRAYSIZE(Class)) && !lstrcmpiW(Class, WC_EDITW) &&
            SendMessageTimeoutW(Info.hwndFocus, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text,
                                SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &Length) &&
            Length && (!lstrcmpW(Text, BaseName) || !lstrcmpW(Text, FullName)))
            return TRUE;
        Sleep(50);
    } while (GetTickCount() - Start < 3000);
    trace("Explorer %p foreground %p active %p focus %p class %ls edit text %ls\n",
          Window, GetForegroundWindow(), Info.hwndActive, Info.hwndFocus, Class, Text);
    return FALSE;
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

    Window = WaitWindow(&Search, NULL, SHELL_WINDOW_BUDGET);
    ok(Window != NULL, "The fixture folder did not open in a new window\n");
    if (!Window)
        goto release;

    SetForegroundWindow(Window);
    Sent = PressFolderKey(Window, 'A', TRUE) && PressFolderKey(Window, VK_F2, FALSE);
    ok(Sent, "Could not select the file and send F2 to the foreground Explorer window\n");
    Ready = Sent && WaitRenameText(Window, L"LabelX", L"LabelX.txt");
    ok(Ready, "The selected file did not show its original filename in the edit\n");
    if (Ready)
    {
        Sent = PressFolderKey(Window, VK_RIGHT, FALSE) && PressFolderKey(Window, VK_BACK, FALSE);
        ok(Sent && WaitRenameText(Window, L"Label", L"Label.txt"),
           "Backspace did not remove X from the active filename edit\n");
        PressFolderKey(Window, VK_ESCAPE, FALSE);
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

#define PASTE_DIRECTORIES 64
#define PASTE_FILES_PER_DIRECTORY 128
#define PASTE_TIMEOUT 120000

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

static HWND OpenPasteFolder(const WCHAR *Path, const WCHAR *Selection)
{
    WINDOW_SEARCH Search = {0};
    BOOL Opened;

    if (Selection)
    {
        PIDLIST_ABSOLUTE Folder = ILCreateFromPathW(Path);
        PIDLIST_ABSOLUTE FullItem = ILCreateFromPathW(Selection);
        PCUITEMID_CHILD Item = FullItem ? ILFindLastID(FullItem) : NULL;

        Opened = Folder && Item && SUCCEEDED(SHOpenFolderAndSelectItems(Folder, 1, &Item, 0));
        ILFree(FullItem);
        ILFree(Folder);
    }
    else
        Opened = (INT_PTR)ShellExecuteW(NULL, L"open", Path, NULL, NULL, SW_SHOWNORMAL) > 32;

    if (!Opened)
        return NULL;

    Search.Class = L"CabinetWClass";
    Search.Title = PathFindFileNameW(Path);
    return WaitWindow(&Search, NULL, SHELL_WINDOW_BUDGET);
}

static BOOL ClipboardHasFolder(const WCHAR *Path, DWORD Previous)
{
    DWORD Start = GetTickCount(), Sequence = Previous;
    WCHAR Expected[MAX_PATH];
    UINT ItemCount = 0;
    BOOL Match = FALSE;

    DWORD ExpectedLength = GetLongPathNameW(Path, Expected, ARRAYSIZE(Expected));

    if (!ExpectedLength || ExpectedLength >= ARRAYSIZE(Expected))
        return FALSE;

    do
    {
        if (IsClipboardFormatAvailable(CF_HDROP) && OpenClipboard(NULL))
        {
            WCHAR Item[MAX_PATH], LongItem[MAX_PATH];
            HDROP Drop = GetClipboardData(CF_HDROP);

            ItemCount = Drop ? DragQueryFileW(Drop, -1, NULL, 0) : 0;
            DWORD LongLength = ItemCount == 1 && DragQueryFileW(Drop, 0, Item, ARRAYSIZE(Item)) ?
                               GetLongPathNameW(Item, LongItem, ARRAYSIZE(LongItem)) : 0;

            Match = LongLength && LongLength < ARRAYSIZE(LongItem) && !lstrcmpiW(LongItem, Expected);
            CloseClipboard();
            Sequence = GetClipboardSequenceNumber();
            if (Match && Sequence != Previous)
                return TRUE;
        }
        Sleep(20);
    } while (GetTickCount() - Start < 3000);
    trace("File-drop clipboard sequence %lu -> %lu, items %u, source matches %d\n",
          Previous, Sequence, ItemCount, Match);
    return FALSE;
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

static BOOL MakePasteCorpus(const WCHAR *Source)
{
    BYTE Payload[65536];
    WCHAR Child[MAX_PATH], File[MAX_PATH];
    UINT Directory, Index;
    DWORD Bytes;

    for (Index = 0; Index < ARRAYSIZE(Payload); ++Index)
        Payload[Index] = (BYTE)Index;

    if (!CreateDirectoryW(Source, NULL))
        return FALSE;

    for (Directory = 0; Directory < PASTE_DIRECTORIES; ++Directory)
    {
        if (FAILED(StringCchPrintfW(Child, ARRAYSIZE(Child), L"%ls\\D%02u", Source, Directory)) ||
            !CreateDirectoryW(Child, NULL))
            return FALSE;
        for (Index = 0; Index < PASTE_FILES_PER_DIRECTORY; ++Index)
        {
            HANDLE Handle;
            BOOL Written;

            if (FAILED(StringCchPrintfW(File, ARRAYSIZE(File), L"%ls\\F%03u.bin", Child, Index)))
                return FALSE;
            Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (Handle == INVALID_HANDLE_VALUE)
                return FALSE;
            Written = WriteFile(Handle, Payload, sizeof(Payload), &Bytes, NULL) && Bytes == sizeof(Payload);
            CloseHandle(Handle);
            if (!Written)
                return FALSE;
        }
    }
    return TRUE;
}

static BOOL PasteFileReady(const WCHAR *Folder, UINT Directory, UINT Item, BOOL ReadBytes)
{
    WCHAR File[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Details;
    HANDLE Handle;
    BYTE Data[65536];
    DWORD Bytes, Index;
    BOOL Result;

    if (FAILED(StringCchPrintfW(File, ARRAYSIZE(File), L"%ls\\D%02u\\F%03u.bin", Folder, Directory, Item)) ||
        !GetFileAttributesExW(File, GetFileExInfoStandard, &Details) ||
        Details.nFileSizeHigh || Details.nFileSizeLow != sizeof(Data))
        return FALSE;
    if (!ReadBytes)
        return TRUE;

    Handle = CreateFileW(File, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = ReadFile(Handle, Data, sizeof(Data), &Bytes, NULL) && Bytes == sizeof(Data);
    CloseHandle(Handle);
    for (Index = 0; Result && Index < Bytes; ++Index)
        Result = Data[Index] == (BYTE)Index;
    return Result;
}

static BOOL PasteComplete(const WCHAR *Folder)
{
    UINT Index;

    for (Index = 0; Index < PASTE_DIRECTORIES; ++Index)
    {
        if (!PasteFileReady(Folder, Index, PASTE_FILES_PER_DIRECTORY - 1, FALSE))
            return FALSE;
    }
    return TRUE;
}

START_TEST(shell_clipboard_paste)
{
    WCHAR Temp[MAX_PATH], Root[MAX_PATH + 1] = {0}, SourceParent[MAX_PATH], Source[MAX_PATH];
    WCHAR Target[MAX_PATH], Copied[MAX_PATH];
    DWORD TempSize, Started, ClipboardBefore, ClipboardOwned = 0;
    HWND SourceWindow = NULL, TargetWindow = NULL;
    IDataObject *Previous = NULL;
    BOOL RootCreated = FALSE, Sent = FALSE, Complete = FALSE, Pending, Responded;
    SHFILEOPSTRUCTW Cleanup = {0};

    if (!winetest_interactive)
    {
        skip("The clipboard paste test needs interactive Explorer\n");
        return;
    }
    if (FAILED(OleInitialize(NULL)))
    {
        skip("Could not initialize the clipboard\n");
        return;
    }

    TempSize = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!TempSize || TempSize >= ARRAYSIZE(Temp) - 60 ||
        !GetTempFileNameW(Temp, L"LCP", 0, Root) || !DeleteFileW(Root) || !CreateDirectoryW(Root, NULL))
    {
        skip("Could not create a private paste fixture directory\n");
        goto done;
    }

    RootCreated = TRUE;
    StringCchPrintfW(SourceParent, ARRAYSIZE(SourceParent), L"%ls\\%ls-Source", Root, PathFindFileNameW(Root));
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%ls\\%ls-Target", Root, PathFindFileNameW(Root));
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%ls\\Payload", SourceParent);
    StringCchPrintfW(Copied, ARRAYSIZE(Copied), L"%ls\\Payload", Target);
    if (!CreateDirectoryW(SourceParent, NULL) || !CreateDirectoryW(Target, NULL) || !MakePasteCorpus(Source))
    {
        skip("Could not populate the private paste fixture\n");
        goto done;
    }

    SourceWindow = OpenPasteFolder(SourceParent, Source);
    if (SourceWindow)
        ActivatePasteWindow(SourceWindow);
    OleGetClipboard(&Previous);
    ClipboardBefore = GetClipboardSequenceNumber();
    if (!SourceWindow || !PressExplorerKey(SourceWindow, 'A', VK_CONTROL))
    {
        skip("Could not focus the source file view, source %p, foreground %p\n",
             SourceWindow, GetForegroundWindow());
        goto done;
    }
    Sleep(100);
    if (!PressExplorerKey(SourceWindow, 'C', VK_CONTROL) || !ClipboardHasFolder(Source, ClipboardBefore))
    {
        skip("Could not copy the selected folder in foreground Explorer\n");
        goto done;
    }
    ClipboardOwned = GetClipboardSequenceNumber();

    TargetWindow = OpenPasteFolder(Target, NULL);
    if (!TargetWindow || !ActivatePasteWindow(TargetWindow))
    {
        skip("Could not open and activate the destination window, window %p, foreground %p\n",
             TargetWindow, GetForegroundWindow());
        goto done;
    }
    Sleep(750);
    if (!FocusPasteList(TargetWindow))
    {
        skip("Could not focus the empty destination folder view\n");
        goto done;
    }

    Sent = PressExplorerKey(TargetWindow, 'V', VK_CONTROL);
    ok(Sent, "Could not paste in the foreground destination window\n");
    if (!Sent)
        goto done;

    Started = GetTickCount();
    while (GetTickCount() - Started < 20000 &&
           GetFileAttributesW(Copied) == INVALID_FILE_ATTRIBUTES)
        Sleep(15);
    Pending = GetFileAttributesW(Copied) != INVALID_FILE_ATTRIBUTES && !PasteComplete(Copied);
    if (Pending)
    {
        Responded = ActivatePasteWindow(TargetWindow) &&
                    PressExplorerKey(TargetWindow, VK_UP, VK_MENU) &&
                    WaitForParentTitle(TargetWindow, Root, Target);

        if (!PasteComplete(Copied))
            ok(Responded, "The destination did not navigate to its parent while its folder copy was in progress\n");
        else
            skip("Folder copy completed during the navigation observation\n");
    }
    else
        skip("Could not observe an in-progress destination folder\n");

    while (!PasteComplete(Copied) && GetTickCount() - Started < PASTE_TIMEOUT)
        Sleep(50);
    Complete = PasteComplete(Copied);
    ok(Complete, "Folder paste did not complete\n");
    if (Complete)
    {
        ok(PasteFileReady(Copied, 0, 0, TRUE), "First destination file differs\n");
        ok(PasteFileReady(Copied, PASTE_DIRECTORIES - 1, PASTE_FILES_PER_DIRECTORY - 1, TRUE),
           "Last destination file differs\n");
    }

done:
    if (ClipboardOwned && GetClipboardSequenceNumber() == ClipboardOwned)
        OleSetClipboard(Previous);
    if (Previous)
        IDataObject_Release(Previous);
    if (TargetWindow)
        PostMessageW(TargetWindow, WM_CLOSE, 0, 0);
    if (SourceWindow)
        PostMessageW(SourceWindow, WM_CLOSE, 0, 0);
    if (RootCreated && (!Sent || Complete))
    {
        Cleanup.wFunc = FO_DELETE;
        Cleanup.pFrom = Root;
        Cleanup.fFlags = FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI;
        SHFileOperationW(&Cleanup);
    }
    OleUninitialize();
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
            Captured = BitBlt(Memory, 0, 0, DRAG_CAPTURE_WIDTH, DRAG_CAPTURE_HEIGHT,
                              Screen, Point.x - DRAG_CAPTURE_WIDTH / 2,
                              Point.y - DRAG_CAPTURE_HEIGHT / 2, SRCCOPY | CAPTUREBLT);
            if (Captured)
            {
                GdiFlush();
                memcpy(Pixels, Bits, sizeof(*Pixels) * DRAG_CAPTURE_WIDTH * DRAG_CAPTURE_HEIGHT);
            }
            SelectObject(Memory, OldBitmap);
            DeleteObject(Bitmap);
        }
        DeleteDC(Memory);
    }
    ReleaseDC(NULL, Screen);
    return Captured;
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
    if (File == INVALID_HANDLE_VALUE)
        goto done;
    Sent = WriteFile(File, Payload, sizeof(Payload) - 1, &Written, NULL) && Written == sizeof(Payload) - 1;
    CloseHandle(File);
    if (!Sent)
        goto done;

    SourceWindow = OpenPasteFolder(From, Source);
    TargetWindow = OpenPasteFolder(To, NULL);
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

    if (!ActivatePasteWindow(SourceWindow) || !SetCursorPos(Start.x, Start.y))
        goto done;
    LeftDown = DragMouse(MOUSEEVENTF_LEFTDOWN);
    Sent = LeftDown && MoveDragPointer(Start, End);
    if (Sent)
        ControlDown = DragControl(0);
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
