/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the Run dialog is a taskbar window the shell is told about
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <undocshell.h>
#include <strsafe.h>

typedef void (WINAPI *FN_RunFileDlg)(HWND, HICON, LPCWSTR, LPCWSTR, LPCWSTR, UINT);

#define MAX_SHELL_MESSAGES 64

static FN_RunFileDlg g_pRunFileDlg;
static UINT g_uShellMsg;
static UINT g_cShell;
static WPARAM g_ShellCode[MAX_SHELL_MESSAGES];
static HWND g_ShellWnd[MAX_SHELL_MESSAGES];

static BOOL ResolveRunFileDlg(void)
{
    HMODULE Shell32 = GetModuleHandleW(L"shell32.dll");
    if (!Shell32)
        Shell32 = LoadLibraryW(L"shell32.dll");
    if (!Shell32)
    {
        skip("Loading shell32 failed with error %lu\n", GetLastError());
        return FALSE;
    }

    g_pRunFileDlg = (FN_RunFileDlg)GetProcAddress(Shell32, MAKEINTRESOURCEA(61));
    if (!g_pRunFileDlg)
        skip("RunFileDlg is not exported\n");
    return g_pRunFileDlg != NULL;
}

static LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == g_uShellMsg && msg)
    {
        if (g_cShell < MAX_SHELL_MESSAGES)
        {
            g_ShellCode[g_cShell] = wParam;
            g_ShellWnd[g_cShell] = (HWND)lParam;
            g_cShell++;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static DWORD WINAPI RunDialogThread(LPVOID pv)
{
    HWND hwndOwner = CreateWindowExW(0, WC_STATICW, NULL, WS_OVERLAPPED | WS_DISABLED | WS_CLIPSIBLINGS | WS_BORDER,
                                     0, 0, 40, 40, NULL, NULL, NULL, NULL);

    *(HWND *)pv = hwndOwner;
    g_pRunFileDlg(hwndOwner, NULL, NULL, NULL, NULL, 0);
    if (hwndOwner)
        DestroyWindow(hwndOwner);
    return 0;
}

static BOOL CALLBACK FindDialogProc(HWND hwnd, LPARAM lParam)
{
    WCHAR szClass[16];

    if (GetClassNameW(hwnd, szClass, _countof(szClass)) && !lstrcmpW(szClass, L"#32770") && IsWindowVisible(hwnd))
    {
        *(HWND *)lParam = hwnd;
        return FALSE;
    }
    return TRUE;
}

static void PumpMessages(DWORD dwMilliseconds)
{
    DWORD dwStart = GetTickCount();
    MSG msg;

    while (GetTickCount() - dwStart < dwMilliseconds)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
        Sleep(20);
    }
}

static struct
{
    PCWSTR command;
    UINT_PTR timer;
    DWORD start;
    BOOL submitted;
    BOOL timedOut;
    BOOL cancel;
    BOOL inspectHistory;
    BOOL historyVisible;
    UINT validations;
} historySubmission;

static LRESULT CALLBACK RunOwnerProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NOTIFY && ((NMHDR *)lParam)->code == (UINT)RFN_VALIDATE)
    {
        ++historySubmission.validations;
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void CALLBACK HistoryCommandTimer(HWND, UINT, UINT_PTR timer, DWORD)
{
    if (timer != historySubmission.timer || historySubmission.timedOut)
        return;

    if (GetTickCount() - historySubmission.start >= 5000)
    {
        historySubmission.timedOut = TRUE;
        PostQuitMessage(0);
        return;
    }

    if (historySubmission.submitted)
        return;

    HWND dialog = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindDialogProc, (LPARAM)&dialog);
    HWND combo = dialog ? FindWindowExW(dialog, NULL, WC_COMBOBOXW, NULL) : NULL;
    if (combo)
    {
        if (historySubmission.inspectHistory)
        {
            WCHAR text[64] = { 0 };
            LRESULT count = SendMessageW(combo, CB_GETCOUNT, 0, 0);
            ok(count == historySubmission.historyVisible, "The Run history has %lld items, tracking enabled %d\n",
               (long long)count, historySubmission.historyVisible);
            GetWindowTextW(combo, text, ARRAYSIZE(text));
            ok(!wcscmp(text, historySubmission.historyVisible ? L"Existing command" : L""),
               "The initial edit is %s, tracking enabled %d\n", wine_dbgstr_w(text), historySubmission.historyVisible);
        }
        historySubmission.submitted = SetWindowTextW(combo, historySubmission.command);
        PostMessageW(dialog, WM_COMMAND,
                     historySubmission.submitted && !historySubmission.cancel ? IDOK : IDCANCEL, 0);
    }
}

static BOOL RunHistoryDialogCommand(PCWSTR command, BOOL cancel, BOOL inspectHistory, BOOL historyVisible)
{
    HWND owner = CreateWindowExW(0, WC_STATICW, NULL, WS_OVERLAPPED | WS_DISABLED | WS_BORDER,
                                 0, 0, 40, 40, NULL, NULL, NULL, NULL);
    ok(owner != NULL, "Could not create the Run dialog owner with error %lu\n", GetLastError());
    if (!owner)
        return FALSE;
    SetWindowLongPtrW(owner, GWLP_WNDPROC, (LONG_PTR)RunOwnerProc);

    historySubmission = { command, 0, GetTickCount(), FALSE, FALSE, cancel, inspectHistory, historyVisible, 0 };
    historySubmission.timer = SetTimer(NULL, 0, 50, HistoryCommandTimer);
    ok(historySubmission.timer != 0, "Could not create the Run dialog timer with error %lu\n", GetLastError());
    if (historySubmission.timer)
    {
        g_pRunFileDlg(owner, NULL, NULL, NULL, NULL, 0);
        KillTimer(NULL, historySubmission.timer);
        historySubmission.timer = 0;
        if (historySubmission.timedOut)
        {
            MSG quit;
            PeekMessageW(&quit, NULL, WM_QUIT, WM_QUIT, PM_REMOVE);
        }
    }
    DestroyWindow(owner);
    BOOL completed = historySubmission.submitted && !historySubmission.timedOut;
    ok(completed, "Run command did not complete, submitted %d, timed out %d\n",
       historySubmission.submitted, historySubmission.timedOut);
    ok(historySubmission.validations == !cancel, "The owner got %u RFN_VALIDATE notifications, cancelled %d\n",
       historySubmission.validations, cancel);
    return completed;
}

static BOOL SubmitHistoryCommand(PCWSTR command)
{
    return RunHistoryDialogCommand(command, FALSE, FALSE, FALSE);
}

static const WCHAR HistoryKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RunMRU";

static void ExpectHistoryString(HKEY profile, PCWSTR name, PCWSTR expected)
{
    WCHAR text[128];
    DWORD size = sizeof(text);
    LONG error = RegGetValueW(profile, HistoryKey, name, RRF_RT_REG_SZ, NULL, text, &size);

    ok_long(error, ERROR_SUCCESS);
    if (error == ERROR_SUCCESS)
        ok(!lstrcmpW(text, expected), "History value %s is %s, expected %s\n",
           wine_dbgstr_w(name), wine_dbgstr_w(text), wine_dbgstr_w(expected));
}

START_TEST(RunFileDlgHistorySpaces)
{
    static const WCHAR first[] = L"cmd.exe /d /c rem  HistoryFirst\\1";
    static const WCHAR second[] = L"cmd.exe /d /c rem  HistorySecond\\1";
    static const WCHAR order[] = L"ba";
    static const DWORD enabled = 1;
    WCHAR profileName[96];
    HKEY profile;

    g_pRunFileDlg = (FN_RunFileDlg)GetProcAddress(GetModuleHandleW(L"shell32.dll"), MAKEINTRESOURCEA(61));
    ok(g_pRunFileDlg != NULL, "RunFileDlg is not exported\n");
    if (!g_pRunFileDlg)
        return;

    StringCchPrintfW(profileName, ARRAYSIZE(profileName), L"Software\\LiberNT Run history spaces %lu %lu",
                     GetCurrentProcessId(), GetTickCount());
    LONG error = RegCreateKeyExW(HKEY_CURRENT_USER, profileName, 0, NULL, REG_OPTION_NON_VOLATILE,
                                 KEY_ALL_ACCESS, NULL, &profile, NULL);
    ok_long(error, ERROR_SUCCESS);
    if (error != ERROR_SUCCESS)
        return;

    error = RegOverridePredefKey(HKEY_CURRENT_USER, profile);
    ok_long(error, ERROR_SUCCESS);
    if (error == ERROR_SUCCESS)
    {
        ok_long(RegSetKeyValueW(profile, HistoryKey, L"MRUList", REG_SZ, order, sizeof(order)), ERROR_SUCCESS);
        ok_long(RegSetKeyValueW(profile, HistoryKey, L"a", REG_SZ, first, sizeof(first)), ERROR_SUCCESS);
        ok_long(RegSetKeyValueW(profile, HistoryKey, L"b", REG_SZ, second, sizeof(second)), ERROR_SUCCESS);
        ok_long(RegSetKeyValueW(profile, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                               L"Start_TrackProgs", REG_DWORD, &enabled, sizeof(enabled)), ERROR_SUCCESS);

        if (SubmitHistoryCommand(L"  CMD.EXE /D /C REM  HISTORYFIRST  "))
        {
            ExpectHistoryString(profile, L"MRUList", L"ab");
            ExpectHistoryString(profile, L"a", first);
            ExpectHistoryString(profile, L"b", second);
            if (SubmitHistoryCommand(L"  cmd.exe /d /c rem  HistoryNew  "))
            {
                ExpectHistoryString(profile, L"MRUList", L"cab");
                ExpectHistoryString(profile, L"c", L"cmd.exe /d /c rem  HistoryNew\\1");
            }
        }
        ok_long(RegOverridePredefKey(HKEY_CURRENT_USER, NULL), ERROR_SUCCESS);
    }
    RegCloseKey(profile);
    ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, profileName), ERROR_SUCCESS);
}

static int FindShellMessage(WPARAM code, HWND hwnd)
{
    for (UINT i = 0; i < g_cShell; i++)
    {
        if (g_ShellCode[i] == code && g_ShellWnd[i] == hwnd)
            return (int)i;
    }
    return -1;
}

static void TestHistoryScrollbar(HWND hwndDlg)
{
    HWND hwndCombo = FindWindowExW(hwndDlg, NULL, WC_COMBOBOXW, NULL);
    COMBOBOXINFO info = { sizeof(info) };
    BOOL gotInfo = hwndCombo && GetComboBoxInfo(hwndCombo, &info);

    ok(gotInfo && info.hwndList, "Run dialog history list is missing\n");
    if (!gotInfo || !info.hwndList)
        return;

    int itemHeight = (int)SendMessageW(hwndCombo, CB_GETITEMHEIGHT, 0, 0);
    ok(itemHeight > 0, "history item height is %d\n", itemHeight);
    if (itemHeight <= 0)
        return;

    const int shortCount = 3;
    const int counts[] = { shortCount, GetSystemMetrics(SM_CYVIRTUALSCREEN) / itemHeight + 2 };
    for (int count : counts)
    {
        SCROLLINFO scroll = { sizeof(scroll), SIF_RANGE | SIF_PAGE };
        BOOL canScroll = count > shortCount;

        SendMessageW(hwndCombo, CB_RESETCONTENT, 0, 0);
        for (int i = 0; i < count; ++i)
            SendMessageW(hwndCombo, CB_ADDSTRING, 0, (LPARAM)L"notepad.exe");
        ok(SendMessageW(hwndCombo, CB_GETCOUNT, 0, 0) == count, "expected %d history items\n", count);

        SendMessageW(hwndCombo, CB_SHOWDROPDOWN, TRUE, 0);
        ok(IsWindowVisible(info.hwndList), "history list with %d items is hidden\n", count);
        ok(GetWindowLongW(info.hwndList, GWL_STYLE) & WS_VSCROLL,
           "history list with %d items has no scrollbar\n", count);
        ok(GetScrollInfo(info.hwndList, SB_VERT, &scroll), "could not read history scrollbar\n");
        trace("history list with %d items has scroll range %d to %d and page %u\n",
              count, scroll.nMin, scroll.nMax, scroll.nPage);

        SendMessageW(info.hwndList, WM_VSCROLL, SB_LINEDOWN, 0);
        LONG topIndex = (LONG)SendMessageW(hwndCombo, CB_GETTOPINDEX, 0, 0);
        ok(topIndex == (canScroll ? 1 : 0), "history list with %d items moved to %ld\n", count, topIndex);
        SendMessageW(hwndCombo, CB_SHOWDROPDOWN, FALSE, 0);
    }
}

static void TestDialog(HWND hwndDlg, HWND hwndOwner)
{
    DWORD dwExStyle = (DWORD)GetWindowLongPtrW(hwndDlg, GWL_EXSTYLE);
    int iCreated, iActivated;

    PumpMessages(500);
    for (UINT i = 0; i < g_cShell; i++)
        trace("shell message %u: %Iu %p\n", i, g_ShellCode[i], g_ShellWnd[i]);
    trace("dialog %p style 0x%08lx exstyle 0x%08lx owner %p\n", hwndDlg, (DWORD)GetWindowLongPtrW(hwndDlg, GWL_STYLE),
          dwExStyle, GetWindow(hwndDlg, GW_OWNER));

    ok(GetWindow(hwndDlg, GW_OWNER) == hwndOwner, "owner %p, expected %p\n", GetWindow(hwndDlg, GW_OWNER), hwndOwner);
    ok(dwExStyle & WS_EX_APPWINDOW, "exstyle 0x%08lx has no WS_EX_APPWINDOW\n", dwExStyle);
    ok(GetForegroundWindow() == hwndDlg, "foreground %p, expected %p\n", GetForegroundWindow(), hwndDlg);
    iCreated = FindShellMessage(HSHELL_WINDOWCREATED, hwndDlg);
    iActivated = FindShellMessage(HSHELL_WINDOWACTIVATED, hwndDlg);
    ok(iCreated >= 0, "no HSHELL_WINDOWCREATED for the dialog\n");
    ok(iActivated >= 0, "no HSHELL_WINDOWACTIVATED for the dialog\n");
    ok(iCreated < iActivated, "HSHELL_WINDOWCREATED %d, HSHELL_WINDOWACTIVATED %d\n", iCreated, iActivated);
    ok(SendMessageW(hwndDlg, WM_GETICON, ICON_SMALL, 0) != 0, "the dialog has no small icon\n");
    ok(SendMessageW(hwndDlg, WM_GETICON, ICON_BIG, 0) == 0, "the dialog has a big icon\n");
    TestHistoryScrollbar(hwndDlg);
}

START_TEST(RunFileDlg)
{
    WNDCLASSW wc = { 0 };
    HWND hwndHook, hwndOwner = NULL, hwndDlg = NULL;
    HANDLE hThread;
    DWORD dwThreadId;

    if (!ResolveRunFileDlg())
        return;

    wc.lpfnWndProc = HookWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"RunFileDlgShellHook";
    RegisterClassW(&wc);
    hwndHook = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL,
                               wc.hInstance, NULL);
    g_uShellMsg = RegisterWindowMessageW(L"SHELLHOOK");
    if (!hwndHook || !g_uShellMsg || !RegisterShellHookWindow(hwndHook))
    {
        skip("Cannot register a shell hook window\n");
        if (hwndHook)
            DestroyWindow(hwndHook);
        return;
    }

    hThread = CreateThread(NULL, 0, RunDialogThread, &hwndOwner, 0, &dwThreadId);
    ok(hThread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (hThread)
    {
        for (int i = 0; i < 250 && !hwndDlg; i++)
        {
            PumpMessages(20);
            EnumThreadWindows(dwThreadId, FindDialogProc, (LPARAM)&hwndDlg);
        }
        ok(hwndDlg != NULL, "the Run dialog did not appear\n");
        if (hwndDlg)
        {
            TestDialog(hwndDlg, hwndOwner);
            PostMessageW(hwndDlg, WM_COMMAND, IDCANCEL, 0);
        }
        while (MsgWaitForMultipleObjects(1, &hThread, FALSE, 5000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
            PumpMessages(20);
        CloseHandle(hThread);
    }

    DeregisterShellHookWindow(hwndHook);
    DestroyWindow(hwndHook);
}

static const WCHAR RunMruKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RunMRU";
static const WCHAR ExplorerAdvancedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";

static void HashRunMruBytes(UINT64 *hash, const void *data, SIZE_T size)
{
    const BYTE *bytes = (const BYTE *)data;
    SIZE_T i;

    for (i = 0; i < size; ++i)
    {
        *hash ^= bytes[i];
        *hash *= 1099511628211ULL;
    }
}

static void HashRunMruUInt(UINT64 *hash, UINT64 value)
{
    HashRunMruBytes(hash, &value, sizeof(value));
}

static UINT64 RealRunMruFingerprint(BOOL *present)
{
    UINT64 hash = 14695981039346656037ULL;
    HKEY key;
    LONG error;
    DWORD index = 0;

    *present = FALSE;
    error = RegOpenKeyExW(HKEY_CURRENT_USER, RunMruKey, 0, KEY_READ, &key);
    if (error != ERROR_SUCCESS)
        return hash;
    *present = TRUE;

    for (;;)
    {
        WCHAR name[256];
        DWORD nameChars = ARRAYSIZE(name), type = 0, dataSize = 0, readSize, readType;
        BYTE *data;

        error = RegEnumValueW(key, index, name, &nameChars, NULL, &type, NULL, &dataSize);
        if (error == ERROR_NO_MORE_ITEMS)
            break;
        HashRunMruUInt(&hash, error);
        if (error != ERROR_SUCCESS)
        {
            ++index;
            continue;
        }
        data = (BYTE *)HeapAlloc(GetProcessHeap(), 0, dataSize ? dataSize : 1);
        if (!data)
        {
            HashRunMruUInt(&hash, ERROR_OUTOFMEMORY);
            break;
        }
        readSize = dataSize;
        readType = type;
        error = RegQueryValueExW(key, name, NULL, &readType, dataSize ? data : NULL, &readSize);
        HashRunMruUInt(&hash, error);
        if (error == ERROR_SUCCESS)
        {
            HashRunMruBytes(&hash, name, (nameChars + 1) * sizeof(WCHAR));
            HashRunMruUInt(&hash, readType);
            HashRunMruUInt(&hash, readSize);
            HashRunMruBytes(&hash, data, readSize);
        }
        HeapFree(GetProcessHeap(), 0, data);
        ++index;
    }
    RegCloseKey(key);
    return hash;
}

static BOOL PrepareRunHistoryCommand(PWSTR command, SIZE_T commandCount,
                                     PWSTR marker, SIZE_T markerCount, HANDLE *done)
{
    static LONG fixtureIndex;
    WCHAR module[MAX_PATH], helper[MAX_PATH], directory[MAX_PATH], eventName[96];
    DWORD length;

    *done = NULL;
    if (!GetModuleFileNameW(NULL, module, ARRAYSIZE(module)) ||
        FAILED(StringCchCopyW(helper, ARRAYSIZE(helper), module)) ||
        !PathRemoveFileSpecW(helper) ||
        !PathAppendW(helper, L"testdata\\run_history_helper.exe"))
    {
        ok(FALSE, "Cannot locate the Run history helper, error %lu\n", GetLastError());
        return FALSE;
    }
    ok(PathFileExistsW(helper), "The Run history helper is missing: %s\n", wine_dbgstr_w(helper));
    if (!PathFileExistsW(helper))
        return FALSE;

    length = GetTempPathW(ARRAYSIZE(directory), directory);
    if (!length || length >= ARRAYSIZE(directory) ||
        !GetTempFileNameW(directory, L"rhd", 0, marker) || !DeleteFileW(marker))
    {
        ok(FALSE, "Cannot create the Run history marker path, error %lu\n", GetLastError());
        return FALSE;
    }

    StringCchPrintfW(eventName, ARRAYSIZE(eventName), L"RunHistoryHelperDone-%lu-%lu-%lu",
                     GetCurrentProcessId(), GetTickCount(), InterlockedIncrement(&fixtureIndex));
    *done = CreateEventW(NULL, TRUE, FALSE, eventName);
    ok(*done != NULL, "Cannot create the Run history completion event, error %lu\n", GetLastError());
    if (!*done)
        return FALSE;
    return SUCCEEDED(StringCchPrintfW(command, commandCount, L"cmd.exe /d /c \"\"%s\" \"%s\" \"%s\"\"",
                                      helper, marker, eventName));
}

static void CleanupRunHistoryFixture(PCWSTR marker, HANDLE done)
{
    if (done)
        CloseHandle(done);
    if (marker[0] && PathFileExistsW(marker))
        ok(DeleteFileW(marker), "Deleting the Run history marker failed with %lu\n", GetLastError());
}

static void ResetRunHistory(HKEY profile)
{
    static const WCHAR previous[] = L"Existing command\\1";
    static const WCHAR previousOrder[] = L"a";
    LONG error;

    RegDeleteTreeW(profile, RunMruKey);
    error = RegSetKeyValueW(profile, RunMruKey, L"MRUList", REG_SZ, previousOrder, sizeof(previousOrder));
    ok_long(error, ERROR_SUCCESS);
    error = RegSetKeyValueW(profile, RunMruKey, L"a", REG_SZ, previous, sizeof(previous));
    ok_long(error, ERROR_SUCCESS);
}

static void CheckRunMruOrder(HKEY profile)
{
    static const WCHAR previousOrder[] = L"a";
    WCHAR order[32] = { 0 };
    DWORD size = sizeof(order);
    LONG error = RegGetValueW(profile, RunMruKey, L"MRUList", RRF_RT_REG_SZ, NULL, order, &size);

    ok_long(error, ERROR_SUCCESS);
    if (error == ERROR_SUCCESS)
        ok(!wcscmp(order, previousOrder), "Cancellation changed MRU order to %s\n", wine_dbgstr_w(order));
}

static void CheckRunHistory(HKEY profile, DWORD setting, BOOL setPreference)
{
    WCHAR order[32] = { 0 };
    WCHAR marker[MAX_PATH] = L"", command[4 * MAX_PATH];
    HANDLE done = NULL;
    DWORD size = sizeof(order), wait;
    LONG error;
    BOOL completed;

    ResetRunHistory(profile);
    if (setPreference)
    {
        error = RegSetKeyValueW(profile, ExplorerAdvancedKey, L"Start_TrackProgs", REG_DWORD, &setting, sizeof(setting));
        ok_long(error, ERROR_SUCCESS);
    }
    else
    {
        RegDeleteTreeW(profile, ExplorerAdvancedKey);
    }

    if (!PrepareRunHistoryCommand(command, ARRAYSIZE(command), marker, ARRAYSIZE(marker), &done))
        return;
    completed = RunHistoryDialogCommand(command, FALSE, TRUE, setting != 0);
    wait = WAIT_TIMEOUT;
    if (completed)
        wait = WaitForSingleObject(done, 10000);
    ok(wait == WAIT_OBJECT_0, "The Run history helper did not signal completion with app tracking %lu, wait %#lx\n",
       setting, wait);
    if (wait == WAIT_OBJECT_0)
    {
        WIN32_FILE_ATTRIBUTE_DATA attributes;
        ok(GetFileAttributesExW(marker, GetFileExInfoStandard, &attributes) && attributes.nFileSizeLow != 0,
           "The Run history helper did not write its marker with app tracking %lu\n", setting);
    }
    CleanupRunHistoryFixture(marker, done);

    error = RegGetValueW(profile, RunMruKey, L"MRUList", RRF_RT_REG_SZ, NULL, order, &size);
    ok_long(error, ERROR_SUCCESS);
    if (error != ERROR_SUCCESS)
        return;
    if (setting == 0)
    {
        ok(!wcscmp(order, L"a"), "Disabling app tracking changed MRU order to %s\n", wine_dbgstr_w(order));
        return;
    }

    ok(wcslen(order) == 2 && order[0] != L'a' && order[1] == L'a',
       "Appending the launched command produced MRU order %s\n", wine_dbgstr_w(order));
    WCHAR value[2] = { order[0], 0 };
    WCHAR recorded[4 * MAX_PATH] = { 0 };
    WCHAR expected[4 * MAX_PATH];
    StringCchPrintfW(expected, ARRAYSIZE(expected), L"%s\\1", command);
    size = sizeof(recorded);
    error = RegGetValueW(profile, RunMruKey, value, RRF_RT_REG_SZ, NULL, recorded, &size);
    ok_long(error, ERROR_SUCCESS);
    ok(!wcscmp(recorded, expected), "Recorded %s, expected %s\n",
       wine_dbgstr_w(recorded), wine_dbgstr_w(expected));
}

static void CheckRunHistoryCancellation(HKEY profile)
{
    static const DWORD enabled = 1;
    WCHAR marker[MAX_PATH] = L"", command[4 * MAX_PATH];
    HANDLE done = NULL;
    LONG error;

    ResetRunHistory(profile);
    error = RegSetKeyValueW(profile, ExplorerAdvancedKey, L"Start_TrackProgs", REG_DWORD, &enabled, sizeof(enabled));
    ok_long(error, ERROR_SUCCESS);
    if (!PrepareRunHistoryCommand(command, ARRAYSIZE(command), marker, ARRAYSIZE(marker), &done))
        return;
    RunHistoryDialogCommand(command, TRUE, TRUE, TRUE);
    CleanupRunHistoryFixture(marker, done);
    CheckRunMruOrder(profile);
}

START_TEST(RunFileDlgHistory)
{
    WCHAR profileName[128];
    HKEY profile;
    LONG error;
    BOOL realPresentBefore, realPresentAfter;
    UINT64 realBefore, realAfter;

    if (!ResolveRunFileDlg())
        return;

    realBefore = RealRunMruFingerprint(&realPresentBefore);
    StringCchPrintfW(profileName, ARRAYSIZE(profileName), L"Software\\LiberNT Run history %lu %lu",
                     GetCurrentProcessId(), GetTickCount());
    error = RegCreateKeyExW(HKEY_CURRENT_USER, profileName, 0, NULL, REG_OPTION_NON_VOLATILE,
                            KEY_ALL_ACCESS, NULL, &profile, NULL);
    ok_long(error, ERROR_SUCCESS);
    if (error != ERROR_SUCCESS)
        return;
    error = RegOverridePredefKey(HKEY_CURRENT_USER, profile);
    ok_long(error, ERROR_SUCCESS);
    if (error == ERROR_SUCCESS)
    {
        CheckRunHistory(profile, 0, TRUE);
        CheckRunHistory(profile, 1, TRUE);
        CheckRunHistory(profile, 1, FALSE);
        CheckRunHistoryCancellation(profile);
        ok_long(RegOverridePredefKey(HKEY_CURRENT_USER, NULL), ERROR_SUCCESS);
    }
    RegCloseKey(profile);
    ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, profileName), ERROR_SUCCESS);
    realAfter = RealRunMruFingerprint(&realPresentAfter);
    ok(realPresentBefore == realPresentAfter && realBefore == realAfter,
       "The isolated Run history test changed the real RunMRU key\n");
}
