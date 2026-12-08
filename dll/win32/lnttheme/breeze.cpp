/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Breeze widget style: palette, painter and control rendering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define _USE_MATH_DEFINES
#include "lntthemep.h"
#include "breeze.h"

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
    int R = (int)std::lround(Value.R * 65535.0), G = (int)std::lround(Value.G * 65535.0);
    int B = (int)std::lround(Value.B * 65535.0);
    float Rf = R / 65535.0f, Gf = G / 65535.0f, Bf = B / 65535.0f;
    float Max = (std::max)(Rf, (std::max)(Gf, Bf)), Min = (std::min)(Rf, (std::min)(Gf, Bf)), Delta = Max - Min;
    int Hue = -1, Saturation = 0;
    unsigned Brightness = (unsigned)std::lround(Max * 65535.0f);
    float Out[3];

    if (Delta > 0.000001f)
    {
        float H;

        Saturation = (int)std::lround((Delta / Max) * 65535.0f);
        if (Rf == Max)
            H = (Gf - Bf) / Delta;
        else if (Gf == Max)
            H = 2.0f + (Bf - Rf) / Delta;
        else
            H = 4.0f + (Rf - Gf) / Delta;
        H *= 60.0f;
        if (H < 0.0f)
            H += 360.0f;
        Hue = (int)std::lround(H * 100.0f);
    }
    Brightness = (Brightness * (unsigned)Numerator) / (unsigned)Denominator;
    if (Brightness > 65535u)
    {
        Saturation -= (int)(Brightness - 65535u);
        if (Saturation < 0)
            Saturation = 0;
        Brightness = 65535u;
    }
    {
        float V = Brightness / 65535.0f;

        if (Saturation == 0 || Hue < 0)
        {
            Out[0] = Out[1] = Out[2] = V;
        }
        else
        {
            float H = Hue == 36000 ? 0.0f : Hue / 6000.0f, S = Saturation / 65535.0f;
            int Sector = (int)H;
            float Fraction = H - Sector, P = V * (1.0f - S);
            float Q = V * (1.0f - S * Fraction), T = V * (1.0f - S * (1.0f - Fraction));

            switch (Sector)
            {
                case 0: Out[0] = V; Out[1] = T; Out[2] = P; break;
                case 1: Out[0] = Q; Out[1] = V; Out[2] = P; break;
                case 2: Out[0] = P; Out[1] = V; Out[2] = T; break;
                case 3: Out[0] = P; Out[1] = Q; Out[2] = V; break;
                case 4: Out[0] = T; Out[1] = P; Out[2] = V; break;
                default: Out[0] = V; Out[1] = P; Out[2] = Q; break;
            }
        }
    }
    return Color{ std::lround(Out[0] * 65535.0f) / 65535.0, std::lround(Out[1] * 65535.0f) / 65535.0,
                  std::lround(Out[2] * 65535.0f) / 65535.0, Value.A };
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
    Painter(Pixels &Target, double Scale) : m_Surface(NULL), m_Canvas(NULL), m_Target(Target), m_Scale(Scale)
    {
        m_Surface = plutovg_surface_create_for_data((unsigned char *)Target.Data.data(), Target.Width, Target.Height,
                                                    Target.Width * 4);
        if (m_Surface)
            m_Canvas = plutovg_canvas_create(m_Surface);
        if (m_Canvas)
        {
            plutovg_canvas_scale(m_Canvas, (float)Scale, (float)Scale);
            plutovg_canvas_set_line_cap(m_Canvas, PLUTOVG_LINE_CAP_SQUARE);
            plutovg_canvas_set_line_join(m_Canvas, PLUTOVG_LINE_JOIN_BEVEL);
            plutovg_canvas_set_miter_limit(m_Canvas, 2.0f);
        }
    }

    ~Painter()
    {
        if (m_Canvas)
            plutovg_canvas_destroy(m_Canvas);
        if (m_Surface)
            plutovg_surface_destroy(m_Surface);
    }

    bool Valid() const
    {
        return m_Canvas != NULL;
    }

    void SetPen(const Color &Value, double Width, plutovg_line_join_t Join = PLUTOVG_LINE_JOIN_BEVEL,
                bool RoundCap = false)
    {
        m_Pen = Value;
        m_PenWidth = Width;
        m_HasPen = Value.A > 0.0 && Width > 0.0;
        m_Join = Join;
        m_RoundCap = RoundCap;
    }

    void NoPen()
    {
        m_HasPen = false;
    }

    void SetBrush(const Color &Value)
    {
        m_Brush = Value;
        m_HasBrush = Value.A > 0.0;
    }

    void NoBrush()
    {
        m_HasBrush = false;
    }

    void SetOpacity(double Opacity)
    {
        plutovg_canvas_set_opacity(m_Canvas, (float)Opacity);
    }

    void RoundedRect(const RectF &Rect, double Radius)
    {
        std::vector<double> Shape;

        RoundedOutline(Shape, Rect, Radius);
        if (m_HasBrush)
            FillOutlines(m_Brush, { Shape });
        if (m_HasPen && Cosmetic())
        {
            double RadiusX = (std::min)(Radius, Rect.W / 2.0), RadiusY = (std::min)(Radius, Rect.H / 2.0);

            if (RadiusX <= 0.0 || RadiusY <= 0.0)
                CosmeticCorners(Rect, 0, 0.0, true);
            else
                CosmeticRounded(Rect, RadiusX, RadiusY);
        }
        else if (m_HasPen)
        {
            std::vector<double> Outer, Inner;
            double Half = m_PenWidth / 2.0;

            RoundedOutline(Outer, Rect, Radius, Half);
            RoundedOutline(Inner, Rect, Radius, -Half);
            FillOutlines(m_Pen, { Outer, Inner });
        }
    }

    void Rect(const RectF &Rect)
    {
        RoundedRect(Rect, 0.0);
    }

    void CornerRect(const RectF &Rect, unsigned Corners, double Radius)
    {
        std::vector<double> Shape;

        CornerOutline(Shape, Rect, Corners, Radius);
        if (m_HasBrush)
            FillOutlines(m_Brush, { Shape });
        if (m_HasPen && Cosmetic())
        {
            if (Corners == 15)
                CosmeticRounded(Rect, Radius, Radius);
            else
                CosmeticCorners(Rect, Corners, Radius, false);
        }
        else if (m_HasPen)
        {
            std::vector<double> Outer, Inner;
            double Half = m_PenWidth / 2.0;

            CornerOutline(Outer, Rect, Corners, Radius, Half);
            CornerOutline(Inner, Rect, Corners, Radius, -Half);
            FillOutlines(m_Pen, { Outer, Inner });
        }
    }

    void Ellipse(const RectF &Rect)
    {
        std::vector<double> Shape;

        EllipseOutline(Shape, Rect);
        if (m_HasBrush)
            FillOutlines(m_Brush, { Shape });
        if (m_HasPen)
        {
            std::vector<double> Outer, Inner;
            double Half = m_PenWidth / 2.0;

            EllipseOutline(Outer, Rect, Half);
            EllipseOutline(Inner, Rect, -Half);
            FillOutlines(m_Pen, { Outer, Inner });
        }
    }

    void Polyline(const double *Points, int Count)
    {
        std::vector<double> Outline;
        double Half = m_PenWidth / 2.0;

        if (!m_HasPen || Count < 2)
            return;
        StrokeSide(Outline, Points, Count, Half, true);
        StrokeSide(Outline, Points, Count, Half, false);
        plutovg_canvas_new_path(m_Canvas);
        plutovg_canvas_move_to(m_Canvas, (float)Outline[0], (float)Outline[1]);
        for (size_t i = 2; i + 1 < Outline.size(); i += 2)
            plutovg_canvas_line_to(m_Canvas, (float)Outline[i], (float)Outline[i + 1]);
        plutovg_canvas_close_path(m_Canvas);
        SetColor(m_Pen);
        plutovg_canvas_fill(m_Canvas);
    }

private:
    plutovg_surface_t *m_Surface;
    plutovg_canvas_t *m_Canvas;
    Pixels &m_Target;
    double m_Scale;
    bool m_Rotated = false;
    double m_RotateX = 0.0;
    double m_RotateY = 0.0;
    Color m_Pen{ 0, 0, 0, 0 };
    Color m_Brush{ 0, 0, 0, 0 };
    double m_PenWidth = 1.0;
    bool m_HasPen = false;
    bool m_HasBrush = false;
    plutovg_line_join_t m_Join = PLUTOVG_LINE_JOIN_BEVEL;
    double m_MiterLimit = 2.0;
    bool m_RoundCap = false;

    static unsigned Wide(double Value)
    {
        return (unsigned)std::lround((std::min)((std::max)(Value, 0.0), 1.0) * 65535.0);
    }

    static unsigned Narrow(unsigned Value)
    {
        return (Value - (Value >> 8) + 0x80) >> 8;
    }

    static unsigned Premultiplied(unsigned Channel, unsigned Alpha)
    {
        unsigned Product = Channel * Alpha;

        return (Product + (Product >> 16) + 0x8000u) >> 16;
    }

    static void Flatten(std::vector<double> &Points, double X1, double Y1, double X2, double Y2, double X3, double Y3,
                        double X4, double Y4, int Depth)
    {
        double ChordX = X4 - X1, ChordY = Y4 - Y1, Length = std::fabs(ChordX) + std::fabs(ChordY), Distance;

        if (Length > 1.0)
            Distance = std::fabs(ChordX * (Y1 - Y2) - ChordY * (X1 - X2)) +
                       std::fabs(ChordX * (Y1 - Y3) - ChordY * (X1 - X3));
        else
        {
            Distance = std::fabs(X1 - X2) + std::fabs(Y1 - Y2) + std::fabs(X1 - X3) + std::fabs(Y1 - Y3);
            Length = 1.0;
        }
        if (Distance < 0.25 * Length || Depth == 0)
        {
            Points.push_back(X4);
            Points.push_back(Y4);
            return;
        }
        double X12 = (X1 + X2) / 2, Y12 = (Y1 + Y2) / 2, X23 = (X2 + X3) / 2, Y23 = (Y2 + Y3) / 2;
        double X34 = (X3 + X4) / 2, Y34 = (Y3 + Y4) / 2, X123 = (X12 + X23) / 2, Y123 = (Y12 + Y23) / 2;
        double X234 = (X23 + X34) / 2, Y234 = (Y23 + Y34) / 2, Xm = (X123 + X234) / 2, Ym = (Y123 + Y234) / 2;

        Flatten(Points, X1, Y1, X12, Y12, X123, Y123, Xm, Ym, Depth - 1);
        Flatten(Points, Xm, Ym, X234, Y234, X34, Y34, X4, Y4, Depth - 1);
    }

    static void CapArc(std::vector<double> &Points, double CenterX, double CenterY, double FromX, double FromY,
                       double ToX, double ToY, double Radius)
    {
        static const double Kappa = 0.5522847498;
        double StartX = CenterX + FromX * Radius, StartY = CenterY + FromY * Radius;
        double EndX = CenterX + ToX * Radius, EndY = CenterY + ToY * Radius;

        Flatten(Points, StartX, StartY, StartX + ToX * Kappa * Radius, StartY + ToY * Kappa * Radius,
                EndX + FromX * Kappa * Radius, EndY + FromY * Kappa * Radius, EndX, EndY, 9);
    }

    void StrokeSide(std::vector<double> &Outline, const double *Source, int Count, double Half, bool Forward)
    {
        std::vector<double> Points;

        for (int i = 0; i < Count; i++)
        {
            int Index = Forward ? i : Count - 1 - i;

            Points.push_back(Source[2 * Index]);
            Points.push_back(Source[2 * Index + 1]);
        }
        for (int i = 0; i + 1 < Count; i++)
        {
            double X0 = Points[2 * i], Y0 = Points[2 * i + 1], X1 = Points[2 * i + 2], Y1 = Points[2 * i + 3];
            double Length = std::hypot(X1 - X0, Y1 - Y0), DirX = (X1 - X0) / Length, DirY = (Y1 - Y0) / Length;
            double NormX = DirY, NormY = -DirX;
            double StartX = X0 + NormX * Half, StartY = Y0 + NormY * Half;
            double EndX = X1 + NormX * Half, EndY = Y1 + NormY * Half;

            if (i == 0)
            {
                if (m_RoundCap)
                {
                    if (Outline.empty())
                    {
                        Outline.push_back(X0 - NormX * Half);
                        Outline.push_back(Y0 - NormY * Half);
                    }
                    CapArc(Outline, X0, Y0, -NormX, -NormY, -DirX, -DirY, Half);
                    CapArc(Outline, X0, Y0, -DirX, -DirY, NormX, NormY, Half);
                }
                else
                {
                    if (Outline.empty())
                    {
                        Outline.push_back(X0 - DirX * Half - NormX * Half);
                        Outline.push_back(Y0 - DirY * Half - NormY * Half);
                    }
                    Outline.push_back(StartX - DirX * Half);
                    Outline.push_back(StartY - DirY * Half);
                }
            }
            else
            {
                double PrevX = Points[2 * i - 2], PrevY = Points[2 * i - 1];
                double PrevLength = std::hypot(X0 - PrevX, Y0 - PrevY);
                double PDirX = (X0 - PrevX) / PrevLength, PDirY = (Y0 - PrevY) / PrevLength;
                double PNormX = PDirY, PNormY = -PDirX;
                double PEndX = X0 + PNormX * Half, PEndY = Y0 + PNormY * Half;
                double Cross = PDirX * DirY - PDirY * DirX;

                if (std::fabs(Cross) < 1e-9)
                {
                    Outline.push_back(StartX);
                    Outline.push_back(StartY);
                }
                else
                {
                    double T = ((StartX - PEndX) * DirY - (StartY - PEndY) * DirX) / Cross;
                    double IX = PEndX + PDirX * T, IY = PEndY + PDirY * T;

                    if (T < 0.0)
                    {
                        Outline.push_back(X0);
                        Outline.push_back(Y0);
                    }
                    else if (m_Join == PLUTOVG_LINE_JOIN_MITER)
                    {
                        double Limit = 2.0 * Half * m_MiterLimit;

                        if (std::hypot(IX - X0, IY - Y0) <= Limit)
                        {
                            Outline.push_back(IX);
                            Outline.push_back(IY);
                        }
                        else
                        {
                            Outline.push_back(PEndX + PDirX * Limit);
                            Outline.push_back(PEndY + PDirY * Limit);
                            Outline.push_back(StartX - DirX * Limit);
                            Outline.push_back(StartY - DirY * Limit);
                        }
                    }
                    Outline.push_back(StartX);
                    Outline.push_back(StartY);
                }
            }
            if (i + 2 == Count && m_RoundCap)
            {
                Outline.push_back(EndX);
                Outline.push_back(EndY);
                CapArc(Outline, X1, Y1, NormX, NormY, DirX, DirY, Half);
                CapArc(Outline, X1, Y1, DirX, DirY, -NormX, -NormY, Half);
            }
            else if (i + 2 == Count)
            {
                Outline.push_back(EndX + DirX * Half);
                Outline.push_back(EndY + DirY * Half);
            }
            else
            {
                Outline.push_back(EndX);
                Outline.push_back(EndY);
            }
        }
    }

    static void Normal(double FromX, double FromY, double ToX, double ToY, double &NormalX, double &NormalY)
    {
        double Length = std::hypot(ToX - FromX, ToY - FromY);

        NormalX = Length > 0.0 ? (ToY - FromY) / Length : 0.0;
        NormalY = Length > 0.0 ? -(ToX - FromX) / Length : 0.0;
    }

    static void OffsetCubic(double *X, double *Y, double Offset)
    {
        double PreviousX, PreviousY, Shifted[8];

        Normal(X[0], Y[0], X[1], Y[1], PreviousX, PreviousY);
        Shifted[0] = X[0] + Offset * PreviousX;
        Shifted[1] = Y[0] + Offset * PreviousY;
        for (int i = 1; i < 3; i++)
        {
            double NextX, NextY, Sum;

            Normal(X[i], Y[i], X[i + 1], Y[i + 1], NextX, NextY);
            Sum = 1.0 + PreviousX * NextX + PreviousY * NextY;
            if (std::fabs(Sum) < 1e-12)
            {
                Shifted[2 * i] = X[i] + Offset * PreviousX;
                Shifted[2 * i + 1] = Y[i] + Offset * PreviousY;
            }
            else
            {
                Shifted[2 * i] = X[i] + Offset / Sum * (PreviousX + NextX);
                Shifted[2 * i + 1] = Y[i] + Offset / Sum * (PreviousY + NextY);
            }
            PreviousX = NextX;
            PreviousY = NextY;
        }
        Shifted[6] = X[3] + Offset * PreviousX;
        Shifted[7] = Y[3] + Offset * PreviousY;
        for (int i = 0; i < 4; i++)
        {
            X[i] = Shifted[2 * i];
            Y[i] = Shifted[2 * i + 1];
        }
    }

    static void Arc(std::vector<double> &Points, double CenterX, double CenterY, double RadiusX, double RadiusY,
                    int Quadrant, double Offset = 0.0)
    {
        static const double Kappa = 0.5522847498;
        static const int Directions[4][4] = { { -1, 0, 0, -1 }, { 0, -1, 1, 0 }, { 1, 0, 0, 1 }, { 0, 1, -1, 0 } };
        const int *D = Directions[Quadrant];
        double X[4], Y[4];

        X[0] = CenterX + D[0] * RadiusX;
        Y[0] = CenterY + D[1] * RadiusY;
        X[3] = CenterX + D[2] * RadiusX;
        Y[3] = CenterY + D[3] * RadiusY;
        X[1] = X[0] + D[2] * Kappa * RadiusX;
        Y[1] = Y[0] + D[3] * Kappa * RadiusY;
        X[2] = X[3] + D[0] * Kappa * RadiusX;
        Y[2] = Y[3] + D[1] * Kappa * RadiusY;
        if (Offset != 0.0)
            OffsetCubic(X, Y, Offset);
        if (Points.empty() || Points[Points.size() - 2] != X[0] || Points.back() != Y[0])
        {
            Points.push_back(X[0]);
            Points.push_back(Y[0]);
        }
        Flatten(Points, X[0], Y[0], X[1], Y[1], X[2], Y[2], X[3], Y[3], 9);
    }

    static void RoundedOutline(std::vector<double> &Points, const RectF &Rect, double Radius, double Offset = 0.0)
    {
        double RadiusX = (std::min)(Radius, Rect.W / 2.0), RadiusY = (std::min)(Radius, Rect.H / 2.0);

        if (Rect.W <= 0.0 || Rect.H <= 0.0)
            return;
        if (RadiusX <= 0.0 || RadiusY <= 0.0)
        {
            RectF Box = Rect.Adjusted(-Offset, -Offset, Offset, Offset);
            const double Corners[] = { Box.X, Box.Y, Box.X + Box.W, Box.Y, Box.X + Box.W, Box.Y + Box.H,
                                       Box.X, Box.Y + Box.H };

            Points.assign(Corners, Corners + 8);
            return;
        }
        Arc(Points, Rect.X + RadiusX, Rect.Y + RadiusY, RadiusX, RadiusY, 0, Offset);
        Arc(Points, Rect.X + Rect.W - RadiusX, Rect.Y + RadiusY, RadiusX, RadiusY, 1, Offset);
        Arc(Points, Rect.X + Rect.W - RadiusX, Rect.Y + Rect.H - RadiusY, RadiusX, RadiusY, 2, Offset);
        Arc(Points, Rect.X + RadiusX, Rect.Y + Rect.H - RadiusY, RadiusX, RadiusY, 3, Offset);
    }

    static void CornerOutline(std::vector<double> &Points, const RectF &Rect, unsigned Corners, double Radius,
                              double Offset = 0.0)
    {
        const double CenterX[4] = { Rect.X + Radius, Rect.X + Rect.W - Radius, Rect.X + Rect.W - Radius, Rect.X + Radius };
        const double CenterY[4] = { Rect.Y + Radius, Rect.Y + Radius, Rect.Y + Rect.H - Radius, Rect.Y + Rect.H - Radius };
        const double CornerX[4] = { Rect.X - Offset, Rect.X + Rect.W + Offset, Rect.X + Rect.W + Offset, Rect.X - Offset };
        const double CornerY[4] = { Rect.Y - Offset, Rect.Y - Offset, Rect.Y + Rect.H + Offset, Rect.Y + Rect.H + Offset };

        if (Rect.W <= 0.0 || Rect.H <= 0.0)
            return;
        for (int Quadrant = 0; Quadrant < 4; Quadrant++)
        {
            if (Radius > 0.0 && (Corners & (1u << Quadrant)))
                Arc(Points, CenterX[Quadrant], CenterY[Quadrant], Radius, Radius, Quadrant, Offset);
            else
            {
                Points.push_back(CornerX[Quadrant]);
                Points.push_back(CornerY[Quadrant]);
            }
        }
    }

    static void EllipseOutline(std::vector<double> &Points, const RectF &Rect, double Offset = 0.0)
    {
        double CenterX = Rect.CenterX(), CenterY = Rect.CenterY();

        if (Rect.W <= 0.0 || Rect.H <= 0.0)
            return;
        for (int Quadrant = 0; Quadrant < 4; Quadrant++)
            Arc(Points, CenterX, CenterY, Rect.W / 2.0, Rect.H / 2.0, Quadrant, Offset);
    }

    bool Cosmetic() const
    {
        return !m_Rotated && m_PenWidth * m_Scale <= 1.0;
    }

public:
    void Rotate45(double CenterX, double CenterY)
    {
        m_Rotated = true;
        m_RotateX = CenterX;
        m_RotateY = CenterY;
    }

    void ResetRotation()
    {
        m_Rotated = false;
    }

private:

    static UINT32 ByteMultiply(UINT32 Value, UINT32 Alpha)
    {
        UINT32 Low = (Value & 0xff00ff) * Alpha, High = ((Value >> 8) & 0xff00ff) * Alpha;

        Low = ((Low + ((Low >> 8) & 0xff00ff) + 0x800080) >> 8) & 0xff00ff;
        High = (High + ((High >> 8) & 0xff00ff) + 0x800080) & 0xff00ff00;
        return Low | High;
    }

    UINT32 PremultipliedPen() const
    {
        unsigned Alpha16 = Wide(m_Pen.A);
        const double Source[3] = { m_Pen.R, m_Pen.G, m_Pen.B };
        UINT32 Result = Narrow(Alpha16) << 24;

        for (int i = 0; i < 3; i++)
            Result |= Narrow(Premultiplied(Wide(Source[i]), Alpha16)) << (16 - 8 * i);
        return Result;
    }

    void Plot(int X, int Y, int Coverage, UINT32 Pen)
    {
        UINT32 Source;

        if (X < 0 || Y < 0 || X >= m_Target.Width || Y >= m_Target.Height)
            return;
        UINT32 &Target = m_Target.Data[(size_t)Y * m_Target.Width + X];
        Source = ByteMultiply(Pen, (UINT32)Coverage);
        Target = Source + ByteMultiply(Target, 255 - (Source >> 24));
    }

    void CosmeticLine(double FromX, double FromY, double ToX, double ToY, UINT32 Pen)
    {
        int X1 = (int)(FromX * m_Scale * 64.0), Y1 = (int)(FromY * m_Scale * 64.0);
        int X2 = (int)(ToX * m_Scale * 64.0), Y2 = (int)(ToY * m_Scale * 64.0);
        int DeltaX = X2 - X1, DeltaY = Y2 - Y1;
        bool Vertical = std::abs(DeltaX) < std::abs(DeltaY);
        int Start, End, Major, Last, AlphaStart, AlphaEnd;
        long long Minor, Step;

        if (!Vertical && !DeltaX)
            return;
        if (Vertical)
        {
            if (Y1 > Y2)
            {
                std::swap(Y1, Y2);
                std::swap(X1, X2);
            }
            Step = (long long)(X2 - X1) * 65536 / (Y2 - Y1);
            Minor = (long long)(X1 - 32) * 1024 - ((((Y1 & 63) - 32) * Step) >> 6);
            Start = Y1;
            End = Y2;
        }
        else
        {
            if (X1 > X2)
            {
                std::swap(X1, X2);
                std::swap(Y1, Y2);
            }
            Step = (long long)(Y2 - Y1) * 65536 / (X2 - X1);
            Minor = (long long)(Y1 - 32) * 1024 - ((((X1 & 63) - 32) * Step) >> 6);
            Start = X1;
            End = X2;
        }
        Major = Start >> 6;
        Last = End >> 6;
        if (Major == Last)
        {
            AlphaStart = End - Start;
            AlphaEnd = 0;
        }
        else
        {
            AlphaStart = 64 - (Start & 63);
            AlphaEnd = End & 63;
        }
        for (bool First = true;; First = false)
        {
            unsigned Alpha = (unsigned char)(Minor >> 8);
            int Scale = First ? AlphaStart : 64, Low = (int)(Minor >> 16);

            if (!First && Major >= Last)
            {
                if (!AlphaEnd)
                    break;
                Scale = AlphaEnd;
            }
            if (Vertical)
            {
                Plot(Low, Major, (int)((255 - Alpha) * Scale >> 6), Pen);
                Plot(Low + 1, Major, (int)(Alpha * Scale >> 6), Pen);
            }
            else
            {
                Plot(Major, Low, (int)((255 - Alpha) * Scale >> 6), Pen);
                Plot(Major, Low + 1, (int)(Alpha * Scale >> 6), Pen);
            }
            if (!First && Major >= Last)
                break;
            Minor += Step;
            Major++;
        }
    }

    void CosmeticCubic(double X1, double Y1, double X2, double Y2, double X3, double Y3, double X4, double Y4,
                       int Level, UINT32 Pen)
    {
        if (Level)
        {
            double DeltaX = (X1 - X4) * m_Scale, DeltaY = (Y1 - Y4) * m_Scale;
            double Length = 0.25 * (std::fabs(DeltaX) + std::fabs(DeltaY));

            if (std::fabs(DeltaX * (Y4 - Y2) * m_Scale - DeltaY * (X4 - X2) * m_Scale) >= Length ||
                std::fabs(DeltaX * (Y4 - Y3) * m_Scale - DeltaY * (X4 - X3) * m_Scale) >= Length)
            {
                double X12 = (X1 + X2) / 2, Y12 = (Y1 + Y2) / 2, X23 = (X2 + X3) / 2, Y23 = (Y2 + Y3) / 2;
                double X34 = (X3 + X4) / 2, Y34 = (Y3 + Y4) / 2, X123 = (X12 + X23) / 2, Y123 = (Y12 + Y23) / 2;
                double X234 = (X23 + X34) / 2, Y234 = (Y23 + Y34) / 2, Xm = (X123 + X234) / 2, Ym = (Y123 + Y234) / 2;

                CosmeticCubic(X1, Y1, X12, Y12, X123, Y123, Xm, Ym, Level - 1, Pen);
                CosmeticCubic(Xm, Ym, X234, Y234, X34, Y34, X4, Y4, Level - 1, Pen);
                return;
            }
        }
        CosmeticLine(X1, Y1, X4, Y4, Pen);
    }

    void CosmeticArc(double StartX, double StartY, double EndX, double EndY, double Control1X, double Control1Y,
                     double Control2X, double Control2Y, UINT32 Pen)
    {
        CosmeticCubic(StartX, StartY, Control1X, Control1Y, Control2X, Control2Y, EndX, EndY, 6, Pen);
    }

    void CosmeticRounded(const RectF &Rect, double RadiusX, double RadiusY)
    {
        static const double Kappa = 0.5522847498;
        double X = Rect.X, Y = Rect.Y, Right = Rect.X + Rect.W, Bottom = Rect.Y + Rect.H;
        double Kx = Kappa * RadiusX, Ky = Kappa * RadiusY;
        UINT32 Pen = PremultipliedPen();

        CosmeticArc(X, Y + RadiusY, X + RadiusX, Y, X, Y + RadiusY - Ky, X + RadiusX - Kx, Y, Pen);
        CosmeticLine(X + RadiusX, Y, Right - RadiusX, Y, Pen);
        CosmeticArc(Right - RadiusX, Y, Right, Y + RadiusY, Right - RadiusX + Kx, Y, Right, Y + RadiusY - Ky, Pen);
        CosmeticLine(Right, Y + RadiusY, Right, Bottom - RadiusY, Pen);
        CosmeticArc(Right, Bottom - RadiusY, Right - RadiusX, Bottom, Right, Bottom - RadiusY + Ky,
                    Right - RadiusX + Kx, Bottom, Pen);
        CosmeticLine(Right - RadiusX, Bottom, X + RadiusX, Bottom, Pen);
        CosmeticArc(X + RadiusX, Bottom, X, Bottom - RadiusY, X + RadiusX - Kx, Bottom, X, Bottom - RadiusY + Ky, Pen);
        CosmeticLine(X, Bottom - RadiusY, X, Y + RadiusY, Pen);
    }

    void CosmeticCorners(const RectF &Rect, unsigned Corners, double Radius, bool Clockwise)
    {
        static const double Kappa = 0.5522847498;
        double X = Rect.X, Y = Rect.Y, Right = Rect.X + Rect.W, Bottom = Rect.Y + Rect.H, K = Kappa * Radius;
        UINT32 Pen = PremultipliedPen();
        double CurrentX, CurrentY, StartX, StartY;

        if (Clockwise)
        {
            CosmeticLine(X, Y, Right, Y, Pen);
            CosmeticLine(Right, Y, Right, Bottom, Pen);
            CosmeticLine(Right, Bottom, X, Bottom, Pen);
            CosmeticLine(X, Bottom, X, Y, Pen);
            return;
        }
        if (Corners & 1)
        {
            StartX = X + Radius;
            StartY = Y;
            CosmeticArc(X + Radius, Y, X, Y + Radius, X + Radius - K, Y, X, Y + Radius - K, Pen);
            CurrentX = X;
            CurrentY = Y + Radius;
        }
        else
        {
            StartX = CurrentX = X;
            StartY = CurrentY = Y;
        }
        if (Corners & 8)
        {
            CosmeticLine(CurrentX, CurrentY, X, Bottom - Radius, Pen);
            CosmeticArc(X, Bottom - Radius, X + Radius, Bottom, X, Bottom - Radius + K, X + Radius - K, Bottom, Pen);
            CurrentX = X + Radius;
            CurrentY = Bottom;
        }
        else
        {
            CosmeticLine(CurrentX, CurrentY, X, Bottom, Pen);
            CurrentX = X;
            CurrentY = Bottom;
        }
        if (Corners & 4)
        {
            CosmeticLine(CurrentX, CurrentY, Right - Radius, Bottom, Pen);
            CosmeticArc(Right - Radius, Bottom, Right, Bottom - Radius, Right - Radius + K, Bottom, Right,
                        Bottom - Radius + K, Pen);
            CurrentX = Right;
            CurrentY = Bottom - Radius;
        }
        else
        {
            CosmeticLine(CurrentX, CurrentY, Right, Bottom, Pen);
            CurrentX = Right;
            CurrentY = Bottom;
        }
        if (Corners & 2)
        {
            CosmeticLine(CurrentX, CurrentY, Right, Y + Radius, Pen);
            CosmeticArc(Right, Y + Radius, Right - Radius, Y, Right, Y + Radius - K, Right - Radius + K, Y, Pen);
            CurrentX = Right - Radius;
            CurrentY = Y;
        }
        else
        {
            CosmeticLine(CurrentX, CurrentY, Right, Y, Pen);
            CurrentX = Right;
            CurrentY = Y;
        }
        CosmeticLine(CurrentX, CurrentY, StartX, StartY, Pen);
    }

    void FillOutlines(const Color &Value, std::initializer_list<std::vector<double>> Outlines)
    {
        plutovg_canvas_new_path(m_Canvas);
        for (const auto &Source : Outlines)
        {
            std::vector<double> Points = Source;

            if (Points.size() < 6)
                continue;
            if (m_Rotated)
            {
                const double Cosine = std::cos(M_PI / 4.0), Sine = std::sin(M_PI / 4.0);

                for (size_t i = 0; i + 1 < Points.size(); i += 2)
                {
                    double X = Points[i] - m_RotateX, Y = Points[i + 1] - m_RotateY;

                    Points[i] = m_RotateX + X * Cosine - Y * Sine;
                    Points[i + 1] = m_RotateY + X * Sine + Y * Cosine;
                }
            }
            plutovg_canvas_move_to(m_Canvas, (float)Points[0], (float)Points[1]);
            for (size_t i = 2; i + 1 < Points.size(); i += 2)
                plutovg_canvas_line_to(m_Canvas, (float)Points[i], (float)Points[i + 1]);
            plutovg_canvas_close_path(m_Canvas);
        }
        SetColor(Value);
        plutovg_canvas_set_fill_rule(m_Canvas, PLUTOVG_FILL_RULE_EVEN_ODD);
        plutovg_canvas_fill(m_Canvas);
        plutovg_canvas_set_fill_rule(m_Canvas, PLUTOVG_FILL_RULE_NON_ZERO);
    }

    void SetColor(const Color &Value)
    {
        unsigned Alpha16 = Wide(Value.A), Alpha = Narrow(Alpha16);
        float Channels[3];
        const double Source[3] = { Value.R, Value.G, Value.B };

        for (int i = 0; i < 3; i++)
        {
            unsigned Channel = Narrow(Premultiplied(Wide(Source[i]), Alpha16));

            Channels[i] = Alpha ? (float)Channel / (float)Alpha : 0.0f;
        }
        plutovg_canvas_set_rgba(m_Canvas, Channels[0], Channels[1], Channels[2], Alpha / 255.0f);
    }

    void Paint()
    {
        if (m_HasBrush)
        {
            SetColor(m_Brush);
            plutovg_canvas_fill_preserve(m_Canvas);
        }
        if (m_HasPen)
        {
            SetColor(m_Pen);
            plutovg_canvas_set_line_width(m_Canvas, (float)m_PenWidth);
            plutovg_canvas_set_line_join(m_Canvas, m_Join);
            plutovg_canvas_stroke_preserve(m_Canvas);
        }
        plutovg_canvas_new_path(m_Canvas);
    }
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
    int Alpha = To8Bit(Paint.A);
    double Result[3];
    const double Bottom[3] = { Base.R, Base.G, Base.B }, Top[3] = { Paint.R, Paint.G, Paint.B };

    for (int i = 0; i < 3; i++)
    {
        unsigned Wide = (unsigned)std::lround(Top[i] * 65535.0), Alpha16 = (unsigned)std::lround(Paint.A * 65535.0);
        unsigned Product = Wide * Alpha16, Premultiplied = (Product + (Product >> 16) + 0x8000u) >> 16;
        unsigned Channel = (Premultiplied - (Premultiplied >> 8) + 0x80) >> 8;
        unsigned Under = (unsigned)To8Bit(Bottom[i]) * (unsigned)(255 - Alpha);

        Under = (Under + (Under >> 8) + 0x80) >> 8;
        Result[i] = (Channel + Under) / 255.0;
    }
    return Color{ Result[0], Result[1], Result[2], 1.0 };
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
