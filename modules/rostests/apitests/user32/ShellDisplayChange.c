/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the desktop shows its wallpaper again after a display change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winreg.h>

static const WCHAR DesktopKey[] = L"Control Panel\\Desktop";

static
BOOL
CreateRedBitmap(
    _In_ PCWSTR Path)
{
    struct
    {
        BITMAPINFOHEADER Info;
        DWORD Pixels[4];
    } Image = { { sizeof(BITMAPINFOHEADER), 2, 2, 1, 32, BI_RGB }, { 0xFF0000, 0xFF0000, 0xFF0000, 0xFF0000 } };
    BITMAPFILEHEADER Header = { 0x4D42, sizeof(Header) + sizeof(Image), 0, 0, sizeof(Header) + sizeof(Image.Info) };
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written;
    BOOL Success;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, &Header, sizeof(Header), &Written, NULL) && WriteFile(File, &Image, sizeof(Image), &Written, NULL);
    CloseHandle(File);
    return Success;
}

static
COLORREF
ShownColor(
    _In_ HWND Shell,
    _In_ POINT Probe)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *pDwmFlush)(VOID) = DwmApi ? (PVOID)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    COLORREF Color;
    HDC Dc;

    RedrawWindow(Shell, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    SendMessageW(Shell, WM_NULL, 0, 0);
    if (pDwmFlush)
        pDwmFlush();
    if (DwmApi)
        FreeLibrary(DwmApi);
    Dc = GetDC(NULL);
    Color = GetPixel(Dc, Probe.x, Probe.y);
    ReleaseDC(NULL, Dc);
    return Color;
}

static
UINT
CheckDesktopIsRed(
    _In_ HWND Shell,
    _In_ PCSTR When)
{
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);
    UINT Index, Checked = 0;

    for (Index = 0; Index < 9; Index++)
    {
        POINT Probe = { Width * (1 + 4 * (Index % 3)) / 10, Height * (1 + 4 * (Index / 3)) / 10 };
        COLORREF Color;

        if (GetAncestor(WindowFromPoint(Probe), GA_ROOT) != Shell)
            continue;
        Color = ShownColor(Shell, Probe);
        /* Windows 11 shows colors up to one step off in a channel */
        ok(GetRValue(Color) >= 0xFE && GetGValue(Color) <= 1 && GetBValue(Color) <= 1,
           "%s the desktop shows 0x%06lx at %ld,%ld, expected red\n", When, Color, Probe.x, Probe.y);
        Checked++;
    }
    return Checked;
}

START_TEST(ShellDisplayChange)
{
    HWND Shell = GetShellWindow();
    WCHAR Original[MAX_PATH + 1] = L"", Path[MAX_PATH], Style[16] = L"", Tile[16] = L"";
    DWORD StyleSize = sizeof(Style), TileSize = sizeof(Tile);
    LSTATUS HadStyle, HadTile;
    RECT Before, After;
    POINT Cursor;
    UINT Checked;

    if (!Shell || !GetWindowRect(Shell, &Before))
    {
        skip("There is no desktop window\n");
        return;
    }
    if (!GetTempPathW(ARRAYSIZE(Path) - 16, Path) || !CreateRedBitmap(lstrcatW(Path, L"lnt_red.bmp")))
    {
        skip("Cannot create the wallpaper\n");
        return;
    }
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, ARRAYSIZE(Original), Original, 0);
    HadStyle = RegGetValueW(HKEY_CURRENT_USER, DesktopKey, L"WallpaperStyle", RRF_RT_REG_SZ, NULL, Style, &StyleSize);
    HadTile = RegGetValueW(HKEY_CURRENT_USER, DesktopKey, L"TileWallpaper", RRF_RT_REG_SZ, NULL, Tile, &TileSize);
    RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"WallpaperStyle", REG_SZ, L"2", sizeof(L"2"));
    RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"TileWallpaper", REG_SZ, L"0", sizeof(L"0"));
    GetCursorPos(&Cursor);
    SetCursorPos(0, 0);
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Path, SPIF_SENDCHANGE), "SPI_SETDESKWALLPAPER failed with %lu\n", GetLastError());
    RedrawWindow(Shell, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    Checked = CheckDesktopIsRed(Shell, "Before the display change");

    /* The desktop paints while it still is where the old layout had it, outside every monitor of the new one */
    ok(SetWindowPos(Shell, NULL, Before.left + GetSystemMetrics(SM_CXVIRTUALSCREEN), Before.top, 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE), "SetWindowPos failed with %lu\n", GetLastError());
    RedrawWindow(Shell, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    SendMessageW(Shell, WM_DISPLAYCHANGE, 32, MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
    GetWindowRect(Shell, &After);
    ok(EqualRect(&Before, &After), "The desktop window is at %ld,%ld-%ld,%ld, expected %ld,%ld-%ld,%ld\n", After.left, After.top,
       After.right, After.bottom, Before.left, Before.top, Before.right, Before.bottom);
    ok_int(CheckDesktopIsRed(Shell, "After the display change"), Checked);
    if (!Checked)
        skip("Other windows cover the desktop\n");

    if (HadStyle == ERROR_SUCCESS)
        RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"WallpaperStyle", REG_SZ, Style, StyleSize);
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"WallpaperStyle");
    if (HadTile == ERROR_SUCCESS)
        RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"TileWallpaper", REG_SZ, Tile, TileSize);
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"TileWallpaper");
    SetWindowPos(Shell, NULL, Before.left, Before.top, Before.right - Before.left, Before.bottom - Before.top, SWP_NOZORDER | SWP_NOACTIVATE);
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Original, SPIF_SENDCHANGE);
    RedrawWindow(Shell, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    SetCursorPos(Cursor.x, Cursor.y);
    DeleteFileW(Path);
}
