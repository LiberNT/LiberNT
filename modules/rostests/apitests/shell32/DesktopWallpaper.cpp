/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IDesktopWallpaper wallpaper, position and slideshow
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include "shelltest.h"
#include <shobjidl.h>
#include <strsafe.h>
#include <shellutils.h>

#define DESKTOP_KEY L"Control Panel\\Desktop"

static BOOL
WriteBitmap(PCWSTR Path, COLORREF Color)
{
    BYTE Data[sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + 4 * 4 * 4];
    BITMAPFILEHEADER *File = (BITMAPFILEHEADER *)Data;
    BITMAPINFOHEADER *Info = (BITMAPINFOHEADER *)(File + 1);
    DWORD *Pixels = (DWORD *)(Info + 1), Written = 0;
    HANDLE Handle;
    BOOL Result;

    ZeroMemory(Data, sizeof(Data));
    File->bfType = 0x4D42;
    File->bfSize = sizeof(Data);
    File->bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    Info->biSize = sizeof(*Info);
    Info->biWidth = 4;
    Info->biHeight = 4;
    Info->biPlanes = 1;
    Info->biBitCount = 32;
    for (int i = 0; i < 16; i++)
        Pixels[i] = (GetRValue(Color) << 16) | (GetGValue(Color) << 8) | GetBValue(Color);
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(Handle, Data, sizeof(Data), &Written, NULL) && Written == sizeof(Data);
    CloseHandle(Handle);
    return Result;
}

static void
ReadStyle(PWSTR Style, PWSTR Tile)
{
    DWORD Size = 16 * sizeof(WCHAR);

    Style[0] = Tile[0] = 0;
    RegGetValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"WallpaperStyle", RRF_RT_REG_SZ, NULL, Style, &Size);
    Size = 16 * sizeof(WCHAR);
    RegGetValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"TileWallpaper", RRF_RT_REG_SZ, NULL, Tile, &Size);
}

static void
CurrentWallpaper(PWSTR Path)
{
    Path[0] = 0;
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, Path, 0);
}

static void
TestPositions(IDesktopWallpaper *Wallpaper)
{
    static const struct { DESKTOP_WALLPAPER_POSITION Position; PCWSTR Style; PCWSTR Tile; } Positions[] =
    {
        { DWPOS_CENTER, L"0", L"0" },
        { DWPOS_TILE, L"0", L"1" },
        { DWPOS_STRETCH, L"2", L"0" },
        { DWPOS_FIT, L"6", L"0" },
        { DWPOS_FILL, L"10", L"0" },
        { DWPOS_SPAN, L"22", L"0" },
    };
    WCHAR Style[16], Tile[16];
    DESKTOP_WALLPAPER_POSITION Got;
    HRESULT hr;

    for (UINT i = 0; i < _countof(Positions); i++)
    {
        hr = Wallpaper->SetPosition(Positions[i].Position);
        ok(hr == S_OK, "SetPosition(%d) returned 0x%lx\n", Positions[i].Position, hr);
        ReadStyle(Style, Tile);
        ok(!wcscmp(Style, Positions[i].Style) && !wcscmp(Tile, Positions[i].Tile),
           "SetPosition(%d) wrote WallpaperStyle '%S' TileWallpaper '%S' instead of '%S' '%S'\n", Positions[i].Position,
           Style, Tile, Positions[i].Style, Positions[i].Tile);
        Got = (DESKTOP_WALLPAPER_POSITION)-1;
        hr = Wallpaper->GetPosition(&Got);
        ok(hr == S_OK && Got == Positions[i].Position, "GetPosition returned 0x%lx, %d instead of %d\n", hr, Got,
           Positions[i].Position);
    }
}

static void
TestSlideshow(IDesktopWallpaper *Wallpaper, PCWSTR Folder, PCWSTR const *Pictures, UINT Count)
{
    CComPtr<IShellItem> Item;
    CComPtr<IShellItemArray> Items;
    DESKTOP_SLIDESHOW_STATE State;
    LPWSTR Monitor = NULL, Shown = NULL, Text = NULL;
    WCHAR Current[MAX_PATH], First[MAX_PATH];
    UINT Index, Monitors = 0;
    HRESULT hr;

    hr = SHCreateItemFromParsingName(Folder, NULL, IID_PPV_ARG(IShellItem, &Item));
    ok(hr == S_OK, "SHCreateItemFromParsingName returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = SHCreateShellItemArrayFromShellItem(Item, IID_PPV_ARG(IShellItemArray, &Items));
    ok(hr == S_OK, "SHCreateShellItemArrayFromShellItem returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = Wallpaper->SetSlideshow(Items);
    ok(hr == S_OK, "SetSlideshow returned 0x%lx\n", hr);
    State = (DESKTOP_SLIDESHOW_STATE)0;
    hr = Wallpaper->GetStatus(&State);
    ok(hr == S_OK && (State & DSS_ENABLED) && (State & DSS_SLIDESHOW), "GetStatus returned 0x%lx, state 0x%x\n", hr, State);

    hr = Wallpaper->GetMonitorDevicePathCount(&Monitors);
    ok(hr == S_OK && Monitors >= 1, "GetMonitorDevicePathCount returned 0x%lx, %u\n", hr, Monitors);
    hr = Wallpaper->GetMonitorDevicePathAt(0, &Monitor);
    ok(hr == S_OK && Monitor && Monitor[0], "GetMonitorDevicePathAt(0) returned 0x%lx\n", hr);
    if (!Monitor)
        return;
    hr = Wallpaper->GetWallpaper(NULL, &Text);
    ok(hr == S_FALSE && Text && !Text[0], "GetWallpaper(NULL) during a slideshow returned 0x%lx '%S'\n", hr, Text ? Text : L"(null)");
    CoTaskMemFree(Text);

    hr = Wallpaper->GetWallpaper(Monitor, &Shown);
    ok(hr == S_OK && Shown, "GetWallpaper(monitor) returned 0x%lx\n", hr);
    StringCchCopyW(First, _countof(First), Shown ? Shown : L"");
    CoTaskMemFree(Shown);
    for (Index = 0; Index < Count && lstrcmpiW(First, Pictures[Index]); Index++)
        ;
    ok(Index < Count, "The slideshow shows '%S', which is not one of its pictures\n", First);

    hr = Wallpaper->AdvanceSlideshow(NULL, DSD_FORWARD);
    ok(hr == S_OK, "AdvanceSlideshow(forward) returned 0x%lx\n", hr);
    CurrentWallpaper(Current);
    for (Index = 0; Index < Count && lstrcmpiW(Current, Pictures[Index]); Index++)
        ;
    ok(Index < Count && lstrcmpiW(Current, First), "Advancing forward shows '%S' after '%S'\n", Current, First);
    hr = Wallpaper->AdvanceSlideshow(NULL, DSD_BACKWARD);
    ok(hr == S_OK, "AdvanceSlideshow(backward) returned 0x%lx\n", hr);
    CurrentWallpaper(Current);
    ok(!lstrcmpiW(Current, First), "Advancing back shows '%S' instead of '%S'\n", Current, First);

    hr = Wallpaper->SetWallpaper(NULL, Pictures[0]);
    ok(hr == S_OK, "SetWallpaper returned 0x%lx\n", hr);
    State = (DESKTOP_SLIDESHOW_STATE)0;
    hr = Wallpaper->GetStatus(&State);
    ok(hr == S_OK && !(State & DSS_SLIDESHOW), "SetWallpaper did not end the slideshow: state 0x%x\n", State);
    CoTaskMemFree(Monitor);
}

START_TEST(DesktopWallpaper)
{
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH], Saved[MAX_PATH], Style[16], Tile[16], Current[MAX_PATH];
    WCHAR Paths[3][MAX_PATH];
    PCWSTR Pictures[3];
    static const COLORREF Colors[3] = { RGB(0xFF, 0, 0), RGB(0, 0xFF, 0), RGB(0, 0, 0xFF) };
    CComPtr<IDesktopWallpaper> Wallpaper;
    LPWSTR Text = NULL;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hr = CoCreateInstance(CLSID_DesktopWallpaper, NULL, CLSCTX_ALL, IID_PPV_ARG(IDesktopWallpaper, &Wallpaper));
    ok(hr == S_OK, "CoCreateInstance(CLSID_DesktopWallpaper) returned 0x%lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }
    CurrentWallpaper(Saved);
    ReadStyle(Style, Tile);
    GetTempPathW(_countof(Temp), Temp);
    GetLongPathNameW(Temp, Temp, _countof(Temp));
    StringCchPrintfW(Folder, _countof(Folder), L"%sDesktopWallpaperTest", Temp);
    CreateDirectoryW(Folder, NULL);
    for (UINT i = 0; i < 3; i++)
    {
        StringCchPrintfW(Paths[i], MAX_PATH, L"%s\\picture%u.bmp", Folder, i);
        ok(WriteBitmap(Paths[i], Colors[i]), "Writing %S failed\n", Paths[i]);
        Pictures[i] = Paths[i];
    }

    hr = Wallpaper->SetWallpaper(NULL, Paths[1]);
    ok(hr == S_OK, "SetWallpaper returned 0x%lx\n", hr);
    CurrentWallpaper(Current);
    ok(!lstrcmpiW(Current, Paths[1]), "SetWallpaper set '%S' instead of '%S'\n", Current, Paths[1]);
    hr = Wallpaper->GetWallpaper(NULL, &Text);
    ok(hr == S_OK && Text && !lstrcmpiW(Text, Paths[1]), "GetWallpaper returned 0x%lx '%S'\n", hr, Text ? Text : L"(null)");
    CoTaskMemFree(Text);

    TestPositions(Wallpaper);
    TestSlideshow(Wallpaper, Folder, Pictures, 3);

    RegSetKeyValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"WallpaperStyle", REG_SZ, Style, (lstrlenW(Style) + 1) * sizeof(WCHAR));
    RegSetKeyValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"TileWallpaper", REG_SZ, Tile, (lstrlenW(Tile) + 1) * sizeof(WCHAR));
    Wallpaper->SetWallpaper(NULL, Saved);
    for (UINT i = 0; i < 3; i++)
        DeleteFileW(Paths[i]);
    RemoveDirectoryW(Folder);
    Wallpaper.Release();
    CoUninitialize();
}
