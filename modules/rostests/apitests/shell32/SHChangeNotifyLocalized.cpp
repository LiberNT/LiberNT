/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the change notifications of a folder named through desktop.ini
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <strsafe.h>

#define WM_LOCAL_NOTIFY (WM_APP + 0x100)

static WCHAR s_szLocalFile[MAX_PATH];
static BOOL s_bLocalSeen;

static LRESULT CALLBACK
LocalWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_LOCAL_NOTIFY)
    {
        PIDLIST_ABSOLUTE *Pidls;
        LONG Event;
        WCHAR Path[MAX_PATH];
        HANDLE hLock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &Pidls, &Event);

        if (hLock)
        {
            Event &= ~SHCNE_INTERRUPT;
            if (Event == SHCNE_UPDATEDIR ||
                (Event == SHCNE_CREATE && Pidls[0] && SHGetPathFromIDListW(Pidls[0], Path) &&
                 !lstrcmpiW(Path, s_szLocalFile)))
            {
                s_bLocalSeen = TRUE;
            }
            SHChangeNotification_Unlock(hLock);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static VOID
PumpUntil(DWORD Timeout, BOOL StopWhenSeen)
{
    DWORD Start = GetTickCount();
    MSG msg;

    while (GetTickCount() - Start < Timeout && !(StopWhenSeen && s_bLocalSeen))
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
TestLocalizedFolder(VOID)
{
    WCHAR Folder[MAX_PATH], Ini[MAX_PATH], Module[MAX_PATH], Value[MAX_PATH + 8];
    PIDLIST_ABSOLUTE Parsed, Simple;
    SHChangeNotifyEntry Entry;
    PWSTR Display = NULL;
    WNDCLASSW wc = { 0 };
    ULONG Registration;
    HANDLE hFile;
    HWND hwnd;

    GetTempPathW(_countof(Folder), Folder);
    GetLongPathNameW(Folder, Folder, _countof(Folder));
    StringCchCatW(Folder, _countof(Folder), L"shcnlocal");
    StringCchPrintfW(Ini, _countof(Ini), L"%s\\desktop.ini", Folder);
    StringCchPrintfW(s_szLocalFile, _countof(s_szLocalFile), L"%s\\file.txt", Folder);
    SetFileAttributesW(Folder, FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesW(Ini, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Ini);
    DeleteFileW(s_szLocalFile);
    RemoveDirectoryW(Folder);

    ok(CreateDirectoryW(Folder, NULL), "CreateDirectoryW(%ls) failed with %lu\n", Folder, GetLastError());
    GetModuleFileNameW(NULL, Module, _countof(Module));
    StringCchPrintfW(Value, _countof(Value), L"@%s,-100", Module);
    ok(WritePrivateProfileStringW(L".ShellClassInfo", L"LocalizedResourceName", Value, Ini),
       "WritePrivateProfileStringW failed with %lu\n", GetLastError());
    WritePrivateProfileStringW(NULL, NULL, NULL, Ini);
    SetFileAttributesW(Ini, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
    SetFileAttributesW(Folder, FILE_ATTRIBUTE_READONLY);

    Parsed = ILCreateFromPathW(Folder);
    Simple = SHSimpleIDListFromPath(Folder);
    ok(Parsed != NULL && Simple != NULL, "No pidl for %ls\n", Folder);
    if (Parsed)
    {
        HRESULT hr = SHGetNameFromIDList(Parsed, SIGDN_NORMALDISPLAY, &Display);
        ok(hr == S_OK, "SHGetNameFromIDList failed with 0x%lx\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(!lstrcmpW(Display, L"LiberNT test type"), "Display name '%ls'\n", Display);
            CoTaskMemFree(Display);
        }
    }
    if (Parsed && Simple)
        ok(ILIsEqual(Parsed, Simple), "The parsed and the simple pidl of %ls differ\n", Folder);

    wc.lpfnWndProc = LocalWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SHChangeNotifyLocalized";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (hwnd && Parsed)
    {
        Entry.pidl = Parsed;
        Entry.fRecursive = FALSE;
        Registration = SHChangeNotifyRegister(hwnd, SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
                                              SHCNE_CREATE | SHCNE_UPDATEDIR, WM_LOCAL_NOTIFY, 1, &Entry);
        ok(Registration != 0, "SHChangeNotifyRegister(%ls) failed\n", Folder);
        PumpUntil(1000, FALSE);
        s_bLocalSeen = FALSE;
        hFile = CreateFileW(s_szLocalFile, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(hFile != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed with %lu\n", s_szLocalFile, GetLastError());
        if (hFile != INVALID_HANDLE_VALUE)
            CloseHandle(hFile);
        PumpUntil(10000, TRUE);
        ok(s_bLocalSeen, "No SHCNE_CREATE or SHCNE_UPDATEDIR for %ls\n", s_szLocalFile);
        if (Registration)
            SHChangeNotifyDeregister(Registration);
    }
    if (hwnd)
        DestroyWindow(hwnd);

    ILFree(Parsed);
    ILFree(Simple);
    SetFileAttributesW(Folder, FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesW(Ini, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Ini);
    DeleteFileW(s_szLocalFile);
    RemoveDirectoryW(Folder);
}

START_TEST(SHChangeNotifyLocalized)
{
    HRESULT hr;

    if (!GetShellWindow())
    {
        skip("No shell window\n");
        return;
    }

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize failed with 0x%lx\n", hr);
    TestLocalizedFolder();
    if (SUCCEEDED(hr))
        CoUninitialize();
}
