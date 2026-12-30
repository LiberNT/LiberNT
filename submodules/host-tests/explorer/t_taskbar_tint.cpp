/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check taskbar tint clipping when the paint DC has a translated viewport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <hostcheck.h>

unsigned int HostChecks, HostCheckFailures;

using std::max;
using std::min;
using INT = int;
using DWORD = uint32_t;
using VOID = void;
using HBITMAP = void *;
using HGDIOBJ = void *;
struct POINT { int x, y; };
struct RECT { int left, top, right, bottom; };
struct BITMAPINFO
{
    struct { int biSize, biWidth, biHeight, biPlanes, biBitCount, biCompression; } bmiHeader;
};
struct DC { POINT Origin; RECT *Clip; };
using HDC = DC *;
using HRGN = RECT *;
enum { BI_RGB, DIB_RGB_COLORS, RGN_AND, SRCCOPY };
#define ZeroMemory(p, n) memset(p, 0, n)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))

static DC Memory;
static int Writes;
static RECT Region;
static DWORD Pixels[40 * 20];
static HDC CreateCompatibleDC(HDC) { return &Memory; }
static HGDIOBJ SelectObject(HDC, HGDIOBJ) { return NULL; }
static void DeleteObject(HGDIOBJ) {}
static void DeleteDC(HDC) {}
static void GdiFlush() {}
static int SaveDC(HDC) { return 1; }
static void RestoreDC(HDC Dc, int) { Dc->Clip = NULL; }

static HBITMAP CreateDIBSection(HDC, const BITMAPINFO *, int, void **Bits, void *, int)
{
    *Bits = Pixels;
    return Pixels;
}

inline bool LPtoDP(HDC Dc, POINT *Points, int Count)
{
    for (int i = 0; i < Count; ++i)
    {
        Points[i].x += Dc->Origin.x;
        Points[i].y += Dc->Origin.y;
    }
    return true;
}

static HRGN CreateRoundRectRgn(int Left, int Top, int Right, int Bottom, int, int)
{
    Region = {Left, Top, Right, Bottom};
    return &Region;
}

static void ExtSelectClipRgn(HDC Dc, HRGN Clip, int Mode)
{
    HOST_CHECK(Mode == RGN_AND);
    Dc->Clip = Clip;
}

static bool BitBlt(HDC Dst, int X, int Y, int Width, int Height, HDC Src, int SrcX, int SrcY, int)
{
    if (Dst == &Memory)
    {
        HOST_CHECK(Src != &Memory && SrcX == 90 && SrcY == 6);
        ZeroMemory(Pixels, sizeof(Pixels));
        return true;
    }

    ++Writes;
    HOST_CHECK(Src == &Memory && X == 90 && Y == 6);
    HOST_CHECK(Width == 40 && Height == 20 && Pixels[0] == 0x0e0e0e);
    HOST_CHECK(Dst->Clip != NULL);
    if (Dst->Clip)
    {
        int Left = X + Dst->Origin.x;
        int Top = Y + Dst->Origin.y;
        HOST_CHECK(Dst->Clip->left == Left && Dst->Clip->top == Top);
        HOST_CHECK(Dst->Clip->right == Left + Width + 1 && Dst->Clip->bottom == Top + Height + 1);
    }
    return true;
}

#include "taskbar_tint.inc"

int main()
{
    const RECT Well = {90, 6, 130, 26};
    const POINT Origins[] = {{0, 0}, {-90, -6}, {-8, -2}, {-98, -8}};
    for (POINT Origin : Origins)
    {
        DC Dc = {Origin, NULL};
        Writes = 0;
        TintWell(&Dc, &Well, 8, 14);
        HOST_CHECK(Writes == 1);
        HOST_CHECK(Dc.Clip == NULL);
    }
    return HOST_CHECK_DONE();
}
