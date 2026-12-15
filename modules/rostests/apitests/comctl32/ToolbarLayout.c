/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests toolbar button layout for vertical and list toolbars
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

static HWND MainWnd;
static RECT ParentClient;

static TBBUTTON Base[] = {
    {0, 1, TBSTATE_ENABLED, BTNS_BUTTON, {0, }, 0, -1},
    {0, 3, TBSTATE_ENABLED, BTNS_BUTTON, {0, }, 0, -1},
    {0, 5, TBSTATE_ENABLED, BTNS_SEP, {0, }, 0, -1},
    {0, 7, TBSTATE_ENABLED, BTNS_BUTTON, {0, }, 0, -1},
    {0, 9, 0, BTNS_BUTTON, {0, }, 0, -1},
};
static TBBUTTON Wrap2[] = {
    {0, 10, TBSTATE_WRAP|TBSTATE_ENABLED, 0, {0, }, 0, -1},
    {0, 11, 0, 0, {0, }, 0, -1},
};
static TBBUTTON Plain = {0, 20, TBSTATE_ENABLED, 0, {0, }, 0, -1};
static TBBUTTON AutoNoText = {0, 32, TBSTATE_ENABLED, BTNS_AUTOSIZE, {0, }, 0, 1};
static TBBUTTON AutoText = {0, 33, TBSTATE_ENABLED, BTNS_AUTOSIZE, {0, }, 0, (UINT_PTR)"Tst"};
static TBBUTTON Sep20 = {20, 6, TBSTATE_ENABLED, BTNS_SEP, {0, }, 0, -1};

#define VSTYLE (WS_CHILD | WS_VISIBLE | CCS_TOP)

static HWND
NewToolbar(DWORD Style)
{
    HWND Toolbar = CreateWindowExA(0, TOOLBARCLASSNAMEA, NULL, WS_CHILD | WS_VISIBLE | Style,
                                   0, 0, 0, 0, MainWnd, (HMENU)5, GetModuleHandleA(NULL), NULL);
    ok(Toolbar != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    SendMessageA(Toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    SendMessageA(Toolbar, WM_SETFONT, (WPARAM)GetStockObject(SYSTEM_FONT), 0);
    return Toolbar;
}

static HWND
Vertical(DWORD Create, const TBBUTTON *Buttons, INT Count, BOOL AddWrap)
{
    HWND Toolbar = NewToolbar(Create);
    SendMessageA(Toolbar, TB_ADDBUTTONSA, Count, (LPARAM)Buttons);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    if (AddWrap)
        SendMessageA(Toolbar, TB_ADDBUTTONSA, 2, (LPARAM)Wrap2);
    return Toolbar;
}

static void
CheckRects(HWND Toolbar, PCSTR Context, const RECT *Expected, INT Count)
{
    RECT Item;
    INT i;

    ok_int((INT)SendMessageA(Toolbar, TB_BUTTONCOUNT, 0, 0), Count);
    for (i = 0; i < Count; i++)
    {
        SetRectEmpty(&Item);
        ok(SendMessageA(Toolbar, TB_GETITEMRECT, i, (LPARAM)&Item) != 0, "%s: TB_GETITEMRECT %d failed\n", Context, i);
        ok(EqualRect(&Item, &Expected[i]), "%s: button %d is (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n",
           Context, i, Item.left, Item.top, Item.right, Item.bottom,
           Expected[i].left, Expected[i].top, Expected[i].right, Expected[i].bottom);
    }
}

static void
CheckVerticalWindow(HWND Toolbar, PCSTR Context, LONG Width)
{
    RECT Client, Window;

    GetClientRect(Toolbar, &Client);
    GetWindowRect(Toolbar, &Window);
    MapWindowPoints(NULL, MainWnd, (POINT *)&Window, 2);
    ok(Client.right == Width, "%s: client width %ld, expected %ld\n", Context, Client.right, Width);
    ok(Client.bottom == ParentClient.bottom, "%s: client height %ld, expected %ld\n",
       Context, Client.bottom, ParentClient.bottom);
    ok(Window.left == GetSystemMetrics(SM_CXEDGE), "%s: window left %ld\n", Context, Window.left);
    ok(Window.top == 0, "%s: window top %ld\n", Context, Window.top);
    ok(Window.right - Window.left == Width, "%s: window width %ld, expected %ld\n",
       Context, Window.right - Window.left, Width);
}

static void
CheckWrap(HWND Toolbar, PCSTR Context, UINT WrapMask, INT Count)
{
    TBBUTTON Button;
    INT i;

    for (i = 0; i < Count; i++)
    {
        ZeroMemory(&Button, sizeof(Button));
        SendMessageA(Toolbar, TB_GETBUTTON, i, (LPARAM)&Button);
        ok(!!(Button.fsState & TBSTATE_WRAP) == !!(WrapMask & (1 << i)), "%s: button %d state %02x\n",
           Context, i, Button.fsState);
    }
}

static void
TestVertical(void)
{
    static const RECT Rows2[] = {
        {0, 2, 23, 24}, {23, 2, 46, 24}, {46, 2, 94, 24}, {94, 2, 117, 24},
        {117, 2, 140, 24}, {140, 2, 163, 24}, {0, 24, 23, 46} };
    static const RECT NoWrap[] = {
        {0, 2, 23, 24}, {23, 2, 46, 24}, {46, 2, 72, 24}, {72, 2, 95, 24}, {95, 2, 118, 24} };
    static const RECT NoWrapWrapable[] = {
        {0, 2, 23, 24}, {23, 2, 46, 24}, {0, 24, 92, 32}, {0, 32, 23, 54}, {23, 32, 46, 54} };
    static const RECT Wrapable[] = {
        {0, 2, 23, 24}, {23, 2, 46, 24}, {0, 24, 92, 32}, {0, 32, 23, 54},
        {23, 32, 46, 54}, {46, 32, 69, 54}, {69, 32, 92, 54} };
    static const RECT Sep20Wrapable[] = {
        {0, 2, 23, 24}, {23, 2, 46, 24}, {0, 24, 92, 44}, {0, 44, 23, 66},
        {23, 44, 46, 66}, {46, 44, 69, 66}, {69, 44, 92, 66} };
    static const RECT ThreeWrapable[] = {
        {0, 2, 23, 24}, {23, 2, 46, 24}, {46, 2, 69, 24}, {0, 24, 92, 32},
        {0, 32, 23, 54}, {23, 32, 46, 54}, {46, 32, 69, 54}, {69, 32, 92, 54} };
    static const RECT FlatWrapable[] = {
        {0, 0, 31, 30}, {31, 0, 62, 30}, {0, 30, 124, 38}, {0, 38, 31, 68},
        {31, 38, 62, 68}, {62, 38, 93, 68}, {93, 38, 124, 68} };
    static const RECT FlatNoWrap[] = {
        {0, 0, 31, 30}, {31, 0, 62, 30}, {62, 0, 96, 30}, {96, 0, 127, 30},
        {127, 0, 158, 30}, {158, 0, 189, 30}, {189, 0, 220, 30} };
    TBBUTTON Three[6], WideSep[5];
    HWND Toolbar;

    Toolbar = Vertical(CCS_VERT, Base, 5, TRUE);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "created vert", Rows2, 7);
    CheckVerticalWindow(Toolbar, "created vert", 48);
    CheckWrap(Toolbar, "created vert", 1 << 5, 7);
    DestroyWindow(Toolbar);

    Toolbar = Vertical(0, Base, 5, TRUE);
    SetWindowPos(Toolbar, NULL, 0, 0, 200, 100, SWP_NOZORDER | SWP_NOMOVE);
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | CCS_VERT);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "sized200", Rows2, 7);
    CheckVerticalWindow(Toolbar, "sized200", 48);
    DestroyWindow(Toolbar);

    Toolbar = Vertical(0, Base, 5, FALSE);
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | CCS_VERT);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "nowrap vert", NoWrap, 5);
    CheckVerticalWindow(Toolbar, "nowrap vert", 26);
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | CCS_VERT | TBSTYLE_WRAPABLE);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "nowrap vert wrapable", NoWrapWrapable, 5);
    CheckVerticalWindow(Toolbar, "nowrap vert wrapable", 92);
    CheckWrap(Toolbar, "nowrap vert wrapable", (1 << 1) | (1 << 2), 5);
    DestroyWindow(Toolbar);

    Toolbar = Vertical(0, Base, 5, TRUE);
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | CCS_VERT | TBSTYLE_WRAPABLE);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "direct wrapable vert", Wrapable, 7);
    CheckVerticalWindow(Toolbar, "direct wrapable vert", 92);
    CheckWrap(Toolbar, "direct wrapable vert", (1 << 1) | (1 << 2), 7);
    DestroyWindow(Toolbar);

    memcpy(Three, Base, sizeof(Base[0]) * 2);
    Three[2] = Base[0];
    Three[2].idCommand = 2;
    memcpy(Three + 3, Base + 2, sizeof(Base[0]) * 3);
    Toolbar = Vertical(0, Three, 6, TRUE);
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | CCS_VERT | TBSTYLE_WRAPABLE);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "three vert wrapable", ThreeWrapable, 8);
    CheckVerticalWindow(Toolbar, "three vert wrapable", 92);
    DestroyWindow(Toolbar);

    memcpy(WideSep, Base, sizeof(Base));
    WideSep[2] = Sep20;
    Toolbar = Vertical(0, WideSep, 5, TRUE);
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | CCS_VERT | TBSTYLE_WRAPABLE);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "sep20 vert wrapable", Sep20Wrapable, 7);
    CheckVerticalWindow(Toolbar, "sep20 vert wrapable", 92);
    DestroyWindow(Toolbar);

    Toolbar = Vertical(0, Base, 5, TRUE);
    SendMessageA(Toolbar, TB_SETBITMAPSIZE, 0, MAKELONG(24, 24));
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | TBSTYLE_FLAT);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    SendMessageA(Toolbar, TB_SETBITMAPSIZE, 0, MAKELONG(20, 20));
    SendMessageA(Toolbar, TB_SETBITMAPSIZE, 0, MAKELONG(24, 24));
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | TBSTYLE_FLAT | TBSTYLE_WRAPABLE | CCS_VERT);
    CheckRects(Toolbar, "flat wrapable vert", FlatWrapable, 7);
    CheckVerticalWindow(Toolbar, "flat wrapable vert", 124);
    SetWindowLongA(Toolbar, GWL_STYLE, VSTYLE | TBSTYLE_FLAT | CCS_VERT);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    CheckRects(Toolbar, "flat vert", FlatNoWrap, 7);
    CheckVerticalWindow(Toolbar, "flat vert", 34);
    DestroyWindow(Toolbar);
}

static HWND
List(BOOL Bitmap, BOOL ButtonSize, const TBBUTTON *const *Buttons, INT Count, DWORD Extra)
{
    HWND Toolbar = NewToolbar(0);
    INT i;

    SetWindowLongA(Toolbar, GWL_STYLE, TBSTYLE_LIST | Extra | GetWindowLongA(Toolbar, GWL_STYLE));
    if (Bitmap)
        SendMessageA(Toolbar, TB_SETBITMAPSIZE, 0, MAKELPARAM(32, 32));
    if (ButtonSize)
        SendMessageA(Toolbar, TB_SETBUTTONSIZE, 0, MAKELPARAM(100, 100));
    for (i = 0; i < Count; i++)
        SendMessageA(Toolbar, TB_ADDBUTTONSA, 1, (LPARAM)Buttons[i]);
    SendMessageA(Toolbar, TB_AUTOSIZE, 0, 0);
    return Toolbar;
}

static void
CheckButtonSize(HWND Toolbar, PCSTR Context, INT Width, INT Height)
{
    LRESULT Size = SendMessageA(Toolbar, TB_GETBUTTONSIZE, 0, 0);

    ok(LOWORD(Size) == Width && HIWORD(Size) == Height, "%s: button size %u,%u, expected %d,%d\n",
       Context, LOWORD(Size), HIWORD(Size), Width, Height);
}

static void
TestList(void)
{
    static const TBBUTTON *T21[] = { &Plain, &AutoNoText, &AutoText };
    static const TBBUTTON *PT[] = { &Plain, &AutoText };
    static const TBBUTTON *N[] = { &AutoNoText };
    static const TBBUTTON *NTP[] = { &AutoNoText, &AutoText, &Plain };
    INT Edge = GetSystemMetrics(SM_CXEDGE);
    INT Plain32, Plain16, Text;
    RECT Expected[3];
    HWND Toolbar;
    SIZE Size;
    HDC hdc;

    hdc = CreateCompatibleDC(NULL);
    SelectObject(hdc, GetStockObject(SYSTEM_FONT));
    GetTextExtentPoint32A(hdc, "Tst", 3, &Size);
    DeleteDC(hdc);
    Text = Size.cx;
    Plain32 = max(Text, 32) + 4 + 32 + 7;
    Plain16 = max(Text, 16) + 4 + 16 + 7;

    Toolbar = List(TRUE, TRUE, T21, 3, 0);
    SetRect(&Expected[0], 0, 2, Plain32, 40);
    SetRect(&Expected[1], Plain32, 2, Plain32 + 4 + 32 + 7, 40);
    SetRect(&Expected[2], Expected[1].right, 2, Expected[1].right + 4 + 32 + 7 + Text + 2 * Edge, 40);
    CheckRects(Toolbar, "list", Expected, 3);
    CheckButtonSize(Toolbar, "list", Plain32, 38);
    DestroyWindow(Toolbar);

    Toolbar = List(TRUE, TRUE, PT, 2, 0);
    SetRect(&Expected[0], 0, 2, Plain32, 40);
    SetRect(&Expected[1], Plain32, 2, Plain32 + 4 + 32 + 7 + Text + 2 * Edge, 40);
    CheckRects(Toolbar, "list plain autotext", Expected, 2);
    DestroyWindow(Toolbar);

    Toolbar = List(TRUE, TRUE, N, 1, 0);
    SetRect(&Expected[0], 0, 2, 4 + 32 + 7, 102);
    CheckRects(Toolbar, "list autonotext", Expected, 1);
    CheckButtonSize(Toolbar, "list autonotext", 100, 100);
    DestroyWindow(Toolbar);

    Toolbar = List(TRUE, TRUE, NTP, 3, 0);
    SetRect(&Expected[0], 0, 2, 4 + 32 + 7, 40);
    SetRect(&Expected[1], Expected[0].right, 2, Expected[0].right + 4 + 32 + 7 + Text + 2 * Edge, 40);
    SetRect(&Expected[2], Expected[1].right, 2, Expected[1].right + Plain32, 40);
    CheckRects(Toolbar, "list notext text plain", Expected, 3);
    DestroyWindow(Toolbar);

    Toolbar = List(FALSE, TRUE, T21, 3, 0);
    SetRect(&Expected[0], 0, 2, Plain16, 24);
    SetRect(&Expected[1], Plain16, 2, Plain16 + 4 + 16 + 7, 24);
    SetRect(&Expected[2], Expected[1].right, 2, Expected[1].right + 4 + 16 + 7 + Text + 2 * Edge, 24);
    CheckRects(Toolbar, "list nobitmap", Expected, 3);
    CheckButtonSize(Toolbar, "list nobitmap", Plain16, 22);
    DestroyWindow(Toolbar);

    Toolbar = List(TRUE, TRUE, T21, 3, TBSTYLE_FLAT);
    SetRect(&Expected[0], 0, 0, Plain32, 38);
    SetRect(&Expected[1], Plain32, 0, Plain32 + 4 + 32 + 7, 38);
    SetRect(&Expected[2], Expected[1].right, 0, Expected[1].right + 4 + 32 + 7 + Text + 2 * Edge, 38);
    CheckRects(Toolbar, "list flat", Expected, 3);
    DestroyWindow(Toolbar);
}

START_TEST(ToolbarLayout)
{
    ACTCTXW ActCtxInfo = { sizeof(ActCtxInfo) };
    WCHAR Path[MAX_PATH], *Separator;
    WNDCLASSA Class = { 0 };
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    ActCtxInfo.lpSource = Path;
    ActCtx = CreateActCtxW(&ActCtxInfo);
    if (ActCtx == INVALID_HANDLE_VALUE)
    {
        skip("comctl32v5.manifest is not next to the test\n");
        return;
    }
    ok(ActivateActCtx(ActCtx, &Cookie), "ActivateActCtx failed: %lu\n", GetLastError());
    InitCommonControls();

    Class.lpfnWndProc = DefWindowProcA;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = "ToolbarLayoutParent";
    RegisterClassA(&Class);
    MainWnd = CreateWindowExA(0, Class.lpszClassName, "Blah", WS_OVERLAPPEDWINDOW,
                              CW_USEDEFAULT, CW_USEDEFAULT, 680, 260, NULL, NULL, Class.hInstance, NULL);
    ok(MainWnd != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    if (MainWnd)
    {
        ShowWindow(MainWnd, SW_SHOW);
        GetClientRect(MainWnd, &ParentClient);
        TestVertical();
        TestList();
        DestroyWindow(MainWnd);
    }
    UnregisterClassA(Class.lpszClassName, Class.hInstance);
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}

static LONG
MixedButtonWidth(HWND Parent, HIMAGELIST Images, PCWSTR First, PCWSTR Second)
{
    TBBUTTON Buttons[2] = {
        {0, 1, TBSTATE_ENABLED, BTNS_CHECK, {0, }, 0, First ? (INT_PTR)First : -1},
        {1, 2, TBSTATE_ENABLED, BTNS_CHECK, {0, }, 0, Second ? (INT_PTR)Second : -1},
    };
    HWND Toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, NULL,
                                   WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_LIST | TBSTYLE_TOOLTIPS |
                                   TBSTYLE_TRANSPARENT | CCS_NODIVIDER | CCS_NOPARENTALIGN | CCS_NORESIZE | CCS_TOP,
                                   0, 0, 0, 0, Parent, (HMENU)7, GetModuleHandleW(NULL), NULL);
    RECT Item = { 0 };

    ok(Toolbar != NULL, "The toolbar could not be created: %lu\n", GetLastError());
    if (!Toolbar)
        return -1;
    SendMessageW(Toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessageW(Toolbar, TB_SETMAXTEXTROWS, 1, 0);
    SendMessageW(Toolbar, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_MIXEDBUTTONS);
    SendMessageW(Toolbar, TB_SETIMAGELIST, 0, (LPARAM)Images);
    SendMessageW(Toolbar, TB_ADDBUTTONSW, 2, (LPARAM)Buttons);
    SendMessageW(Toolbar, TB_AUTOSIZE, 0, 0);
    SendMessageW(Toolbar, TB_GETITEMRECT, 0, (LPARAM)&Item);
    DestroyWindow(Toolbar);
    return Item.right - Item.left;
}

START_TEST(ToolbarMixedButtons)
{
    HWND Parent = CreateWindowExW(0, L"STATIC", L"Mixed", WS_POPUP, 0, 0, 400, 100, NULL, NULL, NULL, NULL);
    HIMAGELIST Images = ImageList_Create(16, 16, ILC_COLOR32, 2, 0);
    LONG None, Short, Long;

    ok(Parent != NULL && Images != NULL, "The test window or image list could not be created\n");
    if (!Parent || !Images)
        return;
    ImageList_SetImageCount(Images, 2);
    None = MixedButtonWidth(Parent, Images, NULL, NULL);
    Short = MixedButtonWidth(Parent, Images, L"Details", L"Large");
    Long = MixedButtonWidth(Parent, Images, L"A much longer label for the details view", L"Large icons view");
    ok(None == 24, "A mixed button without a label is %ld pixels wide instead of the 24 of its 16 pixel image\n", None);
    ok(Short == None, "A mixed button with a hidden short label is %ld pixels wide instead of %ld\n", Short, None);
    ok(Long == None, "A mixed button with a hidden long label is %ld pixels wide instead of %ld\n", Long, None);
    ImageList_Destroy(Images);
    DestroyWindow(Parent);
}
