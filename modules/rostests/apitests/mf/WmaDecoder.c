/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Windows Media Audio decoder returns the signal that was encoded, on the clock of Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include "WmaDecoder.h"

#define RATE 44100
#define CHANNELS 2
#define MAX_FRAMES 32768

static const CLSID ClsidDecoder = { 0x2eeb4adf, 0x4578, 0x4d10, { 0xbc, 0xa7, 0xbb, 0x95, 0x5f, 0x56, 0x32, 0x0a } };

typedef struct _BLOCK
{
    unsigned int Frames;
    LONGLONG Time;
} BLOCK;

typedef struct _STREAM
{
    const char *Name;
    const unsigned char *Format;
    unsigned int FormatSize;
    const unsigned char *Data;
    unsigned int DataSize;
    BLOCK Blocks[6];
    BLOCK SecondAlone;
    LONGLONG StampedTime;
} STREAM;

static const STREAM Streams[] =
{
    { "version 1", Version1Format, sizeof(Version1Format), Version1Data, sizeof(Version1Data),
      { { 0, 0 }, { 2048, 464399 }, { 2048, 928798 }, { 2048, 1393197 }, { 2048, 1857596 }, { 2048, 2321995 } },
      { 0, 0 }, 91000000 },
    { "version 2", Version2Format, sizeof(Version2Format), Version2Data, sizeof(Version2Data),
      { { 14336, 0 }, { 8704, 3250793 } }, { 6656, 464399 }, 91000000 },
    { "professional", ProfessionalFormat, sizeof(ProfessionalFormat), ProfessionalData, sizeof(ProfessionalData),
      { { 14336, 0 }, { 7714, 3250793 } }, { 5666, 0 }, 90535600 },
};

static float Output[MAX_FRAMES * CHANNELS];

static IMFSample *
CreateSample(const void *Data, DWORD Size)
{
    IMFMediaBuffer *Buffer;
    IMFSample *Sample;
    BYTE *Bytes;

    MFCreateSample(&Sample);
    MFCreateMemoryBuffer(Size, &Buffer);
    if (Data)
    {
        IMFMediaBuffer_Lock(Buffer, &Bytes, NULL, NULL);
        memcpy(Bytes, Data, Size);
        IMFMediaBuffer_Unlock(Buffer);
        IMFMediaBuffer_SetCurrentLength(Buffer, Size);
    }
    IMFSample_AddBuffer(Sample, Buffer);
    IMFMediaBuffer_Release(Buffer);
    return Sample;
}

static IMFTransform *
CreateDecoder(const STREAM *Stream, const GUID *Subtype)
{
    IMFTransform *Decoder = NULL;
    IMFMediaType *Type = NULL;
    BOOL Found = FALSE;
    UINT32 Channels;
    DWORD Index;
    HRESULT hr;
    GUID Value;

    hr = CoCreateInstance(&ClsidDecoder, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Decoder);
    ok(hr == S_OK, "%s: CoCreateInstance returned 0x%lx\n", Stream->Name, hr);
    if (FAILED(hr))
        return NULL;

    MFCreateMediaType(&Type);
    hr = MFInitMediaTypeFromWaveFormatEx(Type, (const WAVEFORMATEX *)Stream->Format, Stream->FormatSize);
    ok(hr == S_OK, "%s: MFInitMediaTypeFromWaveFormatEx returned 0x%lx\n", Stream->Name, hr);
    hr = IMFTransform_SetInputType(Decoder, 0, Type, 0);
    ok(hr == S_OK, "%s: SetInputType returned 0x%lx\n", Stream->Name, hr);
    IMFMediaType_Release(Type);

    for (Index = 0; !Found && IMFTransform_GetOutputAvailableType(Decoder, 0, Index, &Type) == S_OK; Index++)
    {
        Channels = 0;
        IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Value);
        IMFMediaType_GetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, &Channels);
        if (IsEqualGUID(&Value, Subtype) && Channels == ((const WAVEFORMATEX *)Stream->Format)->nChannels)
        {
            Found = TRUE;
            hr = IMFTransform_SetOutputType(Decoder, 0, Type, 0);
            ok(hr == S_OK, "%s: SetOutputType returned 0x%lx\n", Stream->Name, hr);
        }
        IMFMediaType_Release(Type);
    }
    ok(Found, "%s: the output type is not available\n", Stream->Name);
    if (!Found || FAILED(hr))
    {
        IMFTransform_Release(Decoder);
        return NULL;
    }
    return Decoder;
}

static HRESULT
Push(IMFTransform *Decoder, const STREAM *Stream, unsigned int Block, const LONGLONG *Time)
{
    unsigned int Size = ((const WAVEFORMATEX *)Stream->Format)->nBlockAlign;
    IMFSample *Sample = CreateSample(Stream->Data + Block * Size, Size);
    HRESULT hr;

    if (Time)
        IMFSample_SetSampleTime(Sample, *Time);
    hr = IMFTransform_ProcessInput(Decoder, 0, Sample, 0);
    IMFSample_Release(Sample);
    return hr;
}

static unsigned int
Pull(IMFTransform *Decoder, const char *Name, void *Target, unsigned int FrameSize, LONGLONG *Time)
{
    LONGLONG Start, Duration, Expected;
    MFT_OUTPUT_DATA_BUFFER Buffer;
    MFT_OUTPUT_STREAM_INFO Info;
    IMFMediaBuffer *Media;
    unsigned int Frames = 0;
    BOOL Incomplete = FALSE;
    DWORD Status, Length;
    BYTE *Bytes;
    HRESULT hr;

    hr = IMFTransform_GetOutputStreamInfo(Decoder, 0, &Info);
    ok(hr == S_OK, "%s: GetOutputStreamInfo returned 0x%lx\n", Name, hr);
    ok(Info.cbSize == 4096 * FrameSize, "%s: the output size is %lu\n", Name, Info.cbSize);

    for (;;)
    {
        ZeroMemory(&Buffer, sizeof(Buffer));
        Buffer.pSample = CreateSample(NULL, Info.cbSize);
        hr = IMFTransform_ProcessOutput(Decoder, 0, 1, &Buffer, &Status);
        if (hr != S_OK)
        {
            IMFSample_Release(Buffer.pSample);
            break;
        }

        Start = Duration = -1;
        IMFSample_GetSampleTime(Buffer.pSample, &Start);
        IMFSample_GetSampleDuration(Buffer.pSample, &Duration);
        IMFSample_ConvertToContiguousBuffer(Buffer.pSample, &Media);
        IMFMediaBuffer_Lock(Media, &Bytes, NULL, &Length);
        ok(Length && Length % FrameSize == 0, "%s: the length is %lu\n", Name, Length);
        if (!Frames)
            *Time = Start;
        Expected = *Time + (LONGLONG)Frames * 10000000 / RATE;
        ok(Start >= Expected - 1 && Start <= Expected + 1, "%s: the time after %u frames is %I64d, expected %I64d\n",
           Name, Frames, Start, Expected);
        Expected = (LONGLONG)(Length / FrameSize) * 10000000 / RATE;
        ok(Duration >= Expected && Duration <= Expected + 1, "%s: the duration of %lu bytes is %I64d\n",
           Name, Length, Duration);
        if (Target && Frames + Length / FrameSize <= MAX_FRAMES)
            memcpy((BYTE *)Target + Frames * FrameSize, Bytes, Length);
        Frames += Length / FrameSize;
        Incomplete = !!(Buffer.dwStatus & MFT_OUTPUT_DATA_BUFFER_INCOMPLETE);
        IMFMediaBuffer_Unlock(Media);
        IMFMediaBuffer_Release(Media);
        IMFSample_Release(Buffer.pSample);
    }
    ok(hr == MF_E_TRANSFORM_NEED_MORE_INPUT, "%s: ProcessOutput returned 0x%lx\n", Name, hr);
    ok(!Incomplete, "%s: the last output announced more\n", Name);
    return Frames;
}

static double
Signal(unsigned int Frame, unsigned int Channel)
{
    static const double TwoPi = 6.283185307179586;
    double Time = (double)Frame / RATE, Fall = 1.0 - fmod(Time * 4, 1.0);

    return 0.35 * sin(TwoPi * (220 + 110 * Channel) * Time + (Channel ? 200 : 300) * Time * Time) +
           0.3 * Fall * Fall * sin(TwoPi * (1500 + 400 * Channel) * Time);
}

/* The error has to stay 30 dB below the signal */
static void
CheckSignal(const char *Name, const float *Samples, unsigned int Frames)
{
    double Expected, Difference, Power, Error;
    unsigned int Frame, Channel;

    for (Channel = 0; Channel < CHANNELS; Channel++)
    {
        Power = Error = 0;
        for (Frame = 0; Frame < Frames; Frame++)
        {
            Expected = Signal(Frame, Channel);
            Difference = Samples[Frame * CHANNELS + Channel] - Expected;
            Power += Expected * Expected;
            Error += Difference * Difference;
        }
        ok(Power > 0 && Error * 1000 < Power, "%s: channel %u differs from the signal, error %g of %g\n",
           Name, Channel, Error, Power);
    }
}

static void
TestStream(const STREAM *Stream)
{
    unsigned int BlockSize = ((const WAVEFORMATEX *)Stream->Format)->nBlockAlign;
    unsigned int BlockCount = Stream->DataSize / BlockSize, Block, Frames, Total = 0, Pass, Index;
    IMFTransform *Decoder;
    LONGLONG Time;
    char Name[64];
    HRESULT hr;
    INT16 *Pcm;

    Decoder = CreateDecoder(Stream, &MFAudioFormat_Float);
    if (!Decoder)
        return;

    for (Pass = 0; Pass < 3; Pass++)
    {
        Total = 0;
        ZeroMemory(Output, sizeof(Output));
        for (Block = 0; Block < BlockCount; Block++)
        {
            sprintf(Name, "%s, pass %u, block %u", Stream->Name, Pass, Block);
            hr = Push(Decoder, Stream, Block, NULL);
            ok(hr == S_OK, "%s: ProcessInput returned 0x%lx\n", Name, hr);
            Time = 0;
            Frames = Pull(Decoder, Name, Output + Total * CHANNELS, CHANNELS * sizeof(float), &Time);
            ok(Frames == Stream->Blocks[Block].Frames, "%s: %u frames, expected %u\n",
               Name, Frames, Stream->Blocks[Block].Frames);
            ok(Time == Stream->Blocks[Block].Time, "%s: the time is %I64d, expected %I64d\n",
               Name, Time, Stream->Blocks[Block].Time);
            Total += Frames;
        }
        CheckSignal(Name, Output, min(Total, 20000));
        if (Pass == 1)
        {
            hr = IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_COMMAND_FLUSH, 0);
            ok(hr == S_OK, "%s: the flush returned 0x%lx\n", Name, hr);
        }
        else
        {
            hr = IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
            ok(hr == S_OK, "%s: the end of the stream returned 0x%lx\n", Name, hr);
            hr = IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_COMMAND_DRAIN, 0);
            ok(hr == S_OK, "%s: the drain returned 0x%lx\n", Name, hr);
            Frames = Pull(Decoder, Name, NULL, CHANNELS * sizeof(float), &Time);
            ok(!Frames, "%s: the drain returned %u frames\n", Name, Frames);
        }
    }

    if (Stream->SecondAlone.Frames)
    {
        sprintf(Name, "%s, second block alone", Stream->Name);
        hr = Push(Decoder, Stream, 1, NULL);
        ok(hr == S_OK, "%s: ProcessInput returned 0x%lx\n", Name, hr);
        Frames = Pull(Decoder, Name, NULL, CHANNELS * sizeof(float), &Time);
        ok(Frames == Stream->SecondAlone.Frames, "%s: %u frames\n", Name, Frames);
        ok(Time == Stream->SecondAlone.Time, "%s: the time is %I64d\n", Name, Time);
        hr = IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_COMMAND_DRAIN, 0);
        ok(hr == S_OK, "%s: the drain returned 0x%lx\n", Name, hr);

        hr = Push(Decoder, Stream, 0, NULL);
        ok(hr == MF_E_NOTACCEPTING, "%s: ProcessInput after the drain returned 0x%lx\n", Name, hr);
        Frames = Pull(Decoder, Name, NULL, CHANNELS * sizeof(float), &Time);
        ok(!Frames, "%s: the drain returned %u frames\n", Name, Frames);
    }

    sprintf(Name, "%s, with times", Stream->Name);
    Time = 70000000;
    hr = Push(Decoder, Stream, 0, &Time);
    ok(hr == S_OK, "%s: ProcessInput returned 0x%lx\n", Name, hr);
    Pull(Decoder, Name, NULL, CHANNELS * sizeof(float), &Time);
    Time = 91000000;
    hr = Push(Decoder, Stream, 1, &Time);
    ok(hr == S_OK, "%s: ProcessInput returned 0x%lx\n", Name, hr);
    Pull(Decoder, Name, NULL, CHANNELS * sizeof(float), &Time);
    ok(Time == Stream->StampedTime, "%s: the time is %I64d, expected %I64d\n", Name, Time, Stream->StampedTime);
    IMFTransform_Release(Decoder);

    Decoder = CreateDecoder(Stream, &MFAudioFormat_PCM);
    if (!Decoder)
        return;
    Pcm = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, MAX_FRAMES * CHANNELS * sizeof(*Pcm));
    sprintf(Name, "%s, 16 bits", Stream->Name);
    for (Block = 0, Total = 0; Block < BlockCount; Block++)
    {
        hr = Push(Decoder, Stream, Block, NULL);
        ok(hr == S_OK, "%s: ProcessInput returned 0x%lx\n", Name, hr);
        Total += Pull(Decoder, Name, Pcm + Total * CHANNELS, CHANNELS * sizeof(*Pcm), &Time);
    }
    for (Index = 0; Index < Total * CHANNELS; Index++)
    {
        if (fabs(Output[Index] * 32768 - Pcm[Index]) > 0.75)
            break;
    }
    ok(Index == Total * CHANNELS, "%s: sample %u is %d, expected %f\n",
       Name, Index, Pcm[Index], Output[Index] * 32768);
    HeapFree(GetProcessHeap(), 0, Pcm);
    IMFTransform_Release(Decoder);
}

static void
TestStates(const STREAM *Stream)
{
    MFT_OUTPUT_DATA_BUFFER Buffer;
    IMFTransform *Decoder;
    IMFMediaType *Type;
    unsigned int Frames;
    DWORD Flags, Status;
    LONGLONG Time;
    HRESULT hr;
    GUID Value;

    Decoder = CreateDecoder(Stream, &MFAudioFormat_Float);
    if (!Decoder)
        return;

    hr = IMFTransform_GetInputCurrentType(Decoder, 0, &Type);
    ok(hr == S_OK, "GetInputCurrentType returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Value);
        ok(Value.Data1 == ((const WAVEFORMATEX *)Stream->Format)->wFormatTag, "The input type is 0x%lx\n", Value.Data1);
        IMFMediaType_Release(Type);
    }
    hr = IMFTransform_GetOutputCurrentType(Decoder, 0, &Type);
    ok(hr == S_OK, "GetOutputCurrentType returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Value);
        ok(IsEqualGUID(&Value, &MFAudioFormat_Float), "The output type is 0x%lx\n", Value.Data1);
        IMFMediaType_Release(Type);
    }

    Flags = 99;
    hr = IMFTransform_GetInputStatus(Decoder, 0, &Flags);
    ok(hr == S_OK && Flags == MFT_INPUT_STATUS_ACCEPT_DATA, "GetInputStatus returned 0x%lx, flags %lu\n", hr, Flags);
    hr = Push(Decoder, Stream, 0, NULL);
    ok(hr == S_OK, "ProcessInput returned 0x%lx\n", hr);
    Flags = 99;
    hr = IMFTransform_GetInputStatus(Decoder, 0, &Flags);
    ok(hr == S_OK && !Flags, "GetInputStatus returned 0x%lx, flags %lu\n", hr, Flags);
    hr = Push(Decoder, Stream, 1, NULL);
    ok(hr == MF_E_NOTACCEPTING, "The second ProcessInput returned 0x%lx\n", hr);

    ZeroMemory(&Buffer, sizeof(Buffer));
    Buffer.pSample = CreateSample(NULL, 4096 * CHANNELS * sizeof(float) - 1);
    hr = IMFTransform_ProcessOutput(Decoder, 0, 1, &Buffer, &Status);
    ok(hr == MF_E_BUFFERTOOSMALL, "ProcessOutput into a small buffer returned 0x%lx\n", hr);
    IMFSample_Release(Buffer.pSample);

    hr = IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_COMMAND_DRAIN, 0);
    ok(hr == S_OK, "The drain returned 0x%lx\n", hr);
    Frames = Pull(Decoder, "after the drain", NULL, CHANNELS * sizeof(float), &Time);
    ok(Frames == Stream->Blocks[0].Frames, "%u frames after the drain\n", Frames);
    hr = Push(Decoder, Stream, 0, NULL);
    ok(hr == S_OK, "ProcessInput returned 0x%lx\n", hr);
    hr = IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_COMMAND_FLUSH, 0);
    ok(hr == S_OK, "The flush returned 0x%lx\n", hr);
    Frames = Pull(Decoder, "after the flush", NULL, CHANNELS * sizeof(float), &Time);
    ok(!Frames, "%u frames after the flush\n", Frames);
    IMFTransform_Release(Decoder);
}

/* The time of a block belongs to the first frame that starts in it */
static void
TestSharedFrames(void)
{
    static const STREAM Stream = { "shared frames", SharedFramesFormat, sizeof(SharedFramesFormat),
                                   SharedFramesData, sizeof(SharedFramesData) };
    static const struct
    {
        LONGLONG Stamp;
        unsigned int Frames, Change;
        LONGLONG Before, After;
    } Blocks[] =
    {
        { 70000000, 5376, 0, 0, 70000000 },
        { 91000000, 6144, 1792, 72438095, 91464399 },
        { 92000000, 5888, 1792, 93438095, 92464399 },
        { 93000000, 5376, 2048, 94321995, 93464399 },
    };
    unsigned int Rate = ((const WAVEFORMATEX *)SharedFramesFormat)->nSamplesPerSec, Block, Frames;
    MFT_OUTPUT_DATA_BUFFER Buffer;
    MFT_OUTPUT_STREAM_INFO Info;
    LONGLONG Time, Expected;
    IMFTransform *Decoder;
    DWORD Status, Length;
    HRESULT hr;

    Decoder = CreateDecoder(&Stream, &MFAudioFormat_Float);
    if (!Decoder)
        return;
    hr = IMFTransform_GetOutputStreamInfo(Decoder, 0, &Info);
    ok(hr == S_OK && Info.cbSize == 2048 * sizeof(float), "The output size is %lu\n", Info.cbSize);

    for (Block = 0; Block < ARRAYSIZE(Blocks); Block++)
    {
        hr = Push(Decoder, &Stream, Block, &Blocks[Block].Stamp);
        ok(hr == S_OK, "Block %u: ProcessInput returned 0x%lx\n", Block, hr);
        for (Frames = 0;; Frames += Length / sizeof(float))
        {
            ZeroMemory(&Buffer, sizeof(Buffer));
            Buffer.pSample = CreateSample(NULL, Info.cbSize);
            hr = IMFTransform_ProcessOutput(Decoder, 0, 1, &Buffer, &Status);
            Time = -1;
            Length = 0;
            IMFSample_GetSampleTime(Buffer.pSample, &Time);
            IMFSample_GetTotalLength(Buffer.pSample, &Length);
            IMFSample_Release(Buffer.pSample);
            if (hr != S_OK)
                break;
            if (Frames < Blocks[Block].Change)
                Expected = Blocks[Block].Before + (LONGLONG)Frames * 10000000 / Rate;
            else
                Expected = Blocks[Block].After + (LONGLONG)(Frames - Blocks[Block].Change) * 10000000 / Rate;
            ok(Time >= Expected - 1 && Time <= Expected + 1, "Block %u: the time after %u frames is %I64d, expected %I64d\n",
               Block, Frames, Time, Expected);
            ok(Frames >= Blocks[Block].Change || Frames + Length / sizeof(float) <= Blocks[Block].Change,
               "Block %u: the output after %u frames has %lu bytes\n", Block, Frames, Length);
        }
        ok(hr == MF_E_TRANSFORM_NEED_MORE_INPUT, "Block %u: ProcessOutput returned 0x%lx\n", Block, hr);
        ok(Frames == Blocks[Block].Frames, "Block %u: %u frames, expected %u\n", Block, Frames, Blocks[Block].Frames);
    }
    IMFTransform_Release(Decoder);
}

START_TEST(WmaDecoder)
{
    unsigned int Index;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, 0);
    for (Index = 0; Index < ARRAYSIZE(Streams); Index++)
        TestStream(&Streams[Index]);
    TestSharedFrames();
    TestStates(&Streams[1]);
    TestStates(&Streams[2]);
    MFShutdown();
    CoUninitialize();
}
