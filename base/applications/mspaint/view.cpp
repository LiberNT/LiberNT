/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Canvas view: zoom, rotation and pan
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "studio.h"

namespace Paint
{

static const float DegreesToRadians = 0.01745329252f;

Point Studio::ToScreen(float x, float y) const
{
    const Tab *tab = m_Tabs[m_Current];
    const View &v = tab->Look;
    float c = cosf(v.Angle * DegreesToRadians) * v.Zoom, s = sinf(v.Angle * DegreesToRadians) * v.Zoom;
    float dx = x - tab->Doc->Width() / 2.0f, dy = y - tab->Doc->Height() / 2.0f;
    Point p = { (m_CanvasBox.Left + m_CanvasBox.Right) / 2.0f + v.PanX + dx * c - dy * s,
                (m_CanvasBox.Top + m_CanvasBox.Bottom) / 2.0f + v.PanY + dx * s + dy * c };
    return p;
}

Point Studio::ToDocument(float x, float y) const
{
    const Tab *tab = m_Tabs[m_Current];
    const View &v = tab->Look;
    float c = cosf(v.Angle * DegreesToRadians) / v.Zoom, s = sinf(v.Angle * DegreesToRadians) / v.Zoom;
    float dx = x - (m_CanvasBox.Left + m_CanvasBox.Right) / 2.0f - v.PanX;
    float dy = y - (m_CanvasBox.Top + m_CanvasBox.Bottom) / 2.0f - v.PanY;
    Point p = { tab->Doc->Width() / 2.0f + dx * c + dy * s, tab->Doc->Height() / 2.0f - dx * s + dy * c };
    return p;
}

Box Studio::ScreenBox(const Box &area, int margin) const
{
    Point p[4] = { ToScreen((float)area.Left, (float)area.Top), ToScreen((float)area.Right, (float)area.Top),
                   ToScreen((float)area.Right, (float)area.Bottom), ToScreen((float)area.Left, (float)area.Bottom) };
    float left = p[0].X, right = p[0].X, top = p[0].Y, bottom = p[0].Y;

    for (int i = 1; i < 4; i++)
    {
        left = Min(left, p[i].X);
        right = Max(right, p[i].X);
        top = Min(top, p[i].Y);
        bottom = Max(bottom, p[i].Y);
    }
    left = Clamp(left, -100000.0f, 100000.0f);
    top = Clamp(top, -100000.0f, 100000.0f);
    right = Clamp(right, -100000.0f, 100000.0f);
    bottom = Clamp(bottom, -100000.0f, 100000.0f);
    return Inflate(MakeBox((int)floorf(left), (int)floorf(top), (int)ceilf(right), (int)ceilf(bottom)), margin);
}

void Studio::ViewChanged()
{
    Tab *tab = m_Tabs[m_Current];
    View &v = tab->Look;
    float reachX = (m_CanvasBox.Width() + tab->Doc->Width() * v.Zoom) / 2 - S(40);
    float reachY = (m_CanvasBox.Height() + tab->Doc->Height() * v.Zoom) / 2 - S(40);

    v.PanX = Clamp(v.PanX, -Max(0.0f, reachX), Max(0.0f, reachX));
    v.PanY = Clamp(v.PanY, -Max(0.0f, reachY), Max(0.0f, reachY));
    if (v.Angle == 0 && v.Zoom >= 1)
    {
        Point origin = ToScreen(0, 0);
        v.PanX += floorf(origin.X + 0.5f) - origin.X;
        v.PanY += floorf(origin.Y + 0.5f) - origin.Y;
    }
    Layout();
    InvalidateCanvas();
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_CanvasBox.Top));
}

void Studio::FitView()
{
    Tab *tab = m_Tabs[m_Current];
    View &v = tab->Look;
    float c = fabsf(cosf(v.Angle * DegreesToRadians)), s = fabsf(sinf(v.Angle * DegreesToRadians));
    float w = tab->Doc->Width() * c + tab->Doc->Height() * s, h = tab->Doc->Width() * s + tab->Doc->Height() * c;
    float zoom = Min((m_CanvasBox.Width() - S(44)) / w, (m_CanvasBox.Height() - S(44)) / h);

    v.Zoom = Clamp(zoom, 0.01f, Max(1.0f, floorf(m_Scale + 0.01f)));
    v.PanX = v.PanY = 0;
    v.Fit = true;
    ViewChanged();
}

void Studio::SetZoom(float zoom, float x, float y)
{
    View &v = m_Tabs[m_Current]->Look;
    Point at = ToDocument(x, y), moved;

    v.Zoom = Clamp(zoom, 0.02f, 64.0f);
    if (fabsf(v.Zoom - 1) < 0.01f)
        v.Zoom = 1;
    moved = ToScreen(at.X, at.Y);
    v.PanX += x - moved.X;
    v.PanY += y - moved.Y;
    v.Fit = false;
    ViewChanged();
}

void Studio::ZoomStep(int direction, float x, float y)
{
    static const float Steps[] = { 0.02f, 0.05f, 0.1f, 0.17f, 0.25f, 0.33f, 0.5f, 0.67f, 0.75f, 1, 1.25f, 1.5f, 2,
                                   3, 4, 6, 8, 12, 16, 24, 32, 48, 64 };
    const int count = sizeof(Steps) / sizeof(Steps[0]);
    float zoom = m_Tabs[m_Current]->Look.Zoom;
    int i;

    if (direction > 0)
    {
        for (i = 0; i < count - 1 && Steps[i] <= zoom * 1.001f; i++)
            ;
    }
    else
    {
        for (i = count - 1; i > 0 && Steps[i] >= zoom * 0.999f; i--)
            ;
    }
    SetZoom(Steps[i], x, y);
}

void Studio::SetAngle(float angle)
{
    View &v = m_Tabs[m_Current]->Look;

    while (angle > 180)
        angle -= 360;
    while (angle <= -180)
        angle += 360;
    v.Angle = floorf(angle + 0.5f);
    if (v.Fit)
        FitView();
    else
        ViewChanged();
}

void Studio::RebuildLevels()
{
    Tab *tab = m_Tabs[m_Current];
    int w = tab->Doc->Width(), h = tab->Doc->Height();

    for (int i = 0; i < tab->LevelCount; i++)
        Drop(tab->Levels[i]);
    tab->LevelCount = 0;
    while (tab->LevelCount < MaxLevels && Max(w, h) > 64)
    {
        w = Max(1, (w + 1) / 2);
        h = Max(1, (h + 1) / 2);
        if (!(tab->Levels[tab->LevelCount] = Image::Create(w, h)))
            break;
        tab->LevelCount++;
    }
    UpdateLevels(tab->Doc->Bounds());
}

void Studio::UpdateLevels(const Box &area)
{
    Tab *tab = m_Tabs[m_Current];
    const Image *from = tab->Doc->Flat();
    Box box = Intersect(area, from->Bounds());

    for (int i = 0; i < tab->LevelCount; i++)
    {
        Image *to = tab->Levels[i];
        box = Intersect(MakeBox(box.Left / 2, box.Top / 2, (box.Right + 1) / 2, (box.Bottom + 1) / 2), to->Bounds());
        for (int y = box.Top; y < box.Bottom; y++)
        {
            const Pixel *a = from->Row(Min(y * 2, from->Height - 1)), *b = from->Row(Min(y * 2 + 1, from->Height - 1));
            Pixel *out = to->Row(y);
            for (int x = box.Left; x < box.Right; x++)
            {
                int x0 = Min(x * 2, from->Width - 1), x1 = Min(x * 2 + 1, from->Width - 1);
                Pixel p[4] = { a[x0], a[x1], b[x0], b[x1] };
                uint32_t low = 0x00020002, high = 0x00020002;
                for (int k = 0; k < 4; k++)
                {
                    low += p[k] & 0x00FF00FF;
                    high += (p[k] >> 8) & 0x00FF00FF;
                }
                out[x] = ((low >> 2) & 0x00FF00FF) | (((high >> 2) & 0x00FF00FF) << 8);
            }
        }
        from = to;
    }
}

static inline Pixel Lerp256(Pixel a, Pixel b, unsigned t)
{
    uint32_t low = ((a & 0x00FF00FF) * (256 - t) + (b & 0x00FF00FF) * t + 0x00800080) >> 8;
    uint32_t high = ((a >> 8) & 0x00FF00FF) * (256 - t) + ((b >> 8) & 0x00FF00FF) * t + 0x00800080;
    return (low & 0x00FF00FF) | (high & 0xFF00FF00);
}

void Studio::PaintArt(const Box &clip)
{
    const Tab *tab = m_Tabs[m_Current];
    const Surface &target = m_Painter.Target();
    const Image *image = tab->Doc->Flat();
    const Mask *quick = tab->Doc->QuickMask();
    Box box = Intersect(ScreenBox(tab->Doc->Bounds(), 1), clip);
    float zoom = tab->Look.Zoom, level = 1;
    float c = cosf(tab->Look.Angle * DegreesToRadians), s = sinf(tab->Look.Angle * DegreesToRadians);
    float width = (float)tab->Doc->Width(), height = (float)tab->Doc->Height();
    bool smooth = zoom < 2 && !(zoom == 1 && tab->Look.Angle == 0);
    int square = Max(4, S(8)), index = 0;

    while (index < tab->LevelCount && zoom / level < 0.75f)
    {
        level /= 2;
        image = tab->Levels[index++];
    }
    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *row = target.Data + (size_t)y * target.Width;
        Point at = ToDocument(box.Left + 0.5f, y + 0.5f);
        for (int x = box.Left; x < box.Right; x++)
        {
            float u = at.X + (x - box.Left) * c / zoom, v = at.Y - (x - box.Left) * s / zoom;
            Pixel p;
            if (u < 0 || v < 0 || u >= width || v >= height)
                continue;
            if (smooth)
            {
                float fu = Max(0.0f, u * level - 0.5f), fv = Max(0.0f, v * level - 0.5f);
                int iu = Min((int)fu, image->Width - 1), iv = Min((int)fv, image->Height - 1);
                int nu = Min(iu + 1, image->Width - 1), nv = Min(iv + 1, image->Height - 1);
                unsigned tu = (unsigned)((fu - iu) * 256) & 255, tv = (unsigned)((fv - iv) * 256) & 255;
                const Pixel *a = image->Row(iv), *b = image->Row(nv);
                p = Lerp256(Lerp256(a[iu], a[nu], tu), Lerp256(b[iu], b[nu], tu), tv);
            }
            else
            {
                p = image->Row(Min((int)(v * level), image->Height - 1))[Min((int)(u * level), image->Width - 1)];
            }
            if (AlphaOf(p) != 255)
            {
                bool dark = ((x / square) ^ (y / square)) & 1;
                p = Over(p, dark ? 0xFFC8C8C8 : 0xFFE4E4E4);
            }
            if (quick)
                p = Mix(p | 0xFF000000, 0xFFFF0000, (255 - quick->Row((int)v)[(int)u]) / 2);
            row[x] = p | 0xFF000000;
        }
    }
}

void Studio::PaintGrid(const Box &clip)
{
    const Tab *tab = m_Tabs[m_Current];
    const Surface &target = m_Painter.Target();
    Point origin = ToScreen(0, 0);
    float zoom = tab->Look.Zoom;
    Box box = Intersect(ScreenBox(tab->Doc->Bounds(), 0), clip);

    if (!m_Settings.PixelGrid || zoom < 8 * m_Scale || tab->Look.Angle != 0 || box.Empty())
        return;
    for (int i = Max(1, (int)((box.Left - origin.X) / zoom)); i < tab->Doc->Width(); i++)
    {
        int x = (int)floorf(origin.X + i * zoom + 0.5f);
        if (x >= box.Right)
            break;
        for (int y = box.Top; x >= box.Left && y < box.Bottom; y++)
            target.Data[(size_t)y * target.Width + x] = Mix(target.Data[(size_t)y * target.Width + x], 0xFF808080, 90);
    }
    for (int i = Max(1, (int)((box.Top - origin.Y) / zoom)); i < tab->Doc->Height(); i++)
    {
        int y = (int)floorf(origin.Y + i * zoom + 0.5f);
        if (y >= box.Bottom)
            break;
        for (int x = box.Left; y >= box.Top && x < box.Right; x++)
            target.Data[(size_t)y * target.Width + x] = Mix(target.Data[(size_t)y * target.Width + x], 0xFF808080, 90);
    }
}

void Studio::PaintSelection(const Box &clip)
{
    const Tab *tab = m_Tabs[m_Current];
    bool moving = m_MoveMask && (m_Drag == Drag::Move || m_Drag == Drag::Outline);
    const Mask *mask = m_TryMask ? m_TryMask : moving ? m_MoveMask : tab->Doc->Selection();
    const Surface &target = m_Painter.Target();
    float zoom = tab->Look.Zoom;
    float c = cosf(tab->Look.Angle * DegreesToRadians) / zoom, s = sinf(tab->Look.Angle * DegreesToRadians) / zoom;
    int offsetX = moving ? Round(m_To.X - m_From.X) : 0;
    int offsetY = moving ? Round(m_To.Y - m_From.Y) : 0;
    int dash = Max(4, S(4));
    Box bounds, box;
    uint8_t *above;

    if (!mask || m_Transforming)
        return;
    bounds = Offset(MaskBounds(mask), offsetX, offsetY);
    box = Intersect(ScreenBox(bounds, 2), clip);
    if (box.Empty() || !(above = (uint8_t *)Allocate((size_t)box.Width(), 1)))
        return;
    for (int y = box.Top - 1; y < box.Bottom; y++)
    {
        Pixel *row = y < 0 ? NULL : target.Data + (size_t)y * target.Width;
        Point at = ToDocument(box.Left - 0.5f, y + 0.5f);
        uint8_t before = 0;
        for (int x = box.Left - 1; x < box.Right; x++)
        {
            int u = (int)floorf(at.X + (x - box.Left + 1) * c) - offsetX;
            int v = (int)floorf(at.Y - (x - box.Left + 1) * s) - offsetY;
            uint8_t in = mask->Bounds().Contains(u, v) && mask->Row(v)[u] >= 128;
            if (x >= box.Left)
            {
                if (y >= box.Top && (in != before || in != above[x - box.Left]))
                    row[x] = ((x + y) / dash) & 1 ? 0xFFFFFFFF : 0xFF000000;
                above[x - box.Left] = in;
            }
            before = in;
        }
    }
    Free(above);
}

}
