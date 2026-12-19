/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Internal declarations of the theme engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>
#include <libernt/lntspi.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace LntTheme
{

struct Color
{
    double R;
    double G;
    double B;
    double A;
};

Color MakeColor(int R, int G, int B);
Color Quantize(const Color &Value);
int To8Bit(double Value);
COLORREF ToColorRef(const Color &Value);
std::string ToHexName(const Color &Value);
double Luma(const Color &Value);
Color Mix(const Color &First, const Color &Second, double Bias);
Color ScaleHsvValue(const Color &Value, int Numerator, int Denominator);
Color Tint(const Color &Base, const Color &Value, double Amount);
Color Shade(const Color &Value, double LumaAmount, double ChromaAmount);
Color Darken(const Color &Value, double Amount, double ChromaGain);
Color Lighten(const Color &Value, double Amount, double ChromaInverseGain);

std::string WideToUtf8(const std::wstring &Text);
std::wstring Utf8ToWide(const std::string &Text);
bool ReadWholeFile(const std::wstring &Path, std::string &Data);
bool FileExists(const std::wstring &Path);
/* No theme file is larger than this, packed or not */
const size_t MaxFileSize = 64 * 1024 * 1024;

bool Gunzip(const std::string &Compressed, std::string &Data);
std::vector<std::wstring> ThemeRoots(VOID);
bool ReadSelection(PCWSTR Value, std::wstring &Name);
bool ReadOption(LNT_THEME_OPTION Option, ULONG &Value);
bool ReadThemeModes(const std::wstring &Id, std::wstring (&Modes)[2]);
void NotifyThemeChange(void);
bool TextStyleFont(std::wstring &Value);
bool FindDirectory(const std::wstring &Relative, std::wstring &Path);
bool KvantumWidgetOpaque(HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags, UINT Dpi);
bool KvantumGeneralInt(HLNTWIDGETS Widgets, const char *Key, int &Value);
bool KvantumGeneralBool(HLNTWIDGETS Widgets, const char *Key, bool &Value);
bool KvantumSectionInt(HLNTWIDGETS Widgets, const char *Section, const char *Key, int &Value);
bool KvantumHasSection(HLNTWIDGETS Widgets, PCWSTR Section);

struct AuroraeDecoration;
AuroraeDecoration *OpenAurorae(const std::wstring &Name);
VOID CloseAurorae(AuroraeDecoration *Decoration);
HRESULT AuroraeCaptionMetrics(AuroraeDecoration *Decoration, UINT Dpi, PLNT_CAPTION_METRICS Metrics);
HRESULT AuroraeChromeBarMetrics(AuroraeDecoration *Decoration, UINT Dpi, PINT BarHeight, PINT ButtonSize);
HRESULT AuroraeDrawPart(AuroraeDecoration *Decoration, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect,
                        const RECT *Clip);
HRESULT AuroraeTextColor(AuroraeDecoration *Decoration, const LNT_MSSTYLES_PART *Part, COLORREF *Color);
HRESULT AuroraeFrameGlass(AuroraeDecoration *Decoration, BOOL Active, PLNT_FRAME_GLASS Glass);

class Config
{
public:
    bool LoadFile(const std::wstring &Path);
    void LoadText(const std::string &Text);
    bool HasGroup(const std::string &Group) const;
    bool Lookup(const std::string &Group, const std::string &Key, std::string &Value) const;
    std::string String(const std::string &Group, const std::string &Key, const std::string &Default) const;
    double Number(const std::string &Group, const std::string &Key, double Default) const;
    bool Boolean(const std::string &Group, const std::string &Key, bool Default) const;
    bool ColorValue(const std::string &Group, const std::string &Key, Color &Value) const;

    template <typename Visitor> void ForEachValue(Visitor Visit)
    {
        for (auto &Group : m_Groups)
        {
            for (auto &Entry : Group.second)
                Visit(Group.first, Entry.first, Entry.second);
        }
    }

private:
    std::map<std::string, std::map<std::string, std::string>> m_Groups;
};

struct AccentShift
{
    bool Active;
    double Source[2][3];
    double Target[2][3];
    int SourceRgb[2][3];
    int TargetRgb[2][3];
};

bool LoadAccentShift(const Config &Theme, AccentShift &Shift);
void RgbToOklch(int R, int G, int B, double Lch[3]);
void OklchToRgb(const double Lch[3], int Rgb[3]);
void ShiftRgb(const AccentShift &Shift, int &R, int &G, int &B);
double ShiftHue(const AccentShift &Shift, double Hue);
void ShiftConfigColors(const AccentShift &Shift, Config &Source);
bool TintSurface(int &R, int &G, int &B);
void TintScheme(HLNTCOLORS Colors);
std::string ShiftSvgColors(const AccentShift &Shift, const std::string &Text);

struct ColorSetData
{
    Color Roles[LntColorRoleCount];
};

}

struct _LNT_COLOR_SCHEME
{
    std::string Name;
    double Contrast;
    double FrameContrast;
    LntTheme::ColorSetData Sets[LntColorStateCount][LntColorSetCount];
    LntTheme::Color Wm[LntWmColorCount];
    /* [LiberNT:Shell] Menu*: LNT_MENU_COLOR() values, 0 when the scheme does not set them */
    ULONG MenuBackground;
    ULONG MenuBorder;
    ULONG MenuSeparator;
    ULONG MenuShortcut;
    ULONG MenuIcon;
};

namespace LntTheme
{

HLNTCOLORS CreateColorScheme(const Config &Source);
Color SchemeColor(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_COLOR_STATE State, LNT_COLOR_ROLE Role);
Color SchemeShade(HLNTCOLORS Colors, const Color &Base, LNT_SHADE_ROLE Role);
std::string SvgStyleSheet(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_SVG_STATUS Status);

struct Box
{
    double X;
    double Y;
    double Width;
    double Height;
};

struct Pixels
{
    INT Width;
    INT Height;
    std::vector<UINT32> Data;

    void Resize(INT NewWidth, INT NewHeight);
};

class SvgImage
{
public:
    SvgImage();
    ~SvgImage();
    bool Load(const std::string &Data, const std::string &StyleSheet);
    bool HasElement(const std::string &Id) const;
    bool ElementBox(const std::string &Id, Box &Result) const;
    std::string FitElement(const std::string &Id, INT Width, INT Height) const;
    std::string FitElementWithin(const std::string &Id, INT Limit, INT &Width, INT &Height) const;
    void RenderElement(const std::string &Id, Pixels &Target, double X, double Y, double Width, double Height) const;
    bool RenderDocument(Pixels &Target) const;

private:
    void CollectSizeHints();

    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

HBITMAP CreatePremultipliedBitmap(const Pixels &Source);
BOOL BlendPixels(HDC Dc, INT X, INT Y, const Pixels &Source);

void RenderFrame(const SvgImage &Image, const std::string &RequestedPrefix, DWORD Borders, INT Width, INT Height,
                 double Scale, Pixels &Result);
void FrameMargins(const SvgImage &Image, const std::string &RequestedPrefix, DWORD Borders, double Scale,
                  LNT_FRAME_MARGINS &Margins);
void FrameInsets(const SvgImage &Image, const std::string &RequestedPrefix, double Scale, LNT_FRAME_MARGINS &Insets);

}

struct _LNT_STYLE
{
    std::wstring Root;
    std::vector<std::wstring> Fallbacks;
    DWORD Flags;
    HLNTCOLORS Colors;
    HLNTCOLORS OwnColors;
    std::map<std::string, std::shared_ptr<LntTheme::SvgImage>> Cache;
};

namespace LntTheme
{

std::shared_ptr<SvgImage> StyleImage(HLNTSTYLE Style, const std::wstring &Image, LNT_COLOR_SET Set,
                                     LNT_SVG_STATUS Status);
void WallpaperLumaCells(HLNTSTYLE Style, const RECT *Screen, const std::vector<RECT> &Cells, std::vector<ULONG> &Luma);

}
