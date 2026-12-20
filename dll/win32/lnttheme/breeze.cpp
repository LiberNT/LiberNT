/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Breeze widget style: palette, painter and control rendering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define _USE_MATH_DEFINES
#include "lntthemep.h"
#include "breeze.h"
#include "painter.h"

#include <plutovg.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace LntTheme
{

namespace
{

const double FrameRadius = 5.0;
const double PenFrame = 1.001;
const double PenShadow = 1.001;
const double HighlightAlpha = 0.3;
const double CheckBoxRadius = 4.0;

struct RectF
{
    double X;
    double Y;
    double W;
    double H;

    RectF Adjusted(double Left, double Top, double Right, double Bottom) const
    {
        return RectF{ X + Left, Y + Top, W - Left + Right, H - Top + Bottom };
    }

    double CenterX() const
    {
        return X + W / 2.0;
    }

    double CenterY() const
    {
        return Y + H / 2.0;
    }
};

Color
WithAlpha(Color Value, double Alpha)
{
    if (Alpha >= 0.0 && Alpha < 1.0)
        Value.A = Alpha * Value.A;
    return Quantize(Value);
}

Color
ScaleValue(const Color &Value, int Numerator, int Denominator)
{
    return ScaleHsvValue(Value, Numerator, Denominator);
}

Color
Lighter(const Color &Value, int Factor)
{
    if (Factor <= 0 || Factor == 100)
        return Value;
    if (Factor < 100)
        return ScaleValue(Value, 100, 10000 / Factor);
    return ScaleValue(Value, Factor, 100);
}

Color
Darker(const Color &Value, int Factor)
{
    if (Factor <= 0 || Factor == 100)
        return Value;
    if (Factor < 100)
        return Lighter(Value, 10000 / Factor);
    return ScaleValue(Value, 100, Factor);
}

class Painter
{
public:
    Painter(Pixels &Target, double Scale)
        : m_Painter(LntPainterCreate(Target.Data.data(), Target.Width, Target.Height, Scale))
    {
    }

    ~Painter()
    {
        LntPainterDestroy(m_Painter);
    }

    Painter(const Painter &) = delete;
    Painter &operator=(const Painter &) = delete;

    bool Valid() const
    {
        return m_Painter != nullptr;
    }

    void SetPen(const Color &Value, double Width, plutovg_line_join_t Join = PLUTOVG_LINE_JOIN_BEVEL,
                bool RoundCap = false)
    {
        const double Rgba[4] = { Value.R, Value.G, Value.B, Value.A };

        LntPainterSetPen(m_Painter, Rgba, Width,
                         Join == PLUTOVG_LINE_JOIN_MITER  ? LntPenJoinMiter
                         : Join == PLUTOVG_LINE_JOIN_ROUND ? LntPenJoinRound
                                                           : LntPenJoinBevel,
                         RoundCap ? LntPenCapRound : LntPenCapSquare);
    }

    void NoPen()
    {
        LntPainterSetNoPen(m_Painter);
    }

    void SetBrush(const Color &Value)
    {
        const double Rgba[4] = { Value.R, Value.G, Value.B, Value.A };

        LntPainterSetBrush(m_Painter, Rgba);
    }

    void NoBrush()
    {
        LntPainterSetNoBrush(m_Painter);
    }

    void SetOpacity(double Opacity)
    {
        LntPainterSetOpacity(m_Painter, Opacity);
    }

    void RoundedRect(const RectF &Rect, double Radius)
    {
        LntPainterRoundedRect(m_Painter, Rect.X, Rect.Y, Rect.W, Rect.H, Radius);
    }

    void Rect(const RectF &Rect)
    {
        LntPainterRect(m_Painter, Rect.X, Rect.Y, Rect.W, Rect.H);
    }

    void CornerRect(const RectF &Rect, unsigned Corners, double Radius)
    {
        LntPainterCornerRect(m_Painter, Rect.X, Rect.Y, Rect.W, Rect.H, Corners, Radius);
    }

    void Ellipse(const RectF &Rect)
    {
        LntPainterEllipse(m_Painter, Rect.X, Rect.Y, Rect.W, Rect.H);
    }

    void Polyline(const double *Points, int Count)
    {
        LntPainterPolyline(m_Painter, Points, Count);
    }

    void Rotate45(double CenterX, double CenterY)
    {
        LntPainterRotate(m_Painter, 45.0, CenterX, CenterY);
    }

    void ResetRotation()
    {
        LntPainterResetTransform(m_Painter);
    }

private:
    LNT_PAINTER *m_Painter;
};

struct State
{
    bool Enabled;
    bool Active;
    bool Hover;
    bool Down;
    bool Checked;
    bool Mixed;
    bool Default;
    bool Focus;
};

State
ParseState(const std::string &Text)
{
    State Result;

    Result.Enabled = Text.find("disabled") == std::string::npos;
    Result.Active = Text.find("inactive") == std::string::npos;
    Result.Hover = Result.Enabled && Text.find("hot") != std::string::npos;
    Result.Down = Result.Enabled && Text.find("pressed") != std::string::npos;
    Result.Checked = Text.find("checked") != std::string::npos;
    Result.Mixed = Text.find("mixed") != std::string::npos;
    Result.Default = Text.find("default") != std::string::npos;
    Result.Focus = Text.find("focus") != std::string::npos;
    return Result;
}

int
Group(const State &Value)
{
    return !Value.Enabled ? BreezeGroupDisabled : Value.Active ? BreezeGroupActive : BreezeGroupInactive;
}

RectF
Stroked(const RectF &Rect, double Width = PenFrame)
{
    double Half = 0.5 * Width;

    return Rect.Adjusted(Half, Half, -Half, -Half);
}

void
DrawButton(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds)
{
    int Current = Group(Value);
    const Color &Button = Palette.Roles[Current][BreezeButton];
    const Color &ButtonText = Palette.Roles[Current][BreezeButtonText];
    const Color &Highlight = Palette.Roles[Value.Enabled ? BreezeGroupActive : BreezeGroupDisabled][BreezeHighlight];
    Color Outline = Mix(Button, ButtonText, Palette.FrameContrast);
    Color Fill = Button, Pen = Outline;
    RectF Shadowed = Bounds.Adjusted(PenShadow, PenShadow, -PenShadow, -PenShadow);

    if (Value.Down && Value.Enabled)
        Fill = Mix(Button, Highlight, 0.3);
    else if (Value.Checked)
        Fill = Mix(Button, ButtonText, 0.125);
    else if (Value.Default)
    {
        Fill = Mix(Button, Highlight, 0.2);
        Pen = Mix(Highlight, Outline, 0.5);
    }
    if ((Value.Hover || Value.Focus || Value.Down) && Value.Enabled)
        Pen = Highlight;
    if (Value.Enabled && !Value.Down && !Value.Checked)
    {
        double Half = 0.5 * PenShadow;

        Paint.SetPen(Color{ 0, 0, 0, 0.125 }, PenShadow);
        Paint.NoBrush();
        Paint.RoundedRect(Shadowed.Adjusted(Half, Half, -Half, Half), FrameRadius - PenShadow / 2.0);
    }
    Paint.SetBrush(Fill);
    Paint.SetPen(Pen, PenFrame);
    Paint.RoundedRect(Stroked(Shadowed), FrameRadius - 0.5);
}

void
DrawCheckBox(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds)
{
    int Current = Group(Value);
    const Color &Highlight = Palette.Roles[Current][BreezeHighlight];
    const Color &Text = Palette.Roles[Current][BreezeText];
    RectF Frame = Bounds.Adjusted(2, 2, -2, -2);
    bool On = Value.Checked || Value.Mixed;

    Paint.SetPen(On ? Highlight
                    : Mix(Palette.Roles[Current][BreezeWindow], Palette.Roles[Current][BreezeWindowText],
                          Palette.FrameContrast),
                 PenFrame);
    Paint.SetBrush(Darker(Palette.Roles[Current][BreezeButton], Value.Down ? 110 : 100));
    Paint.RoundedRect(Stroked(Frame), CheckBoxRadius);
    if (On)
    {
        Paint.SetBrush(WithAlpha(Highlight, HighlightAlpha));
        Paint.RoundedRect(Stroked(Frame), CheckBoxRadius);
    }
    if (Value.Hover)
    {
        Paint.SetPen(Palette.Focus[Current], PenFrame);
        Paint.NoBrush();
        Paint.RoundedRect(Frame.Adjusted(0.5, 0.5, -0.5, -0.5), CheckBoxRadius);
    }
    if (Value.Mixed)
    {
        double CenterX = Frame.CenterX() - 1.0, CenterY = Frame.CenterY() - 1.0;

        Paint.NoPen();
        Paint.SetBrush(Text);
        Paint.Rect(RectF{ CenterX - 4.0, CenterY, 2.0, 2.0 });
        Paint.Rect(RectF{ CenterX, CenterY, 2.0, 2.0 });
        Paint.Rect(RectF{ CenterX + 4.0, CenterY, 2.0, 2.0 });
    }
    else if (Value.Checked)
    {
        const double Points[] = { Frame.X + 4.0, Frame.CenterY(), Frame.CenterX() - 1.0, Frame.Y + Frame.H - 5.0,
                                  Frame.CenterX() + 4.5, Frame.Y + 5.5 };

        Paint.NoBrush();
        Paint.SetPen(Text, PenFrame * 2.0, PLUTOVG_LINE_JOIN_MITER);
        Paint.Polyline(Points, 3);
    }
}

void
DrawRadio(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds)
{
    int Current = Group(Value);
    const Color &Highlight = Palette.Roles[Current][BreezeHighlight];
    RectF Frame = Bounds.Adjusted(2.5, 2.5, -2.5, -2.5);
    RectF Inner = Bounds.Adjusted(1, 1, -1, -1);

    Paint.SetPen(Value.Checked ? Highlight
                               : Mix(Palette.Roles[Current][BreezeWindow], Palette.Roles[Current][BreezeWindowText],
                                     Palette.FrameContrast),
                 PenFrame);
    Paint.SetBrush(Darker(Palette.Roles[Current][BreezeButton], Value.Down ? 110 : 100));
    Paint.Ellipse(Frame);
    if (Value.Checked)
    {
        Paint.SetBrush(WithAlpha(Highlight, HighlightAlpha));
        Paint.Ellipse(Frame);
    }
    if (Value.Hover)
    {
        Paint.SetPen(Palette.Focus[Current], PenFrame);
        Paint.NoBrush();
        Paint.Ellipse(Inner.Adjusted(1.5, 1.5, -1.5, -1.5));
    }
    if (Value.Checked)
    {
        int Radius = (int)(((std::min)(Inner.W, Inner.H) - 12.0) / 2.0);

        Paint.NoPen();
        Paint.SetBrush(Palette.Roles[Current][BreezeText]);
        Paint.Ellipse(RectF{ Inner.CenterX() - Radius, Inner.CenterY() - Radius, 2.0 * Radius, 2.0 * Radius });
    }
}

const unsigned CornerTopLeft = 1, CornerTopRight = 2, AllCorners = 15;

Color
FrameOutline(const BreezePalette &Palette, int Current, bool Hover, bool Focus)
{
    if (Focus)
        return Palette.Focus[Current];
    if (Hover)
        return Palette.Hover[Current];
    return Mix(Palette.Roles[Current][BreezeWindow], Palette.Roles[Current][BreezeWindowText], Palette.FrameContrast);
}

Color
FrameBackground(const BreezePalette &Palette, int Current)
{
    return Mix(Palette.Roles[Current][BreezeWindow], Palette.Roles[Current][BreezeBase], 0.3);
}

void
DrawFrame(Painter &Paint, const RectF &Bounds, const Color &Fill, const Color &Outline)
{
    Paint.SetBrush(Fill);
    Paint.SetPen(Outline, 1.0);
    Paint.RoundedRect(Stroked(Bounds), FrameRadius - 0.5);
}

void
DrawLineEdit(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds)
{
    int Current = Group(Value);

    DrawFrame(Paint, Bounds, Palette.Roles[Current][BreezeBase],
              FrameOutline(Palette, Current, Value.Hover, Value.Focus && Value.Enabled));
}

void
DrawGroupBox(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds)
{
    int Current = Group(Value);

    DrawFrame(Paint, Bounds, FrameBackground(Palette, Current), FrameOutline(Palette, Current, false, false));
}

void
DrawTabPane(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds)
{
    int Current = Group(Value);

    Paint.SetBrush(FrameBackground(Palette, Current));
    Paint.SetPen(FrameOutline(Palette, Current, false, false), 1.0);
    Paint.CornerRect(Stroked(Bounds.Adjusted(1, 1, -1, -1)), AllCorners & ~CornerTopLeft, FrameRadius - 0.5);
}

Color
Overlay(const Color &Base, const Color &Paint)
{
    return Color{ Base.R * (1.0 - Paint.A) + Paint.R * Paint.A, Base.G * (1.0 - Paint.A) + Paint.G * Paint.A,
                  Base.B * (1.0 - Paint.A) + Paint.B * Paint.A, 1.0 };
}

Color
Transparentized(Color Value, double Alpha)
{
    Value.A = Alpha;
    return Quantize(Value);
}

RectF
CenteredBand(const RectF &Bounds, double Thickness, bool Vertical)
{
    if (Vertical)
        return RectF{ Bounds.X + std::floor((Bounds.W - Thickness) / 2.0), Bounds.Y, Thickness, Bounds.H };
    return RectF{ Bounds.X, Bounds.Y + std::floor((Bounds.H - Thickness) / 2.0), Bounds.W, Thickness };
}

void
DrawGroove(Painter &Paint, const BreezePalette &Palette, int Current, const RectF &Rect, const Color &Foreground)
{
    Paint.SetPen(Transparentized(Foreground, Palette.FrameContrast), PenFrame);
    Paint.SetBrush(Overlay(Palette.Roles[Current][BreezeWindow], WithAlpha(Foreground, 0.7)));
    Paint.RoundedRect(Rect.Adjusted(0.5, 0.5, -0.5, -0.5), 3.0);
}

void
DrawSliderHandle(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds)
{
    int Current = Group(Value);
    double Side = (std::min)(Bounds.W, Bounds.H);
    RectF Frame = RectF{ Bounds.X + std::floor((Bounds.W - Side) / 2.0), Bounds.Y + std::floor((Bounds.H - Side) / 2.0),
                         Side, Side }.Adjusted(1, 1, -1, -1);
    Color Outline = Mix(Palette.Roles[Current][BreezeButton], Palette.Roles[Current][BreezeButtonText],
                        Palette.FrameContrast);

    if (Value.Hover)
        Outline = Palette.Hover[Current];
    else if (Value.Focus && Value.Enabled)
        Outline = Palette.Focus[Current];
    if (!Value.Down)
    {
        double Half = 0.5 * PenShadow;

        Paint.Rotate45(Frame.CenterX(), Frame.CenterY());
        Paint.SetPen(Color{ 0, 0, 0, 0.125 }, 1.0);
        Paint.NoBrush();
        Paint.RoundedRect(Frame.Adjusted(Half, Half, Half, -Half), Frame.W / 2.0 - Half);
        Paint.ResetRotation();
    }
    Paint.SetPen(Outline, PenFrame);
    Paint.SetBrush(Palette.Roles[Current][BreezeButton]);
    Paint.Ellipse(Stroked(Frame));
}

void
DrawScrollTrack(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds, bool Vertical)
{
    int Current = Group(Value);

    Paint.NoPen();
    Paint.SetBrush(Palette.Roles[Current][BreezeBase]);
    Paint.Rect(Bounds);
    Paint.SetBrush(WithAlpha(Palette.Roles[Current][BreezeText], Palette.FrameContrast));
    Paint.Rect(Vertical ? RectF{ Bounds.X, Bounds.Y, 1.0, Bounds.H } : RectF{ Bounds.X, Bounds.Y, Bounds.W, 1.0 });
}

void
DrawScrollHandle(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds, bool Vertical,
                 bool BarHovered)
{
    int Current = Group(Value);
    RectF Area = Vertical ? Bounds.Adjusted(1, 0, 0, 0) : Bounds.Adjusted(0, 1, 0, 0);
    RectF Handle = Vertical ? RectF{ Area.X + std::floor((Area.W - 8.0) / 2.0), Area.Y, 8.0, Area.H }
                            : RectF{ Area.X, Area.Y + std::floor((Area.H - 8.0) / 2.0), Area.W, 8.0 };
    Color Handle8 = Value.Hover ? Palette.Hover[Current] : WithAlpha(Palette.Roles[Current][BreezeWindowText], 0.5);

    Handle8 = WithAlpha(Handle8, 0.7 + 0.3 * (Value.Hover || BarHovered ? 1.0 : 0.0));
    Paint.SetPen(Transparentized(Handle8, Palette.FrameContrast), PenFrame);
    Paint.SetBrush(Overlay(Palette.Roles[Current][BreezeWindow], WithAlpha(Handle8, 0.5)));
    Paint.RoundedRect(Stroked(Handle), 0.5 * (std::min)((std::min)(Handle.W, Handle.H), 8.0));
}

void
DrawDecorationButton(Painter &Paint, const BreezePalette &Palette, const std::string &StateText, const RectF &Bounds)
{
    bool Hover = StateText.find("hot") != std::string::npos, Pressed = StateText.find("pressed") != std::string::npos;
    bool Inactive = StateText.find("inactive") != std::string::npos, Close = StateText.find("close") != std::string::npos;
    int Window = Inactive ? 1 : 0;
    const Color &Title = Palette.Title[Window], &Text = Palette.TitleText[Window];
    double Side = (std::min)((std::min)(Bounds.W, Bounds.H), 20.0);
    double Unit = Side / 20.0, X = Bounds.X + std::floor((Bounds.W - Side) / 2.0) + Unit,
           Y = Bounds.Y + std::floor((Bounds.H - Side) / 2.0) + Unit;
    Color Background{ 0, 0, 0, 0 }, Foreground = Text;
    auto Point = [&](double U, double V, double *Out) {
        Out[0] = X + U * Unit;
        Out[1] = Y + V * Unit;
    };

    if (Pressed)
    {
        Background = Close ? Darker(Palette.Warning, 200) : Mix(Title, Text, 0.3);
        Foreground = Title;
    }
    else if (Hover)
    {
        Background = Close ? (Inactive ? Palette.Warning : Lighter(Palette.Warning, 150)) : Text;
        Foreground = Title;
    }
    if (Background.A > 0.0)
    {
        Paint.NoPen();
        Paint.SetBrush(Background);
        Paint.Ellipse(RectF{ X, Y, 18.0 * Unit, 18.0 * Unit });
    }
    Paint.NoBrush();
    Paint.SetPen(Foreground, PenFrame * (std::max)(1.0, 20.0 / Side) * Unit, PLUTOVG_LINE_JOIN_MITER, true);
    if (Close)
    {
        double Line[4];

        Point(5, 5, Line);
        Point(13, 13, Line + 2);
        Paint.Polyline(Line, 2);
        Point(13, 5, Line);
        Point(5, 13, Line + 2);
        Paint.Polyline(Line, 2);
    }
    else if (StateText.find("restore") != std::string::npos)
    {
        double Shape[10];

        Point(4, 9, Shape);
        Point(9, 4, Shape + 2);
        Point(14, 9, Shape + 4);
        Point(9, 14, Shape + 6);
        Point(4, 9, Shape + 8);
        Paint.SetPen(Foreground, PenFrame * (std::max)(1.0, 20.0 / Side) * Unit, PLUTOVG_LINE_JOIN_ROUND, true);
        Paint.Polyline(Shape, 5);
    }
    else if (StateText.find("maximize") != std::string::npos || StateText.find("minimize") != std::string::npos)
    {
        bool Up = StateText.find("maximize") != std::string::npos;
        double Shape[6];

        Point(4, Up ? 11 : 7, Shape);
        Point(9, Up ? 6 : 12, Shape + 2);
        Point(14, Up ? 11 : 7, Shape + 4);
        Paint.Polyline(Shape, 3);
    }
}

void
DrawArrow(Painter &Paint, const RectF &Rect, const Color &Value, char Direction)
{
    int Size = (std::min)((std::min)((int)std::lround(Rect.W), (int)std::lround(Rect.H)), 10);
    double Offset = PenFrame / 2.0, Center = Size / 2.0, Max = Size * 0.75, Min = Size / 4.0, Shift = 0.0;
    double X = Rect.X + (Rect.W - Size) / 2.0, Y = Rect.Y + (Rect.H - Size) / 2.0;
    double Points[6];

    if (Size <= 0)
        return;
    if (Size % 4 == 2)
        Shift = 0.5;
    else if (Size % 4 == 1)
        Shift = -0.25;
    else if (Size % 4 == 3)
        Shift = 0.25;
    switch (Direction)
    {
        case 'u':
        {
            const double Up[6] = { Offset, Max - Offset - Shift, Center, Min - Shift, Size - Offset, Max - Offset - Shift };
            memcpy(Points, Up, sizeof(Points));
            break;
        }
        case 'l':
        {
            const double Left[6] = { Max - Offset - Shift, Offset, Min - Shift, Center, Max - Offset - Shift, Size - Offset };
            memcpy(Points, Left, sizeof(Points));
            break;
        }
        case 'r':
        {
            const double Right[6] = { Min + Offset + Shift, Offset, Max + Shift, Center, Min + Offset + Shift, Size - Offset };
            memcpy(Points, Right, sizeof(Points));
            break;
        }
        default:
        {
            const double Down[6] = { Offset, Min + Offset + Shift, Center, Max + Shift, Size - Offset, Min + Offset + Shift };
            memcpy(Points, Down, sizeof(Points));
            break;
        }
    }
    for (int i = 0; i < 3; i++)
    {
        Points[2 * i] += X;
        Points[2 * i + 1] += Y;
    }
    Paint.NoBrush();
    Paint.SetPen(Value, PenFrame, PLUTOVG_LINE_JOIN_MITER);
    Paint.Polyline(Points, 3);
}

Color
ArrowColor(const BreezePalette &Palette, int Current, const std::string &StateText, const State &Value)
{
    BreezeRole Text = BreezeWindowText, Back = BreezeWindow;

    if (StateText.find("button") != std::string::npos)
    {
        Text = BreezeButtonText;
        Back = BreezeButton;
    }
    else if (StateText.find("view") != std::string::npos)
    {
        Text = BreezeText;
        Back = BreezeBase;
    }
    if (Value.Hover)
        return Palette.Hover[Current];
    return Mix(Palette.Roles[Current][Text], Palette.Roles[Current][Back], 0.15);
}

void
DrawFocusRect(Painter &Paint, const RectF &Rect, const Color &Fill, const Color &Outline)
{
    Paint.SetBrush(Fill);
    Paint.SetPen(Outline, 1.0);
    Paint.RoundedRect(Stroked(Rect), FrameRadius - 0.5);
}

void
DrawSquareFrame(Painter &Paint, const RectF &Rect, const Color &Fill, const Color &Outline)
{
    Paint.NoPen();
    Paint.SetBrush(Fill);
    Paint.Rect(Rect);
    Paint.SetBrush(Outline);
    Paint.Rect(RectF{ Rect.X, Rect.Y, Rect.W, 1.0 });
    Paint.Rect(RectF{ Rect.X, Rect.Y + Rect.H - 1.0, Rect.W, 1.0 });
    Paint.Rect(RectF{ Rect.X, Rect.Y + 1.0, 1.0, Rect.H - 2.0 });
    Paint.Rect(RectF{ Rect.X + Rect.W - 1.0, Rect.Y + 1.0, 1.0, Rect.H - 2.0 });
}

void
DrawHeader(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Rect, bool Last)
{
    int Current = Group(Value);
    const Color &Normal = Palette.Roles[Current][BreezeButton];
    Color Line = WithAlpha(Palette.Roles[Current][BreezeWindowText], Palette.FrameContrast);

    Paint.NoPen();
    Paint.SetBrush(Value.Down ? Mix(Normal, Palette.Focus[Current], 0.2)
                   : Value.Hover ? Mix(Normal, Palette.Hover[Current], 0.2)
                                 : Normal);
    Paint.Rect(Rect);
    Paint.SetBrush(Line);
    Paint.Rect(RectF{ Rect.X, Rect.Y + Rect.H - 1.0, Rect.W, 1.0 });
    if (!Last)
        Paint.Rect(RectF{ Rect.X + Rect.W - 1.0, Rect.Y, 1.0, Rect.H - 1.0 });
}

void
DrawItemView(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Rect, bool Selected)
{
    int Current = !Value.Enabled ? BreezeGroupDisabled : Value.Active ? BreezeGroupActive : BreezeGroupInactive;
    Color Fill = Palette.Roles[Current][BreezeHighlight], Outline;

    if (!Selected && !Value.Hover)
        return;
    if (Value.Hover)
        Fill = Selected ? Lighter(Fill, 110) : WithAlpha(Fill, 0.3);
    Outline = Fill;
    Outline.A = Selected ? 1.0 : 0.8;
    DrawFocusRect(Paint, Rect.Adjusted(2, 1, -2, -1), Fill, Quantize(Outline));
}

void
DrawTab(Painter &Paint, const BreezePalette &Palette, const State &Value, const RectF &Bounds, bool First, bool Last,
        bool Selected)
{
    int Current = Group(Value);
    const Color &Window = Palette.Roles[Current][BreezeWindow];
    RectF Frame = Bounds;

    if (Selected)
    {
        RectF Highlight;

        Frame = Frame.Adjusted(0, 0, 0, 2);
        Highlight = RectF{ Frame.X, Frame.Y, Frame.W, 3.0 };
        Paint.SetBrush(Window);
        Paint.SetPen(Mix(Window, Palette.Roles[Current][BreezeWindowText], Palette.FrameContrast), PenFrame);
        Paint.CornerRect(Stroked(Frame), CornerTopLeft | CornerTopRight, FrameRadius - 0.5);
        Paint.NoPen();
        Paint.SetBrush(Palette.Roles[Current][BreezeHighlight]);
        Paint.CornerRect(Highlight, CornerTopLeft | CornerTopRight, FrameRadius);
        return;
    }
    if (!Last)
        Frame = Frame.Adjusted(0, 0, 1, 0);
    Frame = Frame.Adjusted(0, 0, 0, 1 - PenFrame);
    Paint.NoPen();
    Paint.SetBrush(Value.Hover ? WithAlpha(Palette.Hover[Current], 0.2) : Darker(Window, 120));
    Paint.CornerRect(Frame, (First ? CornerTopLeft : 0) | (Last ? CornerTopRight : 0), FrameRadius);
}

}

void
MakeBreezePalette(HLNTCOLORS Colors, BreezePalette &Palette)
{
    static const LNT_COLOR_STATE States[BreezeGroupCount] = { LntColorStateActive, LntColorStateInactive,
                                                               LntColorStateDisabled };

    Palette.FrameContrast = Colors->FrameContrast;
    for (int Index = 0; Index < BreezeGroupCount; Index++)
    {
        LNT_COLOR_STATE State = States[Index];
        Color *Roles = Palette.Roles[Index];
        Color Window = SchemeColor(Colors, LntColorSetWindow, State, LntBackgroundNormal);

        Roles[BreezeWindow] = Window;
        Roles[BreezeWindowText] = SchemeColor(Colors, LntColorSetWindow, State, LntForegroundNormal);
        Roles[BreezeBase] = SchemeColor(Colors, LntColorSetView, State, LntBackgroundNormal);
        Roles[BreezeText] = SchemeColor(Colors, LntColorSetView, State, LntForegroundNormal);
        Roles[BreezeButton] = SchemeColor(Colors, LntColorSetButton, State, LntBackgroundNormal);
        Roles[BreezeButtonText] = SchemeColor(Colors, LntColorSetButton, State, LntForegroundNormal);
        Roles[BreezeHighlight] = SchemeColor(Colors, LntColorSetSelection, State, LntBackgroundNormal);
        Roles[BreezeHighlightedText] = SchemeColor(Colors, LntColorSetSelection, State, LntForegroundNormal);
        Roles[BreezeToolTipBase] = SchemeColor(Colors, LntColorSetTooltip, LntColorStateActive, LntBackgroundNormal);
        Roles[BreezeToolTipText] = SchemeColor(Colors, LntColorSetTooltip, LntColorStateActive, LntForegroundNormal);
        Roles[BreezePlaceholderText] = SchemeColor(Colors, LntColorSetView, State, LntForegroundInactive);
        Roles[BreezeLight] = SchemeShade(Colors, Window, LntShadeLight);
        Roles[BreezeMidlight] = SchemeShade(Colors, Window, LntShadeMidlight);
        Roles[BreezeMid] = SchemeShade(Colors, Window, LntShadeMid);
        Roles[BreezeDark] = SchemeShade(Colors, Window, LntShadeDark);
        Roles[BreezeShadow] = SchemeShade(Colors, Window, LntShadeShadow);
        Roles[BreezeAlternateBase] = SchemeColor(Colors, LntColorSetView, State, LntBackgroundAlternate);
        Roles[BreezeLink] = SchemeColor(Colors, LntColorSetView, State, LntForegroundLink);
        Roles[BreezeLinkVisited] = SchemeColor(Colors, LntColorSetView, State, LntForegroundVisited);
        Palette.Focus[Index] = SchemeColor(Colors, LntColorSetView, State, LntDecorationFocus);
        Palette.Hover[Index] = SchemeColor(Colors, LntColorSetView, State, LntDecorationHover);
        Palette.Neutral[Index] = SchemeColor(Colors, LntColorSetView, State, LntForegroundNeutral);
        Palette.Negative[Index] = SchemeColor(Colors, LntColorSetView, State, LntForegroundNegative);
    }
    for (int Index = 0; Index < 2; Index++)
    {
        LNT_COLOR_STATE State = Index ? LntColorStateInactive : LntColorStateActive;

        Palette.Title[Index] = SchemeColor(Colors, LntColorSetHeader, State, LntBackgroundNormal);
        Palette.TitleText[Index] = SchemeColor(Colors, LntColorSetHeader, State, LntForegroundNormal);
    }
    Palette.Warning = SchemeColor(Colors, LntColorSetHeader, LntColorStateInactive, LntForegroundNegative);
}

bool
RenderBreezeControl(const BreezePalette &Palette, const std::string &Control, const std::string &StateText, INT Width,
                    INT Height, double Scale, Pixels &Target)
{
    State Value = ParseState(StateText);
    RectF Bounds{ 0.0, 0.0, Width / Scale, Height / Scale };

    Target.Resize(Width, Height);
    Painter Paint(Target, Scale);
    if (!Paint.Valid())
        return false;
    if (Control == "button")
        DrawButton(Paint, Palette, Value, Bounds);
    else if (Control == "checkbox")
        DrawCheckBox(Paint, Palette, Value, Bounds);
    else if (Control == "radio")
        DrawRadio(Paint, Palette, Value, Bounds);
    else if (Control == "lineedit")
        DrawLineEdit(Paint, Palette, Value, Bounds);
    else if (Control == "base" || Control == "framebackground")
    {
        Paint.NoPen();
        Paint.SetBrush(Control == "base" ? Palette.Roles[Group(Value)][BreezeBase] : FrameBackground(Palette, Group(Value)));
        Paint.Rect(Bounds);
    }
    else if (Control == "window")
    {
        Paint.NoPen();
        Paint.SetBrush(Palette.Roles[Group(Value)][BreezeWindow]);
        Paint.Rect(Bounds);
    }
    else if (Control == "groupbox")
        DrawGroupBox(Paint, Palette, Value, Bounds);
    else if (Control == "tabpane")
        DrawTabPane(Paint, Palette, Value, Bounds);
    else if (Control == "slidergroove" || Control == "progressgroove" || Control == "progresscontents")
    {
        bool Vertical = StateText.find("vertical") != std::string::npos;
        int Current = Group(Value);
        Color Foreground = Control == "progresscontents" ? Palette.Roles[Current][BreezeHighlight]
                                                         : WithAlpha(Palette.Roles[Current][BreezeWindowText], 0.2);

        DrawGroove(Paint, Palette, Current, CenteredBand(Bounds, 6.0, Vertical), Foreground);
    }
    else if (Control == "sliderhandle")
        DrawSliderHandle(Paint, Palette, Value, Bounds);
    else if (Control == "titlebar" || Control == "frameborder")
    {
        int Window = StateText.find("inactive") != std::string::npos ? 1 : 0;

        Paint.NoPen();
        Paint.SetBrush(Palette.Title[Window]);
        if (Control == "titlebar")
            Paint.CornerRect(Bounds, CornerTopLeft | CornerTopRight, FrameRadius);
        else
            Paint.Rect(Bounds);
    }
    else if (Control == "decobutton")
        DrawDecorationButton(Paint, Palette, StateText, Bounds);
    else if (Control == "arrow")
    {
        char Direction = StateText.find("up") != std::string::npos      ? 'u'
                         : StateText.find("left") != std::string::npos  ? 'l'
                         : StateText.find("right") != std::string::npos ? 'r'
                                                                         : 'd';

        DrawArrow(Paint, Bounds, ArrowColor(Palette, Group(Value), StateText, Value), Direction);
    }
    else if (Control == "header")
        DrawHeader(Paint, Palette, Value, Bounds, StateText.find("last") != std::string::npos);
    else if (Control == "tooltip")
    {
        const Color &Base = Palette.Roles[BreezeGroupActive][BreezeToolTipBase];

        DrawSquareFrame(Paint, Bounds, Base,
                        Mix(Base, Palette.Roles[BreezeGroupActive][BreezeToolTipText], Palette.FrameContrast));
    }
    else if (Control == "menuframe")
        DrawSquareFrame(Paint, Bounds, FrameBackground(Palette, Group(Value)),
                        FrameOutline(Palette, Group(Value), false, false));
    else if (Control == "menuitem")
    {
        int Current = Group(Value);
        const Color &Focus = Palette.Focus[Current];

        if (Value.Down)
            DrawFocusRect(Paint, Bounds, Focus, Focus);
        else if (Value.Hover)
            DrawFocusRect(Paint, Bounds, WithAlpha(Focus, 0.3),
                          Mix(Focus, Palette.Roles[Current][BreezeWindowText], 0.15));
    }
    else if (Control == "separator")
    {
        Paint.NoPen();
        Paint.SetBrush(FrameOutline(Palette, Group(Value), false, false));
        Paint.Rect(RectF{ Bounds.X, Bounds.Y + std::floor(Bounds.H / 2.0), Bounds.W, 1.0 });
    }
    else if (Control == "itemview")
        DrawItemView(Paint, Palette, Value, Bounds, StateText.find("selected") != std::string::npos);
    else if (Control == "tick")
    {
        Paint.NoPen();
        Paint.SetBrush(Mix(Palette.Roles[Group(Value)][BreezeWindow], Palette.Roles[Group(Value)][BreezeWindowText],
                           Palette.FrameContrast));
        Paint.Rect(Bounds);
    }
    else if (Control == "none")
    {
    }
    else if (Control == "scrolltrack")
        DrawScrollTrack(Paint, Palette, Value, Bounds, StateText.find("vertical") != std::string::npos);
    else if (Control == "scrollthumb")
    {
        bool Vertical = StateText.find("vertical") != std::string::npos;

        DrawScrollTrack(Paint, Palette, Value, Bounds, Vertical);
        DrawScrollHandle(Paint, Palette, Value, Bounds, Vertical, StateText.find("barhot") != std::string::npos);
    }
    else if (Control == "scrollhandle")
        DrawScrollHandle(Paint, Palette, Value, Bounds, StateText.find("vertical") != std::string::npos,
                         StateText.find("barhot") != std::string::npos);
    else if (Control == "tab")
    {
        bool Only = StateText.find("only") != std::string::npos;

        DrawTab(Paint, Palette, Value, Bounds, Only || StateText.find("first") != std::string::npos,
                Only || StateText.find("last") != std::string::npos, StateText.find("selected") != std::string::npos);
    }
    else
        return false;
    return true;
}

}
