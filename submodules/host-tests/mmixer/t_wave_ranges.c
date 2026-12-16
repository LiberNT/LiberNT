/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MMixerInitializeWaveInfo reads every data range of a wave pin
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/sound/mmixer/wave.c"
#include <hostrt.h>
#include <stdlib.h>

const GUID KSPROPSETID_Pin = {0x8C134960L, 0x51AD, 0x11CF, {0x87, 0x8A, 0x94, 0xF8, 0x01, 0xC1, 0x00, 0x00}};

typedef struct
{
    ULONG Rate, Bits, Channels;
} RANGE;

static struct
{
    KSMULTIPLE_ITEM Item;
    UCHAR Ranges[1024];
} Answer;

/* The size that the attribute list after the first range claims, 0 for a pin without attributes */
static ULONG AttributeSize;

static PVOID Allocate(ULONG Size) { return calloc(1, Size); }
static VOID Release(PVOID Block) { free(Block); }
static VOID Copy(PVOID Dst, PVOID Src, ULONG Length) { memcpy(Dst, Src, Length); }

static MIXER_STATUS Control(HANDLE hMixer, ULONG dwIoControlCode, PVOID lpInBuffer, ULONG nInBufferSize, PVOID lpOutBuffer,
                            ULONG nOutBufferSize, PULONG lpBytesReturned)
{
    *lpBytesReturned = Answer.Item.Size;
    if (!lpOutBuffer)
        return MM_STATUS_MORE_ENTRIES;
    memcpy(lpOutBuffer, &Answer, min(nOutBufferSize, Answer.Item.Size));
    return MM_STATUS_SUCCESS;
}

static LPWAVE_INFO Describe(const RANGE *Ranges, ULONG Count, ULONG bWaveIn)
{
    static MIXER_LIST List;
    MIXER_CONTEXT Context;
    MIXER_DATA Data;
    WCHAR Name[] = L"HDMI";
    ULONG Index, Pin = 0;
    PUCHAR At = Answer.Ranges;
    PLIST_ENTRY Head = bWaveIn ? &List.WaveInList : &List.WaveOutList;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Data, sizeof(Data));
    RtlZeroMemory(&List, sizeof(List));
    RtlZeroMemory(&Answer, sizeof(Answer));
    InitializeListHead(&List.WaveInList);
    InitializeListHead(&List.WaveOutList);
    Context.Alloc = Allocate;
    Context.Free = Release;
    Context.Copy = Copy;
    Context.Control = Control;
    for (Index = 0; Index < Count; Index++)
    {
        PKSDATARANGE_AUDIO Range = (PKSDATARANGE_AUDIO)At;

        Range->DataRange.FormatSize = sizeof(*Range);
        Range->DataRange.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
        Range->DataRange.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
        Range->DataRange.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
        Range->MaximumChannels = Ranges[Index].Channels;
        Range->MinimumBitsPerSample = Range->MaximumBitsPerSample = Ranges[Index].Bits;
        Range->MinimumSampleFrequency = Range->MaximumSampleFrequency = Ranges[Index].Rate;
        At += sizeof(*Range);
        Answer.Item.Count++;
        if (Index == 0 && AttributeSize)
        {
            Range->DataRange.Flags = KSDATARANGE_ATTRIBUTES;
            ((PKSMULTIPLE_ITEM)At)->Size = AttributeSize;
            At += sizeof(KSMULTIPLE_ITEM) + sizeof(KSATTRIBUTE);
            Answer.Item.Count++;
        }
    }
    Answer.Item.Size = (ULONG)(At - (PUCHAR)&Answer);
    if (MMixerInitializeWaveInfo(&Context, &List, &Data, Name, bWaveIn, 1, &Pin) != MM_STATUS_SUCCESS || IsListEmpty(Head))
        return NULL;
    return CONTAINING_RECORD(Head->Flink, WAVE_INFO, Entry);
}

int main(void)
{
    static const RANGE Monitor[] = { { 32000, 16, 8 }, { 44100, 16, 8 }, { 48000, 16, 8 }, { 192000, 24, 8 } };
    static const RANGE Single[] = { { 44100, 24, 2 } };
    static const RANGE Growing[] = { { 48000, 16, 2 }, { 96000, 16, 6 } };
    static const RANGE NoWidthLast[] = { { 44100, 16, 2 }, { 48000, 0, 2 } };
    static const RANGE NoWidthFirst[] = { { 48000, 0, 2 }, { 44100, 16, 2 } };
    static const RANGE TooManyLast[] = { { 44100, 16, 2 }, { 48000, 16, 65536 } };
    static const RANGE TooManyFirst[] = { { 48000, 16, 65536 }, { 44100, 16, 2 } };
    static const RANGE Unlimited[] = { { 44100, 16, 2 }, { 48000, 16, (ULONG)-1 } };
    LPWAVE_INFO Info;

    Info = Describe(Monitor, 4, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.OutCaps.dwFormats == (WAVE_FORMAT_4M16 | WAVE_FORMAT_4S16 | WAVE_FORMAT_48M16 | WAVE_FORMAT_48S16));
        HOST_CHECK(Info->u.OutCaps.wChannels == 8);
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 48000);
        HOST_CHECK(Info->PreferredFormat.Format.wBitsPerSample == 16);
        free(Info);
    }
    Info = Describe(Monitor, 4, TRUE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.InCaps.dwFormats == (WAVE_FORMAT_4M16 | WAVE_FORMAT_4S16 | WAVE_FORMAT_48M16 | WAVE_FORMAT_48S16));
        free(Info);
    }
    Info = Describe(Single, 1, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.OutCaps.dwFormats == 0);
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 44100);
        free(Info);
    }
    Info = Describe(Growing, 2, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.OutCaps.wChannels == 6);
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 48000);
        free(Info);
    }
    Info = Describe(NoWidthLast, 2, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->PreferredFormat.Format.nChannels == 2);
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 44100);
        free(Info);
    }
    Info = Describe(NoWidthFirst, 2, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->PreferredFormat.Format.nChannels == 2);
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 44100);
        free(Info);
    }
    Info = Describe(TooManyLast, 2, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.OutCaps.wChannels == 2);
        HOST_CHECK(Info->PreferredFormat.Format.nChannels == 2);
        free(Info);
    }
    Info = Describe(TooManyFirst, 2, TRUE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.InCaps.wChannels == 2);
        HOST_CHECK(Info->PreferredFormat.Format.nChannels == 2);
        free(Info);
    }
    Info = Describe(Unlimited, 2, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.OutCaps.wChannels == MAXUSHORT);
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 44100);
        free(Info);
    }
    AttributeSize = sizeof(KSMULTIPLE_ITEM) + sizeof(KSATTRIBUTE);
    Info = Describe(Monitor, 4, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.OutCaps.dwFormats == (WAVE_FORMAT_4M16 | WAVE_FORMAT_4S16 | WAVE_FORMAT_48M16 | WAVE_FORMAT_48S16));
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 48000);
        free(Info);
    }
    AttributeSize = 4096;
    Info = Describe(&Monitor[1], 2, FALSE);
    HOST_CHECK(Info != NULL);
    if (Info)
    {
        HOST_CHECK(Info->u.OutCaps.dwFormats == (WAVE_FORMAT_4M16 | WAVE_FORMAT_4S16));
        HOST_CHECK(Info->PreferredFormat.Format.nSamplesPerSec == 44100);
        free(Info);
    }
    return HOST_CHECK_DONE();
}
