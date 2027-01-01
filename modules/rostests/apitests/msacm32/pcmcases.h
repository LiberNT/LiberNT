/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCM formats and buffer sizes for the PCM converter tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define PCM(Channels, Rate, Bits) { WAVE_FORMAT_PCM, Channels, Rate, (DWORD)(Rate) * ((Channels) * (Bits) / 8), (Channels) * (Bits) / 8, Bits, 0 }
#define PCM_ODD(Channels, Rate, Bits, BlockAlign, BytesPerSec) { WAVE_FORMAT_PCM, Channels, Rate, BytesPerSec, BlockAlign, Bits, 0 }

typedef struct _PCM_OPEN_CASE
{
    WAVEFORMATEX Format;
    BOOL Accepted;
} PCM_OPEN_CASE;

static const PCM_OPEN_CASE PcmOpenCases[] =
{
    { PCM(1, 8000, 8), TRUE }, { PCM(2, 8000, 8), TRUE }, { PCM(1, 44100, 16), TRUE }, { PCM(2, 44100, 16), TRUE },
    { PCM(1, 1, 8), TRUE }, { PCM(2, 192000, 16), TRUE }, { PCM(1, 10000000, 8), TRUE }, { PCM(2, 0x3fffffff, 16), TRUE },
    { PCM(2, 0x40000000, 16), FALSE }, { PCM(2, 0x40000001, 16), FALSE }, { PCM(1, 0x7fffffff, 8), FALSE },
    { PCM(1, 0xffffffff, 8), FALSE },
    { PCM(0, 44100, 16), FALSE }, { PCM(3, 44100, 16), FALSE }, { PCM(6, 44100, 16), FALSE }, { PCM(1, 0, 8), FALSE },
    { PCM(2, 44100, 0), FALSE }, { PCM(2, 44100, 12), FALSE }, { PCM(2, 44100, 32), FALSE },
    { PCM_ODD(2, 44100, 16, 0, 0), FALSE }, { PCM_ODD(2, 44100, 16, 0, 176400), FALSE },
    { PCM_ODD(2, 44100, 16, 1, 176400), FALSE }, { PCM_ODD(2, 44100, 16, 1, 44100), FALSE },
    { PCM_ODD(2, 44100, 16, 2, 176400), FALSE }, { PCM_ODD(2, 44100, 16, 8, 176400), FALSE },
    { PCM_ODD(1, 22050, 8, 0, 22050), FALSE }, { PCM_ODD(1, 22050, 8, 2, 22050), FALSE },
    { PCM_ODD(2, 44100, 16, 4, 0), FALSE }, { PCM_ODD(2, 44100, 16, 4, 1000), FALSE }, { PCM_ODD(1, 22050, 8, 1, 0), FALSE },
    { PCM_ODD(0, 44100, 16, 4, 176400), FALSE }, { PCM_ODD(2, 0, 16, 4, 176400), FALSE },
};

typedef struct _PCM_SIZE_CASE
{
    WAVEFORMATEX Source;
    WAVEFORMATEX Target;
    DWORD Length;
    DWORD TargetLength;
    DWORD SourceLength;
} PCM_SIZE_CASE;

/* TargetLength is for a source of Length bytes, SourceLength for a target of Length bytes, 0 for a size that is refused */
static const PCM_SIZE_CASE PcmSizeCases[] =
{
    { PCM(2, 44100, 16), PCM(1, 22050, 8), 1000, 125, 8000 },
    { PCM(2, 44100, 16), PCM(1, 22050, 8), 7, 1, 56 },
    { PCM(2, 44100, 16), PCM(1, 22050, 8), 1, 0, 8 },
    { PCM(2, 44100, 16), PCM(1, 22050, 8), 0x10000000, 0x2000000, 0x80000000 },
    { PCM(2, 44100, 16), PCM(1, 22050, 8), 0x3ffffffc, 0x8000000, 0 },
    { PCM(2, 44100, 16), PCM(1, 22050, 8), 0xffffffff, 0x20000000, 0 },
    { PCM(2, 44100, 16), PCM(2, 44100, 16), 7, 4, 4 },
    { PCM(2, 44100, 16), PCM(2, 44100, 16), 3, 0, 0 },
    { PCM(2, 44100, 16), PCM(2, 44100, 8), 7, 2, 12 },
    { PCM(1, 22050, 8), PCM(2, 44100, 16), 9, 72, 1 },
    { PCM(1, 44100, 8), PCM(1, 44100, 16), 0x3ffffffc, 0x7ffffff8, 0x1ffffffe },
    { PCM(1, 44100, 8), PCM(1, 44100, 16), 0x80000000, 0, 0x40000000 },
    { PCM(2, 48000, 16), PCM(2, 44100, 16), 5, 4, 8 },
    { PCM(2, 48000, 16), PCM(2, 44100, 16), 9, 8, 12 },
    { PCM(2, 48000, 16), PCM(2, 44100, 16), 0x10000000, 0xeb33334, 0x116a3b38 },
    { PCM(2, 48000, 16), PCM(2, 44100, 16), 0xffffffff, 0xeb333330, 0 },
    { PCM(2, 192000, 16), PCM(2, 44100, 16), 1000, 232, 4356 },
    { PCM(2, 192000, 16), PCM(2, 44100, 16), 1200, 276, 5228 },
    { PCM(2, 192000, 16), PCM(2, 44100, 16), 7, 4, 20 },
    { PCM(2, 500000, 16), PCM(2, 44100, 16), 1200, 108, 13608 },
    { PCM(2, 0x3fffffff, 16), PCM(2, 44100, 16), 9, 4, 0x2f8e0 },
    { PCM(1, 11111, 8), PCM(1, 22050, 8), 0x7ffffffc, 0xfe04bf05, 0x407fcd78 },
    { PCM(1, 1, 8), PCM(1, 22050, 8), 0x10000000, 0, 0x2f8e },
};

typedef struct _PCM_SUGGEST_CASE
{
    WAVEFORMATEX Source;
    WORD Tag;
    BOOL Accepted;
} PCM_SUGGEST_CASE;

static const PCM_SUGGEST_CASE PcmSuggestCases[] =
{
    { PCM(1, 8000, 8), WAVE_FORMAT_PCM, TRUE }, { PCM(2, 44100, 16), WAVE_FORMAT_PCM, TRUE },
    { PCM(2, 12345, 16), WAVE_FORMAT_PCM, TRUE },
    { { WAVE_FORMAT_DEVELOPMENT, 1, 8000, 8000, 1, 8, 0 }, WAVE_FORMAT_PCM, FALSE },
    { { WAVE_FORMAT_DEVELOPMENT, 2, 44100, 176400, 4, 16, 0 }, WAVE_FORMAT_PCM, FALSE },
    { { WAVE_FORMAT_UNKNOWN, 1, 8000, 8000, 1, 8, 0 }, WAVE_FORMAT_PCM, FALSE },
    { PCM(1, 8000, 8), WAVE_FORMAT_DEVELOPMENT, FALSE },
};
