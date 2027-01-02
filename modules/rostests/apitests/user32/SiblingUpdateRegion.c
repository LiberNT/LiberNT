/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which parts of a parent and of two overlapping children become invalid when one child changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PARENT_CLIPS 8
#define CHILD_CLIPS 4
#define SIBLING_CLIPS 2
#define SIBLING_ABOVE 1

typedef enum _ACTION
{
    ActionFrame,
    ActionGrow,
    ActionShrink,
    ActionMove,
    ActionNoCopyBits,
    ActionZOrder,
    ActionStyle,
    ActionHide,
    ActionShow,
    ActionRedrawAll,
    ActionRedraw,
    ActionMovePending,
    ActionFramePending,
    ActionFrameTransparent,
    ActionFrameRegion,
    ActionCount
} ACTION;

static const PCSTR ActionNames[ActionCount] =
{
    "frame change", "grow", "shrink", "move", "SWP_NOCOPYBITS", "Z order", "border removed", "hide", "show",
    "RDW_ALLCHILDREN", "RedrawWindow", "move with an invalid part", "frame change with an invalid part",
    "frame change of a transparent child", "frame change of a child with a region"
};

/* Cases has one bit for every combination of the four flags above */
static const struct
{
    ACTION Action;
    WORD Cases;
    PCSTR Parent;
    PCSTR Child;
    PCSTR Sibling;
} Expected[] =
{
    { ActionFrame, 0x035f, "10,60,130,61 10,61,11,83 129,61,130,83 10,83,130,84",
      "", "0,9,54,10 53,10,54,22" },
    { ActionFrame, 0x00a0, "10,60,75,61 10,61,11,74 10,74,11,83 129,74,130,83 10,83,130,84",
      "", "" },
    { ActionFrame, 0x0c00, "10,60,75,61 10,61,11,74 10,74,11,83 129,74,130,83 10,83,130,84",
      "", "0,9,54,10 53,10,54,22" },
    { ActionFrame, 0xf000, "",
      "", "" },
    { ActionGrow, 0x035f, "10,60,140,61 10,61,11,83 129,61,140,83 10,83,140,90",
      "118,0,128,22 0,22,128,28", "0,9,64,10 53,10,64,22" },
    { ActionGrow, 0x00a0, "10,60,75,61 10,61,11,74 10,74,11,83 129,74,140,83 10,83,140,90",
      "118,13,128,22 0,22,128,28", "" },
    { ActionGrow, 0x0400, "10,60,75,61 10,61,11,74 10,74,11,83 129,74,140,83 10,83,140,90",
      "118,0,128,22 0,22,128,28", "0,9,64,10 53,10,64,22" },
    { ActionGrow, 0x0800, "10,60,75,61 10,61,11,74 10,74,11,83 129,74,140,83 10,83,140,90",
      "118,13,128,22 0,22,128,28", "0,9,64,10 53,10,64,22" },
    { ActionGrow, 0x5000, "",
      "118,0,128,22 0,22,128,28", "" },
    { ActionGrow, 0xa000, "",
      "118,13,128,22 0,22,128,28", "" },
    { ActionShrink, 0x035f, "10,60,130,61 10,61,11,79 119,61,130,79 10,79,130,84",
      "", "0,9,54,10 43,10,54,22" },
    { ActionShrink, 0x00a0, "10,60,75,61 10,61,11,74 10,74,11,79 119,74,130,79 10,79,130,84",
      "", "" },
    { ActionShrink, 0x0c00, "10,60,75,61 10,61,11,74 10,74,11,79 119,74,130,79 10,79,130,84",
      "", "0,9,54,10 43,10,54,22" },
    { ActionShrink, 0x1000, "120,60,130,80 10,80,130,84",
      "", "44,9,54,22" },
    { ActionShrink, 0xa000, "120,74,130,80 10,80,130,84",
      "", "" },
    { ActionShrink, 0x4000, "120,74,130,80 10,80,130,84",
      "", "44,9,54,22" },
    { ActionMove, 0x135f, "10,60,130,63 10,63,15,84",
      "", "0,9,54,12" },
    { ActionMove, 0x00a0, "10,60,75,63 10,63,15,74 10,74,15,77 80,74,135,77 10,77,15,84",
      "64,10,118,13", "" },
    { ActionMove, 0x4c00, "10,60,75,63 10,63,15,84",
      "", "0,9,54,12" },
    { ActionMove, 0xa000, "10,60,75,63 10,63,15,84",
      "64,10,118,13", "" },
    { ActionNoCopyBits, 0x035f, "10,60,130,84",
      "0,0,118,22", "0,9,54,22" },
    { ActionNoCopyBits, 0x00a0, "10,60,75,74 10,74,130,84",
      "0,0,118,22", "" },
    { ActionNoCopyBits, 0x0c00, "10,60,75,74 10,74,130,84",
      "0,0,118,22", "0,9,54,22" },
    { ActionNoCopyBits, 0xf000, "",
      "0,0,118,22", "" },
    { ActionZOrder, 0x0f0f, "",
      "", "" },
    { ActionZOrder, 0x00f0, "75,60,130,74",
      "64,0,118,13", "0,9,54,22" },
    { ActionZOrder, 0x1000, "",
      "64,0,118,13", "0,9,54,22" },
    { ActionZOrder, 0xa000, "",
      "64,0,118,13", "" },
    { ActionZOrder, 0x4000, "",
      "", "0,9,54,22" },
    { ActionStyle, 0x035f, "128,60,130,82 10,82,130,84",
      "118,0,120,22 0,22,120,24", "52,9,54,22" },
    { ActionStyle, 0x00a0, "74,60,75,73 128,74,130,82 10,82,130,84",
      "64,0,65,13 118,14,120,22 0,22,120,24", "" },
    { ActionStyle, 0x0400, "128,74,130,82 10,82,130,84",
      "118,0,120,22 0,22,120,24", "52,9,54,22" },
    { ActionStyle, 0x0800, "128,74,130,82 10,82,130,84",
      "118,14,120,22 0,22,120,24", "52,9,54,22" },
    { ActionStyle, 0x5000, "",
      "118,0,120,22 0,22,120,24", "" },
    { ActionStyle, 0xa000, "",
      "64,0,65,13 118,14,120,22 0,22,120,24", "" },
    { ActionHide, 0x135f, "10,60,130,84",
      "", "0,9,54,22" },
    { ActionHide, 0xa0a0, "10,60,75,74 10,74,130,84",
      "", "" },
    { ActionHide, 0x4c00, "10,60,75,74 10,74,130,84",
      "", "0,9,54,22" },
    { ActionShow, 0x035f, "10,60,130,84",
      "0,0,118,22", "0,9,54,22" },
    { ActionShow, 0x00a0, "10,60,75,74 10,74,130,84",
      "0,0,118,22", "" },
    { ActionShow, 0x0c00, "10,60,75,74 10,74,130,84",
      "0,0,118,22", "0,9,54,22" },
    { ActionShow, 0xf000, "",
      "0,0,118,22", "" },
    { ActionRedrawAll, 0x03ff, "5,55,160,80",
      "0,0,118,19", "0,4,84,22" },
    { ActionRedrawAll, 0x0400, "5,55,75,74 5,74,160,80",
      "0,0,118,19", "0,4,84,22" },
    { ActionRedrawAll, 0x0800, "5,55,75,74 5,74,160,80",
      "0,0,64,13 0,13,118,19", "0,4,84,22" },
    { ActionRedrawAll, 0x1000, "5,55,160,60 5,60,10,80 130,60,160,80",
      "0,0,118,19", "0,4,84,9 54,9,84,22" },
    { ActionRedrawAll, 0x2000, "5,55,160,60 5,60,10,80 130,60,160,80",
      "0,0,118,19", "0,4,84,22" },
    { ActionRedrawAll, 0x4000, "5,55,75,60 5,60,10,74 5,74,10,80 130,74,160,80",
      "0,0,118,19", "0,4,84,9 54,9,84,22" },
    { ActionRedrawAll, 0x8000, "5,55,75,60 5,60,10,74 5,74,10,80 130,74,160,80",
      "0,0,64,13 0,13,118,19", "0,4,84,22" },
    { ActionRedraw, 0x00ff, "5,55,160,80",
      "0,0,118,19", "0,4,84,22" },
    { ActionRedraw, 0xff00, "5,55,160,80",
      "", "" },
    { ActionMovePending, 0x035f, "10,60,130,63 10,63,15,69 10,69,15,79 36,69,56,79 10,79,15,84",
      "20,5,40,15", "0,9,54,12" },
    { ActionMovePending, 0x00a0,
      "10,60,75,63 10,63,15,69 10,69,15,74 36,69,56,74 10,74,15,77 "
      "36,74,56,77 80,74,135,77 10,77,15,79 36,77,56,79 10,79,15,84",
      "20,5,40,10 20,10,40,13 64,10,118,13 20,13,40,15", "" },
    { ActionMovePending, 0x0c00, "10,60,75,63 10,63,15,69 10,69,15,79 36,69,56,79 10,79,15,84",
      "20,5,40,15", "0,9,54,12" },
    { ActionMovePending, 0x1000, "10,60,130,63 10,63,15,84",
      "20,5,40,15", "0,9,54,12" },
    { ActionMovePending, 0xa000, "10,60,75,63 10,63,15,84",
      "20,5,40,10 20,10,40,13 64,10,118,13 20,13,40,15", "" },
    { ActionMovePending, 0x4000, "10,60,75,63 10,63,15,84",
      "20,5,40,15", "0,9,54,12" },
    { ActionFramePending, 0x035f,
      "10,60,130,61 10,61,11,66 129,61,130,66 10,66,11,76 "
      "31,66,51,76 129,66,130,76 10,76,11,83 129,76,130,83 10,83,130,84",
      "20,5,40,15", "0,9,54,10 53,10,54,22" },
    { ActionFramePending, 0x00a0,
      "10,60,75,61 10,61,11,66 10,66,11,74 31,66,51,74 10,74,11,76 "
      "31,74,51,76 129,74,130,76 10,76,11,83 129,76,130,83 10,83,130,84",
      "20,5,40,15", "" },
    { ActionFramePending, 0x0c00,
      "10,60,75,61 10,61,11,66 10,66,11,74 31,66,51,74 10,74,11,76 "
      "31,74,51,76 129,74,130,76 10,76,11,83 129,76,130,83 10,83,130,84",
      "20,5,40,15", "0,9,54,10 53,10,54,22" },
    { ActionFramePending, 0xf000, "",
      "20,5,40,15", "" },
    { ActionFrameTransparent, 0x135f, "10,60,130,84",
      "0,0,118,22", "0,9,54,22" },
    { ActionFrameTransparent, 0xa0a0, "10,60,75,74 10,74,130,84",
      "0,0,118,22", "" },
    { ActionFrameTransparent, 0x4c00, "10,60,75,74 10,74,130,84",
      "0,0,118,22", "0,9,54,22" },
    { ActionFrameRegion, 0x035f, "10,60,100,61 10,61,11,83 10,83,100,84",
      "", "0,9,24,10" },
    { ActionFrameRegion, 0x00a0, "10,60,75,61 10,61,11,83 10,83,100,84",
      "", "" },
    { ActionFrameRegion, 0x0c00, "10,60,75,61 10,61,11,83 10,83,100,84",
      "", "0,9,24,10" },
    { ActionFrameRegion, 0xf000, "",
      "", "" },
};

static HRGN ParseRegion(PCSTR Text)
{
    HRGN Region = CreateRectRgn(0, 0, 0, 0);
    int Left, Top, Right, Bottom, Length;

    while (sscanf(Text, "%d,%d,%d,%d%n", &Left, &Top, &Right, &Bottom, &Length) == 4)
    {
        HRGN Part = CreateRectRgn(Left, Top, Right, Bottom);

        CombineRgn(Region, Region, Part, RGN_OR);
        DeleteObject(Part);
        Text += Length;
        if (*Text == ' ')
            Text++;
    }
    return Region;
}

static void CheckUpdate(HWND hWnd, PCSTR Text, PCSTR Name, PCSTR Action, UINT Case)
{
    HRGN Update = CreateRectRgn(0, 0, 0, 0);
    HRGN Wanted = ParseRegion(Text);
    RECT Box, WantedBox;

    GetUpdateRgn(hWnd, Update, FALSE);
    GetRgnBox(Update, &Box);
    GetRgnBox(Wanted, &WantedBox);
    ok(EqualRgn(Update, Wanted),
       "%s, case %u: the %s has the update region (%ld,%ld)-(%ld,%ld), expected \"%s\" (%ld,%ld)-(%ld,%ld)\n",
       Action, Case, Name, Box.left, Box.top, Box.right, Box.bottom, Text,
       WantedBox.left, WantedBox.top, WantedBox.right, WantedBox.bottom);
    DeleteObject(Update);
    DeleteObject(Wanted);
}

static void PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void PerformAction(HWND Parent, HWND Child, ACTION Action, UINT Case)
{
    const UINT Keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    RECT Part = { 5, 55, 160, 80 };
    RECT Invalid = { 20, 5, 40, 15 };
    BOOL Ret = TRUE;

    switch (Action)
    {
        case ActionFrame:
        case ActionFrameTransparent:
        case ActionFrameRegion:
            Ret = SetWindowPos(Child, NULL, 0, 0, 0, 0, Keep | SWP_FRAMECHANGED);
            break;
        case ActionGrow:
            Ret = SetWindowPos(Child, NULL, 0, 0, 130, 30, Keep & ~SWP_NOSIZE);
            break;
        case ActionShrink:
            Ret = SetWindowPos(Child, NULL, 0, 0, 110, 20, Keep & ~SWP_NOSIZE);
            break;
        case ActionMove:
            Ret = SetWindowPos(Child, NULL, 15, 63, 0, 0, Keep & ~SWP_NOMOVE);
            break;
        case ActionNoCopyBits:
            Ret = SetWindowPos(Child, NULL, 0, 0, 0, 0, Keep | SWP_FRAMECHANGED | SWP_NOCOPYBITS);
            break;
        case ActionZOrder:
            Ret = SetWindowPos(Child, (Case & SIBLING_ABOVE) ? HWND_TOP : HWND_BOTTOM, 0, 0, 0, 0,
                               Keep & ~SWP_NOZORDER);
            break;
        case ActionStyle:
            SetWindowLongW(Child, GWL_STYLE, GetWindowLongW(Child, GWL_STYLE) & ~WS_BORDER);
            Ret = SetWindowPos(Child, NULL, 0, 0, 0, 0, Keep | SWP_FRAMECHANGED);
            break;
        case ActionHide:
            ShowWindow(Child, SW_HIDE);
            break;
        case ActionShow:
            ShowWindow(Child, SW_SHOWNA);
            break;
        case ActionRedrawAll:
            Ret = RedrawWindow(Parent, &Part, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            break;
        case ActionRedraw:
            Ret = RedrawWindow(Parent, &Part, NULL, RDW_INVALIDATE | RDW_ERASE);
            break;
        case ActionMovePending:
            InvalidateRect(Child, &Invalid, TRUE);
            Ret = SetWindowPos(Child, NULL, 15, 63, 0, 0, Keep & ~SWP_NOMOVE);
            break;
        case ActionFramePending:
            InvalidateRect(Child, &Invalid, TRUE);
            Ret = SetWindowPos(Child, NULL, 0, 0, 0, 0, Keep | SWP_FRAMECHANGED);
            break;
        default:
            break;
    }
    ok(Ret, "%s, case %u: the call failed with %lu\n", ActionNames[Action], Case, GetLastError());
}

static void TestCase(ACTION Action, UINT Case, PCSTR ParentUpdate, PCSTR ChildUpdate, PCSTR SiblingUpdate)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    PCSTR Name = ActionNames[Action];
    HWND Parent, Child, Sibling;

    Parent = CreateWindowExW(0, L"SiblingUpdateRegion", L"SiblingUpdateRegion",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE |
                             ((Case & PARENT_CLIPS) ? WS_CLIPCHILDREN : 0),
                             200, 150, 300, 200, NULL, NULL, Instance, NULL);
    Child = CreateWindowExW(Action == ActionFrameTransparent ? WS_EX_TRANSPARENT : 0, L"SiblingUpdateRegion", NULL,
                            WS_CHILD | WS_VISIBLE | WS_BORDER | ((Case & CHILD_CLIPS) ? WS_CLIPSIBLINGS : 0),
                            10, 60, 120, 24, Parent, NULL, Instance, NULL);
    Sibling = CreateWindowExW(0, L"SiblingUpdateRegion", NULL,
                              WS_CHILD | WS_VISIBLE | WS_BORDER | ((Case & SIBLING_CLIPS) ? WS_CLIPSIBLINGS : 0),
                              75, 50, 120, 24, Parent, NULL, Instance, NULL);
    ok(Parent && Child && Sibling, "%s, case %u: the windows were not created\n", Name, Case);
    if (Parent && Child && Sibling)
    {
        SetWindowPos((Case & SIBLING_ABOVE) ? Sibling : Child, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (Action == ActionShow)
            ShowWindow(Child, SW_HIDE);
        if (Action == ActionFrameRegion)
            SetWindowRgn(Child, CreateRectRgn(0, 0, 90, 24), TRUE);
        RedrawWindow(Parent, NULL, NULL,
                     RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW | RDW_ALLCHILDREN);
        PumpMessages();
        PerformAction(Parent, Child, Action, Case);
        CheckUpdate(Parent, ParentUpdate, "parent", Name, Case);
        CheckUpdate(Child, ChildUpdate, "child", Name, Case);
        CheckUpdate(Sibling, SiblingUpdate, "sibling", Name, Case);
    }
    if (Parent)
        DestroyWindow(Parent);
}

START_TEST(SiblingUpdateRegion)
{
    WNDCLASSW Class;
    UINT Case, i;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"SiblingUpdateRegion";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(Expected); i++)
    {
        for (Case = 0; Case < 16; Case++)
        {
            if (Expected[i].Cases & (1 << Case))
                TestCase(Expected[i].Action, Case, Expected[i].Parent, Expected[i].Child, Expected[i].Sibling);
        }
    }

    UnregisterClassW(L"SiblingUpdateRegion", Class.hInstance);
}
