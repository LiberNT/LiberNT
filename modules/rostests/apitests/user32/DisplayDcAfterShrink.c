/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a display DC made before the desktop got smaller draws nothing past its new end
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define BLOCK 32

static BOOL
FindSmallerMode(PCWSTR Device, const DEVMODEW *Current, DEVMODEW *Smaller)
{
    DWORD Index;

    for (Index = 0;; Index++)
    {
        ZeroMemory(Smaller, sizeof(*Smaller));
        Smaller->dmSize = sizeof(*Smaller);
        if (!EnumDisplaySettingsW(Device, Index, Smaller))
            return FALSE;
        if (Smaller->dmPelsWidth + 4 * BLOCK <= Current->dmPelsWidth && Smaller->dmPelsHeight + 4 * BLOCK <= Current->dmPelsHeight &&
            Smaller->dmBitsPerPel == Current->dmBitsPerPel)
        {
            Smaller->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
            return TRUE;
        }
    }
}

static VOID
DrawBlock(HDC Display, HDC Memory, INT x, INT y, PCSTR What)
{
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };

    ok(GdiAlphaBlend(Display, x, y, BLOCK, BLOCK, Memory, 0, 0, BLOCK, BLOCK, Blend), "%s: AlphaBlend failed, error %lu\n",
       What, GetLastError());
    ok(BitBlt(Display, x, y, BLOCK, BLOCK, Memory, 0, 0, SRCCOPY), "%s: BitBlt failed, error %lu\n", What, GetLastError());
    ok(PatBlt(Display, x, y, BLOCK, BLOCK, BLACKNESS), "%s: PatBlt failed, error %lu\n", What, GetLastError());
    GdiFlush();
}

static BOOL
FindSecondDisplay(DISPLAY_DEVICEW *Device)
{
    DWORD Index;

    for (Index = 0;; Index++)
    {
        ZeroMemory(Device, sizeof(*Device));
        Device->cb = sizeof(*Device);
        if (!EnumDisplayDevicesW(NULL, Index, Device, 0))
            return FALSE;
        if ((Device->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !(Device->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            return TRUE;
    }
}

static VOID
TestShrink(PCWSTR Device, DEVMODEW *Larger, DEVMODEW *Smaller)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), BLOCK, -BLOCK, 1, 32, BI_RGB } };
    HDC Created, Screen, Memory;
    HBITMAP Bitmap, Old;
    PDWORD Bits;
    INT x, y, Index;
    LONG Result;

    Result = ChangeDisplaySettingsExW(Device, Larger, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%lux%lu returned %ld\n", Larger->dmPelsWidth, Larger->dmPelsHeight, Result);
    Created = CreateDCW(L"DISPLAY", NULL, NULL, NULL);
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Created != NULL && Screen != NULL && Memory != NULL && Bitmap != NULL, "out of GDI objects\n");
    Old = SelectObject(Memory, Bitmap);
    for (Index = 0; Index < BLOCK * BLOCK; Index++)
        Bits[Index] = 0x80400000;

    x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) - BLOCK;
    y = (Device ? Larger->dmPosition.y : 0) + (LONG)Larger->dmPelsHeight - BLOCK;
    DrawBlock(Created, Memory, x, y, "created DC, before");
    DrawBlock(Screen, Memory, x, y, "screen DC, before");
    ok(GetPixel(Created, x, y) != CLR_INVALID, "created DC: no pixel at %d,%d of the larger desktop\n", x, y);

    Result = ChangeDisplaySettingsExW(Device, Smaller, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%lux%lu returned %ld\n", Smaller->dmPelsWidth, Smaller->dmPelsHeight, Result);
    ok(x >= GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN), "the desktop did not get smaller\n");
    DrawBlock(Created, Memory, x, y, "created DC, after");
    DrawBlock(Screen, Memory, x, y, "screen DC, after");
    ok(GetPixel(Created, x, y) == CLR_INVALID, "created DC: pixel %#lx past the end of the desktop\n", GetPixel(Created, x, y));
    ok(GetPixel(Screen, x, y) == CLR_INVALID, "screen DC: pixel %#lx past the end of the desktop\n", GetPixel(Screen, x, y));
    DrawBlock(Created, Memory, 0, 0, "created DC, inside");
    ok(GetPixel(Created, 0, 0) != CLR_INVALID, "created DC: no pixel inside the desktop\n");

    Result = ChangeDisplaySettingsExW(Device, Larger, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%lux%lu returned %ld\n", Larger->dmPelsWidth, Larger->dmPelsHeight, Result);
    DrawBlock(Created, Memory, x, y, "created DC, larger again");
    ok(GetPixel(Created, x, y) != CLR_INVALID, "created DC: no pixel after the desktop grew back\n");

    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    DeleteDC(Created);
}

static BOOL
FindModeOfHeight(PCWSTR Device, DWORD Width, DWORD MinHeight, DWORD MaxHeight, LONG Left, DEVMODEW *Mode)
{
    DWORD Index;

    for (Index = 0;; Index++)
    {
        ZeroMemory(Mode, sizeof(*Mode));
        Mode->dmSize = sizeof(*Mode);
        if (!EnumDisplaySettingsW(Device, Index, Mode))
            return FALSE;
        if (Mode->dmPelsWidth == Width && Mode->dmPelsHeight >= MinHeight && Mode->dmPelsHeight <= MaxHeight && Mode->dmBitsPerPel == 32)
        {
            Mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_POSITION;
            Mode->dmPosition.x = Left;
            Mode->dmPosition.y = 0;
            return TRUE;
        }
    }
}

/* The main display is the taller one, so the desktop keeps its size while the second display grows */
static VOID
TestGrowInsideDesktop(PCWSTR Device, const DEVMODEW *Main)
{
    DEVMODEW Taller, Lower;
    INT Width, Height;
    LONG Result;
    HDC Created;

    if (!FindModeOfHeight(Device, Main->dmPelsWidth, 600, Main->dmPelsHeight, Main->dmPelsWidth, &Taller) ||
        (!FindModeOfHeight(Device, Main->dmPelsWidth, Taller.dmPelsHeight + BLOCK, Main->dmPelsHeight, Main->dmPelsWidth, &Lower) &&
         !FindModeOfHeight(Device, Main->dmPelsWidth, 400, Taller.dmPelsHeight - BLOCK, Main->dmPelsWidth, &Lower)))
    {
        skip("%ls has no two heights for one width\n", Device);
        return;
    }
    if (Lower.dmPelsHeight > Taller.dmPelsHeight)
    {
        DEVMODEW Swap = Lower;

        Lower = Taller;
        Taller = Swap;
    }

    Result = ChangeDisplaySettingsExW(Device, &Lower, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%lux%lu returned %ld\n", Lower.dmPelsWidth, Lower.dmPelsHeight, Result);
    Width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    Height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    Created = CreateDCW(Device, NULL, NULL, NULL);
    ok(Created != NULL, "no DC for %ls, error %lu\n", Device, GetLastError());
    ok(GetPixel(Created, BLOCK, Lower.dmPelsHeight - 1) != CLR_INVALID, "no pixel in the last row of %lu\n", Lower.dmPelsHeight);
    ok(GetPixel(Created, BLOCK, Taller.dmPelsHeight - 1) == CLR_INVALID, "a pixel in row %lu of %lu\n", Taller.dmPelsHeight - 1, Lower.dmPelsHeight);

    Result = ChangeDisplaySettingsExW(Device, &Taller, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%lux%lu returned %ld\n", Taller.dmPelsWidth, Taller.dmPelsHeight, Result);
    ok(GetSystemMetrics(SM_CXVIRTUALSCREEN) == Width && GetSystemMetrics(SM_CYVIRTUALSCREEN) == Height,
       "the desktop went from %dx%d to %dx%d\n", Width, Height, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    ok(GetPixel(Created, BLOCK, Taller.dmPelsHeight - 1) != CLR_INVALID, "no pixel in the last row of %lu after the display grew\n", Taller.dmPelsHeight);
    DeleteDC(Created);
}

START_TEST(DisplayDcAfterShrink)
{
    DISPLAY_DEVICEW Second;
    DEVMODEW Current, Smaller, Before, Main;
    LONG Result;

    ZeroMemory(&Current, sizeof(Current));
    Current.dmSize = sizeof(Current);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current), "no current mode\n");
    Current.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    if (FindSecondDisplay(&Second))
    {
        LONG Right = (LONG)Current.dmPelsWidth;

        Main = Current;
        /* The second display sits right of the main one, so its mode alone decides where the desktop ends */
        ZeroMemory(&Current, sizeof(Current));
        Current.dmSize = sizeof(Current);
        ok(EnumDisplaySettingsW(Second.DeviceName, ENUM_CURRENT_SETTINGS, &Current), "%ls has no current mode\n", Second.DeviceName);
        Current.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_POSITION;
        Before = Current;
        Current.dmPosition.x = Right;
        Current.dmPosition.y = 0;
        if (!FindSmallerMode(Second.DeviceName, &Current, &Smaller))
        {
            skip("%ls has no smaller mode\n", Second.DeviceName);
            return;
        }
        Smaller.dmFields |= DM_POSITION;
        Smaller.dmPosition = Current.dmPosition;
        TestShrink(Second.DeviceName, &Current, &Smaller);
        TestGrowInsideDesktop(Second.DeviceName, &Main);
        Result = ChangeDisplaySettingsExW(Second.DeviceName, &Before, NULL, 0, NULL);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "putting %ls back returned %ld\n", Second.DeviceName, Result);
    }
    else if (FindSmallerMode(NULL, &Current, &Smaller))
    {
        TestShrink(NULL, &Current, &Smaller);
    }
    else
    {
        skip("no smaller mode\n");
    }
    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "going back returned %ld\n", Result);
}
