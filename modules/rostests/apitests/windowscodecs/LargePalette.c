/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The palette made from a bitmap does not depend on the number of pixels of each color
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#define SMALL_SIZE 64
#define LARGE_SIZE 4200

static UINT GetPalette(IWICImagingFactory *Factory, UINT Size, BYTE Blue, BYTE Green, BYTE Red, WICColor *Colors)
{
    UINT Stride = 0, Count = 0, x, y;
    WICPixelFormatGUID Format = GUID_WICPixelFormat24bppBGR;
    WICRect Rect = { 0, 0, Size, Size };
    IWICBitmapLock *Lock = NULL;
    IWICPalette *Palette = NULL;
    IWICBitmap *Bitmap = NULL;
    BYTE *Data = NULL;
    UINT DataSize = 0;
    BOOL Filled = FALSE;
    HRESULT Result;

    Result = IWICImagingFactory_CreateBitmap(Factory, Size, Size, &Format, WICBitmapCacheOnLoad, &Bitmap);
    ok(Result == S_OK, "Size %u: CreateBitmap gave 0x%lx\n", Size, Result);
    if (Result != S_OK)
        return 0;

    Result = IWICBitmap_Lock(Bitmap, &Rect, WICBitmapLockWrite, &Lock);
    ok(Result == S_OK, "Size %u: Lock gave 0x%lx\n", Size, Result);
    if (Result == S_OK)
    {
        Result = IWICBitmapLock_GetStride(Lock, &Stride);
        ok(Result == S_OK && Stride >= Size * 3, "Size %u: GetStride gave 0x%lx, %u bytes\n", Size, Result, Stride);
        Result = IWICBitmapLock_GetDataPointer(Lock, &DataSize, &Data);
        Filled = Result == S_OK && Data && Stride >= Size * 3 && DataSize >= (Size - 1) * Stride + Size * 3;
        ok(Filled, "Size %u: GetDataPointer gave 0x%lx, %p, %u bytes\n", Size, Result, Data, DataSize);
        for (y = 0; Filled && y < Size; y++)
        {
            for (x = 0; x < Size; x++)
            {
                Data[y * Stride + x * 3] = Blue;
                Data[y * Stride + x * 3 + 1] = Green;
                Data[y * Stride + x * 3 + 2] = Red;
            }
        }
        IWICBitmapLock_Release(Lock);
    }
    if (!Filled)
    {
        IWICBitmap_Release(Bitmap);
        return 0;
    }

    Result = IWICImagingFactory_CreatePalette(Factory, &Palette);
    ok(Result == S_OK, "Size %u: CreatePalette gave 0x%lx\n", Size, Result);
    if (Result == S_OK)
    {
        Result = IWICPalette_InitializeFromBitmap(Palette, (IWICBitmapSource *)Bitmap, 16, FALSE);
        ok(Result == S_OK, "Size %u: InitializeFromBitmap gave 0x%lx\n", Size, Result);
        Result = IWICPalette_GetColors(Palette, 16, Colors, &Count);
        ok(Result == S_OK, "Size %u: GetColors gave 0x%lx\n", Size, Result);
        IWICPalette_Release(Palette);
    }
    IWICBitmap_Release(Bitmap);
    return Count;
}

static void CheckColor(IWICImagingFactory *Factory, BYTE Blue, BYTE Green, BYTE Red)
{
    WICColor Small[16] = { 0 }, Large[16] = { 0 };
    UINT SmallCount, LargeCount, i;

    SmallCount = GetPalette(Factory, SMALL_SIZE, Blue, Green, Red, Small);
    LargeCount = GetPalette(Factory, LARGE_SIZE, Blue, Green, Red, Large);
    ok(SmallCount != 0, "No colors\n");
    ok(LargeCount == SmallCount, "%u colors, expected %u\n", LargeCount, SmallCount);
    for (i = 0; i < SmallCount; i++)
        ok(Large[i] == Small[i], "Color %u is 0x%08x, expected 0x%08x\n", i, Large[i], Small[i]);
}

START_TEST(LargePalette)
{
    IWICImagingFactory *Factory;
    HRESULT Result;

    CoInitialize(NULL);
    Result = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&Factory);
    ok(Result == S_OK, "No factory: 0x%lx\n", Result);
    if (Result == S_OK)
    {
        CheckColor(Factory, 0xff, 0xff, 0xff);
        CheckColor(Factory, 0x00, 0x00, 0xff);
        CheckColor(Factory, 0x10, 0x20, 0x30);
        IWICImagingFactory_Release(Factory);
    }
    CoUninitialize();
}
