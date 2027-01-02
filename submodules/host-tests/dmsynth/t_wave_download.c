/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only mono PCM waves with 8 or 16 bits and valid offsets are downloaded, whatever their block alignment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include "dll/directx/wine/dmsynth/synth.c"
#include <mmreg.h>
#include <hostcheck.h>

#define DATA_SIZE 64
#define DIVIDED_BY_ZERO ((HRESULT)0xC0000094)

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

static sigjmp_buf DivideError;
static short Samples[DATA_SIZE];
static UINT SampleCount;
static ULONG SamplesSet;

static void OnDivideError(int Signal)
{
    siglongjmp(DivideError, Signal);
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *Source,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
}

fluid_sample_t *new_fluid_sample(void)
{
    return (fluid_sample_t *)Samples;
}

void delete_fluid_sample(fluid_sample_t *Sample)
{
}

int fluid_sample_set_sound_data(fluid_sample_t *Sample, short *Data, char *Data24, unsigned int Count,
                                unsigned int Rate, short Copy)
{
    SamplesSet++;
    SampleCount = Count;
    if (Count <= DATA_SIZE)
        memcpy(Samples, Data, Count * sizeof(*Data));
    return FLUID_OK;
}

static HRESULT Download(struct synth *Synth, WAVE_DOWNLOAD *Buffer, HANDLE *Handle)
{
    BOOL Free = FALSE;

    if (sigsetjmp(DivideError, 1))
        return DIVIDED_BY_ZERO;
    return synth_Download(&Synth->IDirectMusicSynth8_iface, Handle, Buffer, &Free);
}

static void CheckCase(const TEST_CASE *Case)
{
    WAVE_DOWNLOAD Buffer =
    {
        .Info = { DMUS_DOWNLOADINFO_WAVE, 1, 2, FIELD_OFFSET(WAVE_DOWNLOAD, Behind) },
        .Offsets = { FIELD_OFFSET(WAVE_DOWNLOAD, Wave), Case->DataOffset },
        .Wave.ulWaveDataIdx = Case->DataIndex,
        .Wave.WaveformatEx = { Case->Tag, Case->Channels, 22050, 22050 * Case->BlockAlign, Case->BlockAlign, Case->Bits },
        .DataSize = DATA_SIZE,
    };
    struct synth Synth = { 0 };
    struct wave *Wave;
    HANDLE Handle = NULL;
    HRESULT Result;
    ULONG Index, Wrong = 0;
    UINT Expected = Case->Bits == 8 ? DATA_SIZE : DATA_SIZE / 2;

    list_init(&Synth.instruments);
    list_init(&Synth.waves);
    for (Index = 0; Index < DATA_SIZE; Index++)
        Buffer.Data[Index] = (BYTE)(Index * 3 + 1);
    SamplesSet = 0;
    SampleCount = 0;

    Result = Download(&Synth, &Buffer, &Handle);
    HOST_CHECK_MSG(Result == Case->Result, "%s: result 0x%x, expected 0x%x", Case->Name, (UINT)Result, (UINT)Case->Result);
    HOST_CHECK_MSG(SamplesSet == (Case->Result == S_OK), "%s: %u sample blocks", Case->Name, (UINT)SamplesSet);
    HOST_CHECK_MSG((Handle != NULL) == (Case->Result == S_OK), "%s: handle %p", Case->Name, Handle);
    if (Case->Result == S_OK)
    {
        HOST_CHECK_MSG(SampleCount == Expected, "%s: %u samples, expected %u", Case->Name, SampleCount, Expected);
        for (Index = 0; Index < Expected; Index++)
        {
            if (Case->Bits == 8)
                Wrong += Samples[Index] != (short)((Buffer.Data[Index] - 0x80) << 8);
            else
                Wrong += Samples[Index] != (short)(Buffer.Data[2 * Index] | Buffer.Data[2 * Index + 1] << 8);
        }
        HOST_CHECK_MSG(Wrong == 0, "%s: %u wrong samples", Case->Name, (UINT)Wrong);
    }

    if (Handle)
    {
        Wave = Handle;
        list_remove(&Wave->entry);
        wave_release(Wave);
    }
}

int main(void)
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
    ULONG Index;

    signal(SIGFPE, OnDivideError);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        CheckCase(&Cases[Index]);
    return HOST_CHECK_DONE();
}
