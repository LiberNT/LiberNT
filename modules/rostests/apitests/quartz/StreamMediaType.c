/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DirectDraw stream offers the media type of the surface format that was set, accepts RGB types only,
 *              refuses a new size with an unusable pixel format and keeps its format while samples are in use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dshow.h>
#include <amstream.h>

static void
CheckFormat(IDirectDrawMediaStream *Stream, IPin *Pin, const char *Name, DWORD Width, DWORD Flags, DWORD Code,
            DWORD Bits, const GUID *Subtype, HRESULT Accepted, ULONG SampleSize)
{
    VIDEOINFOHEADER Video;
    IEnumMediaTypes *Types;
    AM_MEDIA_TYPE *Offered = NULL;
    AM_MEDIA_TYPE Type;
    DDSURFACEDESC Format;
    ULONG Count = 5;
    HRESULT Result;

    ZeroMemory(&Format, sizeof(Format));
    Format.dwSize = sizeof(Format);
    Format.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    Format.dwWidth = Width;
    Format.dwHeight = 240;
    Format.ddpfPixelFormat.dwSize = sizeof(Format.ddpfPixelFormat);
    Format.ddpfPixelFormat.dwFlags = Flags;
    Format.ddpfPixelFormat.dwFourCC = Code;
    Format.ddpfPixelFormat.dwRGBBitCount = Bits;
    if (Bits > 16)
    {
        Format.ddpfPixelFormat.dwRBitMask = 0xff0000;
        Format.ddpfPixelFormat.dwGBitMask = 0x00ff00;
        Format.ddpfPixelFormat.dwBBitMask = 0x0000ff;
    }
    Result = IDirectDrawMediaStream_SetFormat(Stream, &Format, NULL);
    ok(Result == S_OK, "%s: the format was refused with %08lx\n", Name, Result);

    Result = IPin_EnumMediaTypes(Pin, &Types);
    ok(Result == S_OK, "%s: no enumerator, %08lx\n", Name, Result);
    if (Result != S_OK)
        return;
    Result = IEnumMediaTypes_Next(Types, 1, &Offered, &Count);
    ok(Result == S_OK && Count == 1, "%s: the enumeration returned %08lx and %lu types\n", Name, Result, Count);
    if (Result == S_OK && Offered != NULL)
    {
        ok(IsEqualGUID(&Offered->subtype, Subtype), "%s: the offered subtype is %08lx\n", Name, Offered->subtype.Data1);
        ok(Offered->lSampleSize == SampleSize, "%s: a sample has %lu bytes, expected %lu\n",
           Name, Offered->lSampleSize, SampleSize);
        CoTaskMemFree(Offered->pbFormat);
        CoTaskMemFree(Offered);
    }
    IEnumMediaTypes_Release(Types);

    ZeroMemory(&Video, sizeof(Video));
    Video.bmiHeader.biSize = sizeof(Video.bmiHeader);
    Video.bmiHeader.biWidth = Width;
    Video.bmiHeader.biHeight = 240;
    Video.bmiHeader.biPlanes = 1;
    Video.bmiHeader.biBitCount = (WORD)Bits;
    Video.bmiHeader.biCompression = Code;
    ZeroMemory(&Type, sizeof(Type));
    Type.majortype = MEDIATYPE_Video;
    Type.subtype = *Subtype;
    Type.formattype = FORMAT_VideoInfo;
    Type.pbFormat = (BYTE *)&Video;
    Type.cbFormat = sizeof(Video);
    Result = IPin_QueryAccept(Pin, &Type);
    ok(Result == Accepted, "%s: the query returned %08lx, expected %08lx\n", Name, Result, Accepted);
}

static void
CheckNewSize(IDirectDrawMediaStream *Stream, IPin *Pin, const char *Name, DWORD Width, DWORD Height, DWORD Flags,
             DWORD Code, DWORD Bits, HRESULT Expected)
{
    ULONG SampleSize = Expected == S_OK ? Width * Height : 100 * 100 * 4;
    IEnumMediaTypes *Types;
    AM_MEDIA_TYPE *Offered = NULL;
    DDSURFACEDESC Format;
    ULONG Count = 0;
    HRESULT Result;

    ZeroMemory(&Format, sizeof(Format));
    Format.dwSize = sizeof(Format);
    Format.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    Format.dwWidth = 100;
    Format.dwHeight = 100;
    Format.ddpfPixelFormat.dwSize = sizeof(Format.ddpfPixelFormat);
    Format.ddpfPixelFormat.dwFlags = DDPF_RGB;
    Format.ddpfPixelFormat.dwRGBBitCount = 32;
    Format.ddpfPixelFormat.dwRBitMask = 0xff0000;
    Format.ddpfPixelFormat.dwGBitMask = 0x00ff00;
    Format.ddpfPixelFormat.dwBBitMask = 0x0000ff;
    Result = IDirectDrawMediaStream_SetFormat(Stream, &Format, NULL);
    ok(Result == S_OK, "%s: the first format was refused with %08lx\n", Name, Result);

    Format.dwFlags = DDSD_WIDTH | DDSD_HEIGHT;
    Format.dwWidth = Width;
    Format.dwHeight = Height;
    Format.ddpfPixelFormat.dwFlags = Flags;
    Format.ddpfPixelFormat.dwFourCC = Code;
    Format.ddpfPixelFormat.dwRGBBitCount = Bits;
    Result = IDirectDrawMediaStream_SetFormat(Stream, &Format, NULL);
    ok(Result == Expected, "%s: the new size returned %08lx, expected %08lx\n", Name, Result, Expected);

    Result = IPin_EnumMediaTypes(Pin, &Types);
    ok(Result == S_OK, "%s: no enumerator, %08lx\n", Name, Result);
    if (Result != S_OK)
        return;
    Result = IEnumMediaTypes_Next(Types, 1, &Offered, &Count);
    ok(Result == S_OK, "%s: no media type, %08lx\n", Name, Result);
    if (Result == S_OK && Offered != NULL)
    {
        ok(Offered->lSampleSize == SampleSize, "%s: a sample has %lu bytes, expected %lu\n",
           Name, Offered->lSampleSize, SampleSize);
        CoTaskMemFree(Offered->pbFormat);
        CoTaskMemFree(Offered);
    }
    IEnumMediaTypes_Release(Types);
}

static void
FillFormat(DDSURFACEDESC *Format, DWORD Flags, DWORD Width, DWORD Height, DWORD PixelFlags, DWORD Bits, DWORD Red,
           DWORD Green, DWORD Blue)
{
    ZeroMemory(Format, sizeof(*Format));
    Format->dwSize = sizeof(*Format);
    Format->dwFlags = Flags;
    Format->dwWidth = Width;
    Format->dwHeight = Height;
    Format->ddpfPixelFormat.dwSize = sizeof(Format->ddpfPixelFormat);
    Format->ddpfPixelFormat.dwFlags = PixelFlags;
    Format->ddpfPixelFormat.dwRGBBitCount = Bits;
    Format->ddpfPixelFormat.dwRBitMask = Red;
    Format->ddpfPixelFormat.dwGBitMask = Green;
    Format->ddpfPixelFormat.dwBBitMask = Blue;
}

static void
CheckFormatInUse(IDirectDrawMediaStream *Stream)
{
    static const DWORD Size = DDSD_WIDTH | DDSD_HEIGHT, Pixels = DDSD_PIXELFORMAT;
    static const struct
    {
        const char *Name;
        DWORD Flags, Width, Height, PixelFlags, Bits, Red, Green, Blue;
        HRESULT InUse, Free;
    } Formats[] =
    {
        { "the same", 0x1006, 100, 80, DDPF_RGB, 32, 0xff0000, 0xff00, 0xff, S_OK, S_OK },
        { "the same with alpha", 0x1006, 100, 80, DDPF_RGB | DDPF_ALPHAPIXELS, 32, 0xff0000, 0xff00, 0xff, S_OK, S_OK },
        { "the same size", 0x6, 100, 80, 0, 0, 0, 0, 0, S_OK, S_OK },
        { "nothing", 0, 7, 7, 0, 0, 0, 0, 0, S_OK, S_OK },
        { "a new width", 0x6, 101, 80, DDPF_RGB, 32, 0xff0000, 0xff00, 0xff, MS_E_SAMPLEALLOC, S_OK },
        { "a new height", 0x6, 100, 81, DDPF_RGB, 32, 0xff0000, 0xff00, 0xff, MS_E_SAMPLEALLOC, S_OK },
        { "a new width without the height flag", 0x4, 101, 80, DDPF_RGB, 32, 0xff0000, 0xff00, 0xff, MS_E_SAMPLEALLOC, S_OK },
        { "a new size without a pixel format", 0x6, 101, 81, 0, 0, 0, 0, 0, MS_E_SAMPLEALLOC, DDERR_INVALIDSURFACETYPE },
        { "24 bits", 0x1000, 100, 80, DDPF_RGB, 24, 0xff0000, 0xff00, 0xff, MS_E_SAMPLEALLOC, S_OK },
        { "555 bits", 0x1000, 100, 80, DDPF_RGB, 16, 0x7c00, 0x3e0, 0x1f, MS_E_SAMPLEALLOC, S_OK },
    };
    IDirectDrawStreamSample *Sample = NULL;
    DDSURFACEDESC Format;
    HRESULT Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Formats); Index++)
    {
        FillFormat(&Format, Size | Pixels, 100, 80, DDPF_RGB, 32, 0xff0000, 0xff00, 0xff);
        Result = IDirectDrawMediaStream_SetFormat(Stream, &Format, NULL);
        ok(Result == S_OK, "%s: the first format was refused with %08lx\n", Formats[Index].Name, Result);
        Result = IDirectDrawMediaStream_CreateSample(Stream, NULL, NULL, 0, &Sample);
        if (Result != S_OK)
        {
            skip("%s: no sample, %08lx\n", Formats[Index].Name, Result);
            return;
        }

        FillFormat(&Format, Formats[Index].Flags, Formats[Index].Width, Formats[Index].Height, Formats[Index].PixelFlags,
                   Formats[Index].Bits, Formats[Index].Red, Formats[Index].Green, Formats[Index].Blue);
        Result = IDirectDrawMediaStream_SetFormat(Stream, &Format, NULL);
        ok(Result == Formats[Index].InUse, "%s: returned %08lx with a sample, expected %08lx\n", Formats[Index].Name,
           Result, Formats[Index].InUse);
        IDirectDrawStreamSample_Release(Sample);
        Result = IDirectDrawMediaStream_SetFormat(Stream, &Format, NULL);
        ok(Result == Formats[Index].Free, "%s: returned %08lx without samples, expected %08lx\n", Formats[Index].Name,
           Result, Formats[Index].Free);
    }
}

START_TEST(StreamMediaType)
{
    IAMMultiMediaStream *Streams = NULL;
    IDirectDrawMediaStream *DrawStream = NULL;
    IMediaStream *Stream = NULL;
    IPin *Pin = NULL;
    HRESULT Result;

    CoInitialize(NULL);
    Result = CoCreateInstance(&CLSID_AMMultiMediaStream, NULL, CLSCTX_INPROC_SERVER, &IID_IAMMultiMediaStream,
                              (void **)&Streams);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_AddMediaStream(Streams, NULL, &MSPID_PrimaryVideo, 0, &Stream);
    if (Result != S_OK)
    {
        skip("Multimedia streams are not available, %08lx\n", Result);
        if (Streams)
            IAMMultiMediaStream_Release(Streams);
        CoUninitialize();
        return;
    }

    Result = IMediaStream_QueryInterface(Stream, &IID_IDirectDrawMediaStream, (void **)&DrawStream);
    ok(Result == S_OK, "The stream has no DirectDraw interface, %08lx\n", Result);
    Result = IMediaStream_QueryInterface(Stream, &IID_IPin, (void **)&Pin);
    ok(Result == S_OK, "The stream has no pin, %08lx\n", Result);
    if (DrawStream && Pin)
    {
        CheckFormat(DrawStream, Pin, "24 bits", 320, DDPF_RGB, 0, 24, &MEDIASUBTYPE_RGB24, S_OK, 320 * 240 * 3);
        CheckFormat(DrawStream, Pin, "24 bits and padded rows", 321, DDPF_RGB, 0, 24, &MEDIASUBTYPE_RGB24, S_OK, 964 * 240);
        CheckFormat(DrawStream, Pin, "32 bits", 321, DDPF_RGB, 0, 32, &MEDIASUBTYPE_RGB32, S_OK, 321 * 240 * 4);
        CheckFormat(DrawStream, Pin, "YUY2", 320, DDPF_FOURCC, MAKEFOURCC('Y', 'U', 'Y', '2'), 16,
                    &MEDIASUBTYPE_YUY2, VFW_E_TYPE_NOT_ACCEPTED, 320 * 240 * 2);
        CheckFormat(DrawStream, Pin, "YV12", 320, DDPF_FOURCC, MAKEFOURCC('Y', 'V', '1', '2'), 12,
                    &MEDIASUBTYPE_YV12, VFW_E_TYPE_NOT_ACCEPTED, 320 * 240 * 3 / 2);
        CheckNewSize(DrawStream, Pin, "new size, 32 bits", 320, 240, DDPF_RGB, 0, 32, S_OK);
        CheckNewSize(DrawStream, Pin, "same size, no pixel format", 100, 100, 0, 0, 0, S_OK);
        CheckNewSize(DrawStream, Pin, "new size, no pixel format", 320, 240, 0, 0, 0, DDERR_INVALIDSURFACETYPE);
        CheckNewSize(DrawStream, Pin, "new size, no bit count", 320, 240, DDPF_RGB, 0, 0, DDERR_INVALIDSURFACETYPE);
        CheckNewSize(DrawStream, Pin, "new size, code without bit count", 320, 240, DDPF_FOURCC,
                     MAKEFOURCC('Y', 'U', 'Y', '2'), 0, E_INVALIDARG);
        CheckFormatInUse(DrawStream);
    }

    if (Pin)
        IPin_Release(Pin);
    if (DrawStream)
        IDirectDrawMediaStream_Release(DrawStream);
    IMediaStream_Release(Stream);
    IAMMultiMediaStream_Release(Streams);
    CoUninitialize();
}
