/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fill of a hole from its surroundings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "repair.h"

namespace Paint
{

static const int Reach = 3, Depth = 12, LeastSide = 24, MostPixels = 6000000;
static const uint8_t Source = 1, Target = 2;

struct Place
{
    int16_t X, Y;
};

static int Differ(Pixel a, Pixel b)
{
    int sum = 0;

    for (int shift = 0; shift < 32; shift += 8)
    {
        int gap = (int)(a >> shift & 255) - (int)(b >> shift & 255);
        sum += gap * gap;
    }
    return sum;
}

class Matcher
{
public:
    Matcher(Image *picture, const Mask *hole) : m_Picture(picture), m_Hole(hole), m_Random(1) {}

    static void *operator new(size_t size) noexcept { return Allocate(1, size); }
    static void operator delete(void *memory) { Free(memory); }

    bool Prepare()
    {
        int width = m_Picture->Width, height = m_Picture->Height, count = width * height;
        List<int> sums;

        if (!m_Kind.Resize(count) || !m_From.Resize(count) || !m_Cost.Resize(count) ||
            !sums.Resize((width + 1) * (height + 1)))
            return false;
        for (int x = 0; x <= width; x++)
            sums[x] = 0;
        for (int y = 0; y < height; y++)
        {
            int run = 0;
            sums[(y + 1) * (width + 1)] = 0;
            for (int x = 0; x < width; x++)
            {
                run += m_Hole->Row(y)[x] != 0;
                sums[(y + 1) * (width + 1) + x + 1] = sums[y * (width + 1) + x + 1] + run;
            }
        }
        m_Sources.Clear();
        m_Targets.Clear();
        for (int y = 0; y < height; y++)
        {
            for (int x = 0; x < width; x++)
            {
                Box box = Intersect(MakeBox(x - Reach, y - Reach, x + Reach + 1, y + Reach + 1), m_Picture->Bounds());
                int blocked = sums[box.Bottom * (width + 1) + box.Right] - sums[box.Top * (width + 1) + box.Right] -
                              sums[box.Bottom * (width + 1) + box.Left] + sums[box.Top * (width + 1) + box.Left];
                Place place = { (int16_t)x, (int16_t)y };
                bool whole = box.Width() == 2 * Reach + 1 && box.Height() == 2 * Reach + 1;
                m_Kind[y * width + x] = blocked ? Target : whole ? Source : 0;
                if ((blocked && !m_Targets.Add(place)) || (!blocked && whole && !m_Sources.Add(place)))
                    return false;
            }
        }
        return true;
    }

    int Sources() const { return m_Sources.Count(); }
    int Targets() const { return m_Targets.Count(); }

    void Scatter()
    {
        for (int i = 0; i < m_Targets.Count(); i++)
            m_From[At(m_Targets[i])] = m_Sources[Random(m_Sources.Count())];
    }

    void Inherit(const Matcher &coarse)
    {
        for (int i = 0; i < m_Targets.Count(); i++)
        {
            Place to = m_Targets[i], from;
            int cx = Min(to.X / 2, coarse.m_Picture->Width - 1), cy = Min(to.Y / 2, coarse.m_Picture->Height - 1);
            int slot = cy * coarse.m_Picture->Width + cx;
            from = m_Sources[Random(m_Sources.Count())];
            if (coarse.m_Kind[slot] == Target)
            {
                int x = coarse.m_From[slot].X * 2 + (to.X & 1), y = coarse.m_From[slot].Y * 2 + (to.Y & 1);
                if (Usable(x, y))
                {
                    from.X = (int16_t)x;
                    from.Y = (int16_t)y;
                }
            }
            m_From[At(to)] = from;
        }
    }

    void Search(int rounds)
    {
        int width = m_Picture->Width, height = m_Picture->Height;

        for (int i = 0; i < m_Targets.Count(); i++)
        {
            int at = At(m_Targets[i]);
            m_Cost[at] = Compare(m_Targets[i], m_From[at].X, m_From[at].Y, INT_MAX);
        }
        for (int round = 0; round < rounds; round++)
        {
            int step = round & 1 ? -1 : 1;
            for (int k = 0; k < m_Targets.Count(); k++)
            {
                Place to = m_Targets[round & 1 ? m_Targets.Count() - 1 - k : k];
                int at = At(to);
                if (to.X - step >= 0 && to.X - step < width && m_Kind[at - step] == Target)
                    Try(to, m_From[at - step].X + step, m_From[at - step].Y);
                if (to.Y - step >= 0 && to.Y - step < height && m_Kind[at - step * width] == Target)
                    Try(to, m_From[at - step * width].X, m_From[at - step * width].Y + step);
                for (int span = Max(width, height); span > 0; span /= 2)
                {
                    int left = Max(0, m_From[at].X - span), top = Max(0, m_From[at].Y - span);
                    int right = Min(width - 1, m_From[at].X + span), bottom = Min(height - 1, m_From[at].Y + span);
                    int x = left + Random(right - left + 1), y = top + Random(bottom - top + 1);
                    Try(to, x, y);
                }
            }
        }
    }

    bool Vote(bool sharp)
    {
        int width = m_Picture->Width;
        List<float> sums;
        Box box = MaskBounds(m_Hole);

        if (!sums.Resize(box.Width() * box.Height() * 5))
            return false;
        memset(sums.Data(), 0, (size_t)sums.Count() * sizeof(float));
        for (int i = 0; i < m_Targets.Count(); i++)
        {
            Place to = m_Targets[i], from = m_From[At(to)];
            float weight = expf(-(float)m_Cost[At(to)] / (sharp ? 4000.0f : 20000.0f)) + 1e-6f;
            for (int dy = -Reach; dy <= Reach; dy++)
            {
                for (int dx = -Reach; dx <= Reach; dx++)
                {
                    int x = to.X + dx, y = to.Y + dy;
                    float share = weight * (sharp ? 1.0f / (1 + dx * dx + dy * dy) : 1.0f);
                    float *sum;
                    Pixel p;
                    if (!box.Contains(x, y) || !m_Hole->Row(y)[x])
                        continue;
                    sum = &sums[((y - box.Top) * box.Width() + x - box.Left) * 5];
                    p = m_Picture->Row(from.Y + dy)[from.X + dx];
                    for (int c = 0; c < 4; c++)
                        sum[c] += share * (float)(p >> (c * 8) & 255);
                    sum[4] += share;
                }
            }
        }
        for (int y = box.Top; y < box.Bottom; y++)
        {
            for (int x = box.Left; x < box.Right; x++)
            {
                const float *sum = &sums[((y - box.Top) * box.Width() + x - box.Left) * 5];
                Pixel p = 0;
                if (!m_Hole->Row(y)[x] || !sum[4])
                    continue;
                for (int c = 0; c < 4; c++)
                    p |= (Pixel)Clamp(Round(sum[c] / sum[4]), 0, 255) << (c * 8);
                m_Picture->Data[(size_t)y * width + x] = p;
            }
        }
        return true;
    }

private:
    int At(const Place &place) const { return place.Y * m_Picture->Width + place.X; }

    bool Usable(int x, int y) const
    {
        return x >= 0 && y >= 0 && x < m_Picture->Width && y < m_Picture->Height && m_Kind[y * m_Picture->Width + x] == Source;
    }

    int Random(int below)
    {
        m_Random = m_Random * 1664525u + 1013904223u;
        return (int)((uint64_t)m_Random * (unsigned)below >> 32);
    }

    int Compare(const Place &to, int x, int y, int most) const
    {
        int sum = 0;

        for (int dy = -Reach; dy <= Reach && sum < most; dy++)
        {
            const Pixel *from = m_Picture->Row(y + dy) + x, *self;
            if (to.Y + dy < 0 || to.Y + dy >= m_Picture->Height)
                continue;
            self = m_Picture->Row(to.Y + dy) + to.X;
            for (int dx = -Reach; dx <= Reach; dx++)
            {
                if (to.X + dx >= 0 && to.X + dx < m_Picture->Width)
                    sum += Differ(self[dx], from[dx]);
            }
        }
        return sum;
    }

    void Try(const Place &to, int x, int y)
    {
        int at = At(to), cost;

        if (!Usable(x, y))
            return;
        cost = Compare(to, x, y, m_Cost[at]);
        if (cost >= m_Cost[at])
            return;
        m_Cost[at] = cost;
        m_From[at].X = (int16_t)x;
        m_From[at].Y = (int16_t)y;
    }

    Image *m_Picture;
    const Mask *m_Hole;
    unsigned m_Random;
    List<uint8_t> m_Kind;
    List<Place> m_From, m_Sources, m_Targets;
    List<int> m_Cost;
};

static bool Shrink(const Image *image, const Mask *hole, Image **half, Mask **left)
{
    *half = Image::Create((image->Width + 1) / 2, (image->Height + 1) / 2);
    *left = Mask::Create((image->Width + 1) / 2, (image->Height + 1) / 2);
    for (int y = 0; *half && *left && y < (*half)->Height; y++)
    {
        for (int x = 0; x < (*half)->Width; x++)
        {
            unsigned sums[4] = {}, count = 0, seen = 0;
            Pixel p = 0;
            for (int i = 0; i < 4; i++)
            {
                int fx = x * 2 + (i & 1), fy = y * 2 + (i >> 1);
                if (fx >= image->Width || fy >= image->Height)
                    continue;
                seen++;
                if (hole->Row(fy)[fx])
                    continue;
                for (int c = 0; c < 4; c++)
                    sums[c] += image->Row(fy)[fx] >> (c * 8) & 255;
                count++;
            }
            for (int c = 0; count && c < 4; c++)
                p |= (sums[c] + count / 2) / count << (c * 8);
            (*half)->Row(y)[x] = p;
            (*left)->Row(y)[x] = count < seen ? 255 : 0;
        }
    }
    return *half && *left;
}

static bool Peel(Image *image, const Mask *hole)
{
    List<uint8_t> known;
    List<Place> now, next;

    if (!known.Resize(image->Width * image->Height))
        return false;
    for (int i = 0; i < known.Count(); i++)
    {
        Place place = { (int16_t)(i % image->Width), (int16_t)(i / image->Width) };
        known[i] = !hole->Data[i];
        if (!known[i] && !now.Add(place))
            return false;
    }
    while (now.Count())
    {
        int before = now.Count();
        List<Pixel> fresh;
        next.Clear();
        if (!fresh.Resize(before))
            return false;
        for (int i = 0; i < before; i++)
        {
            Box box = Intersect(MakeBox(now[i].X - 1, now[i].Y - 1, now[i].X + 2, now[i].Y + 2), image->Bounds());
            unsigned sums[4] = {}, count = 0;
            Pixel p = 0;
            for (int y = box.Top; y < box.Bottom; y++)
            {
                for (int x = box.Left; x < box.Right; x++)
                {
                    if (!known[y * image->Width + x])
                        continue;
                    for (int c = 0; c < 4; c++)
                        sums[c] += image->Row(y)[x] >> (c * 8) & 255;
                    count++;
                }
            }
            for (int c = 0; count && c < 4; c++)
                p |= (sums[c] + count / 2) / count << (c * 8);
            fresh[i] = p;
            if (!count && !next.Add(now[i]))
                return false;
            if (!count)
                now[i].X = -1;
        }
        for (int i = 0; i < before; i++)
        {
            if (now[i].X < 0)
                continue;
            image->Row(now[i].Y)[now[i].X] = fresh[i];
            known[now[i].Y * image->Width + now[i].X] = 1;
        }
        if (next.Count() == before)
            return true;
        now.Clear();
        if (!now.Append(next.Data(), next.Count()))
            return false;
    }
    return true;
}

static void Raise(const Image *coarse, Image *fine, const Mask *hole)
{
    for (int y = 0; y < fine->Height; y++)
    {
        for (int x = 0; x < fine->Width; x++)
        {
            if (hole->Row(y)[x])
                fine->Row(y)[x] = coarse->Row(y / 2)[x / 2];
        }
    }
}

bool Repair(Image *image, const Mask *hole, Box *filled)
{
    Image *pictures[Depth] = {};
    Mask *holes[Depth] = {};
    Matcher *coarse = NULL;
    Box box = MaskBounds(hole), area;
    int top = 0, margin = Clamp(Max(box.Width(), box.Height()) * 3 / 4, 48, 512);
    bool good, found = false;

    *filled = MakeBox(0, 0, 0, 0);
    if (box.Empty())
        return true;
    area = Intersect(Inflate(box, margin), image->Bounds());
    if ((int64_t)area.Width() * area.Height() > MostPixels)
        return true;
    pictures[0] = Cropped(image, area);
    holes[0] = CroppedMask(hole, area);
    good = pictures[0] && holes[0];
    while (good && top < Depth - 1 && Min(pictures[top]->Width, pictures[top]->Height) >= 2 * LeastSide &&
           Max(box.Width(), box.Height()) >> top > 2 * Reach)
    {
        good = Shrink(pictures[top], holes[top], &pictures[top + 1], &holes[top + 1]);
        top++;
    }
    for (int level = top; good && level >= 0; level--)
    {
        Matcher *matcher = new Matcher(pictures[level], holes[level]);
        int rounds;
        good = matcher && matcher->Prepare();
        if (good && !matcher->Sources())
        {
            delete matcher;
            continue;
        }
        found = true;
        rounds = good ? Clamp(400000 / Max(1, matcher->Targets()), 1, 8) : 0;
        if (good && coarse)
        {
            Raise(pictures[level + 1], pictures[level], holes[level]);
            matcher->Inherit(*coarse);
        }
        else if (good)
        {
            good = Peel(pictures[level], holes[level]);
            matcher->Scatter();
        }
        for (int i = 0; good && i < rounds; i++)
        {
            matcher->Search(rounds > 2 ? 3 : 1);
            good = matcher->Vote(!level && i == rounds - 1);
        }
        delete coarse;
        coarse = matcher;
    }
    delete coarse;
    if (good && found)
        *filled = box;
    for (int y = box.Top; good && found && y < box.Bottom; y++)
    {
        for (int x = box.Left; x < box.Right; x++)
            image->Row(y)[x] = Mix(image->Row(y)[x], pictures[0]->Row(y - area.Top)[x - area.Left], hole->Row(y)[x]);
    }
    for (int i = 0; i < Depth; i++)
    {
        Drop(pictures[i]);
        Drop(holes[i]);
    }
    return good;
}

}
