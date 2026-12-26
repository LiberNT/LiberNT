/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ownership of serialized icons and bitmaps when IPicture regenerates its cache
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <olectl.h>
#include <stdio.h>
#include <stdlib.h>

static void *Cached;
static unsigned int CrtFrees, HeapFrees;

static void
TrackFree(void *Data)
{
    if (Data && Data == Cached)
        ++CrtFrees;
    else
        free(Data);
}

static BOOL
TrackHeapFree(void *Data)
{
    if (Data) ++HeapFrees;
    return TRUE;
}

#define __LIBERNT__
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)
#define FIXME(...) ((void)0)
#define GetDC(Window) CreateCompatibleDC(NULL)
#define ReleaseDC(Window, Dc) DeleteDC(Dc)
#define free TrackFree
#define HeapFree(Heap, Flags, Data) TrackHeapFree(Data)
#include "icon-cache.h"
#undef HeapFree
#undef free

static int
CheckSave(UINT Type)
{
    static const BYTE Mask[] = {0x80, 0, 0x40, 0};
    static const DWORD Pixels[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff};
    OLEPictureImpl Picture = {0};
    IStream *Stream = NULL;
    STATSTG Stat;
    LONG Length, Size = -1;
    HRESULT Result;
    int Failed = 1;

    CrtFrees = HeapFrees = 0;
    Picture.desc.picType = Type;
    if (Type == PICTYPE_ICON)
    {
        Picture.desc.icon.hicon = CreateIcon(NULL, 2, 2, 1, 32, Mask, (const BYTE *)Pixels);
        if (!Picture.desc.icon.hicon) return 1;
    }
    else
    {
        Picture.desc.bmp.hbitmap = CreateBitmap(1, 1, 1, 1, Mask);
        if (!Picture.desc.bmp.hbitmap) return 1;
    }
    if (CreateStreamOnHGlobal(NULL, TRUE, &Stream) != S_OK) goto done;

    Result = OLEPictureImpl_SaveAsFile(&Picture.IPicture_iface, Stream, TRUE, &Size);
    if (Result != S_OK || Size <= 0 || Size != Picture.datalen || !Picture.data) goto done;
    Cached = Picture.data;
    Length = Size;
    Size = -1;
    Result = OLEPictureImpl_SaveAsFile(&Picture.IPicture_iface, Stream, TRUE, &Size);
    if (Result != S_OK || Size != Length || Picture.data != Cached || CrtFrees || HeapFrees) goto done;

    Picture.bIsDirty = TRUE;
    Size = -1;
    Result = OLEPictureImpl_SaveAsFile(&Picture.IPicture_iface, Stream, FALSE, &Size);
    if (Result != E_FAIL || Size != -1 || Picture.data != Cached || CrtFrees || HeapFrees) goto done;
    Result = OLEPictureImpl_SaveAsFile(&Picture.IPicture_iface, Stream, TRUE, &Size);
    if (Result != S_OK || Size != Length || Picture.datalen != Size || !Picture.data || Picture.data == Cached)
        goto done;
    if (IStream_Stat(Stream, &Stat, STATFLAG_NONAME) != S_OK || Stat.cbSize.QuadPart != 3 * (ULONGLONG)Size)
        goto done;
    printf("%s cache released by free %u times, HeapFree %u times\n",
           Type == PICTYPE_ICON ? "Icon" : "Bitmap", CrtFrees, HeapFrees);
    Failed = CrtFrees != 1 || HeapFrees != 0;

done:
    if (Picture.data != Cached) free(Picture.data);
    free(Cached);
    Cached = NULL;
    if (Stream) IStream_Release(Stream);
    if (Type == PICTYPE_ICON)
        DestroyIcon(Picture.desc.icon.hicon);
    else
        DeleteObject(Picture.desc.bmp.hbitmap);
    return Failed;
}

int
main(void)
{
    int Failures = CheckSave(PICTYPE_ICON);
    Failures += CheckSave(PICTYPE_BITMAP);
    printf("Picture cache: 2 checks, %d failures\n", Failures);
    return Failures;
}
