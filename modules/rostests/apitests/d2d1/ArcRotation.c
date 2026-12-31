/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that a rotated arc segment stays on its ellipse
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <d2d1.h>
#include <math.h>

#define SAMPLES 16

static const D2D1_POINT_2F Center = { 40.0f, 30.0f };

static
D2D1_POINT_2F
OnEllipse(
    _In_ D2D1_SIZE_F Size,
    _In_ float Rotation,
    _In_ float Angle)
{
    float Cos = cosf(Rotation * 3.14159265f / 180.0f), Sin = sinf(Rotation * 3.14159265f / 180.0f);
    float X = Size.width * cosf(Angle * 3.14159265f / 180.0f), Y = Size.height * sinf(Angle * 3.14159265f / 180.0f);
    D2D1_POINT_2F Point = { Center.x + X * Cos - Y * Sin, Center.y + X * Sin + Y * Cos };

    return Point;
}

static
float
Distance(
    _In_ D2D1_SIZE_F Size,
    _In_ float Rotation,
    _In_ D2D1_POINT_2F Point)
{
    float Cos = cosf(Rotation * 3.14159265f / 180.0f), Sin = sinf(Rotation * 3.14159265f / 180.0f);
    float X = Point.x - Center.x, Y = Point.y - Center.y;
    float U = (X * Cos + Y * Sin) / Size.width, V = (Y * Cos - X * Sin) / Size.height;

    return sqrtf(U * U + V * V);
}

static
void
TestArc(
    _In_ ID2D1Factory *Factory,
    _In_ D2D1_SIZE_F Size,
    _In_ float Rotation,
    _In_ float Sweep)
{
    D2D1_ARC_SEGMENT Arc;
    ID2D1PathGeometry *Path;
    ID2D1GeometrySink *Sink;
    D2D1_POINT_2F Point, Tangent, Middle;
    float Length = 0.0f, Value;
    BOOL Contains;
    HRESULT Result;
    ULONG i;

    winetest_push_context("%.0f x %.0f, rotation %.0f, sweep %.0f", Size.width, Size.height, Rotation, Sweep);

    Arc.point = OnEllipse(Size, Rotation, 20.0f + Sweep);
    Arc.size = Size;
    Arc.rotationAngle = Rotation;
    Arc.sweepDirection = Sweep > 0.0f ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
    Arc.arcSize = fabsf(Sweep) > 180.0f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
    Middle = OnEllipse(Size, Rotation, 20.0f + Sweep / 2.0f);

    Result = ID2D1Factory_CreatePathGeometry(Factory, &Path);
    ok(Result == S_OK, "CreatePathGeometry gave %#lx\n", Result);
    Result = ID2D1PathGeometry_Open(Path, &Sink);
    ok(Result == S_OK, "Open gave %#lx\n", Result);
    ID2D1GeometrySink_BeginFigure(Sink, OnEllipse(Size, Rotation, 20.0f), D2D1_FIGURE_BEGIN_FILLED);
    ID2D1GeometrySink_AddArc(Sink, &Arc);
    ID2D1GeometrySink_EndFigure(Sink, D2D1_FIGURE_END_OPEN);
    Result = ID2D1GeometrySink_Close(Sink);
    ok(Result == S_OK, "Close gave %#lx\n", Result);
    ID2D1GeometrySink_Release(Sink);

    Result = ID2D1PathGeometry_ComputeLength(Path, NULL, 0.01f, &Length);
    ok(Result == S_OK, "ComputeLength gave %#lx\n", Result);
    if (Size.width == Size.height)
        ok(fabsf(Length - Size.width * fabsf(Sweep) * 3.14159265f / 180.0f) < 0.1f, "the arc is %f long\n", Length);
    for (i = 0; i <= SAMPLES; i++)
    {
        Result = ID2D1PathGeometry_ComputePointAtLength(Path, Length * i / SAMPLES, NULL, 0.01f, &Point, &Tangent);
        ok(Result == S_OK, "ComputePointAtLength gave %#lx\n", Result);
        Value = Distance(Size, Rotation, Point);
        ok(fabsf(Value - 1.0f) < 0.01f, "point %lu, %f %f, is at %f of the ellipse\n", i, Point.x, Point.y, Value);
    }
    Contains = FALSE;
    Result = ID2D1PathGeometry_StrokeContainsPoint(Path, Middle, 1.0f, NULL, NULL, 0.01f, &Contains);
    ok(Result == S_OK, "StrokeContainsPoint gave %#lx\n", Result);
    ok(Contains, "the middle of the arc is not on its stroke\n");
    ID2D1PathGeometry_Release(Path);

    winetest_pop_context();
}

START_TEST(ArcRotation)
{
    static const D2D1_SIZE_F Sizes[] = { { 8.0f, 8.0f }, { 24.0f, 9.0f }, { 9.0f, 24.0f } };
    static const float Rotations[] = { 0.0f, 30.0f, 90.0f, 135.0f, 180.0f, 270.0f, -45.0f };
    static const float Sweeps[] = { 90.0f, -90.0f, 160.0f, 250.0f, -250.0f };
    ID2D1Factory *Factory;
    HRESULT Result;
    ULONG i, j, k;

    Result = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    ok(Result == S_OK, "D2D1CreateFactory gave %#lx\n", Result);
    if (FAILED(Result))
        return;
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
        for (j = 0; j < ARRAYSIZE(Rotations); j++)
            for (k = 0; k < ARRAYSIZE(Sweeps); k++)
                TestArc(Factory, Sizes[i], Rotations[j], Sweeps[k]);
    ID2D1Factory_Release(Factory);
}
