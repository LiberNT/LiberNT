/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only mono PCM waves with 8 or 16 bits and valid offsets are downloaded, whatever their block alignment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <mmreg.h>
#include <initguid.h>
#include <dmusici.h>
#include <dmusics.h>
#include <dmerror.h>

#define DATA_SIZE 64

typedef HRESULT (WINAPI *PFN_GET_CLASS_OBJECT)(REFCLSID, REFIID, void **);

typedef struct _WAVE_DOWNLOAD
{
    DMUS_DOWNLOADINFO Info;
    ULONG Offsets[2];
    DMUS_WAVE Wave;
    ULONG DataSize;
    BYTE Data[DATA_SIZE];
    BYTE Behind[64];
} WAVE_DOWNLOAD;

typedef struct _TEST_CASE
{
    const char *Name;
    WORD Tag;
    WORD Channels;
    WORD Bits;
    WORD BlockAlign;
    ULONG DataIndex;
    ULONG DataOffset;
    HRESULT Result;
} TEST_CASE;

static
IDirectMusicSynth *
CreateSynth(VOID)
{
    PFN_GET_CLASS_OBJECT GetClass;
    DMUS_PORTPARAMS Params;
    IDirectMusicSynth *Synth = NULL;
    IClassFactory *Factory;
    HRESULT Result;

    GetClass = (PFN_GET_CLASS_OBJECT)GetProcAddress(LoadLibraryW(L"dmsynth.dll"), "DllGetClassObject");
    if (!GetClass)
        return NULL;
    Result = GetClass(&CLSID_DirectMusicSynth, &IID_IClassFactory, (void **)&Factory);
    ok(Result == S_OK, "No class factory, result 0x%lx\n", Result);
    if (Result != S_OK)
        return NULL;
    Result = IClassFactory_CreateInstance(Factory, NULL, &IID_IDirectMusicSynth, (void **)&Synth);
    ok(Result == S_OK, "No synthesizer, result 0x%lx\n", Result);
    IClassFactory_Release(Factory);
    if (Result != S_OK)
        return NULL;

    ZeroMemory(&Params, sizeof(Params));
    Params.dwSize = sizeof(Params);
    Result = IDirectMusicSynth_Open(Synth, &Params);
    ok(Result == S_OK, "Open returned 0x%lx\n", Result);
    return Synth;
}

START_TEST(WaveDownload)
{
    static const ULONG Data = FIELD_OFFSET(WAVE_DOWNLOAD, DataSize), End = FIELD_OFFSET(WAVE_DOWNLOAD, Behind);
    const TEST_CASE Cases[] =
    {
        { "8 bits", WAVE_FORMAT_PCM, 1, 8, 1, 1, Data, S_OK },
        { "16 bits", WAVE_FORMAT_PCM, 1, 16, 2, 1, Data, S_OK },
        { "8 bits without a block alignment", WAVE_FORMAT_PCM, 1, 8, 0, 1, Data, S_OK },
        { "16 bits without a block alignment", WAVE_FORMAT_PCM, 1, 16, 0, 1, Data, S_OK },
        { "8 bits aligned to 2 bytes", WAVE_FORMAT_PCM, 1, 8, 2, 1, Data, S_OK },
        { "16 bits aligned to 4 bytes", WAVE_FORMAT_PCM, 1, 16, 4, 1, Data, S_OK },
        { "u-law", WAVE_FORMAT_MULAW, 1, 8, 1, 1, Data, DMUS_E_NOTPCM },
        { "two channels", WAVE_FORMAT_PCM, 2, 16, 4, 1, Data, DMUS_E_NOTMONO },
        { "no channel", WAVE_FORMAT_PCM, 0, 16, 2, 1, Data, DMUS_E_NOTMONO },
        { "24 bits", WAVE_FORMAT_PCM, 1, 24, 3, 1, Data, DMUS_E_BADWAVE },
        { "no bits", WAVE_FORMAT_PCM, 1, 0, 0, 1, Data, DMUS_E_BADWAVE },
        { "data index past the table", WAVE_FORMAT_PCM, 1, 16, 2, 2, Data, DMUS_E_BADWAVE },
        { "data offset at the end", WAVE_FORMAT_PCM, 1, 16, 2, 1, End, DMUS_E_BADOFFSETTABLE },
    };
    IDirectMusicSynth *Synth = CreateSynth();
    WAVE_DOWNLOAD Buffer;
    HANDLE Handle;
    HRESULT Result;
    ULONG Index;
    BOOL Free;

    if (!Synth)
    {
        skip("The synthesizer is not available\n");
        return;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        ZeroMemory(&Buffer, sizeof(Buffer));
        Buffer.Info.dwDLType = DMUS_DOWNLOADINFO_WAVE;
        Buffer.Info.dwDLId = Index + 1;
        Buffer.Info.dwNumOffsetTableEntries = 2;
        Buffer.Info.cbSize = End;
        Buffer.Offsets[0] = FIELD_OFFSET(WAVE_DOWNLOAD, Wave);
        Buffer.Offsets[1] = Cases[Index].DataOffset;
        Buffer.Wave.ulWaveDataIdx = Cases[Index].DataIndex;
        Buffer.Wave.WaveformatEx.wFormatTag = Cases[Index].Tag;
        Buffer.Wave.WaveformatEx.nChannels = Cases[Index].Channels;
        Buffer.Wave.WaveformatEx.nSamplesPerSec = 22050;
        Buffer.Wave.WaveformatEx.nAvgBytesPerSec = 22050 * Cases[Index].BlockAlign;
        Buffer.Wave.WaveformatEx.nBlockAlign = Cases[Index].BlockAlign;
        Buffer.Wave.WaveformatEx.wBitsPerSample = Cases[Index].Bits;
        Buffer.DataSize = DATA_SIZE;

        Handle = NULL;
        Free = FALSE;
        Result = IDirectMusicSynth_Download(Synth, &Handle, &Buffer, &Free);
        ok(Result == Cases[Index].Result, "%s: result 0x%lx, expected 0x%lx\n", Cases[Index].Name, Result, Cases[Index].Result);
        ok((Handle != NULL) == (Cases[Index].Result == S_OK), "%s: handle %p\n", Cases[Index].Name, Handle);
        if (Handle)
        {
            Result = IDirectMusicSynth_Unload(Synth, Handle, NULL, NULL);
            ok(Result == S_OK, "%s: Unload returned 0x%lx\n", Cases[Index].Name, Result);
        }
    }

    IDirectMusicSynth_Close(Synth);
    IDirectMusicSynth_Release(Synth);
}
