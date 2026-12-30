/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the results of XAudio2 when a voice cannot be created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <xaudio2.h>

#define UNTOUCHED ((void *)(ULONG_PTR)0x1234)

typedef HRESULT (WINAPI *PFN_XAUDIO2_CREATE)(IXAudio2 **, UINT32, UINT32);

START_TEST(CreateVoice)
{
    WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 0, 44100, 176400, 4, 16, 0 };
    PFN_XAUDIO2_CREATE pXAudio2Create;
    IXAudio2MasteringVoice *Mastering;
    IXAudio2SourceVoice *Source;
    IXAudio2 *Engine = NULL;
    HMODULE Module;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Module = LoadLibraryW(L"xaudio2_9.dll");
    pXAudio2Create = (PFN_XAUDIO2_CREATE)GetProcAddress(Module, "XAudio2Create");
    if (!pXAudio2Create)
    {
        skip("XAudio2Create is missing\n");
        return;
    }
    hr = pXAudio2Create(&Engine, 0, 1);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    Mastering = UNTOUCHED;
    hr = IXAudio2_CreateMasteringVoice(Engine, &Mastering, 1000, 0, 0, NULL, NULL, AudioCategory_GameEffects);
    ok_hex(hr, XAUDIO2_E_INVALID_CALL);
    ok(Mastering == UNTOUCHED, "The voice is %p\n", Mastering);

    Source = UNTOUCHED;
    hr = IXAudio2_CreateSourceVoice(Engine, &Source, &Format, 0, 1.0f, NULL, NULL, NULL);
    ok_hex(hr, XAUDIO2_E_INVALID_CALL);
    ok(Source == UNTOUCHED, "The voice is %p\n", Source);

    Mastering = UNTOUCHED;
    hr = IXAudio2_CreateMasteringVoice(Engine, &Mastering, 0, 0, 0, NULL, NULL, AudioCategory_GameEffects);
    if (waveOutGetNumDevs() == 0)
    {
        ok_hex(hr, HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
        ok(Mastering == UNTOUCHED, "The voice is %p\n", Mastering);
    }
    else
    {
        ok_hex(hr, S_OK);
        ok(Mastering != NULL && Mastering != UNTOUCHED, "The voice is %p\n", Mastering);
        if (SUCCEEDED(hr))
            IXAudio2MasteringVoice_DestroyVoice(Mastering);
    }

    IXAudio2_Release(Engine);
    CoUninitialize();
}
