/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the Run dialog is a taskbar window the shell is told about
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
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
} historySubmission;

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
        historySubmission.submitted = SetWindowTextW(combo, historySubmission.command);
        PostMessageW(dialog, WM_COMMAND, historySubmission.submitted ? IDOK : IDCANCEL, 0);
    }
}

static BOOL SubmitHistoryCommand(PCWSTR command)
{
    HWND owner = CreateWindowExW(0, WC_STATICW, NULL, WS_OVERLAPPED | WS_DISABLED | WS_BORDER,
                                 0, 0, 40, 40, NULL, NULL, NULL, NULL);
    ok(owner != NULL, "Could not create the Run dialog owner with error %lu\n", GetLastError());
    if (!owner)
        return FALSE;

    historySubmission = { command, 0, GetTickCount(), FALSE, FALSE };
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
    return completed;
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

static DWORD WINAPI RunHistoryDialogThread(LPVOID Data)
{
    g_pRunFileDlg((HWND)Data, NULL, NULL, NULL, NULL, 0);
    return 0;
}

static BOOL RunHistoryCommand(PCWSTR Command, BOOL HistoryVisible)
{
    DWORD ThreadId;
    HWND Dialog = NULL;
    HWND Owner = CreateWindowExW(0, WC_STATICW, NULL, WS_OVERLAPPED | WS_DISABLED | WS_BORDER,
                                  0, 0, 40, 40, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "Creating the Run dialog owner failed with %lu\n", GetLastError());
    if (!Owner)
        return FALSE;

    HANDLE Thread = CreateThread(NULL, 0, RunHistoryDialogThread, Owner, 0, &ThreadId);
    ok(Thread != NULL, "Creating the Run dialog thread failed with %lu\n", GetLastError());
    if (!Thread)
    {
        DestroyWindow(Owner);
        return FALSE;
    }

    for (ULONG Attempt = 0; Attempt < 250 && !Dialog; Attempt++)
    {
        PumpMessages(20);
        EnumThreadWindows(ThreadId, FindDialogProc, (LPARAM)&Dialog);
    }

    BOOL Submitted = FALSE;
    ok(Dialog != NULL, "The Run dialog did not appear\n");
    if (Dialog)
    {
        HWND Combo = FindWindowExW(Dialog, NULL, L"ComboBox", NULL);
        ok(Combo != NULL, "The Run dialog has no command box\n");
        if (Combo)
        {
            WCHAR Text[64] = { 0 };
            LRESULT Count = SendMessageW(Combo, CB_GETCOUNT, 0, 0);
            ok(Count == HistoryVisible, "The Run history has %lld items, tracking enabled %d\n",
               (long long)Count, HistoryVisible);
            GetWindowTextW(Combo, Text, ARRAYSIZE(Text));
            ok(!wcscmp(Text, HistoryVisible ? L"Existing command" : L""),
               "The initial edit is %s, tracking enabled %d\n", wine_dbgstr_w(Text), HistoryVisible);
            Submitted = SetWindowTextW(Combo, Command);
            ok(Submitted, "Setting the Run command failed with %lu\n", GetLastError());
        }
        PostMessageW(Dialog, WM_COMMAND, Submitted ? IDOK : IDCANCEL, 0);
    }

    DWORD Wait;
    DWORD Start = GetTickCount();
    do
    {
        Wait = MsgWaitForMultipleObjects(1, &Thread, FALSE, 100, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0 + 1)
            PumpMessages(20);
    } while (Wait != WAIT_OBJECT_0 && GetTickCount() - Start < 5000);
    ok(Wait == WAIT_OBJECT_0, "The Run dialog thread did not close, wait %#lx\n", Wait);
    if (Wait != WAIT_OBJECT_0 && Dialog)
        PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    CloseHandle(Thread);
    DestroyWindow(Owner);
    return Submitted && Wait == WAIT_OBJECT_0;
}

static void CheckRunHistory(HKEY Profile, DWORD Setting, BOOL SetPreference)
{
    static const WCHAR Previous[] = L"Existing command\\1";
    static const WCHAR PreviousOrder[] = L"a";
    WCHAR Order[32] = { 0 };
    WCHAR Directory[MAX_PATH], Marker[MAX_PATH], Command[2 * MAX_PATH];
    DWORD Size = sizeof(Order);
    LONG Error;
    BOOL Launched = FALSE;

    RegDeleteTreeW(Profile, RunMruKey);
    Error = RegSetKeyValueW(Profile, RunMruKey, L"MRUList", REG_SZ, PreviousOrder, sizeof(PreviousOrder));
    ok_long(Error, ERROR_SUCCESS);
    Error = RegSetKeyValueW(Profile, RunMruKey, L"a", REG_SZ, Previous, sizeof(Previous));
    ok_long(Error, ERROR_SUCCESS);
    if (SetPreference)
    {
        Error = RegSetKeyValueW(Profile, ExplorerAdvancedKey, L"Start_TrackProgs", REG_DWORD, &Setting, sizeof(Setting));
        ok_long(Error, ERROR_SUCCESS);
    }
    else
    {
        RegDeleteTreeW(Profile, ExplorerAdvancedKey);
    }

    DWORD Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    if (!Length || Length >= ARRAYSIZE(Directory) || !GetTempFileNameW(Directory, L"rhd", 0, Marker))
    {
        skip("Cannot create the Run history marker path, error %lu\n", GetLastError());
        return;
    }
    if (!DeleteFileW(Marker))
    {
        ok(FALSE, "Cannot remove the empty Run history marker, error %lu\n", GetLastError());
        return;
    }
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"cmd.exe /d /c echo ready>\"%s\"", Marker);
    if (!RunHistoryCommand(Command, Setting != 0))
        return;
    for (ULONG Attempt = 0; Attempt < 250; Attempt++)
    {
        WIN32_FILE_ATTRIBUTE_DATA Attributes;
        if (GetFileAttributesExW(Marker, GetFileExInfoStandard, &Attributes) && Attributes.nFileSizeLow != 0)
        {
            Launched = TRUE;
            break;
        }
        Sleep(20);
    }
    ok(Launched, "The command did not create its marker with app tracking %lu\n", Setting);
    if (Launched)
        ok(DeleteFileW(Marker), "Deleting the Run history marker failed with %lu\n", GetLastError());
    Error = RegGetValueW(Profile, RunMruKey, L"MRUList", RRF_RT_REG_SZ, NULL, Order, &Size);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    if (Setting == 0)
    {
        ok(!wcscmp(Order, PreviousOrder), "Disabling app tracking changed MRU order to %s\n", wine_dbgstr_w(Order));
        return;
    }

    ok(wcslen(Order) == 2 && Order[0] != L'a' && Order[1] == L'a',
       "Appending the launched command produced MRU order %s\n", wine_dbgstr_w(Order));
    WCHAR Value[2] = { Order[0], 0 };
    WCHAR Recorded[2 * MAX_PATH] = { 0 };
    WCHAR Expected[2 * MAX_PATH];
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s\\1", Command);
    Size = sizeof(Recorded);
    Error = RegGetValueW(Profile, RunMruKey, Value, RRF_RT_REG_SZ, NULL, Recorded, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok(!wcscmp(Recorded, Expected), "Recorded %s, expected %s\n",
       wine_dbgstr_w(Recorded), wine_dbgstr_w(Expected));
}

START_TEST(RunFileDlgHistory)
{
    WCHAR ProfileName[128];
    HKEY Profile;
    LONG Error;

    if (!ResolveRunFileDlg())
        return;

    StringCchPrintfW(ProfileName, ARRAYSIZE(ProfileName), L"Software\\LiberNT Run history %lu %lu",
                     GetCurrentProcessId(), GetTickCount());
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, ProfileName, 0, NULL, REG_OPTION_NON_VOLATILE,
                            KEY_ALL_ACCESS, NULL, &Profile, NULL);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegOverridePredefKey(HKEY_CURRENT_USER, Profile);
    ok_long(Error, ERROR_SUCCESS);
    if (Error == ERROR_SUCCESS)
    {
        CheckRunHistory(Profile, 0, TRUE);
        CheckRunHistory(Profile, 1, TRUE);
        CheckRunHistory(Profile, 1, FALSE);
        ok_long(RegOverridePredefKey(HKEY_CURRENT_USER, NULL), ERROR_SUCCESS);
    }
    RegCloseKey(Profile);
    ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, ProfileName), ERROR_SUCCESS);
}
