/*
 * PROJECT:     LiberNT Theme Engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adaptive glass: backdrop luminance from the wallpaper and the theme's tint for it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <cmath>
#include <vector>
#include <wincodec.h>

using namespace LntTheme;

#define LNT_TRY try {
#define LNT_CATCH } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; } catch (...) { return E_FAIL; }

namespace
{


const LONG GridWidth = 64, GridHeight = 36;
SRWLOCK g_GridLock = SRWLOCK_INIT;
LONG g_BackdropReads;

enum class Fit
{
    Fill,
    Fit,
    Stretch,
    Center,
    Tile,
    Span
};

struct WallpaperGrid
{
    std::wstring Path;
    FILETIME Written = {};
    COLORREF Solid = CLR_INVALID;
    bool Valid = false;
    double Width = 16.0, Height = 9.0;
    double Average = 0.5;
    double Overall = 0.5;
    double Luma[GridWidth * GridHeight] = {};
};

WallpaperGrid g_Grid;

struct GridLock
{
    GridLock() { AcquireSRWLockExclusive(&g_GridLock); }
    ~GridLock() { ReleaseSRWLockExclusive(&g_GridLock); }
};


template <typename Interface> struct ComRef
{
    Interface *Pointer = NULL;

    ~ComRef()
    {
        if (Pointer)
            Pointer->Release();
    }
};

const GUID PixelFormatBgra = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f } };

double
PixelLuma(const BYTE *Pixel)
{
    return (0.2126 * Pixel[2] + 0.7152 * Pixel[1] + 0.0722 * Pixel[0]) / 255.0;
}

IWICImagingFactory *
CreateFactory()
{
    typedef HRESULT(WINAPI * PFN_CREATE_FACTORY)(UINT, IWICImagingFactory **);
    static PFN_CREATE_FACTORY pCreateFactory;
    static bool Loaded;
    IWICImagingFactory *Factory = NULL;

    if (!Loaded)
    {
        HMODULE Codecs = LoadLibraryW(L"windowscodecs.dll");

        pCreateFactory = Codecs ? (PFN_CREATE_FACTORY)GetProcAddress(Codecs, "WICCreateImagingFactory_Proxy") : NULL;
        Loaded = true;
    }
    if (!pCreateFactory || FAILED(pCreateFactory(WINCODEC_SDK_VERSION, &Factory)))
        return NULL;
    return Factory;
}

bool
ScalePixels(IWICImagingFactory *Factory, IWICBitmapSource *Source, UINT Width, UINT Height, std::vector<BYTE> &Pixels)
{
    ComRef<IWICBitmapScaler> Scaler;
    ComRef<IWICFormatConverter> Converter;

    Pixels.assign((size_t)Width * Height * 4, 0);
    return SUCCEEDED(Factory->CreateBitmapScaler(&Scaler.Pointer)) &&
           SUCCEEDED(Scaler.Pointer->Initialize(Source, Width, Height, WICBitmapInterpolationModeFant)) &&
           SUCCEEDED(Factory->CreateFormatConverter(&Converter.Pointer)) &&
           SUCCEEDED(Converter.Pointer->Initialize(Scaler.Pointer, PixelFormatBgra, WICBitmapDitherTypeNone, NULL, 0.0,
                                                   WICBitmapPaletteTypeCustom)) &&
           SUCCEEDED(Converter.Pointer->CopyPixels(NULL, Width * 4, (UINT)Pixels.size(), Pixels.data()));
}

bool
LoadGrid(const std::wstring &Path, WallpaperGrid &Grid)
{
    ComRef<IWICImagingFactory> Factory;
    ComRef<IWICBitmapDecoder> Decoder;
    ComRef<IWICBitmapFrameDecode> Frame;
    std::vector<BYTE> Pixels;
    UINT Width = 0, Height = 0, ThumbHeight;
    double Sum = 0.0;

    Factory.Pointer = CreateFactory();
    if (!Factory.Pointer ||
        FAILED(Factory.Pointer->CreateDecoderFromFilename(Path.c_str(), NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                          &Decoder.Pointer)) ||
        FAILED(Decoder.Pointer->GetFrame(0, &Frame.Pointer)) || FAILED(Frame.Pointer->GetSize(&Width, &Height)) ||
        !Width || !Height || !ScalePixels(Factory.Pointer, Frame.Pointer, GridWidth, GridHeight, Pixels))
        return false;
    for (LONG Index = 0; Index < GridWidth * GridHeight; Index++)
    {
        Grid.Luma[Index] = PixelLuma(&Pixels[(size_t)Index * 4]);
        Sum += Grid.Luma[Index];
    }
    Grid.Average = Sum / (GridWidth * GridHeight);
    Grid.Width = Width;
    Grid.Height = Height;
    ThumbHeight = (UINT)(std::max)(1L, lround(96.0 * Height / Width));
    Grid.Overall = Grid.Average;
    if (ScalePixels(Factory.Pointer, Frame.Pointer, 96, ThumbHeight, Pixels))
    {
        Sum = 0.0;
        for (size_t Index = 0; Index < (size_t)96 * ThumbHeight; Index++)
            Sum += PixelLuma(&Pixels[Index * 4]);
        Grid.Overall = Sum / (96.0 * ThumbHeight);
    }
    return true;
}

Fit
ReadFit()
{
    WCHAR Style[16] = L"10", Tile[16] = L"0";
    DWORD Size;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        Size = sizeof(Style) - sizeof(WCHAR);
        RegQueryValueExW(Key, L"WallpaperStyle", NULL, NULL, (LPBYTE)Style, &Size);
        Size = sizeof(Tile) - sizeof(WCHAR);
        RegQueryValueExW(Key, L"TileWallpaper", NULL, NULL, (LPBYTE)Tile, &Size);
        RegCloseKey(Key);
    }
    if (_wtoi(Tile) == 1)
        return Fit::Tile;
    switch (_wtoi(Style))
    {
        case 0:
            return Fit::Center;
        case 2:
            return Fit::Stretch;
        case 6:
            return Fit::Fit;
        case 22:
            return Fit::Span;
        default:
            return Fit::Fill;
    }
}

void
RefreshGrid()
{
    WCHAR Path[MAX_PATH] = L"";
    WIN32_FILE_ATTRIBUTE_DATA Attributes = {};
    COLORREF Solid = GetSysColor(COLOR_DESKTOP);

    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Path), Path, 0);
    if (Path[0] && !GetFileAttributesExW(Path, GetFileExInfoStandard, &Attributes))
        Path[0] = UNICODE_NULL;
    if (g_Grid.Valid && g_Grid.Path == Path && CompareFileTime(&g_Grid.Written, &Attributes.ftLastWriteTime) == 0 &&
        (Path[0] || g_Grid.Solid == Solid))
        return;
    g_Grid = WallpaperGrid();
    g_Grid.Path = Path;
    g_Grid.Written = Attributes.ftLastWriteTime;
    if (!Path[0] || !LoadGrid(Path, g_Grid))
    {
        BYTE Pixel[4] = { GetBValue(Solid), GetGValue(Solid), GetRValue(Solid), 0 };
        double Luma = PixelLuma(Pixel);

        for (LONG Index = 0; Index < GridWidth * GridHeight; Index++)
            g_Grid.Luma[Index] = Luma;
        g_Grid.Average = g_Grid.Overall = Luma;
        g_Grid.Solid = Solid;
    }
    g_Grid.Valid = true;
}

double
SampleGrid(Fit Mode, double X, double Y, double ScreenWidth, double ScreenHeight, double Dim)
{
    double U, V;

    if (Mode == Fit::Stretch)
    {
        U = X / ScreenWidth;
        V = Y / ScreenHeight;
    }
    else if (Mode == Fit::Tile)
    {
        U = fmod(X, g_Grid.Width) / g_Grid.Width;
        V = fmod(Y, g_Grid.Height) / g_Grid.Height;
    }
    else
    {
        double Scale = Mode == Fit::Center ? 1.0 :
                       Mode == Fit::Fit ? (std::min)(ScreenWidth / g_Grid.Width, ScreenHeight / g_Grid.Height) :
                                          (std::max)(ScreenWidth / g_Grid.Width, ScreenHeight / g_Grid.Height);

        U = (X - (ScreenWidth - g_Grid.Width * Scale) / 2.0) / (g_Grid.Width * Scale);
        V = (Y - (ScreenHeight - g_Grid.Height * Scale) / 2.0) / (g_Grid.Height * Scale);
    }
    if (U < 0.0 || U >= 1.0 || V < 0.0 || V >= 1.0)
        return g_Grid.Average * 0.82 * (1.0 - Dim);
    return g_Grid.Luma[(std::min)(GridHeight - 1, (LONG)(V * GridHeight)) * GridWidth +
                       (std::min)(GridWidth - 1, (LONG)(U * GridWidth))] *
           (1.0 - Dim);
}

LONG
SampleCount(LONG Extent)
{
    return (std::min)(10L, (std::max)(2L, (LONG)floor(Extent / 48.0 + 0.5)));
}

double
LinearToSrgb(double Value)
{
    Value = (std::min)(1.0, (std::max)(0.0, Value));
    return Value <= 0.0031308 ? 12.92 * Value : 1.055 * pow(Value, 1.0 / 2.4) - 0.055;
}

COLORREF
OklchToRgb(double L, double C, double H)
{
    double A = C * cos(H * 3.14159265358979323846 / 180.0), B = C * sin(H * 3.14159265358979323846 / 180.0);
    double Lp = L + 0.3963377774 * A + 0.2158037573 * B;
    double Mp = L - 0.1055613458 * A - 0.0638541728 * B;
    double Sp = L - 0.0894841775 * A - 1.2914855480 * B;
    double Lc = Lp * Lp * Lp, Mc = Mp * Mp * Mp, Sc = Sp * Sp * Sp;
    double Red = 4.0767416621 * Lc - 3.3077115913 * Mc + 0.2309699292 * Sc;
    double Green = -1.2684380046 * Lc + 2.6097574011 * Mc - 0.3413193965 * Sc;
    double Blue = -0.0041960863 * Lc - 0.7034186147 * Mc + 1.7076147010 * Sc;

    return RGB((BYTE)floor(LinearToSrgb(Red) * 255.0 + 0.5), (BYTE)floor(LinearToSrgb(Green) * 255.0 + 0.5),
               (BYTE)floor(LinearToSrgb(Blue) * 255.0 + 0.5));
}

struct Occluder
{
    RECT Rect;
    double Luma;
};

struct OccluderScan
{
    HWND Surface;
    HWND Shell;
    BOOL Below;
    BOOL ThemeDark;
    std::vector<Occluder> *List;
};

BOOL CALLBACK
CollectOccluder(HWND Window, LPARAM Param)
{
    OccluderScan *Scan = (OccluderScan *)Param;
    WCHAR Class[16];
    Occluder Entry;

    if (Window == Scan->Surface)
    {
        Scan->Below = TRUE;
        return TRUE;
    }
    if (!Scan->Below || Window == Scan->Shell || !IsWindowVisible(Window) || IsIconic(Window) ||
        (GetWindowLongPtrW(Window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ||
        (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"#32768")) || !GetWindowRect(Window, &Entry.Rect))
        return TRUE;
    Entry.Luma = Scan->ThemeDark || GetPropW(Window, L"LiberNT.Dwm.ImmersiveDarkMode") ? 0.17 : 0.95;
    Scan->List->push_back(Entry);
    return TRUE;
}

struct Backdrop
{
    Fit Mode;
    RECT Area;
    bool Dims;
    double Dim;
};

void
ReadBackdrop(HLNTSTYLE Style, const RECT *Screen, Backdrop &Target)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    Config Settings;

    InterlockedIncrement(&g_BackdropReads);
    Settings.LoadFile(Style->Root + L"\\plasmarc");
    Target.Mode = ReadFit();
    Target.Dims = Settings.Boolean("LiberNT:Glass", "wallpaper-dim", false);
    if (Target.Mode == Fit::Span)
    {
        SetRect(&Target.Area, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN));
        Target.Mode = Fit::Fill;
    }
    else if (GetMonitorInfoW(MonitorFromRect(Screen, MONITOR_DEFAULTTONEAREST), &Monitor))
    {
        Target.Area = Monitor.rcMonitor;
    }
    else
    {
        SetRect(&Target.Area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }
}

void
RefreshBackdrop(Backdrop &Target)
{
    RefreshGrid();
    Target.Dim = 0.0;
    if (Target.Dims)
        Target.Dim = floor((std::min)(0.5, (std::max)(0.0, (g_Grid.Overall - 0.32) * 0.9)) * 1000.0 + 0.5) / 1000.0;
}

ULONG
SampleBackdrop(const Backdrop &Target, const RECT *Screen, const std::vector<Occluder> &Occluders)
{
    LONG Width = Screen->right - Screen->left, Height = Screen->bottom - Screen->top;
    LONG Columns = SampleCount(Width), Rows = SampleCount(Height);
    double ScreenWidth = (std::max)(1L, Target.Area.right - Target.Area.left);
    double ScreenHeight = (std::max)(1L, Target.Area.bottom - Target.Area.top);
    double Sum = 0.0;

    for (LONG Row = 0; Row < Rows; Row++)
    {
        double Y = Screen->top + (Row + 0.5) / Rows * Height;

        for (LONG Column = 0; Column < Columns; Column++)
        {
            double X = Screen->left + (Column + 0.5) / Columns * Width, Sample = -1.0;

            for (const Occluder &Entry : Occluders)
            {
                if (X >= Entry.Rect.left && X <= Entry.Rect.right && Y >= Entry.Rect.top && Y <= Entry.Rect.bottom)
                {
                    Sample = Entry.Luma;
                    break;
                }
            }
            Sum += Sample >= 0.0 ? Sample
                                 : SampleGrid(Target.Mode, X - Target.Area.left, Y - Target.Area.top, ScreenWidth,
                                              ScreenHeight, Target.Dim);
        }
    }
    return (ULONG)floor(Sum / (Columns * Rows) * 50.0 + 0.5) * 20;
}

/* Spec wallpaperSync R(): the backdrop luminance of a surface over the wallpaper and the app windows below it */
HRESULT
BackdropLuma(HLNTSTYLE Style, const RECT *Screen, const std::vector<Occluder> &Occluders, PULONG Luma)
{
    Backdrop Target;

    if (!Style || !Screen || !Luma)
        return E_INVALIDARG;
    *Luma = 500;
    if (Screen->right - Screen->left < 2 || Screen->bottom - Screen->top < 2)
        return E_INVALIDARG;
    ReadBackdrop(Style, Screen, Target);
    GridLock Lock;

    RefreshBackdrop(Target);
    *Luma = SampleBackdrop(Target, Screen, Occluders);
    return S_OK;
}

}

void
LntTheme::WallpaperLumaCells(HLNTSTYLE Style, const RECT *Screen, const std::vector<RECT> &Cells, std::vector<ULONG> &Luma)
{
    const std::vector<Occluder> None;
    Backdrop Target;

    Luma.assign(Cells.size(), 500);
    ReadBackdrop(Style, Screen, Target);
    GridLock Lock;

    RefreshBackdrop(Target);
    for (size_t Index = 0; Index < Cells.size(); Index++)
    {
        if (Cells[Index].right - Cells[Index].left >= 2 && Cells[Index].bottom - Cells[Index].top >= 2)
            Luma[Index] = SampleBackdrop(Target, &Cells[Index], None);
    }
}

extern "C" ULONG WINAPI
LntThemeGetBackdropReadCount(VOID)
{
    return (ULONG)g_BackdropReads;
}

extern "C" HRESULT WINAPI
LntThemeGetWallpaperLuma(HLNTSTYLE Style, const RECT *Screen, PULONG Luma)
{
    LNT_TRY
    return BackdropLuma(Style, Screen, std::vector<Occluder>(), Luma);
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeGetBackdropLuma(HLNTSTYLE Style, const RECT *Screen, HWND Surface, PULONG Luma)
{
    LNT_TRY
    std::vector<Occluder> Occluders;
    OccluderScan Scan = { Surface, GetShellWindow(), Surface == NULL, FALSE, &Occluders };
    COLORREF Tint;
    ULONG Alpha;

    if (!Style || !Screen || !Luma)
        return E_INVALIDARG;
    Scan.ThemeDark = LntThemeGetAdaptiveGlass(Style, L"dialogs/background", 0, &Tint, &Alpha) == S_OK &&
                     GetRValue(Tint) * 299 + GetGValue(Tint) * 587 + GetBValue(Tint) * 114 < 128000;
    EnumWindows(CollectOccluder, (LPARAM)&Scan);
    return BackdropLuma(Style, Screen, Occluders, Luma);
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeGetAdaptiveGlass(HLNTSTYLE Style, PCWSTR Image, ULONG Luma, COLORREF *Tint, PULONG Alpha)
{
    LNT_TRY
    static const char *const Keys[] = { "tint-l0", "tint-l1", "tint-a0", "tint-a1" };
    double Value[_countof(Keys)], Level, Thickness, Opacity;
    Config Settings;
    std::string Text;

    if (!Style || !Image || !Tint || !Alpha || Luma > 1000)
        return E_INVALIDARG;
    if (!Settings.LoadFile(Style->Root + L"\\plasmarc"))
        return S_FALSE;
    for (UINT Index = 0; Index < _countof(Keys); Index++)
    {
        if (!Settings.Lookup("LiberNT:Glass", Keys[Index], Text))
            return S_FALSE;
        Value[Index] = Settings.Number("LiberNT:Glass", Keys[Index], 0.0);
    }
    Level = Luma / 1000.0;
    Value[2] = Settings.Number("LiberNT:Glass", WideToUtf8(Image) + "-a0", Value[2]);
    Value[3] = Settings.Number("LiberNT:Glass", WideToUtf8(Image) + "-a1", Value[3]);
    Thickness = Settings.Number("LiberNT:Glass", WideToUtf8(Image) + "-k", 1.0);
    Opacity = (std::min)(0.97, (std::max)(0.0, (Value[2] + (Value[3] - Value[2]) * Level) * Thickness));
    {
        AccentShift Shift;

        LoadAccentShift(Settings, Shift);
        *Tint = OklchToRgb(Value[0] + (Value[1] - Value[0]) * Level, Settings.Number("LiberNT:Glass", "tint-chroma", 0.0),
                           ShiftHue(Shift, Settings.Number("LiberNT:Glass", "tint-hue", 0.0)));
        int R = GetRValue(*Tint), G = GetGValue(*Tint), B = GetBValue(*Tint);

        if (TintSurface(R, G, B))
            *Tint = RGB(R, G, B);
    }
    *Alpha = (ULONG)floor(Opacity * 255.0 + 0.5);
    return S_OK;
    LNT_CATCH
}

static bool
WallpaperAccentColors(COLORREF *Accent, COLORREF *Dark)
{
    struct Bucket
    {
        int Count;
        double Chroma, X, Y;
    } Buckets[24] = {};
    const double Pi = 3.14159265358979323846;
    WCHAR Path[MAX_PATH] = L"";
    double SumX = 0.0, SumY = 0.0, Best = -1.0, Hue = 0.0, Chroma = 0.0, Lch[3];
    int Total = 0, Rgb[3];
    bool Found = false;
    auto Add = [&](int R, int G, int B)
    {
        double Value[3], Angle;
        Bucket *Target;

        RgbToOklch(R, G, B, Value);
        Angle = Value[2] * Pi / 180.0;
        Total++;
        SumX += cos(Angle) * Value[1];
        SumY += sin(Angle) * Value[1];
        if (Value[1] < 0.035 || Value[0] < 0.18 || Value[0] > 0.96)
            return;
        Target = &Buckets[(int)(Value[2] / 15.0) % 24];
        Target->Count++;
        Target->Chroma += Value[1];
        Target->X += cos(Angle) * Value[1];
        Target->Y += sin(Angle) * Value[1];
    };

    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Path), Path, 0);
    if (Path[0])
    {
        ComRef<IWICImagingFactory> Factory;
        ComRef<IWICBitmapDecoder> Decoder;
        ComRef<IWICBitmapFrameDecode> Frame;
        std::vector<BYTE> Pixels;
        UINT Width = 0, Height = 0, Rows;

        Factory.Pointer = CreateFactory();
        if (!Factory.Pointer ||
            FAILED(Factory.Pointer->CreateDecoderFromFilename(Path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                              &Decoder.Pointer)) ||
            FAILED(Decoder.Pointer->GetFrame(0, &Frame.Pointer)) || FAILED(Frame.Pointer->GetSize(&Width, &Height)) ||
            !Width || !Height)
            return false;
        Rows = (UINT)(std::max)(1L, lround(96.0 * Height / Width));
        if (!ScalePixels(Factory.Pointer, Frame.Pointer, 96, Rows, Pixels))
            return false;
        for (size_t Index = 0; Index < (size_t)96 * Rows; Index++)
            Add(Pixels[Index * 4 + 2], Pixels[Index * 4 + 1], Pixels[Index * 4]);
    }
    else
    {
        COLORREF Solid = GetSysColor(COLOR_DESKTOP);

        for (int Index = 0; Index < 96 * 60; Index++)
            Add(GetRValue(Solid), GetGValue(Solid), GetBValue(Solid));
    }
    if (!Total)
        return false;
    for (const Bucket &Candidate : Buckets)
    {
        double Score;

        if (Candidate.Count * 1000 <= Total * 12)
            continue;
        Score = pow((double)Candidate.Count / Total, 0.6) * (Candidate.Chroma / Candidate.Count);
        if (Score > Best)
        {
            Best = Score;
            Hue = fmod(atan2(Candidate.Y, Candidate.X) * 180.0 / Pi + 360.0, 360.0);
            Chroma = Candidate.Chroma / Candidate.Count;
            Found = true;
        }
    }
    if (Found)
    {
        double Distance = fabs(fmod(Hue - 95.0 + 540.0, 360.0) - 180.0);

        Lch[0] = round((0.56 + 0.12 * (std::max)(0.0, 1.0 - Distance / 55.0)) * 1000.0) / 1000.0;
        Lch[1] = round((std::min)(0.19, (std::max)(0.085, Chroma * 1.35)) * 1000.0) / 1000.0;
        Lch[2] = round(Hue);
    }
    else
    {
        Lch[0] = 0.5;
        Lch[1] = 0.03;
        Lch[2] = (SumX == 0.0 && SumY == 0.0) ? 260.0 : round(fmod(atan2(SumY, SumX) * 180.0 / Pi + 360.0, 360.0));
    }
    OklchToRgb(Lch, Rgb);
    *Accent = RGB(Rgb[0], Rgb[1], Rgb[2]);
    Lch[0] = 0.78;
    Lch[1] *= 0.72;
    OklchToRgb(Lch, Rgb);
    *Dark = RGB(Rgb[0], Rgb[1], Rgb[2]);
    return true;
}

extern "C" HRESULT WINAPI
LntThemeGetWallpaperAccent(COLORREF *Accent, COLORREF *Dark)
{
    LNT_TRY
    if (!Accent || !Dark)
        return E_INVALIDARG;
    return WallpaperAccentColors(Accent, Dark) ? S_OK : E_FAIL;
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeRefreshWallpaperAccent(VOID)
{
    LNT_TRY
    static const UINT Mix[] = { 70, 45, 20, 0, 15, 45, 70 };
    static const WCHAR AccentKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";
    WCHAR Mode[32] = L"";
    DWORD Size = sizeof(Mode);
    BYTE Palette[32] = {}, Current[32];
    COLORREF Accent, Dark;
    std::wstring Global;
    LNT_SHELL_COLORS Colors = {};

    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, L"AccentMode", RRF_RT_REG_SZ, NULL, Mode, &Size) != ERROR_SUCCESS ||
        lstrcmpiW(Mode, L"wallpaper") || !WallpaperAccentColors(&Accent, &Dark))
        return S_FALSE;
    for (UINT Index = 0; Index < 8; Index++)
    {
        COLORREF Color = Index == 1 ? Dark : Accent;

        if (Index != 1 && Index < 3)
            Color = RGB((GetRValue(Color) * (100 - Mix[Index]) + 255 * Mix[Index] + 50) / 100,
                        (GetGValue(Color) * (100 - Mix[Index]) + 255 * Mix[Index] + 50) / 100,
                        (GetBValue(Color) * (100 - Mix[Index]) + 255 * Mix[Index] + 50) / 100);
        else if (Index > 3 && Index < 7)
            Color = RGB((GetRValue(Color) * (100 - Mix[Index]) + 50) / 100, (GetGValue(Color) * (100 - Mix[Index]) + 50) / 100,
                        (GetBValue(Color) * (100 - Mix[Index]) + 50) / 100);
        Palette[Index * 4] = GetRValue(Color);
        Palette[Index * 4 + 1] = GetGValue(Color);
        Palette[Index * 4 + 2] = GetBValue(Color);
    }
    Size = sizeof(Current);
    if (RegGetValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Current, &Size) ==
            ERROR_SUCCESS && Size == sizeof(Current) && !memcmp(Current, Palette, sizeof(Palette)))
        return S_FALSE;
    if (RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, Palette, sizeof(Palette)) !=
        ERROR_SUCCESS)
        return E_FAIL;
    if (ReadSelection(LNT_THEME_VALUE_GLOBAL, Global) && !Global.empty() && LntThemeGetShellColors(&Colors) == S_OK &&
        Colors.AccentFromSystem)
        LntThemeApplyGlobalTheme(Global.c_str());
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 2000, NULL);
    return S_OK;
    LNT_CATCH
}
