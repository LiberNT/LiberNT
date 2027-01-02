/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the space that the 3D board of Sudoku is drawn in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "scene.h"
#include <apitest.h>
#include <math.h>

using namespace Sudoku;

static float
Side(const plutovg_point_t *Quad, bool Down)
{
    const plutovg_point_t &To = Quad[Down ? 3 : 1];

    return (float)sqrt((To.x - Quad[0].x) * (To.x - Quad[0].x) + (To.y - Quad[0].y) * (To.y - Quad[0].y));
}

START_TEST(space)
{
    Scene Space;
    Block Blocks[81] = {};
    Box Area = MakeBox(12, 12, 582, 582);
    View Eye = { 0, 90, 1, 0 };
    plutovg_point_t Quad[4];

    Space.Look(Eye, Area);
    for (int i = 0; i < 81; i++)
    {
        Blocks[i].Height = (float)(i % 10);
        Space.Quad(i, Blocks[i], Quad);
        ok(fabs(Quad[0].x - 12 - EdgeOf(i % 9)) < 0.01 && fabs(Quad[0].y - 12 - EdgeOf(i / 9)) < 0.01 &&
           fabs(Quad[2].x - Quad[0].x - 62) < 0.01 && fabs(Quad[2].y - Quad[0].y - 62) < 0.01,
           "The flat cell %d is at %f, %f\n", i, Quad[0].x, Quad[0].y);
        ok_int(Space.CellAt(Blocks, (float)(Quad[0].x + Quad[2].x) / 2, (float)(Quad[0].y + Quad[2].y) / 2), i);
    }

    Eye.Turn = 1;
    for (int Yaw = -80; Yaw <= 80; Yaw += 16)
    {
        for (int Pitch = 28; Pitch <= 80; Pitch += 13)
        {
            Eye.Yaw = (float)Yaw;
            Eye.Pitch = (float)Pitch;
            Space.Look(Eye, Area);
            for (int Full = 0; Full < 2; Full++)
            {
                for (int i = 0; i < 81; i++)
                    Blocks[i].Height = Full ? 9.0f : 0.0f;
                for (int i = 0; i < 81; i++)
                {
                    int Found;
                    Space.Quad(i, Blocks[i], Quad);
                    for (int k = 0; k < 4; k++)
                    {
                        ok(Quad[k].x >= Area.Left - 0.5 && Quad[k].y >= Area.Top - 0.5 &&
                           Quad[k].x <= Area.Right + 0.5 && Quad[k].y <= Area.Bottom + 0.5,
                           "Yaw %d, pitch %d: cell %d leaves the area at %f, %f\n", Yaw, Pitch, i, Quad[k].x,
                           Quad[k].y);
                    }
                    Found = Space.CellAt(Blocks, (float)(Quad[0].x + Quad[2].x) / 2,
                                         (float)(Quad[0].y + Quad[2].y) / 2);
                    ok(Found == i, "Yaw %d, pitch %d, full %d: cell %d is found as %d\n", Yaw, Pitch, Full, i, Found);
                }
            }
        }
    }
    ok_int(Space.CellAt(Blocks, 13, 13), -1);

    Eye.Yaw = 0;
    Eye.Pitch = 45;
    Space.Look(Eye, Area);
    Blocks[4].Height = Blocks[76].Height = 0;
    Space.Quad(4, Blocks[4], Quad);
    float Far = Side(Quad, false);
    Space.Quad(76, Blocks[76], Quad);
    ok(Side(Quad, false) > Far * 1.1f, "The near cell is %f wide, the far one %f\n", Side(Quad, false), Far);
    ok(Side(Quad, true) < Side(Quad, false), "The board is not tilted\n");
    double Low = Quad[0].y;
    Blocks[76].Height = 9;
    Space.Quad(76, Blocks[76], Quad);
    ok(Quad[0].y < Low - 5, "A 9 is as low as an empty cell, %f and %f\n", Quad[0].y, Low);

    Eye.Zoom = 1.5f;
    Space.Quad(40, Blocks[40], Quad);
    float Small = Side(Quad, false);
    Space.Look(Eye, Area);
    Space.Quad(40, Blocks[40], Quad);
    ok(fabsf(Side(Quad, false) / Small - 1.5f) < 0.01f, "The zoom is %f\n", Side(Quad, false) / Small);
}
