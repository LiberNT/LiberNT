/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the registration, the properties and the defaults of Direct2D built-in effects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <float.h>
#include <initguid.h>
#include <d2d1_3.h>
#include <d2d1effects_2.h>
#include <wincodec.h>
#include <math.h>

typedef struct _EFFECT_NAMES
{
    PCSTR Effect;
    const CLSID *Clsid;
    UINT32 PropertyCount;
    UINT32 Inputs;
    PCWSTR Names[11];
} EFFECT_NAMES;

static const EFFECT_NAMES Registrations[] =
{
    { "3DTransform", &CLSID_D2D13DTransform, 3, 1, { L"InterpolationMode", L"BorderMode", L"TransformMatrix" } },
    { "Atlas", &CLSID_D2D1Atlas, 2, 1, { L"InputRect", L"InputPaddingRect" } },
    { "Tile", &CLSID_D2D1Tile, 1, 1, { L"Rect" } },
    { "Histogram", &CLSID_D2D1Histogram, 3, 1, { L"NumBins", L"ChannelSelect", L"HistogramOutput" } },
    { "ColorManagement", &CLSID_D2D1ColorManagement, 6, 1,
      { L"SourceColorContext", L"SourceRenderingIntent", L"DestinationColorContext", L"DestinationRenderingIntent",
        L"AlphaMode", L"Quality" } },
    { "ConvolveMatrix", &CLSID_D2D1ConvolveMatrix, 11, 1,
      { L"KernelUnitLength", L"ScaleMode", L"KernelSizeX", L"KernelSizeY", L"KernelMatrix", L"Divisor", L"Bias",
        L"KernelOffset", L"PreserveAlpha", L"BorderMode", L"ClampOutput" } },
    { "Opacity", &CLSID_D2D1Opacity, 1, 1, { L"Opacity" } },
    { "Emboss", &CLSID_D2D1Emboss, 2, 1, { NULL } },
    { "Contrast", &CLSID_D2D1Contrast, 2, 1, { NULL } },
    { "AlphaMask", &CLSID_D2D1AlphaMask, 0, 2, { NULL } },
    { "Premultiply", &CLSID_D2D1Premultiply, 0, 1, { NULL } },
    { "UnPremultiply", &CLSID_D2D1UnPremultiply, 0, 1, { NULL } },
    { "WhiteLevelAdjustment", &CLSID_D2D1WhiteLevelAdjustment, 2, 1, { L"InputWhiteLevel", L"OutputWhiteLevel" } },
};

static UINT32 GetUInt32(ID2D1Properties *Properties, UINT32 Index)
{
    UINT32 Value = ~0u;

    ID2D1Properties_GetValue(Properties, Index, D2D1_PROPERTY_TYPE_UINT32, (BYTE *)&Value, sizeof(Value));
    return Value;
}

static void TestRegistrations(ID2D1Factory1 *Factory)
{
    ID2D1Properties *Properties;
    WCHAR Name[64];
    UINT32 Effect, Index;
    HRESULT hr;

    for (Effect = 0; Effect < ARRAYSIZE(Registrations); Effect++)
    {
        const EFFECT_NAMES *Expected = &Registrations[Effect];

        Properties = NULL;
        hr = ID2D1Factory1_GetEffectProperties(Factory, Expected->Clsid, &Properties);
        ok(hr == S_OK, "%s: GetEffectProperties returned %#lx\n", Expected->Effect, hr);
        if (FAILED(hr))
            continue;

        ok(ID2D1Properties_GetPropertyCount(Properties) == Expected->PropertyCount, "%s: %u custom properties\n",
           Expected->Effect, ID2D1Properties_GetPropertyCount(Properties));
        ok(GetUInt32(Properties, D2D1_PROPERTY_MIN_INPUTS) == Expected->Inputs, "%s: minimum inputs %u\n",
           Expected->Effect, GetUInt32(Properties, D2D1_PROPERTY_MIN_INPUTS));
        ok(GetUInt32(Properties, D2D1_PROPERTY_MAX_INPUTS) == Expected->Inputs, "%s: maximum inputs %u\n",
           Expected->Effect, GetUInt32(Properties, D2D1_PROPERTY_MAX_INPUTS));
        for (Index = 0; Index < ARRAYSIZE(Expected->Names) && Expected->Names[Index]; Index++)
        {
            ZeroMemory(Name, sizeof(Name));
            hr = ID2D1Properties_GetPropertyName(Properties, Index, Name, ARRAYSIZE(Name));
            ok(hr == S_OK, "%s: GetPropertyName(%u) returned %#lx\n", Expected->Effect, Index, hr);
            ok(!wcscmp(Name, Expected->Names[Index]), "%s: property %u is %ls\n", Expected->Effect, Index, Name);
        }
        ID2D1Properties_Release(Properties);
    }

    hr = ID2D1Factory1_GetEffectProperties(Factory, &CLSID_D2D1Histogram, &Properties);
    if (SUCCEEDED(hr))
    {
        ok(ID2D1Properties_GetType(Properties, D2D1_HISTOGRAM_PROP_NUM_BINS) == D2D1_PROPERTY_TYPE_UINT32,
           "NumBins type %u\n", ID2D1Properties_GetType(Properties, D2D1_HISTOGRAM_PROP_NUM_BINS));
        ok(ID2D1Properties_GetType(Properties, D2D1_HISTOGRAM_PROP_CHANNEL_SELECT) == D2D1_PROPERTY_TYPE_ENUM,
           "ChannelSelect type %u\n", ID2D1Properties_GetType(Properties, D2D1_HISTOGRAM_PROP_CHANNEL_SELECT));
        ID2D1Properties_Release(Properties);
    }
    hr = ID2D1Factory1_GetEffectProperties(Factory, &CLSID_D2D1ColorManagement, &Properties);
    if (SUCCEEDED(hr))
    {
        ok(ID2D1Properties_GetType(Properties, D2D1_COLORMANAGEMENT_PROP_SOURCE_COLOR_CONTEXT) ==
           D2D1_PROPERTY_TYPE_COLOR_CONTEXT, "SourceContext type %u\n",
           ID2D1Properties_GetType(Properties, D2D1_COLORMANAGEMENT_PROP_SOURCE_COLOR_CONTEXT));
        ok(ID2D1Properties_GetType(Properties, D2D1_COLORMANAGEMENT_PROP_QUALITY) == D2D1_PROPERTY_TYPE_ENUM,
           "Quality type %u\n", ID2D1Properties_GetType(Properties, D2D1_COLORMANAGEMENT_PROP_QUALITY));
        ID2D1Properties_Release(Properties);
    }
}

static ID2D1Effect *CreateEffect(ID2D1DeviceContext *Context, const CLSID *Clsid, PCSTR Name)
{
    ID2D1Effect *Effect = NULL;
    HRESULT hr = ID2D1DeviceContext_CreateEffect(Context, Clsid, &Effect);

    ok(hr == S_OK, "%s: CreateEffect returned %#lx\n", Name, hr);
    return Effect;
}

static float GetFloat(ID2D1Effect *Effect, UINT32 Index)
{
    float Value = -12345.0f;

    ID2D1Effect_GetValue(Effect, Index, D2D1_PROPERTY_TYPE_FLOAT, (BYTE *)&Value, sizeof(Value));
    return Value;
}

static UINT32 GetEffectUInt32(ID2D1Effect *Effect, UINT32 Index, D2D1_PROPERTY_TYPE Type)
{
    UINT32 Value = ~0u;

    ID2D1Effect_GetValue(Effect, Index, Type, (BYTE *)&Value, sizeof(Value));
    return Value;
}

static void Test3DTransform(ID2D1DeviceContext *Context)
{
    static const D2D1_MATRIX_4X4_F Identity = {{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                                 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}}};
    ID2D1Effect *Effect = CreateEffect(Context, &CLSID_D2D13DTransform, "3DTransform");
    D2D1_MATRIX_4X4_F Matrix;
    HRESULT hr;

    if (!Effect)
        return;
    ok(GetEffectUInt32(Effect, D2D1_3DTRANSFORM_PROP_INTERPOLATION_MODE, D2D1_PROPERTY_TYPE_ENUM) ==
       D2D1_3DTRANSFORM_INTERPOLATION_MODE_LINEAR, "default InterpolationMode %u\n",
       GetEffectUInt32(Effect, D2D1_3DTRANSFORM_PROP_INTERPOLATION_MODE, D2D1_PROPERTY_TYPE_ENUM));
    ok(GetEffectUInt32(Effect, D2D1_3DTRANSFORM_PROP_BORDER_MODE, D2D1_PROPERTY_TYPE_ENUM) == D2D1_BORDER_MODE_SOFT,
       "default BorderMode %u\n", GetEffectUInt32(Effect, D2D1_3DTRANSFORM_PROP_BORDER_MODE, D2D1_PROPERTY_TYPE_ENUM));
    ok(ID2D1Effect_GetType(Effect, D2D1_3DTRANSFORM_PROP_TRANSFORM_MATRIX) == D2D1_PROPERTY_TYPE_MATRIX_4X4,
       "TransformMatrix type %u\n", ID2D1Effect_GetType(Effect, D2D1_3DTRANSFORM_PROP_TRANSFORM_MATRIX));
    FillMemory(&Matrix, sizeof(Matrix), 0xCC);
    hr = ID2D1Effect_GetValue(Effect, D2D1_3DTRANSFORM_PROP_TRANSFORM_MATRIX, D2D1_PROPERTY_TYPE_MATRIX_4X4,
                              (BYTE *)&Matrix, sizeof(Matrix));
    ok(hr == S_OK, "GetValue returned %#lx\n", hr);
    ok(!memcmp(&Matrix, &Identity, sizeof(Matrix)), "the default TransformMatrix is not the identity\n");
    ID2D1Effect_Release(Effect);
}

static void CheckRect(ID2D1DeviceContext *Context, const CLSID *Clsid, PCSTR Name, UINT32 Index, float Left, float Top,
                      float Right, float Bottom)
{
    ID2D1Effect *Effect = CreateEffect(Context, Clsid, Name);
    D2D1_VECTOR_4F Rect = { 0.0f };
    HRESULT hr;

    if (!Effect)
        return;
    hr = ID2D1Effect_GetValue(Effect, Index, D2D1_PROPERTY_TYPE_VECTOR4, (BYTE *)&Rect, sizeof(Rect));
    ok(hr == S_OK, "%s: GetValue(%u) returned %#lx\n", Name, Index, hr);
    ok(Rect.x == Left && Rect.y == Top && Rect.z == Right && Rect.w == Bottom, "%s: property %u is %g,%g,%g,%g\n",
       Name, Index, Rect.x, Rect.y, Rect.z, Rect.w);
    ID2D1Effect_Release(Effect);
}

static void TestAtlasAndTile(ID2D1DeviceContext *Context)
{
    CheckRect(Context, &CLSID_D2D1Atlas, "Atlas", D2D1_ATLAS_PROP_INPUT_RECT, 0.0f, 0.0f, INFINITY, INFINITY);
    CheckRect(Context, &CLSID_D2D1Atlas, "Atlas", D2D1_ATLAS_PROP_INPUT_PADDING_RECT, 0.0f, 0.0f, INFINITY,
              INFINITY);
    CheckRect(Context, &CLSID_D2D1Tile, "Tile", D2D1_TILE_PROP_RECT, 0.0f, 0.0f, 100.0f, 100.0f);
}

static void TestHistogram(ID2D1DeviceContext *Context)
{
    ID2D1Effect *Effect = CreateEffect(Context, &CLSID_D2D1Histogram, "Histogram");
    float Output[4] = { 0.0f };
    UINT32 Bins;
    HRESULT hr;

    if (!Effect)
        return;
    ok(GetEffectUInt32(Effect, D2D1_HISTOGRAM_PROP_NUM_BINS, D2D1_PROPERTY_TYPE_UINT32) == 256, "default NumBins %u\n",
       GetEffectUInt32(Effect, D2D1_HISTOGRAM_PROP_NUM_BINS, D2D1_PROPERTY_TYPE_UINT32));
    ok(GetEffectUInt32(Effect, D2D1_HISTOGRAM_PROP_CHANNEL_SELECT, D2D1_PROPERTY_TYPE_ENUM) == D2D1_CHANNEL_SELECTOR_R,
       "default ChannelSelect %u\n", GetEffectUInt32(Effect, D2D1_HISTOGRAM_PROP_CHANNEL_SELECT, D2D1_PROPERTY_TYPE_ENUM));
    ok(ID2D1Effect_GetValueSize(Effect, D2D1_HISTOGRAM_PROP_HISTOGRAM_OUTPUT) == 0,
       "HistogramOutput holds %u bytes before drawing\n",
       ID2D1Effect_GetValueSize(Effect, D2D1_HISTOGRAM_PROP_HISTOGRAM_OUTPUT));

    Bins = 64;
    hr = ID2D1Effect_SetValue(Effect, D2D1_HISTOGRAM_PROP_NUM_BINS, D2D1_PROPERTY_TYPE_UINT32, (const BYTE *)&Bins,
                              sizeof(Bins));
    ok_hr(hr, S_OK);
    ok(ID2D1Effect_GetValueSize(Effect, D2D1_HISTOGRAM_PROP_HISTOGRAM_OUTPUT) == 0,
       "HistogramOutput holds %u bytes for 64 bins before drawing\n",
       ID2D1Effect_GetValueSize(Effect, D2D1_HISTOGRAM_PROP_HISTOGRAM_OUTPUT));

    hr = ID2D1Effect_SetValue(Effect, D2D1_HISTOGRAM_PROP_HISTOGRAM_OUTPUT, D2D1_PROPERTY_TYPE_UNKNOWN,
                              (const BYTE *)Output, sizeof(Output));
    ok(FAILED(hr), "setting the output property returned %#lx\n", hr);
    ID2D1Effect_Release(Effect);
}

static void TestColorManagement(ID2D1DeviceContext *Context)
{
    ID2D1Effect *Effect = CreateEffect(Context, &CLSID_D2D1ColorManagement, "ColorManagement");
    ID2D1ColorContext *Color = NULL, *Read = (ID2D1ColorContext *)(ULONG_PTR)1;
    HRESULT hr;

    if (!Effect)
        return;
    hr = ID2D1Effect_GetValue(Effect, D2D1_COLORMANAGEMENT_PROP_SOURCE_COLOR_CONTEXT, D2D1_PROPERTY_TYPE_COLOR_CONTEXT,
                              (BYTE *)&Read, sizeof(Read));
    ok_hr(hr, S_OK);
    ok(Read == NULL, "default SourceContext %p\n", Read);
    ok(GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_SOURCE_RENDERING_INTENT, D2D1_PROPERTY_TYPE_ENUM) ==
       D2D1_COLORMANAGEMENT_RENDERING_INTENT_PERCEPTUAL, "default SourceIntent %u\n",
       GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_SOURCE_RENDERING_INTENT, D2D1_PROPERTY_TYPE_ENUM));
    ok(GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_DESTINATION_RENDERING_INTENT, D2D1_PROPERTY_TYPE_ENUM) ==
       D2D1_COLORMANAGEMENT_RENDERING_INTENT_PERCEPTUAL, "default DestinationIntent %u\n",
       GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_DESTINATION_RENDERING_INTENT, D2D1_PROPERTY_TYPE_ENUM));
    ok(GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_ALPHA_MODE, D2D1_PROPERTY_TYPE_ENUM) ==
       D2D1_COLORMANAGEMENT_ALPHA_MODE_PREMULTIPLIED, "default AlphaMode %u\n",
       GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_ALPHA_MODE, D2D1_PROPERTY_TYPE_ENUM));
    ok(GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_QUALITY, D2D1_PROPERTY_TYPE_ENUM) ==
       D2D1_COLORMANAGEMENT_QUALITY_NORMAL, "default Quality %u\n",
       GetEffectUInt32(Effect, D2D1_COLORMANAGEMENT_PROP_QUALITY, D2D1_PROPERTY_TYPE_ENUM));

    hr = ID2D1DeviceContext_CreateColorContext(Context, D2D1_COLOR_SPACE_SRGB, NULL, 0, &Color);
    ok_hr(hr, S_OK);
    if (Color)
    {
        hr = ID2D1Effect_SetValue(Effect, D2D1_COLORMANAGEMENT_PROP_DESTINATION_COLOR_CONTEXT,
                                  D2D1_PROPERTY_TYPE_COLOR_CONTEXT, (const BYTE *)&Color, sizeof(Color));
        ok_hr(hr, S_OK);
        Read = NULL;
        hr = ID2D1Effect_GetValue(Effect, D2D1_COLORMANAGEMENT_PROP_DESTINATION_COLOR_CONTEXT,
                                  D2D1_PROPERTY_TYPE_COLOR_CONTEXT, (BYTE *)&Read, sizeof(Read));
        ok_hr(hr, S_OK);
        ok(Read == Color, "DestinationContext %p, set %p\n", Read, Color);
        if (Read)
            ID2D1ColorContext_Release(Read);
        ID2D1ColorContext_Release(Color);
    }
    ID2D1Effect_Release(Effect);
}

static void TestConvolveMatrix(ID2D1DeviceContext *Context)
{
    static const float Identity[9] = { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    ID2D1Effect *Effect = CreateEffect(Context, &CLSID_D2D1ConvolveMatrix, "ConvolveMatrix");
    float Kernel[9];
    D2D1_VECTOR_2F UnitLength = { 0.0f, 0.0f };
    D2D1_VECTOR_2F Offset = { -1.0f, -1.0f };
    HRESULT hr;

    if (!Effect)
        return;
    hr = ID2D1Effect_GetValue(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_UNIT_LENGTH, D2D1_PROPERTY_TYPE_VECTOR2,
                              (BYTE *)&UnitLength, sizeof(UnitLength));
    ok_hr(hr, S_OK);
    ok(UnitLength.x == 1.0f && UnitLength.y == 1.0f, "default KernelUnitLength %f,%f\n", UnitLength.x, UnitLength.y);
    ok(GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_SCALE_MODE, D2D1_PROPERTY_TYPE_ENUM) ==
       D2D1_CONVOLVEMATRIX_SCALE_MODE_LINEAR, "default ScaleMode %u\n",
       GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_SCALE_MODE, D2D1_PROPERTY_TYPE_ENUM));
    ok(GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_SIZE_X, D2D1_PROPERTY_TYPE_UINT32) == 3,
       "default KernelSizeX %u\n", GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_SIZE_X, D2D1_PROPERTY_TYPE_UINT32));
    ok(GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_SIZE_Y, D2D1_PROPERTY_TYPE_UINT32) == 3,
       "default KernelSizeY %u\n", GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_SIZE_Y, D2D1_PROPERTY_TYPE_UINT32));
    ok(ID2D1Effect_GetValueSize(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_MATRIX) == sizeof(Identity),
       "default KernelMatrix holds %u bytes\n", ID2D1Effect_GetValueSize(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_MATRIX));
    ZeroMemory(Kernel, sizeof(Kernel));
    hr = ID2D1Effect_GetValue(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_MATRIX, D2D1_PROPERTY_TYPE_UNKNOWN,
                              (BYTE *)Kernel, sizeof(Kernel));
    ok_hr(hr, S_OK);
    ok(!memcmp(Kernel, Identity, sizeof(Identity)), "default KernelMatrix differs\n");
    ok(GetFloat(Effect, D2D1_CONVOLVEMATRIX_PROP_DIVISOR) == 1.0f, "default Divisor %f\n",
       GetFloat(Effect, D2D1_CONVOLVEMATRIX_PROP_DIVISOR));
    ok(GetFloat(Effect, D2D1_CONVOLVEMATRIX_PROP_BIAS) == 0.0f, "default Bias %f\n",
       GetFloat(Effect, D2D1_CONVOLVEMATRIX_PROP_BIAS));
    hr = ID2D1Effect_GetValue(Effect, D2D1_CONVOLVEMATRIX_PROP_KERNEL_OFFSET, D2D1_PROPERTY_TYPE_VECTOR2,
                              (BYTE *)&Offset, sizeof(Offset));
    ok_hr(hr, S_OK);
    ok(Offset.x == 0.0f && Offset.y == 0.0f, "default KernelOffset %f,%f\n", Offset.x, Offset.y);
    ok(GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_PRESERVE_ALPHA, D2D1_PROPERTY_TYPE_BOOL) == FALSE,
       "default PreserveAlpha %u\n", GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_PRESERVE_ALPHA, D2D1_PROPERTY_TYPE_BOOL));
    ok(GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_BORDER_MODE, D2D1_PROPERTY_TYPE_ENUM) == D2D1_BORDER_MODE_SOFT,
       "default BorderMode %u\n", GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_BORDER_MODE, D2D1_PROPERTY_TYPE_ENUM));
    ok(GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_CLAMP_OUTPUT, D2D1_PROPERTY_TYPE_BOOL) == FALSE,
       "default ClampOutput %u\n", GetEffectUInt32(Effect, D2D1_CONVOLVEMATRIX_PROP_CLAMP_OUTPUT, D2D1_PROPERTY_TYPE_BOOL));
    ID2D1Effect_Release(Effect);
}

static void TestSimpleDefaults(ID2D1DeviceContext *Context)
{
    ID2D1Effect *Effect;

    if ((Effect = CreateEffect(Context, &CLSID_D2D1Opacity, "Opacity")))
    {
        ok(GetFloat(Effect, D2D1_OPACITY_PROP_OPACITY) == 1.0f, "default Opacity %f\n",
           GetFloat(Effect, D2D1_OPACITY_PROP_OPACITY));
        ID2D1Effect_Release(Effect);
    }
    if ((Effect = CreateEffect(Context, &CLSID_D2D1Emboss, "Emboss")))
    {
        ok(GetFloat(Effect, D2D1_EMBOSS_PROP_HEIGHT) == 1.0f, "default emboss height %f\n",
           GetFloat(Effect, D2D1_EMBOSS_PROP_HEIGHT));
        ok(GetFloat(Effect, D2D1_EMBOSS_PROP_DIRECTION) == 0.0f, "default emboss direction %f\n",
           GetFloat(Effect, D2D1_EMBOSS_PROP_DIRECTION));
        ID2D1Effect_Release(Effect);
    }
    if ((Effect = CreateEffect(Context, &CLSID_D2D1Contrast, "Contrast")))
    {
        ok(GetFloat(Effect, D2D1_CONTRAST_PROP_CONTRAST) == 0.0f, "default contrast %f\n",
           GetFloat(Effect, D2D1_CONTRAST_PROP_CONTRAST));
        ok(GetEffectUInt32(Effect, D2D1_CONTRAST_PROP_CLAMP_INPUT, D2D1_PROPERTY_TYPE_BOOL) == FALSE,
           "default contrast clamp %u\n", GetEffectUInt32(Effect, D2D1_CONTRAST_PROP_CLAMP_INPUT, D2D1_PROPERTY_TYPE_BOOL));
        ID2D1Effect_Release(Effect);
    }
    if ((Effect = CreateEffect(Context, &CLSID_D2D1AlphaMask, "AlphaMask")))
    {
        ok(ID2D1Effect_GetInputCount(Effect) == 2, "AlphaMask has %u inputs\n", ID2D1Effect_GetInputCount(Effect));
        ID2D1Effect_Release(Effect);
    }
}

static void TestEffects(ID2D1Factory1 *Factory, IWICImagingFactory *Wic)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = { D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                            { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
                                            0.0f, 0.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT };
    ID2D1DeviceContext *Context = NULL;
    ID2D1RenderTarget *Target = NULL;
    IWICBitmap *Bitmap = NULL;
    HRESULT hr;

    hr = IWICImagingFactory_CreateBitmap(Wic, 16, 16, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &Bitmap);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateWicBitmapRenderTarget(Factory, Bitmap, &Props, &Target);
    if (SUCCEEDED(hr))
        hr = ID2D1RenderTarget_QueryInterface(Target, &IID_ID2D1DeviceContext, (void **)&Context);
    if (FAILED(hr))
    {
        skip("Cannot create a device context, hr %#lx\n", hr);
    }
    else
    {
        Test3DTransform(Context);
    TestAtlasAndTile(Context);
        TestHistogram(Context);
        TestColorManagement(Context);
        TestConvolveMatrix(Context);
        TestSimpleDefaults(Context);
    }

    if (Context)
        ID2D1DeviceContext_Release(Context);
    if (Target)
        ID2D1RenderTarget_Release(Target);
    if (Bitmap)
        IWICBitmap_Release(Bitmap);
}

static void TestRegistrationValueSize(ID2D1Factory1 *Factory)
{
    ID2D1Properties *Properties = NULL;
    HRESULT hr;

    hr = ID2D1Factory1_GetEffectProperties(Factory, &CLSID_D2D1Crop, &Properties);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    ok(ID2D1Properties_GetValueSize(Properties, D2D1_CROP_PROP_RECT) == sizeof(D2D1_VECTOR_4F),
       "registered Rect holds %u bytes\n", ID2D1Properties_GetValueSize(Properties, D2D1_CROP_PROP_RECT));
    ID2D1Properties_Release(Properties);
}

START_TEST(BuiltinEffects)
{
    IWICImagingFactory *Wic = NULL;
    ID2D1Factory1 *Factory = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Factory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                              (void **)&Wic);
    if (FAILED(hr))
    {
        skip("Cannot create the factories, hr %#lx\n", hr);
    }
    else
    {
        TestRegistrations(Factory);
        TestEffects(Factory, Wic);
        TestRegistrationValueSize(Factory);
    }

    if (Wic)
        IWICImagingFactory_Release(Wic);
    if (Factory)
        ID2D1Factory1_Release(Factory);
    CoUninitialize();
}
