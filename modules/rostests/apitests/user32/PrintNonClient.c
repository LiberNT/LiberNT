/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where DefWindowProc WM_PRINT draws the frame and the client part of a window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PRINT_WIDTH 400
#define PRINT_HEIGHT 300

static const COLORREF Background = RGB(0x01, 0x02, 0x03);
static const COLORREF ClientColor = RGB(0xC8, 0x00, 0x00);
static LONG PrintClients;

static LRESULT CALLBACK
PrintNonClientProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    RECT Rect = { -1000, -1000, 1000, 1000 };
    HBRUSH hBrush;

    switch (Msg)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT:
            PrintClients++;
            hBrush = CreateSolidBrush(ClientColor);
            FillRect((HDC)wParam, &Rect, hBrush);
            DeleteObject(hBrush);
            return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void
ClearBitmap(HDC hdc)
{
    RECT Rect = { 0, 0, PRINT_WIDTH, PRINT_HEIGHT };
    HBRUSH hBrush;

    hBrush = CreateSolidBrush(Background);
    FillRect(hdc, &Rect, hBrush);
    DeleteObject(hBrush);
    PrintClients = 0;
}

START_TEST(PrintNonClient)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), PRINT_WIDTH, -PRINT_HEIGHT, 1, 32, BI_RGB } };
    WNDCLASSW Class = { 0 };
    HGDIOBJ hPen, hBrush, hFont, hOld;
    RECT WindowRect, ClientRect;
    POINT ClientOrigin = { 0, 0 };
    POINT Viewport;
    INT ClientX, ClientY;
    COLORREF Pixel;
    HBITMAP hbm;
    PVOID Bits;
    HWND hWnd;
    HRGN hRgn;
    HDC hdc;

    Class.lpfnWndProc = PrintNonClientProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"PrintNonClient";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    hWnd = CreateWindowExW(0, L"PrintNonClient", L"Print", WS_OVERLAPPEDWINDOW, 100, 100, PRINT_WIDTH, PRINT_HEIGHT,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    hdc = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    hRgn = CreateRectRgn(0, 0, 0, 0);
    ok(hdc != NULL && hbm != NULL && hRgn != NULL, "Creating the print target failed: %lu\n", GetLastError());
    if (hWnd == NULL || hdc == NULL || hbm == NULL || hRgn == NULL)
        return;
    hOld = SelectObject(hdc, hbm);

    GetWindowRect(hWnd, &WindowRect);
    GetClientRect(hWnd, &ClientRect);
    ClientToScreen(hWnd, &ClientOrigin);
    ClientX = ClientOrigin.x - WindowRect.left;
    ClientY = ClientOrigin.y - WindowRect.top;
    ok(ClientX > 0 && ClientY > 0, "The client part starts at %d,%d in the window\n", ClientX, ClientY);

    ClearBitmap(hdc);
    hPen = GetCurrentObject(hdc, OBJ_PEN);
    hBrush = GetCurrentObject(hdc, OBJ_BRUSH);
    hFont = GetCurrentObject(hdc, OBJ_FONT);
    SendMessageW(hWnd, WM_PRINT, (WPARAM)hdc, PRF_NONCLIENT | PRF_CLIENT);
    ok(PrintClients == 1, "WM_PRINT sent %ld WM_PRINTCLIENT\n", PrintClients);
    Pixel = GetPixel(hdc, ClientX + 2, ClientY + 2);
    ok(Pixel == ClientColor, "The top-left corner of the client part is 0x%06lx\n", Pixel);
    Pixel = GetPixel(hdc, ClientX + ClientRect.right - 3, ClientY + ClientRect.bottom - 3);
    ok(Pixel == ClientColor, "The bottom-right corner of the client part is 0x%06lx\n", Pixel);
    Pixel = GetPixel(hdc, PRINT_WIDTH / 2, ClientY / 2);
    ok(Pixel != Background && Pixel != ClientColor, "The caption is 0x%06lx\n", Pixel);
    Pixel = GetPixel(hdc, PRINT_WIDTH / 2, ClientY - 1);
    ok(Pixel != ClientColor, "The client drawing reached the row above the client part\n");
    Pixel = GetPixel(hdc, ClientX - 1, ClientY + ClientRect.bottom / 2);
    ok(Pixel != ClientColor, "The client drawing reached the column left of the client part\n");
    ok(GetClipRgn(hdc, hRgn) == 0, "WM_PRINT left a clip region in the DC\n");
    ok(GetViewportOrgEx(hdc, &Viewport) && Viewport.x == 0 && Viewport.y == 0,
       "WM_PRINT left the viewport origin at %ld,%ld\n", Viewport.x, Viewport.y);
    ok(GetCurrentObject(hdc, OBJ_PEN) == hPen, "WM_PRINT changed the selected pen\n");
    ok(GetCurrentObject(hdc, OBJ_BRUSH) == hBrush, "WM_PRINT changed the selected brush\n");
    ok(GetCurrentObject(hdc, OBJ_FONT) == hFont, "WM_PRINT changed the selected font\n");

    ClearBitmap(hdc);
    SendMessageW(hWnd, WM_PRINT, (WPARAM)hdc, PRF_NONCLIENT);
    ok(PrintClients == 0, "WM_PRINT of the frame sent %ld WM_PRINTCLIENT\n", PrintClients);
    Pixel = GetPixel(hdc, PRINT_WIDTH / 2, ClientY / 2);
    ok(Pixel != Background, "The caption of the frame alone is 0x%06lx\n", Pixel);
    Pixel = GetPixel(hdc, ClientX + 2, ClientY + 2);
    ok(Pixel == Background, "Drawing the frame alone wrote 0x%06lx into the client part\n", Pixel);

    ClearBitmap(hdc);
    SendMessageW(hWnd, WM_PRINT, (WPARAM)hdc, PRF_CLIENT);
    ok(PrintClients == 1, "WM_PRINT of the client part sent %ld WM_PRINTCLIENT\n", PrintClients);
    Pixel = GetPixel(hdc, 0, 0);
    ok(Pixel == ClientColor, "Without PRF_NONCLIENT the client part starts with 0x%06lx at the DC origin\n", Pixel);

    SelectObject(hdc, hOld);
    DeleteObject(hRgn);
    DeleteObject(hbm);
    DeleteDC(hdc);
    DestroyWindow(hWnd);
    UnregisterClassW(L"PrintNonClient", GetModuleHandleW(NULL));
}
