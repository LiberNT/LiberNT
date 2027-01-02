/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Vector drawing on a pixel surface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "painter.h"

#include <wchar.h>

namespace Paint
{

Painter::Painter(Device *device) : m_Device(device), m_Surface(NULL), m_Canvas(NULL)
{
    memset(&m_Target, 0, sizeof(m_Target));
    memset(&m_Clip, 0, sizeof(m_Clip));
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
    m_Clip = Intersect(clip, MakeBox(0, 0, target.Width, target.Height));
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

void Painter::SetColor(Pixel color, float opacity)
{
    plutovg_canvas_set_rgba(m_Canvas, RedOf(color) / 255.0f, GreenOf(color) / 255.0f, BlueOf(color) / 255.0f,
                            AlphaOf(color) / 255.0f * opacity);
}

void Painter::Fill(const Box &box, Pixel color)
{
    Box area = Intersect(box, m_Clip);

    color = Premultiply(color);
    for (int y = area.Top; y < area.Bottom; y++)
    {
        Pixel *row = m_Target.Data + (size_t)y * m_Target.Width;
        for (int x = area.Left; x < area.Right; x++)
            row[x] = Over(color, row[x]);
    }
}

void Painter::Round(const Box &box, float radius, Pixel color)
{
    SetColor(color);
    plutovg_canvas_round_rect(m_Canvas, (float)box.Left, (float)box.Top, (float)box.Width(), (float)box.Height(),
                              radius, radius);
    plutovg_canvas_fill(m_Canvas);
}

void Painter::Frame(const Box &box, float radius, float width, Pixel color)
{
    float half = width / 2;

    SetColor(color);
    plutovg_canvas_set_line_width(m_Canvas, width);
    if (radius > 0)
        plutovg_canvas_round_rect(m_Canvas, box.Left + half, box.Top + half, box.Width() - width,
                                  box.Height() - width, radius - half, radius - half);
    else
        plutovg_canvas_rect(m_Canvas, box.Left + half, box.Top + half, box.Width() - width, box.Height() - width);
    plutovg_canvas_stroke(m_Canvas);
}

void Painter::Circle(float x, float y, float radius, Pixel color)
{
    SetColor(color);
    plutovg_canvas_circle(m_Canvas, x, y, radius);
    plutovg_canvas_fill(m_Canvas);
}

void Painter::Ring(float x, float y, float radius, float width, Pixel color)
{
    plutovg_canvas_circle(m_Canvas, x, y, radius);
    FinishPath(color, width);
}

void Painter::Line(float x0, float y0, float x1, float y1, float width, Pixel color)
{
    plutovg_canvas_move_to(m_Canvas, x0, y0);
    plutovg_canvas_line_to(m_Canvas, x1, y1);
    FinishPath(color, width);
}

void Painter::FinishPath(Pixel color, float width)
{
    SetColor(color);
    plutovg_canvas_set_line_width(m_Canvas, width);
    plutovg_canvas_stroke(m_Canvas);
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

static float GridOf(Icon icon)
{
    return icon == Icon::Swap ? 16.0f : icon == Icon::Open || icon == Icon::Check ? 12.0f : 20.0f;
}

void Painter::Glyph(Icon icon, const Box &box, int size, Pixel color)
{
    plutovg_path_t *&path = m_Icons[(int)icon];

    if (!path)
    {
        int length = 0;
        const char *data = m_Device->IconData(icon, &length);
        path = ParseIcon(data, length);
    }
    plutovg_canvas_save(m_Canvas);
    plutovg_canvas_translate(m_Canvas, (float)(box.Left + (box.Width() - size) / 2),
                             (float)(box.Top + (box.Height() - size) / 2));
    plutovg_canvas_scale(m_Canvas, size / GridOf(icon), size / GridOf(icon));
    SetColor(color);
    plutovg_canvas_fill_path(m_Canvas, path);
    plutovg_canvas_restore(m_Canvas);
}

void Painter::Text(const wchar_t *text, const Box &box, const Face &face, Align align, Pixel color)
{
    int count = (int)wcslen(text);
    wchar_t cut[160];

    if (Intersect(box, m_Clip).Empty())
        return;
    if (m_Device->TextWidth(text, count, face) > box.Width())
    {
        count = Min(count, 158);
        memcpy(cut, text, (size_t)count * sizeof(wchar_t));
        do
        {
            cut[count] = 0x2026;
        } while (count > 0 && m_Device->TextWidth(cut, count + 1, face) > box.Width() && count--);
        text = cut;
        count++;
    }
    m_Device->PaintText(m_Target, box, Intersect(box, m_Clip), text, count, face, align, color);
}

}
