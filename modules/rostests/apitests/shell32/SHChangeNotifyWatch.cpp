/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the file system change notifications of watched folders
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <strsafe.h>

#define WATCH_DIRS      4
#define WATCH_FILES     8
#define WM_WATCH_BASE   (WM_APP + 0x100)

static WCHAR s_szBase[MAX_PATH];
static WCHAR s_szDirs[WATCH_DIRS][MAX_PATH];
static BOOL s_bCreated[WATCH_DIRS][WATCH_FILES];
static BOOL s_bUpdateDir[WATCH_DIRS];

static VOID
GetWatchFilePath(UINT Dir, UINT File, PWSTR Path)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\file%u.txt", s_szDirs[Dir], File);
}

static VOID
RecordEvent(UINT Dir, LONG Event, PCIDLIST_ABSOLUTE Pidl)
{
    WCHAR Path[MAX_PATH], Expected[MAX_PATH];

    if (Event == SHCNE_UPDATEDIR)
    {
        s_bUpdateDir[Dir] = TRUE;
        return;
    }
    if (Event != SHCNE_CREATE || !Pidl || !SHGetPathFromIDListW(Pidl, Path))
        return;
    for (UINT File = 0; File < WATCH_FILES; File++)
    {
        GetWatchFilePath(Dir, File, Expected);
        if (!lstrcmpiW(Path, Expected))
            s_bCreated[Dir][File] = TRUE;
    }
}

static LRESULT CALLBACK
WatchWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg >= WM_WATCH_BASE && uMsg < WM_WATCH_BASE + WATCH_DIRS)
    {
        PIDLIST_ABSOLUTE *Pidls;
        LONG Event;
        HANDLE hLock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &Pidls, &Event);

        if (hLock)
        {
            RecordEvent(uMsg - WM_WATCH_BASE, Event & ~SHCNE_INTERRUPT, Pidls[0]);
            SHChangeNotification_Unlock(hLock);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static BOOL
AllEventsSeen(VOID)
{
    for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
    {
        if (s_bUpdateDir[Dir])
            continue;
        for (UINT File = 0; File < WATCH_FILES; File++)
        {
            if (!s_bCreated[Dir][File])
                return FALSE;
        }
    }
    return TRUE;
}

static VOID
PumpUntil(DWORD Timeout, BOOL (*Done)(VOID))
{
    DWORD Start = GetTickCount();
    MSG msg;

    while (GetTickCount() - Start < Timeout && !(Done && Done()))
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    }
}

static VOID
RemoveWatchTree(VOID)
{
    WCHAR Path[MAX_PATH];

    for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
    {
        for (UINT File = 0; File < WATCH_FILES; File++)
        {
            GetWatchFilePath(Dir, File, Path);
            DeleteFileW(Path);
        }
        RemoveDirectoryW(s_szDirs[Dir]);
    }
    RemoveDirectoryW(s_szBase);
}

START_TEST(SHChangeNotifyWatch)
{
    WNDCLASSW wc = { 0 };
    ULONG Registrations[WATCH_DIRS] = { 0 };
    PIDLIST_ABSOLUTE Pidls[WATCH_DIRS] = { NULL };
    WCHAR Path[MAX_PATH];
    HWND hwnd;

    if (!GetShellWindow())
    {
        skip("No shell window\n");
        return;
    }

    GetTempPathW(_countof(s_szBase), s_szBase);
    GetLongPathNameW(s_szBase, s_szBase, _countof(s_szBase));
    StringCchCatW(s_szBase, _countof(s_szBase), L"shcnwatch");
    for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
        StringCchPrintfW(s_szDirs[Dir], MAX_PATH, L"%s\\dir%u", s_szBase, Dir);
    RemoveWatchTree();
    ok(CreateDirectoryW(s_szBase, NULL), "CreateDirectoryW(%ls) failed with %lu\n", s_szBase, GetLastError());
    for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
        ok(CreateDirectoryW(s_szDirs[Dir], NULL), "CreateDirectoryW(%ls) failed with %lu\n", s_szDirs[Dir], GetLastError());

    wc.lpfnWndProc = WatchWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SHChangeNotifyWatch";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (!hwnd)
    {
        RemoveWatchTree();
        return;
    }

    for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
    {
        SHChangeNotifyEntry Entry;

        Pidls[Dir] = ILCreateFromPathW(s_szDirs[Dir]);
        ok(Pidls[Dir] != NULL, "ILCreateFromPathW(%ls) failed\n", s_szDirs[Dir]);
        Entry.pidl = Pidls[Dir];
        Entry.fRecursive = FALSE;
        Registrations[Dir] = SHChangeNotifyRegister(hwnd, SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
                                                    SHCNE_CREATE | SHCNE_UPDATEDIR,
                                                    WM_WATCH_BASE + Dir, 1, &Entry);
        ok(Registrations[Dir] != 0, "SHChangeNotifyRegister(%ls) failed\n", s_szDirs[Dir]);
    }

    PumpUntil(1000, NULL);
    ZeroMemory(s_bCreated, sizeof(s_bCreated));
    ZeroMemory(s_bUpdateDir, sizeof(s_bUpdateDir));

    for (UINT File = 0; File < WATCH_FILES; File++)
    {
        for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
        {
            HANDLE hFile;

            GetWatchFilePath(Dir, File, Path);
            hFile = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            ok(hFile != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed with %lu\n", Path, GetLastError());
            if (hFile != INVALID_HANDLE_VALUE)
                CloseHandle(hFile);
        }
    }

    PumpUntil(10000, AllEventsSeen);

    for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
    {
        if (s_bUpdateDir[Dir])
            continue;
        for (UINT File = 0; File < WATCH_FILES; File++)
        {
            GetWatchFilePath(Dir, File, Path);
            ok(s_bCreated[Dir][File], "No SHCNE_CREATE or SHCNE_UPDATEDIR for %ls\n", Path);
        }
    }

    for (UINT Dir = 0; Dir < WATCH_DIRS; Dir++)
    {
        if (Registrations[Dir])
            ok(SHChangeNotifyDeregister(Registrations[Dir]), "SHChangeNotifyDeregister failed\n");
        if (Pidls[Dir])
            ILFree(Pidls[Dir]);
    }
    DestroyWindow(hwnd);
    RemoveWatchTree();
}

static PIDLIST_ABSOLUTE s_UpdateItem;
static BOOL s_MatchedUpdate;

static LRESULT CALLBACK
ShortPathWndProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg != WM_WATCH_BASE)
        return DefWindowProcW(hwnd, Msg, wParam, lParam);

    PIDLIST_ABSOLUTE *Pidls;
    LONG Event;
    HANDLE Lock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &Pidls, &Event);
    if (Lock)
    {
        // Windows can preserve the alias spelling in the delivered PIDL.
        if (Event == SHCNE_UPDATEITEM && Pidls[0] && ILIsEqual(Pidls[0], s_UpdateItem))
            s_MatchedUpdate = TRUE;
        SHChangeNotification_Unlock(Lock);
    }
    return 0;
}

static VOID
CheckUpdateItem(UINT Type, LPCVOID Item, LPCSTR Description)
{
    s_MatchedUpdate = FALSE;
    SHChangeNotify(SHCNE_UPDATEITEM, Type | SHCNF_FLUSH, Item, NULL);
    ok(s_MatchedUpdate, "No matching update through %s\n", Description);
}

START_TEST(SHChangeNotifyShortPath)
{
    WCHAR Item[MAX_PATH], Parent[MAX_PATH], Alias[MAX_PATH], ShortItem[MAX_PATH];
    WNDCLASSW wc = {};
    DWORD Length;

    // Use an existing folder with a short parent even when new 8.3 names
    // are disabled on the temporary volume. Do not modify either folder.
    if (!GetShellWindow() ||
        SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES_COMMON, NULL, SHGFP_TYPE_CURRENT, Item) != S_OK ||
        FAILED(StringCchCopyW(Parent, MAX_PATH, Item)) || !PathRemoveFileSpecW(Parent))
    {
        skip("No shell or Common Files folder\n");
        return;
    }

    wc.lpfnWndProc = ShortPathWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SHChangeNotifyShortPath";
    if (!RegisterClassW(&wc))
    {
        ok(FALSE, "RegisterClassW failed with %lu\n", GetLastError());
        return;
    }
    HWND hwnd = CreateWindowW(wc.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE,
                              NULL, wc.hInstance, NULL);
    s_UpdateItem = ILCreateFromPathW(Item);
    SHChangeNotifyEntry Entry = { ILCreateFromPathW(Parent), FALSE };
    ok(hwnd && s_UpdateItem && Entry.pidl, "Failed to initialize notification test\n");
    if (hwnd && s_UpdateItem && Entry.pidl)
    {
        ULONG Id = SHChangeNotifyRegister(hwnd, SHCNRF_ShellLevel | SHCNRF_NewDelivery,
                                          SHCNE_UPDATEITEM, WM_WATCH_BASE, 1, &Entry);
        ok(Id != 0, "Registration failed\n");
        if (Id)
        {
            CheckUpdateItem(SHCNF_IDLIST, s_UpdateItem, "item ID");
            CheckUpdateItem(SHCNF_PATHW, Item, "long path");
            Length = GetShortPathNameW(Parent, Alias, MAX_PATH);
            if (Length && Length < MAX_PATH && lstrcmpiW(Parent, Alias) &&
                PathCombineW(ShortItem, Alias, PathFindFileNameW(Item)))
            {
                CheckUpdateItem(SHCNF_PATHW, ShortItem, "short parent");
            }
            else
                skip("No distinct short name for %ls\n", Parent);
            ok(SHChangeNotifyDeregister(Id), "Deregistration failed\n");
        }
    }
    if (hwnd)
        DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    ILFree(const_cast<LPITEMIDLIST>(Entry.pidl));
    ILFree(s_UpdateItem);
    s_UpdateItem = NULL;
}
