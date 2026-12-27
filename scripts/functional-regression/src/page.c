/*
 * PROJECT:     LiberNT functional regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check one LiberNT browser navigation and window lifecycle
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <wchar.h>
#include <wctype.h>
#include <windows.h>

#define ADDRESS_ID 104
#define WAIT_FLAGS (SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT)
static const WCHAR home[] = L"https://www.youtube.com/";
static const WCHAR marker[] = L"LNT-Local-7421";
static DWORD pid;
static HWND window;

static BOOL
owned(HWND w)
{
    DWORD id = 0;
    return w && GetWindowThreadProcessId(w, &id) && id == pid;
}

static BOOL CALLBACK
find_window(HWND w, LPARAM arg)
{
    WCHAR cls[64];
    (void)arg;
    if (owned(w) && IsWindowVisible(w) && GetClassNameW(w, cls, ARRAYSIZE(cls)) && !wcscmp(cls, L"LiberNTWebBrowser"))
    {
        window = w;
        return FALSE;
    }
    return TRUE;
}

static BOOL
title_ok(const WCHAR *title, BOOL online)
{
    const WCHAR *want = online ? L"YouTube" : marker;
    size_t n = wcslen(want);
    return !wcsncmp(title, want, n) && (title[n] == 0 || !wcsncmp(title + n, L" - ", 3));
}

static BOOL
address_ok(HWND w)
{
    HWND edit = GetDlgItem(w, ADDRESS_ID);
    WCHAR url[4096];
    DWORD_PTR count = 0;
    if (!owned(edit) || !SendMessageTimeoutW(edit, WM_GETTEXT, ARRAYSIZE(url), (LPARAM)url, WAIT_FLAGS, 600, &count) ||
        !count || count >= ARRAYSIZE(url))
        return FALSE;
    url[count] = 0;
    return !wcscmp(url, home) || !wcscmp(url, L"https://www.youtube.com");
}

static int
fail(const char *what, DWORD code)
{
    printf("PAGE FAIL %s code=%lu\n", what, (unsigned long)code);
    return 1;
}

int
wmain(int argc, WCHAR **argv)
{
    WCHAR folder[MAX_PATH], browser[MAX_PATH + 64], command[4096];
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    BOOL online = argc == 2 && !wcscmp(argv[1], L"--youtube");
    DWORD budget = online ? 75000 : 30000;
    if (argc != 2)
        return fail("arguments", ERROR_INVALID_PARAMETER);
    const WCHAR *target = online ? home : argv[1];
    if (!online)
    {
        if (!iswalpha(target[0]) || target[1] != L':' || (target[2] != L'\\' && target[2] != L'/') ||
            wcschr(target, L'"') || wcsstr(target, marker))
            return fail("expected_local_path", ERROR_INVALID_PARAMETER);
        DWORD attr = GetFileAttributesW(target);
        if (attr == INVALID_FILE_ATTRIBUTES)
            return fail("fixture_not_found", GetLastError());
        if (attr & FILE_ATTRIBUTE_DIRECTORY)
            return fail("expected_file", ERROR_DIRECTORY);
    }
    DWORD n = GetEnvironmentVariableW(L"ProgramFiles", folder, ARRAYSIZE(folder));
    if (!n || n >= ARRAYSIZE(folder))
        return fail("ProgramFiles", GetLastError());
    if (swprintf(browser, ARRAYSIZE(browser), L"%ls\\Internet Explorer\\iexplore.exe", folder) < 0 ||
        swprintf(command, ARRAYSIZE(command), L"\"%ls\" \"%ls\"", browser, target) < 0)
        return fail("command_length", ERROR_BUFFER_OVERFLOW);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    si.cb = sizeof(si);
    if (!CreateProcessW(browser, command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return fail("launch", GetLastError());
    CloseHandle(pi.hThread);
    pid = pi.dwProcessId;
    DWORD start = GetTickCount(), code = ERROR_TIMEOUT;
    const char *why = "window_timeout";
    while (GetTickCount() - start < budget)
    {
        if (WaitForSingleObject(pi.hProcess, 0) != WAIT_TIMEOUT)
        {
            why = "early_exit";
            GetExitCodeProcess(pi.hProcess, &code);
            break;
        }
        if (!owned(window))
        {
            window = NULL;
            EnumWindows(find_window, 0);
        }
        if (owned(window) && IsWindowVisible(window))
        {
            WCHAR title[2048];
            DWORD_PTR reply = 0;
            why = "title_timeout";
            if (GetWindowTextW(window, title, ARRAYSIZE(title)) && title_ok(title, online))
            {
                why = online ? "unexpected_address" : "no_response";
                if (!online || address_ok(window))
                {
                    why = "no_response";
                    if (SendMessageTimeoutW(window, WM_NULL, 0, 0, WAIT_FLAGS, 600, &reply))
                    {
                        why = NULL;
                        break;
                    }
                }
            }
        }
        Sleep(100);
    }
    if (owned(window) && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT)
    {
        if (!PostMessageW(window, WM_CLOSE, 0, 0) && !why)
        {
            why = "close_request";
            code = GetLastError();
        }
    }
    else if (!why)
    {
        why = "window_lost_before_close";
        code = ERROR_INVALID_WINDOW_HANDLE;
    }
    if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0)
    {
        if (!why)
        {
            why = "close_timeout";
            code = ERROR_TIMEOUT;
        }
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 1000);
    }
    else if (!why)
    {
        if (!GetExitCodeProcess(pi.hProcess, &code))
        {
            why = "exit_status";
            code = GetLastError();
        }
        else if (code)
        {
            why = "unexpected_exit";
        }
    }
    CloseHandle(pi.hProcess);
    if (why)
        return fail(why, code);
    puts("PAGE PASS");
    return 0;
}
