/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The board seen in space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "scene.h"

#include <math.h>
#include <string.h>

namespace Sudoku
{

static const float Pi = 3.14159265f, Distance = 2100, Base = 8, Floor = 3.6f, Rim = 12, TrayDepth = 16;
static const float Radius = 6;

Scene::Scene() :
    m_CosYaw(1), m_SinYaw(0), m_CosPitch(0), m_SinPitch(1), m_Depth(0), m_Scale(1), m_X(0), m_Y(0)
{
    memset(&m_View, 0, sizeof(m_View));
}

void Scene::Look(const View &view, const Box &area)
{
    float turn = view.Turn, yaw = view.Yaw * turn, pitch = 90 + (view.Pitch - 90) * turn;
    float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };

    m_View = view;
    m_CosYaw = cosf(yaw * Pi / 180);
    m_SinYaw = sinf(yaw * Pi / 180);
    m_CosPitch = turn > 0 ? cosf(pitch * Pi / 180) : 0;
    m_SinPitch = turn > 0 ? sinf(pitch * Pi / 180) : 1;
    m_Depth = turn / Distance;
    m_Scale = 1;
    m_X = m_Y = 0;
    for (int i = 0; i < 8; i++)
    {
        float rim = Rim * turn;
        plutovg_point_t at = Project(i & 1 ? BoardSide + rim : -rim, i & 2 ? BoardSide + rim : -rim,
                                     (i & 4 ? Base + 9 * Floor : -TrayDepth) * turn);
        low[0] = Min(low[0], (float)at.x);
        low[1] = Min(low[1], (float)at.y);
        high[0] = Max(high[0], (float)at.x);
        high[1] = Max(high[1], (float)at.y);
    }
    m_Scale = Min(area.Width() / (high[0] - low[0]), area.Height() / (high[1] - low[1])) *
              (1 + (view.Zoom - 1) * turn);
    m_X = (area.Left + area.Right) / 2.0f - (low[0] + high[0]) / 2 * m_Scale;
    m_Y = (area.Top + area.Bottom) / 2.0f - (low[1] + high[1]) / 2 * m_Scale;
}

plutovg_point_t Scene::Project(float x, float y, float z) const
{
    float across = (x - BoardSide / 2) * m_CosYaw - (y - BoardSide / 2) * m_SinYaw;
    float along = (x - BoardSide / 2) * m_SinYaw + (y - BoardSide / 2) * m_CosYaw;
    float scale = 1 / (1 - m_Depth * (along * m_CosPitch + z * m_SinPitch));
    plutovg_point_t at = { across * scale * m_Scale + m_X,
                           (along * m_SinPitch - z * m_CosPitch) * scale * m_Scale + m_Y };
    return at;
}

float Scene::TopOf(const Block &block) const
{
    return (Base + block.Height * Floor + block.Lift) * m_View.Turn;
}

void Scene::Corners(float x, float y, float side, float radius, float z, plutovg_point_t *flat,
                    plutovg_point_t *out) const
{
    static const float Centers[4][2] = { { 1, 1 }, { 0, 1 }, { 0, 0 }, { 1, 0 } };

    for (int i = 0; i < CornerPoints; i++)
    {
        int corner = i / 4;
        float angle = (corner + i % 4 / 3.0f) * Pi / 2;
        float px = x + (Centers[corner][0] > 0 ? side - radius : radius) + cosf(angle) * radius;
        float py = y + (Centers[corner][1] > 0 ? side - radius : radius) + sinf(angle) * radius;
        if (flat)
        {
            flat[i].x = px;
            flat[i].y = py;
        }
        out[i] = Project(px, py, z);
    }
}

void Scene::Order(int *cells) const
{
    float depth[81];

    for (int i = 0; i < 81; i++)
    {
        float along = EdgeOf(i % 9) * m_SinYaw + EdgeOf(i / 9) * m_CosYaw;
        int at = i;
        while (at > 0 && depth[at - 1] > along)
        {
            depth[at] = depth[at - 1];
            cells[at] = cells[at - 1];
            at--;
        }
        depth[at] = along;
        cells[at] = i;
    }
}

int Scene::Hull(const plutovg_point_t *points, int count, plutovg_point_t *out) const
{
    plutovg_point_t sorted[CornerPoints * 2];
    int size = 0;

    for (int i = 0; i < count; i++)
    {
        int at = i;
        while (at > 0 && (sorted[at - 1].x > points[i].x ||
                          (sorted[at - 1].x == points[i].x && sorted[at - 1].y > points[i].y)))
        {
            sorted[at] = sorted[at - 1];
            at--;
        }
        sorted[at] = points[i];
    }
    for (int pass = 0; pass < 2; pass++)
    {
        int floor = size + 1;
        for (int k = 0; k < count; k++)
        {
            const plutovg_point_t &next = sorted[pass ? count - 1 - k : k];
            while (size > floor &&
                   (out[size - 1].x - out[size - 2].x) * (next.y - out[size - 2].y) -
                   (out[size - 1].y - out[size - 2].y) * (next.x - out[size - 2].x) <= 0)
                size--;
            out[size++] = next;
        }
        size--;
    }
    return size;
}

void Scene::Walls(Painter *painter, float x, float y, float side, float radius, float from, float to,
                  Pixel color) const
{
    plutovg_point_t flat[CornerPoints], low[CornerPoints], high[CornerPoints], hull[CornerPoints * 2 + 2];
    plutovg_point_t both[CornerPoints * 2];
    Pixel black = MakePixel(0, 0, 0);

    if (to - from < 0.05f)
        return;
    Corners(x, y, side, radius, from, flat, low);
    Corners(x, y, side, radius, to, NULL, high);
    memcpy(both, low, sizeof(low));
    memcpy(both + CornerPoints, high, sizeof(high));
    painter->Shape(hull, Hull(both, CornerPoints * 2, hull), Mix(color, black, 0.42f));
    for (int i = 0; i < CornerPoints; i++)
    {
        int k = (i + 1) % CornerPoints;
        plutovg_point_t wall[4] = { high[i], high[k], low[k], low[i] };
        float dx = flat[k].x - flat[i].x, dy = flat[k].y - flat[i].y, length = sqrtf(dx * dx + dy * dy);
        if (length <= 0 || (wall[1].x - wall[0].x) * (wall[3].y - wall[0].y) -
                           (wall[1].y - wall[0].y) * (wall[3].x - wall[0].x) >= 0)
            continue;
        float light = (dy * -0.62f - dx * 0.78f) / length;
        painter->Shape(wall, 4, Mix(color, black, 0.42f - light * 0.2f));
    }
}

void Scene::Quad(int cell, const Block &block, plutovg_point_t *out) const
{
    float x = EdgeOf(cell % 9), y = EdgeOf(cell / 9), z = TopOf(block);

    out[0] = Project(x, y, z);
    out[1] = Project(x + CellSide, y, z);
    out[2] = Project(x + CellSide, y + CellSide, z);
    out[3] = Project(x, y + CellSide, z);
}

int Scene::CellAt(const Block *blocks, float x, float y) const
{
    int order[81];

    Order(order);
    for (int i = 80; i >= 0; i--)
    {
        int cell = order[i], size;
        plutovg_point_t both[CornerPoints * 2], hull[CornerPoints * 2 + 2];
        bool inside = true;
        Corners(EdgeOf(cell % 9), EdgeOf(cell / 9), CellSide, Radius, 0, NULL, both);
        Corners(EdgeOf(cell % 9), EdgeOf(cell / 9), CellSide, Radius, TopOf(blocks[cell]), NULL, both + CornerPoints);
        size = Hull(both, CornerPoints * 2, hull);
        for (int k = 0; inside && k < size; k++)
        {
            const plutovg_point_t &a = hull[k], &b = hull[(k + 1) % size];
            inside = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x) >= 0;
        }
        if (inside && size > 2)
            return cell;
    }
    return -1;
}

void Scene::Paint(Painter *painter, const Block *blocks, Pixel tray, Pixel ground, Decorator *decorator)
{
    plutovg_point_t top[CornerPoints], both[CornerPoints * 2], hull[CornerPoints * 2 + 2];
    float turn = m_View.Turn, rim = Rim * turn, base = Base * turn;
    Pixel black = MakePixel(0, 0, 0), white = MakePixel(255, 255, 255);
    int order[81];

    Order(order);
    if (turn > 0)
    {
        Corners(-rim + 10, -rim + 14, BoardSide + rim * 2, 14, -TrayDepth * turn, NULL, top);
        painter->Shape(top, CornerPoints, Mix(ground, black, 0.35f), turn);
        Walls(painter, -rim, -rim, BoardSide + rim * 2, 12, -TrayDepth * turn, 0, Mix(ground, white, 0.16f));
        Corners(-rim, -rim, BoardSide + rim * 2, 12, 0, NULL, top);
        painter->Shape(top, CornerPoints, tray, turn);
        painter->Outline(top, CornerPoints, 1, white, 0.16f * turn);
    }
    for (int i = 0; i < 4 && turn > 0; i++)
    {
        float low = EdgeOf(i / 2 * 3 + 3) - 4, high = low + 2;
        plutovg_point_t across[4] = { Project(0, low, 0), Project(BoardSide, low, 0), Project(BoardSide, high, 0),
                                      Project(0, high, 0) };
        plutovg_point_t down[4] = { Project(low, 0, 0), Project(high, 0, 0), Project(high, BoardSide, 0),
                                    Project(low, BoardSide, 0) };
        painter->Shape(i & 1 ? across : down, 4, white, 0.3f * turn);
    }
    for (int i = 0; i < 81; i++)
    {
        int cell = order[i];
        float x = EdgeOf(cell % 9), y = EdgeOf(cell / 9);
        Walls(painter, x, y, CellSide, Radius, 0, base, blocks[cell].Top);
        if (TopOf(blocks[cell]) > base + 0.05f)
            continue;
        Corners(x, y, CellSide, Radius, base, NULL, top);
        painter->Shape(top, CornerPoints, blocks[cell].Top);
    }
    for (int i = 0; i < 81 && turn > 0; i++)
    {
        int cell = order[i];
        float x = EdgeOf(cell % 9), y = EdgeOf(cell / 9), rise = TopOf(blocks[cell]) - base;
        if (rise <= 0.05f)
            continue;
        Corners(x, y, CellSide, Radius, base, NULL, both);
        Corners(x + rise * 0.62f, y + rise * 0.5f, CellSide, Radius, base, NULL, both + CornerPoints);
        painter->Shape(hull, Hull(both, CornerPoints * 2, hull), black, 0.3f * turn);
    }
    for (int i = 0; i < 81; i++)
    {
        int cell = order[i];
        float x = EdgeOf(cell % 9), y = EdgeOf(cell / 9), z = TopOf(blocks[cell]);
        if (z > base + 0.05f)
        {
            Walls(painter, x, y, CellSide, Radius, base, z, blocks[cell].Top);
            Corners(x, y, CellSide, Radius, z, NULL, top);
            painter->Shape(top, CornerPoints, blocks[cell].Top);
        }
        else
            Corners(x, y, CellSide, Radius, base, NULL, top);
        if (turn > 0)
            painter->Outline(top, CornerPoints, 1, white, 0.13f * turn);
        decorator->Decorate(painter, *this, cell, z);
    }
}

}
