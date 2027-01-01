/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Filters and gradients
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "effects.h"

namespace Paint
{

static const float Pi = 3.14159265359f;

uint32_t Hash(uint32_t v)
{
    v = (v ^ (v >> 16)) * 0x45d9f3bu;
    v = (v ^ (v >> 16)) * 0x45d9f3bu;
    return v ^ (v >> 16);
}

static uint32_t HashAt(int x, int y, uint32_t seed)
{
    return Hash((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ seed * 83492791u);
}

class LineBlur
{
public:
    LineBlur() : m_Kernel(NULL), m_Work(NULL), m_Reach(0), m_Box(0), m_Edge(0) {}
    ~LineBlur()
    {
        Free(m_Kernel);
        Free(m_Work);
    }

    bool Prepare(float radius, int longest)
    {
        if (radius < 0.05f)
            radius = 0.05f;
        if (radius <= 8)
        {
            float total = 1;
            m_Reach = (int)ceilf(radius * 3.2f);
            m_Kernel = (float *)Allocate((size_t)m_Reach + 1, sizeof(float));
            if (!m_Kernel)
                return false;
            m_Kernel[0] = 1;
            for (int i = 1; i <= m_Reach; i++)
            {
                m_Kernel[i] = expf(-(float)i * i / (2 * radius * radius));
                total += 2 * m_Kernel[i];
            }
            for (int i = 0; i <= m_Reach; i++)
                m_Kernel[i] /= total;
        }
        else
        {
            double part = (double)radius * radius / 3;
            m_Box = (int)floor((sqrt(12 * part + 1) - 1) / 2);
            m_Edge = (2 * m_Box + 1) * (m_Box * (m_Box + 1.0) - 3 * part) / (6 * (part - (m_Box + 1.0) * (m_Box + 1)));
        }
        m_Work = (float *)Allocate((size_t)longest, sizeof(float));
        return m_Work != NULL;
    }

    void Run(float *line, int count)
    {
        for (int pass = 0; pass < (m_Kernel ? 1 : 3); pass++)
        {
            memcpy(m_Work, line, (size_t)count * sizeof(float));
            if (m_Kernel)
                Direct(line, count);
            else
                Slide(line, count);
        }
    }

private:
    LineBlur(const LineBlur &);
    LineBlur &operator=(const LineBlur &);

    float At(int i, int count) const { return m_Work[Clamp(i, 0, count - 1)]; }

    void Direct(float *line, int count)
    {
        for (int i = 0; i < count; i++)
        {
            float sum = m_Kernel[0] * m_Work[i];
            if (i >= m_Reach && i + m_Reach < count)
            {
                for (int k = 1; k <= m_Reach; k++)
                    sum += m_Kernel[k] * (m_Work[i - k] + m_Work[i + k]);
            }
            else
            {
                for (int k = 1; k <= m_Reach; k++)
                    sum += m_Kernel[k] * (At(i - k, count) + At(i + k, count));
            }
            line[i] = sum;
        }
    }

    void Slide(float *line, int count)
    {
        double sum = 0, size = 2 * m_Box + 1 + 2 * m_Edge;
        for (int i = -m_Box; i <= m_Box; i++)
            sum += At(i, count);
        for (int i = 0; i < count; i++)
        {
            float before = At(i - m_Box - 1, count), after = At(i + m_Box + 1, count);
            line[i] = (float)((sum + m_Edge * ((double)before + after)) / size);
            sum += (double)after - At(i - m_Box, count);
        }
    }

    float *m_Kernel, *m_Work;
    int m_Reach, m_Box;
    double m_Edge;
};

template <class T> static float ChannelOf(T v, int c);
template <> float ChannelOf(Pixel v, int c) { return (float)((v >> (c * 8)) & 255); }
template <> float ChannelOf(uint8_t v, int) { return v; }

static Pixel PackOut(const uint16_t *from)
{
    unsigned a = (from[3] + 32u) / 64;
    return MakePixel(a, Min(a, (from[2] + 32u) / 64), Min(a, (from[1] + 32u) / 64), Min(a, (from[0] + 32u) / 64));
}

template <class T, int N, class F> static bool BlurRaster(Raster<T> *raster, float radius, F pack)
{
    const int Block = 8;
    int width = raster->Width, height = raster->Height, most = Max(width, height);
    uint16_t *half = (uint16_t *)Allocate((size_t)width * height, N * sizeof(uint16_t));
    float *lines = (float *)Allocate((size_t)most, Block * N * sizeof(float));
    LineBlur blur;

    if (!half || !lines || !blur.Prepare(radius, most))
    {
        Free(half);
        Free(lines);
        return false;
    }
    for (int y = 0; y < height; y++)
    {
        const T *in = raster->Row(y);
        uint16_t *out = half + (size_t)y * width * N;
        for (int c = 0; c < N; c++)
        {
            for (int x = 0; x < width; x++)
                lines[x] = ChannelOf(in[x], c);
            blur.Run(lines, width);
            for (int x = 0; x < width; x++)
                out[x * N + c] = (uint16_t)(Clamp(lines[x], 0.0f, 255.0f) * 64 + 0.5f);
        }
    }
    for (int left = 0; left < width; left += Block)
    {
        int columns = Min(Block, width - left) * N;
        for (int y = 0; y < height; y++)
        {
            const uint16_t *in = half + ((size_t)y * width + left) * N;
            for (int i = 0; i < columns; i++)
                lines[(size_t)i * height + y] = in[i];
        }
        for (int i = 0; i < columns; i++)
            blur.Run(lines + (size_t)i * height, height);
        for (int y = 0; y < height; y++)
        {
            uint16_t value[N];
            for (int x = 0; x < columns / N; x++)
            {
                for (int c = 0; c < N; c++)
                    value[c] = (uint16_t)(Clamp(lines[(size_t)(x * N + c) * height + y], 0.0f, 16320.0f) + 0.5f);
                raster->Row(y)[left + x] = pack(value);
            }
        }
    }
    Free(half);
    Free(lines);
    return true;
}

bool BlurImage(Image *image, float radius)
{
    return BlurRaster<Pixel, 4>(image, radius, PackOut);
}

Mask *FeatheredMask(const Mask *source, float radius)
{
    Box area = Intersect(Inflate(MaskBounds(source), (int)ceilf(radius * 3.2f) + 2), source->Bounds());
    Mask *out = Mask::Create(source->Width, source->Height), *part;

    if (!out || area.Empty())
        return out;
    part = CroppedMask(source, area);
    if (!part || !BlurRaster<uint8_t, 1>(part, radius, [](const uint16_t *v) { return (uint8_t)((*v + 32) / 64); }))
        Drop(out);
    for (int y = 0; out && y < part->Height; y++)
        memcpy(out->Row(y + area.Top) + area.Left, part->Row(y), (size_t)part->Width);
    Drop(part);
    return out;
}

static Image *Blurred(const Image *source, const Box &area, float radius)
{
    int reach = (int)ceilf(radius * 3.2f) + 2;
    Box wide = Intersect(Inflate(area, reach), source->Bounds());
    Image *image = Cropped(source, wide), *out = NULL;

    if (image && BlurImage(image, radius))
        out = Cropped(image, Offset(area, -wide.Left, -wide.Top));
    Drop(image);
    return out;
}

static void Sample(const Image *image, float u, float v, float sum[4])
{
    int x = (int)floorf(u), y = (int)floorf(v);
    float tx = u - x, ty = v - y;

    for (int k = 0; k < 4; k++)
    {
        float w = (k & 1 ? tx : 1 - tx) * (k & 2 ? ty : 1 - ty);
        Pixel p;
        if (w == 0)
            continue;
        p = image->Row(Clamp(y + (k >> 1), 0, image->Height - 1))[Clamp(x + (k & 1), 0, image->Width - 1)];
        sum[0] += w * AlphaOf(p);
        sum[1] += w * RedOf(p);
        sum[2] += w * GreenOf(p);
        sum[3] += w * BlueOf(p);
    }
}

static Pixel Pack(const float *sum, float scale)
{
    int a = Clamp(Round(sum[0] * scale), 0, 255);
    return MakePixel((unsigned)a, (unsigned)Clamp(Round(sum[1] * scale), 0, a),
                     (unsigned)Clamp(Round(sum[2] * scale), 0, a), (unsigned)Clamp(Round(sum[3] * scale), 0, a));
}

static Pixel Solid(unsigned a, float r, float g, float b)
{
    return Premultiply(MakePixel(a, (unsigned)Clamp(Round(r), 0, 255), (unsigned)Clamp(Round(g), 0, 255),
                                 (unsigned)Clamp(Round(b), 0, 255)));
}

static void Smear(const Image *source, const Box &area, Image *out, const Tuning &t)
{
    bool zoom = t.Kind == Effect::ZoomBlur;
    float angle = -t.Values[0] * Pi / 180, dx = cosf(angle), dy = sinf(angle), length = (float)t.Values[1];
    float cx = (area.Left + area.Right) / 2.0f - 0.5f, cy = (area.Top + area.Bottom) / 2.0f - 0.5f;

    for (int y = area.Top; y < area.Bottom; y++)
    {
        for (int x = area.Left; x < area.Right; x++)
        {
            float sum[4] = { 0, 0, 0, 0 }, sx = x - length * dx / 2, sy = y - length * dy / 2;
            float ex = length * dx, ey = length * dy;
            int steps;
            if (zoom)
            {
                sx = (float)x;
                sy = (float)y;
                ex = (cx - x) * t.Values[0] / 100;
                ey = (cy - y) * t.Values[0] / 100;
            }
            steps = Clamp((int)ceilf(hypotf(ex, ey)), 1, 256);
            for (int k = 0; k <= steps; k++)
                Sample(source, sx + ex * k / steps, sy + ey * k / steps, sum);
            out->Row(y - area.Top)[x - area.Left] = Pack(sum, 1.0f / (steps + 1));
        }
    }
}

static bool TakeMedian(const Image *source, const Box &area, Image *out, int radius)
{
    uint32_t (*counts)[256] = (uint32_t (*)[256])Allocate(4 * 256, sizeof(uint32_t));
    uint32_t half = (uint32_t)(2 * radius + 1) * (uint32_t)(2 * radius + 1) / 2;

    if (!counts)
        return false;
    for (int y = area.Top; y < area.Bottom; y++)
    {
        int middle[4] = { 0, 0, 0, 0 };
        uint32_t below[4] = { 0, 0, 0, 0 };
        memset(counts, 0, 4 * 256 * sizeof(uint32_t));
        for (int x = area.Left - radius; x < area.Right + radius; x++)
        {
            int gone = x - 2 * radius - 1;
            for (int k = -radius; k <= radius; k++)
            {
                const Pixel *row = source->Row(Clamp(y + k, 0, source->Height - 1));
                Pixel in = row[Clamp(x, 0, source->Width - 1)], old = row[Clamp(gone, 0, source->Width - 1)];
                for (int c = 0; c < 4; c++)
                {
                    int v = (int)((in >> (c * 8)) & 255);
                    counts[c][v]++;
                    below[c] += v < middle[c];
                    if (gone >= area.Left - radius)
                    {
                        v = (int)((old >> (c * 8)) & 255);
                        counts[c][v]--;
                        below[c] -= v < middle[c];
                    }
                }
            }
            if (x - radius < area.Left)
                continue;
            for (int c = 0; c < 4; c++)
            {
                while (below[c] > half)
                    below[c] -= counts[c][--middle[c]];
                while (below[c] + counts[c][middle[c]] <= half)
                    below[c] += counts[c][middle[c]++];
            }
            unsigned a = (unsigned)middle[3];
            out->Row(y - area.Top)[x - radius - area.Left] = MakePixel(a, Min(a, (unsigned)middle[2]),
                                                                       Min(a, (unsigned)middle[1]),
                                                                       Min(a, (unsigned)middle[0]));
        }
    }
    Free(counts);
    return true;
}

template <class T> static void SlideWindow(const Image *source, const Box &area, int radius, T *window, Image *out)
{
    for (int y = area.Top; y < area.Bottom; y++)
    {
        window->Clear();
        for (int x = area.Left - radius; x < area.Right + radius; x++)
        {
            int gone = x - 2 * radius - 1;
            for (int k = -radius; k <= radius; k++)
            {
                const Pixel *row = source->Row(Clamp(y + k, 0, source->Height - 1));
                window->Put(row[Clamp(x, 0, source->Width - 1)], 1);
                if (gone >= area.Left - radius)
                    window->Put(row[Clamp(gone, 0, source->Width - 1)], -1);
            }
            if (x >= area.Left + radius)
                out->Row(y - area.Top)[x - radius - area.Left] = window->Take(source->Row(y)[x - radius]);
        }
    }
}

struct CloseColors
{
    int Counts[4][256];
    int Reach;
    float Weights[256];

    void Prepare(int threshold)
    {
        for (int i = 0; i < 256; i++)
            Weights[i] = Max(0.0f, 1 - i / (2.5f * threshold));
        Reach = Min(255, (threshold * 5 + 1) / 2);
    }

    void Clear() { memset(Counts, 0, sizeof(Counts)); }

    void Put(Pixel p, int sign)
    {
        for (int c = 0; c < 4; c++)
            Counts[c][(p >> (c * 8)) & 255] += sign;
    }

    Pixel Take(Pixel at) const
    {
        int level[4];
        for (int c = 0; c < 4; c++)
        {
            int middle = (int)((at >> (c * 8)) & 255);
            float sum = 0, total = 0;
            for (int i = Max(0, middle - Reach); i <= Min(255, middle + Reach); i++)
            {
                float w = Counts[c][i] * Weights[i < middle ? middle - i : i - middle];
                sum += w * i;
                total += w;
            }
            level[c] = Round(sum / total);
        }
        for (int c = 0; c < 3; c++)
            level[c] = Min(level[c], level[3]);
        return MakePixel((unsigned)level[3], (unsigned)level[2], (unsigned)level[1], (unsigned)level[0]);
    }
};

struct CommonTone
{
    int Steps;
    int Counts[64];
    int64_t Sums[64][4];

    void Clear()
    {
        memset(Counts, 0, sizeof(Counts));
        memset(Sums, 0, sizeof(Sums));
    }

    void Put(Pixel p, int sign)
    {
        int bin = (int)LumaOf(Unpremultiply(p)) * Steps / 256;
        Counts[bin] += sign;
        for (int c = 0; c < 4; c++)
            Sums[bin][c] += sign * (int)((p >> (c * 8)) & 255);
    }

    Pixel Take(Pixel) const
    {
        int best = 0;
        unsigned level[4];
        for (int i = 1; i < Steps; i++)
            best = Counts[i] > Counts[best] ? i : best;
        for (int c = 0; c < 4; c++)
            level[c] = (unsigned)((Sums[best][c] + Counts[best] / 2) / Counts[best]);
        return MakePixel(level[3], Min(level[3], level[2]), Min(level[3], level[1]), Min(level[3], level[0]));
    }
};

template <class T, class F> static bool WithWindow(const Image *source, const Box &area, int radius, Image *out, F prepare)
{
    T *window = (T *)Allocate(1, sizeof(T));

    if (!window)
        return false;
    prepare(window);
    SlideWindow(source, area, radius, window, out);
    Free(window);
    return true;
}

static bool BlurDisc(const Image *source, const Box &area, Image *out, int radius, int boost)
{
    int width = area.Width(), rows = 2 * radius + 1, stride = (width + 2 * radius + 1) * 5;
    double *sums = (double *)Allocate((size_t)rows * stride, sizeof(double));
    float weights[256];
    int reach[61];

    if (!sums)
        return false;
    for (int i = 0; i < 256; i++)
        weights[i] = 1 + boost * 0.3f * powf(i / 255.0f, 6);
    for (int i = 0; i <= radius; i++)
        reach[i] = (int)sqrtf((radius + 0.5f) * (radius + 0.5f) - i * i);
    for (int y = area.Top - radius; y < area.Bottom + radius; y++)
    {
        const Pixel *in = source->Row(Clamp(y, 0, source->Height - 1));
        double *line = sums + (size_t)((y - area.Top + radius) % rows) * stride;
        int top = y - radius;
        for (int x = 0; x < width + 2 * radius; x++, line += 5)
        {
            Pixel p = in[Clamp(area.Left - radius + x, 0, source->Width - 1)];
            float w = weights[LumaOf(p)];
            line[5] = line[0] + w;
            line[6] = line[1] + w * AlphaOf(p);
            line[7] = line[2] + w * RedOf(p);
            line[8] = line[3] + w * GreenOf(p);
            line[9] = line[4] + w * BlueOf(p);
        }
        if (top < area.Top)
            continue;
        for (int x = 0; x < width; x++)
        {
            double sum[5] = { 0, 0, 0, 0, 0 };
            float level[4];
            for (int k = -radius; k <= radius; k++)
            {
                int wide = reach[k < 0 ? -k : k];
                const double *row = sums + (size_t)((top + k - area.Top + radius) % rows) * stride;
                const double *from = row + (x + radius - wide) * 5, *to = row + (x + radius + wide + 1) * 5;
                for (int c = 0; c < 5; c++)
                    sum[c] += to[c] - from[c];
            }
            for (int c = 0; c < 4; c++)
                level[c] = (float)(sum[c + 1] / sum[0]);
            out->Row(top - area.Top)[x] = Pack(level, 1);
        }
    }
    Free(sums);
    return true;
}

static void MakeDots(const Image *soft, const Box &area, Image *out, const Tuning &t)
{
    static const int Turns[3] = { 15, 75, 0 };
    float cell = (float)t.Values[0], c[3], s[3];
    bool single = t.Values[2] != 0;

    for (int k = 0; k < 3; k++)
    {
        c[k] = cosf((t.Values[1] + (single ? 0 : Turns[k])) * Pi / 180);
        s[k] = sinf((t.Values[1] + (single ? 0 : Turns[k])) * Pi / 180);
    }
    for (int y = 0; y < out->Height; y++)
    {
        for (int x = 0; x < out->Width; x++)
        {
            float level[3];
            for (int k = 0; k < (single ? 1 : 3); k++)
            {
                float px = area.Left + x + 0.5f, py = area.Top + y + 0.5f;
                float u = (floorf((px * c[k] + py * s[k]) / cell) + 0.5f) * cell;
                float v = (floorf((py * c[k] - px * s[k]) / cell) + 0.5f) * cell;
                float cx = u * c[k] - v * s[k], cy = v * c[k] + u * s[k], ink, radius;
                Pixel p = Unpremultiply(soft->Row(Clamp((int)floorf(cy) - area.Top, 0, soft->Height - 1))
                                                 [Clamp((int)floorf(cx) - area.Left, 0, soft->Width - 1)]);
                ink = 1 - (single ? LumaOf(p) : k == 0 ? RedOf(p) : k == 1 ? GreenOf(p) : BlueOf(p)) / 255.0f;
                radius = ink < 0.785f ? sqrtf(ink / Pi) : 0.5f + (ink - 0.785f);
                level[k] = ink <= 0 ? 255 : 255 * (1 - Clamp(radius * cell - hypotf(px - cx, py - cy) + 0.5f, 0.0f, 1.0f));
            }
            out->Row(y)[x] = Solid(AlphaOf(out->Row(y)[x]), level[0], level[single ? 0 : 1], level[single ? 0 : 2]);
        }
    }
}

static Image *Shining(const Image *source, const Box &area, float radius, int threshold)
{
    Box wide = Intersect(Inflate(area, (int)ceilf(radius * 3.2f) + 2), source->Bounds());
    Image *image = Cropped(source, wide), *out = NULL;

    for (size_t i = 0; image && i < image->Bytes() / sizeof(Pixel); i++)
    {
        Pixel p = image->Data[i];
        float part = Max(0, (int)LumaOf(p) - threshold) / (float)(255 - threshold);
        image->Data[i] = Solid(255, RedOf(p) * part, GreenOf(p) * part, BlueOf(p) * part);
    }
    if (image && BlurImage(image, radius))
        out = Cropped(image, Offset(area, -wide.Left, -wide.Top));
    Drop(image);
    return out;
}

static float Recovered(float level, float low, float high)
{
    if (low > 0)
        level = powf(level, 1 / (1 + 2 * low));
    return high > 0 ? 1 - powf(1 - level, 1 / (1 + 2 * high)) : level;
}

static void MakeCells(const Image *source, const Box &area, Image *out, int cell)
{
    for (int top = area.Top; top < area.Bottom; top += cell)
    {
        for (int left = area.Left; left < area.Right; left += cell)
        {
            Box box = Intersect(MakeBox(left, top, left + cell, top + cell), area);
            uint64_t sum[4] = { 0, 0, 0, 0 }, count = (uint64_t)box.Width() * box.Height();
            Pixel p;
            for (int y = box.Top; y < box.Bottom; y++)
            {
                for (int x = box.Left; x < box.Right; x++)
                {
                    p = source->Row(y)[x];
                    sum[0] += AlphaOf(p);
                    sum[1] += RedOf(p);
                    sum[2] += GreenOf(p);
                    sum[3] += BlueOf(p);
                }
            }
            p = MakePixel((unsigned)((sum[0] + count / 2) / count), (unsigned)((sum[1] + count / 2) / count),
                          (unsigned)((sum[2] + count / 2) / count), (unsigned)((sum[3] + count / 2) / count));
            for (int y = box.Top; y < box.Bottom; y++)
            {
                for (int x = box.Left; x < box.Right; x++)
                    out->Row(y - area.Top)[x - area.Left] = p;
            }
        }
    }
}

static float LumaAt(const Image *image, int x, int y)
{
    Pixel p = Unpremultiply(image->Row(Clamp(y, 0, image->Height - 1))[Clamp(x, 0, image->Width - 1)]);
    return 0.2126f * RedOf(p) + 0.7152f * GreenOf(p) + 0.0722f * BlueOf(p);
}

static float Smoothed(float t)
{
    return t * t * (3 - 2 * t);
}

static float ValueNoise(float x, float y, uint32_t seed)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float tx = Smoothed(x - ix), ty = Smoothed(y - iy), v[4];

    for (int k = 0; k < 4; k++)
        v[k] = (HashAt(ix + (k & 1), iy + (k >> 1), seed) & 65535) / 65535.0f;
    return (v[0] * (1 - tx) + v[1] * tx) * (1 - ty) + (v[2] * (1 - tx) + v[3] * tx) * ty;
}

static Pixel MakeCloud(int x, int y, const Tuning &t)
{
    Pixel a = (Pixel)t.Values[FirstColor], b = (Pixel)t.Values[SecondColor];
    float scale = 1.0f / t.Values[0], part = 0, weight = 0.5f;

    for (int octave = 0; octave < 7; octave++)
    {
        part += weight * ValueNoise(x * scale, y * scale, (uint32_t)t.Values[SeedValue] + octave);
        scale *= 2;
        weight /= 2;
    }
    part = Clamp((part - 0.5f) * 1.9f + 0.5f, 0.0f, 1.0f);
    return Solid(255, RedOf(a) * part + RedOf(b) * (1 - part), GreenOf(a) * part + GreenOf(b) * (1 - part),
                 BlueOf(a) * part + BlueOf(b) * (1 - part));
}

static Pixel AddNoise(Pixel solid, int x, int y, const Tuning &t)
{
    float shift[3];

    for (int c = 0; c < 3; c++)
    {
        uint32_t h = HashAt(x, y, (uint32_t)t.Values[SeedValue] * 4 + c);
        float u = ((h & 0xFFFF) + 1) / 65537.0f, v = (h >> 16) / 65536.0f;
        shift[c] = sqrtf(-2 * logf(u)) * cosf(2 * Pi * v) * t.Values[0] * 0.8f;
    }
    if (t.Values[1])
        shift[1] = shift[2] = shift[0];
    return Solid(AlphaOf(solid), RedOf(solid) + shift[0], GreenOf(solid) + shift[1], BlueOf(solid) + shift[2]);
}

Image *Filtered(const Image *source, const Box &area, const Tuning &t)
{
    const int32_t *v = t.Values;
    Image *soft = NULL, *out;
    float width = (float)source->Width, height = (float)source->Height;

    if (t.Kind == Effect::GaussianBlur)
        return Blurred(source, area, v[0] / 10.0f);
    if (!(out = Image::Create(area.Width(), area.Height())))
        return NULL;
    if (t.Kind == Effect::Sharpen || t.Kind == Effect::HighPass || t.Kind == Effect::ShadowsHighlights ||
        t.Kind == Effect::Clarity || t.Kind == Effect::Halftone || t.Kind == Effect::Glow)
    {
        if (t.Kind == Effect::Glow)
            soft = Shining(source, area, v[1] / 10.0f, v[2]);
        else
            soft = Blurred(source, area, t.Kind == Effect::Halftone ? v[0] / 2.5f :
                                         v[t.Kind == Effect::HighPass ? 0 :
                                           t.Kind == Effect::ShadowsHighlights ? 2 : 1] / 10.0f);
        if (!soft)
        {
            out->Release();
            return NULL;
        }
    }
    if (t.Kind == Effect::MotionBlur || t.Kind == Effect::ZoomBlur)
    {
        Smear(source, area, out, t);
        return out;
    }
    if (t.Kind == Effect::Median)
    {
        if (!TakeMedian(source, area, out, v[0]))
            Drop(out);
        return out;
    }
    if (t.Kind == Effect::Pixelate)
    {
        MakeCells(source, area, out, v[0]);
        return out;
    }
    if (t.Kind == Effect::SurfaceBlur || t.Kind == Effect::OilPaint || t.Kind == Effect::LensBlur)
    {
        bool good = t.Kind == Effect::LensBlur ? BlurDisc(source, area, out, v[0], v[1]) :
                    t.Kind == Effect::OilPaint ? WithWindow<CommonTone>(source, area, v[0], out,
                                                                        [=](CommonTone *w) { w->Steps = v[1]; }) :
                                                 WithWindow<CloseColors>(source, area, v[0], out,
                                                                         [=](CloseColors *w) { w->Prepare(v[1]); });
        if (!good)
            Drop(out);
        return out;
    }
    for (int y = area.Top; y < area.Bottom; y++)
    {
        const Pixel *in = source->Row(y);
        Pixel *row = out->Row(y - area.Top);
        for (int x = area.Left; x < area.Right; x++)
        {
            Pixel p = Unpremultiply(in[x]), q;
            unsigned a = AlphaOf(p);
            switch (t.Kind)
            {
                case Effect::Sharpen:
                case Effect::HighPass:
                {
                    float d[3], grow = t.Kind == Effect::Sharpen ? v[0] / 100.0f : 1;
                    q = Unpremultiply(soft->Row(y - area.Top)[x - area.Left]);
                    d[0] = (float)RedOf(p) - RedOf(q);
                    d[1] = (float)GreenOf(p) - GreenOf(q);
                    d[2] = (float)BlueOf(p) - BlueOf(q);
                    if (t.Kind == Effect::HighPass)
                        p = MakePixel(a, 128, 128, 128);
                    else if (Max(fabsf(d[0]), Max(fabsf(d[1]), fabsf(d[2]))) < v[2])
                        grow = 0;
                    q = Solid(a, RedOf(p) + d[0] * grow, GreenOf(p) + d[1] * grow, BlueOf(p) + d[2] * grow);
                    break;
                }
                case Effect::Noise:
                    q = a ? AddNoise(p, x, y, t) : 0;
                    break;
                case Effect::Emboss:
                {
                    float angle = v[0] * Pi / 180, dx = cosf(angle) * v[1] / 2, dy = -sinf(angle) * v[1] / 2;
                    float from[4] = { 0, 0, 0, 0 }, to[4] = { 0, 0, 0, 0 }, level;
                    Sample(source, x - dx, y - dy, from);
                    Sample(source, x + dx, y + dy, to);
                    level = 128 + (0.2126f * (from[1] - to[1]) + 0.7152f * (from[2] - to[2]) +
                                   0.0722f * (from[3] - to[3])) * v[2] / 100;
                    q = Solid(a, level, level, level);
                    break;
                }
                case Effect::Edges:
                {
                    float n[9], gx, gy, level;
                    for (int k = 0; k < 9; k++)
                        n[k] = LumaAt(source, x + k % 3 - 1, y + k / 3 - 1);
                    gx = n[2] + 2 * n[5] + n[8] - n[0] - 2 * n[3] - n[6];
                    gy = n[6] + 2 * n[7] + n[8] - n[0] - 2 * n[1] - n[2];
                    level = 255 - hypotf(gx, gy) * v[0] / 400;
                    q = Solid(a, level, level, level);
                    break;
                }
                case Effect::Vignette:
                {
                    float dx = (x + 0.5f - width / 2) / (width / 2), dy = (y + 0.5f - height / 2) / (height / 2);
                    float reach = sqrtf((dx * dx + dy * dy) / 2), start = v[1] / 100.0f * 0.9f, part, scale;
                    part = Smoothed(Clamp((reach - start) / (1.0f - start), 0.0f, 1.0f)) * v[0] / 100;
                    scale = 1 + Min(0.0f, part);
                    part = Max(0.0f, part) * 255;
                    q = Solid(a, RedOf(p) * scale + (1 - RedOf(p) / 255.0f) * part,
                              GreenOf(p) * scale + (1 - GreenOf(p) / 255.0f) * part,
                              BlueOf(p) * scale + (1 - BlueOf(p) / 255.0f) * part);
                    break;
                }
                case Effect::Clouds:
                    q = MakeCloud(x, y, t);
                    break;
                case Effect::ShadowsHighlights:
                {
                    float luma = LumaOf(Unpremultiply(soft->Row(y - area.Top)[x - area.Left])) / 255.0f;
                    float low = Smoothed(Clamp(1 - 2 * luma, 0.0f, 1.0f)) * v[0] / 100;
                    float high = Smoothed(Clamp(2 * luma - 1, 0.0f, 1.0f)) * v[1] / 100;
                    float r = RedOf(p) / 255.0f, g = GreenOf(p) / 255.0f, b = BlueOf(p) / 255.0f;
                    q = Solid(a, 255 * Recovered(r, low, high), 255 * Recovered(g, low, high),
                              255 * Recovered(b, low, high));
                    break;
                }
                case Effect::Clarity:
                {
                    float luma = (float)LumaOf(p), middle = luma / 127.5f - 1;
                    float move = (luma - LumaOf(Unpremultiply(soft->Row(y - area.Top)[x - area.Left]))) *
                                 (1 - middle * middle) * v[0] / 100;
                    q = Solid(a, RedOf(p) + move, GreenOf(p) + move, BlueOf(p) + move);
                    break;
                }
                case Effect::Glow:
                {
                    Pixel light = soft->Row(y - area.Top)[x - area.Left];
                    float part = v[0] / 100.0f;
                    q = Solid(a, RedOf(p) + (255 - RedOf(p)) * Min(1.0f, RedOf(light) * part / 255),
                              GreenOf(p) + (255 - GreenOf(p)) * Min(1.0f, GreenOf(light) * part / 255),
                              BlueOf(p) + (255 - BlueOf(p)) * Min(1.0f, BlueOf(light) * part / 255));
                    break;
                }
                case Effect::Grain:
                {
                    float scale = 10.0f / v[1], middle = LumaOf(p) / 127.5f - 1;
                    float move = (ValueNoise(x * scale, y * scale, (uint32_t)v[SeedValue]) - 0.5f) * 2.2f * v[0] *
                                 (1 - 0.75f * middle * middle);
                    q = Solid(a, RedOf(p) + move, GreenOf(p) + move, BlueOf(p) + move);
                    break;
                }
                default:
                    q = in[x];
                    break;
            }
            row[x - area.Left] = q;
        }
    }
    if (t.Kind == Effect::Halftone)
        MakeDots(soft, area, out, t);
    Drop(soft);
    return out;
}

void PaintGradient(const Image *before, Image *out, const Mask *mask, Point from, Point to, Gradient kind, Pixel first,
                   Pixel last, bool locked)
{
    Box box = mask ? MaskBounds(mask) : out->Bounds();
    float dx = to.X - from.X, dy = to.Y - from.Y, length = hypotf(dx, dy), start = atan2f(dy, dx);
    float a[4] = { (float)BlueOf(first), (float)GreenOf(first), (float)RedOf(first), (float)AlphaOf(first) };
    float b[4] = { (float)BlueOf(last), (float)GreenOf(last), (float)RedOf(last), (float)AlphaOf(last) };

    if (length < 0.01f)
        return;
    for (int y = box.Top; y < box.Bottom; y++)
    {
        for (int x = box.Left; x < box.Right; x++)
        {
            float px = x + 0.5f - from.X, py = y + 0.5f - from.Y, t;
            float along = (px * dx + py * dy) / (length * length), across = (py * dx - px * dy) / (length * length);
            float shake = (HashAt(x, y, 7) & 1023) / 1024.0f;
            unsigned level[4];
            Pixel p;
            switch (kind)
            {
                case Gradient::Radial: t = hypotf(px, py) / length; break;
                case Gradient::Angle: t = fmodf((atan2f(py, px) - start) / (2 * Pi) + 2, 1.0f); break;
                case Gradient::Reflected: t = fabsf(along); break;
                case Gradient::Diamond: t = fabsf(along) + fabsf(across); break;
                default: t = along; break;
            }
            t = Clamp(t, 0.0f, 1.0f);
            for (int c = 3; c >= 0; c--)
            {
                level[c] = (unsigned)Clamp((int)floorf(a[c] + (b[c] - a[c]) * t + shake), 0, 255);
                level[c] = Min(level[c], level[3]);
            }
            p = MakePixel(level[3], level[2], level[1], level[0]);
            if (mask)
                p = ScalePixel(p, mask->Row(y)[x]);
            out->Row(y)[x] = locked ? Atop(p, before->Row(y)[x]) : Over(p, before->Row(y)[x]);
        }
    }
}

}
