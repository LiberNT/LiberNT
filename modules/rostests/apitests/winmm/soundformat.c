/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PlaySound refuses sounds whose format is cut or has a zero rate or size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>

#define DATA_SIZE 800

typedef struct _FORMAT_CASE
{
    const char *Name;
    DWORD FormatSize;
    WAVEFORMATEX Format;
    BOOL Played;
} FORMAT_CASE;

static const FORMAT_CASE Cases[] =
{
    { "plain", 16, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8, 77 }, TRUE },
    { "coded", 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8 }, TRUE },
    { "no block size", 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 0, 8 }, FALSE },
    { "no channels", 18, { WAVE_FORMAT_ALAW, 0, 8000, 8000, 1, 8 }, FALSE },
    { "no sample rate", 18, { WAVE_FORMAT_ALAW, 1, 0, 8000, 1, 8 }, FALSE },
    { "no byte rate", 18, { WAVE_FORMAT_ALAW, 1, 8000, 0, 1, 8 }, FALSE },
    { "extra part cut", 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 500 }, FALSE },
    { "extra part too long", 22, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 2 }, FALSE },
    { "cut", 12, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8 }, FALSE },
};

static PBYTE
AddChunk(PBYTE Position, FOURCC Id, const void *Data, DWORD Size)
{
    CopyMemory(Position, &Id, sizeof(Id));
    CopyMemory(Position + 4, &Size, sizeof(Size));
    CopyMemory(Position + 8, Data, Size);
    return Position + 8 + Size;
}

START_TEST(soundformat)
{
    static BYTE Sound[DATA_SIZE + 256], Data[DATA_SIZE];
    FOURCC Wave = mmioFOURCC('W', 'A', 'V', 'E');
    BYTE Format[64];
    BOOL Result;
    PBYTE End;
    ULONG i;

    FillMemory(Data, sizeof(Data), 0x80);
    for (i = 0; i < _countof(Cases); i++)
    {
        ZeroMemory(Format, sizeof(Format));
        CopyMemory(Format, &Cases[i].Format, sizeof(Cases[i].Format));
        End = AddChunk(Sound + 12, mmioFOURCC('f', 'm', 't', ' '), Format, Cases[i].FormatSize);
        End = AddChunk(End, mmioFOURCC('d', 'a', 't', 'a'), Data, sizeof(Data));
        AddChunk(Sound, FOURCC_RIFF, &Wave, sizeof(Wave));
        *(DWORD UNALIGNED *)(Sound + 4) = (DWORD)(End - Sound - 8);

        Result = PlaySoundW((PCWSTR)Sound, NULL, SND_MEMORY | SND_SYNC | SND_NODEFAULT);
        if (Cases[i].Played && !waveOutGetNumDevs())
            skip("%s: no wave device plays the sound\n", Cases[i].Name);
        else
            ok(Result == Cases[i].Played, "%s: PlaySound returned %d\n", Cases[i].Name, Result);
    }
}
