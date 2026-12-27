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
    int First, Count;
    float *Weights;
};

static bool MakeSpans(List<float> &weights, List<Span> &spans, int from, int to)
{
    float step = (float)from / to, reach = Max(1.0f, step);

    for (int i = 0; i < to; i++)
    {
        float center = (i + 0.5f) * step - 0.5f, total = 0;
        Span span;
        int start = weights.Count(), last;

        span.First = Max(0, (int)ceilf(center - reach));
        last = Min(from - 1, (int)floorf(center + reach));
        span.Count = 0;
        for (int k = span.First; k <= last; k++)
        {
            float w = 1 - fabsf(k - center) / reach;
            if (!weights.Add(Max(0.0f, w)))
                return false;
            total += Max(0.0f, w);
            span.Count++;
        }
        for (int k = start; k < weights.Count() && total > 0; k++)
            weights[k] /= total;
        span.Weights = NULL;
        if (!spans.Add(span))
            return false;
    }
    int at = 0;
    for (int i = 0; i < to; i++)
    {
        spans[i].Weights = weights.Data() + at;
        at += spans[i].Count;
    }
    return true;
}

Image *Resized(const Image *source, int width, int height)
{
    List<float> weightsX, weightsY;
    List<Span> spansX, spansY;
    Image *out = Image::Create(width, height);
    float *rows;

    if (!out)
        return NULL;
    rows = (float *)malloc((size_t)width * source->Height * 4 * sizeof(float));
    if (!rows || !MakeSpans(weightsX, spansX, source->Width, width) ||
        !MakeSpans(weightsY, spansY, source->Height, height))
    {
        free(rows);
        out->Release();
        return NULL;
    }
    for (int y = 0; y < source->Height; y++)
    {
        const Pixel *in = source->Row(y);
        float *to = rows + (size_t)y * width * 4;
        for (int x = 0; x < width; x++, to += 4)
        {
            const Span &span = spansX[x];
            float sum[4] = { 0, 0, 0, 0 };
            for (int k = 0; k < span.Count; k++)
            {
                Pixel p = in[span.First + k];
                float w = span.Weights[k];
                sum[0] += w * AlphaOf(p);
                sum[1] += w * RedOf(p);
                sum[2] += w * GreenOf(p);
                sum[3] += w * BlueOf(p);
            }
            memcpy(to, sum, sizeof(sum));
        }
    }
    for (int y = 0; y < height; y++)
    {
        const Span &span = spansY[y];
        Pixel *to = out->Row(y);
        for (int x = 0; x < width; x++)
        {
            float sum[4] = { 0, 0, 0, 0 };
            for (int k = 0; k < span.Count; k++)
            {
                const float *from = rows + ((size_t)(span.First + k) * width + x) * 4;
                for (int c = 0; c < 4; c++)
                    sum[c] += span.Weights[k] * from[c];
            }
            unsigned a = Clamp(Round(sum[0]), 0, 255);
            to[x] = MakePixel(a, Clamp(Round(sum[1]), 0, (int)a), Clamp(Round(sum[2]), 0, (int)a),
                              Clamp(Round(sum[3]), 0, (int)a));
        }
    }
    free(rows);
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
    line = (Pixel *)malloc((size_t)Max(box.Width(), box.Height()) * sizeof(Pixel));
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
    free(line);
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

}
