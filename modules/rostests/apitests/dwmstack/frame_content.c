/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check how painted colours blend with an extended window frame
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>
#include <dwm/settings.h>

#define FRAME_BACKDROP_TYPE 38
#define FRAME_DARK_MODE     20
#define FRAME_BACK          RGB(200, 60, 30)
#define FRAME_CELL          24
#define FRAME_BAND          40
#define FRAME_TOLERANCE     4

enum { CellBlack, CellGdi, CellDibEmpty, CellDibZero, CellDibHalf, CellDibOpaque, CellCount };

/* Premultiplied, as DWM reads it; black and the GDI colour carry no alpha */
static const struct
{
    PCSTR Name;
    BOOL Gdi;
    BYTE Alpha, Red, Green, Blue;
} FrameCells[CellCount] =
{
    { "GDI black", TRUE, 0, 0, 0, 0 },
    { "GDI colour", TRUE, 0, 64, 96, 128 },
    { "bitmap with alpha 0 and no colour", FALSE, 0, 0, 0, 0 },
    { "bitmap with alpha 0 and a colour", FALSE, 0, 64, 96, 128 },
    { "bitmap with alpha 128", FALSE, 128, 32, 48, 64 },
    { "bitmap with alpha 255", FALSE, 255, 64, 96, 128 },
};

static const struct
{
    PCSTR Name;
    int Type;
    BOOL Dark;
    BOOL Activate;
} FrameCases[] =
{
    { "no material, light", 1, FALSE, FALSE },
    { "no material, light, active", 1, FALSE, TRUE },
    { "no material, dark", 1, TRUE, FALSE },
    { "no material, dark, active", 1, TRUE, TRUE },
    { "Mica, light", 2, FALSE, FALSE },
    { "Mica, dark", 2, TRUE, FALSE },
    { "Acrylic, light", 3, FALSE, FALSE },
    { "Acrylic, dark", 3, TRUE, FALSE },
    { "Tabbed, light", 4, FALSE, FALSE },
    { "Tabbed, dark", 4, TRUE, FALSE },
};

static VOID
PaintCell(HDC Dc, int Index, int Height)
{
    RECT Rect = { Index * FRAME_CELL, 0, (Index + 1) * FRAME_CELL, Height };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB } };
    DWORD Pixel = ((DWORD)FrameCells[Index].Alpha << 24) | ((DWORD)FrameCells[Index].Red << 16) |
                  ((DWORD)FrameCells[Index].Green << 8) | FrameCells[Index].Blue;

    if (FrameCells[Index].Gdi)
    {
        HBRUSH Brush = CreateSolidBrush(RGB(FrameCells[Index].Red, FrameCells[Index].Green, FrameCells[Index].Blue));

        FillRect(Dc, &Rect, Brush);
        DeleteObject(Brush);
    }
    else
    {
        HDC Memory = CreateCompatibleDC(Dc);
        PDWORD Bits = NULL;
        HBITMAP Bitmap;
        HGDIOBJ Old;
        int i;

        Info.bmiHeader.biWidth = FRAME_CELL;
        Info.bmiHeader.biHeight = -Height;
        Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
        if (Bitmap)
        {
            for (i = 0; i < FRAME_CELL * Height; i++)
                Bits[i] = Pixel;
            Old = SelectObject(Memory, Bitmap);
            BitBlt(Dc, Rect.left, 0, FRAME_CELL, Height, Memory, 0, 0, SRCCOPY);
            SelectObject(Memory, Old);
            DeleteObject(Bitmap);
        }
        DeleteDC(Memory);
    }
}

static LRESULT CALLBACK
FrameWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        RECT Client;
        int i;

        GetClientRect(Window, &Client);
        if (GetWindowLongPtrW(Window, GWLP_USERDATA))
        {
            HBRUSH Brush = CreateSolidBrush(FRAME_BACK);

            FillRect(Dc, &Client, Brush);
            DeleteObject(Brush);
        }
        else
        {
            FillRect(Dc, &Client, (HBRUSH)GetStockObject(BLACK_BRUSH));
            for (i = 0; i < CellCount; i++)
                PaintCell(Dc, i, Client.bottom);
        }
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
ShowFrame(int Type, BOOL Dark, BOOL Activate, BOOL OpaquePaint)
{
    MARGINS Margins = { 0, 0, FRAME_BAND, 0 };
    BOOL Off = TRUE;
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFrameContent", L"Frame content",
                                  WS_OVERLAPPEDWINDOW, 300, 280, 320, 240, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "Creating the window failed\n");
    if (!Window)
        return NULL;
    ok(DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off)) == S_OK,
       "The transitions could not be disabled\n");
    ok(DwmSetWindowAttribute(Window, FRAME_BACKDROP_TYPE, &Type, sizeof(Type)) == S_OK,
       "Backdrop type %d could not be set\n", Type);
    ok(DwmSetWindowAttribute(Window, FRAME_DARK_MODE, &Dark, sizeof(Dark)) == S_OK,
       "Dark mode %d could not be set\n", Dark);
    if (OpaquePaint)
        ok(SetPropW(Window, DWM_PROP_OPAQUE_FRAME_PAINT, (HANDLE)1), "The opaque paint prop could not be set\n");
    ok(DwmExtendFrameIntoClientArea(Window, &Margins) == S_OK, "The frame could not be extended\n");
    ShowWindow(Window, Activate ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (Activate)
        SetForegroundWindow(Window);
    UpdateWindow(Window);
    GdiFlush();
    ok(DwmFlush() == S_OK, "DwmFlush failed\n");
    ok(DwmFlush() == S_OK, "DwmFlush failed\n");
    return Window;
}

static COLORREF
CellColor(HWND Window, int Index, BOOL InBand)
{
    POINT Point = { Index * FRAME_CELL + FRAME_CELL / 2, InBand ? FRAME_BAND / 2 : FRAME_BAND + 40 };
    HDC Screen = GetDC(NULL);
    COLORREF Color;

    ClientToScreen(Window, &Point);
    Color = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    return Color;
}

static BOOL
Near(COLORREF Color, COLORREF Expected, int Tolerance)
{
    return abs(GetRValue(Color) - GetRValue(Expected)) <= Tolerance &&
           abs(GetGValue(Color) - GetGValue(Expected)) <= Tolerance &&
           abs(GetBValue(Color) - GetBValue(Expected)) <= Tolerance;
}

static BYTE
Over(BYTE Painted, BYTE Alpha, BYTE Material)
{
    return (BYTE)min(255, Painted + (Material * (255 - Alpha) + 127) / 255);
}

static COLORREF
CellOver(int Index, COLORREF Material)
{
    BYTE Alpha = FrameCells[Index].Alpha;

    return RGB(Over(FrameCells[Index].Red, Alpha, GetRValue(Material)),
               Over(FrameCells[Index].Green, Alpha, GetGValue(Material)),
               Over(FrameCells[Index].Blue, Alpha, GetBValue(Material)));
}

static HWND
FrameSetup(VOID)
{
    WNDCLASSW Class = { 0 };
    BOOL Enabled = FALSE;
    HWND Back;

    if (FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return NULL;
    }
    Class.lpfnWndProc = FrameWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFrameContent";
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFrameContent", L"", WS_POPUP, 250, 250, 420, 300,
                           NULL, NULL, Class.hInstance, NULL);
    ok(Back != NULL, "Creating the window behind failed\n");
    if (Back)
    {
        SetWindowLongPtrW(Back, GWLP_USERDATA, 1);
        ShowWindow(Back, SW_SHOWNOACTIVATE);
        UpdateWindow(Back);
    }
    return Back;
}

START_TEST(frame_content)
{
    HWND Back = FrameSetup(), Window;
    COLORREF Material, Color, Expected;
    UINT i;
    int Cell;

    if (!Back)
        return;
    for (i = 0; i < _countof(FrameCases); i++)
    {
        Window = ShowFrame(FrameCases[i].Type, FrameCases[i].Dark, FrameCases[i].Activate, FALSE);
        if (!Window)
            continue;
        if (FrameCases[i].Activate)
            ok(GetForegroundWindow() == Window, "%s: the window is not active\n", FrameCases[i].Name);
        Material = CellColor(Window, CellBlack, TRUE);
        if (FrameCases[i].Type == 1)
        {
            Expected = !FrameCases[i].Dark ? RGB(255, 255, 255) :
                       GetForegroundWindow() == Window ? RGB(0, 0, 0) : RGB(43, 43, 43);
            ok(Material == Expected, "%s: the extended frame shows 0x%06lx, expected 0x%06lx\n", FrameCases[i].Name,
               Material, Expected);
        }
        for (Cell = 0; Cell < CellCount; Cell++)
        {
            Color = CellColor(Window, Cell, TRUE);
            Expected = CellOver(Cell, Material);
            ok(Near(Color, Expected, FRAME_TOLERANCE),
               "%s: %s in the extended frame shows 0x%06lx, expected 0x%06lx over the material 0x%06lx\n",
               FrameCases[i].Name, FrameCells[Cell].Name, Color, Expected, Material);
            Color = CellColor(Window, Cell, FALSE);
            Expected = RGB(FrameCells[Cell].Red, FrameCells[Cell].Green, FrameCells[Cell].Blue);
            ok(Color == Expected, "%s: %s below the extended frame shows 0x%06lx, expected 0x%06lx\n",
               FrameCases[i].Name, FrameCells[Cell].Name, Color, Expected);
        }
        DestroyWindow(Window);
    }
    DestroyWindow(Back);
    UnregisterClassW(L"DwmFrameContent", GetModuleHandleW(NULL));
}

START_TEST(frame_opaque_paint)
{
    HWND Back, Window;
    COLORREF Color;

    if (!FindWindowW(DWM_SETTINGS_CLASS, NULL))
    {
        skip("the LiberNT compositor is not running\n");
        return;
    }
    Back = FrameSetup();
    if (!Back)
        return;
    Window = ShowFrame(2, TRUE, FALSE, TRUE);
    if (Window)
    {
        Color = CellColor(Window, CellGdi, TRUE);
        ok(Color == RGB(64, 96, 128), "A GDI colour in an opaque-paint frame shows 0x%06lx\n", Color);
        Color = CellColor(Window, CellBlack, TRUE);
        ok(Color != RGB(0, 0, 0), "Black in an opaque-paint frame shows black instead of the material\n");
        DestroyWindow(Window);
    }
    DestroyWindow(Back);
    UnregisterClassW(L"DwmFrameContent", GetModuleHandleW(NULL));
}
