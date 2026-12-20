/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Autosized list toolbar buttons that show only text draw their whole text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"
#include <windows.h>
#include <commctrl.h>

#define BUTTONS 4
#define FIRST_ID 100
#define WIDE_BUTTON 200

static const PCWSTR Labels[BUTTONS] = { L" &File ", L" &Edit ", L" &View ", L" &Merge " };

static HWND
CreateMenuToolbar(HWND Parent, BOOL AutoSize, LONG Square)
{
    TBBUTTON Buttons[BUTTONS + 1] = { 0 };
    HWND Toolbar;
    UINT i;

    Toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, NULL,
                              WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_LIST | TBSTYLE_TRANSPARENT |
                              CCS_NORESIZE | CCS_NOPARENTALIGN | CCS_NODIVIDER,
                              0, AutoSize ? 0 : 60, 1000, 40, Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Toolbar != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Toolbar)
        return NULL;

    for (i = 0; i <= BUTTONS; i++)
    {
        Buttons[i].iBitmap = I_IMAGENONE;
        Buttons[i].idCommand = FIRST_ID + i;
        Buttons[i].fsState = TBSTATE_ENABLED;
        Buttons[i].fsStyle = BTNS_BUTTON | BTNS_DROPDOWN | (AutoSize ? BTNS_AUTOSIZE : 0);
        Buttons[i].iString = (INT_PTR)(i < BUTTONS ? Labels[i] : L"");
    }
    SendMessageW(Toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    ok(SendMessageW(Toolbar, TB_INSERTBUTTONW, 0, (LPARAM)&Buttons[BUTTONS]), "TB_INSERTBUTTONW failed\n");
    ok(SendMessageW(Toolbar, TB_SETBUTTONSIZE, 0, MAKELPARAM(AutoSize ? Square : WIDE_BUTTON, Square)),
       "TB_SETBUTTONSIZE failed\n");
    ok(SendMessageW(Toolbar, TB_DELETEBUTTON, 0, 0), "TB_DELETEBUTTON failed\n");
    ok(SendMessageW(Toolbar, TB_ADDBUTTONSW, BUTTONS, (LPARAM)Buttons), "TB_ADDBUTTONSW failed\n");
    return Toolbar;
}

static LONG
InkWidth(const ULONG *Bits, LONG Stride, LONG Left, LONG Right, LONG Height)
{
    ULONG Paper = Bits[Left] & 0x00FFFFFF;
    LONG First = -1, Last = -1, x, y;

    for (x = Left; x < Right; x++)
    {
        for (y = 0; y < Height; y++)
        {
            if ((Bits[y * Stride + x] & 0x00FFFFFF) != Paper)
            {
                if (First < 0)
                    First = x;
                Last = x;
                break;
            }
        }
    }
    return First < 0 ? 0 : Last - First + 1;
}

static BOOL
ButtonInkWidths(HWND Toolbar, LONG *Widths)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    RECT Client;
    PULONG Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC hdc;
    UINT i;

    GetClientRect(Toolbar, &Client);
    Info.bmiHeader.biWidth = Client.right;
    Info.bmiHeader.biHeight = -Client.bottom;
    hdc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (!Bitmap)
    {
        DeleteDC(hdc);
        return FALSE;
    }
    Old = SelectObject(hdc, Bitmap);
    FillRect(hdc, &Client, GetSysColorBrush(COLOR_BTNFACE));
    SendMessageW(Toolbar, WM_PRINTCLIENT, (WPARAM)hdc, PRF_CLIENT | PRF_ERASEBKGND);
    GdiFlush();
    for (i = 0; i < BUTTONS; i++)
    {
        RECT Item = { 0 };

        ok(SendMessageW(Toolbar, TB_GETITEMRECT, i, (LPARAM)&Item), "TB_GETITEMRECT %u failed\n", i);
        Widths[i] = InkWidth(Bits, Client.right, max(Item.left, 0), min(Item.right, Client.right),
                             min(Item.bottom, Client.bottom));
    }
    SelectObject(hdc, Old);
    DeleteObject(Bitmap);
    DeleteDC(hdc);
    return TRUE;
}

START_TEST(ToolbarAutoSizeText)
{
    WNDCLASSW Class = { 0 };
    TEXTMETRICW Metrics;
    LONG Fitted[BUTTONS], Full[BUTTONS], Square;
    HWND Parent, AutoSized, Wide;
    HGDIOBJ Old;
    HDC hdc;
    UINT i;

    InitCommonControls();
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ToolbarAutoSizeTextParent";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 1100, 200, NULL,
                             NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Parent)
        return;

    hdc = GetDC(Parent);
    Old = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
    GetTextMetricsW(hdc, &Metrics);
    Square = Metrics.tmHeight + 2 * MulDiv(3, GetDeviceCaps(hdc, LOGPIXELSY), 72);
    SelectObject(hdc, Old);
    ReleaseDC(Parent, hdc);

    AutoSized = CreateMenuToolbar(Parent, TRUE, Square);
    Wide = CreateMenuToolbar(Parent, FALSE, Square);
    if (AutoSized && Wide && ButtonInkWidths(AutoSized, Fitted) && ButtonInkWidths(Wide, Full))
    {
        for (i = 0; i < BUTTONS; i++)
        {
            ok(Full[i] > 0, "the wide button %u draws no text\n", i);
            ok(Fitted[i] == Full[i], "the autosized button %u draws %ld pixels of text, the wide one %ld\n", i,
               Fitted[i], Full[i]);
        }
    }

    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
