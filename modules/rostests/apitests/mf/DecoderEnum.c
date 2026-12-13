/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the system lists its H.264 and AAC decoder transforms
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>

static void
CheckListed(const CLSID *Clsid, const char *Name, const GUID *Category, const GUID *Major, const GUID *Subtype)
{
    MFT_REGISTER_TYPE_INFO Input = { *Major, *Subtype };
    IMFActivate **Activates = NULL;
    UINT32 Count = 0, Index;
    BOOL Found = FALSE;
    GUID Value;
    HRESULT hr;

    hr = MFTEnumEx(*Category, MFT_ENUM_FLAG_SYNCMFT, &Input, NULL, &Activates, &Count);
    ok(hr == S_OK, "%s: MFTEnumEx returned 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return;

    for (Index = 0; Index < Count; Index++)
    {
        if (SUCCEEDED(IMFActivate_GetGUID(Activates[Index], &MFT_TRANSFORM_CLSID_Attribute, &Value)) &&
            IsEqualGUID(&Value, Clsid))
        {
            Found = TRUE;
        }
        IMFActivate_Release(Activates[Index]);
    }
    CoTaskMemFree(Activates);
    ok(Found, "%s: the decoder is not among the %u listed\n", Name, Count);
}

START_TEST(DecoderEnum)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);

    CheckListed(&CLSID_MSH264DecoderMFT, "H.264", &MFT_CATEGORY_VIDEO_DECODER, &MFMediaType_Video, &MFVideoFormat_H264);
    CheckListed(&CLSID_MSAACDecMFT, "AAC", &MFT_CATEGORY_AUDIO_DECODER, &MFMediaType_Audio, &MFAudioFormat_AAC);

    CoUninitialize();
}
