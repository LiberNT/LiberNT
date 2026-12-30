/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Vector drawing on a pixel surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "painter.h"

#include <string.h>

namespace Sudoku
{

Pixel Mix(Pixel from, Pixel to, float amount)
{
    amount = Clamp(amount, 0.0f, 1.0f);
    return MakePixel((int)(RedOf(from) + (RedOf(to) - RedOf(from)) * amount + 0.5f),
                     (int)(GreenOf(from) + (GreenOf(to) - GreenOf(from)) * amount + 0.5f),
                     (int)(BlueOf(from) + (BlueOf(to) - BlueOf(from)) * amount + 0.5f));
}

Box Intersect(const Box &a, const Box &b)
{
    Box box = { Max(a.Left, b.Left), Max(a.Top, b.Top), Min(a.Right, b.Right), Min(a.Bottom, b.Bottom) };
    return box;
}

Box Inset(const Box &box, int by)
{
    Box inner = { box.Left + by, box.Top + by, box.Right - by, box.Bottom - by };
    return inner;
}

Painter::Painter(Device *device) : m_Device(device), m_Surface(NULL), m_Canvas(NULL)
{
    memset(&m_Target, 0, sizeof(m_Target));
    memset(&m_Clip, 0, sizeof(m_Clip));
    memset(&m_Whole, 0, sizeof(m_Whole));
    memset(m_Icons, 0, sizeof(m_Icons));
}

Painter::~Painter()
{
    End();
    for (int i = 0; i < (int)Icon::Count; i++)
    {
        if (m_Icons[i])
            plutovg_path_destroy(m_Icons[i]);
    }
}

void Painter::Begin(const Surface &target, const Box &clip)
{
    End();
    m_Target = target;
    m_Clip = m_Whole = Intersect(clip, MakeBox(0, 0, target.Width, target.Height));
    m_Surface = plutovg_surface_create_for_data((unsigned char *)target.Data, target.Width, target.Height,
                                                target.Width * 4);
    m_Canvas = plutovg_canvas_create(m_Surface);
    plutovg_canvas_clip_rect(m_Canvas, (float)m_Clip.Left, (float)m_Clip.Top, (float)Max(0, m_Clip.Width()),
                             (float)Max(0, m_Clip.Height()));
}

void Painter::End()
{
    if (m_Canvas)
        plutovg_canvas_destroy(m_Canvas);
    if (m_Surface)
        plutovg_surface_destroy(m_Surface);
    m_Canvas = NULL;
    m_Surface = NULL;
}

void Painter::Limit(const Box &box)
{
    m_Clip = Intersect(box, m_Whole);
    plutovg_canvas_save(m_Canvas);
    plutovg_canvas_clip_rect(m_Canvas, (float)m_Clip.Left, (float)m_Clip.Top, (float)Max(0, m_Clip.Width()),
                             (float)Max(0, m_Clip.Height()));
}

void Painter::Unlimit()
{
    m_Clip = m_Whole;
    plutovg_canvas_restore(m_Canvas);
}

void Painter::SetColor(Pixel color, float opacity)
{
    plutovg_canvas_set_rgba(m_Canvas, RedOf(color) / 255.0f, GreenOf(color) / 255.0f, BlueOf(color) / 255.0f, opacity);
}

void Painter::Fill(const Box &box, Pixel color)
{
    Box area = Intersect(box, m_Clip);

    for (int y = area.Top; y < area.Bottom; y++)
    {
        Pixel *row = m_Target.Data + (size_t)y * (size_t)m_Target.Width;
        for (int x = area.Left; x < area.Right; x++)
            row[x] = color;
    }
}

void Painter::Round(const Box &box, float radius, Pixel color, float opacity)
{
    if (Intersect(box, m_Clip).Empty())
        return;
    SetColor(color, opacity);
    plutovg_canvas_round_rect(m_Canvas, (float)box.Left, (float)box.Top, (float)box.Width(), (float)box.Height(),
                              radius, radius);
    plutovg_canvas_fill(m_Canvas);
}

void Painter::Frame(const Box &box, float radius, float width, Pixel color)
{
    float half = width / 2;

    if (Intersect(box, m_Clip).Empty())
        return;
    SetColor(color, 1);
    plutovg_canvas_set_line_width(m_Canvas, width);
    plutovg_canvas_round_rect(m_Canvas, box.Left + half, box.Top + half, box.Width() - width, box.Height() - width,
                              radius, radius);
    plutovg_canvas_stroke(m_Canvas);
}

void Painter::Trace(const plutovg_point_t *points, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (i)
            plutovg_canvas_line_to(m_Canvas, points[i].x, points[i].y);
        else
            plutovg_canvas_move_to(m_Canvas, points[i].x, points[i].y);
    }
    plutovg_canvas_close_path(m_Canvas);
}

void Painter::Shape(const plutovg_point_t *points, int count, Pixel color, float opacity)
{
    Trace(points, count);
    SetColor(color, opacity);
    plutovg_canvas_fill(m_Canvas);
}

void Painter::Outline(const plutovg_point_t *points, int count, float width, Pixel color, float opacity)
{
    Trace(points, count);
    SetColor(color, opacity);
    plutovg_canvas_set_line_width(m_Canvas, width);
    plutovg_canvas_set_line_join(m_Canvas, PLUTOVG_LINE_JOIN_ROUND);
    plutovg_canvas_stroke(m_Canvas);
}

void Painter::Path(const plutovg_path_t *path, Pixel color)
{
    SetColor(color, 1);
    plutovg_canvas_fill_path(m_Canvas, path);
}

static plutovg_path_t *ParseIcon(const char *data, int size)
{
    plutovg_path_t *path = plutovg_path_create();

    for (int i = 0; data && i + 4 < size; i++)
    {
        if (memcmp(data + i, " d=\"", 4))
            continue;
        int from = i + 4, to = from;
        while (to < size && data[to] != '"')
            to++;
        plutovg_path_parse(path, data + from, to - from);
        i = to;
    }
    return path;
}

void Painter::Glyph(Icon icon, const Box &box, float size, Pixel color)
{
    plutovg_path_t *&path = m_Icons[(int)icon];
    float grid = icon == Icon::Down ? 12.0f : 20.0f;

    if (Intersect(box, m_Clip).Empty())
        return;
    if (!path)
    {
        int length = 0;
        const char *data = m_Device->IconData(icon, &length);
        path = ParseIcon(data, length);
    }
    size = (float)(int)(size + 0.5f);
    plutovg_canvas_save(m_Canvas);
    plutovg_canvas_translate(m_Canvas, (float)(box.Left + (box.Width() - (int)size) / 2),
                             (float)(box.Top + (box.Height() - (int)size) / 2));
    plutovg_canvas_scale(m_Canvas, size / grid, size / grid);
    SetColor(color, 1);
    plutovg_canvas_fill_path(m_Canvas, path);
    plutovg_canvas_restore(m_Canvas);
}

void Painter::Text(const wchar_t *text, const Box &box, const Face &face, Align align, Pixel color)
{
    Box clip = Intersect(box, m_Clip);

    if (!clip.Empty())
        m_Device->PaintText(m_Target, box, clip, text, face, align, color);
}

}
