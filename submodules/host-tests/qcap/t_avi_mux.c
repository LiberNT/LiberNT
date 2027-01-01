/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The AVI writer stores the frame time, the frame rate and the number of frames, also for a video format
 *              that does not name a frame time and for a second file, and takes the color table the format holds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <guiddef.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

#include "dll/directx/wine/qcap/avimux.c"
#include <hostcheck.h>
#include <setjmp.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#define FRAME_SIZE 16
#define MAX_BUFFERS 1000
#define MAIN_HEADER (2 * sizeof(RIFFLIST))
#define STREAM_HEADER (MAIN_HEADER + sizeof(AVIMAINHEADER) + sizeof(RIFFLIST))

typedef struct _TEST_SAMPLE
{
    IMediaSample Interface;
    LONG References;
    LONG Length;
    BOOL SyncPoint;
    BOOL Discontinuity;
    REFERENCE_TIME Start;
    REFERENCE_TIME Stop;
    PVOID Prefix;
    BYTE Data[FRAME_SIZE];
} TEST_SAMPLE;

static sigjmp_buf Fault;
static const char *FaultName;
static UINT Buffers;
static BYTE File[0x40000];
static BYTE FirstFile[sizeof(File)];
static ULONG Position;

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
}

void strmbase_filter_init(struct strmbase_filter *Filter, IUnknown *Outer, const CLSID *Class,
                          const struct strmbase_filter_ops *Operations)
{
}

void strmbase_source_init(struct strmbase_source *Pin, struct strmbase_filter *Filter, const WCHAR *Name,
                          const struct strmbase_source_ops *Operations)
{
    Pin->pin.filter = Filter;
}

void strmbase_sink_init(struct strmbase_sink *Pin, struct strmbase_filter *Filter, const WCHAR *Name,
                        const struct strmbase_sink_ops *Operations, IMemAllocator *Allocator)
{
    Pin->pin.filter = Filter;
}

INT WINAPI MulDiv(INT Number, INT Numerator, INT Denominator)
{
    LONGLONG Product = (LONGLONG)Number * Numerator;

    return Denominator == 0 ? -1 : (INT)((Product + (Product < 0 ? -(Denominator / 2) : Denominator / 2)) / Denominator);
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *Source,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

const char *wine_dbg_sprintf(const char *Format, ...)
{
    return "";
}

static TEST_SAMPLE *GetSample(IMediaSample *Sample)
{
    return CONTAINING_RECORD(Sample, TEST_SAMPLE, Interface);
}

static HRESULT WINAPI Sample_QueryInterface(IMediaSample *Sample, REFIID Id, void **Interface)
{
    return E_NOINTERFACE;
}

static ULONG WINAPI Sample_AddRef(IMediaSample *Sample)
{
    return ++GetSample(Sample)->References;
}

static ULONG WINAPI Sample_Release(IMediaSample *Sample)
{
    ULONG References = --GetSample(Sample)->References;

    if (References == 0)
        free(GetSample(Sample));
    return References;
}

static HRESULT WINAPI Sample_GetPointer(IMediaSample *Sample, BYTE **Pointer)
{
    *Pointer = GetSample(Sample)->Data;
    return S_OK;
}

static LONG WINAPI Sample_GetSize(IMediaSample *Sample)
{
    return FRAME_SIZE;
}

static HRESULT WINAPI Sample_GetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *Stop)
{
    *Start = GetSample(Sample)->Start;
    *Stop = GetSample(Sample)->Stop;
    return S_OK;
}

static HRESULT WINAPI Sample_IsSyncPoint(IMediaSample *Sample)
{
    return GetSample(Sample)->SyncPoint ? S_OK : S_FALSE;
}

static HRESULT WINAPI Sample_SetSyncPoint(IMediaSample *Sample, BOOL Value)
{
    GetSample(Sample)->SyncPoint = Value;
    return S_OK;
}

static HRESULT WINAPI Sample_IsPreroll(IMediaSample *Sample)
{
    return S_FALSE;
}

static LONG WINAPI Sample_GetActualDataLength(IMediaSample *Sample)
{
    return GetSample(Sample)->Length;
}

static HRESULT WINAPI Sample_SetActualDataLength(IMediaSample *Sample, LONG Length)
{
    GetSample(Sample)->Length = Length;
    return S_OK;
}

static HRESULT WINAPI Sample_GetMediaType(IMediaSample *Sample, AM_MEDIA_TYPE **Type)
{
    *Type = NULL;
    return S_FALSE;
}

static HRESULT WINAPI Sample_IsDiscontinuity(IMediaSample *Sample)
{
    return GetSample(Sample)->Discontinuity ? S_OK : S_FALSE;
}

static HRESULT WINAPI Sample_SetDiscontinuity(IMediaSample *Sample, BOOL Value)
{
    GetSample(Sample)->Discontinuity = Value;
    return S_OK;
}

static HRESULT WINAPI Sample_GetMediaTime(IMediaSample *Sample, LONGLONG *Start, LONGLONG *Stop)
{
    return VFW_E_MEDIA_TIME_NOT_SET;
}

static IMediaSampleVtbl SampleVtbl =
{
    .QueryInterface = Sample_QueryInterface,
    .AddRef = Sample_AddRef,
    .Release = Sample_Release,
    .GetPointer = Sample_GetPointer,
    .GetSize = Sample_GetSize,
    .GetTime = Sample_GetTime,
    .IsSyncPoint = Sample_IsSyncPoint,
    .SetSyncPoint = Sample_SetSyncPoint,
    .IsPreroll = Sample_IsPreroll,
    .GetActualDataLength = Sample_GetActualDataLength,
    .SetActualDataLength = Sample_SetActualDataLength,
    .GetMediaType = Sample_GetMediaType,
    .IsDiscontinuity = Sample_IsDiscontinuity,
    .SetDiscontinuity = Sample_SetDiscontinuity,
    .GetMediaTime = Sample_GetMediaTime,
};

static TEST_SAMPLE *
CreateSample(REFERENCE_TIME Start, REFERENCE_TIME Stop)
{
    TEST_SAMPLE *Sample = calloc(1, sizeof(*Sample));

    Sample->Interface.lpVtbl = &SampleVtbl;
    Sample->References = 1;
    Sample->Length = FRAME_SIZE;
    Sample->Start = Start;
    Sample->Stop = Stop;
    return Sample;
}

static HRESULT WINAPI Allocator_SetProperties(IMemAllocator *Allocator, ALLOCATOR_PROPERTIES *Request,
                                              ALLOCATOR_PROPERTIES *Actual)
{
    *Actual = *Request;
    return S_OK;
}

static HRESULT WINAPI Allocator_Commit(IMemAllocator *Allocator)
{
    return S_OK;
}

static HRESULT WINAPI Allocator_GetBuffer(IMemAllocator *Allocator, IMediaSample **Sample, REFERENCE_TIME *Start,
                                          REFERENCE_TIME *Stop, DWORD Flags)
{
    if (++Buffers > MAX_BUFFERS)
    {
        FaultName = "too many frames";
        siglongjmp(Fault, 1);
    }
    *Sample = &CreateSample(0, 0)->Interface;
    return S_OK;
}

static IMemAllocatorVtbl AllocatorVtbl =
{
    .SetProperties = Allocator_SetProperties,
    .Commit = Allocator_Commit,
    .GetBuffer = Allocator_GetBuffer,
};

static IMemAllocator Allocator = { &AllocatorVtbl };

HRESULT WINAPI CoCreateInstance(REFCLSID Class, LPUNKNOWN Outer, DWORD Context, REFIID Id, LPVOID *Interface)
{
    *Interface = &Allocator;
    return S_OK;
}

static ULONG WINAPI Stream_Release(IStream *Stream)
{
    return 0;
}

static HRESULT WINAPI Stream_Write(IStream *Stream, const void *Data, ULONG Length, ULONG *Written)
{
    if (Position + Length <= sizeof(File))
        memcpy(File + Position, Data, Length);
    Position += Length;
    *Written = Length;
    return S_OK;
}

static HRESULT WINAPI Stream_Seek(IStream *Stream, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *Result)
{
    Position = Move.LowPart;
    return S_OK;
}

static IStreamVtbl StreamVtbl =
{
    .Release = Stream_Release,
    .Write = Stream_Write,
    .Seek = Stream_Seek,
};

static IStream Stream = { &StreamVtbl };

static HRESULT WINAPI Input_QueryInterface(IMemInputPin *Pin, REFIID Id, void **Interface)
{
    *Interface = &Stream;
    return S_OK;
}

static IMemInputPinVtbl InputVtbl = { .QueryInterface = Input_QueryInterface };
static IMemInputPin Input = { &InputVtbl };

static HRESULT WINAPI Peer_QueryInterface(IPin *Pin, REFIID Id, void **Interface)
{
    return E_NOINTERFACE;
}

static IPinVtbl PeerVtbl = { .QueryInterface = Peer_QueryInterface };
static IPin Peer = { &PeerVtbl };

static void
OnFault(int Signal)
{
    FaultName = Signal == SIGFPE ? "a division by zero" : "no end";
    siglongjmp(Fault, 1);
}

typedef struct _TEST_CASE
{
    const char *Name;
    REFERENCE_TIME FrameTime;
    REFERENCE_TIME Interleave;
    InterleavingMode Mode;
    UINT Count;
    REFERENCE_TIME Times[3][2];
    DWORD MicroSeconds;
    DWORD TotalFrames;
    DWORD Scale;
    DWORD Length;
} TEST_CASE;

static AviMux *
CreateMux(void)
{
    IUnknown *Unknown = NULL;
    HRESULT Result;

    Result = avi_mux_create(NULL, &Unknown);
    HOST_CHECK_MSG(Result == S_OK, "the creation returned %08x", (unsigned)Result);
    return CONTAINING_RECORD(Unknown, AviMux, filter.IUnknown_inner);
}

static void
DestroyMux(AviMux *Mux)
{
    int Index;

    for (Index = 0; Index < Mux->input_pin_no; Index++)
    {
        free(Mux->in[Index]->strf);
        free(Mux->in[Index]);
    }
    free(Mux->idx1);
    free(Mux);
}

static void
CheckFile(const TEST_CASE *Case, BOOL Connected)
{
    AM_MEDIA_TYPE Type = { MEDIATYPE_Video, MEDIASUBTYPE_RGB24 };
    const AVISTREAMHEADER *Video = (const AVISTREAMHEADER *)(File + STREAM_HEADER);
    const AVIMAINHEADER *Main = (const AVIMAINHEADER *)(File + MAIN_HEADER);
    AviMux *Mux = CreateMux();
    REFERENCE_TIME Preroll = 0;
    VIDEOINFOHEADER Format;
    TEST_SAMPLE *Sample;
    HRESULT Result;
    UINT Index, Run;

    memset(&Format, 0, sizeof(Format));
    Format.AvgTimePerFrame = Case->FrameTime;
    Format.bmiHeader.biSize = sizeof(Format.bmiHeader);
    Format.bmiHeader.biWidth = 2;
    Format.bmiHeader.biHeight = 2;
    Format.bmiHeader.biPlanes = 1;
    Format.bmiHeader.biBitCount = 24;
    Format.bmiHeader.biSizeImage = FRAME_SIZE;
    Type.formattype = FORMAT_VideoInfo;
    Type.cbFormat = sizeof(Format);
    Type.pbFormat = (BYTE *)&Format;
    Mux->source.pMemInputPin = &Input;
    Mux->mode = Case->Mode;

    if (sigsetjmp(Fault, 1))
    {
        alarm(0);
        HOST_CHECK_MSG(FALSE, "%s: %s", Case->Name, FaultName);
        return;
    }
    alarm(20);
    if (Case->Interleave != 0)
    {
        Result = ConfigInterleaving_put_Interleaving(&Mux->IConfigInterleaving_iface, &Case->Interleave, &Preroll);
        HOST_CHECK_MSG(Result == S_OK, "%s: the interleave returned %08x", Case->Name, (unsigned)Result);
    }
    if (Connected)
    {
        Result = avi_mux_sink_connect(&Mux->in[0]->pin, &Peer, &Type);
        HOST_CHECK_MSG(Result == S_OK, "%s: the connection returned %08x", Case->Name, (unsigned)Result);
        Mux->in[0]->pin.pin.peer = &Peer;
    }
    for (Run = 1; Run <= 2; Run++)
    {
        memset(File, 0, sizeof(File));
        Position = 0;
        Buffers = 0;
        Result = avi_mux_init_stream(&Mux->filter);
        HOST_CHECK_MSG(Result == S_OK, "%s: the start returned %08x", Case->Name, (unsigned)Result);
        Mux->filter.state = State_Running;
        for (Index = 0; Index < Case->Count; Index++)
        {
            Sample = CreateSample(Case->Times[Index][0], Case->Times[Index][1]);
            Result = AviMuxIn_Receive(&Mux->in[0]->pin, &Sample->Interface);
            HOST_CHECK_MSG(Result == S_OK, "%s: sample %u returned %08x", Case->Name, Index, (unsigned)Result);
            Sample_Release(&Sample->Interface);
        }
        Result = avi_mux_cleanup_stream(&Mux->filter);
        HOST_CHECK_MSG(Result == S_OK, "%s: the end returned %08x", Case->Name, (unsigned)Result);
        Mux->filter.state = State_Stopped;

        HOST_CHECK_MSG(Main->fcc == ckidMAINAVIHEADER, "%s: there is no main header", Case->Name);
        HOST_CHECK_MSG(Main->dwMicroSecPerFrame == Case->MicroSeconds, "%s: %u microseconds per frame, expected %u",
                       Case->Name, (unsigned)Main->dwMicroSecPerFrame, (unsigned)Case->MicroSeconds);
        HOST_CHECK_MSG(Main->dwTotalFrames == Case->TotalFrames, "%s: %u frames in all, expected %u", Case->Name,
                       (unsigned)Main->dwTotalFrames, (unsigned)Case->TotalFrames);
        if (Connected)
        {
            HOST_CHECK_MSG(Video->fcc == ckidSTREAMHEADER, "%s: there is no stream header", Case->Name);
            HOST_CHECK_MSG(Video->dwScale == Case->Scale && Video->dwRate == 10000000,
                           "%s: the rate is %u / %u, expected %u / %u", Case->Name, (unsigned)Video->dwRate,
                           (unsigned)Video->dwScale, 10000000, (unsigned)Case->Scale);
            HOST_CHECK_MSG(Video->dwLength == Case->Length, "%s: the stream has %u frames, expected %u", Case->Name,
                           (unsigned)Video->dwLength, (unsigned)Case->Length);
        }
        if (Run == 1)
            memcpy(FirstFile, File, sizeof(File));
        else
            HOST_CHECK_MSG(!memcmp(FirstFile, File, sizeof(File)), "%s: the second file is not like the first", Case->Name);
    }
    alarm(0);
    DestroyMux(Mux);
}

static void
CheckInterleave(void)
{
    AviMux *Mux = CreateMux();
    REFERENCE_TIME Interleave = 0, Preroll = 5;
    HRESULT Result;

    Result = ConfigInterleaving_put_Interleaving(&Mux->IConfigInterleaving_iface, &Interleave, &Preroll);
    HOST_CHECK_MSG(Result == E_INVALIDARG, "an interleave of 0 returned %08x", (unsigned)Result);
    HOST_CHECK_MSG(Mux->interleave == 10000000 && Mux->preroll == 0, "an interleave of 0 was stored");
    Interleave = 5000000;
    Result = ConfigInterleaving_put_Interleaving(&Mux->IConfigInterleaving_iface, &Interleave, &Preroll);
    HOST_CHECK_MSG(Result == S_OK, "half a second returned %08x", (unsigned)Result);
    HOST_CHECK_MSG(Mux->interleave == 5000000 && Mux->preroll == 5, "half a second was not stored");

    Interleave = 3000000;
    Preroll = 7;
    Result = ConfigInterleaving_put_Interleaving(&Mux->IConfigInterleaving_iface, &Interleave, NULL);
    HOST_CHECK_MSG(Result == E_POINTER, "no preroll returned %08x", (unsigned)Result);
    Result = ConfigInterleaving_put_Interleaving(&Mux->IConfigInterleaving_iface, NULL, &Preroll);
    HOST_CHECK_MSG(Result == E_POINTER, "no interleave returned %08x", (unsigned)Result);
    Mux->filter.state = State_Paused;
    Result = ConfigInterleaving_put_Interleaving(&Mux->IConfigInterleaving_iface, &Interleave, &Preroll);
    HOST_CHECK_MSG(Result == VFW_E_WRONG_STATE, "a paused filter returned %08x", (unsigned)Result);
    Mux->filter.state = State_Running;
    Interleave = 0;
    Result = ConfigInterleaving_put_Interleaving(&Mux->IConfigInterleaving_iface, &Interleave, &Preroll);
    HOST_CHECK_MSG(Result == VFW_E_WRONG_STATE, "a running filter returned %08x", (unsigned)Result);
    HOST_CHECK_MSG(Mux->interleave == 5000000 && Mux->preroll == 5, "a refused interleave was stored");
    DestroyMux(Mux);
}

static void
CheckColors(const char *Name, WORD Bits, DWORD Compression, DWORD Used, ULONG Given, ULONG Expected)
{
    ULONG Length = sizeof(VIDEOINFOHEADER) + Given * sizeof(RGBQUAD);
    VIDEOINFOHEADER *Format = malloc(Length);
    AM_MEDIA_TYPE Type = { MEDIATYPE_Video, MEDIASUBTYPE_RGB24 };
    AviMux *Mux = CreateMux();
    HRESULT Result;

    memset(Format, 0x33, Length);
    memset(Format, 0, sizeof(*Format));
    Format->bmiHeader.biSize = sizeof(Format->bmiHeader);
    Format->bmiHeader.biWidth = 2;
    Format->bmiHeader.biHeight = 2;
    Format->bmiHeader.biPlanes = 1;
    Format->bmiHeader.biBitCount = Bits;
    Format->bmiHeader.biCompression = Compression;
    Format->bmiHeader.biClrUsed = Used;
    Format->bmiHeader.biSizeImage = FRAME_SIZE;
    Type.formattype = FORMAT_VideoInfo;
    Type.cbFormat = Length;
    Type.pbFormat = (BYTE *)Format;
    Result = avi_mux_sink_connect(&Mux->in[0]->pin, &Peer, &Type);
    HOST_CHECK_MSG(Result == S_OK, "%s: the connection returned %08x", Name, (unsigned)Result);
    HOST_CHECK_MSG(Mux->in[0]->strf->cb == sizeof(BITMAPINFOHEADER) + Expected * sizeof(RGBQUAD),
                   "%s: the format has %u bytes, expected %u colors", Name, (unsigned)Mux->in[0]->strf->cb,
                   (unsigned)Expected);
    if (Mux->in[0]->strf->cb == sizeof(BITMAPINFOHEADER) + Expected * sizeof(RGBQUAD))
        HOST_CHECK_MSG(!memcmp(Mux->in[0]->strf->data, &Format->bmiHeader, Mux->in[0]->strf->cb), "%s: other data", Name);
    Mux->in[0]->pin.pin.peer = &Peer;
    Result = avi_mux_init_stream(&Mux->filter);
    HOST_CHECK_MSG(Result == S_OK, "%s: the start returned %08x", Name, (unsigned)Result);
    HOST_CHECK_MSG(Mux->avih.dwWidth == 2 && Mux->avih.dwHeight == 2, "%s: the size is %u x %u", Name,
                   (unsigned)Mux->avih.dwWidth, (unsigned)Mux->avih.dwHeight);
    DestroyMux(Mux);
    free(Format);
}

static void
CheckShortFormat(void)
{
    AM_MEDIA_TYPE Type = { MEDIATYPE_Video, MEDIASUBTYPE_RGB24 };
    AviMux *Mux = CreateMux();
    HRESULT Result;

    Type.formattype = FORMAT_VideoInfo;
    Type.cbFormat = sizeof(VIDEOINFOHEADER) - 1;
    Type.pbFormat = calloc(1, Type.cbFormat);
    Result = avi_mux_sink_connect(&Mux->in[0]->pin, &Peer, &Type);
    HOST_CHECK_MSG(Result == VFW_E_TYPE_NOT_ACCEPTED, "a short format returned %08x", (unsigned)Result);
    free(Type.pbFormat);
    DestroyMux(Mux);
}

int main(void)
{
    static const TEST_CASE Cases[] =
    {
        { "30 frames per second", 333333, 0, INTERLEAVE_NONE, 3,
          { { 0, 333333 }, { 333333, 666666 }, { 666666, 999999 } }, 33333, 3, 333333, 3 },
        { "three lost frames", 333333, 0, INTERLEAVE_NONE, 3,
          { { 0, 333333 }, { 333333, 666666 }, { 1666665, 1999998 } }, 33333, 6, 333333, 6 },
        { "full interleaving", 333333, 0, INTERLEAVE_FULL, 3,
          { { 0, 333333 }, { 333333, 666666 }, { 1666665, 1999998 } }, 33333, 6, 333333, 6 },
        { "full interleaving of half a second", 333333, 5000000, INTERLEAVE_FULL, 3,
          { { 0, 333333 }, { 333333, 666666 }, { 1666665, 1999998 } }, 33333, 6, 333333, 6 },
        { "full interleaving of a negative time", 333333, -10000000, INTERLEAVE_FULL, 3,
          { { 0, 333333 }, { 333333, 666666 }, { 1666665, 1999998 } }, 33333, 6, 333333, 6 },
        { "an interleave of a microsecond", 333333, 10, INTERLEAVE_NONE, 3,
          { { 0, 333333 }, { 333333, 666666 }, { 1666665, 1999998 } }, 33333, 6, 333333, 6 },
        { "no frame time", 0, 0, INTERLEAVE_NONE, 3,
          { { 0, 400000 }, { 400000, 800000 }, { 800000, 1200000 } }, 40000, 3, 400000, 3 },
        { "no frame time, two lost frames", 0, 0, INTERLEAVE_NONE, 2,
          { { 0, 400000 }, { 1200000, 1600000 } }, 40000, 4, 400000, 4 },
        { "no frame time, samples without a duration", 0, 0, INTERLEAVE_NONE, 2,
          { { 0, 0 }, { 333333, 333333 } }, 33333, 1, 333333, 3 },
        { "no frame time, no samples", 0, 0, INTERLEAVE_NONE, 0, { { 0 } }, 33333, 0, 333333, 0 },
        { "half a microsecond per frame", 5, 0, INTERLEAVE_NONE, 2, { { 0, 5 }, { 5, 10 } }, 0, 0, 5, 2 },
        { "a negative frame time", -333333, 0, INTERLEAVE_NONE, 2,
          { { 0, 333333 }, { 1000000, 1333333 } }, -33333, 0, -333333, 2 },
    };
    static const TEST_CASE NotConnected = { "no input is connected", 0, 0, INTERLEAVE_NONE, 0, { { 0 } }, 0, 0, 0, 0 };
    UINT Index;

    signal(SIGFPE, OnFault);
    signal(SIGALRM, OnFault);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        CheckFile(&Cases[Index], TRUE);
    CheckFile(&NotConnected, FALSE);
    CheckInterleave();
    CheckColors("true color", 24, BI_RGB, 0, 0, 0);
    CheckColors("true color with two colors", 24, BI_RGB, 2, 2, 2);
    CheckColors("four of 256 colors", 8, BI_RGB, 4, 4, 4);
    CheckColors("256 colors", 8, BI_RGB, 0, 256, 256);
    CheckColors("16 colors", 4, BI_RGB, 0, 16, 16);
    CheckColors("color masks", 16, BI_BITFIELDS, 0, 3, 3);
    CheckColors("four colors that are missing", 8, BI_RGB, 4, 0, 0);
    CheckColors("256 colors that are missing", 8, BI_RGB, 0, 0, 0);
    CheckColors("two of 4096 colors", 24, BI_RGB, 0x1000, 2, 2);
    CheckColors("a number of colors that overflows", 24, BI_RGB, 0xfffffff6, 0, 0);
    CheckShortFormat();
    return HOST_CHECK_DONE();
}
