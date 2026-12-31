/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the H.264 encoder transform by decoding what it encodes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <codecapi.h>
#include <icodecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <wmcodecdsp.h>

#define TEST_WIDTH 322
#define TEST_HEIGHT 246
#define TEST_FRAMES 40
#define TEST_DURATION 333333
#define TEST_BIT_RATE 2000000
#define FRAME_BYTES (TEST_WIDTH * TEST_HEIGHT * 3 / 2)
#define MAX_MEAN_ERROR 6

static BYTE Source[TEST_FRAMES][FRAME_BYTES];

static void
DrawFrame(UINT Index, BYTE *Out)
{
    UINT x, y, Left = 16 + Index * 5, Top = 10 + Index * 3;

    for (y = 0; y < TEST_HEIGHT; y++)
    {
        for (x = 0; x < TEST_WIDTH; x++)
        {
            BYTE Value = (BYTE)(40 + (x * 100 / TEST_WIDTH) + (y * 60 / TEST_HEIGHT));
            if (x >= Left && x < Left + 80 && y >= Top && y < Top + 60)
                Value = ((x - Left) / 8 + (y - Top) / 8) & 1 ? 220 : 30;
            *Out++ = Value;
        }
    }
    for (y = 0; y < TEST_HEIGHT / 2; y++)
    {
        for (x = 0; x < TEST_WIDTH / 2; x++)
        {
            *Out++ = (BYTE)(80 + x * 90 / TEST_WIDTH);
            *Out++ = (BYTE)(180 - y * 90 / TEST_HEIGHT);
        }
    }
}

static IMFMediaType *
CreateVideoType(const GUID *Subtype)
{
    IMFMediaType *Type;
    HRESULT hr = MFCreateMediaType(&Type);

    ok(hr == S_OK, "MFCreateMediaType returned %#lx\n", hr);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Subtype);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, (UINT64)TEST_WIDTH << 32 | TEST_HEIGHT);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, (UINT64)30 << 32 | 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (IsEqualGUID(Subtype, &MFVideoFormat_H264))
        IMFMediaType_SetUINT32(Type, &MF_MT_AVG_BITRATE, TEST_BIT_RATE);
    return Type;
}

static IMFSample *
CreateSample(const BYTE *Data, DWORD Size, LONGLONG Time)
{
    IMFMediaBuffer *Buffer;
    IMFSample *Sample;
    BYTE *Bytes;
    HRESULT hr;

    hr = MFCreateMemoryBuffer(Size, &Buffer);
    ok(hr == S_OK, "MFCreateMemoryBuffer returned %#lx\n", hr);
    if (Data)
    {
        IMFMediaBuffer_Lock(Buffer, &Bytes, NULL, NULL);
        memcpy(Bytes, Data, Size);
        IMFMediaBuffer_Unlock(Buffer);
        IMFMediaBuffer_SetCurrentLength(Buffer, Size);
    }
    hr = MFCreateSample(&Sample);
    ok(hr == S_OK, "MFCreateSample returned %#lx\n", hr);
    IMFSample_AddBuffer(Sample, Buffer);
    IMFMediaBuffer_Release(Buffer);
    IMFSample_SetSampleTime(Sample, Time);
    IMFSample_SetSampleDuration(Sample, TEST_DURATION);
    return Sample;
}

static HRESULT
GetOutput(IMFTransform *Transform, IMFSample **Sample)
{
    MFT_OUTPUT_DATA_BUFFER Output = {0};
    MFT_OUTPUT_STREAM_INFO Info;
    DWORD Status;
    HRESULT hr;

    *Sample = NULL;
    IMFTransform_GetOutputStreamInfo(Transform, 0, &Info);
    if (!(Info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES))
        Output.pSample = CreateSample(NULL, Info.cbSize, 0);
    hr = IMFTransform_ProcessOutput(Transform, 0, 1, &Output, &Status);
    if (Output.pEvents)
        IMFCollection_Release(Output.pEvents);
    if (hr == S_OK)
        *Sample = Output.pSample;
    else if (Output.pSample)
        IMFSample_Release(Output.pSample);
    return hr;
}

static IMFTransform *
CreateEncoder(void)
{
    IMFMediaType *Type;
    IMFTransform *Encoder;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MSH264EncoderMFT, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Encoder);
    ok(hr == S_OK, "Creating the encoder returned %#lx\n", hr);
    if (FAILED(hr))
        return NULL;

    Type = CreateVideoType(&MFVideoFormat_NV12);
    hr = IMFTransform_SetInputType(Encoder, 0, Type, 0);
    ok(hr == MF_E_TRANSFORM_TYPE_NOT_SET, "SetInputType before the output type returned %#lx\n", hr);
    IMFMediaType_Release(Type);

    Type = CreateVideoType(&MFVideoFormat_H264);
    hr = IMFTransform_SetOutputType(Encoder, 0, Type, 0);
    ok(hr == S_OK, "SetOutputType returned %#lx\n", hr);
    IMFMediaType_Release(Type);

    Type = CreateVideoType(&MFVideoFormat_NV12);
    hr = IMFTransform_SetInputType(Encoder, 0, Type, 0);
    ok(hr == S_OK, "SetInputType returned %#lx\n", hr);
    IMFMediaType_Release(Type);
    IMFTransform_ProcessMessage(Encoder, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    return Encoder;
}

static HRESULT
SetDecoderOutput(IMFTransform *Decoder)
{
    IMFMediaType *Type;
    GUID Subtype;
    HRESULT hr;
    DWORD i;

    for (i = 0; SUCCEEDED(hr = IMFTransform_GetOutputAvailableType(Decoder, 0, i, &Type)); i++)
    {
        IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Subtype);
        if (IsEqualGUID(&Subtype, &MFVideoFormat_NV12))
        {
            hr = IMFTransform_SetOutputType(Decoder, 0, Type, 0);
            IMFMediaType_Release(Type);
            break;
        }
        IMFMediaType_Release(Type);
    }
    return hr;
}

static UINT
MeanError(IMFTransform *Decoder, IMFSample *Sample, const BYTE *Expected)
{
    IMFMediaBuffer *Buffer;
    IMFMediaType *Type;
    UINT64 Size = 0, Sum = 0;
    UINT Width, Height, x, y;
    BYTE *Data;
    DWORD Length;

    IMFTransform_GetOutputCurrentType(Decoder, 0, &Type);
    IMFMediaType_GetUINT64(Type, &MF_MT_FRAME_SIZE, &Size);
    IMFMediaType_Release(Type);
    Width = (UINT)(Size >> 32);
    Height = (UINT)Size;
    if (Width < TEST_WIDTH || Height < TEST_HEIGHT)
        return ~0u;
    IMFSample_ConvertToContiguousBuffer(Sample, &Buffer);
    IMFMediaBuffer_Lock(Buffer, &Data, NULL, &Length);
    if (Length < Width * Height * 3 / 2)
    {
        Sum = ~0ull;
    }
    else
    {
        for (y = 0; y < TEST_HEIGHT; y++)
            for (x = 0; x < TEST_WIDTH; x++)
                Sum += abs(Data[y * Width + x] - Expected[y * TEST_WIDTH + x]);
        for (y = 0; y < TEST_HEIGHT / 2; y++)
            for (x = 0; x < TEST_WIDTH; x++)
                Sum += abs(Data[(Height + y) * Width + x] - Expected[(TEST_HEIGHT + y) * TEST_WIDTH + x]);
        Sum /= FRAME_BYTES;
    }
    IMFMediaBuffer_Unlock(Buffer);
    IMFMediaBuffer_Release(Buffer);
    return (UINT)Sum;
}

static void
DrainDecoder(IMFTransform *Decoder, UINT *Decoded, UINT *Wrong)
{
    IMFSample *Sample;
    UINT Error;
    HRESULT hr;

    while ((hr = GetOutput(Decoder, &Sample)) == S_OK || hr == MF_E_TRANSFORM_STREAM_CHANGE)
    {
        if (hr != S_OK)
        {
            hr = SetDecoderOutput(Decoder);
            ok(hr == S_OK, "The decoder output type returned %#lx\n", hr);
            if (hr != S_OK)
                break;
            continue;
        }
        Error = *Decoded < TEST_FRAMES ? MeanError(Decoder, Sample, Source[*Decoded]) : ~0u;
        if (Error > MAX_MEAN_ERROR)
        {
            trace("Decoded picture %u differs by %u per byte\n", *Decoded, Error);
            (*Wrong)++;
        }
        (*Decoded)++;
        IMFSample_Release(Sample);
    }
}

static void
Test_Enumeration(void)
{
    MFT_REGISTER_TYPE_INFO Input = {MFMediaType_Video, MFVideoFormat_NV12}, Output = {MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate **Activates = NULL;
    UINT32 Count = 0, i;
    BOOL Found = FALSE;
    HRESULT hr;
    GUID Clsid;

    hr = MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_SYNCMFT, &Input, &Output, &Activates, &Count);
    ok(hr == S_OK, "MFTEnumEx returned %#lx\n", hr);
    for (i = 0; i < Count; i++)
    {
        if (SUCCEEDED(IMFActivate_GetGUID(Activates[i], &MFT_TRANSFORM_CLSID_Attribute, &Clsid)) &&
            IsEqualGUID(&Clsid, &CLSID_MSH264EncoderMFT))
            Found = TRUE;
        IMFActivate_Release(Activates[i]);
    }
    CoTaskMemFree(Activates);
    ok(Found, "The encoder is not among the %u registered ones\n", Count);
}

static void
Test_RoundTrip(void)
{
    IMFTransform *Encoder = CreateEncoder(), *Decoder = NULL;
    UINT Encoded = 0, Decoded = 0, Wrong = 0, i;
    BYTE Seen[TEST_FRAMES + 1] = {0};
    LONGLONG Time;
    ULONG Bytes = 0;
    IMFMediaType *Type;
    IMFSample *Sample;
    UINT Misplaced = 0;
    UINT32 Key, Size;
    HRESULT hr;

    if (!Encoder)
        return;
    hr = IMFTransform_GetOutputCurrentType(Encoder, 0, &Type);
    ok(hr == S_OK, "GetOutputCurrentType returned %#lx\n", hr);
    hr = IMFMediaType_GetBlobSize(Type, &MF_MT_MPEG_SEQUENCE_HEADER, &Size);
    ok(hr == S_OK && Size > 16, "The sequence header returned %#lx with %u bytes\n", hr, Size);
    IMFMediaType_Release(Type);

    hr = CoCreateInstance(&CLSID_MSH264DecoderMFT, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Decoder);
    ok(hr == S_OK, "Creating the decoder returned %#lx\n", hr);
    Type = CreateVideoType(&MFVideoFormat_H264);
    hr = Decoder ? IMFTransform_SetInputType(Decoder, 0, Type, 0) : hr;
    IMFMediaType_Release(Type);
    if (SUCCEEDED(hr))
        hr = SetDecoderOutput(Decoder);
    ok(hr == S_OK, "Preparing the decoder returned %#lx\n", hr);
    if (FAILED(hr))
    {
        IMFTransform_Release(Encoder);
        return;
    }

    for (i = 0; i <= TEST_FRAMES; i++)
    {
        if (i == TEST_FRAMES)
        {
            IMFTransform_ProcessMessage(Encoder, MFT_MESSAGE_COMMAND_DRAIN, 0);
        }
        else
        {
            Sample = CreateSample(Source[i], FRAME_BYTES, (LONGLONG)i * TEST_DURATION);
            hr = IMFTransform_ProcessInput(Encoder, 0, Sample, 0);
            ok(hr == S_OK, "ProcessInput %u returned %#lx\n", i, hr);
            IMFSample_Release(Sample);
        }
        while ((hr = GetOutput(Encoder, &Sample)) == S_OK)
        {
            DWORD Length = 0;
            Key = 0;
            IMFSample_GetSampleTime(Sample, &Time);
            IMFSample_GetTotalLength(Sample, &Length);
            IMFSample_GetUINT32(Sample, &MFSampleExtension_CleanPoint, &Key);
            if (!Encoded)
                ok(Key == 1, "The first picture is not a key picture\n");
            if (Time < 0 || Time % TEST_DURATION || Time / TEST_DURATION > TEST_FRAMES || Seen[Time / TEST_DURATION]++)
                Misplaced++;
            Bytes += Length;
            Encoded++;
            hr = IMFTransform_ProcessInput(Decoder, 0, Sample, 0);
            if (hr == MF_E_NOTACCEPTING)
            {
                DrainDecoder(Decoder, &Decoded, &Wrong);
                hr = IMFTransform_ProcessInput(Decoder, 0, Sample, 0);
            }
            ok(hr == S_OK, "The decoder input returned %#lx\n", hr);
            IMFSample_Release(Sample);
            DrainDecoder(Decoder, &Decoded, &Wrong);
        }
        ok(hr == MF_E_TRANSFORM_NEED_MORE_INPUT, "ProcessOutput returned %#lx\n", hr);
    }
    IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_COMMAND_DRAIN, 0);
    DrainDecoder(Decoder, &Decoded, &Wrong);

    ok(Encoded == TEST_FRAMES, "%u pictures were encoded\n", Encoded);
    ok(!Misplaced, "%u pictures have a time that is off the grid or used twice\n", Misplaced);
    ok(Bytes < TEST_FRAMES * FRAME_BYTES / 10, "%lu bytes are not compressed\n", Bytes);
    ok(Decoded == TEST_FRAMES, "%u pictures were decoded\n", Decoded);
    ok(Wrong == 0, "%u decoded pictures are wrong\n", Wrong);
    IMFTransform_Release(Decoder);
    IMFTransform_Release(Encoder);
}

static void
Test_LowLatency(void)
{
    IMFTransform *Encoder;
    ICodecAPI *Codec;
    IMFMediaType *Type;
    IMFSample *Sample;
    VARIANT Value;
    UINT32 Key;
    HRESULT hr;
    UINT i;

    hr = CoCreateInstance(&CLSID_MSH264EncoderMFT, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Encoder);
    ok(hr == S_OK, "Creating the encoder returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMFTransform_QueryInterface(Encoder, &IID_ICodecAPI, (void **)&Codec);
    ok(hr == S_OK, "ICodecAPI returned %#lx\n", hr);
    if (FAILED(hr))
    {
        IMFTransform_Release(Encoder);
        return;
    }
    V_VT(&Value) = VT_BOOL;
    V_BOOL(&Value) = VARIANT_TRUE;
    hr = ICodecAPI_SetValue(Codec, &CODECAPI_AVLowLatencyMode, &Value);
    ok(hr == S_OK, "The low latency mode returned %#lx\n", hr);
    Type = CreateVideoType(&MFVideoFormat_H264);
    hr = IMFTransform_SetOutputType(Encoder, 0, Type, 0);
    ok(hr == S_OK, "SetOutputType returned %#lx\n", hr);
    IMFMediaType_Release(Type);
    Type = CreateVideoType(&MFVideoFormat_NV12);
    hr = IMFTransform_SetInputType(Encoder, 0, Type, 0);
    ok(hr == S_OK, "SetInputType returned %#lx\n", hr);
    IMFMediaType_Release(Type);

    for (i = 0; i < 6; i++)
    {
        if (i == 4)
        {
            V_VT(&Value) = VT_UI4;
            V_UI4(&Value) = 1;
            hr = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncVideoForceKeyFrame, &Value);
            ok(hr == S_OK, "Asking for a key picture returned %#lx\n", hr);
        }
        Sample = CreateSample(Source[i], FRAME_BYTES, (LONGLONG)i * TEST_DURATION);
        hr = IMFTransform_ProcessInput(Encoder, 0, Sample, 0);
        ok(hr == S_OK, "ProcessInput %u returned %#lx\n", i, hr);
        IMFSample_Release(Sample);
        hr = GetOutput(Encoder, &Sample);
        ok(hr == S_OK, "ProcessOutput %u returned %#lx\n", i, hr);
        if (FAILED(hr))
            break;
        Key = 0;
        IMFSample_GetUINT32(Sample, &MFSampleExtension_CleanPoint, &Key);
        ok(Key == (i == 0 || i == 4), "Picture %u has key state %u\n", i, Key);
        IMFSample_Release(Sample);
    }
    ICodecAPI_Release(Codec);
    IMFTransform_Release(Encoder);
}

START_TEST(H264Encoder)
{
    HRESULT hr;
    UINT i;

    for (i = 0; i < TEST_FRAMES; i++)
        DrawFrame(i, Source[i]);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok(hr == S_OK, "MFStartup returned %#lx\n", hr);
    Test_Enumeration();
    Test_RoundTrip();
    Test_LowLatency();
    MFShutdown();
    CoUninitialize();
}
