/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window frames drawn from a KDE Aurorae decoration theme
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <uxtheme.h>
#include <vssym32.h>

#include <algorithm>
#include <cmath>

namespace LntTheme
{

#define AURORAE_DEFAULT_BLUR 20.0

struct AuroraeDecoration
{
    HLNTCOLORS Colors;
    HLNTSTYLE Style;
    COLORREF Text[2];
    double TitleEdgeTop;
    double TitleEdgeBottom;
    double TitleEdgeRight;
    double TitleEdgeLeft;
    double TitleBorderLeft;
    double TitleHeight;
    double ButtonWidth;
    double ButtonWidthMenu;
    double ButtonWidthMinimize;
    double ButtonWidthMaximize;
    double ButtonWidthClose;
    double ButtonHeight;
    double ButtonSpacing;
    double ButtonMarginTop;
    double Padding[4];
    int TitleAlignment;
    bool Glass;
    double GlassBlur;
    double GlassSaturation;
    bool GlassTinted;
    COLORREF GlassTint;
    double GlassOpacity;
    COLORREF GlassGlow;
    COLORREF GlassInactiveGlow;
    double GlassInactiveSaturation;
    double GlassInactiveBlur;
    double ChromeBarHeight;
    double ChromeButtonHeight;
};

static int
Scaled(double Value, UINT Dpi)
{
    return (int)std::lround(Value * Dpi / 96.0);
}

AuroraeDecoration *
OpenAurorae(const std::wstring &Name)
{
    std::unique_ptr<AuroraeDecoration> Result;
    std::wstring Path;
    Config Rc;
    Color Value;

    if (Name.empty() || !FindDirectory(L"aurorae\\themes\\" + Name, Path) || !FileExists(Path + L"\\decoration.svg") ||
        !Rc.LoadFile(Path + L"\\" + Name + L"rc"))
        return NULL;
    {
        AccentShift Shift;

        if (LoadAccentShift(Rc, Shift))
            ShiftConfigColors(Shift, Rc);
    }
    Result.reset(new AuroraeDecoration());
    Result->Colors = NULL;
    Result->Style = NULL;
    if (LntThemeLoadActiveColorScheme(&Result->Colors) != S_OK)
        Result->Colors = NULL;
    if (LntThemeOpenStyle(Path.c_str(), Result->Colors, 0, &Result->Style) != S_OK)
    {
        LntThemeCloseColorScheme(Result->Colors);
        return NULL;
    }
    Result->Text[0] = Rc.ColorValue("General", "ActiveTextColor", Value) ? ToColorRef(Value) : RGB(0, 0, 0);
    Result->Text[1] = Rc.ColorValue("General", "InactiveTextColor", Value) ? ToColorRef(Value) : RGB(0, 0, 0);
    {
        std::string Alignment = Rc.String("General", "TitleAlignment", "Left");

        for (auto &Ch : Alignment)
            Ch = (char)tolower((unsigned char)Ch);
        Result->TitleAlignment = Alignment == "left" ? CA_LEFT : Alignment == "center" ? CA_CENTER : CA_RIGHT;
    }
    Result->TitleEdgeTop = Rc.Number("Layout", "TitleEdgeTop", 5);
    Result->TitleEdgeBottom = Rc.Number("Layout", "TitleEdgeBottom", 5);
    Result->TitleEdgeRight = Rc.Number("Layout", "TitleEdgeRight", 5);
    Result->TitleEdgeLeft = Rc.Number("Layout", "TitleEdgeLeft", 5);
    Result->TitleBorderLeft = Rc.Number("Layout", "TitleBorderLeft", 5);
    Result->TitleHeight = Rc.Number("Layout", "TitleHeight", 20);
    Result->ButtonWidth = Rc.Number("Layout", "ButtonWidth", 20);
    Result->ButtonWidthMenu = Rc.Number("Layout", "ButtonWidthMenu", Result->ButtonWidth);
    Result->ButtonWidthMinimize = Rc.Number("Layout", "ButtonWidthMinimize", Result->ButtonWidth);
    Result->ButtonWidthMaximize = Rc.Number("Layout", "ButtonWidthMaximizeRestore", Result->ButtonWidth);
    Result->ButtonWidthClose = Rc.Number("Layout", "ButtonWidthClose", Result->ButtonWidth);
    Result->ButtonHeight = Rc.Number("Layout", "ButtonHeight", 20);
    Result->ButtonSpacing = Rc.Number("Layout", "ButtonSpacing", 5);
    Result->ButtonMarginTop = Rc.Number("Layout", "ButtonMarginTop", 0);
    Result->Padding[0] = Rc.Number("Layout", "PaddingLeft", 0);
    Result->Padding[1] = Rc.Number("Layout", "PaddingTop", 0);
    Result->Padding[2] = Rc.Number("Layout", "PaddingRight", 0);
    Result->Padding[3] = Rc.Number("Layout", "PaddingBottom", 0);
    {
        std::string Value;
        Color Tint;

        Result->Glass = Rc.Lookup("LiberNT:Glass", "blur", Value);
        Result->GlassBlur = Rc.Number("LiberNT:Glass", "blur", Result->Glass ? 0 : AURORAE_DEFAULT_BLUR);
        Result->GlassSaturation = Rc.Number("LiberNT:Glass", "saturation", 1.0);
        Result->GlassTinted = Rc.ColorValue("LiberNT:Glass", "tint", Tint);
        Result->GlassTint = Result->GlassTinted ? ToColorRef(Tint) : 0;
        Result->GlassGlow = Rc.ColorValue("LiberNT:Glass", "glow", Tint) ? ToColorRef(Tint) : 0;
        Result->GlassInactiveGlow = Rc.ColorValue("LiberNT:Glass", "inactiveGlow", Tint) ? ToColorRef(Tint) : Result->GlassGlow;
        Result->GlassInactiveSaturation = Rc.Number("LiberNT:Glass", "inactiveSaturation", Result->GlassSaturation);
        Result->GlassInactiveBlur = Rc.Number("LiberNT:Glass", "inactiveBlur", Result->GlassBlur);
        Result->GlassOpacity = Rc.Number("LiberNT:Glass", "opacity", -1.0);
    }
    Result->ChromeBarHeight = Rc.Number("LiberNT:ChromeBar", "BarHeight", 0);
    Result->ChromeButtonHeight = Rc.Number("LiberNT:ChromeBar", "ButtonHeight", 0);
    return Result.release();
}

VOID
CloseAurorae(AuroraeDecoration *Decoration)
{
    if (!Decoration)
        return;
    LntThemeCloseStyle(Decoration->Style);
    LntThemeCloseColorScheme(Decoration->Colors);
    delete Decoration;
}

HRESULT
AuroraeCaptionMetrics(AuroraeDecoration *Decoration, UINT Dpi, PLNT_CAPTION_METRICS Metrics)
{
    int Top = Scaled(Decoration->TitleEdgeTop, Dpi), Bottom = Scaled(Decoration->TitleEdgeBottom, Dpi);
    int ButtonHeight = Scaled(Decoration->ButtonHeight, Dpi), Margin = Scaled(Decoration->ButtonMarginTop, Dpi);
    int Title = (std::max)(Scaled(Decoration->TitleHeight, Dpi), ButtonHeight + Margin) + Top + Bottom;

    Metrics->ButtonSize = ButtonHeight;
    Metrics->ButtonWidth = Scaled(Decoration->ButtonWidth, Dpi);
    Metrics->ButtonSpacing = Scaled(Decoration->ButtonSpacing, Dpi);
    Metrics->SideMargin = Scaled(Decoration->TitleEdgeRight, Dpi);
    Metrics->TitleMargin = Scaled(Decoration->TitleEdgeLeft, Dpi) + Scaled(Decoration->TitleBorderLeft, Dpi);
    Metrics->TitleAlignment = Decoration->TitleAlignment;
    Metrics->IconLeft = Scaled(Decoration->TitleEdgeLeft, Dpi);
    Metrics->IconWidth = Scaled(Decoration->ButtonWidthMenu, Dpi);
    Metrics->IconGap = Scaled(Decoration->TitleBorderLeft, Dpi);
    Metrics->TopMargin = Top + Margin;
    Metrics->BottomMargin = Title - Metrics->TopMargin - ButtonHeight;
    /* FIXME: the BorderSize of kwinrc is not read; the frame behaves as NoSides */
    Metrics->Border = 0;
    return S_OK;
}

INT
AuroraeCaptionButtonWidth(AuroraeDecoration *Decoration, int PartId, UINT Dpi)
{
    switch (PartId)
    {
        case WP_MINBUTTON:
            return Scaled(Decoration->ButtonWidthMinimize, Dpi);
        case WP_MAXBUTTON:
        case WP_RESTOREBUTTON:
            return Scaled(Decoration->ButtonWidthMaximize, Dpi);
        case WP_CLOSEBUTTON:
        case WP_SMALLCLOSEBUTTON:
            return Scaled(Decoration->ButtonWidthClose, Dpi);
        default:
            return Scaled(Decoration->ButtonWidth, Dpi);
    }
}

static bool
HasPrefix(AuroraeDecoration *Decoration, PCWSTR Image, PCWSTR Prefix)
{
    return LntThemeHasFrame(Decoration->Style, Image, Prefix) == S_OK;
}

HRESULT
AuroraeChromeBarMetrics(AuroraeDecoration *Decoration, UINT Dpi, PINT BarHeight, PINT ButtonSize)
{
    if (!(Decoration->ChromeBarHeight > 0.0 && Decoration->ChromeBarHeight <= 1024.0) ||
        !(Decoration->ChromeButtonHeight > 0.0 && Decoration->ChromeButtonHeight <= Decoration->ChromeBarHeight))
        return S_FALSE;
    *BarHeight = Scaled(Decoration->ChromeBarHeight, Dpi);
    *ButtonSize = Scaled(Decoration->ChromeButtonHeight, Dpi);
    return S_OK;
}

static PCWSTR
ChromePrefix(AuroraeDecoration *Decoration, PCWSTR Image, PCWSTR Prefix)
{
    static const PCWSTR Prefixes[][2] = { { L"active", L"chrome-active" },
                                          { L"hover", L"chrome-hover" },
                                          { L"pressed", L"chrome-pressed" },
                                          { L"inactive", L"chrome-inactive" },
                                          { L"hover-inactive", L"chrome-hover-inactive" },
                                          { L"pressed-inactive", L"chrome-pressed-inactive" },
                                          { L"deactivated", L"chrome-deactivated" },
                                          { L"deactivated-inactive", L"chrome-deactivated-inactive" } };

    for (const auto &Pair : Prefixes)
    {
        if (!wcscmp(Pair[0], Prefix))
            return HasPrefix(Decoration, Image, Pair[1]) ? Pair[1] : Prefix;
    }
    return Prefix;
}

static PCWSTR
DecorationPrefix(AuroraeDecoration *Decoration, bool Maximized, bool Inactive)
{
    PCWSTR Normal = L"decoration";
    PCWSTR Max = HasPrefix(Decoration, L"decoration", L"decoration-maximized") ? L"decoration-maximized" : Normal;

    if (!Inactive)
        return Maximized ? Max : Normal;
    if (Maximized)
        return HasPrefix(Decoration, L"decoration", L"decoration-maximized-inactive") ? L"decoration-maximized-inactive"
                                                                                      : Max;
    return HasPrefix(Decoration, L"decoration", L"decoration-inactive") ? L"decoration-inactive" : Normal;
}

static PCWSTR
ButtonPrefix(AuroraeDecoration *Decoration, PCWSTR Image, int StateId)
{
    bool Inactive = StateId > 4, Hot = (StateId - 1) % 4 == 1, Pressed = (StateId - 1) % 4 == 2,
         Disabled = (StateId - 1) % 4 == 3;

    if (!Inactive)
    {
        if (Pressed)
            return HasPrefix(Decoration, Image, L"pressed") ? L"pressed" : L"active";
        if (Hot && HasPrefix(Decoration, Image, L"hover"))
            return L"hover";
        if (Disabled && HasPrefix(Decoration, Image, L"deactivated"))
            return L"deactivated";
        return L"active";
    }
    if (Pressed)
    {
        if (HasPrefix(Decoration, Image, L"pressed-inactive"))
            return L"pressed-inactive";
        if (HasPrefix(Decoration, Image, L"pressed"))
            return L"pressed";
    }
    else
    {
        if (Hot && HasPrefix(Decoration, Image, L"hover-inactive"))
            return L"hover-inactive";
        if (Hot && HasPrefix(Decoration, Image, L"hover"))
            return L"hover";
        if (Disabled && HasPrefix(Decoration, Image, L"deactivated-inactive"))
            return L"deactivated-inactive";
        if (Disabled && HasPrefix(Decoration, Image, L"deactivated"))
            return L"deactivated";
    }
    return HasPrefix(Decoration, Image, L"inactive") ? L"inactive" : L"active";
}

static HRESULT
DrawClipped(AuroraeDecoration *Decoration, HDC Dc, const RECT &Frame, const RECT &Visible, const RECT *Clip,
            PCWSTR Image, PCWSTR Prefix, DWORD Borders, UINT Dpi)
{
    HRGN Old = CreateRectRgn(0, 0, 1, 1);
    int Had = Old ? GetClipRgn(Dc, Old) : -1;
    HRESULT Result;

    IntersectClipRect(Dc, Visible.left, Visible.top, Visible.right, Visible.bottom);
    if (Clip)
        IntersectClipRect(Dc, Clip->left, Clip->top, Clip->right, Clip->bottom);
    Result = LntThemeDrawFrame(Decoration->Style, Dc, &Frame, Image, Prefix, Borders, Dpi, LntColorSetWindow,
                               LntSvgStatusNormal);
    SelectClipRgn(Dc, Had == 1 ? Old : NULL);
    if (Old)
        DeleteObject(Old);
    return Result;
}

void
DrawButtonGlyph(AuroraeDecoration *Decoration, HDC Dc, const RECT &Rect, const RECT *Clip, PCWSTR Image, PCWSTR Prefix,
                UINT Dpi)
{
    std::shared_ptr<SvgImage> Svg = StyleImage(Decoration->Style, Image, LntColorSetWindow, LntSvgStatusNormal);
    INT Width = 0, Height = 0;
    std::string Id;
    RECT Target;
    HRGN Old;
    int Had;

    if (!Svg)
        return;
    Id = Svg->FitElementWithin(WideToUtf8(Prefix) + "-glyph",
                               (std::min)(MulDiv(16, Dpi, 96), (INT)(Rect.bottom - Rect.top)), Width, Height);
    if (Id.empty())
        return;
    Target.left = (Rect.left + Rect.right - Width) / 2;
    Target.top = (Rect.top + Rect.bottom - Height) / 2;
    Target.right = Target.left + Width;
    Target.bottom = Target.top + Height;
    Old = CreateRectRgn(0, 0, 1, 1);
    Had = Old ? GetClipRgn(Dc, Old) : -1;
    IntersectClipRect(Dc, Rect.left, Rect.top, Rect.right, Rect.bottom);
    if (Clip)
        IntersectClipRect(Dc, Clip->left, Clip->top, Clip->right, Clip->bottom);
    LntThemeDrawElement(Decoration->Style, Dc, &Target, Image, Utf8ToWide(Id).c_str(), LntColorSetWindow,
                        LntSvgStatusNormal);
    SelectClipRgn(Dc, Had == 1 ? Old : NULL);
    if (Old)
        DeleteObject(Old);
}

HRESULT
AuroraeDrawPart(AuroraeDecoration *Decoration, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect,
                const RECT *Clip)
{
    UINT Dpi = Part->Dpi ? Part->Dpi : 96;
    int Pad[4];
    RECT Frame = *Rect;
    PCWSTR Image;

    for (int i = 0; i < 4; i++)
        Pad[i] = Scaled(Decoration->Padding[i], Dpi);
    switch (Part->PartId)
    {
        case WP_CAPTION:
        case WP_SMALLCAPTION:
        case WP_MINCAPTION:
        case WP_SMALLMINCAPTION:
            Frame.left -= Pad[0];
            Frame.top -= Pad[1];
            Frame.right += Pad[2];
            return DrawClipped(Decoration, Dc, Frame, *Rect, Clip, L"decoration",
                               DecorationPrefix(Decoration, false, Part->StateId == 2 || Part->StateId == 3),
                               LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_RIGHT, Dpi);
        case WP_MAXCAPTION:
        case WP_SMALLMAXCAPTION:
            return DrawClipped(Decoration, Dc, Frame, *Rect, Clip, L"decoration",
                               DecorationPrefix(Decoration, true, Part->StateId == 2 || Part->StateId == 3), 0, Dpi);
        case WP_FRAMELEFT:
        case WP_SMALLFRAMELEFT:
            Frame.left -= Pad[0];
            return DrawClipped(Decoration, Dc, Frame, *Rect, Clip, L"decoration",
                               DecorationPrefix(Decoration, false, Part->StateId == FS_INACTIVE), LNT_FRAME_BORDER_LEFT,
                               Dpi);
        case WP_FRAMERIGHT:
        case WP_SMALLFRAMERIGHT:
            Frame.right += Pad[2];
            return DrawClipped(Decoration, Dc, Frame, *Rect, Clip, L"decoration",
                               DecorationPrefix(Decoration, false, Part->StateId == FS_INACTIVE),
                               LNT_FRAME_BORDER_RIGHT, Dpi);
        case WP_FRAMEBOTTOM:
        case WP_SMALLFRAMEBOTTOM:
            Frame.left -= Pad[0];
            Frame.right += Pad[2];
            Frame.bottom += Pad[3];
            return DrawClipped(Decoration, Dc, Frame, *Rect, Clip, L"decoration",
                               DecorationPrefix(Decoration, false, Part->StateId == FS_INACTIVE),
                               LNT_FRAME_BORDER_BOTTOM | LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_RIGHT, Dpi);
        case WP_CLOSEBUTTON:
        case WP_SMALLCLOSEBUTTON:
            Image = L"close";
            break;
        case WP_MAXBUTTON:
            Image = L"maximize";
            break;
        case WP_RESTOREBUTTON:
            Image = HasPrefix(Decoration, L"restore", L"active") ? L"restore" : L"maximize";
            break;
        case WP_MINBUTTON:
            Image = L"minimize";
            break;
        case WP_HELPBUTTON:
            Image = L"help";
            break;
        default:
            return S_FALSE;
    }
    if (Part->StateId < 1 || Part->StateId > 8 || !HasPrefix(Decoration, Image, L"active"))
        return S_FALSE;
    {
        PCWSTR Prefix = ButtonPrefix(Decoration, Image, Part->StateId);
        INT Bar, Button;

        HRESULT Result;

        if (AuroraeChromeBarMetrics(Decoration, Dpi, &Bar, &Button) == S_OK && Rect->bottom - Rect->top == Button)
            Prefix = ChromePrefix(Decoration, Image, Prefix);
        Result = DrawClipped(Decoration, Dc, Frame, *Rect, Clip, Image, Prefix, LNT_FRAME_BORDER_ALL, Dpi);
        if (SUCCEEDED(Result))
            DrawButtonGlyph(Decoration, Dc, *Rect, Clip, Image, Prefix, Dpi);
        return Result;
    }
}

HRESULT
AuroraeFrameGlass(AuroraeDecoration *Decoration, BOOL Active, PLNT_FRAME_GLASS Glass)
{
    HBITMAP Bitmap = NULL;
    BITMAP Info;
    ULONG Pixel = 0xFF000000, Alpha;

    Glass->Glow = 0;
    if (!(Decoration->GlassBlur >= 0.0 && Decoration->GlassBlur <= 1024.0) ||
        !(Decoration->GlassSaturation >= 0.0 && Decoration->GlassSaturation <= 10.0))
        return S_FALSE;
    if (Decoration->Glass && Decoration->GlassTinted && Decoration->GlassOpacity > 0.0 && Decoration->GlassOpacity < 1.0)
    {
        Glass->Blur96 = (ULONG)std::lround(Active ? Decoration->GlassBlur : min(1024.0, max(0.0, Decoration->GlassInactiveBlur)));
        Glass->Saturation = (ULONG)std::lround((Active ? Decoration->GlassSaturation :
                                                         min(10.0, max(0.0, Decoration->GlassInactiveSaturation))) * 100.0);
        Glass->Tint = Decoration->GlassTint;
        Glass->Glow = Active ? Decoration->GlassGlow : Decoration->GlassInactiveGlow;
        Glass->Alpha = (BYTE)std::lround(Decoration->GlassOpacity * 255.0);
        return S_OK;
    }
    if (!HasPrefix(Decoration, L"decoration", L"mask") ||
        FAILED(LntThemeRenderFrame(Decoration->Style, L"decoration", DecorationPrefix(Decoration, false, !Active),
                                   LNT_FRAME_BORDER_ALL, 100, 100, 96, LntColorSetWindow, LntSvgStatusNormal, &Bitmap)) ||
        !Bitmap)
        return S_FALSE;
    if (GetObjectW(Bitmap, sizeof(Info), &Info) == sizeof(Info) && Info.bmBits && Info.bmBitsPixel == 32)
        Pixel = ((const ULONG *)Info.bmBits)[(SIZE_T)(Info.bmHeight / 2) * (Info.bmWidthBytes / 4) + Info.bmWidth / 2];
    DeleteObject(Bitmap);
    Alpha = Pixel >> 24;
    if (Alpha == 255 || (Alpha == 0 && Decoration->Glass))
        return S_FALSE;
    Glass->Blur96 = (ULONG)std::lround(Decoration->GlassBlur);
    Glass->Saturation = (ULONG)std::lround(Decoration->GlassSaturation * 100.0);
    if (Alpha == 0)
    {
        COLORREF Text = Decoration->Text[Active ? 0 : 1];
        ULONG Luma = GetRValue(Text) * 299u + GetGValue(Text) * 587u + GetBValue(Text) * 114u;

        /* The tint is only the colour key the frame is painted on; the compositor takes black as no colour */
        Glass->Tint = Luma >= 128000u ? RGB(1, 1, 1) : RGB(255, 255, 255);
        Glass->Alpha = 0;
        return S_OK;
    }
    Glass->Tint = RGB((std::min<ULONG>)(255, (((Pixel >> 16) & 0xFFu) * 255u + Alpha / 2) / Alpha),
                      (std::min<ULONG>)(255, (((Pixel >> 8) & 0xFFu) * 255u + Alpha / 2) / Alpha),
                      (std::min<ULONG>)(255, ((Pixel & 0xFFu) * 255u + Alpha / 2) / Alpha));
    Glass->Alpha = (BYTE)Alpha;
    return S_OK;
}

HRESULT
AuroraeTextColor(AuroraeDecoration *Decoration, const LNT_MSSTYLES_PART *Part, COLORREF *Color)
{
    switch (Part->PartId)
    {
        case WP_CAPTION:
        case WP_SMALLCAPTION:
        case WP_MINCAPTION:
        case WP_SMALLMINCAPTION:
        case WP_MAXCAPTION:
        case WP_SMALLMAXCAPTION:
            *Color = Decoration->Text[Part->StateId == 2 || Part->StateId == 3 ? 1 : 0];
            return S_OK;
    }
    return S_FALSE;
}

}

extern "C" HRESULT WINAPI
LntThemeOpenDecoration(PCWSTR Name, HLNTDECORATION *Decoration)
{
    try
    {
        if (!Name || !Decoration)
            return E_INVALIDARG;
        *Decoration = reinterpret_cast<HLNTDECORATION>(LntTheme::OpenAurorae(Name));
        return *Decoration ? S_OK : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" VOID WINAPI
LntThemeCloseDecoration(HLNTDECORATION Decoration)
{
    LntTheme::CloseAurorae(reinterpret_cast<LntTheme::AuroraeDecoration *>(Decoration));
}

extern "C" HRESULT WINAPI
LntThemeDrawDecorationPart(HLNTDECORATION Decoration, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect,
                           const RECT *Clip)
{
    try
    {
        if (!Decoration || !Dc || !Part || !Part->ClassName || !Rect)
            return E_INVALIDARG;
        return LntTheme::AuroraeDrawPart(reinterpret_cast<LntTheme::AuroraeDecoration *>(Decoration), Dc, Part, Rect,
                                         Clip);
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}
