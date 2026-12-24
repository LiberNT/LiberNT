/*
 * PROJECT:     LiberNT Windows Media Audio decoder
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Class factory and registration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gst_private.h"

#include "dmoreg.h"
#include "mfapi.h"
#include "mftransform.h"
#include "rpcproxy.h"
#include "wmcodecdsp.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmadec);

static HRESULT WINAPI class_factory_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IClassFactory))
    {
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
    return E_NOINTERFACE;
}

static ULONG WINAPI class_factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI class_factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI class_factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **out)
{
    IUnknown *unknown;
    HRESULT hr;

    TRACE("iface %p, outer %p, iid %s, out %p.\n", iface, outer, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (outer && !IsEqualGUID(iid, &IID_IUnknown))
        return E_NOINTERFACE;

    if (SUCCEEDED(hr = wma_decoder_create(outer, &unknown)))
    {
        hr = IUnknown_QueryInterface(unknown, iid, out);
        IUnknown_Release(unknown);
    }
    return hr;
}

static HRESULT WINAPI class_factory_LockServer(IClassFactory *iface, BOOL lock)
{
    return S_OK;
}

static const IClassFactoryVtbl class_factory_vtbl =
{
    class_factory_QueryInterface,
    class_factory_AddRef,
    class_factory_Release,
    class_factory_CreateInstance,
    class_factory_LockServer,
};

static IClassFactory wma_decoder_factory = {&class_factory_vtbl};

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    TRACE("clsid %s, iid %s, out %p.\n", debugstr_guid(clsid), debugstr_guid(iid), out);

    if (IsEqualGUID(clsid, &CLSID_CWMADecMediaObject))
        return IClassFactory_QueryInterface(&wma_decoder_factory, iid, out);

    *out = NULL;
    FIXME("Unknown class %s.\n", debugstr_guid(clsid));
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllRegisterServer(void)
{
    static const GUID *const inputs[] =
    {
        &MEDIASUBTYPE_MSAUDIO1, &MFAudioFormat_WMAudioV8, &MFAudioFormat_WMAudioV9, &MFAudioFormat_WMAudio_Lossless,
    };
    static const GUID *const outputs[] = {&MFAudioFormat_PCM, &MFAudioFormat_Float};
    MFT_REGISTER_TYPE_INFO mft_inputs[ARRAY_SIZE(inputs)], mft_outputs[ARRAY_SIZE(outputs)];
    DMO_PARTIAL_MEDIATYPE dmo_inputs[ARRAY_SIZE(inputs)], dmo_outputs[ARRAY_SIZE(outputs)];
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(inputs); ++i)
    {
        mft_inputs[i].guidMajorType = dmo_inputs[i].type = MFMediaType_Audio;
        mft_inputs[i].guidSubtype = dmo_inputs[i].subtype = *inputs[i];
    }
    for (i = 0; i < ARRAY_SIZE(outputs); ++i)
    {
        mft_outputs[i].guidMajorType = dmo_outputs[i].type = MFMediaType_Audio;
        mft_outputs[i].guidSubtype = dmo_outputs[i].subtype = *outputs[i];
    }

    if (FAILED(hr = DMORegister(L"WMAudio Decoder DMO", &CLSID_CWMADecMediaObject, &DMOCATEGORY_AUDIO_DECODER,
            0, ARRAY_SIZE(inputs), dmo_inputs, ARRAY_SIZE(outputs), dmo_outputs)))
        return hr;
    if (FAILED(hr = MFTRegister(CLSID_CWMADecMediaObject, MFT_CATEGORY_AUDIO_DECODER, (WCHAR *)L"WMAudio Decoder MFT",
            0, ARRAY_SIZE(inputs), mft_inputs, ARRAY_SIZE(outputs), mft_outputs, NULL)))
        return hr;
    return __wine_register_resources();
}

HRESULT WINAPI DllUnregisterServer(void)
{
    HRESULT hr;

    if (FAILED(hr = DMOUnregister(&CLSID_CWMADecMediaObject, &DMOCATEGORY_AUDIO_DECODER)))
        return hr;
    if (FAILED(hr = MFTUnregister(CLSID_CWMADecMediaObject)))
        return hr;
    return __wine_unregister_resources();
}
