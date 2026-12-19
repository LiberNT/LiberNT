/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which format the shared mode of an endpoint runs at
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <initguid.h>
#include <ks.h>
#include <ksmedia.h>
#include <libernt/mmdevdefault.h>

static const PROPERTYKEY DeviceFormatKey =
    { { 0xf19f064d, 0x082c, 0x4e27, { 0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c } }, 0 };

static VOID
SetPcmFormat(WAVEFORMATEXTENSIBLE *Format, DWORD Rate, WORD Bits, WORD Channels)
{
    ZeroMemory(Format, sizeof(*Format));
    Format->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    Format->Format.nChannels = Channels;
    Format->Format.nSamplesPerSec = Rate;
    Format->Format.wBitsPerSample = Bits;
    Format->Format.nBlockAlign = Channels * Bits / 8;
    Format->Format.nAvgBytesPerSec = Rate * Format->Format.nBlockAlign;
    Format->Format.cbSize = sizeof(*Format) - sizeof(Format->Format);
    Format->Samples.wValidBitsPerSample = Bits;
    Format->dwChannelMask = Channels == 1 ? SPEAKER_FRONT_CENTER : SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    Format->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
}

static VOID
SetPcmFormatValid(WAVEFORMATEXTENSIBLE *Format, DWORD Rate, WORD ContainerBits, WORD ValidBits, WORD Channels)
{
    SetPcmFormat(Format, Rate, ContainerBits, Channels);
    Format->Samples.wValidBitsPerSample = ValidBits;
}

static HRESULT
GetMix(IMMDevice *Device, WAVEFORMATEX **Mix)
{
    IAudioClient *Client;
    HRESULT hr;

    *Mix = NULL;
    hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&Client);
    if (FAILED(hr))
        return hr;
    hr = IAudioClient_GetMixFormat(Client, Mix);
    IAudioClient_Release(Client);
    return hr;
}

/* Another format the device accepts than the current mix: other rate first, else the other channel count */
static BOOL
FindOtherFormat(IMMDevice *Device, const WAVEFORMATEX *Mix, WAVEFORMATEXTENSIBLE *Other)
{
    static const DWORD Rates[] = { 44100, 48000, 22050, 96000, 11025 };
    IAudioClient *Client;
    WORD Channels;
    UINT Index;
    BOOL Found = FALSE;

    if (FAILED(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&Client)))
        return FALSE;
    for (Channels = Mix->nChannels; !Found && Channels >= 1; Channels--)
    {
        for (Index = 0; !Found && Index < ARRAYSIZE(Rates); Index++)
        {
            if (Channels == Mix->nChannels && Rates[Index] == Mix->nSamplesPerSec)
                continue;
            SetPcmFormat(Other, Rates[Index], 16, Channels);
            Found = IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_EXCLUSIVE, &Other->Format, NULL) == S_OK;
        }
    }
    IAudioClient_Release(Client);
    return Found;
}

/* Open a shared stream on the device at the mix format and keep it open */
static HRESULT
OpenSharedStream(IMMDevice *Device, IAudioClient **Client)
{
    WAVEFORMATEX *Mix;
    HRESULT hr;

    *Client = NULL;
    hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)Client);
    if (FAILED(hr))
        return hr;
    hr = IAudioClient_GetMixFormat(*Client, &Mix);
    if (SUCCEEDED(hr))
    {
        hr = IAudioClient_Initialize(*Client, AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, Mix, NULL);
        CoTaskMemFree(Mix);
    }
    if (FAILED(hr))
    {
        IAudioClient_Release(*Client);
        *Client = NULL;
    }
    return hr;
}

static DWORD
MixRate(IMMDevice *Device)
{
    WAVEFORMATEX *Mix;
    DWORD Rate = 0;
    HRESULT hr;

    hr = GetMix(Device, &Mix);
    ok(hr == S_OK, "GetMixFormat returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Rate = Mix->nSamplesPerSec;
        CoTaskMemFree(Mix);
    }
    return Rate;
}

/* Writing PKEY_AudioEngine_DeviceFormat does not move the audio engine */
static VOID
TestProperty(IMMDevice *Device, const WAVEFORMATEX *Mix, const WAVEFORMATEXTENSIBLE *Other)
{
    IPropertyStore *Store;
    PROPVARIANT Saved, Value;
    DWORD Rate;
    HRESULT hr;

    hr = IMMDevice_OpenPropertyStore(Device, STGM_READWRITE, &Store);
    if (FAILED(hr))
    {
        skip("Cannot write the endpoint properties (0x%08lx); the test needs administrator rights\n", hr);
        return;
    }
    PropVariantInit(&Saved);
    hr = IPropertyStore_GetValue(Store, &DeviceFormatKey, &Saved);
    ok(hr == S_OK, "GetValue returned 0x%08lx\n", hr);
    ok(Saved.vt == VT_BLOB, "PKEY_AudioEngine_DeviceFormat: vt %u\n", Saved.vt);
    if (Saved.vt == VT_BLOB)
    {
        PropVariantInit(&Value);
        Value.vt = VT_BLOB;
        Value.blob.cbSize = sizeof(*Other);
        Value.blob.pBlobData = (BYTE *)Other;
        hr = IPropertyStore_SetValue(Store, &DeviceFormatKey, &Value);
        ok(hr == S_OK, "SetValue returned 0x%08lx\n", hr);
        Rate = MixRate(Device);
        ok(Rate == Mix->nSamplesPerSec, "mix rate %lu, expected %lu\n", Rate, Mix->nSamplesPerSec);
        hr = IPropertyStore_SetValue(Store, &DeviceFormatKey, &Saved);
        ok(hr == S_OK, "SetValue returned 0x%08lx\n", hr);
    }
    PropVariantClear(&Saved);
    IPropertyStore_Release(Store);
}

static VOID
CheckChoice(IMMDevice *Device, LPCWSTR Id, const WAVEFORMATEXTENSIBLE *Choice, DWORD Expected, PCSTR What)
{
    DWORD Rate;
    LONG Error;

    Error = MMDevSetDeviceFormat(Id, Choice);
    ok(Error == ERROR_SUCCESS, "%s: MMDevSetDeviceFormat returned %ld\n", What, Error);
    Rate = MixRate(Device);
    ok(Rate == Expected, "%s: mix rate %lu, expected %lu\n", What, Rate, Expected);
}

/* The choice of the user decides the shared format, and applies once no stream runs on the endpoint */
static VOID
TestChoice(IMMDevice *Device, LPCWSTR Id, EDataFlow Flow)
{
    static const WORD Depths[][2] = { { 32, 24 }, { 32, 32 } };
    WAVEFORMATEXTENSIBLE Saved, Other, Format;
    IAudioClient *First, *Second, *Client = NULL;
    WAVEFORMATEX *Mix;
    DWORD Default;
    BOOL HadChoice;
    UINT Index;
    HRESULT hr;

    HadChoice = MMDevGetDeviceFormat(Id, &Saved) == ERROR_SUCCESS;
    ok(MMDevSetDeviceFormat(Id, NULL) == ERROR_SUCCESS, "cannot clear the choice\n");
    hr = GetMix(Device, &Mix);
    ok(hr == S_OK, "GetMixFormat returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    Default = Mix->nSamplesPerSec;
    if (!FindOtherFormat(Device, Mix, &Other) || Other.Format.nSamplesPerSec == Default)
    {
        skip("Flow %u endpoint offers no second rate\n", Flow);
        goto done;
    }

    CheckChoice(Device, Id, &Other, Other.Format.nSamplesPerSec, "another rate");
    hr = OpenSharedStream(Device, &First);
    ok(hr == S_OK, "a stream at the chosen rate returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckChoice(Device, Id, NULL, Other.Format.nSamplesPerSec, "a change under an open stream");
        hr = OpenSharedStream(Device, &Second);
        ok(hr == S_OK, "a second stream after the change returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
            IAudioClient_Release(Second);
        IAudioClient_Release(First);
    }
    CheckChoice(Device, Id, NULL, Default, "no choice");

    SetPcmFormat(&Format, 12345, 16, Mix->nChannels);
    CheckChoice(Device, Id, &Format, Default, "a rate the device does not have");
    Format = Other;
    Format.Format.nBlockAlign++;
    CheckChoice(Device, Id, &Format, Default, "a malformed format");

    hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&Client);
    ok(hr == S_OK, "Activate returned 0x%08lx\n", hr);
    for (Index = 0; SUCCEEDED(hr) && Index < ARRAYSIZE(Depths); Index++)
    {
        SetPcmFormatValid(&Format, Other.Format.nSamplesPerSec, Depths[Index][0], Depths[Index][1], Mix->nChannels);
        if (IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_EXCLUSIVE, &Format.Format, NULL) != S_OK)
        {
            CheckChoice(Device, Id, &Format, Default, "a depth the device does not have");
            continue;
        }
        CheckChoice(Device, Id, &Format, Other.Format.nSamplesPerSec, "another depth");
        hr = OpenSharedStream(Device, &First);
        ok(hr == S_OK, "a stream at %u bits returned 0x%08lx\n", Depths[Index][1], hr);
        if (SUCCEEDED(hr))
            IAudioClient_Release(First);
    }
    if (Client)
        IAudioClient_Release(Client);

done:
    ok(MMDevSetDeviceFormat(Id, HadChoice ? &Saved : NULL) == ERROR_SUCCESS, "cannot restore the choice\n");
    CoTaskMemFree(Mix);
}

static VOID
TestEndpoint(IMMDevice *Device, EDataFlow Flow)
{
    WAVEFORMATEXTENSIBLE Other;
    WAVEFORMATEX *Mix;
    LPWSTR Id;
    HRESULT hr;

    hr = GetMix(Device, &Mix);
    ok(hr == S_OK, "GetMixFormat returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    if (FindOtherFormat(Device, Mix, &Other))
        TestProperty(Device, Mix, &Other);
    else
        skip("Flow %u endpoint offers no second format\n", Flow);
    CoTaskMemFree(Mix);
    if (!is_reactos())
        return;
    hr = IMMDevice_GetId(Device, &Id);
    ok(hr == S_OK, "GetId returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestChoice(Device, Id, Flow);
        CoTaskMemFree(Id);
    }
}

START_TEST(deviceformat)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDevice *Device;
    EDataFlow Flow;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IMMDeviceEnumerator, (void **)&Enumerator);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    for (Flow = eRender; SUCCEEDED(hr) && Flow <= eCapture; Flow++)
    {
        if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, Flow, eConsole, &Device)))
        {
            skip("No default endpoint for flow %u\n", Flow);
            continue;
        }
        TestEndpoint(Device, Flow);
        IMMDevice_Release(Device);
    }
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
    CoUninitialize();
}
