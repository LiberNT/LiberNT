/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the file cache and the failures of IPicture::SaveAsFile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>

static void *Cached;
static unsigned CacheFrees, HeapFrees;

static void
TrackFree(void *Data)
{
    if (Data && Data == Cached)
    {
        ++CacheFrees;
        Cached = NULL;
    }
    free(Data);
}

#define free TrackFree
#include "dll/win32/oleaut32/olepicture.c"
#undef free
#define HOST_OWN_HEAP
#include <hostkernel32.h>
#include <hostwine.h>

#define WIDTH 2
#define HEIGHT 2
#define ICON_BYTES (22 + 40 + 16 * 4 + HEIGHT * 4 + HEIGHT * 4)
#define BITMAP_BYTES (14 + 40 + 2 * 4 + HEIGHT * 4)

enum Fault { Normal, ColorQuery, ShortColor, MaskQuery, ShortMask, BadWidth, BadHeight, BadDepth };

static const HBITMAP ColorBitmap = (HBITMAP)1, MaskBitmap = (HBITMAP)2;
static const HDC ScreenDc = (HDC)3;
static enum Fault Fault;
static unsigned Reads, Deleted, Writes;
static int Dcs;
static BOOL Injected;
static ULONG Written;
static BYTE Output[ICON_BYTES];

HANDLE WINAPI GetProcessHeap(void) { return (HANDLE)4; }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Data)
{
    HeapFrees += Data != NULL;
    return TRUE;
}

HDC WINAPI GetDC(HWND Window) { ++Dcs; return ScreenDc; }
int WINAPI ReleaseDC(HWND Window, HDC Dc) { --Dcs; return 1; }
BOOL WINAPI DeleteObject(HGDIOBJ Object) { ++Deleted; return TRUE; }

BOOL WINAPI
GetIconInfo(HICON Icon, PICONINFO Info)
{
    Info->hbmColor = ColorBitmap;
    Info->hbmMask = MaskBitmap;
    return TRUE;
}

int WINAPI
GetObjectW(HANDLE Object, int Size, LPVOID Data)
{
    BITMAP *Bitmap = Data;

    HOST_CHECK(Object == MaskBitmap && Size == sizeof(*Bitmap));
    memset(Bitmap, 0, sizeof(*Bitmap));
    Bitmap->bmBitsPixel = 1;
    return sizeof(*Bitmap);
}

int WINAPI
GetDIBits(HDC Dc, HBITMAP Bitmap, UINT First, UINT Lines, LPVOID Bits, LPBITMAPINFO Info, UINT Usage)
{
    BOOL Color = Bitmap == ColorBitmap;

    ++Reads;
    HOST_CHECK(!Injected && Dc == ScreenDc && Dcs == 1 && First == 0 && Usage == DIB_RGB_COLORS);
    if (!Bits)
    {
        if ((Fault == ColorQuery && Color) || (Fault == MaskQuery && !Color))
        {
            Injected = TRUE;
            return 0;
        }
        Info->bmiHeader.biWidth = WIDTH;
        Info->bmiHeader.biHeight = HEIGHT;
        Info->bmiHeader.biPlanes = 1;
        Info->bmiHeader.biBitCount = Color ? 32 : 1;
        Info->bmiHeader.biSizeImage = HEIGHT * (Color ? WIDTH * 4 : 4);
        if (!Color && Fault >= BadWidth)
        {
            Info->bmiHeader.biWidth += Fault == BadWidth;
            Info->bmiHeader.biHeight += Fault == BadHeight;
            if (Fault == BadDepth)
                Info->bmiHeader.biBitCount = 32;
            Injected = TRUE;
        }
        return HEIGHT;
    }
    HOST_CHECK(Lines == HEIGHT && Info->bmiHeader.biBitCount == (Color ? 4 : 1));
    if ((Fault == ShortColor && Color) || (Fault == ShortMask && !Color))
    {
        Injected = TRUE;
        Lines = 1;
    }
    memset(Info->bmiColors, Color ? 0xc0 : 0xb0, (Color ? 16 : 2) * sizeof(RGBQUAD));
    memset(Bits, Color ? 0xcc : 0xbb, Lines * 4);
    return Lines;
}

static HRESULT STDMETHODCALLTYPE
WriteStream(IStream *Stream, const void *Data, ULONG Size, ULONG *Result)
{
    ++Writes;
    HOST_CHECK(Size <= sizeof(Output));
    memcpy(Output, Data, min(Size, sizeof(Output)));
    *Result = Written = Size;
    return S_OK;
}

static IStreamVtbl StreamTable = { .Write = WriteStream };
static IStream Stream = { &StreamTable };

static HRESULT
Save(OLEPictureImpl *Picture, BOOL Copy, LONG *Size)
{
    *Size = -1;
    Reads = Deleted = Writes = Written = 0;
    Injected = FALSE;
    return OLEPictureImpl_SaveAsFile(&Picture->IPicture_iface, &Stream, Copy, Size);
}

static BOOL
Filled(ULONG Offset, BYTE Value, ULONG Count)
{
    while (Count--)
    {
        if (Output[Offset++] != Value)
            return FALSE;
    }
    return TRUE;
}

static void
CheckIcon(void)
{
    const CURSORICONFILEDIR *Directory = (const CURSORICONFILEDIR *)Output;
    const BITMAPINFOHEADER *Header = (const BITMAPINFOHEADER *)(Output + 22);

    HOST_CHECK(Written == ICON_BYTES && Reads == 4 && Deleted == 2 && Dcs == 0);
    HOST_CHECK(Directory->idType == 1 && Directory->idCount == 1);
    HOST_CHECK(Directory->idEntries[0].bWidth == WIDTH && Directory->idEntries[0].bHeight == HEIGHT);
    HOST_CHECK(Directory->idEntries[0].bColorCount == 16);
    HOST_CHECK(Directory->idEntries[0].dwDIBOffset == 22 && Directory->idEntries[0].dwDIBSize == ICON_BYTES - 22);
    HOST_CHECK(Header->biWidth == WIDTH && Header->biHeight == 2 * HEIGHT && Header->biBitCount == 4);
    HOST_CHECK(Header->biSizeImage == HEIGHT * 8);
    HOST_CHECK(Filled(62, 0xc0, 16 * 4) && Filled(126, 0xcc, HEIGHT * 4) && Filled(134, 0xbb, HEIGHT * 4));
}

static void
CheckBitmap(void)
{
    const BITMAPFILEHEADER *File = (const BITMAPFILEHEADER *)Output;

    HOST_CHECK(Written == BITMAP_BYTES && Reads == 2 && Deleted == 0 && Dcs == 0);
    HOST_CHECK(File->bfType == BITMAP_FORMAT_BMP && File->bfSize == BITMAP_BYTES && File->bfOffBits == 62);
    HOST_CHECK(Filled(54, 0xb0, 2 * 4) && Filled(62, 0xbb, HEIGHT * 4));
}

static void
CheckCache(UINT Type)
{
    OLEPictureImpl Picture = { .desc.picType = Type };
    ULONG Bytes = Type == PICTYPE_ICON ? ICON_BYTES : BITMAP_BYTES;
    LONG Size;

    CacheFrees = HeapFrees = 0;
    if (Type == PICTYPE_ICON)
        Picture.desc.icon.hicon = (HICON)5;
    else
        Picture.desc.bmp.hbitmap = MaskBitmap;

    HOST_CHECK(Save(&Picture, TRUE, &Size) == S_OK && Size == Bytes && Picture.datalen == Bytes);
    Type == PICTYPE_ICON ? CheckIcon() : CheckBitmap();
    Cached = Picture.data;
    HOST_CHECK(Save(&Picture, TRUE, &Size) == S_OK && Size == Bytes && Written == Bytes);
    HOST_CHECK(Reads == 0 && Picture.data == Cached && !CacheFrees);

    Picture.bIsDirty = TRUE;
    HOST_CHECK(Save(&Picture, FALSE, &Size) == E_FAIL && Size == -1 && !Writes);
    HOST_CHECK(Picture.data == Cached && !CacheFrees);
    HOST_CHECK(Save(&Picture, TRUE, &Size) == S_OK && Size == Bytes && Picture.datalen == Bytes);
    Type == PICTYPE_ICON ? CheckIcon() : CheckBitmap();
    HOST_CHECK(CacheFrees == 1 && !HeapFrees && Picture.data);
    free(Picture.data);
    Cached = NULL;
}

static void
CheckRows(enum Fault Mode)
{
    static const unsigned ExpectedReads[] = { 4, 1, 2, 3, 4, 3, 3, 3 };
    OLEPictureImpl Picture = { .desc.picType = PICTYPE_ICON };
    LONG Size;

    Picture.desc.icon.hicon = (HICON)5;
    Fault = Mode;
    HOST_CHECK(Save(&Picture, TRUE, &Size) == (Mode == Normal ? S_OK : E_FAIL));
    HOST_CHECK(Injected == (Mode != Normal) && Reads == ExpectedReads[Mode] && Deleted == 2 && Dcs == 0);
    if (Mode != Normal)
    {
        HOST_CHECK(Size == -1 && !Writes && !Picture.data && !Picture.datalen);
        Fault = Normal;
        HOST_CHECK(Save(&Picture, TRUE, &Size) == S_OK);
    }
    HOST_CHECK(Size == ICON_BYTES && Picture.datalen == ICON_BYTES);
    CheckIcon();
    free(Picture.data);
}

int main(int argc, char **argv)
{
    enum Fault Mode;

    if (argc < 2 || !strcmp(argv[1], "cache"))
    {
        CheckCache(PICTYPE_ICON);
        CheckCache(PICTYPE_BITMAP);
    }
    if (argc < 2 || !strcmp(argv[1], "rows"))
    {
        for (Mode = Normal; Mode <= BadDepth; Mode++)
            CheckRows(Mode);
    }
    return HOST_CHECK_DONE();
}
