/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the arrow and Tab keys choose an option on the secure screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

#define SHUTDOWN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer"
#define SHUTDOWN_VALUE L"Shutdown Setting"

typedef DWORD (WINAPI *SHELLSHUTDOWNDIALOG)(HWND, LPCWSTR, DWORD);

static SHELLSHUTDOWNDIALOG Dialog;
static const WORD *Keys;
static ULONG KeyCount;

static LRESULT CALLBACK
TypeKeys(int Code, WPARAM wParam, LPARAM lParam)
{
    HWND Window = (HWND)wParam;
    WCHAR Class[16];
    ULONG i;

    if (Code == HCBT_ACTIVATE && KeyCount && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"#32770"))
    {
        for (i = 0; i < KeyCount; i++)
            PostMessageW(Window, WM_KEYDOWN, Keys[i], 0);
        KeyCount = 0;
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD
Choose(const WORD *List, ULONG Count)
{
    Keys = List;
    KeyCount = Count;
    return Dialog(NULL, NULL, 0);
}

START_TEST(PowerDialogKeys)
{
    static const WORD Enter[] = { VK_RETURN };
    static const WORD Down[] = { VK_DOWN, VK_RETURN };
    static const WORD DownUp[] = { VK_DOWN, VK_UP, VK_RETURN };
    static const WORD Tab[] = { VK_TAB, VK_RETURN };
    DWORD Saved, Size = sizeof(Saved), First, Next;
    LSTATUS HaveSaved;
    HMODULE Module = LoadLibraryW(L"msgina.dll");
    HHOOK Hook;

    Dialog = Module ? (SHELLSHUTDOWNDIALOG)GetProcAddress(Module, "ShellShutdownDialog") : NULL;
    if (!Dialog)
    {
        skip("This system has no msgina.dll\n");
        return;
    }
    HaveSaved = RegGetValueW(HKEY_CURRENT_USER, SHUTDOWN_KEY, SHUTDOWN_VALUE, RRF_RT_REG_DWORD, NULL, &Saved, &Size);
    Hook = SetWindowsHookExW(WH_CBT, TypeKeys, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW failed, error %lu\n", GetLastError());
    if (!Hook)
        return;

    First = Choose(Enter, ARRAYSIZE(Enter));
    ok(First != 0, "Enter chose nothing\n");
    Next = Choose(Down, ARRAYSIZE(Down));
    ok(Next != 0 && Next != First, "Down and Enter chose %lu, Enter alone %lu\n", Next, First);
    First = Choose(Enter, ARRAYSIZE(Enter));
    Next = Choose(DownUp, ARRAYSIZE(DownUp));
    ok(Next == First, "Down, Up and Enter chose %lu, Enter alone %lu\n", Next, First);
    Next = Choose(Tab, ARRAYSIZE(Tab));
    ok(Next != 0 && Next != First, "Tab and Enter chose %lu, Enter alone %lu\n", Next, First);

    UnhookWindowsHookEx(Hook);
    if (HaveSaved == ERROR_SUCCESS)
        RegSetKeyValueW(HKEY_CURRENT_USER, SHUTDOWN_KEY, SHUTDOWN_VALUE, REG_DWORD, &Saved, sizeof(Saved));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, SHUTDOWN_KEY, SHUTDOWN_VALUE);
    FreeLibrary(Module);
}
