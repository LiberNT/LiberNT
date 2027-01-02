/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Path that follows the edges of a picture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "image.h"

namespace Paint
{

const int WireReach = 96;

class Wire
{
public:
    Wire() : m_Width(0), m_Height(0) { m_Box = MakeBox(0, 0, 0, 0); }

    bool Begin(const Image *image, int x, int y);
    bool Trace(int x, int y, List<Point> *path) const;
    Point Reach(Point to) const;
    bool Covers(int x, int y) const { return x >= m_Box.Left && y >= m_Box.Top && x <= m_Box.Right && y <= m_Box.Bottom; }

private:
    Box m_Box;
    int m_Width, m_Height;
    List<uint8_t> m_From;
};

Point EdgeNear(const Image *image, Point at, float reach);

}
