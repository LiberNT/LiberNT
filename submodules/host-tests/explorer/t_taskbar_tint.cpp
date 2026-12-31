/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check taskbar tint clipping when the paint DC has a translated viewport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "traywndhost.h"
#include "base/shell/explorer/taskswnd.cpp"
#include <hostcheck.h>

static const HDC Display = (HDC)(ULONG_PTR)1;
static const HDC Memory = (HDC)(ULONG_PTR)2;
static POINT Origin;
static RECT Region;
static RECT *Clip;
static int Writes;
static DWORD Pixels[40 * 20];

extern "C"
{
HDC WINAPI CreateCompatibleDC(HDC) { return Memory; }
HGDIOBJ WINAPI SelectObject(HDC, HGDIOBJ) { return NULL; }
BOOL WINAPI DeleteObject(HGDIOBJ) { return TRUE; }
BOOL WINAPI DeleteDC(HDC) { return TRUE; }
BOOL WINAPI GdiFlush() { return TRUE; }
int WINAPI SaveDC(HDC) { return 1; }
BOOL WINAPI RestoreDC(HDC, int) { Clip = NULL; return TRUE; }

HBITMAP WINAPI CreateDIBSection(HDC, const BITMAPINFO *, UINT, void **Bits, HANDLE, DWORD)
{
    *Bits = Pixels;
    return (HBITMAP)Pixels;
}

BOOL WINAPI LPtoDP(HDC Dc, POINT *Points, int Count)
{
    if (Dc != Display)
        return FALSE;
    for (int i = 0; i < Count; ++i)
    {
        Points[i].x += Origin.x;
        Points[i].y += Origin.y;
    }
    return TRUE;
}

HRGN WINAPI CreateRoundRectRgn(int Left, int Top, int Right, int Bottom, int, int)
{
    Region = {Left, Top, Right, Bottom};
    return (HRGN)&Region;
}

int WINAPI ExtSelectClipRgn(HDC Dc, HRGN Rgn, int Mode)
{
    HOST_CHECK(Dc == Display && Mode == RGN_AND);
    Clip = (RECT *)Rgn;
    return SIMPLEREGION;
}

BOOL WINAPI BitBlt(HDC Dst, int X, int Y, int Width, int Height, HDC Src, int SrcX, int SrcY, DWORD)
{
    if (Dst == Memory)
    {
        HOST_CHECK(Src == Display && SrcX == 90 && SrcY == 6);
        ZeroMemory(Pixels, sizeof(Pixels));
        return TRUE;
    }

    ++Writes;
    HOST_CHECK(Dst == Display && Src == Memory && X == 90 && Y == 6);
    HOST_CHECK(Width == 40 && Height == 20 && Pixels[0] == 0x0e0e0e);
    HOST_CHECK(Clip != NULL);
    if (Clip)
    {
        int Left = X + Origin.x;
        int Top = Y + Origin.y;
        HOST_CHECK(Clip->left == Left && Clip->top == Top);
        HOST_CHECK(Clip->right == Left + Width + 1 && Clip->bottom == Top + Height + 1);
    }
    return TRUE;
}
}

int main()
{
    const RECT Well = {90, 6, 130, 26};
    const POINT Origins[] = {{0, 0}, {-90, -6}, {-8, -2}, {-98, -8}};
    for (POINT Offset : Origins)
    {
        Origin = Offset;
        Writes = 0;
        CTaskSwitchWnd::TintWell(Display, &Well, 8, 14);
        HOST_CHECK(Writes == 1);
        HOST_CHECK(Clip == NULL);
    }
    return HOST_CHECK_DONE();
}
