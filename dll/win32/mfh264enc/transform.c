/*
 * PROJECT:     LiberNT Media Foundation H.264 encoder
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     IMFTransform and ICodecAPI of the H.264 encoder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "mfh264enc.h"

#include <initguid.h>
#include <codecapi.h>
#include <icodecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <string.h>

#define NDEBUG
#include <debug.h>

#define H264_QUEUE_DEPTH 5
#define H264_MIN_OUTPUT_SIZE 0x8000
#define H264_OUTPUT_BYTES_PER_MB 480
#define H264_MATRIX_BT709 1
#define H264_MATRIX_BT601 6

typedef enum _H264_SETTING
{
    SettingRateControl,
    SettingQuality,
    SettingBufferSize,
    SettingMaxBitRate,
    SettingMeanBitRate,
    SettingSpeed,
    SettingCabac,
    SettingPpsId,
    SettingSpsId,
    SettingGopSize,
    SettingBPictures,
    SettingQp,
    SettingMaxQp,
    SettingMinQp,
    SettingReferences,
    SettingLowLatency,
    SettingForceKey,
    SettingCount
} H264_SETTING;

typedef struct _H264_SETTING_INFO
{
    const GUID *Api;
    VARTYPE Type;
    BOOL Writable;
    ULONGLONG Default;
} H264_SETTING_INFO;

static const H264_SETTING_INFO SettingInfo[SettingCount] =
{
    {&CODECAPI_AVEncCommonRateControlMode, VT_UI4, FALSE, eAVEncCommonRateControlMode_CBR},
    {&CODECAPI_AVEncCommonQuality, VT_UI4, FALSE, 65},
    {&CODECAPI_AVEncCommonBufferSize, VT_UI4, FALSE, 0},
    {&CODECAPI_AVEncCommonMaxBitRate, VT_UI4, FALSE, 0},
    {&CODECAPI_AVEncCommonMeanBitRate, VT_UI4, TRUE, 0},
    {&CODECAPI_AVEncCommonQualityVsSpeed, VT_UI4, FALSE, 33},
    {&CODECAPI_AVEncH264CABACEnable, VT_BOOL, FALSE, 0},
    {&CODECAPI_AVEncH264PPSID, VT_UI4, FALSE, 0},
    {&CODECAPI_AVEncH264SPSID, VT_UI4, FALSE, 0},
    {&CODECAPI_AVEncMPVGOPSize, VT_UI4, TRUE, 0},
    {&CODECAPI_AVEncMPVDefaultBPictureCount, VT_UI4, FALSE, 1},
    {&CODECAPI_AVEncVideoEncodeQP, VT_UI8, FALSE, 26},
    {&CODECAPI_AVEncVideoMaxQP, VT_UI4, FALSE, 51},
    {&CODECAPI_AVEncVideoMinQP, VT_UI4, FALSE, 0},
    {&CODECAPI_AVEncVideoMaxNumRefFrame, VT_UI4, FALSE, 2},
    {&CODECAPI_AVLowLatencyMode, VT_BOOL, TRUE, 0},
    {&CODECAPI_AVEncVideoForceKeyFrame, VT_UI4, TRUE, 0},
};

typedef struct _H264_FORMAT
{
    GUID Subtype;
    UINT32 Width;
    UINT32 Height;
    UINT32 RateNumerator;
    UINT32 RateDenominator;
    UINT32 BitRate;
    LONG Stride;
} H264_FORMAT;

typedef struct _H264_FRAME
{
    BYTE *Data;
    LONGLONG Time;
    LONGLONG Duration;
    BOOL HasTime;
    BOOL HasDuration;
} H264_FRAME;

typedef struct _H264_TRANSFORM
{
    IMFTransform IMFTransform_iface;
    ICodecAPI ICodecAPI_iface;
    LONG RefCount;
    CRITICAL_SECTION Lock;
    IMFAttributes *Attributes;
    IMFMediaType *InputType;
    IMFMediaType *OutputType;
    H264_FORMAT Input;
    H264_FORMAT Output;
    UINT32 OutputBytes;
    H264_ENCODER *Encoder;
    ULONGLONG Settings[SettingCount];
    H264_FRAME Queue[H264_QUEUE_DEPTH];
    UINT32 QueueHead;
    UINT32 QueueCount;
    BOOL Draining;
} H264_TRANSFORM;

typedef struct _H264_JOB
{
    H264_SLICE_ROUTINE Routine;
    PVOID Context;
    LONG Count;
    volatile LONG Next;
} H264_JOB;

static const GUID *const InputSubtypes[] =
{
    &MFVideoFormat_IYUV, &MFVideoFormat_YV12, &MFVideoFormat_NV12, &MFVideoFormat_YUY2
};

LONG H264ObjectCount = 0;

static inline H264_TRANSFORM *
H264FromTransform(
    _In_ IMFTransform *Iface)
{
    return CONTAINING_RECORD(Iface, H264_TRANSFORM, IMFTransform_iface);
}

static inline H264_TRANSFORM *
H264FromCodecApi(
    _In_ ICodecAPI *Iface)
{
    return CONTAINING_RECORD(Iface, H264_TRANSFORM, ICodecAPI_iface);
}

static VOID
H264RunJob(
    _Inout_ H264_JOB *Job)
{
    LONG Index;

    while ((Index = InterlockedIncrement(&Job->Next) - 1) < Job->Count)
        Job->Routine(Job->Context, Index);
}

static VOID CALLBACK
H264JobCallback(
    PTP_CALLBACK_INSTANCE Instance,
    PVOID Context,
    PTP_WORK Work)
{
    H264RunJob(Context);
}

static VOID
H264RunParallel(
    PVOID RunContext,
    H264_SLICE_ROUTINE Routine,
    PVOID Context,
    UINT32 Count)
{
    H264_JOB Job = {Routine, Context, Count, 0};
    PTP_WORK Work = Count > 1 ? CreateThreadpoolWork(H264JobCallback, &Job, NULL) : NULL;
    UINT32 i;

    for (i = 1; Work && i < Count; i++)
        SubmitThreadpoolWork(Work);
    H264RunJob(&Job);
    if (Work)
    {
        WaitForThreadpoolWorkCallbacks(Work, TRUE);
        CloseThreadpoolWork(Work);
    }
}

static UINT32
H264SettingFromGuid(
    _In_ const GUID *Api)
{
    UINT32 i;

    for (i = 0; i < SettingCount; i++)
    {
        if (IsEqualGUID(Api, SettingInfo[i].Api))
            break;
    }
    return i;
}

static VOID
H264ResetStreamLocked(
    _Inout_ H264_TRANSFORM *Transform)
{
    Transform->QueueHead = 0;
    Transform->QueueCount = 0;
    Transform->Draining = FALSE;
    if (Transform->Encoder)
        H264Reset(Transform->Encoder);
}

static VOID
H264ClearInputLocked(
    _Inout_ H264_TRANSFORM *Transform)
{
    UINT32 i;

    if (Transform->InputType)
        IMFMediaType_Release(Transform->InputType);
    Transform->InputType = NULL;
    for (i = 0; i < H264_QUEUE_DEPTH; i++)
    {
        HeapFree(GetProcessHeap(), 0, Transform->Queue[i].Data);
        Transform->Queue[i].Data = NULL;
    }
    H264ResetStreamLocked(Transform);
}

static VOID
H264ClearOutputLocked(
    _Inout_ H264_TRANSFORM *Transform)
{
    H264ClearInputLocked(Transform);
    if (Transform->OutputType)
        IMFMediaType_Release(Transform->OutputType);
    Transform->OutputType = NULL;
    H264Destroy(Transform->Encoder);
    Transform->Encoder = NULL;
}

static HRESULT WINAPI
H264Transform_QueryInterface(
    IMFTransform *Iface,
    REFIID Iid,
    void **Object)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);

    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IMFTransform))
    {
        *Object = Iface;
    }
    else if (IsEqualIID(Iid, &IID_ICodecAPI))
    {
        *Object = &Transform->ICodecAPI_iface;
    }
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    IMFTransform_AddRef(Iface);
    return S_OK;
}

static ULONG WINAPI
H264Transform_AddRef(
    IMFTransform *Iface)
{
    LONG RefCount = InterlockedIncrement(&H264FromTransform(Iface)->RefCount);

    ASSERT(RefCount > 1);
    return RefCount;
}

static ULONG WINAPI
H264Transform_Release(
    IMFTransform *Iface)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    LONG RefCount = InterlockedDecrement(&Transform->RefCount);

    ASSERT(RefCount >= 0);
    if (RefCount == 0)
    {
        H264ClearOutputLocked(Transform);
        IMFAttributes_Release(Transform->Attributes);
        DeleteCriticalSection(&Transform->Lock);
        HeapFree(GetProcessHeap(), 0, Transform);
        InterlockedDecrement(&H264ObjectCount);
    }
    return RefCount;
}

static HRESULT WINAPI
H264Transform_GetStreamLimits(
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
H264Transform_GetStreamCount(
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
H264Transform_GetStreamIDs(
    IMFTransform *Iface,
    DWORD InputSize,
    DWORD *Inputs,
    DWORD OutputSize,
    DWORD *Outputs)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264Transform_GetInputStreamInfo(
    IMFTransform *Iface,
    DWORD Id,
    MFT_INPUT_STREAM_INFO *Info)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Info)
        return E_POINTER;
    memset(Info, 0, sizeof(*Info));
    EnterCriticalSection(&Transform->Lock);
    if (Transform->InputType)
        MFCalculateImageSize(&Transform->Input.Subtype, Transform->Input.Width, Transform->Input.Height, (UINT32 *)&Info->cbSize);
    LeaveCriticalSection(&Transform->Lock);
    return S_OK;
}

static HRESULT WINAPI
H264Transform_GetOutputStreamInfo(
    IMFTransform *Iface,
    DWORD Id,
    MFT_OUTPUT_STREAM_INFO *Info)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Info)
        return E_POINTER;
    memset(Info, 0, sizeof(*Info));
    EnterCriticalSection(&Transform->Lock);
    if (Transform->OutputType)
        Info->cbSize = Transform->OutputBytes;
    LeaveCriticalSection(&Transform->Lock);
    return S_OK;
}

static HRESULT WINAPI
H264Transform_GetAttributes(
    IMFTransform *Iface,
    IMFAttributes **Attributes)
{
    if (!Attributes)
        return E_POINTER;
    *Attributes = H264FromTransform(Iface)->Attributes;
    IMFAttributes_AddRef(*Attributes);
    return S_OK;
}

static HRESULT WINAPI
H264Transform_GetInputStreamAttributes(
    IMFTransform *Iface,
    DWORD Id,
    IMFAttributes **Attributes)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264Transform_GetOutputStreamAttributes(
    IMFTransform *Iface,
    DWORD Id,
    IMFAttributes **Attributes)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264Transform_DeleteInputStream(
    IMFTransform *Iface,
    DWORD Id)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264Transform_AddInputStreams(
    IMFTransform *Iface,
    DWORD Count,
    DWORD *Ids)
{
    return E_NOTIMPL;
}

static HRESULT
H264CreateVideoType(
    _In_ const GUID *Subtype,
    _Outptr_ IMFMediaType **Result)
{
    IMFMediaType *Type;
    HRESULT hr;

    *Result = NULL;
    hr = MFCreateMediaType(&Type);
    if (FAILED(hr))
        return hr;
    hr = IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    if (SUCCEEDED(hr))
        hr = IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Subtype);
    if (FAILED(hr))
    {
        IMFMediaType_Release(Type);
        return hr;
    }
    *Result = Type;
    return S_OK;
}

static HRESULT WINAPI
H264Transform_GetInputAvailableType(
    IMFTransform *Iface,
    DWORD Id,
    DWORD Index,
    IMFMediaType **Type)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    UINT64 Ratio = 0;
    HRESULT hr = S_OK;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Type)
        return E_POINTER;
    *Type = NULL;
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->OutputType)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else if (Index >= ARRAYSIZE(InputSubtypes))
        hr = MF_E_NO_MORE_TYPES;
    if (SUCCEEDED(hr))
        hr = H264CreateVideoType(InputSubtypes[Index], Type);
    if (SUCCEEDED(hr))
    {
        const H264_FORMAT *Output = &Transform->Output;
        UINT32 Range = MFNominalRange_Wide;

        if (FAILED(IMFMediaType_GetUINT64(Transform->OutputType, &MF_MT_PIXEL_ASPECT_RATIO, &Ratio)))
            Ratio = (UINT64)1 << 32 | 1;
        IMFMediaType_GetUINT32(Transform->OutputType, &MF_MT_VIDEO_NOMINAL_RANGE, &Range);
        IMFMediaType_SetUINT64(*Type, &MF_MT_FRAME_SIZE, (UINT64)Output->Width << 32 | Output->Height);
        IMFMediaType_SetUINT64(*Type, &MF_MT_FRAME_RATE, (UINT64)Output->RateNumerator << 32 | Output->RateDenominator);
        IMFMediaType_SetUINT64(*Type, &MF_MT_PIXEL_ASPECT_RATIO, Ratio);
        IMFMediaType_SetUINT32(*Type, &MF_MT_VIDEO_NOMINAL_RANGE, Range);
        IMFMediaType_SetUINT32(*Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    }
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT WINAPI
H264Transform_GetOutputAvailableType(
    IMFTransform *Iface,
    DWORD Id,
    DWORD Index,
    IMFMediaType **Type)
{
    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Type)
        return E_POINTER;
    *Type = NULL;
    return Index ? MF_E_NO_MORE_TYPES : H264CreateVideoType(&MFVideoFormat_H264, Type);
}

static HRESULT
H264ReadType(
    _In_ IMFMediaType *Type,
    _Out_ H264_FORMAT *Format)
{
    UINT64 Size, Rate;
    UINT32 Stride;
    GUID Major;

    memset(Format, 0, sizeof(*Format));
    if (FAILED(IMFMediaType_GetGUID(Type, &MF_MT_MAJOR_TYPE, &Major)) || !IsEqualGUID(&Major, &MFMediaType_Video) ||
        FAILED(IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Format->Subtype)) ||
        FAILED(IMFMediaType_GetUINT64(Type, &MF_MT_FRAME_SIZE, &Size)))
        return MF_E_INVALIDMEDIATYPE;
    Format->Width = (UINT32)(Size >> 32);
    Format->Height = (UINT32)Size;
    if (Format->Width < 16 || Format->Height < 16 || Format->Width > H264_MAX_DIMENSION ||
        Format->Height > H264_MAX_DIMENSION || (Format->Width | Format->Height) & 1)
        return MF_E_INVALIDMEDIATYPE;
    if (SUCCEEDED(IMFMediaType_GetUINT64(Type, &MF_MT_FRAME_RATE, &Rate)))
    {
        Format->RateNumerator = (UINT32)(Rate >> 32);
        Format->RateDenominator = (UINT32)Rate;
    }
    IMFMediaType_GetUINT32(Type, &MF_MT_AVG_BITRATE, &Format->BitRate);
    if (SUCCEEDED(IMFMediaType_GetUINT32(Type, &MF_MT_DEFAULT_STRIDE, &Stride)))
        Format->Stride = (LONG)Stride;
    return S_OK;
}

static BOOL
H264AttributeDiffers(
    _In_ IMFMediaType *Input,
    _In_ IMFMediaType *Output,
    _In_ const GUID *Key,
    _In_ UINT64 Default)
{
    PROPVARIANT Left, Right;
    UINT64 Values[2] = {Default, Default};
    BOOL Differs = FALSE;

    PropVariantInit(&Left);
    PropVariantInit(&Right);
    if (SUCCEEDED(IMFMediaType_GetItem(Input, Key, &Left)))
    {
        Values[0] = Left.vt == VT_UI8 ? Left.uhVal.QuadPart : Left.vt == VT_UI4 ? Left.ulVal : 0;
        if (SUCCEEDED(IMFMediaType_GetItem(Output, Key, &Right)))
            Values[1] = Right.vt == VT_UI8 ? Right.uhVal.QuadPart : Right.vt == VT_UI4 ? Right.ulVal : 0;
        Differs = Values[0] != Values[1];
    }
    PropVariantClear(&Left);
    PropVariantClear(&Right);
    return Differs;
}

static HRESULT
H264CheckInputLocked(
    _In_ H264_TRANSFORM *Transform,
    _In_ IMFMediaType *Type,
    _Out_ H264_FORMAT *Format)
{
    HRESULT hr = H264ReadType(Type, Format);
    LONG Row;
    UINT32 i;

    if (FAILED(hr))
        return hr;
    for (i = 0; i < ARRAYSIZE(InputSubtypes); i++)
    {
        if (IsEqualGUID(&Format->Subtype, InputSubtypes[i]))
            break;
    }
    if (i == ARRAYSIZE(InputSubtypes) || !Format->RateNumerator || !Format->RateDenominator ||
        Format->Width != Transform->Output.Width || Format->Height != Transform->Output.Height ||
        (UINT64)Format->RateNumerator * Transform->Output.RateDenominator !=
        (UINT64)Transform->Output.RateNumerator * Format->RateDenominator ||
        H264AttributeDiffers(Type, Transform->OutputType, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive) ||
        H264AttributeDiffers(Type, Transform->OutputType, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_Wide) ||
        H264AttributeDiffers(Type, Transform->OutputType, &MF_MT_PIXEL_ASPECT_RATIO, (UINT64)1 << 32 | 1))
        return MF_E_INVALIDMEDIATYPE;
    Row = IsEqualGUID(&Format->Subtype, &MFVideoFormat_YUY2) ? 2 * Format->Width : Format->Width;
    if (!Format->Stride)
        Format->Stride = Row;
    return Format->Stride < Row ? MF_E_INVALIDMEDIATYPE : S_OK;
}

static HRESULT
H264CopyType(
    _In_ IMFMediaType *Source,
    _Outptr_ IMFMediaType **Result)
{
    IMFMediaType *Copy;
    HRESULT hr;

    *Result = NULL;
    hr = MFCreateMediaType(&Copy);
    if (FAILED(hr))
        return hr;
    hr = IMFMediaType_CopyAllItems(Source, (IMFAttributes *)Copy);
    if (FAILED(hr))
    {
        IMFMediaType_Release(Copy);
        return hr;
    }
    *Result = Copy;
    return S_OK;
}

static HRESULT WINAPI
H264Transform_SetInputType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType *Type,
    DWORD Flags)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    SIZE_T FrameSize;
    H264_FORMAT Format;
    HRESULT hr = S_OK;
    UINT32 i;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (Flags & ~MFT_SET_TYPE_TEST_ONLY)
        return E_INVALIDARG;
    EnterCriticalSection(&Transform->Lock);
    if (Type && !Transform->OutputType)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else if (Type)
        hr = H264CheckInputLocked(Transform, Type, &Format);
    if (SUCCEEDED(hr) && !(Flags & MFT_SET_TYPE_TEST_ONLY))
    {
        H264ClearInputLocked(Transform);
        if (Type)
        {
            FrameSize = (SIZE_T)Format.Width * Format.Height * 3 / 2;
            for (i = 0; i < H264_QUEUE_DEPTH && SUCCEEDED(hr); i++)
            {
                Transform->Queue[i].Data = HeapAlloc(GetProcessHeap(), 0, FrameSize);
                if (!Transform->Queue[i].Data)
                    hr = E_OUTOFMEMORY;
            }
            if (SUCCEEDED(hr))
                hr = H264CopyType(Type, &Transform->InputType);
            if (SUCCEEDED(hr))
                Transform->Input = Format;
            else
                H264ClearInputLocked(Transform);
        }
    }
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT
H264SetOutputLocked(
    _Inout_ H264_TRANSFORM *Transform,
    _In_ IMFMediaType *Type,
    _In_ const H264_FORMAT *Format)
{
    BYTE Headers[H264_HEADER_SIZE];
    H264_CONFIG Config;
    SYSTEM_INFO System;
    UINT32 Value, Rows = (Format->Height + 15) / 16;
    HRESULT hr;

    memset(&Config, 0, sizeof(Config));
    GetSystemInfo(&System);
    Config.Width = Format->Width;
    Config.Height = Format->Height;
    Config.RateNumerator = Format->RateNumerator;
    Config.RateDenominator = Format->RateDenominator;
    Config.BitRate = Format->BitRate;
    Config.KeyInterval = (UINT32)Transform->Settings[SettingGopSize];
    if (!Config.KeyInterval && SUCCEEDED(IMFMediaType_GetUINT32(Type, &MF_MT_MAX_KEYFRAME_SPACING, &Value)))
        Config.KeyInterval = Value;
    Config.Slices = min(min(System.dwNumberOfProcessors, 8), max(Rows / 4, 1));
    if (SUCCEEDED(IMFMediaType_GetUINT32(Type, &MF_MT_YUV_MATRIX, &Value)))
        Config.Matrix = Value == MFVideoTransferMatrix_BT709 ? H264_MATRIX_BT709 :
                        Value == MFVideoTransferMatrix_BT601 ? H264_MATRIX_BT601 : 0;
    Config.MaxFrameBytes = max(H264_MIN_OUTPUT_SIZE, (Format->Width + 15) / 16 * Rows * H264_OUTPUT_BYTES_PER_MB);
    Config.Run = H264RunParallel;

    H264ClearOutputLocked(Transform);
    Transform->Encoder = H264Create(&Config);
    if (!Transform->Encoder)
        return E_OUTOFMEMORY;
    hr = H264CopyType(Type, &Transform->OutputType);
    if (SUCCEEDED(hr))
        hr = IMFMediaType_SetBlob(Transform->OutputType, &MF_MT_MPEG_SEQUENCE_HEADER, Headers,
                                  H264GetHeaders(Transform->Encoder, Headers));
    if (FAILED(hr))
    {
        H264ClearOutputLocked(Transform);
        return hr;
    }
    Transform->Output = *Format;
    Transform->OutputBytes = Config.MaxFrameBytes;
    Transform->Settings[SettingMeanBitRate] = Format->BitRate;
    Transform->Settings[SettingBufferSize] = (ULONGLONG)Format->BitRate * 3 / 8;
    return S_OK;
}

static HRESULT WINAPI
H264Transform_SetOutputType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType *Type,
    DWORD Flags)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    H264_FORMAT Format;
    UINT32 Interlace;
    HRESULT hr = S_OK;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (Flags & ~MFT_SET_TYPE_TEST_ONLY)
        return E_INVALIDARG;
    if (Type)
    {
        hr = H264ReadType(Type, &Format);
        if (SUCCEEDED(hr) && !IsEqualGUID(&Format.Subtype, &MFVideoFormat_H264))
            hr = MF_E_INVALIDMEDIATYPE;
        if (SUCCEEDED(hr) && !(Flags & MFT_SET_TYPE_TEST_ONLY) &&
            (!Format.RateNumerator || !Format.RateDenominator || !Format.BitRate ||
             FAILED(IMFMediaType_GetUINT32(Type, &MF_MT_INTERLACE_MODE, &Interlace))))
            hr = MF_E_INVALIDMEDIATYPE;
    }
    if (FAILED(hr) || (Flags & MFT_SET_TYPE_TEST_ONLY))
        return hr;
    EnterCriticalSection(&Transform->Lock);
    if (Type)
        hr = H264SetOutputLocked(Transform, Type, &Format);
    else
        H264ClearOutputLocked(Transform);
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT
H264CopyCurrentType(
    _In_ H264_TRANSFORM *Transform,
    _In_ BOOL Output,
    _Outptr_ IMFMediaType **Type)
{
    IMFMediaType *Current;
    HRESULT hr;

    if (!Type)
        return E_POINTER;
    *Type = NULL;
    EnterCriticalSection(&Transform->Lock);
    Current = Output ? Transform->OutputType : Transform->InputType;
    hr = Current ? H264CopyType(Current, Type) : MF_E_TRANSFORM_TYPE_NOT_SET;
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT WINAPI
H264Transform_GetInputCurrentType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType **Type)
{
    return Id ? MF_E_INVALIDSTREAMNUMBER : H264CopyCurrentType(H264FromTransform(Iface), FALSE, Type);
}

static HRESULT WINAPI
H264Transform_GetOutputCurrentType(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaType **Type)
{
    return Id ? MF_E_INVALIDSTREAMNUMBER : H264CopyCurrentType(H264FromTransform(Iface), TRUE, Type);
}

static UINT32
H264DepthLocked(
    _In_ const H264_TRANSFORM *Transform)
{
    return Transform->Settings[SettingLowLatency] ? 1 : H264_QUEUE_DEPTH;
}

static BOOL
H264OutputReadyLocked(
    _In_ const H264_TRANSFORM *Transform)
{
    return Transform->QueueCount >= (Transform->Draining ? 1 : H264DepthLocked(Transform));
}

static HRESULT WINAPI
H264Transform_GetInputStatus(
    IMFTransform *Iface,
    DWORD Id,
    DWORD *Flags)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    HRESULT hr = S_OK;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Flags)
        return E_POINTER;
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->InputType)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else
        *Flags = Transform->Draining || H264OutputReadyLocked(Transform) ? 0 : MFT_INPUT_STATUS_ACCEPT_DATA;
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT WINAPI
H264Transform_GetOutputStatus(
    IMFTransform *Iface,
    DWORD *Flags)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    HRESULT hr = S_OK;

    if (!Flags)
        return E_POINTER;
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->InputType)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else
        *Flags = H264OutputReadyLocked(Transform) ? MFT_OUTPUT_STATUS_SAMPLE_READY : 0;
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT WINAPI
H264Transform_SetOutputBounds(
    IMFTransform *Iface,
    LONGLONG Lower,
    LONGLONG Upper)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264Transform_ProcessEvent(
    IMFTransform *Iface,
    DWORD Id,
    IMFMediaEvent *Event)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264Transform_ProcessMessage(
    IMFTransform *Iface,
    MFT_MESSAGE_TYPE Message,
    ULONG_PTR Parameter)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);

    switch (Message)
    {
        case MFT_MESSAGE_COMMAND_FLUSH:
            EnterCriticalSection(&Transform->Lock);
            H264ResetStreamLocked(Transform);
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

static VOID
H264LoadPlanar(
    _In_ const H264_FORMAT *Format,
    _In_ const BYTE *U,
    _In_ const BYTE *V,
    _Out_ BYTE *Chroma)
{
    UINT32 x, y;

    for (y = 0; y < Format->Height / 2; y++, U += Format->Stride / 2, V += Format->Stride / 2)
    {
        for (x = 0; x < Format->Width / 2; x++)
        {
            *Chroma++ = U[x];
            *Chroma++ = V[x];
        }
    }
}

static VOID
H264LoadFrame(
    _In_ const H264_FORMAT *Format,
    _In_ const BYTE *Data,
    _Out_ BYTE *Out)
{
    BYTE *Chroma = Out + (SIZE_T)Format->Width * Format->Height;
    const BYTE *After = Data + (SIZE_T)Format->Stride * Format->Height;
    SIZE_T Quarter = (SIZE_T)(Format->Stride / 2) * (Format->Height / 2);
    UINT32 x, y;

    if (IsEqualGUID(&Format->Subtype, &MFVideoFormat_YUY2))
    {
        for (y = 0; y < Format->Height; y++, Data += Format->Stride)
        {
            const BYTE *Next = y & 1 ? Data : Data + Format->Stride;
            for (x = 0; x < Format->Width; x += 2)
            {
                *Out++ = Data[2 * x];
                *Out++ = Data[2 * x + 2];
                if (!(y & 1))
                {
                    *Chroma++ = (BYTE)((Data[2 * x + 1] + Next[2 * x + 1] + 1) >> 1);
                    *Chroma++ = (BYTE)((Data[2 * x + 3] + Next[2 * x + 3] + 1) >> 1);
                }
            }
        }
        return;
    }
    for (y = 0; y < Format->Height; y++)
        memcpy(Out + (SIZE_T)y * Format->Width, Data + (SIZE_T)y * Format->Stride, Format->Width);
    if (IsEqualGUID(&Format->Subtype, &MFVideoFormat_IYUV))
        H264LoadPlanar(Format, After, After + Quarter, Chroma);
    else if (IsEqualGUID(&Format->Subtype, &MFVideoFormat_YV12))
        H264LoadPlanar(Format, After + Quarter, After, Chroma);
    else
        for (y = 0; y < Format->Height / 2; y++)
            memcpy(Chroma + (SIZE_T)y * Format->Width, After + (SIZE_T)y * Format->Stride, Format->Width);
}

static HRESULT WINAPI
H264Transform_ProcessInput(
    IMFTransform *Iface,
    DWORD Id,
    IMFSample *Sample,
    DWORD Flags)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    IMFMediaBuffer *Buffer;
    H264_FRAME *Frame;
    SIZE_T Needed;
    DWORD Length;
    BYTE *Data;
    HRESULT hr;

    if (Id)
        return MF_E_INVALIDSTREAMNUMBER;
    if (!Sample)
        return E_POINTER;
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->InputType)
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    else if (Transform->Draining || H264OutputReadyLocked(Transform))
        hr = MF_E_NOTACCEPTING;
    else
        hr = IMFSample_ConvertToContiguousBuffer(Sample, &Buffer);
    if (SUCCEEDED(hr))
    {
        ASSERT(Transform->QueueCount < H264_QUEUE_DEPTH);
        Frame = &Transform->Queue[(Transform->QueueHead + Transform->QueueCount) % H264_QUEUE_DEPTH];
        Needed = (SIZE_T)Transform->Input.Stride * Transform->Input.Height;
        if (!IsEqualGUID(&Transform->Input.Subtype, &MFVideoFormat_YUY2))
            Needed = Needed * 3 / 2;
        hr = IMFMediaBuffer_Lock(Buffer, &Data, NULL, &Length);
        if (SUCCEEDED(hr))
        {
            if (Length < Needed)
                hr = E_INVALIDARG;
            else
                H264LoadFrame(&Transform->Input, Data, Frame->Data);
            IMFMediaBuffer_Unlock(Buffer);
        }
        IMFMediaBuffer_Release(Buffer);
        if (SUCCEEDED(hr))
        {
            Frame->HasTime = SUCCEEDED(IMFSample_GetSampleTime(Sample, &Frame->Time));
            Frame->HasDuration = SUCCEEDED(IMFSample_GetSampleDuration(Sample, &Frame->Duration));
            Transform->QueueCount++;
        }
    }
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT
H264EncodeNextLocked(
    _Inout_ H264_TRANSFORM *Transform,
    _In_ IMFSample *Sample)
{
    H264_FRAME *Frame = &Transform->Queue[Transform->QueueHead];
    H264_PICTURE Picture;
    IMFMediaBuffer *Buffer;
    const BYTE *Encoded;
    DWORD MaxLength;
    UINT32 Size;
    BYTE *Data;
    BOOL Key;
    HRESULT hr;

    hr = IMFSample_ConvertToContiguousBuffer(Sample, &Buffer);
    if (FAILED(hr))
        return hr;
    hr = IMFMediaBuffer_Lock(Buffer, &Data, &MaxLength, NULL);
    if (SUCCEEDED(hr))
    {
        if (MaxLength < Transform->OutputBytes)
        {
            hr = MF_E_BUFFERTOOSMALL;
        }
        else
        {
            Picture.Y = Frame->Data;
            Picture.UV = Frame->Data + (SIZE_T)Transform->Input.Width * Transform->Input.Height;
            Picture.StrideY = Picture.StrideUV = Transform->Input.Width;
            Encoded = H264Encode(Transform->Encoder, &Picture, Transform->Settings[SettingForceKey] != 0, &Key, &Size);
            Transform->Settings[SettingForceKey] = 0;
            Transform->QueueHead = (Transform->QueueHead + 1) % H264_QUEUE_DEPTH;
            Transform->QueueCount--;
            if (Size > MaxLength)
                hr = MF_E_BUFFERTOOSMALL;
            else
                memcpy(Data, Encoded, Size);
        }
        IMFMediaBuffer_Unlock(Buffer);
    }
    if (SUCCEEDED(hr))
        hr = IMFMediaBuffer_SetCurrentLength(Buffer, Size);
    IMFMediaBuffer_Release(Buffer);
    if (SUCCEEDED(hr))
    {
        if (Frame->HasTime)
            IMFSample_SetSampleTime(Sample, Frame->Time);
        if (Frame->HasDuration)
            IMFSample_SetSampleDuration(Sample, Frame->Duration);
        IMFSample_SetUINT32(Sample, &MFSampleExtension_CleanPoint, Key);
    }
    return hr;
}

static HRESULT WINAPI
H264Transform_ProcessOutput(
    IMFTransform *Iface,
    DWORD Flags,
    DWORD Count,
    MFT_OUTPUT_DATA_BUFFER *Samples,
    DWORD *Status)
{
    H264_TRANSFORM *Transform = H264FromTransform(Iface);
    HRESULT hr;

    if (Count != 1 || !Samples || !Status)
        return E_INVALIDARG;
    if (Samples[0].dwStreamID)
        return MF_E_INVALIDSTREAMNUMBER;
    *Status = 0;
    Samples[0].dwStatus = 0;
    EnterCriticalSection(&Transform->Lock);
    if (!Transform->InputType)
    {
        hr = MF_E_TRANSFORM_TYPE_NOT_SET;
    }
    else if (!H264OutputReadyLocked(Transform))
    {
        if (Transform->Draining)
            H264ResetStreamLocked(Transform);
        hr = MF_E_TRANSFORM_NEED_MORE_INPUT;
    }
    else
    {
        hr = Samples[0].pSample ? H264EncodeNextLocked(Transform, Samples[0].pSample) : E_INVALIDARG;
    }
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static const IMFTransformVtbl H264TransformVtbl =
{
    H264Transform_QueryInterface,
    H264Transform_AddRef,
    H264Transform_Release,
    H264Transform_GetStreamLimits,
    H264Transform_GetStreamCount,
    H264Transform_GetStreamIDs,
    H264Transform_GetInputStreamInfo,
    H264Transform_GetOutputStreamInfo,
    H264Transform_GetAttributes,
    H264Transform_GetInputStreamAttributes,
    H264Transform_GetOutputStreamAttributes,
    H264Transform_DeleteInputStream,
    H264Transform_AddInputStreams,
    H264Transform_GetInputAvailableType,
    H264Transform_GetOutputAvailableType,
    H264Transform_SetInputType,
    H264Transform_SetOutputType,
    H264Transform_GetInputCurrentType,
    H264Transform_GetOutputCurrentType,
    H264Transform_GetInputStatus,
    H264Transform_GetOutputStatus,
    H264Transform_SetOutputBounds,
    H264Transform_ProcessEvent,
    H264Transform_ProcessMessage,
    H264Transform_ProcessInput,
    H264Transform_ProcessOutput,
};

static HRESULT WINAPI
H264CodecApi_QueryInterface(
    ICodecAPI *Iface,
    REFIID Iid,
    void **Object)
{
    return IMFTransform_QueryInterface(&H264FromCodecApi(Iface)->IMFTransform_iface, Iid, Object);
}

static ULONG WINAPI
H264CodecApi_AddRef(
    ICodecAPI *Iface)
{
    return IMFTransform_AddRef(&H264FromCodecApi(Iface)->IMFTransform_iface);
}

static ULONG WINAPI
H264CodecApi_Release(
    ICodecAPI *Iface)
{
    return IMFTransform_Release(&H264FromCodecApi(Iface)->IMFTransform_iface);
}

static HRESULT WINAPI
H264CodecApi_IsSupported(
    ICodecAPI *Iface,
    const GUID *Api)
{
    if (!Api)
        return E_POINTER;
    return H264SettingFromGuid(Api) < SettingCount ? S_OK : E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_IsModifiable(
    ICodecAPI *Iface,
    const GUID *Api)
{
    UINT32 Setting;

    if (!Api)
        return E_POINTER;
    Setting = H264SettingFromGuid(Api);
    if (Setting == SettingCount)
        return E_NOTIMPL;
    return SettingInfo[Setting].Writable ? S_OK : S_FALSE;
}

static HRESULT WINAPI
H264CodecApi_GetParameterRange(
    ICodecAPI *Iface,
    const GUID *Api,
    VARIANT *Minimum,
    VARIANT *Maximum,
    VARIANT *Step)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_GetParameterValues(
    ICodecAPI *Iface,
    const GUID *Api,
    VARIANT **Values,
    ULONG *Count)
{
    return E_NOTIMPL;
}

static HRESULT
H264StoreValue(
    _In_ UINT32 Setting,
    _In_ ULONGLONG Stored,
    _Out_ VARIANT *Value)
{
    memset(Value, 0, sizeof(*Value));
    V_VT(Value) = SettingInfo[Setting].Type;
    if (V_VT(Value) == VT_BOOL)
        V_BOOL(Value) = Stored ? VARIANT_TRUE : VARIANT_FALSE;
    else if (V_VT(Value) == VT_UI8)
        V_UI8(Value) = Stored;
    else
        V_UI4(Value) = (ULONG)Stored;
    return S_OK;
}

static HRESULT WINAPI
H264CodecApi_GetDefaultValue(
    ICodecAPI *Iface,
    const GUID *Api,
    VARIANT *Value)
{
    UINT32 Setting;

    if (!Api || !Value)
        return E_POINTER;
    Setting = H264SettingFromGuid(Api);
    return Setting < SettingCount ? H264StoreValue(Setting, SettingInfo[Setting].Default, Value) : E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_GetValue(
    ICodecAPI *Iface,
    const GUID *Api,
    VARIANT *Value)
{
    H264_TRANSFORM *Transform = H264FromCodecApi(Iface);
    UINT32 Setting;
    HRESULT hr;

    if (!Api || !Value)
        return E_POINTER;
    Setting = H264SettingFromGuid(Api);
    if (Setting == SettingCount)
        return E_NOTIMPL;
    EnterCriticalSection(&Transform->Lock);
    hr = H264StoreValue(Setting, Transform->Settings[Setting], Value);
    LeaveCriticalSection(&Transform->Lock);
    return hr;
}

static HRESULT WINAPI
H264CodecApi_SetValue(
    ICodecAPI *Iface,
    const GUID *Api,
    VARIANT *Value)
{
    H264_TRANSFORM *Transform = H264FromCodecApi(Iface);
    ULONGLONG Stored;
    UINT32 Setting;

    if (!Api || !Value)
        return E_POINTER;
    Setting = H264SettingFromGuid(Api);
    if (Setting == SettingCount)
        return E_NOTIMPL;
    if (V_VT(Value) == VT_BOOL)
        Stored = V_BOOL(Value) != VARIANT_FALSE;
    else if (V_VT(Value) == VT_UI4)
        Stored = V_UI4(Value);
    else if (V_VT(Value) == VT_UI8)
        Stored = V_UI8(Value);
    else
        return E_INVALIDARG;
    if (Setting == SettingMeanBitRate && (!Stored || Stored > MAXDWORD))
        return E_INVALIDARG;
    EnterCriticalSection(&Transform->Lock);
    if (SettingInfo[Setting].Writable)
        Transform->Settings[Setting] = Stored;
    if (Setting == SettingMeanBitRate && Transform->Encoder)
        H264SetBitRate(Transform->Encoder, (UINT32)Stored);
    LeaveCriticalSection(&Transform->Lock);
    /* TODO: rate control mode, quality, buffer size, QP, CABAC and B pictures report the defaults but cannot be set */
    return S_OK;
}

static HRESULT WINAPI
H264CodecApi_RegisterForEvent(
    ICodecAPI *Iface,
    const GUID *Api,
    LONG_PTR UserData)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_UnregisterForEvent(
    ICodecAPI *Iface,
    const GUID *Api)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_SetAllDefaults(
    ICodecAPI *Iface)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_SetValueWithNotify(
    ICodecAPI *Iface,
    const GUID *Api,
    VARIANT *Value,
    GUID **Changed,
    ULONG *Count)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_SetAllDefaultsWithNotify(
    ICodecAPI *Iface,
    GUID **Changed,
    ULONG *Count)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_GetAllSettings(
    ICodecAPI *Iface,
    IStream *Stream)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_SetAllSettings(
    ICodecAPI *Iface,
    IStream *Stream)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
H264CodecApi_SetAllSettingsWithNotify(
    ICodecAPI *Iface,
    IStream *Stream,
    GUID **Changed,
    ULONG *Count)
{
    return E_NOTIMPL;
}

static const ICodecAPIVtbl H264CodecApiVtbl =
{
    H264CodecApi_QueryInterface,
    H264CodecApi_AddRef,
    H264CodecApi_Release,
    H264CodecApi_IsSupported,
    H264CodecApi_IsModifiable,
    H264CodecApi_GetParameterRange,
    H264CodecApi_GetParameterValues,
    H264CodecApi_GetDefaultValue,
    H264CodecApi_GetValue,
    H264CodecApi_SetValue,
    H264CodecApi_RegisterForEvent,
    H264CodecApi_UnregisterForEvent,
    H264CodecApi_SetAllDefaults,
    H264CodecApi_SetValueWithNotify,
    H264CodecApi_SetAllDefaultsWithNotify,
    H264CodecApi_GetAllSettings,
    H264CodecApi_SetAllSettings,
    H264CodecApi_SetAllSettingsWithNotify,
};

HRESULT
H264TransformCreate(
    _In_ REFIID Iid,
    _Outptr_ void **Object)
{
    H264_TRANSFORM *Transform;
    HRESULT hr;
    UINT32 i;

    *Object = NULL;
    Transform = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Transform));
    if (!Transform)
        return E_OUTOFMEMORY;
    hr = MFCreateAttributes(&Transform->Attributes, 1);
    if (SUCCEEDED(hr))
        hr = IMFAttributes_SetUINT32(Transform->Attributes, &MFT_ENCODER_SUPPORTS_CONFIG_EVENT, TRUE);
    if (FAILED(hr))
    {
        if (Transform->Attributes)
            IMFAttributes_Release(Transform->Attributes);
        HeapFree(GetProcessHeap(), 0, Transform);
        return hr;
    }
    Transform->IMFTransform_iface.lpVtbl = (IMFTransformVtbl *)&H264TransformVtbl;
    Transform->ICodecAPI_iface.lpVtbl = (ICodecAPIVtbl *)&H264CodecApiVtbl;
    Transform->RefCount = 1;
    for (i = 0; i < SettingCount; i++)
        Transform->Settings[i] = SettingInfo[i].Default;
    InitializeCriticalSection(&Transform->Lock);
    InterlockedIncrement(&H264ObjectCount);

    hr = IMFTransform_QueryInterface(&Transform->IMFTransform_iface, Iid, Object);
    IMFTransform_Release(&Transform->IMFTransform_iface);
    return hr;
}
