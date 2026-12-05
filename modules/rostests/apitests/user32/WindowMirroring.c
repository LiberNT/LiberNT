/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test window and DC mirroring for right-to-left layouts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define ID_BUTTON       100
#define ID_PLACEHOLDER  101

static WORD *
AlignDword(WORD *p)
{
    return (WORD *)(((ULONG_PTR)p + 3) & ~(ULONG_PTR)3);
}

static WORD *
AddItem(WORD *p, DWORD Style, short x, short y, short cx, short cy, WORD Id, WORD ClassAtom)
{
    DLGITEMTEMPLATE *Item;

    p = AlignDword(p);
    Item = (DLGITEMTEMPLATE *)p;
    Item->style = Style | WS_CHILD | WS_VISIBLE;
    Item->dwExtendedStyle = 0;
    Item->x = x;
    Item->y = y;
    Item->cx = cx;
    Item->cy = cy;
    Item->id = Id;
    p = (WORD *)(Item + 1);
    *p++ = 0xFFFF;
    *p++ = ClassAtom;
    *p++ = 0;
    *p++ = 0;
    return p;
}

static INT_PTR CALLBACK
DialogProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(Msg);
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    return FALSE;
}

static HWND
CreateTestDialog(DWORD ExStyle)
{
    static DWORD Buffer[128];
    DLGTEMPLATE *Template = (DLGTEMPLATE *)Buffer;
    WORD *p;

    ZeroMemory(Buffer, sizeof(Buffer));
    Template->style = WS_POPUP;
    Template->dwExtendedStyle = ExStyle;
    Template->cdit = 2;
    Template->x = 10;
    Template->y = 10;
    Template->cx = 200;
    Template->cy = 100;
    p = (WORD *)(Template + 1);
    *p++ = 0;
    *p++ = 0;
    *p++ = 0;
    p = AddItem(p, BS_PUSHBUTTON, 10, 10, 40, 14, ID_BUTTON, 0x0080);
    AddItem(p, SS_LEFT, 60, 30, 100, 40, ID_PLACEHOLDER, 0x0082);

    return CreateDialogIndirectParamW(GetModuleHandleW(NULL), Template, NULL, DialogProc, 0);
}

static VOID
TestExplicitParent(VOID)
{
    HWND Parent, Child;
    RECT Rect;

    Parent = CreateWindowExW(WS_EX_LAYOUTRTL, L"static", NULL, WS_POPUP, 100, 100, 300, 200, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "Creating the parent failed: %lu\n", GetLastError());
    if (!Parent)
        return;
    Child = CreateWindowExW(0, L"static", NULL, WS_CHILD, 10, 10, 50, 20, Parent, NULL, NULL, NULL);
    ok(Child != NULL, "Creating the child failed: %lu\n", GetLastError());
    if (Child)
    {
        ok((GetWindowLongW(Child, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0, "The child did not inherit WS_EX_LAYOUTRTL\n");
        GetWindowRect(Child, &Rect);
        ok(Rect.left == 340 && Rect.top == 110 && Rect.right == 390 && Rect.bottom == 130,
           "Child window rect %ld,%ld-%ld,%ld\n", Rect.left, Rect.top, Rect.right, Rect.bottom);
    }
    DestroyWindow(Parent);
}

static VOID
TestProcessDefaultLayout(VOID)
{
    HWND Popup, Dialog;

    ok(SetProcessDefaultLayout(LAYOUT_RTL), "SetProcessDefaultLayout failed: %lu\n", GetLastError());
    Popup = CreateWindowExW(0, L"static", NULL, WS_POPUP, 100, 100, 300, 200, NULL, NULL, NULL, NULL);
    ok(Popup != NULL, "Creating the popup failed: %lu\n", GetLastError());
    Dialog = CreateTestDialog(0);
    ok(Dialog != NULL, "Creating the dialog failed: %lu\n", GetLastError());
    ok(Popup && (GetWindowLongW(Popup, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0,
       "A popup is not mirrored by the process default layout\n");
    ok(Dialog && !(GetWindowLongW(Dialog, GWL_EXSTYLE) & WS_EX_LAYOUTRTL),
       "A dialog without WS_EX_LAYOUTRTL in its template is mirrored by the process default layout\n");
    if (Popup)
        DestroyWindow(Popup);
    if (Dialog)
        DestroyWindow(Dialog);
    SetProcessDefaultLayout(0);
}

static VOID
TestMirroredDialog(VOID)
{
    HWND Dialog, Button, Placeholder, Page;
    RECT DialogRect, ButtonRect, Item, Moved, Target, PageRect;

    Dialog = CreateTestDialog(WS_EX_LAYOUTRTL);
    ok(Dialog != NULL, "Creating the dialog failed: %lu\n", GetLastError());
    if (!Dialog)
        return;

    Button = GetDlgItem(Dialog, ID_BUTTON);
    Placeholder = GetDlgItem(Dialog, ID_PLACEHOLDER);
    ok((GetWindowLongW(Dialog, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0, "The dialog is not mirrored\n");
    ok(Button && (GetWindowLongW(Button, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0, "The button is not mirrored\n");

    GetWindowRect(Dialog, &DialogRect);
    GetWindowRect(Button, &ButtonRect);
    SetRect(&Item, 10, 10, 50, 24);
    MapDialogRect(Dialog, &Item);
    ok(ButtonRect.right == DialogRect.right - Item.left && ButtonRect.left == DialogRect.right - Item.right,
       "Button x %ld-%ld, expected %ld-%ld\n", ButtonRect.left, ButtonRect.right,
       DialogRect.right - Item.right, DialogRect.right - Item.left);
    ok(ButtonRect.top == DialogRect.top + Item.top && ButtonRect.bottom == DialogRect.top + Item.bottom,
       "Button y %ld-%ld, expected %ld-%ld\n", ButtonRect.top, ButtonRect.bottom,
       DialogRect.top + Item.top, DialogRect.top + Item.bottom);

    SetWindowPos(Dialog, NULL, 0, 0, DialogRect.right - DialogRect.left + 40, DialogRect.bottom - DialogRect.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetWindowRect(Button, &Moved);
    ok(Moved.left == ButtonRect.left + 40 && Moved.right == ButtonRect.right + 40,
       "After widening the dialog by 40 the button is at %ld-%ld, expected %ld-%ld\n",
       Moved.left, Moved.right, ButtonRect.left + 40, ButtonRect.right + 40);

    Page = CreateWindowExW(0, L"static", NULL, WS_CHILD | WS_VISIBLE, 0, 0, 1, 1, Dialog, NULL, NULL, NULL);
    ok(Page != NULL, "Creating the page failed: %lu\n", GetLastError());
    if (Page && Placeholder)
    {
        GetWindowRect(Placeholder, &Target);
        MapWindowPoints(NULL, Dialog, (POINT *)&Target, 2);
        SetWindowPos(Page, NULL, Target.left, Target.top, Target.right - Target.left, Target.bottom - Target.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        GetWindowRect(Page, &PageRect);
        GetWindowRect(Placeholder, &Target);
        ok(EqualRect(&PageRect, &Target), "Page placed at %ld,%ld-%ld,%ld, placeholder at %ld,%ld-%ld,%ld\n",
           PageRect.left, PageRect.top, PageRect.right, PageRect.bottom,
           Target.left, Target.top, Target.right, Target.bottom);
    }
    DestroyWindow(Dialog);
}

static VOID
TestCaptionButtons(VOID)
{
    HWND Window;
    RECT Rect;
    LRESULT Hit, First = HTNOWHERE;
    LONG x, y;

    Window = CreateWindowExW(WS_EX_LAYOUTRTL, L"static", L"Mirrored", WS_OVERLAPPEDWINDOW,
                             100, 100, 400, 300, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "Creating the window failed: %lu\n", GetLastError());
    if (!Window)
        return;

    GetWindowRect(Window, &Rect);
    y = Rect.top + GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER) +
        GetSystemMetrics(SM_CYCAPTION) / 2;
    for (x = Rect.left; x < Rect.left + 120 && First == HTNOWHERE; x++)
    {
        Hit = DefWindowProcW(Window, WM_NCHITTEST, 0, MAKELPARAM(x, y));
        if (Hit == HTCLOSE || Hit == HTSYSMENU || Hit == HTMAXBUTTON || Hit == HTMINBUTTON)
            First = Hit;
    }
    todo_ros ok(First == HTCLOSE, "The first caption control from the left is %Id, expected HTCLOSE\n", (INT_PTR)First);
    DestroyWindow(Window);
}

static VOID
CountInk(const DWORD *Bits, LONG Width, LONG Height, LONG *Left, LONG *Right)
{
    LONG x, y;

    *Left = *Right = 0;
    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < Width; x++)
        {
            if ((Bits[y * Width + x] & 0x00FFFFFF) != 0x00FFFFFF)
            {
                if (x < Width / 2)
                    (*Left)++;
                else
                    (*Right)++;
            }
        }
    }
}

static VOID
TestMirroredText(VOID)
{
    BITMAPINFO Info;
    DWORD *Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ OldBitmap, OldFont;
    HDC hdc;
    RECT Rect = {0, 0, 200, 20};
    LONG Left, Right;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = 200;
    Info.bmiHeader.biHeight = -20;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;

    hdc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed: %lu\n", GetLastError());
    if (!Bitmap || !Bits)
    {
        DeleteDC(hdc);
        return;
    }
    OldBitmap = SelectObject(hdc, Bitmap);
    OldFont = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));

    ok(SetLayout(hdc, LAYOUT_RTL) == 0, "SetLayout did not return the old layout 0\n");
    ok(GetTextAlign(hdc) == (TA_LEFT | TA_TOP | TA_NOUPDATECP), "GetTextAlign returned 0x%x after SetLayout\n",
       GetTextAlign(hdc));

    FillRect(hdc, &Rect, GetStockObject(WHITE_BRUSH));
    SetTextColor(hdc, RGB(0, 0, 0));
    SetBkMode(hdc, TRANSPARENT);
    DrawTextW(hdc, L"MM", -1, &Rect, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    CountInk(Bits, 200, 20, &Left, &Right);
    ok(Right > 0 && Left == 0, "DrawText DT_LEFT in a mirrored DC: ink left %ld, right %ld\n", Left, Right);

    FillRect(hdc, &Rect, GetStockObject(WHITE_BRUSH));
    TextOutW(hdc, 0, 0, L"MM", 2);
    GdiFlush();
    CountInk(Bits, 200, 20, &Left, &Right);
    ok(Right > 0 && Left == 0, "TextOut at x 0 in a mirrored DC: ink left %ld, right %ld\n", Left, Right);

    SelectObject(hdc, OldFont);
    SelectObject(hdc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(hdc);
}

START_TEST(WindowMirroring)
{
    TestExplicitParent();
    TestProcessDefaultLayout();
    TestMirroredDialog();
    TestCaptionButtons();
    TestMirroredText();
}
