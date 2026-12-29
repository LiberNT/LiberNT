/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the sink writer by recording a film with sound and reading it back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <stdio.h>
#include <math.h>

#define TEST_WIDTH 320
#define TEST_HEIGHT 240
#define TEST_FRAMES 45
#define TEST_RATE 15
#define TEST_SOUND_RATE 48000
#define TEST_SOUND_SAMPLES (TEST_SOUND_RATE * TEST_FRAMES / TEST_RATE)
#define SECOND 10000000LL

static BYTE
TopLuma(UINT Frame)
{
    return (BYTE)(60 + 3 * Frame);
}

static IMFSample *
CreateSample(const void *Data, DWORD Size, LONGLONG Time, LONGLONG Duration)
{
    IMFMediaBuffer *Buffer;
    IMFSample *Sample;
    BYTE *Bytes;
    HRESULT hr;

    hr = MFCreateMemoryBuffer(Size, &Buffer);
    ok(hr == S_OK, "MFCreateMemoryBuffer returned %#lx\n", hr);
    IMFMediaBuffer_Lock(Buffer, &Bytes, NULL, NULL);
    memcpy(Bytes, Data, Size);
    IMFMediaBuffer_Unlock(Buffer);
    IMFMediaBuffer_SetCurrentLength(Buffer, Size);
    MFCreateSample(&Sample);
    IMFSample_AddBuffer(Sample, Buffer);
    IMFMediaBuffer_Release(Buffer);
    IMFSample_SetSampleTime(Sample, Time);
    IMFSample_SetSampleDuration(Sample, Duration);
    return Sample;
}

static IMFMediaType *
CreateVideoType(const GUID *Subtype)
{
    IMFMediaType *Type;

    MFCreateMediaType(&Type);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Subtype);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, (UINT64)TEST_WIDTH << 32 | TEST_HEIGHT);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, (UINT64)TEST_RATE << 32 | 1);
    IMFMediaType_SetUINT64(Type, &MF_MT_PIXEL_ASPECT_RATIO, (UINT64)1 << 32 | 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (IsEqualGUID(Subtype, &MFVideoFormat_H264))
        IMFMediaType_SetUINT32(Type, &MF_MT_AVG_BITRATE, 1000000);
    if (IsEqualGUID(Subtype, &MFVideoFormat_RGB32))
        IMFMediaType_SetUINT32(Type, &MF_MT_DEFAULT_STRIDE, TEST_WIDTH * 4);
    return Type;
}

static IMFMediaType *
CreateSoundType(const GUID *Subtype)
{
    IMFMediaType *Type;

    MFCreateMediaType(&Type);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Subtype);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, TEST_SOUND_RATE);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    if (IsEqualGUID(Subtype, &MFAudioFormat_PCM))
    {
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, TEST_SOUND_RATE * 4);
    }
    else
    {
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
    }
    return Type;
}

static void
DrawFrame(UINT Frame, BOOL Rgb, BYTE *Out)
{
    UINT x, y;

    for (y = 0; y < TEST_HEIGHT; y++)
    {
        BYTE Value = y < TEST_HEIGHT / 2 ? TopLuma(Frame) : 40;
        for (x = 0; x < TEST_WIDTH * (Rgb ? 4 : 1); x++)
            *Out++ = Value;
    }
    if (!Rgb)
        memset(Out, 128, TEST_WIDTH * TEST_HEIGHT / 2);
}

static BOOL
Record(const WCHAR *Path, const GUID *PictureFormat, BOOL Silent)
{
    static BYTE Picture[TEST_WIDTH * TEST_HEIGHT * 4];
    static SHORT Sound[TEST_SOUND_RATE / TEST_RATE][2];
    BOOL Rgb = IsEqualGUID(PictureFormat, &MFVideoFormat_RGB32);
    IMFSinkWriter *Writer;
    IMFMediaType *Type;
    IMFSample *Sample;
    DWORD Video, Audio;
    HRESULT hr;
    UINT i, n;

    hr = MFCreateSinkWriterFromURL(Path, NULL, NULL, &Writer);
    ok(hr == S_OK, "MFCreateSinkWriterFromURL returned %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    Type = CreateVideoType(&MFVideoFormat_H264);
    hr = IMFSinkWriter_AddStream(Writer, Type, &Video);
    ok(hr == S_OK, "Adding the video stream returned %#lx\n", hr);
    IMFMediaType_Release(Type);
    Type = CreateSoundType(&MFAudioFormat_AAC);
    hr = IMFSinkWriter_AddStream(Writer, Type, &Audio);
    ok(hr == S_OK, "Adding the sound stream returned %#lx\n", hr);
    IMFMediaType_Release(Type);

    Type = CreateVideoType(PictureFormat);
    hr = IMFSinkWriter_SetInputMediaType(Writer, Video, Type, NULL);
    ok(hr == S_OK, "The video input type returned %#lx\n", hr);
    IMFMediaType_Release(Type);
    if (SUCCEEDED(hr))
    {
        Type = CreateSoundType(&MFAudioFormat_PCM);
        hr = IMFSinkWriter_SetInputMediaType(Writer, Audio, Type, NULL);
        ok(hr == S_OK, "The sound input type returned %#lx\n", hr);
        IMFMediaType_Release(Type);
    }
    if (FAILED(hr))
    {
        IMFSinkWriter_Release(Writer);
        return FALSE;
    }

    hr = IMFSinkWriter_Finalize(Writer);
    ok(hr == MF_E_INVALIDREQUEST, "Finalize before BeginWriting returned %#lx\n", hr);
    hr = IMFSinkWriter_BeginWriting(Writer);
    ok(hr == S_OK, "BeginWriting returned %#lx\n", hr);
    for (i = 0; i < TEST_FRAMES; i++)
    {
        DrawFrame(i, Rgb, Picture);
        Sample = CreateSample(Picture, TEST_WIDTH * TEST_HEIGHT * (Rgb ? 8 : 3) / 2, i * SECOND / TEST_RATE, SECOND / TEST_RATE);
        hr = IMFSinkWriter_WriteSample(Writer, Video, Sample);
        ok(hr == S_OK, "Writing picture %u returned %#lx\n", i, hr);
        IMFSample_Release(Sample);
        if (Silent)
            continue;
        for (n = 0; n < TEST_SOUND_RATE / TEST_RATE; n++)
        {
            UINT At = i * (TEST_SOUND_RATE / TEST_RATE) + n;
            Sound[n][0] = Sound[n][1] = (SHORT)(8000 * sin(At * 2 * 3.14159265358979 * 1000 / TEST_SOUND_RATE));
        }
        Sample = CreateSample(Sound, sizeof(Sound), i * SECOND / TEST_RATE, SECOND / TEST_RATE);
        hr = IMFSinkWriter_WriteSample(Writer, Audio, Sample);
        ok(hr == S_OK, "Writing sound %u returned %#lx\n", i, hr);
        IMFSample_Release(Sample);
    }
    hr = IMFSinkWriter_Finalize(Writer);
    if (Silent)
    {
        ok(hr == S_OK, "Finalize without sound returned %#lx\n", hr);
        IMFSinkWriter_Release(Writer);
        return FALSE;
    }
    ok(hr == S_OK, "Finalize returned %#lx\n", hr);
    i = SUCCEEDED(hr);
    hr = IMFSinkWriter_Finalize(Writer);
    ok(hr == MF_E_INVALIDREQUEST, "The second Finalize returned %#lx\n", hr);
    IMFSinkWriter_Release(Writer);
    return i;
}

static void
CheckPicture(IMFSample *Sample, UINT Index, BOOL Rgb, UINT *Wrong)
{
    IMFMediaBuffer *Buffer;
    BYTE *Data;
    DWORD Length;
    int Top, Bottom, WantTop = TopLuma(Index), WantBottom = 40;

    if (Rgb)
    {
        WantTop = 16 + WantTop * 219 / 255;
        WantBottom = 16 + WantBottom * 219 / 255;
    }
    IMFSample_ConvertToContiguousBuffer(Sample, &Buffer);
    IMFMediaBuffer_Lock(Buffer, &Data, NULL, &Length);
    if (Length >= TEST_WIDTH * TEST_HEIGHT * 3 / 2)
    {
        Top = Data[TEST_WIDTH * (TEST_HEIGHT / 4) + TEST_WIDTH / 2];
        Bottom = Data[TEST_WIDTH * (TEST_HEIGHT * 3 / 4) + TEST_WIDTH / 2];
        if (abs(Top - WantTop) > 5 || abs(Bottom - WantBottom) > 5)
        {
            trace("Picture %u has %d and %d, not %d and %d\n", Index, Top, Bottom, WantTop, WantBottom);
            (*Wrong)++;
        }
    }
    else
    {
        (*Wrong)++;
    }
    IMFMediaBuffer_Unlock(Buffer);
    IMFMediaBuffer_Release(Buffer);
}

static void
ReadBack(const WCHAR *Path, BOOL Rgb)
{
    UINT Pictures = 0, Wrong = 0, Late = 0;
    IMFSourceReader *Reader;
    IMFMediaType *Type;
    IMFSample *Sample;
    LONGLONG Time;
    PROPVARIANT Length, Seek;
    ULONGLONG SoundBytes = 0, Energy = 0;
    DWORD Flags, Size, i;
    BYTE *Data;
    IMFMediaBuffer *Buffer;
    HRESULT hr;

    hr = MFCreateSourceReaderFromURL(Path, NULL, &Reader);
    ok(hr == S_OK, "MFCreateSourceReaderFromURL returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMFSourceReader_GetPresentationAttribute(Reader, MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &Length);
    ok(hr == S_OK, "The duration returned %#lx\n", hr);
    ok(Length.uhVal.QuadPart >= TEST_FRAMES * SECOND / TEST_RATE - SECOND / 20 &&
       Length.uhVal.QuadPart <= TEST_FRAMES * SECOND / TEST_RATE + SECOND / 10,
       "The film is %lu ms long\n", (ULONG)(Length.uhVal.QuadPart / 10000));

    MFCreateMediaType(&Type);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFVideoFormat_NV12);
    hr = IMFSourceReader_SetCurrentMediaType(Reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, Type);
    ok(hr == S_OK, "The NV12 output returned %#lx\n", hr);
    IMFMediaType_Release(Type);
    Type = CreateSoundType(&MFAudioFormat_PCM);
    hr = IMFSourceReader_SetCurrentMediaType(Reader, MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, Type);
    ok(hr == S_OK, "The PCM output returned %#lx\n", hr);
    IMFMediaType_Release(Type);

    for (;;)
    {
        hr = IMFSourceReader_ReadSample(Reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL, &Flags, &Time, &Sample);
        if (hr != S_OK || Flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))
            break;
        if (!Sample)
            continue;
        if (Time < Pictures * SECOND / TEST_RATE - 20000 || Time > Pictures * SECOND / TEST_RATE + 20000)
            Late++;
        CheckPicture(Sample, Pictures++, Rgb, &Wrong);
        IMFSample_Release(Sample);
    }
    ok(hr == S_OK, "Reading the pictures returned %#lx\n", hr);
    ok(Pictures == TEST_FRAMES, "%u pictures were read\n", Pictures);
    ok(!Wrong, "%u pictures are wrong\n", Wrong);
    ok(!Late, "%u pictures have the wrong time\n", Late);

    for (;;)
    {
        hr = IMFSourceReader_ReadSample(Reader, MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &Flags, &Time, &Sample);
        if (hr != S_OK || Flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))
            break;
        if (!Sample)
            continue;
        IMFSample_ConvertToContiguousBuffer(Sample, &Buffer);
        IMFMediaBuffer_Lock(Buffer, &Data, NULL, &Size);
        for (i = 0; i < Size / 2; i++)
            Energy += abs(((SHORT *)Data)[i]);
        SoundBytes += Size;
        IMFMediaBuffer_Unlock(Buffer);
        IMFMediaBuffer_Release(Buffer);
        IMFSample_Release(Sample);
    }
    ok(hr == S_OK, "Reading the sound returned %#lx\n", hr);
    ok(SoundBytes / 4 >= TEST_SOUND_SAMPLES - 2048 && SoundBytes / 4 <= TEST_SOUND_SAMPLES + 4096,
       "%lu sound samples were read\n", (ULONG)(SoundBytes / 4));
    ok(SoundBytes && Energy / (SoundBytes / 2) > 4000 && Energy / (SoundBytes / 2) < 6000, "The sound has the wrong level\n");

    PropVariantInit(&Seek);
    Seek.vt = VT_I8;
    Seek.hVal.QuadPart = 0;
    hr = IMFSourceReader_SetCurrentPosition(Reader, &GUID_NULL, &Seek);
    ok(hr == S_OK, "Going back to the start returned %#lx\n", hr);
    do
    {
        Sample = NULL;
        hr = IMFSourceReader_ReadSample(Reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL, &Flags, &Time, &Sample);
    } while (hr == S_OK && !Sample && !(Flags & MF_SOURCE_READERF_ENDOFSTREAM));
    ok(hr == S_OK && Sample && Time <= 20000, "After going back %#lx came with picture %p\n", hr, Sample);
    if (Sample)
        IMFSample_Release(Sample);
    IMFSourceReader_Release(Reader);
}

static HRESULT
ReadPicture(IMFSourceReader *Reader, DWORD *Flags, LONGLONG *Time, IMFSample **Sample)
{
    HRESULT hr;
    UINT Tries;

    for (Tries = 0; Tries < 100; Tries++)
    {
        *Sample = NULL;
        *Flags = 0;
        hr = IMFSourceReader_ReadSample(Reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL, Flags, Time, Sample);
        if (hr != S_OK || *Sample || *Flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))
            break;
    }
    return hr;
}

static void
SeekBack(const WCHAR *Path)
{
    static const UINT Before[] = {1, 7, 20};
    UINT Case, Index, Wrong;
    IMFSourceReader *Reader;
    IMFMediaType *Type;
    IMFSample *Sample;
    PROPVARIANT Seek;
    LONGLONG Time;
    DWORD Flags;
    HRESULT hr;

    hr = MFCreateSourceReaderFromURL(Path, NULL, &Reader);
    ok(hr == S_OK, "MFCreateSourceReaderFromURL returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    IMFSourceReader_SetStreamSelection(Reader, MF_SOURCE_READER_ALL_STREAMS, FALSE);
    IMFSourceReader_SetStreamSelection(Reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
    MFCreateMediaType(&Type);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFVideoFormat_NV12);
    hr = IMFSourceReader_SetCurrentMediaType(Reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, Type);
    ok(hr == S_OK, "The NV12 output returned %#lx\n", hr);
    IMFMediaType_Release(Type);
    PropVariantInit(&Seek);
    Seek.vt = VT_I8;
    for (Case = 0; Case < ARRAYSIZE(Before); Case++)
    {
        Wrong = 0;
        for (Index = 0; Index < Before[Case] + 5; Index++)
        {
            UINT Want = Index < Before[Case] ? Index : Index - Before[Case];
            if (Index == Before[Case])
            {
                hr = IMFSourceReader_SetCurrentPosition(Reader, &GUID_NULL, &Seek);
                ok(hr == S_OK, "Seeking after %u pictures returned %#lx\n", Index, hr);
            }
            hr = ReadPicture(Reader, &Flags, &Time, &Sample);
            ok(hr == S_OK && Sample, "Picture %u returned %#lx, flags %#lx\n", Want, hr, Flags);
            if (!Sample)
                break;
            ok(Time >= Want * SECOND / TEST_RATE - 20000 && Time <= Want * SECOND / TEST_RATE + 20000,
               "Picture %u, %u after the start, is at %lu ms\n", Want, Index, (ULONG)(Time / 10000));
            CheckPicture(Sample, Want, FALSE, &Wrong);
            IMFSample_Release(Sample);
        }
        ok(!Wrong, "%u pictures are wrong around a seek after %u\n", Wrong, Before[Case]);
        hr = IMFSourceReader_SetCurrentPosition(Reader, &GUID_NULL, &Seek);
        ok(hr == S_OK, "Seeking back returned %#lx\n", hr);
    }
    hr = IMFSourceReader_SetCurrentPosition(Reader, &MFVideoFormat_NV12, &Seek);
    ok(hr == MF_E_UNSUPPORTED_TIME_FORMAT, "Seeking in an unknown time format returned %#lx\n", hr);
    IMFSourceReader_Release(Reader);
}

START_TEST(SinkWriter)
{
    static const GUID *const Formats[] = {&MFVideoFormat_NV12, &MFVideoFormat_RGB32};
    WCHAR Path[MAX_PATH], Folder[MAX_PATH];
    HRESULT hr;
    UINT i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok(hr == S_OK, "MFStartup returned %#lx\n", hr);
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    for (i = 0; i < ARRAYSIZE(Formats); i++)
    {
        _snwprintf(Path, ARRAYSIZE(Path), L"%lssink%lu_%u.mp4", Folder, GetCurrentProcessId(), i);
        if (Record(Path, Formats[i], FALSE))
        {
            ReadBack(Path, i == 1);
            if (i == 0)
                SeekBack(Path);
        }
        else
            ok(FALSE, "Film %u was not recorded\n", i);
        DeleteFileW(Path);
    }
    Record(Path, Formats[0], TRUE);
    DeleteFileW(Path);
    MFShutdown();
    CoUninitialize();
}
