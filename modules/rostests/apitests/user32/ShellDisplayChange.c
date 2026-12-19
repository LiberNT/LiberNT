/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the desktop shows its wallpaper again after a display change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winreg.h>

static const WCHAR DesktopKey[] = L"Control Panel\\Desktop";

typedef struct _DESKTOP_PROBE
{
    POINT Point;
    COLORREF Wallpaper;
} DESKTOP_PROBE;

typedef struct _DESKTOP_PROBES
{
    HWND Shell;
    UINT Count;
    DESKTOP_PROBE Probe[36];
} DESKTOP_PROBES;

static
VOID
DeleteBitmapFile(
    _In_ PCWSTR Path)
{
    if (Path[0])
        ok(DeleteFileW(Path), "Deleting %S failed with %lu\n", Path, GetLastError());
}

static
BOOL
CreateBitmapFile(
    _Out_writes_(MAX_PATH) PWSTR Path,
    _In_ DWORD Color)
{
    struct
    {
        BITMAPINFOHEADER Info;
        DWORD Pixels[4];
    } Image = { { sizeof(BITMAPINFOHEADER), 2, 2, 1, 32, BI_RGB }, { Color, Color, Color, Color } };
    BITMAPFILEHEADER Header = { 0x4D42, sizeof(Header) + sizeof(Image), 0, 0, sizeof(Header) + sizeof(Image.Info) };
    HANDLE File = INVALID_HANDLE_VALUE;
    WCHAR Directory[MAX_PATH];
    UINT Unique;
    DWORD Length, Written;
    BOOL Success;

    Path[0] = UNICODE_NULL;
    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    if (!Length || Length >= ARRAYSIZE(Directory))
        return FALSE;
    for (Unique = 1; Unique <= MAXWORD && File == INVALID_HANDLE_VALUE; Unique++)
    {
        if (!GetTempFileNameW(Directory, L"lnt", Unique, Path))
            break;
        lstrcpyW(Path + lstrlenW(Path) - 4, L".bmp");
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
        if (File == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            break;
    }
    if (File == INVALID_HANDLE_VALUE)
    {
        Path[0] = UNICODE_NULL;
        return FALSE;
    }
    Success = WriteFile(File, &Header, sizeof(Header), &Written, NULL) && WriteFile(File, &Image, sizeof(Image), &Written, NULL);
    CloseHandle(File);
    if (!Success)
    {
        DeleteBitmapFile(Path);
        Path[0] = UNICODE_NULL;
    }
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
BOOL
CALLBACK
AddMonitorProbes(
    _In_ HMONITOR Monitor,
    _In_opt_ HDC Dc,
    _In_ PRECT Rect,
    _In_ LPARAM Context)
{
    DESKTOP_PROBES *Probes = (DESKTOP_PROBES *)Context;
    UINT Index;

    for (Index = 0; Index < 9 && Probes->Count < ARRAYSIZE(Probes->Probe); Index++)
    {
        POINT Point = { Rect->left + (Rect->right - Rect->left) * (LONG)(1 + 4 * (Index % 3)) / 10,
                        Rect->top + (Rect->bottom - Rect->top) * (LONG)(1 + 4 * (Index / 3)) / 10 };

        if (GetAncestor(WindowFromPoint(Point), GA_ROOT) == Probes->Shell)
            Probes->Probe[Probes->Count++].Point = Point;
    }
    return TRUE;
}

static
BOOL
ShowWallpaper(
    _In_ HWND Shell,
    _In_ PCWSTR Path)
{
    if (!SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)Path, SPIF_SENDCHANGE))
        return FALSE;
    return RedrawWindow(Shell, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

/* Keeps the points whose color comes from the wallpaper: an icon or a text shows the same color on both wallpapers */
static
VOID
KeepWallpaperProbes(
    _Inout_ DESKTOP_PROBES *Probes)
{
    UINT Index, Kept = 0;

    for (Index = 0; Index < Probes->Count; Index++)
    {
        COLORREF Color = ShownColor(Probes->Shell, Probes->Probe[Index].Point);

        if (Color == CLR_INVALID || Color == Probes->Probe[Index].Wallpaper)
            continue;
        Probes->Probe[Kept].Point = Probes->Probe[Index].Point;
        Probes->Probe[Kept++].Wallpaper = Color;
    }
    Probes->Count = Kept;
}

static
LSTATUS
ReadDesktopValue(
    _In_ PCWSTR Name,
    _Out_writes_bytes_(Size) PWSTR Value,
    _In_ DWORD Size)
{
    return RegGetValueW(HKEY_CURRENT_USER, DesktopKey, Name, RRF_RT_REG_SZ, NULL, Value, &Size);
}

static
VOID
RestoreDesktopValue(
    _In_ PCWSTR Name,
    _In_ LSTATUS Had,
    _In_ PCWSTR Value)
{
    LSTATUS Status;

    if (Had == ERROR_SUCCESS)
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, Name, REG_SZ, Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
    else
        Status = RegDeleteKeyValueW(HKEY_CURRENT_USER, DesktopKey, Name);
    ok(Status == ERROR_SUCCESS, "Restoring %S failed with %ld\n", Name, Status);
}

START_TEST(ShellDisplayChange)
{
    static DESKTOP_PROBES Probes;
    WCHAR Original[MAX_PATH + 1] = L"", Red[MAX_PATH] = L"", Blue[MAX_PATH] = L"", Style[64] = L"", Tile[64] = L"";
    LSTATUS HadStyle, HadTile;
    RECT Before, After;
    POINT Cursor;
    UINT Index, Missing = 0;

    Probes.Shell = GetShellWindow();
    if (!Probes.Shell || !GetWindowRect(Probes.Shell, &Before))
    {
        skip("There is no desktop window\n");
        return;
    }
    HadStyle = ReadDesktopValue(L"WallpaperStyle", Style, sizeof(Style));
    HadTile = ReadDesktopValue(L"TileWallpaper", Tile, sizeof(Tile));
    if ((HadStyle != ERROR_SUCCESS && HadStyle != ERROR_FILE_NOT_FOUND) || (HadTile != ERROR_SUCCESS && HadTile != ERROR_FILE_NOT_FOUND) ||
        !SystemParametersInfoW(SPI_GETDESKWALLPAPER, ARRAYSIZE(Original), Original, 0))
    {
        skip("The wallpaper settings cannot be read and put back, %ld %ld\n", HadStyle, HadTile);
        return;
    }
    if (!GetCursorPos(&Cursor))
    {
        skip("The pointer cannot be read and put back, %lu\n", GetLastError());
        return;
    }
    if (!CreateBitmapFile(Red, 0xFF0000) || !CreateBitmapFile(Blue, 0x0000FF))
    {
        skip("Cannot create the wallpapers\n");
        DeleteBitmapFile(Red);
        DeleteBitmapFile(Blue);
        return;
    }
    SetCursorPos(0, 0);
    ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"WallpaperStyle", REG_SZ, L"2", sizeof(L"2")), ERROR_SUCCESS);
    ok_long(RegSetKeyValueW(HKEY_CURRENT_USER, DesktopKey, L"TileWallpaper", REG_SZ, L"0", sizeof(L"0")), ERROR_SUCCESS);

    EnumDisplayMonitors(NULL, NULL, AddMonitorProbes, (LPARAM)&Probes);
    ok(ShowWallpaper(Probes.Shell, Blue), "Showing the blue wallpaper failed with %lu\n", GetLastError());
    for (Index = 0; Index < Probes.Count; Index++)
        Probes.Probe[Index].Wallpaper = ShownColor(Probes.Shell, Probes.Probe[Index].Point);
    ok(ShowWallpaper(Probes.Shell, Red), "Showing the red wallpaper failed with %lu\n", GetLastError());
    KeepWallpaperProbes(&Probes);
    trace("%d monitors, %u points show the wallpaper\n", GetSystemMetrics(SM_CMONITORS), Probes.Count);

    /* The desktop paints outside every monitor, as it does when the layout changed before the desktop has followed it */
    ok(SetWindowPos(Probes.Shell, NULL, Before.left + GetSystemMetrics(SM_CXVIRTUALSCREEN), Before.top, 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE), "SetWindowPos failed with %lu\n", GetLastError());
    RedrawWindow(Probes.Shell, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    ok(SetWindowPos(Probes.Shell, NULL, Before.left, Before.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW),
       "SetWindowPos failed with %lu\n", GetLastError());
    for (Index = 0; Index < Probes.Count; Index++)
        Missing += ShownColor(Probes.Shell, Probes.Probe[Index].Point) != Probes.Probe[Index].Wallpaper;
    if (!Missing)
        skip("The wallpaper is not missing anywhere, %u points\n", Probes.Count);

    SendMessageW(Probes.Shell, WM_DISPLAYCHANGE, 32, MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
    if (GetWindowRect(Probes.Shell, &After))
        ok(EqualRect(&Before, &After), "The desktop window is at %ld,%ld-%ld,%ld, expected %ld,%ld-%ld,%ld\n", After.left, After.top,
           After.right, After.bottom, Before.left, Before.top, Before.right, Before.bottom);
    else
        ok(FALSE, "GetWindowRect failed with %lu\n", GetLastError());
    for (Index = 0; Index < Probes.Count; Index++)
    {
        COLORREF Color = ShownColor(Probes.Shell, Probes.Probe[Index].Point);

        ok(Color == Probes.Probe[Index].Wallpaper, "The desktop shows 0x%06lx at %ld,%ld, the wallpaper was 0x%06lx there\n", Color,
           Probes.Probe[Index].Point.x, Probes.Probe[Index].Point.y, Probes.Probe[Index].Wallpaper);
    }
    trace("The wallpaper was missing at %u points\n", Missing);

    RestoreDesktopValue(L"WallpaperStyle", HadStyle, Style);
    RestoreDesktopValue(L"TileWallpaper", HadTile, Tile);
    SetWindowPos(Probes.Shell, NULL, Before.left, Before.top, Before.right - Before.left, Before.bottom - Before.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    ok(ShowWallpaper(Probes.Shell, Original), "Restoring the wallpaper failed with %lu\n", GetLastError());
    SetCursorPos(Cursor.x, Cursor.y);
    DeleteBitmapFile(Red);
    DeleteBitmapFile(Blue);
}
