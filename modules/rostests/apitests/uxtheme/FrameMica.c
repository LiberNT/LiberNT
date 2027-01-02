/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an Earzu window frame takes the spec's adaptive mica tint from the wallpaper under it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <libernt/lnttheme.h>
#include <libernt/dwmframe.h>
#include <dwmapi.h>

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_EXTEND)(HWND, const MARGINS *);
typedef HRESULT(WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, LPCVOID, DWORD);
typedef HRESULT(WINAPI *PFN_OPEN_STYLE)(DWORD, HLNTSTYLE *);
typedef VOID(WINAPI *PFN_CLOSE_STYLE)(HLNTSTYLE);
typedef HRESULT(WINAPI *PFN_ADAPTIVE)(HLNTSTYLE, PCWSTR, ULONG, COLORREF *, PULONG);

/* A 16x9 wallpaper whose left half is Left and right half Right */
static BOOL
WriteSplitWallpaper(PCWSTR Path, BYTE Left, BYTE Right)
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
    for (UINT i = 0; i < 16 * 9; i++)
        memset(File + 54 + i * 3, i % 16 < 8 ? Left : Right, 3);
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(Handle, File, sizeof(File), &Written, NULL) && Written == sizeof(File);
    CloseHandle(Handle);
    return Ok;
}

static VOID
CheckMica(HWND Window, PCSTR Where, COLORREF Tint, ULONG Alpha)
{
    ULONG_PTR Colorization = (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_COLORIZATION);
    ULONG_PTR Opacity = (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_OPACITY);

    ok(Colorization == (ULONG_PTR)Tint + 1 && Opacity == Alpha + 1,
       "Over %s the frame mica is 0x%06Ix at alpha %Iu instead of the spec's 0x%06lx at %lu\n", Where,
       (size_t)(Colorization ? Colorization - 1 : 0), (size_t)(Opacity ? Opacity - 1 : 0), (ULONG)Tint, Alpha);
}

START_TEST(FrameMica)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_OPEN_STYLE pOpen = Engine ? (PFN_OPEN_STYLE)GetProcAddress(Engine, "LntThemeOpenActiveStyle") : NULL;
    PFN_CLOSE_STYLE pClose = Engine ? (PFN_CLOSE_STYLE)GetProcAddress(Engine, "LntThemeCloseStyle") : NULL;
    PFN_ADAPTIVE pAdaptive = Engine ? (PFN_ADAPTIVE)GetProcAddress(Engine, "LntThemeGetAdaptiveGlass") : NULL;
    PFN_EXTEND pExtend = (PFN_EXTEND)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmExtendFrameIntoClientArea");
    PFN_SET_ATTRIBUTE pSetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(LoadLibraryW(L"dwmapi.dll"),
                                                                        "DwmSetWindowAttribute");
    HLNTSTYLE Style = NULL;
    COLORREF Tint = 0;
    ULONG Alpha = 0;
    BOOL Dark = TRUE;
    HWND Under = NULL;
    WCHAR Previous[MAX_PATH] = L"", Saved[MAX_PATH] = L"", Path[MAX_PATH], SavedStyle[16] = L"", SavedTile[16] = L"";
    DWORD Size = sizeof(Previous);
    MARGINS Margins = { 248, 0, 0, 0 };
    HWND Window = NULL;
    HKEY Key = NULL;
    LONG Half = GetSystemMetrics(SM_CXSCREEN) / 2;

    if (!pApply || !pClear || !pOpen || !pClose || !pAdaptive || !pExtend || !pSetAttribute)
    {
        skip("The theme engine or DWM is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Saved), Saved, 0);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) ==
        ERROR_SUCCESS)
    {
        Size = sizeof(SavedStyle);
        RegQueryValueExW(Key, L"WallpaperStyle", NULL, NULL, (PBYTE)SavedStyle, &Size);
        Size = sizeof(SavedTile);
        RegQueryValueExW(Key, L"TileWallpaper", NULL, NULL, (PBYTE)SavedTile, &Size);
        RegSetValueExW(Key, L"WallpaperStyle", 0, REG_SZ, (const BYTE *)L"10", sizeof(L"10"));
        RegSetValueExW(Key, L"TileWallpaper", 0, REG_SZ, (const BYTE *)L"0", sizeof(L"0"));
    }
    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntmica.bmp");
    ok(WriteSplitWallpaper(Path, 0, 0) && SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Path, SPIF_UPDATEINIFILE),
       "The black wallpaper could not be shown\n");
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The dark Earzu global theme could not be applied\n");
    Window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, Half - 120, 300, NULL, NULL,
                             NULL, NULL);
    /* Under every other window, so only the wallpaper lies behind it */
    if (Window)
        SetWindowPos(Window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    ok(Window != NULL && pExtend(Window, &Margins) == S_OK, "The extended-frame window could not be created\n");
    if (!Window)
        goto Done;
    CheckMica(Window, "a black wallpaper", RGB(47, 54, 63), 184);
    ok(WriteSplitWallpaper(Path, 0, 255) &&
           SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Path, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE),
       "The split wallpaper could not be shown\n");
    CheckMica(Window, "the black half of a new wallpaper", RGB(47, 54, 63), 184);
    SetWindowPos(Window, NULL, Half + 40, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    CheckMica(Window, "the white half, dimmed by .162 for the wallpaper's mean luma .5", RGB(14, 21, 29), 214);
    Under = CreateWindowExW(0, L"STATIC", L"", WS_POPUP | WS_VISIBLE, Half + 40, 40, 384, 288, NULL, NULL, NULL, NULL);
    ok(Under != NULL && pSetAttribute(Under, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark)) == S_OK,
       "The dark window under the frame could not be created\n");
    if (Under && pOpen(0, &Style) == S_OK && Style)
    {
        SetWindowPos(Under, Window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(Window, NULL, Half + 40, 40, 384, 288, SWP_NOZORDER | SWP_NOACTIVATE);
        /* 8 by 6 samples of the spec's dark window luma .17 average to .16 in double arithmetic, as in the spec */
        ok(pAdaptive(Style, L"mica", 160, &Tint, &Alpha) == S_OK, "The mica at luma .16 could not be read\n");
        CheckMica(Window, "a dark application window", Tint, Alpha);
        pClose(Style);
    }

Done:
    if (Under)
        DestroyWindow(Under);
    if (Window)
        DestroyWindow(Window);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    if (Key)
    {
        RegSetValueExW(Key, L"WallpaperStyle", 0, REG_SZ, (const BYTE *)SavedStyle,
                       (lstrlenW(SavedStyle) + 1) * sizeof(WCHAR));
        RegSetValueExW(Key, L"TileWallpaper", 0, REG_SZ, (const BYTE *)SavedTile,
                       (lstrlenW(SavedTile) + 1) * sizeof(WCHAR));
        RegCloseKey(Key);
    }
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Saved, SPIF_UPDATEINIFILE);
    DeleteFileW(Path);
}
