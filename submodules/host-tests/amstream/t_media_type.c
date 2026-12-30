/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DirectDraw stream offers the media type of the surface format that was set and accepts RGB types only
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

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    return FailAllocations ? NULL : malloc(Size);
}

void WINAPI CoTaskMemFree(LPVOID Memory)
{
    free(Memory);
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

    FailAllocations = TRUE;
    Result = enum_media_types_Next(&Enumerator.IEnumMediaTypes_iface, 1, &Type, &Count);
    HOST_CHECK_MSG(Result == E_OUTOFMEMORY, "no memory: the enumeration returned %08x", (unsigned)Result);
    HOST_CHECK_MSG(Count == 0 && Type == NULL, "no memory: %u types were returned", (unsigned)Count);
    HOST_CHECK_MSG(Enumerator.index == 0, "no memory: the enumerator moved to %u", (unsigned)Enumerator.index);
    return HOST_CHECK_DONE();
}
