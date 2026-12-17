/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the outlines, lengths and bounds of the simple geometries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d2d1_1.h>
#include <math.h>

#define MAX_POINTS 32

typedef struct
{
    float Length;
    float X, Y;
    float DirectionX, DirectionY;
} PATH_POINT;

typedef struct
{
    const char *Name;
    enum { ShapeRounded, ShapeRectangle, ShapeEllipse } Kind;
    float Arguments[6];
    BOOL Transformed;
    float Length;
    float Area;
    D2D1_RECT_F Bounds;
    const char *Segments;
    D2D1_POINT_2F Points[MAX_POINTS];
    PATH_POINT Path[7];
} SHAPE;

/* Seen on Windows 11. B begins a figure, L adds a line and Z the three points of a curve. Empty lines are left out. */
static const SHAPE Shapes[] =
{
    {
        "round0", ShapeRounded, { 0, 0, 100, 40, 8, 8 }, FALSE, 266.27f, 3945.1f, { 0, 0, 100, 40 },
        "BZLZLZLZ",
        {
            { 0, 8 }, { 0, 3.582f }, { 3.582f, 0 }, { 8, 0 }, { 92, 0 }, { 96.418f, 0 }, { 100, 3.582f }, { 100, 8 },
            { 100, 32 }, { 100, 36.418f }, { 96.418f, 40 }, { 92, 40 }, { 8, 40 }, { 3.582f, 40 }, { 0, 36.418f },
            { 0, 32 },
        },
        {
            { -5, 0, 8, 0, -1 },
            { 0, 0, 8, 0, -1 },
            { 1, 0.06f, 7, 0.12f, -0.99f },
            { 10, 5.48f, 0.41f, 0.95f, -0.32f },
            { 55.5f, 50.93f, 0, 1, 0 },
            { 100, 95.33f, 0.72f, 0.91f, 0.42f },
            { 1000, 0, 8, 0, -1 },
        }
    },
    {
        "round0 m", ShapeRounded, { 0, 0, 100, 40, 8, 8 }, TRUE, 606.94f, 23670.7f, { 5, 7, 205, 127 },
        "BZLZLZLZ",
        {
            { 5, 31 }, { 5, 17.745f }, { 12.163f, 7 }, { 21, 7 }, { 189, 7 }, { 197.837f, 7 }, { 205, 17.745f },
            { 205, 31 }, { 205, 103 }, { 205, 116.255f }, { 197.837f, 127 }, { 189, 127 }, { 21, 127 },
            { 12.163f, 127 }, { 5, 116.255f }, { 5, 103 },
        },
        {
            { -5, 5, 31, 0, -1 },
            { 0, 5, 31, 0, -1 },
            { 1, 5.01f, 30, 0.03f, -1 },
            { 10, 6.41f, 21.14f, 0.29f, -0.96f },
            { 55.5f, 44.76f, 7, 1, 0 },
            { 100, 89.26f, 7, 1, 0 },
            { 1000, 5, 31, 0, -1 },
        }
    },
    {
        "round1", ShapeRounded, { 0, 0, 100, 40, 8, 12 }, FALSE, 263.47f, 3917.7f, { 0, 0, 100, 40 },
        "BZLZLZLZ",
        {
            { 0, 12 }, { 0, 5.373f }, { 3.582f, 0 }, { 8, 0 }, { 92, 0 }, { 96.418f, 0 }, { 100, 5.373f },
            { 100, 12 }, { 100, 28 }, { 100, 34.627f }, { 96.418f, 40 }, { 92, 40 }, { 8, 40 }, { 3.582f, 40 },
            { 0, 34.627f }, { 0, 28 },
        },
        {
            { -5, 0, 12, 0, -1 },
            { 0, 0, 12, 0, -1 },
            { 1, 0.03f, 11, 0.05f, -1 },
            { 10, 2.98f, 2.65f, 0.64f, -0.77f },
            { 55.5f, 47.63f, 0, 1, 0 },
            { 100, 92.13f, 0, 1, 0.02f },
            { 1000, 0, 12, 0, -1 },
        }
    },
    {
        "round2", ShapeRounded, { 0, 40, 100, 0, 8, 8 }, FALSE, 266.27f, 3945.1f, { 0, 0, 100, 40 },
        "BZLZLZLZ",
        {
            { 0, 8 }, { 0, 3.582f }, { 3.582f, 0 }, { 8, 0 }, { 92, 0 }, { 96.418f, 0 }, { 100, 3.582f }, { 100, 8 },
            { 100, 32 }, { 100, 36.418f }, { 96.418f, 40 }, { 92, 40 }, { 8, 40 }, { 3.582f, 40 }, { 0, 36.418f },
            { 0, 32 },
        },
        {
            { -5, 0, 8, 0, -1 },
            { 0, 0, 8, 0, -1 },
            { 1, 0.06f, 7, 0.12f, -0.99f },
            { 10, 5.48f, 0.41f, 0.95f, -0.32f },
            { 55.5f, 50.93f, 0, 1, 0 },
            { 100, 95.33f, 0.72f, 0.91f, 0.42f },
            { 1000, 0, 8, 0, -1 },
        }
    },
    {
        "round3", ShapeRounded, { 100, 0, 0, 40, 8, 8 }, FALSE, 266.27f, 3945.1f, { 0, 0, 100, 40 },
        "BZLZLZLZ",
        {
            { 0, 8 }, { 0, 3.582f }, { 3.582f, 0 }, { 8, 0 }, { 92, 0 }, { 96.418f, 0 }, { 100, 3.582f }, { 100, 8 },
            { 100, 32 }, { 100, 36.418f }, { 96.418f, 40 }, { 92, 40 }, { 8, 40 }, { 3.582f, 40 }, { 0, 36.418f },
            { 0, 32 },
        },
        {
            { -5, 0, 8, 0, -1 },
            { 0, 0, 8, 0, -1 },
            { 1, 0.06f, 7, 0.12f, -0.99f },
            { 10, 5.48f, 0.41f, 0.95f, -0.32f },
            { 55.5f, 50.93f, 0, 1, 0 },
            { 100, 95.33f, 0.72f, 0.91f, 0.42f },
            { 1000, 0, 8, 0, -1 },
        }
    },
    {
        "round4", ShapeRounded, { 0, 0, 100, 40, 80, 80 }, FALSE, 230.16f, 3142.4f, { 0, 0, 100, 40 },
        "BZZZZ",
        {
            { 0, 20 }, { 0, 8.954f }, { 22.386f, 0 }, { 50, 0 }, { 77.614f, 0 }, { 100, 8.954f }, { 100, 20 },
            { 100, 31.046f }, { 77.614f, 40 }, { 50, 40 }, { 22.386f, 40 }, { 0, 31.046f }, { 0, 20 },
        },
        {
            { -5, 0, 20, 0, -1 },
            { 0, 0, 20, 0, -1 },
            { 1, 0.06f, 19, 0.12f, -0.99f },
            { 10, 4.69f, 11.53f, 0.76f, -0.65f },
            { 55.5f, 47.96f, 0.02f, 1, -0.02f },
            { 100, 91.14f, 8.63f, 0.87f, 0.5f },
            { 1000, 0, 20, 0, -1 },
        }
    },
    {
        "round5", ShapeRounded, { 0, 0, 100, 40, 80, 5 }, FALSE, 263.21f, 3785.6f, { 0, 0, 100, 40 },
        "BZZLZZ",
        {
            { 0, 5 }, { 0, 2.239f }, { 22.386f, 0 }, { 50, 0 }, { 77.614f, 0 }, { 100, 2.239f }, { 100, 5 },
            { 100, 35 }, { 100, 37.761f }, { 77.614f, 40 }, { 50, 40 }, { 22.386f, 40 }, { 0, 37.761f }, { 0, 35 },
        },
        {
            { -5, 0, 5, 0, -1 },
            { 0, 0, 5, 0, -1 },
            { 1, 0.58f, 4.24f, 0.84f, -0.55f },
            { 10, 9.28f, 2.1f, 0.99f, -0.14f },
            { 55.5f, 54.7f, 0.02f, 1, 0.01f },
            { 100, 98.89f, 3.95f, 0.91f, 0.42f },
            { 1000, 0, 5, 0, -1 },
        }
    },
    {
        "round6", ShapeRounded, { 0, 0, 100, 40, 0, 0 }, FALSE, 280, 4000, { 0, 0, 100, 40 },
        "BZLZLZLZ",
        {
            { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 100, 0 }, { 100, 0 }, { 100, 0 }, { 100, 0 }, { 100, 40 },
            { 100, 40 }, { 100, 40 }, { 100, 40 }, { 0, 40 }, { 0, 40 }, { 0, 40 }, { 0, 40 },
        },
        {
            { -5, 0, 0, 1, 0 },
            { 0, 0, 0, 1, 0 },
            { 1, 1, 0, 1, 0 },
            { 10, 10, 0, 1, 0 },
            { 55.5f, 55.5f, 0, 1, 0 },
            { 100, 100, 0, 0, 1 },
            { 1000, 0, 0, 0, -1 },
        }
    },
    {
        "round7", ShapeRounded, { 0, 0, 100, 40, 8, 0 }, FALSE, 280, 4000, { 0, 0, 100, 40 },
        "BZLZLZLZ",
        {
            { 0, 0 }, { 0, 0 }, { 3.582f, 0 }, { 8, 0 }, { 92, 0 }, { 96.418f, 0 }, { 100, 0 }, { 100, 0 },
            { 100, 40 }, { 100, 40 }, { 96.418f, 40 }, { 92, 40 }, { 8, 40 }, { 3.582f, 40 }, { 0, 40 }, { 0, 40 },
        },
        {
            { -5, 0, 0, 1, 0 },
            { 0, 0, 0, 1, 0 },
            { 1, 1, 0, 1, 0 },
            { 10, 10, 0, 1, 0 },
            { 55.5f, 55.5f, 0, 1, 0 },
            { 100, 100, 0, 0, 1 },
            { 1000, 0, 0, 0, -1 },
        }
    },
    {
        "round8", ShapeRounded, { 10, 20, 50, 90, 20, 35 }, FALSE, 176.04f, 2199.7f, { 10, 20, 50, 90 },
        "BZZZZ",
        {
            { 10, 55 }, { 10, 35.67f }, { 18.954f, 20 }, { 30, 20 }, { 41.046f, 20 }, { 50, 35.67f }, { 50, 55 },
            { 50, 74.33f }, { 41.046f, 90 }, { 30, 90 }, { 18.954f, 90 }, { 10, 74.33f }, { 10, 55 },
        },
        {
            { -5, 10, 55, 0, -1 },
            { 0, 10, 55, 0, -1 },
            { 1, 10.01f, 54, 0.02f, -1 },
            { 10, 10.82f, 45.05f, 0.17f, -0.99f },
            { 55.5f, 40.1f, 24.79f, 0.7f, 0.72f },
            { 100, 48.81f, 66.9f, -0.2f, 0.98f },
            { 1000, 10, 55, 0, -1 },
        }
    },
    {
        "rect0", ShapeRectangle, { 10, 20, 50, 90 }, FALSE, 220, 2800, { 10, 20, 50, 90 },
        "BLLL",
        {
            { 10, 20 }, { 50, 20 }, { 50, 90 }, { 10, 90 },
        },
        {
            { -5, 10, 20, 1, 0 },
            { 0, 10, 20, 1, 0 },
            { 1, 11, 20, 1, 0 },
            { 10, 20, 20, 1, 0 },
            { 55.5f, 50, 35.5f, 0, 1 },
            { 100, 50, 80, 0, 1 },
            { 1000, 10, 20, 0, -1 },
        }
    },
    {
        "rect0 m", ShapeRectangle, { 10, 20, 50, 90 }, TRUE, 580, 16800, { 25, 67, 105, 277 },
        "BLLL",
        {
            { 25, 67 }, { 105, 67 }, { 105, 277 }, { 25, 277 },
        },
        {
            { -5, 25, 67, 1, 0 },
            { 0, 25, 67, 1, 0 },
            { 1, 26, 67, 1, 0 },
            { 10, 35, 67, 1, 0 },
            { 55.5f, 80.5f, 67, 1, 0 },
            { 100, 105, 87, 0, 1 },
            { 1000, 25, 67, 0, -1 },
        }
    },
    {
        "rect1", ShapeRectangle, { 50, 20, 10, 90 }, FALSE, 220, 2800, { 10, 20, 50, 90 },
        "BLLL",
        {
            { 10, 20 }, { 50, 20 }, { 50, 90 }, { 10, 90 },
        },
        {
            { -5, 10, 20, 1, 0 },
            { 0, 10, 20, 1, 0 },
            { 1, 11, 20, 1, 0 },
            { 10, 20, 20, 1, 0 },
            { 55.5f, 50, 35.5f, 0, 1 },
            { 100, 50, 80, 0, 1 },
            { 1000, 10, 20, 0, -1 },
        }
    },
    {
        "rect2", ShapeRectangle, { 10, 90, 50, 20 }, FALSE, 220, 2800, { 10, 20, 50, 90 },
        "BLLL",
        {
            { 10, 20 }, { 50, 20 }, { 50, 90 }, { 10, 90 },
        },
        {
            { -5, 10, 20, 1, 0 },
            { 0, 10, 20, 1, 0 },
            { 1, 11, 20, 1, 0 },
            { 10, 20, 20, 1, 0 },
            { 55.5f, 50, 35.5f, 0, 1 },
            { 100, 50, 80, 0, 1 },
            { 1000, 10, 20, 0, -1 },
        }
    },
    {
        "ellipse0", ShapeEllipse, { 50, 50, 40, 20 }, FALSE, 193.8f, 2513.9f, { 10, 30, 90, 70 },
        "BZZZZ",
        {
            { 10, 50 }, { 10, 38.954f }, { 27.909f, 30 }, { 50, 30 }, { 72.091f, 30 }, { 90, 38.954f }, { 90, 50 },
            { 90, 61.046f }, { 72.091f, 70 }, { 50, 70 }, { 27.909f, 70 }, { 10, 61.046f }, { 10, 50 },
        },
        {
            { -5, 10, 50, 0, -1 },
            { 0, 10, 50, 0, -1 },
            { 1, 10.05f, 49, 0.1f, -1 },
            { 10, 14.11f, 41.16f, 0.7f, -0.71f },
            { 55.5f, 57.04f, 30.31f, 1, 0.09f },
            { 100, 89.54f, 53.06f, -0.29f, 0.96f },
            { 1000, 10, 50, 0, -1 },
        }
    },
    {
        "ellipse3", ShapeEllipse, { 50, 50, -40, 20 }, FALSE, 193.8f, 2513.9f, { 10, 30, 90, 70 },
        "BZZZZ",
        {
            { 10, 50 }, { 10, 38.954f }, { 27.909f, 30 }, { 50, 30 }, { 72.091f, 30 }, { 90, 38.954f }, { 90, 50 },
            { 90, 61.046f }, { 72.091f, 70 }, { 50, 70 }, { 27.909f, 70 }, { 10, 61.046f }, { 10, 50 },
        },
        {
            { -5, 10, 50, 0, -1 },
            { 0, 10, 50, 0, -1 },
            { 1, 10.05f, 49, 0.1f, -1 },
            { 10, 14.11f, 41.16f, 0.7f, -0.71f },
            { 55.5f, 57.04f, 30.31f, 1, 0.09f },
            { 100, 89.54f, 53.06f, -0.29f, 0.96f },
            { 1000, 10, 50, 0, -1 },
        }
    },
};

typedef struct
{
    ID2D1SimplifiedGeometrySink Sink;
    char Segments[MAX_POINTS + 1];
    D2D1_POINT_2F Points[MAX_POINTS + 3];
    UINT SegmentCount, PointCount;
    UINT Ended;
    D2D1_FIGURE_END End;
    D2D1_FILL_MODE FillMode;
} RECORDER;

static HRESULT STDMETHODCALLTYPE Recorder_QueryInterface(ID2D1SimplifiedGeometrySink *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Recorder_AddRef(ID2D1SimplifiedGeometrySink *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Recorder_Release(ID2D1SimplifiedGeometrySink *This)
{
    return 1;
}

static void STDMETHODCALLTYPE Recorder_SetFillMode(ID2D1SimplifiedGeometrySink *This, D2D1_FILL_MODE Mode)
{
    ((RECORDER *)This)->FillMode = Mode;
}

static void STDMETHODCALLTYPE Recorder_SetSegmentFlags(ID2D1SimplifiedGeometrySink *This, D2D1_PATH_SEGMENT Flags)
{
}

static void Record(ID2D1SimplifiedGeometrySink *This, char Segment, const D2D1_POINT_2F *Points, UINT Count)
{
    RECORDER *Recorder = (RECORDER *)This;

    if (Segment == 'L' && Recorder->PointCount && fabsf(Recorder->Points[Recorder->PointCount - 1].x - Points->x) < 1e-3f &&
        fabsf(Recorder->Points[Recorder->PointCount - 1].y - Points->y) < 1e-3f)
    {
        return;
    }
    if (Recorder->PointCount + Count > MAX_POINTS || Recorder->SegmentCount == MAX_POINTS)
        return;
    Recorder->Segments[Recorder->SegmentCount++] = Segment;
    memcpy(&Recorder->Points[Recorder->PointCount], Points, Count * sizeof(*Points));
    Recorder->PointCount += Count;
}

static void STDMETHODCALLTYPE Recorder_BeginFigure(ID2D1SimplifiedGeometrySink *This, D2D1_POINT_2F Point, D2D1_FIGURE_BEGIN Begin)
{
    Record(This, 'B', &Point, 1);
}

static void STDMETHODCALLTYPE Recorder_AddLines(ID2D1SimplifiedGeometrySink *This, const D2D1_POINT_2F *Points, UINT32 Count)
{
    while (Count--)
        Record(This, 'L', Points++, 1);
}

static void STDMETHODCALLTYPE Recorder_AddBeziers(ID2D1SimplifiedGeometrySink *This, const D2D1_BEZIER_SEGMENT *Curves, UINT32 Count)
{
    while (Count--)
        Record(This, 'Z', &(Curves++)->point1, 3);
}

static void STDMETHODCALLTYPE Recorder_EndFigure(ID2D1SimplifiedGeometrySink *This, D2D1_FIGURE_END End)
{
    ((RECORDER *)This)->Ended++;
    ((RECORDER *)This)->End = End;
}

static HRESULT STDMETHODCALLTYPE Recorder_Close(ID2D1SimplifiedGeometrySink *This)
{
    return S_OK;
}

static ID2D1SimplifiedGeometrySinkVtbl RecorderVtbl =
{
    Recorder_QueryInterface, Recorder_AddRef, Recorder_Release, Recorder_SetFillMode, Recorder_SetSegmentFlags,
    Recorder_BeginFigure, Recorder_AddLines, Recorder_AddBeziers, Recorder_EndFigure, Recorder_Close
};

static BOOL Near(float Value, float Expected, float Tolerance)
{
    return fabsf(Value - Expected) <= Tolerance;
}

static void CheckMeasures(const SHAPE *Shape, ID2D1Geometry *Geometry, const D2D1_MATRIX_3X2_F *Matrix, float Tolerance)
{
    D2D1_POINT_2F Point, Direction;
    D2D1_RECT_F Bounds;
    float Value;
    HRESULT hr;
    UINT i;

    Value = -1;
    hr = ID2D1Geometry_ComputeLength(Geometry, Matrix, 0.001f, &Value);
    ok(hr == S_OK && Near(Value, Shape->Length, Tolerance), "%s: got 0x%08lx, length %f\n", Shape->Name, hr, Value);
    Value = -1;
    hr = ID2D1Geometry_ComputeArea(Geometry, Matrix, 0.001f, &Value);
    ok(hr == S_OK && Near(Value, Shape->Area, Shape->Area * 1e-4f), "%s: got 0x%08lx, area %f\n", Shape->Name, hr, Value);
    hr = ID2D1Geometry_GetBounds(Geometry, Matrix, &Bounds);
    ok(hr == S_OK && Near(Bounds.left, Shape->Bounds.left, 1e-3f) && Near(Bounds.top, Shape->Bounds.top, 1e-3f) &&
       Near(Bounds.right, Shape->Bounds.right, 1e-3f) && Near(Bounds.bottom, Shape->Bounds.bottom, 1e-3f),
       "%s: got 0x%08lx, bounds %f,%f-%f,%f\n", Shape->Name, hr, Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);
    for (i = 0; i < ARRAYSIZE(Shape->Path); i++)
    {
        const PATH_POINT *Expected = &Shape->Path[i];

        hr = ID2D1Geometry_ComputePointAtLength(Geometry, Expected->Length, Matrix, 0.001f, &Point, &Direction);
        ok(hr == S_OK && Near(Point.x, Expected->X, 0.03f) && Near(Point.y, Expected->Y, 0.03f), "%s at %f: got 0x%08lx, %f,%f\n",
           Shape->Name, Expected->Length, hr, Point.x, Point.y);
        /* Either side of a corner will do */
        ok(Near(sqrtf(Direction.x * Direction.x + Direction.y * Direction.y), 1, 1e-3f), "%s at %f: got direction %f,%f\n",
           Shape->Name, Expected->Length, Direction.x, Direction.y);
        if (Shape->Kind == ShapeEllipse || (Expected->Length != 100 && Expected->Length != 1000))
        {
            ok(Near(Direction.x, Expected->DirectionX, 0.02f) && Near(Direction.y, Expected->DirectionY, 0.02f),
               "%s at %f: got direction %f,%f\n", Shape->Name, Expected->Length, Direction.x, Direction.y);
        }
    }
}

static void CheckSegments(const SHAPE *Shape, ID2D1Geometry *Geometry, const D2D1_MATRIX_3X2_F *Matrix)
{
    RECORDER Recorder = { { &RecorderVtbl } };
    HRESULT hr;
    UINT i;

    Recorder.FillMode = D2D1_FILL_MODE_WINDING;
    hr = ID2D1Geometry_Simplify(Geometry, D2D1_GEOMETRY_SIMPLIFICATION_OPTION_CUBICS_AND_LINES, Matrix, 0.25f, &Recorder.Sink);
    ok(hr == S_OK, "%s: got 0x%08lx\n", Shape->Name, hr);
    ok(!strcmp(Recorder.Segments, Shape->Segments), "%s: got %s\n", Shape->Name, Recorder.Segments);
    for (i = 0; i < Recorder.PointCount; i++)
    {
        ok(Near(Recorder.Points[i].x, Shape->Points[i].x, 2e-3f) && Near(Recorder.Points[i].y, Shape->Points[i].y, 2e-3f),
           "%s, point %u: got %f,%f\n", Shape->Name, i, Recorder.Points[i].x, Recorder.Points[i].y);
    }
    ok(Recorder.Ended == 1 && Recorder.End == D2D1_FIGURE_END_CLOSED, "%s: %u figures, end %d\n", Shape->Name, Recorder.Ended,
       Recorder.End);
    ok(Recorder.FillMode == D2D1_FILL_MODE_ALTERNATE, "%s: got fill mode %d\n", Shape->Name, Recorder.FillMode);
}

/* The outline has the same shape, whatever it starts with */
static void CheckOutline(const SHAPE *Shape, ID2D1Factory *Factory, ID2D1Geometry *Geometry, const D2D1_MATRIX_3X2_F *Matrix)
{
    ID2D1PathGeometry *Path;
    ID2D1GeometrySink *Sink;
    float Length = -1, Area = -1;
    UINT32 Figures = 0;
    HRESULT hr;

    ID2D1Factory_CreatePathGeometry(Factory, &Path);
    ID2D1PathGeometry_Open(Path, &Sink);
    hr = ID2D1Geometry_Outline(Geometry, Matrix, 0.001f, (ID2D1SimplifiedGeometrySink *)Sink);
    ok(hr == S_OK, "%s: got 0x%08lx\n", Shape->Name, hr);
    hr = ID2D1GeometrySink_Close(Sink);
    ok(hr == S_OK, "%s: got 0x%08lx\n", Shape->Name, hr);
    ID2D1GeometrySink_Release(Sink);
    ID2D1PathGeometry_GetFigureCount(Path, &Figures);
    ok(Figures == 1, "%s: the outline has %u figures\n", Shape->Name, Figures);
    ID2D1PathGeometry_ComputeLength(Path, NULL, 0.001f, &Length);
    ok(Near(Length, Shape->Length, 0.06f), "%s: the outline has the length %f\n", Shape->Name, Length);
    ID2D1PathGeometry_ComputeArea(Path, NULL, 0.001f, &Area);
    ok(Near(Area, Shape->Area, Shape->Area * 1e-4f), "%s: the outline has the area %f\n", Shape->Name, Area);
    ID2D1PathGeometry_Release(Path);
}

static void Test_CrossedPath(ID2D1Factory *Factory)
{
    static const D2D1_POINT_2F Start = { 20, 0 }, Rest[] = { { 60, 100 }, { 100, 40 }, { 0, 40 }, { 80, 100 } };
    ID2D1PathGeometry *Path, *Result;
    ID2D1GeometrySink *Sink;
    float Length, Area;
    UINT32 Figures;
    HRESULT hr;
    UINT i;

    for (i = 0; i < 2; i++)
    {
        ID2D1Factory_CreatePathGeometry(Factory, &Path);
        ID2D1PathGeometry_Open(Path, &Sink);
        ID2D1GeometrySink_SetFillMode(Sink, i ? D2D1_FILL_MODE_WINDING : D2D1_FILL_MODE_ALTERNATE);
        ID2D1GeometrySink_BeginFigure(Sink, Start, D2D1_FIGURE_BEGIN_FILLED);
        ID2D1GeometrySink_AddLines(Sink, Rest, ARRAYSIZE(Rest));
        ID2D1GeometrySink_EndFigure(Sink, D2D1_FIGURE_END_CLOSED);
        ID2D1GeometrySink_Close(Sink);
        ID2D1GeometrySink_Release(Sink);
        hr = ID2D1PathGeometry_ComputeLength(Path, NULL, 0.001f, &Length);
        ok(hr == S_OK && Near(Length, 496.43f, 0.02f), "got 0x%08lx, length %f\n", hr, Length);
        hr = ID2D1PathGeometry_ComputeArea(Path, NULL, 0.001f, &Area);
        ok(hr == S_OK && Near(Area, i ? 2832.2f : 2264.4f, 0.3f), "got 0x%08lx, area %f\n", hr, Area);

        ID2D1Factory_CreatePathGeometry(Factory, &Result);
        ID2D1PathGeometry_Open(Result, &Sink);
        hr = ID2D1PathGeometry_Outline(Path, NULL, 0.001f, (ID2D1SimplifiedGeometrySink *)Sink);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        ID2D1GeometrySink_Close(Sink);
        ID2D1GeometrySink_Release(Sink);
        ID2D1PathGeometry_GetFigureCount(Result, &Figures);
        ok(Figures == (i ? 1 : 5), "fill mode %u: got %u figures\n", i, Figures);
        ID2D1PathGeometry_ComputeArea(Result, NULL, 0.001f, &Area);
        ok(Near(Area, i ? 2832.2f : 2264.4f, 0.3f), "fill mode %u: the outline has the area %f\n", i, Area);
        ID2D1PathGeometry_Release(Result);
        ID2D1PathGeometry_Release(Path);
    }
}

START_TEST(ShapeGeometry)
{
    static const D2D1_MATRIX_3X2_F Matrix = { { { 2, 0, 0, 3, 5, 7 } } };
    ID2D1Factory *Factory;
    HRESULT hr;
    UINT i;

    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(Shapes); i++)
    {
        const D2D1_MATRIX_3X2_F *Transform = Shapes[i].Transformed ? &Matrix : NULL;
        ID2D1TransformedGeometry *Moved;
        ID2D1Geometry *Geometry = NULL;

        if (Shapes[i].Kind == ShapeRounded)
            ID2D1Factory_CreateRoundedRectangleGeometry(Factory, (const D2D1_ROUNDED_RECT *)Shapes[i].Arguments, (ID2D1RoundedRectangleGeometry **)&Geometry);
        else if (Shapes[i].Kind == ShapeRectangle)
            ID2D1Factory_CreateRectangleGeometry(Factory, (const D2D1_RECT_F *)Shapes[i].Arguments, (ID2D1RectangleGeometry **)&Geometry);
        else
            ID2D1Factory_CreateEllipseGeometry(Factory, (const D2D1_ELLIPSE *)Shapes[i].Arguments, (ID2D1EllipseGeometry **)&Geometry);
        CheckMeasures(&Shapes[i], Geometry, Transform, 0.02f);
        CheckSegments(&Shapes[i], Geometry, Transform);
        CheckOutline(&Shapes[i], Factory, Geometry, Transform);
        if (Transform)
        {
            ID2D1Factory_CreateTransformedGeometry(Factory, Geometry, Transform, &Moved);
            CheckMeasures(&Shapes[i], (ID2D1Geometry *)Moved, NULL, 0.02f);
            CheckSegments(&Shapes[i], (ID2D1Geometry *)Moved, NULL);
            CheckOutline(&Shapes[i], Factory, (ID2D1Geometry *)Moved, NULL);
            ID2D1TransformedGeometry_Release(Moved);
        }
        ID2D1Geometry_Release(Geometry);
    }
    Test_CrossedPath(Factory);
    ID2D1Factory_Release(Factory);
}
