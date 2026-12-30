/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DirectDraw stream offers the media type of the surface format that was set, accepts RGB types only and
 *              refuses a new size with an unusable pixel format
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <guiddef.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

#include "dll/directx/wine/amstream/ddrawstream.c"
#include <hostcheck.h>
#include <string.h>

static BOOL FailAllocations;
static LONG AcceptedWidth, AcceptedHeight;
static UINT AcceptQueries;

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    return FailAllocations ? NULL : malloc(Size);
}

void WINAPI CoTaskMemFree(LPVOID Memory)
{
    free(Memory);
}

void WINAPI FreeMediaType(AM_MEDIA_TYPE *Type)
{
    free(Type->pbFormat);
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
}

BOOL WINAPI SetRect(LPRECT Rect, INT Left, INT Top, INT Right, INT Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
    return TRUE;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

const char *wine_dbg_sprintf(const char *Format, ...)
{
    return "";
}

static void
SetStreamFormat(struct ddraw_stream *Stream, DWORD Width, DWORD Height, DWORD Flags, DWORD Code, DWORD Bits)
{
    DDSURFACEDESC Format;
    HRESULT Result;

    memset(&Format, 0, sizeof(Format));
    Format.dwSize = sizeof(Format);
    Format.dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    Format.dwWidth = Width;
    Format.dwHeight = Height;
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
    Result = ddraw_IDirectDrawMediaStream_SetFormat(&Stream->IDirectDrawMediaStream_iface, &Format, NULL);
    HOST_CHECK_MSG(Result == S_OK, "%u bits: the format was refused with %08x", (unsigned)Bits, (unsigned)Result);
}

static void
CheckOffered(struct ddraw_stream *Stream, const char *Name, const GUID *Subtype, ULONG SampleSize)
{
    struct enum_media_types Enumerator = { { &enum_media_types_vtbl }, 1, 0, Stream };
    AM_MEDIA_TYPE *Type = NULL;
    ULONG Count = 5;
    HRESULT Result;

    Result = enum_media_types_Next(&Enumerator.IEnumMediaTypes_iface, 1, &Type, &Count);
    HOST_CHECK_MSG(Result == S_OK && Count == 1 && Type != NULL, "%s: the enumeration returned %08x and %u types",
                   Name, (unsigned)Result, (unsigned)Count);
    if (Type == NULL)
        return;
    HOST_CHECK_MSG(IsEqualGUID(&Type->subtype, Subtype), "%s: the offered subtype is %08x",
                   Name, (unsigned)Type->subtype.Data1);
    HOST_CHECK_MSG(Type->lSampleSize == SampleSize, "%s: a sample has %u bytes, expected %u",
                   Name, (unsigned)Type->lSampleSize, (unsigned)SampleSize);
    CoTaskMemFree(Type);
}

static void
CheckAccepted(struct ddraw_stream *Stream, const char *Name, const GUID *Subtype, HRESULT Expected)
{
    VIDEOINFOHEADER Video;
    AM_MEDIA_TYPE Type;
    HRESULT Result;

    memset(&Video, 0, sizeof(Video));
    memset(&Type, 0, sizeof(Type));
    Type.majortype = MEDIATYPE_Video;
    Type.subtype = *Subtype;
    Type.formattype = FORMAT_VideoInfo;
    Type.pbFormat = (BYTE *)&Video;
    Type.cbFormat = sizeof(Video);
    Result = ddraw_sink_QueryAccept(&Stream->IPin_iface, &Type);
    HOST_CHECK_MSG(Result == Expected, "%s: the query returned %08x, expected %08x",
                   Name, (unsigned)Result, (unsigned)Expected);
}

static void
CheckFormatBlock(struct ddraw_stream *Stream, const char *Name, const GUID *Subtype, DWORD Compression)
{
    AM_MEDIA_TYPE Type;
    VIDEOINFO *Video;

    ddraw_stream_get_media_type(Stream, &Type);
    Video = (VIDEOINFO *)Type.pbFormat;
    HOST_CHECK_MSG(IsEqualGUID(&Type.subtype, Subtype), "%s: the subtype of the stream is %08x",
                   Name, (unsigned)Type.subtype.Data1);
    HOST_CHECK_MSG(Video->bmiHeader.biCompression == Compression, "%s: the compression is %08x, expected %08x",
                   Name, (unsigned)Video->bmiHeader.biCompression, (unsigned)Compression);
    CoTaskMemFree(Type.pbFormat);
}

static HRESULT WINAPI
PeerQueryAccept(IPin *Pin, const AM_MEDIA_TYPE *Type)
{
    const VIDEOINFO *Video = (const VIDEOINFO *)Type->pbFormat;

    AcceptQueries++;
    AcceptedWidth = Video->bmiHeader.biWidth;
    AcceptedHeight = Video->bmiHeader.biHeight;
    return S_OK;
}

static void
CheckNewSize(const char *Name, IPin *Peer, LONG SampleReferences, DWORD Width, DWORD Height,
             const DDPIXELFORMAT *PixelFormat, HRESULT Expected)
{
    struct ddraw_stream *Stream = calloc(1, sizeof(*Stream));
    BOOL Changed = Width != 100 || Height != 100;
    DDSURFACEDESC Format;
    HRESULT Result;

    Stream->IDirectDrawMediaStream_iface.lpVtbl = &ddraw_IDirectDrawMediaStream_Vtbl;
    Stream->peer = Peer;
    Stream->using_private_allocator = TRUE;
    Stream->sample_refs = SampleReferences;
    Stream->format.width = 100;
    Stream->format.height = 100;
    Stream->format.pf.dwSize = sizeof(DDPIXELFORMAT);
    Stream->format.pf.dwFlags = DDPF_RGB;
    Stream->format.pf.dwRGBBitCount = 32;

    memset(&Format, 0, sizeof(Format));
    Format.dwSize = sizeof(Format);
    Format.dwFlags = DDSD_WIDTH | DDSD_HEIGHT;
    Format.dwWidth = Width;
    Format.dwHeight = Height;
    Format.ddpfPixelFormat = *PixelFormat;
    AcceptQueries = 0;
    AcceptedWidth = AcceptedHeight = 0;
    Result = ddraw_IDirectDrawMediaStream_SetFormat(&Stream->IDirectDrawMediaStream_iface, &Format, NULL);
    HOST_CHECK_MSG(Result == Expected, "%s: returned %08x, expected %08x", Name, (unsigned)Result, (unsigned)Expected);
    if (Expected == S_OK)
    {
        HOST_CHECK_MSG(Stream->format.width == Width && Stream->format.height == Height, "%s: the size is %ux%u",
                       Name, (unsigned)Stream->format.width, (unsigned)Stream->format.height);
        HOST_CHECK_MSG(AcceptQueries == (Peer && Changed), "%s: %u queries", Name, AcceptQueries);
        if (Peer && Changed)
            HOST_CHECK_MSG(AcceptedWidth == (LONG)Width && AcceptedHeight == -(LONG)Height,
                           "%s: %dx%d was offered", Name, (int)AcceptedWidth, (int)AcceptedHeight);
    }
    else
    {
        HOST_CHECK_MSG(Stream->format.width == 100 && Stream->format.height == 100 && Stream->format.flags == 0,
                       "%s: the format changed to %ux%u with flags %x", Name, (unsigned)Stream->format.width,
                       (unsigned)Stream->format.height, (unsigned)Stream->format.flags);
        HOST_CHECK_MSG(AcceptQueries == 0, "%s: %u queries", Name, AcceptQueries);
    }
    free(Stream);
}

static void
CheckNewSizes(void)
{
    static const DDPIXELFORMAT Empty = { 0 };
    static const DDPIXELFORMAT NoBits = { sizeof(NoBits), DDPF_RGB };
    static const DDPIXELFORMAT Rgb32 = { sizeof(Rgb32), DDPF_RGB, 0, { 32 }, { 0xff0000 }, { 0xff00 }, { 0xff } };
    static const DDPIXELFORMAT CodeNoBits = { sizeof(CodeNoBits), DDPF_FOURCC, MAKEFOURCC('Y', 'U', 'Y', '2') };
    static const IPinVtbl PeerVtbl = { .QueryAccept = PeerQueryAccept };
    IPin Peer = { &PeerVtbl };

    CheckNewSize("free stream, RGB32", NULL, 0, 320, 240, &Rgb32, S_OK);
    CheckNewSize("free stream, same size", NULL, 0, 100, 100, &Empty, S_OK);
    CheckNewSize("free stream, no pixel format", NULL, 0, 320, 240, &Empty, DDERR_INVALIDSURFACETYPE);
    CheckNewSize("free stream, no bit count", NULL, 0, 320, 240, &NoBits, DDERR_INVALIDSURFACETYPE);
    CheckNewSize("free stream, code without bit count", NULL, 0, 320, 240, &CodeNoBits, E_INVALIDARG);
    CheckNewSize("connected stream, RGB32", &Peer, 0, 320, 240, &Rgb32, S_OK);
    CheckNewSize("connected stream, same size", &Peer, 0, 100, 100, &Empty, S_OK);
    CheckNewSize("connected stream with samples", &Peer, 1, 320, 240, &Empty, MS_E_SAMPLEALLOC);
    CheckNewSize("connected stream, no pixel format", &Peer, 0, 320, 240, &Empty, DDERR_INVALIDSURFACETYPE);
    CheckNewSize("connected stream, no bit count", &Peer, 0, 320, 240, &NoBits, DDERR_INVALIDSURFACETYPE);
    CheckNewSize("connected stream, code without bit count", &Peer, 0, 320, 240, &CodeNoBits, E_INVALIDARG);
}

int main(void)
{
    static struct ddraw_stream Stream;
    struct enum_media_types Enumerator = { { &enum_media_types_vtbl }, 1, 0, &Stream };
    AM_MEDIA_TYPE *Type = (AM_MEDIA_TYPE *)&Stream;
    ULONG Count = 5;
    HRESULT Result;

    Stream.format.width = 100;
    Stream.format.height = 100;
    CheckOffered(&Stream, "no format", &MEDIASUBTYPE_RGB8, 100 * 100);

    SetStreamFormat(&Stream, 320, 240, DDPF_RGB, 0, 24);
    CheckOffered(&Stream, "24 bits", &MEDIASUBTYPE_RGB24, 320 * 240 * 3);
    CheckAccepted(&Stream, "24 bits", &MEDIASUBTYPE_RGB24, S_OK);
    CheckAccepted(&Stream, "24 bits and YUY2", &MEDIASUBTYPE_YUY2, VFW_E_TYPE_NOT_ACCEPTED);
    CheckFormatBlock(&Stream, "24 bits", &MEDIASUBTYPE_RGB24, BI_RGB);
    SetStreamFormat(&Stream, 321, 240, DDPF_RGB, 0, 24);
    CheckOffered(&Stream, "24 bits and padded rows", &MEDIASUBTYPE_RGB24, 964 * 240);
    SetStreamFormat(&Stream, 321, 240, DDPF_RGB, 0, 32);
    CheckOffered(&Stream, "32 bits", &MEDIASUBTYPE_RGB32, 321 * 240 * 4);

    SetStreamFormat(&Stream, 320, 240, DDPF_FOURCC, MAKEFOURCC('Y', 'U', 'Y', '2'), 16);
    CheckOffered(&Stream, "YUY2", &MEDIASUBTYPE_YUY2, 320 * 240 * 2);
    CheckAccepted(&Stream, "YUY2", &MEDIASUBTYPE_YUY2, VFW_E_TYPE_NOT_ACCEPTED);
    CheckAccepted(&Stream, "YUY2 and 24 bits", &MEDIASUBTYPE_RGB24, VFW_E_TYPE_NOT_ACCEPTED);
    CheckFormatBlock(&Stream, "YUY2", &MEDIASUBTYPE_YUY2, MAKEFOURCC('Y', 'U', 'Y', '2'));
    SetStreamFormat(&Stream, 320, 240, DDPF_FOURCC, MAKEFOURCC('Y', 'V', '1', '2'), 12);
    CheckOffered(&Stream, "YV12", &MEDIASUBTYPE_YV12, 320 * 240 * 3 / 2);

    SetStreamFormat(&Stream, 320, 240, DDPF_RGB, 0, 32);
    Stream.peer = &Stream.IPin_iface;
    Stream.mt.subtype = MEDIASUBTYPE_RGB24;
    CheckOffered(&Stream, "32 bits set on a connected stream", &MEDIASUBTYPE_RGB32, 320 * 240 * 4);

    CheckNewSizes();

    FailAllocations = TRUE;
    Result = enum_media_types_Next(&Enumerator.IEnumMediaTypes_iface, 1, &Type, &Count);
    HOST_CHECK_MSG(Result == E_OUTOFMEMORY, "no memory: the enumeration returned %08x", (unsigned)Result);
    HOST_CHECK_MSG(Count == 0 && Type == NULL, "no memory: %u types were returned", (unsigned)Count);
    HOST_CHECK_MSG(Enumerator.index == 0, "no memory: the enumerator moved to %u", (unsigned)Enumerator.index);
    return HOST_CHECK_DONE();
}
