/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Glass Explorer frame for themes that name the aerostart launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cabinet.h"
#include "aero.h"
#include <libernt/aerolight.h>
#include <libernt/lnttheme.h>
#include <math.h>

/* The white light the side borders carry, in percent, by distance from the top */
static const struct { SHORT Y; BYTE Active; BYTE Inactive; } g_Sides[] =
{
    { 0, 36, 16 }, { 26, 35, 16 }, { 58, 33, 15 }, { 66, 32, 14 }, { 82, 29, 12 }, { 98, 25, 11 }, { 114, 21, 8 },
    { 122, 21, 6 }, { 130, 23, 6 }, { 138, 26, 5 }, { 146, 31, 4 }, { 154, 37, 4 }, { 162, 45, 6 }, { 170, 55, 8 },
    { 178, 64, 9 }, { 186, 74, 9 }, { 190, 73, 6 }, { 194, 70, 0 }, { 197, 0, 0 }
};
BOOL
CabinetAeroActive()
{
    typedef HRESULT(WINAPI * PFN_ACTIVE_LAUNCHER)(LNT_LAUNCHER *);
    static PFN_ACTIVE_LAUNCHER pActiveLauncher;
    static BOOL loaded;
    HIGHCONTRASTW contrast = { sizeof(contrast) };
    LNT_LAUNCHER launcher;

    if (!loaded)
    {
        HMODULE engine = LoadLibraryW(L"lnttheme.dll");

        pActiveLauncher = engine ? (PFN_ACTIVE_LAUNCHER)GetProcAddress(engine, "LntThemeGetActiveLauncher") : NULL;
        loaded = TRUE;
    }
    if (!pActiveLauncher || !CabinetComposedFrame() ||
        (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
         (contrast.dwFlags & HCF_HIGHCONTRASTON)))
        return FALSE;
    return pActiveLauncher(&launcher) == S_OK && launcher == LntLauncherAero;
}

BOOL
CabinetAeroWindowActive(HWND hwnd)
{
    return GetPropW(GetAncestor(hwnd, GA_ROOT), CABINET_AERO_INACTIVE_PROP) == NULL;
}

static float
Lerp(float a, float b, float t)
{
    return a + (b - a) * min(1.0f, max(0.0f, t));
}

static float
Smooth(float edge0, float edge1, float x)
{
    float t = min(1.0f, max(0.0f, (x - edge0) / (edge1 - edge0)));

    return t * t * (3.0f - 2.0f * t);
}

static float
SideGlow(float y, BOOL active)
{
    for (UINT i = 1; i < _countof(g_Sides); i++)
    {
        if (y < g_Sides[i].Y)
        {
            float t = (y - g_Sides[i - 1].Y) / (g_Sides[i].Y - g_Sides[i - 1].Y);

            return Lerp(active ? g_Sides[i - 1].Active : g_Sides[i - 1].Inactive,
                        active ? g_Sides[i].Active : g_Sides[i].Inactive, t) / 100.0f;
        }
    }
    return 0.0f;
}

CabinetAeroSurface::CabinetAeroSurface(HWND hwnd, const RECT &rc) :
    m_hwnd(hwnd),
    m_Root(GetAncestor(hwnd, GA_ROOT)),
    m_Dc(NULL),
    m_Bitmap(NULL),
    m_Old(NULL),
    m_Bits(NULL),
    m_Rect(rc),
    m_Width(rc.right - rc.left),
    m_Height(rc.bottom - rc.top),
    m_Dpi(max(96, (int)GetDpiForWindow(hwnd)))
{
    BITMAPINFO info = { { sizeof(BITMAPINFOHEADER), m_Width, -m_Height, 1, 32, BI_RGB } };

    m_Origin.x = rc.left;
    m_Origin.y = rc.top;
    MapWindowPoints(hwnd, m_Root, &m_Origin, 1);
    if (m_Width <= 0 || m_Height <= 0 || !(m_Dc = CreateCompatibleDC(NULL)))
        return;
    m_Bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&m_Bits, NULL, 0);
    if (!m_Bitmap)
    {
        m_Bits = NULL;
        return;
    }
    m_Old = SelectObject(m_Dc, m_Bitmap);
}

CabinetAeroSurface::~CabinetAeroSurface()
{
    if (m_Old)
        SelectObject(m_Dc, m_Old);
    if (m_Bitmap)
        DeleteObject(m_Bitmap);
    if (m_Dc)
        DeleteDC(m_Dc);
}

CabinetAeroSurface::PIXEL
CabinetAeroSurface::Read(int x, int y) const
{
    DWORD value = m_Bits[(SIZE_T)y * m_Width + x];

    return { (float)((value >> 16) & 0xFF), (float)((value >> 8) & 0xFF), (float)(value & 0xFF),
             (float)(value >> 24) / 255.0f };
}

void
CabinetAeroSurface::Write(int x, int y, const PIXEL &pixel)
{
    DWORD r = (DWORD)min(255.0f, max(0.0f, pixel.R + 0.5f)), g = (DWORD)min(255.0f, max(0.0f, pixel.G + 0.5f));
    DWORD b = (DWORD)min(255.0f, max(0.0f, pixel.B + 0.5f)), a = (DWORD)(min(1.0f, max(0.0f, pixel.A)) * 255.0f + 0.5f);

    if (!a && (r | g | b))
        a = 1;
    m_Bits[(SIZE_T)y * m_Width + x] = a << 24 | r << 16 | g << 8 | b;
}

void
CabinetAeroSurface::Over(PIXEL &pixel, float r, float g, float b, float a)
{
    pixel.R = pixel.R * (1.0f - a) + r;
    pixel.G = pixel.G * (1.0f - a) + g;
    pixel.B = pixel.B * (1.0f - a) + b;
    pixel.A = pixel.A * (1.0f - a) + a;
}

void
CabinetAeroSurface::Over(PIXEL &pixel, COLORREF color, float a)
{
    Over(pixel, GetRValue(color) * a, GetGValue(color) * a, GetBValue(color) * a, a);
}

static const struct { BYTE Dark[8]; BYTE Light[8]; } g_Corner[8] =
{
    /* Coverage of the outline and of the light line inside it around the rounded upper left corner, in percent */
    { { 0, 0, 0, 0, 40, 85, 100, 100 }, { 0, 0, 0, 0, 0, 0, 0, 0 } },
    { { 0, 0, 0, 75, 95, 45, 0, 0 }, { 0, 0, 0, 0, 10, 55, 100, 100 } },
    { { 0, 0, 90, 45, 0, 0, 0, 0 }, { 0, 0, 5, 55, 75, 25, 0, 0 } },
    { { 0, 75, 45, 0, 0, 0, 0, 0 }, { 0, 0, 55, 55, 0, 0, 0, 0 } },
    { { 40, 95, 0, 0, 0, 0, 0, 0 }, { 0, 10, 75, 0, 0, 0, 0, 0 } },
    { { 85, 45, 0, 0, 0, 0, 0, 0 }, { 0, 55, 25, 0, 0, 0, 0, 0 } },
    { { 100, 0, 0, 0, 0, 0, 0, 0 }, { 0, 92, 0, 0, 0, 0, 0, 0 } },
    { { 100, 0, 0, 0, 0, 0, 0, 0 }, { 0, 100, 0, 0, 0, 0, 0, 0 } }
};

void
CabinetAeroSurface::Glass()
{
    BOOL active = CabinetAeroWindowActive(m_hwnd), zoomed = IsZoomed(m_Root);
    MONITORINFO monitor = { sizeof(monitor) };
    POINT screen = { 0, 0 };
    RECT client;
    float unit = 96.0f / m_Dpi, width, screenWidth, screenHeight;
    int inner = MulDiv(CABINET_AERO_BORDER, m_Dpi, 96), one = max(1, MulDiv(1, m_Dpi, 96)), head;

    GetClientRect(m_Root, &client);
    ClientToScreen(m_Root, &screen);
    GetMonitorInfoW(MonitorFromWindow(m_Root, MONITOR_DEFAULTTONEAREST), &monitor);
    screenWidth = (float)max(1L, monitor.rcMonitor.right - monitor.rcMonitor.left);
    screenHeight = (float)max(1L, monitor.rcMonitor.bottom - monitor.rcMonitor.top);
    width = client.right * unit;
    head = (int)(LONG_PTR)GetPropW(m_Root, CABINET_AERO_HEAD_PROP);
    for (int y = 0; y < m_Height; y++)
    {
        int cy = m_Origin.y + y, fromBottom = client.bottom - 1 - cy;

        for (int x = 0; x < m_Width; x++)
        {
            int cx = m_Origin.x + x, fromRight = client.right - 1 - cx;
            int side = min(cx, fromRight), edge = min(side, min(cy, fromBottom));
            PIXEL pixel = { 0.0f, 0.0f, 0.0f, 0.0f };
            BOOL inside = !zoomed && side >= inner && cy >= head && fromBottom >= inner;
            BOOL frame = !zoomed && !inside && side >= inner - 2 * one && cy >= head - 2 * one &&
                         fromBottom >= inner - 2 * one;
            float px = cx * unit, py = cy * unit, right = width - 1.0f - px, glow, light;

            if (inside)
                continue;
            if (frame && side >= inner - one && cy >= head - one && fromBottom >= inner - one)
            {
                Over(pixel, active ? 19.0f : 26.0f, active ? 19.0f : 36.0f, active ? 19.0f : 44.0f, 0.58f);
                Write(x, y, pixel);
                continue;
            }
            light = AeroLight((screen.x + cx - monitor.rcMonitor.left) * 1024.0f / screenWidth,
                              (screen.y + cy - monitor.rcMonitor.top) * 768.0f / screenHeight,
                              (screen.x + client.right / 2 - monitor.rcMonitor.left) * 1024.0f / screenWidth);
            if (active)
                Over(pixel, light, light, light, 0.0f);
            else
                Over(pixel, light * 0.80f, light * 0.72f, light * 0.58f, 0.0f);
            if (cy < head)
            {
                float mid = 137.0f - 1.6f * (py - 3.0f) + 0.19f * max(0.0f, py - 35.0f), reach = 66.0f - 0.35f * (py - 3.0f);

                glow = (active ? 0.355f : 0.16f) * (1.0f - Smooth(mid - reach, mid + reach, min(px, right)));
                if (px < 6.0f || right < 6.0f)
                    glow = SideGlow(py, active);
            }
            else
                glow = side < inner ? SideGlow(py, active) : 0.0f;
            if (!active)
                Over(pixel, 15.0f, 39.0f, 56.0f, 0.0f);
            Over(pixel, RGB(255, 255, 255), glow);
            if (frame)
                Over(pixel, 136.0f, 136.0f, 136.0f, 0.54f);
            if (!zoomed)
            {
                int row = min(cy, fromBottom) / one, column = side / one;

                if (row < 8 && column < 8 && row + column < 14)
                {
                    Over(pixel, RGB(255, 255, 255), g_Corner[row].Light[column] * 0.0079f);
                    Over(pixel, RGB(1, 1, 1), g_Corner[row].Dark[column] * 0.0080f);
                }
                else if (edge < one)
                    Over(pixel, RGB(1, 1, 1), active ? 0.80f : 0.70f);
                else if (edge < 2 * one)
                    Over(pixel, RGB(255, 255, 255), active ? 0.79f : 0.59f);
            }
            Write(x, y, pixel);
        }
    }
}

void
CabinetAeroSurface::White()
{
    for (SIZE_T i = 0; i < (SIZE_T)m_Width * m_Height; i++)
        m_Bits[i] = 0x00FFFFFF;
}

void
CabinetAeroSurface::Field(int top, BOOL focus, int separator)
{
    int one = max(1, MulDiv(1, m_Dpi, 96)), last = m_Width - 1, bottom = m_Height - 1 - top;

    for (int y = top; y <= bottom; y++)
    {
        float t = (float)(y - top) / max(1, bottom - top);

        for (int x = 0; x < m_Width; x++)
        {
            int side = min(x, last - x), rim = min(side, min(y - top, bottom - y)) / one;
            int corner = side / one + min(y - top, bottom - y) / one;
            PIXEL pixel = Read(x, y);
            float dark = Lerp(0.78f, 0.55f, t), gray = Lerp(43.0f, 87.0f, t);

            if (rim == 0)
            {
                if (corner)
                {
                    float share = corner == 1 ? 0.35f : corner == 2 ? 0.75f : 1.0f;

                    Over(pixel, 133.0f * share, 133.0f * share, 133.0f * share, 0.57f * share);
                }
                else
                    Over(pixel, 28.0f, 30.0f, 30.0f, 0.14f);
            }
            else if (rim == 1)
            {
                float share = corner == 2 ? 0.6f : 1.0f;

                Over(pixel, gray * share, gray * share, gray * share, dark * share);
            }
            else if (focus)
                Over(pixel, RGB(255, 255, 255), 1.0f);
            else if (rim == 2)
                Over(pixel, 238.0f, 238.0f, 238.0f, 0.93f);
            else
                Over(pixel, 177.0f, 177.0f, 177.0f, 0.68f);
            if (separator && x >= separator && x < separator + one && rim > 1)
                Over(pixel, 0.0f, 0.0f, 0.0f, 0.58f);
            Write(x, y, pixel);
        }
    }
}

static COLORREF
Mix(COLORREF a, COLORREF b, float t)
{
    return RGB((BYTE)Lerp(GetRValue(a), GetRValue(b), t), (BYTE)Lerp(GetGValue(a), GetGValue(b), t),
               (BYTE)Lerp(GetBValue(a), GetBValue(b), t));
}

static COLORREF
Ramp(const COLORREF *colors, UINT count, float position)
{
    int index = (int)floorf(position);

    if (index < 0)
        return colors[0];
    if (index >= (int)count - 1)
        return colors[count - 1];
    return Mix(colors[index], colors[index + 1], position - index);
}

/* Distance to the arrow of the Back button: a shaft and a round-ended chevron, zero inside */
static float
ArrowGap(float x, float y)
{
    float ay = fabsf(y);
    float over = max(0.0f, max(-4.18f - x, x - 6.93f)), rise = max(0.0f, ay - 1.54f);
    float along = max(0.0f, min(4.64f, ((x + 4.79f) * 0.95f + ay) / 1.9025f));
    float hx = x + 4.79f - 0.95f * along, hy = ay - along;

    return min(sqrtf(over * over + rise * rise), max(0.0f, sqrtf(hx * hx + hy * hy) - 1.85f));
}

void
CabinetAeroSurface::Disc(float cx, float cy, BOOL enabled, BOOL left, int light)
{
    /* Face colours by height, from 11 pixels above the centre to it, and from it to 11 pixels below */
    static const COLORREF Upper[] =
    {
        RGB(0xCC, 0xD6, 0xEA), RGB(0xBE, 0xC8, 0xE4), RGB(0xA2, 0xAF, 0xD8), RGB(0x84, 0x98, 0xCD), RGB(0x69, 0x85, 0xC3),
        RGB(0x5A, 0x7E, 0xBE), RGB(0x4D, 0x77, 0xBB), RGB(0x42, 0x70, 0xB7), RGB(0x39, 0x6C, 0xB5), RGB(0x34, 0x69, 0xB3),
        RGB(0x30, 0x64, 0xAE), RGB(0x2E, 0x61, 0xAB)
    };
    static const COLORREF Lower[] =
    {
        RGB(0x00, 0x1A, 0x5A), RGB(0x00, 0x24, 0x66), RGB(0x00, 0x35, 0x78), RGB(0x00, 0x4C, 0x9A), RGB(0x00, 0x60, 0xB4),
        RGB(0x00, 0x78, 0xCE), RGB(0x07, 0x92, 0xE7), RGB(0x1C, 0xA6, 0xEF), RGB(0x2E, 0xB9, 0xF7), RGB(0x55, 0xDC, 0xFF),
        RGB(0x89, 0xFF, 0xFF), RGB(0x89, 0xFF, 0xFF)
    };
    static const float Face[] = { 0.84f, 0.82f, 0.77f, 0.67f, 0.59f, 0.54f, 0.50f, 0.47f, 0.45f, 0.40f, 0.35f, 0.304f };
    float unit = 96.0f / m_Dpi;

    for (int y = 0; y < m_Height; y++)
    {
        for (int x = 0; x < m_Width; x++)
        {
            float bx = (m_Origin.x + x) * unit - cx, by = (m_Origin.y + y) * unit - cy;
            PIXEL back = Read(x, y), sum = { 0.0f, 0.0f, 0.0f, 0.0f };

            if (bx < -15.0f || bx > 15.0f || by < -15.0f || by > 15.0f)
                continue;
            for (int i = 0; i < 16; i++)
            {
                float dx = bx + ((i & 3) + 0.5f) * unit / 4.0f, dy = by + ((i >> 2) + 0.5f) * unit / 4.0f;
                float r = sqrtf(dx * dx + dy * dy);
                PIXEL pixel = back;

                if (r >= 12.4f)
                {
                    if (r < (!left && dx > 0.0f && fabsf(dy) < 6.0f ? 14.7f : 13.9f))
                    {
                        float shade = 1.0f - Smooth(-11.0f, -6.0f, dy);

                        if (left && dx < 0.0f)
                            shade = max(shade, 1.0f - Smooth(2.0f, 9.5f, dy));
                        Over(pixel, RGB(0, 0, 0), 0.20f * shade);
                        if (!left && dx > 0.0f)
                            Over(pixel, RGB(255, 255, 255), 0.15f * (1.0f - Smooth(3.0f, 6.0f, fabsf(dy))));
                        Over(pixel, RGB(255, 255, 255), 0.30f * Smooth(9.0f, 12.5f, dy));
                    }
                }
                else if (enabled)
                {
                    COLORREF face = dy < 0.0f ? Ramp(Upper, _countof(Upper), dy + 10.2f) :
                                                Ramp(Lower, _countof(Lower), dy - 0.8f + (dx * dx) * 0.012f);

                    if (r >= 11.5f)
                        face = dy < 0.0f ? Mix(RGB(0x46, 0x64, 0x96), RGB(0x29, 0x55, 0xB0), (dy + 12.0f) / 12.0f) :
                                           Mix(RGB(0x00, 0x20, 0x91), RGB(0x1C, 0x3C, 0x78), dy / 12.0f);
                    else if (r >= 10.2f && dy < 0.0f)
                        face = Mix(face, RGB(0xBD, 0xD4, 0xEC), 0.75f);
                    if (r < 11.5f && ArrowGap(left ? dx + 0.12f : -dx, dy - 0.78f) <= 0.0f)
                        face = dy < 2.0f ? RGB(255, 255, 255) : Mix(RGB(255, 255, 255), RGB(0xB4, 0xBC, 0xC4), (dy - 2.0f) / 3.5f);
                    if (light)
                        face = Mix(face, light > 0 ? RGB(255, 255, 255) : RGB(0, 0, 0), 0.18f);
                    Over(pixel, face, 1.0f);
                }
                else if (r >= 11.5f)
                    Over(pixel, RGB(20, 28, 40), Lerp(0.26f, 0.78f, (dy + 6.0f) / 18.0f));
                else
                {
                    if (dy < 0.0f)
                    {
                        float at = max(0.0f, dy + 10.2f);
                        int index = min((int)at, (int)_countof(Face) - 2);

                        Over(pixel, RGB(255, 255, 255), Lerp(Face[index], Face[index + 1], at - index));
                    }
                    else
                    {
                        Over(pixel, RGB(255, 255, 225), 0.01f + 0.053f * Smooth(1.0f, 4.0f, dy));
                        Over(pixel, RGB(255, 255, 255), 0.30f * Smooth(8.1f, 11.0f, dy));
                    }
                    float gap = ArrowGap(-dx + 0.41f, dy - 0.31f);

                    if (gap <= 0.0f)
                        Over(pixel, RGB(255, 255, 255), dy < 0.0f ? 0.31f : 0.43f - 0.042f * dy);
                    else
                        Over(pixel, dx > 5.0f && dy < -1.2f ? RGB(75, 120, 140) : RGB(115, 115, 102), max(0.0f, 1.0f - gap / 3.73f) * (dy > -1.2f ? 0.19f : dx > 5.0f ? 0.13f : 0.085f));
                }
                sum.R += pixel.R / 16.0f;
                sum.G += pixel.G / 16.0f;
                sum.B += pixel.B / 16.0f;
                sum.A += pixel.A / 16.0f;
            }
            Write(x, y, sum);
        }
    }
}

void
CabinetAeroSurface::Travel(BOOL back, BOOL forward, BOOL recent, UINT hot, UINT pressed)
{
    static const COLORREF Rows[] =
    {
        RGB(0x04, 0x28, 0x58), RGB(0x32, 0xB5, 0xDA), RGB(0x38, 0x8C, 0xC9), RGB(0x38, 0x74, 0xBB), RGB(0x04, 0x28, 0x58),
        RGB(0x04, 0x28, 0x58)
    };
    float unit = 96.0f / m_Dpi, top = (float)(LONG_PTR)GetPropW(m_Root, CABINET_AERO_HEAD_PROP) * unit - CABINET_AERO_HEAD;

    for (int y = 0; y < m_Height; y++)
    {
        for (int x = 0; x < m_Width; x++)
        {
            float px = (m_Origin.x + x) * unit, py = (m_Origin.y + y) * unit - top;
            float bend = 9.9f + 2.4f * powf(fabsf(px - 37.0f) / 14.0f, 2.0f), away = fabsf(py - 46.2f) - bend;
            float fade = 1.0f - Smooth(44.5f, 62.0f, px);
            PIXEL pixel = Read(x, y);

            if (px < 23.0f || px > 62.0f || away > 1.35f)
                continue;
            if (away > 0.0f && px > 53.0f)
                continue;
            if (away > 0.0f)
                Over(pixel, py < 46.0f ? RGB(0, 0, 0) : RGB(255, 255, 255), (py < 46.0f ? 0.19f : 0.24f) * fade);
            else
            {
                Over(pixel, RGB(0, 0, 0), 0.083f * (1.0f - Smooth(45.0f, 54.0f, py)) * fade);
                Over(pixel, RGB(255, 255, 255), 0.17f * Smooth(51.0f, 58.0f, py) * fade);
            }
            Write(x, y, pixel);
        }
    }
    Disc(23.5f, 45.7f + top, back, TRUE, pressed == 1 ? -1 : hot == 1);
    Disc(51.44f, 46.05f + top, forward, FALSE, pressed == 2 ? -1 : hot == 2);
    for (int y = 0; y < m_Height; y++)
    {
        for (int x = 0; x < m_Width; x++)
        {
            int px = (int)((m_Origin.x + x) * unit), py = (int)((m_Origin.y + y) * unit - top) - 44;
            int reach = 5 - max(1, py) + (py < 0 ? -9 : 0), away = abs(px - 71);
            PIXEL pixel = Read(x, y);

            if (py < 0 || py >= (int)_countof(Rows) || away > (py ? reach : 3))
                continue;
            Over(pixel, away == reach ? Rows[0] : Rows[py], recent ? 1.0f : 0.35f);
            Write(x, y, pixel);
        }
    }
}

void
CabinetAeroSurface::Triangle(int x, int y, int size, BOOL down, COLORREF color)
{
    for (int i = 0; i < size; i++)
    {
        for (int j = -i; j <= i; j++)
        {
            int px = x + (down ? j : size - 1 - i), py = y + (down ? size - 1 - i : j);

            if (px < 0 || py < 0 || px >= m_Width || py >= m_Height)
                continue;
            m_Bits[(SIZE_T)py * m_Width + px] = 0xFF000000 | (DWORD)GetRValue(color) << 16 | (DWORD)GetGValue(color) << 8 |
                                                GetBValue(color);
        }
    }
}

void
CabinetAeroSurface::Drop(int x, int y)
{
    int half = MulDiv(4, m_Dpi, 96), scale = max(1, MulDiv(1, m_Dpi, 96));

    for (int row = -scale; row <= half + scale; row++)
    {
        for (int column = -half - scale; column <= half + scale; column++)
        {
            int px = x + column, py = y + row;
            PIXEL pixel;

            if (px < 0 || py < 0 || px >= m_Width || py >= m_Height || abs(column) > half + scale - max(0, row))
                continue;
            pixel = Read(px, py);
            Over(pixel, RGB(255, 255, 255), row < 0 ? 0.55f : 0.8f);
            Write(px, py, pixel);
        }
    }
    Triangle(x, y, half, TRUE, RGB(0x00, 0x01, 0x5B));
}

void
CabinetAeroSurface::Refresh(int x, int y)
{
    static const struct { float X, Y; } Down[] =
    {
        { 5.2f, 0.0f }, { 3.4f, 1.4f }, { 2.7f, 3.4f }, { 2.7f, 5.0f }, { 0.4f, 5.0f }, { 4.0f, 9.0f }, { 7.4f, 5.0f },
        { 5.0f, 5.0f }, { 4.9f, 3.2f }, { 5.6f, 1.4f }, { 6.8f, 0.4f }
    }, Up[] =
    {
        { 8.0f, 13.0f }, { 10.0f, 11.6f }, { 10.6f, 9.8f }, { 10.6f, 8.2f }, { 8.2f, 8.2f }, { 11.4f, 4.2f }, { 15.0f, 8.2f },
        { 12.8f, 8.2f }, { 12.8f, 10.0f }, { 12.0f, 12.0f }, { 10.4f, 13.2f }
    };
    static const COLORREF Rows[] =
    {
        RGB(0x32, 0xB5, 0xDA), RGB(0x36, 0xA0, 0xD2), RGB(0x38, 0x8E, 0xCA), RGB(0x38, 0x83, 0xC4), RGB(0x38, 0x7A, 0xBF),
        RGB(0x38, 0x70, 0xB8), RGB(0x38, 0x6A, 0xB2), RGB(0x36, 0x60, 0xA6), RGB(0x30, 0x53, 0x94), RGB(0x29, 0x46, 0x7D),
        RGB(0x1F, 0x36, 0x61), RGB(0x1F, 0x36, 0x61)
    };
    float unit = 96.0f / m_Dpi;
    int size = MulDiv(17, m_Dpi, 96);

    for (int row = 0; row < size; row++)
    {
        for (int column = 0; column < size; column++)
        {
            int hits = 0, near_ = 0, px = x + column, py = y + row;
            PIXEL pixel;

            if (px < 0 || py < 0 || px >= m_Width || py >= m_Height)
                continue;
            for (int i = 0; i < 25; i++)
            {
                float fx = (column + (i % 5) * 0.7f - 0.9f) * unit, fy = (row + (i / 5) * 0.7f - 0.9f) * unit;
                BOOL in = FALSE;

                for (int shape = 0; shape < 2; shape++)
                {
                    const auto *points = shape ? Up : Down;

                    for (UINT a = 0, b = _countof(Down) - 1; a < _countof(Down); b = a++)
                    {
                        if ((points[a].Y > fy) != (points[b].Y > fy) &&
                            fx < (points[b].X - points[a].X) * (fy - points[a].Y) / (points[b].Y - points[a].Y) + points[a].X)
                            in = !in;
                    }
                }
                near_ += in;
                hits += in && i % 5 >= 1 && i % 5 <= 3 && i / 5 >= 1 && i / 5 <= 3;
            }
            if (!near_)
                continue;
            pixel = Read(px, py);
            Over(pixel, RGB(255, 255, 255), min(0.7f, near_ / 12.0f));
            Over(pixel, Ramp(Rows, _countof(Rows), row * unit * 0.85f), hits / 9.0f);
            Write(px, py, pixel);
        }
    }
}

void
CabinetAeroSurface::Magnifier(int x, int y)
{
    static const COLORREF Rows[] =
    {
        RGB(0x32, 0xAE, 0xD8), RGB(0x35, 0xA2, 0xD3), RGB(0x38, 0x95, 0xCC), RGB(0x3A, 0x88, 0xC5), RGB(0x3C, 0x7C, 0xBE),
        RGB(0x3F, 0x72, 0xB7), RGB(0x3F, 0x69, 0xAD), RGB(0x39, 0x5E, 0x9F), RGB(0x32, 0x51, 0x8C), RGB(0x2A, 0x45, 0x79),
        RGB(0x24, 0x3C, 0x6B), RGB(0x24, 0x3C, 0x6B)
    };
    float unit = 96.0f / m_Dpi;
    int size = MulDiv(14, m_Dpi, 96);

    for (int row = 0; row < size; row++)
    {
        for (int column = 0; column < size; column++)
        {
            int hits = 0, px = x + column, py = y + row;
            PIXEL pixel;

            if (px < 0 || py < 0 || px >= m_Width || py >= m_Height)
                continue;
            for (int i = 0; i < 16; i++)
            {
                float fx = (column + ((i & 3) + 0.5f) / 4.0f) * unit, fy = (row + ((i >> 2) + 0.5f) / 4.0f) * unit;
                float r = sqrtf((fx - 8.0f) * (fx - 8.0f) + (fy - 5.0f) * (fy - 5.0f)), along = fy - fx;

                hits += (r <= 4.9f && r >= 3.1f) ||
                        (r > 4.4f && fabsf(fx + fy - 13.0f) < 1.5f && along > 0.0f && fy < 12.6f);
            }
            if (!hits)
                continue;
            pixel = Read(px, py);
            Over(pixel, Ramp(Rows, _countof(Rows), row * unit), hits / 16.0f);
            Write(px, py, pixel);
        }
    }
}

void
CabinetAeroSurface::Night(const RECT &rc, BOOL details)
{
    int height = rc.bottom - rc.top, one = max(1, MulDiv(1, m_Dpi, 96));

    for (int y = max(0L, rc.top); y < min((LONG)m_Height, rc.bottom); y++)
    {
        int row = y - rc.top;
        COLORREF color = Mix(RGB(0x14, 0x21, 0x3A), RGB(0x0E, 0x18, 0x29), (row + 0.5f) / height);
        float share = details ? 0.78f : 0.72f;

        if (row < one)
        {
            color = details ? RGB(0x3D, 0x54, 0x79) : RGB(0x5B, 0x70, 0x96);
            share = 1.0f;
        }
        else if (!details && row >= height - one)
        {
            color = RGB(0x0A, 0x11, 0x20);
            share = 1.0f;
        }
        for (int x = max(0L, rc.left); x < min((LONG)m_Width, rc.right); x++)
        {
            PIXEL pixel = Read(x, y);

            Over(pixel, color, share);
            Write(x, y, pixel);
        }
    }
}

void
CabinetAeroSurface::Button(const RECT &rc, BOOL pressed)
{
    for (int y = max(0L, rc.top); y < min((LONG)m_Height, rc.bottom); y++)
    {
        for (int x = max(0L, rc.left); x < min((LONG)m_Width, rc.right); x++)
        {
            int side = min(x - rc.left, rc.right - 1 - x), edge = min(y - rc.top, rc.bottom - 1 - y);
            PIXEL pixel = Read(x, y);

            if (side + edge < 2)
                continue;
            if (!side || !edge || side + edge == 2)
                Over(pixel, RGB(0xA8, 0xE6, 0xFF), pressed ? 0.30f : 0.45f);
            else if (pressed)
                Over(pixel, RGB(0, 0, 0), 0.28f);
            else
                Over(pixel, RGB(0xA8, 0xE6, 0xFF), 0.16f);
            Write(x, y, pixel);
        }
    }
}

void
CabinetAeroSurface::Arrow(int x, int y, COLORREF color)
{
    for (int row = 0; row < 4; row++)
    {
        for (int column = row; column < 7 - row; column++)
        {
            if (x + column < 0 || y + row < 0 || x + column >= m_Width || y + row >= m_Height)
                continue;
            PIXEL pixel = Read(x + column, y + row);

            Over(pixel, color, 1.0f);
            Write(x + column, y + row, pixel);
        }
    }
}

void
CabinetAeroSurface::Text(HFONT font, const RECT &rc, UINT format, PCWSTR text, COLORREF color)
{
    RECT box, bounds = { 0, 0, m_Width, m_Height };

    if (!IntersectRect(&box, &rc, &bounds))
        return;
    CabinetAeroSurface ink(m_hwnd, box);
    RECT line = { rc.left - box.left, rc.top - box.top, rc.right - box.left, rc.bottom - box.top };
    HGDIOBJ old;

    if (!ink.Valid())
        return;
    old = SelectObject(ink.m_Dc, font);
    SetBkMode(ink.m_Dc, TRANSPARENT);
    SetTextColor(ink.m_Dc, RGB(255, 255, 255));
    DrawTextW(ink.m_Dc, text, -1, &line, format | DT_NOPREFIX | DT_SINGLELINE);
    SelectObject(ink.m_Dc, old);
    GdiFlush();
    for (int y = 0; y < ink.m_Height; y++)
    {
        for (int x = 0; x < ink.m_Width; x++)
        {
            PIXEL mask = ink.Read(x, y), pixel;
            float share = (mask.R + mask.G + mask.B) / 765.0f;

            if (share <= 0.0f)
                continue;
            pixel = Read(box.left + x, box.top + y);
            Over(pixel, color, share);
            Write(box.left + x, box.top + y, pixel);
        }
    }
}

void
CabinetAeroSurface::Icon(HICON icon, int x, int y, int size)
{
    RECT box = { 0, 0, size, size };
    CabinetAeroSurface dark(m_hwnd, box), light(m_hwnd, box);

    if (!dark.Valid() || !light.Valid())
        return;
    light.White();
    DrawIconEx(dark.m_Dc, 0, 0, icon, size, size, 0, NULL, DI_NORMAL);
    DrawIconEx(light.m_Dc, 0, 0, icon, size, size, 0, NULL, DI_NORMAL);
    GdiFlush();
    for (int row = 0; row < size; row++)
    {
        for (int column = 0; column < size; column++)
        {
            PIXEL on = dark.Read(column, row), off = light.Read(column, row), pixel;
            float share = 1.0f - (off.R + off.G + off.B - on.R - on.G - on.B) / 765.0f;

            if (share <= 0.0f || x + column < 0 || y + row < 0 || x + column >= m_Width || y + row >= m_Height)
                continue;
            pixel = Read(x + column, y + row);
            Over(pixel, on.R, on.G, on.B, min(1.0f, share));
            Write(x + column, y + row, pixel);
        }
    }
}

void
CabinetAeroSurface::KeyInto(CabinetAeroSurface &target)
{
    int dx = m_Rect.left - target.m_Rect.left, dy = m_Rect.top - target.m_Rect.top;

    GdiFlush();
    for (int y = 0; y < m_Height; y++)
    {
        for (int x = 0; x < m_Width; x++)
        {
            DWORD value = m_Bits[(SIZE_T)y * m_Width + x] & 0xFFFFFF;
            int tx = x + dx, ty = y + dy, r = (value >> 16) & 0xFF, g = (value >> 8) & 0xFF, b = value & 0xFF;
            int least = min(r, min(g, b));
            PIXEL pixel;

            if (least == 255 || tx < 0 || ty < 0 || tx >= target.m_Width || ty >= target.m_Height)
                continue;
            pixel = target.Read(tx, ty);
            Over(pixel, (float)(r - least), (float)(g - least), (float)(b - least), (255 - least) / 255.0f);
            target.Write(tx, ty, pixel);
        }
    }
}

void
CabinetAeroSurface::Present(HWND target)
{
    POINT origin = { m_Rect.left, m_Rect.top };
    HDC dc = GetDC(target);

    MapWindowPoints(m_hwnd, target, &origin, 1);
    GdiFlush();
    BitBlt(dc, origin.x, origin.y, m_Width, m_Height, m_Dc, 0, 0, SRCCOPY);
    ReleaseDC(target, dc);
}

void
CabinetAeroSurface::Present(HDC dc)
{
    GdiFlush();
    BitBlt(dc, m_Rect.left, m_Rect.top, m_Width, m_Height, m_Dc, 0, 0, SRCCOPY);
}

static void
FillRow(HDC dc, int left, int top, int right, int bottom, COLORREF color)
{
    RECT rc = { left, top, right, bottom };
    COLORREF old = SetBkColor(dc, color);

    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rc, NULL, 0, NULL);
    SetBkColor(dc, old);
}

static void
RoundFrame(HDC dc, const RECT &rc, COLORREF border, COLORREF corner)
{
    int right = rc.right - 1, bottom = rc.bottom - 1;
    const POINT Corners[] = { { rc.left, rc.top }, { right, rc.top }, { rc.left, bottom }, { right, bottom } };

    FillRow(dc, rc.left + 2, rc.top, right - 1, rc.top + 1, border);
    FillRow(dc, rc.left + 2, bottom, right - 1, rc.bottom, border);
    FillRow(dc, rc.left, rc.top + 2, rc.left + 1, bottom - 1, border);
    FillRow(dc, right, rc.top + 2, rc.right, bottom - 1, border);
    for (UINT i = 0; i < _countof(Corners); i++)
    {
        int x = Corners[i].x, y = Corners[i].y, dx = i & 1 ? -1 : 1, dy = i & 2 ? -1 : 1;

        SetPixelV(dc, x + dx, y + dy, Mix(border, corner, 0.25f));
        SetPixelV(dc, x + dx, y, Mix(border, corner, 0.65f));
        SetPixelV(dc, x, y + dy, Mix(border, corner, 0.65f));
    }
}

void
CabinetAeroSelection(HDC dc, const RECT &rc, BOOL hot, COLORREF back)
{
    int top = rc.top + 1, height = max(1L, rc.bottom - rc.top - 2);
    COLORREF from = hot ? RGB(0xFA, 0xFB, 0xFD) : RGB(0xFA, 0xFA, 0xFB), to = hot ? RGB(0xEB, 0xF3, 0xFD) : RGB(0xE5, 0xE5, 0xE5);

    for (int i = 0; i < height; i++)
        FillRow(dc, rc.left + 1, top + i, rc.right - 1, top + i + 1, Mix(from, to, (float)i / height));
    RoundFrame(dc, rc, hot ? RGB(0xB8, 0xD6, 0xFB) : RGB(0xD9, 0xD9, 0xD9), back);
}
