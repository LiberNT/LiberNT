/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The AVI writer stores the frame time, the frame rate and the number of frames, also for a video format
 *              that does not name a frame time and for a second file, and stores the color table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dshow.h>
#include <vfw.h>
#include "testpin.h"

#define FRAME_SIZE 16

typedef struct _FRAME_CASE
{
    const char *Name;
    REFERENCE_TIME FrameTime;
    ULONG Count;
    REFERENCE_TIME Times[3][2];
    DWORD MicroSeconds;
    DWORD TotalFrames;
    DWORD Scale;
    DWORD Length;
    REFERENCE_TIME Interleave;
    WORD Bits;
    DWORD Compression;
    DWORD ColorsUsed;
    ULONG Colors;
} FRAME_CASE;

typedef struct _TEST_FORMAT
{
    VIDEOINFOHEADER Video;
    RGBQUAD Colors[256];
} TEST_FORMAT;

static BYTE Header[0x10000];

static const DWORD *
FindChunk(DWORD Length, FOURCC Code)
{
    DWORD Offset;

    for (Offset = 0; Offset + 72 <= Length; Offset += sizeof(DWORD))
    {
        if (*(DWORD *)(Header + Offset) == Code)
            return (const DWORD *)(Header + Offset) + 2;
    }
    return NULL;
}

static void
CheckHeader(const WCHAR *Path, const FRAME_CASE *Case, const TEST_FORMAT *Expected)
{
    const DWORD *Main, *Stream, *Format;
    DWORD FormatLength = sizeof(BITMAPINFOHEADER) + Case->Colors * sizeof(RGBQUAD);
    DWORD Length = 0;
    HANDLE File;

    ZeroMemory(Header, sizeof(Header));
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: there is no file, error %lu\n", Case->Name, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ReadFile(File, Header, sizeof(Header), &Length, NULL);
    CloseHandle(File);
    Main = FindChunk(Length, mmioFOURCC('a', 'v', 'i', 'h'));
    Stream = FindChunk(Length, mmioFOURCC('s', 't', 'r', 'h'));
    ok(Main && Stream, "%s: a header is missing in %lu bytes\n", Case->Name, Length);
    if (!Main || !Stream)
        return;
    ok(Main[0] == Case->MicroSeconds, "%s: %lu microseconds per frame, expected %lu\n", Case->Name, Main[0],
       Case->MicroSeconds);
    ok(Main[4] == Case->TotalFrames, "%s: %lu frames in all, expected %lu\n", Case->Name, Main[4], Case->TotalFrames);
    ok(Stream[5] == Case->Scale && Stream[6] == 10000000, "%s: the rate is %lu / %lu, expected 10000000 / %lu\n",
       Case->Name, Stream[6], Stream[5], Case->Scale);
    ok(Stream[8] == Case->Length, "%s: the stream has %lu frames, expected %lu\n", Case->Name, Stream[8], Case->Length);
    Format = FindChunk(Length, mmioFOURCC('s', 't', 'r', 'f'));
    ok(Format && Format[-1] == FormatLength, "%s: the format has %lu bytes, expected %lu\n", Case->Name,
       Format ? Format[-1] : 0, FormatLength);
    if (Format && Format[-1] == FormatLength)
        ok(!memcmp(Format, &Expected->Video.bmiHeader, FormatLength), "%s: the format has other data\n", Case->Name);
}

static void
CheckNotStopped(IBaseFilter *Mux, const FRAME_CASE *Case)
{
    REFERENCE_TIME Interleave = 5000000, Preroll = 0;
    IConfigInterleaving *Config = NULL;
    HRESULT Result;

    Result = IBaseFilter_QueryInterface(Mux, &IID_IConfigInterleaving, (void **)&Config);
    ok(Result == S_OK, "%s: there is no interleaving interface, %08lx\n", Case->Name, Result);
    if (Result != S_OK)
        return;
    Result = IConfigInterleaving_put_Interleaving(Config, &Interleave, &Preroll);
    ok(Result == VFW_E_WRONG_STATE, "%s: the interleave of a paused filter returned %08lx\n", Case->Name, Result);
    IConfigInterleaving_Release(Config);
}

static void
SendFrames(IPin *Input, IBaseFilter *Mux, IBaseFilter *Writer, const FRAME_CASE *Case)
{
    ALLOCATOR_PROPERTIES Properties = { 8, FRAME_SIZE, 1, 0 }, Actual;
    IMemAllocator *Allocator = NULL;
    IMemInputPin *MemInput = NULL;
    REFERENCE_TIME Start, Stop;
    IMediaSample *Sample;
    HRESULT Result;
    BYTE *Pointer;
    ULONG Index;

    Result = IPin_QueryInterface(Input, &IID_IMemInputPin, (void **)&MemInput);
    ok(Result == S_OK, "%s: there is no memory input, %08lx\n", Case->Name, Result);
    if (Result != S_OK)
        return;
    Result = IMemInputPin_GetAllocator(MemInput, &Allocator);
    ok(Result == S_OK, "%s: there is no allocator, %08lx\n", Case->Name, Result);
    if (Result == S_OK)
    {
        ZeroMemory(&Actual, sizeof(Actual));
        if (IMemInputPin_GetAllocatorRequirements(MemInput, &Actual) == S_OK)
        {
            Properties.cbAlign = max(Properties.cbAlign, Actual.cbAlign);
            Properties.cbPrefix = Actual.cbPrefix;
        }
        Result = IMemAllocator_SetProperties(Allocator, &Properties, &Actual);
        ok(Result == S_OK, "%s: the buffers returned %08lx\n", Case->Name, Result);
        Result = IMemInputPin_NotifyAllocator(MemInput, Allocator, FALSE);
        ok(Result == S_OK, "%s: the allocator returned %08lx\n", Case->Name, Result);

        Result = IBaseFilter_Pause(Writer);
        ok(SUCCEEDED(Result), "%s: the start of the file writer returned %08lx\n", Case->Name, Result);
        Result = IBaseFilter_Pause(Mux);
        ok(SUCCEEDED(Result), "%s: the start returned %08lx\n", Case->Name, Result);
        CheckNotStopped(Mux, Case);
        IMemAllocator_Commit(Allocator);
        for (Index = 0; SUCCEEDED(Result) && Index < Case->Count; Index++)
        {
            Result = IMemAllocator_GetBuffer(Allocator, &Sample, NULL, NULL, AM_GBF_NOWAIT);
            ok(Result == S_OK, "%s: buffer %lu returned %08lx\n", Case->Name, Index, Result);
            if (Result != S_OK)
                break;
            IMediaSample_GetPointer(Sample, &Pointer);
            FillMemory(Pointer, FRAME_SIZE, 0x55);
            Start = Case->Times[Index][0];
            Stop = Case->Times[Index][1];
            IMediaSample_SetActualDataLength(Sample, FRAME_SIZE);
            IMediaSample_SetTime(Sample, &Start, &Stop);
            IMediaSample_SetSyncPoint(Sample, TRUE);
            Result = IMemInputPin_Receive(MemInput, Sample);
            ok(Result == S_OK, "%s: sample %lu returned %08lx\n", Case->Name, Index, Result);
            IMediaSample_Release(Sample);
        }
        Result = IBaseFilter_Stop(Mux);
        ok(SUCCEEDED(Result), "%s: the end returned %08lx\n", Case->Name, Result);
        Result = IBaseFilter_Stop(Writer);
        ok(SUCCEEDED(Result), "%s: the end of the file writer returned %08lx\n", Case->Name, Result);
        IMemAllocator_Decommit(Allocator);
        IMemAllocator_Release(Allocator);
    }
    IMemInputPin_Release(MemInput);
}

static BOOL
CheckCase(const WCHAR *Path, const FRAME_CASE *Case)
{
    IPin *Input = NULL, *Output = NULL, *FileInput = NULL;
    IBaseFilter *Mux = NULL, *Writer = NULL;
    IFileSinkFilter *FileSink = NULL;
    IConfigInterleaving *Config = NULL;
    REFERENCE_TIME Preroll = 0;
    TEST_FORMAT Format;
    AM_MEDIA_TYPE Type;
    HRESULT Result;
    ULONG Run;

    Result = CoCreateInstance(&CLSID_AviDest, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&Mux);
    if (Result == S_OK)
        Result = CoCreateInstance(&CLSID_FileWriter, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&Writer);
    if (Result == S_OK)
        Result = IBaseFilter_QueryInterface(Writer, &IID_IFileSinkFilter, (void **)&FileSink);
    if (Result != S_OK)
    {
        skip("There is no AVI writer, %08lx\n", Result);
        if (Mux)
            IBaseFilter_Release(Mux);
        if (Writer)
            IBaseFilter_Release(Writer);
        return FALSE;
    }

    IBaseFilter_JoinFilterGraph(Mux, TestGraph(), L"mux");
    IBaseFilter_JoinFilterGraph(Writer, TestGraph(), L"writer");
    DeleteFileW(Path);
    Result = IFileSinkFilter_SetFileName(FileSink, Path, NULL);
    ok(Result == S_OK, "%s: the file name returned %08lx\n", Case->Name, Result);
    Input = FindPin(Mux, PINDIR_INPUT);
    Output = FindPin(Mux, PINDIR_OUTPUT);
    FileInput = FindPin(Writer, PINDIR_INPUT);
    ok(Input && Output && FileInput, "%s: a pin is missing\n", Case->Name);
    if (Input && Output && FileInput)
    {
        ZeroMemory(&Format.Video, sizeof(Format.Video));
        FillMemory(Format.Colors, sizeof(Format.Colors), 0x33);
        Format.Video.AvgTimePerFrame = Case->FrameTime;
        Format.Video.bmiHeader.biSize = sizeof(Format.Video.bmiHeader);
        Format.Video.bmiHeader.biWidth = 2;
        Format.Video.bmiHeader.biHeight = 2;
        Format.Video.bmiHeader.biPlanes = 1;
        Format.Video.bmiHeader.biBitCount = Case->Bits ? Case->Bits : 24;
        Format.Video.bmiHeader.biCompression = Case->Compression;
        Format.Video.bmiHeader.biClrUsed = Case->ColorsUsed;
        Format.Video.bmiHeader.biSizeImage = FRAME_SIZE;
        ZeroMemory(&Type, sizeof(Type));
        Type.majortype = MEDIATYPE_Video;
        Type.subtype = MEDIASUBTYPE_RGB24;
        if (Case->Bits)
            Type.subtype = Case->Bits == 8 ? MEDIASUBTYPE_RGB8 : MEDIASUBTYPE_RGB565;
        Type.bFixedSizeSamples = TRUE;
        Type.lSampleSize = FRAME_SIZE;
        Type.formattype = FORMAT_VideoInfo;
        Type.cbFormat = sizeof(Format.Video) + Case->Colors * sizeof(RGBQUAD);
        Type.pbFormat = (BYTE *)&Format;
        if (Case->Interleave)
        {
            Result = IBaseFilter_QueryInterface(Mux, &IID_IConfigInterleaving, (void **)&Config);
            ok(Result == S_OK, "%s: there is no interleaving interface, %08lx\n", Case->Name, Result);
            if (Result == S_OK)
            {
                Result = IConfigInterleaving_put_Mode(Config, INTERLEAVE_FULL);
                ok(Result == S_OK, "%s: the mode returned %08lx\n", Case->Name, Result);
                Result = IConfigInterleaving_put_Interleaving(Config, &Case->Interleave, &Preroll);
                ok(Result == S_OK, "%s: the interleave returned %08lx\n", Case->Name, Result);
                IConfigInterleaving_Release(Config);
            }
        }
        Result = IPin_ReceiveConnection(Input, &TestOutputPin, &Type);
        ok(Result == S_OK, "%s: the input returned %08lx\n", Case->Name, Result);
        if (Result == S_OK)
        {
            Result = IPin_Connect(Output, FileInput, NULL);
            ok(Result == S_OK, "%s: the output returned %08lx\n", Case->Name, Result);
        }
        for (Run = 0; Result == S_OK && Run < 2; Run++)
        {
            SendFrames(Input, Mux, Writer, Case);
            CheckHeader(Path, Case, &Format);
        }
        IPin_Disconnect(Output);
        IPin_Disconnect(FileInput);
        IPin_Disconnect(Input);
    }
    if (Input)
        IPin_Release(Input);
    if (Output)
        IPin_Release(Output);
    if (FileInput)
        IPin_Release(FileInput);
    IBaseFilter_JoinFilterGraph(Writer, NULL, NULL);
    IBaseFilter_JoinFilterGraph(Mux, NULL, NULL);
    IFileSinkFilter_Release(FileSink);
    IBaseFilter_Release(Writer);
    IBaseFilter_Release(Mux);
    DeleteFileW(Path);
    return TRUE;
}

static void
CheckInterleave(void)
{
    REFERENCE_TIME Interleave = 0, Preroll = 0;
    IConfigInterleaving *Config = NULL;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_AviDest, NULL, CLSCTX_INPROC_SERVER, &IID_IConfigInterleaving, (void **)&Config);
    ok(Result == S_OK, "There is no interleaving interface, %08lx\n", Result);
    if (Result != S_OK)
        return;
    Result = IConfigInterleaving_put_Interleaving(Config, &Interleave, &Preroll);
    ok(Result == E_INVALIDARG, "An interleave of 0 returned %08lx\n", Result);
    Interleave = 10;
    Result = IConfigInterleaving_put_Interleaving(Config, &Interleave, &Preroll);
    ok(Result == S_OK, "An interleave of a microsecond returned %08lx\n", Result);
    Result = IConfigInterleaving_put_Interleaving(Config, &Interleave, NULL);
    ok(Result == E_POINTER, "No preroll returned %08lx\n", Result);
    Result = IConfigInterleaving_put_Interleaving(Config, NULL, &Preroll);
    ok(Result == E_POINTER, "No interleave returned %08lx\n", Result);
    IConfigInterleaving_Release(Config);
}

START_TEST(AviFrameTime)
{
    static const FRAME_CASE Cases[] =
    {
        { "30 frames per second", 333333, 3, { { 0, 333333 }, { 333333, 666666 }, { 666666, 999999 } }, 33333, 3, 333333, 3 },
        { "three lost frames", 333333, 3, { { 0, 333333 }, { 333333, 666666 }, { 1666665, 1999998 } }, 33333, 6, 333333, 6 },
        { "no frame time", 0, 3, { { 0, 400000 }, { 400000, 800000 }, { 800000, 1200000 } }, 40000, 3, 400000, 3 },
        { "no frame time, two lost frames", 0, 2, { { 0, 400000 }, { 1200000, 1600000 } }, 40000, 4, 400000, 4 },
        { "half a microsecond per frame", 5, 2, { { 0, 5 }, { 5, 10 } }, 0, 0, 5, 2 },
        { "a negative interleave", 333333, 3, { { 0, 333333 }, { 333333, 666666 }, { 666666, 999999 } }, 33333, 3,
          333333, 3, -10000000 },
        { "four of 256 colors", 333333, 1, { { 0, 333333 } }, 33333, 1, 333333, 1, 0, 8, BI_RGB, 4, 4 },
        { "256 colors", 333333, 1, { { 0, 333333 } }, 33333, 1, 333333, 1, 0, 8, BI_RGB, 0, 256 },
        { "color masks", 333333, 1, { { 0, 333333 } }, 33333, 1, 333333, 1, 0, 16, BI_BITFIELDS, 0, 3 },
    };
    WCHAR Path[MAX_PATH];
    ULONG Index;

    CoInitialize(NULL);
    GetTempPathW(ARRAYSIZE(Path) - 16, Path);
    lstrcatW(Path, L"frametime.avi");
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        if (!CheckCase(Path, &Cases[Index]))
            break;
    }
    if (Index == ARRAYSIZE(Cases))
        CheckInterleave();
    CoUninitialize();
}
