/*
 * PROJECT:     ReactOS API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for imagelist
 * COPYRIGHT:   Copyright 2024 Whindmar Saksit <whindsaks@proton.me>
 */

#include "wine/test.h"
#include <stdio.h>
#include <windows.h>
#include <commctrl.h>
#include <initguid.h>
#include <commoncontrols.h>
#include <comctl32_undoc.h>

#define WinVerMajor() LOBYTE(GetVersion())

#define ILC_COLORMASK 0xfe
#define IL_IMGSIZE 16

static BOOL IL_IsValid(HIMAGELIST himl)
{
    int w = -42, h;
    if (!himl || IsBadReadPtr(himl, sizeof(void*)))
        return FALSE;
    return ImageList_GetIconSize(himl, &w, &h) && w != -42;
}

static HRESULT IL_Destroy(HIMAGELIST himl)
{
    if (himl && !IL_IsValid(himl))
        return E_INVALIDARG;
    return ImageList_Destroy(himl) ? S_OK : S_FALSE;
}

static inline HIMAGELIST IL_Create(UINT flags)
{
    return ImageList_Create(IL_IMGSIZE, IL_IMGSIZE, flags, 1, 0);
}

static UINT IL_CalculateOtherBpp(UINT ilc)
{
    UINT bpp = (ilc & ILC_COLORMASK) == ILC_COLOR32 ? ILC_COLOR16 : ILC_COLOR32;
    return (ilc & ~ILC_COLORMASK) | bpp;
}

static BOOL IL_AddImagesForTest(HIMAGELIST himl)
{
    int idx = -1;
    HINSTANCE hInst = LoadLibraryW(L"USER32");
    if (!hInst)
        return FALSE;
    HICON hIco = (HICON)LoadImage(hInst, MAKEINTRESOURCE(100),
                                  IMAGE_ICON, IL_IMGSIZE, IL_IMGSIZE, 0);
    if (hIco)
    {
        idx = ImageList_AddIcon(himl, hIco);
        DestroyIcon(hIco);
    }
    FreeLibrary(hInst);
    return idx != -1;
}

static void Test_SystemIL(void)
{
    const UINT flags = ILC_COLOR16 | ILC_MASK;
    HIMAGELIST himl;

    himl = IL_Create(flags);
    ok(IL_Destroy(himl) == S_OK && !IL_IsValid(himl), "Can destroy normal\n");

    /* You can (sometimes) destroy a system imagelist!
     * On Win9x it destroys it for all processes according to
     * https://sporks.space/2021/09/18/notes-on-the-system-image-list/ and
     * https://www.catch22.net/tuts/win32/system-image-list/
     */
    himl = IL_Create(flags | ILC_SYSTEM);
    if (WinVerMajor() >= 6)
        ok(IL_Destroy(himl) == S_FALSE && IL_IsValid(himl), "Can't destroy system\n");
    else
        ok(IL_Destroy(himl) == S_OK && !IL_IsValid(himl), "Can destroy system\n");
}

static void Test_Flags(void)
{
    const UINT flags = ILC_COLOR16 | ILC_MASK;
    UINT flagsIn, flagsOut;
    HIMAGELIST himl;

    himl = IL_Create(flagsIn = flags);
    flagsOut = ImageList_GetFlags(himl);
    if (himl ? TRUE : (skip("Could not initialize\n"), FALSE))
    {
        ok((flagsOut & ILC_COLORMASK) == (flagsIn & ILC_COLORMASK), "ILC_COLOR\n");
        ok(!(flagsOut & ILC_SYSTEM), "!ILC_SYSTEM\n");

        ok(IL_AddImagesForTest(himl), "Initialize\n");
        flagsIn = IL_CalculateOtherBpp(flagsIn);
        ok(ImageList_SetFlags(himl, flagsIn), "Can change BPP\n");
        ok(ImageList_GetImageCount(himl) == 0, "SetFlags deletes all images\n");

        ok(IL_AddImagesForTest(himl), "Initialize\n");
        ok(ImageList_SetFlags(himl, ImageList_GetFlags(himl)), "Can set same flags\n");
        if (WinVerMajor() >= 6)
        {
            ok(ImageList_GetImageCount(himl) != 0, "SetFlags does not delete with same flags\n");
            ok(ImageList_SetFlags(himl, flagsIn ^ ILC_SYSTEM), "Can change ILC_SYSTEM\n");
        }
        else
        {
            ok(ImageList_GetImageCount(himl) == 0, "SetFlags deletes all images even with same flags\n");
            ok(!ImageList_SetFlags(himl, flagsIn ^ ILC_SYSTEM), "Can't change ILC_SYSTEM\n");
        }

        IL_Destroy(himl);
    }

    himl = IL_Create(flagsIn = flags | ILC_SYSTEM);
    flagsOut = ImageList_GetFlags(himl);
    if (himl ? TRUE : (skip("Could not initialize\n"), FALSE))
    {
        ok((flagsOut & ILC_SYSTEM), "ILC_SYSTEM\n"); /* Flag is not hidden */

        ok(IL_AddImagesForTest(himl), "Initialize\n");

        flagsIn = IL_CalculateOtherBpp(flagsIn);
        ok(ImageList_SetFlags(himl, flagsIn), "Can change BPP\n");
        ok(ImageList_GetImageCount(himl) == 0, "SetFlags deletes all images\n");

        ok(IL_AddImagesForTest(himl), "Initialize\n");
        ok(ImageList_SetFlags(himl, ImageList_GetFlags(himl)), "Can set same flags\n");
        if (WinVerMajor() >= 6)
        {
            ok(ImageList_SetFlags(himl, flagsIn ^ ILC_SYSTEM), "Can change ILC_SYSTEM\n");
        }
        else
        {
            ok(!ImageList_SetFlags(himl, flagsIn ^ ILC_SYSTEM), "Can't change ILC_SYSTEM\n");
        }

        IL_Destroy(himl);
    }
}

static void IL_GetBits(HBITMAP hbm, int index, DWORD *bits)
{
    BITMAPINFO bmi = {{ sizeof(BITMAPINFOHEADER) }};
    DWORD buffer[16] = { 0 };
    HDC hdc = CreateCompatibleDC(NULL);
    BITMAP bm;

    GetObjectW(hbm, sizeof(bm), &bm);
    bmi.bmiHeader.biWidth = bm.bmWidth;
    bmi.bmiHeader.biHeight = -bm.bmHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    GetDIBits(hdc, hbm, 0, bm.bmHeight, buffer, &bmi, DIB_RGB_COLORS);
    bits[0] = buffer[index * 2];
    bits[1] = buffer[index * 2 + 1];
    DeleteDC(hdc);
}

static void IL_AddBits(HIMAGELIST himl, DWORD bits0, DWORD bits1, HBITMAP hbmMask)
{
    BITMAPINFO bmi = {{ sizeof(BITMAPINFOHEADER), 2, -1, 1, 32, BI_RGB }};
    DWORD *bits;
    HBITMAP hbm = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);

    bits[0] = bits0;
    bits[1] = bits1;
    ok(ImageList_Add(himl, hbm, hbmMask) != -1, "ImageList_Add failed\n");
    DeleteObject(hbm);
}

static void IL_CheckMerge(HIMAGELIST himl, int i1, int i2, DWORD expected0, DWORD expected1)
{
    HIMAGELIST merged = ImageList_Merge(himl, i1, himl, i2, 0, 0);
    IImageList2 *list;
    IMAGEINFO info;
    DWORD bits[2], flags = 0;

    ok(merged != NULL, "ImageList_Merge(%d, %d) failed\n", i1, i2);
    if (!merged)
        return;
    ImageList_GetImageInfo(merged, 0, &info);
    IL_GetBits(info.hbmImage, 0, bits);
    ok(bits[0] == expected0 && bits[1] == expected1, "Merge(%d, %d): got %08lX %08lX, expected %08lX %08lX\n",
       i1, i2, bits[0], bits[1], expected0, expected1);
    if (HIMAGELIST_QueryInterface(merged, &IID_IImageList2, (void **)&list) == S_OK)
    {
        list->lpVtbl->GetItemFlags(list, 0, &flags);
        list->lpVtbl->Release(list);
    }
    ok(flags == ILIF_ALPHA, "Merge(%d, %d): got flags %#lx\n", i1, i2, flags);
    ImageList_Destroy(merged);
}

static void Test_Alpha(void)
{
    static const BYTE mask_bits[2] = { 0x40, 0 };
    HIMAGELIST himl = ImageList_Create(2, 1, ILC_COLOR32 | ILC_MASK, 0, 4);
    HBITMAP hbmMask = CreateBitmap(2, 1, 1, 1, mask_bits);
    ICONINFO icon_info;
    IMAGEINFO info;
    DWORD bits[2];
    HICON icon;

    IL_AddBits(himl, 0x89ABCDEF, 0xFF123456, NULL);
    IL_AddBits(himl, 0x00112233, 0x00445566, hbmMask);

    ImageList_GetImageInfo(himl, 0, &info);
    IL_GetBits(info.hbmImage, 0, bits);
    ok(bits[0] == 0x895C6E80 && bits[1] == 0xFF123456, "Stored %08lX %08lX\n", bits[0], bits[1]);

    icon = ImageList_GetIcon(himl, 0, ILD_NORMAL);
    ok(icon != NULL, "ImageList_GetIcon failed\n");
    if (icon && GetIconInfo(icon, &icon_info))
    {
        IL_GetBits(icon_info.hbmColor, 0, bits);
        ok(bits[0] == 0x89ABCCEE && bits[1] == 0xFF123456, "Icon %08lX %08lX\n", bits[0], bits[1]);
        DeleteObject(icon_info.hbmColor);
        DeleteObject(icon_info.hbmMask);
    }
    DestroyIcon(icon);

    IL_CheckMerge(himl, 0, 0, 0xC887A1BB, 0xFF123456);
    IL_CheckMerge(himl, 1, 0, 0x89647E98, 0xFF123456);

    DeleteObject(hbmMask);
    ImageList_Destroy(himl);
}

START_TEST(ImageListApi)
{
    InitCommonControls();
    Test_SystemIL();
    Test_Flags();
    Test_Alpha();
}

static INT WriteSolidResizeImage(HIMAGELIST list, INT index, INT width, INT height, DWORD color)
{
    BITMAPINFO bitmap = {{ sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB }};
    SIZE_T maskBytes = ((width + 15) / 16) * sizeof(WORD) * height;
    void *maskBits = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, maskBytes);
    DWORD *pixels;
    HBITMAP dib = CreateDIBSection(NULL, &bitmap, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    HBITMAP mask = maskBits ? CreateBitmap(width, height, 1, 1, maskBits) : NULL;
    INT result = -1;

    if (dib && mask)
    {
        for (INT i = 0; i < width * height; ++i)
            pixels[i] = color;
        if (index < 0)
            result = ImageList_Add(list, dib, mask);
        else if (ImageList_Replace(list, index, dib, mask))
            result = index;
    }
    if (mask)
        DeleteObject(mask);
    if (dib)
        DeleteObject(dib);
    if (maskBits)
        HeapFree(GetProcessHeap(), 0, maskBits);
    return result;
}

static COLORREF ReadResizeImage(HIMAGELIST list, INT index, INT width, INT height)
{
    BITMAPINFO bitmap = {{ sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB }};
    void *pixels;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP dib = CreateDIBSection(NULL, &bitmap, DIB_RGB_COLORS, &pixels, NULL, 0);
    COLORREF result = CLR_INVALID;

    if (dc && dib)
    {
        HGDIOBJ old = SelectObject(dc, dib);
        if (ImageList_Draw(list, index, dc, 0, 0, ILD_NORMAL))
            result = GetPixel(dc, width / 2, height / 2);
        SelectObject(dc, old);
    }
    if (dib)
        DeleteObject(dib);
    if (dc)
        DeleteDC(dc);
    return result;
}

START_TEST(ImageListResize)
{
    static const SIZE Sizes[] = { { 24, 32 }, { 8, 12 } };
    HIMAGELIST list = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 2, 1);
    IImageList2 *images = NULL;
    HRESULT hr;

    ok(list != NULL, "Image list creation failed\n");
    if (!list)
        return;
    hr = HIMAGELIST_QueryInterface(list, &IID_IImageList2, (void **)&images);
    ok(hr == S_OK, "IImageList2 query returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        INT red = WriteSolidResizeImage(list, -1, 16, 16, 0xffff0000);
        INT green = WriteSolidResizeImage(list, -1, 16, 16, 0xff00ff00);
        ok(red == 0, "Red image index %d\n", red);
        ok(green == 1, "Green image index %d\n", green);
        ok(ImageList_SetOverlayImage(list, 1, 1), "Overlay registration failed\n");
        ok(ReadResizeImage(list, 0, 16, 16) == RGB(255, 0, 0), "Initial red image is missing\n");
        ok(ReadResizeImage(list, 1, 16, 16) == RGB(0, 255, 0), "Initial green image is missing\n");
        for (UINT i = 0; i < ARRAY_SIZE(Sizes); ++i)
        {
            INT width = 0, height = 0, overlay = -1;
            hr = images->lpVtbl->Resize(images, Sizes[i].cx, Sizes[i].cy);
            ok(hr == S_OK, "Resize returned %#lx\n", hr);
            ok(ImageList_GetIconSize(list, &width, &height), "Size query failed\n");
            ok(width == Sizes[i].cx && height == Sizes[i].cy, "Resized dimensions %d x %d\n", width, height);
            ok(ImageList_GetImageCount(list) == 2, "Image count changed\n");
            ok_hex(ReadResizeImage(list, 0, Sizes[i].cx, Sizes[i].cy), CLR_INVALID);
            ok_hex(ReadResizeImage(list, 1, Sizes[i].cx, Sizes[i].cy), CLR_INVALID);
            hr = images->lpVtbl->GetOverlayImage(images, 1, &overlay);
            ok(hr == S_OK && overlay == 1, "Overlay returned %#lx, image %d\n", hr, overlay);
            ok_int(WriteSolidResizeImage(list, 0, Sizes[i].cx, Sizes[i].cy, 0xffff0000), 0);
            ok_int(WriteSolidResizeImage(list, 1, Sizes[i].cx, Sizes[i].cy, 0xff00ff00), 1);
            ok_hex(ReadResizeImage(list, 0, Sizes[i].cx, Sizes[i].cy), RGB(255, 0, 0));
            ok_hex(ReadResizeImage(list, 1, Sizes[i].cx, Sizes[i].cy), RGB(0, 255, 0));
        }
        images->lpVtbl->Release(images);
    }
    ImageList_Destroy(list);
}

START_TEST(ImageListResizeEdges)
{
    static const struct
    {
        INT width, height;
        HRESULT result;
    } Requests[] =
    {
        { 16, 16, S_FALSE },
        { 0, 16, E_INVALIDARG },
        { 16, 0, E_INVALIDARG },
    };

    for (UINT i = 0; i < ARRAY_SIZE(Requests); ++i)
    {
        HIMAGELIST list = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 1, 1);
        IImageList2 *images = NULL;
        HRESULT hr;

        ok(list != NULL, "Image list creation failed\n");
        if (!list)
            continue;
        hr = HIMAGELIST_QueryInterface(list, &IID_IImageList2, (void **)&images);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            INT width = 0, height = 0;
            ok_int(WriteSolidResizeImage(list, -1, 16, 16, 0xffff0000), 0);
            ok_hex(ReadResizeImage(list, 0, 16, 16), RGB(255, 0, 0));
            hr = images->lpVtbl->Resize(images, Requests[i].width, Requests[i].height);
            ok(hr == Requests[i].result, "Resize(%d, %d) returned %#lx, expected %#lx\n",
               Requests[i].width, Requests[i].height, hr, Requests[i].result);
            ok(ImageList_GetIconSize(list, &width, &height), "Size query failed\n");
            ok(width == 16 && height == 16, "Unexpected dimensions %d x %d\n", width, height);
            ok_int(ImageList_GetImageCount(list), 1);
            ok_hex(ReadResizeImage(list, 0, 16, 16), RGB(255, 0, 0));
            images->lpVtbl->Release(images);
        }
        ImageList_Destroy(list);
    }
}

static void CheckImageListStatistics(HIMAGELIST handle, IImageList2 *list, int count)
{
    IMAGELISTSTATS stats = { sizeof(stats), -1, -1, -1 };
    HRESULT hr = list->lpVtbl->GetStatistics(list, &stats);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    ok_int(stats.cbSize, sizeof(stats));
    ok_int(stats.cUsed, count);
    ok_int(stats.cStandby, 0);
    ok(stats.cAlloc >= count, "Only %d slots for %d images\n", stats.cAlloc, count);
    if (count > 0)
    {
        IMAGEINFO info;
        BITMAP bitmap;
        BOOL haveInfo = ImageList_GetImageInfo(handle, 0, &info);
        ok(haveInfo, "Could not obtain the first image's backing bitmap\n");
        if (!haveInfo)
            return;
        BOOL haveBitmap = GetObjectW(info.hbmImage, sizeof(bitmap), &bitmap) == sizeof(bitmap);
        ok(haveBitmap, "Could not measure the backing bitmap\n");
        if (haveBitmap)
            ok_int(stats.cAlloc, (bitmap.bmWidth / 12) * (bitmap.bmHeight / 7));
    }
}

START_TEST(ImageListStatistics)
{
    InitCommonControls();
    HIMAGELIST handle = ImageList_Create(12, 7, ILC_COLOR32, 3, 4);
    ok(handle != NULL, "Could not create the image list\n");
    if (!handle)
        return;

    IImageList2 *list = NULL;
    HRESULT hr = HIMAGELIST_QueryInterface(handle, &IID_IImageList2, (void **)&list);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr) && list)
    {
        CheckImageListStatistics(handle, list, 0);
        HBITMAP bitmap = CreateBitmap(12, 7, 1, 32, NULL);
        ok(bitmap != NULL, "Could not create the fixture bitmap\n");
        if (bitmap)
        {
            ok_int(ImageList_Add(handle, bitmap, NULL), 0);
            CheckImageListStatistics(handle, list, 1);
            DeleteObject(bitmap);
        }
        ok(ImageList_SetImageCount(handle, 9), "Could not extend the image count\n");
        CheckImageListStatistics(handle, list, 9);
        ok(ImageList_SetImageCount(handle, 3), "Could not reduce the image count\n");
        CheckImageListStatistics(handle, list, 3);
        ok(ImageList_Remove(handle, -1), "Could not remove all images\n");
        CheckImageListStatistics(handle, list, 0);
        list->lpVtbl->Release(list);
    }
    ImageList_Destroy(handle);
}

/* Image 0 is a red column in the middle, image 1 is green in the lower left quarter.
 * With an alpha channel, the last two rows of image 1 are half transparent. */
static void AddOverlayTestImage(HIMAGELIST List, INT Image, BOOL Alpha)
{
    BITMAPINFO Info = {{ sizeof(BITMAPINFOHEADER), IL_IMGSIZE, -IL_IMGSIZE, 1, 32, BI_RGB }};
    WORD MaskBits[IL_IMGSIZE];
    DWORD *Pixels;
    HBITMAP Mask, Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    INT x, y;

    ok(Bitmap != NULL, "Could not create the bitmap\n");
    if (!Bitmap)
        return;
    for (y = 0; y < IL_IMGSIZE; y++)
    {
        MaskBits[y] = Image == 0 ? 0x0FF0 : (y >= 8 ? 0xFF00 : 0xFFFF);
        for (x = 0; x < IL_IMGSIZE; x++)
        {
            BOOL Inside = Image == 0 ? (x >= 4 && x < 12) : (x < 8 && y >= 8);
            DWORD Color = Image == 0 ? 0xFF0000 : 0x00FF00;

            if (Alpha)
                Color |= Image == 1 && y >= 14 ? 0x80000000 : 0xFF000000;
            Pixels[y * IL_IMGSIZE + x] = Inside ? Color : 0;
        }
    }
    Mask = CreateBitmap(IL_IMGSIZE, IL_IMGSIZE, 1, 1, MaskBits);
    ok(Mask != NULL, "Could not create the mask\n");
    ok_int(ImageList_Add(List, Bitmap, Mask), Image);
    DeleteObject(Mask);
    DeleteObject(Bitmap);
}

static DWORD BlendGreen(DWORD Below, BYTE Alpha)
{
    static const BYTE Green[3] = { 0x00, 0xFF, 0x00 };
    DWORD Color = 0;
    INT i;

    for (i = 0; i < 3; i++)
        Color |= (DWORD)((Green[i] * Alpha + ((Below >> (i * 8)) & 0xFF) * (255 - Alpha)) / 255) << (i * 8);
    return Color;
}

static BOOL IsNear(DWORD Color, DWORD Expected, INT Tolerance)
{
    INT i;

    for (i = 0; i < 3; i++)
    {
        if (abs((INT)((Color >> (i * 8)) & 0xFF) - (INT)((Expected >> (i * 8)) & 0xFF)) > Tolerance)
            return FALSE;
    }
    return TRUE;
}

static void TestOverlay(BOOL Masked, BOOL Alpha, BOOL OverlayAlpha)
{
    static const struct
    {
        const char *Name;
        UINT Style;
        DWORD State;
        COLORREF Background;
    } Modes[] =
    {
        { "normal", ILD_NORMAL, ILS_NORMAL, CLR_NONE },
        { "background", ILD_NORMAL, ILS_NORMAL, RGB(0, 0, 255) },
        { "transparent", ILD_TRANSPARENT, ILS_NORMAL, RGB(0, 0, 255) },
        { "blend 25", ILD_BLEND25, ILS_NORMAL, CLR_NONE },
        { "blend 50", ILD_BLEND50, ILS_NORMAL, CLR_NONE },
        { "mask", ILD_MASK, ILS_NORMAL, CLR_NONE },
        { "image", ILD_IMAGE, ILS_NORMAL, CLR_NONE },
        { "saturate", ILD_NORMAL, ILS_SATURATE, CLR_NONE },
        { "alpha", ILD_NORMAL, ILS_ALPHA, CLR_NONE },
        { "raster operation", ILD_ROP, ILS_NORMAL, CLR_NONE },
    };
    BITMAPINFO Info = {{ sizeof(BITMAPINFOHEADER), IL_IMGSIZE, -IL_IMGSIZE, 1, 32, BI_RGB }};
    HIMAGELIST List = ImageList_Create(IL_IMGSIZE, IL_IMGSIZE, ILC_COLOR32 | (Masked ? ILC_MASK : 0), 2, 0);
    HDC hDC = CreateCompatibleDC(NULL);
    DWORD *Pixels = NULL, Reference[IL_IMGSIZE * IL_IMGSIZE];
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    HGDIOBJ Old;
    UINT i, Pass, Pixel, Wrong;

    ok(List && hDC && Bitmap, "Could not create the objects\n");
    if (!List || !hDC || !Bitmap)
        goto Cleanup;
    AddOverlayTestImage(List, 0, Alpha);
    AddOverlayTestImage(List, 1, OverlayAlpha);
    if (Masked)
        ok(ImageList_SetOverlayImage(List, 1, 1), "Could not set the overlay image\n");
    else
        ImageList_SetOverlayImage(List, 1, 1);

    Old = SelectObject(hDC, Bitmap);
    for (i = 0; i < _countof(Modes); i++)
    {
        winetest_push_context("list mask %d, image alpha %d, overlay alpha %d, %s", Masked, Alpha, OverlayAlpha, Modes[i].Name);
        for (Pass = 0; Pass < 2; Pass++)
        {
            IMAGELISTDRAWPARAMS Params = { sizeof(Params), List, 0, hDC };

            GdiFlush();
            for (Pixel = 0; Pixel < _countof(Reference); Pixel++)
                Pixels[Pixel] = 0x808080;
            Params.rgbBk = Modes[i].Background;
            Params.rgbFg = RGB(255, 255, 255);
            Params.fStyle = Modes[i].Style | (Pass ? INDEXTOOVERLAYMASK(1) : 0);
            Params.fState = Modes[i].State;
            Params.Frame = 128;
            Params.dwRop = SRCAND;
            ok(ImageList_DrawIndirect(&Params), "Pass %u failed\n", Pass);
            GdiFlush();
            if (!Pass)
                CopyMemory(Reference, Pixels, sizeof(Reference));
        }

        for (Pixel = Wrong = 0; Pixel < _countof(Reference); Pixel++)
        {
            UINT x = Pixel % IL_IMGSIZE, y = Pixel / IL_IMGSIZE;
            DWORD Color = Pixels[Pixel] & 0xFFFFFF, Below = Reference[Pixel] & 0xFFFFFF;
            DWORD Expected = Below;
            INT Tolerance = 0;

            if (Masked && x < 8 && y >= 8)
            {
                if (Modes[i].Style & ILD_MASK)
                {
                    Expected = 0;
                }
                else
                {
                    Expected = BlendGreen(Below, OverlayAlpha && y >= 14 ? 0x80 : 0xFF);
                    Tolerance = 2;
                }
            }
            if (!IsNear(Color, Expected, Tolerance) && !Wrong++)
                trace("Pixel %u,%u is %06lx, expected %06lx, without the overlay %06lx\n", x, y, Color, Expected, Below);
        }
        ok(Wrong == 0, "%u wrong pixels\n", Wrong);
        winetest_pop_context();
    }
    SelectObject(hDC, Old);

Cleanup:
    if (Bitmap)
        DeleteObject(Bitmap);
    if (hDC)
        DeleteDC(hDC);
    ImageList_Destroy(List);
}

START_TEST(ImageListOverlay)
{
    UINT i;

    InitCommonControls();
    for (i = 0; i < 8; i++)
        TestOverlay(!(i & 4), i & 1, (i >> 1) & 1);
}
