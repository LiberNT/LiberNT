/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Arguments and order of the calls of spatial audio
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <spatialaudioclient.h>
#include <mmreg.h>

#define ok_hr_is(call, expected) \
    do { HRESULT Hr_ = (call); ok(Hr_ == (expected), #call ": 0x%08lx, expected 0x%08lx\n", Hr_, (HRESULT)(expected)); } while (0)

static IMMDevice *Device;

static WAVEFORMATEX *TestFormats(ISpatialAudioClient *Client)
{
    WAVEFORMATEX Odd = { WAVE_FORMAT_IEEE_FLOAT, 1, 12345, 12345 * 4, 4, 32, 0 };
    IAudioFormatEnumerator *Formats = NULL;
    WAVEFORMATEX *Format = NULL, *Copy = NULL;
    UINT32 Count = 0, Frames = 0, i;

    ok_hr_is(ISpatialAudioClient_GetSupportedAudioObjectFormatEnumerator(Client, &Formats), S_OK);
    if (!Formats)
        return NULL;
    ok_hr_is(IAudioFormatEnumerator_GetCount(Formats, &Count), S_OK);
    ok(Count > 0, "No format\n");
    for (i = 0; i < Count; i++)
    {
        ok_hr_is(IAudioFormatEnumerator_GetFormat(Formats, i, &Format), S_OK);
        ok(Format && Format->nChannels == 1, "An object has one channel, not %u\n", Format ? Format->nChannels : 0);
        if (!Format)
            continue;
        ok_hr_is(ISpatialAudioClient_IsAudioObjectFormatSupported(Client, Format), S_OK);
        ok_hr_is(ISpatialAudioClient_GetMaxFrameCount(Client, Format, &Frames), S_OK);
        ok(Frames > 0, "No frames in a pass\n");
        if (!Copy && (Copy = malloc(sizeof(*Format) + Format->cbSize)))
            CopyMemory(Copy, Format, sizeof(*Format) + Format->cbSize);
    }
    ok_hr_is(ISpatialAudioClient_IsAudioObjectFormatSupported(Client, &Odd), AUDCLNT_E_UNSUPPORTED_FORMAT);
    IAudioFormatEnumerator_Release(Formats);
    return Copy;
}

static void TestPositions(ISpatialAudioClient *Client)
{
    AudioObjectType Native = AudioObjectType_Dynamic;
    float x, y, z;
    UINT32 Dynamic = MAXUINT32;

    ok_hr_is(ISpatialAudioClient_GetStaticObjectPosition(Client, AudioObjectType_Dynamic, &x, &y, &z), E_INVALIDARG);
    ok_hr_is(ISpatialAudioClient_GetStaticObjectPosition(Client, AudioObjectType_None, &x, &y, &z), E_INVALIDARG);
    /* TODO: the positions of the static objects */

    ok_hr_is(ISpatialAudioClient_GetNativeStaticObjectTypeMask(Client, &Native), S_OK);
    ok(!(Native & AudioObjectType_Dynamic), "The native mask 0x%x has the dynamic type\n", Native);
    ok_hr_is(ISpatialAudioClient_GetMaxDynamicObjectCount(Client, &Dynamic), S_OK);
    ok(Dynamic != MAXUINT32, "No count of dynamic objects\n");
    ok_hr_is(ISpatialAudioClient_IsSpatialAudioStreamAvailable(Client, &IID_ISpatialAudioObjectRenderStream, NULL), S_OK);
}

static ISpatialAudioObjectRenderStream *OpenStream(ISpatialAudioClient *Client, const WAVEFORMATEX *Format, HANDLE Event)
{
    SpatialAudioObjectRenderStreamActivationParams Params;
    ISpatialAudioObjectRenderStream *Stream = NULL;
    PROPVARIANT Value;

    ZeroMemory(&Params, sizeof(Params));
    Params.ObjectFormat = Format;
    Params.StaticObjectTypeMask = AudioObjectType_FrontLeft | AudioObjectType_FrontRight | AudioObjectType_FrontCenter;
    Params.Category = AudioCategory_GameEffects;
    Params.EventHandle = Event;
    PropVariantInit(&Value);
    Value.vt = VT_BLOB;
    Value.blob.cbSize = sizeof(Params);
    Value.blob.pBlobData = (BYTE *)&Params;
    ok_hr_is(ISpatialAudioClient_ActivateSpatialAudioStream(Client, &Value, &IID_ISpatialAudioObjectRenderStream, (void **)&Stream), S_OK);
    return Stream;
}

static void TestPass(ISpatialAudioObjectRenderStream *Stream, HANDLE Event, const WAVEFORMATEX *Format)
{
    ISpatialAudioObject *Left = NULL, *Right = NULL, *Idle = NULL, *Other = NULL;
    AudioObjectType Type = AudioObjectType_None;
    UINT32 Dynamic, Frames = 0, Again, Bytes = 0;
    BOOL Active = FALSE;
    BYTE *Data = NULL;

    ok_hr_is(ISpatialAudioObjectRenderStream_ActivateSpatialAudioObject(Stream, AudioObjectType_FrontLeft, &Left), S_OK);
    ok_hr_is(ISpatialAudioObjectRenderStream_ActivateSpatialAudioObject(Stream, AudioObjectType_FrontRight, &Right), S_OK);
    ok_hr_is(ISpatialAudioObjectRenderStream_ActivateSpatialAudioObject(Stream, AudioObjectType_FrontCenter, &Idle), S_OK);
    ok_hr_is(ISpatialAudioObjectRenderStream_ActivateSpatialAudioObject(Stream, AudioObjectType_Dynamic, &Other), SPTLAUDCLNT_E_NO_MORE_OBJECTS);
    if (!Left || !Right || !Idle)
    {
        skip("No objects\n");
        return;
    }
    ok_hr_is(ISpatialAudioObject_GetAudioObjectType(Left, &Type), S_OK);
    ok(Type == AudioObjectType_FrontLeft, "Type 0x%x\n", Type);

    ok_hr_is(ISpatialAudioObjectRenderStream_EndUpdatingAudioObjects(Stream), SPTLAUDCLNT_E_OUT_OF_ORDER);
    ok_hr_is(ISpatialAudioObject_GetBuffer(Left, &Data, &Bytes), SPTLAUDCLNT_E_OUT_OF_ORDER);
    ok_hr_is(ISpatialAudioObject_SetVolume(Left, 0.5f), SPTLAUDCLNT_E_OUT_OF_ORDER);
    ok_hr_is(ISpatialAudioObject_SetEndOfStream(Left, 0), SPTLAUDCLNT_E_OUT_OF_ORDER);

    ok_hr_is(ISpatialAudioObjectRenderStream_Start(Stream), S_OK);
    ok(WaitForSingleObject(Event, 10000) == WAIT_OBJECT_0, "The stream asks for no data\n");
    ok_hr_is(ISpatialAudioObjectRenderStream_BeginUpdatingAudioObjects(Stream, &Dynamic, &Frames), S_OK);
    ok(Frames > 0, "No frames in the pass\n");
    ok_hr_is(ISpatialAudioObjectRenderStream_BeginUpdatingAudioObjects(Stream, &Dynamic, &Again), SPTLAUDCLNT_E_OUT_OF_ORDER);
    ok_hr_is(ISpatialAudioObject_GetBuffer(Left, &Data, &Bytes), S_OK);
    ok(Data && Bytes == Frames * Format->nBlockAlign, "%u bytes at %p for %u frames\n", Bytes, Data, Frames);
    ok_hr_is(ISpatialAudioObject_SetVolume(Left, 0.5f), S_OK);
    ok_hr_is(ISpatialAudioObject_SetPosition(Left, 1.0f, 0.0f, 0.0f), SPTLAUDCLNT_E_PROPERTY_NOT_SUPPORTED);
    ok_hr_is(ISpatialAudioObject_GetBuffer(Right, &Data, &Bytes), S_OK);
    ok_hr_is(ISpatialAudioObject_SetEndOfStream(Right, Frames), S_OK);
    ok_hr_is(ISpatialAudioObject_SetEndOfStream(Right, Frames), SPTLAUDCLNT_E_RESOURCES_INVALIDATED);
    ok_hr_is(ISpatialAudioObjectRenderStream_EndUpdatingAudioObjects(Stream), S_OK);
    ok_hr_is(ISpatialAudioObjectRenderStream_EndUpdatingAudioObjects(Stream), SPTLAUDCLNT_E_OUT_OF_ORDER);

    ok_hr_is(ISpatialAudioObject_IsActive(Left, &Active), S_OK);
    ok(Active, "The object that goes on is not active\n");
    ok_hr_is(ISpatialAudioObject_IsActive(Right, &Active), S_OK);
    ok(!Active, "The object that ended is active\n");
    ok_hr_is(ISpatialAudioObject_IsActive(Idle, &Active), S_OK);
    ok(Active, "The object that never had data is not active\n");

    /* An object whose buffer nobody asks for in a pass ends with it */
    ok(WaitForSingleObject(Event, 10000) == WAIT_OBJECT_0, "The stream asks for no more data\n");
    ok_hr_is(ISpatialAudioObjectRenderStream_BeginUpdatingAudioObjects(Stream, &Dynamic, &Frames), S_OK);
    ok_hr_is(ISpatialAudioObject_GetBuffer(Right, &Data, &Bytes), SPTLAUDCLNT_E_RESOURCES_INVALIDATED);
    ok_hr_is(ISpatialAudioObjectRenderStream_EndUpdatingAudioObjects(Stream), S_OK);
    ok_hr_is(ISpatialAudioObject_IsActive(Left, &Active), S_OK);
    ok(!Active, "The object without data is active\n");
    ok_hr_is(ISpatialAudioObjectRenderStream_Stop(Stream), S_OK);
    ISpatialAudioObject_Release(Left);
    ISpatialAudioObject_Release(Right);
    ISpatialAudioObject_Release(Idle);
}

START_TEST(spatialrules)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    ISpatialAudioObjectRenderStream *Stream;
    ISpatialAudioClient *Client = NULL;
    WAVEFORMATEX *Format;
    HANDLE Event;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&Enumerator);
    ok(hr == S_OK, "The enumerator: 0x%08lx\n", hr);
    if (!Enumerator)
        return;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
    if (hr != S_OK)
    {
        skip("No render endpoint: 0x%08lx\n", hr);
        IMMDeviceEnumerator_Release(Enumerator);
        return;
    }
    ok_hr_is(IMMDevice_Activate(Device, &IID_ISpatialAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&Client), S_OK);
    if (Client)
    {
        Format = TestFormats(Client);
        TestPositions(Client);
        Event = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (Format && (Stream = OpenStream(Client, Format, Event)))
        {
            TestPass(Stream, Event, Format);
            ISpatialAudioObjectRenderStream_Release(Stream);
        }
        CloseHandle(Event);
        free(Format);
        ISpatialAudioClient_Release(Client);
    }
    IMMDevice_Release(Device);
    IMMDeviceEnumerator_Release(Enumerator);
    CoUninitialize();
}
