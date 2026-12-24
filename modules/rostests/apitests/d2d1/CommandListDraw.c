/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests drawing into command lists and the lock of a WIC bitmap that is drawn to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <wincodec.h>

#define SIDE 8

static const D2D1_COLOR_F Red = { 1.0f, 0.0f, 0.0f, 1.0f };
static const D2D1_COLOR_F Blue = { 0.0f, 0.0f, 1.0f, 1.0f };

static ID2D1Bitmap1 *
CreateContextBitmap(ID2D1DeviceContext *Context, D2D1_BITMAP_OPTIONS Options)
{
    D2D1_BITMAP_PROPERTIES1 Desc = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f };
    D2D1_SIZE_U Size = { SIDE, SIDE };
    ID2D1Bitmap1 *Bitmap = NULL;
    HRESULT hr;

    Desc.bitmapOptions = Options;
    hr = ID2D1DeviceContext_CreateBitmap(Context, Size, NULL, 0, &Desc, &Bitmap);
    ok(hr == S_OK, "CreateBitmap returned 0x%08lx\n", hr);
    return Bitmap;
}

static void
CheckBitmap(ID2D1DeviceContext *Context, ID2D1Bitmap1 *Bitmap, UINT32 Inside, UINT32 Outside, const char *Name)
{
    ID2D1Bitmap1 *Copy = CreateContextBitmap(Context, D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW);
    D2D1_MAPPED_RECT Map;
    UINT X, Y;
    HRESULT hr;

    if (!Copy)
        return;
    hr = ID2D1Bitmap1_CopyFromBitmap(Copy, NULL, (ID2D1Bitmap *)Bitmap, NULL);
    ok(hr == S_OK, "%s: CopyFromBitmap returned 0x%08lx\n", Name, hr);
    hr = ID2D1Bitmap1_Map(Copy, D2D1_MAP_OPTIONS_READ, &Map);
    ok(hr == S_OK, "%s: Map returned 0x%08lx\n", Name, hr);
    if (SUCCEEDED(hr))
    {
        for (Y = 0; Y < SIDE; ++Y)
        {
            for (X = 0; X < SIDE; ++X)
            {
                UINT32 Pixel = *(const UINT32 *)(Map.bits + Y * Map.pitch + X * 4);
                UINT32 Expected = X >= 2 && X < 6 && Y >= 2 && Y < 6 ? Inside : Outside;

                ok(Pixel == Expected, "%s: pixel (%u,%u) is 0x%08x, expected 0x%08x\n", Name, X, Y, Pixel, Expected);
            }
        }
        ID2D1Bitmap1_Unmap(Copy);
    }
    ID2D1Bitmap1_Release(Copy);
}

static void
TestDraw(ID2D1Factory1 *Factory, ID2D1Device *Device)
{
    static const D2D1_RECT_F Rect = { 2.0f, 2.0f, 6.0f, 6.0f };
    ID2D1DeviceContext *Context = NULL;
    ID2D1Bitmap1 *Bitmap;
    ID2D1SolidColorBrush *Brush = NULL;
    ID2D1CommandList *List = NULL;
    ID2D1Image *Target;
    D2D1_TAG Tag1, Tag2;
    HRESULT hr;

    hr = ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Context);
    ok(hr == S_OK, "CreateDeviceContext returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = ID2D1DeviceContext_CreateSolidColorBrush(Context, &Red, NULL, &Brush);
    ok(hr == S_OK, "CreateSolidColorBrush returned 0x%08lx\n", hr);
    hr = ID2D1DeviceContext_CreateCommandList(Context, &List);
    ok(hr == S_OK, "CreateCommandList returned 0x%08lx\n", hr);
    Bitmap = CreateContextBitmap(Context, D2D1_BITMAP_OPTIONS_TARGET);
    if (!Brush || !List || !Bitmap)
        return;

    ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)List);
    ID2D1DeviceContext_BeginDraw(Context);
    ID2D1DeviceContext_FillRectangle(Context, &Rect, (ID2D1Brush *)Brush);
    hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
    ok(hr == S_OK, "EndDraw on a command list returned 0x%08lx\n", hr);
    hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
    ok(hr == D2DERR_WRONG_STATE, "A second EndDraw returned 0x%08lx\n", hr);

    ID2D1DeviceContext_BeginDraw(Context);
    ID2D1DeviceContext_SetTags(Context, 11, 22);
    ID2D1DeviceContext_PopAxisAlignedClip(Context);
    Tag1 = Tag2 = 0;
    hr = ID2D1DeviceContext_EndDraw(Context, &Tag1, &Tag2);
    ok(hr == D2DERR_PUSH_POP_UNBALANCED, "EndDraw after a stray pop returned 0x%08lx\n", hr);
    ok(Tag1 == 11 && Tag2 == 22, "EndDraw after a stray pop gave tags %lu and %lu\n", (ULONG)Tag1, (ULONG)Tag2);
    ID2D1DeviceContext_SetTags(Context, 0, 0);
    ID2D1CommandList_Release(List);

    List = NULL;
    hr = ID2D1DeviceContext_CreateCommandList(Context, &List);
    ok(hr == S_OK, "CreateCommandList returned 0x%08lx\n", hr);
    ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)List);
    ID2D1DeviceContext_BeginDraw(Context);
    ID2D1DeviceContext_FillRectangle(Context, &Rect, (ID2D1Brush *)Brush);
    hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
    ok(hr == S_OK, "EndDraw on a new command list returned 0x%08lx\n", hr);
    hr = ID2D1CommandList_Close(List);
    ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
    Target = (ID2D1Image *)0xdeadbeef;
    ID2D1DeviceContext_GetTarget(Context, &Target);
    ok(Target == NULL, "The closed command list is still the target\n");
    if (Target && Target != (ID2D1Image *)0xdeadbeef)
        ID2D1Image_Release(Target);

    ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)Bitmap);
    ID2D1DeviceContext_BeginDraw(Context);
    ID2D1DeviceContext_Clear(Context, &Blue);
    ID2D1DeviceContext_DrawImage(Context, (ID2D1Image *)List, NULL, NULL, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                                 D2D1_COMPOSITE_MODE_SOURCE_OVER);
    hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
    ok(hr == S_OK, "Drawing the command list returned 0x%08lx\n", hr);
    CheckBitmap(Context, Bitmap, 0xffff0000, 0xff0000ff, "Command list");

    ID2D1CommandList_Release(List);
    ID2D1Bitmap1_Release(Bitmap);
    ID2D1SolidColorBrush_Release(Brush);
    ID2D1DeviceContext_Release(Context);
}

typedef enum _LIST_KIND
{
    LIST_FILL,
    LIST_CLEAR,
    LIST_COPY_BLEND,
    LIST_TRANSFORM,
    LIST_NESTED,
    LIST_CLIP,
    LIST_LAYER,
    LIST_KINDS
} LIST_KIND;

static ID2D1CommandList *
RecordList(ID2D1DeviceContext *Context, ID2D1Brush *Brush, LIST_KIND Kind)
{
    static const D2D1_COLOR_F Half = { 0.0f, 1.0f, 0.0f, 0.5f };
    static const D2D1_RECT_F Rect = { 1.0f, 1.0f, 3.0f, 4.0f };
    static const D2D1_RECT_F Clip = { 2.0f, 0.0f, 8.0f, 3.0f };
    D2D1_MATRIX_3X2_F Move = { { { 1.0f, 0.0f, 0.0f, 1.0f, 2.0f, 1.0f } } }, Old;
    D2D1_LAYER_PARAMETERS1 Layer = { { 0.0f, 0.0f, 8.0f, 8.0f }, NULL, D2D1_ANTIALIAS_MODE_ALIASED,
                                     { { { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f } } }, 0.5f };
    ID2D1CommandList *List = NULL, *Inner = NULL;
    D2D1_POINT_2F Offset = { 1.0f, 2.0f };
    ID2D1Image *Target = NULL;
    HRESULT hr;

    if (Kind == LIST_NESTED)
        Inner = RecordList(Context, Brush, LIST_FILL);
    ID2D1DeviceContext_GetTransform(Context, &Old);
    ID2D1DeviceContext_GetTarget(Context, &Target);
    hr = ID2D1DeviceContext_CreateCommandList(Context, &List);
    ok(hr == S_OK, "List %u: CreateCommandList returned 0x%08lx\n", Kind, hr);
    ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)List);
    ID2D1DeviceContext_BeginDraw(Context);
    if (Kind == LIST_CLEAR)
        ID2D1DeviceContext_Clear(Context, &Half);
    if (Kind == LIST_COPY_BLEND)
        ID2D1DeviceContext_SetPrimitiveBlend(Context, D2D1_PRIMITIVE_BLEND_COPY);
    if (Kind == LIST_TRANSFORM)
        ID2D1DeviceContext_SetTransform(Context, &Move);
    if (Kind == LIST_CLIP)
        ID2D1DeviceContext_PushAxisAlignedClip(Context, &Clip, D2D1_ANTIALIAS_MODE_ALIASED);
    if (Kind == LIST_LAYER)
        ID2D1DeviceContext_PushLayer(Context, &Layer, NULL);
    if (Kind == LIST_NESTED)
        ID2D1DeviceContext_DrawImage(Context, (ID2D1Image *)Inner, &Offset, NULL,
                                     D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    else
        ID2D1DeviceContext_FillRectangle(Context, &Rect, Brush);
    if (Kind == LIST_CLIP)
        ID2D1DeviceContext_PopAxisAlignedClip(Context);
    if (Kind == LIST_LAYER)
        ID2D1DeviceContext_PopLayer(Context);
    ID2D1DeviceContext_SetPrimitiveBlend(Context, D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
    ok(hr == S_OK, "List %u: EndDraw returned 0x%08lx\n", Kind, hr);
    hr = ID2D1CommandList_Close(List);
    ok(hr == S_OK, "List %u: Close returned 0x%08lx\n", Kind, hr);
    ID2D1DeviceContext_SetTransform(Context, &Old);
    ID2D1DeviceContext_SetTarget(Context, Target);
    if (Target)
        ID2D1Image_Release(Target);
    if (Inner)
        ID2D1CommandList_Release(Inner);
    return List;
}

static BOOL
Near(UINT32 Left, UINT32 Right)
{
    UINT Shift;

    for (Shift = 0; Shift < 32; Shift += 8)
    {
        if (abs((int)(Left >> Shift & 0xff) - (int)(Right >> Shift & 0xff)) > 1)
            return FALSE;
    }
    return TRUE;
}

static UINT32
ExpectedPixel(LIST_KIND Kind, int X, int Y)
{
    BOOL Fill = X >= 1 && X < 3 && Y >= 1 && Y < 4;

    if (Kind == LIST_TRANSFORM)
        Fill = X >= 3 && X < 5 && Y >= 2 && Y < 5;
    if (Kind == LIST_NESTED)
        Fill = X >= 2 && X < 4 && Y >= 3 && Y < 6;
    if (Kind == LIST_CLIP)
        Fill = Fill && X >= 2 && Y < 3;
    if (Kind == LIST_CLEAR)
        return Fill ? 0xff804040 : 0xff008080;
    if (Kind == LIST_COPY_BLEND)
        return Fill ? 0xff7f0080 : 0xff0000ff;
    if (Kind == LIST_LAYER)
        return Fill ? 0xff4000bf : 0xff0000ff;
    return Fill ? 0xff800080 : 0xff0000ff;
}

static void
TestReplay(ID2D1Device *Device)
{
    static const D2D1_COLOR_F HalfRed = { 1.0f, 0.0f, 0.0f, 0.5f };
    static const D2D1_POINT_2F Offset = { 2.0f, 1.0f };
    static const D2D1_RECT_F Source = { 2.0f, 1.0f, 5.0f, 5.0f };
    D2D1_MATRIX_3X2_F Shift = { { { 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f } } }, After;
    ID2D1DeviceContext *Context = NULL;
    ID2D1Bitmap1 *Bitmap, *Copy;
    ID2D1SolidColorBrush *Brush = NULL;
    ID2D1CommandList *List;
    D2D1_MAPPED_RECT Map;
    UINT Kind, Mode;
    int X, Y, Left, Top;
    HRESULT hr;

    hr = ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Context);
    ok(hr == S_OK, "CreateDeviceContext returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = ID2D1DeviceContext_CreateSolidColorBrush(Context, &HalfRed, NULL, &Brush);
    ok(hr == S_OK, "CreateSolidColorBrush returned 0x%08lx\n", hr);
    Bitmap = CreateContextBitmap(Context, D2D1_BITMAP_OPTIONS_TARGET);
    Copy = CreateContextBitmap(Context, D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW);
    if (!Brush || !Bitmap || !Copy)
        return;

    for (Kind = 0; Kind < LIST_KINDS; ++Kind)
    {
        List = RecordList(Context, (ID2D1Brush *)Brush, Kind);
        for (Mode = 0; Mode < 8; ++Mode)
        {
            ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)Bitmap);
            ID2D1DeviceContext_BeginDraw(Context);
            ID2D1DeviceContext_Clear(Context, &Blue);
            if (Mode & 4)
                ID2D1DeviceContext_SetTransform(Context, &Shift);
            ID2D1DeviceContext_DrawImage(Context, (ID2D1Image *)List, Mode & 1 ? &Offset : NULL,
                                         Mode & 2 ? &Source : NULL, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                                         D2D1_COMPOSITE_MODE_SOURCE_OVER);
            ok(ID2D1DeviceContext_GetPrimitiveBlend(Context) == D2D1_PRIMITIVE_BLEND_SOURCE_OVER,
               "List %u, mode %u: the primitive blend changed\n", Kind, Mode);
            ID2D1DeviceContext_GetTransform(Context, &After);
            ok(After._31 == (Mode & 4 ? 1.0f : 0.0f) && After._32 == (Mode & 4 ? 1.0f : 0.0f),
               "List %u, mode %u: the transform moved to %.2f, %.2f\n", Kind, Mode, After._31, After._32);
            Shift._31 = Shift._32 = 0.0f;
            ID2D1DeviceContext_SetTransform(Context, &Shift);
            Shift._31 = Shift._32 = 1.0f;
            hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
            ok(hr == S_OK, "List %u, mode %u: EndDraw returned 0x%08lx\n", Kind, Mode, hr);

            Left = (Mode & 1 ? 2 : 0) + (Mode & 4 ? 1 : 0) - (Mode & 2 ? 2 : 0);
            Top = (Mode & 1 ? 1 : 0) + (Mode & 4 ? 1 : 0) - (Mode & 2 ? 1 : 0);
            ID2D1Bitmap1_CopyFromBitmap(Copy, NULL, (ID2D1Bitmap *)Bitmap, NULL);
            hr = ID2D1Bitmap1_Map(Copy, D2D1_MAP_OPTIONS_READ, &Map);
            ok(hr == S_OK, "List %u, mode %u: Map returned 0x%08lx\n", Kind, Mode, hr);
            if (FAILED(hr))
                continue;
            for (Y = 0; Y < SIDE; ++Y)
            {
                for (X = 0; X < SIDE; ++X)
                {
                    UINT32 Pixel = *(const UINT32 *)(Map.bits + Y * Map.pitch + X * 4), Expected;
                    int U = X - Left, V = Y - Top;

                    Expected = ExpectedPixel(Kind, U, V);
                    if (Mode & 2 && !(U >= 2 && U < 5 && V >= 1 && V < 5))
                        Expected = 0xff0000ff;
                    ok(Near(Pixel, Expected), "List %u, mode %u: pixel (%d,%d) is 0x%08x, expected 0x%08x\n",
                       Kind, Mode, X, Y, Pixel, Expected);
                }
            }
            ID2D1Bitmap1_Unmap(Copy);
        }
        ID2D1CommandList_Release(List);
    }

    ID2D1Bitmap1_Release(Copy);
    ID2D1Bitmap1_Release(Bitmap);
    ID2D1SolidColorBrush_Release(Brush);
    ID2D1DeviceContext_Release(Context);
}

static void
TestStates(ID2D1Device *Device)
{
    static const D2D1_RECT_F Rect = { 0.0f, 0.0f, 4.0f, 4.0f };
    ID2D1DeviceContext *Context = NULL;
    ID2D1CommandList *List = NULL, *Open = NULL;
    ID2D1Bitmap1 *Bitmap;
    ID2D1Image *Target;
    UINT Kind;
    HRESULT hr;

    hr = ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Context);
    ok(hr == S_OK, "CreateDeviceContext returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    Bitmap = CreateContextBitmap(Context, D2D1_BITMAP_OPTIONS_TARGET);
    hr = ID2D1DeviceContext_CreateCommandList(Context, &Open);
    ok(hr == S_OK, "CreateCommandList returned 0x%08lx\n", hr);

    for (Kind = 0; Kind < 2; ++Kind)
    {
        hr = ID2D1DeviceContext_CreateCommandList(Context, &List);
        ok(hr == S_OK, "CreateCommandList returned 0x%08lx\n", hr);
        Target = Kind ? (ID2D1Image *)List : (ID2D1Image *)Bitmap;
        ID2D1DeviceContext_SetTarget(Context, Target);

        hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
        ok(hr == D2DERR_WRONG_STATE, "Target %u: EndDraw without BeginDraw returned 0x%08lx\n", Kind, hr);

        ID2D1DeviceContext_BeginDraw(Context);
        ID2D1DeviceContext_PushAxisAlignedClip(Context, &Rect, D2D1_ANTIALIAS_MODE_ALIASED);
        hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
        ok(hr == D2DERR_PUSH_POP_UNBALANCED, "Target %u: EndDraw with a clip left returned 0x%08lx\n", Kind, hr);

        ID2D1DeviceContext_BeginDraw(Context);
        hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
        ok(hr == S_OK, "Target %u: EndDraw after an unbalanced one returned 0x%08lx\n", Kind, hr);

        ID2D1DeviceContext_BeginDraw(Context);
        ID2D1DeviceContext_PushAxisAlignedClip(Context, &Rect, D2D1_ANTIALIAS_MODE_ALIASED);
        ID2D1DeviceContext_PopLayer(Context);
        hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
        ok(hr == D2DERR_POP_CALL_DID_NOT_MATCH_PUSH, "Target %u: EndDraw after a wrong pop returned 0x%08lx\n",
           Kind, hr);

        ID2D1DeviceContext_BeginDraw(Context);
        ID2D1DeviceContext_PopLayer(Context);
        hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
        ok(hr == D2DERR_PUSH_POP_UNBALANCED, "Target %u: EndDraw after a stray PopLayer returned 0x%08lx\n",
           Kind, hr);
        ID2D1DeviceContext_SetTarget(Context, NULL);
        ID2D1CommandList_Release(List);
    }

    ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)Bitmap);
    ID2D1DeviceContext_BeginDraw(Context);
    ID2D1DeviceContext_DrawImage(Context, (ID2D1Image *)Open, NULL, NULL, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                                 D2D1_COMPOSITE_MODE_SOURCE_OVER);
    hr = ID2D1DeviceContext_EndDraw(Context, NULL, NULL);
    ok(hr == D2DERR_WRONG_STATE, "Drawing an open command list returned 0x%08lx\n", hr);

    ID2D1CommandList_Release(Open);
    ID2D1Bitmap1_Release(Bitmap);
    ID2D1DeviceContext_Release(Context);
}

static void
TestWicLock(ID2D1Factory1 *Factory)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = { D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                            { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED } };
    WICRect Rect = { 0, 0, SIDE, SIDE };
    ID2D1RenderTarget *Target = NULL;
    IWICImagingFactory *Wic = NULL;
    IWICBitmap *Bitmap = NULL;
    IWICBitmapLock *Lock;
    UINT Size, Index, Round;
    BYTE *Data;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&Wic);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IWICImagingFactory_CreateBitmap(Wic, SIDE, SIDE, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand,
                                         &Bitmap);
    ok(hr == S_OK, "CreateBitmap returned 0x%08lx\n", hr);
    hr = ID2D1Factory1_CreateWicBitmapRenderTarget(Factory, Bitmap, &Props, &Target);
    ok(hr == S_OK, "CreateWicBitmapRenderTarget returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    for (Round = 0; Round < 2; ++Round)
    {
        ID2D1RenderTarget_BeginDraw(Target);
        ID2D1RenderTarget_Clear(Target, Round ? &Blue : &Red);
        Lock = NULL;
        hr = IWICBitmap_Lock(Bitmap, &Rect, WICBitmapLockRead, &Lock);
        ok(hr == WINCODEC_ERR_ALREADYLOCKED, "Round %u: Lock while drawing returned 0x%08lx\n", Round, hr);
        if (Lock)
            IWICBitmapLock_Release(Lock);
        hr = ID2D1RenderTarget_EndDraw(Target, NULL, NULL);
        ok(hr == S_OK, "Round %u: EndDraw returned 0x%08lx\n", Round, hr);

        Lock = NULL;
        hr = IWICBitmap_Lock(Bitmap, &Rect, WICBitmapLockRead, &Lock);
        ok(hr == S_OK, "Round %u: Lock after drawing returned 0x%08lx\n", Round, hr);
        if (FAILED(hr))
            continue;
        hr = IWICBitmapLock_GetDataPointer(Lock, &Size, &Data);
        ok(hr == S_OK, "Round %u: GetDataPointer returned 0x%08lx\n", Round, hr);
        for (Index = 0; SUCCEEDED(hr) && Index < SIDE; ++Index)
            ok(((UINT32 *)Data)[Index] == (Round ? 0xff0000ff : 0xffff0000), "Round %u: pixel %u is 0x%08x\n",
               Round, Index, ((UINT32 *)Data)[Index]);

        ID2D1RenderTarget_BeginDraw(Target);
        ID2D1RenderTarget_Clear(Target, &Blue);
        hr = ID2D1RenderTarget_EndDraw(Target, NULL, NULL);
        ok(hr == WINCODEC_ERR_ALREADYLOCKED, "Round %u: EndDraw on a locked bitmap returned 0x%08lx\n", Round, hr);
        IWICBitmapLock_Release(Lock);
    }

    ID2D1RenderTarget_Release(Target);
    IWICBitmap_Release(Bitmap);
    IWICImagingFactory_Release(Wic);
}

START_TEST(CommandListDraw)
{
    static const D3D_DRIVER_TYPE Types[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    ID3D11Device *Device3D = NULL;
    ID2D1Factory1 *Factory = NULL;
    IDXGIDevice *Dxgi = NULL;
    ID2D1Device *Device = NULL;
    HRESULT hr = E_FAIL;
    UINT Type;

    CoInitialize(NULL);
    for (Type = 0; Type < ARRAYSIZE(Types) && FAILED(hr); ++Type)
        hr = D3D11CreateDevice(NULL, Types[Type], NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                               D3D11_SDK_VERSION, &Device3D, NULL, NULL);
    ok(hr == S_OK, "D3D11CreateDevice returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Factory);
    ok(hr == S_OK, "D2D1CreateFactory returned 0x%08lx\n", hr);
    ID3D11Device_QueryInterface(Device3D, &IID_IDXGIDevice, (void **)&Dxgi);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateDevice(Factory, Dxgi, &Device);
    ok(hr == S_OK, "CreateDevice returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestDraw(Factory, Device);
        TestReplay(Device);
        TestStates(Device);
        TestWicLock(Factory);
        ID2D1Device_Release(Device);
    }
    if (Factory)
        ID2D1Factory1_Release(Factory);
    IDXGIDevice_Release(Dxgi);
    ID3D11Device_Release(Device3D);
    CoUninitialize();
}
