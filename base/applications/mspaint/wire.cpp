/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Path that follows the edges of a picture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wire.h"

namespace Paint
{

static const int8_t Ways[8][2] = { { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 }, { 0, -1 }, { 1, -1 } };
static const uint8_t StartMark = 8, NoWay = 255;

static Pixel PixelAt(const Image *image, int x, int y)
{
    return image->Row(Clamp(y, 0, image->Height - 1))[Clamp(x, 0, image->Width - 1)];
}

static int Gap(Pixel a, Pixel b)
{
    int most = 0;

    for (int shift = 0; shift < 32; shift += 8)
        most = Max(most, abs((int)(a >> shift & 255) - (int)(b >> shift & 255)));
    return most;
}

static Pixel Middle(Pixel a, Pixel b)
{
    return (a & b) + ((a ^ b) >> 1 & 0x7F7F7F7F);
}

static int Straight(const Image *image, int x, int y, bool down)
{
    int dx = down ? 1 : 0, dy = down ? 0 : 1;
    Pixel near = PixelAt(image, x - dx, y - dy), far = PixelAt(image, x, y);

    return Max(Gap(near, far), Gap(Middle(near, PixelAt(image, x - 2 * dx, y - 2 * dy)),
                                   Middle(far, PixelAt(image, x + dx, y + dy))));
}

static int Across(const Image *image, int x, int y, bool falling)
{
    int side = falling ? 1 : -1;
    Pixel self = PixelAt(image, x, y), one = Middle(PixelAt(image, x, y - 1), PixelAt(image, x + side, y)),
          other = Middle(PixelAt(image, x - side, y), PixelAt(image, x, y + 1));

    return Min(Gap(one, other), 2 * Min(Gap(self, one), Gap(self, other)));
}

static int Strength(const Image *image, int x, int y, int way)
{
    int to = x + Ways[way][0], down = y + Ways[way][1];

    if (!(way & 1))
        return Straight(image, Min(x, to), Min(y, down), !Ways[way][0]);
    return Across(image, Min(x, to), Min(y, down), Ways[way][0] == Ways[way][1]);
}

static int Price(int strength, bool across)
{
    int rest = 24 * 256 / (strength + 24);

    return ((across ? 14 : 10) * (65536 + 40 * rest * rest)) >> 16;
}

static const int MostPrice = 14 * 41;

bool Wire::Begin(const Image *image, int x, int y)
{
    List<int> cost, next, last;
    int heads[MostPrice + 1], count, waiting = 1;
    int prices[256][2];

    m_From.Clear();
    x = Clamp(x, 0, image->Width);
    y = Clamp(y, 0, image->Height);
    m_Box = MakeBox(Max(0, x - WireReach), Max(0, y - WireReach), Min(image->Width, x + WireReach),
                    Min(image->Height, y + WireReach));
    m_Width = m_Box.Width() + 1;
    m_Height = m_Box.Height() + 1;
    count = m_Width * m_Height;
    if (!cost.Resize(count) || !next.Resize(count) || !last.Resize(count) || !m_From.Resize(count))
    {
        m_From.Clear();
        return false;
    }
    for (int i = 0; i < 256; i++)
    {
        prices[i][0] = Price(i, false);
        prices[i][1] = Price(i, true);
    }
    for (int i = 0; i < count; i++)
    {
        cost[i] = INT_MAX;
        m_From[i] = NoWay;
    }
    for (int i = 0; i <= MostPrice; i++)
        heads[i] = -1;
    int start = (y - m_Box.Top) * m_Width + x - m_Box.Left;
    cost[start] = 0;
    next[start] = last[start] = -1;
    m_From[start] = StartMark;
    heads[0] = start;
    for (int now = 0; waiting; now++)
    {
        int *head = &heads[now % (MostPrice + 1)];
        while (*head >= 0)
        {
            int at = *head, ax = at % m_Width, ay = at / m_Width;
            *head = next[at];
            if (*head >= 0)
                last[*head] = -1;
            waiting--;
            for (int way = 0; way < 8; way++)
            {
                int bx = ax + Ways[way][0], by = ay + Ways[way][1], to = by * m_Width + bx, price;
                if (bx < 0 || by < 0 || bx >= m_Width || by >= m_Height || cost[to] <= now)
                    continue;
                price = now + prices[Strength(image, ax + m_Box.Left, ay + m_Box.Top, way)][way & 1];
                if (price >= cost[to])
                    continue;
                if (cost[to] == INT_MAX)
                    waiting++;
                else
                {
                    if (last[to] >= 0)
                        next[last[to]] = next[to];
                    else
                        heads[cost[to] % (MostPrice + 1)] = next[to];
                    if (next[to] >= 0)
                        last[next[to]] = last[to];
                }
                int *place = &heads[price % (MostPrice + 1)];
                cost[to] = price;
                m_From[to] = (uint8_t)way;
                last[to] = -1;
                next[to] = *place;
                if (*place >= 0)
                    last[*place] = to;
                *place = to;
            }
        }
    }
    return true;
}

bool Wire::Trace(int x, int y, List<Point> *path) const
{
    int at, count = 0;

    path->Clear();
    if (!m_From.Count() || !Covers(x, y))
        return false;
    at = (y - m_Box.Top) * m_Width + x - m_Box.Left;
    for (int step = at; m_From[step] < StartMark; step -= Ways[m_From[step]][1] * m_Width + Ways[m_From[step]][0])
        count++;
    if (!path->Resize(count))
        return false;
    for (int i = count - 1; i >= 0; i--)
    {
        Point *point = path->Data() + i;
        point->X = (float)(at % m_Width + m_Box.Left);
        point->Y = (float)(at / m_Width + m_Box.Top);
        at -= Ways[m_From[at]][1] * m_Width + Ways[m_From[at]][0];
    }
    return true;
}

Point Wire::Reach(Point to) const
{
    to.X = Clamp(to.X, (float)m_Box.Left, (float)m_Box.Right);
    to.Y = Clamp(to.Y, (float)m_Box.Top, (float)m_Box.Bottom);
    return to;
}

Point EdgeNear(const Image *image, Point at, float reach)
{
    int x = Clamp(Round(at.X), 0, image->Width), y = Clamp(Round(at.Y), 0, image->Height), span = (int)reach;
    Point best = { (float)x, (float)y };
    float most = 0;

    for (int by = Max(0, y - span); by <= Min(image->Height, y + span); by++)
    {
        for (int bx = Max(0, x - span); bx <= Min(image->Width, x + span); bx++)
        {
            float far = hypotf(bx - at.X, by - at.Y), worth;
            int strength = 0;
            if (far > reach)
                continue;
            for (int way = 0; way < 8; way += 2)
                strength = Max(strength, Strength(image, bx, by, way));
            worth = strength < 12 ? 0 : (float)strength / (strength + 24) * (1 - far / (2 * reach));
            if (worth > most)
            {
                most = worth;
                best.X = (float)bx;
                best.Y = (float)by;
            }
        }
    }
    return best;
}

}
