/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the display lists that wglUseFontOutlines builds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <GL/gl.h>
#include <math.h>
#include <wine/test.h>

#define LIST         1000
#define VALUES       11
#define VIEW         4000
#define BUFFER_SIZE  1000000
#define TOLERANCE    0.002
#define SLANT_X      0.37
#define SLANT_Y      0.23

typedef struct _CORNER
{
    double X, Y, Z;
    double NormalX, NormalY, NormalZ;
} CORNER;

typedef struct _SHAPE
{
    ULONG FrontCount, BackCount, SideCount, LineCount;
    double FrontArea, BackArea, SideArea, Volume;
    ULONG WrongNormals, SharpCorners, Unexpected;
    double FrontLines, BackLines, DepthLines;
} SHAPE;

static float Buffer[BUFFER_SIZE];
static CORNER SideCorners[20000];
static ULONG SideCornerCount;
static GLint View[4];

static BOOL
Near(double Value, double Expected)
{
    return fabs(Value - Expected) <= TOLERANCE;
}

static CORNER
ReadCorner(const float *Values)
{
    CORNER Corner;

    Corner.Z = 4.0 - Values[2] * 8.0;
    Corner.X = (Values[0] - View[0]) * 4.0 / View[2] - 2.0 - SLANT_X * Corner.Z;
    Corner.Y = (Values[1] - View[1]) * 4.0 / View[3] - 2.0 - SLANT_Y * Corner.Z;
    Corner.NormalX = Values[3] * 2.0 - 1.0;
    Corner.NormalY = Values[4] * 2.0 - 1.0;
    Corner.NormalZ = Values[5] * 2.0 - 1.0;
    return Corner;
}

static VOID
AddTriangle(SHAPE *Shape, const CORNER *A, const CORNER *B, const CORNER *C, double Depth)
{
    double UX = B->X - A->X, UY = B->Y - A->Y, UZ = B->Z - A->Z;
    double VX = C->X - A->X, VY = C->Y - A->Y, VZ = C->Z - A->Z;
    double X = UY * VZ - UZ * VY, Y = UZ * VX - UX * VZ, Z = UX * VY - UY * VX;
    double Area = sqrt(X * X + Y * Y + Z * Z) / 2.0;
    const CORNER *Corners[3] = { A, B, C };
    ULONG Index;

    if (Near(A->Z, B->Z) && Near(A->Z, C->Z))
    {
        BOOL Front = Near(A->Z, 0.0);

        if (!Front && !Near(A->Z, -Depth))
            ++Shape->Unexpected;
        if (Front)
        {
            ++Shape->FrontCount;
            Shape->FrontArea += Area;
        }
        else
        {
            ++Shape->BackCount;
            Shape->BackArea += Area;
        }
        for (Index = 0; Index < 3; ++Index)
        {
            if (fabs(Corners[Index]->NormalZ - (Front ? 1.0 : -1.0)) > 0.02)
                ++Shape->WrongNormals;
        }
        return;
    }
    ++Shape->SideCount;
    Shape->SideArea += Area;
    for (Index = 0; Index < 3; ++Index)
    {
        const CORNER *Corner = Corners[Index];
        double Length = sqrt(Corner->NormalX * Corner->NormalX + Corner->NormalY * Corner->NormalY);

        if (fabs(Corner->NormalZ) > 0.02 || fabs(Length - 1.0) > 0.02 ||
            (Area > 1e-7 && fabs(Corner->NormalX * X + Corner->NormalY * Y) < Area))
        {
            ++Shape->WrongNormals;
        }
        Shape->Volume += (Corner->NormalX * Corner->X + Corner->NormalY * Corner->Y) * Area / 6.0;
        if (SideCornerCount < RTL_NUMBER_OF(SideCorners))
            SideCorners[SideCornerCount++] = *Corner;
    }
}

static VOID
AddLine(SHAPE *Shape, const CORNER *A, const CORNER *B, double Depth)
{
    double X = B->X - A->X, Y = B->Y - A->Y, Z = B->Z - A->Z;
    double Length = sqrt(X * X + Y * Y + Z * Z);

    if (Length < 1e-5)
        return;
    ++Shape->LineCount;
    if (fabs(Z) > TOLERANCE)
        Shape->DepthLines += Length;
    else if (Near(A->Z, 0.0))
        Shape->FrontLines += Length;
    else if (Near(A->Z, -Depth))
        Shape->BackLines += Length;
    else
        ++Shape->Unexpected;
}

static VOID
CountSharpCorners(SHAPE *Shape)
{
    ULONG Index, Other;

    for (Index = 0; Index < SideCornerCount; ++Index)
    {
        const CORNER *A = &SideCorners[Index];

        for (Other = Index + 1; Other < SideCornerCount; ++Other)
        {
            const CORNER *B = &SideCorners[Other];

            if (fabs(A->X - B->X) < 1e-4 && fabs(A->Y - B->Y) < 1e-4 && fabs(A->Z - B->Z) < 1e-4 &&
                A->NormalX * B->NormalX + A->NormalY * B->NormalY < 0.9)
            {
                ++Shape->SharpCorners;
                break;
            }
        }
    }
}

static VOID
Measure(double Depth, BOOL Cull, SHAPE *Shape)
{
    GLint Count, Index;

    ZeroMemory(Shape, sizeof(*Shape));
    SideCornerCount = 0;
    if (Cull)
        glEnable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
    glFeedbackBuffer(BUFFER_SIZE, GL_3D_COLOR_TEXTURE, Buffer);
    glRenderMode(GL_FEEDBACK);
    glLoadIdentity();
    glNormal3f(0.0f, 0.0f, 1.0f);
    glCallList(LIST);
    Count = glRenderMode(GL_RENDER);
    glDisable(GL_CULL_FACE);
    ok(Count >= 0, "the feedback buffer is too small\n");
    for (Index = 0; Index < Count;)
    {
        int Token = (int)Buffer[Index++];

        if (Token == GL_POLYGON_TOKEN)
        {
            int Corners = (int)Buffer[Index++], Corner;
            CORNER First = ReadCorner(&Buffer[Index]);

            for (Corner = 2; Corner < Corners; ++Corner)
            {
                CORNER B = ReadCorner(&Buffer[Index + (Corner - 1) * VALUES]);
                CORNER C = ReadCorner(&Buffer[Index + Corner * VALUES]);

                AddTriangle(Shape, &First, &B, &C, Depth);
            }
            Index += Corners * VALUES;
        }
        else if (Token == GL_LINE_TOKEN || Token == GL_LINE_RESET_TOKEN)
        {
            CORNER A = ReadCorner(&Buffer[Index]), B = ReadCorner(&Buffer[Index + VALUES]);

            AddLine(Shape, &A, &B, Depth);
            Index += 2 * VALUES;
        }
        else
        {
            ok(FALSE, "unexpected token %x\n", Token);
            break;
        }
    }
    CountSharpCorners(Shape);
}

static VOID
CheckMoved(WCHAR Letter, const GLYPHMETRICSFLOAT *Metrics, GLint Winding)
{
    GLfloat Matrix[16];
    GLint FrontFace;

    glGetFloatv(GL_MODELVIEW_MATRIX, Matrix);
    ok(Near(Matrix[12], Metrics->gmfCellIncX) && Near(Matrix[13], Metrics->gmfCellIncY) && Near(Matrix[14], 0.0),
       "'%lc' moved to %f, %f, %f\n", Letter, Matrix[12], Matrix[13], Matrix[14]);
    glGetIntegerv(GL_FRONT_FACE, &FrontFace);
    ok(FrontFace == Winding, "'%lc' left the winding %x\n", Letter, FrontFace);
}

static VOID
TestLetter(HDC Dc, WCHAR Letter, float Deviation, float Depth, ULONG SharpCorners)
{
    GLYPHMETRICSFLOAT Metrics;
    SHAPE Shape, Culled;
    BOOL Success;

    Success = wglUseFontOutlinesW(Dc, Letter, 1, LIST, Deviation, Depth, WGL_FONT_POLYGONS, &Metrics);
    ok(Success, "'%lc' failed with %lu\n", Letter, GetLastError());
    if (!Success)
        return;
    Measure(Depth, FALSE, &Shape);
    CheckMoved(Letter, &Metrics, Depth > 0.0f ? GL_CW : GL_CCW);
    ok(Shape.FrontArea > 0.01, "'%lc', depth %g: the front covers %f\n", Letter, Depth, Shape.FrontArea);
    ok(Shape.Unexpected == 0 && Shape.LineCount == 0, "'%lc', depth %g: %lu stray polygons, %lu lines\n", Letter, Depth,
       Shape.Unexpected, Shape.LineCount);
    ok(Shape.WrongNormals == 0, "'%lc', depth %g: %lu wrong normals\n", Letter, Depth, Shape.WrongNormals);
    ok(Shape.SharpCorners >= SharpCorners && (SharpCorners || !Shape.SharpCorners), "'%lc', depth %g: %lu sharp corners\n", Letter,
       Depth, Shape.SharpCorners);
    if (Depth > 0.0f)
    {
        ok(Near(Shape.BackArea, Shape.FrontArea), "'%lc', depth %g: the back covers %f, the front %f\n", Letter, Depth,
           Shape.BackArea, Shape.FrontArea);
        ok(Near(Shape.Volume / Depth, Shape.FrontArea), "'%lc', depth %g: the sides enclose %f, the front %f\n", Letter, Depth,
           Shape.Volume / Depth, Shape.FrontArea);
    }
    else
    {
        ok(!Shape.BackCount && !Shape.SideCount, "'%lc' without depth has %lu back and %lu side polygons\n", Letter,
           Shape.BackCount, Shape.SideCount);
    }
    Measure(Depth, TRUE, &Culled);
    trace("'%lc', depth %g: %lu front, %lu back, %lu side; towards the viewer %lu front, %lu back, %lu side\n", Letter, Depth,
          Shape.FrontCount, Shape.BackCount, Shape.SideCount, Culled.FrontCount, Culled.BackCount, Culled.SideCount);
    ok(Near(Culled.FrontArea, Shape.FrontArea) && Near(Culled.BackArea, 0.0),
       "'%lc', depth %g: culling leaves %f of the front, %f of the back\n", Letter, Depth, Culled.FrontArea, Culled.BackArea);
    glDeleteLists(LIST, 1);
}

static BOOL
BuildList(HDC Dc, WCHAR Letter, float Depth, int Format, GLYPHMETRICSFLOAT *Metrics)
{
    BOOL Success = wglUseFontOutlinesW(Dc, Letter, 1, LIST, 0.0f, Depth, Format, Metrics);

    ok(Success, "'%lc', depth %g, format %d: failed with %lu\n", Letter, Depth, Format, GetLastError());
    return Success;
}

static VOID
TestBars(HDC Dc)
{
    GLYPHMETRICSFLOAT Metrics;
    double Around, Area;
    SHAPE Shape;

    if (!BuildList(Dc, L'l', 0.2f, WGL_FONT_POLYGONS, &Metrics))
        return;
    Measure(0.2, FALSE, &Shape);
    Around = 2.0 * (Metrics.gmfBlackBoxX + Metrics.gmfBlackBoxY);
    Area = Metrics.gmfBlackBoxX * Metrics.gmfBlackBoxY;
    ok(Shape.FrontCount == 2 && Shape.BackCount == 2, "%lu front, %lu back\n", Shape.FrontCount, Shape.BackCount);
    ok(Near(Shape.FrontArea, Area) && Near(Shape.BackArea, Area), "front %f, back %f, expected %f\n", Shape.FrontArea,
       Shape.BackArea, Area);
    ok(Near(Shape.SideArea, Around * 0.2), "the sides cover %f, expected %f\n", Shape.SideArea, Around * 0.2);

    if (!BuildList(Dc, L'l', 0.2f, WGL_FONT_LINES, &Metrics))
        goto Cleanup;
    Measure(0.2, FALSE, &Shape);
    CheckMoved(L'l', &Metrics, GL_CCW);
    ok(Shape.LineCount == 12 && !Shape.FrontCount && !Shape.SideCount, "%lu lines\n", Shape.LineCount);
    ok(Near(Shape.FrontLines, Around) && Near(Shape.BackLines, Around) && Near(Shape.DepthLines, 0.8),
       "front %f, back %f, depth %f\n", Shape.FrontLines, Shape.BackLines, Shape.DepthLines);

    if (!BuildList(Dc, L'l', 0.0f, WGL_FONT_LINES, &Metrics))
        goto Cleanup;
    Measure(0.0, FALSE, &Shape);
    ok(Shape.LineCount == 4 && Near(Shape.FrontLines, Around), "%lu lines, %f\n", Shape.LineCount, Shape.FrontLines);

    if (!BuildList(Dc, L' ', 0.2f, WGL_FONT_POLYGONS, &Metrics))
        goto Cleanup;
    Measure(0.2, FALSE, &Shape);
    CheckMoved(L' ', &Metrics, GL_CW);
    ok(!Shape.FrontCount && !Shape.BackCount && !Shape.SideCount, "a space has polygons\n");

Cleanup:
    glDeleteLists(LIST, 1);
}

static VOID
CheckRefused(HDC Dc, float Deviation, float Depth, int Format, DWORD ExpectedError, PCSTR Name)
{
    GLYPHMETRICSFLOAT Metrics;
    BOOL Success;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Success = wglUseFontOutlinesW(Dc, L'A', 1, LIST, Deviation, Depth, Format, &Metrics);
    Error = GetLastError();
    ok(!Success && Error == ExpectedError, "%s: returned %d, error %lu\n", Name, Success, Error);
}

static VOID
SetUpView(VOID)
{
    static const float Black[4] = { 0.0f, 0.0f, 0.0f, 1.0f }, White[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const float Half[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    /* Shows the sides of a letter too; it is no part of the model view matrix, which would turn the normals */
    static const double Slant[16] = { 1, 0, 0, 0, 0, 1, 0, 0, SLANT_X, SLANT_Y, 1, 0, 0, 0, 0, 1 };
    int Light;

    glViewport(0, 0, VIEW, VIEW);
    glGetIntegerv(GL_VIEWPORT, View);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-2.0, 2.0, -2.0, 2.0, -4.0, 4.0);
    glMultMatrixd(Slant);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glShadeModel(GL_SMOOTH);
    glEnable(GL_LIGHTING);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, Black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, Black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, Black);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, White);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, Half);
    /* Each pair of lights turns one part of the normal into one part of the colour */
    for (Light = 0; Light < 6; ++Light)
    {
        float Direction[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, Color[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

        Direction[Light / 2] = (Light & 1) ? -1.0f : 1.0f;
        Color[Light / 2] = (Light & 1) ? -0.5f : 0.5f;
        glLightfv(GL_LIGHT0 + Light, GL_POSITION, Direction);
        glLightfv(GL_LIGHT0 + Light, GL_DIFFUSE, Color);
        glLightfv(GL_LIGHT0 + Light, GL_AMBIENT, Black);
        glLightfv(GL_LIGHT0 + Light, GL_SPECULAR, Black);
        glEnable(GL_LIGHT0 + Light);
    }
}

START_TEST(wgl_font_outlines)
{
    PIXELFORMATDESCRIPTOR Format = { sizeof(Format), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL, PFD_TYPE_RGBA, 24 };
    HGDIOBJ OldFont = NULL;
    HGLRC Context = NULL;
    BOOL Ready = FALSE;
    HFONT Font = NULL;
    HDC Dc = NULL;
    HWND Window;

    Window = CreateWindowW(L"Static", L"Font outlines", WS_POPUP, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    if (Window)
        Dc = GetDC(Window);
    Format.cDepthBits = 16;
    if (Dc && SetPixelFormat(Dc, ChoosePixelFormat(Dc, &Format), &Format))
        Context = wglCreateContext(Dc);
    if (Context)
        Ready = wglMakeCurrent(Dc, Context);
    ok(Ready, "there is no OpenGL context, error %lu\n", GetLastError());
    if (!Ready)
        goto Cleanup;
    Font = CreateFontW(-96, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                       ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Tahoma");
    if (Font)
        OldFont = SelectObject(Dc, Font);
    ok(OldFont != NULL, "the font cannot be used, error %lu\n", GetLastError());
    if (!OldFont)
        goto Cleanup;
    SetUpView();
    ok(View[2] > 0 && View[3] > 0, "the view has %d x %d pixels\n", View[2], View[3]);
    if (View[2] <= 0 || View[3] <= 0)
        goto Cleanup;

    TestBars(Dc);
    TestLetter(Dc, L'L', 0.0f, 0.2f, 6);
    TestLetter(Dc, L'L', 0.0f, 0.0f, 0);
    TestLetter(Dc, L'l', 0.0f, 0.5f, 4);
    TestLetter(Dc, L'o', 0.001f, 0.2f, 0);
    TestLetter(Dc, L'o', 0.001f, 0.0f, 0);
    TestLetter(Dc, L'D', 0.001f, 0.2f, 6);
    TestLetter(Dc, L'S', 0.002f, 0.2f, 4);
    TestLetter(Dc, L'A', 0.0f, 0.64f, 6);

    CheckRefused(Dc, 0.0f, -0.2f, WGL_FONT_POLYGONS, ERROR_NOT_ENOUGH_MEMORY, "negative depth");
    CheckRefused(Dc, -1.0f, 0.2f, WGL_FONT_POLYGONS, ERROR_NOT_ENOUGH_MEMORY, "negative deviation");
    CheckRefused(Dc, 0.0f, 0.2f, 7, ERROR_NOT_ENOUGH_MEMORY, "unknown format");
    SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    CheckRefused(Dc, 0.0f, 0.2f, WGL_FONT_POLYGONS, ERROR_NOT_ENOUGH_MEMORY, "bitmap font");
    SelectObject(Dc, Font);
    wglMakeCurrent(NULL, NULL);
    CheckRefused(Dc, 0.0f, 0.2f, WGL_FONT_POLYGONS, ERROR_INVALID_HANDLE, "no context");

Cleanup:
    if (Context)
    {
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(Context);
    }
    if (OldFont)
        SelectObject(Dc, OldFont);
    if (Font)
        DeleteObject(Font);
    if (Dc)
        ReleaseDC(Window, Dc);
    if (Window)
        DestroyWindow(Window);
}
