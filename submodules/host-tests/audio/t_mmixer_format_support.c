/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The mixer library asks a pin about a wave format with a data range, as KSPROPERTY_PIN_DATAINTERSECTION defines it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "sdk/lib/drivers/sound/mmixer/wave.c"
#include <hostrt.h>

const GUID KSPROPSETID_Pin = { STATIC_KSPROPSETID_Pin };

static WAVE_INFO Info;
static MIXER_DATA Data;
static MIXER_LIST List;
static LONG Live;

MIXER_STATUS
MMixerVerifyContext(PMIXER_CONTEXT MixerContext)
{
    return MM_STATUS_SUCCESS;
}

LPMIXER_DATA
MMixerGetDataByDeviceId(PMIXER_LIST MixerList, ULONG DeviceId)
{
    return &Data;
}

static PVOID Alloc(ULONG Size)
{
    Live++;
    return malloc(Size);
}

static VOID Free(PVOID Block)
{
    Live--;
    free(Block);
}

static VOID Copy(PVOID Target, PVOID Source, ULONG Size)
{
    memcpy(Target, Source, Size);
}

/* One range for each rate, the highest first */
static const ULONG Rates[] = { 192000, 48000 };
static enum { DOCUMENTED, FORMAT_ONLY, LEFT_TO_PORT, REFUSES, DRIVERS } Driver;
static const char *const Names[] = { "documented", "format only", "left to the port", "refuses" };

static KSDATARANGE_AUDIO PinRange(ULONG Index)
{
    KSDATARANGE_AUDIO Range;

    RtlZeroMemory(&Range, sizeof(Range));
    Range.DataRange.FormatSize = sizeof(Range);
    Range.DataRange.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
    Range.DataRange.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    Range.DataRange.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
    Range.MaximumChannels = 2;
    Range.MinimumBitsPerSample = 16;
    Range.MaximumBitsPerSample = 24;
    Range.MinimumSampleFrequency = Range.MaximumSampleFrequency = Rates[Index];
    return Range;
}

static MIXER_STATUS ReturnRanges(PVOID Out, ULONG OutSize, PULONG Returned)
{
    ULONG Index, Stride = (sizeof(KSDATARANGE_AUDIO) + 7) & ~7u, Size = sizeof(KSMULTIPLE_ITEM) + RTL_NUMBER_OF(Rates) * Stride;
    KSDATARANGE_AUDIO Range;

    *Returned = Size;
    if (OutSize < Size)
        return MM_STATUS_MORE_ENTRIES;
    RtlZeroMemory(Out, Size);
    ((PKSMULTIPLE_ITEM)Out)->Size = Size;
    ((PKSMULTIPLE_ITEM)Out)->Count = RTL_NUMBER_OF(Rates);
    for (Index = 0; Index < RTL_NUMBER_OF(Rates); Index++)
    {
        Range = PinRange(Index);
        memcpy((PUCHAR)Out + sizeof(KSMULTIPLE_ITEM) + Index * Stride, &Range, sizeof(Range));
    }
    return MM_STATUS_SUCCESS;
}

static MIXER_STATUS TakeFormat(PKSDATAFORMAT_WAVEFORMATEX Format, PVOID Out, ULONG OutSize, PULONG Returned)
{
    LPWAVEFORMATEX Wave = &Format->WaveFormatEx;
    ULONG Valid = Wave->wBitsPerSample;

    if (Wave->wFormatTag != WAVE_FORMAT_PCM && Wave->wFormatTag != WAVE_FORMAT_EXTENSIBLE)
        return MM_STATUS_NOT_IMPLEMENTED;
    if (Wave->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
        Valid = ((PWAVEFORMATEXTENSIBLE)Wave)->Samples.wValidBitsPerSample;
    if ((Wave->nSamplesPerSec != Rates[0] && Wave->nSamplesPerSec != Rates[1]) || Wave->nChannels != 2 || Valid > 24)
        return MM_STATUS_NOT_IMPLEMENTED;
    if (OutSize < Format->DataFormat.FormatSize)
        return MM_STATUS_MORE_ENTRIES;
    memcpy(Out, Format, Format->DataFormat.FormatSize);
    *Returned = Format->DataFormat.FormatSize;
    return MM_STATUS_SUCCESS;
}

static MIXER_STATUS TakeRange(PKSDATARANGE_AUDIO Range, PVOID Out, ULONG OutSize, PULONG Returned)
{
    struct
    {
        KSDATAFORMAT DataFormat;
        WAVEFORMATEXTENSIBLE Wave;
    } Answer;
    KSDATARANGE_AUDIO Mine;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Rates); Index++)
    {
        Mine = PinRange(Index);
        if (Range->MaximumSampleFrequency < Mine.MinimumSampleFrequency || Range->MinimumSampleFrequency > Mine.MaximumSampleFrequency ||
            Range->MaximumBitsPerSample < Mine.MinimumBitsPerSample || Range->MinimumBitsPerSample > Mine.MaximumBitsPerSample)
        {
            continue;
        }
        if (OutSize < sizeof(Answer))
            return MM_STATUS_MORE_ENTRIES;
        RtlZeroMemory(&Answer, sizeof(Answer));
        Answer.DataFormat = Mine.DataRange;
        Answer.DataFormat.FormatSize = sizeof(Answer);
        Answer.Wave.Samples.wValidBitsPerSample = (WORD)min(Range->MaximumBitsPerSample, 24);
        Answer.Wave.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        Answer.Wave.Format.nChannels = 2;
        Answer.Wave.Format.nSamplesPerSec = Rates[Index];
        Answer.Wave.Format.wBitsPerSample = Answer.Wave.Samples.wValidBitsPerSample > 16 ? 32 : 16;
        Answer.Wave.Format.cbSize = 22;
        memcpy(Out, &Answer, sizeof(Answer));
        *Returned = sizeof(Answer);
        return MM_STATUS_SUCCESS;
    }
    return MM_STATUS_NOT_IMPLEMENTED;
}

static MIXER_STATUS
Control(HANDLE Device, ULONG Code, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize, PULONG Returned)
{
    PKSP_PIN Pin = In;
    PVOID Data = (PUCHAR)(Pin + 1) + sizeof(KSMULTIPLE_ITEM);

    if (Pin->Property.Id == KSPROPERTY_PIN_DATARANGES)
        return ReturnRanges(Out, OutSize, Returned);
    HOST_CHECK(Pin->Property.Id == KSPROPERTY_PIN_DATAINTERSECTION);
    *Returned = 0;
    switch (Driver)
    {
        case DOCUMENTED:
            return TakeRange(Data, Out, OutSize, Returned);
        case FORMAT_ONLY:
            return TakeFormat(Data, Out, OutSize, Returned);
        case LEFT_TO_PORT:
            return MM_STATUS_UNSUCCESSFUL;
        default:
            return MM_STATUS_NOT_IMPLEMENTED;
    }
}

static VOID Check(ULONG Rate, WORD Container, WORD Valid, WORD Channels, BOOLEAN Expected)
{
    MIXER_CONTEXT Context;
    WAVEFORMATEXTENSIBLE Wave;
    BOOLEAN Supported;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.MixerContext = &List;
    Context.Alloc = Alloc;
    Context.Free = Free;
    Context.Copy = Copy;
    Context.Control = Control;
    RtlZeroMemory(&Wave, sizeof(Wave));
    Wave.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    Wave.Format.nChannels = Channels;
    Wave.Format.nSamplesPerSec = Rate;
    Wave.Format.wBitsPerSample = Container;
    Wave.Format.nBlockAlign = Channels * Container / 8;
    Wave.Format.nAvgBytesPerSec = Rate * Wave.Format.nBlockAlign;
    Wave.Format.cbSize = 22;
    Wave.Samples.wValidBitsPerSample = Valid;
    Wave.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    Supported = MMixerQueryWaveFormatSupport(&Context, 0, 0, &Wave.Format, sizeof(Wave)) == MM_STATUS_SUCCESS;
    HOST_CHECK_MSG(Supported == (Expected && Driver != REFUSES), "%s: %u Hz, %u in %u bits, %u channels",
                   Names[Driver], Rate, Valid, Container, Channels);
    HOST_CHECK_MSG(Live == 0, "%s: %d blocks left", Names[Driver], Live);
    Live = 0;
}

int main(void)
{
    InitializeListHead(&List.WaveOutList);
    InsertTailList(&List.WaveOutList, &Info.Entry);
    for (Driver = DOCUMENTED; Driver < DRIVERS; Driver++)
    {
        Check(48000, 16, 16, 2, TRUE);
        Check(192000, 16, 16, 2, TRUE);
        Check(48000, 32, 24, 2, TRUE);
        Check(192000, 32, 24, 2, TRUE);
        Check(44100, 16, 16, 2, FALSE);
        Check(96000, 32, 24, 2, FALSE);
        Check(48000, 32, 32, 2, FALSE);
        Check(48000, 16, 16, 8, FALSE);
    }
    return HOST_CHECK_DONE();
}
