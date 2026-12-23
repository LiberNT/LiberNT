/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the results of SwapBuffers, wglSwapLayerBuffers and wglSwapMultipleBuffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <GL/gl.h>
#include <wine/test.h>

#define NO_ERROR_SET 0xdeadbeef

static DWORD (WINAPI *pwglSwapMultipleBuffers)(UINT, const WGLSWAP *);

static void CheckSwap(const char *Name, HDC Dc, BOOL Expected, DWORD Error)
{
    BOOL Ret;

    SetLastError(NO_ERROR_SET);
    Ret = SwapBuffers(Dc);
    ok(Ret == Expected, "%s: SwapBuffers returned %d\n", Name, Ret);
    if (!Expected)
        ok(GetLastError() == Error, "%s: SwapBuffers error %lu, expected %lu\n", Name, GetLastError(), Error);
}

static void CheckLayer(const char *Name, HDC Dc, UINT Planes, BOOL Expected, DWORD Error)
{
    BOOL Ret;

    SetLastError(NO_ERROR_SET);
    Ret = wglSwapLayerBuffers(Dc, Planes);
    ok(Ret == Expected, "%s: planes %#x returned %d\n", Name, Planes, Ret);
    if (!Expected)
        ok(GetLastError() == Error, "%s: planes %#x error %lu, expected %lu\n", Name, Planes, GetLastError(), Error);
}

static void CheckMultiple(const char *Name, UINT Count, const WGLSWAP *Swaps, DWORD Expected, DWORD Error)
{
    DWORD Ret;

    SetLastError(NO_ERROR_SET);
    Ret = pwglSwapMultipleBuffers(Count, Swaps);
    ok(Ret == Expected, "%s: %#lx, expected %#lx\n", Name, Ret, Expected);
    if (!Expected)
        ok(GetLastError() == Error, "%s: error %lu, expected %lu\n", Name, GetLastError(), Error);
}

static void CheckWithoutFormat(const char *Name, HDC Dc, DWORD MultipleError)
{
    const WGLSWAP Swap = { Dc, WGL_SWAP_MAIN_PLANE };

    CheckSwap(Name, Dc, FALSE, ERROR_INVALID_HANDLE);
    CheckLayer(Name, Dc, 0, FALSE, ERROR_INVALID_PIXEL_FORMAT);
    CheckLayer(Name, Dc, WGL_SWAP_MAIN_PLANE, FALSE, ERROR_INVALID_PIXEL_FORMAT);
    CheckLayer(Name, Dc, WGL_SWAP_OVERLAY1, FALSE, ERROR_INVALID_PIXEL_FORMAT);
    CheckMultiple(Name, 1, &Swap, 0, MultipleError);
}

static HWND MakeWindow(HDC *Dc)
{
    HWND Window = CreateWindowA("static", "swap layers", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 96, 96, NULL, NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindow failed, error %lu\n", GetLastError());
    *Dc = Window ? GetDC(Window) : NULL;
    return Window;
}

static int FindFormat(HDC Dc, BOOL Generic, BOOL Double)
{
    PIXELFORMATDESCRIPTOR Format;
    int Index, Count = DescribePixelFormat(Dc, 1, sizeof(Format), NULL);

    for (Index = 1; Index <= Count; Index++)
    {
        if (!DescribePixelFormat(Dc, Index, sizeof(Format), &Format))
            continue;
        if ((Format.dwFlags & (PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL)) != (PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL)
                || Format.iPixelType != PFD_TYPE_RGBA || !(Format.dwFlags & PFD_DOUBLEBUFFER) != !Double
                || ((Format.dwFlags & (PFD_GENERIC_FORMAT | PFD_GENERIC_ACCELERATED)) == PFD_GENERIC_FORMAT) != Generic)
            continue;
        return Index;
    }
    return 0;
}

static void CheckWindow(HDC None, BOOL Generic, BOOL Double)
{
    PIXELFORMATDESCRIPTOR Format;
    HGLRC Context;
    char Name[64];
    HWND Window;
    WGLSWAP Swaps[17];
    int Index;
    UINT Item;
    HDC Dc;

    sprintf(Name, "%s, %s buffer", Generic ? "software" : "driver", Double ? "double" : "single");
    Window = MakeWindow(&Dc);
    if (!Window)
        return;
    Index = FindFormat(Dc, Generic, Double);
    if (!Index)
    {
        skip("%s: no such pixel format\n", Name);
        DestroyWindow(Window);
        return;
    }
    DescribePixelFormat(Dc, Index, sizeof(Format), &Format);
    ok(SetPixelFormat(Dc, Index, &Format), "%s: SetPixelFormat failed, error %lu\n", Name, GetLastError());
    Context = wglCreateContext(Dc);
    ok(Context != NULL, "%s: wglCreateContext failed, error %lu\n", Name, GetLastError());
    if (Context && wglMakeCurrent(Dc, Context))
    {
        glClear(GL_COLOR_BUFFER_BIT);
        CheckSwap(Name, Dc, TRUE, 0);
        CheckLayer(Name, Dc, WGL_SWAP_MAIN_PLANE, TRUE, 0);
        if (Generic)
        {
            CheckLayer(Name, Dc, 0, TRUE, 0);
            CheckLayer(Name, Dc, WGL_SWAP_OVERLAY1, TRUE, 0);
            CheckLayer(Name, Dc, WGL_SWAP_UNDERLAY1, TRUE, 0);
            CheckLayer(Name, Dc, WGL_SWAP_MAIN_PLANE | WGL_SWAP_OVERLAY1, TRUE, 0);
        }
        for (Item = 0; Item < ARRAYSIZE(Swaps); Item++)
        {
            Swaps[Item].hdc = Dc;
            Swaps[Item].uiFlags = WGL_SWAP_MAIN_PLANE;
        }
        CheckMultiple(Name, 0, Swaps, 0, NO_ERROR_SET);
        CheckMultiple(Name, 1, Swaps, 0x1, 0);
        CheckMultiple(Name, WGL_SWAPMULTIPLE_MAX, Swaps, 0xffff, 0);
        CheckMultiple(Name, WGL_SWAPMULTIPLE_MAX + 1, Swaps, 0, ERROR_INVALID_FUNCTION);
        Swaps[1].hdc = None;
        Swaps[3].hdc = NULL;
        CheckMultiple(Name, 5, Swaps, 0x15, 0);
        wglMakeCurrent(NULL, NULL);
    }
    else
        ok(0, "%s: no current context, error %lu\n", Name, GetLastError());
    if (Context)
        wglDeleteContext(Context);
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}

START_TEST(wgl_swap_layers)
{
    WGLSWAP Swap = { NULL, WGL_SWAP_MAIN_PLANE };
    HDC None, Memory;
    HWND Window;

    pwglSwapMultipleBuffers = (void *)GetProcAddress(GetModuleHandleA("opengl32.dll"), "wglSwapMultipleBuffers");
    ok(pwglSwapMultipleBuffers != NULL, "no wglSwapMultipleBuffers\n");
    Window = MakeWindow(&None);
    if (!pwglSwapMultipleBuffers || !Window)
        return;
    CheckWindow(None, TRUE, FALSE);
    CheckWindow(None, TRUE, TRUE);
    CheckWindow(None, FALSE, FALSE);
    CheckWindow(None, FALSE, TRUE);

    CheckWithoutFormat("no DC", NULL, ERROR_INVALID_HANDLE);
    CheckWithoutFormat("no DC handle", (HDC)0x1234, ERROR_INVALID_HANDLE);
    CheckWithoutFormat("no format", None, NO_ERROR_SET);

    Memory = CreateCompatibleDC(NULL);
    ok(Memory != NULL, "CreateCompatibleDC failed, error %lu\n", GetLastError());
    if (Memory)
    {
        Swap.hdc = Memory;
        CheckSwap("memory DC", Memory, TRUE, 0);
        CheckLayer("memory DC", Memory, WGL_SWAP_MAIN_PLANE, FALSE, ERROR_INVALID_PIXEL_FORMAT);
        CheckMultiple("memory DC", 1, &Swap, 0x1, 0);
        DeleteDC(Memory);
    }
    ReleaseDC(Window, None);
    DestroyWindow(Window);
}
