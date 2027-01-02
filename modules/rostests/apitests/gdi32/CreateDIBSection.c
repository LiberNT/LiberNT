/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DIB sections: creation, selection into a memory DC, drawing into the caller's bits and blits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
HBITMAP
CreateSection(
    HDC Dc,
    LONG Width,
    LONG Height,
    WORD BitCount,
    PVOID *Bits)
{
    BITMAPINFO Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = BitCount;
    Info.bmiHeader.biCompression = BI_RGB;
    *Bits = NULL;
    return CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, Bits, NULL, 0);
}

static
void
TestCompositorSurface(void)
{
    HDC Screen, Dc;
    HBITMAP Bitmap, Old;
    DIBSECTION Section;
    BITMAP Plain;
    PULONG Pixels = NULL;
    HBRUSH Brush;
    int Size;

    Screen = GetDC(NULL);
    ok(Screen != NULL, "GetDC(NULL) failed\n");
    Dc = CreateCompatibleDC(Screen);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Bitmap = CreateSection(Screen, 64, -48, 32, (PVOID *)&Pixels);
    ok(Bitmap != NULL, "CreateDIBSection failed, error %lu\n", GetLastError());
    ok(Pixels != NULL, "no bits\n");
    if (Bitmap == NULL || Pixels == NULL || Dc == NULL)
    {
        if (Dc != NULL)
            DeleteDC(Dc);
        ReleaseDC(NULL, Screen);
        return;
    }
    ok(GetObjectType(Bitmap) == OBJ_BITMAP, "GetObjectType is %lu\n", GetObjectType(Bitmap));
    SetLastError(0xDEADBEEF);
    Old = SelectObject(Dc, Bitmap);
    ok(Old != NULL, "SelectObject failed, error %lu\n", GetLastError());

    ZeroMemory(&Section, sizeof(Section));
    Size = GetObjectW(Bitmap, sizeof(Section), &Section);
    ok(Size == sizeof(DIBSECTION), "GetObject returned %d\n", Size);
    ok(Section.dsBm.bmWidth == 64, "bmWidth %ld\n", Section.dsBm.bmWidth);
    ok(Section.dsBm.bmHeight == 48, "bmHeight %ld\n", Section.dsBm.bmHeight);
    ok(Section.dsBm.bmWidthBytes == 256, "bmWidthBytes %ld\n", Section.dsBm.bmWidthBytes);
    ok(Section.dsBm.bmBitsPixel == 32, "bmBitsPixel %u\n", Section.dsBm.bmBitsPixel);
    ok(Section.dsBm.bmBits == Pixels, "bmBits %p, bits %p\n", Section.dsBm.bmBits, Pixels);
    ok(Section.dsBmih.biWidth == 64, "biWidth %ld\n", Section.dsBmih.biWidth);
    ok(Section.dsBmih.biHeight == 48, "biHeight %ld\n", Section.dsBmih.biHeight);
    ok(Section.dsBmih.biSizeImage == 64 * 48 * 4, "biSizeImage %lu\n", Section.dsBmih.biSizeImage);
    ok(Section.dsBmih.biCompression == BI_RGB, "biCompression %lu\n", Section.dsBmih.biCompression);
    ok(Section.dshSection == NULL, "dshSection %p\n", Section.dshSection);
    ok(Section.dsOffset == 0, "dsOffset %lu\n", Section.dsOffset);
    Size = GetObjectW(Bitmap, sizeof(Plain), &Plain);
    ok(Size == sizeof(BITMAP), "GetObject(BITMAP) returned %d\n", Size);
    ok(GetObjectW(Bitmap, 0, NULL) == sizeof(BITMAP), "GetObject(NULL) size\n");

    ok(PatBlt(Dc, 0, 0, 64, 48, WHITENESS), "PatBlt WHITENESS failed\n");
    GdiFlush();
    ok(Pixels[0] == 0xFFFFFFFF, "WHITENESS sets every bit, alpha included: pixel 0 is %08lx\n", Pixels[0]);
    ok(Pixels[64 * 48 - 1] == 0xFFFFFFFF, "last pixel is %08lx\n", Pixels[64 * 48 - 1]);

    Brush = CreateSolidBrush(RGB(0xFF, 0, 0));
    SelectObject(Dc, Brush);
    ok(PatBlt(Dc, 1, 2, 2, 2, PATCOPY), "PatBlt PATCOPY failed\n");
    GdiFlush();
    ok(Pixels[2 * 64 + 1] == 0x00FF0000, "top-down row 2 column 1 is %08lx\n", Pixels[2 * 64 + 1]);
    ok(Pixels[3 * 64 + 2] == 0x00FF0000, "row 3 column 2 is %08lx\n", Pixels[3 * 64 + 2]);
    ok(Pixels[4 * 64 + 1] == 0xFFFFFFFF, "row 4 column 1 is %08lx\n", Pixels[4 * 64 + 1]);
    ok(Pixels[2 * 64 + 3] == 0xFFFFFFFF, "row 2 column 3 is %08lx\n", Pixels[2 * 64 + 3]);
    SelectObject(Dc, GetStockObject(WHITE_BRUSH));
    DeleteObject(Brush);

    ok(SelectObject(Dc, Old) == Bitmap, "restoring the stock bitmap did not return the DIB\n");
    ok(DeleteObject(Bitmap), "DeleteObject failed\n");
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
}

static
void
TestSelectDeviceBitmap(void)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap, Old;

    Bitmap = CreateBitmap(8, 8, 1, 1, NULL);
    ok(Bitmap != NULL, "CreateBitmap failed\n");
    ok(GetObjectType(Bitmap) == OBJ_BITMAP, "GetObjectType is %lu\n", GetObjectType(Bitmap));
    SetLastError(0xDEADBEEF);
    Old = SelectObject(Dc, Bitmap);
    ok(Old != NULL, "selecting a monochrome bitmap failed, error %lu\n", GetLastError());
    ok(SelectObject(Dc, Old) == Bitmap, "restoring the stock bitmap did not return the bitmap\n");
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static
void
TestBottomUpRows(void)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap, Old;
    PUCHAR Bits = NULL;
    HBRUSH Brush;

    Bitmap = CreateSection(Dc, 3, 2, 24, (PVOID *)&Bits);
    ok(Bitmap != NULL && Bits != NULL, "24 bpp CreateDIBSection failed\n");
    if (Bitmap == NULL || Bits == NULL)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Bitmap);
    ok(Old != NULL, "SelectObject failed\n");
    ok(PatBlt(Dc, 0, 0, 3, 2, BLACKNESS), "PatBlt BLACKNESS failed\n");
    Brush = CreateSolidBrush(RGB(0x10, 0x20, 0x30));
    SelectObject(Dc, Brush);
    ok(PatBlt(Dc, 0, 0, 1, 1, PATCOPY), "PatBlt failed\n");
    GdiFlush();
    ok(Bits[12] == 0x30 && Bits[13] == 0x20 && Bits[14] == 0x10,
       "the top row is the last one in memory: %02x %02x %02x\n", Bits[12], Bits[13], Bits[14]);
    ok(Bits[0] == 0 && Bits[1] == 0 && Bits[2] == 0, "the bottom row stays black: %02x %02x %02x\n", Bits[0], Bits[1],
       Bits[2]);
    SelectObject(Dc, GetStockObject(WHITE_BRUSH));
    DeleteObject(Brush);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static
void
TestBlits(void)
{
    HDC Source = CreateCompatibleDC(NULL), Target = CreateCompatibleDC(NULL);
    HBITMAP SourceBitmap, TargetBitmap, Mono, OldSource, OldTarget, Compatible;
    PULONG SourceBits = NULL, TargetBits = NULL;
    static const BYTE MonoRows[4] = { 0x40, 0x00, 0x00, 0x00 };
    DIBSECTION Section;

    SourceBitmap = CreateSection(Source, 4, -4, 32, (PVOID *)&SourceBits);
    TargetBitmap = CreateSection(Target, 8, -8, 32, (PVOID *)&TargetBits);
    ok(SourceBitmap != NULL && TargetBitmap != NULL, "CreateDIBSection failed\n");
    if (SourceBitmap == NULL || TargetBitmap == NULL || SourceBits == NULL || TargetBits == NULL)
    {
        DeleteDC(Source);
        DeleteDC(Target);
        return;
    }
    OldSource = SelectObject(Source, SourceBitmap);
    OldTarget = SelectObject(Target, TargetBitmap);
    ok(PatBlt(Target, 0, 0, 8, 8, BLACKNESS), "PatBlt failed\n");
    GdiFlush();
    SourceBits[0] = 0x00112233;
    SourceBits[1] = 0x00445566;
    SourceBits[4] = 0x00778899;

    ok(BitBlt(Target, 2, 3, 2, 2, Source, 0, 0, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    ok(TargetBits[3 * 8 + 2] == 0x00112233, "BitBlt pixel (2,3) is %08lx\n", TargetBits[3 * 8 + 2]);
    ok(TargetBits[3 * 8 + 3] == 0x00445566, "BitBlt pixel (3,3) is %08lx\n", TargetBits[3 * 8 + 3]);
    ok(TargetBits[4 * 8 + 2] == 0x00778899, "BitBlt pixel (2,4) is %08lx\n", TargetBits[4 * 8 + 2]);
    ok(TargetBits[2 * 8 + 2] == 0, "BitBlt wrote outside its rectangle: %08lx\n", TargetBits[2 * 8 + 2]);

    ok(StretchBlt(Target, 0, 0, 2, 2, Source, 0, 0, 1, 1, SRCCOPY), "StretchBlt failed\n");
    GdiFlush();
    ok(TargetBits[0] == 0x00112233 && TargetBits[1] == 0x00112233 && TargetBits[8] == 0x00112233 &&
       TargetBits[9] == 0x00112233,
       "StretchBlt 2x: %08lx %08lx %08lx %08lx\n", TargetBits[0], TargetBits[1], TargetBits[8], TargetBits[9]);

    Mono = CreateBitmap(2, 2, 1, 1, MonoRows);
    ok(Mono != NULL, "CreateBitmap failed\n");
    SelectObject(Source, Mono);
    SetTextColor(Target, RGB(0xFF, 0, 0));
    SetBkColor(Target, RGB(0, 0, 0xFF));
    ok(BitBlt(Target, 6, 6, 2, 2, Source, 0, 0, SRCCOPY), "mono BitBlt failed\n");
    GdiFlush();
    ok(TargetBits[6 * 8 + 6] == 0x00FF0000, "a 0 bit takes the text color: %08lx\n", TargetBits[6 * 8 + 6]);
    ok(TargetBits[6 * 8 + 7] == 0x000000FF, "a 1 bit takes the background color: %08lx\n", TargetBits[6 * 8 + 7]);

    SelectObject(Source, SourceBitmap);
    SetBkColor(Source, RGB(0x22, 0x11, 0x00));
    SourceBits[0] = 0x00221100;
    SourceBits[1] = 0x00FFFFFF;
    SelectObject(Target, Mono);
    ok(BitBlt(Target, 0, 0, 2, 1, Source, 0, 0, SRCCOPY), "color to mono BitBlt failed\n");
    GdiFlush();
    {
        BYTE Row[4];
        ok(GetBitmapBits(Mono, sizeof(Row), Row) == sizeof(Row), "GetBitmapBits failed\n");
        ok((Row[0] & 0xC0) == 0x80, "the source background becomes 1, other colors 0: %02x\n", Row[0]);
    }
    SelectObject(Target, TargetBitmap);

    Compatible = CreateCompatibleBitmap(Target, 5, 3);
    ok(Compatible != NULL, "CreateCompatibleBitmap failed\n");
    ok(GetObjectW(Compatible, sizeof(Section), &Section) == sizeof(DIBSECTION),
       "a DC holding a DIB section makes DIB sections\n");
    ok(Section.dsBm.bmBitsPixel == 32 && Section.dsBmih.biWidth == 5, "compatible DIB %u bpp, width %ld\n",
       Section.dsBm.bmBitsPixel, Section.dsBmih.biWidth);
    DeleteObject(Compatible);

    SelectObject(Source, OldSource);
    SelectObject(Target, OldTarget);
    DeleteObject(Mono);
    DeleteObject(SourceBitmap);
    DeleteObject(TargetBitmap);
    DeleteDC(Source);
    DeleteDC(Target);
}

static
void
TestRejectedHeaders(void)
{
    struct
    {
        BITMAPINFOHEADER Header;
        DWORD Masks[3];
    } Info;
    PVOID Bits = (PVOID)1;

    ZeroMemory(&Info, sizeof(Info));
    Info.Header.biSize = sizeof(BITMAPINFOHEADER);
    Info.Header.biWidth = 4;
    Info.Header.biHeight = 4;
    Info.Header.biPlanes = 1;
    Info.Header.biBitCount = 32;
    Info.Header.biCompression = BI_BITFIELDS;
    Info.Masks[0] = 0xFF0000;
    Info.Masks[1] = 0x00FF00;
    Info.Masks[2] = 0x0000FF;
    ok(CreateDIBSection(NULL, (BITMAPINFO *)&Info, DIB_PAL_COLORS, &Bits, NULL, 0) == NULL,
       "bitfields with palette indices were accepted\n");
    ok(Bits == NULL, "bits not cleared on failure: %p\n", Bits);
    Info.Masks[1] = 0;
    ok(CreateDIBSection(NULL, (BITMAPINFO *)&Info, DIB_RGB_COLORS, &Bits, NULL, 0) == NULL,
       "a zero bitfield mask was accepted\n");
    Info.Header.biCompression = BI_RGB;
    Info.Header.biWidth = 0;
    ok(CreateDIBSection(NULL, (BITMAPINFO *)&Info, DIB_RGB_COLORS, &Bits, NULL, 0) == NULL,
       "a zero width was accepted\n");
    Info.Header.biWidth = 4;
    ok(CreateDIBSection(NULL, (BITMAPINFO *)&Info, 3, &Bits, NULL, 0) == NULL, "usage 3 was accepted\n");
}

static
void
TestImageListSurfaces(int IconSize)
{
    static const WORD Blend[] = {0xAA, 0x00, 0x55, 0x00, 0xAA, 0x00, 0x55, 0x00};
    BITMAPINFO Info;
    HDC ImageDc, MaskDc;
    HBITMAP Image, Mask, Pattern;
    HBRUSH Brush;
    int Width = IconSize * 4, Height = IconSize * 26;

    ImageDc = CreateCompatibleDC(NULL);
    ok(ImageDc != NULL, "%d px: the image DC failed, error %lu\n", IconSize, GetLastError());
    MaskDc = CreateCompatibleDC(NULL);
    ok(MaskDc != NULL, "%d px: the mask DC failed, error %lu\n", IconSize, GetLastError());

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    SetLastError(0xdeadbeef);
    Image = CreateDIBSection(ImageDc, &Info, DIB_RGB_COLORS, NULL, NULL, 0);
    ok(Image != NULL, "%d px: a %dx%d section without a bits pointer failed, error %lu\n",
       IconSize, Width, Height, GetLastError());
    ok(SelectObject(ImageDc, Image) != NULL, "%d px: selecting the image failed, error %lu\n", IconSize, GetLastError());

    SetLastError(0xdeadbeef);
    Mask = CreateBitmap(Width, Height, 1, 1, NULL);
    ok(Mask != NULL, "%d px: the %dx%d mask failed, error %lu\n", IconSize, Width, Height, GetLastError());
    ok(SelectObject(MaskDc, Mask) != NULL, "%d px: selecting the mask failed, error %lu\n", IconSize, GetLastError());

    Pattern = CreateBitmap(8, 8, 1, 1, Blend);
    ok(Pattern != NULL, "%d px: the blend pattern failed\n", IconSize);
    Brush = CreatePatternBrush(Pattern);
    ok(Brush != NULL, "%d px: the blend brush failed, error %lu\n", IconSize, GetLastError());
    DeleteObject(Pattern);

    DeleteObject(Brush);
    DeleteDC(MaskDc);
    DeleteDC(ImageDc);
    DeleteObject(Mask);
    DeleteObject(Image);
}

START_TEST(CreateDIBSection)
{
    TestSelectDeviceBitmap();
    TestCompositorSurface();
    TestBottomUpRows();
    TestBlits();
    TestRejectedHeaders();
    TestImageListSurfaces(16);
    TestImageListSurfaces(32);
    TestImageListSurfaces(48);
}
