/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wave player refuses files whose format cannot be played
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <stdio.h>

typedef struct _FORMAT_CASE
{
    const char *Name;
    DWORD FormatSize;
    WAVEFORMATEX Format;
    MCIERROR Error;
} FORMAT_CASE;

static const FORMAT_CASE Cases[] =
{
    { "plain without a block size", 16, { WAVE_FORMAT_PCM, 1, 8000, 8000, 0, 8 }, 0 },
    { "coded without a block size", 18, { WAVE_FORMAT_MULAW, 1, 8000, 8000, 0, 8 }, 0 },
    { "cut", 14, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8 }, MCIERR_INVALID_FILE },
    { "coded without its extra size", 16, { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 }, MCIERR_INVALID_FILE },
    { "coded with a cut extra part", 18, { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8, 2 }, MCIERR_INVALID_FILE },
    { "plain without channels", 16, { WAVE_FORMAT_PCM, 0, 8000, 8000, 1, 8 }, MCIERR_WAVE_OUTPUTSUNSUITABLE },
    { "plain with half bytes", 16, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 4 }, MCIERR_WAVE_OUTPUTSUNSUITABLE },
};

static const PCWSTR RefusedCommands[] =
{
    L"seek sound to 10 wait",
    L"seek sound to start wait",
    L"play sound from 10 wait",
    L"cue sound output",
    L"pause sound",
    L"resume sound",
    L"stop sound",
    L"record sound from 10 to 20 wait",
    L"delete sound from 10 to 20",
    L"save sound",
    L"set sound time format bytes",
    L"status sound length",
    L"status sound position",
    L"status sound mode",
    L"info sound file",
};

static BOOL
CreateSound(PWSTR Path, const FORMAT_CASE *Case)
{
    static const BYTE Data[1000];
    MMCKINFO Riff = { FOURCC_RIFF, 0, mmioFOURCC('W', 'A', 'V', 'E') };
    MMCKINFO Chunk = { mmioFOURCC('f', 'm', 't', ' ') };
    HMMIO File;

    File = mmioOpenW(Path, NULL, MMIO_CREATE | MMIO_READWRITE);
    if (!File)
        return FALSE;
    mmioCreateChunk(File, &Riff, MMIO_CREATERIFF);
    mmioCreateChunk(File, &Chunk, 0);
    mmioWrite(File, (const char *)&Case->Format, Case->FormatSize);
    mmioAscend(File, &Chunk, 0);
    ZeroMemory(&Chunk, sizeof(Chunk));
    Chunk.ckid = mmioFOURCC('d', 'a', 't', 'a');
    mmioCreateChunk(File, &Chunk, 0);
    mmioWrite(File, (const char *)Data, sizeof(Data));
    mmioAscend(File, &Chunk, 0);
    mmioAscend(File, &Riff, 0);
    mmioClose(File, 0);
    return TRUE;
}

static void
CheckCommands(const char *Name)
{
    WCHAR Text[128];
    MCIERROR Error;
    ULONG i;

    for (i = 0; i < _countof(RefusedCommands); i++)
    {
        Error = mciSendStringW(RefusedCommands[i], Text, _countof(Text), NULL);
        ok(Error == MCIERR_UNSUPPORTED_FUNCTION, "%s: '%ls' returned %lu\n", Name, RefusedCommands[i], Error);
    }
    Error = mciSendStringW(L"info sound product", Text, _countof(Text), NULL);
    ok(Error == 0, "%s: the product name returned %lu\n", Name, Error);
}

START_TEST(wavefile)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH], Command[MAX_PATH + 64];
    MCIERROR Error;
    ULONG i;

    GetTempPathW(_countof(Folder), Folder);
    for (i = 0; i < _countof(Cases); i++)
    {
        swprintf(Path, _countof(Path), L"%lswavefile%lu.wav", Folder, i);
        ok(CreateSound(Path, &Cases[i]), "The sound could not be written\n");
        swprintf(Command, _countof(Command), L"open \"%ls\" type waveaudio alias sound", Path);
        Error = mciSendStringW(Command, NULL, 0, NULL);
        ok(Error == Cases[i].Error, "%s: the file was opened with %lu, expected %lu\n", Cases[i].Name, Error, Cases[i].Error);
        if (Error == 0)
        {
            CheckCommands(Cases[i].Name);
            mciSendStringW(L"close sound", NULL, 0, NULL);
        }
        DeleteFileW(Path);
    }
}
