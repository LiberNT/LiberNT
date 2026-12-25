/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which pixels of an OpenGL frame GDI drawing covers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>
#include <dwmapi.h>
#include <GL/gl.h>
#include <wine/test.h>

#define RED   RGB(255, 0, 0)
#define GREEN RGB(0, 255, 0)
#define BLUE  RGB(0, 0, 255)
#define WHITE RGB(255, 255, 255)

static const POINT Points[] = {{10, 10}, {60, 60}, {75, 75}, {90, 60}, {60, 90}, {120, 75}, {150, 150}, {190, 140}};
static HWND Window;
static HDC Dc;
static BOOL Double, KeepBackground, ScreenOnly;

static LRESULT CALLBACK WindowProc(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND && KeepBackground)
        return 1;
    return DefWindowProcW(Handle, Message, WParam, LParam);
}

static void Settle(void)
{
    MSG Message;
    int Index;

    GdiFlush();
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    for (Index = 0; Index < 3; ++Index)
        DwmFlush();
}

static void Draw(COLORREF Color)
{
    glClearColor(GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (Double)
        ok(SwapBuffers(Dc), "SwapBuffers failed with %lu\n", GetLastError());
    else
        glFinish();
}

static void FillColor(HDC Target, COLORREF Color, int Left, int Top, int Right, int Bottom)
{
    RECT Rect;
    HBRUSH Brush = CreateSolidBrush(Color);

    SetRect(&Rect, Left, Top, Right, Bottom);
    FillRect(Target, &Rect, Brush);
    DeleteObject(Brush);
}

/* One letter per point: G is the frame, the others are the colors GDI drew */
static void Check(const char *Kind, const char *Name, const char *Letters)
{
    POINT Origin = {0, 0};
    unsigned int Index;
    HDC Screen;

    Settle();
    Screen = GetDC(NULL);
    ClientToScreen(Window, &Origin);
    for (Index = 0; Index < ARRAY_SIZE(Points); ++Index)
    {
        const COLORREF Wanted = Letters[Index] == 'R' ? RED : Letters[Index] == 'B' ? BLUE :
                                Letters[Index] == 'W' ? WHITE : Letters[Index] == 'M' ? RED | BLUE : GREEN;
        const COLORREF Shown = GetPixel(Screen, Origin.x + Points[Index].x, Origin.y + Points[Index].y);
        COLORREF Read;

        ok(Shown == Wanted, "%s, %s: the screen shows %06lx at %ld,%ld, expected %06lx\n", Kind, Name, Shown,
           Points[Index].x, Points[Index].y, Wanted);
        if (ScreenOnly)
            continue;
        Read = GetPixel(Dc, Points[Index].x, Points[Index].y);
        ok(Read == Wanted, "%s, %s: the window DC gives %06lx at %ld,%ld, expected %06lx\n", Kind, Name, Read,
           Points[Index].x, Points[Index].y, Wanted);
    }
    ReleaseDC(NULL, Screen);
}

static void Restore(void)
{
    Draw(GREEN);
    Settle();
}

static HICON CreateRedIcon(void)
{
    DWORD Color[32 * 32];
    BYTE Mask[32 * 4] = {0};
    ICONINFO Info = {TRUE};
    unsigned int Index;
    HICON Icon;

    for (Index = 0; Index < ARRAY_SIZE(Color); ++Index)
        Color[Index] = 0xffff0000;
    Info.hbmColor = CreateBitmap(32, 32, 1, 32, Color);
    Info.hbmMask = CreateBitmap(32, 32, 1, 1, Mask);
    Icon = CreateIconIndirect(&Info);
    DeleteObject(Info.hbmColor);
    DeleteObject(Info.hbmMask);
    return Icon;
}

static void TestDrawing(const char *Kind)
{
    static const RECT Square = {50, 50, 100, 100};
    HICON Icon = CreateRedIcon();
    HWND Child;
    HDC Other;

    Restore();
    Check(Kind, "frame", "GGGGGGGG");
    FillColor(Dc, RED, 50, 50, 100, 100);
    Check(Kind, "FillRect", "GRRRRGGG");
    Restore();
    Check(Kind, "frame after FillRect", "GGGGGGGG");
    Other = GetDC(Window);
    FillColor(Other, RED, 50, 50, 100, 100);
    ReleaseDC(Window, Other);
    Check(Kind, "FillRect with another DC", "GRRRRGGG");
    Restore();
    SetPixel(Dc, 75, 75, RED);
    Check(Kind, "SetPixel", "GGRGGGGG");
    Restore();
    PatBlt(Dc, 50, 50, 50, 50, DSTINVERT);
    Check(Kind, "DSTINVERT", "GMMMMGGG");
    Restore();
    InvertRect(Dc, &Square);
    Check(Kind, "InvertRect", "GMMMMGGG");
    Restore();
    DrawIconEx(Dc, 50, 50, Icon, 50, 50, 0, NULL, DI_NORMAL);
    Check(Kind, "DrawIconEx", "GRRRRGGG");
    Restore();
    FillColor(Dc, RED, 50, 50, 100, 100);
    ScrollDC(Dc, 100, 100, &Square, NULL, NULL, NULL);
    Check(Kind, "ScrollDC of GDI pixels", "GRRRRGRG");
    Restore();
    FillColor(Dc, RED, 100, 100, 200, 200);
    Draw(GREEN);
    ScrollDC(Dc, 100, 100, &Square, NULL, NULL, NULL);
    Check(Kind, "ScrollDC of the frame", "GGGGGGGG");
    Restore();
    FillColor(Dc, RED, 50, 50, 100, 100);
    ScrollWindowEx(Window, 100, 100, NULL, NULL, NULL, NULL, 0);
    Check(Kind, "ScrollWindowEx", "GRRRRGRG");
    Restore();
    FillColor(Dc, RED, 50, 50, 100, 100);
    Draw(BLUE);
    FillColor(Dc, RED, 140, 140, 200, 200);
    Check(Kind, "drawing before and after a frame", "BBBBBBRR");
    Restore();
    KeepBackground = FALSE;
    InvalidateRect(Window, NULL, TRUE);
    UpdateWindow(Window);
    KeepBackground = TRUE;
    Check(Kind, "WM_ERASEBKGND with a white brush", "WWWWWWWW");
    Restore();
    InvalidateRect(Window, NULL, TRUE);
    UpdateWindow(Window);
    Check(Kind, "WM_PAINT without drawing", "GGGGGGGG");
    Restore();
    Child = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_WHITERECT, 50, 50, 50, 50, Window, NULL, NULL, NULL);
    UpdateWindow(Child);
    ScreenOnly = TRUE;
    Check(Kind, "child window", "GWWWWGGG");
    ScreenOnly = FALSE;
    DestroyWindow(Child);
    Settle();
    Restore();
    Check(Kind, "last frame", "GGGGGGGG");
    DestroyIcon(Icon);
}

static void TestKind(const char *Kind, BOOL IsChild, DWORD Flags)
{
    PIXELFORMATDESCRIPTOR Format = {sizeof(Format), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | Flags, PFD_TYPE_RGBA, 32};
    const BOOL NoTransition = TRUE;
    HGLRC Context = NULL;
    int Index;
    HWND Top;

    Double = (Flags & PFD_DOUBLEBUFFER) != 0;
    KeepBackground = FALSE;
    Top = CreateWindowExW(WS_EX_TOPMOST, L"WglGdiOverFrame", L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                          100, 100, 300, 300, NULL, NULL, NULL, NULL);
    DwmSetWindowAttribute(Top, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ShowWindow(Top, SW_SHOW);
    Window = Top;
    if (IsChild)
        Window = CreateWindowExW(0, L"WglGdiOverFrame", L"", WS_CHILD | WS_VISIBLE, 20, 20, 220, 200, Top, NULL, NULL, NULL);
    UpdateWindow(Top);
    UpdateWindow(Window);
    Settle();
    KeepBackground = TRUE;
    Dc = GetDC(Window);
    Index = ChoosePixelFormat(Dc, &Format);
    ok(Index != 0, "%s: ChoosePixelFormat failed with %lu\n", Kind, GetLastError());
    if (Index && SetPixelFormat(Dc, Index, &Format))
        Context = wglCreateContext(Dc);
    ok(Context != NULL, "%s: no OpenGL context, error %lu\n", Kind, GetLastError());
    if (Context && wglMakeCurrent(Dc, Context))
    {
        DescribePixelFormat(Dc, Index, sizeof(Format), &Format);
        ok(!(Format.dwFlags & PFD_DOUBLEBUFFER) == !Double, "%s: pixel format %d has flags %#lx\n", Kind, Index, Format.dwFlags);
        TestDrawing(Kind);
        wglMakeCurrent(NULL, NULL);
    }
    if (Context)
        wglDeleteContext(Context);
    ReleaseDC(Window, Dc);
    DestroyWindow(Top);
    Settle();
}

START_TEST(wgl_gdi_over_frame)
{
    WNDCLASSW Class = {0};

    Class.style = CS_OWNDC;
    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = L"WglGdiOverFrame";
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    RegisterClassW(&Class);
    TestKind("window", FALSE, PFD_DOUBLEBUFFER);
    TestKind("child window", TRUE, PFD_DOUBLEBUFFER);
    TestKind("single buffer", FALSE, 0);
    UnregisterClassW(L"WglGdiOverFrame", NULL);
}
