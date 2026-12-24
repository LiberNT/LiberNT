/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 11 video processor NV12 to BGRA conversion and state
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11_4.h>
#include <stdlib.h>
#include <wine/test.h>

#define FRAME_SIZE 64

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static ID3D11VideoDevice *Video;
static ID3D11VideoContext *VideoContext;

static BOOL CreateHardwareDevice(void)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter = NULL;
    DXGI_ADAPTER_DESC1 Desc;
    UINT Index;
    HRESULT hr;

    hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&Factory);
    if (FAILED(hr))
        return FALSE;
    for (Index = 0; IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter) == S_OK; ++Index)
    {
        hr = IDXGIAdapter1_GetDesc1(Adapter, &Desc);
        if (SUCCEEDED(hr) && Desc.VendorId != 0x1414 && !(Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
        {
            hr = D3D11CreateDevice((IDXGIAdapter *)Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                   Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION, &Device, NULL, &Context);
            ok(hr == S_OK, "D3D11CreateDevice(VIDEO_SUPPORT) on %04x:%04x returned 0x%08lx\n",
               Desc.VendorId, Desc.DeviceId, hr);
            IDXGIAdapter1_Release(Adapter);
            IDXGIFactory1_Release(Factory);
            return hr == S_OK;
        }
        IDXGIAdapter1_Release(Adapter);
    }
    IDXGIFactory1_Release(Factory);
    return FALSE;
}

static void CheckNv12Source(ID3D11Texture2D *Source)
{
    D3D11_TEXTURE2D_DESC Desc = { FRAME_SIZE, FRAME_SIZE, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_STAGING, 0,
                                  D3D11_CPU_ACCESS_READ, 0 };
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Texture2D *Staging = NULL;
    const BYTE *Base;
    HRESULT hr;

    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Staging);
    ok(hr == S_OK, "CreateTexture2D(NV12 staging) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Staging, (ID3D11Resource *)Source);
    hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(hr == S_OK, "Map(NV12 staging) returned 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        Base = (const BYTE *)Mapped.pData;
        ok(Base[0] == 81 && Base[(SIZE_T)(FRAME_SIZE - 1) * Mapped.RowPitch] == 126, "NV12 luma %u %u\n", Base[0],
           Base[(SIZE_T)(FRAME_SIZE - 1) * Mapped.RowPitch]);
        Base += (SIZE_T)FRAME_SIZE * Mapped.RowPitch;
        ok(Base[0] == 90 && Base[1] == 240, "NV12 top chroma %u %u\n", Base[0], Base[1]);
        Base += (SIZE_T)(FRAME_SIZE / 2 - 1) * Mapped.RowPitch;
        ok(Base[0] == 128 && Base[1] == 128, "NV12 bottom chroma %u %u\n", Base[0], Base[1]);
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
    }
    ID3D11Texture2D_Release(Staging);
}

static ID3D11Texture2D *CreateNv12Source(void)
{
    D3D11_TEXTURE2D_DESC Desc = { FRAME_SIZE, FRAME_SIZE, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    BYTE Planes[FRAME_SIZE * FRAME_SIZE * 3 / 2];
    D3D11_SUBRESOURCE_DATA Data = { Planes, FRAME_SIZE, 0 };
    ID3D11Texture2D *Texture = NULL;
    BYTE *Chroma = Planes + FRAME_SIZE * FRAME_SIZE;
    UINT x, y;
    HRESULT hr;

    for (y = 0; y < FRAME_SIZE; ++y)
        memset(Planes + y * FRAME_SIZE, y < FRAME_SIZE / 2 ? 81 : 126, FRAME_SIZE);
    for (y = 0; y < FRAME_SIZE / 2; ++y)
    {
        for (x = 0; x < FRAME_SIZE; x += 2)
        {
            Chroma[y * FRAME_SIZE + x] = y < FRAME_SIZE / 4 ? 90 : 128;
            Chroma[y * FRAME_SIZE + x + 1] = y < FRAME_SIZE / 4 ? 240 : 128;
        }
    }
    hr = ID3D11Device_CreateTexture2D(Device, &Desc, &Data, &Texture);
    ok(hr == S_OK, "CreateTexture2D(NV12 source) returned 0x%08lx\n", hr);
    if (Texture)
        CheckNv12Source(Texture);
    return Texture;
}

static void CheckPixel(const BYTE *Pixel, BYTE B, BYTE G, BYTE R, const char *Name)
{
    ok(abs(Pixel[0] - B) <= 4 && abs(Pixel[1] - G) <= 4 && abs(Pixel[2] - R) <= 4 && Pixel[3] == 0xff,
       "%s pixel is %u,%u,%u,%u (BGRA), expected about %u,%u,%u,255\n", Name, Pixel[0], Pixel[1], Pixel[2], Pixel[3],
       B, G, R);
}

static void CheckOutput(ID3D11Texture2D *Output)
{
    D3D11_TEXTURE2D_DESC Desc = { FRAME_SIZE, FRAME_SIZE, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_STAGING,
                                  0, D3D11_CPU_ACCESS_READ, 0 };
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Texture2D *Staging = NULL;
    const BYTE *Base;
    HRESULT hr;

    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Staging);
    ok(hr == S_OK, "CreateTexture2D(BGRA staging) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Staging, (ID3D11Resource *)Output);
    hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(hr == S_OK, "Map(BGRA staging) returned 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        Base = (const BYTE *)Mapped.pData;
        CheckPixel(Base + (SIZE_T)(FRAME_SIZE / 4) * Mapped.RowPitch + (FRAME_SIZE / 2) * 4, 0, 0, 254, "BT.601 red");
        CheckPixel(Base + (SIZE_T)(FRAME_SIZE * 3 / 4) * Mapped.RowPitch + (FRAME_SIZE / 2) * 4, 128, 128, 128,
                   "BT.601 grey");
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
    }
    ID3D11Texture2D_Release(Staging);
}

static void TestEnumerator(ID3D11VideoProcessorEnumerator *Enumerator, const D3D11_VIDEO_PROCESSOR_CONTENT_DESC *Content)
{
    D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS RateCaps;
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC OutContent;
    D3D11_VIDEO_PROCESSOR_CAPS Caps;
    UINT Flags;
    HRESULT hr;

    hr = ID3D11VideoProcessorEnumerator_GetVideoProcessorContentDesc(Enumerator, &OutContent);
    ok(hr == S_OK, "GetVideoProcessorContentDesc returned 0x%08lx\n", hr);
    ok(!memcmp(&OutContent, Content, sizeof(*Content)), "content description differs\n");
    Flags = 0;
    hr = ID3D11VideoProcessorEnumerator_CheckVideoProcessorFormat(Enumerator, DXGI_FORMAT_NV12, &Flags);
    ok(hr == S_OK, "CheckVideoProcessorFormat(NV12) returned 0x%08lx\n", hr);
    ok(Flags & D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_INPUT, "NV12 is no video processor input, flags %#x\n", Flags);
    Flags = 0;
    hr = ID3D11VideoProcessorEnumerator_CheckVideoProcessorFormat(Enumerator, DXGI_FORMAT_B8G8R8A8_UNORM, &Flags);
    ok(hr == S_OK, "CheckVideoProcessorFormat(BGRA) returned 0x%08lx\n", hr);
    ok(Flags & D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_OUTPUT, "BGRA is no video processor output, flags %#x\n", Flags);
    hr = ID3D11VideoProcessorEnumerator_GetVideoProcessorCaps(Enumerator, &Caps);
    ok(hr == S_OK, "GetVideoProcessorCaps returned 0x%08lx\n", hr);
    ok(Caps.RateConversionCapsCount != 0, "no rate conversion capability\n");
    ok(Caps.MaxInputStreams != 0, "no input stream\n");
    hr = ID3D11VideoProcessorEnumerator_GetVideoProcessorRateConversionCaps(Enumerator, 0, &RateCaps);
    ok(hr == S_OK, "GetVideoProcessorRateConversionCaps(0) returned 0x%08lx\n", hr);
    hr = ID3D11VideoProcessorEnumerator_GetVideoProcessorRateConversionCaps(Enumerator, Caps.RateConversionCapsCount,
                                                                             &RateCaps);
    ok(hr == E_INVALIDARG, "GetVideoProcessorRateConversionCaps(count) returned 0x%08lx\n", hr);
}

static void TestDefaults(ID3D11VideoProcessor *Processor)
{
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE Space;
    D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE Fill;
    D3D11_VIDEO_PROCESSOR_OUTPUT_RATE Rate;
    D3D11_VIDEO_PROCESSOR_ROTATION Rotation;
    D3D11_VIDEO_FRAME_FORMAT Format;
    DXGI_RATIONAL Custom, Source, Dest;
    D3D11_VIDEO_COLOR Color;
    BOOL Enabled, Repeat, YCbCr;
    float Alpha, Lower, Upper;
    UINT Stream;
    SIZE Size;
    RECT Rect;
    int Level;

    memset(&Space, 0xcc, sizeof(Space));
    ID3D11VideoContext_VideoProcessorGetOutputColorSpace(VideoContext, Processor, &Space);
    ok(*(UINT *)&Space == 0x20, "output color space %#x\n", *(UINT *)&Space);
    Enabled = 0xcc;
    memset(&Rect, 0xcc, sizeof(Rect));
    ID3D11VideoContext_VideoProcessorGetOutputTargetRect(VideoContext, Processor, &Enabled, &Rect);
    ok(!Enabled && IsRectEmpty(&Rect) && !Rect.left && !Rect.top, "output target rect %d %s\n", Enabled,
       wine_dbgstr_rect(&Rect));
    YCbCr = 0xcc;
    memset(&Color, 0xcc, sizeof(Color));
    ID3D11VideoContext_VideoProcessorGetOutputBackgroundColor(VideoContext, Processor, &YCbCr, &Color);
    ok(!YCbCr && Color.RGBA.R == 0.0f && Color.RGBA.G == 0.0f && Color.RGBA.B == 0.0f && Color.RGBA.A == 1.0f,
       "background %d %f %f %f %f\n", YCbCr, Color.RGBA.R, Color.RGBA.G, Color.RGBA.B, Color.RGBA.A);
    Fill = 0xcc;
    Stream = 0xcc;
    ID3D11VideoContext_VideoProcessorGetOutputAlphaFillMode(VideoContext, Processor, &Fill, &Stream);
    ok(Fill == D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE_OPAQUE && !Stream, "alpha fill %u stream %u\n", Fill, Stream);
    Enabled = 0xcc;
    Size.cx = Size.cy = 0xcc;
    ID3D11VideoContext_VideoProcessorGetOutputConstriction(VideoContext, Processor, &Enabled, &Size);
    ok(!Enabled && Size.cx == 1 && Size.cy == 1, "constriction %d %ld %ld\n", Enabled, Size.cx, Size.cy);
    Enabled = 0xcc;
    ID3D11VideoContext_VideoProcessorGetOutputStereoMode(VideoContext, Processor, &Enabled);
    ok(!Enabled, "stereo mode %d\n", Enabled);
    Format = 0xcc;
    ID3D11VideoContext_VideoProcessorGetStreamFrameFormat(VideoContext, Processor, 0, &Format);
    ok(Format == D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE, "stream frame format %u\n", Format);
    memset(&Space, 0xcc, sizeof(Space));
    ID3D11VideoContext_VideoProcessorGetStreamColorSpace(VideoContext, Processor, 0, &Space);
    ok(*(UINT *)&Space == 0x20, "stream color space %#x\n", *(UINT *)&Space);
    Rate = 0xcc;
    Repeat = 0xcc;
    Custom.Numerator = Custom.Denominator = 0xcc;
    ID3D11VideoContext_VideoProcessorGetStreamOutputRate(VideoContext, Processor, 0, &Rate, &Repeat, &Custom);
    ok(Rate == D3D11_VIDEO_PROCESSOR_OUTPUT_RATE_NORMAL && !Repeat && Custom.Numerator == 1 && Custom.Denominator == 1,
       "output rate %u repeat %d custom %u/%u\n", Rate, Repeat, Custom.Numerator, Custom.Denominator);
    Enabled = 0xcc;
    memset(&Rect, 0xcc, sizeof(Rect));
    ID3D11VideoContext_VideoProcessorGetStreamSourceRect(VideoContext, Processor, 0, &Enabled, &Rect);
    ok(!Enabled && IsRectEmpty(&Rect) && !Rect.left && !Rect.top, "source rect %d %s\n", Enabled, wine_dbgstr_rect(&Rect));
    Enabled = 0xcc;
    memset(&Rect, 0xcc, sizeof(Rect));
    ID3D11VideoContext_VideoProcessorGetStreamDestRect(VideoContext, Processor, 0, &Enabled, &Rect);
    ok(!Enabled && IsRectEmpty(&Rect) && !Rect.left && !Rect.top, "dest rect %d %s\n", Enabled, wine_dbgstr_rect(&Rect));
    Enabled = 0xcc;
    Alpha = -1.0f;
    ID3D11VideoContext_VideoProcessorGetStreamAlpha(VideoContext, Processor, 0, &Enabled, &Alpha);
    ok(!Enabled && Alpha == 1.0f, "stream alpha %d %f\n", Enabled, Alpha);
    Enabled = 0xcc;
    Source.Numerator = Source.Denominator = Dest.Numerator = Dest.Denominator = 0xcc;
    ID3D11VideoContext_VideoProcessorGetStreamPixelAspectRatio(VideoContext, Processor, 0, &Enabled, &Source, &Dest);
    ok(!Enabled && Source.Numerator == 1 && Source.Denominator == 1 && Dest.Numerator == 1 && Dest.Denominator == 1,
       "aspect %d %u/%u %u/%u\n", Enabled, Source.Numerator, Source.Denominator, Dest.Numerator, Dest.Denominator);
    Enabled = 0xcc;
    Lower = Upper = -1.0f;
    ID3D11VideoContext_VideoProcessorGetStreamLumaKey(VideoContext, Processor, 0, &Enabled, &Lower, &Upper);
    ok(!Enabled && Lower == 0.0f && Upper == 0.0f, "luma key %d %f %f\n", Enabled, Lower, Upper);
    Enabled = 0xcc;
    ID3D11VideoContext_VideoProcessorGetStreamAutoProcessingMode(VideoContext, Processor, 0, &Enabled);
    ok(Enabled == TRUE, "auto processing %d\n", Enabled);
    Enabled = 0xcc;
    Level = 0xcc;
    ID3D11VideoContext_VideoProcessorGetStreamFilter(VideoContext, Processor, 0, D3D11_VIDEO_PROCESSOR_FILTER_BRIGHTNESS,
                                                     &Enabled, &Level);
    ok(!Enabled && !Level, "brightness %d %d\n", Enabled, Level);
    Enabled = 0xcc;
    Rotation = 0xcc;
    ID3D11VideoContext_VideoProcessorGetStreamRotation(VideoContext, Processor, 0, &Enabled, &Rotation);
    ok(!Enabled && Rotation == D3D11_VIDEO_PROCESSOR_ROTATION_IDENTITY, "rotation %d %u\n", Enabled, Rotation);
}

static void TestContext1State(ID3D11VideoProcessorEnumerator *Enumerator, ID3D11VideoProcessor *Processor)
{
    ID3D11VideoProcessorEnumerator1 *Enumerator1 = NULL;
    ID3D11VideoContext1 *Context1 = NULL;
    DXGI_COLOR_SPACE_TYPE Space;
    BOOL Enabled, FlipH, FlipV, Usage, Supported;
    HRESULT hr;

    hr = ID3D11VideoContext_QueryInterface(VideoContext, &IID_ID3D11VideoContext1, (void **)&Context1);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoContext1) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Space = 0xcc;
    ID3D11VideoContext1_VideoProcessorGetOutputColorSpace1(Context1, Processor, &Space);
    ok(Space == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, "default output color space1 %u\n", Space);
    Space = 0xcc;
    ID3D11VideoContext1_VideoProcessorGetStreamColorSpace1(Context1, Processor, 0, &Space);
    ok(Space == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, "default stream color space1 %u\n", Space);
    Usage = 0xcc;
    ID3D11VideoContext1_VideoProcessorGetOutputShaderUsage(Context1, Processor, &Usage);
    ok(Usage == TRUE, "default shader usage %d\n", Usage);
    Enabled = FlipH = FlipV = 0xcc;
    ID3D11VideoContext1_VideoProcessorGetStreamMirror(Context1, Processor, 0, &Enabled, &FlipH, &FlipV);
    ok(!Enabled && !FlipH && !FlipV, "default mirror %d %d %d\n", Enabled, FlipH, FlipV);

    ID3D11VideoContext1_VideoProcessorSetOutputColorSpace1(Context1, Processor, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    Space = 0xcc;
    ID3D11VideoContext1_VideoProcessorGetOutputColorSpace1(Context1, Processor, &Space);
    ok(Space == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, "output color space1 %u\n", Space);
    ID3D11VideoContext1_VideoProcessorSetStreamColorSpace1(Context1, Processor, 0, DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601);
    Space = 0xcc;
    ID3D11VideoContext1_VideoProcessorGetStreamColorSpace1(Context1, Processor, 0, &Space);
    ok(Space == DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601, "stream color space1 %u\n", Space);
    ID3D11VideoContext1_VideoProcessorSetStreamMirror(Context1, Processor, 0, FALSE, FALSE, FALSE);
    Enabled = FlipH = FlipV = 0xcc;
    ID3D11VideoContext1_VideoProcessorGetStreamMirror(Context1, Processor, 0, &Enabled, &FlipH, &FlipV);
    ok(!Enabled && !FlipH && !FlipV, "stream mirror %d %d %d\n", Enabled, FlipH, FlipV);
    ID3D11VideoContext1_Release(Context1);

    hr = ID3D11VideoProcessorEnumerator_QueryInterface(Enumerator, &IID_ID3D11VideoProcessorEnumerator1,
                                                       (void **)&Enumerator1);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoProcessorEnumerator1) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Supported = FALSE;
    hr = ID3D11VideoProcessorEnumerator1_CheckVideoProcessorFormatConversion(Enumerator1, DXGI_FORMAT_NV12,
            DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709,
            &Supported);
    ok(hr == S_OK, "CheckVideoProcessorFormatConversion returned 0x%08lx\n", hr);
    ok(Supported, "NV12 BT.601 to BGRA sRGB is not supported\n");
    ID3D11VideoProcessorEnumerator1_Release(Enumerator1);
}

static void TestContext2Hdr(ID3D11VideoProcessor *Processor)
{
    DXGI_HDR_METADATA_HDR10 Hdr, OutHdr;
    DXGI_HDR_METADATA_TYPE Type;
    ID3D11VideoContext2 *Context2 = NULL;
    HRESULT hr;

    hr = ID3D11VideoContext_QueryInterface(VideoContext, &IID_ID3D11VideoContext2, (void **)&Context2);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoContext2) returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Type = 0xcc;
    ID3D11VideoContext2_VideoProcessorGetOutputHDRMetaData(Context2, Processor, &Type, 0, NULL);
    ok(Type == DXGI_HDR_METADATA_TYPE_NONE, "default output HDR metadata type %u\n", Type);
    Type = 0xcc;
    ID3D11VideoContext2_VideoProcessorGetStreamHDRMetaData(Context2, Processor, 0, &Type, 0, NULL);
    ok(Type == DXGI_HDR_METADATA_TYPE_NONE, "default stream HDR metadata type %u\n", Type);
    ZeroMemory(&Hdr, sizeof(Hdr));
    Hdr.RedPrimary[0] = 34000;
    Hdr.RedPrimary[1] = 16000;
    Hdr.WhitePoint[0] = 15635;
    Hdr.WhitePoint[1] = 16450;
    Hdr.MaxMasteringLuminance = 1000 * 10000;
    Hdr.MinMasteringLuminance = 50;
    Hdr.MaxContentLightLevel = 1000;
    Hdr.MaxFrameAverageLightLevel = 400;
    ID3D11VideoContext2_VideoProcessorSetStreamHDRMetaData(Context2, Processor, 0, DXGI_HDR_METADATA_TYPE_HDR10,
                                                           sizeof(Hdr), &Hdr);
    Type = 0xcc;
    memset(&OutHdr, 0xcc, sizeof(OutHdr));
    ID3D11VideoContext2_VideoProcessorGetStreamHDRMetaData(Context2, Processor, 0, &Type, sizeof(OutHdr), &OutHdr);
    ok(Type == DXGI_HDR_METADATA_TYPE_HDR10, "stream HDR metadata type %u\n", Type);
    ok(!memcmp(&OutHdr, &Hdr, sizeof(Hdr)), "stream HDR metadata differs\n");
    ID3D11VideoContext2_VideoProcessorSetOutputHDRMetaData(Context2, Processor, DXGI_HDR_METADATA_TYPE_HDR10,
                                                           sizeof(Hdr), &Hdr);
    Type = 0xcc;
    memset(&OutHdr, 0xcc, sizeof(OutHdr));
    ID3D11VideoContext2_VideoProcessorGetOutputHDRMetaData(Context2, Processor, &Type, sizeof(OutHdr), &OutHdr);
    ok(Type == DXGI_HDR_METADATA_TYPE_HDR10, "output HDR metadata type %u\n", Type);
    ok(!memcmp(&OutHdr, &Hdr, sizeof(Hdr)), "output HDR metadata differs\n");
    ID3D11VideoContext2_VideoProcessorSetOutputHDRMetaData(Context2, Processor, DXGI_HDR_METADATA_TYPE_NONE, 0, NULL);
    ID3D11VideoContext2_VideoProcessorSetStreamHDRMetaData(Context2, Processor, 0, DXGI_HDR_METADATA_TYPE_NONE, 0, NULL);
    ID3D11VideoContext2_Release(Context2);
}

static void TestState(ID3D11VideoProcessor *Processor)
{
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE Space, OutSpace;
    D3D11_VIDEO_FRAME_FORMAT Format;
    RECT Rect = { 0, 0, FRAME_SIZE, FRAME_SIZE }, OutRect;
    BOOL Enabled;

    ZeroMemory(&Space, sizeof(Space));
    Space.YCbCr_Matrix = 0;
    Space.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
    ID3D11VideoContext_VideoProcessorSetStreamColorSpace(VideoContext, Processor, 0, &Space);
    ZeroMemory(&OutSpace, sizeof(OutSpace));
    ID3D11VideoContext_VideoProcessorGetStreamColorSpace(VideoContext, Processor, 0, &OutSpace);
    ok(!memcmp(&OutSpace, &Space, sizeof(Space)), "stream color space was not kept\n");

    ZeroMemory(&Space, sizeof(Space));
    Space.RGB_Range = 0;
    ID3D11VideoContext_VideoProcessorSetOutputColorSpace(VideoContext, Processor, &Space);
    memset(&OutSpace, 0xff, sizeof(OutSpace));
    ID3D11VideoContext_VideoProcessorGetOutputColorSpace(VideoContext, Processor, &OutSpace);
    ok(!memcmp(&OutSpace, &Space, sizeof(Space)), "output color space was not kept\n");

    ID3D11VideoContext_VideoProcessorSetStreamFrameFormat(VideoContext, Processor, 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
    Format = D3D11_VIDEO_FRAME_FORMAT_INTERLACED_TOP_FIELD_FIRST;
    ID3D11VideoContext_VideoProcessorGetStreamFrameFormat(VideoContext, Processor, 0, &Format);
    ok(Format == D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE, "stream frame format %u\n", Format);

    ID3D11VideoContext_VideoProcessorSetStreamSourceRect(VideoContext, Processor, 0, TRUE, &Rect);
    Enabled = FALSE;
    SetRectEmpty(&OutRect);
    ID3D11VideoContext_VideoProcessorGetStreamSourceRect(VideoContext, Processor, 0, &Enabled, &OutRect);
    ok(Enabled && EqualRect(&OutRect, &Rect), "stream source rect %d %s\n", Enabled, wine_dbgstr_rect(&OutRect));
    ID3D11VideoContext_VideoProcessorSetStreamDestRect(VideoContext, Processor, 0, TRUE, &Rect);
    Enabled = FALSE;
    SetRectEmpty(&OutRect);
    ID3D11VideoContext_VideoProcessorGetStreamDestRect(VideoContext, Processor, 0, &Enabled, &OutRect);
    ok(Enabled && EqualRect(&OutRect, &Rect), "stream dest rect %d %s\n", Enabled, wine_dbgstr_rect(&OutRect));
    ID3D11VideoContext_VideoProcessorSetOutputTargetRect(VideoContext, Processor, TRUE, &Rect);
    Enabled = FALSE;
    SetRectEmpty(&OutRect);
    ID3D11VideoContext_VideoProcessorGetOutputTargetRect(VideoContext, Processor, &Enabled, &OutRect);
    ok(Enabled && EqualRect(&OutRect, &Rect), "output target rect %d %s\n", Enabled, wine_dbgstr_rect(&OutRect));
}

static ID3D11VideoProcessorInputView *CreateInputView(ID3D11VideoProcessorEnumerator *Enumerator, ID3D11Texture2D *Source,
                                                     UINT BindFlags, HRESULT Expected, ID3D11Texture2D **Input)
{
    D3D11_TEXTURE2D_DESC Desc = { FRAME_SIZE, FRAME_SIZE, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_DEFAULT, BindFlags,
                                  0, 0 };
    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ViewDesc, OutViewDesc;
    ID3D11VideoProcessorInputView *View = NULL;
    ID3D11Resource *Resource = NULL;
    HRESULT hr;

    *Input = NULL;
    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, Input);
    ok(hr == S_OK, "CreateTexture2D(NV12 bind %#x) returned 0x%08lx\n", BindFlags, hr);
    if (hr != S_OK)
        return NULL;
    ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)*Input, (ID3D11Resource *)Source);
    ZeroMemory(&ViewDesc, sizeof(ViewDesc));
    ViewDesc.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    hr = ID3D11VideoDevice_CreateVideoProcessorInputView(Video, (ID3D11Resource *)*Input, Enumerator, &ViewDesc, &View);
    ok(hr == Expected, "CreateVideoProcessorInputView(NV12 bind %#x) returned 0x%08lx, expected 0x%08lx\n", BindFlags, hr,
       Expected);
    ok(hr == S_OK ? View != NULL : View == NULL, "input view %p\n", View);
    if (!View)
        return NULL;
    ID3D11VideoProcessorInputView_GetDesc(View, &OutViewDesc);
    ok(!memcmp(&OutViewDesc, &ViewDesc, sizeof(ViewDesc)), "input view description differs\n");
    ID3D11VideoProcessorInputView_GetResource(View, &Resource);
    ok(Resource == (ID3D11Resource *)*Input, "input view resource %p, expected %p\n", Resource, *Input);
    if (Resource)
        ID3D11Resource_Release(Resource);
    return View;
}

static void TestInputBinds(ID3D11VideoProcessorEnumerator *Enumerator, ID3D11Texture2D *Source)
{
    static const struct { UINT Bind; HRESULT Expected; } Cases[] =
    {
        { 0, S_OK },
        { D3D11_BIND_SHADER_RESOURCE, E_INVALIDARG },
        { D3D11_BIND_RENDER_TARGET, S_OK },
        { D3D11_BIND_DECODER, S_OK },
        { D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, S_OK },
        { D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DECODER, S_OK },
    };
    ID3D11VideoProcessorInputView *View;
    ID3D11Texture2D *Input;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        View = CreateInputView(Enumerator, Source, Cases[i].Bind, Cases[i].Expected, &Input);
        if (View)
            ID3D11VideoProcessorInputView_Release(View);
        if (Input)
            ID3D11Texture2D_Release(Input);
    }
}

static UINT OldSpace(ID3D11VideoProcessor *Processor, BOOL Output)
{
    UINT Value = 0xcccccccc;

    if (Output)
        ID3D11VideoContext_VideoProcessorGetOutputColorSpace(VideoContext, Processor, (D3D11_VIDEO_PROCESSOR_COLOR_SPACE *)&Value);
    else
        ID3D11VideoContext_VideoProcessorGetStreamColorSpace(VideoContext, Processor, 0, (D3D11_VIDEO_PROCESSOR_COLOR_SPACE *)&Value);
    return Value;
}

static void SetOldSpace(ID3D11VideoProcessor *Processor, BOOL Output, UINT Value)
{
    if (Output)
        ID3D11VideoContext_VideoProcessorSetOutputColorSpace(VideoContext, Processor, (const D3D11_VIDEO_PROCESSOR_COLOR_SPACE *)&Value);
    else
        ID3D11VideoContext_VideoProcessorSetStreamColorSpace(VideoContext, Processor, 0, (const D3D11_VIDEO_PROCESSOR_COLOR_SPACE *)&Value);
}

static UINT NewSpace(ID3D11VideoContext1 *Context1, ID3D11VideoProcessor *Processor, BOOL Output)
{
    DXGI_COLOR_SPACE_TYPE Space = 0xcc;

    if (Output)
        ID3D11VideoContext1_VideoProcessorGetOutputColorSpace1(Context1, Processor, &Space);
    else
        ID3D11VideoContext1_VideoProcessorGetStreamColorSpace1(Context1, Processor, 0, &Space);
    return Space;
}

static void SetNewSpace(ID3D11VideoContext1 *Context1, ID3D11VideoProcessor *Processor, BOOL Output, UINT Space)
{
    if (Output)
        ID3D11VideoContext1_VideoProcessorSetOutputColorSpace1(Context1, Processor, Space);
    else
        ID3D11VideoContext1_VideoProcessorSetStreamColorSpace1(Context1, Processor, 0, Space);
}

/* The newer calls also set what the older ones report, 0 for a space the older structure cannot name, but not the other way round. */
static void TestSpaceStates(ID3D11VideoProcessor *Processor)
{
    /* Usage, RGB_Range, YCbCr_Matrix and YCbCr_xvYCC take a bit each, Nominal_Range two */
    static const BYTE OldValues[] =
    {
        0x20, 0, 0x12, 0, 0, 0, 0x10, 0x20, 0x14, 0x24, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    static const char *const Names[] = { "stream", "output" };
    /* A space and an old value that the other state keeps meanwhile */
    const UINT OtherSpace = DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709, OtherOld = 0x12, Old = 0x14;
    ID3D11VideoContext1 *Context1 = NULL;
    UINT Space, Output;
    HRESULT hr;

    hr = ID3D11VideoContext_QueryInterface(VideoContext, &IID_ID3D11VideoContext1, (void **)&Context1);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoContext1) returned 0x%08lx\n", hr);
    if (!Context1)
        return;
    for (Output = 0; Output < 2; Output++)
    {
        SetNewSpace(Context1, Processor, !Output, OtherSpace);
        SetOldSpace(Processor, !Output, OtherOld);
        for (Space = 0; Space < ARRAYSIZE(OldValues); Space++)
        {
            SetNewSpace(Context1, Processor, Output, Space);
            ok(OldSpace(Processor, Output) == OldValues[Space], "%s color space %u reads %#x\n", Names[Output], Space, OldSpace(Processor, Output));
            SetOldSpace(Processor, Output, Old);
            ok(OldSpace(Processor, Output) == Old, "%s color space %u: the old value reads %#x\n", Names[Output], Space, OldSpace(Processor, Output));
            ok(NewSpace(Context1, Processor, Output) == Space, "%s color space %u became %u\n", Names[Output], Space, NewSpace(Context1, Processor, Output));
            ok(OldSpace(Processor, !Output) == OtherOld && NewSpace(Context1, Processor, !Output) == OtherSpace,
               "%s color space %u changed the %s to %#x, %u\n", Names[Output], Space, Names[!Output], OldSpace(Processor, !Output),
               NewSpace(Context1, Processor, !Output));
        }
    }
    for (Output = 0; Output < 2; Output++)
        SetNewSpace(Context1, Processor, Output, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    ID3D11VideoContext1_Release(Context1);
}

static void TestBlt(ID3D11VideoProcessorEnumerator *Enumerator, ID3D11VideoProcessor *Processor)
{
    D3D11_TEXTURE2D_DESC OutputDesc = { FRAME_SIZE, FRAME_SIZE, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 },
                                        D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ViewDesc, OutViewDesc;
    ID3D11VideoProcessorOutputView *OutputView = NULL;
    ID3D11VideoProcessorInputView *InputView;
    D3D11_VIDEO_PROCESSOR_STREAM Stream;
    ID3D11Texture2D *Source, *Input, *Output = NULL;
    ID3D11Resource *Resource = NULL;
    const UINT *Words;
    HRESULT hr;

    Source = CreateNv12Source();
    if (!Source)
        return;
    hr = ID3D11Device_CreateTexture2D(Device, &OutputDesc, NULL, &Output);
    ok(hr == S_OK, "CreateTexture2D(BGRA target) returned 0x%08lx\n", hr);
    if (hr != S_OK)
    {
        ID3D11Texture2D_Release(Source);
        return;
    }
    ZeroMemory(&ViewDesc, sizeof(ViewDesc));
    ViewDesc.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    hr = ID3D11VideoDevice_CreateVideoProcessorOutputView(Video, (ID3D11Resource *)Output, Enumerator, &ViewDesc,
                                                          &OutputView);
    ok(hr == S_OK, "CreateVideoProcessorOutputView returned 0x%08lx\n", hr);
    InputView = CreateInputView(Enumerator, Source, D3D11_BIND_DECODER, S_OK, &Input);
    if (OutputView)
    {
        memset(&OutViewDesc, 0xcc, sizeof(OutViewDesc));
        ID3D11VideoProcessorOutputView_GetDesc(OutputView, &OutViewDesc);
        Words = (const UINT *)&OutViewDesc;
        ok(Words[0] == D3D11_VPOV_DIMENSION_TEXTURE2D && !Words[1], "output view description %#x %#x\n", Words[0],
           Words[1]);
        ID3D11VideoProcessorOutputView_GetResource(OutputView, &Resource);
        ok(Resource == (ID3D11Resource *)Output, "output view resource %p, expected %p\n", Resource, Output);
        if (Resource)
            ID3D11Resource_Release(Resource);
    }
    if (OutputView && InputView)
    {
        ZeroMemory(&Stream, sizeof(Stream));
        Stream.Enable = TRUE;
        Stream.pInputSurface = InputView;
        hr = ID3D11VideoContext_VideoProcessorBlt(VideoContext, Processor, OutputView, 0, 1, &Stream);
        ok(hr == S_OK, "VideoProcessorBlt returned 0x%08lx\n", hr);
        if (hr == S_OK)
            CheckOutput(Output);
        hr = ID3D11VideoContext_VideoProcessorBlt(VideoContext, Processor, OutputView, 0, 0, &Stream);
        ok(hr == S_OK, "VideoProcessorBlt(no stream) returned 0x%08lx\n", hr);
        TestSpaceStates(Processor);
    }
    if (InputView)
        ID3D11VideoProcessorInputView_Release(InputView);
    if (Input)
        ID3D11Texture2D_Release(Input);
    if (OutputView)
        ID3D11VideoProcessorOutputView_Release(OutputView);
    TestInputBinds(Enumerator, Source);
    ID3D11Texture2D_Release(Output);
    ID3D11Texture2D_Release(Source);
}

static void TestProcessor(void)
{
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC Content, OutContent;
    D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS RateCaps;
    ID3D11VideoProcessorEnumerator *Enumerator = NULL;
    ID3D11VideoProcessor *Processor = NULL;
    HRESULT hr;

    ZeroMemory(&Content, sizeof(Content));
    Content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    Content.InputWidth = FRAME_SIZE;
    Content.InputHeight = FRAME_SIZE;
    Content.OutputWidth = FRAME_SIZE;
    Content.OutputHeight = FRAME_SIZE;
    Content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
    hr = ID3D11VideoDevice_CreateVideoProcessorEnumerator(Video, &Content, &Enumerator);
    ok(hr == S_OK, "CreateVideoProcessorEnumerator returned 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    TestEnumerator(Enumerator, &Content);
    hr = ID3D11VideoDevice_CreateVideoProcessor(Video, Enumerator, 0, &Processor);
    ok(hr == S_OK, "CreateVideoProcessor returned 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        ID3D11VideoProcessor_GetContentDesc(Processor, &OutContent);
        ok(!memcmp(&OutContent, &Content, sizeof(Content)), "processor content description differs\n");
        ID3D11VideoProcessor_GetRateConversionCaps(Processor, &RateCaps);
        TestDefaults(Processor);
        TestState(Processor);
        TestBlt(Enumerator, Processor);
        TestContext1State(Enumerator, Processor);
        TestContext2Hdr(Processor);
        ID3D11VideoProcessor_Release(Processor);
    }
    ID3D11VideoProcessorEnumerator_Release(Enumerator);
}

START_TEST(video_process)
{
    HRESULT hr;

    if (!CreateHardwareDevice())
    {
        skip("no hardware video adapter\n");
        return;
    }
    hr = ID3D11Device_QueryInterface(Device, &IID_ID3D11VideoDevice, (void **)&Video);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoDevice) returned 0x%08lx\n", hr);
    hr = ID3D11DeviceContext_QueryInterface(Context, &IID_ID3D11VideoContext, (void **)&VideoContext);
    ok(hr == S_OK, "QueryInterface(ID3D11VideoContext) returned 0x%08lx\n", hr);
    if (Video && VideoContext)
        TestProcessor();
    if (VideoContext)
        ID3D11VideoContext_Release(VideoContext);
    if (Video)
        ID3D11VideoDevice_Release(Video);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}
