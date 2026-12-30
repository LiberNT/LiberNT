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

    ok(SetWindowPos(Dialog, NULL, 0, 0, DialogRect.right - DialogRect.left + 40, DialogRect.bottom - DialogRect.top,
                    SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE), "The dialog was not made wider, error %lu\n", GetLastError());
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
        ok(SetWindowPos(Page, NULL, Target.left, Target.top, Target.right - Target.left, Target.bottom - Target.top,
                        SWP_NOZORDER | SWP_NOACTIVATE), "The page was not placed, error %lu\n", GetLastError());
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

static void CheckMirroredDC(PCSTR What, HWND Window, HDC hdc, LONG Width)
{
    RECT Rect = {0, 0, 5, 20};
    POINT Point = {0, 0};

    ok(hdc != NULL, "%s: no DC\n", What);
    ok(GetLayout(hdc) == LAYOUT_RTL, "%s: the layout is %lu\n", What, GetLayout(hdc));
    ok(LPtoDP(hdc, &Point, 1) && Point.x == Width - 1, "%s: the left edge is at %ld and not %ld\n", What, Point.x, Width - 1);
    Point.x = 0;
    ok(DPtoLP(hdc, &Point, 1) && Point.x == Width - 1, "%s: the right edge is at %ld and not %ld\n", What, Point.x, Width - 1);

    PatBlt(hdc, 0, 0, Width, 20, WHITENESS);
    FillRect(hdc, &Rect, GetStockObject(BLACK_BRUSH));
    SetLayout(hdc, 0);
    ok(GetPixel(hdc, Width - 1, 5) == RGB(0, 0, 0), "%s: the last pixel is %06lx\n", What, GetPixel(hdc, Width - 1, 5));
    ok(GetPixel(hdc, Width - 5, 5) == RGB(0, 0, 0), "%s: the fifth last pixel is %06lx\n", What, GetPixel(hdc, Width - 5, 5));
    ok(GetPixel(hdc, Width - 6, 5) == RGB(255, 255, 255), "%s: the sixth last pixel is %06lx\n", What, GetPixel(hdc, Width - 6, 5));
    ok(GetPixel(hdc, 0, 5) == RGB(255, 255, 255), "%s: the first pixel is %06lx\n", What, GetPixel(hdc, 0, 5));
    SetLayout(hdc, LAYOUT_RTL);
}

static void TestMirroredDrawing(void)
{
    HWND Parent, Child;
    RECT Client, Frame;
    HDC hdc;

    Parent = CreateWindowExW(WS_EX_LAYOUTRTL | WS_EX_TOPMOST, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 400, 200, NULL, NULL, NULL, NULL);
    Child = CreateWindowExW(WS_EX_LAYOUTRTL, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 20, 30, 90, 40, Parent, NULL, NULL, NULL);
    ok(Parent != NULL && Child != NULL, "No windows, error %lu\n", GetLastError());
    UpdateWindow(Parent);

    GetClientRect(Parent, &Client);
    hdc = GetDC(Parent);
    CheckMirroredDC("client of the parent", Parent, hdc, Client.right);
    ReleaseDC(Parent, hdc);

    GetClientRect(Child, &Client);
    hdc = GetDC(Child);
    CheckMirroredDC("client of the child", Child, hdc, Client.right);
    ReleaseDC(Child, hdc);

    GetWindowRect(Child, &Frame);
    hdc = GetWindowDC(Child);
    CheckMirroredDC("child", Child, hdc, Frame.right - Frame.left);
    ReleaseDC(Child, hdc);

    DestroyWindow(Parent);
}

static void TestFrames(void)
{
    static const struct { UINT Type, State; } Frames[] =
    {
        { DFC_BUTTON, DFCS_BUTTONPUSH }, { DFC_BUTTON, DFCS_BUTTONCHECK }, { DFC_BUTTON, DFCS_BUTTONRADIO },
        { DFC_SCROLL, DFCS_SCROLLUP }, { DFC_SCROLL, DFCS_SCROLLSIZEGRIP }, { DFC_CAPTION, DFCS_CAPTIONCLOSE },
        { DFC_MENU, DFCS_MENUCHECK },
    };
    static const struct { DWORD Layout; INT Mode, Left, Right; } Modes[] =
    {
        { 0, MM_TEXT, 4, 20 }, { 0, MM_ANISOTROPIC, 4, 20 }, { LAYOUT_RTL, MM_ANISOTROPIC, 19, 37 },
    };
    BITMAPINFO Info = {{ sizeof(BITMAPINFOHEADER), 40, -20, 1, 32, BI_RGB }};
    HBITMAP Bitmap, OldBitmap;
    UINT i, j, Pixel, Drawn;
    PULONG Bits = NULL;
    HDC hdc;

    for (i = 0; i < _countof(Modes); i++)
    {
        for (j = 0; j < _countof(Frames); j++)
        {
            RECT Rect = { 4, 2, 20, 18 };
            BOOL Result;

            hdc = CreateCompatibleDC(NULL);
            Bitmap = hdc ? CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0) : NULL;
            ok(Bitmap != NULL, "%u.%u: no bitmap, error %lu\n", i, j, GetLastError());
            if (!Bitmap)
            {
                DeleteDC(hdc);
                return;
            }
            OldBitmap = SelectObject(hdc, Bitmap);
            if (Modes[i].Layout)
                SetLayout(hdc, Modes[i].Layout);
            else
                SetMapMode(hdc, Modes[i].Mode);
            ok(GetMapMode(hdc) == Modes[i].Mode, "%u: the map mode is %d\n", i, GetMapMode(hdc));
            GdiFlush();
            memset(Bits, 0x5a, 40 * 20 * sizeof(ULONG));
            Result = DrawFrameControl(hdc, &Rect, Frames[j].Type, Frames[j].State);
            GdiFlush();
            for (Pixel = Drawn = 0; Pixel < 40 * 20; Pixel++)
                Drawn += (Bits[Pixel] & 0xffffff) != 0x5a5a5a;
            ok(Result == TRUE, "%u.%u: DrawFrameControl gives %d\n", i, j, Result);
            ok(Drawn != 0, "%u.%u: nothing is drawn\n", i, j);
            for (Pixel = Drawn = 0; Pixel < 40 * 20; Pixel++)
            {
                LONG x = Pixel % 40;
                Drawn += (Bits[Pixel] & 0xffffff) != 0x5a5a5a && (x < Modes[i].Left || x >= Modes[i].Right);
            }
            ok(Drawn == 0, "%u.%u: %u pixels are drawn outside\n", i, j, Drawn);
            SelectObject(hdc, OldBitmap);
            DeleteObject(Bitmap);
            DeleteDC(hdc);
        }
    }
}

static HDC CreateLayoutDC(DWORD Layout, PULONG *Bits, HBITMAP *Bitmap)
{
    BITMAPINFO Info = {{ sizeof(BITMAPINFOHEADER), 40, -20, 1, 32, BI_RGB }};
    HDC hdc = CreateCompatibleDC(NULL);

    *Bitmap = hdc ? CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (PVOID *)Bits, NULL, 0) : NULL;
    ok(hdc != NULL && *Bitmap != NULL, "No bitmap, error %lu\n", GetLastError());
    if (!*Bitmap)
    {
        DeleteDC(hdc);
        return NULL;
    }
    memset(*Bits, 0, 40 * 20 * sizeof(ULONG));
    SelectObject(hdc, *Bitmap);
    SetLayout(hdc, Layout);
    return hdc;
}

static ULONGLONG DrawnColumns(const ULONG *Bits)
{
    ULONGLONG Columns = 0;
    UINT x;

    GdiFlush();
    for (x = 0; x < 40; x++)
    {
        if (Bits[3 * 40 + x] & 0xffffff)
            Columns |= 1ull << x;
    }
    return Columns;
}

static BOOL CopyBetweenLayouts(UINT Index, HDC To, HDC From)
{
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, 0 };
    POINT Points[3] = { { 0, 0 }, { 40, 0 }, { 0, 20 } };

    switch (Index)
    {
        case 0:
            return BitBlt(To, 0, 0, 40, 20, From, 0, 0, SRCCOPY);
        case 1:
            return BitBlt(To, 10, 0, 8, 20, From, 0, 0, SRCCOPY);
        case 2:
            return StretchBlt(To, 0, 0, 40, 20, From, 0, 0, 40, 20, SRCCOPY);
        case 3:
            return BitBlt(To, 10, 0, 8, 20, From, 0, 0, SRCCOPY | NOMIRRORBITMAP);
        case 4:
            return BitBlt(To, 10, 0, 8, 20, From, 0, 0, SRCCOPY | CAPTUREBLT);
        case 5:
            return StretchBlt(To, 10, 0, 16, 20, From, 0, 0, 8, 20, SRCCOPY);
        case 6:
            return StretchBlt(To, 10, 0, 16, 20, From, 0, 0, 8, 20, SRCCOPY | NOMIRRORBITMAP);
        case 7:
            return StretchBlt(To, 10, 0, 8, 20, From, 7, 0, -8, 20, SRCCOPY);
        case 8:
            return StretchBlt(To, 17, 0, -8, 20, From, 0, 0, 8, 20, SRCCOPY);
        case 9:
            return MaskBlt(To, 0, 0, 40, 20, From, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
        case 10:
            return MaskBlt(To, 10, 0, 8, 20, From, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
        case 11:
            return GdiAlphaBlend(To, 0, 0, 40, 20, From, 0, 0, 40, 20, Blend);
        case 12:
            return GdiAlphaBlend(To, 10, 0, 8, 20, From, 0, 0, 8, 20, Blend);
        case 13:
            return GdiAlphaBlend(To, 10, 0, 16, 20, From, 0, 0, 8, 20, Blend);
        case 14:
            return GdiTransparentBlt(To, 0, 0, 40, 20, From, 0, 0, 40, 20, 0);
        case 15:
            return GdiTransparentBlt(To, 10, 0, 8, 20, From, 0, 0, 8, 20, 0);
        case 16:
            return GdiTransparentBlt(To, 10, 0, 16, 20, From, 0, 0, 8, 20, 0);
        case 17:
            return BitBlt(To, 10, 0, 8, 20, From, 0, 0, SRCINVERT);
        case 18:
            return PlgBlt(To, Points, From, 0, 0, 40, 20, NULL, 0, 0);
        case 19:
            return StretchBlt(To, 17, 0, -8, 20, From, 7, 0, -8, 20, SRCCOPY);
        case 20:
            SetGraphicsMode(To, GM_ADVANCED);
            return BitBlt(To, 10, 0, 8, 20, From, 0, 0, SRCCOPY);
    }
    return FALSE;
}

/* The source has the logical columns 1, 3 and 4 set */
static void TestCopies(void)
{
    static const struct { PCSTR Name; ULONGLONG Columns[2][3]; } Copies[] =
    {
        { "BitBlt",
          { { 0x000000001aull, 0x5800000000ull, 0x000000000dull }, { 0x000000001aull, 0x5800000000ull, 0x5800000000ull } } },
        { "BitBlt part",
          { { 0x0000006800ull, 0x0016000000ull, 0x0003400000ull }, { 0x0000006800ull, 0x0016000000ull, 0x0016000000ull } } },
        { "StretchBlt",
          { { 0x000000001aull, 0x5800000000ull, 0x000000000dull }, { 0x000000001aull, 0x5800000000ull, 0x000000000dull } } },
        { "BitBlt nomirror",
          { { 0x0000006800ull, 0x0003400000ull, 0x0003400000ull }, { 0x0000006800ull, 0x0016000000ull, 0x0016000000ull } } },
        { "BitBlt capture",
          { { 0x0000006800ull, 0x0016000000ull, 0x0003400000ull }, { 0x0000006800ull, 0x0016000000ull, 0x0003400000ull } } },
        { "StretchBlt double",
          { { 0x00000f3000ull, 0x000cf00000ull, 0x0000798000ull }, { 0x00000f3000ull, 0x000cf00000ull, 0x0000798000ull } } },
        { "StretchBlt nomirror double",
          { { 0x00000f3000ull, 0x0000798000ull, 0x0000798000ull }, { 0x00000f3000ull, 0x0000798000ull, 0x0000798000ull } } },
        { "StretchBlt negative source",
          { { 0x0000016000ull, 0x0006800000ull, 0x000b000000ull }, { 0x0000016000ull, 0x0006800000ull, 0x000b000000ull } } },
        { "StretchBlt negative dest",
          { { 0x0000016000ull, 0x0006800000ull, 0x002c000000ull }, { 0x0000016000ull, 0x0006800000ull, 0x002c000000ull } } },
        { "MaskBlt",
          { { 0x000000001aull, 0x5800000000ull, 0x5800000000ull }, { 0x000000001aull, 0x5800000000ull, 0x5800000000ull } } },
        { "MaskBlt part",
          { { 0x0000006800ull, 0x0016000000ull, 0x0016000000ull }, { 0x0000006800ull, 0x0016000000ull, 0x0016000000ull } } },
        { "AlphaBlend",
          { { 0x000000001aull, 0x5800000000ull, 0x000000000dull }, { 0x000000001aull, 0x5800000000ull, 0x000000000dull } } },
        { "AlphaBlend part",
          { { 0x0000006800ull, 0x0016000000ull, 0x0003400000ull }, { 0x0000006800ull, 0x0016000000ull, 0x0003400000ull } } },
        { "AlphaBlend double",
          { { 0x00000f3000ull, 0x000cf00000ull, 0x0000798000ull }, { 0x00000f3000ull, 0x000cf00000ull, 0x0000798000ull } } },
        { "TransparentBlt",
          { { 0x000000001aull, 0x000000001aull, 0x000000001aull }, { 0x5800000000ull, 0x5800000000ull, 0x5800000000ull } } },
        { "TransparentBlt part",
          { { 0x0000006800ull, 0x0006800000ull, 0x0006800000ull }, { 0x0000016000ull, 0x0016000000ull, 0x0016000000ull } } },
        { "TransparentBlt double",
          { { 0x00000f3000ull, 0x0000f30000ull, 0x0000f30000ull }, { 0x0000cf0000ull, 0x000cf00000ull, 0x000cf00000ull } } },
        { "BitBlt invert part",
          { { 0x0000006800ull, 0x0016000000ull, 0x0003400000ull }, { 0x0000006800ull, 0x0016000000ull, 0x0016000000ull } } },
        { "PlgBlt",
          { { 0x000000001aull, 0x5800000000ull, 0x5800000000ull }, { 0x000000001aull, 0x5800000000ull, 0x5800000000ull } } },
        { "StretchBlt both negative",
          { { 0x0000006800ull, 0x0016000000ull, 0x000d000000ull }, { 0x0000006800ull, 0x0016000000ull, 0x000d000000ull } } },
        { "BitBlt advanced",
          { { 0x0000006800ull, 0x0016000000ull, 0x0003400000ull }, { 0x0000006800ull, 0x0016000000ull, 0x0016000000ull } } },
    };
    static const DWORD Sources[] = { 0, LAYOUT_RTL, LAYOUT_BITMAPORIENTATIONPRESERVED, LAYOUT_RTL | LAYOUT_BITMAPORIENTATIONPRESERVED };
    static const DWORD Targets[] = { 0, LAYOUT_RTL, LAYOUT_RTL | LAYOUT_BITMAPORIENTATIONPRESERVED };
    RECT First = { 1, 3, 2, 4 }, Second = { 3, 3, 5, 4 };
    HBITMAP FromBitmap, ToBitmap;
    PULONG FromBits, ToBits;
    ULONGLONG Columns;
    UINT Copy, s, t;
    HDC From, To;
    BOOL Result;

    for (Copy = 0; Copy < _countof(Copies); Copy++)
    {
        for (s = 0; s < _countof(Sources); s++)
        {
            for (t = 0; t < _countof(Targets); t++)
            {
                From = CreateLayoutDC(Sources[s], &FromBits, &FromBitmap);
                if (!From)
                    return;
                To = CreateLayoutDC(Targets[t], &ToBits, &ToBitmap);
                if (!To)
                {
                    DeleteDC(From);
                    DeleteObject(FromBitmap);
                    return;
                }
                FillRect(From, &First, GetStockObject(WHITE_BRUSH));
                FillRect(From, &Second, GetStockObject(WHITE_BRUSH));
                Result = CopyBetweenLayouts(Copy, To, From);
                Columns = DrawnColumns(ToBits);
                ok(Result, "%s from layout %lu to %lu fails, error %lu\n", Copies[Copy].Name, Sources[s], Targets[t], GetLastError());
                ok(Columns == Copies[Copy].Columns[s % 2][t], "%s from layout %lu to %lu draws the columns %010I64x, not %010I64x\n",
                   Copies[Copy].Name, Sources[s], Targets[t], Columns, Copies[Copy].Columns[s % 2][t]);
                DeleteDC(From);
                DeleteDC(To);
                DeleteObject(FromBitmap);
                DeleteObject(ToBitmap);
            }
        }
    }
}

static void TestScroll(void)
{
    static const struct { DWORD Layout; INT Shift; ULONGLONG Columns; } Scrolls[] =
    {
        { 0, 2, 0x000000006aull }, { 0, -1, 0x000000000cull },
        { LAYOUT_RTL, 2, 0x5600000000ull }, { LAYOUT_RTL, -1, 0x3000000000ull },
    };
    RECT First = { 1, 3, 2, 4 }, Second = { 3, 3, 5, 4 };
    ULONGLONG Columns;
    HBITMAP Bitmap;
    PULONG Bits;
    HDC hdc;
    UINT i;

    for (i = 0; i < _countof(Scrolls); i++)
    {
        hdc = CreateLayoutDC(Scrolls[i].Layout, &Bits, &Bitmap);
        if (!hdc)
            return;
        FillRect(hdc, &First, GetStockObject(WHITE_BRUSH));
        FillRect(hdc, &Second, GetStockObject(WHITE_BRUSH));
        ok(BitBlt(hdc, 2 + Scrolls[i].Shift, 0, 6, 20, hdc, 2, 0, SRCCOPY), "%u: BitBlt fails, error %lu\n", i, GetLastError());
        Columns = DrawnColumns(Bits);
        ok(Columns == Scrolls[i].Columns, "%u: the columns are %010I64x, not %010I64x\n", i, Columns, Scrolls[i].Columns);
        DeleteDC(hdc);
        DeleteObject(Bitmap);
    }
}

static void TestCompatibleDC(void)
{
    static const DWORD Layouts[] = { 0, LAYOUT_RTL, LAYOUT_BITMAPORIENTATIONPRESERVED, LAYOUT_RTL | LAYOUT_BITMAPORIENTATIONPRESERVED };
    BITMAPINFO Info = {{ sizeof(BITMAPINFOHEADER), 40, -20, 1, 32, BI_RGB }};
    HBITMAP Bitmap, OldBitmap;
    PULONG Bits;
    HDC hdc, Memory, Again;
    UINT i;

    for (i = 0; i < _countof(Layouts); i++)
    {
        BOOL Mirrored = (Layouts[i] & LAYOUT_RTL) != 0;
        RECT Rect = { 0, 3, 2, 4 };
        POINT Point = { 0, 0 };

        hdc = CreateCompatibleDC(NULL);
        ok(GetLayout(hdc) == 0, "%u: the layout is %lu\n", i, GetLayout(hdc));
        SetLayout(hdc, Layouts[i]);
        Memory = CreateCompatibleDC(hdc);
        ok(GetLayout(Memory) == (Mirrored ? Layouts[i] : 0), "%u: the compatible DC has layout %lu\n", i, GetLayout(Memory));
        ok(GetMapMode(Memory) == (Mirrored ? MM_ANISOTROPIC : MM_TEXT), "%u: the map mode is %d\n", i, GetMapMode(Memory));
        ok(GetTextAlign(Memory) == GetTextAlign(hdc), "%u: the text alignment is %u\n", i, GetTextAlign(Memory));
        ok(LPtoDP(Memory, &Point, 1) && Point.x == 0, "%u: without a bitmap 0 is at %ld\n", i, Point.x);

        Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
        ok(Memory != NULL && Bitmap != NULL, "%u: no bitmap, error %lu\n", i, GetLastError());
        if (!Memory || !Bitmap)
        {
            DeleteObject(Bitmap);
            DeleteDC(Memory);
            DeleteDC(hdc);
            return;
        }
        memset(Bits, 0, 40 * 20 * sizeof(ULONG));
        OldBitmap = SelectObject(Memory, Bitmap);
        Point.x = 0;
        ok(LPtoDP(Memory, &Point, 1) && Point.x == (Mirrored ? 39 : 0), "%u: with a bitmap 0 is at %ld\n", i, Point.x);
        FillRect(Memory, &Rect, GetStockObject(WHITE_BRUSH));
        ok(DrawnColumns(Bits) == (Mirrored ? 0xc000000000ull : 3), "%u: the columns are %010I64x\n", i, DrawnColumns(Bits));

        Again = CreateCompatibleDC(Memory);
        ok(GetLayout(Again) == (Mirrored ? Layouts[i] : 0), "%u: the second compatible DC has layout %lu\n", i, GetLayout(Again));
        DeleteDC(Again);

        SelectObject(Memory, OldBitmap);
        Point.x = 0;
        ok(LPtoDP(Memory, &Point, 1) && Point.x == 0, "%u: with the old bitmap 0 is at %ld\n", i, Point.x);
        DeleteDC(Memory);
        DeleteObject(Bitmap);
        DeleteDC(hdc);
    }
}

START_TEST(WindowMirroring)
{
    TestExplicitParent();
    TestProcessDefaultLayout();
    TestMirroredDialog();
    TestCaptionButtons();
    TestMirroredText();
    TestMirroredDrawing();
    TestFrames();
    TestCompatibleDC();
    TestCopies();
    TestScroll();
}
