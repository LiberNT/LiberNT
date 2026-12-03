/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check availability of the Drive Properties optimization tool
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "shelltest.h"
#include <strsafe.h>

struct DriveToolsButtons
{
    BOOL CheckEnabled;
    BOOL OptimizePresent;
    BOOL OptimizeEnabled;
    BOOL ReadFailed;
};

static BOOL CALLBACK
ReadDriveToolsButton(HWND window, LPARAM parameter)
{
    WCHAR className[16];
    if (!IsWindowVisible(window) || !GetClassNameW(window, className, _countof(className)) ||
        wcscmp(className, L"Button"))
    {
        return TRUE;
    }

    LONG_PTR kind = GetWindowLongPtrW(window, GWL_STYLE) & BS_TYPEMASK;
    if (kind != BS_PUSHBUTTON && kind != BS_DEFPUSHBUTTON)
        return TRUE;

    auto buttons = reinterpret_cast<DriveToolsButtons *>(parameter);
    WCHAR caption[128];
    DWORD_PTR length;
    if (!SendMessageTimeoutW(window, WM_GETTEXT, _countof(caption), reinterpret_cast<LPARAM>(caption),
                             SMTO_ABORTIFHUNG, 500, &length))
    {
        buttons->ReadFailed = TRUE;
        return FALSE;
    }

    PWSTR mnemonic = wcschr(caption, L'&');
    if (mnemonic)
        memmove(mnemonic, mnemonic + 1, (wcslen(mnemonic + 1) + 1) * sizeof(WCHAR));

    if (!wcscmp(caption, L"Check") || !wcscmp(caption, L"Check Now..."))
        buttons->CheckEnabled = IsWindowEnabled(window);
    if (!wcscmp(caption, L"Optimize") || !wcscmp(caption, L"Defragment Now..."))
    {
        buttons->OptimizePresent = TRUE;
        buttons->OptimizeEnabled = IsWindowEnabled(window);
    }

    return TRUE;
}

static BOOL
HasOptimizationTool(PCWSTR systemDirectory, PCWSTR fileName)
{
    WCHAR path[MAX_PATH];
    if (FAILED(StringCchPrintfW(path, _countof(path), L"%s\\%s", systemDirectory, fileName)))
        return FALSE;

    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

START_TEST(DriveOptimizeAvailability)
{
    if (!winetest_interactive || GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Run interactively in English (United States) with the default drive tools configuration\n");
        return;
    }

    WCHAR systemDirectory[MAX_PATH];
    UINT length = GetSystemDirectoryW(systemDirectory, _countof(systemDirectory));
    ok(length && length < _countof(systemDirectory), "Cannot read the system directory\n");
    if (!length || length >= _countof(systemDirectory))
        return;

    BOOL toolAvailable = HasOptimizationTool(systemDirectory, L"dfrgui.exe") ||
                         HasOptimizationTool(systemDirectory, L"dfrg.msc");

    trace("Open the system drive's Properties, select Tools and press F8 without starting a tool.\n");
    fflush(stdout);
    GetAsyncKeyState(VK_F8);
    ULONGLONG deadline = GetTickCount64() + 120000;
    while (!(GetAsyncKeyState(VK_F8) & 1) && GetTickCount64() < deadline)
        Sleep(30);

    HWND window = GetForegroundWindow();
    WCHAR className[16];
    BOOL dialog = GetClassNameW(window, className, _countof(className)) && !wcscmp(className, L"#32770");
    HWND tabs = dialog ? FindWindowExW(window, NULL, L"SysTabControl32", NULL) : NULL;
    ok(GetTickCount64() < deadline && tabs, "Expected a foreground Drive Properties dialog with tabs\n");
    if (GetTickCount64() >= deadline || !tabs)
        return;

    DriveToolsButtons buttons = {};
    EnumChildWindows(window, ReadDriveToolsButton, reinterpret_cast<LPARAM>(&buttons));
    ok(!buttons.ReadFailed, "Could not read the Tools page buttons\n");
    ok(buttons.CheckEnabled, "Expected an enabled error-checking command\n");
    ok(buttons.OptimizePresent, "Expected to find the optimization command\n");
    if (!buttons.ReadFailed && buttons.CheckEnabled && buttons.OptimizePresent)
        ok(buttons.OptimizeEnabled == toolAvailable,
           "Optimization availability was %d with installed tool presence %d\n",
           buttons.OptimizeEnabled, toolAvailable);
}
