/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the desktop dims a bright wallpaper by its luma when the theme asks for it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>

#include "wallpaper.h"

BOOL
WriteSolidWallpaper(
    _In_ PCWSTR Path,
    _In_ BYTE Level)
{
    BYTE File[54 + 16 * 9 * 3] = { 'B', 'M' };
    BITMAPFILEHEADER *Header = (BITMAPFILEHEADER *)File;
    BITMAPINFOHEADER *Info = (BITMAPINFOHEADER *)(File + sizeof(BITMAPFILEHEADER));
    HANDLE Handle;
    DWORD Written = 0;
    BOOL Ok;

    Header->bfSize = sizeof(File);
    Header->bfOffBits = 54;
    Info->biSize = sizeof(*Info);
    Info->biWidth = 16;
    Info->biHeight = 9;
    Info->biPlanes = 1;
    Info->biBitCount = 24;
    memset(File + 54, Level, 16 * 9 * 3);
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(Handle, File, sizeof(File), &Written, NULL) && Written == sizeof(File);
    CloseHandle(Handle);
    return Ok;
}

static LONG
PaintedLevel(VOID)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 8, -8, 1, 32, BI_RGB } };
    PULONG Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = Dc ? CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0) : NULL;
    HGDIOBJ Old;
    LONG Level = -1;

    if (Bitmap && Bits)
    {
        Old = SelectObject(Dc, Bitmap);
        if (PaintDesktop(Dc))
        {
            GdiFlush();
            Level = (LONG)((Bits[2 * 8 + 2] >> 8) & 0xFF);
        }
        SelectObject(Dc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    return Level;
}

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);

static LONG
ScreenLevel(POINT Point, PFN_DWM_FLUSH pFlush)
{
    HWND Shell = GetShellWindow();
    HDC Dc;
    COLORREF Color;

    if (Shell)
    {
        RedrawWindow(Shell, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_ERASENOW);
        /* DwmFlush leaves out a window whose thread has not finished its paint */
        SendMessageW(Shell, WM_NULL, 0, 0);
    }
    if (pFlush)
        ok(pFlush() == S_OK, "The painted desktop could not be flushed\n");
    Dc = GetDC(NULL);
    Color = GetPixel(Dc, Point.x, Point.y);
    ReleaseDC(NULL, Dc);
    return Color == CLR_INVALID ? -1 : GetGValue(Color);
}

static BOOL
ShowWallpaper(PCWSTR Path)
{
    return SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Path, 0);
}

START_TEST(wallpaper_dim)
{
    static const BYTE Levels[] = { 0x40, 0x99, 0xC0, 0xFF };
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    POINT Probe = { GetSystemMetrics(SM_CXSCREEN) - 40, 40 };
    HWND Desktop = GetDesktopWindow(), Shell = GetShellWindow(), Root = GetAncestor(WindowFromPoint(Probe), GA_ROOT);
    WCHAR Class[64] = L"";
    HANDLE SavedDim = GetPropW(Desktop, DWM_PROP_WALLPAPER_DIM);
    WCHAR Saved[MAX_PATH] = L"", Path[MAX_PATH], SavedStyle[16] = L"", SavedTile[16] = L"";
    DWORD Size;
    HKEY Key;
    UINT i;

    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Saved), Saved, 0);
    ok(RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) ==
           ERROR_SUCCESS, "The desktop settings key could not be opened\n");
    Size = sizeof(SavedStyle);
    RegQueryValueExW(Key, L"WallpaperStyle", NULL, NULL, (PBYTE)SavedStyle, &Size);
    Size = sizeof(SavedTile);
    RegQueryValueExW(Key, L"TileWallpaper", NULL, NULL, (PBYTE)SavedTile, &Size);
    RegSetValueExW(Key, L"WallpaperStyle", 0, REG_SZ, (const BYTE *)L"10", sizeof(L"10"));
    RegSetValueExW(Key, L"TileWallpaper", 0, REG_SZ, (const BYTE *)L"0", sizeof(L"0"));
    ok(pFlush != NULL, "dwmapi.dll misses DwmFlush\n");
    GetClassNameW(Root, Class, _countof(Class));
    ok(Root == (Shell ? Shell : Desktop), "The desktop probe %ld,%ld is covered by a %ls window\n", Probe.x, Probe.y,
       Class);
    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"wpdim.bmp");

    for (i = 0; i < _countof(Levels); i++)
    {
        LONG Dim = (LONG)((((LONGLONG)Levels[i] * 1000 - 320 * 255) * 9 + 5 * 255) / (10 * 255));
        LONG Expected, Plain, Dimmed, Screen;

        Dim = Dim < 0 ? 0 : Dim > 500 ? 500 : Dim;
        Expected = (Levels[i] * (1000 - Dim) + 500) / 1000;
        ok(WriteSolidWallpaper(Path, Levels[i]) && ShowWallpaper(Path), "The 0x%02x wallpaper could not be shown\n",
           Levels[i]);
        RemovePropW(Desktop, DWM_PROP_WALLPAPER_DIM);
        Plain = PaintedLevel();
        SetPropW(Desktop, DWM_PROP_WALLPAPER_DIM, (HANDLE)1);
        Dimmed = PaintedLevel();
        Screen = ScreenLevel(Probe, pFlush);
        ok(Plain == Levels[i], "Without the dim the 0x%02x wallpaper paints %ld\n", Levels[i], Plain);
        ok(Dimmed >= Expected - 1 && Dimmed <= Expected + 1,
           "The 0x%02x wallpaper (luma %ld/1000) paints %ld instead of %ld, dimmed by clamp((luma - .32) * .9, 0, .5) = "
           "%ld/1000\n", Levels[i], (LONG)((Levels[i] * 1000 + 127) / 255), Dimmed, Expected, Dim);
        ok(Screen == Dimmed, "The desktop shows %ld on screen instead of the dimmed 0x%02x wallpaper %ld\n", Screen,
           Levels[i], Dimmed);
    }

    if (SavedDim)
        SetPropW(Desktop, DWM_PROP_WALLPAPER_DIM, SavedDim);
    else
        RemovePropW(Desktop, DWM_PROP_WALLPAPER_DIM);
    RegSetValueExW(Key, L"WallpaperStyle", 0, REG_SZ, (const BYTE *)SavedStyle,
                   (lstrlenW(SavedStyle) + 1) * sizeof(WCHAR));
    RegSetValueExW(Key, L"TileWallpaper", 0, REG_SZ, (const BYTE *)SavedTile, (lstrlenW(SavedTile) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
    ShowWallpaper(Saved);
    DeleteFileW(Path);
}
