/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the display lists of wglUseFontBitmaps draw what GDI draws
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <GL/gl.h>
#include <math.h>
#include <wine/test.h>

#define LIST      1000
#define PICTURE   64
#define LEFT      12
#define BASELINE  40
#define TOLERANCE 0.01

static DWORD GlPixels[PICTURE * PICTURE];
static DWORD *GdiPixels;
static HDC GdiDc;

static BOOL
GlPixel(ULONG Column, ULONG Row)
{
    return (GlPixels[(PICTURE - 1 - Row) * PICTURE + Column] & 0xff) != 0;
}

static BOOL
GdiPixel(ULONG Column, ULONG Row)
{
    return (GdiPixels[Row * PICTURE + Column] & 0xff) != 0;
}

static VOID
DrawWithGdi(WCHAR Letter)
{
    memset(GdiPixels, 0, PICTURE * PICTURE * sizeof(*GdiPixels));
    SetTextColor(GdiDc, RGB(255, 255, 255));
    SetBkMode(GdiDc, TRANSPARENT);
    SetTextAlign(GdiDc, TA_BASELINE | TA_LEFT);
    ok(TextOutW(GdiDc, LEFT, BASELINE, &Letter, 1), "TextOutW failed with %lu\n", GetLastError());
    GdiFlush();
}

static VOID
DrawWithGl(GLuint List, float *Advance, float *Rise)
{
    float Position[4];

    glClear(GL_COLOR_BUFFER_BIT);
    glRasterPos2f(LEFT + 0.5f, PICTURE - BASELINE + 0.5f);
    glCallList(List);
    glGetFloatv(GL_CURRENT_RASTER_POSITION, Position);
    *Advance = Position[0] - LEFT - 0.5f;
    *Rise = Position[1] - (PICTURE - BASELINE) - 0.5f;
    glFinish();
    glReadPixels(0, 0, PICTURE, PICTURE, GL_RGBA, GL_UNSIGNED_BYTE, GlPixels);
}

static VOID
TestFont(HDC Dc, HFONT Font, PCSTR Name)
{
    static const WCHAR Letters[] = L"AgW.j| 1";
    HGDIOBJ OldFont = SelectObject(Dc, Font), OldGdiFont = SelectObject(GdiDc, Font);
    ULONG Index, Round, Row, Column, Different, Set, GdiRows[2], GlRows[2];
    float Advance, Rise;
    SIZE Extent;
    BOOL Done = OldFont && OldGdiFont;

    ok(Done, "%s cannot be used\n", Name);
    if (!Done)
        goto Cleanup;
    for (Index = 0; Index < RTL_NUMBER_OF(Letters) - 1; ++Index)
    {
        DrawWithGdi(Letters[Index]);
        ok(GetTextExtentPoint32W(Dc, &Letters[Index], 1, &Extent), "got %lu\n", GetLastError());
        for (Round = 0; Round < 2; ++Round)
        {
            Done = Round ? wglUseFontBitmapsA(Dc, Letters[Index], 1, LIST) : wglUseFontBitmapsW(Dc, Letters[Index], 1, LIST);
            ok(Done, "%s, '%c', %lu: failed with %lu\n", Name, Letters[Index], Round, GetLastError());
            if (!Done)
                continue;
            ok(glIsList(LIST), "%s, '%c', %lu: there is no list\n", Name, Letters[Index], Round);
            DrawWithGl(LIST, &Advance, &Rise);
            ok(glGetError() == GL_NO_ERROR, "%s, '%c', %lu: OpenGL error\n", Name, Letters[Index], Round);
            GdiRows[0] = GlRows[0] = PICTURE;
            GdiRows[1] = GlRows[1] = 0;
            for (Row = Different = Set = 0; Row < PICTURE; ++Row)
            {
                for (Column = 0; Column < PICTURE; ++Column)
                {
                    if (GdiPixel(Column, Row))
                    {
                        GdiRows[0] = min(GdiRows[0], Row);
                        GdiRows[1] = Row;
                    }
                    if (GlPixel(Column, Row))
                    {
                        GlRows[0] = min(GlRows[0], Row);
                        GlRows[1] = Row;
                    }
                    Set += GdiPixel(Column, Row);
                    Different += GlPixel(Column, Row) != GdiPixel(Column, Row);
                }
            }
            ok((Set != 0) == (Letters[Index] != L' '), "%s, '%c': GDI drew %lu pixels\n", Name, Letters[Index], Set);
            ok(!Different, "%s, '%c', %lu: %lu of %lu pixels differ, GDI drew the rows %lu to %lu, OpenGL %lu to %lu\n", Name,
               Letters[Index], Round, Different, Set, GdiRows[0], GdiRows[1], GlRows[0], GlRows[1]);
            ok(fabs(Advance - Extent.cx) < TOLERANCE, "%s, '%c', %lu: the advance is %f instead of %ld\n", Name, Letters[Index],
               Round, Advance, Extent.cx);
            ok(fabs(Rise) < TOLERANCE, "%s, '%c', %lu: the next letter is %f higher\n", Name, Letters[Index], Round, Rise);
            glDeleteLists(LIST, 1);
        }
    }

    Done = wglUseFontBitmapsW(Dc, L'A', 3, LIST);
    ok(Done, "%s: got %lu\n", Name, GetLastError());
    if (!Done)
        goto Cleanup;
    ok(glIsList(LIST) && glIsList(LIST + 1) && glIsList(LIST + 2), "%s: a list is missing\n", Name);
    ok(!glIsList(LIST + 3), "%s: there is one list too many\n", Name);
    DrawWithGdi(L'C');
    DrawWithGl(LIST + 2, &Advance, &Rise);
    for (Row = Different = 0; Row < PICTURE; ++Row)
    {
        for (Column = 0; Column < PICTURE; ++Column)
            Different += GlPixel(Column, Row) != GdiPixel(Column, Row);
    }
    ok(!Different, "%s, third list: %lu pixels differ\n", Name, Different);
    glDeleteLists(LIST, 3);

Cleanup:
    if (OldFont)
        SelectObject(Dc, OldFont);
    if (OldGdiFont)
        SelectObject(GdiDc, OldGdiFont);
}

START_TEST(wgl_font_bitmaps)
{
    PIXELFORMATDESCRIPTOR Format = { sizeof(Format), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                     PFD_TYPE_RGBA, 24 };
    BITMAPINFO Information = { { sizeof(Information.bmiHeader), PICTURE, -PICTURE, 1, 32, BI_RGB } };
    HGDIOBJ OldBitmap = NULL;
    HBITMAP Bitmap = NULL;
    HGLRC Context = NULL;
    BOOL Ready = FALSE;
    HDC Dc = NULL;
    HWND Window;
    HFONT Font;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", L"Font bitmaps", WS_POPUP | WS_VISIBLE, 0, 0,
                             PICTURE, PICTURE, NULL, NULL, NULL, NULL);
    if (Window)
        Dc = GetDC(Window);
    if (Dc && SetPixelFormat(Dc, ChoosePixelFormat(Dc, &Format), &Format))
        Context = wglCreateContext(Dc);
    if (Context)
        Ready = wglMakeCurrent(Dc, Context);
    ok(Ready, "there is no OpenGL context, error %lu\n", GetLastError());
    GdiDc = CreateCompatibleDC(NULL);
    if (GdiDc)
        Bitmap = CreateDIBSection(GdiDc, &Information, DIB_RGB_COLORS, (PVOID *)&GdiPixels, NULL, 0);
    if (Bitmap)
        OldBitmap = SelectObject(GdiDc, Bitmap);
    ok(OldBitmap != NULL, "there is no bitmap to draw into, error %lu\n", GetLastError());
    if (!Ready || !OldBitmap)
        goto Cleanup;

    glViewport(0, 0, PICTURE, PICTURE);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, PICTURE, 0, PICTURE, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0, 0, 0, 0);
    glColor3f(1, 1, 1);
    glDisable(GL_DITHER);

    TestFont(Dc, GetStockObject(SYSTEM_FONT), "system font");
    TestFont(Dc, GetStockObject(OEM_FIXED_FONT), "OEM font");
    TestFont(Dc, GetStockObject(ANSI_VAR_FONT), "ANSI font");
    Font = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                       NONANTIALIASED_QUALITY, DEFAULT_PITCH, L"Tahoma");
    ok(Font != NULL, "got %lu\n", GetLastError());
    if (Font)
    {
        TestFont(Dc, Font, "Tahoma");
        DeleteObject(Font);
    }

Cleanup:
    if (OldBitmap)
        SelectObject(GdiDc, OldBitmap);
    if (Bitmap)
        DeleteObject(Bitmap);
    if (GdiDc)
        DeleteDC(GdiDc);
    if (Context)
    {
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(Context);
    }
    if (Dc)
        ReleaseDC(Window, Dc);
    if (Window)
        DestroyWindow(Window);
}
