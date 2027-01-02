/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the default control colours DefWindowProc gives and the backgrounds they paint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define STATIC_ID 100

static INT_PTR CALLBACK
DialogProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(Dialog);
    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    return FALSE;
}

static HWND
CreateTestDialog(VOID)
{
    WORD Template[64];
    PWORD Item;
    DLGTEMPLATE *Header = (DLGTEMPLATE *)Template;
    DLGITEMTEMPLATE *Static;

    ZeroMemory(Template, sizeof(Template));
    Header->style = WS_POPUP;
    Header->cdit = 1;
    Header->cx = 120;
    Header->cy = 40;
    Item = (PWORD)(Header + 1);
    *Item++ = 0;
    *Item++ = 0;
    *Item++ = 0;
    Item = (PWORD)(((ULONG_PTR)Item + 3) & ~(ULONG_PTR)3);
    Static = (DLGITEMTEMPLATE *)Item;
    Static->style = WS_CHILD | WS_VISIBLE | SS_LEFT;
    Static->x = 0;
    Static->y = 0;
    Static->cx = 100;
    Static->cy = 20;
    Static->id = STATIC_ID;
    Item = (PWORD)(Static + 1);
    *Item++ = 0xFFFF;
    *Item++ = 0x0082;
    *Item++ = L'A';
    *Item++ = 0;
    *Item++ = 0;
    return CreateDialogIndirectParamW(GetModuleHandleW(NULL), Header, NULL, DialogProc, 0);
}

static VOID
TestDefaultColor(HWND Dialog, HWND Static, UINT Message, INT Brush, INT Back, INT Text)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HBRUSH Result;

    SetBkColor(Dc, RGB(1, 2, 3));
    SetTextColor(Dc, RGB(4, 5, 6));
    Result = (HBRUSH)DefWindowProcW(Dialog, Message, (WPARAM)Dc, (LPARAM)Static);
    ok(Result == GetSysColorBrush(Brush), "Message 0x%x returned %p instead of %p\n", Message, Result,
       GetSysColorBrush(Brush));
    ok(GetBkColor(Dc) == GetSysColor(Back), "Message 0x%x set the background colour %06lx instead of %06lx\n",
       Message, GetBkColor(Dc), GetSysColor(Back));
    ok(GetTextColor(Dc) == GetSysColor(Text), "Message 0x%x set the text colour %06lx instead of %06lx\n",
       Message, GetTextColor(Dc), GetSysColor(Text));
    DeleteDC(Dc);
}

static VOID
TestScrollBarColor(HWND Dialog, HWND Static)
{
    HDC Dc = CreateCompatibleDC(NULL);
    LOGBRUSH Logical;
    HBRUSH Result;

    Result = (HBRUSH)DefWindowProcW(Dialog, WM_CTLCOLORSCROLLBAR, (WPARAM)Dc, (LPARAM)Static);
    ok(Result != NULL, "WM_CTLCOLORSCROLLBAR returned no brush\n");
    ZeroMemory(&Logical, sizeof(Logical));
    ok(GetObjectW(Result, sizeof(Logical), &Logical) == sizeof(Logical), "The scroll bar brush is not a brush\n");
    if (GetSysColor(COLOR_3DHILIGHT) == GetSysColor(COLOR_WINDOW))
        ok(Logical.lbStyle == BS_PATTERN, "The scroll bar brush has the style %u instead of a pattern\n",
           Logical.lbStyle);
    else
        ok(Result == GetSysColorBrush(COLOR_SCROLLBAR), "WM_CTLCOLORSCROLLBAR returned %p instead of %p\n", Result,
           GetSysColorBrush(COLOR_SCROLLBAR));
    ok(GetBkColor(Dc) == GetSysColor(COLOR_3DHILIGHT), "The scroll bar background colour is %06lx instead of %06lx\n",
       GetBkColor(Dc), GetSysColor(COLOR_3DHILIGHT));
    ok(GetTextColor(Dc) == GetSysColor(COLOR_3DFACE), "The scroll bar text colour is %06lx instead of %06lx\n",
       GetTextColor(Dc), GetSysColor(COLOR_3DFACE));
    DeleteDC(Dc);
}

static VOID
TestPaintedBackground(HWND Window, UINT Message, LPARAM Flags, PCSTR Name)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    COLORREF Face = GetSysColor(COLOR_3DFACE);
    DWORD Expected = (GetRValue(Face) << 16) | (GetGValue(Face) << 8) | GetBValue(Face);
    RECT Client;
    PDWORD Bits;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC Dc;
    LONG i, Count;

    GetClientRect(Window, &Client);
    ok(Client.right > 4 && Client.bottom > 4, "The %s is %ldx%ld\n", Name, Client.right, Client.bottom);
    if (Client.right <= 4 || Client.bottom <= 4)
        return;
    Info.bmiHeader.biWidth = Client.right;
    Info.bmiHeader.biHeight = -Client.bottom;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (!Bitmap)
    {
        DeleteDC(Dc);
        return;
    }
    Count = Client.right * Client.bottom;
    for (i = 0; i < Count; i++)
        Bits[i] = 0x00FF00FF;
    Old = SelectObject(Dc, Bitmap);
    SendMessageW(Window, Message, (WPARAM)Dc, Flags);
    GdiFlush();
    ok((Bits[Count - 1] & 0x00FFFFFF) == Expected, "The bottom right pixel of the %s is %06lx instead of %06lx\n",
       Name, Bits[Count - 1] & 0x00FFFFFF, Expected);
    ok((Bits[Client.right - 1] & 0x00FFFFFF) == Expected, "The top right pixel of the %s is %06lx instead of %06lx\n",
       Name, Bits[Client.right - 1] & 0x00FFFFFF, Expected);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

START_TEST(StaticBackground)
{
    HWND Dialog = CreateTestDialog();
    HWND Static;

    ok(Dialog != NULL, "CreateDialogIndirectParamW failed with %lu\n", GetLastError());
    if (!Dialog)
        return;
    Static = GetDlgItem(Dialog, STATIC_ID);
    ok(Static != NULL, "The static control is missing\n");
    if (Static)
    {
        TestDefaultColor(Dialog, Static, WM_CTLCOLORMSGBOX, COLOR_3DFACE, COLOR_3DFACE, COLOR_WINDOWTEXT);
        TestDefaultColor(Dialog, Static, WM_CTLCOLOREDIT, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOWTEXT);
        TestDefaultColor(Dialog, Static, WM_CTLCOLORLISTBOX, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOWTEXT);
        TestDefaultColor(Dialog, Static, WM_CTLCOLORBTN, COLOR_3DFACE, COLOR_3DFACE, COLOR_WINDOWTEXT);
        TestDefaultColor(Dialog, Static, WM_CTLCOLORDLG, COLOR_3DFACE, COLOR_3DFACE, COLOR_WINDOWTEXT);
        TestDefaultColor(Dialog, Static, WM_CTLCOLORSTATIC, COLOR_3DFACE, COLOR_3DFACE, COLOR_WINDOWTEXT);
        TestScrollBarColor(Dialog, Static);
        TestPaintedBackground(Static, WM_PRINTCLIENT, PRF_CLIENT | PRF_ERASEBKGND, "static control");
        TestPaintedBackground(Dialog, WM_ERASEBKGND, 0, "dialog");
    }
    DestroyWindow(Dialog);
}
