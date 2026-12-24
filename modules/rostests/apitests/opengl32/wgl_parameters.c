/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results and error codes of the WGL functions, swapping of layers and several windows, copied contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <GL/gl.h>
#include <math.h>
#include <wine/test.h>

#define UNTOUCHED 0xdeadbeef
#define BAD_DC ((HDC)(ULONG_PTR)0x1234)
#define BAD_CONTEXT ((HGLRC)(ULONG_PTR)0x1234)

typedef DWORD (WINAPI *PFN_SWAP_MULTIPLE)(UINT, const WGLSWAP *);
static PFN_SWAP_MULTIPLE pwglSwapMultipleBuffers;
static int (WINAPI *pwglGetPixelFormat)(HDC);
static BOOL (WINAPI *pwglSetPixelFormat)(HDC, int, const PIXELFORMATDESCRIPTOR *);
static int (WINAPI *pwglDescribePixelFormat)(HDC, int, UINT, PIXELFORMATDESCRIPTOR *);
static BOOL (WINAPI *pwglSwapBuffers)(HDC);
static PROC (WINAPI *pwglGetDefaultProcAddress)(LPCSTR);

#define CHECK(Call, Result, Error) \
    do \
    { \
        LONG_PTR Got; \
        DWORD Code; \
        SetLastError(UNTOUCHED); \
        Got = (LONG_PTR)(Call); \
        Code = GetLastError(); \
        ok(Got == (LONG_PTR)(Result) && Code == (Error), "%s: got %ld error %lu, expected %ld error %lu\n", \
           #Call, (LONG)Got, Code, (LONG)(LONG_PTR)(Result), (DWORD)(Error)); \
    } while (0)

static HWND open_window(HDC *dc)
{
    HWND window = CreateWindowA("WglParameters", "WGL parameters", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64, NULL, NULL, NULL, NULL);

    *dc = GetDC(window);
    ok(*dc != NULL, "No window DC: %lu\n", GetLastError());
    return window;
}

static void test_without_format(HDC dc)
{
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1};
    LAYERPLANEDESCRIPTOR plane = {sizeof(plane)};
    int count = DescribePixelFormat(dc, 1, 0, NULL);
    COLORREF color;

    ok(count > 0, "No pixel formats\n");
    CHECK(pwglGetPixelFormat(dc), 0, ERROR_INVALID_PIXEL_FORMAT);
    CHECK(pwglGetPixelFormat(BAD_DC), 0, ERROR_INVALID_PIXEL_FORMAT);
    CHECK(wglCreateContext(dc), 0, ERROR_INVALID_PIXEL_FORMAT);
    CHECK(wglCreateContext(BAD_DC), 0, ERROR_INVALID_HANDLE);
    CHECK(wglCreateLayerContext(dc, 1), 0, ERROR_INVALID_PIXEL_FORMAT);
    CHECK(wglCreateLayerContext(BAD_DC, 0), 0, ERROR_INVALID_HANDLE);
    CHECK(pwglSwapBuffers(dc), FALSE, ERROR_INVALID_HANDLE);
    CHECK(pwglSwapBuffers(BAD_DC), FALSE, ERROR_INVALID_HANDLE);
    CHECK(SwapBuffers(dc), FALSE, ERROR_INVALID_HANDLE);
    CHECK(pwglSetPixelFormat(dc, 0, &pfd), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(pwglSetPixelFormat(dc, -1, &pfd), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(pwglSetPixelFormat(dc, 10000, &pfd), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(pwglSetPixelFormat(BAD_DC, 1, &pfd), FALSE, ERROR_INVALID_HANDLE);
    CHECK(pwglDescribePixelFormat(BAD_DC, 1, sizeof(pfd), &pfd), 0, ERROR_INVALID_HANDLE);
    CHECK(pwglDescribePixelFormat(dc, 0, sizeof(pfd), &pfd), 0, ERROR_INVALID_PARAMETER);
    CHECK(pwglDescribePixelFormat(dc, -1, sizeof(pfd), &pfd), 0, ERROR_INVALID_PARAMETER);
    CHECK(pwglDescribePixelFormat(dc, 10000, sizeof(pfd), &pfd), 0, ERROR_INVALID_PARAMETER);
    CHECK(pwglDescribePixelFormat(dc, 1, sizeof(pfd) - 1, &pfd), 0, ERROR_INVALID_PARAMETER);
    CHECK(pwglDescribePixelFormat(dc, 1, 0, &pfd), count, UNTOUCHED);
    CHECK(pwglDescribePixelFormat(dc, 1, sizeof(pfd) + 4, &pfd), count, UNTOUCHED);
    CHECK(wglDescribeLayerPlane(dc, 0, 1, sizeof(plane), &plane), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(wglDescribeLayerPlane(dc, count, 1, sizeof(plane), &plane), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(wglDescribeLayerPlane(dc, 10000, 1, sizeof(plane), &plane), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(wglDescribeLayerPlane(BAD_DC, 1, 1, sizeof(plane), &plane), FALSE, ERROR_INVALID_HANDLE);
    ok(!wglGetLayerPaletteEntries(dc, 1, 0, 1, &color), "wglGetLayerPaletteEntries(dc, 1, 0, 1, &color) succeeded\n");
    ok(!wglGetLayerPaletteEntries(BAD_DC, 1, 0, 1, &color), "wglGetLayerPaletteEntries(BAD_DC, 1, 0, 1, &color) succeeded\n");
    ok(!wglSetLayerPaletteEntries(BAD_DC, 1, 0, 1, &color), "wglSetLayerPaletteEntries(BAD_DC, 1, 0, 1, &color) succeeded\n");
    ok(!wglRealizeLayerPalette(BAD_DC, 1, TRUE), "wglRealizeLayerPalette(BAD_DC, 1, TRUE) succeeded\n");
    CHECK(wglGetProcAddress("glGenBuffers"), 0, ERROR_INVALID_HANDLE);
    CHECK(wglGetProcAddress("glBegin"), 0, ERROR_INVALID_HANDLE);
    CHECK(pwglGetDefaultProcAddress("glBegin"), 0, ERROR_PROC_NOT_FOUND);
    CHECK(wglMakeCurrent(NULL, NULL), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglMakeCurrent(BAD_DC, NULL), FALSE, ERROR_INVALID_HANDLE);
    ok(!wglMakeCurrent(dc, NULL), "wglMakeCurrent(dc, NULL) succeeded\n");
    ok(!wglMakeCurrent(dc, BAD_CONTEXT), "wglMakeCurrent(dc, BAD_CONTEXT) succeeded\n");
    CHECK(wglDeleteContext(NULL), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglDeleteContext(BAD_CONTEXT), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglShareLists(NULL, NULL), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglCopyContext(NULL, NULL, GL_ALL_ATTRIB_BITS), FALSE, ERROR_INVALID_HANDLE);
}

static void test_contexts(HDC dc, HDC other, HDC unset, int format, int another)
{
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1};
    HGLRC first, second;

    ok(DescribePixelFormat(dc, format, sizeof(pfd), &pfd), "DescribePixelFormat failed: %lu\n", GetLastError());
    CHECK(SetPixelFormat(dc, format, &pfd), TRUE, UNTOUCHED);
    CHECK(SetPixelFormat(dc, format, &pfd), TRUE, UNTOUCHED);
    CHECK(SetPixelFormat(dc, another, &pfd), FALSE, ERROR_INVALID_PIXEL_FORMAT);
    CHECK(pwglSetPixelFormat(dc, format, &pfd), TRUE, UNTOUCHED);
    CHECK(SetPixelFormat(other, format, &pfd), TRUE, UNTOUCHED);
    CHECK(pwglGetPixelFormat(dc), format, UNTOUCHED);
    CHECK(wglCreateLayerContext(dc, 1), 0, ERROR_INVALID_PARAMETER);

    first = wglCreateContext(dc);
    second = wglCreateContext(dc);
    ok(first && second, "wglCreateContext failed: %lu\n", GetLastError());

    CHECK(wglMakeCurrent(dc, first), TRUE, UNTOUCHED);
    CHECK(wglGetProcAddress("glBegin"), 0, ERROR_PROC_NOT_FOUND);
    CHECK(wglGetProcAddress("wglNothing"), 0, ERROR_PROC_NOT_FOUND);
    CHECK(wglGetProcAddress(""), 0, ERROR_PROC_NOT_FOUND);

    /* A window with another pixel format leaves the context current, a context that is none does not. */
    CHECK(wglMakeCurrent(unset, first), FALSE, ERROR_INVALID_PIXEL_FORMAT);
    CHECK(wglGetCurrentContext(), first, UNTOUCHED);
    CHECK(wglGetCurrentDC(), dc, UNTOUCHED);
    CHECK(wglMakeCurrent(BAD_DC, first), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglGetCurrentContext(), first, UNTOUCHED);
    CHECK(wglMakeCurrent(dc, BAD_CONTEXT), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglGetCurrentContext(), 0, UNTOUCHED);
    CHECK(wglMakeCurrent(dc, first), TRUE, UNTOUCHED);
    CHECK(wglMakeCurrent(BAD_DC, NULL), TRUE, UNTOUCHED);
    CHECK(wglGetCurrentContext(), 0, UNTOUCHED);
    CHECK(wglMakeCurrent(dc, first), TRUE, UNTOUCHED);
    CHECK(wglMakeCurrent(other, first), TRUE, UNTOUCHED);
    CHECK(wglGetCurrentDC(), other, UNTOUCHED);
    CHECK(wglCopyContext(second, first, GL_ALL_ATTRIB_BITS), FALSE, ERROR_INVALID_HANDLE);

    CHECK(wglMakeCurrent(dc, second), TRUE, UNTOUCHED);
    CHECK(wglShareLists(first, second), TRUE, UNTOUCHED);
    /* Windows crashes on this for a context that shares with no other. */
    CHECK(wglShareLists(first, first), FALSE, ERROR_INVALID_PARAMETER);
    CHECK(wglShareLists(first, NULL), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglMakeCurrent(dc, first), TRUE, UNTOUCHED);
    CHECK(wglDeleteContext(first), TRUE, UNTOUCHED);
    CHECK(wglGetCurrentContext(), 0, UNTOUCHED);
    CHECK(wglGetCurrentDC(), 0, UNTOUCHED);
    CHECK(wglDeleteContext(second), TRUE, UNTOUCHED);
}

static void draw(HDC dc, HGLRC context, float red, float green)
{
    ok(wglMakeCurrent(dc, context), "wglMakeCurrent failed: %lu\n", GetLastError());
    glClearColor(red, green, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
}

static void check_shown(HDC dc, HGLRC context, COLORREF expected, const char *what)
{
    BYTE pixel[4] = {0};

    ok(wglMakeCurrent(dc, context), "%s: wglMakeCurrent failed: %lu\n", what, GetLastError());
    glReadBuffer(GL_FRONT);
    glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    glReadBuffer(GL_BACK);
    ok(RGB(pixel[0], pixel[1], pixel[2]) == expected, "%s: front buffer is %02x%02x%02x, expected %06lx\n", what,
       pixel[2], pixel[1], pixel[0], expected);
}

static void test_swaps(HDC dc, HDC other, HDC unset)
{
    HGLRC context = wglCreateContext(dc), second = wglCreateContext(other);
    WGLSWAP swaps[WGL_SWAPMULTIPLE_MAX + 1];
    UINT i;

    ok(context && second, "wglCreateContext failed: %lu\n", GetLastError());
    draw(dc, context, 1.0f, 0.0f);
    CHECK(wglSwapLayerBuffers(dc, WGL_SWAP_MAIN_PLANE), TRUE, UNTOUCHED);
    check_shown(dc, context, RGB(255, 0, 0), "main plane");
    CHECK(wglSwapLayerBuffers(unset, WGL_SWAP_MAIN_PLANE), FALSE, ERROR_INVALID_PIXEL_FORMAT);

    draw(dc, context, 0.0f, 1.0f);
    draw(other, second, 1.0f, 1.0f);
    for (i = 0; i < ARRAYSIZE(swaps); i++)
    {
        swaps[i].hdc = dc;
        swaps[i].uiFlags = WGL_SWAP_MAIN_PLANE;
    }
    swaps[1].hdc = other;
    CHECK(pwglSwapMultipleBuffers(0, swaps), 0, UNTOUCHED);
    CHECK(pwglSwapMultipleBuffers(WGL_SWAPMULTIPLE_MAX + 1, swaps), 0, ERROR_INVALID_FUNCTION);
    CHECK(pwglSwapMultipleBuffers(2, swaps), 3, UNTOUCHED);
    check_shown(dc, context, RGB(0, 255, 0), "first window");
    check_shown(other, second, RGB(255, 255, 0), "second window");
    swaps[1].hdc = BAD_DC;
    CHECK(pwglSwapMultipleBuffers(3, swaps), 5, ERROR_INVALID_HANDLE);
    CHECK(pwglSwapMultipleBuffers(WGL_SWAPMULTIPLE_MAX, swaps), 0xfffd, ERROR_INVALID_HANDLE);

    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(context);
    wglDeleteContext(second);
}

/* The software implementation comes last, and it copies contexts on every machine. */
static void test_copy(HDC dc)
{
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1};
    int format = DescribePixelFormat(dc, 1, sizeof(pfd), &pfd);
    HGLRC source, target;
    GLfloat color[4];
    GLuint texture;
    GLint bound, mode;

    while (format && DescribePixelFormat(dc, format, sizeof(pfd), &pfd) &&
           (!(pfd.dwFlags & PFD_GENERIC_FORMAT) || !(pfd.dwFlags & PFD_DRAW_TO_WINDOW) || pfd.iPixelType != PFD_TYPE_RGBA))
    {
        format--;
    }
    if (!format || !SetPixelFormat(dc, format, &pfd))
    {
        skip("No software pixel format\n");
        return;
    }
    source = wglCreateContext(dc);
    target = wglCreateContext(dc);
    ok(source && target && wglMakeCurrent(dc, source), "No software contexts: %lu\n", GetLastError());
    glColor4f(0.25f, 0.5f, 0.75f, 1.0f);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT3);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_DECAL);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);

    CHECK(wglCopyContext(source, source, GL_ALL_ATTRIB_BITS), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglCopyContext(target, source, GL_ALL_ATTRIB_BITS), FALSE, ERROR_INVALID_HANDLE);
    CHECK(wglCopyContext(source, target, GL_CURRENT_BIT | GL_TEXTURE_BIT), TRUE, UNTOUCHED);
    ok(wglMakeCurrent(dc, target), "wglMakeCurrent failed: %lu\n", GetLastError());
    glGetFloatv(GL_CURRENT_COLOR, color);
    ok(fabsf(color[0] - 0.25f) <= 1.0f / 255 && fabsf(color[1] - 0.5f) <= 1.0f / 255 && fabsf(color[2] - 0.75f) <= 1.0f / 255, "color %f %f %f\n", color[0], color[1], color[2]);
    glGetTexEnviv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, &mode);
    ok(mode == GL_DECAL, "texture mode %x\n", mode);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    ok((GLuint)bound == texture, "texture %d bound, expected %u\n", bound, texture);
    ok(!glIsEnabled(GL_LIGHTING), "lighting was not asked for\n");
    wglMakeCurrent(NULL, NULL);
    CHECK(wglCopyContext(source, target, GL_LIGHTING_BIT), TRUE, UNTOUCHED);
    CHECK(wglCopyContext(source, source, GL_ALL_ATTRIB_BITS), TRUE, UNTOUCHED);

    CHECK(wglDeleteContext(source), TRUE, UNTOUCHED);
    ok(wglMakeCurrent(dc, target), "wglMakeCurrent failed: %lu\n", GetLastError());
    ok(glIsEnabled(GL_LIGHTING) && glIsEnabled(GL_LIGHT3), "lighting was not copied\n");
    glBegin(GL_TRIANGLES);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glVertex2f(0.0f, 1.0f);
    glEnd();
    glFinish();
    ok(glGetError() == GL_NO_ERROR, "drawing failed\n");
    wglMakeCurrent(NULL, NULL);
    CHECK(wglDeleteContext(target), TRUE, UNTOUCHED);
}

START_TEST(wgl_parameters)
{
    HMODULE opengl = LoadLibraryA("opengl32.dll");
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    WNDCLASSA class = {CS_OWNDC, DefWindowProcA, 0, 0, NULL, NULL, NULL, NULL, NULL, "WglParameters"};
    HWND window[4];
    HDC dc[4];
    int i, format;

    pwglSwapMultipleBuffers = (PFN_SWAP_MULTIPLE)GetProcAddress(opengl, "wglSwapMultipleBuffers");
    pwglGetPixelFormat = (void *)GetProcAddress(opengl, "wglGetPixelFormat");
    pwglSetPixelFormat = (void *)GetProcAddress(opengl, "wglSetPixelFormat");
    pwglDescribePixelFormat = (void *)GetProcAddress(opengl, "wglDescribePixelFormat");
    pwglSwapBuffers = (void *)GetProcAddress(opengl, "wglSwapBuffers");
    pwglGetDefaultProcAddress = (void *)GetProcAddress(opengl, "wglGetDefaultProcAddress");
    ok(RegisterClassA(&class), "RegisterClass failed: %lu\n", GetLastError());
    for (i = 0; i < 4; i++)
        window[i] = open_window(&dc[i]);
    format = ChoosePixelFormat(dc[0], &pfd);
    ok(format > 0, "ChoosePixelFormat failed: %lu\n", GetLastError());

    test_without_format(dc[0]);
    test_contexts(dc[0], dc[1], dc[2], format, format == 1 ? 2 : 1);
    test_swaps(dc[0], dc[1], dc[2]);
    test_copy(dc[3]);

    for (i = 0; i < 4; i++)
    {
        ReleaseDC(window[i], dc[i]);
        DestroyWindow(window[i]);
    }
}
