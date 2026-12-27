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
    Round,
    Print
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
    Sponge,
    Heal
};

const int MaxTip = 500;

enum MirrorAxis
{
    MirrorSides = 1,
    MirrorTops = 2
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
    int Mirror;
    bool FindSource;
    const Mask *Print;
};

bool MakeTip(const Image *image, Mask **tip);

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
    Box StampOne(const Sample &at, const Sample &from, int mirror);
    bool Mend();
    bool FindShift(const Box &area, int *shiftX, int *shiftY) const;
    bool Covered(int x, int y) const { return m_Mask->Row(y)[x] != 0; }
    void Blend(const Box &area);
    void Soften(const Box &area, const Sample &at, float radius);
    void Drag(const Box &area, const Sample &at, float radius);
    Pixel Change(const Image *before, Pixel old, int x, int y, unsigned amount) const;
    Box Follow(float x, float y, float pressure);
    float PrintAt(float dx, float dy, float radius) const;
    float Cover(float dx, float dy, float radius, float force, int px, int py) const;

    Document *m_Document;
    BrushStyle m_Style;
    StrokeKind m_Kind;
    Image *m_Pixels;
    Coverage *m_Mask;
    Mask *m_Print;
    Sample m_Last, m_Middle, m_Hand;
    Box m_Touched;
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
