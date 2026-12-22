/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Glass taskbar with screen-fixed reflections for themes that name the aerostart launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <math.h>

#define AG_BLUR 8

struct AGSTOP
{
    SHORT X;
    SHORT Light;
};

/* Light the reflections add on a 1024 pixel wide screen, in quarters, along the row 731 pixels below its top. */
static const AGSTOP g_AeroStreaks[] =
{
    { 0, 0 }, { 236, 4 }, { 243, 12 }, { 298, 12 }, { 313, -4 }, { 336, 0 }, { 342, 20 }, { 350, 44 }, { 386, 52 },
    { 431, 46 }, { 450, 20 }, { 473, 2 }, { 498, 2 }, { 507, 36 }, { 514, 44 }, { 525, 54 }, { 540, 50 }, { 549, 12 },
    { 584, 18 }, { 594, 0 }, { 630, -6 }, { 641, 0 }, { 650, 44 }, { 654, 52 }, { 683, 48 }, { 702, 34 }, { 710, 0 },
    { 832, 0 }, { 845, 28 }, { 887, 42 }, { 946, 34 }, { 973, 4 }, { 988, -4 }, { 996, 2 }, { 1005, 32 }, { 1024, 34 }
};

INT
ShellAeroStreak(INT x, INT y, INT ScreenWidth, INT ScreenHeight)
{
    INT u = MulDiv(x, 1024, max(1, ScreenWidth)) - (MulDiv(y, 768, max(1, ScreenHeight)) - 731) * 9 / 16;

    for (SIZE_T i = 1; i < _countof(g_AeroStreaks); i++)
    {
        const AGSTOP &a = g_AeroStreaks[i - 1], &b = g_AeroStreaks[i];

        if (u >= a.X && u < b.X)
            return a.Light + (b.Light - a.Light) * (u - a.X) / (b.X - a.X);
    }
    return 0;
}

BOOL
ShellAeroActive(VOID)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    LNT_LAUNCHER Launcher;

    return Engine && ShellPlasmaComposited() && Engine->ActiveLauncher(&Launcher) == S_OK && Launcher == LntLauncherAero;
}

static VOID
BlurLine(ULONG *Bits, INT Count, INT Step, INT Radius, ULONG *Line)
{
    ULONG Sum[3] = { 0, 0, 0 }, Size = 2 * Radius + 1;

    for (INT i = 0; i < Count; i++)
        Line[i] = Bits[(SIZE_T)i * Step];
    for (INT i = -Radius; i <= Radius; i++)
    {
        ULONG Pixel = Line[max(0, min(i, Count - 1))];

        for (INT c = 0; c < 3; c++)
            Sum[c] += (Pixel >> (8 * c)) & 0xFF;
    }
    for (INT i = 0; i < Count; i++)
    {
        ULONG Out = Line[min(i + Radius + 1, Count - 1)], In = Line[max(i - Radius, 0)];

        Bits[(SIZE_T)i * Step] = (Sum[0] / Size) | ((Sum[1] / Size) << 8) | ((Sum[2] / Size) << 16);
        for (INT c = 0; c < 3; c++)
            Sum[c] = Sum[c] + ((Out >> (8 * c)) & 0xFF) - ((In >> (8 * c)) & 0xFF);
    }
}

/* The share of the wallpaper left visible, in 1/256: the ends of the bar are darker than its middle. */
static INT
BarLevel(INT x, INT Tray, INT Dpi)
{
    INT Left = MulDiv(x, 96, Dpi), Right = MulDiv(x - Tray, 96, Dpi);

    if (Left < 56)
        return 159;
    if (Left < 84)
        return 159 + (Left - 56) * 52 / 28;
    if (Right > 0)
        return 155;
    if (Right > -40)
        return 155 - Right * 56 / 40;
    return 211;
}

/* FIXME: the glass shows the blurred wallpaper only, windows under the taskbar are not visible through it */
BOOL
ShellAeroPaintBar(HWND hwnd, HDC hdc)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    MONITORINFO Monitor = { sizeof(Monitor) };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    INT Width, Height, Radius, Dpi, ScreenWidth, ScreenHeight, Tray;
    ULONG *Bits = NULL, *Line;
    HBITMAP hbm;
    HGDIOBJ hOld;
    HDC hdcMem;
    RECT rc, rcTray;
    HWND hwndNotify = FindWindowExW(hwnd, NULL, L"TrayNotifyWnd", NULL);

    if (!Engine || !GetWindowRect(hwnd, &rc) ||
        !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &Monitor))
        return FALSE;
    Dpi = max(96, (INT)GetDpiForWindow(hwnd));
    Radius = MulDiv(AG_BLUR, Dpi, 96);
    Width = rc.right - rc.left;
    Height = rc.bottom - rc.top;
    Tray = hwndNotify && GetWindowRect(hwndNotify, &rcTray) ? rcTray.left - rc.left : Width - MulDiv(186, Dpi, 96);
    ScreenWidth = Monitor.rcMonitor.right - Monitor.rcMonitor.left;
    ScreenHeight = Monitor.rcMonitor.bottom - Monitor.rcMonitor.top;
    if (Width <= 0 || Height <= 0)
        return FALSE;
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    hdcMem = CreateCompatibleDC(hdc);
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    Line = (ULONG *)HeapAlloc(GetProcessHeap(), 0, max(Width, Height) * sizeof(ULONG));
    if (!hdcMem || !hbm || !Line)
    {
        if (hdcMem)
            DeleteDC(hdcMem);
        if (hbm)
            DeleteObject(hbm);
        if (Line)
            HeapFree(GetProcessHeap(), 0, Line);
        return FALSE;
    }
    hOld = SelectObject(hdcMem, hbm);
    SetViewportOrgEx(hdcMem, -rc.left, -rc.top, NULL);
    PaintDesktop(hdcMem);
    SetViewportOrgEx(hdcMem, 0, 0, NULL);
    GdiFlush();
    for (INT Pass = 0; Pass < 2; Pass++)
    {
        for (INT y = 0; y < Height; y++)
            BlurLine(Bits + (SIZE_T)y * Width, Width, 1, Radius, Line);
        for (INT x = 0; x < Width; x++)
            BlurLine(Bits + x, Height, Width, Radius, Line);
    }
    for (INT y = 0; y < Height; y++)
    {
        for (INT x = 0; x < Width; x++)
        {
            ULONG *Pixel = Bits + (SIZE_T)y * Width + x, Result = 0;
            INT Level = BarLevel(x, Tray, Dpi);
            INT Light = ShellAeroStreak(rc.left - Monitor.rcMonitor.left + x, rc.top - Monitor.rcMonitor.top + y,
                                        ScreenWidth, ScreenHeight);

            for (INT Shift = 0; Shift < 24; Shift += 8)
            {
                INT Value = (INT)((*Pixel >> Shift) & 0xFF) * Level / 256 + (Shift == 16 ? 12 : 4) + (Light + 2) / 4;

                Result |= (ULONG)max(0, min(Value, 255)) << Shift;
            }
            *Pixel = Result;
        }
    }
    BitBlt(hdc, 0, 0, Width, Height, hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcMem, hOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    HeapFree(GetProcessHeap(), 0, Line);
    return TRUE;
}

struct AGCOLOR
{
    float Pos;
    ULONG Color;
};

/* Colours of the button face by height above its centre, and of the light in its lower half by distance from it. */
static const AGCOLOR g_OrbGloss[] =
{
    { -16.5f, 0xD4DEE5 }, { -14.5f, 0xB9CCDA }, { -12.5f, 0xA4B9C8 }, { -10.5f, 0x82A0B5 }, { -8.5f, 0x5E7E97 },
    { -6.5f, 0x486A86 }, { -3.5f, 0x2C5272 }, { 0.0f, 0x0A426B }
};
static const AGCOLOR g_OrbGlow[] =
{
    { 0.0f, 0x03E4FE }, { 4.5f, 0x0BC6F1 }, { 8.0f, 0x109AD6 }, { 10.5f, 0x0D7CB7 }, { 15.0f, 0x0F78B2 },
    { 18.0f, 0x08609A }, { 20.7f, 0x044B7A }, { 24.0f, 0x00365D }
};
/* Light added by the left edge, the face at its left and right ends and the right edge of the peek button. */
static const AGCOLOR g_PeekLight[][8] =
{
    { { 2, 0x958F86 }, { 6, 0x8E8882 }, { 12, 0x676058 }, { 18, 0x3B342F }, { 24, 0x1F1D1B }, { 29, 0x25292D },
      { 33, 0x3B4656 }, { 38, 0x566880 } },
    { { 2, 0x5C5348 }, { 4, 0x483D31 }, { 7, 0x2C2212 }, { 10, 0x140A00 }, { 14, 0x000000 }, { 27, 0x020304 },
      { 33, 0x0A182D }, { 37, 0x0F2646 } },
    { { 2, 0x352919 }, { 4, 0x221604 }, { 7, 0x000000 }, { 19, 0x010000 }, { 24, 0x090808 }, { 29, 0x111923 },
      { 33, 0x182942 }, { 37, 0x1E395F } },
    { { 2, 0x71695E }, { 6, 0x50463A }, { 12, 0x271E12 }, { 16, 0x1C150D }, { 21, 0x27241F }, { 27, 0x45484C },
      { 33, 0x667384 }, { 38, 0x70839C } }
};

static ULONG
Ramp(const AGCOLOR *Stops, SIZE_T Count, float Pos)
{
    ULONG Result = 0;

    if (Pos <= Stops[0].Pos)
        return Stops[0].Color;
    for (SIZE_T i = 1; i < Count; i++)
    {
        if (Pos > Stops[i].Pos)
            continue;
        for (INT Shift = 0; Shift < 24; Shift += 8)
        {
            float a = (float)((Stops[i - 1].Color >> Shift) & 0xFF), b = (float)((Stops[i].Color >> Shift) & 0xFF);
            float t = (Pos - Stops[i - 1].Pos) / (Stops[i].Pos - Stops[i - 1].Pos);

            Result |= (ULONG)(a + (b - a) * t + 0.5f) << Shift;
        }
        return Result;
    }
    return Stops[Count - 1].Color;
}

static ULONG
Mix(ULONG From, ULONG To, float Share)
{
    ULONG Result = 0;

    for (INT Shift = 0; Shift < 24; Shift += 8)
    {
        float a = (float)((From >> Shift) & 0xFF), b = (float)((To >> Shift) & 0xFF);

        Result |= (ULONG)(a + (b - a) * Share + 0.5f) << Shift;
    }
    return Result;
}

static ULONG
AddLight(ULONG Pixel, ULONG Light)
{
    ULONG Result = 0;

    for (INT Shift = 0; Shift < 24; Shift += 8)
    {
        ULONG Value = (Pixel >> Shift) & 0xFF;

        Result |= (Value + (255 - Value) * ((Light >> Shift) & 0xFF) / 255) << Shift;
    }
    return Result;
}

static ULONG
OrbColor(ULONG Back, float dx, float dy)
{
    float r = sqrtf(dx * dx + dy * dy);
    ULONG Color;

    if (r >= 19.0f)
        return Back;
    if (r >= 18.0f)
        return Mix(Back, 0xFFFFFF, 0.3f + max(0.0f, -dy) / 18.5f * 0.2f);
    if (dy < 0.0f)
    {
        Color = Ramp(g_OrbGloss, _countof(g_OrbGloss), dy);
        if (r < 16.5f && r > 14.5f)
            Color = Mix(Color, 0xFFFFFF, (r - 14.5f) * 0.2f * min(1.0f, -dy / 8.0f));
    }
    else
    {
        Color = Ramp(g_OrbGlow, _countof(g_OrbGlow), sqrtf(dx * dx + (dy - 17.0f) * (dy - 17.0f)));
    }
    return r >= 16.5f ? Mix(Color, 0x064A78, dy < 0.0f ? 0.8f : 0.4f) : Color;
}

static ULONG
PeekColor(ULONG Back, INT x, INT y, INT Width, INT Height)
{
    float Row = y * 40.0f / Height;

    if (x == 0 || x == Width - 1)
        return Mix(Back, 0x000000, 0.1f + 0.15f * min(1.0f, min(Row, 40.0f - Row) / 14.0f));
    if (Row < 1.0f || Row >= 39.0f)
        return Row < 1.0f ? Back : Mix(Back, 0x000000, 0.12f);
    if (Row < 2.0f)
        return Back;
    if (x == 1)
        return AddLight(Back, Ramp(g_PeekLight[0], 8, Row));
    if (x == Width - 2 || Row >= 38.0f)
        return AddLight(Back, Ramp(g_PeekLight[3], 8, Row));
    return AddLight(Back, Mix(Ramp(g_PeekLight[1], 8, Row), Ramp(g_PeekLight[2], 8, Row),
                              (float)(x - 2) / max(1, Width - 5)));
}

static BOOL
PaintOver(HDC hdc, const RECT *prc, INT Dpi, BOOL Orb, BOOL Lit)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), prc->right - prc->left, prc->top - prc->bottom, 1, 32, BI_RGB } };
    INT Width = prc->right - prc->left, Height = prc->bottom - prc->top;
    ULONG *Bits = NULL;
    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbm = hdcMem ? CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0) : NULL;
    HGDIOBJ hOld;

    if (!hbm)
    {
        if (hdcMem)
            DeleteDC(hdcMem);
        return FALSE;
    }
    hOld = SelectObject(hdcMem, hbm);
    BitBlt(hdcMem, 0, 0, Width, Height, hdc, prc->left, prc->top, SRCCOPY);
    GdiFlush();
    for (INT y = 0; y < Height; y++)
    {
        for (INT x = 0; x < Width; x++)
        {
            ULONG *Pixel = Bits + (SIZE_T)y * Width + x, Back = *Pixel & 0xFFFFFF, Sum[3] = { 0, 0, 0 };

            if (!Orb)
            {
                *Pixel = PeekColor(Back, x, y, Width, Height);
                if (Lit)
                    *Pixel = AddLight(*Pixel, 0x282828);
                continue;
            }
            for (INT i = 0; i < 16; i++)
            {
                float dx = (x + ((i & 3) + 0.5f) / 4.0f - Width / 2.0f) * 96.0f / Dpi;
                float dy = (y + ((i >> 2) + 0.5f) / 4.0f - Height / 2.0f) * 96.0f / Dpi;
                ULONG Color = OrbColor(Back, dx, dy);

                if (Lit && dx * dx + dy * dy < 18.0f * 18.0f)
                    Color = AddLight(Color, 0x243830);
                for (INT c = 0; c < 3; c++)
                    Sum[c] += (Color >> (8 * c)) & 0xFF;
            }
            *Pixel = ((Sum[0] + 8) / 16) | (((Sum[1] + 8) / 16) << 8) | (((Sum[2] + 8) / 16) << 16);
        }
    }
    BitBlt(hdc, prc->left, prc->top, Width, Height, hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcMem, hOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    return TRUE;
}

static VOID
BlendPoint(HDC hdc, INT x, INT y, COLORREF Color, float Share)
{
    COLORREF Back = Share > 0.0f ? GetPixel(hdc, x, y) : CLR_INVALID;

    if (Back != CLR_INVALID)
        SetPixelV(hdc, x, y, Mix(Back, Color, min(1.0f, Share)));
}

VOID
ShellAeroPaintMagnifier(HDC hdc, INT Left, INT Top, INT Dpi)
{
    static const AGCOLOR Rows[] =
    {
        { 0.0f, RGB(0x32, 0xAE, 0xD8) }, { 4.0f, RGB(0x3C, 0x7C, 0xBE) }, { 7.0f, RGB(0x39, 0x5E, 0x9F) },
        { 10.0f, RGB(0x24, 0x3C, 0x6B) }
    };
    float Unit = 96.0f / Dpi;
    INT Size = MulDiv(14, Dpi, 96);

    for (INT y = 0; y < Size; y++)
    {
        for (INT x = 0; x < Size; x++)
        {
            INT Hits = 0;

            for (INT i = 0; i < 16; i++)
            {
                float fx = (x + ((i & 3) + 0.5f) / 4.0f) * Unit, fy = (y + ((i >> 2) + 0.5f) / 4.0f) * Unit;
                float r = sqrtf((fx - 8.0f) * (fx - 8.0f) + (fy - 5.0f) * (fy - 5.0f));

                Hits += (r <= 4.9f && r >= 3.1f) || (r > 4.4f && fabsf(fx + fy - 13.0f) < 1.5f && fy > fx && fy < 12.6f);
            }
            BlendPoint(hdc, Left + x, Top + y, Ramp(Rows, _countof(Rows), y * Unit), Hits / 16.0f);
        }
    }
}

VOID
ShellAeroPaintArrow(HDC hdc, const RECT *prc, INT Dpi, BOOL Down)
{
    INT Rows = MulDiv(4, Dpi, 96), x = (prc->left + prc->right) / 2, Top = (prc->top + prc->bottom) / 2 - MulDiv(1, Dpi, 96);

    for (INT Row = -1; Row <= Rows; Row++)
    {
        INT y = Down ? Top + Rows - 1 - Row : Top + Row, Half = min(Row, Rows - 1);

        for (INT i = -Half - 2; i <= Half + 2; i++)
        {
            BOOL Edge = Row < 0 || Row == Rows || abs(i) > Half;
            BYTE Level = (BYTE)(255 - max(0, Row) * 42 / Rows);

            BlendPoint(hdc, x + i, y, Edge ? RGB(8, 22, 46) : RGB(Level, Level, min(255, Level + 5)),
                       !Edge ? 1.0f : abs(i) > Half + 1 ? 0.15f : 0.4f);
        }
    }
}

VOID
ShellAeroPaintPlay(HDC hdc, INT x, INT Middle, INT Dpi)
{
    INT Half = MulDiv(4, Dpi, 96) - 1;

    for (INT Row = -Half - 1; Row <= Half + 1; Row++)
    {
        INT Width = Half + 1 - abs(Row);

        for (INT Column = -1; Column <= Width + 1; Column++)
        {
            BOOL Inside = Column >= 0 && Column < Width;
            BYTE Level = Row < 0 ? 0xFF : Row == 0 ? 0xEC : 0xD4;

            BlendPoint(hdc, x + Column, Middle + Row, Inside ? RGB(Level, min(255, Level + 5), min(255, Level + 12)) : 0,
                       Inside ? 1.0f : Column > Width ? 0.2f : 0.5f);
        }
    }
}

/* Light and shade of a task button 60 pixels wide and 40 high, in 1/255 of the glass under it, measured on public captures. */
static const BYTE g_TaskUpper[][25] =
{
    { 184, 177, 170, 164, 157, 150, 142, 135, 127, 118, 111, 103, 95, 87, 81, 73, 67, 60, 54, 50, 46, 41, 37, 34, 31 },
    { 217, 214, 211, 208, 205, 201, 197, 192, 187, 181, 174, 168, 160, 154, 147, 140, 135, 129, 125, 121, 118, 116, 115, 115,
      116 }
};
static const BYTE g_TaskLower[][30] =
{
    { 63, 60, 57, 53, 51, 47, 45, 41, 39, 35, 34, 31, 29, 27, 23, 21, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 },
    { 139, 135, 130, 126, 122, 117, 112, 108, 105, 102, 99, 98, 96, 94, 95, 96, 97, 98, 102, 103, 106, 110, 113, 116, 120,
      123, 127, 130, 133, 136 }
};
static const BYTE g_TaskEdge[][10] =
{
    { 140, 207, 205, 193, 174, 155, 133, 114, 100, 61 }, { 238, 255, 255, 251, 242, 231, 222, 217, 214, 199 },
    { 94, 122, 118, 118, 120, 129, 137, 143, 144, 84 }, { 204, 218, 212, 208, 210, 214, 221, 227, 228, 215 },
    { 188, 204, 193, 174, 152, 129, 110, 100, 100, 102 }, { 120, 113, 102, 102, 109, 121, 134, 146, 153, 142 }
};

static float
TaskEdge(INT Row, float y)
{
    float Step = max(0.0f, min(8.999f, (y - 2.0f) / 4.0f));
    INT i = (INT)Step;

    return g_TaskEdge[Row][i] + (g_TaskEdge[Row][i + 1] - g_TaskEdge[Row][i]) * (Step - i);
}

static float
TaskFace(INT Active, INT x, INT y)
{
    float Far = (float)max(0, 46 - x), Curve = 7.5f + 0.0117f * Far * Far, Cover, Upper, Lower, Slope;
    INT Row = max(2, min(37, y));

    Lower = g_TaskLower[Active][max(0, min(29, Row - 8))];
    if (!Active && Row > 21)
        Lower -= 19.0f * min(1.0f, (Row - 21) / 13.0f) * expf(-(x - 42) * (x - 42) / 81.0f);
    Slope = x <= 14 ? max(0, x - 4) * (Active ? 0.4f : 0.6f) :
            x <= 46 ? (Active ? 4.0f + (x - 14) * 1.28f : 6.0f + (x - 14) * 2.55f) :
                      (Active ? 45.0f + (x - 46) * 1.15f : 88.0f + (x - 46) * 1.45f);
    Upper = g_TaskUpper[Active][min(24, Row - 2)] - Slope;
    Cover = max(0.0f, min(1.0f, Curve - Row + 0.5f));
    return Lower + max(0.0f, Upper - Lower) * Cover;
}

/* The light is positive, the shade is negative. */
static float
TaskLight(INT Active, INT x, INT y, INT Width)
{
    INT Right = Width - 1 - x, Side = x < Width / 2 ? x : Right, Wide = x < Width / 2 ? x : 59 - Right;
    float Along = min(1.0f, x / (float)max(1, Width - 1));

    if (y == 0)
        return Side == 0 ? -156.0f : Side == 1 ? -198.0f : -(236.0f - 24.0f * max(0.0f, Along - 0.4f) / 0.6f);
    if (y == 39)
        return Side == 0 ? -2.0f : Side == 1 ? -72.0f : Side == 2 ? -116.0f : -(114.0f + 42.0f * Along);
    if (y == 1 || y == 38)
    {
        float Line = y == 1 ? (Active ? 255.0f - 18.0f * Along : 229.0f - 44.0f * Along) :
                              (Active ? 213.0f + 18.0f * Along : 86.0f + 45.0f * Along);

        if (Side == 0)
            return y == 1 ? -30.0f : x ? -94.0f : -65.0f;
        if (Side == 1)
            return Active ? (y == 1 ? 30.0f : 5.0f) : (y == 1 ? 0.0f : -44.0f);
        return Side == 2 && y == 38 ? Line * (Active ? 0.9f : 0.5f) : Side == 2 ? Line * 0.92f : Line;
    }
    if (Side == 0)
        return -TaskEdge(x ? 5 : 4, (float)y);
    if (Side == 1)
        return TaskEdge((x == 1 ? 0 : 2) + Active, (float)y);
    return TaskFace(Active, Wide, y) + (y == 37 && Side == 2 ? 20.0f : 0.0f);
}

VOID
ShellAeroPaintTask(HDC hdc, const RECT *prc, INT Dpi, INT Layers, BOOL Active, COLORREF Glow, RECT *prcFace)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), prc->right - prc->left, prc->top - prc->bottom, 1, 32, BI_RGB } };
    INT Width = prc->right - prc->left, Height = prc->bottom - prc->top, Cell = MulDiv(Width, 96, Dpi), Step, Front;
    ULONG Tint = RGB(GetBValue(Glow), GetGValue(Glow), GetRValue(Glow)), *Bits = NULL;
    HDC hdcMem;
    HBITMAP hbm;
    HGDIOBJ hOld;

    Layers = max(1, min(Layers, 3));
    Step = Layers == 2 ? 5 : 4;
    Front = Cell - (Layers - 1) * Step;
    *prcFace = *prc;
    prcFace->right = prcFace->left + MulDiv(Front, Dpi, 96);
    if (Width <= 0 || Height <= 0 || Front < 8 || !(hdcMem = CreateCompatibleDC(hdc)))
        return;
    hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (!hbm)
    {
        DeleteDC(hdcMem);
        return;
    }
    hOld = SelectObject(hdcMem, hbm);
    BitBlt(hdcMem, 0, 0, Width, Height, hdc, prc->left, prc->top, SRCCOPY);
    GdiFlush();
    for (INT y = 0; y < Height; y++)
    {
        INT v = min(39, y * 40 / Height);

        for (INT x = 0; x < Width; x++)
        {
            ULONG *Pixel = Bits + (SIZE_T)y * Width + x, Color = *Pixel & 0xFFFFFF;
            INT u = min(Cell - 1, MulDiv(x, 96, Dpi)), Right = Front - 1;
            float Light;

            while (u > Right)
                Right += Step;
            Light = TaskLight(Active, u + Front - 1 - Right, v, Front);
            if (Right >= Front && Light > 0.0f)
                Light *= Right - u == 1 ? 0.7f : 0.6f;
            if (Glow != CLR_NONE && u > 0 && u < Right && v > 0 && v < 39)
            {
                float dx = (u - Front / 2.0f) / 34.0f, dy = (v - 40.0f) / 40.0f;

                Color = Mix(Color, Tint, 0.75f * max(0.0f, 1.0f - (dx * dx + dy * dy) * 0.8f));
            }
            *Pixel = Mix(Color, Light < 0.0f ? 0x000000 : 0xFFFFFF, min(1.0f, fabsf(Light) / 255.0f));
        }
    }
    BitBlt(hdc, prc->left, prc->top, Width, Height, hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcMem, hOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
}

BOOL
ShellAeroPaintOrb(HDC hdc, const RECT *prc, INT Dpi, BOOL Lit)
{
    return PaintOver(hdc, prc, max(96, Dpi), TRUE, Lit);
}

BOOL
ShellAeroPaintPeek(HDC hdc, const RECT *prc, INT Dpi, BOOL Lit)
{
    return PaintOver(hdc, prc, max(96, Dpi), FALSE, Lit);
}
