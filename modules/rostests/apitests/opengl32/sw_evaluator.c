/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that evaluated coordinates make vertices only while a vertex map is enabled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <GL/gl.h>
#include <wine/test.h>

#define SIDE 16
#define VALUES 64

static const GLfloat Curve[2][3] = {{0.25f, 0.5f, 0.0f}, {0.75f, 0.5f, 0.0f}};
static const GLfloat Surface[2][2][3] = {{{0.25f, 0.25f, 0.0f}, {0.25f, 0.75f, 0.0f}},
                                         {{0.75f, 0.25f, 0.0f}, {0.75f, 0.75f, 0.0f}}};
static const GLfloat Colors[2][4] = {{1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}};

static GLint
CountPoints(BOOL TwoDimensions)
{
    GLfloat Buffer[VALUES];
    GLint Values, Index, Points = 0;

    glFeedbackBuffer(VALUES, GL_2D, Buffer);
    glRenderMode(GL_FEEDBACK);
    glBegin(GL_POINTS);
    if (TwoDimensions)
        glEvalCoord2f(0.5f, 0.5f);
    else
        glEvalCoord1f(0.5f);
    glEnd();
    Values = glRenderMode(GL_RENDER);
    for (Index = 0; Index + 2 < Values; Index += 3)
    {
        ok(Buffer[Index] == (GLfloat)GL_POINT_TOKEN, "Value %d is %f\n", Index, Buffer[Index]);
        ok(Buffer[Index + 1] == SIDE / 2.0f, "The point is at x %f\n", Buffer[Index + 1]);
        ok(Buffer[Index + 2] == SIDE / 2.0f, "The point is at y %f\n", Buffer[Index + 2]);
        Points++;
    }
    ok(Index == Values, "%d values were returned\n", Values);
    return Points;
}

START_TEST(sw_evaluator)
{
    PIXELFORMATDESCRIPTOR Format = {sizeof(Format), 1};
    BITMAPINFO Info = {{sizeof(Info.bmiHeader), SIDE, -SIDE, 1, 32, BI_RGB}};
    HBITMAP Bitmap, OldBitmap;
    HGLRC Context;
    PVOID Bits;
    GLint Points;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    OldBitmap = SelectObject(Dc, Bitmap);
    Format.dwFlags = PFD_DRAW_TO_BITMAP | PFD_SUPPORT_OPENGL;
    Format.iPixelType = PFD_TYPE_RGBA;
    Format.cColorBits = 32;
    ok(SetPixelFormat(Dc, ChoosePixelFormat(Dc, &Format), &Format), "SetPixelFormat failed, %lu\n", GetLastError());
    Context = wglCreateContext(Dc);
    ok(Context != NULL, "wglCreateContext failed, %lu\n", GetLastError());
    if (Context)
    {
        ok(wglMakeCurrent(Dc, Context), "wglMakeCurrent failed, %lu\n", GetLastError());
        glViewport(0, 0, SIDE, SIDE);
        glMatrixMode(GL_PROJECTION);
        glOrtho(0.0, 1.0, 0.0, 1.0, -1.0, 1.0);
        glMap1f(GL_MAP1_VERTEX_3, 0.0f, 1.0f, 3, 2, Curve[0]);
        glMap1f(GL_MAP1_COLOR_4, 0.0f, 1.0f, 4, 2, Colors[0]);
        glMap2f(GL_MAP2_VERTEX_3, 0.0f, 1.0f, 6, 2, 0.0f, 1.0f, 3, 2, Surface[0][0]);

        Points = CountPoints(FALSE);
        ok(Points == 0, "A curve coordinate without a map made %d points\n", Points);
        Points = CountPoints(TRUE);
        ok(Points == 0, "A surface coordinate without a map made %d points\n", Points);
        glEnable(GL_MAP1_COLOR_4);
        Points = CountPoints(FALSE);
        ok(Points == 0, "A curve coordinate with a color map made %d points\n", Points);
        glEnable(GL_MAP1_VERTEX_3);
        Points = CountPoints(FALSE);
        ok(Points == 1, "A curve coordinate with a vertex map made %d points\n", Points);
        Points = CountPoints(TRUE);
        ok(Points == 0, "A surface coordinate with a curve map made %d points\n", Points);
        glEnable(GL_MAP2_VERTEX_3);
        Points = CountPoints(TRUE);
        ok(Points == 1, "A surface coordinate with a vertex map made %d points\n", Points);
        glDisable(GL_MAP1_VERTEX_3);
        Points = CountPoints(FALSE);
        ok(Points == 0, "A curve coordinate after its map was disabled made %d points\n", Points);
        ok(glGetError() == GL_NO_ERROR, "An error was raised\n");
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(Context);
    }
    SelectObject(Dc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}
