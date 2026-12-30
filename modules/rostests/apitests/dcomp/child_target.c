/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests composition targets of child windows under parents that clip their children
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>

typedef HRESULT (WINAPI *PD3D11CREATEDEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
                                             const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **,
                                             D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *PDCOMPOSITIONCREATEDEVICE)(IDXGIDevice *, REFIID, void **);
typedef HRESULT (WINAPI *PDWMFLUSH)(void);

#define SIZE 200
#define BLUE RGB(0, 0, 255)
#define GREEN RGB(0, 255, 0)
#define RED RGB(255, 0, 0)
#define YELLOW RGB(255, 255, 0)

struct tree
{
    IDCompositionTarget *Target;
    IDCompositionVisual *Visual;
    IDCompositionSurface *Surface;
};

static const WCHAR ClassName[] = L"DCompChildTarget";
static IDCompositionDevice *Composition;
static ID3D11DeviceContext *Context;
static PDWMFLUSH Flush;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HBRUSH Brush;
        RECT Rect;

        BeginPaint(Window, &Paint);
        GetClientRect(Window, &Rect);
        Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));
        FillRect(Paint.hdc, &Rect, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
MakeWindow(HWND Parent, DWORD Style, int X, int Width, COLORREF Color)
{
    HWND Window = CreateWindowExW(Parent ? 0 : WS_EX_TOPMOST, ClassName, L"", Style | (Parent ? WS_CHILD : WS_POPUP),
                                  X, Parent ? 0 : 80, Width, SIZE, Parent, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    SetWindowLongPtrW(Window, GWLP_USERDATA, Color);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    return Window;
}

static void
Compose(HWND Top)
{
    MSG Message;
    HRESULT hr;

    RedrawWindow(Top, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    GdiFlush();
    hr = IDCompositionDevice_Commit(Composition);
    ok(hr == S_OK, "Commit failed, hr %#lx\n", hr);
    hr = IDCompositionDevice_WaitForCommitCompletion(Composition);
    ok(hr == S_OK, "WaitForCommitCompletion failed, hr %#lx\n", hr);
    hr = Flush();
    if (SUCCEEDED(hr))
        hr = Flush();
    ok(hr == S_OK, "DwmFlush failed, hr %#lx\n", hr);
}

static BOOL
MakeTree(HWND Window, COLORREF Color, struct tree *Tree)
{
    static UINT Pixels[SIZE * SIZE];
    ID3D11Texture2D *Texture = NULL;
    D3D11_BOX Box;
    POINT Offset;
    HRESULT hr;
    UINT Index;

    ZeroMemory(Tree, sizeof(*Tree));
    for (Index = 0; Index < SIZE * SIZE; ++Index)
        Pixels[Index] = 0xff000000 | (GetRValue(Color) << 16) | (GetGValue(Color) << 8) | GetBValue(Color);
    hr = IDCompositionDevice_CreateTargetForHwnd(Composition, Window, FALSE, &Tree->Target);
    ok(hr == S_OK, "CreateTargetForHwnd failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateVisual(Composition, &Tree->Visual);
    if (SUCCEEDED(hr))
        hr = IDCompositionDevice_CreateSurface(Composition, SIZE, SIZE, DXGI_FORMAT_B8G8R8A8_UNORM,
                                               DXGI_ALPHA_MODE_PREMULTIPLIED, &Tree->Surface);
    if (SUCCEEDED(hr))
        hr = IDCompositionSurface_BeginDraw(Tree->Surface, NULL, &IID_ID3D11Texture2D, (void **)&Texture, &Offset);
    ok(hr == S_OK, "the surface failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    Box.left = Offset.x;
    Box.top = Offset.y;
    Box.front = 0;
    Box.right = Offset.x + SIZE;
    Box.bottom = Offset.y + SIZE;
    Box.back = 1;
    ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Texture, 0, &Box, Pixels, SIZE * sizeof(UINT), 0);
    ID3D11Texture2D_Release(Texture);
    hr = IDCompositionSurface_EndDraw(Tree->Surface);
    if (SUCCEEDED(hr))
        hr = IDCompositionVisual_SetContent(Tree->Visual, (IUnknown *)Tree->Surface);
    if (SUCCEEDED(hr))
        hr = IDCompositionTarget_SetRoot(Tree->Target, Tree->Visual);
    ok(hr == S_OK, "the tree failed, hr %#lx\n", hr);
    return SUCCEEDED(hr);
}

static void
FreeTree(struct tree *Tree)
{
    if (Tree->Target)
        IDCompositionTarget_Release(Tree->Target);
    if (Tree->Visual)
        IDCompositionVisual_Release(Tree->Visual);
    if (Tree->Surface)
        IDCompositionSurface_Release(Tree->Surface);
    ZeroMemory(Tree, sizeof(*Tree));
}

static void
CheckPixel(unsigned int Line, const char *What, HWND Top, int X, COLORREF Expected)
{
    POINT Point = {X, SIZE / 2};
    COLORREF Color;
    HDC Screen;

    ClientToScreen(Top, &Point);
    Screen = GetDC(NULL);
    Color = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    ok_(__FILE__, Line)(Color == Expected, "%s: x %d has color %06lx, expected %06lx\n", What, X, Color, Expected);
}
#define check_pixel(What, Top, X, Expected) CheckPixel(__LINE__, What, Top, X, Expected)

static void
TestFullChild(DWORD ParentStyle, const char *What)
{
    HWND Top = MakeWindow(NULL, ParentStyle, 80, SIZE, BLUE);
    HWND Child = MakeWindow(Top, 0, 0, SIZE, GREEN);
    struct tree Tree;

    if (MakeTree(Child, RED, &Tree))
    {
        Compose(Top);
        check_pixel(What, Top, 20, RED);
        check_pixel(What, Top, 180, RED);
        ShowWindow(Child, SW_HIDE);
        Compose(Top);
        check_pixel(What, Top, 20, BLUE);
        ShowWindow(Child, SW_SHOWNOACTIVATE);
        Compose(Top);
        check_pixel(What, Top, 20, RED);
    }
    FreeTree(&Tree);
    DestroyWindow(Top);
}

static void
TestHalfChild(void)
{
    HWND Top = MakeWindow(NULL, WS_CLIPCHILDREN, 80, SIZE, BLUE);
    HWND Child = MakeWindow(Top, 0, 0, SIZE / 2, GREEN);
    struct tree Tree;

    if (MakeTree(Child, RED, &Tree))
    {
        Compose(Top);
        check_pixel("half child", Top, 20, RED);
        check_pixel("half child", Top, 180, BLUE);
    }
    FreeTree(&Tree);
    DestroyWindow(Top);
}

static void
TestGrandchild(void)
{
    HWND Top = MakeWindow(NULL, WS_CLIPCHILDREN, 80, SIZE, BLUE);
    HWND Child = MakeWindow(Top, WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, SIZE, GREEN);
    HWND Grandchild = MakeWindow(Child, WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, SIZE, GREEN);
    struct tree Tree;

    if (MakeTree(Grandchild, RED, &Tree))
    {
        Compose(Top);
        check_pixel("grandchild", Top, 20, RED);
        check_pixel("grandchild", Top, 180, RED);
    }
    FreeTree(&Tree);
    DestroyWindow(Top);
}

static void
TestSibling(void)
{
    HWND Top = MakeWindow(NULL, WS_CLIPCHILDREN, 80, SIZE, BLUE);
    HWND Child = MakeWindow(Top, WS_CLIPSIBLINGS, 0, SIZE, BLUE);
    HWND Above = MakeWindow(Top, WS_CLIPSIBLINGS, SIZE / 2, SIZE / 2, GREEN);
    struct tree Tree;

    SetWindowPos(Above, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (MakeTree(Child, RED, &Tree))
    {
        Compose(Top);
        check_pixel("sibling above", Top, 20, RED);
        check_pixel("sibling above", Top, 180, GREEN);
    }
    FreeTree(&Tree);
    DestroyWindow(Top);
}

static void
TestParentTarget(BOOL ChildTarget)
{
    HWND Top = MakeWindow(NULL, WS_CLIPCHILDREN, 80, SIZE, BLUE);
    HWND Child = MakeWindow(Top, 0, 0, SIZE / 2, GREEN);
    struct tree Tree, ChildTree = {0};

    if (MakeTree(Top, YELLOW, &Tree) && (!ChildTarget || MakeTree(Child, RED, &ChildTree)))
    {
        Compose(Top);
        check_pixel(ChildTarget ? "both targets" : "parent target", Top, 20, ChildTarget ? RED : GREEN);
        check_pixel(ChildTarget ? "both targets" : "parent target", Top, 180, YELLOW);
    }
    FreeTree(&ChildTree);
    FreeTree(&Tree);
    DestroyWindow(Top);
}

static void
TestSiblingTargets(BOOL UpperFirst, DWORD Style, const char *What)
{
    HWND Top = MakeWindow(NULL, WS_CLIPCHILDREN, 80, SIZE, BLUE);
    HWND Lower = MakeWindow(Top, Style, 0, SIZE, BLUE);
    HWND Upper = MakeWindow(Top, Style, SIZE / 2, SIZE / 2, BLUE);
    struct tree LowerTree = {0}, UpperTree = {0};
    BOOL Made;

    SetWindowPos(Upper, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (UpperFirst)
        Made = MakeTree(Upper, YELLOW, &UpperTree) && MakeTree(Lower, RED, &LowerTree);
    else
        Made = MakeTree(Lower, RED, &LowerTree) && MakeTree(Upper, YELLOW, &UpperTree);
    if (Made)
    {
        Compose(Top);
        check_pixel(What, Top, 20, RED);
        check_pixel(What, Top, 180, YELLOW);
        SetWindowPos(Lower, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Compose(Top);
        check_pixel(What, Top, 20, RED);
        check_pixel(What, Top, 180, RED);
        SetWindowPos(Upper, HWND_TOP, 0, 0, SIZE, SIZE, SWP_NOACTIVATE);
        Compose(Top);
        check_pixel(What, Top, 20, YELLOW);
        check_pixel(What, Top, 180, YELLOW);
        ShowWindow(Upper, SW_HIDE);
        Compose(Top);
        check_pixel(What, Top, 20, RED);
        check_pixel(What, Top, 180, RED);
    }
    FreeTree(&UpperTree);
    FreeTree(&LowerTree);
    DestroyWindow(Top);
}

static void
TestNestedTargets(BOOL UpperFirst)
{
    HWND Top = MakeWindow(NULL, WS_CLIPCHILDREN, 80, SIZE, BLUE);
    HWND Lower = MakeWindow(Top, WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, SIZE, BLUE);
    HWND Host = MakeWindow(Top, WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, SIZE, BLUE);
    HWND Inner = MakeWindow(Host, WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, SIZE, BLUE);
    struct tree LowerTree = {0}, InnerTree = {0};
    BOOL Made;

    SetWindowPos(Host, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (UpperFirst)
        Made = MakeTree(Inner, YELLOW, &InnerTree) && MakeTree(Lower, RED, &LowerTree);
    else
        Made = MakeTree(Lower, RED, &LowerTree) && MakeTree(Inner, YELLOW, &InnerTree);
    if (Made)
    {
        Compose(Top);
        check_pixel(UpperFirst ? "nested, upper first" : "nested, lower first", Top, 20, YELLOW);
        check_pixel(UpperFirst ? "nested, upper first" : "nested, lower first", Top, 180, YELLOW);
        SetWindowPos(Lower, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Compose(Top);
        check_pixel(UpperFirst ? "nested, upper first" : "nested, lower first", Top, 20, RED);
    }
    FreeTree(&InnerTree);
    FreeTree(&LowerTree);
    DestroyWindow(Top);
}

START_TEST(child_target)
{
    HMODULE D3d11 = LoadLibraryW(L"d3d11.dll"), Dcomp = LoadLibraryW(L"dcomp.dll"), Dwmapi = LoadLibraryW(L"dwmapi.dll");
    PD3D11CREATEDEVICE CreateDevice = D3d11 ? (PD3D11CREATEDEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    PDCOMPOSITIONCREATEDEVICE CreateComposition =
        Dcomp ? (PDCOMPOSITIONCREATEDEVICE)GetProcAddress(Dcomp, "DCompositionCreateDevice") : NULL;
    WNDCLASSW Class = {0};
    ID3D11Device *Device;
    IDXGIDevice *Dxgi;
    HRESULT hr;

    Flush = Dwmapi ? (PDWMFLUSH)GetProcAddress(Dwmapi, "DwmFlush") : NULL;
    if (!CreateDevice || !CreateComposition || !Flush)
    {
        skip("d3d11, dcomp or dwmapi unavailable\n");
        return;
    }
    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ClassName;
    RegisterClassW(&Class);

    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                      D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(hr == S_OK, "D3D11CreateDevice failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    ok(hr == S_OK, "IDXGIDevice failed, hr %#lx\n", hr);
    hr = CreateComposition(Dxgi, &IID_IDCompositionDevice, (void **)&Composition);
    ok(hr == S_OK, "DCompositionCreateDevice failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestFullChild(0, "full child");
        TestFullChild(WS_CLIPCHILDREN, "full child, clipped children");
        TestHalfChild();
        TestGrandchild();
        TestSibling();
        TestParentTarget(FALSE);
        TestParentTarget(TRUE);
        TestSiblingTargets(FALSE, WS_CLIPSIBLINGS, "siblings, lower first");
        TestSiblingTargets(TRUE, WS_CLIPSIBLINGS, "siblings, upper first");
        TestNestedTargets(FALSE);
        TestNestedTargets(TRUE);
        IDCompositionDevice_Release(Composition);
    }
    IDXGIDevice_Release(Dxgi);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
    UnregisterClassW(ClassName, Class.hInstance);
}
