/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Presenting a visible single-buffered window must keep its pixels.
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <windows.h>
#include <GL/gl.h>
#include <wine/test.h>

static void test_present(HWND window, HDC dc)
{
    HGLRC context;
    GLubyte pixel[4] = {0};
    BOOL ret;

    context = wglCreateContext(dc);
    ok(context != NULL, "wglCreateContext failed: %lu\n", GetLastError());
    if (!context)
        return;
    ret = wglMakeCurrent(dc, context);
    ok(ret, "wglMakeCurrent failed: %lu\n", GetLastError());
    if (ret)
    {
        trace("renderer=%s\n", glGetString(GL_RENDERER));
        glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glFlush();
        ret = SwapBuffers(dc);
        ok(ret, "SwapBuffers failed: %lu\n", GetLastError());
        glReadBuffer(GL_FRONT);
        glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        ok(glGetError() == GL_NO_ERROR, "the present left a GL error\n");
        ok(pixel[0] == 0 && pixel[1] == 255 && pixel[2] == 0,
           "got pixel %u,%u,%u\n", pixel[0], pixel[1], pixel[2]);
        ok(IsWindow(window), "the window is gone\n");
    }
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(context);
}

START_TEST(wgl_compose_present)
{
    PIXELFORMATDESCRIPTOR pfd = {0};
    HWND window;
    HDC dc;
    int format;

    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    window = CreateWindowA("static", "WGL compose present", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                           0, 0, 96, 96, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (!window)
        return;
    UpdateWindow(window);
    dc = GetDC(window);
    ok(dc != NULL, "GetDC failed: %lu\n", GetLastError());
    format = dc ? ChoosePixelFormat(dc, &pfd) : 0;
    ok(format != 0, "ChoosePixelFormat failed: %lu\n", GetLastError());
    if (format && SetPixelFormat(dc, format, &pfd))
        test_present(window, dc);
    else
        ok(0, "SetPixelFormat failed: %lu\n", GetLastError());
    if (dc)
        ReleaseDC(window, dc);
    DestroyWindow(window);
}
