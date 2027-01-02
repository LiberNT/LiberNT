/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what keys do in open menus and in a menu bar
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menuworld.h"

namespace
{

struct KEY_STEP
{
    WORD Key;
    PCSTR Marked;
    PCSTR Heard;
};

void RunKeys(PCSTR Name, const KEY_STEP *Steps, UINT Count)
{
    COpenMenu Menu;
    CHAR Step[64];

    Menu.Open();
    CHECK_STEP(Menu, Name, "-1 ", "");
    for (UINT i = 0; i < Count; i++)
    {
        Menu.Key(Steps[i].Key);
        StringCchPrintfA(Step, _countof(Step), "%s %u, key 0x%x", Name, i, Steps[i].Key);
        CHECK_STEP(Menu, Step, Steps[i].Marked, Steps[i].Heard);
    }
    Menu.Close();
}

/* Up and down go over the line and the grey entry and round the ends */
void TestUpAndDown()
{
    static const KEY_STEP Steps[] =
    {
        { VK_DOWN, "0 ", "S.Select(5) " },
        { VK_DOWN, "1 ", "S.Select(5) " },
        { VK_DOWN, "3 ", "S.Select(5) " },
        { VK_UP, "1 ", "S.Select(5) " },
        { VK_UP, "0 ", "S.Select(5) " },
        { VK_LEFT, "0 ", "S.Select(3) " },
        { VK_RIGHT, "0 ", "S.Select(4) " },
        { VK_ESCAPE, "", "exit S.SubMenu(0) " },
    };

    RunKeys("up and down", Steps, _countof(Steps));
}

/* Right opens, left and Escape close one level */
void TestLevels()
{
    static const KEY_STEP Steps[] =
    {
        { VK_DOWN, "0 ", "S.Select(5) " },
        { VK_DOWN, "1 ", "S.Select(5) " },
        { VK_RIGHT, "0 1 ", "object(2) init S.Select(5) " },
        { VK_DOWN, "1 1 ", "S.Select(5) " },
        { VK_RIGHT, "0 1 1 ", "object(22) init S.Select(5) " },
        { VK_LEFT, "1 1 ", "exit " },
        { VK_RIGHT, "0 1 1 ", "init S.Select(5) " },
        { VK_ESCAPE, "1 1 ", "exit " },
        { VK_ESCAPE, "1 ", "exit " },
        { VK_ESCAPE, "", "exit S.SubMenu(0) " },
    };

    RunKeys("levels", Steps, _countof(Steps));
}

/* Return opens the menu of an entry or runs the entry, which closes everything first */
void TestReturn()
{
    static const KEY_STEP Steps[] =
    {
        { VK_DOWN, "0 ", "S.Select(5) " },
        { VK_DOWN, "1 ", "S.Select(5) " },
        { VK_RETURN, "0 1 ", "object(2) init S.Select(5) " },
        { VK_RETURN, "", "exit exit S.SubMenu(0) S.Select(0) run(21) " },
    };

    RunKeys("return", Steps, _countof(Steps));
}

/* A letter goes to its entry, opens its menu or runs it */
void TestLetters()
{
    static const KEY_STEP Steps[] =
    {
        { 'D', "-1 ", "" },
        { 'X', "-1 ", "" },
        { 'G', "3 ", "S.Select(5) " },
        { 'G', "4 ", "S.Select(5) " },
        { 'G', "3 ", "S.Select(5) " },
        { 'B', "0 1 ", "S.Select(5) object(2) init S.Select(5) " },
        { 'O', "", "S.Select(5) exit exit S.SubMenu(0) S.Select(0) run(21) " },
    };

    RunKeys("letters", Steps, _countof(Steps));
}

/* Alt closes every level */
void TestAlt()
{
    static const KEY_STEP Steps[] =
    {
        { 'B', "0 1 ", "S.Select(5) object(2) init S.Select(5) " },
        { VK_MENU, "", "exit exit S.SubMenu(0) S.Select(1) " },
    };

    RunKeys("alt", Steps, _countof(Steps));
}

/* A new answer of the owner about one entry, and about all */
void TestRefresh()
{
    static const struct { UINT Mask, Id; DWORD Flags; HRESULT Result; } Rows[] =
    {
        { SMDM_HMENU, 2, 0, S_FALSE },
        { SMDM_HMENU, 2, SMINV_ID, S_FALSE },
        { SMDM_HMENU, 77, SMINV_REFRESH | SMINV_ID, S_FALSE },
        { 0, 2, SMINV_REFRESH | SMINV_ID, S_FALSE },
        { SMDM_SHELLFOLDER, 2, SMINV_REFRESH | SMINV_ID, S_FALSE },
        { SMDM_HMENU, 2, SMINV_REFRESH | SMINV_ID, S_OK },
        { SMDM_HMENU, 2, SMINV_REFRESH, S_FALSE },
    };
    COpenMenu Menu;
    SMDATA Data = {};
    TBBUTTON Button = {};
    HWND Buttons = NULL;

    Menu.Open();
    Menu.Key('B');
    CHECK_STEP(Menu, "b", "0 1 ", "S.Select(5) object(2) init S.Select(5) ");
    Menu.Key(VK_ESCAPE);
    CHECK_STEP(Menu, "escape", "1 ", "exit ");
    for (UINT i = 0; i < _countof(Rows); i++)
    {
        const BOOL Again = i >= 5;

        Data.dwMask = Rows[i].Mask;
        Data.hmenu = Menu.Entries;
        Data.uId = Rows[i].Id;
        winetest_push_context("refresh %u", i);
        ok_hex(Menu.Band->InvalidateItem(&Data, Rows[i].Flags), Rows[i].Result);
        Menu.Settle(30);
        CHECK_STEP(Menu, "refreshed", Again ? "-1 " : "1 ", "");
        Menu.Key(Again ? 'B' : VK_RIGHT);
        CHECK_STEP(Menu, "opened", "0 1 ", Again ? "S.Select(5) object(2) init S.Select(5) " : "init S.Select(5) ");
        Menu.Key(VK_ESCAPE);
        CHECK_STEP(Menu, "closed", "1 ", "exit ");
        winetest_pop_context();
    }

    ModifyMenuW(Menu.Entries, 3, MF_BYCOMMAND | MF_STRING | MF_GRAYED, 3, L"&Gamma");
    Data.dwMask = SMDM_HMENU;
    Data.uId = 3;
    ok_hex(Menu.Band->InvalidateItem(&Data, SMINV_REFRESH | SMINV_ID), S_OK);
    EnumChildWindows(Menu.Window, CMenuWorld::FindButtons, reinterpret_cast<LPARAM>(&Buttons));
    ok_int(static_cast<int>(SendMessageW(Buttons, TB_BUTTONCOUNT, 0, 0)), 7);
    SendMessageW(Buttons, TB_GETBUTTON, 3, reinterpret_cast<LPARAM>(&Button));
    ok_int(Button.idCommand, 3);
    ok_int(Button.fsState & (TBSTATE_ENABLED | TBSTATE_HIDDEN), 0);
    SendMessageW(Buttons, TB_GETBUTTON, 4, reinterpret_cast<LPARAM>(&Button));
    ok_int(Button.idCommand, 4);
    ok_int(Button.fsState & (TBSTATE_ENABLED | TBSTATE_HIDDEN), TBSTATE_ENABLED);
    Menu.Close();
}

/* A band takes the keys and leaves everything else alone, until the program goes to the back */
void TestMessages()
{
    static const UINT Others[] = { WM_NULL, WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_TIMER, WM_PAINT, WM_SYSKEYDOWN, WM_DEADCHAR, WM_CANCELMODE, WM_USER + 5 };
    COpenMenu Menu;
    MSG Message = {};
    LRESULT Answer = 77;

    Menu.Open();
    for (UINT i = 0; i < _countof(Others); i++)
    {
        Message.hwnd = Menu.OwnerWindow;
        Message.message = Others[i];
        winetest_push_context("message 0x%x", Others[i]);
        ok_hex(Menu.Loop->IsMenuMessage(&Message), S_FALSE);
        ok_hex(Menu.Loop->TranslateMenuMessage(&Message, &Answer), S_FALSE);
        ok_int(Message.message, Others[i]);
        ok_int(Answer, 77);
        winetest_pop_context();
    }
    EnumChildWindows(Menu.Window, CMenuWorld::FindButtons, reinterpret_cast<LPARAM>(&Message.hwnd));
    Message.message = WM_KEYDOWN;
    Message.wParam = VK_DOWN;
    ok_hex(Menu.Loop->IsMenuMessage(&Message), S_OK);
    Menu.Settle(20);
    CHECK_STEP(Menu, "down by hand", "0 ", "S.Select(5) ");
    Message.message = WM_ACTIVATE;
    Message.wParam = WA_ACTIVE;
    ok_hex(Menu.Loop->TranslateMenuMessage(&Message, &Answer), S_FALSE);
    CHECK_STEP(Menu, "to the front", "0 ", "");
    Message.wParam = WA_INACTIVE;
    ok_hex(Menu.Loop->IsMenuMessage(&Message), S_FALSE);
    CHECK_STEP(Menu, "asked for the back", "0 ", "");
    ok_hex(Menu.Loop->TranslateMenuMessage(&Message, &Answer), S_FALSE);
    CHECK_STEP(Menu, "to the back", "", "exit S.SubMenu(0) S.Select(1) ");
    ok_hex(Menu.Loop->IsMenuMessage(&Message), E_FAIL);
    Menu.Close();
}

/* The left button opens a menu of the bar when it goes down, and closes it the next time. The pauses keep this from being a double click */
void TestBarPress()
{
    CMenuBar Bar;

    Bar.Open();
    Bar.Hover(1);
    CHECK_STEP(Bar, "over the second", "", "");
    Bar.Mouse(MOUSEEVENTF_RIGHTDOWN, Bar.PlaceOf(1), 60);
    CHECK_STEP(Bar, "right pressed", "", "");
    Bar.Mouse(MOUSEEVENTF_RIGHTUP, Bar.PlaceOf(1), 60);
    CHECK_STEP(Bar, "right released", "", "object(2) ");
    Bar.Press(1);
    CHECK_STEP(Bar, "pressed", "-1 ", "object(2) init ");
    Bar.Release(1);
    Bar.Settle(GetDoubleClickTime() + 100);
    CHECK_STEP(Bar, "released", "-1 ", "");
    Bar.Press(1);
    CHECK_STEP(Bar, "pressed again", "", "exit ");
    Bar.Release(1);
    Bar.Settle(GetDoubleClickTime() + 100);
    CHECK_STEP(Bar, "released again", "", "");
    Bar.Press(1);
    CHECK_STEP(Bar, "pressed a third time", "-1 ", "init ");
    Bar.Release(1);
    CHECK_STEP(Bar, "released a third time", "-1 ", "");
    Bar.Mouse(0, Bar.PlaceOf(3), 300);
    CHECK_STEP(Bar, "over one without a menu", "", "exit ");
    Bar.Close();
}

/* On the way to a neighbour the open menu closes. Who opens the next one, the band or the window around it, is not looked at here */
void TestBarNeighbour()
{
    for (UINT i = 0; i < 3; i++)
    {
        CMenuBar Bar;

        Bar.Open();
        Bar.Hover(1);
        Bar.Press(1);
        Bar.Release(1);
        CHECK_STEP(Bar, "pressed", "-1 ", "object(2) init ");
        if (i)
            Bar.Key(i == 1 ? VK_RIGHT : VK_LEFT);
        else
            Bar.Hover(2);
        ok(!strncmp(g_Log, "exit ", 5), "way %u: heard '%s'\n", i, g_Log);
        Bar.Close();
    }
}

/* An entry of the bar without a menu runs when the button comes up */
void TestBarRun()
{
    CMenuBar Bar;

    Bar.Open();
    Bar.Hover(0);
    Bar.Press(0);
    CHECK_STEP(Bar, "pressed", "", "");
    Bar.Release(0);
    CHECK_STEP(Bar, "released", "", "run(1) ");
    Bar.Close();
}

/* After Escape the bar still has the keys. They reach it as long as its host lets them */
void TestBarKeys()
{
    CMenuBar Bar;
    MSG Message = {};

    Bar.Open();
    ok_hex(Bar.Input->HasFocusIO(), S_FALSE);
    Bar.Hover(1);
    Bar.Key(VK_DOWN);
    CHECK_STEP(Bar, "down before anything is open", "", "");
    Bar.Press(1);
    Bar.Release(1);
    ok_hex(Bar.Input->HasFocusIO(), S_OK);
    CHECK_STEP(Bar, "pressed", "-1 ", "object(2) init ");
    Bar.Key(VK_DOWN);
    CHECK_STEP(Bar, "down", "0 ", "");
    Bar.Key(VK_ESCAPE);
    CHECK_STEP(Bar, "escape", "", "exit ");
    ok_hex(Bar.Input->HasFocusIO(), S_OK);
    Bar.Key(VK_DOWN);
    CHECK_STEP(Bar, "down after escape", "0 ", "init ");
    Bar.Key(VK_ESCAPE);
    CHECK_STEP(Bar, "escape again", "", "exit ");
    Bar.Key(VK_UP);
    CHECK_STEP(Bar, "up after escape", "0 ", "init ");
    Bar.Key(VK_ESCAPE);
    CHECK_STEP(Bar, "escape once more", "", "exit ");
    Bar.Key('G');
    CHECK_STEP(Bar, "g", "0 ", "object(3) init ");
    Bar.Key('O');
    CHECK_STEP(Bar, "o", "", "exit run(32) ");
    ok_hex(Bar.Input->UIActivateIO(FALSE, NULL), S_FALSE);
    ok_hex(Bar.Input->HasFocusIO(), S_FALSE);
    Message.hwnd = Bar.OwnerWindow;
    ok_hex(Bar.Loop->IsMenuMessage(&Message), E_FAIL);
    ok_hex(Bar.Input->UIActivateIO(TRUE, NULL), S_FALSE);
    ok_hex(Bar.Input->HasFocusIO(), S_OK);
    ok_hex(Bar.Loop->IsMenuMessage(&Message), S_FALSE);
    Bar.Close();
}

/* Alt and a letter */
void TestBarLetter()
{
    CMenuBar Bar;
    MSG Message = {};

    Bar.Open();
    Message.hwnd = Bar.OwnerWindow;
    Message.message = WM_SYSKEYDOWN;
    Message.wParam = 'B';
    Message.lParam = 0x20000001;
    ok_hex(Bar.Loop->IsMenuMessage(&Message), E_FAIL);
    Message.message = WM_SYSCHAR;
    Message.wParam = 'x';
    ok_hex(Bar.Loop->IsMenuMessage(&Message), E_FAIL);
    CHECK_STEP(Bar, "x", "", "");
    Message.wParam = 'b';
    ok_hex(Bar.Loop->IsMenuMessage(&Message), S_OK);
    Bar.Settle(60);
    CHECK_STEP(Bar, "b", "0 ", "object(2) init ");
    Bar.Key(VK_MENU);
    CHECK_STEP(Bar, "alt", "", "exit ");
    Bar.Close();
}

}

START_TEST(MenuInput)
{
    CoInitialize(NULL);
    TestUpAndDown();
    TestLevels();
    TestReturn();
    TestLetters();
    TestAlt();
    TestRefresh();
    TestMessages();
    TestBarPress();
    TestBarNeighbour();
    TestBarRun();
    TestBarKeys();
    TestBarLetter();
    CoUninitialize();
}
