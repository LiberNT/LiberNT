/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Vector drawing on a pixel surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>

#include <plutovg.h>

namespace Sudoku
{

typedef uint32_t Pixel;

template <class T> static inline T Min(T a, T b) { return a < b ? a : b; }
template <class T> static inline T Max(T a, T b) { return a > b ? a : b; }
template <class T> static inline T Clamp(T value, T low, T high) { return Min(Max(value, low), high); }

static inline Pixel MakePixel(int red, int green, int blue)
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
    bool Holds(float x, float y) const { return x >= Left && y >= Top && x < Right && y < Bottom; }
};

static inline Box MakeBox(int left, int top, int width, int height)
{
    Box box = { left, top, left + width, top + height };
    return box;
}
Box Intersect(const Box &a, const Box &b);
Box Inset(const Box &box, int by);

struct Surface
{
    Pixel *Data;
    int Width, Height;
};

struct Face
{
    float Size;
    bool Bold;
};

enum class Align
{
    Left,
    Center,
    Right
};

enum class Icon
{
    Undo,
    Redo,
    Erase,
    Notes,
    Hint,
    Down,
    Count
};

class Device
{
public:
    virtual int TextWidth(const wchar_t *text, const Face &face) = 0;
    virtual void PaintText(const Surface &target, const Box &box, const Box &clip, const wchar_t *text,
                           const Face &face, Align align, Pixel color) = 0;
    virtual const char *IconData(Icon icon, int *size) = 0;
    virtual plutovg_font_face_t *NumberFace(bool bold) = 0;
    virtual void Text(int id, wchar_t *out, int size) = 0;
    virtual void Invalidate(const Box &area) = 0;
    virtual void Animate() = 0;
    virtual bool Animations() = 0;
    virtual void LevelMenu(const Box &anchor) = 0;
    virtual bool Confirm() = 0;
    virtual int Today() = 0;
    virtual uint64_t Seed() = 0;

protected:
    ~Device() {}
};

class Painter
{
public:
    explicit Painter(Device *device);
    ~Painter();

    void Begin(const Surface &target, const Box &clip);
    void End();
    const Box &Clip() const { return m_Clip; }
    void Limit(const Box &box);
    void Unlimit();

    void Fill(const Box &box, Pixel color);
    void Round(const Box &box, float radius, Pixel color, float opacity = 1);
    void Frame(const Box &box, float radius, float width, Pixel color);
    void Shape(const plutovg_point_t *points, int count, Pixel color, float opacity = 1);
    void Outline(const plutovg_point_t *points, int count, float width, Pixel color, float opacity);
    void Path(const plutovg_path_t *path, Pixel color);
    void Glyph(Icon icon, const Box &box, float size, Pixel color);
    void Text(const wchar_t *text, const Box &box, const Face &face, Align align, Pixel color);

private:
    Painter(const Painter &);
    Painter &operator=(const Painter &);
    void SetColor(Pixel color, float opacity);
    void Trace(const plutovg_point_t *points, int count);

    Device *m_Device;
    Surface m_Target;
    Box m_Clip, m_Whole;
    plutovg_surface_t *m_Surface;
    plutovg_canvas_t *m_Canvas;
    plutovg_path_t *m_Icons[(int)Icon::Count];
};

}
