/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     KDE colour schemes: colour arithmetic, colour sets, states and system colours
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace LntTheme
{

static const double LumaWeights[3] = { 0.2126, 0.7152, 0.0722 };

static double
Clamp01(double Value)
{
    return Value < 1.0 ? (Value > 0.0 ? Value : 0.0) : 1.0;
}

static int
Level16(double Value)
{
    float Scaled = (float)Clamp01(Value) * 65535.0f;

    return (int)(Scaled + 0.5f);
}

static double
Quantize16(double Value)
{
    return (float)(Level16(Value) / 65535.0);
}

Color
Quantize(const Color &Value)
{
    return Color{ Quantize16(Value.R), Quantize16(Value.G), Quantize16(Value.B), Quantize16(Value.A) };
}

int
To8Bit(double Value)
{
    return (Level16(Value) * 2 + 257) / 514;
}

static double
FromLevel16(int Level)
{
    return (float)(Level / 65535.0);
}

static int
RoundLevel(float Value)
{
    return (int)(Value + 0.5f);
}

Color
ScaleHsvValue(const Color &Value, int Numerator, int Denominator)
{
    int Channels[3] = { Level16(Value.R), Level16(Value.G), Level16(Value.B) };
    int Max = (std::max)((std::max)(Channels[0], Channels[1]), Channels[2]);
    int Min = (std::min)((std::min)(Channels[0], Channels[1]), Channels[2]);
    int Delta = Max - Min, Hue = -1, Saturation = 0, Level = Max;
    float Out[3];

    if (Delta)
    {
        int Base = Channels[0] == Max ? 0 : Channels[1] == Max ? 2 : 4;
        int Numer = Base == 0 ? Channels[1] - Channels[2] : Base == 2 ? Channels[2] - Channels[0] : Channels[0] - Channels[1];
        float Ratio = (float)Delta / (float)Max;
        float Sextant = (float)Base + (float)((float)Numer / (float)Delta);

        if (Sextant < 0.0f)
            Sextant = (float)(Sextant + 6.0f);
        Saturation = RoundLevel((float)(Ratio * 65535.0f));
        Hue = RoundLevel((float)(Sextant * 6000.0f));
    }
    Level = (int)((long long)Level * Numerator / Denominator);
    if (Level > 65535)
    {
        Saturation -= Level - 65535;
        if (Saturation < 0)
            Saturation = 0;
        Level = 65535;
    }
    if (Hue < 0 || !Saturation)
        return Color{ FromLevel16(Level), FromLevel16(Level), FromLevel16(Level), Value.A };
    {
        float Sextant = (float)((float)(Hue % 36000) / 6000.0f);
        float S = (float)Saturation / 65535.0f, V = (float)Level / 65535.0f;
        int Index = (int)Sextant;
        float Fraction = (float)(Sextant - (float)Index);
        float P = (float)(V * (float)(1.0f - S));
        float Q = (float)(V * (float)(1.0f - (float)(S * Fraction)));
        float T = (float)(V * (float)(1.0f - (float)(S - (float)(S * Fraction))));
        static const int Order[6][3] = { { 0, 2, 1 }, { 3, 0, 1 }, { 1, 0, 2 }, { 1, 3, 0 }, { 2, 1, 0 }, { 0, 1, 3 } };
        float Parts[4] = { V, P, T, Q };

        for (int i = 0; i < 3; i++)
            Out[i] = Parts[Order[Index % 6][i]];
    }
    return Color{ FromLevel16(RoundLevel((float)(Out[0] * 65535.0f))), FromLevel16(RoundLevel((float)(Out[1] * 65535.0f))),
                  FromLevel16(RoundLevel((float)(Out[2] * 65535.0f))), Value.A };
}

Color
MakeColor(int R, int G, int B)
{
    return Color{ R / 255.0, G / 255.0, B / 255.0, 1.0 };
}

COLORREF
ToColorRef(const Color &Value)
{
    return RGB(To8Bit(Value.R), To8Bit(Value.G), To8Bit(Value.B));
}

std::string
ToHexName(const Color &Value)
{
    char Text[8];

    snprintf(Text, sizeof(Text), "#%02x%02x%02x", To8Bit(Value.R), To8Bit(Value.G), To8Bit(Value.B));
    return Text;
}

struct Hcy
{
    double H;
    double C;
    double Y;
    double A;
};

static double
Gamma(double Value)
{
    return pow(Clamp01(Value), 2.2);
}

static double
InverseGamma(double Value)
{
    return pow(Clamp01(Value), 1.0 / 2.2);
}

static double
Wrap(double Value)
{
    double Rest = fmod(Value, 1.0);

    return Rest < 0.0 ? 1.0 + Rest : (Rest > 0.0 ? Rest : 0.0);
}

static Hcy
ToHcy(const Color &Value)
{
    double R = Gamma(Value.R), G = Gamma(Value.G), B = Gamma(Value.B);
    double Top = R > G ? (R > B ? R : B) : (G > B ? G : B);
    double Bottom = R < G ? (R < B ? R : B) : (G < B ? G : B);
    double Span = 6.0 * (Top - Bottom);
    Hcy Result;

    Result.A = Value.A;
    Result.Y = R * LumaWeights[0] + G * LumaWeights[1] + B * LumaWeights[2];
    if (Top == Bottom)
        Result.H = 0.0;
    else if (R == Top)
        Result.H = (G - B) / Span;
    else if (G == Top)
        Result.H = (B - R) / Span + 1.0 / 3.0;
    else
        Result.H = (R - G) / Span + 2.0 / 3.0;
    if (R == G && G == B)
        Result.C = 0.0;
    else
    {
        double Low = (Result.Y - Bottom) / Result.Y;
        double High = (Top - Result.Y) / (1.0 - Result.Y);

        Result.C = Low > High ? Low : High;
    }
    return Result;
}

static Color
FromHcy(const Hcy &Value)
{
    double H = Wrap(Value.H), C = Clamp01(Value.C), Y = Clamp01(Value.Y);
    double Sextant = H * 6.0;
    double Th, Tm, Tp, To, Tn;
    int Index = Sextant < 1.0 ? 0 : Sextant < 2.0 ? 1 : Sextant < 3.0 ? 2 : Sextant < 4.0 ? 3 : Sextant < 5.0 ? 4 : 5;
    double Channels[3];

    switch (Index)
    {
        case 0: Th = Sextant; Tm = LumaWeights[0] + LumaWeights[1] * Th; break;
        case 1: Th = 2.0 - Sextant; Tm = LumaWeights[1] + LumaWeights[0] * Th; break;
        case 2: Th = Sextant - 2.0; Tm = LumaWeights[1] + LumaWeights[2] * Th; break;
        case 3: Th = 4.0 - Sextant; Tm = LumaWeights[2] + LumaWeights[1] * Th; break;
        case 4: Th = Sextant - 4.0; Tm = LumaWeights[2] + LumaWeights[0] * Th; break;
        default: Th = 6.0 - Sextant; Tm = LumaWeights[0] + LumaWeights[2] * Th; break;
    }
    if (Tm >= Y)
    {
        Tp = Y + Y * C * (1.0 - Tm) / Tm;
        To = Y + Y * C * (Th - Tm) / Tm;
        Tn = Y - Y * C;
    }
    else
    {
        Tp = Y + (1.0 - Y) * C;
        To = Y + (1.0 - Y) * C * (Th - Tm) / (1.0 - Tm);
        Tn = Y - (1.0 - Y) * C * Tm / (1.0 - Tm);
    }
    static const int Order[6][3] = { { 0, 1, 2 }, { 1, 0, 2 }, { 2, 0, 1 }, { 2, 1, 0 }, { 1, 2, 0 }, { 0, 2, 1 } };
    double Values[3] = { Tp, To, Tn };
    for (int i = 0; i < 3; i++)
        Channels[i] = InverseGamma(Values[Order[Index][i]]);
    return Quantize(Color{ Channels[0], Channels[1], Channels[2], Value.A });
}

double
Luma(const Color &Value)
{
    return ToHcy(Value).Y;
}

Color
Mix(const Color &First, const Color &Second, double Bias)
{
    double Alpha;

    if (Bias <= 0.0 || std::isnan(Bias))
        return First;
    if (Bias >= 1.0)
        return Second;
    Alpha = First.A + (Second.A - First.A) * Bias;
    if (Alpha <= 0.0)
        return Color{ 0.0, 0.0, 0.0, 0.0 };
    return Quantize(Color{ Clamp01(First.R * First.A + (Second.R * Second.A - First.R * First.A) * Bias) / Alpha,
                           Clamp01(First.G * First.A + (Second.G * Second.A - First.G * First.A) * Bias) / Alpha,
                           Clamp01(First.B * First.A + (Second.B * Second.A - First.B * First.A) * Bias) / Alpha,
                           Alpha });
}

static double
ContrastRatio(double First, double Second)
{
    return First > Second ? (First + 0.05) / (Second + 0.05) : (Second + 0.05) / (First + 0.05);
}

Color
Tint(const Color &Base, const Color &Value, double Amount)
{
    double BaseLuma, Target, Upper = 1.0, Lower = 0.0, Step = 0.5;
    Hcy Result;

    if (Amount <= 0.0 || std::isnan(Amount))
        return Base;
    if (Amount >= 1.0)
        return Value;
    BaseLuma = Luma(Base);
    Target = 1.0 + (ContrastRatio(BaseLuma, Luma(Value)) + 1.0) * Amount * Amount * Amount;
    for (int i = 12; i; i--)
    {
        double Candidate;

        Step = 0.5 * (Lower + Upper);
        Candidate = Luma(Mix(Base, Value, pow(Step, 0.3)));
        Candidate = BaseLuma + (Candidate - BaseLuma) * Step;
        if (ContrastRatio(BaseLuma, Candidate) > Target)
            Upper = Step;
        else
            Lower = Step;
    }
    Result = ToHcy(Mix(Base, Value, pow(Step, 0.3)));
    Result.Y = BaseLuma + (Result.Y - BaseLuma) * Step;
    return FromHcy(Result);
}

Color
Shade(const Color &Value, double LumaAmount, double ChromaAmount)
{
    Hcy Result = ToHcy(Value);

    Result.Y = Clamp01(Result.Y + LumaAmount);
    Result.C = Clamp01(Result.C + ChromaAmount);
    return FromHcy(Result);
}

Color
Darken(const Color &Value, double Amount, double ChromaGain)
{
    Hcy Result = ToHcy(Value);

    Result.Y = Clamp01(Result.Y * (1.0 - Amount));
    Result.C = Clamp01(Result.C * ChromaGain);
    return FromHcy(Result);
}

Color
Lighten(const Color &Value, double Amount, double ChromaInverseGain)
{
    Hcy Result = ToHcy(Value);

    Result.Y = 1.0 - Clamp01((1.0 - Result.Y) * (1.0 - Amount));
    Result.C = 1.0 - Clamp01((1.0 - Result.C) * ChromaInverseGain);
    return FromHcy(Result);
}

struct SerializedSet
{
    int Values[10][3];
};

enum
{
    SerialBackgroundNormal,
    SerialBackgroundAlternate,
    SerialForegroundNormal,
    SerialForegroundInactive,
    SerialForegroundActive,
    SerialForegroundLink,
    SerialForegroundVisited,
    SerialForegroundNegative,
    SerialForegroundNeutral,
    SerialForegroundPositive
};

static const char *const SerialKeys[10] = { "BackgroundNormal",   "BackgroundAlternate", "ForegroundNormal",
                                            "ForegroundInactive", "ForegroundActive",    "ForegroundLink",
                                            "ForegroundVisited",  "ForegroundNegative",  "ForegroundNeutral",
                                            "ForegroundPositive" };

/* Defaults of a missing key are the Breeze Light values, as KDE itself uses */
static const SerializedSet DefaultSets[LntColorSetCount] = {
    { { { 255, 255, 255 }, { 247, 247, 247 }, { 35, 38, 41 }, { 112, 125, 138 }, { 61, 174, 233 }, { 41, 128, 185 },
        { 155, 89, 182 }, { 218, 68, 83 }, { 246, 116, 0 }, { 39, 174, 96 } } },
    { { { 239, 240, 241 }, { 227, 229, 231 }, { 35, 38, 41 }, { 112, 125, 138 }, { 61, 174, 233 }, { 41, 128, 185 },
        { 155, 89, 182 }, { 218, 68, 83 }, { 246, 116, 0 }, { 39, 174, 96 } } },
    { { { 252, 252, 252 }, { 163, 212, 250 }, { 35, 38, 41 }, { 112, 125, 138 }, { 61, 174, 233 }, { 41, 128, 185 },
        { 155, 89, 182 }, { 218, 68, 83 }, { 246, 116, 0 }, { 39, 174, 96 } } },
    { { { 61, 174, 233 }, { 163, 212, 250 }, { 255, 255, 255 }, { 112, 125, 138 }, { 255, 255, 255 }, { 253, 188, 75 },
        { 155, 89, 182 }, { 176, 55, 69 }, { 198, 92, 0 }, { 23, 104, 57 } } },
    { { { 247, 247, 247 }, { 239, 240, 241 }, { 35, 38, 41 }, { 112, 125, 138 }, { 61, 174, 233 }, { 41, 128, 185 },
        { 155, 89, 182 }, { 218, 68, 83 }, { 246, 116, 0 }, { 39, 174, 96 } } },
    { { { 42, 46, 50 }, { 27, 30, 32 }, { 252, 252, 252 }, { 161, 169, 177 }, { 61, 174, 233 }, { 29, 153, 243 },
        { 155, 89, 182 }, { 218, 68, 83 }, { 246, 116, 0 }, { 39, 174, 96 } } },
    { { { 222, 224, 226 }, { 239, 240, 241 }, { 35, 38, 41 }, { 112, 125, 138 }, { 61, 174, 233 }, { 41, 128, 185 },
        { 155, 89, 182 }, { 218, 68, 83 }, { 246, 116, 0 }, { 39, 174, 96 } } },
};

static const char *const SetGroups[LntColorSetCount] = { "Colors:View",    "Colors:Window",        "Colors:Button",
                                                          "Colors:Selection", "Colors:Tooltip", "Colors:Complementary",
                                                          "Colors:Header" };

enum EffectKind
{
    EffectIntensity,
    EffectColor,
    EffectContrast
};

struct StateEffects
{
    int Kind[3];
    double Amount[3];
    Color Tone;
};

static StateEffects
LoadEffects(const Config &Source, LNT_COLOR_STATE State)
{
    StateEffects Effects = {};
    const char *Group = State == LntColorStateDisabled ? "ColorEffects:Disabled" : "ColorEffects:Inactive";
    bool Disabled = State == LntColorStateDisabled;

    if (State == LntColorStateActive || !Source.Boolean(Group, "Enable", Disabled))
        return Effects;
    Effects.Kind[EffectIntensity] = (int)Source.Number(Group, "IntensityEffect", Disabled ? 2 : 0);
    Effects.Kind[EffectColor] = (int)Source.Number(Group, "ColorEffect", Disabled ? 0 : 1);
    Effects.Kind[EffectContrast] = (int)Source.Number(Group, "ContrastEffect", Disabled ? 1 : 2);
    Effects.Amount[EffectIntensity] = Source.Number(Group, "IntensityAmount", Disabled ? 0.10 : 0.0);
    Effects.Amount[EffectColor] = Source.Number(Group, "ColorAmount", Disabled ? 0.0 : -0.9);
    Effects.Amount[EffectContrast] = Source.Number(Group, "ContrastAmount", Disabled ? 0.65 : 0.25);
    Effects.Tone = Disabled ? MakeColor(56, 56, 56) : MakeColor(112, 111, 110);
    if (Effects.Kind[EffectColor] > 0)
        Source.ColorValue(Group, "Color", Effects.Tone);
    return Effects;
}

static Color
ApplyBackgroundEffects(const StateEffects &Effects, Color Value)
{
    switch (Effects.Kind[EffectIntensity])
    {
        case 1: Value = Shade(Value, Effects.Amount[EffectIntensity], 0.0); break;
        case 2: Value = Darken(Value, Effects.Amount[EffectIntensity], 1.0); break;
        case 3: Value = Lighten(Value, Effects.Amount[EffectIntensity], 1.0); break;
    }
    switch (Effects.Kind[EffectColor])
    {
        case 1: Value = Darken(Value, 0.0, 1.0 - Effects.Amount[EffectColor]); break;
        case 2: Value = Mix(Value, Effects.Tone, Effects.Amount[EffectColor]); break;
        case 3: Value = Tint(Value, Effects.Tone, Effects.Amount[EffectColor]); break;
    }
    return Value;
}

static Color
ApplyForegroundEffects(const StateEffects &Effects, Color Value, const Color &Background)
{
    switch (Effects.Kind[EffectContrast])
    {
        case 1: Value = Mix(Value, Background, Effects.Amount[EffectContrast]); break;
        case 2: Value = Tint(Value, Background, Effects.Amount[EffectContrast]); break;
    }
    return ApplyBackgroundEffects(Effects, Value);
}

static void
LoadSerialized(const Config &Source, const std::string &Group, const Color Defaults[10], const Color DefaultDecoration[2],
               Color Values[10], Color Decoration[2])
{
    for (int i = 0; i < 10; i++)
    {
        Values[i] = Defaults[i];
        Source.ColorValue(Group, SerialKeys[i], Values[i]);
    }
    Decoration[0] = DefaultDecoration[0];
    Decoration[1] = DefaultDecoration[1];
    Source.ColorValue(Group, "DecorationFocus", Decoration[0]);
    Source.ColorValue(Group, "DecorationHover", Decoration[1]);
}

static void
LoadSet(const Config &Source, LNT_COLOR_SET Set, LNT_COLOR_STATE State, ColorSetData &Result)
{
    Color Defaults[10], Values[10], DefaultDecoration[2] = { MakeColor(61, 174, 233), MakeColor(147, 206, 233) };
    Color Decoration[2], TintColor = {};
    std::string Group = SetGroups[Set];
    LNT_COLOR_SET DefaultSet = Set;
    bool HasTint = false;

    if (Set == LntColorSetSelection && State != LntColorStateActive)
    {
        bool ChangeSelection = Source.Boolean("ColorEffects:Inactive", "ChangeSelectionColor",
                                              Source.Boolean("ColorEffects:Inactive", "Enable", true));

        if (State == LntColorStateDisabled || ChangeSelection)
        {
            Group = SetGroups[LntColorSetWindow];
            DefaultSet = LntColorSetWindow;
            if (State == LntColorStateInactive)
            {
                TintColor = MakeColor(61, 174, 233);
                Source.ColorValue(SetGroups[LntColorSetSelection], "BackgroundNormal", TintColor);
                HasTint = true;
            }
        }
    }
    for (int i = 0; i < 10; i++)
        Defaults[i] = MakeColor(DefaultSets[DefaultSet].Values[i][0], DefaultSets[DefaultSet].Values[i][1],
                                DefaultSets[DefaultSet].Values[i][2]);
    if (Set == LntColorSetHeader)
    {
        Color WindowValues[10];
        Color WindowDecoration[2];

        LoadSerialized(Source, SetGroups[LntColorSetWindow], Defaults, DefaultDecoration, WindowValues, WindowDecoration);
        for (int i = 0; i < 10; i++)
            Defaults[i] = WindowValues[i];
        DefaultDecoration[0] = WindowDecoration[0];
        DefaultDecoration[1] = WindowDecoration[1];
    }
    if (State == LntColorStateInactive && Source.HasGroup(Group + "][Inactive"))
        Group += "][Inactive";
    LoadSerialized(Source, Group, Defaults, DefaultDecoration, Values, Decoration);
    if (HasTint)
    {
        Values[SerialBackgroundNormal] = Tint(Values[SerialBackgroundNormal], TintColor, 0.4);
        Values[SerialBackgroundAlternate] = Tint(Values[SerialBackgroundAlternate], TintColor, 0.4);
    }
    if (State != LntColorStateActive)
    {
        StateEffects Effects = LoadEffects(Source, State);

        for (int i = SerialForegroundNormal; i <= SerialForegroundPositive; i++)
            Values[i] = ApplyForegroundEffects(Effects, Values[i], Values[SerialBackgroundNormal]);
        for (auto &Item : Decoration)
            Item = ApplyForegroundEffects(Effects, Item, Values[SerialBackgroundNormal]);
        Values[SerialBackgroundNormal] = ApplyBackgroundEffects(Effects, Values[SerialBackgroundNormal]);
        Values[SerialBackgroundAlternate] = ApplyBackgroundEffects(Effects, Values[SerialBackgroundAlternate]);
    }
    Result.Roles[LntBackgroundNormal] = Values[SerialBackgroundNormal];
    Result.Roles[LntBackgroundAlternate] = Values[SerialBackgroundAlternate];
    for (int i = 0; i < 8; i++)
        Result.Roles[LntForegroundNormal + i] = Values[SerialForegroundNormal + i];
    Result.Roles[LntDecorationFocus] = Decoration[0];
    Result.Roles[LntDecorationHover] = Decoration[1];
    for (int i = 0; i < 6; i++)
        Result.Roles[LntBackgroundActive + i] =
            Tint(Values[SerialBackgroundNormal], Result.Roles[LntForegroundActive + i], 0.3);
}

HLNTCOLORS
CreateColorScheme(const Config &Source)
{
    HLNTCOLORS Scheme = new _LNT_COLOR_SCHEME();
    static const char *const WmKeys[LntWmColorCount] = { "activeBackground",   "activeForeground",   "activeBlend",
                                                         "inactiveBackground", "inactiveForeground", "inactiveBlend" };
    static const struct { const char *Name; ULONG _LNT_COLOR_SCHEME::*Field; } MenuKeys[] =
    {
        { "MenuBackground", &_LNT_COLOR_SCHEME::MenuBackground },
        { "MenuBorder", &_LNT_COLOR_SCHEME::MenuBorder },
        { "MenuSeparator", &_LNT_COLOR_SCHEME::MenuSeparator },
        { "MenuShortcut", &_LNT_COLOR_SCHEME::MenuShortcut },
        { "MenuIcon", &_LNT_COLOR_SCHEME::MenuIcon },
    };

    Scheme->Name = Source.String("General", "Name", Source.String("General", "ColorScheme", std::string()));
    Scheme->Contrast = 0.1 * Source.Number("KDE", "contrast", 7);
    Scheme->FrameContrast = Clamp01(Source.Number("KDE", "frameContrast", 0.2));
    for (int State = 0; State < LntColorStateCount; State++)
        for (int Set = 0; Set < LntColorSetCount; Set++)
            LoadSet(Source, (LNT_COLOR_SET)Set, (LNT_COLOR_STATE)State, Scheme->Sets[State][Set]);
    Scheme->Wm[LntWmActiveBackground] = Scheme->Sets[LntColorStateActive][LntColorSetHeader].Roles[LntBackgroundNormal];
    Scheme->Wm[LntWmActiveForeground] = Scheme->Sets[LntColorStateActive][LntColorSetHeader].Roles[LntForegroundNormal];
    Scheme->Wm[LntWmActiveBlend] = Scheme->Wm[LntWmActiveBackground];
    Scheme->Wm[LntWmInactiveBackground] =
        Scheme->Sets[LntColorStateInactive][LntColorSetHeader].Roles[LntBackgroundNormal];
    Scheme->Wm[LntWmInactiveForeground] =
        Scheme->Sets[LntColorStateInactive][LntColorSetHeader].Roles[LntForegroundInactive];
    Scheme->Wm[LntWmInactiveBlend] = Scheme->Wm[LntWmInactiveBackground];
    for (int i = 0; i < LntWmColorCount; i++)
        Source.ColorValue("WM", WmKeys[i], Scheme->Wm[i]);
    for (const auto &Entry : MenuKeys)
    {
        Color Value;

        if (Source.ColorValue("LiberNT:Shell", Entry.Name, Value))
            Scheme->*Entry.Field = LNT_MENU_COLOR(ToColorRef(Value));
    }
    return Scheme;
}

Color
SchemeColor(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_COLOR_STATE State, LNT_COLOR_ROLE Role)
{
    return Colors->Sets[State][Set].Roles[Role];
}

Color
SchemeShade(HLNTCOLORS Colors, const Color &Base, LNT_SHADE_ROLE Role)
{
    double Contrast = Colors->Contrast < 1.0 ? (Colors->Contrast > -1.0 ? Colors->Contrast : -1.0) : 1.0;
    double Y = Luma(Base), Yi = 1.0 - Y;
    double LightAmount, DarkAmount;

    if (Y < 0.006)
    {
        switch (Role)
        {
            case LntShadeLight: return Shade(Base, 0.05 + 0.95 * Contrast, 0.0);
            case LntShadeMid: return Shade(Base, 0.01 + 0.20 * Contrast, 0.0);
            case LntShadeDark: return Shade(Base, 0.02 + 0.40 * Contrast, 0.0);
            default: return Shade(Base, 0.03 + 0.60 * Contrast, 0.0);
        }
    }
    if (Y > 0.93)
    {
        switch (Role)
        {
            case LntShadeMidlight: return Shade(Base, -0.02 - 0.20 * Contrast, 0.0);
            case LntShadeDark: return Shade(Base, -0.06 - 0.60 * Contrast, 0.0);
            case LntShadeShadow: return Shade(Base, -0.10 - 0.90 * Contrast, 0.0);
            default: return Shade(Base, -0.04 - 0.40 * Contrast, 0.0);
        }
    }
    LightAmount = (0.05 + Y * 0.55) * (0.25 + Contrast * 0.75);
    DarkAmount = -Y * (0.55 + Contrast * 0.35);
    switch (Role)
    {
        case LntShadeLight: return Shade(Base, LightAmount, 0.0);
        case LntShadeMidlight: return Shade(Base, (0.15 + 0.35 * Yi) * LightAmount, 0.0);
        case LntShadeMid: return Shade(Base, (0.35 + 0.15 * Y) * DarkAmount, 0.0);
        case LntShadeDark: return Shade(Base, DarkAmount, 0.0);
        default: return Darken(Shade(Base, DarkAmount, 0.0), 0.5 + 0.3 * Y, 1.0);
    }
}

enum StyleSheetColor
{
    SheetText,
    SheetBackground,
    SheetHighlight,
    SheetHighlightedText,
    SheetPositiveText,
    SheetNeutralText,
    SheetNegativeText,
    SheetSetText,
    SheetSetBackground,
    SheetSetHover,
    SheetSetFocus,
    SheetSetHighlightedText,
    SheetSetPositiveText,
    SheetSetNeutralText,
    SheetSetNegativeText
};

static Color
SetSheetColor(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_COLOR_SET Current, LNT_SVG_STATUS Status, int Which)
{
    const Color *Active = Colors->Sets[LntColorStateActive][Set].Roles;
    const Color *Selection = Colors->Sets[LntColorStateActive][LntColorSetSelection].Roles;
    const Color *Window = Colors->Sets[LntColorStateActive][LntColorSetWindow].Roles;
    const Color *Own = Colors->Sets[LntColorStateActive][Current].Roles;
    bool Selected = Status == LntSvgStatusSelected;

    switch (Which)
    {
        case SheetText:
            if (Selected)
                return Selection[LntForegroundNormal];
            return Status == LntSvgStatusInactive ? Own[LntForegroundInactive] : Own[LntForegroundNormal];
        case SheetBackground: return Selected ? Selection[LntBackgroundNormal] : Window[LntBackgroundNormal];
        case SheetHighlight: return Selection[LntBackgroundNormal];
        case SheetHighlightedText: return Selection[LntForegroundNormal];
        case SheetPositiveText: return Own[LntForegroundPositive];
        case SheetNeutralText: return Own[LntForegroundNeutral];
        case SheetNegativeText: return Own[LntForegroundNegative];
        case SheetSetText: return Selected ? Selection[LntForegroundNormal] : Active[LntForegroundNormal];
        case SheetSetBackground: return Selected ? Selection[LntBackgroundNormal] : Active[LntBackgroundNormal];
        case SheetSetHover: return Active[LntDecorationHover];
        case SheetSetFocus: return Active[LntDecorationFocus];
        case SheetSetHighlightedText: return Selection[LntForegroundNormal];
        case SheetSetPositiveText: return Active[LntForegroundPositive];
        case SheetSetNeutralText: return Active[LntForegroundNeutral];
        default: return Active[LntForegroundNegative];
    }
}

std::string
SvgStyleSheet(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_SVG_STATUS Status)
{
    static const char *const Common[] = { "Text", "Background", "Highlight", "HighlightedText",
                                          "PositiveText", "NeutralText", "NegativeText" };
    static const char *const Suffixes[] = { "Text", "Background", "Hover", "Focus", "HighlightedText",
                                            "PositiveText", "NeutralText", "NegativeText" };
    static const struct
    {
        const char *Name;
        LNT_COLOR_SET Set;
    } Groups[] = { { "Button", LntColorSetButton },
                   { "View", LntColorSetView },
                   { "Tooltip", LntColorSetTooltip },
                   { "Complementary", LntColorSetComplementary },
                   { "Header", LntColorSetHeader } };
    LNT_COLOR_SET Current = Set == LntColorSetSelection ? LntColorSetWindow : Set;
    const Color *Own = Colors->Sets[LntColorStateActive][Current].Roles;
    std::string Sheet;

    for (int i = 0; i < 7; i++)
        Sheet += std::string(".ColorScheme-") + Common[i] + "{color:" +
                 ToHexName(SetSheetColor(Colors, Current, Current, Status, i)) + ";}";
    for (const auto &Group : Groups)
        for (int i = 0; i < 8; i++)
            Sheet += std::string(".ColorScheme-") + Group.Name + Suffixes[i] + "{color:" +
                     ToHexName(SetSheetColor(Colors, Group.Set, Current, Status, SheetSetText + i)) + ";}";
    Sheet += ".ColorScheme-Frame{color:" +
             ToHexName(Mix(Own[LntBackgroundNormal], Own[LntForegroundNormal], Colors->FrameContrast)) + ";}";
    return Sheet;
}

}
