/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for starting Capture and for its keyboard shortcuts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

struct Shown
{
    DWORD Process;
    const wchar_t *Class;
    HWND Window;
};

static BOOL CALLBACK Match(HWND window, LPARAM context)
{
    Shown *shown = (Shown *)context;
    wchar_t name[64];
    DWORD process;

    GetWindowThreadProcessId(window, &process);
    if (process != shown->Process || !IsWindowVisible(window) || !GetClassNameW(window, name, ARRAYSIZE(name)) ||
        wcscmp(name, shown->Class))
        return TRUE;
    shown->Window = window;
    return FALSE;
}

static HWND FindShown(DWORD process, const wchar_t *name)
{
    Shown shown = { process, name, NULL };

    EnumWindows(Match, (LPARAM)&shown);
    return shown.Window;
}

static bool Run(const wchar_t *path, const wchar_t *option, PROCESS_INFORMATION *process)
{
    STARTUPINFOW startup = { sizeof(startup) };
    wchar_t line[MAX_PATH * 2];

    swprintf(line, ARRAYSIZE(line), L"\"%ls\" %ls", path, option);
    return CreateProcessW(path, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, process);
}

START_TEST(Launch)
{
    PROCESS_INFORMATION first, second;
    wchar_t path[MAX_PATH];
    HWND flyout, studio;
    DWORD code = 1;

    ok(FindWindowW(L"LiberNTCaptureHost", NULL) == NULL, "Capture already runs\n");
    if (GetFileAttributesW(L"capture.exe") != INVALID_FILE_ATTRIBUTES)
        GetFullPathNameW(L"capture.exe", ARRAYSIZE(path), path, NULL);
    else
    {
        GetSystemDirectoryW(path, ARRAYSIZE(path));
        wcscat(path, L"\\capture.exe");
    }
    if (!Run(path, L"/flyout", &first))
    {
        ok(FALSE, "%ls does not start, error %lu\n", path, GetLastError());
        return;
    }
    ok(WaitForInputIdle(first.hProcess, INFINITE) == 0, "Capture is never idle\n");
    flyout = FindShown(first.dwProcessId, L"LiberNTCapturePopup");
    ok(flyout != NULL, "There is no flyout\n");
    ok(FindShown(first.dwProcessId, L"LiberNTCapture") == NULL, "The studio opened as well\n");

    ok(Run(path, L"", &second), "The second start failed, error %lu\n", GetLastError());
    WaitForSingleObject(second.hProcess, INFINITE);
    ok(GetExitCodeProcess(second.hProcess, &code) && code == 0, "The second start returned %lu\n", code);
    CloseHandle(second.hThread);
    CloseHandle(second.hProcess);
    studio = FindShown(first.dwProcessId, L"LiberNTCapture");
    ok(studio != NULL, "The second start did not open the studio\n");
    if (studio)
    {
        ok((GetWindowLongW(studio, GWL_STYLE) & WS_CAPTION) == WS_CAPTION, "The studio has no system title bar\n");
        SendMessageW(studio, WM_CLOSE, 0, 0);
    }
    flyout = FindShown(first.dwProcessId, L"LiberNTCapturePopup");
    if (flyout)
        SendMessageW(flyout, WM_CLOSE, 0, 0);
    if (studio || flyout)
        WaitForSingleObject(first.hProcess, INFINITE);
    else
        TerminateProcess(first.hProcess, 1);
    ok(GetExitCodeProcess(first.hProcess, &code) && code == 0, "Capture returned %lu\n", code);
    CloseHandle(first.hThread);
    CloseHandle(first.hProcess);
}

START_TEST(Shortcuts)
{
    static const UINT keys[] = { 'S', 'R' };

    for (size_t i = 0; i < ARRAYSIZE(keys); i++)
    {
        BOOL free = RegisterHotKey(NULL, (int)i + 1, MOD_WIN | MOD_SHIFT, keys[i]);
        DWORD error = free ? 0 : GetLastError();

        ok(!free && error == ERROR_HOTKEY_ALREADY_REGISTERED, "Nothing takes Win+Shift+%c, error %lu\n", keys[i], error);
        if (free)
            UnregisterHotKey(NULL, (int)i + 1);
    }
}
