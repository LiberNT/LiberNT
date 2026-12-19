/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exported functions of the theme engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <cmath>
#include <new>

using namespace LntTheme;

#define LNT_TRY try {
#define LNT_CATCH } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; } catch (...) { return E_FAIL; }

extern "C" BOOL WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}

extern "C" HRESULT WINAPI
LntThemeLoadColorScheme(PCWSTR Path, HLNTCOLORS *Colors)
{
    LNT_TRY
    Config Source;

    if (!Colors)
        return E_INVALIDARG;
    *Colors = NULL;
    if (Path && !Source.LoadFile(Path))
        return HRESULT_FROM_WIN32(GetLastError() ? GetLastError() : ERROR_FILE_NOT_FOUND);
    {
        AccentShift Shift;

        if (LoadAccentShift(Source, Shift))
            ShiftConfigColors(Shift, Source);
    }
    *Colors = CreateColorScheme(Source);
    return S_OK;
    LNT_CATCH
}

extern "C" VOID WINAPI
LntThemeCloseColorScheme(HLNTCOLORS Colors)
{
    delete Colors;
}

extern "C" HRESULT WINAPI
LntThemeGetSchemeColor(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_COLOR_STATE State, LNT_COLOR_ROLE Role,
                       COLORREF *Color)
{
    if (!Colors || !Color || (UINT)Set >= LntColorSetCount || (UINT)State >= LntColorStateCount ||
        (UINT)Role >= LntColorRoleCount)
        return E_INVALIDARG;
    *Color = ToColorRef(SchemeColor(Colors, Set, State, Role));
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetShadeColor(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_SHADE_ROLE Role, COLORREF *Color)
{
    if (!Colors || !Color || (UINT)Set >= LntColorSetCount || (UINT)Role >= LntShadeRoleCount)
        return E_INVALIDARG;
    *Color = ToColorRef(
        SchemeShade(Colors, SchemeColor(Colors, Set, LntColorStateActive, LntBackgroundNormal), Role));
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetWmColor(HLNTCOLORS Colors, LNT_WM_COLOR Which, COLORREF *Color)
{
    if (!Colors || !Color || (UINT)Which >= LntWmColorCount)
        return E_INVALIDARG;
    *Color = ToColorRef(Colors->Wm[Which]);
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetSysColors(HLNTCOLORS Colors, COLORREF *SysColors, UINT Count)
{
    if (!Colors || !SysColors || Count > COLOR_MENUBAR + 1)
        return E_INVALIDARG;
    const Color *View = Colors->Sets[LntColorStateActive][LntColorSetView].Roles;
    const Color *Window = Colors->Sets[LntColorStateActive][LntColorSetWindow].Roles;
    const Color *Button = Colors->Sets[LntColorStateActive][LntColorSetButton].Roles;
    const Color *Selection = Colors->Sets[LntColorStateActive][LntColorSetSelection].Roles;
    const Color *Tooltip = Colors->Sets[LntColorStateActive][LntColorSetTooltip].Roles;
    const Color *Complementary = Colors->Sets[LntColorStateActive][LntColorSetComplementary].Roles;
    const Color *Disabled = Colors->Sets[LntColorStateDisabled][LntColorSetWindow].Roles;
    const Color &Face = Window[LntBackgroundNormal];
    Color Table[COLOR_MENUBAR + 1];

    Table[COLOR_SCROLLBAR] = Window[LntBackgroundAlternate];
    Table[COLOR_BACKGROUND] = Complementary[LntBackgroundNormal];
    Table[COLOR_ACTIVECAPTION] = Colors->Wm[LntWmActiveBackground];
    Table[COLOR_INACTIVECAPTION] = Colors->Wm[LntWmInactiveBackground];
    Table[COLOR_MENU] = Window[LntBackgroundNormal];
    Table[COLOR_WINDOW] = View[LntBackgroundNormal];
    Table[COLOR_WINDOWFRAME] = Mix(Face, Window[LntForegroundNormal], Colors->FrameContrast);
    Table[COLOR_MENUTEXT] = Window[LntForegroundNormal];
    Table[COLOR_WINDOWTEXT] = View[LntForegroundNormal];
    Table[COLOR_CAPTIONTEXT] = Colors->Wm[LntWmActiveForeground];
    Table[COLOR_ACTIVEBORDER] = Face;
    Table[COLOR_INACTIVEBORDER] = Face;
    Table[COLOR_APPWORKSPACE] = Window[LntBackgroundAlternate];
    Table[COLOR_HIGHLIGHT] = Selection[LntBackgroundNormal];
    Table[COLOR_HIGHLIGHTTEXT] = Selection[LntForegroundNormal];
    Table[COLOR_BTNFACE] = Face;
    Table[COLOR_BTNSHADOW] = SchemeShade(Colors, Face, LntShadeDark);
    Table[COLOR_GRAYTEXT] = Disabled[LntForegroundNormal];
    Table[COLOR_BTNTEXT] = Button[LntForegroundNormal];
    Table[COLOR_INACTIVECAPTIONTEXT] = Colors->Wm[LntWmInactiveForeground];
    Table[COLOR_BTNHIGHLIGHT] = SchemeShade(Colors, Face, LntShadeLight);
    Table[COLOR_3DDKSHADOW] = SchemeShade(Colors, Face, LntShadeShadow);
    Table[COLOR_3DLIGHT] = SchemeShade(Colors, Face, LntShadeMidlight);
    Table[COLOR_INFOTEXT] = Tooltip[LntForegroundNormal];
    Table[COLOR_INFOBK] = Tooltip[LntBackgroundNormal];
    Table[25] = Face;
    Table[COLOR_HOTLIGHT] = View[LntForegroundLink];
    Table[COLOR_GRADIENTACTIVECAPTION] = Colors->Wm[LntWmActiveBlend];
    Table[COLOR_GRADIENTINACTIVECAPTION] = Colors->Wm[LntWmInactiveBlend];
    Table[COLOR_MENUHILIGHT] = Selection[LntBackgroundNormal];
    Table[COLOR_MENUBAR] = Window[LntBackgroundNormal];
    for (UINT i = 0; i < Count; i++)
        SysColors[i] = ToColorRef(Table[i]);
    if (Colors->MenuBackground && Count > COLOR_MENU)
        SysColors[COLOR_MENU] = Colors->MenuBackground & 0x00FFFFFFu;
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetSchemeName(HLNTCOLORS Colors, PWSTR Name, UINT Length)
{
    LNT_TRY
    std::wstring Wide;

    if (!Colors || !Name || !Length)
        return E_INVALIDARG;
    Wide = Utf8ToWide(Colors->Name);
    if (Wide.size() + 1 > Length)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    wcscpy(Name, Wide.c_str());
    return S_OK;
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeOpenStyle(PCWSTR Path, HLNTCOLORS Colors, DWORD Flags, HLNTSTYLE *Style)
{
    LNT_TRY
    std::unique_ptr<_LNT_STYLE> Result(new _LNT_STYLE());
    DWORD Attributes;
    Config Own;

    if (!Path || !Style || (Flags & ~LNT_STYLE_TRANSLUCENT))
        return E_INVALIDARG;
    *Style = NULL;
    Attributes = GetFileAttributesW(Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
        return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    Result->Root = Path;
    while (!Result->Root.empty() && (Result->Root.back() == L'\\' || Result->Root.back() == L'/'))
        Result->Root.pop_back();
    Result->Flags = Flags;
    Result->OwnColors = NULL;
    if (Own.LoadFile(Result->Root + L"\\colors"))
        Result->OwnColors = CreateColorScheme(Own);
    else if (!Colors)
        Result->OwnColors = CreateColorScheme(Own);
    Result->Colors = Result->OwnColors ? Result->OwnColors : Colors;
    /* TODO: fall back to the default style for the images a style does not ship */
    *Style = Result.release();
    return S_OK;
    LNT_CATCH
}

extern "C" VOID WINAPI
LntThemeCloseStyle(HLNTSTYLE Style)
{
    if (!Style)
        return;
    delete Style->OwnColors;
    delete Style;
}

extern "C" HLNTCOLORS WINAPI
LntThemeGetStyleColors(HLNTSTYLE Style)
{
    return Style ? Style->Colors : NULL;
}

extern "C" HRESULT WINAPI
LntThemeGetStyleBlurBehind(HLNTSTYLE Style)
{
    Config Settings;

    if (!Style)
        return E_INVALIDARG;
    if (!Settings.LoadFile(Style->Root + L"\\plasmarc"))
        Settings.LoadFile(Style->Root + L"\\metadata.desktop");
    return Settings.Boolean("BlurBehindEffect", "enabled", true) ? S_OK : S_FALSE;
}

extern "C" HRESULT WINAPI
LntThemeGetStyleGlass(HLNTSTYLE Style, PCWSTR Image, PULONG Blur96, PULONG Saturation)
{
    Config Settings;
    std::string Value;
    double Blur, Factor;

    if (!Style || !Image || !Blur96 || !Saturation)
        return E_INVALIDARG;
    *Blur96 = 0;
    *Saturation = 100;
    if (!Settings.LoadFile(Style->Root + L"\\plasmarc") ||
        !Settings.Lookup("LiberNT:Glass", WideToUtf8(Image), Value))
        return S_FALSE;
    Blur = Settings.Number("LiberNT:Glass", WideToUtf8(Image), -1.0);
    Factor = Settings.Number("LiberNT:Glass", "saturation", 1.0);
    if (!(Blur >= 0.0 && Blur <= 1024.0) || !(Factor >= 0.0 && Factor <= 10.0))
        return S_FALSE;
    *Blur96 = (ULONG)lround(Blur);
    *Saturation = (ULONG)lround(Factor * 100.0);
    return S_OK;
}

/* A style may mark each open window of a task with its own running dot, up to its count; one dot otherwise */
extern "C" HRESULT WINAPI
LntThemeGetStyleRunningDots(HLNTSTYLE Style, PULONG Count)
{
    Config Settings;
    double Value;

    if (!Style || !Count)
        return E_INVALIDARG;
    *Count = 1;
    if (!Settings.LoadFile(Style->Root + L"\\plasmarc"))
        return S_OK;
    Value = Settings.Number("LiberNT:Tasks", "running-dots", 1.0);
    if (Value >= 1.0 && Value <= 8.0)
        *Count = (ULONG)Value;
    return S_OK;
}

static HRESULT
CheckFrameArgs(HLNTSTYLE Style, PCWSTR Image, LNT_COLOR_SET Set, LNT_SVG_STATUS Status)
{
    if (!Style || !Image || (UINT)Set >= LntColorSetCount || (UINT)Status > LntSvgStatusInactive)
        return E_INVALIDARG;
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeHasFrame(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix)
{
    LNT_TRY
    std::shared_ptr<SvgImage> Svg;
    std::string Requested = Prefix ? WideToUtf8(Prefix) : std::string();

    if (FAILED(CheckFrameArgs(Style, Image, LntColorSetWindow, LntSvgStatusNormal)))
        return E_INVALIDARG;
    Svg = StyleImage(Style, Image, LntColorSetWindow, LntSvgStatusNormal);
    if (!Svg)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    if (Requested.empty())
        return Svg->HasElement("center") ? S_OK : S_FALSE;
    return Svg->HasElement(Requested + "-center") ? S_OK : S_FALSE;
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeGetFrameMargins(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, DWORD Borders, UINT Dpi,
                        PLNT_FRAME_MARGINS Margins)
{
    LNT_TRY
    std::shared_ptr<SvgImage> Svg;

    if (FAILED(CheckFrameArgs(Style, Image, LntColorSetWindow, LntSvgStatusNormal)) || !Margins || !Dpi ||
        (Borders & ~LNT_FRAME_BORDER_ALL))
        return E_INVALIDARG;
    Svg = StyleImage(Style, Image, LntColorSetWindow, LntSvgStatusNormal);
    if (!Svg)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    FrameMargins(*Svg, Prefix ? WideToUtf8(Prefix) : std::string(), Borders, Dpi / 96.0, *Margins);
    return S_OK;
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeGetFrameInsets(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, UINT Dpi, PLNT_FRAME_MARGINS Insets)
{
    LNT_TRY
    std::shared_ptr<SvgImage> Svg;

    if (FAILED(CheckFrameArgs(Style, Image, LntColorSetWindow, LntSvgStatusNormal)) || !Insets || !Dpi)
        return E_INVALIDARG;
    Svg = StyleImage(Style, Image, LntColorSetWindow, LntSvgStatusNormal);
    if (!Svg)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    FrameInsets(*Svg, Prefix ? WideToUtf8(Prefix) : std::string(), Dpi / 96.0, *Insets);
    return S_OK;
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeGetElementSize(HLNTSTYLE Style, PCWSTR Image, PCWSTR Element, UINT Dpi, SIZE *Size)
{
    LNT_TRY
    std::shared_ptr<SvgImage> Svg;
    Box Bounds;

    if (FAILED(CheckFrameArgs(Style, Image, LntColorSetWindow, LntSvgStatusNormal)) || !Element || !Size || !Dpi)
        return E_INVALIDARG;
    Svg = StyleImage(Style, Image, LntColorSetWindow, LntSvgStatusNormal);
    if (!Svg)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    if (!Svg->ElementBox(WideToUtf8(Element), Bounds))
        return S_FALSE;
    Size->cx = (LONG)floor(Bounds.Width * Dpi / 96.0 + 0.5);
    Size->cy = (LONG)floor(Bounds.Height * Dpi / 96.0 + 0.5);
    return S_OK;
    LNT_CATCH
}

static HRESULT
RenderToPixels(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, DWORD Borders, INT Width, INT Height, UINT Dpi,
               LNT_COLOR_SET Set, LNT_SVG_STATUS Status, Pixels &Result)
{
    std::shared_ptr<SvgImage> Svg;

    if (FAILED(CheckFrameArgs(Style, Image, Set, Status)) || Width <= 0 || Height <= 0 || Width > 16384 ||
        Height > 16384 || !Dpi || (Borders & ~LNT_FRAME_BORDER_ALL))
        return E_INVALIDARG;
    Svg = StyleImage(Style, Image, Set, Status);
    if (!Svg)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    RenderFrame(*Svg, Prefix ? WideToUtf8(Prefix) : std::string(), Borders, Width, Height, Dpi / 96.0, Result);
    return S_OK;
}

HBITMAP
LntTheme::CreatePremultipliedBitmap(const Pixels &Source)
{
    BITMAPINFO Info = {};
    PVOID Bits = NULL;
    HBITMAP Bitmap;

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Source.Width;
    Info.bmiHeader.biHeight = -Source.Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    if (Bitmap && Bits)
        memcpy(Bits, Source.Data.data(), Source.Data.size() * sizeof(UINT32));
    return Bitmap;
}

extern "C" HRESULT WINAPI
LntThemeRenderFrame(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, DWORD Borders, INT Width, INT Height, UINT Dpi,
                    LNT_COLOR_SET Set, LNT_SVG_STATUS Status, HBITMAP *Bitmap)
{
    LNT_TRY
    Pixels Result = {};
    HRESULT Status2;

    if (!Bitmap)
        return E_INVALIDARG;
    *Bitmap = NULL;
    Status2 = RenderToPixels(Style, Image, Prefix, Borders, Width, Height, Dpi, Set, Status, Result);
    if (FAILED(Status2))
        return Status2;
    *Bitmap = CreatePremultipliedBitmap(Result);
    return *Bitmap ? S_OK : E_OUTOFMEMORY;
    LNT_CATCH
}

BOOL
LntTheme::BlendPixels(HDC Dc, INT X, INT Y, const Pixels &Source)
{
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HBITMAP Bitmap = CreatePremultipliedBitmap(Source), Old;
    HDC Memory;
    BOOL Ok;

    if (!Bitmap)
        return FALSE;
    Memory = CreateCompatibleDC(Dc);
    if (!Memory)
    {
        DeleteObject(Bitmap);
        return FALSE;
    }
    Old = (HBITMAP)SelectObject(Memory, Bitmap);
    Ok = GdiAlphaBlend(Dc, X, Y, Source.Width, Source.Height, Memory, 0, 0, Source.Width, Source.Height, Blend);
    SelectObject(Memory, Old);
    DeleteDC(Memory);
    DeleteObject(Bitmap);
    return Ok;
}

extern "C" HRESULT WINAPI
LntThemeDrawFrame(HLNTSTYLE Style, HDC Dc, const RECT *Rect, PCWSTR Image, PCWSTR Prefix, DWORD Borders, UINT Dpi,
                  LNT_COLOR_SET Set, LNT_SVG_STATUS Status)
{
    LNT_TRY
    Pixels Result = {};
    HRESULT Status2;

    if (!Dc || !Rect)
        return E_INVALIDARG;
    Status2 = RenderToPixels(Style, Image, Prefix, Borders, Rect->right - Rect->left, Rect->bottom - Rect->top, Dpi,
                             Set, Status, Result);
    if (FAILED(Status2))
        return Status2;
    return BlendPixels(Dc, Rect->left, Rect->top, Result) ? S_OK : E_FAIL;
    LNT_CATCH
}

extern "C" HRESULT WINAPI
LntThemeDrawElement(HLNTSTYLE Style, HDC Dc, const RECT *Rect, PCWSTR Image, PCWSTR Element, LNT_COLOR_SET Set,
                    LNT_SVG_STATUS Status)
{
    LNT_TRY
    std::shared_ptr<SvgImage> Svg;
    std::string Id;
    Pixels Result = {};
    INT Width, Height;

    if (FAILED(CheckFrameArgs(Style, Image, Set, Status)) || !Dc || !Rect || !Element)
        return E_INVALIDARG;
    Width = Rect->right - Rect->left;
    Height = Rect->bottom - Rect->top;
    if (Width <= 0 || Height <= 0 || Width > 16384 || Height > 16384)
        return E_INVALIDARG;
    Svg = StyleImage(Style, Image, Set, Status);
    if (!Svg)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    Id = Svg->FitElement(WideToUtf8(Element), Width, Height);
    if (!Svg->HasElement(Id))
        return S_FALSE;
    Result.Resize(Width, Height);
    Svg->RenderElement(Id, Result, 0.0, 0.0, Width, Height);
    return BlendPixels(Dc, Rect->left, Rect->top, Result) ? S_OK : E_FAIL;
    LNT_CATCH
}
