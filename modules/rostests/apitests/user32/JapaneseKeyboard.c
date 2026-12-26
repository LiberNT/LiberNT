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

static void TestState(void)
{
    ResetModes();
    ok_int(GetKeyState(VK_DBE_SBCSCHAR) & 0x8001, 0x8001);
    ok_int(GetKeyState(VK_DBE_DBCSCHAR) & 0x8001, 0);
    PressKey(SCAN_KANJI, 0);
    ok_int(GetKeyState(VK_DBE_SBCSCHAR) & 0x8001, 0);
    ok_int(GetKeyState(VK_DBE_DBCSCHAR) & 0x8001, 0x8001);

    PressKey(SCAN_KANA, 0);
    ok_int(GetKeyState(VK_DBE_ALPHANUMERIC) & 0x8001, 0);
    ok_int(GetKeyState(VK_DBE_HIRAGANA) & 0x8001, 0x8001);
    PressKey(SCAN_KANA, 0);
    ok_str(Events, "+F2");
}

static void DispatchMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

START_TEST(JapaneseKeyboard)
{
    HKL OldLayout = GetKeyboardLayout(0);
    HWND Window;

    LayoutUnderTest = LoadKeyboardLayoutW(L"00000411", KLF_ACTIVATE);
    ok(LayoutUnderTest != NULL, "LoadKeyboardLayoutW failed: %lu\n", GetLastError());
    ActivateKeyboardLayout(LayoutUnderTest, 0);
    if (!is_reactos() && MapVirtualKeyW(SCAN_KANJI, MAPVK_VSC_TO_VK) != VK_DBE_SBCSCHAR)
    {
        skip("Windows does not use the 106-key layout\n");
        ActivateKeyboardLayout(OldLayout, 0);
        return;
    }

    ok_int(MapVirtualKeyW(SCAN_KANJI, MAPVK_VSC_TO_VK), VK_DBE_SBCSCHAR);
    ok_int(MapVirtualKeyW(SCAN_CAPS, MAPVK_VSC_TO_VK), VK_DBE_ALPHANUMERIC);
    ok_int(MapVirtualKeyW(SCAN_KANA, MAPVK_VSC_TO_VK), VK_DBE_HIRAGANA);
    ok_int(MapVirtualKeyW(VK_KANJI, MAPVK_VK_TO_VSC), 0);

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

    if (GetForegroundWindow() == Window)
    {
        TestKeys();
        TestReleaseOrder();
        TestState();
    }
    DestroyWindow(Window);
    ActivateKeyboardLayout(OldLayout, 0);
}
