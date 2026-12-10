/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that Notepad saves through the item dialog with the encoding and line ends picked there
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#include <windows.h>
#include <dlgs.h>
#include <strsafe.h>

#define CMD_SAVE_AS 0x104
#define STRING_UNICODE 0x181
#define STRING_UTF8 0x183
#define STRING_UTF8_BOM 0x184
#define STRING_CRLF 0x185
#define STRING_LF 0x186
#define STRING_CR 0x187

static DWORD g_pid;
static HWND g_main, g_dialog, g_name, g_encoding, g_eoln;
static BOOL g_look_in;

static BOOL CALLBACK find_main(HWND hwnd, LPARAM lParam)
{
    WCHAR name[16];

    if (GetClassNameW(hwnd, name, ARRAYSIZE(name)) && !wcscmp(name, L"Notepad"))
    {
        g_main = hwnd;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK find_controls(HWND hwnd, LPARAM lParam)
{
    WCHAR name[16], text[16];
    LRESULT count;

    if (!IsWindowVisible(hwnd) || !GetClassNameW(hwnd, name, ARRAYSIZE(name)))
        return TRUE;
    if (!_wcsicmp(name, L"Edit"))
    {
        if (SendMessageW(hwnd, WM_GETTEXT, ARRAYSIZE(text), (LPARAM)text) && !wcscmp(text, L"*.txt"))
            g_name = hwnd;
    }
    else if (!_wcsicmp(name, L"ComboBox"))
    {
        count = SendMessageW(hwnd, CB_GETCOUNT, 0, 0);
        if (count == 5)
            g_encoding = hwnd;
        else if (count == 3)
            g_eoln = hwnd;
    }
    return TRUE;
}

static void CALLBACK event_proc(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child,
                                DWORD thread, DWORD time)
{
    WCHAR name[16];
    DWORD pid = 0;
    HWND root;

    if (object != OBJID_WINDOW || !hwnd)
        return;
    root = GetAncestor(hwnd, GA_ROOT);
    if (!root || root == g_main)
        return;
    GetWindowThreadProcessId(root, &pid);
    if (pid != g_pid || !GetClassNameW(root, name, ARRAYSIZE(name)) || wcscmp(name, L"#32770") ||
        !GetDlgItem(root, IDOK))
    {
        return;
    }

    g_dialog = root;
    if (GetDlgItem(root, cmb2))
        g_look_in = TRUE;
    g_name = g_encoding = g_eoln = NULL;
    EnumChildWindows(root, find_controls, 0);
}

static DWORD WINAPI save_as_thread(LPVOID param)
{
    SendMessageW(g_main, WM_COMMAND, CMD_SAVE_AS, 0);
    return 0;
}

static HMODULE g_resources;

static void pick(HWND combo, UINT id, int line)
{
    WCHAR text[64];
    LRESULT index;

    ok_(__FILE__, line)(LoadStringW(g_resources, id, text, ARRAYSIZE(text)) != 0, "No string %u\n", id);
    index = SendMessageW(combo, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)text);
    ok_(__FILE__, line)(index != CB_ERR, "\"%ls\" is not offered\n", text);
    SendMessageW(combo, CB_SETCURSEL, index, 0);
    SendMessageW(GetParent(combo), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(combo), CBN_SELCHANGE), (LPARAM)combo);
}

static void test_save(PCWSTR notepad, PCWSTR path, UINT encoding, UINT eoln,
                      const BYTE *expected, DWORD size, int line)
{
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    WCHAR cmdline[MAX_PATH + 2];
    HWINEVENTHOOK hook;
    HANDLE thread, file;
    BYTE data[64] = { 0 };
    DWORD read = 0;
    MSG msg;

    DeleteFileW(path);
    StringCchPrintfW(cmdline, ARRAYSIZE(cmdline), L"\"%s\"", notepad);
    if (!CreateProcessW(notepad, cmdline, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        ok_(__FILE__, line)(FALSE, "Cannot start %ls: %lu\n", notepad, GetLastError());
        return;
    }
    WaitForInputIdle(pi.hProcess, INFINITE);
    g_pid = pi.dwProcessId;
    g_main = NULL;
    EnumThreadWindows(pi.dwThreadId, find_main, 0);
    ok_(__FILE__, line)(g_main != NULL, "No Notepad window\n");
    if (!g_main)
    {
        TerminateProcess(pi.hProcess, 1);
        goto done;
    }
    SendMessageW(FindWindowExW(g_main, NULL, L"Edit", NULL), WM_SETTEXT, 0, (LPARAM)L"a\r\n\x00e9");

    g_dialog = g_name = g_encoding = g_eoln = NULL;
    g_look_in = FALSE;
    hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, event_proc, g_pid, 0, WINEVENT_OUTOFCONTEXT);
    ok_(__FILE__, line)(hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    thread = CreateThread(NULL, 0, save_as_thread, NULL, 0, NULL);
    while (!(g_dialog && g_name && g_encoding && g_eoln))
    {
        if (MsgWaitForMultipleObjects(1, &thread, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0)
            break;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
    }
    UnhookWinEvent(hook);
    ok_(__FILE__, line)(g_dialog && g_name && g_encoding && g_eoln, "Save As closed before its controls were found: %p %p %p %p\n",
                        g_dialog, g_name, g_encoding, g_eoln);
    if (!(g_dialog && g_name && g_encoding && g_eoln))
    {
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
        PostMessageW(g_main, WM_CLOSE, 0, 0);
        WaitForSingleObject(pi.hProcess, INFINITE);
        goto done;
    }

    ok_(__FILE__, line)(!g_look_in, "Save As shows the old dialog with its Save in box\n");
    pick(g_encoding, encoding, line);
    pick(g_eoln, eoln, line);
    SendMessageW(g_name, WM_SETTEXT, 0, (LPARAM)path);
    PostMessageW(g_dialog, WM_COMMAND, IDOK, 0);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);

    PostMessageW(g_main, WM_CLOSE, 0, 0);
    ok_(__FILE__, line)(WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_OBJECT_0, "Notepad did not exit\n");

    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_(__FILE__, line)(file != INVALID_HANDLE_VALUE, "The file was not saved: %lu\n", GetLastError());
    if (file != INVALID_HANDLE_VALUE)
    {
        ReadFile(file, data, sizeof(data), &read, NULL);
        CloseHandle(file);
    }
    ok_(__FILE__, line)(read == size && !memcmp(data, expected, size),
                        "Saved %lu bytes, starting %02x %02x %02x %02x\n", read, data[0], data[1], data[2], data[3]);
    DeleteFileW(path);

done:
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

START_TEST(SaveAs)
{
    static const BYTE utf8_lf[] = { 'a', '\n', 0xc3, 0xa9 };
    static const BYTE utf16_crlf[] = { 0xff, 0xfe, 'a', 0, '\r', 0, '\n', 0, 0xe9, 0 };
    static const BYTE utf8bom_cr[] = { 0xef, 0xbb, 0xbf, 'a', '\r', 0xc3, 0xa9 };
    WCHAR notepad[MAX_PATH], temp[MAX_PATH], dir[MAX_PATH], path[MAX_PATH];
    PWSTR slash;

    GetModuleFileNameW(NULL, notepad, ARRAYSIZE(notepad));
    slash = wcsrchr(notepad, L'\\');
    if (slash)
        slash[1] = 0;
    StringCchCatW(notepad, ARRAYSIZE(notepad), L"notepad.exe");
    if (GetFileAttributesW(notepad) == INVALID_FILE_ATTRIBUTES)
    {
        GetWindowsDirectoryW(notepad, ARRAYSIZE(notepad));
        StringCchCatW(notepad, ARRAYSIZE(notepad), L"\\notepad.exe");
    }
    trace("Using %ls\n", notepad);

    GetTempPathW(ARRAYSIZE(temp), temp);
    StringCchCatW(temp, ARRAYSIZE(temp), L"notepad_SaveAs");
    CreateDirectoryW(temp, NULL);
    ok(GetLongPathNameW(temp, dir, ARRAYSIZE(dir)) != 0, "GetLongPathNameW failed: %lu\n", GetLastError());
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\saved.txt", dir);

    g_resources = LoadLibraryExW(notepad, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(g_resources != NULL, "Cannot load the resources of %ls: %lu\n", notepad, GetLastError());

    test_save(notepad, path, STRING_UTF8, STRING_LF, utf8_lf, sizeof(utf8_lf), __LINE__);
    test_save(notepad, path, STRING_UNICODE, STRING_CRLF, utf16_crlf, sizeof(utf16_crlf), __LINE__);
    test_save(notepad, path, STRING_UTF8_BOM, STRING_CR, utf8bom_cr, sizeof(utf8bom_cr), __LINE__);

    FreeLibrary(g_resources);

    RemoveDirectoryW(dir);
}
