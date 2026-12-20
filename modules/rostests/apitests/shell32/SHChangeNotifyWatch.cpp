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

static LONG s_ExpectedEvent;
static WCHAR s_OldPath[MAX_PATH], s_NewPath[MAX_PATH];
static BOOL s_Matched, s_Unrelated;

static LRESULT CALLBACK
ShortPathWndProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg != WM_WATCH_BASE && Msg != WM_WATCH_BASE + 1)
        return DefWindowProcW(hwnd, Msg, wParam, lParam);

    PIDLIST_ABSOLUTE *Pidls;
    LONG Event;
    HANDLE Lock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &Pidls, &Event);
    if (Lock)
    {
        WCHAR First[MAX_PATH], Second[MAX_PATH];
        if (Msg == WM_WATCH_BASE + 1)
            s_Unrelated = TRUE;
        else if (Event == s_ExpectedEvent && Pidls[0] && SHGetPathFromIDListW(Pidls[0], First))
        {
            if (Event == SHCNE_RENAMEITEM)
                s_Matched |= !lstrcmpiW(First, s_OldPath) && Pidls[1] &&
                             SHGetPathFromIDListW(Pidls[1], Second) && !lstrcmpiW(Second, s_NewPath);
            else
                s_Matched |= !lstrcmpiW(First, Event == SHCNE_CREATE ? s_OldPath : s_NewPath);
        }
        SHChangeNotification_Unlock(Lock);
    }
    return 0;
}

static VOID
CheckPathEvent(LONG Event, LPCWSTR First, LPCWSTR Second)
{
    s_Matched = FALSE;
    s_ExpectedEvent = Event;
    SHChangeNotify(Event, SHCNF_PATHW | SHCNF_FLUSH, First, Second);
    ok(s_Matched, "Missing or incorrect event %#lx for %ls\n", Event, First);
}

static VOID
ExerciseNotifyPath(LPCWSTR Dir)
{
    WCHAR Old[MAX_PATH], New[MAX_PATH];
    if (!PathCombineW(Old, Dir, L"old.txt") || !PathCombineW(New, Dir, L"new.txt"))
    {
        skip("Test paths too long\n");
        return;
    }

    HANDLE File = CreateFileW(Old, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);
    CheckPathEvent(SHCNE_CREATE, Old, NULL);

    // The old leaf no longer exists when these notifications are sent.
    if (!MoveFileW(Old, New))
    {
        ok(FALSE, "MoveFileW failed with %lu\n", GetLastError());
        DeleteFileW(Old);
        return;
    }
    CheckPathEvent(SHCNE_RENAMEITEM, Old, New);
    if (!DeleteFileW(New))
    {
        ok(FALSE, "DeleteFileW failed with %lu\n", GetLastError());
        return;
    }
    CheckPathEvent(SHCNE_DELETE, New, NULL);
}

START_TEST(SHChangeNotifyShortPath)
{
    WCHAR Temp[MAX_PATH], Base[MAX_PATH], Long[MAX_PATH], Short[MAX_PATH], Other[MAX_PATH];
    PIDLIST_ABSOLUTE Pidls[2] = {};
    ULONG Ids[2] = {};
    WNDCLASSW wc = {};
    HWND hwnd = NULL;
    DWORD Length = GetTempPathW(MAX_PATH, Temp);
    if (!GetShellWindow() || !Length || Length >= MAX_PATH ||
        FAILED(StringCchPrintfW(Base, MAX_PATH, L"%lsNotify long folder %lu %lu",
                                Temp, GetCurrentProcessId(), GetTickCount())) ||
        FAILED(StringCchPrintfW(Other, MAX_PATH, L"%ls other", Base)) ||
        !CreateDirectoryW(Base, NULL))
    {
        skip("No shell or temporary test directory\n");
        return;
    }
    if (!CreateDirectoryW(Other, NULL))
    {
        RemoveDirectoryW(Base);
        skip("Cannot create control folder\n");
        return;
    }

    wc.lpfnWndProc = ShortPathWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SHChangeNotifyShortPath";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    Length = GetLongPathNameW(Base, Long, MAX_PATH);
    if (!hwnd || !Length || Length >= MAX_PATH ||
        !PathCombineW(s_OldPath, Long, L"old.txt") || !PathCombineW(s_NewPath, Long, L"new.txt"))
    {
        ok(FALSE, "Failed to initialize notification test\n");
        goto Cleanup;
    }

    for (UINT i = 0; i < 2; ++i)
    {
        Pidls[i] = ILCreateFromPathW(i ? Other : Long);
        SHChangeNotifyEntry Entry = { Pidls[i], FALSE };
        if (Pidls[i])
            Ids[i] = SHChangeNotifyRegister(hwnd, SHCNRF_ShellLevel | SHCNRF_NewDelivery,
                                            SHCNE_CREATE | SHCNE_RENAMEITEM | SHCNE_DELETE,
                                            WM_WATCH_BASE + i, 1, &Entry);
        ok(Ids[i] != 0, "Registration %u failed\n", i);
        if (!Ids[i])
            goto Cleanup;
    }

    s_Unrelated = FALSE;
    ExerciseNotifyPath(Long);
    Length = GetShortPathNameW(Long, Short, MAX_PATH);
    if (Length && Length < MAX_PATH && lstrcmpiW(Long, Short))
        ExerciseNotifyPath(Short);
    else
        skip("No distinct short directory name on this volume\n");
    ok(!s_Unrelated, "An unrelated folder received an event\n");

Cleanup:
    for (UINT i = 0; i < 2; ++i)
    {
        if (Ids[i])
            SHChangeNotifyDeregister(Ids[i]);
        ILFree(Pidls[i]);
    }
    if (hwnd)
        DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    RemoveDirectoryW(Other);
    RemoveDirectoryW(Base);
}
