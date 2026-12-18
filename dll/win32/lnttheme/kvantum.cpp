/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kvantum widget themes: sections, inheritance, state fallback, frames and interiors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <plutovg.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <new>

using namespace LntTheme;

struct _LNT_WIDGETS
{
    Config Settings;
    SvgImage Image;
};

namespace
{

struct WidgetSpec
{
    bool HasFrame;
    bool HasInterior;
    std::string FrameElement;
    std::string InteriorElement;
    std::string IndicatorElement;
    int Top, Bottom, Left, Right;
    int IndicatorSize;
};

bool
LookupValue(HLNTWIDGETS Widgets, const std::string &Section, const std::string &Key, std::string &Value)
{
    std::vector<std::string> Seen;
    std::string Current = Section;

    while (!Current.empty())
    {
        if (Widgets->Settings.Lookup(Current, Key, Value))
            return true;
        for (const auto &Name : Seen)
            if (Name == Current)
                return false;
        Seen.push_back(Current);
        Current = Widgets->Settings.String(Current, "inherits", std::string());
    }
    return false;
}

int
IntValue(HLNTWIDGETS Widgets, const std::string &Section, const std::string &Key)
{
    std::string Value;

    if (!LookupValue(Widgets, Section, Key, Value))
        return 0;
    return atoi(Value.c_str()) > 0 ? atoi(Value.c_str()) : 0;
}

bool
BoolValue(HLNTWIDGETS Widgets, const std::string &Section, const std::string &Key)
{
    std::string Value;

    return LookupValue(Widgets, Section, Key, Value) && (Value == "true" || Value == "1");
}

WidgetSpec
LoadSpec(HLNTWIDGETS Widgets, const std::string &Section)
{
    WidgetSpec Spec = {};
    std::string Value;

    Spec.HasFrame = BoolValue(Widgets, Section, "frame");
    if (Spec.HasFrame && LookupValue(Widgets, Section, "frame.element", Value) && !Value.empty())
    {
        Spec.FrameElement = Value;
        Spec.Top = IntValue(Widgets, Section, "frame.top");
        Spec.Bottom = IntValue(Widgets, Section, "frame.bottom");
        Spec.Left = IntValue(Widgets, Section, "frame.left");
        Spec.Right = IntValue(Widgets, Section, "frame.right");
    }
    else
        Spec.HasFrame = false;
    Spec.HasInterior = BoolValue(Widgets, Section, "interior");
    if (Spec.HasInterior && LookupValue(Widgets, Section, "interior.element", Value) && !Value.empty())
        Spec.InteriorElement = Value;
    else
        Spec.HasInterior = false;
    if (LookupValue(Widgets, Section, "indicator.element", Value) && !Value.empty())
    {
        Spec.IndicatorElement = Value;
        Spec.IndicatorSize = IntValue(Widgets, Section, "indicator.size");
    }
    return Spec;
}

void
ReplaceAll(std::string &Text, const std::string &From, const std::string &To)
{
    size_t Position;

    while ((Position = Text.find(From)) != std::string::npos)
        Text.replace(Position, From.size(), To);
}

bool
ResolveElement(HLNTWIDGETS Widgets, std::string Element, std::string &Result)
{
    if (Widgets->Image.HasElement(Element))
    {
        Result = Element;
        return true;
    }
    ReplaceAll(Element, "-inactive", "");
    if (Widgets->Image.HasElement(Element))
    {
        Result = Element;
        return true;
    }
    ReplaceAll(Element, "-toggled", "-normal");
    ReplaceAll(Element, "-default", "-normal");
    ReplaceAll(Element, "-pressed", "-normal");
    ReplaceAll(Element, "-focused", "-normal");
    if (Widgets->Image.HasElement(Element))
    {
        Result = Element;
        return true;
    }
    /* TODO: fall back to the default widget theme for the elements a theme does not ship */
    return false;
}

void
DrawElement(HLNTWIDGETS Widgets, const std::string &Element, Pixels &Target, int X, int Y, int Width, int Height)
{
    std::string Resolved;

    if (Width <= 0 || Height <= 0 || !ResolveElement(Widgets, Element, Resolved))
        return;
    Widgets->Image.RenderElement(Resolved, Target, X, Y, Width, Height);
}

void
RenderWidget(HLNTWIDGETS Widgets, const std::string &Section, const std::string &State, bool Inactive, INT Width,
             INT Height, double Scale, Pixels &Target)
{
    WidgetSpec Spec = LoadSpec(Widgets, Section);
    std::string Suffix = "-" + State + (Inactive ? "-inactive" : "");
    int Top = (int)floor(Spec.Top * Scale + 0.5), Bottom = (int)floor(Spec.Bottom * Scale + 0.5);
    int Left = (int)floor(Spec.Left * Scale + 0.5), Right = (int)floor(Spec.Right * Scale + 0.5);

    Target.Resize(Width, Height);
    if (!Spec.HasFrame)
        Top = Bottom = Left = Right = 0;
    if (Spec.HasInterior)
        DrawElement(Widgets, Spec.InteriorElement + Suffix, Target, Left, Top, Width - Left - Right,
                    Height - Top - Bottom);
    if (!Spec.IndicatorElement.empty())
    {
        int Size = Spec.IndicatorSize > 0 ? (int)floor(Spec.IndicatorSize * Scale + 0.5) : (std::min)(Width, Height);

        Size = (std::min)(Size, (int)(std::min)(Width, Height));
        DrawElement(Widgets, Spec.IndicatorElement + Suffix, Target, (Width - Size) / 2, (Height - Size) / 2, Size,
                    Size);
    }
    if (!Spec.HasFrame)
        return;
    /* FIXME: frame expansion, attached frames and frame patterns are not drawn yet */
    std::string Frame = Spec.FrameElement + Suffix;
    if (Top > 0)
    {
        DrawElement(Widgets, Frame + "-top", Target, Left, 0, Width - Left - Right, Top);
        if (Left > 0)
            DrawElement(Widgets, Frame + "-topleft", Target, 0, 0, Left, Top);
        if (Right > 0)
            DrawElement(Widgets, Frame + "-topright", Target, Width - Right, 0, Right, Top);
    }
    if (Bottom > 0)
    {
        DrawElement(Widgets, Frame + "-bottom", Target, Left, Height - Bottom, Width - Left - Right, Bottom);
        if (Left > 0)
            DrawElement(Widgets, Frame + "-bottomleft", Target, 0, Height - Bottom, Left, Bottom);
        if (Right > 0)
            DrawElement(Widgets, Frame + "-bottomright", Target, Width - Right, Height - Bottom, Right, Bottom);
    }
    if (Left > 0)
        DrawElement(Widgets, Frame + "-left", Target, 0, Top, Left, Height - Top - Bottom);
    if (Right > 0)
        DrawElement(Widgets, Frame + "-right", Target, Width - Right, Top, Right, Height - Top - Bottom);
}

bool
FindThemeFile(const std::wstring &Directory, PCWSTR Extension, std::wstring &Path)
{
    std::wstring Name = Directory;
    size_t Slash;

    while (!Name.empty() && (Name.back() == L'\\' || Name.back() == L'/'))
        Name.pop_back();
    Slash = Name.find_last_of(L"\\/");
    Path = Name + L"\\" + (Slash == std::wstring::npos ? Name : Name.substr(Slash + 1)) + Extension;
    return FileExists(Path);
}

}

extern "C" HRESULT WINAPI
LntThemeOpenWidgets(PCWSTR Directory, HLNTWIDGETS *Widgets)
{
    try
    {
        std::unique_ptr<_LNT_WIDGETS> Result(new _LNT_WIDGETS());
        std::wstring ConfigPath, ImagePath;
        std::string Data;

        if (!Directory || !Widgets)
            return E_INVALIDARG;
        *Widgets = NULL;
        if (!FindThemeFile(Directory, L".kvconfig", ConfigPath) || !FindThemeFile(Directory, L".svg", ImagePath))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        if (!Result->Settings.LoadFile(ConfigPath) || !ReadWholeFile(ImagePath, Data))
            return E_FAIL;
        {
            AccentShift Shift;

            if (LoadAccentShift(Result->Settings, Shift))
            {
                ShiftConfigColors(Shift, Result->Settings);
                Data = ShiftSvgColors(Shift, Data);
            }
        }
        if (!Result->Image.Load(Data, std::string()))
            return E_FAIL;
        *Widgets = Result.release();
        return S_OK;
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
LntThemeCloseWidgets(HLNTWIDGETS Widgets)
{
    delete Widgets;
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetTextColor(HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags, COLORREF *Color)
{
    try
    {
        static const struct
        {
            PCWSTR State;
            const char *Key;
        } Keys[] = { { L"normal", "text.normal" },
                     { L"focused", "text.focus" },
                     { L"pressed", "text.press" },
                     { L"toggled", "text.toggle" },
                     { L"default", "text.default" } };
        std::string Value, Key;
        plutovg_color_t Parsed;

        if (!Widgets || !Section || !State || !Color || (Flags & ~LNT_WIDGET_INACTIVE))
            return E_INVALIDARG;
        for (const auto &Entry : Keys)
        {
            if (!lstrcmpiW(Entry.State, State))
                Key = Entry.Key;
        }
        if (Key.empty())
            return S_FALSE;
        if (!((Flags & LNT_WIDGET_INACTIVE) &&
              LookupValue(Widgets, WideToUtf8(Section), Key + ".inactive.color", Value)) &&
            !LookupValue(Widgets, WideToUtf8(Section), Key + ".color", Value) &&
            !(Key == "text.default" && LookupValue(Widgets, WideToUtf8(Section), "text.normal.color", Value)))
            return S_FALSE;
        if (Value.empty() || plutovg_color_parse(&Parsed, Value.c_str(), (int)Value.size()) != (int)Value.size())
            return S_FALSE;
        /* FIXME: the alpha of a Kvantum text colour is not applied */
        *Color = RGB((BYTE)(Parsed.r * 255.0f + 0.5f), (BYTE)(Parsed.g * 255.0f + 0.5f),
                     (BYTE)(Parsed.b * 255.0f + 0.5f));
        return S_OK;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetMargins(HLNTWIDGETS Widgets, PCWSTR Section, UINT Dpi, PLNT_FRAME_MARGINS Margins)
{
    try
    {
        WidgetSpec Spec;
        double Scale;

        if (!Widgets || !Section || !Margins || !Dpi)
            return E_INVALIDARG;
        Spec = LoadSpec(Widgets, WideToUtf8(Section));
        Scale = Dpi / 96.0;
        *Margins = LNT_FRAME_MARGINS{};
        if (!Spec.HasFrame)
            return S_FALSE;
        Margins->Left = (INT)floor(Spec.Left * Scale + 0.5);
        Margins->Top = (INT)floor(Spec.Top * Scale + 0.5);
        Margins->Right = (INT)floor(Spec.Right * Scale + 0.5);
        Margins->Bottom = (INT)floor(Spec.Bottom * Scale + 0.5);
        return S_OK;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

static HRESULT
RenderToPixels(HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags, INT Width, INT Height, UINT Dpi,
               Pixels &Result)
{
    Pixels Horizontal = {};

    if (!Widgets || !Section || !State || Width <= 0 || Height <= 0 || Width > 16384 || Height > 16384 || !Dpi ||
        (Flags & ~(LNT_WIDGET_INACTIVE | LNT_WIDGET_VERTICAL)))
        return E_INVALIDARG;
    if (!(Flags & LNT_WIDGET_VERTICAL))
    {
        RenderWidget(Widgets, WideToUtf8(Section), WideToUtf8(State), (Flags & LNT_WIDGET_INACTIVE) != 0, Width,
                     Height, Dpi / 96.0, Result);
        return S_OK;
    }
    RenderWidget(Widgets, WideToUtf8(Section), WideToUtf8(State), (Flags & LNT_WIDGET_INACTIVE) != 0, Height, Width,
                 Dpi / 96.0, Horizontal);
    Result.Resize(Width, Height);
    for (INT Y = 0; Y < Height; Y++)
    {
        for (INT X = 0; X < Width; X++)
            Result.Data[(size_t)Y * Width + X] = Horizontal.Data[(size_t)X * Height + Y];
    }
    return S_OK;
}

bool
LntTheme::KvantumGeneralInt(HLNTWIDGETS Widgets, const char *Key, int &Value)
{
    std::string Text;

    if (!Widgets || !LookupValue(Widgets, "%General", Key, Text) || Text.empty())
        return false;
    Value = atoi(Text.c_str());
    return true;
}

bool
LntTheme::KvantumGeneralBool(HLNTWIDGETS Widgets, const char *Key, bool &Value)
{
    std::string Text;

    if (!Widgets || !LookupValue(Widgets, "%General", Key, Text) || (Text != "true" && Text != "false"))
        return false;
    Value = Text == "true";
    return true;
}

bool
LntTheme::KvantumHasSection(HLNTWIDGETS Widgets, PCWSTR Section)
{
    return Widgets && Section && Widgets->Settings.HasGroup(WideToUtf8(Section));
}

bool
LntTheme::KvantumSectionInt(HLNTWIDGETS Widgets, const char *Section, const char *Key, int &Value)
{
    std::string Text;
    char *End = NULL;
    long Number;

    if (!Widgets || !LookupValue(Widgets, Section, Key, Text) || Text.empty())
        return false;
    Number = strtol(Text.c_str(), &End, 10);
    if (!End || *End || Number < INT_MIN || Number > INT_MAX)
        return false;
    Value = (int)Number;
    return true;
}

bool
LntTheme::KvantumWidgetOpaque(HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags, UINT Dpi)
{
    Pixels Result = {};

    if (FAILED(RenderToPixels(Widgets, Section, State, Flags, 24, 24, Dpi ? Dpi : 96, Result)))
        return false;
    for (UINT32 Pixel : Result.Data)
    {
        if ((Pixel >> 24) != 0xFF)
            return false;
    }
    return true;
}

extern "C" HRESULT WINAPI
LntThemeRenderWidget(HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags, INT Width, INT Height, UINT Dpi,
                     HBITMAP *Bitmap)
{
    try
    {
        Pixels Result = {};
        HRESULT Status;

        if (!Bitmap)
            return E_INVALIDARG;
        *Bitmap = NULL;
        Status = RenderToPixels(Widgets, Section, State, Flags, Width, Height, Dpi, Result);
        if (FAILED(Status))
            return Status;
        *Bitmap = CreatePremultipliedBitmap(Result);
        return *Bitmap ? S_OK : E_OUTOFMEMORY;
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

extern "C" HRESULT WINAPI
LntThemeDrawWidget(HLNTWIDGETS Widgets, HDC Dc, const RECT *Rect, PCWSTR Section, PCWSTR State, DWORD Flags,
                   UINT Dpi)
{
    try
    {
        Pixels Result = {};
        HRESULT Status;

        if (!Dc || !Rect)
            return E_INVALIDARG;
        Status = RenderToPixels(Widgets, Section, State, Flags, Rect->right - Rect->left, Rect->bottom - Rect->top, Dpi,
                                Result);
        if (FAILED(Status))
            return Status;
        return BlendPixels(Dc, Rect->left, Rect->top, Result) ? S_OK : E_FAIL;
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
