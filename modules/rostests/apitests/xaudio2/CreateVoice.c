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
    static const struct
    {
        WORD Channels;
        HRESULT Result;
    } Sources[] =
    {
        { 0, XAUDIO2_E_INVALID_CALL },
        { 1, S_OK },
        { 2, S_OK },
        { XAUDIO2_MAX_AUDIO_CHANNELS, S_OK },
        { XAUDIO2_MAX_AUDIO_CHANNELS + 1, XAUDIO2_E_INVALID_CALL },
        { 1000, XAUDIO2_E_INVALID_CALL },
    };
    WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    PFN_XAUDIO2_CREATE pXAudio2Create;
    IXAudio2MasteringVoice *Mastering;
    IXAudio2SourceVoice *Source;
    IXAudio2 *Engine = NULL;
    HMODULE Module;
    HRESULT hr;
    ULONG i;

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
        for (i = 0; i < _countof(Sources); i++)
        {
            Format.nChannels = Sources[i].Channels;
            Format.nBlockAlign = Format.nChannels * sizeof(SHORT);
            Format.nAvgBytesPerSec = Format.nSamplesPerSec * Format.nBlockAlign;
            Source = UNTOUCHED;
            hr = IXAudio2_CreateSourceVoice(Engine, &Source, &Format, 0, 1.0f, NULL, NULL, NULL);
            ok(hr == Sources[i].Result, "%u channels: 0x%lx\n", Sources[i].Channels, hr);
            if (FAILED(Sources[i].Result))
                ok(Source == UNTOUCHED, "%u channels: The voice is %p\n", Sources[i].Channels, Source);
            else
                ok(Source && Source != UNTOUCHED, "%u channels: The voice is %p\n", Sources[i].Channels, Source);
            if (Source && Source != UNTOUCHED)
                IXAudio2SourceVoice_DestroyVoice(Source);
        }
        if (Mastering && Mastering != UNTOUCHED)
            IXAudio2MasteringVoice_DestroyVoice(Mastering);
    }

    IXAudio2_Release(Engine);
    CoUninitialize();
}
