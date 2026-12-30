/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check backup availability on the Drive Properties Tools page
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "shelltest.h"

struct DriveToolsButtons
{
    BOOL canCheck;
    BOOL canBackUp;
    BOOL readFailed;
};

static BOOL CALLBACK ReadDriveToolsButton(HWND window, LPARAM parameter)
{
    WCHAR className[16];
    if (!IsWindowVisible(window) || !IsWindowEnabled(window) ||
        !GetClassNameW(window, className, _countof(className)) || wcscmp(className, L"Button"))
    {
        return TRUE;
    }

    LONG_PTR kind = GetWindowLongPtrW(window, GWL_STYLE) & BS_TYPEMASK;
    if (kind != BS_PUSHBUTTON && kind != BS_DEFPUSHBUTTON)
        return TRUE;

    DriveToolsButtons *buttons = reinterpret_cast<DriveToolsButtons *>(parameter);
    WCHAR caption[128];
    DWORD_PTR length;
    if (!SendMessageTimeoutW(window, WM_GETTEXT, _countof(caption), reinterpret_cast<LPARAM>(caption),
                             SMTO_ABORTIFHUNG, 500, &length))
    {
        buttons->readFailed = TRUE;
        return FALSE;
    }
    if (!length)
        return TRUE;

    WCHAR *mnemonic = wcschr(caption, L'&');
    if (mnemonic)
        memmove(mnemonic, mnemonic + 1, (wcslen(mnemonic + 1) + 1) * sizeof(WCHAR));
    if (!wcscmp(caption, L"Check") || !wcscmp(caption, L"Check Now..."))
        buttons->canCheck = TRUE;
    if (!wcsncmp(caption, L"Back up", 7) || !wcsncmp(caption, L"Backup", 6))
        buttons->canBackUp = TRUE;
    return TRUE;
}

START_TEST(DriveBackupAvailability)
{
    if (!winetest_interactive || GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Run interactively in English (United States) with the default drive backup configuration\n");
        return;
    }

    trace("Open the system drive's Properties, select Tools and press F8 without starting a tool.\n");
    fflush(stdout);
    GetAsyncKeyState(VK_F8);
    ULONGLONG deadline = GetTickCount64() + 120000;
    while (!(GetAsyncKeyState(VK_F8) & 1) && GetTickCount64() < deadline)
        Sleep(30);
    if (GetTickCount64() >= deadline)
    {
        ok(FALSE, "Timed out waiting for the Drive Properties Tools page\n");
        return;
    }

    HWND window = GetForegroundWindow();
    WCHAR className[16];
    BOOL dialog = GetClassNameW(window, className, _countof(className)) && !wcscmp(className, L"#32770");
    HWND tabs = dialog ? FindWindowExW(window, NULL, L"SysTabControl32", NULL) : NULL;
    ok(!!tabs, "Expected a foreground Properties dialog with tabs\n");
    if (!tabs)
        return;

    DriveToolsButtons buttons = {};
    EnumChildWindows(window, ReadDriveToolsButton, reinterpret_cast<LPARAM>(&buttons));
    ok(!buttons.readFailed, "Could not read the Tools page buttons\n");
    ok(buttons.canCheck, "Expected an enabled error-checking command on the Tools page\n");
    if (!buttons.readFailed && buttons.canCheck)
        ok(!buttons.canBackUp, "The default Tools page offers an enabled backup command\n");
}
