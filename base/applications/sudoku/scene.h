/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The board seen in space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "painter.h"

namespace Sudoku
{

static const float BoardSide = 582, CellSide = 62;

static inline float EdgeOf(int index) { return index * 64.0f + index / 3 * 4.0f; }

struct View
{
    float Yaw;
    float Pitch;
    float Zoom;
    float Turn;
};

struct Block
{
    float Height;
    float Lift;
    Pixel Top;
};

class Scene;

class Decorator
{
public:
    virtual void Decorate(Painter *painter, const Scene &scene, int cell, float top) = 0;

protected:
    ~Decorator() {}
};

class Scene
{
public:
    static const int CornerPoints = 16;

    Scene();

    void Look(const View &view, const Box &area);
    plutovg_point_t Project(float x, float y, float z) const;
    void Paint(Painter *painter, const Block *blocks, Pixel tray, Pixel ground, Decorator *decorator);
    float TopOf(const Block &block) const;
    int CellAt(const Block *blocks, float x, float y) const;
    void Quad(int cell, const Block &block, plutovg_point_t *out) const;

private:
    void Corners(float x, float y, float side, float radius, float z, plutovg_point_t *flat,
                 plutovg_point_t *out) const;
    void Order(int *cells) const;
    int Hull(const plutovg_point_t *points, int count, plutovg_point_t *out) const;
    void Walls(Painter *painter, float x, float y, float side, float radius, float from, float to, Pixel color) const;

    View m_View;
    float m_CosYaw, m_SinYaw, m_CosPitch, m_SinPitch, m_Depth;
    float m_Scale, m_X, m_Y;
};

}
