/*
 * PROJECT:     LiberNT 3D Text Screen Saver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Moving 3D text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "text3d.h"

#include <GL/gl.h>
#include <math.h>

#define PI              3.14159265358979
#define HALF_VIEW       (PI / 5.0)
#define TEXT_DEPTH      0.64f
#define NEAR_PLANE      0.5
#define PICTURE_SIZE    256

typedef struct _SCREEN
{
    HWND Window;
    HDC Dc;
    HGLRC Context;
    GLuint Lists;
    WCHAR Text[TEXT_LENGTH + 1];
    GLYPHMETRICSFLOAT Metrics[TEXT_LENGTH];
} SCREEN;

static SCREEN Screens[MAXIMUM_SCREENS];
static ULONG ScreenCount;
static OPTIONS Scene;
static HFONT SceneFont;
static LARGE_INTEGER StartTime, Frequency;
static DWORD Picture[PICTURE_SIZE][PICTURE_SIZE];

static int
FindSoftwareFormat(_In_ HDC Dc)
{
    const DWORD Needed = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER | PFD_GENERIC_FORMAT;
    PIXELFORMATDESCRIPTOR Format;
    int Index, Count, Best = 0, BestBits = 0;

    Count = DescribePixelFormat(Dc, 1, sizeof(Format), &Format);
    for (Index = 1; Index <= Count; ++Index)
    {
        if (DescribePixelFormat(Dc, Index, sizeof(Format), &Format) &&
            (Format.dwFlags & (Needed | PFD_GENERIC_ACCELERATED)) == Needed && Format.iPixelType == PFD_TYPE_RGBA &&
            Format.cDepthBits >= 16 && Format.cColorBits > BestBits)
        {
            Best = Index;
            BestBits = Format.cColorBits;
        }
    }
    return Best;
}

static HGLRC
CreateSceneContext(_In_ HDC Dc, _In_ BOOL SoftwareOnly)
{
    PIXELFORMATDESCRIPTOR Format = { sizeof(Format), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                     PFD_TYPE_RGBA, 24 };
    HGLRC Context;
    int Index = 0;

    Format.cDepthBits = 24;
    if (SoftwareOnly)
        Index = FindSoftwareFormat(Dc);
    if (!Index)
        Index = ChoosePixelFormat(Dc, &Format);
    if (!Index || !SetPixelFormat(Dc, Index, &Format))
        return NULL;
    Context = wglCreateContext(Dc);
    if (Context && !wglMakeCurrent(Dc, Context))
    {
        wglDeleteContext(Context);
        Context = NULL;
    }
    return Context;
}

VOID
GetRendererName(_In_ BOOL SoftwareOnly, _Out_writes_z_(Length) PWSTR Name, _In_ ULONG Length)
{
    HWND Window = CreateWindowExW(0, L"Static", NULL, WS_POPUP, 0, 0, 16, 16, NULL, NULL, NULL, NULL);
    HGLRC Context;
    HDC Dc;

    *Name = UNICODE_NULL;
    if (!Window)
        return;
    Dc = GetDC(Window);
    Context = CreateSceneContext(Dc, SoftwareOnly);
    if (Context)
    {
        PCSTR Renderer = (PCSTR)glGetString(GL_RENDERER);

        if (Renderer && !MultiByteToWideChar(CP_ACP, 0, Renderer, -1, Name, Length))
            Name[Length - 1] = UNICODE_NULL;
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(Context);
    }
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}

static BOOL
LoadPicture3D(_In_ PCWSTR Path)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), PICTURE_SIZE, PICTURE_SIZE, 1, 32, BI_RGB } };
    HBITMAP Source, Target, OldSource, OldTarget;
    HDC SourceDc, TargetDc;
    BOOL Success = FALSE;
    BITMAP Bitmap;
    PVOID Bits;

    Source = LoadImageW(NULL, Path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
    if (!Source)
        return FALSE;
    Target = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    SourceDc = CreateCompatibleDC(NULL);
    TargetDc = CreateCompatibleDC(NULL);
    if (Target && SourceDc && TargetDc && GetObjectW(Source, sizeof(Bitmap), &Bitmap))
    {
        OldSource = SelectObject(SourceDc, Source);
        OldTarget = SelectObject(TargetDc, Target);
        SetStretchBltMode(TargetDc, HALFTONE);
        SetBrushOrgEx(TargetDc, 0, 0, NULL);
        Success = StretchBlt(TargetDc, 0, 0, PICTURE_SIZE, PICTURE_SIZE, SourceDc, 0, 0, Bitmap.bmWidth, Bitmap.bmHeight,
                             SRCCOPY);
        GdiFlush();
        if (Success)
            CopyMemory(Picture, Bits, sizeof(Picture));
        SelectObject(SourceDc, OldSource);
        SelectObject(TargetDc, OldTarget);
    }
    if (SourceDc)
        DeleteDC(SourceDc);
    if (TargetDc)
        DeleteDC(TargetDc);
    if (Target)
        DeleteObject(Target);
    DeleteObject(Source);
    return Success;
}

static DWORD
MixColors(_In_ DWORD From, _In_ DWORD To, _In_ double Part)
{
    DWORD Result = 0, Shift;

    Part = min(max(Part, 0.0), 1.0);
    for (Shift = 0; Shift < 24; Shift += 8)
    {
        double A = (From >> Shift) & 0xff, B = (To >> Shift) & 0xff;

        Result |= (DWORD)(A + (B - A) * Part + 0.5) << Shift;
    }
    return Result;
}

static VOID
PaintMarble(VOID)
{
    const double Turn = 2.0 * PI / PICTURE_SIZE;
    int X, Y;

    for (Y = 0; Y < PICTURE_SIZE; ++Y)
    {
        for (X = 0; X < PICTURE_SIZE; ++X)
        {
            double Bend = sin(2.0 * Y * Turn) + 0.5 * sin((3.0 * X + Y) * Turn) + 0.25 * sin((5.0 * Y - 4.0 * X) * Turn);
            double Vein = fabs(sin((X + Y) * Turn + Bend));

            Picture[Y][X] = MixColors(0xd8ecff, 0x1c5fa8, sqrt(Vein));
        }
    }
}

static VOID
PaintSurroundings(VOID)
{
    static const struct
    {
        double Height;
        DWORD Color;
    } Bands[] =
    {
        { 0.00, 0x14100c }, { 0.30, 0x5a3c22 }, { 0.46, 0xb8844c }, { 0.50, 0xfff4dc },
        { 0.56, 0x9cc4e8 }, { 0.80, 0x2c5c98 }, { 1.00, 0x0c1c3c },
    };
    int X, Y;

    for (Y = 0; Y < PICTURE_SIZE; ++Y)
    {
        for (X = 0; X < PICTURE_SIZE; ++X)
        {
            double Height = (double)Y / (PICTURE_SIZE - 1) + 0.04 * sin(3.0 * 2.0 * PI * X / PICTURE_SIZE);
            ULONG Band = 1;

            while (Band < ARRAYSIZE(Bands) - 1 && Height > Bands[Band].Height)
                ++Band;
            Picture[Y][X] = MixColors(Bands[Band - 1].Color, Bands[Band].Color,
                                      (Height - Bands[Band - 1].Height) / (Bands[Band].Height - Bands[Band - 1].Height));
        }
    }
}

static VOID
PreparePicture(VOID)
{
    if (Scene.Surface == SurfaceTexture && !(Scene.UseTexture && LoadPicture3D(Scene.Texture)))
        PaintMarble();
    if (Scene.Surface == SurfaceReflection && !(Scene.UseReflection && LoadPicture3D(Scene.Reflection)))
        PaintSurroundings();
}

static VOID
SetUpSurface(VOID)
{
    static const GLfloat White[4] = { 1.0f, 1.0f, 1.0f, 1.0f }, Black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    static const GLfloat Highlight[4] = { 2.0f, 2.0f, 2.0f, 1.0f }, Direction[4] = { -0.35f, 0.35f, 0.87f, 0.0f };
    static const GLfloat Ambient[2][4] = { { 0.39f, 0.39f, 0.39f, 1.0f }, { 0.28f, 0.28f, 0.28f, 1.0f } };
    static const GLfloat Diffuse[2][4] = { { 0.97f, 0.97f, 0.97f, 1.0f }, { 0.6f, 0.6f, 0.6f, 1.0f } };
    static const GLfloat Across[4] = { 1.0f, 0.0f, 0.7f, 0.0f }, Up[4] = { 0.0f, 1.0f, 0.7f, 0.0f };
    COLORREF Color = Scene.UseColor ? Scene.Color : RGB(0x78, 0x78, 0x78);
    GLfloat Surface[4] = { GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f };
    GLint Mode = Scene.Surface == SurfaceTexture ? GL_OBJECT_LINEAR : GL_SPHERE_MAP;
    ULONG Shine = Scene.Specular ? 1 : 0;
    GLuint Texture;

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glEnable(GL_NORMALIZE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, Black);
    glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER, GL_TRUE);
    glLightfv(GL_LIGHT0, GL_POSITION, Direction);
    glLightfv(GL_LIGHT0, GL_AMBIENT, Ambient[Shine]);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, Diffuse[Shine]);
    glLightfv(GL_LIGHT0, GL_SPECULAR, Highlight);
    glMaterialfv(GL_FRONT, GL_AMBIENT_AND_DIFFUSE, Scene.Surface == SurfaceSolid ? Surface : White);
    glMaterialfv(GL_FRONT, GL_SPECULAR, Scene.Specular ? White : Black);
    glMaterialf(GL_FRONT, GL_SHININESS, 9.0f);
    if (Scene.Surface == SurfaceSolid)
        return;
    glGenTextures(1, &Texture);
    glBindTexture(GL_TEXTURE_2D, Texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, PICTURE_SIZE, PICTURE_SIZE, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, Picture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, Mode);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, Mode);
    if (Mode == GL_OBJECT_LINEAR)
    {
        glTexGenfv(GL_S, GL_OBJECT_PLANE, Across);
        glTexGenfv(GL_T, GL_OBJECT_PLANE, Up);
    }
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_2D);
}

static VOID
UpdateLetters(_Inout_ SCREEN *Screen)
{
    float Deviation = (float)(0.02 * pow(0.6, (double)Scene.Quality / MINIMUM_QUALITY));
    WCHAR Text[TEXT_LENGTH + 1] = { 0 };
    ULONG Index;

    if (!Scene.ShowTime || !GetTimeFormatW(LOCALE_USER_DEFAULT, 0, NULL, NULL, Text, ARRAYSIZE(Text)))
        CopyMemory(Text, Scene.Text, sizeof(Text));
    for (Index = 0; Index < TEXT_LENGTH && Text[Index]; ++Index)
    {
        if (Text[Index] == Screen->Text[Index])
            continue;
        if (!wglUseFontOutlinesW(Screen->Dc, Text[Index], 1, Screen->Lists + Index, Deviation, TEXT_DEPTH, WGL_FONT_POLYGONS,
                                 &Screen->Metrics[Index]))
        {
            ZeroMemory(&Screen->Metrics[Index], sizeof(Screen->Metrics[Index]));
            glDeleteLists(Screen->Lists + Index, 1);
        }
    }
    CopyMemory(Screen->Text, Text, sizeof(Text));
}

static double
Bounce(_In_ double Distance, _In_ double Range)
{
    return Range > 0.0 ? Range - fabs(fmod(Distance, 2.0 * Range) - Range) : 0.0;
}

static VOID
Rotate(_In_ double Time)
{
    double Turn = 7.2 * Scene.Speed * Time, Swing = 0.157 * Scene.Speed * Time;

    switch (Scene.Motion)
    {
        case MotionSpin:
            glRotated(-Turn, 0.0, 1.0, 0.0);
            break;
        case MotionSeesaw:
            glRotated(60.0 * sin(Swing), 0.0, 1.0, 0.0);
            break;
        case MotionWobble:
            glRotated(30.0 * sin(Swing), 0.0, 0.0, 1.0);
            glRotated(64.0 * cos(Swing), 0.0, 1.0, 0.0);
            break;
        case MotionTumble:
            glRotated(0.6 * Turn, 1.0, 0.0, 0.0);
            glRotated(-Turn, 0.0, 1.0, 0.0);
            glRotated(0.35 * Turn, 0.0, 0.0, 1.0);
            break;
    }
}

static VOID
DrawText3D(_Inout_ SCREEN *Screen, _In_ double Time)
{
    double Width = 0.0, Top = -1.0, Bottom = 1.0, Distance, Edge, Side, Path, Left, Below;
    ULONG Index, Length;
    RECT Rect;

    if (!GetClientRect(Screen->Window, &Rect) || !Rect.right || !Rect.bottom)
        return;
    UpdateLetters(Screen);
    for (Length = 0; Length < TEXT_LENGTH && Screen->Text[Length]; ++Length)
    {
        const GLYPHMETRICSFLOAT *Metrics = &Screen->Metrics[Length];

        Width += Metrics->gmfCellIncX;
        Top = max(Top, Metrics->gmfptGlyphOrigin.y);
        Bottom = min(Bottom, Metrics->gmfptGlyphOrigin.y - Metrics->gmfBlackBoxY);
    }
    Side = (0.25 + 0.075 * Scene.Size) * min(Rect.right, Rect.bottom);
    Path = 0.15 * Rect.bottom * Time;
    Left = Scene.Motion == MotionSpin ? (Rect.right - Side) / 2.0 : Bounce(Path, Rect.right - Side);
    Below = Scene.Motion == MotionSpin ? (Rect.bottom - Side) / 2.0 : Bounce(Path, Rect.bottom - Side);
    Distance = 2.0 + 1.1 * Width;
    Edge = NEAR_PLANE * tan(HALF_VIEW);

    glViewport((GLint)Left, (GLint)Below, (GLsizei)Side, (GLsizei)Side);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-Edge, Edge, -Edge, Edge, NEAR_PLANE, 2.0 * Distance);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslated(0.0, 0.0, -Distance);
    Rotate(Time);
    glTranslated(-Width / 2.0, -(Top + Bottom) / 2.0, TEXT_DEPTH / 2.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    for (Index = 0; Index < Length; ++Index)
        glCallList(Screen->Lists + Index);
}

BOOL
StartScene(_In_ const OPTIONS *Options, _In_reads_(Count) const HWND *Windows, _In_ ULONG Count)
{
    ULONG Index;

    Scene = *Options;
    PreparePicture();
    SceneFont = CreateFontIndirectW(&Scene.Font);
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&StartTime);
    for (Index = 0; Index < Count && Index < MAXIMUM_SCREENS; ++Index)
    {
        SCREEN *Screen = &Screens[ScreenCount];

        Screen->Window = Windows[Index];
        Screen->Dc = GetDC(Screen->Window);
        Screen->Context = CreateSceneContext(Screen->Dc, Scene.DisableHardware);
        if (!Screen->Context)
        {
            ReleaseDC(Screen->Window, Screen->Dc);
            continue;
        }
        SelectObject(Screen->Dc, SceneFont);
        Screen->Lists = glGenLists(TEXT_LENGTH);
        SetUpSurface();
        ++ScreenCount;
    }
    return ScreenCount != 0;
}

VOID
DrawScene(VOID)
{
    LARGE_INTEGER Now;
    ULONG Index;

    QueryPerformanceCounter(&Now);
    for (Index = 0; Index < ScreenCount; ++Index)
    {
        if (!wglMakeCurrent(Screens[Index].Dc, Screens[Index].Context))
            continue;
        DrawText3D(&Screens[Index], (double)(Now.QuadPart - StartTime.QuadPart) / Frequency.QuadPart);
        SwapBuffers(Screens[Index].Dc);
    }
}

VOID
StopScene(VOID)
{
    wglMakeCurrent(NULL, NULL);
    while (ScreenCount)
    {
        SCREEN *Screen = &Screens[--ScreenCount];

        wglDeleteContext(Screen->Context);
        SelectObject(Screen->Dc, GetStockObject(SYSTEM_FONT));
        ReleaseDC(Screen->Window, Screen->Dc);
    }
    if (SceneFont)
        DeleteObject(SceneFont);
    SceneFont = NULL;
}
