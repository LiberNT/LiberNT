/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the input language hot keys follow the registry without a call from the writer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef BOOL (WINAPI *FN_InstallLayoutOrTip)(LPCWSTR, DWORD);

static const WCHAR German[] = L"0407:00000407";
static const PCWSTR ValueNames[] = { L"Language Hotkey", L"Hotkey", L"Layout Hotkey" };
static ULONG LanguageChanges;
static BOOL KeysSent = TRUE;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INPUTLANGCHANGE)
        LanguageChanges++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
HasGerman(VOID)
{
    HKL Layouts[32];

    for (INT i = GetKeyboardLayoutList(_countof(Layouts), Layouts); i > 0; i--)
    {
        if (LOWORD(Layouts[i - 1]) == MAKELANGID(LANG_GERMAN, SUBLANG_GERMAN))
            return TRUE;
    }
    return FALSE;
}

static VOID
WriteHotKeys(HKEY Key, PCWSTR Language, PCWSTR Layout)
{
    const PCWSTR Values[] = { Language, Language, Layout };

    for (ULONG i = 0; i < _countof(ValueNames); i++)
    {
        LSTATUS Error = RegSetValueExW(Key, ValueNames[i], 0, REG_SZ, (const BYTE *)Values[i], 2 * sizeof(WCHAR));
        ok(Error == ERROR_SUCCESS, "Writing %ls failed: %ld\n", ValueNames[i], Error);
    }
}

static VOID
PressWithShift(WORD Modifier)
{
    const WORD Keys[] = { Modifier, VK_LSHIFT, VK_LSHIFT, Modifier };
    INPUT Input[_countof(Keys)] = { { 0 } };

    for (ULONG i = 0; i < _countof(Keys); i++)
    {
        Input[i].type = INPUT_KEYBOARD;
        Input[i].ki.wVk = Keys[i];
        Input[i].ki.wScan = (WORD)MapVirtualKeyW(Keys[i], MAPVK_VK_TO_VSC);
        Input[i].ki.dwFlags = i < _countof(Keys) / 2 ? 0 : KEYEVENTF_KEYUP;
    }
    if (SendInput(_countof(Input), Input, sizeof(INPUT)) != _countof(Input))
        KeysSent = FALSE;
}

static VOID
Pump(DWORD Time)
{
    MSG Message;

    for (DWORD Start = GetTickCount(), Passed = 0; Passed < Time; Passed = GetTickCount() - Start)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, Time - Passed, QS_ALLINPUT);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static BOOL
WaitForHotKey(WORD Modifier)
{
    LanguageChanges = 0;
    for (ULONG i = 0; i < 50 && !LanguageChanges; i++)
    {
        PressWithShift(Modifier);
        Pump(100);
    }
    return LanguageChanges != 0;
}

START_TEST(hotkeychange)
{
    WCHAR Saved[_countof(ValueNames)][16];
    DWORD SavedSize[_countof(ValueNames)];
    WNDCLASSW Class = { 0 };
    HKEY Key;

    LSTATUS Error = RegCreateKeyExW(HKEY_CURRENT_USER, L"Keyboard Layout\\Toggle", 0, NULL, 0, KEY_READ | KEY_WRITE,
                                    NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    for (ULONG i = 0; i < _countof(ValueNames); i++)
    {
        SavedSize[i] = sizeof(Saved[i]);
        if (RegQueryValueExW(Key, ValueNames[i], NULL, NULL, (BYTE *)Saved[i], &SavedSize[i]) != ERROR_SUCCESS)
            SavedSize[i] = 0;
    }

    HKL Original = GetKeyboardLayout(0);
    BOOL HadGerman = HasGerman();
    FN_InstallLayoutOrTip pInstall =
        (FN_InstallLayoutOrTip)GetProcAddress(LoadLibraryW(L"input.dll"), "InstallLayoutOrTip");
    ok(pInstall != NULL, "InstallLayoutOrTip is missing\n");
    BOOL Installed = pInstall && !HadGerman && pInstall(German, 0);
    ok(Installed || HadGerman, "InstallLayoutOrTip failed\n");
    ok(HasGerman(), "The German layout is not loaded\n");

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"HotKeyChange";
    RegisterClassW(&Class);
    HWND Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE, 0, 0, 100, 100,
                                  NULL, NULL, Class.hInstance, NULL);
    SetForegroundWindow(Window);
    Pump(100);
    ok(GetForegroundWindow() == Window, "The window is not in the foreground\n");

    WriteHotKeys(Key, L"2", L"3");
    ok(WaitForHotKey(VK_LCONTROL), "Ctrl+Shift does not switch the language\n");
    LanguageChanges = 0;
    PressWithShift(VK_LMENU);
    Pump(200);
    ok(LanguageChanges == 0, "Alt+Shift still switches the language\n");

    WriteHotKeys(Key, L"1", L"3");
    ok(WaitForHotKey(VK_LMENU), "Alt+Shift does not switch the language\n");
    LanguageChanges = 0;
    PressWithShift(VK_LCONTROL);
    Pump(200);
    ok(LanguageChanges == 0, "Ctrl+Shift still switches the language\n");
    ok(KeysSent, "SendInput failed\n");

    for (ULONG i = 0; i < _countof(ValueNames); i++)
    {
        if (SavedSize[i])
            RegSetValueExW(Key, ValueNames[i], 0, REG_SZ, (const BYTE *)Saved[i], SavedSize[i]);
        else
            RegDeleteValueW(Key, ValueNames[i]);
    }
    RegCloseKey(Key);
    SystemParametersInfoW(SPI_SETLANGTOGGLE, 0, NULL, 0);
    ActivateKeyboardLayout(Original, 0);
    if (Installed)
        pInstall(German, 1);
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
