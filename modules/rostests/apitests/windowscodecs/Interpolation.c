/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the linear and cubic modes of the bitmap scaler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <wincodec.h>

#define MAX_BYTES 512

static const WICBitmapInterpolationMode Modes[] =
{
    WICBitmapInterpolationModeLinear, WICBitmapInterpolationModeCubic,
};

static const struct
{
    const GUID *Format;
    UINT Bytes, SourceWidth, SourceHeight, Width, Height;
    BYTE Expected[2][60];
} Scales[] =
{
    { &GUID_WICPixelFormat8bppGray, 1, 8, 6, 5, 4,
      {
          {
              0xab, 0x70, 0x52, 0x8c, 0x4a, 0x8f, 0xde, 0x6b, 0x33, 0x6e, 0x2d, 0x83, 0x88, 0x1e, 0x5a, 0x35,
              0xa2, 0xa9, 0x33, 0x80,
          },
          {
              0xb0, 0x6a, 0x4f, 0x9a, 0x46, 0x8f, 0xf6, 0x69, 0x26, 0x76, 0x21, 0x7f, 0x8a, 0x15, 0x55, 0x2d,
              0xa7, 0xb2, 0x29, 0x82,
          },
      } },
    { &GUID_WICPixelFormat8bppGray, 1, 3, 2, 7, 5,
      {
          {
              0xdc, 0xbd, 0x60, 0x04, 0x2d, 0x56, 0x65, 0xd7, 0xb9, 0x5f, 0x06, 0x31, 0x5c, 0x6c, 0xc3, 0xa9,
              0x5d, 0x11, 0x43, 0x76, 0x88, 0xaf, 0x99, 0x5a, 0x1c, 0x56, 0x91, 0xa5, 0xaa, 0x96, 0x5a, 0x1f,
              0x5b, 0x98, 0xad,
          },
          {
              0xef, 0xc9, 0x58, 0x03, 0x17, 0x53, 0x66, 0xe7, 0xc3, 0x57, 0x06, 0x1e, 0x5b, 0x70, 0xd0, 0xb1,
              0x53, 0x11, 0x33, 0x78, 0x90, 0xb7, 0x9e, 0x4f, 0x1d, 0x4a, 0x96, 0xb1, 0xaf, 0x97, 0x4e, 0x20,
              0x51, 0x9f, 0xbc,
          },
      } },
    { &GUID_WICPixelFormat24bppBGR, 3, 5, 5, 3, 4,
      {
          {
              0xc5, 0x15, 0x80, 0x1c, 0x63, 0xc9, 0x64, 0x6b, 0x19, 0x7b, 0x4e, 0x9d, 0x62, 0x90, 0x7d, 0x9b,
              0x48, 0x3e, 0x3e, 0x92, 0x83, 0xa8, 0x3c, 0x4b, 0xa8, 0x50, 0x9b, 0x74, 0xbf, 0x57, 0x34, 0xb5,
              0x0a, 0x37, 0x4e, 0xa5,
          },
          {
              0xce, 0x0f, 0x7b, 0x1a, 0x5f, 0xd0, 0x65, 0x6e, 0x11, 0x7a, 0x4c, 0xa0, 0x61, 0x9b, 0x79, 0xa0,
              0x3f, 0x37, 0x2e, 0x99, 0x85, 0xb5, 0x2d, 0x4b, 0xb2, 0x50, 0xa7, 0x75, 0xc2, 0x57, 0x30, 0xbb,
              0x07, 0x32, 0x4b, 0xaa,
          },
      } },
    { &GUID_WICPixelFormat32bppBGRA, 4, 5, 4, 3, 3,
      {
          {
              0xae, 0x22, 0x61, 0x8b, 0x8e, 0x96, 0x78, 0x22, 0x6c, 0x61, 0x5e, 0x49, 0x41, 0x34, 0xc2, 0x98,
              0x6b, 0x78, 0x96, 0x66, 0xb3, 0x63, 0x5c, 0xb0, 0x38, 0xc8, 0x47, 0xe2, 0x1a, 0x83, 0x54, 0xab,
              0x92, 0xb9, 0x68, 0x92,
          },
          {
              0xb6, 0x1f, 0x5d, 0x91, 0xa1, 0xaa, 0x88, 0x1e, 0x5c, 0x60, 0x5c, 0x42, 0x3d, 0x22, 0xd7, 0x95,
              0x71, 0x71, 0x9c, 0x65, 0xba, 0x5d, 0x5c, 0xbe, 0x3a, 0xd1, 0x41, 0xe9, 0x17, 0x82, 0x52, 0xae,
              0x96, 0xc1, 0x6c, 0x90,
          },
      } },
    { &GUID_WICPixelFormat32bppPBGRA, 4, 4, 4, 5, 3,
      {
          {
              0x7b, 0x02, 0x3a, 0x90, 0x35, 0x25, 0x1e, 0x6a, 0x16, 0x23, 0x19, 0x46, 0x13, 0x18, 0x1a, 0x43,
              0x0c, 0x22, 0x08, 0x69, 0x3b, 0x39, 0x22, 0x80, 0x6a, 0x2b, 0x4b, 0x86, 0x46, 0x27, 0x7d, 0xad,
              0x0c, 0x1d, 0x78, 0xa7, 0x0b, 0x01, 0x21, 0x46, 0x55, 0x63, 0x63, 0x9a, 0x2c, 0x25, 0x2f, 0x47,
              0x4f, 0x2f, 0x2d, 0x81, 0x6c, 0x78, 0x3d, 0xdf, 0x33, 0xce, 0x34, 0xde,
          },
          {
              0x85, 0x00, 0x3e, 0x98, 0x30, 0x29, 0x1a, 0x6d, 0x0e, 0x27, 0x13, 0x3b, 0x14, 0x15, 0x18, 0x38,
              0x0b, 0x24, 0x06, 0x6d, 0x2e, 0x38, 0x17, 0x77, 0x7e, 0x2a, 0x4d, 0x87, 0x50, 0x28, 0x95, 0xc1,
              0x00, 0x18, 0x8e, 0xb6, 0x08, 0x00, 0x1b, 0x32, 0x57, 0x67, 0x69, 0x9d, 0x1d, 0x1c, 0x28, 0x2f,
              0x4e, 0x1f, 0x22, 0x73, 0x7e, 0x7c, 0x3c, 0xf0, 0x32, 0xdd, 0x34, 0xe6,
          },
      } },
};

static const struct
{
    const GUID *Format, *Result;
} Formats[] =
{
    { &GUID_WICPixelFormatBlackWhite, &GUID_WICPixelFormat8bppGray },
    { &GUID_WICPixelFormat4bppGray, &GUID_WICPixelFormat8bppGray },
    { &GUID_WICPixelFormat8bppGray, &GUID_WICPixelFormat8bppGray },
    { &GUID_WICPixelFormat24bppBGR, &GUID_WICPixelFormat24bppBGR },
    { &GUID_WICPixelFormat24bppRGB, &GUID_WICPixelFormat24bppRGB },
    { &GUID_WICPixelFormat32bppBGR, &GUID_WICPixelFormat32bppBGR },
    { &GUID_WICPixelFormat32bppBGRA, &GUID_WICPixelFormat32bppBGRA },
    { &GUID_WICPixelFormat32bppPBGRA, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat32bppRGB, &GUID_WICPixelFormat32bppBGRA },
    { &GUID_WICPixelFormat32bppRGBA, &GUID_WICPixelFormat32bppBGRA },
    { &GUID_WICPixelFormat32bppPRGBA, &GUID_WICPixelFormat32bppBGRA },
    { &GUID_WICPixelFormat32bppGrayFloat, &GUID_WICPixelFormat32bppBGRA },
    { &GUID_WICPixelFormat1bppIndexed, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat4bppIndexed, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat8bppIndexed, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat16bppGray, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat16bppBGR555, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat16bppBGR565, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat16bppBGRA5551, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat32bppCMYK, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat48bppRGB, &GUID_WICPixelFormat32bppPBGRA },
    { &GUID_WICPixelFormat64bppRGBA, &GUID_WICPixelFormat32bppPBGRA },
};

static IWICImagingFactory *Factory;

static void FillSource(BYTE *Data, UINT Size, BOOL Premultiplied)
{
    UINT Seed = 12345, i;

    for (i = 0; i < Size; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        Data[i] = (BYTE)(Seed >> 16);
    }
    if (!Premultiplied)
        return;
    for (i = 0; i < Size; i++)
    {
        if (i % 4 != 3)
            Data[i] = Data[i] * Data[i | 3] / 255;
    }
}

static IWICBitmapScaler *CreateScaler(const GUID *Format, UINT Stride, UINT SourceWidth, UINT SourceHeight,
                                      UINT Width, UINT Height, WICBitmapInterpolationMode Mode)
{
    IWICBitmapScaler *Scaler = NULL;
    IWICPalette *Palette = NULL;
    IWICBitmap *Bitmap = NULL;
    BYTE Source[MAX_BYTES];
    HRESULT hr;

    FillSource(Source, Stride * SourceHeight, IsEqualGUID(Format, &GUID_WICPixelFormat32bppPBGRA));
    hr = IWICImagingFactory_CreateBitmapFromMemory(Factory, SourceWidth, SourceHeight, Format, Stride,
                                                   Stride * SourceHeight, Source, &Bitmap);
    ok(hr == S_OK, "CreateBitmapFromMemory returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return NULL;

    hr = IWICImagingFactory_CreatePalette(Factory, &Palette);
    ok(hr == S_OK, "CreatePalette returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IWICPalette_InitializePredefined(Palette, WICBitmapPaletteTypeFixedHalftone8, FALSE);
        IWICBitmap_SetPalette(Bitmap, Palette);
        IWICPalette_Release(Palette);
    }

    hr = IWICImagingFactory_CreateBitmapScaler(Factory, &Scaler);
    ok(hr == S_OK, "CreateBitmapScaler returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IWICBitmapScaler_Initialize(Scaler, (IWICBitmapSource *)Bitmap, Width, Height, Mode);
        ok(hr == S_OK, "Initialize returned 0x%08lx\n", hr);
        if (FAILED(hr))
        {
            IWICBitmapScaler_Release(Scaler);
            Scaler = NULL;
        }
    }
    IWICBitmap_Release(Bitmap);
    return Scaler;
}

static void TestScale(UINT Index, UINT Mode)
{
    UINT Bytes = Scales[Index].Bytes, Width = Scales[Index].Width, Height = Scales[Index].Height;
    UINT Stride = Width * Bytes, Size = Stride * Height, x, y, i;
    const BYTE *Expected = Scales[Index].Expected[Mode];
    WICRect Rect = { 1, 1, Width - 2, Height - 2 };
    BYTE Data[MAX_BYTES], Part[MAX_BYTES];
    IWICBitmapScaler *Scaler;
    HRESULT hr;

    Scaler = CreateScaler(Scales[Index].Format, Scales[Index].SourceWidth * Bytes, Scales[Index].SourceWidth,
                          Scales[Index].SourceHeight, Width, Height, Modes[Mode]);
    if (!Scaler)
        return;

    memset(Data, 0xcc, sizeof(Data));
    hr = IWICBitmapScaler_CopyPixels(Scaler, NULL, Stride, Size, Data);
    ok(hr == S_OK, "%u: CopyPixels returned 0x%08lx\n", Index, hr);
    for (i = 0; i < Size; i++)
    {
        ok(Data[i] == Expected[i], "%u, mode %u: byte %u is 0x%02x, expected 0x%02x\n", Index, Modes[Mode], i,
           Data[i], Expected[i]);
    }
    ok(Data[Size] == 0xcc, "%u: wrote past the end\n", Index);

    memset(Part, 0xcc, sizeof(Part));
    hr = IWICBitmapScaler_CopyPixels(Scaler, &Rect, Stride, Stride * Rect.Height, Part);
    ok(hr == S_OK, "%u: CopyPixels of a part returned 0x%08lx\n", Index, hr);
    for (y = 0; y < (UINT)Rect.Height; y++)
    {
        for (x = 0; x < Rect.Width * Bytes; x++)
        {
            i = (y + 1) * Stride + Bytes + x;
            ok(Part[y * Stride + x] == Expected[i], "%u, mode %u: part byte %u,%u is 0x%02x, expected 0x%02x\n", Index,
               Modes[Mode], x, y, Part[y * Stride + x], Expected[i]);
        }
    }
    IWICBitmapScaler_Release(Scaler);
}

static void TestFormat(UINT Index, UINT Mode)
{
    BYTE Data[MAX_BYTES];
    IWICBitmapScaler *Scaler;
    GUID Format;
    HRESULT hr;

    Scaler = CreateScaler(Formats[Index].Format, 32, 4, 4, 3, 3, Modes[Mode]);
    if (!Scaler)
        return;
    hr = IWICBitmapScaler_GetPixelFormat(Scaler, &Format);
    ok(hr == S_OK, "%u: GetPixelFormat returned 0x%08lx\n", Index, hr);
    ok(IsEqualGUID(&Format, Formats[Index].Result), "%u, mode %u: format is %s, expected %s\n", Index, Modes[Mode],
       wine_dbgstr_guid(&Format), wine_dbgstr_guid(Formats[Index].Result));
    hr = IWICBitmapScaler_CopyPixels(Scaler, NULL, 32, 96, Data);
    ok(hr == S_OK, "%u, mode %u: CopyPixels returned 0x%08lx\n", Index, Modes[Mode], hr);
    IWICBitmapScaler_Release(Scaler);
}

START_TEST(Interpolation)
{
    UINT i, Mode;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&Factory);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        for (Mode = 0; Mode < _countof(Modes); Mode++)
        {
            for (i = 0; i < _countof(Scales); i++)
                TestScale(i, Mode);
            for (i = 0; i < _countof(Formats); i++)
                TestFormat(i, Mode);
        }
        IWICImagingFactory_Release(Factory);
    }
    CoUninitialize();
}
