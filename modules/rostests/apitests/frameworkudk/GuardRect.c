/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the guard rectangles that keep drawing inside of one part of a texture
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>

#define SIDE 16
#define BACKGROUND 0xff102030
#define PARTNER_DEVICE_FROM_DEVICE 44

typedef struct ID3D11PartnerDevice ID3D11PartnerDevice;

typedef struct ID3D11PartnerDeviceVtbl
{
    HRESULT (WINAPI *QueryInterface)(ID3D11PartnerDevice *This, REFIID Iid, void **Object);
    ULONG (WINAPI *AddRef)(ID3D11PartnerDevice *This);
    ULONG (WINAPI *Release)(ID3D11PartnerDevice *This);
    HRESULT (WINAPI *BeginGuardRectangleSupport)(ID3D11PartnerDevice *This);
    void (WINAPI *EndGuardRectangleSupport)(ID3D11PartnerDevice *This);
    HRESULT (WINAPI *CreateGuardableTexture2D)(ID3D11PartnerDevice *This, const D3D11_TEXTURE2D_DESC *Desc,
                                               const D3D11_SUBRESOURCE_DATA *Data, ID3D11Texture2D **Texture);
    void (WINAPI *SetGuardRect)(ID3D11PartnerDevice *This, ID3D11Texture2D *Texture, RECT Rect);
    void (WINAPI *SetEmptyGuardRect)(ID3D11PartnerDevice *This, ID3D11Texture2D *Texture);
    void (WINAPI *SetUnguarded)(ID3D11PartnerDevice *This, ID3D11Texture2D *Texture);
    void *Other[5];
    void (WINAPI *GetGuardRect)(ID3D11PartnerDevice *This, ID3D11Texture2D *Texture, BOOL *Guarded, RECT *Rect);
} ID3D11PartnerDeviceVtbl;

struct ID3D11PartnerDevice
{
    const ID3D11PartnerDeviceVtbl *lpVtbl;
};

static const void *const *(WINAPI *pGetFunctionTableById)(ULONG, ULONG *, ULONG *);

static ID3D11Device *Device;
static ID3D11DeviceContext1 *Context;
static ID3D11PartnerDevice *Partner;
static ID3D11Texture2D *Texture, *Staging;
static ID3D11RenderTargetView *View;

static const FLOAT Red[4] = { 1, 0, 0, 1 };
#define RED 0xffff0000
#define GREEN 0xff00ff00

static void Reset(void)
{
    UINT Pixels[SIDE * SIDE], i;

    for (i = 0; i < ARRAYSIZE(Pixels); i++)
        Pixels[i] = BACKGROUND;
    Partner->lpVtbl->SetUnguarded(Partner, Texture);
    ID3D11DeviceContext1_UpdateSubresource(Context, (ID3D11Resource *)Texture, 0, NULL, Pixels, SIDE * 4, 0);
}

static void CheckArea_(int Line, const RECT *Area, UINT Inside)
{
    D3D11_MAPPED_SUBRESOURCE Mapped;
    UINT x, y, Pixel, Expected, Wrong = 0, WrongX = 0, WrongY = 0, WrongPixel = 0;
    HRESULT hr;

    /* What lies outside of a guard is undefined until the guard goes */
    Partner->lpVtbl->SetUnguarded(Partner, Texture);
    ID3D11DeviceContext1_CopyResource(Context, (ID3D11Resource *)Staging, (ID3D11Resource *)Texture);
    hr = ID3D11DeviceContext1_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok_(__FILE__, Line)(hr == S_OK, "Map returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    for (y = 0; y < SIDE; y++)
    {
        for (x = 0; x < SIDE; x++)
        {
            POINT Point = { x, y };

            Pixel = *(UINT *)((BYTE *)Mapped.pData + y * Mapped.RowPitch + x * 4);
            Expected = PtInRect(Area, Point) ? Inside : BACKGROUND;
            if (Pixel != Expected && !Wrong++)
            {
                WrongX = x;
                WrongY = y;
                WrongPixel = Pixel;
            }
        }
    }
    ID3D11DeviceContext1_Unmap(Context, (ID3D11Resource *)Staging, 0);
    ok_(__FILE__, Line)(!Wrong, "%u wrong pixels, the first is %08x at %u,%u\n", Wrong, WrongPixel, WrongX, WrongY);
}
#define CheckArea(Area, Inside) CheckArea_(__LINE__, Area, Inside)

static ID3DBlob *CompileShader(const char *Source, const char *Target)
{
    HRESULT (WINAPI *pCompile)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *, UINT, UINT,
                               ID3DBlob **, ID3DBlob **);
    ID3DBlob *Code = NULL;
    HRESULT hr;

    pCompile = (void *)GetProcAddress(LoadLibraryW(L"d3dcompiler_47.dll"), "D3DCompile");
    hr = pCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Target, 0, 0, &Code, NULL);
    ok(hr == S_OK, "D3DCompile returned 0x%08lx for %s\n", hr, Target);
    return Code;
}

static void Test_Rectangles(void)
{
    static const RECT Whole = { 0, 0, SIDE, SIDE }, Nothing = { 0, 0, 0, 0 }, Guard = { 3, 5, 9, 12 };
    static const RECT Parts[2] = { { 0, 0, 5, 8 }, { 10, 10, 12, 12 } }, Both = { 3, 5, 5, 8 };
    BOOL Guarded;
    RECT Rect;

    Reset();
    Guarded = 77;
    Partner->lpVtbl->GetGuardRect(Partner, Texture, &Guarded, &Rect);
    ok(Guarded == FALSE, "got %d\n", Guarded);
    ID3D11DeviceContext1_ClearRenderTargetView(Context, View, Red);
    CheckArea(&Whole, RED);

    Reset();
    Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
    Guarded = 77;
    Partner->lpVtbl->GetGuardRect(Partner, Texture, &Guarded, &Rect);
    ok(Guarded != FALSE, "got %d\n", Guarded);
    ok(EqualRect(&Rect, &Guard), "got %s\n", wine_dbgstr_rect(&Rect));
    ID3D11DeviceContext1_ClearRenderTargetView(Context, View, Red);
    CheckArea(&Guard, RED);

    Reset();
    Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
    ID3D11DeviceContext1_ClearView(Context, (ID3D11View *)View, Red, NULL, 0);
    CheckArea(&Guard, RED);

    Reset();
    Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
    ID3D11DeviceContext1_ClearView(Context, (ID3D11View *)View, Red, Parts, 2);
    CheckArea(&Both, RED);

    Reset();
    Partner->lpVtbl->SetEmptyGuardRect(Partner, Texture);
    Guarded = 77;
    Partner->lpVtbl->GetGuardRect(Partner, Texture, &Guarded, &Rect);
    ok(Guarded == FALSE, "got %d\n", Guarded);
    ok(IsRectEmpty(&Rect), "got %s\n", wine_dbgstr_rect(&Rect));
    ID3D11DeviceContext1_ClearRenderTargetView(Context, View, Red);
    CheckArea(&Nothing, RED);

    Partner->lpVtbl->SetUnguarded(Partner, Texture);
    ID3D11DeviceContext1_ClearRenderTargetView(Context, View, Red);
    CheckArea(&Whole, RED);
}

static void Test_Draws(void)
{
    static const RECT Whole = { 0, 0, SIDE, SIDE }, Guard = { 3, 5, 9, 12 }, Scissor = { 6, 0, SIDE, 10 };
    static const RECT Both = { 6, 5, 9, 10 }, Empty = { 0, 0, 0, 0 };
    D3D11_RASTERIZER_DESC Desc = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE };
    D3D11_VIEWPORT Viewport = { 0, 0, SIDE, SIDE, 0, 1 };
    ID3D11RasterizerState *States[2];
    ID3D11VertexShader *Vertex;
    ID3DBlob *VertexCode, *PixelCode;
    ID3D11PixelShader *Pixel;
    HRESULT hr;
    UINT i;

    VertexCode = CompileShader("float4 main(uint id : SV_VertexID) : SV_Position"
                               "{ return float4(id == 1 ? 3 : -1, id == 2 ? 3 : -1, 0, 1); }", "vs_4_0");
    PixelCode = CompileShader("float4 main() : SV_Target { return float4(0, 1, 0, 1); }", "ps_4_0");
    hr = ID3D11Device_CreateVertexShader(Device, ID3D10Blob_GetBufferPointer(VertexCode),
                                         ID3D10Blob_GetBufferSize(VertexCode), NULL, &Vertex);
    ok(hr == S_OK, "CreateVertexShader returned 0x%08lx\n", hr);
    hr = ID3D11Device_CreatePixelShader(Device, ID3D10Blob_GetBufferPointer(PixelCode),
                                        ID3D10Blob_GetBufferSize(PixelCode), NULL, &Pixel);
    ok(hr == S_OK, "CreatePixelShader returned 0x%08lx\n", hr);
    for (i = 0; i < 2; i++)
    {
        Desc.ScissorEnable = i;
        hr = ID3D11Device_CreateRasterizerState(Device, &Desc, &States[i]);
        ok(hr == S_OK, "CreateRasterizerState returned 0x%08lx\n", hr);
    }
    ID3D11DeviceContext1_VSSetShader(Context, Vertex, NULL, 0);
    ID3D11DeviceContext1_PSSetShader(Context, Pixel, NULL, 0);
    ID3D11DeviceContext1_IASetPrimitiveTopology(Context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext1_RSSetViewports(Context, 1, &Viewport);
    ID3D11DeviceContext1_RSSetScissorRects(Context, 1, &Scissor);

    for (i = 0; i < 2; i++)
    {
        winetest_push_context("scissor %u", i);
        ID3D11DeviceContext1_RSSetState(Context, States[i]);

        Reset();
        ID3D11DeviceContext1_OMSetRenderTargets(Context, 1, &View, NULL);
        ID3D11DeviceContext1_Draw(Context, 3, 0);
        CheckArea(i ? &Scissor : &Whole, GREEN);

        Reset();
        Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
        ID3D11DeviceContext1_OMSetRenderTargets(Context, 1, &View, NULL);
        ID3D11DeviceContext1_Draw(Context, 3, 0);
        CheckArea(i ? &Both : &Guard, GREEN);

        Reset();
        Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
        ID3D11DeviceContext1_OMSetRenderTargets(Context, 1, &View, NULL);
        ID3D11DeviceContext1_DrawInstanced(Context, 3, 2, 0, 0);
        CheckArea(i ? &Both : &Guard, GREEN);

        Reset();
        Partner->lpVtbl->SetEmptyGuardRect(Partner, Texture);
        ID3D11DeviceContext1_OMSetRenderTargets(Context, 1, &View, NULL);
        ID3D11DeviceContext1_Draw(Context, 3, 0);
        CheckArea(&Empty, GREEN);

        Partner->lpVtbl->SetUnguarded(Partner, Texture);
        ID3D11DeviceContext1_OMSetRenderTargets(Context, 1, &View, NULL);
        ID3D11DeviceContext1_Draw(Context, 3, 0);
        CheckArea(i ? &Scissor : &Whole, GREEN);
        winetest_pop_context();
    }
    ID3D11DeviceContext1_OMSetRenderTargets(Context, 0, NULL, NULL);
    ID3D11RasterizerState_Release(States[0]);
    ID3D11RasterizerState_Release(States[1]);
    ID3D11VertexShader_Release(Vertex);
    ID3D11PixelShader_Release(Pixel);
    ID3D10Blob_Release(VertexCode);
    ID3D10Blob_Release(PixelCode);
}

static void Test_Copies(void)
{
    static const RECT Guard = { 3, 5, 9, 12 }, Shifted = { 4, 6, 9, 12 }, Corner = { 3, 5, 6, 8 };
    static const D3D11_BOX Box = { 2, 2, 0, 14, 14, 1 }, Small = { 1, 1, 0, 6, 8, 1 };
    D3D11_TEXTURE2D_DESC Desc;
    UINT Pixels[SIDE * SIDE], i;
    D3D11_SUBRESOURCE_DATA Data = { Pixels, SIDE * 4, 0 };
    ID3D11Texture2D *Source;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Pixels); i++)
        Pixels[i] = GREEN;
    ID3D11Texture2D_GetDesc(Texture, &Desc);
    Desc.MiscFlags = 0;
    hr = ID3D11Device_CreateTexture2D(Device, &Desc, &Data, &Source);
    ok(hr == S_OK, "CreateTexture2D returned 0x%08lx\n", hr);

    Reset();
    Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
    ID3D11DeviceContext1_UpdateSubresource(Context, (ID3D11Resource *)Texture, 0, NULL, Pixels, SIDE * 4, 0);
    CheckArea(&Guard, GREEN);

    Reset();
    Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
    ID3D11DeviceContext1_UpdateSubresource(Context, (ID3D11Resource *)Texture, 0, &Small, Pixels, SIDE * 4, 0);
    CheckArea(&Corner, GREEN);

    Reset();
    Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
    ID3D11DeviceContext1_CopyResource(Context, (ID3D11Resource *)Texture, (ID3D11Resource *)Source);
    CheckArea(&Guard, GREEN);

    Reset();
    Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
    ID3D11DeviceContext1_CopySubresourceRegion(Context, (ID3D11Resource *)Texture, 0, 4, 6, 0, (ID3D11Resource *)Source, 0,
                                               &Box);
    CheckArea(&Shifted, GREEN);
    ID3D11Texture2D_Release(Source);
}

static void Test_Direct2D(void)
{
    static const RECT Whole = { 0, 0, SIDE, SIDE }, Guard = { 3, 5, 9, 12 }, Clip = { 6, 0, SIDE, 10 }, Both = { 6, 5, 9, 10 };
    static const RECT Nothing = { 0, 0, 0, 0 };
    static const D2D1_COLOR_F RedColor = { 1, 0, 0, 1 }, GreenColor = { 0, 1, 0, 1 };
    static const D2D1_RECT_F All = { 0, 0, SIDE, SIDE }, ClipF = { 6, 0, SIDE, 10 };
    ID2D1SolidColorBrush *Brush;
    ID2D1DeviceContext *Draw;
    IDXGISurface *Surface;
    ID2D1Factory1 *Factory;
    ID2D1Bitmap1 *Bitmap;
    ID2D1Device *D2d;
    IDXGIDevice *Dxgi;
    HRESULT hr;
    UINT i, Step;

    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Factory);
    ok(hr == S_OK, "D2D1CreateFactory returned 0x%08lx\n", hr);
    ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    hr = ID2D1Factory1_CreateDevice(Factory, Dxgi, &D2d);
    ok(hr == S_OK, "CreateDevice returned 0x%08lx\n", hr);
    hr = ID2D1Device_CreateDeviceContext(D2d, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Draw);
    ok(hr == S_OK, "CreateDeviceContext returned 0x%08lx\n", hr);
    ID3D11Texture2D_QueryInterface(Texture, &IID_IDXGISurface, (void **)&Surface);
    hr = ID2D1DeviceContext_CreateSolidColorBrush(Draw, &GreenColor, NULL, &Brush);
    ok(hr == S_OK, "CreateSolidColorBrush returned 0x%08lx\n", hr);

    for (i = 0; i < 2; i++)
    {
        for (Step = 0; Step < 6; Step++)
        {
            static const RECT *const Expected[2][6] =
            {
                { &Whole, &Whole, &Clip, &Whole, &Clip, &Whole },
                { &Guard, &Guard, &Both, &Nothing, &Both, &Guard },
            };

            winetest_push_context("guarded %u, step %u", i, Step);
            Reset();
            if (i && Step == 3)
                Partner->lpVtbl->SetEmptyGuardRect(Partner, Texture);
            else if (i && Step != 5)
                Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
            hr = ID2D1DeviceContext_CreateBitmapFromDxgiSurface(Draw, Surface, NULL, &Bitmap);
            ok(hr == S_OK, "CreateBitmapFromDxgiSurface returned 0x%08lx\n", hr);
            ID2D1DeviceContext_SetTarget(Draw, (ID2D1Image *)Bitmap);
            if (i && Step == 5)
                Partner->lpVtbl->SetGuardRect(Partner, Texture, Guard);
            ID2D1DeviceContext_BeginDraw(Draw);
            if (Step == 2 || Step == 4)
                ID2D1DeviceContext_PushAxisAlignedClip(Draw, &ClipF, D2D1_ANTIALIAS_MODE_ALIASED);
            if (Step == 1 || Step == 4)
                ID2D1DeviceContext_FillRectangle(Draw, &All, (ID2D1Brush *)Brush);
            else
                ID2D1DeviceContext_Clear(Draw, &RedColor);
            if (Step == 2 || Step == 4)
                ID2D1DeviceContext_PopAxisAlignedClip(Draw);
            hr = ID2D1DeviceContext_EndDraw(Draw, NULL, NULL);
            ok(hr == S_OK, "EndDraw returned 0x%08lx\n", hr);
            CheckArea(Expected[i][Step], Step == 1 || Step == 4 ? GREEN : RED);
            ID2D1DeviceContext_SetTarget(Draw, NULL);
            ID2D1Bitmap1_Release(Bitmap);
            winetest_pop_context();
        }
    }
    ID2D1SolidColorBrush_Release(Brush);
    IDXGISurface_Release(Surface);
    ID2D1DeviceContext_Release(Draw);
    ID2D1Device_Release(D2d);
    IDXGIDevice_Release(Dxgi);
    ID2D1Factory1_Release(Factory);
}

START_TEST(GuardRect)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_0 };
    D3D11_TEXTURE2D_DESC Desc = { SIDE, SIDE, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    HMODULE Module = LoadLibraryW(L"Microsoft.Internal.FrameworkUdk.System.dll");
    HRESULT (WINAPI *PartnerDeviceFromDevice)(IUnknown *, ID3D11PartnerDevice **);
    const void *const *Table;
    ID3D11DeviceContext *Immediate;
    ULONG Size, Version;
    HRESULT hr;

    ok(Module != NULL, "the framework functions are missing, error %lu\n", GetLastError());
    if (!Module)
        return;
    pGetFunctionTableById = (void *)GetProcAddress(Module, "GetFunctionTableById");
    Table = pGetFunctionTableById(0, &Size, &Version);
    ok(Table != NULL && Size > PARTNER_DEVICE_FROM_DEVICE * sizeof(void *), "table %p of %lu bytes\n", Table, Size);
    PartnerDeviceFromDevice = (void *)Table[PARTNER_DEVICE_FROM_DEVICE];

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, Levels, 1, D3D11_SDK_VERSION,
                           &Device, NULL, &Immediate);
    ok(hr == S_OK, "D3D11CreateDevice returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ID3D11DeviceContext_QueryInterface(Immediate, &IID_ID3D11DeviceContext1, (void **)&Context);
    hr = PartnerDeviceFromDevice((IUnknown *)Device, &Partner);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = Partner->lpVtbl->BeginGuardRectangleSupport(Partner);
        ok(hr == S_OK, "BeginGuardRectangleSupport returned 0x%08lx\n", hr);
        hr = Partner->lpVtbl->CreateGuardableTexture2D(Partner, &Desc, NULL, &Texture);
        ok(hr == S_OK, "CreateGuardableTexture2D returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Texture, NULL, &View);
            ok(hr == S_OK, "CreateRenderTargetView returned 0x%08lx\n", hr);
            Desc.Usage = D3D11_USAGE_STAGING;
            Desc.BindFlags = 0;
            Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Staging);
            ok(hr == S_OK, "CreateTexture2D returned 0x%08lx\n", hr);
            Test_Rectangles();
            Test_Draws();
            Test_Copies();
            Test_Direct2D();
            ID3D11Texture2D_Release(Staging);
            ID3D11RenderTargetView_Release(View);
            ID3D11Texture2D_Release(Texture);
        }
        Partner->lpVtbl->EndGuardRectangleSupport(Partner);
        Partner->lpVtbl->Release(Partner);
    }
    ID3D11DeviceContext1_Release(Context);
    ID3D11DeviceContext_Release(Immediate);
    ID3D11Device_Release(Device);
}
