/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Separation of a subject from its background
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cutout.h"

namespace Paint
{

static const int CoarseSide = 256, Blobs = 5, Shades = 12, Rounds = 5, Levels = 16;
static const float Smoothness = 50, FlowScale = 64;
static const int8_t Near[8][2] = { { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 }, { 0, -1 }, { 1, -1 } };

struct Tint
{
    float C[3];
};

static Tint TintOf(Pixel p)
{
    float scale = AlphaOf(p) ? 255.0f / AlphaOf(p) : 0;
    Tint tint = { { RedOf(p) * scale, GreenOf(p) * scale, BlueOf(p) * scale } };

    return tint;
}

static float Apart(const Tint &a, const Tint &b)
{
    float x = a.C[0] - b.C[0], y = a.C[1] - b.C[1], z = a.C[2] - b.C[2];

    return x * x + y * y + z * z;
}

static int Closest(const Tint *seeds, int count, const Tint &tint)
{
    int best = 0;

    for (int k = 1; k < count; k++)
    {
        if (Apart(seeds[k], tint) < Apart(seeds[best], tint))
            best = k;
    }
    return best;
}

static void Seed(const List<Tint> &tints, const List<uint8_t> &side, uint8_t which, Tint *seeds, int most)
{
    int count = 0;

    for (int k = 0; k < most; k++)
        seeds[k] = { { 0, 0, 0 } };
    for (int i = 0; i < tints.Count() && !count; i++)
    {
        if (side[i] == which)
            seeds[count++] = tints[i];
    }
    while (count && count < most)
    {
        float farthest = -1;
        int pick = 0;
        for (int i = 0; i < tints.Count(); i++)
        {
            float least;
            if (side[i] != which)
                continue;
            least = Apart(tints[i], seeds[Closest(seeds, count, tints[i])]);
            if (least > farthest)
            {
                farthest = least;
                pick = i;
            }
        }
        seeds[count++] = tints[pick];
    }
    for (int round = 0; count && round < 8; round++)
    {
        double sums[Shades][4] = {};
        for (int i = 0; i < tints.Count(); i++)
        {
            int k;
            if (side[i] != which)
                continue;
            k = Closest(seeds, most, tints[i]);
            for (int c = 0; c < 3; c++)
                sums[k][c] += tints[i].C[c];
            sums[k][3]++;
        }
        for (int k = 0; k < most; k++)
        {
            for (int c = 0; c < 3 && sums[k][3]; c++)
                seeds[k].C[c] = (float)(sums[k][c] / sums[k][3]);
        }
    }
}

class Flow
{
public:
    bool Create(int width, int height)
    {
        m_Width = width + 2;
        m_Count = m_Width * (height + 2);
        for (int i = 0; i < 8; i++)
            m_Step[i] = Near[i][1] * m_Width + Near[i][0];
        return m_Edge.Resize(m_Count * 8) && m_End.Resize(m_Count) && m_Time.Resize(m_Count) && m_Far.Resize(m_Count) &&
               m_Side.Resize(m_Count) && m_Up.Resize(m_Count) && m_Waits.Resize(m_Count) && m_Queue.Resize(m_Count);
    }

    void Clear()
    {
        memset(m_Edge.Data(), 0, (size_t)m_Edge.Count() * sizeof(int));
        memset(m_End.Data(), 0, (size_t)m_Count * sizeof(int));
    }

    int At(int x, int y) const { return (y + 1) * m_Width + x + 1; }
    void Join(int at, int way, int weight) { m_Edge[at * 8 + way] = m_Edge[(at + m_Step[way]) * 8 + (way ^ 4)] = weight; }
    void Pull(int at, int weight) { m_End[at] = weight; }
    bool Kept(int at) const { return m_Side[at] == 1; }

    bool Run()
    {
        int at = -1;

        memset(m_Side.Data(), 0, (size_t)m_Count);
        memset(m_Waits.Data(), 0, (size_t)m_Count);
        memset(m_Time.Data(), 0, (size_t)m_Count * sizeof(int));
        m_First = m_Waiting = m_Now = 0;
        m_Lost.Clear();
        for (int i = 0; i < m_Count; i++)
        {
            m_Up[i] = NoWay;
            if (!m_End[i])
                continue;
            m_Side[i] = m_End[i] > 0 ? 1 : 2;
            m_Up[i] = Root;
            m_Far[i] = 1;
            Wake(i);
        }
        while (at >= 0 || (at = Next()) >= 0)
        {
            int way = m_Side[at] ? Grow(at) : -1;
            if (way < 0)
            {
                at = -1;
                continue;
            }
            m_Now++;
            if (!Push(at, way) || !Adopt())
                return false;
        }
        return true;
    }

private:
    enum { Root = 8, NoWay = 9 };

    void Wake(int at)
    {
        if (m_Waits[at])
            return;
        m_Waits[at] = 1;
        m_Queue[(m_First + m_Waiting++) % m_Count] = at;
    }

    int Next()
    {
        while (m_Waiting)
        {
            int at = m_Queue[m_First];
            m_First = (m_First + 1) % m_Count;
            m_Waiting--;
            m_Waits[at] = 0;
            if (m_Side[at])
                return at;
        }
        return -1;
    }

    int &Room(int from, int way, bool forward)
    {
        return forward ? m_Edge[from * 8 + way] : m_Edge[(from + m_Step[way]) * 8 + (way ^ 4)];
    }

    int Grow(int at)
    {
        for (int way = 0; way < 8; way++)
        {
            int to = at + m_Step[way];
            if (to < 0 || to >= m_Count || !Room(at, way, m_Side[at] == 1))
                continue;
            if (!m_Side[to])
            {
                m_Side[to] = m_Side[at];
                m_Up[to] = (uint8_t)(way ^ 4);
                m_Time[to] = m_Time[at];
                m_Far[to] = m_Far[at] + 1;
                Wake(to);
            }
            else if (m_Side[to] != m_Side[at])
                return way;
            else if (m_Up[to] < Root && m_Time[to] <= m_Time[at] && m_Far[to] > m_Far[at] + 1)
            {
                m_Up[to] = (uint8_t)(way ^ 4);
                m_Time[to] = m_Time[at];
                m_Far[to] = m_Far[at] + 1;
            }
        }
        return -1;
    }

    bool Push(int at, int way)
    {
        int ends[2] = { at, at + m_Step[way] }, least = Room(at, way, m_Side[at] == 1);
        bool good = true;

        for (int i = 0; i < 2; i++)
        {
            int step = ends[i];
            for (; m_Up[step] != Root; step += m_Step[m_Up[step]])
                least = Min(least, Room(step, m_Up[step], m_Side[step] == 2));
            least = Min(least, abs(m_End[step]));
        }
        Room(at, way, m_Side[at] == 1) -= least;
        Room(at, way, m_Side[at] != 1) += least;
        for (int i = 0; i < 2; i++)
        {
            int step = ends[i];
            while (m_Up[step] != Root)
            {
                int up = m_Up[step], &room = Room(step, up, m_Side[step] == 2);
                room -= least;
                Room(step, up, m_Side[step] != 2) += least;
                if (!room)
                    good = Lose(step) && good;
                step += m_Step[up];
            }
            m_End[step] += m_End[step] > 0 ? -least : least;
            if (!m_End[step])
                good = Lose(step) && good;
        }
        return good;
    }

    bool Lose(int at)
    {
        m_Up[at] = NoWay;
        return m_Lost.Add(at);
    }

    int Origin(int at)
    {
        int far = 0, step = at;

        for (;;)
        {
            if (m_Time[step] == m_Now)
            {
                far += m_Far[step];
                break;
            }
            far++;
            if (m_Up[step] == Root)
            {
                m_Time[step] = m_Now;
                m_Far[step] = 1;
                break;
            }
            if (m_Up[step] == NoWay)
                return 0;
            step += m_Step[m_Up[step]];
        }
        for (int left = far; m_Time[at] != m_Now; at += m_Step[m_Up[at]])
        {
            m_Time[at] = m_Now;
            m_Far[at] = left--;
        }
        return far;
    }

    bool Adopt()
    {
        for (int i = 0; i < m_Lost.Count(); i++)
        {
            int at = m_Lost[i], best = NoWay, least = INT_MAX;
            for (int way = 0; way < 8; way++)
            {
                int to = at + m_Step[way], far;
                if (to < 0 || to >= m_Count || m_Side[to] != m_Side[at] || !Room(at, way, m_Side[at] == 2))
                    continue;
                far = Origin(to);
                if (far && far < least)
                {
                    least = far;
                    best = way;
                }
            }
            if (best != NoWay)
            {
                m_Up[at] = (uint8_t)best;
                m_Time[at] = m_Now;
                m_Far[at] = least + 1;
                continue;
            }
            for (int way = 0; way < 8; way++)
            {
                int to = at + m_Step[way];
                if (to < 0 || to >= m_Count || m_Side[to] != m_Side[at])
                    continue;
                if (Room(at, way, m_Side[at] == 2))
                    Wake(to);
                if (m_Up[to] == (way ^ 4) && !Lose(to))
                    return false;
            }
            m_Side[at] = 0;
            m_Time[at] = 0;
        }
        m_Lost.Clear();
        return true;
    }

    int m_Width, m_Count, m_First, m_Waiting, m_Now;
    int m_Step[8];
    List<int> m_Edge, m_End, m_Time, m_Far, m_Queue, m_Lost;
    List<uint8_t> m_Side, m_Up, m_Waits;
};

struct Blob
{
    float Weight;
    Tint Mean;
    float Turn[6];
    float Base;
};

class Palette
{
public:
    void Learn(const List<Tint> &tints, const List<uint8_t> &side, uint8_t which)
    {
        Tint seeds[Blobs];

        Seed(tints, side, which, seeds, Blobs);
        Fit(tints, side, which, seeds);
    }

    float Cost(const Tint &tint) const
    {
        float sum = 0;

        for (int k = 0; k < Blobs; k++)
        {
            const Blob &blob = m_Blobs[k];
            float x = tint.C[0] - blob.Mean.C[0], y = tint.C[1] - blob.Mean.C[1], z = tint.C[2] - blob.Mean.C[2];
            float far;
            if (!blob.Weight)
                continue;
            far = blob.Turn[0] * x * x + blob.Turn[1] * y * y + blob.Turn[2] * z * z +
                  2 * (blob.Turn[3] * x * y + blob.Turn[4] * x * z + blob.Turn[5] * y * z);
            sum += blob.Base * expf(-0.5f * far);
        }
        return -logf(sum + 1e-12f);
    }

private:
    void Fit(const List<Tint> &tints, const List<uint8_t> &side, uint8_t which, const Tint *seeds)
    {
        double sums[Blobs][10] = {}, all = 0;

        for (int i = 0; i < tints.Count(); i++)
        {
            const float *c = tints[i].C;
            double *s;
            if (side[i] != which)
                continue;
            s = sums[Closest(seeds, Blobs, tints[i])];
            s[0]++;
            s[1] += c[0];
            s[2] += c[1];
            s[3] += c[2];
            s[4] += c[0] * c[0];
            s[5] += c[1] * c[1];
            s[6] += c[2] * c[2];
            s[7] += c[0] * c[1];
            s[8] += c[0] * c[2];
            s[9] += c[1] * c[2];
            all++;
        }
        for (int k = 0; k < Blobs; k++)
        {
            const double *s = sums[k];
            Blob &blob = m_Blobs[k];
            double n = s[0], m[3], v[6], det;
            blob.Weight = 0;
            if (n < 1)
                continue;
            for (int c = 0; c < 3; c++)
            {
                m[c] = s[1 + c] / n;
                blob.Mean.C[c] = (float)m[c];
                v[c] = s[4 + c] / n - m[c] * m[c] + 16;
            }
            v[3] = s[7] / n - m[0] * m[1];
            v[4] = s[8] / n - m[0] * m[2];
            v[5] = s[9] / n - m[1] * m[2];
            det = v[0] * (v[1] * v[2] - v[5] * v[5]) - v[3] * (v[3] * v[2] - v[5] * v[4]) + v[4] * (v[3] * v[5] - v[1] * v[4]);
            if (det < 1)
                continue;
            blob.Turn[0] = (float)((v[1] * v[2] - v[5] * v[5]) / det);
            blob.Turn[1] = (float)((v[0] * v[2] - v[4] * v[4]) / det);
            blob.Turn[2] = (float)((v[0] * v[1] - v[3] * v[3]) / det);
            blob.Turn[3] = (float)((v[4] * v[5] - v[3] * v[2]) / det);
            blob.Turn[4] = (float)((v[3] * v[5] - v[4] * v[1]) / det);
            blob.Turn[5] = (float)((v[3] * v[4] - v[0] * v[5]) / det);
            blob.Weight = (float)(n / all);
            blob.Base = (float)(n / all / sqrt(det));
        }
    }

    Blob m_Blobs[Blobs];
};

static Image *Halved(const Image *image)
{
    Image *half = Image::Create((image->Width + 1) / 2, (image->Height + 1) / 2);

    for (int y = 0; half && y < half->Height; y++)
    {
        const Pixel *a = image->Row(y * 2), *b = image->Row(Min(y * 2 + 1, image->Height - 1));
        for (int x = 0; x < half->Width; x++)
        {
            int left = x * 2, right = Min(left + 1, image->Width - 1);
            Pixel out = 0;
            for (int shift = 0; shift < 32; shift += 8)
                out |= ((a[left] >> shift & 255) + (a[right] >> shift & 255) + (b[left] >> shift & 255) +
                        (b[right] >> shift & 255) + 2) / 4 << shift;
            half->Row(y)[x] = out;
        }
    }
    return half;
}

static Mask *HalvedMask(const Mask *mask)
{
    Mask *half = Mask::Create((mask->Width + 1) / 2, (mask->Height + 1) / 2);

    for (int y = 0; half && y < half->Height; y++)
    {
        const uint8_t *a = mask->Row(y * 2), *b = mask->Row(Min(y * 2 + 1, mask->Height - 1));
        for (int x = 0; x < half->Width; x++)
        {
            int left = x * 2, right = Min(left + 1, mask->Width - 1);
            half->Row(y)[x] = (uint8_t)((a[left] + a[right] + b[left] + b[right] + 2) / 4);
        }
    }
    return half;
}

static int KeepLarge(List<uint8_t> *side, int width, int height, uint8_t which, int least, bool open)
{
    List<int> group, stack;
    int kept = 0;

    if (!group.Resize(width * height))
        return -1;
    memset(group.Data(), 0, (size_t)group.Count() * sizeof(int));
    for (int i = 0; i < width * height; i++)
    {
        int first = 0;
        bool rim = false;
        if (group[i] || (*side)[i] != which)
            continue;
        stack.Clear();
        group[i] = 1;
        if (!stack.Add(i))
            return -1;
        for (; first < stack.Count(); first++)
        {
            int x = stack[first] % width, y = stack[first] / width;
            rim = rim || !x || !y || x == width - 1 || y == height - 1;
            for (int way = 0; way < 8; way += 2)
            {
                int bx = x + Near[way][0], by = y + Near[way][1], to = by * width + bx;
                if (bx < 0 || by < 0 || bx >= width || by >= height || group[to] || (*side)[to] != which)
                    continue;
                group[to] = 1;
                if (!stack.Add(to))
                    return -1;
            }
        }
        if (stack.Count() >= least || (open && rim))
            kept += stack.Count();
        else
        {
            for (int k = 0; k < stack.Count(); k++)
                (*side)[stack[k]] = !which;
        }
    }
    return kept;
}

static Mask *CoarseMask(const Image *image, const Mask *room)
{
    int width = image->Width, height = image->Height, count = width * height, band = Max(1, Max(width, height) / 40);
    List<Tint> tints;
    List<uint8_t> side, fixed, shade;
    Palette back, front;
    Flow flow;
    Tint seeds[Shades];
    float rim[Shades] = {}, middle[Shades] = {}, score[Shades], rims = 1e-6f, middles = 1e-6f;
    double spread = 0;
    int links = 0, kept, most = 0;
    Mask *mask;

    if (!tints.Resize(count) || !side.Resize(count) || !fixed.Resize(count) || !shade.Resize(count) ||
        !flow.Create(width, height))
        return NULL;
    for (int i = 0; i < count; i++)
    {
        tints[i] = TintOf(image->Data[i]);
        fixed[i] = AlphaOf(image->Data[i]) < 128 || (room && room->Data[i] < 128);
        side[i] = !fixed[i];
    }
    Seed(tints, side, 1, seeds, Shades);
    for (int i = 0; i < count; i++)
    {
        float x = (i % width + 0.5f) / width - 0.5f, y = (i / width + 0.5f) / height - 0.55f;
        bool outside = room ? room->Data[i] < 128 : i % width < band || i % width >= width - band || i / width < band;
        float inside = room ? !outside : expf(-(x * x + y * y) / (2 * 0.2f * 0.2f));
        if (AlphaOf(image->Data[i]) < 128)
            continue;
        shade[i] = (uint8_t)Closest(seeds, Shades, tints[i]);
        middle[shade[i]] += inside;
        middles += inside;
        rim[shade[i]] += outside;
        rims += outside;
    }
    for (int k = 0; k < Shades; k++)
    {
        float in = 0, out = 0;
        for (int n = 0; n < Shades; n++)
        {
            float like = expf(-Apart(seeds[k], seeds[n]) / (2 * 25 * 25));
            in += like * middle[n] / middles;
            out += like * rim[n] / rims;
        }
        score[k] = in / (in + out + 1e-6f);
    }
    for (int i = 0; i < count; i++)
    {
        bool edge = i % width < band || i % width >= width - band || i / width < band;
        if (fixed[i])
            continue;
        side[i] = score[shade[i]] > 0.5f;
        fixed[i] = !room && edge && score[shade[i]] < 0.35f;
    }
    for (int i = 0; i < count; i++)
    {
        for (int way = 0; way < 4; way++)
        {
            int x = i % width + Near[way][0], y = i / width + Near[way][1];
            if (x < 0 || x >= width || y >= height)
                continue;
            spread += Apart(tints[i], tints[y * width + x]);
            links++;
        }
    }
    spread = links && spread > 0 ? links / (2 * spread) : 0;
    for (int round = 0; round < Rounds; round++)
    {
        int ones = 0, moved = 0;
        for (int i = 0; i < count; i++)
            ones += side[i];
        if (!ones || ones == count)
            break;
        back.Learn(tints, side, 0);
        front.Learn(tints, side, 1);
        flow.Clear();
        for (int i = 0; i < count; i++)
        {
            int x = i % width, y = i / width, at = flow.At(x, y);
            float pull = fixed[i] ? -9 * Smoothness : Clamp(back.Cost(tints[i]) - front.Cost(tints[i]), -8 * Smoothness,
                                                            8 * Smoothness);
            flow.Pull(at, (int)(pull * FlowScale));
            for (int way = 0; way < 4; way++)
            {
                int bx = x + Near[way][0], by = y + Near[way][1];
                if (bx < 0 || bx >= width || by >= height)
                    continue;
                flow.Join(at, way, (int)(FlowScale * Smoothness * (way & 1 ? 0.7071f : 1) *
                                         expf(-(float)spread * Apart(tints[i], tints[by * width + bx]))) + 1);
            }
        }
        if (!flow.Run())
            return NULL;
        for (int i = 0; i < count; i++)
        {
            uint8_t now = flow.Kept(flow.At(i % width, i / width));
            moved += now != side[i];
            side[i] = now;
        }
        if (!moved)
            break;
    }
    for (int i = 0; i < count; i++)
        most += side[i];
    kept = KeepLarge(&side, width, height, 1, Max(4, most / 20), false);
    if (kept > 0 && KeepLarge(&side, width, height, 0, Max(4, most / 10), true) < 0)
        kept = -1;
    if (kept < 0 || !(mask = Mask::Create(width, height)))
        return NULL;
    for (int i = 0; i < count; i++)
        mask->Data[i] = side[i] && !fixed[i] ? 255 : 0;
    return mask;
}

static Mask *Refined(const Image *image, const Mask *coarse, bool twice)
{
    static const int Reach = 4;
    static const float Doubt = 50;
    Mask *rough = Mask::Create(image->Width, image->Height), *fine = NULL, *pure = NULL;
    int width = image->Width, height = image->Height;

    for (int y = 0; rough && y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            if (!twice)
            {
                rough->Row(y)[x] = coarse->Row(y)[x];
                continue;
            }
            int cx = x / 2, cy = y / 2, sx = Clamp(cx + (x & 1 ? 1 : -1), 0, coarse->Width - 1),
                sy = Clamp(cy + (y & 1 ? 1 : -1), 0, coarse->Height - 1);
            rough->Row(y)[x] = (uint8_t)((9 * coarse->Row(cy)[cx] + 3 * coarse->Row(cy)[sx] + 3 * coarse->Row(sy)[cx] +
                                          coarse->Row(sy)[sx] + 8) / 16);
        }
    }
    if (rough)
        fine = rough->Clone();
    if (fine)
        pure = Mask::Create(width, height);
    for (int y = 0; pure && y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            Box box = Intersect(MakeBox(x - 1, y - 1, x + 2, y + 2), image->Bounds());
            int lowest = 255, highest = 0;
            for (int by = box.Top; by < box.Bottom; by++)
            {
                for (int bx = box.Left; bx < box.Right; bx++)
                {
                    lowest = Min<int>(lowest, rough->Row(by)[bx]);
                    highest = Max<int>(highest, rough->Row(by)[bx]);
                }
            }
            pure->Row(y)[x] = lowest >= 243 || highest <= 12;
        }
    }
    for (int y = 0; pure && y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            Tint samples[2][(2 * Reach + 1) * (2 * Reach + 1)], self;
            float doubts[2][(2 * Reach + 1) * (2 * Reach + 1)], least = 1e9f, best = -1;
            int counts[2] = { 0, 0 };
            int here = rough->Row(y)[x], lowest = here, highest = here;
            Box box = Intersect(MakeBox(x - Reach, y - Reach, x + Reach + 1, y + Reach + 1), image->Bounds());
            for (int by = box.Top; by < box.Bottom; by += Max(1, box.Height() - 1))
            {
                lowest = Min<int>(lowest, Min(rough->Row(by)[box.Left], rough->Row(by)[box.Right - 1]));
                highest = Max<int>(highest, Max(rough->Row(by)[box.Left], rough->Row(by)[box.Right - 1]));
            }
            if (lowest == highest && (here == 0 || here == 255))
                continue;
            for (int by = box.Top; by < box.Bottom; by++)
            {
                for (int bx = box.Left; bx < box.Right; bx++)
                {
                    int amount = rough->Row(by)[bx], which = amount >= 243 ? 1 : 0;
                    if (amount > 12 && amount < 243)
                        continue;
                    doubts[which][counts[which]] = pure->Row(by)[bx] ? 0.0f : Doubt;
                    samples[which][counts[which]++] = TintOf(image->Row(by)[bx]);
                }
            }
            self = TintOf(image->Row(y)[x]);
            for (int f = 0; f < counts[1]; f++)
            {
                for (int b = 0; b < counts[0]; b++)
                {
                    const Tint &one = samples[1][f], &none = samples[0][b];
                    float size = Apart(one, none), dot = 0, share, off = 0;
                    if (size < 300)
                        continue;
                    for (int c = 0; c < 3; c++)
                        dot += (self.C[c] - none.C[c]) * (one.C[c] - none.C[c]);
                    share = Clamp((dot / size - 0.05f) / 0.9f, 0.0f, 1.0f);
                    for (int c = 0; c < 3; c++)
                    {
                        float gap = self.C[c] - none.C[c] - share * (one.C[c] - none.C[c]);
                        off += gap * gap;
                    }
                    off += 600 * share * (1 - share) + doubts[1][f] + doubts[0][b];
                    if (off < least)
                    {
                        least = off;
                        best = share;
                    }
                }
            }
            if (best >= 0)
                fine->Row(y)[x] = (uint8_t)Round(best * 255);
        }
    }
    if (!pure)
        Drop(fine);
    Drop(rough);
    Drop(pure);
    return fine;
}

Mask *SubjectMask(const Image *image, const Mask *room)
{
    Image *images[Levels] = {};
    Mask *rooms[Levels] = {}, *mask = NULL;
    int top = 0;
    bool good = true;

    while (good && top < Levels - 1 && Max(top ? images[top]->Width : image->Width,
                                           top ? images[top]->Height : image->Height) > CoarseSide)
    {
        images[top + 1] = Halved(top ? images[top] : image);
        if (room)
            rooms[top + 1] = HalvedMask(top ? rooms[top] : room);
        good = images[top + 1] && (!room || rooms[top + 1]);
        top++;
    }
    if (good)
        mask = CoarseMask(top ? images[top] : image, top ? rooms[top] : room);
    for (int level = top; mask && level >= 0; level--)
    {
        Mask *next = Refined(level ? images[level] : image, mask, level < top);
        mask->Release();
        mask = next;
    }
    for (int i = 0; mask && i < (int)(mask->Bytes()); i++)
        mask->Data[i] = room ? Min(mask->Data[i], room->Data[i]) : mask->Data[i];
    for (int i = 0; i < Levels; i++)
    {
        Drop(images[i]);
        Drop(rooms[i]);
    }
    return mask;
}

}
