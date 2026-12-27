/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Pixel operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

namespace Paint
{

Hsv ToHsv(Pixel color)
{
    float r = RedOf(color) / 255.0f, g = GreenOf(color) / 255.0f, b = BlueOf(color) / 255.0f;
    float high = Max(r, Max(g, b)), low = Min(r, Min(g, b)), range = high - low;
    Hsv out = { 0, high > 0 ? range / high : 0, high };

    if (range > 0)
    {
        if (high == r)
            out.H = 60 * ((g - b) / range);
        else if (high == g)
            out.H = 60 * ((b - r) / range + 2);
        else
            out.H = 60 * ((r - g) / range + 4);
        if (out.H < 0)
            out.H += 360;
    }
    return out;
}

Pixel FromHsv(const Hsv &color)
{
    float h = fmodf(color.H, 360.0f) / 60, c = color.V * color.S, m = color.V - c, x, r = 0, g = 0, b = 0;

    if (h < 0)
        h += 6;
    x = c * (1 - fabsf(fmodf(h, 2.0f) - 1));
    switch ((int)h)
    {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    return MakePixel(255, Round((r + m) * 255), Round((g + m) * 255), Round((b + m) * 255));
}

struct Span
{
    int First, Count, At;
};

static float Kernel(float x, Sampling how)
{
    const float pi = 3.14159265359f;

    x = fabsf(x);
    if (how == Sampling::Smooth)
        return Max(0.0f, 1 - x);
    if (x >= 3)
        return 0;
    return x < 1e-5f ? 1 : 3 * sinf(pi * x) * sinf(pi * x / 3) / (pi * pi * x * x);
}

static bool MakeSpans(List<float> &weights, List<Span> &spans, int from, int to, Sampling how)
{
    float step = (float)from / to, scale = Max(1.0f, step), reach = (how == Sampling::Smooth ? 1.0f : 3.0f) * scale;

    for (int i = 0; i < to; i++)
    {
        float center = (i + 0.5f) * step - 0.5f, total = 0;
        Span span = { 0, 0, weights.Count() };
        int last;

        if (how == Sampling::Hard)
        {
            span.First = Min((int)(((int64_t)i * 2 + 1) * from / (2 * (int64_t)to)), from - 1);
            span.Count = 1;
            if (!weights.Add(1) || !spans.Add(span))
                return false;
            continue;
        }
        span.First = Max(0, (int)ceilf(center - reach));
        last = Min(from - 1, (int)floorf(center + reach));
        for (int k = span.First; k <= last; k++)
        {
            float w = Kernel((k - center) / scale, how);
            if (!weights.Add(w))
                return false;
            total += w;
            span.Count++;
        }
        for (int k = 0; k < span.Count; k++)
            weights[span.At + k] /= total;
        if (!spans.Add(span))
            return false;
    }
    return true;
}

static void ScaleRow(const Pixel *in, float *to, int width, const List<Span> &spans, const List<float> &weights)
{
    for (int x = 0; x < width; x++, to += 4)
    {
        const Span &span = spans[x];
        const float *w = weights.Data() + span.At;
        float sum[4] = { 0, 0, 0, 0 };
        for (int k = 0; k < span.Count; k++)
        {
            Pixel p = in[span.First + k];
            sum[0] += w[k] * AlphaOf(p);
            sum[1] += w[k] * RedOf(p);
            sum[2] += w[k] * GreenOf(p);
            sum[3] += w[k] * BlueOf(p);
        }
        memcpy(to, sum, sizeof(sum));
    }
}

static Pixel PackPixel(const float *sum)
{
    int a = Clamp(Round(sum[0]), 0, 255);
    return MakePixel((unsigned)a, (unsigned)Clamp(Round(sum[1]), 0, a), (unsigned)Clamp(Round(sum[2]), 0, a),
                     (unsigned)Clamp(Round(sum[3]), 0, a));
}

Image *Resized(const Image *source, int width, int height, Sampling how)
{
    List<float> weightsX, weightsY;
    List<Span> spansX, spansY;
    Image *out = Image::Create(width, height);
    size_t stride = (size_t)width * 4;
    bool shrink = height < source->Height;
    int ring = 1;
    float *rows = NULL, *line = (float *)Allocate(stride, sizeof(float));

    if (out && line && MakeSpans(weightsX, spansX, source->Width, width, how) &&
        MakeSpans(weightsY, spansY, source->Height, height, how))
    {
        for (int y = 0, first = 0; y < height; y++)
        {
            if (!shrink)
                ring = Max(ring, spansY[y].Count);
            while (shrink && spansY[first].First + spansY[first].Count <= spansY[y].First)
                first++;
            ring = Max(ring, shrink ? y - first + 1 : 1);
        }
        rows = (float *)Allocate(stride * ring, sizeof(float));
    }
    if (!rows)
    {
        Free(line);
        Drop(out);
        return NULL;
    }
    if (shrink)
    {
        for (int row = 0, first = 0; row < source->Height && first < height; row++)
        {
            ScaleRow(source->Row(row), line, width, spansX, weightsX);
            for (int y = first; y < height && spansY[y].First <= row; y++)
            {
                const Span &span = spansY[y];
                float *sum = rows + stride * (y % ring), w;
                if (row >= span.First + span.Count)
                    continue;
                w = weightsY[span.At + row - span.First];
                if (row == span.First)
                    memset(sum, 0, stride * sizeof(float));
                for (size_t i = 0; i < stride; i++)
                    sum[i] += w * line[i];
                if (row == span.First + span.Count - 1)
                {
                    for (int x = 0; x < width; x++)
                        out->Row(y)[x] = PackPixel(sum + x * 4);
                }
            }
            while (first < height && spansY[first].First + spansY[first].Count - 1 <= row)
                first++;
        }
    }
    else
    {
        int ready = 0;
        for (int y = 0; y < height; y++)
        {
            const Span &span = spansY[y];
            for (; ready < span.First + span.Count; ready++)
                ScaleRow(source->Row(ready), rows + stride * (ready % ring), width, spansX, weightsX);
            memset(line, 0, stride * sizeof(float));
            for (int k = 0; k < span.Count; k++)
            {
                const float *from = rows + stride * ((span.First + k) % ring);
                float w = weightsY[span.At + k];
                for (size_t i = 0; i < stride; i++)
                    line[i] += w * from[i];
            }
            for (int x = 0; x < width; x++)
                out->Row(y)[x] = PackPixel(line + x * 4);
        }
    }
    Free(rows);
    Free(line);
    return out;
}

bool SolidQuad(const Point quad[4])
{
    int turns = 0;

    for (int i = 0; i < 4; i++)
    {
        const Point &a = quad[i], &b = quad[(i + 1) & 3], &c = quad[(i + 2) & 3];
        double cross = ((double)b.X - a.X) * ((double)c.Y - b.Y) - ((double)b.Y - a.Y) * ((double)c.X - b.X);
        if (fabs(cross) < 1e-3)
            return false;
        turns += cross > 0 ? 1 : -1;
    }
    return abs(turns) == 4;
}

static bool MakeWarp(const Point q[4], int width, int height, double m[9])
{
    double x[4], y[4], dx1, dx2, dx3, dy1, dy2, dy3, g, h, d, f[9];

    if (!SolidQuad(q))
        return false;
    for (int i = 0; i < 4; i++)
    {
        x[i] = q[i].X;
        y[i] = q[i].Y;
    }
    dx1 = x[1] - x[2];
    dx2 = x[3] - x[2];
    dx3 = x[0] - x[1] + x[2] - x[3];
    dy1 = y[1] - y[2];
    dy2 = y[3] - y[2];
    dy3 = y[0] - y[1] + y[2] - y[3];
    d = dx1 * dy2 - dx2 * dy1;
    if (fabs(d) < 1e-9)
        return false;
    g = (dx3 * dy2 - dx2 * dy3) / d;
    h = (dx1 * dy3 - dx3 * dy1) / d;
    f[0] = x[1] - x[0] + g * x[1];
    f[1] = x[3] - x[0] + h * x[3];
    f[2] = x[0];
    f[3] = y[1] - y[0] + g * y[1];
    f[4] = y[3] - y[0] + h * y[3];
    f[5] = y[0];
    f[6] = g;
    f[7] = h;
    f[8] = 1;
    m[0] = (f[4] * f[8] - f[5] * f[7]) * width;
    m[1] = (f[2] * f[7] - f[1] * f[8]) * width;
    m[2] = (f[1] * f[5] - f[2] * f[4]) * width;
    m[3] = (f[5] * f[6] - f[3] * f[8]) * height;
    m[4] = (f[0] * f[8] - f[2] * f[6]) * height;
    m[5] = (f[2] * f[3] - f[0] * f[5]) * height;
    m[6] = f[3] * f[7] - f[4] * f[6];
    m[7] = f[1] * f[6] - f[0] * f[7];
    m[8] = f[0] * f[4] - f[1] * f[3];
    if (m[6] * (x[0] + x[2]) / 2 + m[7] * (y[0] + y[2]) / 2 + m[8] < 0)
    {
        for (int i = 0; i < 9; i++)
            m[i] = -m[i];
    }
    return true;
}

static Image *Halved(const Image *source)
{
    Image *out = Image::Create((source->Width + 1) / 2, (source->Height + 1) / 2);

    for (int y = 0; out && y < out->Height; y++)
    {
        for (int x = 0; x < out->Width; x++)
        {
            unsigned sum[4] = { 2, 2, 2, 2 };
            for (int k = 0; k < 4; k++)
            {
                int u = x * 2 + (k & 1), v = y * 2 + (k >> 1);
                Pixel p = u < source->Width && v < source->Height ? source->Row(v)[u] : 0;
                sum[0] += AlphaOf(p);
                sum[1] += RedOf(p);
                sum[2] += GreenOf(p);
                sum[3] += BlueOf(p);
            }
            out->Row(y)[x] = MakePixel(sum[0] / 4, sum[1] / 4, sum[2] / 4, sum[3] / 4);
        }
    }
    return out;
}

static void CubicWeights(float t, float w[4])
{
    w[0] = ((2 - t) * t - 1) * t / 2;
    w[1] = ((3 * t - 5) * t * t + 2) / 2;
    w[2] = ((4 - 3 * t) * t + 1) * t / 2;
    w[3] = (t - 1) * t * t / 2;
}

static void SampleCubic(const Image *image, float u, float v, float sum[4])
{
    int iu = (int)floorf(u), iv = (int)floorf(v);
    float wx[4], wy[4];

    CubicWeights(u - iu, wx);
    CubicWeights(v - iv, wy);
    for (int j = 0; j < 4; j++)
    {
        int y = iv - 1 + j;
        if (y < 0 || y >= image->Height || wy[j] == 0)
            continue;
        for (int i = 0; i < 4; i++)
        {
            int x = iu - 1 + i;
            float w = wx[i] * wy[j];
            if (x < 0 || x >= image->Width || w == 0)
                continue;
            Pixel p = image->Row(y)[x];
            sum[0] += w * AlphaOf(p);
            sum[1] += w * RedOf(p);
            sum[2] += w * GreenOf(p);
            sum[3] += w * BlueOf(p);
        }
    }
}

Image *Warped(const Image *source, const Point quad[4], const Box &area, bool fast)
{
    Image *out = Image::Create(area.Width(), area.Height()), *level = const_cast<Image *>(source)->AddRef();
    double m[9], scaleU = 1, scaleV = 1;
    float wide, high;
    int grid;

    if (!out || !MakeWarp(quad, source->Width, source->Height, m))
    {
        level->Release();
        return out;
    }
    wide = Max(hypotf(quad[1].X - quad[0].X, quad[1].Y - quad[0].Y), hypotf(quad[2].X - quad[3].X, quad[2].Y - quad[3].Y));
    high = Max(hypotf(quad[3].X - quad[0].X, quad[3].Y - quad[0].Y), hypotf(quad[2].X - quad[1].X, quad[2].Y - quad[1].Y));
    while (Min(level->Width / Max(1.0f, wide), level->Height / Max(1.0f, high)) >= 2)
    {
        Image *next = Halved(level);
        if (!next)
            break;
        level->Release();
        level = next;
        scaleU /= 2;
        scaleV /= 2;
    }
    grid = fast ? 1 : Clamp((int)ceilf(Max(level->Width / Max(1.0f, wide), level->Height / Max(1.0f, high)) - 0.01f), 1, 8);
    for (int y = 0; y < out->Height; y++)
    {
        Pixel *row = out->Row(y);
        for (int x = 0; x < out->Width; x++)
        {
            float sum[4] = { 0, 0, 0, 0 };
            for (int k = 0; k < grid * grid; k++)
            {
                double px = area.Left + x + (k % grid + 0.5) / grid, py = area.Top + y + (k / grid + 0.5) / grid;
                double w = m[6] * px + m[7] * py + m[8], u, v;
                if (w <= 1e-12)
                    continue;
                u = (m[0] * px + m[1] * py + m[2]) / w * scaleU - 0.5;
                v = (m[3] * px + m[4] * py + m[5]) / w * scaleV - 0.5;
                if (u <= -2 || v <= -2 || u >= level->Width + 1 || v >= level->Height + 1)
                    continue;
                if (fabs(u - floor(u + 0.5)) < 1e-4)
                    u = floor(u + 0.5);
                if (fabs(v - floor(v + 0.5)) < 1e-4)
                    v = floor(v + 0.5);
                SampleCubic(level, (float)u, (float)v, sum);
            }
            for (int c = 0; c < 4; c++)
                sum[c] /= grid * grid;
            row[x] = PackPixel(sum);
        }
    }
    level->Release();
    return out;
}

Mask *WarpedMask(const Mask *source, const Point quad[4], const Box &area)
{
    Image *image = Image::Create(source->Width, source->Height), *turned = NULL;
    Mask *out = NULL;

    if (image)
    {
        for (size_t i = 0; i < source->Bytes(); i++)
            image->Data[i] = source->Data[i] * 0x01010101u;
        turned = Warped(image, quad, area, false);
        image->Release();
    }
    if (turned)
    {
        out = AlphaMask(turned);
        turned->Release();
    }
    return out;
}

template <class T> static Raster<T> *CropRaster(const Raster<T> *source, const Box &box)
{
    Raster<T> *out = Raster<T>::Create(box.Width(), box.Height());
    Box from = Intersect(box, source->Bounds());

    if (!out || from.Empty())
        return out;
    for (int y = from.Top; y < from.Bottom; y++)
        memcpy(out->Row(y - box.Top) + (from.Left - box.Left), source->Row(y) + from.Left,
               (size_t)from.Width() * sizeof(T));
    return out;
}

template <class T> static Raster<T> *TurnRaster(const Raster<T> *source, int quarters)
{
    int w = source->Width, h = source->Height;
    Raster<T> *out;

    quarters &= 3;
    out = Raster<T>::Create(quarters & 1 ? h : w, quarters & 1 ? w : h);
    if (!out)
        return NULL;
    for (int y = 0; y < h; y++)
    {
        const T *in = source->Row(y);
        for (int x = 0; x < w; x++)
        {
            switch (quarters)
            {
                case 0: out->Row(y)[x] = in[x]; break;
                case 1: out->Row(x)[h - 1 - y] = in[x]; break;
                case 2: out->Row(h - 1 - y)[w - 1 - x] = in[x]; break;
                default: out->Row(w - 1 - x)[y] = in[x]; break;
            }
        }
    }
    return out;
}

template <class T> static Raster<T> *FlipRaster(const Raster<T> *source, bool horizontal)
{
    Raster<T> *out = Raster<T>::Create(source->Width, source->Height);

    if (!out)
        return NULL;
    for (int y = 0; y < source->Height; y++)
    {
        const T *in = source->Row(horizontal ? y : source->Height - 1 - y);
        T *to = out->Row(y);
        if (!horizontal)
            memcpy(to, in, (size_t)source->Width * sizeof(T));
        for (int x = 0; horizontal && x < source->Width; x++)
            to[x] = in[source->Width - 1 - x];
    }
    return out;
}

Image *Cropped(const Image *source, const Box &box) { return CropRaster(source, box); }
Mask *CroppedMask(const Mask *source, const Box &box) { return CropRaster(source, box); }
Image *Turned(const Image *source, int quarters) { return TurnRaster(source, quarters); }
Mask *TurnedMask(const Mask *source, int quarters) { return TurnRaster(source, quarters); }
Image *Flipped(const Image *source, bool horizontal) { return FlipRaster(source, horizontal); }
Mask *FlippedMask(const Mask *source, bool horizontal) { return FlipRaster(source, horizontal); }

static void BlurLine(const Pixel *in, Pixel *out, int count, int step, int radius)
{
    unsigned sum[4] = { 0, 0, 0, 0 }, size = 2 * radius + 1;

    for (int i = -radius; i <= radius; i++)
    {
        Pixel p = in[Clamp(i, 0, count - 1)];
        sum[0] += AlphaOf(p);
        sum[1] += RedOf(p);
        sum[2] += GreenOf(p);
        sum[3] += BlueOf(p);
    }
    for (int i = 0; i < count; i++)
    {
        out[(size_t)i * step] = MakePixel((sum[0] + size / 2) / size, (sum[1] + size / 2) / size,
                                          (sum[2] + size / 2) / size, (sum[3] + size / 2) / size);
        Pixel old = in[Clamp(i - radius, 0, count - 1)], next = in[Clamp(i + radius + 1, 0, count - 1)];
        sum[0] += AlphaOf(next) - AlphaOf(old);
        sum[1] += RedOf(next) - RedOf(old);
        sum[2] += GreenOf(next) - GreenOf(old);
        sum[3] += BlueOf(next) - BlueOf(old);
    }
}

void BoxBlur(Image *image, const Box &area, int radius)
{
    Box box = Intersect(area, image->Bounds());
    Pixel *line;

    if (box.Empty() || radius < 1)
        return;
    line = (Pixel *)Allocate((size_t)Max(box.Width(), box.Height()), sizeof(Pixel));
    if (!line)
        return;
    for (int y = box.Top; y < box.Bottom; y++)
    {
        memcpy(line, image->Row(y) + box.Left, (size_t)box.Width() * sizeof(Pixel));
        BlurLine(line, image->Row(y) + box.Left, box.Width(), 1, radius);
    }
    for (int x = box.Left; x < box.Right; x++)
    {
        for (int y = box.Top; y < box.Bottom; y++)
            line[y - box.Top] = image->Row(y)[x];
        BlurLine(line, image->Row(box.Top) + x, box.Height(), image->Width, radius);
    }
    Free(line);
}

Box MaskBounds(const Mask *mask)
{
    Box box = { mask->Width, mask->Height, 0, 0 };

    for (int y = 0; y < mask->Height; y++)
    {
        const uint8_t *row = mask->Row(y);
        int first = 0, last = mask->Width - 1;
        while (first <= last && !row[first])
            first++;
        if (first > last)
            continue;
        while (!row[last])
            last--;
        box.Left = Min(box.Left, first);
        box.Right = Max(box.Right, last + 1);
        box.Top = Min(box.Top, y);
        box.Bottom = y + 1;
    }
    return box;
}

static bool Near(Pixel a, Pixel b, int tolerance)
{
    return abs((int)AlphaOf(a) - (int)AlphaOf(b)) <= tolerance && abs((int)RedOf(a) - (int)RedOf(b)) <= tolerance &&
           abs((int)GreenOf(a) - (int)GreenOf(b)) <= tolerance && abs((int)BlueOf(a) - (int)BlueOf(b)) <= tolerance;
}

Mask *FloodMask(const Image *source, int x, int y, int tolerance, bool connected)
{
    struct Seed
    {
        int X, Y;
    };
    List<Seed> seeds;
    Mask *mask;
    Pixel want;

    if (!source->Bounds().Contains(x, y) || !(mask = Mask::Create(source->Width, source->Height)))
        return NULL;
    want = source->Row(y)[x];
    if (!connected)
    {
        size_t count = (size_t)source->Width * source->Height;
        for (size_t i = 0; i < count; i++)
            mask->Data[i] = Near(source->Data[i], want, tolerance) ? 255 : 0;
        return mask;
    }
    Seed seed = { x, y };
    if (!seeds.Add(seed))
    {
        mask->Release();
        return NULL;
    }
    while (seeds.Count())
    {
        seed = seeds.Last();
        seeds.Remove(seeds.Count() - 1);
        const Pixel *in = source->Row(seed.Y);
        uint8_t *out = mask->Row(seed.Y);
        int left = seed.X, right = seed.X;

        if (out[seed.X])
            continue;
        while (left > 0 && !out[left - 1] && Near(in[left - 1], want, tolerance))
            left--;
        while (right < source->Width - 1 && !out[right + 1] && Near(in[right + 1], want, tolerance))
            right++;
        memset(out + left, 255, (size_t)(right - left + 1));
        for (int side = -1; side <= 1; side += 2)
        {
            int row = seed.Y + side;
            if (row < 0 || row >= source->Height)
                continue;
            const Pixel *near = source->Row(row);
            const uint8_t *done = mask->Row(row);
            bool open = false;
            for (int i = left; i <= right; i++)
            {
                bool fits = !done[i] && Near(near[i], want, tolerance);
                Seed next = { i, row };
                if (fits && !open && !seeds.Add(next))
                {
                    mask->Release();
                    return NULL;
                }
                open = fits;
            }
        }
    }
    return mask;
}

Box ImageBounds(const Image *image)
{
    Box box = { image->Width, image->Height, 0, 0 };

    for (int y = 0; y < image->Height; y++)
    {
        const Pixel *row = image->Row(y);
        int first = 0, last = image->Width - 1;
        while (first <= last && !AlphaOf(row[first]))
            first++;
        if (first > last)
            continue;
        while (!AlphaOf(row[last]))
            last--;
        box.Left = Min(box.Left, first);
        box.Right = Max(box.Right, last + 1);
        box.Top = Min(box.Top, y);
        box.Bottom = y + 1;
    }
    return box;
}

Mask *AlphaMask(const Image *source)
{
    Mask *out = Mask::Create(source->Width, source->Height);

    for (size_t i = 0; out && i < out->Bytes(); i++)
        out->Data[i] = (uint8_t)AlphaOf(source->Data[i]);
    return out;
}

Mask *ColorMask(const Image *source, Pixel color, int fuzziness)
{
    Mask *out = Mask::Create(source->Width, source->Height);

    for (size_t i = 0; out && i < out->Bytes(); i++)
    {
        Pixel p = Unpremultiply(source->Data[i]);
        int away = Max(abs((int)RedOf(p) - (int)RedOf(color)), Max(abs((int)GreenOf(p) - (int)GreenOf(color)),
                                                                abs((int)BlueOf(p) - (int)BlueOf(color))));
        int part = away > fuzziness ? 0 : 255 * (fuzziness + 1 - away) / (fuzziness / 2 + 1);
        out->Data[i] = (uint8_t)Mul255((unsigned)Min(255, part), AlphaOf(p));
    }
    return out;
}

static const float Far = 1e12f;

static void SpreadLine(const float *in, float *out, int count, int *place, float *edge)
{
    int last = 0;

    place[0] = 0;
    edge[0] = -Far;
    edge[1] = Far;
    for (int q = 1; q < count; q++)
    {
        float cross;
        for (;;)
        {
            int p = place[last];
            cross = (float)(((double)in[q] - in[p] + (double)q * q - (double)p * p) / (2.0 * (q - p)));
            if (cross > edge[last] || !last)
                break;
            last--;
        }
        if (cross <= edge[last])
        {
            place[0] = q;
            edge[1] = Far;
            last = 0;
            continue;
        }
        last++;
        place[last] = q;
        edge[last] = cross;
        edge[last + 1] = Far;
    }
    for (int q = 0, k = 0; q < count; q++)
    {
        while (edge[k + 1] < q)
            k++;
        out[q] = (float)(q - place[k]) * (q - place[k]) + in[place[k]];
    }
}

static float *DistanceTo(const Mask *source, const Box &area, bool inside)
{
    int width = area.Width(), height = area.Height(), most = Max(width, height);
    float *field = (float *)Allocate((size_t)width * height, sizeof(float));
    float *line = (float *)Allocate((size_t)most * 3 + 1, sizeof(float));
    int *place = (int *)Allocate((size_t)most, sizeof(int));

    if (!field || !line || !place)
    {
        Free(field);
        field = NULL;
    }
    for (int y = 0; field && y < height; y++)
    {
        const uint8_t *row = source->Row(y + area.Top) + area.Left;
        for (int x = 0; x < width; x++)
            line[x] = (row[x] >= 128) == inside ? 0 : Far;
        SpreadLine(line, field + (size_t)y * width, width, place, line + most);
    }
    for (int x = 0; field && x < width; x++)
    {
        for (int y = 0; y < height; y++)
            line[y] = Min(Far, field[(size_t)y * width + x]);
        SpreadLine(line, line + most, height, place, line + most * 2);
        for (int y = 0; y < height; y++)
            field[(size_t)y * width + x] = sqrtf(line[most + y]);
    }
    Free(line);
    Free(place);
    return field;
}

Mask *GrownMask(const Mask *source, int by)
{
    Box area = Intersect(Inflate(MaskBounds(source), Max(0, by) + 2), source->Bounds());
    Mask *out = source->Clone();
    float *field;

    if (!out || area.Empty() || !by)
        return out;
    field = DistanceTo(source, area, by > 0);
    if (!field)
    {
        out->Release();
        return NULL;
    }
    for (int y = area.Top; y < area.Bottom; y++)
    {
        const float *from = field + (size_t)(y - area.Top) * area.Width();
        uint8_t *row = out->Row(y);
        for (int x = area.Left; x < area.Right; x++)
        {
            float away = from[x - area.Left], part = by > 0 ? by + 1 - away : away + by;
            uint8_t level = (uint8_t)Round(Clamp(part, 0.0f, 1.0f) * 255);
            row[x] = by > 0 ? Max(row[x], level) : Min(row[x], level);
        }
    }
    Free(field);
    return out;
}

Mask *BorderMask(const Mask *source, int width)
{
    Mask *outer = GrownMask(source, (width + 1) / 2), *inner = GrownMask(source, -(width - (width + 1) / 2));

    if (!outer || !inner)
        Drop(outer);
    for (size_t i = 0; outer && i < outer->Bytes(); i++)
        outer->Data[i] = (uint8_t)Mul255(outer->Data[i], 255 - (width == 1 ? source->Data[i] : inner->Data[i]));
    Drop(inner);
    return outer;
}

Mask *SmoothedMask(const Mask *source, int radius)
{
    Mask *out = FeatheredMask(source, (float)radius);

    for (size_t i = 0; out && i < out->Bytes(); i++)
        out->Data[i] = (uint8_t)Clamp(((int)out->Data[i] - 128) * Max(1, radius * 2) + 128, 0, 255);
    return out;
}

}
