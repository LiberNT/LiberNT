/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window framebuffer follows the client size after the window shrinks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <dwmapi.h>
#include <GL/gl.h>
#include <wine/test.h>

#define FIRST_WIDTH 256
#define FIRST_HEIGHT 256
#define SECOND_WIDTH 128
#define SECOND_HEIGHT 96
#define PRESENT_FRAMES 30
#define FIRST_COLOR 0x00ff00
#define SECOND_COLOR 0x0000ff

static void
PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static void
DrawFrame(HDC Dc, int Width, int Height, DWORD Color)
{
    glViewport(0, 0, Width, Height);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, Width, Height);
    glClearColor(((Color >> 16) & 0xff) / 255.0f, ((Color >> 8) & 0xff) / 255.0f, (Color & 0xff) / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    ok(SwapBuffers(Dc), "SwapBuffers failed: %lu\n", GetLastError());
}

static void
PresentFrames(HDC Dc, int Width, int Height, DWORD Color)
{
    int i;

    for (i = 0; i < PRESENT_FRAMES; i++)
    {
        DrawFrame(Dc, Width, Height, Color);
        DwmFlush();
    }
}

static void
CheckScreen(HWND Window, int Width, int Height, DWORD Color)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB}};
    POINT Origin = {0, 0};
    HDC ScreenDc, MemDc;
    HBITMAP Bitmap, OldBitmap;
    DWORD *Bits;
    int i, Red = 0, Other = 0;

    ok(ClientToScreen(Window, &Origin), "ClientToScreen failed: %lu\n", GetLastError());
    ScreenDc = GetDC(NULL);
    MemDc = CreateCompatibleDC(ScreenDc);
    Bitmap = CreateDIBSection(MemDc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed: %lu\n", GetLastError());
    if (Bitmap)
    {
        OldBitmap = SelectObject(MemDc, Bitmap);
        ok(BitBlt(MemDc, 0, 0, Width, Height, ScreenDc, Origin.x, Origin.y, SRCCOPY),
           "BitBlt failed: %lu\n", GetLastError());
        GdiFlush();
        for (i = 0; i < Width * Height; i++)
        {
            if ((Bits[i] & 0xffffff) == 0xff0000)
                Red++;
            else if ((Bits[i] & 0xffffff) != Color)
                Other++;
        }
        ok(Red == 0, "%dx%d: %d pixels show the area outside the new framebuffer\n", Width, Height, Red);
        ok(Other == 0, "%dx%d: %d pixels are not 0x%06lx, first 0x%06lx\n",
           Width, Height, Other, Color, Bits[0] & 0xffffff);
        SelectObject(MemDc, OldBitmap);
        DeleteObject(Bitmap);
    }
    DeleteDC(MemDc);
    ReleaseDC(NULL, ScreenDc);
}

static void
TestResize(HWND Parent, HWND Window, HDC Dc)
{
    RECT Client;

    PresentFrames(Dc, FIRST_WIDTH, FIRST_HEIGHT, FIRST_COLOR);
    CheckScreen(Window, FIRST_WIDTH, FIRST_HEIGHT, FIRST_COLOR);

    if (Parent != NULL)
    {
        ok(SetWindowPos(Parent, NULL, 0, 0, SECOND_WIDTH, SECOND_HEIGHT, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
           "SetWindowPos failed: %lu\n", GetLastError());
    }
    ok(SetWindowPos(Window, NULL, 0, 0, SECOND_WIDTH, SECOND_HEIGHT, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
       "SetWindowPos failed: %lu\n", GetLastError());
    PumpMessages();
    ok(GetClientRect(Window, &Client), "GetClientRect failed: %lu\n", GetLastError());
    ok(Client.right == SECOND_WIDTH && Client.bottom == SECOND_HEIGHT, "client is %ldx%ld\n",
       Client.right, Client.bottom);

    PresentFrames(Dc, SECOND_WIDTH, SECOND_HEIGHT, SECOND_COLOR);
    CheckScreen(Window, SECOND_WIDTH, SECOND_HEIGHT, SECOND_COLOR);
}

static void
RunCase(HINSTANCE Instance, BOOL Child)
{
    PIXELFORMATDESCRIPTOR Pfd = {sizeof(Pfd), 1};
    HWND Parent = NULL, Window;
    HDC Dc;
    HGLRC Context;
    int Format;

    if (Child)
    {
        Parent = CreateWindowExW(WS_EX_TOPMOST, L"wgl_resize_parent", L"wgl_resize", WS_POPUP | WS_VISIBLE,
                                 40, 40, FIRST_WIDTH, FIRST_HEIGHT, NULL, NULL, Instance, NULL);
        ok(Parent != NULL, "CreateWindow failed: %lu\n", GetLastError());
        if (!Parent)
            return;
        Window = CreateWindowExW(0, L"wgl_resize", L"wgl_resize", WS_CHILD | WS_VISIBLE,
                                 0, 0, FIRST_WIDTH, FIRST_HEIGHT, Parent, NULL, Instance, NULL);
    }
    else
    {
        Window = CreateWindowExW(WS_EX_TOPMOST, L"wgl_resize", L"wgl_resize", WS_POPUP | WS_VISIBLE,
                                 40, 40, FIRST_WIDTH, FIRST_HEIGHT, NULL, NULL, Instance, NULL);
    }
    ok(Window != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (Window != NULL)
    {
        PumpMessages();
        Dc = GetDC(Window);
        Pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        Pfd.iPixelType = PFD_TYPE_RGBA;
        Pfd.cColorBits = 32;
        Format = ChoosePixelFormat(Dc, &Pfd);
        ok(Format != 0, "ChoosePixelFormat failed: %lu\n", GetLastError());
        if (Format != 0 && SetPixelFormat(Dc, Format, &Pfd))
        {
            Context = wglCreateContext(Dc);
            ok(Context != NULL, "wglCreateContext failed: %lu\n", GetLastError());
            if (Context != NULL && wglMakeCurrent(Dc, Context))
            {
                TestResize(Parent, Window, Dc);
                wglMakeCurrent(NULL, NULL);
            }
            if (Context != NULL)
                wglDeleteContext(Context);
        }
        else
        {
            ok(0, "SetPixelFormat failed: %lu\n", GetLastError());
        }
        ReleaseDC(Window, Dc);
        DestroyWindow(Window);
    }
    if (Parent != NULL)
        DestroyWindow(Parent);
}

START_TEST(wgl_resize)
{
    WNDCLASSW Class = {0};

    Class.style = CS_OWNDC;
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"wgl_resize";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    Class.style = 0;
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = L"wgl_resize_parent";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());

    RunCase(Class.hInstance, FALSE);
    RunCase(Class.hInstance, TRUE);

    UnregisterClassW(L"wgl_resize_parent", Class.hInstance);
    UnregisterClassW(L"wgl_resize", Class.hInstance);
}
