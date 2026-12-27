/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Brush strokes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "document.h"

namespace Paint
{

enum class Tip
{
    Flat,
    Ink,
    Chalk,
    Air,
    Pencil,
    Nib,
    Round
};

enum class StrokeKind
{
    Paint,
    Erase,
    Blur,
    Smudge,
    Clone,
    Sharpen,
    Dodge,
    Burn,
    Sponge
};

struct BrushStyle
{
    Tip Shape;
    float Size;
    unsigned Opacity;
    bool Pressure;
    Pixel Color;
    int Hardness;
    int Smoothing;
    int ShiftX, ShiftY;
};

class Stroke
{
public:
    Stroke();
    ~Stroke();

    bool Begin(Document *document, const BrushStyle &style, StrokeKind kind, float x, float y, float pressure);
    Box MoveTo(float x, float y, float pressure);
    Box End();
    void Cancel();
    bool Active() const { return m_Document != NULL; }
    bool Failed() const { return m_Failed; }

private:
    struct Sample
    {
        float X, Y, Force;
    };

    float Heading(float x, float y, float gap);
    Box Curve(const Sample &from, const Sample &control, const Sample &to);
    Box Stamp(const Sample &at, float angle);
    void Blend(const Box &area);
    void Soften(const Box &area, const Sample &at, float radius);
    void Drag(const Box &area, const Sample &at, float radius);
    Pixel Change(const Image *before, Pixel old, int x, int y, unsigned amount) const;
    Box Follow(float x, float y, float pressure);
    float Cover(float dx, float dy, float radius, float force, int px, int py) const;

    Document *m_Document;
    BrushStyle m_Style;
    StrokeKind m_Kind;
    Image *m_Pixels;
    Coverage *m_Mask;
    Sample m_Last, m_Middle, m_Hand;
    float *m_Carried;
    int m_CarrySide;
    float m_Left;
    float m_Cos, m_Sin;
    float m_HeadX, m_HeadY;
    bool m_Moved, m_Failed;
    uint32_t m_Seed;
    float m_Bristles[64];
};

}
