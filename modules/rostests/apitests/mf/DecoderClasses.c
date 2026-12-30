/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the H.264, AAC and VP9 decoder transforms are registered and created
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>

static void
CheckDecoder(const CLSID *Clsid, const char *Name, const GUID *Major, const GUID *Subtype)
{
    IMFMediaType *Type;
    IMFTransform *Transform;
    BOOL Found = FALSE;
    DWORD Index;
    GUID Value;
    HRESULT hr;

    hr = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Transform);
    ok(hr == S_OK, "%s: CoCreateInstance returned 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return;

    for (Index = 0; !Found && SUCCEEDED(IMFTransform_GetInputAvailableType(Transform, 0, Index, &Type)); Index++)
    {
        if (SUCCEEDED(IMFMediaType_GetGUID(Type, &MF_MT_MAJOR_TYPE, &Value)) && IsEqualGUID(&Value, Major) &&
            SUCCEEDED(IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Value)) && IsEqualGUID(&Value, Subtype))
        {
            Found = TRUE;
        }
        IMFMediaType_Release(Type);
    }
    ok(Found, "%s: the decoder does not offer its input subtype\n", Name);

    IMFTransform_Release(Transform);
}

static void
CheckEnumerated(const CLSID *Clsid, const char *Name, const GUID *Category, const GUID *Major, const GUID *Subtype)
{
    MFT_REGISTER_TYPE_INFO Input = { *Major, *Subtype };
    IMFActivate **Activates = NULL;
    UINT32 Count = 0, Index;
    BOOL Found = FALSE;
    GUID Value;
    HRESULT hr;

    hr = MFTEnumEx(*Category, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_LOCALMFT | MFT_ENUM_FLAG_SORTANDFILTER,
                   &Input, NULL, &Activates, &Count);
    ok(hr == S_OK, "%s: MFTEnumEx returned 0x%lx\n", Name, hr);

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
    ok(Found, "%s: MFTEnumEx did not list the decoder among %u\n", Name, Count);
}

START_TEST(DecoderClasses)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok(hr == S_OK, "MFStartup returned 0x%lx\n", hr);

    CheckDecoder(&CLSID_MSH264DecoderMFT, "H.264", &MFMediaType_Video, &MFVideoFormat_H264);
    CheckDecoder(&CLSID_MSAACDecMFT, "AAC", &MFMediaType_Audio, &MFAudioFormat_AAC);
    CheckDecoder(&CLSID_MSVPxDecoder, "VP9", &MFMediaType_Video, &MFVideoFormat_VP90);

    CheckEnumerated(&CLSID_MSH264DecoderMFT, "H.264", &MFT_CATEGORY_VIDEO_DECODER, &MFMediaType_Video, &MFVideoFormat_H264);
    CheckEnumerated(&CLSID_MSAACDecMFT, "AAC", &MFT_CATEGORY_AUDIO_DECODER, &MFMediaType_Audio, &MFAudioFormat_AAC);
    CheckEnumerated(&CLSID_MSVPxDecoder, "VP9", &MFT_CATEGORY_VIDEO_DECODER, &MFMediaType_Video, &MFVideoFormat_VP90);

    MFShutdown();
    CoUninitialize();
}
