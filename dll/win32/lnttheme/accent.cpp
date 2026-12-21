/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Recolour accent-following themes with the user's accent colour
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <winreg.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace LntTheme
{

namespace
{

const double Pi = 3.14159265358979323846;

double
Decode(double Value)
{
    return Value <= 0.04045 ? Value / 12.92 : std::pow((Value + 0.055) / 1.055, 2.4);
}

double
Encode(double Value)
{
    Value = (std::min)(1.0, (std::max)(0.0, Value));
    return Value <= 0.0031308 ? 12.92 * Value : 1.055 * std::pow(Value, 1.0 / 2.4) - 0.055;
}

}

void
RgbToOklch(int R, int G, int B, double Lch[3])
{
    double r = Decode(R / 255.0), g = Decode(G / 255.0), b = Decode(B / 255.0);
    double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    double L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
    double A = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    double Bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;

    Lch[0] = L;
    Lch[1] = std::sqrt(A * A + Bb * Bb);
    Lch[2] = std::fmod(std::atan2(Bb, A) * 180.0 / Pi + 360.0, 360.0);
}

void
OklchToRgb(const double Lch[3], int Rgb[3])
{
    double A = Lch[1] * std::cos(Lch[2] * Pi / 180.0), Bb = Lch[1] * std::sin(Lch[2] * Pi / 180.0);
    double l = Lch[0] + 0.3963377774 * A + 0.2158037573 * Bb;
    double m = Lch[0] - 0.1055613458 * A - 0.0638541728 * Bb;
    double s = Lch[0] - 0.0894841775 * A - 1.2914855480 * Bb;
    double Linear[3];

    l = l * l * l;
    m = m * m * m;
    s = s * s * s;
    Linear[0] = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
    Linear[1] = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
    Linear[2] = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
    for (int Index = 0; Index < 3; Index++)
        Rgb[Index] = (int)std::lround(Encode(Linear[Index]) * 255.0);
}

namespace
{

double
HueDistance(double First, double Second)
{
    double Distance = std::fabs(std::fmod(First - Second + 540.0, 360.0) - 180.0);

    return Distance;
}

bool
ParseLch(const std::string &Text, double Lch[3])
{
    return std::sscanf(Text.c_str(), "%lf , %lf , %lf", &Lch[0], &Lch[1], &Lch[2]) == 3;
}

bool
ReadAccentPalette(int Light[3], int Dark[3])
{
    BYTE Palette[32];
    DWORD Size = sizeof(Palette);

    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) != ERROR_SUCCESS ||
        Size != sizeof(Palette))
        return false;
    for (int Index = 0; Index < 3; Index++)
    {
        Light[Index] = Palette[12 + Index];
        Dark[Index] = Palette[4 + Index];
    }
    return true;
}

}

bool
LoadAccentShift(const Config &Theme, AccentShift &Shift)
{
    std::string Text;
    int Light[3], Dark[3];

    Shift = AccentShift();
    if (!Theme.Boolean("LiberNT:Accent", "Follow", false) || !Theme.Lookup("LiberNT:Accent", "Light", Text) ||
        !ParseLch(Text, Shift.Source[0]) || !Theme.Lookup("LiberNT:Accent", "Dark", Text) ||
        !ParseLch(Text, Shift.Source[1]) || !ReadAccentPalette(Light, Dark))
        return false;
    for (int Mode = 0; Mode < 2; Mode++)
    {
        const int *Target = Mode ? Dark : Light;

        OklchToRgb(Shift.Source[Mode], Shift.SourceRgb[Mode]);
        for (int Index = 0; Index < 3; Index++)
            Shift.TargetRgb[Mode][Index] = Target[Index];
        RgbToOklch(Target[0], Target[1], Target[2], Shift.Target[Mode]);
        if (Shift.Target[Mode][1] < 0.002)
            Shift.Target[Mode][2] = Shift.Source[Mode][2];
        if (std::abs(Shift.TargetRgb[Mode][0] - Shift.SourceRgb[Mode][0]) > 1 ||
            std::abs(Shift.TargetRgb[Mode][1] - Shift.SourceRgb[Mode][1]) > 1 ||
            std::abs(Shift.TargetRgb[Mode][2] - Shift.SourceRgb[Mode][2]) > 1)
            Shift.Active = true;
    }
    return Shift.Active;
}

void
ShiftRgb(const AccentShift &Shift, int &R, int &G, int &B)
{
    double Lch[3];
    int Rgb[3];
    int Mode;

    if (!Shift.Active)
        return;
    for (Mode = 0; Mode < 2; Mode++)
    {
        if (std::abs(R - Shift.SourceRgb[Mode][0]) <= 1 && std::abs(G - Shift.SourceRgb[Mode][1]) <= 1 &&
            std::abs(B - Shift.SourceRgb[Mode][2]) <= 1)
        {
            R = Shift.TargetRgb[Mode][0];
            G = Shift.TargetRgb[Mode][1];
            B = Shift.TargetRgb[Mode][2];
            return;
        }
    }
    RgbToOklch(R, G, B, Lch);
    if (Lch[1] < 0.002 || HueDistance(Lch[2], Shift.Source[0][2]) > 35.0)
        return;
    if (Lch[1] < 0.06)
    {
        Lch[2] = Shift.Target[0][2];
    }
    else
    {
        Mode = std::fabs(Lch[0] - Shift.Source[1][0]) < std::fabs(Lch[0] - Shift.Source[0][0]) ? 1 : 0;
        Lch[0] = (std::min)(1.0, (std::max)(0.0, Lch[0] + Shift.Target[Mode][0] - Shift.Source[Mode][0]));
        Lch[1] = Shift.Source[Mode][1] > 0.0 ? Lch[1] * Shift.Target[Mode][1] / Shift.Source[Mode][1] : Lch[1];
        Lch[2] = std::fmod(Lch[2] + Shift.Target[Mode][2] - Shift.Source[Mode][2] + 360.0, 360.0);
    }
    OklchToRgb(Lch, Rgb);
    R = Rgb[0];
    G = Rgb[1];
    B = Rgb[2];
}

double
ShiftHue(const AccentShift &Shift, double Hue)
{
    return Shift.Active && HueDistance(Hue, Shift.Source[0][2]) <= 35.0 ? Shift.Target[0][2] : Hue;
}

void
ShiftConfigColors(const AccentShift &Shift, Config &Source)
{
    if (!Shift.Active)
        return;
    Source.ForEachValue([&Shift](const std::string &, const std::string &, std::string &Value)
    {
        int R, G, B, A, Used = 0;
        char Buffer[32];

        if (std::sscanf(Value.c_str(), "%d,%d,%d%n", &R, &G, &B, &Used) == 3 && Used > 0 &&
            (Value[Used] == 0 || (Value[Used] == ',' && std::sscanf(Value.c_str() + Used, ",%d", &A) == 1)) &&
            R >= 0 && R <= 255 && G >= 0 && G <= 255 && B >= 0 && B <= 255)
        {
            ShiftRgb(Shift, R, G, B);
            std::snprintf(Buffer, sizeof(Buffer), "%d,%d,%d", R, G, B);
            Value = Buffer + Value.substr(Used);
        }
        else if (!Value.empty() && Value[0] == '#')
        {
            Value = ShiftSvgColors(Shift, Value);
        }
    });
}

std::string
ShiftSvgColors(const AccentShift &Shift, const std::string &Text)
{
    std::string Result;
    size_t Index = 0;

    if (!Shift.Active)
        return Text;
    Result.reserve(Text.size());
    while (Index < Text.size())
    {
        size_t Digits = 0;
        char Before = Index ? Text[Index - 1] : ' ';

        if (Text[Index] == '#' && Before != '&')
        {
            while (Index + 1 + Digits < Text.size() && std::isxdigit((unsigned char)Text[Index + 1 + Digits]))
                Digits++;
        }
        if ((Digits == 6 || Digits == 8) &&
            (Index + 1 + Digits == Text.size() || !std::isalnum((unsigned char)Text[Index + 1 + Digits])))
        {
            int R = std::strtol(Text.substr(Index + 1, 2).c_str(), NULL, 16);
            int G = std::strtol(Text.substr(Index + 3, 2).c_str(), NULL, 16);
            int B = std::strtol(Text.substr(Index + 5, 2).c_str(), NULL, 16);
            char Buffer[8];

            ShiftRgb(Shift, R, G, B);
            std::snprintf(Buffer, sizeof(Buffer), "#%02x%02x%02x", R, G, B);
            Result += Buffer;
            if (Digits == 8)
                Result += Text.substr(Index + 7, 2);
            Index += 1 + Digits;
            continue;
        }
        Result += Text[Index++];
    }
    return Result;
}

}
