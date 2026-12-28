/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check failure and retry when IPicture cannot read a complete icon
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <olectl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum Fault { Normal, ColorQuery, ShortColor, MaskQuery, ShortMask, BadWidth, BadHeight, BadDepth };
static enum Fault Fault;
static unsigned int Reads;
static BOOL Injected;

static int
ReadBitmap(HDC Dc, HBITMAP Bitmap, UINT First, UINT Lines, void *Bits, BITMAPINFO *Info, UINT Usage)
{
    static const BYTE Marker[] = {0xaa, 0xaa, 0xaa, 0xaa};
    int Copied;

    ++Reads;
    if (Injected) return 0;
    if (!Bits && ((Fault == ColorQuery && Reads == 1) || (Fault == MaskQuery && Reads == 3)))
    {
        Injected = TRUE;
        return 0;
    }
    if (Bits && ((Fault == ShortColor && Reads == 2) || (Fault == ShortMask && Reads == 4)))
    {
        if (Lines != 2 || Info->bmiHeader.biWidth != 2 || Info->bmiHeader.biHeight != 2 ||
            Info->bmiHeader.biBitCount != (Fault == ShortColor ? 4 : 1))
            return 0;
        memset(Bits, 0xaa, 2 * sizeof(Marker));
        Copied = GetDIBits(Dc, Bitmap, First, 1, Bits, Info, Usage);
        Injected = Copied == 1 && memcmp(Bits, Marker, sizeof(Marker)) &&
                   !memcmp((BYTE *)Bits + sizeof(Marker), Marker, sizeof(Marker));
        return Copied;
    }

    Copied = GetDIBits(Dc, Bitmap, First, Lines, Bits, Info, Usage);
    if (!Bits && Reads == 3 && Copied && Fault >= BadWidth)
    {
        if (Fault == BadWidth) ++Info->bmiHeader.biWidth;
        if (Fault == BadHeight) ++Info->bmiHeader.biHeight;
        if (Fault == BadDepth) Info->bmiHeader.biBitCount = 32;
        Injected = TRUE;
    }
    return Copied;
}

#define __LIBERNT__
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)
#define FIXME(...) ((void)0)
#define GetDC(Window) CreateCompatibleDC(NULL)
#define ReleaseDC(Window, Dc) DeleteDC(Dc)
#define GetDIBits ReadBitmap
#include "icon-rows.h"

static int
CheckSave(HICON Icon, enum Fault Mode)
{
    static const unsigned int ExpectedReads[] = {4, 1, 2, 3, 4, 3, 3, 3};
    OLEPictureImpl Picture = {0};
    IStream *Stream;
    STATSTG Stat;
    LONG Size = -1;
    HRESULT Result;
    int Failed = 1;

    Picture.desc.picType = PICTYPE_ICON;
    Picture.desc.icon.hicon = Icon;
    if (CreateStreamOnHGlobal(NULL, TRUE, &Stream) != S_OK) return 1;
    if (Mode != Normal)
    {
        Fault = Mode;
        Reads = 0;
        Injected = FALSE;
        Result = OLEPictureImpl_SaveAsFile(&Picture.IPicture_iface, Stream, TRUE, &Size);
        if (IStream_Stat(Stream, &Stat, STATFLAG_NONAME) != S_OK) goto done;
        printf("Fault %d, injected %d, reads %u, result %#lx, length %ld, bytes %llu\n",
               Mode, Injected, Reads, Result, Size, Stat.cbSize.QuadPart);
        if (!Injected || Reads != ExpectedReads[Mode] || Result != E_FAIL || Size != -1 ||
            Stat.cbSize.QuadPart || Picture.data || Picture.datalen)
            goto done;
    }
    Fault = Normal;
    Reads = 0;
    Injected = FALSE;
    Result = OLEPictureImpl_SaveAsFile(&Picture.IPicture_iface, Stream, TRUE, &Size);
    if (IStream_Stat(Stream, &Stat, STATFLAG_NONAME) != S_OK) goto done;
    Failed = Result != S_OK || Reads != ExpectedReads[Normal] || Size <= 0 ||
             !Picture.data || Picture.datalen != Size || Stat.cbSize.QuadPart != (ULONGLONG)Size;

done:
    free(Picture.data);
    IStream_Release(Stream);
    return Failed;
}

int
main(void)
{
    static const BYTE Mask[] = {0x80, 0, 0x40, 0};
    static const DWORD Pixels[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff};
    HICON Icon = CreateIcon(NULL, 2, 2, 1, 32, Mask, (const BYTE *)Pixels);
    int Failures = 0;
    enum Fault Mode;

    if (!Icon) return 1;
    for (Mode = Normal; Mode <= BadDepth; ++Mode)
        Failures += CheckSave(Icon, Mode);
    DestroyIcon(Icon);
    printf("Icon saves: %d checks, %d failures\n", BadDepth + 1, Failures);
    return Failures;
}
