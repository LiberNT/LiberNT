/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Bitmaps and vector drawing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <stdint.h>
#include <plutovg.h>

namespace Capture
{

typedef uint32_t Pixel;

template <class T> static inline T Min(T a, T b) { return a < b ? a : b; }
template <class T> static inline T Max(T a, T b) { return a > b ? a : b; }
template <class T> static inline T Clamp(T value, T low, T high) { return Min(Max(value, low), high); }

static inline Pixel Rgb(int red, int green, int blue)
{
    return 0xFF000000u | (Pixel)red << 16 | (Pixel)green << 8 | (Pixel)blue;
}
static inline int RedOf(Pixel color) { return color >> 16 & 255; }
static inline int GreenOf(Pixel color) { return color >> 8 & 255; }
static inline int BlueOf(Pixel color) { return color & 255; }
Pixel Mix(Pixel from, Pixel to, float amount);

struct Box
{
    int Left, Top, Right, Bottom;

    int Width() const { return Right - Left; }
    int Height() const { return Bottom - Top; }
    bool Empty() const { return Right <= Left || Bottom <= Top; }
    bool Holds(int x, int y) const { return x >= Left && y >= Top && x < Right && y < Bottom; }
};

static inline Box MakeBox(int left, int top, int width, int height)
{
    Box box = { left, top, left + width, top + height };
    return box;
}
Box Intersect(const Box &a, const Box &b);
Box Inset(const Box &box, int by);
Box Fit(const Box &box, int width, int height);

struct Area
{
    float Left, Top, Right, Bottom;
};

class Bitmap
{
public:
    Bitmap();
    ~Bitmap();
    bool Resize(int width, int height);
    void Swap(Bitmap &other);
    void Clear(Pixel color);
    Box Bounds() const { return MakeBox(0, 0, Width, Height); }
    Pixel *Row(int y) const { return Data + (size_t)y * (size_t)Width; }

    HDC Dc;
    Pixel *Data;
    int Width, Height;

private:
    Bitmap(const Bitmap &);
    Bitmap &operator=(const Bitmap &);
    HBITMAP m_Handle;
    HGDIOBJ m_Old;
};

void Stretch(Bitmap &target, const Box &to, const Box &clip, const Bitmap &source, const Area &from, float opacity = 1);

enum class Icon
{
    None = -1,
#define ICON(name) name,
#include "icons.h"
#undef ICON
    Count
};

enum class Align
{
    Left,
    Center,
    Right
};

class Canvas
{
public:
    Canvas();
    ~Canvas();

    void Begin(Bitmap &target);
    void End();
    void Limit(const Box &box);
    void Unlimit();
    Bitmap &Target() const { return *m_Target; }
    const Box &Clip() const { return m_Clip; }

    void Fill(const Box &box, Pixel color, float opacity = 1);
    void Round(const Box &box, float radius, Pixel color, float opacity = 1);
    void Frame(const Box &box, float radius, float width, Pixel color, float opacity = 1);
    void Circle(float x, float y, float radius, Pixel color, float opacity = 1, float ring = 0);
    void Line(float x0, float y0, float x1, float y1, float width, Pixel color, float opacity = 1);
    void Arrow(float x0, float y0, float x1, float y1, float width, Pixel color);
    void Glyph(Icon icon, const Box &box, float size, Pixel color);
    void Text(const wchar_t *text, const Box &box, float size, bool bold, Align align, Pixel color);
    int TextWidth(const wchar_t *text, float size, bool bold);
    void Image(const Bitmap &source, const Box &to, float opacity = 1);

private:
    Canvas(const Canvas &);
    Canvas &operator=(const Canvas &);
    void SetColor(Pixel color, float opacity);
    HFONT FontFor(float size, bool bold);

    struct Font
    {
        int Height;
        bool Bold;
        HFONT Handle;
    };

    Bitmap *m_Target;
    Box m_Clip;
    plutovg_surface_t *m_Surface;
    plutovg_canvas_t *m_Canvas;
    plutovg_path_t *m_Icons[(int)Icon::Count];
    Font m_Fonts[12];
    int m_FontCount;
    bool m_Limited;
    HDC m_Measure;
};

bool LoadPicture(const wchar_t *path, Bitmap &picture);
bool SavePicture(const wchar_t *path, const Bitmap &picture);

}
