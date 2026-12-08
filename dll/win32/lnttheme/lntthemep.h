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
Color Tint(const Color &Base, const Color &Value, double Amount);
Color Shade(const Color &Value, double LumaAmount, double ChromaAmount);
Color Darken(const Color &Value, double Amount, double ChromaGain);
Color Lighten(const Color &Value, double Amount, double ChromaInverseGain);

std::string WideToUtf8(const std::wstring &Text);
std::wstring Utf8ToWide(const std::string &Text);
bool ReadWholeFile(const std::wstring &Path, std::string &Data);
bool FileExists(const std::wstring &Path);
bool Gunzip(const std::string &Compressed, std::string &Data);
std::vector<std::wstring> ThemeRoots(VOID);
bool ReadSelection(PCWSTR Value, std::wstring &Name);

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

private:
    std::map<std::string, std::map<std::string, std::string>> m_Groups;
};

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
    void RenderElement(const std::string &Id, Pixels &Target, double X, double Y, double Width, double Height) const;

private:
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

}
