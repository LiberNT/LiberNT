/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Brush strokes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "stroke.h"

namespace Paint
{
static float Grain(int x, int y)
{
    float fine = (Hash((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u) & 1023) / 1023.0f;
    float coarse = (Hash((uint32_t)(x >> 1) * 83492791u ^ (uint32_t)(y >> 1) * 29791u) & 1023) / 1023.0f;
    return fine * 0.45f + coarse * 0.55f;
}

bool MakeTip(const Image *image, Mask **tip)
{
    Mask *mask = Mask::Create(image->Width, image->Height), *cut = NULL;
    Box box;
    int side;

    *tip = NULL;
    if (!mask)
        return false;
    for (size_t i = 0; i < mask->Bytes(); i++)
        mask->Data[i] = (uint8_t)(255 - LumaOf(Over(image->Data[i], 0xFFFFFFFF)));
    box = MaskBounds(mask);
    side = Max(box.Width(), box.Height());
    if (!box.Empty())
        cut = CroppedMask(mask, box);
    mask->Release();
    if (cut && side > MaxTip)
    {
        mask = ResizedMask(cut, Max(1, cut->Width * MaxTip / side), Max(1, cut->Height * MaxTip / side), Sampling::Smooth);
        cut->Release();
        cut = mask;
    }
    *tip = cut;
    return cut || box.Empty();
}

Stroke::Stroke() :
    m_Document(NULL), m_Kind(StrokeKind::Paint), m_Pixels(NULL), m_Mask(NULL), m_Print(NULL), m_Carried(NULL),
    m_CarrySide(0), m_Left(0), m_Cos(1), m_Sin(0), m_HeadX(0), m_HeadY(0),
    m_Moved(false), m_Failed(false), m_Seed(1)
{
    memset(&m_Touched, 0, sizeof(m_Touched));
    memset(&m_Style, 0, sizeof(m_Style));
    memset(&m_Last, 0, sizeof(m_Last));
    memset(&m_Middle, 0, sizeof(m_Middle));
    memset(&m_Hand, 0, sizeof(m_Hand));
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
    if (kind == StrokeKind::Smudge)
    {
        m_CarrySide = 2 * ((int)ceilf(style.Size / 2) + 2) + 1;
        m_Carried = (float *)Allocate((size_t)m_CarrySide * m_CarrySide, 4 * sizeof(float));
    }
    else if (kind != StrokeKind::Blur)
        m_Mask = Coverage::Create(document->Width(), document->Height());
    if (style.Shape == Tip::Print)
    {
        float scale = style.Size / Max(style.Print->Width, style.Print->Height);
        m_Print = ResizedMask(style.Print, Max(1, Round(style.Print->Width * scale)),
                              Max(1, Round(style.Print->Height * scale)), Sampling::Smooth);
    }
    if ((!m_Mask && !m_Carried && kind != StrokeKind::Blur) || (!m_Print && style.Shape == Tip::Print))
    {
        Drop(m_Mask);
        Drop(m_Print);
        Free(m_Carried);
        m_Carried = NULL;
        document->CancelEdit();
        return false;
    }
    m_Document = document;
    m_Style = style;
    m_Kind = kind;
    m_Touched = MakeBox(0, 0, 0, 0);
    if (kind == StrokeKind::Smudge || kind == StrokeKind::Clone || kind == StrokeKind::Heal)
        m_Style.Mirror = 0;
    m_Last.X = x;
    m_Last.Y = y;
    m_Last.Force = pressure;
    m_Middle = m_Hand = m_Last;
    m_Left = 0;
    m_Moved = m_Failed = false;
    m_Cos = 1;
    m_Sin = 0;
    m_HeadX = m_HeadY = 0;
    m_Seed = Hash(m_Seed + 1);
    for (int i = 0; i < 64; i++)
        m_Bristles[i] = 0.62f + 0.38f * ((Hash(m_Seed + (uint32_t)i) & 255) / 255.0f);
    return true;
}

float Stroke::PrintAt(float dx, float dy, float radius) const
{
    float scale = m_Style.Size / (2 * radius), sum = 0;
    float u = dx * scale + m_Print->Width / 2.0f - 0.5f, v = dy * scale + m_Print->Height / 2.0f - 0.5f;

    if (scale == 1)
    {
        u = floorf(u + 0.5f);
        v = floorf(v + 0.5f);
    }
    for (int i = 0; i < 4; i++)
    {
        int x = (int)floorf(u) + (i & 1), y = (int)floorf(v) + (i >> 1);
        if (x >= 0 && y >= 0 && x < m_Print->Width && y < m_Print->Height)
            sum += m_Print->Row(y)[x] / 255.0f * (1 - fabsf(u - x)) * (1 - fabsf(v - y));
    }
    return sum;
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
        case Tip::Print:
            return PrintAt(dx, dy, radius);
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
            distance = sqrtf(dx * dx + dy * dy);
            cover = Clamp(radius - distance + 0.5f, 0.0f, 1.0f);
            at = radius * m_Style.Hardness / 100;
            if (cover <= 0 || m_Style.Hardness >= 100 || distance <= at)
                return cover;
            at = Clamp((distance - at) / (radius - at), 0.0f, 1.0f);
            return Min(cover, 1 - at * at * (3 - 2 * at));
    }
}

Box Stroke::Stamp(const Sample &at, float angle)
{
    Box dirty = { 0, 0, 0, 0 };

    m_Cos = cosf(angle);
    m_Sin = sinf(angle);
    for (int i = 0; i < 4; i++)
    {
        Sample here = at;
        if (i & ~m_Style.Mirror)
            continue;
        if (i & MirrorSides)
            here.X = m_Document->Width() - at.X;
        if (i & MirrorTops)
            here.Y = m_Document->Height() - at.Y;
        dirty = Unite(dirty, StampOne(here, at, i));
    }
    return dirty;
}

Box Stroke::StampOne(const Sample &at, const Sample &from, int mirror)
{
    int right = m_Document->Width() - 1, bottom = m_Document->Height() - 1;
    float force = m_Style.Pressure ? Clamp(at.Force, 0.02f, 1.0f) : 1;
    float scale = m_Style.Shape == Tip::Air || m_Style.Shape == Tip::Pencil ? 1 : 0.25f + 0.75f * force;
    float radius = Max(0.5f, m_Style.Size * scale / 2), flow = 65535.0f * (m_Style.Shape == Tip::Air ? 0.16f * force : 1);
    int reach = (int)ceilf(radius * (m_Style.Shape == Tip::Flat ? 1.05f : 1.0f)) + 2;
    int cx = (int)floorf(at.X), cy = (int)floorf(at.Y);
    Box box = Intersect(MakeBox(cx - reach, cy - reach, cx + reach + 1, cy + reach + 1), m_Document->Bounds());

    if (box.Empty())
        return MakeBox(0, 0, 0, 0);
    if (m_Kind == StrokeKind::Blur)
    {
        Soften(box, at, radius);
        return box;
    }
    if (m_Kind == StrokeKind::Smudge)
    {
        Drag(box, at, radius);
        return box;
    }
    for (int y = box.Top; y < box.Bottom; y++)
    {
        uint16_t *row = m_Mask->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            int ox = mirror & MirrorSides ? right - x : x, oy = mirror & MirrorTops ? bottom - y : y;
            float cover = Cover(ox + 0.5f - from.X, oy + 0.5f - from.Y, radius, force, ox, oy);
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

void Stroke::Drag(const Box &area, const Sample &at, float radius)
{
    const Mask *mask = m_Document->Selection();
    int left = (int)floorf(at.X) - m_CarrySide / 2, top = (int)floorf(at.Y) - m_CarrySide / 2;
    float hold = m_Moved ? m_Style.Opacity / 255.0f : 0;

    for (int y = area.Top; y < area.Bottom; y++)
    {
        Pixel *row = m_Pixels->Row(y);
        for (int x = area.Left; x < area.Right; x++)
        {
            float *carry = m_Carried + ((size_t)(y - top) * m_CarrySide + x - left) * 4;
            float cover = Cover(x + 0.5f - at.X, y + 0.5f - at.Y, radius, 1, x, y), out[4];
            if (mask)
                cover *= mask->Row(y)[x] / 255.0f;
            for (int c = 0; c < 4; c++)
            {
                float here = (float)((row[x] >> (c * 8)) & 255);
                carry[c] = here + (carry[c] - here) * hold;
                out[c] = here + (carry[c] - here) * cover;
            }
            if (m_Moved && cover > 0)
            {
                int a = Clamp(Round(out[3]), 0, 255);
                row[x] = MakePixel((unsigned)a, (unsigned)Clamp(Round(out[2]), 0, a),
                                   (unsigned)Clamp(Round(out[1]), 0, a), (unsigned)Clamp(Round(out[0]), 0, a));
            }
        }
    }
}

Pixel Stroke::Change(const Image *before, Pixel old, int x, int y, unsigned amount) const
{
    Pixel p = Unpremultiply(old);
    float part = amount / 255.0f, v[3] = { (float)RedOf(p), (float)GreenOf(p), (float)BlueOf(p) }, gray;

    if (!AlphaOf(old))
        return old;
    if (m_Kind == StrokeKind::Sharpen)
    {
        float sum[3] = { 0, 0, 0 };
        static const float Weights[3] = { 0.25f, 0.5f, 0.25f };
        for (int k = 0; k < 9; k++)
        {
            Pixel q = Unpremultiply(before->Row(Clamp(y + k / 3 - 1, 0, before->Height - 1))
                                                    [Clamp(x + k % 3 - 1, 0, before->Width - 1)]);
            float w = Weights[k / 3] * Weights[k % 3];
            if (!AlphaOf(q))
                q = p;
            sum[0] += w * RedOf(q);
            sum[1] += w * GreenOf(q);
            sum[2] += w * BlueOf(q);
        }
        for (int c = 0; c < 3; c++)
            v[c] += (v[c] - sum[c]) * 2 * part;
    }
    else if (m_Kind == StrokeKind::Sponge)
    {
        gray = 0.2126f * v[0] + 0.7152f * v[1] + 0.0722f * v[2];
        for (int c = 0; c < 3; c++)
            v[c] += (gray - v[c]) * part;
    }
    else
    {
        float power = m_Kind == StrokeKind::Dodge ? 1 / (1 + part) : 1 + part;
        for (int c = 0; c < 3; c++)
            v[c] = 255 * powf(v[c] / 255, power);
    }
    return Premultiply(MakePixel(AlphaOf(p), (unsigned)Clamp(Round(v[0]), 0, 255),
                                 (unsigned)Clamp(Round(v[1]), 0, 255), (unsigned)Clamp(Round(v[2]), 0, 255)));
}

void Stroke::Blend(const Box &area)
{
    const Mask *mask = m_Document->Selection();
    const Image *before = m_Document->Before();

    for (int y = area.Top; m_Mask && y < area.Bottom; y++)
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
            if (m_Kind == StrokeKind::Paint || m_Kind == StrokeKind::Clone || m_Kind == StrokeKind::Heal)
            {
                Pixel top = m_Style.Color;
                if (m_Kind == StrokeKind::Heal && m_Style.FindSource)
                {
                    top = 0xFF000000;
                    amount = Mul255(amount, 90);
                }
                else if (m_Kind != StrokeKind::Paint)
                {
                    int u = x + m_Style.ShiftX, v = y + m_Style.ShiftY;
                    top = before->Bounds().Contains(u, v) ? before->Row(v)[u] : 0;
                }
                top = ScalePixel(top, amount);
                row[x] = m_Document->Locked() ? Atop(top, old[x]) : Over(top, old[x]);
            }
            else
                row[x] = m_Kind == StrokeKind::Erase ? ScalePixel(old[x], 255 - amount) :
                                                       Change(before, old[x], x, y, amount);
        }
    }
    m_Touched = Unite(m_Touched, area);
    m_Document->Edited(area);
}

bool Stroke::FindShift(const Box &area, int *shiftX, int *shiftY) const
{
    const Image *before = m_Document->Before();
    Box bounds = m_Document->Bounds();
    int step = Max(1, (int)sqrtf(area.Width() * (float)area.Height() / 3000));
    float reach = Max(m_Style.Size, 4.0f), best = -1;

    for (int turn = 0; turn < 160; turn++)
    {
        float angle = turn % 16 * 0.39269908f, far = reach * (1.25f + turn / 16 * 0.5f), sum = 0;
        int dx = Round(cosf(angle) * far), dy = Round(sinf(angle) * far), count = 0;
        bool good = true;
        for (int y = area.Top; good && y < area.Bottom; y += step)
        {
            for (int x = area.Left; good && x < area.Right; x += step)
            {
                bool edge = false;
                if (!Covered(x, y))
                {
                    for (int k = 0; !edge && k < 4; k++)
                    {
                        int u = x + (k == 0 ? 2 : k == 1 ? -2 : 0), v = y + (k == 2 ? 2 : k == 3 ? -2 : 0);
                        edge = bounds.Contains(u, v) && Covered(u, v);
                    }
                    if (!edge)
                        continue;
                }
                good = bounds.Contains(x + dx, y + dy) && !Covered(x + dx, y + dy);
                if (!good || !edge)
                    continue;
                Pixel p = before->Row(y)[x], q = before->Row(y + dy)[x + dx];
                for (int c = 0; c < 32; c += 8)
                {
                    float d = (float)((p >> c) & 255) - (float)((q >> c) & 255);
                    sum += d * d;
                }
                count++;
            }
        }
        if (!good || !count)
            continue;
        sum = sum / count + far / reach;
        if (best < 0 || sum < best)
        {
            best = sum;
            *shiftX = dx;
            *shiftY = dy;
        }
    }
    return best >= 0;
}

bool Stroke::Mend()
{
    const Image *before = m_Document->Before();
    const Mask *mask = m_Document->Selection();
    Box area = Intersect(Inflate(m_Touched, 3), m_Document->Bounds());
    int width = area.Width(), height = area.Height(), shiftX = m_Style.ShiftX, shiftY = m_Style.ShiftY, count = 0;
    bool plain = m_Style.FindSource && !FindShift(area, &shiftX, &shiftY);
    float *gap = (float *)Allocate((size_t)width * height, 4 * sizeof(float)), mean[4] = { 0, 0, 0, 0 }, pull;
    int *spans = (int *)Allocate((size_t)height, 2 * sizeof(int));
    int rounds = Clamp(2 * Min((int)m_Style.Size * 3, Max(width, height)), 60, 400);

    if (!gap || !spans)
    {
        Free(gap);
        Free(spans);
        return false;
    }
    for (int y = 0; y < height; y++)
    {
        spans[2 * y] = width;
        for (int x = 0; x < width; x++)
        {
            Pixel p = before->Row(area.Top + y)[area.Left + x], q = 0;
            if (Covered(area.Left + x, area.Top + y))
            {
                spans[2 * y] = Min(spans[2 * y], x);
                spans[2 * y + 1] = x + 1;
                continue;
            }
            if (!plain)
                q = before->Row(Clamp(area.Top + y + shiftY, 0, before->Height - 1))
                               [Clamp(area.Left + x + shiftX, 0, before->Width - 1)];
            for (int c = 0; c < 4; c++)
            {
                float d = (float)((p >> (c * 8)) & 255) - (float)((q >> (c * 8)) & 255);
                gap[((size_t)y * width + x) * 4 + c] = d;
                mean[c] += d;
            }
            count++;
        }
    }
    for (size_t i = 0; count && i < (size_t)width * height; i++)
    {
        for (int c = 0; Covered(area.Left + (int)(i % width), area.Top + (int)(i / width)) && c < 4; c++)
            gap[i * 4 + c] = mean[c] / count;
    }
    pull = 2 / (1 + sinf(3.14159265359f / Max(8.0f, Min(m_Style.Size, (float)Min(width, height)))));
    for (int turn = 0; turn < rounds * 2; turn++)
    {
        for (int y = 0; y < height; y++)
        {
            for (int x = spans[2 * y] + ((spans[2 * y] + y + turn) & 1); x < spans[2 * y + 1]; x += 2)
            {
                float *here = gap + ((size_t)y * width + x) * 4, sum[4] = { 0, 0, 0, 0 };
                int sides = 0;
                if (!Covered(area.Left + x, area.Top + y))
                    continue;
                for (int k = 0; k < 4; k++)
                {
                    int u = x + (k == 0) - (k == 1), v = y + (k == 2) - (k == 3);
                    if (u < 0 || v < 0 || u >= width || v >= height)
                        continue;
                    for (int c = 0; c < 4; c++)
                        sum[c] += gap[((size_t)v * width + u) * 4 + c];
                    sides++;
                }
                for (int c = 0; sides && c < 4; c++)
                    here[c] += (sum[c] / sides - here[c]) * pull;
            }
        }
    }
    for (int y = 0; y < height; y++)
    {
        int row = area.Top + y;
        for (int x = 0; x < width; x++)
        {
            int at = area.Left + x;
            Pixel q = 0;
            unsigned level[4], amount;
            if (!Covered(at, row))
                continue;
            amount = (m_Mask->Row(row)[at] * m_Style.Opacity + 32767) / 65535;
            if (mask)
                amount = Mul255(amount, mask->Row(row)[at]);
            if (!count)
                amount = 0;
            if (!plain)
                q = before->Row(Clamp(row + shiftY, 0, before->Height - 1))[Clamp(at + shiftX, 0, before->Width - 1)];
            for (int c = 3; c >= 0; c--)
                level[c] = (unsigned)Clamp(Round(((q >> (c * 8)) & 255) + gap[((size_t)y * width + x) * 4 + c]), 0,
                                           c == 3 ? 255 : (int)level[3]);
            m_Pixels->Row(row)[at] = Mix(before->Row(row)[at], MakePixel(level[3], level[2], level[1], level[0]), amount);
        }
    }
    Free(gap);
    Free(spans);
    m_Document->Edited(area);
    return true;
}

float Stroke::Heading(float x, float y, float gap)
{
    float length = hypotf(x, y), keep;

    if (m_Style.Shape != Tip::Flat)
        return atan2f(y, x);
    if (length > 0)
    {
        x /= length;
        y /= length;
        if (x * m_HeadX + y * m_HeadY < 0)
        {
            x = -x;
            y = -y;
        }
        keep = m_HeadX == 0 && m_HeadY == 0 ? 0 : expf(-gap / Max(1.0f, m_Style.Size * 0.25f));
        m_HeadX = m_HeadX * keep + x * (1 - keep);
        m_HeadY = m_HeadY * keep + y * (1 - keep);
    }
    return atan2f(m_HeadY, m_HeadX);
}

Box Stroke::Curve(const Sample &from, const Sample &control, const Sample &to)
{
    float length = hypotf(control.X - from.X, control.Y - from.Y) + hypotf(to.X - control.X, to.Y - control.Y);
    float share = m_Style.Shape == Tip::Air ? 0.12f : m_Kind == StrokeKind::Blur ? 0.2f : m_Style.Shape == Tip::Print ? 0.25f : 0.05f;
    float gap = Max(0.5f, m_Style.Size * share), at = m_Left;
    Box dirty = { 0, 0, 0, 0 };

    if (m_Kind == StrokeKind::Smudge)
        gap = 1;
    if (m_Style.Shape == Tip::Nib)
        gap = Max(0.5f, m_Style.Size * 0.03f);
    if (length < 0.01f)
        return dirty;
    if (m_Kind == StrokeKind::Smudge && !m_Moved)
    {
        Stamp(from, 0);
        m_Moved = true;
    }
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
        dirty = Unite(dirty, Stamp(s, Heading(tx, ty, gap)));
    }
    m_Left = at - length;
    return dirty;
}

Box Stroke::MoveTo(float x, float y, float pressure)
{
    float keep = m_Style.Smoothing / 100.0f * 0.94f;

    m_Hand.X = x;
    m_Hand.Y = y;
    m_Hand.Force = pressure;
    return Follow(m_Last.X * keep + x * (1 - keep), m_Last.Y * keep + y * (1 - keep), pressure);
}

Box Stroke::Follow(float x, float y, float pressure)
{
    Sample next = { x, y, pressure }, middle;
    Box dirty;

    if (!m_Document || (x == m_Last.X && y == m_Last.Y))
        return MakeBox(0, 0, 0, 0);
    if (m_Style.Shape == Tip::Flat && !m_Moved &&
        hypotf(x - m_Last.X, y - m_Last.Y) < Min(6.0f, m_Style.Size * 0.1f))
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
    Box dirty, caught = { 0, 0, 0, 0 };

    if (!m_Document)
        return caught;
    if (m_Style.Smoothing)
        caught = Follow(m_Hand.X, m_Hand.Y, m_Hand.Force);
    dirty = m_Moved ? Curve(m_Middle, m_Last, m_Last) : Stamp(m_Last, 0);
    if (!m_Moved && m_Style.Shape == Tip::Air)
    {
        for (int i = 0; i < 4; i++)
            Stamp(m_Last, 0);
    }
    if (!dirty.Empty())
        Blend(dirty);
    if (m_Kind == StrokeKind::Heal && !m_Touched.Empty())
    {
        dirty = Unite(dirty, m_Touched);
        if (!Mend())
        {
            Cancel();
            m_Failed = true;
            return dirty;
        }
    }
    m_Failed = !m_Document->CommitEdit();
    m_Document = NULL;
    Drop(m_Mask);
    Drop(m_Print);
    Free(m_Carried);
    m_Carried = NULL;
    return Unite(dirty, caught);
}

void Stroke::Cancel()
{
    if (m_Document)
        m_Document->CancelEdit();
    m_Document = NULL;
    Drop(m_Mask);
    Drop(m_Print);
    Free(m_Carried);
    m_Carried = NULL;
}

}
