/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A sample of a DirectDraw stream has the format of the connected filter, and the stream keeps the format
 *              of its first sample
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <ddraw.h>
#include <dshow.h>
#include <amstream.h>
#include <ddstream.h>
#include "testpin.h"

typedef struct _PIXEL_TYPE
{
    const char *Name;
    const GUID *Subtype;
    DWORD Bits, Red, Green, Blue;
} PIXEL_TYPE;

static const PIXEL_TYPE PixelTypes[] =
{
    { "RGB8", &MEDIASUBTYPE_RGB8, 8, 0, 0, 0 },
    { "RGB555", &MEDIASUBTYPE_RGB555, 16, 0x7c00, 0x3e0, 0x1f },
    { "RGB565", &MEDIASUBTYPE_RGB565, 16, 0xf800, 0x7e0, 0x1f },
    { "RGB24", &MEDIASUBTYPE_RGB24, 24, 0xff0000, 0xff00, 0xff },
    { "RGB32", &MEDIASUBTYPE_RGB32, 32, 0xff0000, 0xff00, 0xff },
};

static void
FillType(AM_MEDIA_TYPE *Type, VIDEOINFO *Video, const PIXEL_TYPE *Pixels, LONG Width, LONG Height)
{
    ZeroMemory(Video, sizeof(*Video));
    Video->bmiHeader.biSize = sizeof(Video->bmiHeader);
    Video->bmiHeader.biWidth = Width;
    Video->bmiHeader.biHeight = Height;
    Video->bmiHeader.biPlanes = 1;
    Video->bmiHeader.biBitCount = (WORD)Pixels->Bits;
    Video->bmiHeader.biCompression = Pixels->Subtype == &MEDIASUBTYPE_RGB565 ? BI_BITFIELDS : BI_RGB;
    Video->dwBitMasks[0] = Pixels->Red;
    Video->dwBitMasks[1] = Pixels->Green;
    Video->dwBitMasks[2] = Pixels->Blue;
    ZeroMemory(Type, sizeof(*Type));
    Type->majortype = MEDIATYPE_Video;
    Type->subtype = *Pixels->Subtype;
    Type->formattype = FORMAT_VideoInfo;
    Type->bFixedSizeSamples = TRUE;
    Type->lSampleSize = (Width * Pixels->Bits + 31) / 32 * 4 * Height;
    Type->pbFormat = (BYTE *)Video;
    Type->cbFormat = sizeof(*Video);
}

static IMediaStream *
OpenStream(IAMMultiMediaStream **Streams, IDirectDrawMediaStream **DrawStream, IPin **Pin)
{
    IMediaStream *Stream = NULL;
    HRESULT Result;

    *Streams = NULL;
    Result = CoCreateInstance(&CLSID_AMMultiMediaStream, NULL, CLSCTX_INPROC_SERVER, &IID_IAMMultiMediaStream,
                              (void **)Streams);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_AddMediaStream(*Streams, NULL, &MSPID_PrimaryVideo, 0, &Stream);
    if (Result != S_OK)
    {
        skip("Multimedia streams are not available, %08lx\n", Result);
        if (*Streams)
            IAMMultiMediaStream_Release(*Streams);
        return NULL;
    }
    IMediaStream_QueryInterface(Stream, &IID_IDirectDrawMediaStream, (void **)DrawStream);
    IMediaStream_QueryInterface(Stream, &IID_IPin, (void **)Pin);
    return Stream;
}

static void
CloseStream(IAMMultiMediaStream *Streams, IMediaStream *Stream, IDirectDrawMediaStream *DrawStream, IPin *Pin)
{
    IPin_Release(Pin);
    IDirectDrawMediaStream_Release(DrawStream);
    IMediaStream_Release(Stream);
    IAMMultiMediaStream_Release(Streams);
}

/* The accepted types are bits, one for each entry of PixelTypes */
static void
CheckQueries(IPin *Pin, const char *Name, const char *When, LONG Width, LONG Height, DWORD Accepted)
{
    AM_MEDIA_TYPE Type;
    HRESULT Result;
    VIDEOINFO Video;
    DWORD Found = 0;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(PixelTypes); Index++)
    {
        FillType(&Type, &Video, &PixelTypes[Index], Width, Height);
        Result = IPin_QueryAccept(Pin, &Type);
        ok(Result == S_OK || Result == VFW_E_TYPE_NOT_ACCEPTED, "%s, %s: a query returned %08lx\n", Name, When, Result);
        if (Result == S_OK)
            Found |= 1 << Index;
    }
    ok(Found == Accepted, "%s, %s: types %#lx of %ldx%ld are accepted, expected %#lx\n", Name, When, Found, Width,
       Height, Accepted);
}

static void
CheckSurface(IDirectDrawStreamSample *Sample, const PIXEL_TYPE *Pixels, DWORD Width, DWORD Height)
{
    IDirectDrawSurface *Surface = NULL;
    DDSURFACEDESC Format;
    HRESULT Result;
    RECT Rect;

    Result = IDirectDrawStreamSample_GetSurface(Sample, &Surface, &Rect);
    ok(Result == S_OK, "%s: there is no surface, %08lx\n", Pixels->Name, Result);
    if (Result != S_OK)
        return;
    ZeroMemory(&Format, sizeof(Format));
    Format.dwSize = sizeof(Format);
    Result = IDirectDrawSurface_GetSurfaceDesc(Surface, &Format);
    ok(Result == S_OK, "%s: the surface returned %08lx\n", Pixels->Name, Result);
    ok(Format.dwWidth == Width && Format.dwHeight == Height, "%s: the surface has %lux%lu pixels, expected %lux%lu\n",
       Pixels->Name, Format.dwWidth, Format.dwHeight, Width, Height);
    ok(Format.ddpfPixelFormat.dwRGBBitCount == Pixels->Bits, "%s: a pixel has %lu bits, expected %lu\n", Pixels->Name,
       Format.ddpfPixelFormat.dwRGBBitCount, Pixels->Bits);
    ok(Format.ddpfPixelFormat.dwGBitMask == Pixels->Green, "%s: the green mask is %#lx, expected %#lx\n", Pixels->Name,
       Format.ddpfPixelFormat.dwGBitMask, Pixels->Green);
    IDirectDrawSurface_Release(Surface);
}

static void
CheckConnected(ULONG Index, HRESULT Answer)
{
    const PIXEL_TYPE *Pixels = &PixelTypes[Index], *Rgb32 = &PixelTypes[4];
    IDirectDrawStreamSample *Sample = NULL;
    IMemAllocator *Allocator = NULL;
    IMemInputPin *Input = NULL;
    IDirectDrawMediaStream *DrawStream;
    IAMMultiMediaStream *Streams;
    IMediaStream *Stream;
    AM_MEDIA_TYPE Type;
    VIDEOINFO Video;
    HRESULT Result, Expected = Answer == S_OK || Pixels == Rgb32 ? S_OK : DDERR_INVALIDSURFACETYPE;
    IPin *Pin;

    Stream = OpenStream(&Streams, &DrawStream, &Pin);
    if (!Stream)
        return;
    FillType(&Type, &Video, Pixels, 64, 48);
    Result = IPin_ReceiveConnection(Pin, &TestOutputPin, &Type);
    ok(Result == S_OK, "%s: the connection returned %08lx\n", Pixels->Name, Result);
    IMediaStream_QueryInterface(Stream, &IID_IMemInputPin, (void **)&Input);
    Result = IMemInputPin_GetAllocator(Input, &Allocator);
    ok(Result == S_OK, "%s: there is no allocator, %08lx\n", Pixels->Name, Result);
    Result = IMemInputPin_NotifyAllocator(Input, Allocator, FALSE);
    ok(Result == S_OK, "%s: the allocator returned %08lx\n", Pixels->Name, Result);
    CheckQueries(Pin, Pixels->Name, "connected", 64, 48, 0x1f);
    CheckQueries(Pin, Pixels->Name, "connected", 32, 48, 0x1f);

    ZeroMemory(&QueriedSubtype, sizeof(QueriedSubtype));
    ZeroMemory(&QueriedSize, sizeof(QueriedSize));
    QueryAnswer = Answer;
    Result = IDirectDrawMediaStream_CreateSample(DrawStream, NULL, NULL, 0, &Sample);
    QueryAnswer = S_OK;
    ok(Result == Expected, "%s: the sample returned %08lx, expected %08lx\n", Pixels->Name, Result, Expected);
    if (Pixels != Rgb32)
    {
        ok(IsEqualGUID(&QueriedSubtype, Rgb32->Subtype), "%s: the filter was asked about type %08lx\n", Pixels->Name,
           QueriedSubtype.Data1);
        ok(QueriedSize.cx == 64 && QueriedSize.cy == 48, "%s: the filter was asked about %ldx%ld pixels\n", Pixels->Name,
           QueriedSize.cx, QueriedSize.cy);
    }
    if (Result == S_OK)
    {
        CheckSurface(Sample, Rgb32, 64, 48);
        CheckQueries(Pin, Pixels->Name, "connected and in use", 64, 48, 0x10);
        CheckQueries(Pin, Pixels->Name, "connected and in use", 32, 48, 0);
        IDirectDrawStreamSample_Release(Sample);
        CheckQueries(Pin, Pixels->Name, "connected and released", 64, 48, 0x10);
        CheckQueries(Pin, Pixels->Name, "connected and released", 32, 48, 0);
    }
    IPin_Disconnect(Pin);
    if (Allocator)
        IMemAllocator_Release(Allocator);
    IMemInputPin_Release(Input);
    CloseStream(Streams, Stream, DrawStream, Pin);
}

static void
CheckFree(void)
{
    IDirectDrawStreamSample *Sample = NULL;
    IDirectDrawMediaStream *DrawStream;
    IAMMultiMediaStream *Streams;
    IMediaStream *Stream;
    HRESULT Result;
    IPin *Pin;

    Stream = OpenStream(&Streams, &DrawStream, &Pin);
    if (!Stream)
        return;
    CheckQueries(Pin, "free", "new", 100, 100, 0x1);
    CheckQueries(Pin, "free", "new", 50, 50, 0x1);
    Result = IDirectDrawMediaStream_CreateSample(DrawStream, NULL, NULL, 0, &Sample);
    ok(Result == S_OK, "free: the sample returned %08lx\n", Result);
    if (Result == S_OK)
    {
        CheckSurface(Sample, &PixelTypes[4], 100, 100);
        CheckQueries(Pin, "free", "in use", 100, 100, 0x10);
        CheckQueries(Pin, "free", "in use", 50, 50, 0);
        IDirectDrawStreamSample_Release(Sample);
        CheckQueries(Pin, "free", "released", 100, 100, 0x10);
        CheckQueries(Pin, "free", "released", 50, 50, 0);
    }
    CloseStream(Streams, Stream, DrawStream, Pin);
}

static void
CheckWithoutDirectDraw(void)
{
    IDirectDrawStreamSample *Sample = NULL;
    IDirectDrawMediaStream *DrawStream;
    IAMMultiMediaStream *Streams;
    IMediaStream *Stream;
    HRESULT Result;
    IPin *Pin;

    Stream = OpenStream(&Streams, &DrawStream, &Pin);
    if (!Stream)
        return;
    Result = IDirectDrawMediaStream_SetDirectDraw(DrawStream, NULL);
    ok(Result == S_OK, "no DirectDraw: the stream returned %08lx\n", Result);
    Result = IDirectDrawMediaStream_CreateSample(DrawStream, NULL, NULL, 0, &Sample);
    ok(Result == S_OK, "no DirectDraw: the sample returned %08lx\n", Result);
    if (Result == S_OK)
    {
        CheckSurface(Sample, &PixelTypes[4], 100, 100);
        IDirectDrawStreamSample_Release(Sample);
    }
    CloseStream(Streams, Stream, DrawStream, Pin);
}

START_TEST(StreamSampleFormat)
{
    ULONG Index;

    CoInitialize(NULL);
    CheckFree();
    for (Index = 0; Index < ARRAYSIZE(PixelTypes); Index++)
    {
        CheckConnected(Index, S_OK);
        CheckConnected(Index, S_FALSE);
    }
    CheckWithoutDirectDraw();
    CoUninitialize();
}
