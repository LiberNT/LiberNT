/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what the mouse does in open menus
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menuworld.h"

namespace
{

/* The entry under the mouse is marked at once, its menu opens after the time for it */
void TestMouseOver()
{
    COpenMenu Menu;
    POINT Place;

    Menu.Open();
    Menu.Mouse(0, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "over the first", "0 ", "S.Select(5) ");
    Menu.Mouse(0, Menu.PlaceOf(1), 60);
    CHECK_STEP(Menu, "over the second", "1 ", "S.Select(5) ");
    Menu.Settle(Menu.Delay + 200);
    CHECK_STEP(Menu, "waited", "-1 1 ", "object(2) init ");
    Menu.Mouse(0, Menu.PlaceOf(2), Menu.Delay + 200);
    CHECK_STEP(Menu, "over the line", "-1 1 ", "");
    Menu.Mouse(0, Menu.PlaceOf(3), 60);
    CHECK_STEP(Menu, "over the fourth", "-1 3 ", "S.Select(5) ");
    Menu.Settle(Menu.Delay + 200);
    CHECK_STEP(Menu, "waited there", "3 ", "exit ");
    Place.x = 900;
    Place.y = 50;
    Menu.Mouse(0, Place, 60);
    CHECK_STEP(Menu, "outside", "-1 ", "");
    Menu.Close();
}

/* From one menu to the other and out of both. Menu counts from the innermost one, and -1 is outside */
struct MOUSE_STEP
{
    int Menu;
    int Entry;
    BOOL Wait;
    PCSTR Marked;
    PCSTR Heard;
};

void RunMouse(PCSTR Name, const MOUSE_STEP *Steps, UINT Count)
{
    COpenMenu Menu;
    CHAR Step[64];

    Menu.Open();
    for (UINT i = 0; i < Count; i++)
    {
        POINT Place = { 900, 50 };

        if (Steps[i].Menu >= 0)
        {
            Menu.Around = Menu.FindMenu(Steps[i].Menu);
            Place = Menu.PlaceOf(Steps[i].Entry);
        }
        Menu.Mouse(0, Place, Steps[i].Wait ? Menu.Delay + 200 : 60);
        StringCchPrintfA(Step, _countof(Step), "%s %u", Name, i);
        CHECK_STEP(Menu, Step, Steps[i].Marked, Steps[i].Heard);
    }
    Menu.Close();
}

void TestMouseMarks()
{
    /* A line changes nothing, and outside the mark goes */
    static const MOUSE_STEP Alone[] =
    {
        { 0, 0, FALSE, "0 ", "S.Select(5) " },
        { 0, 2, FALSE, "0 ", "" },
        { 0, 0, FALSE, "0 ", "" },
        { -1, 0, FALSE, "-1 ", "" },
        { 0, 2, FALSE, "-1 ", "" },
    };
    /* With an open menu the mark stays outside, but the time still runs */
    static const MOUSE_STEP WithMenu[] =
    {
        { 0, 1, TRUE, "-1 1 ", "S.Select(5) object(2) init " },
        { -1, 0, TRUE, "-1 1 ", "" },
        { 1, 3, FALSE, "-1 3 ", "S.Select(5) " },
        { 1, 2, FALSE, "-1 3 ", "" },
        { -1, 0, FALSE, "-1 3 ", "" },
        { -1, 0, TRUE, "3 ", "exit " },
    };
    /* The grey entry has no mark. It closes the menu of another one like every entry does */
    static const MOUSE_STEP Grey[] =
    {
        { 0, 1, TRUE, "-1 1 ", "S.Select(5) object(2) init " },
        { 1, 5, FALSE, "-1 -1 ", "S.Select(5) " },
        { 1, 5, TRUE, "-1 ", "exit " },
        { 0, 1, TRUE, "-1 1 ", "S.Select(5) init " },
    };
    /* In the inner menu, the outer one has its mark where that menu belongs to */
    static const MOUSE_STEP Inside[] =
    {
        { 0, 1, TRUE, "-1 1 ", "S.Select(5) object(2) init " },
        { 0, 0, FALSE, "0 1 ", "S.Select(5) " },
        { -1, 0, FALSE, "-1 1 ", "" },
        { 0, 2, FALSE, "2 1 ", "S.Select(5) " },
        { 1, 1, FALSE, "2 1 ", "" },
        { 1, 3, FALSE, "2 3 ", "S.Select(5) " },
        { 0, 0, FALSE, "0 1 ", "S.Select(5) S.Select(5) " },
        { 0, 0, TRUE, "0 1 ", "" },
    };

    RunMouse("alone", Alone, _countof(Alone));
    RunMouse("with a menu", WithMenu, _countof(WithMenu));
    RunMouse("grey", Grey, _countof(Grey));
    RunMouse("inside", Inside, _countof(Inside));
}

/* Press and release on one entry run it, and nothing else does */
void TestMouseClick()
{
    COpenMenu Menu;
    POINT Place;

    Menu.Open();
    Menu.Mouse(0, Menu.PlaceOf(0), 60);
    Menu.Mouse(MOUSEEVENTF_LEFTDOWN, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "pressed", "0 ", "S.Select(5) ");
    Menu.Mouse(0, Menu.PlaceOf(3), 60);
    Menu.Mouse(MOUSEEVENTF_LEFTUP, Menu.PlaceOf(3), 60);
    CHECK_STEP(Menu, "released on another", "3 ", "S.Select(5) ");
    Menu.Mouse(0, Menu.PlaceOf(1), 60);
    Menu.Mouse(MOUSEEVENTF_LEFTDOWN, Menu.PlaceOf(1), 60);
    CHECK_STEP(Menu, "pressed on a menu", "-1 1 ", "S.Select(5) object(2) init ");
    Menu.Mouse(MOUSEEVENTF_LEFTUP, Menu.PlaceOf(1), 60);
    CHECK_STEP(Menu, "released on a menu", "-1 1 ", "");
    Menu.Mouse(0, Menu.PlaceOf(0), Menu.Delay + 200);
    CHECK_STEP(Menu, "back to the first", "0 ", "S.Select(5) exit ");
    Menu.Mouse(MOUSEEVENTF_RIGHTDOWN, Menu.PlaceOf(0), 60);
    Menu.Mouse(MOUSEEVENTF_RIGHTUP, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "right button", "0 ", "object(1) ");
    Menu.Mouse(MOUSEEVENTF_LEFTDOWN, Menu.PlaceOf(0), 60);
    Menu.Mouse(MOUSEEVENTF_LEFTUP, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "clicked", "", "exit S.SubMenu(0) S.Select(0) run(1) ");
    Menu.Close();

    COpenMenu Other;

    Other.Open();
    ok_ptr(GetCapture(), Other.Window);
    Place.x = 700;
    Place.y = 460;
    Other.Mouse(0, Place, 60);
    Other.Mouse(MOUSEEVENTF_LEFTDOWN, Place, 60);
    CHECK_STEP(Other, "pressed outside", "", "exit S.SubMenu(0) S.Select(1) ");
    Other.Mouse(MOUSEEVENTF_LEFTUP, Place, 60);
    Other.Close();
}

}

START_TEST(MenuMouse)
{
    CoInitialize(NULL);
    TestMouseOver();
    TestMouseMarks();
    TestMouseClick();
    CoUninitialize();
}
