/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a Wizard97 sheet draws its header
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>
#include <stdio.h>

#define IDB_HEADER 6
#define IDC_SUNKEN_LINEHEADER 0x3027
#define HEADER_COLOR RGB(0x20, 0x60, 0xC0)

static INT_PTR CALLBACK PageProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return FALSE;
}

static void PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static WORD *PutString(WORD *Cursor, const WCHAR *String)
{
    do
        *Cursor++ = *String;
    while (*String++);
    return Cursor;
}

static void BuildTemplate(WORD *Buffer)
{
    WORD *Cursor = Buffer;
    DWORD Style = WS_CHILD | DS_SETFONT | DS_FIXEDSYS;

    *Cursor++ = 1;
    *Cursor++ = 0xFFFF;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = LOWORD(Style);
    *Cursor++ = HIWORD(Style);
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = 317;
    *Cursor++ = 143;
    *Cursor++ = 0;
    *Cursor++ = 0;
    Cursor = PutString(Cursor, L"Page");
    *Cursor++ = 8;
    *Cursor++ = FW_NORMAL;
    *Cursor++ = MAKEWORD(FALSE, DEFAULT_CHARSET);
    PutString(Cursor, L"MS Shell Dlg");
}

static void CheckHeader(HWND Sheet, const char *Step)
{
    BITMAPINFO Info;
    HDC Dc;
    HBITMAP Bitmap, OldBitmap;
    DWORD *Bits = NULL;
    HWND Line;
    RECT Client, LineRect;
    LONG x, y, Left = LONG_MAX, Top = LONG_MAX, Right = -1, Bottom = -1;
    LONG Margin, Missing = 0, FirstMissing = -1;
    COLORREF Shadow = GetSysColor(COLOR_BTNSHADOW);
    BOOL Printed;

    ok(GetClientRect(Sheet, &Client), "%s: GetClientRect failed with %lu\n", Step, GetLastError());
    Line = GetDlgItem(Sheet, IDC_SUNKEN_LINEHEADER);
    ok(Line != NULL && IsWindowVisible(Line), "%s: the header line is not shown\n", Step);
    if (!Line || !GetWindowRect(Line, &LineRect))
        return;
    MapWindowPoints(NULL, Sheet, (POINT *)&LineRect, 2);
    ok(Client.right > 0 && Client.bottom > 0 && LineRect.left >= 0 && LineRect.top > 49 &&
       LineRect.right <= Client.right && LineRect.top < Client.bottom,
       "%s: the header line (%ld,%ld)-(%ld,%ld) is outside the client area %ldx%ld\n", Step,
       LineRect.left, LineRect.top, LineRect.right, LineRect.bottom, Client.right, Client.bottom);
    if (Client.right <= 0 || Client.bottom <= 0 || LineRect.left < 0 || LineRect.top <= 49 ||
        LineRect.right > Client.right || LineRect.top >= Client.bottom)
        return;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Client.right;
    Info.bmiHeader.biHeight = -Client.bottom;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "%s: CreateCompatibleDC failed\n", Step);
    if (!Dc)
        return;
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "%s: CreateDIBSection failed\n", Step);
    if (!Bitmap || !Bits)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        DeleteDC(Dc);
        return;
    }
    OldBitmap = SelectObject(Dc, Bitmap);
    ok(OldBitmap != NULL, "%s: SelectObject failed\n", Step);
    Printed = OldBitmap && PrintWindow(Sheet, Dc, PW_CLIENTONLY);
    ok(Printed, "%s: PrintWindow failed with %lu\n", Step, GetLastError());
    GdiFlush();

#define PIXEL(x, y) RGB((Bits[(y) * Client.right + (x)] >> 16) & 0xFF, (Bits[(y) * Client.right + (x)] >> 8) & 0xFF, Bits[(y) * Client.right + (x)] & 0xFF)
    if (Printed)
    {
        for (y = 0; y < LineRect.top; y++)
        {
            for (x = 0; x < Client.right; x++)
            {
                if (PIXEL(x, y) != HEADER_COLOR)
                    continue;
                Left = min(Left, x);
                Top = min(Top, y);
                Right = max(Right, x + 1);
                Bottom = max(Bottom, y + 1);
            }
        }
        Margin = (LineRect.top - 49 + 1) / 2;
        ok(Left == Client.right - 49 - Margin && Top == Margin && Right == Client.right - Margin &&
           Bottom == Margin + 49,
           "%s: the header bitmap is at (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Step,
           Left, Top, Right, Bottom, Client.right - 49 - Margin, Margin, Client.right - Margin, Margin + 49);
        ok(PIXEL(10, LineRect.top - 1) == GetSysColor(COLOR_WINDOW), "%s: the header background is %06lx\n",
           Step, PIXEL(10, LineRect.top - 1));

        for (x = LineRect.left; x < LineRect.right - 1; x++)
        {
            if (PIXEL(x, LineRect.top) == Shadow)
                continue;
            Missing++;
            if (FirstMissing < 0)
                FirstMissing = x;
        }
        ok(Missing == 0, "%s: %ld pixels of the header line are missing, the first at x=%ld\n", Step, Missing,
           FirstMissing);
    }
#undef PIXEL

    if (OldBitmap)
        SelectObject(Dc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static void TestSheet(const char *Name, HBITMAP CallerBitmap)
{
    WORD Template[64];
    PROPSHEETPAGEW Pages[2];
    PROPSHEETHEADERW Header;
    HWND Sheet, Page;
    char Step[64];
    ULONG i;

    ZeroMemory(Template, sizeof(Template));
    BuildTemplate(Template);

    ZeroMemory(Pages, sizeof(Pages));
    for (i = 0; i < ARRAYSIZE(Pages); i++)
    {
        Pages[i].dwSize = sizeof(Pages[i]);
        Pages[i].dwFlags = PSP_DLGINDIRECT | PSP_USEHEADERTITLE | PSP_USEHEADERSUBTITLE;
        Pages[i].hInstance = GetModuleHandleW(NULL);
        Pages[i].pResource = (const DLGTEMPLATE *)Template;
        Pages[i].pfnDlgProc = PageProc;
        Pages[i].pszHeaderTitle = i ? L"Second page" : L"First page";
        Pages[i].pszHeaderSubTitle = L"Subtitle";
    }

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_MODELESS | PSH_PROPSHEETPAGE | PSH_WIZARD97 | PSH_HEADER;
    Header.hInstance = GetModuleHandleW(NULL);
    Header.pszCaption = L"PropSheetHeader";
    if (CallerBitmap)
    {
        Header.dwFlags |= PSH_USEHBMHEADER;
        Header.hbmHeader = CallerBitmap;
    }
    else
    {
        Header.pszbmHeader = MAKEINTRESOURCEW(IDB_HEADER);
    }
    Header.nPages = ARRAYSIZE(Pages);
    Header.ppsp = Pages;

    Sheet = (HWND)PropertySheetW(&Header);
    ok(Sheet != NULL && IsWindow(Sheet), "%s: the sheet was not created\n", Name);
    if (!Sheet || !IsWindow(Sheet))
        return;
    PumpMessages();
    UpdateWindow(Sheet);
    sprintf(Step, "%s, first page", Name);
    CheckHeader(Sheet, Step);
    ok(PropSheet_SetCurSel(Sheet, NULL, 1), "%s: the second page was not selected\n", Name);
    PumpMessages();
    Page = PropSheet_GetCurrentPageHwnd(Sheet);
    ok(Page != NULL && PropSheet_HwndToIndex(Sheet, Page) == 1, "%s: the current page is %d, not 1\n", Name,
       Page ? PropSheet_HwndToIndex(Sheet, Page) : -1);
    if (Page && PropSheet_HwndToIndex(Sheet, Page) == 1)
    {
        UpdateWindow(Sheet);
        sprintf(Step, "%s, second page", Name);
        CheckHeader(Sheet, Step);
    }

    DestroyWindow(Sheet);
    PumpMessages();
}

START_TEST(PropSheetHeader)
{
    HBITMAP Bitmap;

    TestSheet("resource bitmap", NULL);

    Bitmap = LoadBitmapW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDB_HEADER));
    ok(Bitmap != NULL, "LoadBitmapW failed with %lu\n", GetLastError());
    if (!Bitmap)
        return;
    TestSheet("caller bitmap", Bitmap);
    ok(GetObjectType(Bitmap) == OBJ_BITMAP, "the sheet destroyed the caller's bitmap\n");
    ok(DeleteObject(Bitmap), "the caller could not free its bitmap\n");
}
