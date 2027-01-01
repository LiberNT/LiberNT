/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A sample of a DirectDraw stream has the format that is agreed with the connected filter, and the stream
 *              keeps the format of its first sample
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
#include <setjmp.h>
#include <signal.h>
#include <string.h>

static sigjmp_buf Fault;
static DDSURFACEDESC Created;
static GUID QueriedSubtype;
static HRESULT QueryAnswer;
static UINT DirectDrawObjects, Reconnections;

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    return malloc(Size);
}

void WINAPI CoTaskMemFree(LPVOID Memory)
{
    free(Memory);
}

void WINAPI FreeMediaType(AM_MEDIA_TYPE *Type)
{
    free(Type->pbFormat);
    Type->pbFormat = NULL;
}

HRESULT WINAPI CopyMediaType(AM_MEDIA_TYPE *Target, const AM_MEDIA_TYPE *Source)
{
    *Target = *Source;
    if (Source->pbFormat)
    {
        Target->pbFormat = malloc(Source->cbFormat);
        memcpy(Target->pbFormat, Source->pbFormat, Source->cbFormat);
    }
    return S_OK;
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI InitializeConditionVariable(PCONDITION_VARIABLE Variable)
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

void strmbase_dump_media_type(const AM_MEDIA_TYPE *Type)
{
}

static ULONG WINAPI Surface_Release(IDirectDrawSurface *Surface)
{
    return 1;
}

static IDirectDrawSurfaceVtbl SurfaceVtbl = { .Release = Surface_Release };
static IDirectDrawSurface Surface = { &SurfaceVtbl };

static ULONG WINAPI DirectDraw_AddRef(IDirectDraw *DirectDraw)
{
    return 2;
}

static ULONG WINAPI DirectDraw_Release(IDirectDraw *DirectDraw)
{
    return 1;
}

static HRESULT WINAPI DirectDraw_CreateSurface(IDirectDraw *DirectDraw, DDSURFACEDESC *Format,
                                               IDirectDrawSurface **NewSurface, IUnknown *Outer)
{
    Created = *Format;
    *NewSurface = &Surface;
    return S_OK;
}

static HRESULT WINAPI DirectDraw_SetCooperativeLevel(IDirectDraw *DirectDraw, HWND Window, DWORD Flags)
{
    return S_OK;
}

static IDirectDrawVtbl DirectDrawVtbl =
{
    .AddRef = DirectDraw_AddRef,
    .Release = DirectDraw_Release,
    .CreateSurface = DirectDraw_CreateSurface,
    .SetCooperativeLevel = DirectDraw_SetCooperativeLevel,
};
static IDirectDraw DirectDraw = { &DirectDrawVtbl };

HRESULT WINAPI DirectDrawCreate(GUID *Driver, LPDIRECTDRAW *Object, IUnknown *Outer)
{
    DirectDrawObjects++;
    *Object = &DirectDraw;
    return S_OK;
}

static ULONG WINAPI Peer_AddRef(IPin *Pin)
{
    return 2;
}

static ULONG WINAPI Peer_Release(IPin *Pin)
{
    return 1;
}

static HRESULT WINAPI Peer_QueryAccept(IPin *Pin, const AM_MEDIA_TYPE *Type)
{
    QueriedSubtype = Type->subtype;
    return QueryAnswer;
}

static HRESULT WINAPI Peer_QueryDirection(IPin *Pin, PIN_DIRECTION *Direction)
{
    *Direction = PINDIR_OUTPUT;
    return S_OK;
}

static IPinVtbl PeerVtbl =
{
    .AddRef = Peer_AddRef,
    .Release = Peer_Release,
    .QueryAccept = Peer_QueryAccept,
    .QueryDirection = Peer_QueryDirection,
};
static IPin Peer = { &PeerVtbl };

static HRESULT WINAPI Graph_Disconnect(IFilterGraph *Graph, IPin *Pin)
{
    return S_OK;
}

static HRESULT WINAPI Graph_ConnectDirect(IFilterGraph *Graph, IPin *Source, IPin *Sink, const AM_MEDIA_TYPE *Type)
{
    Reconnections++;
    return E_FAIL;
}

static IFilterGraphVtbl GraphVtbl = { .Disconnect = Graph_Disconnect, .ConnectDirect = Graph_ConnectDirect };
static IFilterGraph Graph = { &GraphVtbl };

static void OnFault(int Signal)
{
    siglongjmp(Fault, 1);
}

static void
InitStream(struct ddraw_stream *Stream, IDirectDraw *Object)
{
    memset(Stream, 0, sizeof(*Stream));
    Stream->IAMMediaStream_iface.lpVtbl = &ddraw_IAMMediaStream_vtbl;
    Stream->IDirectDrawMediaStream_iface.lpVtbl = &ddraw_IDirectDrawMediaStream_Vtbl;
    Stream->IPin_iface.lpVtbl = &ddraw_sink_vtbl;
    Stream->ref = 1;
    Stream->purpose_id = MSPID_PrimaryVideo;
    Stream->format.width = 100;
    Stream->format.height = 100;
    Stream->using_private_allocator = TRUE;
    Stream->ddraw = Object;
    Stream->graph = &Graph;
    memset(&Created, 0, sizeof(Created));
    memset(&QueriedSubtype, 0, sizeof(QueriedSubtype));
    DirectDrawObjects = Reconnections = 0;
    QueryAnswer = S_OK;
}

static void
CheckAccepted(struct ddraw_stream *Stream, const char *Name, const GUID *Subtype, LONG Width, LONG Height, BOOL Accepted)
{
    AM_MEDIA_TYPE Type = { MEDIATYPE_Video, *Subtype };
    VIDEOINFOHEADER Video;
    HRESULT Result;

    memset(&Video, 0, sizeof(Video));
    Video.bmiHeader.biWidth = Width;
    Video.bmiHeader.biHeight = Height;
    Type.formattype = FORMAT_VideoInfo;
    Type.pbFormat = (BYTE *)&Video;
    Type.cbFormat = sizeof(Video);
    Result = ddraw_sink_QueryAccept(&Stream->IPin_iface, &Type);
    HOST_CHECK_MSG(Result == (Accepted ? S_OK : VFW_E_TYPE_NOT_ACCEPTED), "%s: the query for %dx%d returned %08x", Name,
                   (int)Width, (int)Height, (unsigned)Result);
}

static void
CheckConnected(const char *Name, const GUID *Subtype, WORD Bits, HRESULT Answer, HRESULT Expected)
{
    AM_MEDIA_TYPE Type = { MEDIATYPE_Video, *Subtype };
    IDirectDrawStreamSample *Sample = NULL, *Second = NULL;
    struct ddraw_stream Stream;
    VIDEOINFOHEADER Video;
    HRESULT Result;

    InitStream(&Stream, &DirectDraw);
    memset(&Video, 0, sizeof(Video));
    Video.bmiHeader.biWidth = 64;
    Video.bmiHeader.biHeight = 48;
    Video.bmiHeader.biBitCount = Bits;
    Type.formattype = FORMAT_VideoInfo;
    Type.pbFormat = (BYTE *)&Video;
    Type.cbFormat = sizeof(Video);
    Result = ddraw_sink_ReceiveConnection(&Stream.IPin_iface, &Peer, &Type);
    HOST_CHECK_MSG(Result == S_OK, "%s: the connection returned %08x", Name, (unsigned)Result);
    CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB24, 32, 48, TRUE);
    memset(&QueriedSubtype, 0, sizeof(QueriedSubtype));

    QueryAnswer = Answer;
    Result = ddraw_IDirectDrawMediaStream_CreateSample(&Stream.IDirectDrawMediaStream_iface, NULL, NULL, 0, &Sample);
    HOST_CHECK_MSG(Result == Expected, "%s: the sample returned %08x, expected %08x", Name, (unsigned)Result,
                   (unsigned)Expected);
    HOST_CHECK_MSG(IsEqualGUID(&QueriedSubtype, Bits == 32 ? &GUID_NULL : &MEDIASUBTYPE_RGB32),
                   "%s: the filter was asked about type %08x", Name, (unsigned)QueriedSubtype.Data1);
    HOST_CHECK_MSG(Reconnections == (Expected == S_OK ? 0 : 2), "%s: %u attempts to connect again", Name, Reconnections);
    HOST_CHECK_MSG(Stream.sample_refs == (Expected == S_OK), "%s: %d samples are in use", Name, (int)Stream.sample_refs);
    if (Result == S_OK)
    {
        HOST_CHECK_MSG(Created.dwWidth == 64 && Created.dwHeight == 48, "%s: the surface has %ux%u pixels", Name,
                       (unsigned)Created.dwWidth, (unsigned)Created.dwHeight);
        HOST_CHECK_MSG(Created.ddpfPixelFormat.dwRGBBitCount == Stream.format.pf.dwRGBBitCount,
                       "%s: the surface has %u bits per pixel, the filter sends %u", Name,
                       (unsigned)Created.ddpfPixelFormat.dwRGBBitCount, (unsigned)Stream.format.pf.dwRGBBitCount);
        CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB32, 64, 48, TRUE);
        CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB32, 32, 48, FALSE);
        CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB32, 64, 24, FALSE);
        CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB24, 64, 48, FALSE);
        Result = ddraw_IDirectDrawMediaStream_CreateSample(&Stream.IDirectDrawMediaStream_iface, NULL, NULL, 0, &Second);
        HOST_CHECK_MSG(Result == S_OK, "%s: the second sample returned %08x", Name, (unsigned)Result);
        IDirectDrawStreamSample_Release(Sample);
        if (Second)
            IDirectDrawStreamSample_Release(Second);
        HOST_CHECK_MSG(Stream.sample_refs == 0, "%s: %d samples are left", Name, (int)Stream.sample_refs);
        CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB24, 64, 48, FALSE);
    }
    free(Stream.mt.pbFormat);
}

static void
CheckFree(const char *Name, IDirectDraw *Object)
{
    IDirectDrawStreamSample *Sample = NULL;
    struct ddraw_stream Stream;
    HRESULT Result;

    InitStream(&Stream, Object);
    CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB8, 50, 50, TRUE);
    if (sigsetjmp(Fault, 1))
    {
        HOST_CHECK_MSG(FALSE, "%s: a missing DirectDraw object was used", Name);
        return;
    }
    Result = ddraw_IDirectDrawMediaStream_CreateSample(&Stream.IDirectDrawMediaStream_iface, NULL, NULL, 0, &Sample);
    HOST_CHECK_MSG(Result == S_OK, "%s: the sample returned %08x", Name, (unsigned)Result);
    HOST_CHECK_MSG(DirectDrawObjects == (Object == NULL), "%s: %u DirectDraw objects were created", Name, DirectDrawObjects);
    HOST_CHECK_MSG(Created.dwWidth == 100 && Created.dwHeight == 100, "%s: the surface has %ux%u pixels", Name,
                   (unsigned)Created.dwWidth, (unsigned)Created.dwHeight);
    HOST_CHECK_MSG(Created.ddpfPixelFormat.dwRGBBitCount == 32, "%s: a pixel has %u bits", Name,
                   (unsigned)Created.ddpfPixelFormat.dwRGBBitCount);
    CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB32, 100, 100, TRUE);
    CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB32, 50, 50, FALSE);
    CheckAccepted(&Stream, Name, &MEDIASUBTYPE_RGB8, 100, 100, FALSE);
    if (Sample)
        IDirectDrawStreamSample_Release(Sample);
}

int main(void)
{
    signal(SIGSEGV, OnFault);
    CheckConnected("RGB8", &MEDIASUBTYPE_RGB8, 8, S_OK, S_OK);
    CheckConnected("RGB555", &MEDIASUBTYPE_RGB555, 16, S_OK, S_OK);
    CheckConnected("RGB24", &MEDIASUBTYPE_RGB24, 24, S_OK, S_OK);
    CheckConnected("RGB32", &MEDIASUBTYPE_RGB32, 32, S_OK, S_OK);
    CheckConnected("RGB24 only", &MEDIASUBTYPE_RGB24, 24, S_FALSE, DDERR_INVALIDSURFACETYPE);
    CheckFree("free", &DirectDraw);
    CheckFree("free without DirectDraw", NULL);
    return HOST_CHECK_DONE();
}
