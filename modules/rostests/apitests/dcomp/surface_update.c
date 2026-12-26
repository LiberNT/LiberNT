/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests what composition surfaces keep over partial updates and a new size, and drawing on them with GDI
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <winuser.h>
#include <wingdi.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#define RESIZE_SURFACE 3 /* in function table 3 */
#define SIDE 240
#define CELL 40
#define CELLS (SIDE / CELL)

static const GUID IID_Device = {0xc37ea93a, 0xe7aa, 0x450d, {0xb1, 0x6f, 0x97, 0x46, 0xcb, 0x04, 0x07, 0xf3}};

typedef HRESULT (STDMETHODCALLTYPE *PLAIN_CALL)(void *);
typedef HRESULT (STDMETHODCALLTYPE *OBJECT_CALL)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *CREATE_VISUAL)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *CREATE_TARGET)(void *, HWND, BOOL, void *);
typedef HRESULT (STDMETHODCALLTYPE *CREATE_SURFACE)(void *, UINT, UINT, DXGI_FORMAT, UINT, void *);
typedef HRESULT (STDMETHODCALLTYPE *BEGIN_DRAW)(void *, const RECT *, REFIID, void *, POINT *);

#define CALL(Type, Object, Slot, ...) ((Type)(*(void ***)(Object))[Slot])(Object, ##__VA_ARGS__)

enum { DeviceCommit = 3, DeviceWait = 4, DeviceCreateTarget = 6, DeviceCreateVisual = 7, DeviceCreateSurface = 8 };
enum { TargetSetRoot = 3, SurfaceBeginDraw = 3, SurfaceEndDraw = 4, VisualSetContent = 15 };

static HWND Window;
static ID3D11Device *D3dDevice;
static ID3D11DeviceContext *Context;
static void *Device;
static HRESULT (WINAPI *pDwmFlush)(void);
static DWORD Expected[CELLS * 2][CELLS * 2];

static HRESULT Fill(void *Surface, int X, int Y, int Width, int Height, DWORD Color)
{
    RECT Rect = { X, Y, X + Width, Y + Height };
    ID3D11Texture2D *Texture;
    D3D11_BOX Box;
    DWORD *Pixels;
    POINT Offset;
    HRESULT hr;
    int i;

    hr = CALL(BEGIN_DRAW, Surface, SurfaceBeginDraw, &Rect, &IID_ID3D11Texture2D, &Texture, &Offset);
    if (FAILED(hr))
        return hr;
    Pixels = HeapAlloc(GetProcessHeap(), 0, Width * Height * sizeof(*Pixels));
    for (i = 0; i < Width * Height; i++)
        Pixels[i] = 0xff000000 | Color;
    Box.left = Offset.x;
    Box.top = Offset.y;
    Box.front = 0;
    Box.right = Offset.x + Width;
    Box.bottom = Offset.y + Height;
    Box.back = 1;
    ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Texture, 0, &Box, Pixels, Width * sizeof(*Pixels), 0);
    HeapFree(GetProcessHeap(), 0, Pixels);
    ID3D11Texture2D_Release(Texture);
    return CALL(PLAIN_CALL, Surface, SurfaceEndDraw);
}

static void FillCell(void *Surface, int Column, int Row, DWORD Color)
{
    HRESULT hr = Fill(Surface, Column * CELL, Row * CELL, CELL, CELL, Color);

    ok(hr == S_OK, "cell %d,%d: got 0x%08lx\n", Column, Row, hr);
    Expected[Row][Column] = Color;
}

static void Commit(void)
{
    HRESULT hr = CALL(PLAIN_CALL, Device, DeviceCommit);

    ok(hr == S_OK, "got 0x%08lx\n", hr);
}

static void Check(const char *Case, int Columns, int Rows)
{
    HDC Dc = GetDC(NULL);
    COLORREF Color;
    int Column, Row;
    DWORD Want;
    POINT Pt;

    CALL(PLAIN_CALL, Device, DeviceWait);
    pDwmFlush();
    pDwmFlush();
    for (Row = 0; Row < Rows; Row++)
    {
        for (Column = 0; Column < Columns; Column++)
        {
            Pt.x = Column * CELL + CELL / 2;
            Pt.y = Row * CELL + CELL / 2;
            ClientToScreen(Window, &Pt);
            Color = GetPixel(Dc, Pt.x, Pt.y);
            Want = Expected[Row][Column];
            ok(Color == RGB((Want >> 16) & 0xff, (Want >> 8) & 0xff, Want & 0xff), "%s, cell %d,%d: got %06lx, not %06lx\n",
               Case, Column, Row, Color, Want);
        }
    }
    ReleaseDC(NULL, Dc);
}

static void FillAll(void *Surface, int Columns, int Rows, DWORD Color)
{
    HRESULT hr = Fill(Surface, 0, 0, Columns * CELL, Rows * CELL, Color);
    int Column, Row;

    ok(hr == S_OK, "got 0x%08lx\n", hr);
    for (Row = 0; Row < Rows; Row++)
        for (Column = 0; Column < Columns; Column++)
            Expected[Row][Column] = Color;
}

static void ExpectBackground(int Columns, int Rows)
{
    int Column, Row;

    for (Row = 0; Row < Rows; Row++)
        for (Column = 0; Column < Columns; Column++)
            Expected[Row][Column] = 0xffffff;
}

static DWORD NextColor(void)
{
    static DWORD State = 0x2b;

    State = State * 1664525 + 1013904223;
    return (State >> 8) & 0xf0f0f0;
}

static void Test_PartialUpdates(void *Surface)
{
    int i;

    FillAll(Surface, CELLS, CELLS, 0x305070);
    Commit();
    Check("the first frame", CELLS, CELLS);

    /* One cell for each frame, as an application does that redraws only what changed */
    for (i = 0; i < CELLS * CELLS; i++)
    {
        FillCell(Surface, (i * 7) % CELLS, (i * 5 / CELLS) % CELLS, NextColor());
        Commit();
        if (i % 6 == 5)
            Check("single cells", CELLS, CELLS);
    }

    /* A cell that always changes must not push out one that changed once */
    FillCell(Surface, 1, 4, 0xf01020);
    FillCell(Surface, 5, 5, NextColor());
    Commit();
    for (i = 0; i < 9; i++)
    {
        FillCell(Surface, 5, 5, NextColor());
        Commit();
        Check("a busy cell", CELLS, CELLS);
    }

    /* Several updates for one frame, also of the same cell */
    for (i = 0; i < CELLS; i++)
    {
        FillCell(Surface, i, 2, NextColor());
        FillCell(Surface, CELLS - 1 - i, 3, NextColor());
        FillCell(Surface, i, 2, NextColor());
    }
    Commit();
    Check("many updates at once", CELLS, CELLS);

    /* Nothing new */
    Commit();
    Commit();
    Check("empty commits", CELLS, CELLS);
}

static void Test_Resize(void *Surface)
{
    const void *const *(WINAPI *pGetFunctionTableById)(ULONG, ULONG *, ULONG *);
    HMODULE Module = LoadLibraryW(L"Microsoft.Internal.FrameworkUdk.System.dll");
    HRESULT (WINAPI *pResize)(void *, UINT, UINT);
    ULONG Size, Version;
    HRESULT hr;

    ok(Module != NULL, "the framework functions are missing, error %lu\n", GetLastError());
    if (!Module)
        return;
    pGetFunctionTableById = (void *)GetProcAddress(Module, "GetFunctionTableById");
    pResize = (void *)pGetFunctionTableById(3, &Size, &Version)[RESIZE_SURFACE];

    hr = pResize(Surface, SIDE, SIDE);
    ok(hr == S_OK, "got 0x%08lx for the same size\n", hr);
    Commit();
    ExpectBackground(CELLS, CELLS);
    Check("the same size", CELLS, CELLS);
    FillAll(Surface, CELLS, CELLS, 0x608020);
    FillCell(Surface, 2, 2, 0x2010f0);
    Commit();
    Check("the same size, drawn again", CELLS, CELLS);

    hr = pResize(Surface, SIDE + CELL, SIDE + 2 * CELL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = Fill(Surface, SIDE + CELL, 0, CELL, CELL, 0);
    ok(hr == E_INVALIDARG, "got 0x%08lx outside of the new size\n", hr);
    Commit();
    ExpectBackground(CELLS + 1, CELLS + 2);
    Check("a larger size, not drawn", CELLS + 1, CELLS + 2);
    FillAll(Surface, CELLS + 1, CELLS + 2, 0x104060);
    Commit();
    Check("a larger size", CELLS + 1, CELLS + 2);
    FillCell(Surface, CELLS, CELLS + 1, 0x80f010);
    Commit();
    FillCell(Surface, 0, 0, 0xf08010);
    Commit();
    Check("updates of the larger size", CELLS + 1, CELLS + 2);

    hr = pResize(Surface, 2 * CELL, 3 * CELL);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = Fill(Surface, 2 * CELL, 0, CELL, CELL, 0);
    ok(hr == E_INVALIDARG, "got 0x%08lx outside of the smaller size\n", hr);
    Commit();
    ExpectBackground(CELLS, CELLS);
    Check("a smaller size, not drawn", CELLS, CELLS);
    FillAll(Surface, 2, 3, 0x9040c0);
    Commit();
    FillCell(Surface, 1, 2, 0x10c0f0);
    Commit();
    Check("a smaller size", 2, 3);
}

/* The title bar of the Windows App SDK is drawn this way */
static HRESULT FillWithGdi(void *Surface, int X, int Y, int Width, int Height, DWORD Color)
{
    RECT Rect = { X, Y, X + Width, Y + Height };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), Width, -Height, 1, 32, BI_RGB } };
    static DWORD Pixels[CELL * CELL];
    IDXGISurface1 *Dxgi;
    HRESULT hr, hrEnd;
    HDC Dc = NULL;
    POINT Offset;
    int i;

    for (i = 0; i < Width * Height; i++)
        Pixels[i] = 0xff000000 | Color;
    hr = CALL(BEGIN_DRAW, Surface, SurfaceBeginDraw, &Rect, &IID_IDXGISurface1, &Dxgi, &Offset);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return hr;
    hr = IDXGISurface1_GetDC(Dxgi, FALSE, &Dc);
    if (SUCCEEDED(hr))
    {
        ok(Dc != NULL, "no DC\n");
        i = SetDIBitsToDevice(Dc, Offset.x, Offset.y, Width, Height, 0, 0, 0, Height, Pixels, &Info, DIB_RGB_COLORS);
        ok(i == Height, "got %d\n", i);
        hr = IDXGISurface1_ReleaseDC(Dxgi, NULL);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
    }
    IDXGISurface1_Release(Dxgi);
    hrEnd = CALL(PLAIN_CALL, Surface, SurfaceEndDraw);
    ok(hrEnd == S_OK, "got 0x%08lx\n", hrEnd);
    return hr;
}

static void Test_Gdi(void *Surface)
{
    static const struct
    {
        DXGI_FORMAT Format;
        HRESULT Result;
    } Formats[] =
    {
        { DXGI_FORMAT_B8G8R8A8_UNORM, S_OK },
        { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_ERROR_INVALID_CALL },
        { DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_ERROR_INVALID_CALL },
    };
    void *Other;
    HRESULT hr;
    UINT i;

    FillAll(Surface, CELLS, CELLS, 0x305070);
    Commit();
    for (i = 0; i < CELLS; i++)
    {
        Expected[i][CELLS - 1 - i] = NextColor();
        hr = FillWithGdi(Surface, (CELLS - 1 - i) * CELL, i * CELL, CELL, CELL, Expected[i][CELLS - 1 - i]);
        ok(hr == S_OK, "cell %u: got 0x%08lx\n", i, hr);
        Commit();
    }
    Check("cells drawn with GDI", CELLS, CELLS);

    for (i = 0; i < ARRAYSIZE(Formats); i++)
    {
        hr = CALL(CREATE_SURFACE, Device, DeviceCreateSurface, CELL, CELL, Formats[i].Format, 1, &Other);
        ok(hr == S_OK, "format %d: got 0x%08lx\n", Formats[i].Format, hr);
        if (FAILED(hr))
            continue;
        hr = FillWithGdi(Other, 0, 0, CELL, CELL, 0x102030);
        ok(hr == Formats[i].Result, "format %d: got 0x%08lx\n", Formats[i].Format, hr);
        IUnknown_Release((IUnknown *)Other);
    }
}

static void Test_SrgbFormats(void)
{
    static const DXGI_FORMAT Formats[] = { DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB };
    HRESULT (STDMETHODCALLTYPE *pCreateSurface)(void *, UINT, UINT, DXGI_FORMAT, UINT, void **) =
        (void *)(*(void ***)Device)[DeviceCreateSurface];
    UINT i, Alpha;

    for (i = 0; i < ARRAYSIZE(Formats); i++)
    {
        for (Alpha = DXGI_ALPHA_MODE_UNSPECIFIED; Alpha <= DXGI_ALPHA_MODE_IGNORE; Alpha++)
        {
            void *Other = (void *)(ULONG_PTR)0xdeadbeef;
            HRESULT hr = pCreateSurface(Device, CELL, CELL, Formats[i], Alpha, &Other);

            ok(hr == E_INVALIDARG, "format %d, alpha mode %u: got 0x%08lx\n", Formats[i], Alpha, hr);
            ok(Other == NULL, "format %d, alpha mode %u: got surface %p\n", Formats[i], Alpha, Other);
            if (SUCCEEDED(hr))
                IUnknown_Release((IUnknown *)Other);
        }
    }
}

START_TEST(surface_update)
{
    HRESULT (WINAPI *pCreateDevice)(IDXGIDevice *, REFIID, void **);
    void *Target = NULL, *Visual = NULL, *Surface = NULL;
    WNDCLASSW Class = { 0 };
    IDXGIDevice *Dxgi;
    HRESULT hr;

    pCreateDevice = (void *)GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateDevice");
    pDwmFlush = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"surface_update";
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, L"surface_update", NULL, WS_POPUP | WS_VISIBLE, 40, 40, 400, 400, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "error %lu\n", GetLastError());
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW | RDW_UPDATENOW);

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &D3dDevice,
                           NULL, &Context);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ID3D11Device_QueryInterface(D3dDevice, &IID_IDXGIDevice, (void **)&Dxgi);
    hr = pCreateDevice(Dxgi, &IID_Device, &Device);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CALL(CREATE_TARGET, Device, DeviceCreateTarget, Window, TRUE, &Target);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(CREATE_VISUAL, Device, DeviceCreateVisual, &Visual);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = CALL(CREATE_SURFACE, Device, DeviceCreateSurface, SIDE, SIDE, DXGI_FORMAT_B8G8R8A8_UNORM, 1, &Surface);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    CALL(OBJECT_CALL, Visual, VisualSetContent, Surface);
    CALL(OBJECT_CALL, Target, TargetSetRoot, Visual);

    Test_PartialUpdates(Surface);
    Test_Gdi(Surface);
    Test_SrgbFormats();
    Test_Resize(Surface);

    IUnknown_Release((IUnknown *)Surface);
    IUnknown_Release((IUnknown *)Visual);
    IUnknown_Release((IUnknown *)Target);
    IUnknown_Release((IUnknown *)Device);
    DestroyWindow(Window);
}
