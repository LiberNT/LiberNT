/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the system lists the H.264, VP9 and AAC decoder transforms it contains, and only those
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>

/* Follows the FFmpeg configuration of the build, which differs between the native and the 32-bit part */
#ifdef HAVE_DECODERS
#define DECODERS_IN_IMAGE TRUE
#else
#define DECODERS_IN_IMAGE FALSE
#endif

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
    if (!is_reactos())
    {
        if (!Found && IsEqualGUID(Clsid, &ClsidVpxDecoder))
            skip("The VP9 decoder is an optional package of Windows\n");
        else
            ok(Found, "%s: the decoder is not among the %u listed\n", Name, Count);
        return;
    }

    ok(Found == DECODERS_IN_IMAGE, "%s: listed %d among %u, in the image %d\n", Name, Found, Count, DECODERS_IN_IMAGE);
    if (!DECODERS_IN_IMAGE)
    {
        Transform = NULL;
        hr = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Transform);
        ok(FAILED(hr), "%s: created a decoder that the image does not list\n", Name);
        if (Transform)
            IMFTransform_Release(Transform);
    }
}

static HRESULT WINAPI
RegisterWithApi(void)
{
    MFT_REGISTER_TYPE_INFO Input = { MFMediaType_Video, MFVideoFormat_H264 };

    return MFTRegister(CLSID_MSH264DecoderMFT, MFT_CATEGORY_VIDEO_DECODER, (PWSTR)L"Decoder", MFT_ENUM_FLAG_SYNCMFT, 1, &Input, 0, NULL, NULL);
}

/* Registers into a private key, so the registration of the system stays as it is. FALSE if the classes are still redirected. */
static BOOL
CheckRegisteredAgain(HRESULT (WINAPI *Register)(void), const char *Name)
{
    static const WCHAR Decoder[] = L"MediaFoundation\\Transforms\\62ce7e72-4c71-4d20-b15d-452831a87d9d";
    DWORD Value = 0x1234, Size = sizeof(Value), Disposition = 0;
    WCHAR Root[64];
    BOOL Restored = TRUE;
    HKEY Classes, Key;
    HRESULT hr;
    LONG Error;
    GUID Id;

    hr = CoCreateGuid(&Id);
    ok(hr == S_OK, "%s: CoCreateGuid returned 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return TRUE;
    lstrcpyW(Root, L"Software\\");
    StringFromGUID2(&Id, Root + lstrlenW(Root), 39);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Root, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Classes, &Disposition);
    ok(Error == ERROR_SUCCESS && Disposition == REG_CREATED_NEW_KEY, "%s: no private key, error %ld, disposition %lu\n", Name,
       Error, Disposition);
    if (Error != ERROR_SUCCESS)
        return TRUE;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Classes);
        return TRUE;
    }

    Error = RegCreateKeyExW(Classes, Decoder, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "%s: no decoder key, error %ld\n", Name, Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, L"Added", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
        ok(Error == ERROR_SUCCESS, "%s: could not add a value, error %ld\n", Name, Error);
        RegCloseKey(Key);

        Error = RegOverridePredefKey(HKEY_CLASSES_ROOT, Classes);
        ok(Error == ERROR_SUCCESS, "%s: could not redirect the classes, error %ld\n", Name, Error);
        if (Error == ERROR_SUCCESS)
        {
            hr = Register();
            Error = RegOverridePredefKey(HKEY_CLASSES_ROOT, NULL);
            ok(Error == ERROR_SUCCESS, "%s: the classes are still redirected, error %ld\n", Name, Error);
            Restored = Error == ERROR_SUCCESS;
            if (Restored)
            {
                Error = RegGetValueW(HKEY_CLASSES_ROOT, Decoder, L"Added", RRF_RT_REG_DWORD, NULL, NULL, NULL);
                ok(Error == ERROR_FILE_NOT_FOUND, "%s: the private value shows in the classes, error %ld\n", Name, Error);
            }
            ok(hr == S_OK, "%s: the registration returned 0x%lx\n", Name, hr);

            Error = RegGetValueW(Classes, Decoder, L"InputTypes", RRF_RT_REG_BINARY, NULL, NULL, NULL);
            ok(Error == ERROR_SUCCESS, "%s: the decoder was not registered, error %ld\n", Name, Error);
            Value = 0;
            Error = RegGetValueW(Classes, Decoder, L"Added", RRF_RT_REG_DWORD, NULL, &Value, &Size);
            ok(Error == ERROR_SUCCESS && Value == 0x1234, "%s: the added value is gone, error %ld\n", Name, Error);
        }
    }
    RegCloseKey(Classes);
    Error = RegDeleteTreeW(HKEY_CURRENT_USER, Root);
    ok(Error == ERROR_SUCCESS, "%s: could not delete the private key, error %ld\n", Name, Error);
    return Restored;
}

static void
CheckLibraryRegisteredAgain(void)
{
    HRESULT (WINAPI *Register)(void);
    HMODULE Module;

    Module = LoadLibraryW(L"msmpeg2vdec.dll");
    ok(Module != NULL, "msmpeg2vdec.dll did not load, error %lu\n", GetLastError());
    if (!Module)
        return;
    Register = (void *)GetProcAddress(Module, "DllRegisterServer");
    ok(Register != NULL, "msmpeg2vdec.dll does not register itself\n");
    if (Register)
        CheckRegisteredAgain(Register, "msmpeg2vdec");
    FreeLibrary(Module);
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
    if (CheckRegisteredAgain(RegisterWithApi, "MFTRegister") && is_reactos() && DECODERS_IN_IMAGE)
        CheckLibraryRegisteredAgain();

    CoUninitialize();
}
