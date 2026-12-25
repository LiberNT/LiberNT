/*
 * PROJECT:     LiberNT Media Foundation AAC encoder
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IMFTransform of the Microsoft AAC Audio Encoder MFT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include "mfaacenc_private.h"

#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <mmreg.h>
#include <string.h>

#define NDEBUG
#include <debug.h>

#define AAC_HNS_PER_SECOND 10000000
#define AAC_INPUT_ATTRIBUTES 13
#define AAC_OUTPUT_ATTRIBUTES 15

static const GUID AacFormatWaveFormatEx = {0x05589f81, 0xc356, 0x11ce, {0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a}};
static const UINT32 AacSampleRates[] = {44100, 48000};
static const UINT32 AacChannelCounts[] = {1, 2, 6};
static const UINT32 AacBytesPerSecond[] = {12000, 16000, 20000, 24000};

typedef struct _AAC_STREAM_FORMAT
{
    UINT32 SampleRate;
    UINT32 Channels;
    UINT32 BytesPerSecond;
    UINT32 PayloadType;
    UINT32 Profile;
} AAC_STREAM_FORMAT;

typedef struct _AAC_TRANSFORM
{
    IMFTransform IMFTransform_iface;
    LONG RefCount;
    CRITICAL_SECTION Lock;
    IMFMediaType *InputType;
    IMFMediaType *OutputType;
    AAC_STREAM_FORMAT Input;
    AAC_STREAM_FORMAT Output;
    BOOL EncoderReady;
    BOOL Draining;
    BOOL TimeValid;
    LONGLONG BaseTime;
    ULONGLONG SamplesEmitted;
    SHORT *Pending;
    UINT32 PendingSamples;
    UINT32 PendingCapacity;
    UINT32 ReadyLength;
    BYTE Ready[AAC_OUTPUT_BUFFER_SIZE];
    SHORT LastFrame[AAC_FRAME_LENGTH * AAC_MAX_CHANNELS];
    AAC_ENCODER Encoder;
} AAC_TRANSFORM;

LONG AacObjectCount = 0;

static inline AAC_TRANSFORM *
AacFromTransform(
    _In_ IMFTransform *Iface)
{
    return CONTAINING_RECORD(Iface, AAC_TRANSFORM, IMFTransform_iface);
}

static BOOL
AacIsListed(
    _In_ UINT32 Value,
    _In_reads_(Count) const UINT32 *List,
    _In_ UINT32 Count)
{
    UINT32 Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (List[Index] == Value)
            return TRUE;
    }
    return FALSE;
}

static BOOL
AacIsBitRateSupported(
    _In_ UINT32 Channels,
    _In_ UINT32 BytesPerSecond)
{
    UINT32 Scale = (Channels > 2) ? Channels : 1;

    if (BytesPerSecond % Scale)
        return FALSE;
    return AacIsListed(BytesPerSecond / Scale, AacBytesPerSecond, ARRAYSIZE(AacBytesPerSecond));
}

static HRESULT
AacReadAudioType(
    _In_ IMFMediaType *Type,
    _In_ REFGUID Subtype,
    _Out_ AAC_STREAM_FORMAT *Format)
{
    GUID Major, Sub;
    UINT32 Bits;

    memset(Format, 0, sizeof(*Format));
    if (FAILED(IMFMediaType_GetGUID(Type, &MF_MT_MAJOR_TYPE, &Major)) || !IsEqualGUID(&Major, &MFMediaType_Audio))
        return MF_E_INVALIDMEDIATYPE;
    if (FAILED(IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Sub)) || !IsEqualGUID(&Sub, Subtype))
        return MF_E_INVALIDMEDIATYPE;
    if (FAILED(IMFMediaType_GetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, &Bits)) || Bits != 16)
        return MF_E_INVALIDMEDIATYPE;
    if (FAILED(IMFMediaType_GetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &Format->SampleRate)))
        return MF_E_INVALIDMEDIATYPE;
    if (FAILED(IMFMediaType_GetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, &Format->Channels)))
        return MF_E_INVALIDMEDIATYPE;
    if (!AacEncoderIsSupported(Format->SampleRate, Format->Channels))
        return MF_E_INVALIDMEDIATYPE;
    return S_OK;
}

static UINT32
AacDefaultProfile(
    _In_ UINT32 Channels)
{
    return Channels == 6 ? 0x2a : 0x29;
}

static HRESULT
AacReadOutputType(
    _In_ IMFMediaType *Type,
    _Out_ AAC_STREAM_FORMAT *Format)
{
    HRESULT hr = AacReadAudioType(Type, &MFAudioFormat_AAC, Format);

    if (FAILED(hr))
        return hr;
    if (FAILED(IMFMediaType_GetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &Format->BytesPerSecond)) ||
        !AacIsBitRateSupported(Format->Channels, Format->BytesPerSecond))
    {
        return MF_E_INVALIDMEDIATYPE;
    }
    if (FAILED(IMFMediaType_GetUINT32(Type, &MF_MT_AAC_PAYLOAD_TYPE, &Format->PayloadType)))
        Format->PayloadType = AAC_PAYLOAD_RAW;
    if (Format->PayloadType != AAC_PAYLOAD_RAW && Format->PayloadType != AAC_PAYLOAD_ADTS)
        return MF_E_INVALIDMEDIATYPE;
    if (FAILED(IMFMediaType_GetUINT32(Type, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, &Format->Profile)))
        Format->Profile = AacDefaultProfile(Format->Channels);
    if (Format->Profile != AacDefaultProfile(Format->Channels) &&
        !(Format->Profile == 0x2c && Format->Channels == 2 && Format->BytesPerSecond == 12000 &&
          Format->PayloadType == AAC_PAYLOAD_RAW))
    {
        return MF_E_INVALIDMEDIATYPE;
    }
    return S_OK;
}

static HRESULT
AacCreateInputType(
    _In_ const AAC_STREAM_FORMAT *Format,
    _Outptr_ IMFMediaType **Result)
{
    UINT32 BlockAlign = Format->Channels * 2;
    IMFMediaType *Type;
    HRESULT hr;

    hr = MFCreateMediaType(&Type);
    if (FAILED(hr))
        return hr;
    IMFMediaType_SetGUID(Type, &MF_MT_AM_FORMAT_TYPE, &AacFormatWaveFormatEx);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Format->Channels);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, BlockAlign);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Format->SampleRate);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Format->SampleRate * BlockAlign);
    IMFMediaType_SetUINT32(Type, &MF_MT_AVG_BITRATE, Format->SampleRate * BlockAlign * 8);
    IMFMediaType_SetUINT32(Type, &MF_MT_COMPRESSED, 0);
    IMFMediaType_SetUINT32(Type, &MF_MT_FIXED_SIZE_SAMPLES, 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_ALL_SAMPLES_INDEPENDENT, 1);
    hr = IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_PREFER_WAVEFORMATEX, 1);
    if (FAILED(hr))
    {
        IMFMediaType_Release(Type);
        return hr;
    }
    *Result = Type;
    return S_OK;
}

static HRESULT
AacCreateOutputType(
    _In_ const AAC_STREAM_FORMAT *Format,
    _Outptr_ IMFMediaType **Result)
{
    BYTE UserData[sizeof(HEAACWAVEINFO) - sizeof(WAVEFORMATEX) + 2];
    HEAACWAVEINFO Info;
    IMFMediaType *Type;
    HRESULT hr;

    C_ASSERT(sizeof(UserData) == 14);
    memset(&Info, 0, sizeof(Info));
    Info.wPayloadType = (WORD)Format->PayloadType;
    Info.wAudioProfileLevelIndication = (WORD)Format->Profile;
    memcpy(UserData, &Info.wPayloadType, sizeof(HEAACWAVEINFO) - sizeof(WAVEFORMATEX));
    AacGetAudioSpecificConfig(Format->SampleRate, Format->Channels, &UserData[sizeof(HEAACWAVEINFO) - sizeof(WAVEFORMATEX)]);

    hr = MFCreateMediaType(&Type);
    if (FAILED(hr))
        return hr;
    IMFMediaType_SetGUID(Type, &MF_MT_AM_FORMAT_TYPE, &AacFormatWaveFormatEx);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_AAC);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Format->Channels);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Format->SampleRate);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Format->BytesPerSecond);
    IMFMediaType_SetUINT32(Type, &MF_MT_AVG_BITRATE, Format->BytesPerSecond * 8);
    IMFMediaType_SetUINT32(Type, &MF_MT_COMPRESSED, 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_FIXED_SIZE_SAMPLES, 0);
    IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_PREFER_WAVEFORMATEX, 1);
    IMFMediaType_SetUINT32(Type, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, Format->Profile);
    IMFMediaType_SetUINT32(Type, &MF_MT_AAC_PAYLOAD_TYPE, Format->PayloadType);
    hr = IMFMediaType_SetBlob(Type, &MF_MT_USER_DATA, UserData, sizeof(UserData));
    if (FAILED(hr))
    {
        IMFMediaType_Release(Type);
        return hr;
    }
    *Result = Type;
    return S_OK;
}

static VOID
AacResetStreamLocked(
    _Inout_ AAC_TRANSFORM *Transform)
{
    Transform->PendingSamples = 0;
    Transform->ReadyLength = 0;
    Transform->Draining = FALSE;
    Transform->TimeValid = FALSE;
    Transform->SamplesEmitted = 0;
    if (Transform->EncoderReady)
        AacEncoderReset(&Transform->Encoder);
}

static VOID
AacConfigureLocked(
    _Inout_ AAC_TRANSFORM *Transform)
{
    Transform->EncoderReady = FALSE;
    if (Transform->InputType && Transform->OutputType)
    {
        ASSERT(Transform->Input.SampleRate == Transform->Output.SampleRate);
        ASSERT(Transform->Input.Channels == Transform->Output.Channels);
        AacEncoderInitialize(&Transform->Encoder, Transform->Output.SampleRate, Transform->Output.Channels,
                             Transform->Output.BytesPerSecond * 8, Transform->Output.PayloadType);
        Transform->EncoderReady = TRUE;
    }
    AacResetStreamLocked(Transform);
}

static HRESULT WINAPI
AacTransform_QueryInterface(
    IMFTransform *Iface,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IMFTransform))
    {
        *Object = Iface;
        IMFTransform_AddRef(Iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
AacTransform_AddRef(
    IMFTransform *Iface)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    LONG RefCount = InterlockedIncrement(&Transform->RefCount);

    ASSERT(RefCount > 1);
    return RefCount;
}

static ULONG WINAPI
AacTransform_Release(
    IMFTransform *Iface)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    LONG RefCount = InterlockedDecrement(&Transform->RefCount);

    ASSERT(RefCount >= 0);
    if (RefCount == 0)
    {
        if (Transform->InputType)
            IMFMediaType_Release(Transform->InputType);
        if (Transform->OutputType)
            IMFMediaType_Release(Transform->OutputType);
        HeapFree(GetProcessHeap(), 0, Transform->Pending);
        DeleteCriticalSection(&Transform->Lock);
        HeapFree(GetProcessHeap(), 0, Transform);
        InterlockedDecrement(&AacObjectCount);
    }
    return RefCount;
}

static HRESULT WINAPI
AacTransform_GetStreamLimits(
    IMFTransform *Iface,
    DWORD *InputMinimum,
    DWORD *InputMaximum,
    DWORD *OutputMinimum,
    DWORD *OutputMaximum)
{
    if (!InputMinimum || !InputMaximum || !OutputMinimum || !OutputMaximum)
        return E_POINTER;
    *InputMinimum = *InputMaximum = *OutputMinimum = *OutputMaximum = 1;
    return S_OK;
}

static HRESULT WINAPI
AacTransform_GetStreamCount(
    IMFTransform *Iface,
    DWORD *Inputs,
    DWORD *Outputs)
{
    if (!Inputs || !Outputs)
        return E_POINTER;
    *Inputs = *Outputs = 1;
    return S_OK;
}

static HRESULT WINAPI
AacTransform_GetStreamIDs(
    IMFTransform *Iface,
    DWORD InputSize,
    DWORD *Inputs,
    DWORD OutputSize,
    DWORD *Outputs)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_GetInputStreamInfo(
    IMFTransform *Iface,
    DWORD Id,
    MFT_INPUT_STREAM_INFO *Info)
{
    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Info)
        return E_POINTER;
    memset(Info, 0, sizeof(*Info));
    return S_OK;
}

static HRESULT WINAPI
AacTransform_GetOutputStreamInfo(
    IMFTransform *Iface,
    DWORD Id,
    MFT_OUTPUT_STREAM_INFO *Info)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Info)
        return E_POINTER;
    memset(Info, 0, sizeof(*Info));
    EnterCriticalSection(&Transform->Lock);
    if (Transform->OutputType)
        Info->cbSize = AAC_OUTPUT_BUFFER_SIZE;
    LeaveCriticalSection(&Transform->Lock);
    return S_OK;
}

static HRESULT WINAPI
AacTransform_GetAttributes(
    IMFTransform *Iface,
    IMFAttributes **Attributes)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_GetInputStreamAttributes(
    IMFTransform *Iface,
    DWORD Id,
    IMFAttributes **Attributes)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_GetOutputStreamAttributes(
    IMFTransform *Iface,
    DWORD Id,
    IMFAttributes **Attributes)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_DeleteInputStream(
    IMFTransform *Iface,
    DWORD Id)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_AddInputStreams(
    IMFTransform *Iface,
    DWORD Count,
    DWORD *Ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_GetInputAvailableType(
    IMFTransform *Iface,
    DWORD Id,
    DWORD Index,
    IMFMediaType **Type)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    AAC_STREAM_FORMAT Format;
    HRESULT hr;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Type)
        return E_POINTER;
    *Type = NULL;

    /* TODO: the order of the available input types is not checked against Windows 11 */
    memset(&Format, 0, sizeof(Format));
    EnterCriticalSection(&Transform->Lock);
    if (Transform->OutputType)
    {
        Format = Transform->Output;
        hr = Index ? MF_E_NO_MORE_TYPES : S_OK;
    }
    else if (Index < ARRAYSIZE(AacSampleRates) * ARRAYSIZE(AacChannelCounts))
    {
        Format.SampleRate = AacSampleRates[Index / ARRAYSIZE(AacChannelCounts)];
        Format.Channels = AacChannelCounts[Index % ARRAYSIZE(AacChannelCounts)];
        hr = S_OK;
    }
    else
    {
        hr = MF_E_NO_MORE_TYPES;
    }
    LeaveCriticalSection(&Transform->Lock);
    if (FAILED(hr))
        return hr;
    return AacCreateInputType(&Format, Type);
}

static HRESULT WINAPI
AacTransform_GetOutputAvailableType(
    IMFTransform *Iface,
    DWORD Id,
    DWORD Index,
    IMFMediaType **Type)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    AAC_STREAM_FORMAT Format;
    HRESULT hr = S_OK;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Type)
        return E_POINTER;
    *Type = NULL;

    /* TODO: the order of the available output types is not checked against Windows 11 */
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->InputType)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else if (Index >= ARRAYSIZE(AacBytesPerSecond))
        hr = MF_E_NO_MORE_TYPES;
    Format = Transform->Input;
    LeaveCriticalSection(&Transform->Lock);
    if (FAILED(hr))
        return hr;

    Format.BytesPerSecond = AacBytesPerSecond[Index] * ((Format.Channels > 2) ? Format.Channels : 1);
    Format.PayloadType = AAC_PAYLOAD_RAW;
    Format.Profile = AacDefaultProfile(Format.Channels);
    return AacCreateOutputType(&Format, Type);
}

static HRESULT WINAPI
AacTransform_SetInputType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType *Type,
    DWORD Flags)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    AAC_STREAM_FORMAT Format;
    IMFMediaType *Stored;
    HRESULT hr;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (Flags & ~MFT_SET_TYPE_TEST_ONLY)
        return E_INVALIDARG;

    if (!Type)
    {
        if (Flags & MFT_SET_TYPE_TEST_ONLY)
            return S_OK;
        EnterCriticalSection(&Transform->Lock);
        if (Transform->InputType)
            IMFMediaType_Release(Transform->InputType);
        Transform->InputType = NULL;
        AacConfigureLocked(Transform);
        LeaveCriticalSection(&Transform->Lock);
        return S_OK;
    }

    hr = AacReadAudioType(Type, &MFAudioFormat_PCM, &Format);
    if (FAILED(hr))
        return hr;

    EnterCriticalSection(&Transform->Lock);
    if (Transform->OutputType &&
        (Transform->Output.SampleRate != Format.SampleRate || Transform->Output.Channels != Format.Channels))
    {
        LeaveCriticalSection(&Transform->Lock);
        return MF_E_INVALIDMEDIATYPE;
    }
    if (Flags & MFT_SET_TYPE_TEST_ONLY)
    {
        LeaveCriticalSection(&Transform->Lock);
        return S_OK;
    }
    hr = AacCreateInputType(&Format, &Stored);
    if (SUCCEEDED(hr))
    {
        if (Transform->InputType)
            IMFMediaType_Release(Transform->InputType);
        Transform->InputType = Stored;
        Transform->Input = Format;
        AacConfigureLocked(Transform);
        IMFMediaType_AddRef(Stored);
    }
    LeaveCriticalSection(&Transform->Lock);
    if (FAILED(hr))
        return hr;

    hr = IMFMediaType_CopyAllItems(Stored, (IMFAttributes *)Type);
    IMFMediaType_Release(Stored);
    return hr;
}

static HRESULT WINAPI
AacTransform_SetOutputType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType *Type,
    DWORD Flags)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    AAC_STREAM_FORMAT Format;
    IMFMediaType *Stored;
    HRESULT hr;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (Flags & ~MFT_SET_TYPE_TEST_ONLY)
        return E_INVALIDARG;

    if (!Type)
    {
        if (Flags & MFT_SET_TYPE_TEST_ONLY)
            return S_OK;
        EnterCriticalSection(&Transform->Lock);
        if (Transform->OutputType)
            IMFMediaType_Release(Transform->OutputType);
        Transform->OutputType = NULL;
        AacConfigureLocked(Transform);
        LeaveCriticalSection(&Transform->Lock);
        return S_OK;
    }

    hr = AacReadOutputType(Type, &Format);
    if (FAILED(hr))
        return hr;

    EnterCriticalSection(&Transform->Lock);
    if (Transform->InputType &&
        (Transform->Input.SampleRate != Format.SampleRate || Transform->Input.Channels != Format.Channels))
    {
        LeaveCriticalSection(&Transform->Lock);
        return MF_E_INVALIDMEDIATYPE;
    }
    if (Flags & MFT_SET_TYPE_TEST_ONLY)
    {
        LeaveCriticalSection(&Transform->Lock);
        return S_OK;
    }
    hr = AacCreateOutputType(&Format, &Stored);
    if (SUCCEEDED(hr))
    {
        if (Transform->OutputType)
            IMFMediaType_Release(Transform->OutputType);
        Transform->OutputType = Stored;
        Transform->Output = Format;
        AacConfigureLocked(Transform);
        IMFMediaType_AddRef(Stored);
    }
    LeaveCriticalSection(&Transform->Lock);
    if (FAILED(hr))
        return hr;

    hr = IMFMediaType_CopyAllItems(Stored, (IMFAttributes *)Type);
    IMFMediaType_Release(Stored);
    return hr;
}

static HRESULT
AacCopyCurrentType(
    _In_ AAC_TRANSFORM *Transform,
    _In_ BOOL Output,
    _Outptr_ IMFMediaType **Type)
{
    IMFMediaType *Current, *Copy;
    HRESULT hr;

    if (!Type)
        return E_POINTER;
    *Type = NULL;
    hr = MFCreateMediaType(&Copy);
    if (FAILED(hr))
        return hr;

    EnterCriticalSection(&Transform->Lock);
    Current = Output ? Transform->OutputType : Transform->InputType;
    hr = Current ? IMFMediaType_CopyAllItems(Current, (IMFAttributes *)Copy) : MF_E_TRANSFORM_TYPE_NOT_SET;
    LeaveCriticalSection(&Transform->Lock);

    if (FAILED(hr))
    {
        IMFMediaType_Release(Copy);
        return hr;
    }
    *Type = Copy;
    return S_OK;
}

static HRESULT WINAPI
AacTransform_GetInputCurrentType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType **Type)
{
    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    return AacCopyCurrentType(AacFromTransform(Iface), FALSE, Type);
}

static HRESULT WINAPI
AacTransform_GetOutputCurrentType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType **Type)
{
    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    return AacCopyCurrentType(AacFromTransform(Iface), TRUE, Type);
}

static BOOL
AacOutputAvailableLocked(
    _In_ const AAC_TRANSFORM *Transform)
{
    return Transform->ReadyLength != 0 ||
           Transform->PendingSamples >= AAC_FRAME_LENGTH ||
           (Transform->Draining && Transform->PendingSamples != 0);
}

static HRESULT WINAPI
AacTransform_GetInputStatus(
    IMFTransform *Iface,
    DWORD Id,
    DWORD *Flags)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    HRESULT hr = S_OK;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Flags)
        return E_POINTER;
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->EncoderReady)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else
        *Flags = (Transform->Draining || AacOutputAvailableLocked(Transform)) ? 0 : MFT_INPUT_STATUS_ACCEPT_DATA;
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT WINAPI
AacTransform_GetOutputStatus(
    IMFTransform *Iface,
    DWORD *Flags)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    HRESULT hr = S_OK;

    if (!Flags)
        return E_POINTER;
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->EncoderReady)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else
        *Flags = AacOutputAvailableLocked(Transform) ? MFT_OUTPUT_STATUS_SAMPLE_READY : 0;
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT WINAPI
AacTransform_SetOutputBounds(
    IMFTransform *Iface,
    LONGLONG Lower,
    LONGLONG Upper)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_ProcessEvent(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaEvent *Event)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
AacTransform_ProcessMessage(
    IMFTransform *Iface,
    MFT_MESSAGE_TYPE Message,
    ULONG_PTR Parameter)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);

    switch (Message)
    {
        case MFT_MESSAGE_COMMAND_FLUSH:
            EnterCriticalSection(&Transform->Lock);
            AacResetStreamLocked(Transform);
            LeaveCriticalSection(&Transform->Lock);
            return S_OK;

        case MFT_MESSAGE_COMMAND_DRAIN:
            EnterCriticalSection(&Transform->Lock);
            Transform->Draining = TRUE;
            LeaveCriticalSection(&Transform->Lock);
            return S_OK;

        case MFT_MESSAGE_SET_D3D_MANAGER:
            return E_NOTIMPL;

        default:
            return S_OK;
    }
}

static HRESULT
AacAppendInputLocked(
    _Inout_ AAC_TRANSFORM *Transform,
    _In_reads_bytes_(Length) const BYTE *Data,
    _In_ DWORD Length)
{
    UINT32 BlockAlign = Transform->Input.Channels * sizeof(SHORT);
    UINT32 Samples = Length / BlockAlign;
    UINT32 Needed;
    SHORT *Grown;

    ASSERT(Transform->EncoderReady);
    if (Samples > MAXUINT32 - Transform->PendingSamples)
        return E_OUTOFMEMORY;
    Needed = Transform->PendingSamples + Samples;
    if (Needed > Transform->PendingCapacity)
    {
        if ((SIZE_T)Needed > MAXSIZE_T / BlockAlign)
            return E_OUTOFMEMORY;
        Grown = Transform->Pending ? HeapReAlloc(GetProcessHeap(), 0, Transform->Pending, (SIZE_T)Needed * BlockAlign)
                                   : HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Needed * BlockAlign);
        if (!Grown)
            return E_OUTOFMEMORY;
        Transform->Pending = Grown;
        Transform->PendingCapacity = Needed;
    }
    memcpy((BYTE *)Transform->Pending + (SIZE_T)Transform->PendingSamples * BlockAlign, Data, (SIZE_T)Samples * BlockAlign);
    Transform->PendingSamples = Needed;
    return S_OK;
}

static HRESULT WINAPI
AacTransform_ProcessInput(
    IMFTransform *Iface,
    DWORD Id,
    IMFSample *Sample,
    DWORD Flags)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    IMFMediaBuffer *Buffer;
    LONGLONG Time;
    DWORD Length;
    BYTE *Data;
    HRESULT hr;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Sample)
        return E_POINTER;

    EnterCriticalSection(&Transform->Lock);
    if (!Transform->EncoderReady)
    {
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    }
    else if (Transform->Draining || AacOutputAvailableLocked(Transform))
    {
        hr = MF_E_NOTACCEPTING;
    }
    else
    {
        hr = IMFSample_ConvertToContiguousBuffer(Sample, &Buffer);
        if (SUCCEEDED(hr))
        {
            hr = IMFMediaBuffer_Lock(Buffer, &Data, NULL, &Length);
            if (SUCCEEDED(hr))
            {
                hr = AacAppendInputLocked(Transform, Data, Length);
                IMFMediaBuffer_Unlock(Buffer);
            }
            IMFMediaBuffer_Release(Buffer);
        }
        if (SUCCEEDED(hr) && !Transform->TimeValid)
        {
            Transform->BaseTime = SUCCEEDED(IMFSample_GetSampleTime(Sample, &Time)) ? Time : 0;
            Transform->TimeValid = TRUE;
            Transform->SamplesEmitted = 0;
        }
    }
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT
AacEncodeNextLocked(
    _Inout_ AAC_TRANSFORM *Transform)
{
    UINT32 Channels = Transform->Input.Channels;
    UINT32 Taken = min(Transform->PendingSamples, (UINT32)AAC_FRAME_LENGTH);
    UINT32 Length;

    ASSERT(Transform->EncoderReady);
    ASSERT(Transform->ReadyLength == 0);
    ASSERT(Taken != 0);

    memset(Transform->LastFrame, 0, sizeof(Transform->LastFrame));
    memcpy(Transform->LastFrame, Transform->Pending, (SIZE_T)Taken * Channels * sizeof(SHORT));
    Length = AacEncoderEncodeFrame(&Transform->Encoder, Transform->LastFrame, Transform->Ready, sizeof(Transform->Ready));
    if (!Length)
        return E_FAIL;

    Transform->PendingSamples -= Taken;
    memmove(Transform->Pending, Transform->Pending + (SIZE_T)Taken * Channels, (SIZE_T)Transform->PendingSamples * Channels * sizeof(SHORT));
    Transform->ReadyLength = Length;
    return S_OK;
}

static HRESULT WINAPI
AacTransform_ProcessOutput(
    IMFTransform *Iface,
    DWORD Flags,
    DWORD Count,
    MFT_OUTPUT_DATA_BUFFER *Samples,
    DWORD *Status)
{
    AAC_TRANSFORM *Transform = AacFromTransform(Iface);
    IMFMediaBuffer *Buffer;
    LONGLONG Start, End;
    DWORD MaxLength;
    BYTE *Data;
    HRESULT hr;

    if (!Count || !Samples || !Status)
        return E_INVALIDARG;
    if (Count != 1)
        return E_INVALIDARG;
    if (Samples[0].dwStreamID)
        return MF_E_INVALIDSTREAMNUMBER;
    *Status = 0;
    Samples[0].dwStatus = 0;

    EnterCriticalSection(&Transform->Lock);
    if (!Transform->EncoderReady)
    {
        LeaveCriticalSection(&Transform->Lock);
        return MF_E_TRANSFORM_TYPE_NOT_SET;
    }
    if (!AacOutputAvailableLocked(Transform))
    {
        if (Transform->Draining)
            AacResetStreamLocked(Transform);
        LeaveCriticalSection(&Transform->Lock);
        return MF_E_TRANSFORM_NEED_MORE_INPUT;
    }
    if (!Samples[0].pSample)
    {
        LeaveCriticalSection(&Transform->Lock);
        return E_INVALIDARG;
    }

    hr = Transform->ReadyLength ? S_OK : AacEncodeNextLocked(Transform);
    if (SUCCEEDED(hr))
        hr = IMFSample_ConvertToContiguousBuffer(Samples[0].pSample, &Buffer);
    if (SUCCEEDED(hr))
    {
        hr = IMFMediaBuffer_Lock(Buffer, &Data, &MaxLength, NULL);
        if (SUCCEEDED(hr))
        {
            if (MaxLength < Transform->ReadyLength)
            {
                hr = MF_E_BUFFERTOOSMALL;
            }
            else
            {
                memcpy(Data, Transform->Ready, Transform->ReadyLength);
            }
            IMFMediaBuffer_Unlock(Buffer);
        }
        if (SUCCEEDED(hr))
            hr = IMFMediaBuffer_SetCurrentLength(Buffer, Transform->ReadyLength);
        IMFMediaBuffer_Release(Buffer);
    }
    if (SUCCEEDED(hr))
    {
        /* FIXME: Windows derives output times from the input sample durations; this derives them from the sample rate */
        Start = Transform->BaseTime + (LONGLONG)(Transform->SamplesEmitted * AAC_HNS_PER_SECOND / Transform->Input.SampleRate);
        End = Transform->BaseTime + (LONGLONG)((Transform->SamplesEmitted + AAC_FRAME_LENGTH) * AAC_HNS_PER_SECOND / Transform->Input.SampleRate);
        IMFSample_SetSampleTime(Samples[0].pSample, Start);
        IMFSample_SetSampleDuration(Samples[0].pSample, End - Start);
        IMFSample_SetUINT32(Samples[0].pSample, &MFSampleExtension_CleanPoint, 1);
        Transform->SamplesEmitted += AAC_FRAME_LENGTH;
        Transform->ReadyLength = 0;
    }
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static const IMFTransformVtbl AacTransformVtbl =
{
    AacTransform_QueryInterface,
    AacTransform_AddRef,
    AacTransform_Release,
    AacTransform_GetStreamLimits,
    AacTransform_GetStreamCount,
    AacTransform_GetStreamIDs,
    AacTransform_GetInputStreamInfo,
    AacTransform_GetOutputStreamInfo,
    AacTransform_GetAttributes,
    AacTransform_GetInputStreamAttributes,
    AacTransform_GetOutputStreamAttributes,
    AacTransform_DeleteInputStream,
    AacTransform_AddInputStreams,
    AacTransform_GetInputAvailableType,
    AacTransform_GetOutputAvailableType,
    AacTransform_SetInputType,
    AacTransform_SetOutputType,
    AacTransform_GetInputCurrentType,
    AacTransform_GetOutputCurrentType,
    AacTransform_GetInputStatus,
    AacTransform_GetOutputStatus,
    AacTransform_SetOutputBounds,
    AacTransform_ProcessEvent,
    AacTransform_ProcessMessage,
    AacTransform_ProcessInput,
    AacTransform_ProcessOutput,
};

HRESULT
AacEncoderCreate(
    _In_ REFIID Iid,
    _Outptr_ void **Object)
{
    AAC_TRANSFORM *Transform;
    HRESULT hr;

    *Object = NULL;
    Transform = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Transform));
    if (!Transform)
        return E_OUTOFMEMORY;
    Transform->IMFTransform_iface.lpVtbl = &AacTransformVtbl;
    Transform->RefCount = 1;
    InitializeCriticalSection(&Transform->Lock);
    InterlockedIncrement(&AacObjectCount);

    hr = IMFTransform_QueryInterface(&Transform->IMFTransform_iface, Iid, Object);
    IMFTransform_Release(&Transform->IMFTransform_iface);
    return hr;
}
