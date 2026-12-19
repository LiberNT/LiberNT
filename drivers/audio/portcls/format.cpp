/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choice and check of wave formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

static const GUID WaveSpecifier = { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) };
static const GUID SoundSpecifier = { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_DSOUND) };

static
BOOLEAN
PcpMatches(
    _In_ const GUID *Left,
    _In_ const GUID *Right)
{
    return IsEqualGUID(*Left, *Right) || IsEqualGUID(*Left, GUID_NULL) || IsEqualGUID(*Right, GUID_NULL);
}

static
BOOLEAN
PcpIsWaveRange(
    _In_ const KSDATARANGE *Range)
{
    return Range->FormatSize >= sizeof(KSDATARANGE_AUDIO) && IsEqualGUID(Range->Specifier, WaveSpecifier);
}

/* The best format that both ranges have; more than two channels need a description of the speakers */
NTSTATUS
PcpIntersectWave(
    _In_ const KSDATARANGE *Range,
    _In_ const KSDATARANGE *Known,
    _In_ ULONG Length,
    _Out_writes_bytes_to_opt_(Length, *Size) PVOID Data,
    _Out_ PULONG Size)
{
    const KSDATARANGE_AUDIO *Wanted = reinterpret_cast<const KSDATARANGE_AUDIO *>(Range), *Own = reinterpret_cast<const KSDATARANGE_AUDIO *>(Known);
    PKSDATAFORMAT_WAVEFORMATEXTENSIBLE Format = static_cast<PKSDATAFORMAT_WAVEFORMATEXTENSIBLE>(Data);
    ULONG Channels, Bits, Frequency, Needed;
    PWAVEFORMATEX Wave;

    PAGED_CODE();
    *Size = 0;
    if (!PcpIsWaveRange(Range) || !PcpIsWaveRange(Known) || !PcpMatches(&Range->MajorFormat, &Known->MajorFormat) ||
        !PcpMatches(&Range->SubFormat, &Known->SubFormat))
    {
        return STATUS_NO_MATCH;
    }
    Channels = min(Wanted->MaximumChannels, Own->MaximumChannels);
    Bits = min(Wanted->MaximumBitsPerSample, Own->MaximumBitsPerSample);
    Frequency = min(Wanted->MaximumSampleFrequency, Own->MaximumSampleFrequency);
    if (Channels == 0 || Bits == 0 || Bits < max(Wanted->MinimumBitsPerSample, Own->MinimumBitsPerSample) ||
        Frequency < max(Wanted->MinimumSampleFrequency, Own->MinimumSampleFrequency))
    {
        return STATUS_NO_MATCH;
    }
    Needed = Channels > 2 || Bits > 16 ? sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE) : sizeof(KSDATAFORMAT_WAVEFORMATEX);
    *Size = Needed;
    if (Length == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (Length < Needed)
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Format, Needed);
    Format->DataFormat = *Known;
    Format->DataFormat.FormatSize = Needed;
    Format->DataFormat.Flags = 0;
    if (IsEqualGUID(Known->SubFormat, GUID_NULL))
        Format->DataFormat.SubFormat = Range->SubFormat;
    Wave = &Format->WaveFormatExt.Format;
    Wave->wFormatTag = Needed == sizeof(*Format) ? WAVE_FORMAT_EXTENSIBLE : WAVE_FORMAT_PCM;
    Wave->nChannels = static_cast<WORD>(Channels);
    Wave->nSamplesPerSec = Frequency;
    Wave->wBitsPerSample = static_cast<WORD>(ALIGN_UP_BY(Bits, 8));
    Wave->nBlockAlign = static_cast<WORD>(Channels * Wave->wBitsPerSample / 8);
    Wave->nAvgBytesPerSec = Wave->nBlockAlign * Frequency;
    if (Needed == sizeof(*Format))
    {
        Wave->cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        Format->WaveFormatExt.Samples.wValidBitsPerSample = static_cast<WORD>(Bits);
        Format->WaveFormatExt.dwChannelMask = Channels < 32 ? (1UL << Channels) - 1 : MAXULONG;
        Format->WaveFormatExt.SubFormat = Format->DataFormat.SubFormat;
    }
    Format->DataFormat.SampleSize = Wave->nBlockAlign;
    return STATUS_SUCCESS;
}

BOOLEAN
PcpIsFormatInRange(
    _In_reads_bytes_(Length) const KSDATAFORMAT *Format,
    _In_ ULONG Length,
    _In_ const KSDATARANGE *Range,
    _In_ BOOLEAN Wave)
{
    const KSDATARANGE_AUDIO *Audio = reinterpret_cast<const KSDATARANGE_AUDIO *>(Range);
    const WAVEFORMATEX *WaveFormat;

    if (Length < sizeof(*Format) || Format->FormatSize > Length || !PcpMatches(&Format->MajorFormat, &Range->MajorFormat) ||
        !PcpMatches(&Format->SubFormat, &Range->SubFormat) || !PcpMatches(&Format->Specifier, &Range->Specifier))
    {
        return FALSE;
    }
    if (!Wave || !PcpIsWaveRange(Range))
        return TRUE;
    if (Format->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX) || !IsEqualGUID(Format->Specifier, WaveSpecifier))
        return IsEqualGUID(Format->Specifier, SoundSpecifier);
    WaveFormat = &reinterpret_cast<const KSDATAFORMAT_WAVEFORMATEX *>(Format)->WaveFormatEx;
    return WaveFormat->nChannels != 0 && WaveFormat->nChannels <= Audio->MaximumChannels && WaveFormat->wBitsPerSample >= Audio->MinimumBitsPerSample &&
           WaveFormat->wBitsPerSample <= ALIGN_UP_BY(Audio->MaximumBitsPerSample, 8) && WaveFormat->nSamplesPerSec >= Audio->MinimumSampleFrequency &&
           WaveFormat->nSamplesPerSec <= Audio->MaximumSampleFrequency;
}

/* The bytes of one sample of every channel */
ULONG
PcpBlockAlign(
    _In_ const KSDATAFORMAT *Format)
{
    const KSDATAFORMAT_WAVEFORMATEX *Wave = reinterpret_cast<const KSDATAFORMAT_WAVEFORMATEX *>(Format);
    static const GUID WaveSpecifier = { STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX) };

    if (Format->FormatSize < sizeof(*Wave) || !IsEqualGUIDAligned(Format->Specifier, WaveSpecifier) || Wave->WaveFormatEx.nBlockAlign == 0)
        return 1;
    return Wave->WaveFormatEx.nBlockAlign;
}
