/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the composite modes of ID2D1DeviceContext::DrawImage that keep the pixels around the image
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d2d1_1.h>

#define SIDE  32
#define IMAGE 8

typedef struct _COLOR
{
    float r, g, b, a;
} COLOR;

typedef enum _SOURCE
{
    SOURCE_BITMAP,
    SOURCE_COMMAND_LIST,
    SOURCE_EFFECT,
    SOURCE_COUNT,
} SOURCE;

typedef enum _REGION
{
    REGION_WHOLE,
    REGION_PART,
    REGION_LARGE,
    REGION_CLIP,
    REGION_SHIFT,
    REGION_COUNT,
} REGION;

static const char *s_SourceNames[] = { "bitmap", "command list", "effect" };

static ID2D1Factory1 *s_Factory;
static ID2D1Device *s_Device;
static ID2D1DeviceContext *s_Context;
static ID2D1Bitmap1 *s_Target, *s_Staging;

static
float
Channel(
    _In_ D2D1_COMPOSITE_MODE Mode,
    _In_ float S,
    _In_ float Sa,
    _In_ float D,
    _In_ float Da,
    _In_ BOOL Alpha)
{
    switch (Mode)
    {
        case D2D1_COMPOSITE_MODE_SOURCE_OVER: return S + (1.0f - Sa) * D;
        case D2D1_COMPOSITE_MODE_DESTINATION_OVER: return (1.0f - Da) * S + D;
        case D2D1_COMPOSITE_MODE_SOURCE_IN: return Da * S;
        case D2D1_COMPOSITE_MODE_DESTINATION_IN: return Sa * D;
        case D2D1_COMPOSITE_MODE_SOURCE_OUT: return (1.0f - Da) * S;
        case D2D1_COMPOSITE_MODE_DESTINATION_ATOP: return (1.0f - Da) * S + Sa * D;
        case D2D1_COMPOSITE_MODE_DESTINATION_OUT: return (1.0f - Sa) * D;
        case D2D1_COMPOSITE_MODE_SOURCE_ATOP: return Da * S + (1.0f - Sa) * D;
        case D2D1_COMPOSITE_MODE_XOR: return (1.0f - Da) * S + (1.0f - Sa) * D;
        case D2D1_COMPOSITE_MODE_PLUS: return S + D;
        case D2D1_COMPOSITE_MODE_SOURCE_COPY:
        case D2D1_COMPOSITE_MODE_BOUNDED_SOURCE_COPY: return S;
        case D2D1_COMPOSITE_MODE_MASK_INVERT: return Alpha ? D : (1.0f - D) * S + (1.0f - Sa) * D;
        default: return 0.0f;
    }
}

static
BOOL
IsUnbounded(
    _In_ D2D1_COMPOSITE_MODE Mode)
{
    return Mode == D2D1_COMPOSITE_MODE_SOURCE_IN || Mode == D2D1_COMPOSITE_MODE_DESTINATION_IN ||
           Mode == D2D1_COMPOSITE_MODE_SOURCE_OUT || Mode == D2D1_COMPOSITE_MODE_DESTINATION_ATOP ||
           Mode == D2D1_COMPOSITE_MODE_SOURCE_COPY || Mode == D2D1_COMPOSITE_MODE_BOUNDED_SOURCE_COPY;
}

static
INT
ToByte(
    _In_ float Value)
{
    return (INT)(min(max(Value, 0.0f), 1.0f) * 255.0f + 0.5f);
}

static
ID2D1Image *
CreateSource(
    _In_ SOURCE Source,
    _In_ const COLOR *Color)
{
    D2D1_BITMAP_PROPERTIES1 Props = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f, D2D1_BITMAP_OPTIONS_NONE, NULL };
    D2D1_SIZE_U Size = { IMAGE, IMAGE };
    D2D1_RECT_F Rect = { 0.0f, 0.0f, IMAGE, IMAGE };
    D2D1_COLOR_F Straight = { Color->r, Color->g, Color->b, Color->a };
    ID2D1SolidColorBrush *Brush;
    ID2D1CommandList *List;
    ID2D1Bitmap1 *Bitmap;
    ID2D1Effect *Effect;
    ID2D1Image *Image = NULL;
    BYTE Bits[IMAGE * IMAGE][4];
    HRESULT hr;
    UINT i;

    if (Source == SOURCE_COMMAND_LIST)
    {
        hr = ID2D1DeviceContext_CreateCommandList(s_Context, &List);
        ok_hr(hr, S_OK);
        hr = ID2D1DeviceContext_CreateSolidColorBrush(s_Context, &Straight, NULL, &Brush);
        ok_hr(hr, S_OK);
        ID2D1DeviceContext_SetTarget(s_Context, (ID2D1Image *)List);
        ID2D1DeviceContext_BeginDraw(s_Context);
        ID2D1DeviceContext_FillRectangle(s_Context, &Rect, (ID2D1Brush *)Brush);
        hr = ID2D1DeviceContext_EndDraw(s_Context, NULL, NULL);
        ok_hr(hr, S_OK);
        ID2D1DeviceContext_SetTarget(s_Context, NULL);
        hr = ID2D1CommandList_Close(List);
        ok_hr(hr, S_OK);
        ID2D1SolidColorBrush_Release(Brush);
        return (ID2D1Image *)List;
    }

    for (i = 0; i < ARRAYSIZE(Bits); i++)
    {
        Bits[i][0] = ToByte(Color->b * Color->a);
        Bits[i][1] = ToByte(Color->g * Color->a);
        Bits[i][2] = ToByte(Color->r * Color->a);
        Bits[i][3] = ToByte(Color->a);
    }
    hr = ID2D1DeviceContext_CreateBitmap(s_Context, Size, Bits, IMAGE * 4, &Props, &Bitmap);
    ok_hr(hr, S_OK);
    if (Source == SOURCE_BITMAP)
        return (ID2D1Image *)Bitmap;

    hr = ID2D1DeviceContext_CreateEffect(s_Context, &CLSID_D2D12DAffineTransform, &Effect);
    ok_hr(hr, S_OK);
    ID2D1Effect_SetInput(Effect, 0, (ID2D1Image *)Bitmap, TRUE);
    ID2D1Effect_GetOutput(Effect, &Image);
    ID2D1Effect_Release(Effect);
    ID2D1Bitmap1_Release(Bitmap);
    return Image;
}

static
void
TestMode(
    _In_ SOURCE Source,
    _In_ D2D1_COMPOSITE_MODE Mode,
    _In_ const COLOR *Src,
    _In_ const COLOR *Dst,
    _In_ REGION Region)
{
    static const float Transparent[4];
    static const D2D1_RECT_F Part = { 0.0f, 0.0f, 4.0f, 4.0f }, Large = { -4.0f, -4.0f, 12.0f, 12.0f };
    static const D2D1_RECT_F Clip = { 0.0f, 0.0f, 28.0f, 28.0f };
    static const D2D1_MATRIX_3X2_F Identity = { { { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f } } };
    static const D2D1_MATRIX_3X2_F Shift = { { { 1.0f, 0.0f, 0.0f, 1.0f, 4.0f, 4.0f } } };
    const D2D1_COLOR_F Base = { Dst->r, Dst->g, Dst->b, Dst->a };
    const D2D1_POINT_2F Offset = { 8.0f, 8.0f };
    const float S[4] = { Src->b * Src->a, Src->g * Src->a, Src->r * Src->a, Src->a };
    const float D[4] = { Dst->b * Dst->a, Dst->g * Dst->a, Dst->r * Dst->a, Dst->a };
    INT ImageLeft = 8, ImageRight = 8 + IMAGE, BlendLeft = 0, BlendRight = SIDE;
    D2D1_MAPPED_RECT Mapped;
    ID2D1Image *Image;
    HRESULT hr;
    INT At;
    UINT i;

    Image = CreateSource(Source, Src);
    if (!Image)
    {
        ok(FALSE, "no %s\n", s_SourceNames[Source]);
        return;
    }

    if (Region == REGION_PART)
        ImageRight = 12;
    if (Region == REGION_LARGE || Region == REGION_SHIFT)
    {
        ImageLeft += 4;
        ImageRight += 4;
    }
    if (Region == REGION_CLIP)
        BlendRight = 28;
    if (Mode == D2D1_COMPOSITE_MODE_BOUNDED_SOURCE_COPY && (Region == REGION_PART || Region == REGION_LARGE))
    {
        BlendLeft = 8;
        BlendRight = Region == REGION_PART ? 12 : 24;
    }

    ID2D1DeviceContext_SetTarget(s_Context, (ID2D1Image *)s_Target);
    ID2D1DeviceContext_BeginDraw(s_Context);
    ID2D1DeviceContext_Clear(s_Context, &Base);
    if (Region == REGION_CLIP)
        ID2D1DeviceContext_PushAxisAlignedClip(s_Context, &Clip, D2D1_ANTIALIAS_MODE_ALIASED);
    if (Region == REGION_SHIFT)
        ID2D1DeviceContext_SetTransform(s_Context, &Shift);
    ID2D1DeviceContext_DrawImage(s_Context, Image, &Offset,
                                 Region == REGION_PART ? &Part : Region == REGION_LARGE ? &Large : NULL,
                                 D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, Mode);
    ID2D1DeviceContext_SetTransform(s_Context, &Identity);
    if (Region == REGION_CLIP)
        ID2D1DeviceContext_PopAxisAlignedClip(s_Context);
    hr = ID2D1DeviceContext_EndDraw(s_Context, NULL, NULL);
    ok_hr(hr, S_OK);
    ID2D1DeviceContext_SetTarget(s_Context, NULL);
    ID2D1Image_Release(Image);

    hr = ID2D1Bitmap1_CopyFromBitmap(s_Staging, NULL, (ID2D1Bitmap *)s_Target, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_Map(s_Staging, D2D1_MAP_OPTIONS_READ, &Mapped);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    for (At = 1; At < SIDE; At += 2)
    {
        const BYTE *Pixel = Mapped.bits + At * Mapped.pitch + At * 4;
        const float *Color = At >= ImageLeft && At < ImageRight ? S : Transparent;
        BOOL Blend = Color == S || (IsUnbounded(Mode) && At >= BlendLeft && At < BlendRight);

        for (i = 0; i < 4; i++)
        {
            INT Expected = ToByte(Blend ? Channel(Mode, Color[i], Color[3], D[i], D[3], i == 3) : D[i]);

            ok(abs(Pixel[i] - Expected) <= 2,
               "%s, mode %u, region %u, alpha %.1f on %.1f, pixel %d, channel %u: %u, expected %d\n",
               s_SourceNames[Source], Mode, Region, Src->a, Dst->a, At, i, Pixel[i], Expected);
        }
    }
    ID2D1Bitmap1_Unmap(s_Staging);
}

static
void
TestCaret(void)
{
    static const COLOR White = { 1.0f, 1.0f, 1.0f, 1.0f }, Gray = { 0.2f, 0.4f, 0.9f, 1.0f };

    TestMode(SOURCE_BITMAP, D2D1_COMPOSITE_MODE_MASK_INVERT, &White, &White, REGION_WHOLE);
    TestMode(SOURCE_BITMAP, D2D1_COMPOSITE_MODE_MASK_INVERT, &White, &Gray, REGION_WHOLE);
}

static
void
TestCompositeEffect(void)
{
    static const COLOR Src = { 1.0f, 0.4f, 0.0f, 1.0f }, Dst = { 0.2f, 0.6f, 1.0f, 1.0f };
    static const D2D1_COLOR_F Clear;
    const D2D1_COMPOSITE_MODE Mode = D2D1_COMPOSITE_MODE_MASK_INVERT;
    const float S[4] = { Src.b, Src.g, Src.r, 1.0f }, D[4] = { Dst.b, Dst.g, Dst.r, 1.0f };
    ID2D1Image *Source = CreateSource(SOURCE_BITMAP, &Src), *Destination = CreateSource(SOURCE_BITMAP, &Dst), *Output;
    D2D1_MAPPED_RECT Mapped;
    ID2D1Effect *Effect;
    HRESULT hr;
    UINT i;

    hr = ID2D1DeviceContext_CreateEffect(s_Context, &CLSID_D2D1Composite, &Effect);
    ok_hr(hr, S_OK);
    hr = ID2D1Effect_SetValue(Effect, D2D1_COMPOSITE_PROP_MODE, D2D1_PROPERTY_TYPE_ENUM, (const BYTE *)&Mode, sizeof(Mode));
    ok_hr(hr, S_OK);
    ID2D1Effect_SetInput(Effect, 0, Destination, TRUE);
    ID2D1Effect_SetInput(Effect, 1, Source, TRUE);
    ID2D1Effect_GetOutput(Effect, &Output);
    ID2D1DeviceContext_SetTarget(s_Context, (ID2D1Image *)s_Target);
    ID2D1DeviceContext_BeginDraw(s_Context);
    ID2D1DeviceContext_Clear(s_Context, &Clear);
    ID2D1DeviceContext_DrawImage(s_Context, Output, NULL, NULL, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    hr = ID2D1DeviceContext_EndDraw(s_Context, NULL, NULL);
    ok_hr(hr, S_OK);
    ID2D1DeviceContext_SetTarget(s_Context, NULL);
    hr = ID2D1Bitmap1_CopyFromBitmap(s_Staging, NULL, (ID2D1Bitmap *)s_Target, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_Map(s_Staging, D2D1_MAP_OPTIONS_READ, &Mapped);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        for (i = 0; i < 4; i++)
        {
            const BYTE *Pixel = Mapped.bits + 4 * Mapped.pitch + 4 * 4;
            INT Expected = ToByte(Channel(Mode, S[i], 1.0f, D[i], 1.0f, i == 3));

            ok(abs(Pixel[i] - Expected) <= 2, "composite effect, channel %u: %u, expected %d\n", i, Pixel[i], Expected);
        }
        ID2D1Bitmap1_Unmap(s_Staging);
    }
    ID2D1Image_Release(Output);
    ID2D1Effect_Release(Effect);
    ID2D1Image_Release(Source);
    ID2D1Image_Release(Destination);
}

static
BOOL
Setup(void)
{
    static const D3D_DRIVER_TYPE Types[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    D2D1_BITMAP_PROPERTIES1 Props = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f, D2D1_BITMAP_OPTIONS_TARGET, NULL };
    D2D1_SIZE_U Size = { SIDE, SIDE };
    ID3D11Device *Device = NULL;
    IDXGIDevice *Dxgi;
    HRESULT hr = E_FAIL;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Types) && FAILED(hr); i++)
        hr = D3D11CreateDevice(NULL, Types[i], NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no Direct3D device, hr %#lx\n", hr);
        return FALSE;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    ok_hr(hr, S_OK);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&s_Factory);
    ok_hr(hr, S_OK);
    hr = ID2D1Factory1_CreateDevice(s_Factory, Dxgi, &s_Device);
    ok_hr(hr, S_OK);
    IDXGIDevice_Release(Dxgi);
    ID3D11Device_Release(Device);
    hr = ID2D1Device_CreateDeviceContext(s_Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &s_Context);
    ok_hr(hr, S_OK);
    hr = ID2D1DeviceContext_CreateBitmap(s_Context, Size, NULL, 0, &Props, &s_Target);
    ok_hr(hr, S_OK);
    Props.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    hr = ID2D1DeviceContext_CreateBitmap(s_Context, Size, NULL, 0, &Props, &s_Staging);
    ok_hr(hr, S_OK);
    return SUCCEEDED(hr) && s_Target;
}

START_TEST(ImageComposite)
{
    static const COLOR Sources[] = { { 1.0f, 0.4f, 0.0f, 1.0f }, { 0.8f, 0.2f, 0.6f, 0.4f } };
    static const COLOR Targets[] = { { 0.2f, 0.6f, 1.0f, 1.0f }, { 0.6f, 1.0f, 0.2f, 0.6f }, { 0.0f, 0.0f, 0.0f, 0.0f } };
    UINT Source, Mode, Region, i, j;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (Setup())
    {
        for (Source = 0; Source < SOURCE_COUNT; Source++)
            for (Mode = D2D1_COMPOSITE_MODE_SOURCE_OVER; Mode <= D2D1_COMPOSITE_MODE_MASK_INVERT; Mode++)
                for (i = 0; i < ARRAYSIZE(Sources); i++)
                    for (j = 0; j < ARRAYSIZE(Targets); j++)
                        for (Region = REGION_WHOLE; Region < (i || j ? REGION_PART : REGION_COUNT); Region++)
                            TestMode(Source, Mode, &Sources[i], &Targets[j], Region);
        TestCaret();
        TestCompositeEffect();
        ID2D1Bitmap1_Release(s_Staging);
        ID2D1Bitmap1_Release(s_Target);
        ID2D1DeviceContext_Release(s_Context);
        ID2D1Device_Release(s_Device);
        ID2D1Factory1_Release(s_Factory);
    }
    CoUninitialize();
}
