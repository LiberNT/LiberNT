/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Brush strokes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "stroke.h"

namespace Paint
{

static uint32_t Hash(uint32_t v)
{
    v = (v ^ (v >> 16)) * 0x45d9f3bu;
    v = (v ^ (v >> 16)) * 0x45d9f3bu;
    return v ^ (v >> 16);
}

static float Grain(int x, int y)
{
    float fine = (Hash((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u) & 1023) / 1023.0f;
    float coarse = (Hash((uint32_t)(x >> 1) * 83492791u ^ (uint32_t)(y >> 1) * 29791u) & 1023) / 1023.0f;
    return fine * 0.45f + coarse * 0.55f;
}

Stroke::Stroke() :
    m_Document(NULL), m_Kind(StrokeKind::Paint), m_Pixels(NULL), m_Mask(NULL), m_Left(0), m_Cos(1), m_Sin(0),
    m_Moved(false), m_Seed(1)
{
    memset(&m_Style, 0, sizeof(m_Style));
    memset(&m_Last, 0, sizeof(m_Last));
    memset(&m_Middle, 0, sizeof(m_Middle));
    memset(m_Bristles, 0, sizeof(m_Bristles));
}

Stroke::~Stroke()
{
    Cancel();
}

bool Stroke::Begin(Document *document, const BrushStyle &style, StrokeKind kind, float x, float y, float pressure)
{
    Cancel();
    m_Pixels = document->BeginEdit();
    if (!m_Pixels)
        return false;
    m_Mask = kind == StrokeKind::Blur ? NULL : Coverage::Create(document->Width(), document->Height());
    if (!m_Mask && kind != StrokeKind::Blur)
    {
        document->CancelEdit();
        return false;
    }
    m_Document = document;
    m_Style = style;
    m_Kind = kind;
    m_Last.X = x;
    m_Last.Y = y;
    m_Last.Force = pressure;
    m_Middle = m_Last;
    m_Left = 0;
    m_Moved = false;
    m_Cos = 1;
    m_Sin = 0;
    m_Seed = Hash(m_Seed + 1);
    for (int i = 0; i < 64; i++)
        m_Bristles[i] = 0.62f + 0.38f * ((Hash(m_Seed + (uint32_t)i) & 255) / 255.0f);
    return true;
}

float Stroke::Cover(float dx, float dy, float radius, float force, int px, int py) const
{
    float along = dx * m_Cos + dy * m_Sin, across = dy * m_Cos - dx * m_Sin, distance, cover, at;

    switch (m_Style.Shape)
    {
        case Tip::Flat:
            cover = Clamp(radius - fabsf(across) + 0.5f, 0.0f, 1.0f) *
                    Clamp(Max(0.75f, radius * 0.22f) - fabsf(along) + 0.5f, 0.0f, 1.0f);
            if (cover <= 0 || radius < 3)
                return cover;
            at = Clamp((across / radius + 1) * 31.5f, 0.0f, 62.99f);
            return cover * (m_Bristles[(int)at] * (1 - (at - (int)at)) + m_Bristles[(int)at + 1] * (at - (int)at));
        case Tip::Air:
            distance = (dx * dx + dy * dy) / (radius * radius);
            return distance >= 1 ? 0 : (1 - distance) * (1 - distance);
        case Tip::Nib:
            along = (dx - dy) * 0.70711f;
            across = (dx + dy) * 0.70711f;
            distance = sqrtf(along * along + across * across * 16);
            return Clamp((radius - distance) / (distance > 0 && fabsf(across) * 4 > fabsf(along) ? 4.0f : 1.0f) + 0.5f,
                         0.0f, 1.0f);
        case Tip::Chalk:
            cover = Clamp(radius - sqrtf(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
            return cover <= 0 ? 0 : cover * Clamp((Grain(px, py) - 0.62f + 0.3f * force) * 4, 0.0f, 1.0f);
        case Tip::Pencil:
            cover = Clamp(radius - sqrtf(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
            return cover <= 0 ? 0 : cover * (0.55f + 0.45f * Grain(px, py)) * (0.5f + 0.5f * force);
        default:
            return Clamp(radius - sqrtf(dx * dx + dy * dy) + 0.5f, 0.0f, 1.0f);
    }
}

Box Stroke::Stamp(const Sample &at, float angle)
{
    float force = m_Style.Pressure ? Clamp(at.Force, 0.02f, 1.0f) : 1;
    float scale = m_Style.Shape == Tip::Air || m_Style.Shape == Tip::Pencil ? 1 : 0.25f + 0.75f * force;
    float radius = Max(0.5f, m_Style.Size * scale / 2), flow = 65535.0f * (m_Style.Shape == Tip::Air ? 0.16f * force : 1);
    int reach = (int)ceilf(radius * (m_Style.Shape == Tip::Flat ? 1.05f : 1.0f)) + 2;
    int cx = (int)floorf(at.X), cy = (int)floorf(at.Y);
    Box box = Intersect(MakeBox(cx - reach, cy - reach, cx + reach + 1, cy + reach + 1), m_Document->Bounds());

    m_Cos = cosf(angle);
    m_Sin = sinf(angle);
    if (box.Empty())
        return MakeBox(0, 0, 0, 0);
    if (m_Kind == StrokeKind::Blur)
    {
        Soften(box, at, radius);
        return box;
    }
    for (int y = box.Top; y < box.Bottom; y++)
    {
        uint16_t *row = m_Mask->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            float cover = Cover(x + 0.5f - at.X, y + 0.5f - at.Y, radius, force, x, y);
            if (cover <= 0)
                continue;
            if (m_Style.Shape == Tip::Air)
                row[x] = (uint16_t)(row[x] + (65535 - row[x]) / 65535.0f * cover * flow);
            else
                row[x] = Max(row[x], (uint16_t)(cover * flow));
        }
    }
    return box;
}

void Stroke::Soften(const Box &area, const Sample &at, float radius)
{
    int reach = Clamp(Round(m_Style.Size / 12), 1, 24);
    Box wide = Intersect(Inflate(area, reach), m_Document->Bounds());
    Image *copy = Cropped(m_Pixels, wide);
    const Mask *mask = m_Document->Selection();

    if (!copy)
        return;
    BoxBlur(copy, copy->Bounds(), reach);
    for (int y = area.Top; y < area.Bottom; y++)
    {
        Pixel *row = m_Pixels->Row(y);
        const Pixel *soft = copy->Row(y - wide.Top);
        for (int x = area.Left; x < area.Right; x++)
        {
            float dx = x + 0.5f - at.X, dy = y + 0.5f - at.Y;
            float part = 1 - (dx * dx + dy * dy) / (radius * radius);
            unsigned amount = part <= 0 ? 0 : (unsigned)(part * m_Style.Opacity * 0.5f);
            if (mask)
                amount = Mul255(amount, mask->Row(y)[x]);
            if (amount)
                row[x] = Mix(row[x], soft[x - wide.Left], amount);
        }
    }
    copy->Release();
}

void Stroke::Blend(const Box &area)
{
    const Mask *mask = m_Document->Selection();
    const Image *before = m_Document->Before();

    for (int y = area.Top; m_Kind != StrokeKind::Blur && y < area.Bottom; y++)
    {
        Pixel *row = m_Pixels->Row(y);
        const Pixel *old = before->Row(y);
        const uint16_t *cover = m_Mask->Row(y);
        for (int x = area.Left; x < area.Right; x++)
        {
            unsigned amount;
            if (!cover[x])
                continue;
            amount = (cover[x] * m_Style.Opacity + 32767) / 65535;
            if (mask)
                amount = Mul255(amount, mask->Row(y)[x]);
            row[x] = m_Kind == StrokeKind::Erase ? ScalePixel(old[x], 255 - amount) :
                                                   Over(ScalePixel(m_Style.Color, amount), old[x]);
        }
    }
    m_Document->Edited(area);
}

Box Stroke::Curve(const Sample &from, const Sample &control, const Sample &to)
{
    float length = hypotf(control.X - from.X, control.Y - from.Y) + hypotf(to.X - control.X, to.Y - control.Y);
    float share = m_Style.Shape == Tip::Air ? 0.12f : m_Kind == StrokeKind::Blur ? 0.2f : 0.05f;
    float gap = Max(0.5f, m_Style.Size * share), at = m_Left;
    Box dirty = { 0, 0, 0, 0 };

    if (m_Style.Shape == Tip::Nib)
        gap = Max(0.5f, m_Style.Size * 0.03f);
    if (length < 0.01f)
        return dirty;
    for (; at <= length; at += gap)
    {
        float t = at / length, u = 1 - t;
        Sample s;
        float tx = 2 * u * (control.X - from.X) + 2 * t * (to.X - control.X);
        float ty = 2 * u * (control.Y - from.Y) + 2 * t * (to.Y - control.Y);
        s.X = u * u * from.X + 2 * u * t * control.X + t * t * to.X;
        s.Y = u * u * from.Y + 2 * u * t * control.Y + t * t * to.Y;
        s.Force = u * u * from.Force + 2 * u * t * control.Force + t * t * to.Force;
        if (fabsf(tx) + fabsf(ty) < 0.01f)
        {
            tx = to.X - from.X;
            ty = to.Y - from.Y;
        }
        dirty = Unite(dirty, Stamp(s, atan2f(ty, tx)));
    }
    m_Left = at - length;
    return dirty;
}

Box Stroke::MoveTo(float x, float y, float pressure)
{
    Sample next = { x, y, pressure }, middle;
    Box dirty;

    if (!m_Document || (x == m_Last.X && y == m_Last.Y))
        return MakeBox(0, 0, 0, 0);
    middle.X = (m_Last.X + x) / 2;
    middle.Y = (m_Last.Y + y) / 2;
    middle.Force = (m_Last.Force + pressure) / 2;
    dirty = Curve(m_Middle, m_Last, middle);
    m_Middle = middle;
    m_Last = next;
    m_Moved = true;
    if (!dirty.Empty())
        Blend(dirty);
    return dirty;
}

Box Stroke::End()
{
    Box dirty;

    if (!m_Document)
        return MakeBox(0, 0, 0, 0);
    dirty = m_Moved ? Curve(m_Middle, m_Last, m_Last) : Stamp(m_Last, 0);
    if (!m_Moved && m_Style.Shape == Tip::Air)
    {
        for (int i = 0; i < 4; i++)
            Stamp(m_Last, 0);
    }
    if (!dirty.Empty())
        Blend(dirty);
    m_Document->CommitEdit();
    m_Document = NULL;
    Drop(m_Mask);
    return dirty;
}

void Stroke::Cancel()
{
    if (m_Document)
        m_Document->CancelEdit();
    m_Document = NULL;
    Drop(m_Mask);
}

}
