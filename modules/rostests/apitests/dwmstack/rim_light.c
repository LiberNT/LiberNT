/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the light the compositor draws along the edges of a glass window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/material.h"

static float Light(float X, float Y, float Radius, const float *Edges)
{
    return DwmMaterialRimLight(X, Y, 2000.0f, 96.0f, Radius, Edges);
}

START_TEST(rim_light)
{
    static const float TopOnly[4] = { 0.0f, 1.0f, 0.0f, 0.0f };
    static const float All[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const float None[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float Previous = 1000.0f, Value, Inner;
    int X, Y;

    for (X = 0; X < 1980; X++)
    {
        Value = Light(X + 0.5f, 0.5f, 0.0f, TopOnly);
        if (Value <= 0.0f || Value > Previous)
            break;
        Previous = Value;
        for (Y = 1; Y < 96; Y++)
        {
            Inner = Light(X + 0.5f, Y + 0.5f, 0.0f, TopOnly);
            if (Inner < 0.0f || Inner > Value * 0.25f || (Y >= DWM_MATERIAL_RIM_REACH && Inner != 0.0f))
                break;
        }
        if (Y != 96)
            break;
    }
    ok(X == 1980, "column %d row %d: the top edge is not one line that only fades from left to right\n", X, Y);
    Value = Light(0.5f, 0.5f, 0.0f, TopOnly);
    ok(Value > 60.0f && Value <= DWM_MATERIAL_RIM_LIGHT, "the lit end of the edge has %f\n", Value);
    Value = Light(1999.5f, 0.5f, 0.0f, TopOnly);
    ok(Value > 4.0f && Value < 12.0f, "the far end of the edge has %f\n", Value);

    ok(Light(0.5f, 48.5f, 0.0f, TopOnly) == 0.0f, "a side on the screen border is lit\n");
    ok(Light(1999.5f, 48.5f, 0.0f, TopOnly) == 0.0f, "a side on the screen border is lit\n");
    ok(Light(1000.5f, 95.5f, 0.0f, TopOnly) == 0.0f, "a side on the screen border is lit\n");
    ok(Light(0.5f, 0.5f, 0.0f, None) == 0.0f, "a window that fills the screen is lit\n");

    Value = Light(40.5f, 0.5f, 0.0f, All);
    Inner = Light(1959.5f, 95.5f, 0.0f, All);
    ok(Value > Inner && Inner > Value * 0.5f, "top left %f, bottom right %f\n", Value, Inner);
    ok(Light(1959.5f, 0.5f, 0.0f, All) < Inner * 0.3f, "the top right is lit: %f\n", Light(1959.5f, 0.5f, 0.0f, All));
    ok(Light(40.5f, 95.5f, 0.0f, All) < Inner * 0.3f, "the bottom left is lit: %f\n", Light(40.5f, 95.5f, 0.0f, All));
    ok(Light(0.5f, 10.5f, 0.0f, All) > Light(0.5f, 85.5f, 0.0f, All), "the left side does not fade downwards\n");
    ok(Light(1999.5f, 85.5f, 0.0f, All) > Light(1999.5f, 10.5f, 0.0f, All), "the right side does not fade upwards\n");

    ok(Light(0.5f, 0.5f, 8.0f, All) == 0.0f, "the cut corner is lit\n");
    ok(Light(2.8f, 2.8f, 8.0f, All) > 30.0f, "the round corner has %f\n", Light(2.8f, 2.8f, 8.0f, All));
}
