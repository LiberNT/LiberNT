/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the pixels a device context draws for the output of Direct2D built-in effects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <initguid.h>
#include <d3d11.h>
#include <d2d1_3.h>
#include <d2d1effects_2.h>

#define SIZE 64

typedef struct _EFFECT_PIXEL
{
    UINT x;
    UINT y;
    BYTE b, g, r, a;
} EFFECT_PIXEL;

typedef struct _DRAW_TEST
{
    ID2D1Factory1 *Factory;
    ID2D1DeviceContext *Context;
    ID2D1Bitmap1 *Target;
    ID2D1Bitmap1 *Staging;
} DRAW_TEST;

static const D2D1_COLOR_F Red = {1.0f, 0.0f, 0.0f, 1.0f};
static const D2D1_COLOR_F Blue = {0.0f, 0.0f, 1.0f, 1.0f};

static ID2D1Effect *CreateEffect(DRAW_TEST *Test, REFCLSID Clsid, const char *Name)
{
    ID2D1Effect *effect = NULL;
    HRESULT hr;

    hr = ID2D1DeviceContext_CreateEffect(Test->Context, Clsid, &effect);
    ok(hr == S_OK, "CreateEffect(%s) returned 0x%lx\n", Name, hr);
    return SUCCEEDED(hr) ? effect : NULL;
}

static ID2D1Image *Output(ID2D1Effect *Effect)
{
    ID2D1Image *image = NULL;

    ID2D1Effect_GetOutput(Effect, &image);
    ok(image != NULL, "GetOutput returned no image\n");
    return image;
}

static void SetInputEffect(ID2D1Effect *Effect, UINT32 Index, ID2D1Effect *Input)
{
    ID2D1Image *image = NULL;

    ID2D1Effect_GetOutput(Input, &image);
    ok(image != NULL, "GetOutput returned no image\n");
    if (!image)
        return;
    ID2D1Effect_SetInput(Effect, Index, image, TRUE);
    ID2D1Image_Release(image);
}

static ID2D1Effect *CreateFlood(DRAW_TEST *Test, D2D1_COLOR_F Color)
{
    ID2D1Effect *effect = CreateEffect(Test, &CLSID_D2D1Flood, "Flood");
    D2D1_VECTOR_4F color = {Color.r, Color.g, Color.b, Color.a};
    HRESULT hr;

    if (!effect)
        return NULL;
    hr = ID2D1Effect_SetValue(effect, D2D1_FLOOD_PROP_COLOR, D2D1_PROPERTY_TYPE_VECTOR4, (const BYTE *)&color,
                              sizeof(color));
    ok_hr(hr, S_OK);
    return effect;
}

static ID2D1Effect *CreateCrop(DRAW_TEST *Test, ID2D1Effect *Input, float Left, float Top, float Right, float Bottom)
{
    ID2D1Effect *effect = CreateEffect(Test, &CLSID_D2D1Crop, "Crop");
    D2D1_VECTOR_4F rect = {Left, Top, Right, Bottom};
    HRESULT hr;

    if (!effect)
        return NULL;
    SetInputEffect(effect, 0, Input);
    hr = ID2D1Effect_SetValue(effect, D2D1_CROP_PROP_RECT, D2D1_PROPERTY_TYPE_VECTOR4, (const BYTE *)&rect,
                              sizeof(rect));
    ok_hr(hr, S_OK);
    return effect;
}

static ID2D1Effect *CreateOpacity(DRAW_TEST *Test, ID2D1Effect *Input, float Opacity)
{
    ID2D1Effect *effect = CreateEffect(Test, &CLSID_D2D1Opacity, "Opacity");
    HRESULT hr;

    if (!effect)
        return NULL;
    SetInputEffect(effect, 0, Input);
    hr = ID2D1Effect_SetValue(effect, D2D1_OPACITY_PROP_OPACITY, D2D1_PROPERTY_TYPE_FLOAT, (const BYTE *)&Opacity,
                              sizeof(Opacity));
    ok_hr(hr, S_OK);
    return effect;
}

static void DrawAndCheck(DRAW_TEST *Test, const char *Name, ID2D1Image *Image, const D2D1_POINT_2F *Offset,
                         const D2D1_RECT_F *Rect, const EFFECT_PIXEL *Checks, UINT Count)
{
    static const D2D1_COLOR_F transparent = {0.0f, 0.0f, 0.0f, 0.0f};
    D2D1_MAPPED_RECT mapped;
    const BYTE *pixel;
    HRESULT hr;
    UINT i;

    if (!Image)
    {
        skip("%s: no image to draw\n", Name);
        return;
    }

    ID2D1DeviceContext_BeginDraw(Test->Context);
    ID2D1DeviceContext_Clear(Test->Context, &transparent);
    ID2D1DeviceContext_DrawImage(Test->Context, Image, Offset, Rect, D2D1_INTERPOLATION_MODE_LINEAR,
                                 D2D1_COMPOSITE_MODE_SOURCE_OVER);
    hr = ID2D1DeviceContext_EndDraw(Test->Context, NULL, NULL);
    ok(hr == S_OK, "%s: EndDraw returned 0x%lx\n", Name, hr);

    hr = ID2D1Bitmap1_CopyFromBitmap(Test->Staging, NULL, (ID2D1Bitmap *)Test->Target, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_Map(Test->Staging, D2D1_MAP_OPTIONS_READ, &mapped);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    for (i = 0; i < Count; i++)
    {
        pixel = mapped.bits + Checks[i].y * mapped.pitch + Checks[i].x * 4;
        ok(abs(pixel[0] - Checks[i].b) <= 2 && abs(pixel[1] - Checks[i].g) <= 2 &&
           abs(pixel[2] - Checks[i].r) <= 2 && abs(pixel[3] - Checks[i].a) <= 2,
           "%s: pixel (%u,%u) is %u,%u,%u,%u, expected %u,%u,%u,%u\n", Name, Checks[i].x, Checks[i].y,
           pixel[0], pixel[1], pixel[2], pixel[3], Checks[i].b, Checks[i].g, Checks[i].r, Checks[i].a);
    }

    ID2D1Bitmap1_Unmap(Test->Staging);
}

static void ReleaseImage(ID2D1Image *Image)
{
    if (Image)
        ID2D1Image_Release(Image);
}

static void ReleaseEffect(ID2D1Effect *Effect)
{
    if (Effect)
        ID2D1Effect_Release(Effect);
}

static void TestFlood(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL checks[] = {{8, 8, 0, 0, 255, 255}, {15, 15, 0, 0, 255, 255},
                                          {16, 8, 0, 0, 0, 0}, {24, 24, 0, 0, 0, 0}};
    static const EFFECT_PIXEL offset_checks[] = {{20, 20, 0, 0, 255, 255}, {8, 8, 0, 0, 0, 0},
                                                 {24, 24, 0, 0, 0, 0}};
    D2D1_RECT_F rect = {0.0f, 0.0f, 16.0f, 16.0f}, part = {0.0f, 0.0f, 8.0f, 8.0f};
    D2D1_POINT_2F offset = {16.0f, 16.0f};
    ID2D1Effect *flood = CreateFlood(Test, Red);
    ID2D1Image *image = flood ? Output(flood) : NULL;

    DrawAndCheck(Test, "flood under a source rectangle", image, NULL, &rect, checks, ARRAYSIZE(checks));
    DrawAndCheck(Test, "flood at an offset", image, &offset, &part, offset_checks, ARRAYSIZE(offset_checks));
    ReleaseImage(image);
    ReleaseEffect(flood);
}

static void TestCrop(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL checks[] = {{8, 8, 0, 0, 255, 255}, {4, 4, 0, 0, 255, 255},
                                          {2, 2, 0, 0, 0, 0}, {12, 12, 0, 0, 0, 0}, {40, 40, 0, 0, 0, 0}};
    ID2D1Effect *flood = CreateFlood(Test, Red);
    ID2D1Effect *crop = flood ? CreateCrop(Test, flood, 4.0f, 4.0f, 12.0f, 12.0f) : NULL;
    ID2D1Image *image = crop ? Output(crop) : NULL;

    DrawAndCheck(Test, "cropped flood", image, NULL, NULL, checks, ARRAYSIZE(checks));
    ReleaseImage(image);
    ReleaseEffect(crop);
    ReleaseEffect(flood);
}

static void TestOpacity(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL checks[] = {{8, 8, 0, 0, 128, 128}, {20, 20, 0, 0, 0, 0}};
    ID2D1Effect *flood = CreateFlood(Test, Red);
    ID2D1Effect *crop = flood ? CreateCrop(Test, flood, 0.0f, 0.0f, 16.0f, 16.0f) : NULL;
    ID2D1Effect *opacity = crop ? CreateOpacity(Test, crop, 0.5f) : NULL;
    ID2D1Image *image = opacity ? Output(opacity) : NULL;

    DrawAndCheck(Test, "half opacity", image, NULL, NULL, checks, ARRAYSIZE(checks));
    ReleaseImage(image);
    ReleaseEffect(opacity);
    ReleaseEffect(crop);
    ReleaseEffect(flood);
}

static void TestComposite(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL checks[] = {{4, 4, 255, 0, 0, 255}, {12, 12, 128, 0, 128, 255},
                                          {20, 20, 0, 0, 128, 128}, {28, 28, 0, 0, 0, 0}};
    ID2D1Effect *blue = CreateFlood(Test, Blue);
    ID2D1Effect *bottom = blue ? CreateCrop(Test, blue, 0.0f, 0.0f, 16.0f, 16.0f) : NULL;
    ID2D1Effect *red = CreateFlood(Test, Red);
    ID2D1Effect *half = red ? CreateOpacity(Test, red, 0.5f) : NULL;
    ID2D1Effect *top = half ? CreateCrop(Test, half, 8.0f, 8.0f, 24.0f, 24.0f) : NULL;
    ID2D1Effect *composite = CreateEffect(Test, &CLSID_D2D1Composite, "Composite");
    ID2D1Image *image = NULL;
    UINT32 mode = D2D1_COMPOSITE_MODE_SOURCE_OVER;
    HRESULT hr;

    if (composite && bottom && top)
    {
        SetInputEffect(composite, 0, bottom);
        SetInputEffect(composite, 1, top);
        hr = ID2D1Effect_SetValue(composite, D2D1_COMPOSITE_PROP_MODE, D2D1_PROPERTY_TYPE_ENUM, (const BYTE *)&mode,
                                  sizeof(mode));
        ok_hr(hr, S_OK);
        image = Output(composite);
    }
    DrawAndCheck(Test, "source over composite", image, NULL, NULL, checks, ARRAYSIZE(checks));
    ReleaseImage(image);
    ReleaseEffect(composite);
    ReleaseEffect(top);
    ReleaseEffect(half);
    ReleaseEffect(red);
    ReleaseEffect(bottom);
    ReleaseEffect(blue);
}

static void TestColorMatrix(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL checks[] = {{8, 8, 0, 0, 255, 255}, {20, 20, 0, 0, 0, 0}};
    D2D1_BITMAP_PROPERTIES1 props = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96.0f, 96.0f,
                                     D2D1_BITMAP_OPTIONS_NONE, NULL};
    D2D1_MATRIX_5X4_F swap = {{{0.0f, 1.0f, 0.0f, 0.0f,
                                1.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, 0.0f, 1.0f, 0.0f,
                                0.0f, 0.0f, 0.0f, 1.0f,
                                0.0f, 0.0f, 0.0f, 0.0f}}};
    D2D1_SIZE_U size = {16, 16};
    ID2D1Effect *matrix = CreateEffect(Test, &CLSID_D2D1ColorMatrix, "ColorMatrix");
    ID2D1Bitmap1 *green = NULL;
    ID2D1Image *image = NULL;
    DWORD pixels[16 * 16];
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(pixels); i++)
        pixels[i] = 0xff00ff00;
    hr = ID2D1DeviceContext_CreateBitmap(Test->Context, size, pixels, 16 * 4, &props, &green);
    ok_hr(hr, S_OK);
    if (matrix && green)
    {
        ID2D1Effect_SetInput(matrix, 0, (ID2D1Image *)green, TRUE);
        hr = ID2D1Effect_SetValue(matrix, D2D1_COLORMATRIX_PROP_COLOR_MATRIX, D2D1_PROPERTY_TYPE_MATRIX_5X4,
                                  (const BYTE *)&swap, sizeof(swap));
        ok_hr(hr, S_OK);
        image = Output(matrix);
    }
    DrawAndCheck(Test, "color matrix swapping red and green", image, NULL, NULL, checks, ARRAYSIZE(checks));
    ReleaseImage(image);
    if (green)
        ID2D1Bitmap1_Release(green);
    ReleaseEffect(matrix);
}

static void TestAffineTransform(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL checks[] = {{12, 4, 0, 0, 255, 255}, {4, 4, 0, 0, 0, 0}, {20, 4, 0, 0, 0, 0}};
    D2D1_MATRIX_3X2_F translate = {{{1.0f, 0.0f, 0.0f, 1.0f, 8.0f, 0.0f}}};
    ID2D1Effect *flood = CreateFlood(Test, Red);
    ID2D1Effect *crop = flood ? CreateCrop(Test, flood, 0.0f, 0.0f, 8.0f, 8.0f) : NULL;
    ID2D1Effect *affine = CreateEffect(Test, &CLSID_D2D12DAffineTransform, "2DAffineTransform");
    ID2D1Image *image = NULL;
    HRESULT hr;

    if (affine && crop)
    {
        SetInputEffect(affine, 0, crop);
        hr = ID2D1Effect_SetValue(affine, D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, D2D1_PROPERTY_TYPE_MATRIX_3X2,
                                  (const BYTE *)&translate, sizeof(translate));
        ok_hr(hr, S_OK);
        image = Output(affine);
    }
    DrawAndCheck(Test, "translated crop", image, NULL, NULL, checks, ARRAYSIZE(checks));
    ReleaseImage(image);
    ReleaseEffect(affine);
    ReleaseEffect(crop);
    ReleaseEffect(flood);
}

static void Draw3DTransform(DRAW_TEST *Test, const char *Name, ID2D1Effect *Input, const D2D1_MATRIX_4X4_F *Matrix,
                            const D2D1_POINT_2F *Offset, const D2D1_RECT_F *Bounds, const EFFECT_PIXEL *Checks, UINT Count)
{
    ID2D1Effect *transform = CreateEffect(Test, &CLSID_D2D13DTransform, "3DTransform");
    D2D1_RECT_F bounds = {-1.0f, -1.0f, -1.0f, -1.0f};
    ID2D1Image *image = NULL;
    HRESULT hr;

    if (transform && Input)
    {
        SetInputEffect(transform, 0, Input);
        hr = ID2D1Effect_SetValue(transform, D2D1_3DTRANSFORM_PROP_TRANSFORM_MATRIX, D2D1_PROPERTY_TYPE_MATRIX_4X4,
                                  (const BYTE *)Matrix, sizeof(*Matrix));
        ok_hr(hr, S_OK);
        image = Output(transform);
    }
    if (image && Bounds)
    {
        hr = ID2D1DeviceContext_GetImageLocalBounds(Test->Context, image, &bounds);
        ok_hr(hr, S_OK);
        ok(fabsf(bounds.left - Bounds->left) <= 1.0f && fabsf(bounds.top - Bounds->top) <= 1.0f &&
           fabsf(bounds.right - Bounds->right) <= 1.0f && fabsf(bounds.bottom - Bounds->bottom) <= 1.0f,
           "%s: bounds (%.2f,%.2f)-(%.2f,%.2f)\n", Name, bounds.left, bounds.top, bounds.right, bounds.bottom);
    }
    DrawAndCheck(Test, Name, image, Offset, NULL, Checks, Count);
    ReleaseImage(image);
    ReleaseEffect(transform);
}

static void Test3DTransform(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL translated[] = {{12, 4, 0, 0, 255, 255}, {20, 4, 255, 0, 0, 255}, {4, 4, 0, 0, 0, 0},
                                              {26, 4, 0, 0, 0, 0}, {12, 18, 0, 0, 0, 0}};
    static const EFFECT_PIXEL halved[] = {{2, 4, 0, 0, 255, 255}, {6, 4, 255, 0, 0, 255}, {10, 4, 0, 0, 0, 0},
                                          {2, 10, 0, 0, 0, 0}};
    static const EFFECT_PIXEL tilted[] = {{2, 4, 0, 0, 255, 255}, {7, 4, 255, 0, 0, 255}, {2, 12, 0, 0, 255, 255},
                                          {7, 12, 0, 0, 0, 0}, {12, 4, 0, 0, 0, 0}};
    static const EFFECT_PIXEL behind[] = {{36, 36, 0, 0, 255, 255}, {56, 36, 0, 0, 255, 255}, {12, 28, 0, 0, 0, 0},
                                          {4, 28, 0, 0, 0, 0}, {28, 36, 0, 0, 0, 0}};
    static const D2D1_RECT_F translated_bounds = {8.0f, 0.0f, 24.0f, 16.0f}, halved_bounds = {0.0f, 0.0f, 8.0f, 8.0f};
    static const D2D1_POINT_2F offset = {32.0f, 32.0f};
    D2D1_MATRIX_4X4_F matrix = {{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                  0.0f, 0.0f, 1.0f, 0.0f, 8.0f, 0.0f, 0.0f, 1.0f}}};
    ID2D1Effect *red = CreateFlood(Test, Red), *blue = CreateFlood(Test, Blue);
    ID2D1Effect *left = red ? CreateCrop(Test, red, 0.0f, 0.0f, 8.0f, 16.0f) : NULL;
    ID2D1Effect *right = blue ? CreateCrop(Test, blue, 8.0f, 0.0f, 16.0f, 16.0f) : NULL;
    ID2D1Effect *both = CreateEffect(Test, &CLSID_D2D1Composite, "Composite");

    if (both && left && right)
    {
        SetInputEffect(both, 0, left);
        SetInputEffect(both, 1, right);

        Draw3DTransform(Test, "3D translation", both, &matrix, NULL, &translated_bounds, translated, ARRAYSIZE(translated));

        matrix._41 = 0.0f;
        matrix._44 = 2.0f;
        Draw3DTransform(Test, "constant w", both, &matrix, NULL, &halved_bounds, halved, ARRAYSIZE(halved));

        matrix._44 = 1.0f;
        matrix._14 = 1.0f / 16.0f;
        Draw3DTransform(Test, "perspective", both, &matrix, NULL, NULL, tilted, ARRAYSIZE(tilted));

        matrix._14 = -1.0f / 8.0f;
        Draw3DTransform(Test, "behind the viewer", both, &matrix, &offset, NULL, behind, ARRAYSIZE(behind));
    }
    ReleaseEffect(both);
    ReleaseEffect(right);
    ReleaseEffect(left);
    ReleaseEffect(blue);
    ReleaseEffect(red);
}

static void TestAtlasAndTile(DRAW_TEST *Test)
{
    static const EFFECT_PIXEL atlas_checks[] = {{1, 1, 0, 0, 255, 255}, {6, 6, 255, 0, 0, 255}, {10, 2, 0, 0, 0, 0},
                                                {2, 10, 0, 0, 0, 0}};
    static const EFFECT_PIXEL tile_checks[] = {{37, 33, 0, 0, 255, 255}, {41, 33, 255, 0, 0, 255}, {45, 33, 0, 0, 255, 255},
                                               {33, 33, 255, 0, 0, 255}, {29, 33, 0, 0, 255, 255}, {25, 25, 255, 0, 0, 255},
                                               {61, 61, 0, 0, 255, 255}};
    static const D2D1_VECTOR_4F atlas_rect = {4.0f, 2.0f, 12.0f, 10.0f}, inner_rect = {5.0f, 3.0f, 11.0f, 9.0f};
    static const D2D1_VECTOR_4F tile_rect = {4.0f, 0.0f, 12.0f, 8.0f};
    static const D2D1_POINT_2F offset = {32.0f, 32.0f};
    ID2D1Effect *red = CreateFlood(Test, Red), *blue = CreateFlood(Test, Blue);
    ID2D1Effect *left = red ? CreateCrop(Test, red, 0.0f, 0.0f, 8.0f, 16.0f) : NULL;
    ID2D1Effect *right = blue ? CreateCrop(Test, blue, 8.0f, 0.0f, 16.0f, 16.0f) : NULL;
    ID2D1Effect *both = CreateEffect(Test, &CLSID_D2D1Composite, "Composite");
    ID2D1Effect *atlas = CreateEffect(Test, &CLSID_D2D1Atlas, "Atlas");
    ID2D1Effect *tile = CreateEffect(Test, &CLSID_D2D1Tile, "Tile");
    D2D1_RECT_F bounds = {9.0f, 9.0f, 9.0f, 9.0f};
    ID2D1Image *image;
    HRESULT hr;

    if (both && left && right)
    {
        SetInputEffect(both, 0, left);
        SetInputEffect(both, 1, right);
        if (atlas)
        {
            SetInputEffect(atlas, 0, both);
            hr = ID2D1Effect_SetValue(atlas, D2D1_ATLAS_PROP_INPUT_RECT, D2D1_PROPERTY_TYPE_VECTOR4,
                                      (const BYTE *)&atlas_rect, sizeof(atlas_rect));
            ok_hr(hr, S_OK);
            hr = ID2D1Effect_SetValue(atlas, D2D1_ATLAS_PROP_INPUT_PADDING_RECT, D2D1_PROPERTY_TYPE_VECTOR4,
                                      (const BYTE *)&atlas_rect, sizeof(atlas_rect));
            ok_hr(hr, S_OK);
            image = Output(atlas);
            DrawAndCheck(Test, "atlas", image, NULL, NULL, atlas_checks, ARRAYSIZE(atlas_checks));
            hr = ID2D1DeviceContext_GetImageLocalBounds(Test->Context, image, &bounds);
            ok_hr(hr, S_OK);
            ok(bounds.left == 0.0f && bounds.top == 0.0f && bounds.right == 8.0f && bounds.bottom == 8.0f,
               "atlas bounds %g,%g,%g,%g\n", bounds.left, bounds.top, bounds.right, bounds.bottom);
            hr = ID2D1Effect_SetValue(atlas, D2D1_ATLAS_PROP_INPUT_PADDING_RECT, D2D1_PROPERTY_TYPE_VECTOR4,
                                      (const BYTE *)&inner_rect, sizeof(inner_rect));
            ok_hr(hr, S_OK);
            hr = ID2D1DeviceContext_GetImageLocalBounds(Test->Context, image, &bounds);
            ok_hr(hr, E_INVALIDARG);
            ok(bounds.left == 0.0f && bounds.top == 0.0f && bounds.right == 8.0f && bounds.bottom == 8.0f,
               "a failed call set the bounds to %g,%g,%g,%g\n", bounds.left, bounds.top, bounds.right, bounds.bottom);
            ReleaseImage(image);
        }
        if (tile)
        {
            SetInputEffect(tile, 0, both);
            hr = ID2D1Effect_SetValue(tile, D2D1_TILE_PROP_RECT, D2D1_PROPERTY_TYPE_VECTOR4,
                                      (const BYTE *)&tile_rect, sizeof(tile_rect));
            ok_hr(hr, S_OK);
            image = Output(tile);
            DrawAndCheck(Test, "tile", image, &offset, NULL, tile_checks, ARRAYSIZE(tile_checks));
            ReleaseImage(image);
        }
    }
    ReleaseEffect(tile);
    ReleaseEffect(atlas);
    ReleaseEffect(both);
    ReleaseEffect(right);
    ReleaseEffect(left);
    ReleaseEffect(blue);
    ReleaseEffect(red);
}

static BOOL CreateTest(DRAW_TEST *Test, ID3D11Device *Device)
{
    D2D1_BITMAP_PROPERTIES1 target_props = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96.0f, 96.0f,
                                            D2D1_BITMAP_OPTIONS_TARGET, NULL};
    D2D1_BITMAP_PROPERTIES1 staging_props = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96.0f, 96.0f,
                                             D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, NULL};
    D2D1_SIZE_U size = {SIZE, SIZE};
    ID2D1Device *device = NULL;
    IDXGIDevice *dxgi = NULL;
    HRESULT hr;

    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&dxgi);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Test->Factory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateDevice(Test->Factory, dxgi, &device);
    if (SUCCEEDED(hr))
        hr = ID2D1Device_CreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Test->Context);
    ok_hr(hr, S_OK);
    if (device)
        ID2D1Device_Release(device);
    IDXGIDevice_Release(dxgi);
    if (FAILED(hr))
        return FALSE;

    hr = ID2D1DeviceContext_CreateBitmap(Test->Context, size, NULL, 0, &target_props, &Test->Target);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateBitmap(Test->Context, size, NULL, 0, &staging_props, &Test->Staging);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    ID2D1DeviceContext_SetTarget(Test->Context, (ID2D1Image *)Test->Target);
    return TRUE;
}

static void DestroyTest(DRAW_TEST *Test)
{
    if (Test->Staging)
        ID2D1Bitmap1_Release(Test->Staging);
    if (Test->Target)
        ID2D1Bitmap1_Release(Test->Target);
    if (Test->Context)
        ID2D1DeviceContext_Release(Test->Context);
    if (Test->Factory)
        ID2D1Factory1_Release(Test->Factory);
}

START_TEST(EffectDraw)
{
    ID3D11Device *device = NULL;
    DRAW_TEST test;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                               D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("No Direct3D 11 device, hr 0x%lx\n", hr);
        return;
    }

    ZeroMemory(&test, sizeof(test));
    if (CreateTest(&test, device))
    {
        TestFlood(&test);
        TestCrop(&test);
        TestOpacity(&test);
        TestComposite(&test);
        TestColorMatrix(&test);
        TestAffineTransform(&test);
        Test3DTransform(&test);
        TestAtlasAndTile(&test);
    }
    DestroyTest(&test);
    ID3D11Device_Release(device);
}
