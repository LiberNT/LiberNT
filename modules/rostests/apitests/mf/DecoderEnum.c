/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the system lists its H.264, VP9 and AAC decoder transforms and can create them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>

#ifndef SL_E_LICENSE_FILE_NOT_INSTALLED
#define SL_E_LICENSE_FILE_NOT_INSTALLED _HRESULT_TYPEDEF_(0xC004F011L)
#endif

static const CLSID ClsidVpxDecoder = { 0xe3aaf548, 0xc9a4, 0x4c6e, { 0x23, 0x4d, 0x5a, 0xda, 0x37, 0x4b, 0x00, 0x00 } };

static void
CheckListed(const CLSID *Clsid, const char *Name, const GUID *Category, const GUID *Major, const GUID *Subtype)
{
    MFT_REGISTER_TYPE_INFO Input = { *Major, *Subtype };
    IMFActivate **Activates = NULL;
    UINT32 Count = 0, Index;
    IMFTransform *Transform;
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
            Transform = NULL;
            hr = IMFActivate_ActivateObject(Activates[Index], &IID_IMFTransform, (void **)&Transform);
            if (hr == SL_E_LICENSE_FILE_NOT_INSTALLED)
            {
                skip("%s: no codec license is installed\n", Name);
            }
            else
            {
                ok(hr == S_OK, "%s: ActivateObject returned 0x%lx\n", Name, hr);
                ok(Transform != NULL, "%s: no transform\n", Name);
            }
            if (Transform)
                IMFTransform_Release(Transform);
            IMFActivate_ShutdownObject(Activates[Index]);
        }
        IMFActivate_Release(Activates[Index]);
    }
    CoTaskMemFree(Activates);
    if (!Found && !is_reactos() && IsEqualGUID(Clsid, &ClsidVpxDecoder))
        skip("The VP9 decoder is an optional package of Windows\n");
    else
        ok(Found, "%s: the decoder is not among the %u listed\n", Name, Count);
}

START_TEST(DecoderEnum)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK || hr == S_FALSE, "CoInitializeEx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    CheckListed(&CLSID_MSH264DecoderMFT, "H.264", &MFT_CATEGORY_VIDEO_DECODER, &MFMediaType_Video, &MFVideoFormat_H264);
    CheckListed(&ClsidVpxDecoder, "VP9", &MFT_CATEGORY_VIDEO_DECODER, &MFMediaType_Video, &MFVideoFormat_VP90);
    CheckListed(&CLSID_MSAACDecMFT, "AAC", &MFT_CATEGORY_AUDIO_DECODER, &MFMediaType_Audio, &MFAudioFormat_AAC);

    CoUninitialize();
}
