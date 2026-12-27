/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Vector drawing on a pixel surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "icons.h"
#include "image.h"

#include <plutovg.h>

namespace Paint
{

struct Surface
{
    Pixel *Data;
    int Width, Height;
};

struct Face
{
    const wchar_t *Family;
    float Size;
    int Weight;
    bool Italic;
    bool Underline;
};

enum class Align
{
    Left,
    Center,
    Right
};

class Device
{
public:
    virtual int TextWidth(const wchar_t *text, int count, const Face &face) = 0;
    virtual int LineHeight(const Face &face) = 0;
    virtual void PaintText(const Surface &target, const Box &box, const Box &clip, const wchar_t *text, int count,
                           const Face &face, Align align, Pixel color) = 0;
    virtual Mask *TextMask(const wchar_t *text, int count, const Face &face, int margin) = 0;
    virtual void PaintLogo(const Surface &target, const Box &box, const Box &clip) = 0;
    virtual const char *IconData(Icon icon, int *size) = 0;
    virtual void Text(int id, wchar_t *out, int size) = 0;
    virtual void Invalidate(const Box &area) = 0;
    virtual void Menu(int id, const Box &anchor) = 0;
    virtual void EditLayerName(int index, const Box &box) = 0;
    virtual void EditColorCode(const Box &box) = 0;
    virtual void Run(int command) = 0;
    virtual void TitleChanged() = 0;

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
    const Surface &Target() const { return m_Target; }
    const Box &Clip() const { return m_Clip; }
    plutovg_canvas_t *Canvas() { return m_Canvas; }

    void Fill(const Box &box, Pixel color);
    void Round(const Box &box, float radius, Pixel color);
    void Frame(const Box &box, float radius, float width, Pixel color);
    void Circle(float x, float y, float radius, Pixel color);
    void Ring(float x, float y, float radius, float width, Pixel color);
    void Line(float x0, float y0, float x1, float y1, float width, Pixel color);
    void Glyph(Icon icon, const Box &box, int size, Pixel color);
    void Text(const wchar_t *text, const Box &box, const Face &face, Align align, Pixel color);
    void SetColor(Pixel color, float opacity = 1);
    void FinishPath(Pixel color, float width);

private:
    Painter(const Painter &);
    Painter &operator=(const Painter &);

    Device *m_Device;
    Surface m_Target;
    Box m_Clip;
    plutovg_surface_t *m_Surface;
    plutovg_canvas_t *m_Canvas;
    plutovg_path_t *m_Icons[(int)Icon::Count];
};

}
