/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the mode keys of the Japanese keyboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <imm.h>
#include <ime.h>
#include <strsafe.h>

#define SCAN_KANJI      0x29
#define SCAN_CAPS       0x3A
#define SCAN_KANA       0x70
#define SCAN_CONVERT    0x79
#define SCAN_NONCONVERT 0x7B

#define MOD_COUNT 8

static const WORD ModifierScans[] = { 0x2A, 0x1D, 0x38 };
static const WORD ModeKeys[] =
{
    VK_DBE_ALPHANUMERIC, VK_DBE_KATAKANA, VK_DBE_HIRAGANA, VK_DBE_SBCSCHAR, VK_DBE_DBCSCHAR,
    VK_DBE_ROMAN, VK_DBE_NOROMAN, VK_DBE_CODEINPUT, VK_DBE_NOCODEINPUT
};
static const WORD ChangedKeys[] =
{
    VK_DBE_ALPHANUMERIC, VK_DBE_KATAKANA, VK_DBE_HIRAGANA, VK_DBE_SBCSCHAR, VK_DBE_DBCSCHAR,
    VK_DBE_ROMAN, VK_DBE_NOROMAN, VK_DBE_CODEINPUT, VK_DBE_NOCODEINPUT,
    VK_DBE_ENTERWORDREGISTERMODE, VK_DBE_ENTERIMECONFIGMODE,
    VK_CAPITAL, VK_KANA, VK_KANJI, VK_CONVERT, VK_NONCONVERT
};
static char Events[256];
static HKL LayoutUnderTest;

static BOOL IsModifier(WPARAM Vk)
{
    return Vk == VK_SHIFT || Vk == VK_CONTROL || Vk == VK_MENU;
}

static void CollectEvents(void)
{
    char Event[16];
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE))
    {
        if (IsModifier(Msg.wParam))
            continue;
        StringCbPrintfA(Event, sizeof(Event), "%s%s%c%02X", Events[0] ? " " : "",
                        Msg.message >= WM_SYSKEYDOWN ? "s" : "",
                        Msg.message == WM_KEYDOWN || Msg.message == WM_SYSKEYDOWN ? '+' : '-',
                        (UINT)Msg.wParam);
        StringCbCatA(Events, sizeof(Events), Event);
    }
}

static void SendScan(WORD Scan, BOOL Up)
{
    INPUT Input = { INPUT_KEYBOARD };

    Input.ki.wScan = Scan;
    Input.ki.dwFlags = KEYEVENTF_SCANCODE | (Up ? KEYEVENTF_KEYUP : 0);
    if (SendInput(1, &Input, sizeof(Input)) != 1)
        ok(FALSE, "SendInput failed: %lu\n", GetLastError());
    CollectEvents();
}

static void SendModifiers(UINT Modifiers, BOOL Up)
{
    UINT i;

    for (i = 0; i < RTL_NUMBER_OF(ModifierScans); ++i)
    {
        if (Modifiers & (1 << i))
            SendScan(ModifierScans[i], Up);
    }
}

static void PressKey(WORD Scan, UINT Modifiers)
{
    Events[0] = 0;
    SendModifiers(Modifiers, FALSE);
    SendScan(Scan, FALSE);
    SendScan(Scan, TRUE);
    SendModifiers(Modifiers, TRUE);
}

static void SetMode(WORD Scan, UINT Modifiers, BYTE Vk)
{
    UINT i;

    for (i = 0; i < 2; ++i)
    {
        PressKey(Scan, Modifiers);
        if (GetKeyState(Vk) & 0x8000)
            return;
    }
    ok(FALSE, "mode key %02x is not down\n", Vk);
}

static void ResetModes(void)
{
    ActivateKeyboardLayout(LayoutUnderTest, 0);
    SetMode(SCAN_KANJI, 0, VK_DBE_SBCSCHAR);
    SetMode(SCAN_CAPS, 0, VK_DBE_ALPHANUMERIC);
    SetMode(SCAN_KANA, 4, VK_DBE_NOROMAN);
    SetMode(SCAN_CAPS, 6, VK_DBE_NOCODEINPUT);
}

static void TestKeys(void)
{
    static const struct
    {
        WORD Scan;
        const char *Expected[MOD_COUNT];
    } Tests[] =
    {
        { SCAN_KANJI, { "-F3 +F4", "-F3 +F4", "-F3 +F4", "-F3 +F4", "s+19 s-19", "s-F3 s+F4", "+F8 -F8", "+F8 -F8" } },
        { SCAN_CAPS, { "+F0", "+14 -14", "+F0", "+F0", "s+F0", "s+F0", "-FB +FA", "-FB +FA" } },
        { SCAN_KANA, { "-F0 +F2", "-F0 +F1", "-F0 +F2", "+15 -15", "s-F6 s+F5", "s-F6 s+F5", "-F6 +F5", "" } },
        {
            SCAN_CONVERT,
            { "+1C -1C", "+1C -1C", "+1C -1C", "+1C -1C",
              "s+1C s-1C", "s+1C s-1C", "+1C -1C", "+1C -1C" }
        },
        {
            SCAN_NONCONVERT,
            { "+1D -1D", "+1D -1D", "+1D -1D", "+1D -1D",
              "s+1D s-1D", "s+1D s-1D", "+F7 -F7", "+F7 -F7" }
        },
    };
    UINT i, Modifiers;

    for (i = 0; i < RTL_NUMBER_OF(Tests); ++i)
    {
        for (Modifiers = 0; Modifiers < MOD_COUNT; ++Modifiers)
        {
            winetest_push_context("scan %02x, modifiers %u", Tests[i].Scan, Modifiers);
            ResetModes();
            PressKey(Tests[i].Scan, Modifiers);
            ok_str(Events, Tests[i].Expected[Modifiers]);
            if (!strcmp(Events, "+14 -14") || !strcmp(Events, "+15 -15"))
                PressKey(Tests[i].Scan, Modifiers);
            winetest_pop_context();
        }
    }
}

static void TestReleaseOrder(void)
{
    static const struct
    {
        WORD Scan;
        UINT Modifiers;
        const char *ModifierFirst, *KeyFirst;
    } Tests[] =
    {
        { SCAN_KANJI, 4, "s+19", "-F3 +F4 s-19" },
        { SCAN_KANJI, 6, "+F8", "-F3 +F4 -F8" },
        { SCAN_CAPS, 1, "+14 -14", "+F0 -14" },
        { SCAN_KANA, 3, "+15 -15", "-F0 +F2 -15" },
        { SCAN_NONCONVERT, 6, "+F7 -1D", "+1D -F7" },
    };
    UINT i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); ++i)
    {
        winetest_push_context("scan %02x, modifiers %u", Tests[i].Scan, Tests[i].Modifiers);
        ResetModes();
        Events[0] = 0;
        SendModifiers(Tests[i].Modifiers, FALSE);
        SendScan(Tests[i].Scan, FALSE);
        SendModifiers(Tests[i].Modifiers, TRUE);
        SendScan(Tests[i].Scan, TRUE);
        ok_str(Events, Tests[i].ModifierFirst);

        ResetModes();
        Events[0] = 0;
        SendScan(Tests[i].Scan, FALSE);
        SendModifiers(Tests[i].Modifiers, FALSE);
        SendScan(Tests[i].Scan, TRUE);
        SendModifiers(Tests[i].Modifiers, TRUE);
        ok_str(Events, Tests[i].KeyFirst);

        if (Tests[i].Scan == SCAN_CAPS || Tests[i].Scan == SCAN_KANA)
            PressKey(Tests[i].Scan, Tests[i].Modifiers);
        winetest_pop_context();
    }
}

static DWORD WINAPI NewThread(PVOID Vk)
{
    return GetKeyState((INT)(ULONG_PTR)Vk) & 1;
}

static UINT GetAsyncState(WORD Vk)
{
    HANDLE Thread = CreateThread(NULL, 0, NewThread, (PVOID)(ULONG_PTR)Vk, 0, NULL);
    DWORD State = ~0UL;

    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &State);
    CloseHandle(Thread);
    return State | (GetAsyncKeyState(Vk) & 0x8000);
}

static void TestState(void)
{
    ResetModes();
    ok_int(GetKeyState(VK_DBE_SBCSCHAR) & 0x8001, 0x8001);
    ok_int(GetKeyState(VK_DBE_DBCSCHAR) & 0x8001, 0);
    PressKey(SCAN_KANJI, 0);
    ok_int(GetKeyState(VK_DBE_SBCSCHAR) & 0x8001, 0);
    ok_int(GetKeyState(VK_DBE_DBCSCHAR) & 0x8001, 0x8001);
    ok_int(GetAsyncState(VK_DBE_SBCSCHAR), 0);
    ok_int(GetAsyncState(VK_DBE_DBCSCHAR), 0x8001);

    PressKey(SCAN_KANA, 0);
    ok_int(GetKeyState(VK_DBE_ALPHANUMERIC) & 0x8001, 0);
    ok_int(GetKeyState(VK_DBE_HIRAGANA) & 0x8001, 0x8001);
    ok_int(GetAsyncState(VK_DBE_ALPHANUMERIC), 0);
    ok_int(GetAsyncState(VK_DBE_HIRAGANA), 0x8001);
    PressKey(SCAN_KANA, 0);
    ok_str(Events, "+F2");
}

static void SendKey(WORD Vk, BOOL Up)
{
    INPUT Input = { INPUT_KEYBOARD };

    Input.ki.wVk = Vk;
    Input.ki.dwFlags = Up ? KEYEVENTF_KEYUP : 0;
    if (SendInput(1, &Input, sizeof(Input)) != 1)
        ok(FALSE, "SendInput failed: %lu\n", GetLastError());
    CollectEvents();
}

static void ClearKey(WORD Vk)
{
    BYTE States[256];

    if (GetAsyncState(Vk) & 0x8000)
        SendKey(Vk, TRUE);
    if (GetAsyncState(Vk) & 1)
    {
        SendKey(Vk, FALSE);
        SendKey(Vk, TRUE);
    }
    ok_int(GetKeyboardState(States), TRUE);
    States[Vk] = 0;
    ok_int(SetKeyboardState(States), TRUE);
    ok_int(GetKeyState(Vk) & 0x8001, 0);
    ok_int(GetAsyncState(Vk), 0);
}

static void TestPlainKeys(HKL UsLayout, HKL Layout, const WORD *Keys, UINT Count)
{
    char Expected[16];
    UINT i;

    for (i = 0; i < Count; ++i)
    {
        winetest_push_context("layout %p, key %02x", Layout, Keys[i]);
        ActivateKeyboardLayout(UsLayout, 0);
        ClearKey(Keys[i]);
        ActivateKeyboardLayout(Layout, 0);
        Events[0] = 0;
        SendKey(Keys[i], FALSE);
        ok_int(GetKeyState(Keys[i]) & 0x8001, 0x8001);
        ok_int(GetAsyncState(Keys[i]), 0x8001);
        SendKey(Keys[i], TRUE);
        ok_int(GetKeyState(Keys[i]) & 0x8001, 1);
        ok_int(GetAsyncState(Keys[i]), 1);
        StringCbPrintfA(Expected, sizeof(Expected), "+%02X -%02X", Keys[i], Keys[i]);
        ok_str(Events, Expected);
        ActivateKeyboardLayout(UsLayout, 0);
        ClearKey(Keys[i]);
        winetest_pop_context();
    }
}

static void TestModeSelection(HKL UsLayout)
{
    static const struct
    {
        WORD Scan;
        UINT Modifiers;
        WORD Keys[3];
        const char *Expected[8];
    } Tests[] =
    {
        { SCAN_KANJI, 0, { VK_DBE_SBCSCHAR, VK_DBE_DBCSCHAR }, { "-F3 +F4", "-F3 +F4", "-F4 +F3", "-F3 +F4" } },
        { SCAN_KANA, 4, { VK_DBE_ROMAN, VK_DBE_NOROMAN }, { "s-F6 s+F5", "s-F5 s+F6", "s-F6 s+F5", "s-F6 s+F5" } },
        { SCAN_CAPS, 6, { VK_DBE_CODEINPUT, VK_DBE_NOCODEINPUT }, { "-FB +FA", "-FA +FB", "-FB +FA", "-FB +FA" } },
        {
            SCAN_CAPS, 0, { VK_DBE_ALPHANUMERIC, VK_DBE_KATAKANA, VK_DBE_HIRAGANA },
            { "-F0 +F0", "+F0", "-F1 +F0", "+F0", "-F2 +F0", "+F0", "-F2 +F0", "+F0" }
        },
        {
            SCAN_KANA, 0, { VK_DBE_ALPHANUMERIC, VK_DBE_KATAKANA, VK_DBE_HIRAGANA },
            { "-F0 +F2", "-F0 +F2", "-F1 +F2", "-F0 +F2", "+F2", "+F2", "+F2", "+F2" }
        },
        {
            SCAN_KANA, 1, { VK_DBE_ALPHANUMERIC, VK_DBE_KATAKANA, VK_DBE_HIRAGANA },
            { "-F0 +F1", "-F0 +F1", "+F1", "+F1", "-F2 +F1", "-F0 +F1", "+F1", "+F1" }
        },
    };
    UINT i, j, Locked;

    for (i = 0; i < RTL_NUMBER_OF(Tests); ++i)
    {
        for (Locked = 0; Locked < RTL_NUMBER_OF(Tests[i].Expected) && Tests[i].Expected[Locked]; ++Locked)
        {
            winetest_push_context("scan %02x, modifiers %u, locked %u", Tests[i].Scan, Tests[i].Modifiers, Locked);
            ActivateKeyboardLayout(UsLayout, 0);
            for (j = 0; j < RTL_NUMBER_OF(Tests[i].Keys) && Tests[i].Keys[j]; ++j)
            {
                ClearKey(Tests[i].Keys[j]);
                if (Locked & (1 << j))
                {
                    SendKey(Tests[i].Keys[j], FALSE);
                    SendKey(Tests[i].Keys[j], TRUE);
                }
            }
            ActivateKeyboardLayout(LayoutUnderTest, 0);
            PressKey(Tests[i].Scan, Tests[i].Modifiers);
            ok_str(Events, Tests[i].Expected[Locked]);
            ActivateKeyboardLayout(UsLayout, 0);
            for (j = 0; j < RTL_NUMBER_OF(Tests[i].Keys) && Tests[i].Keys[j]; ++j)
                ClearKey(Tests[i].Keys[j]);
            winetest_pop_context();
        }
    }
}

static BOOL IsAnyKeyDown(void)
{
    UINT i;

    for (i = 0; i < RTL_NUMBER_OF(ChangedKeys); ++i)
    {
        if (GetAsyncKeyState(ChangedKeys[i]) & 0x8000)
            return TRUE;
    }
    for (i = VK_SHIFT; i <= VK_MENU; ++i)
    {
        if (GetAsyncKeyState(i) & 0x8000)
            return TRUE;
    }
    return FALSE;
}

static void SaveKeys(UINT *States)
{
    UINT i;

    for (i = 0; i < RTL_NUMBER_OF(ChangedKeys); ++i)
        States[i] = GetAsyncState(ChangedKeys[i]);
}

static void RestoreKeys(HKL UsLayout, const UINT *States)
{
    UINT i;

    ActivateKeyboardLayout(UsLayout, 0);
    for (i = 0; i < RTL_NUMBER_OF(ChangedKeys); ++i)
    {
        winetest_push_context("restore key %02x", ChangedKeys[i]);
        ClearKey(ChangedKeys[i]);
        if (States[i] & 1)
        {
            SendKey(ChangedKeys[i], FALSE);
            SendKey(ChangedKeys[i], TRUE);
        }
        winetest_pop_context();
    }
    for (i = 0; i < RTL_NUMBER_OF(ChangedKeys); ++i)
    {
        winetest_push_context("restored key %02x", ChangedKeys[i]);
        ok_int(GetAsyncState(ChangedKeys[i]), States[i]);
        winetest_pop_context();
    }
}

static void DispatchMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void TestJapaneseLayout(HKL UsLayout)
{
    static const WORD UnconvertedKeys[] =
    {
        VK_DBE_KATAKANA, VK_DBE_DBCSCHAR, VK_DBE_ROMAN, VK_DBE_NOROMAN, VK_DBE_CODEINPUT, VK_DBE_NOCODEINPUT
    };

    ok_int(MapVirtualKeyW(SCAN_KANJI, MAPVK_VSC_TO_VK), VK_DBE_SBCSCHAR);
    ok_int(MapVirtualKeyW(SCAN_CAPS, MAPVK_VSC_TO_VK), VK_DBE_ALPHANUMERIC);
    ok_int(MapVirtualKeyW(SCAN_KANA, MAPVK_VSC_TO_VK), VK_DBE_HIRAGANA);
    ok_int(MapVirtualKeyW(VK_KANJI, MAPVK_VK_TO_VSC), 0);
    TestPlainKeys(UsLayout, LayoutUnderTest, UnconvertedKeys, RTL_NUMBER_OF(UnconvertedKeys));
    TestModeSelection(UsLayout);
    TestKeys();
    TestReleaseOrder();
    TestState();
}

START_TEST(JapaneseKeyboard)
{
    UINT States[RTL_NUMBER_OF(ChangedKeys)];
    HKL OldLayout = GetKeyboardLayout(0), UsLayout;
    HWND Window;

    UsLayout = LoadKeyboardLayoutW(L"00000409", 0);
    ok(UsLayout != NULL, "LoadKeyboardLayoutW failed: %lu\n", GetLastError());
    LayoutUnderTest = LoadKeyboardLayoutW(L"00000411", KLF_ACTIVATE);
    ok(LayoutUnderTest != NULL, "LoadKeyboardLayoutW failed: %lu\n", GetLastError());

    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"Japanese keyboard", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             50, 50, 300, 200, NULL, NULL, NULL, NULL);
    ImmAssociateContext(Window, NULL);
    SetForegroundWindow(Window);
    SetFocus(Window);
    DispatchMessages();
    ActivateKeyboardLayout(LayoutUnderTest, 0);
    DispatchMessages();
    ok(GetForegroundWindow() == Window, "the test window is not in the foreground\n");
    ok(GetKeyboardLayout(0) == LayoutUnderTest, "the layout is %p\n", GetKeyboardLayout(0));
    ok(GetFocus() == Window, "the test window has no focus\n");

    if (IsAnyKeyDown())
    {
        skip("a key is held down\n");
    }
    else if (GetForegroundWindow() == Window)
    {
        SaveKeys(States);
        TestPlainKeys(UsLayout, UsLayout, ModeKeys, RTL_NUMBER_OF(ModeKeys));
        ActivateKeyboardLayout(LayoutUnderTest, 0);
        if (is_reactos() || MapVirtualKeyW(SCAN_KANJI, MAPVK_VSC_TO_VK) == VK_DBE_SBCSCHAR)
            TestJapaneseLayout(UsLayout);
        else
            skip("Windows does not use the 106-key layout\n");
        RestoreKeys(UsLayout, States);
    }
    ActivateKeyboardLayout(OldLayout, 0);
    DispatchMessages();
    DestroyWindow(Window);
}
