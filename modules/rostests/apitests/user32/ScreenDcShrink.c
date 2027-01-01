/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a screen DC held across a mode change covers the new screen and nothing else
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define ICON_SIZE 32

static
BOOL
FindSmallerMode(
    _In_ const DEVMODEW *Current,
    _Out_ DEVMODEW *Smaller)
{
    DEVMODEW Mode = { 0 };
    DWORD i;

    Mode.dmSize = sizeof(Mode);
    for (i = 0; EnumDisplaySettingsW(NULL, i, &Mode); i++)
    {
        if (Mode.dmBitsPerPel == Current->dmBitsPerPel && Mode.dmPelsWidth <= Current->dmPelsWidth &&
            Mode.dmPelsHeight + 2 * ICON_SIZE <= Current->dmPelsHeight && Mode.dmPelsHeight >= 480)
        {
            *Smaller = Mode;
            return TRUE;
        }
    }
    return FALSE;
}

static
VOID
CheckHeldDc(
    _In_ PCSTR Tag,
    _In_ HDC Dc,
    _In_ HDC Source,
    _In_ LONG OldHeight)
{
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    LONG Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    RECT Clip = { 0 };

    BitBlt(Dc, 0, 0, 1, 1, Dc, 0, 0, SRCCOPY);
    GetClipBox(Dc, &Clip);
    ok(Clip.right <= Width && Clip.bottom <= Height, "%s: the clip box ends at %ld,%ld on a screen of %ldx%ld\n",
       Tag, Clip.right, Clip.bottom, Width, Height);
    ok(!RectVisible(Dc, &(RECT){ 0, Height, ICON_SIZE, OldHeight }), "%s: the rows below the screen are visible\n", Tag);
    if (Clip.right > Width || Clip.bottom > Height)
        return;
    GdiAlphaBlend(Dc, 0, OldHeight - ICON_SIZE, ICON_SIZE, ICON_SIZE, Source, 0, 0, ICON_SIZE, ICON_SIZE, Blend);
    ok(GetPixel(Dc, 0, OldHeight - ICON_SIZE) == CLR_INVALID, "%s: a pixel below the screen can be read\n", Tag);
    ok(GetPixel(Dc, 0, Height - 1) != CLR_INVALID, "%s: the last row of the screen cannot be read\n", Tag);
}

static
VOID
CheckGrownDc(
    _In_ PCSTR Tag,
    _In_ HDC Dc,
    _In_ LONG SmallHeight)
{
    LONG Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    RECT Clip = { 0 };

    ok(Height > SmallHeight, "%s: the screen is still %ld high\n", Tag, Height);
    GetClipBox(Dc, &Clip);
    ok(Clip.left <= 0 && Clip.top <= 0 && Clip.right >= Width && Clip.bottom >= Height,
       "%s: the clip box is %ld,%ld-%ld,%ld on a screen of %ldx%ld\n",
       Tag, Clip.left, Clip.top, Clip.right, Clip.bottom, Width, Height);
    ok(RectVisible(Dc, &(RECT){ 0, SmallHeight, ICON_SIZE, Height }), "%s: the new rows are not visible\n", Tag);
}

START_TEST(ScreenDcShrink)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), ICON_SIZE, -ICON_SIZE, 1, 32, BI_RGB } };
    DEVMODEW Current = { 0 }, Smaller;
    HDC Created, Screen, Source;
    HBITMAP Bitmap, Old;
    PVOID Bits;
    LONG Result;

    if (GetSystemMetrics(SM_CMONITORS) > 1)
    {
        skip("The rows below the main display can belong to another one\n");
        return;
    }
    Current.dmSize = sizeof(Current);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Current), "The current mode is unknown\n");
    if (!FindSmallerMode(&Current, &Smaller))
    {
        skip("The display has no smaller mode\n");
        return;
    }
    Created = CreateDCW(L"DISPLAY", NULL, NULL, NULL);
    Screen = GetDC(NULL);
    Source = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    ok(Created != NULL && Screen != NULL && Source != NULL && Bitmap != NULL, "The DCs could not be created\n");
    if (Created && Screen && Source && Bitmap)
    {
        memset(Bits, 0x80, ICON_SIZE * ICON_SIZE * 4);
        Old = SelectObject(Source, Bitmap);
        BitBlt(Created, 0, 0, 1, 1, Created, 0, 0, SRCCOPY);
        BitBlt(Screen, 0, 0, 1, 1, Screen, 0, 0, SRCCOPY);

        Result = ChangeDisplaySettingsW(&Smaller, CDS_FULLSCREEN);
        ok(Result == DISP_CHANGE_SUCCESSFUL, "Changing to %lux%lu returned %ld\n", Smaller.dmPelsWidth, Smaller.dmPelsHeight, Result);
        if (Result == DISP_CHANGE_SUCCESSFUL)
        {
            CheckHeldDc("CreateDC", Created, Source, Current.dmPelsHeight);
            CheckHeldDc("GetDC", Screen, Source, Current.dmPelsHeight);
            Result = ChangeDisplaySettingsW(NULL, 0);
            ok(Result == DISP_CHANGE_SUCCESSFUL, "Restoring the mode returned %ld\n", Result);
            CheckGrownDc("CreateDC", Created, Smaller.dmPelsHeight);
            CheckGrownDc("GetDC", Screen, Smaller.dmPelsHeight);
        }
        SelectObject(Source, Old);
    }
    DeleteObject(Bitmap);
    DeleteDC(Source);
    ReleaseDC(NULL, Screen);
    DeleteDC(Created);
}
