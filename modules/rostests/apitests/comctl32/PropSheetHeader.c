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
    HBITMAP Bitmap;
    DWORD *Bits;
    HWND Line;
    RECT Client, LineRect;
    LONG x, y, Left = LONG_MAX, Top = LONG_MAX, Right = -1, Bottom = -1;
    LONG Margin, Missing = 0, FirstMissing = -1;
    COLORREF Shadow = GetSysColor(COLOR_BTNSHADOW);

    GetClientRect(Sheet, &Client);
    Line = GetDlgItem(Sheet, IDC_SUNKEN_LINEHEADER);
    ok(Line != NULL && IsWindowVisible(Line), "%s: the header line is not shown\n", Step);
    if (!Line)
        return;
    GetWindowRect(Line, &LineRect);
    MapWindowPoints(NULL, Sheet, (POINT *)&LineRect, 2);

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Client.right;
    Info.bmiHeader.biHeight = -Client.bottom;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "%s: CreateDIBSection failed\n", Step);
    if (!Bitmap)
    {
        DeleteDC(Dc);
        return;
    }
    SelectObject(Dc, Bitmap);
    ok(PrintWindow(Sheet, Dc, PW_CLIENTONLY), "%s: PrintWindow failed with %lu\n", Step, GetLastError());
    GdiFlush();

#define PIXEL(x, y) RGB((Bits[(y) * Client.right + (x)] >> 16) & 0xFF, (Bits[(y) * Client.right + (x)] >> 8) & 0xFF, Bits[(y) * Client.right + (x)] & 0xFF)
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
    ok(Left == Client.right - 49 - Margin && Top == Margin && Right == Client.right - Margin && Bottom == Margin + 49,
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
    ok(Missing == 0, "%s: %ld pixels of the header line are missing, the first at x=%ld\n", Step, Missing, FirstMissing);
#undef PIXEL

    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

START_TEST(PropSheetHeader)
{
    WORD Template[64];
    PROPSHEETPAGEW Pages[2];
    PROPSHEETHEADERW Header;
    HWND Sheet;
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
    Header.pszbmHeader = MAKEINTRESOURCEW(IDB_HEADER);
    Header.nPages = ARRAYSIZE(Pages);
    Header.ppsp = Pages;

    Sheet = (HWND)PropertySheetW(&Header);
    ok(Sheet != NULL && IsWindow(Sheet), "the sheet was not created\n");
    if (!Sheet || !IsWindow(Sheet))
        return;
    PumpMessages();
    UpdateWindow(Sheet);
    CheckHeader(Sheet, "first page");
    PropSheet_SetCurSel(Sheet, NULL, 1);
    PumpMessages();
    UpdateWindow(Sheet);
    CheckHeader(Sheet, "second page");

    DestroyWindow(Sheet);
    PumpMessages();
}
