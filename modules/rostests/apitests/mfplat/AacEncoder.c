/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the AAC encoder transform as a browser media encoder drives it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <wmcodecdsp.h>
#include <math.h>

static const GUID AacDecoderClsid = {0x32d186a7, 0x218f, 0x4c75, {0x88, 0x76, 0xdd, 0x77, 0x27, 0x3a, 0x89, 0x99}};
static const GUID WaveFormatExFormat = {0x05589f81, 0xc356, 0x11ce, {0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a}};

#define TEST_RATE 48000
#define TEST_CHANNELS 2
#define TEST_BYTES_PER_SECOND 16000
#define TEST_SAMPLES TEST_RATE
#define TEST_AMPLITUDE 8000.0
#define AAC_FRAME_SAMPLES 1024
#define TEST_AAC_FRAMES ((TEST_SAMPLES + AAC_FRAME_SAMPLES - 1) / AAC_FRAME_SAMPLES)
#define MAX_OUTPUT_FRAMES 64

static const BYTE ExpectedUserData[] =
{
    0x00, 0x00, 0x29, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x11, 0x90,
};

typedef struct _ENCODED_FRAME
{
    BYTE *Data;
    DWORD Length;
} ENCODED_FRAME;

static double
ToneValue(UINT Channel, UINT Index)
{
    double Frequency = Channel ? 3000.0 : 1000.0;

    return TEST_AMPLITUDE * sin(2.0 * 3.14159265358979323846 * Frequency * Index / TEST_RATE);
}

static IMFMediaType *
CreateAudioType(const GUID *Subtype, UINT32 BytesPerSecond)
{
    IMFMediaType *Type = NULL;
    HRESULT hr;

    hr = MFCreateMediaType(&Type);
    ok(hr == S_OK, "MFCreateMediaType returned %#lx\n", hr);
    if (FAILED(hr))
        return NULL;
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Subtype);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, TEST_RATE);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, TEST_CHANNELS);
    if (BytesPerSecond)
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, BytesPerSecond);
    return Type;
}

static IMFSample *
CreateSampleWithData(const BYTE *Data, DWORD Length, DWORD MaxLength)
{
    IMFMediaBuffer *Buffer;
    IMFSample *Sample;
    BYTE *Bytes;
    HRESULT hr;

    hr = MFCreateMemoryBuffer(MaxLength, &Buffer);
    ok(hr == S_OK, "MFCreateMemoryBuffer returned %#lx\n", hr);
    if (FAILED(hr))
        return NULL;
    if (Data)
    {
        hr = IMFMediaBuffer_Lock(Buffer, &Bytes, NULL, NULL);
        ok(hr == S_OK, "Lock returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            memcpy(Bytes, Data, Length);
            IMFMediaBuffer_Unlock(Buffer);
        }
        IMFMediaBuffer_SetCurrentLength(Buffer, Length);
    }
    hr = MFCreateSample(&Sample);
    ok(hr == S_OK, "MFCreateSample returned %#lx\n", hr);
    if (SUCCEEDED(hr))
        IMFSample_AddBuffer(Sample, Buffer);
    IMFMediaBuffer_Release(Buffer);
    return SUCCEEDED(hr) ? Sample : NULL;
}

static IMFSample *
CreatePcmInput(void)
{
    SHORT *Pcm;
    IMFSample *Sample;
    UINT Index, Channel;
    DWORD Length = TEST_SAMPLES * TEST_CHANNELS * sizeof(SHORT);

    Pcm = HeapAlloc(GetProcessHeap(), 0, Length);
    if (!Pcm)
        return NULL;
    for (Index = 0; Index < TEST_SAMPLES; Index++)
    {
        for (Channel = 0; Channel < TEST_CHANNELS; Channel++)
            Pcm[Index * TEST_CHANNELS + Channel] = (SHORT)floor(ToneValue(Channel, Index) + 0.5);
    }
    Sample = CreateSampleWithData((const BYTE *)Pcm, Length, Length);
    HeapFree(GetProcessHeap(), 0, Pcm);
    if (Sample)
    {
        IMFSample_SetSampleTime(Sample, 0);
        IMFSample_SetSampleDuration(Sample, 10000000);
    }
    return Sample;
}

static void
CheckUInt32(IMFAttributes *Attributes, REFGUID Key, const char *Name, UINT32 Expected)
{
    UINT32 Value = 0xdeadbeef;
    HRESULT hr;

    hr = IMFAttributes_GetUINT32(Attributes, Key, &Value);
    ok(hr == S_OK, "%s: GetUINT32 returned %#lx\n", Name, hr);
    ok(Value == Expected, "%s: got %u, expected %u\n", Name, Value, Expected);
}

static void
CheckFormatType(IMFAttributes *Attributes)
{
    GUID Value = GUID_NULL;
    HRESULT hr;

    hr = IMFAttributes_GetGUID(Attributes, &MF_MT_AM_FORMAT_TYPE, &Value);
    ok(hr == S_OK, "MF_MT_AM_FORMAT_TYPE: GetGUID returned %#lx\n", hr);
    ok(IsEqualGUID(&Value, &WaveFormatExFormat), "MF_MT_AM_FORMAT_TYPE: got %s\n", wine_dbgstr_guid(&Value));
}

static void
CheckEnumeration(void)
{
    MFT_REGISTER_TYPE_INFO InputInfo = {MFMediaType_Audio, MFAudioFormat_PCM};
    MFT_REGISTER_TYPE_INFO OutputInfo = {MFMediaType_Audio, MFAudioFormat_AAC};
    MFT_REGISTER_TYPE_INFO *InputTypes = NULL, *OutputTypes = NULL;
    UINT32 InputCount = 0, OutputCount = 0;
    WCHAR *Name = NULL;
    HRESULT hr;

    hr = MFTGetInfo(CLSID_AACMFTEncoder, &Name, &InputTypes, &InputCount, &OutputTypes, &OutputCount, NULL);
    ok(hr == S_OK, "MFTGetInfo returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    ok(Name && !wcscmp(Name, L"Microsoft AAC Audio Encoder MFT"), "got name %s\n", wine_dbgstr_w(Name));
    ok(InputCount == 1, "got %u input types\n", InputCount);
    if (InputCount >= 1)
        ok(!memcmp(&InputTypes[0], &InputInfo, sizeof(InputInfo)), "wrong input type\n");
    ok(OutputCount == 1, "got %u output types\n", OutputCount);
    if (OutputCount >= 1)
        ok(!memcmp(&OutputTypes[0], &OutputInfo, sizeof(OutputInfo)), "wrong output type\n");
    CoTaskMemFree(Name);
    CoTaskMemFree(InputTypes);
    CoTaskMemFree(OutputTypes);
}

static IMFTransform *
CreateEncoderByEnumeration(void)
{
    MFT_REGISTER_TYPE_INFO InputInfo = {MFMediaType_Audio, MFAudioFormat_PCM};
    MFT_REGISTER_TYPE_INFO OutputInfo = {MFMediaType_Audio, MFAudioFormat_AAC};
    IMFActivate **Activates = NULL;
    IMFTransform *Transform = NULL;
    UINT32 Count = 0, Index;
    BOOL Found = FALSE;
    GUID Clsid;
    HRESULT hr;

    hr = MFTEnumEx(MFT_CATEGORY_AUDIO_ENCODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER,
                   &InputInfo, &OutputInfo, &Activates, &Count);
    ok(hr == S_OK, "MFTEnumEx returned %#lx\n", hr);
    ok(Count >= 1, "MFTEnumEx found %u AAC encoders\n", Count);
    if (FAILED(hr) || !Count)
        return NULL;

    for (Index = 0; Index < Count; Index++)
    {
        if (SUCCEEDED(IMFActivate_GetGUID(Activates[Index], &MFT_TRANSFORM_CLSID_Attribute, &Clsid)) &&
            IsEqualGUID(&Clsid, &CLSID_AACMFTEncoder))
        {
            Found = TRUE;
        }
    }
    ok(Found, "the Microsoft AAC encoder is not enumerated\n");

    hr = IMFActivate_ActivateObject(Activates[0], &IID_IMFTransform, (void **)&Transform);
    ok(hr == S_OK, "ActivateObject returned %#lx\n", hr);
    ok(Transform != NULL, "ActivateObject returned no transform\n");

    for (Index = 0; Index < Count; Index++)
        IMFActivate_Release(Activates[Index]);
    CoTaskMemFree(Activates);
    return SUCCEEDED(hr) ? Transform : NULL;
}

static void
CheckInputTypeAttributes(IMFMediaType *Type)
{
    UINT32 Count = 0;

    IMFMediaType_GetCount(Type, &Count);
    ok(Count == 13, "input type has %u attributes\n", Count);
    CheckFormatType((IMFAttributes *)Type);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, "input block alignment", TEST_CHANNELS * 2);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, "input bytes per second", TEST_RATE * TEST_CHANNELS * 2);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AVG_BITRATE, "input bitrate", TEST_RATE * TEST_CHANNELS * 16);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_COMPRESSED, "input compressed", 0);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_FIXED_SIZE_SAMPLES, "input fixed size", 1);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_ALL_SAMPLES_INDEPENDENT, "input independent", 1);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AUDIO_PREFER_WAVEFORMATEX, "input prefer waveformatex", 1);
}

static void
CheckOutputTypeAttributes(IMFMediaType *Type)
{
    BYTE UserData[64];
    UINT32 Size = 0, Count = 0;
    HRESULT hr;

    IMFMediaType_GetCount(Type, &Count);
    ok(Count == 15, "output type has %u attributes\n", Count);
    CheckFormatType((IMFAttributes *)Type);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, "output block alignment", 1);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, "output bytes per second", TEST_BYTES_PER_SECOND);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AVG_BITRATE, "output bitrate", TEST_BYTES_PER_SECOND * 8);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_COMPRESSED, "output compressed", 1);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_FIXED_SIZE_SAMPLES, "output fixed size", 0);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AUDIO_PREFER_WAVEFORMATEX, "output prefer waveformatex", 1);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, "output profile", 0x29);
    CheckUInt32((IMFAttributes *)Type, &MF_MT_AAC_PAYLOAD_TYPE, "output payload", 0);
    hr = IMFMediaType_GetBlob(Type, &MF_MT_USER_DATA, UserData, sizeof(UserData), &Size);
    ok(hr == S_OK, "MF_MT_USER_DATA: GetBlob returned %#lx\n", hr);
    ok(Size == sizeof(ExpectedUserData), "MF_MT_USER_DATA: got %u bytes\n", Size);
    if (Size == sizeof(ExpectedUserData))
        ok(!memcmp(UserData, ExpectedUserData, Size), "MF_MT_USER_DATA: unexpected AudioSpecificConfig %02x %02x\n", UserData[12], UserData[13]);
}

static void
CheckCurrentTypes(IMFTransform *Transform, IMFMediaType **OutputType)
{
    IMFMediaType *Type;
    HRESULT hr;

    *OutputType = NULL;

    hr = IMFTransform_GetInputCurrentType(Transform, 0, &Type);
    ok(hr == S_OK, "GetInputCurrentType returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        winetest_push_context("current");
        CheckInputTypeAttributes(Type);
        winetest_pop_context();
        IMFMediaType_Release(Type);
    }

    hr = IMFTransform_GetOutputCurrentType(Transform, 0, &Type);
    ok(hr == S_OK, "GetOutputCurrentType returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    winetest_push_context("current");
    CheckOutputTypeAttributes(Type);
    winetest_pop_context();
    *OutputType = Type;
}

static void
CheckStreamInfo(IMFTransform *Transform, DWORD ExpectedOutputSize)
{
    MFT_INPUT_STREAM_INFO InputInfo;
    MFT_OUTPUT_STREAM_INFO OutputInfo;
    HRESULT hr;

    memset(&InputInfo, 0xcc, sizeof(InputInfo));
    hr = IMFTransform_GetInputStreamInfo(Transform, 0, &InputInfo);
    ok(hr == S_OK, "GetInputStreamInfo returned %#lx\n", hr);
    ok(InputInfo.hnsMaxLatency == 0, "got input latency %I64d\n", InputInfo.hnsMaxLatency);
    ok(InputInfo.dwFlags == 0, "got input flags %#lx\n", InputInfo.dwFlags);
    ok(InputInfo.cbSize == 0, "got input size %lu\n", InputInfo.cbSize);
    ok(InputInfo.cbMaxLookahead == 0, "got input lookahead %lu\n", InputInfo.cbMaxLookahead);
    ok(InputInfo.cbAlignment == 0, "got input alignment %lu\n", InputInfo.cbAlignment);

    memset(&OutputInfo, 0xcc, sizeof(OutputInfo));
    hr = IMFTransform_GetOutputStreamInfo(Transform, 0, &OutputInfo);
    ok(hr == S_OK, "GetOutputStreamInfo returned %#lx\n", hr);
    ok(OutputInfo.dwFlags == 0, "got output flags %#lx\n", OutputInfo.dwFlags);
    ok(OutputInfo.cbSize == ExpectedOutputSize, "got output size %#lx\n", OutputInfo.cbSize);
    ok(OutputInfo.cbAlignment == 0, "got output alignment %lu\n", OutputInfo.cbAlignment);
}

static UINT
Encode(IMFTransform *Transform, ENCODED_FRAME *Frames, DWORD OutputSize)
{
    MFT_OUTPUT_DATA_BUFFER Output;
    IMFMediaBuffer *Buffer;
    IMFSample *Input, *Sample;
    LONGLONG Time, Duration, ExpectedTime;
    UINT32 CleanPoint;
    DWORD Status, Length, Total = 0;
    UINT Count = 0;
    BYTE *Bytes;
    HRESULT hr;

    Input = CreatePcmInput();
    ok(Input != NULL, "no input sample\n");
    if (!Input)
        return 0;
    hr = IMFTransform_ProcessInput(Transform, 0, Input, 0);
    ok(hr == S_OK, "ProcessInput returned %#lx\n", hr);
    hr = IMFTransform_ProcessMessage(Transform, MFT_MESSAGE_COMMAND_DRAIN, 0);
    ok(hr == S_OK, "ProcessMessage(DRAIN) returned %#lx\n", hr);
    hr = IMFTransform_ProcessInput(Transform, 0, Input, 0);
    ok(hr == MF_E_NOTACCEPTING, "ProcessInput while draining returned %#lx\n", hr);
    IMFSample_Release(Input);

    for (;;)
    {
        Sample = CreateSampleWithData(NULL, 0, OutputSize ? OutputSize : 0x600);
        if (!Sample)
            break;
        memset(&Output, 0, sizeof(Output));
        Output.pSample = Sample;
        Status = 0xdeadbeef;
        hr = IMFTransform_ProcessOutput(Transform, 0, 1, &Output, &Status);
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT)
        {
            ok(Status == 0, "got status %#lx with MF_E_TRANSFORM_NEED_MORE_INPUT\n", Status);
            IMFSample_Release(Sample);
            break;
        }
        ok(hr == S_OK, "ProcessOutput %u returned %#lx\n", Count, hr);
        if (FAILED(hr) || Count >= MAX_OUTPUT_FRAMES)
        {
            IMFSample_Release(Sample);
            break;
        }
        ok(Status == 0, "ProcessOutput %u: got status %#lx\n", Count, Status);
        ok(Output.dwStatus == 0, "ProcessOutput %u: got buffer status %#lx\n", Count, Output.dwStatus);

        Time = Duration = -1;
        IMFSample_GetSampleTime(Sample, &Time);
        IMFSample_GetSampleDuration(Sample, &Duration);
        ExpectedTime = (LONGLONG)Count * AAC_FRAME_SAMPLES * 10000000 / TEST_RATE;
        ok(Time >= ExpectedTime - 1 && Time <= ExpectedTime + 1, "frame %u: got time %I64d, expected %I64d\n", Count, Time, ExpectedTime);
        ok(Duration >= 213332 && Duration <= 213334, "frame %u: got duration %I64d\n", Count, Duration);
        CleanPoint = 0;
        IMFSample_GetUINT32(Sample, &MFSampleExtension_CleanPoint, &CleanPoint);
        ok(CleanPoint == 1, "frame %u: got clean point %u\n", Count, CleanPoint);

        Length = 0;
        hr = IMFSample_ConvertToContiguousBuffer(Sample, &Buffer);
        ok(hr == S_OK, "ConvertToContiguousBuffer returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IMFMediaBuffer_Lock(Buffer, &Bytes, NULL, &Length);
            ok(hr == S_OK, "Lock returned %#lx\n", hr);
            if (SUCCEEDED(hr))
            {
                ok(Length > 0 && Length <= OutputSize, "frame %u: got %lu bytes\n", Count, Length);
                if (Length)
                    ok((Bytes[0] >> 5) == 1, "frame %u: first element id %u is not a channel pair\n", Count, Bytes[0] >> 5);
                Frames[Count].Data = HeapAlloc(GetProcessHeap(), 0, Length ? Length : 1);
                if (Frames[Count].Data)
                {
                    memcpy(Frames[Count].Data, Bytes, Length);
                    Frames[Count].Length = Length;
                }
                IMFMediaBuffer_Unlock(Buffer);
            }
            IMFMediaBuffer_Release(Buffer);
        }
        Total += Length;
        IMFSample_Release(Sample);
        Count++;
    }

    ok(Count == TEST_AAC_FRAMES, "got %u frames, expected %u\n", Count, TEST_AAC_FRAMES);
    ok(Total >= TEST_BYTES_PER_SECOND * 3 / 4 && Total <= TEST_BYTES_PER_SECOND * 5 / 4,
       "got %lu bytes for one second at %u bytes per second\n", Total, TEST_BYTES_PER_SECOND);
    trace("%u frames, %lu bytes\n", Count, Total);
    return Count;
}

static void
CheckTone(const SHORT *Pcm, UINT Samples, UINT Channel)
{
    double Frequency = Channel ? 3000.0 : 1000.0;
    double Coefficient = 2.0 * cos(2.0 * 3.14159265358979323846 * Frequency / TEST_RATE);
    double S0, S1 = 0.0, S2 = 0.0, Power, Energy = 0.0, Amplitude;
    UINT Start = 8 * AAC_FRAME_SAMPLES, Count = 30 * AAC_FRAME_SAMPLES, Index;

    ok(Samples >= Start + Count, "decoded only %u samples\n", Samples);
    if (Samples < Start + Count)
        return;
    for (Index = Start; Index < Start + Count; Index++)
    {
        double Value = Pcm[Index * TEST_CHANNELS + Channel];

        S0 = Value + Coefficient * S1 - S2;
        S2 = S1;
        S1 = S0;
        Energy += Value * Value;
    }
    Power = S1 * S1 + S2 * S2 - Coefficient * S1 * S2;
    Amplitude = 2.0 * sqrt(Power) / Count;
    ok(Amplitude > TEST_AMPLITUDE * 0.7 && Amplitude < TEST_AMPLITUDE * 1.4,
       "channel %u: decoded tone amplitude %d, expected about %d\n", Channel, (int)Amplitude, (int)TEST_AMPLITUDE);
    ok(Energy > 0.0 && (2.0 * Power / Count) / Energy > 0.9,
       "channel %u: the tone holds only %d%% of the decoded energy\n", Channel, Energy > 0.0 ? (int)(200.0 * Power / Count / Energy) : 0);
}

static void
CheckDecode(IMFMediaType *EncodedType, const ENCODED_FRAME *Frames, UINT FrameCount)
{
    MFT_OUTPUT_STREAM_INFO OutputInfo;
    MFT_OUTPUT_DATA_BUFFER Output;
    IMFTransform *Decoder = NULL;
    IMFMediaType *PcmType;
    IMFMediaBuffer *Buffer;
    IMFSample *Sample;
    SHORT *Pcm;
    UINT Samples = 0, Index;
    DWORD Status, Length, Capacity = (FrameCount + 2) * AAC_FRAME_SAMPLES * TEST_CHANNELS * sizeof(SHORT);
    BYTE *Bytes;
    HRESULT hr;

    hr = CoCreateInstance(&AacDecoderClsid, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Decoder);
    if (FAILED(hr))
    {
        skip("No AAC decoder (%#lx), the encoded stream is not decoded\n", hr);
        return;
    }

    hr = IMFTransform_SetInputType(Decoder, 0, EncodedType, 0);
    ok(hr == S_OK, "decoder SetInputType returned %#lx\n", hr);
    PcmType = CreateAudioType(&MFAudioFormat_PCM, 0);
    hr = PcmType ? IMFTransform_SetOutputType(Decoder, 0, PcmType, 0) : E_FAIL;
    ok(hr == S_OK, "decoder SetOutputType returned %#lx\n", hr);
    if (PcmType)
        IMFMediaType_Release(PcmType);
    memset(&OutputInfo, 0, sizeof(OutputInfo));
    IMFTransform_GetOutputStreamInfo(Decoder, 0, &OutputInfo);

    Pcm = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Capacity);
    if (FAILED(hr) || !Pcm)
    {
        HeapFree(GetProcessHeap(), 0, Pcm);
        IMFTransform_Release(Decoder);
        return;
    }

    for (Index = 0; Index <= FrameCount; Index++)
    {
        if (Index < FrameCount)
        {
            Sample = CreateSampleWithData(Frames[Index].Data, Frames[Index].Length, Frames[Index].Length);
            if (!Sample)
                break;
            IMFSample_SetSampleTime(Sample, (LONGLONG)Index * AAC_FRAME_SAMPLES * 10000000 / TEST_RATE);
            IMFSample_SetSampleDuration(Sample, (LONGLONG)AAC_FRAME_SAMPLES * 10000000 / TEST_RATE);
            hr = IMFTransform_ProcessInput(Decoder, 0, Sample, 0);
            ok(hr == S_OK, "decoder ProcessInput %u returned %#lx\n", Index, hr);
            IMFSample_Release(Sample);
        }
        else
        {
            IMFTransform_ProcessMessage(Decoder, MFT_MESSAGE_COMMAND_DRAIN, 0);
        }

        for (;;)
        {
            Sample = CreateSampleWithData(NULL, 0, OutputInfo.cbSize ? OutputInfo.cbSize : 0x10000);
            if (!Sample)
                break;
            memset(&Output, 0, sizeof(Output));
            Output.pSample = Sample;
            hr = IMFTransform_ProcessOutput(Decoder, 0, 1, &Output, &Status);
            if (hr == S_OK && SUCCEEDED(IMFSample_ConvertToContiguousBuffer(Sample, &Buffer)))
            {
                if (SUCCEEDED(IMFMediaBuffer_Lock(Buffer, &Bytes, NULL, &Length)))
                {
                    Length = min(Length, Capacity - Samples * TEST_CHANNELS * (DWORD)sizeof(SHORT));
                    memcpy(Pcm + Samples * TEST_CHANNELS, Bytes, Length);
                    Samples += Length / (TEST_CHANNELS * sizeof(SHORT));
                    IMFMediaBuffer_Unlock(Buffer);
                }
                IMFMediaBuffer_Release(Buffer);
            }
            IMFSample_Release(Sample);
            if (hr != S_OK)
                break;
        }
        ok(hr == MF_E_TRANSFORM_NEED_MORE_INPUT, "decoder ProcessOutput after frame %u returned %#lx\n", Index, hr);
    }

    CheckTone(Pcm, Samples, 0);
    CheckTone(Pcm, Samples, 1);
    HeapFree(GetProcessHeap(), 0, Pcm);
    IMFTransform_Release(Decoder);
}

static void
CheckOutputProfiles(UINT32 Rate, UINT32 Channels)
{
    static const UINT32 Profiles[] = {0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33};
    UINT32 Default = Channels == 6 ? 0x2a : 0x29;
    IMFMediaType *Input, *Output;
    IMFTransform *Transform;
    HRESULT hr, Expected;
    UINT i;

    hr = CoCreateInstance(&CLSID_AACMFTEncoder, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Transform);
    ok(hr == S_OK, "Creating the AAC encoder returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    Input = CreateAudioType(&MFAudioFormat_PCM, 0);
    Output = CreateAudioType(&MFAudioFormat_AAC, Channels == 6 ? 72000 : 12000);
    if (!Input || !Output)
        goto Done;
    IMFMediaType_SetUINT32(Input, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Rate);
    IMFMediaType_SetUINT32(Input, &MF_MT_AUDIO_NUM_CHANNELS, Channels);
    IMFMediaType_SetUINT32(Output, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Rate);
    IMFMediaType_SetUINT32(Output, &MF_MT_AUDIO_NUM_CHANNELS, Channels);
    hr = IMFTransform_SetInputType(Transform, 0, Input, 0);
    ok(hr == S_OK, "%u Hz, %u channels: SetInputType returned %#lx\n", Rate, Channels, hr);
    if (FAILED(hr))
        goto Done;

    for (i = 0; i < ARRAYSIZE(Profiles); i++)
    {
        Expected = Profiles[i] == Default || (Channels == 2 && Profiles[i] == 0x2c) ? S_OK : MF_E_INVALIDMEDIATYPE;
        IMFMediaType_SetUINT32(Output, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, Profiles[i]);
        hr = IMFTransform_SetOutputType(Transform, 0, Output, MFT_SET_TYPE_TEST_ONLY);
        ok(hr == Expected, "%u Hz, %u channels, profile %#x: got %#lx, expected %#lx\n", Rate, Channels, Profiles[i], hr, Expected);
    }
    if (Channels == 2)
    {
        IMFMediaType_SetUINT32(Output, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x2c);
        IMFMediaType_SetUINT32(Output, &MF_MT_AAC_PAYLOAD_TYPE, 1);
        hr = IMFTransform_SetOutputType(Transform, 0, Output, MFT_SET_TYPE_TEST_ONLY);
        ok(hr == MF_E_INVALIDMEDIATYPE, "%u Hz ADTS profile 0x2c returned %#lx\n", Rate, hr);
        IMFMediaType_SetUINT32(Output, &MF_MT_AAC_PAYLOAD_TYPE, 0);
        IMFMediaType_SetUINT32(Output, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);
        hr = IMFTransform_SetOutputType(Transform, 0, Output, MFT_SET_TYPE_TEST_ONLY);
        ok(hr == MF_E_INVALIDMEDIATYPE, "%u Hz, 16000 bytes/s, profile 0x2c returned %#lx\n", Rate, hr);
    }

    IMFMediaType_DeleteItem(Output, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION);
    hr = IMFTransform_SetOutputType(Transform, 0, Output, 0);
    ok(hr == S_OK, "%u Hz, %u channels: default profile returned %#lx\n", Rate, Channels, hr);
    if (SUCCEEDED(hr))
        CheckUInt32((IMFAttributes *)Output, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, "default profile", Default);

Done:
    if (Output)
        IMFMediaType_Release(Output);
    if (Input)
        IMFMediaType_Release(Input);
    IMFTransform_Release(Transform);
}

START_TEST(AacEncoder)
{
    ENCODED_FRAME Frames[MAX_OUTPUT_FRAMES + 1];
    MFT_OUTPUT_STREAM_INFO OutputInfo;
    IMFMediaType *InputType, *OutputType, *EncodedType = NULL;
    IMFTransform *Transform;
    UINT FrameCount, Index;
    BOOL Started;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    Started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));

    CheckEnumeration();
    Transform = CreateEncoderByEnumeration();
    if (!Transform)
    {
        if (Started)
            MFShutdown();
        CoUninitialize();
        return;
    }

    for (Index = 0; Index < 2; Index++)
    {
        UINT32 Rate = Index ? 48000 : 44100;

        CheckOutputProfiles(Rate, 1);
        CheckOutputProfiles(Rate, 2);
        CheckOutputProfiles(Rate, 6);
    }

    CheckStreamInfo(Transform, 0);
    hr = IMFTransform_GetOutputCurrentType(Transform, 0, &OutputType);
    ok(hr == MF_E_TRANSFORM_TYPE_NOT_SET, "GetOutputCurrentType before SetOutputType returned %#lx\n", hr);

    InputType = CreateAudioType(&MFAudioFormat_PCM, 0);
    OutputType = CreateAudioType(&MFAudioFormat_AAC, TEST_BYTES_PER_SECOND);
    hr = InputType ? IMFTransform_SetInputType(Transform, 0, InputType, 0) : E_FAIL;
    ok(hr == S_OK, "SetInputType returned %#lx\n", hr);
    hr = OutputType ? IMFTransform_SetOutputType(Transform, 0, OutputType, 0) : E_FAIL;
    ok(hr == S_OK, "SetOutputType returned %#lx\n", hr);
    winetest_push_context("caller");
    if (InputType)
        CheckInputTypeAttributes(InputType);
    if (OutputType)
        CheckOutputTypeAttributes(OutputType);
    winetest_pop_context();
    if (InputType)
        IMFMediaType_Release(InputType);
    if (OutputType)
        IMFMediaType_Release(OutputType);

    CheckCurrentTypes(Transform, &EncodedType);
    memset(&OutputInfo, 0, sizeof(OutputInfo));
    IMFTransform_GetOutputStreamInfo(Transform, 0, &OutputInfo);
    CheckStreamInfo(Transform, 0x600);

    memset(Frames, 0, sizeof(Frames));
    FrameCount = Encode(Transform, Frames, OutputInfo.cbSize);
    if (EncodedType && FrameCount)
        CheckDecode(EncodedType, Frames, FrameCount);

    for (Index = 0; Index < FrameCount; Index++)
        HeapFree(GetProcessHeap(), 0, Frames[Index].Data);
    if (EncodedType)
        IMFMediaType_Release(EncodedType);
    IMFTransform_Release(Transform);
    if (Started)
        MFShutdown();
    CoUninitialize();
}
