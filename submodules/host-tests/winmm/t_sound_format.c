/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A sound is played only when its format is complete and has no zero rate or size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

static void *FilledMalloc(size_t Size)
{
    void *Memory = malloc(Size + 8);

    if (Memory)
        memset(Memory, 0xcc, Size + 8);
    return Memory;
}

#define malloc FilledMalloc
#include "dll/win32/winmm/playsound.c"
#undef malloc
#include <mmreg.h>
#include <hostcheck.h>

#define DATA_SIZE 1000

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
    { "plain with an extra size", 18, { WAVE_FORMAT_PCM, 2, 8000, 32000, 4, 16 }, TRUE },
    { "coded", 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8 }, TRUE },
    { "coded with an extra part", 20, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 2 }, TRUE },
    { "coded without an extra size", 16, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 77 }, TRUE },
    { "one byte per second", 18, { WAVE_FORMAT_ALAW, 1, 8000, 1, 1, 8 }, TRUE },
    { "no block size", 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 0, 8 }, FALSE },
    { "no channels", 18, { WAVE_FORMAT_ALAW, 0, 8000, 8000, 1, 8 }, FALSE },
    { "no sample rate", 18, { WAVE_FORMAT_ALAW, 1, 0, 8000, 1, 8 }, FALSE },
    { "no byte rate", 18, { WAVE_FORMAT_ALAW, 1, 8000, 0, 1, 8 }, FALSE },
    { "extra part cut", 18, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 500 }, FALSE },
    { "extra part too long", 22, { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 2 }, FALSE },
    { "cut", 13, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8 }, FALSE },
};

CRITICAL_SECTION WINMM_cs;
HANDLE psLastEvent, psStopEvent;

static const FORMAT_CASE *Current;
static BYTE FormatChunk[64];
static LONG ReadPosition;
static BOOL InData, Opened;
static WORD ExtraSize;
static DWORD BufferLength, Written;
static DWORD_PTR Instance;
static sigjmp_buf Crash;

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCWSTR Name)
{
    return (HANDLE)(ULONG_PTR)1;
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    return TRUE;
}

HMMIO WINAPI mmioOpenW(LPWSTR Name, LPMMIOINFO Info, DWORD Flags)
{
    return (HMMIO)(ULONG_PTR)1;
}

MMRESULT WINAPI mmioClose(HMMIO File, UINT Flags)
{
    return 0;
}

LONG WINAPI mmioSeek(HMMIO File, LONG Offset, int Origin)
{
    ReadPosition = 0;
    return Offset;
}

MMRESULT WINAPI mmioDescend(HMMIO File, LPMMCKINFO Chunk, const MMCKINFO *Parent, UINT Flags)
{
    if (!Parent)
    {
        Chunk->ckid = FOURCC_RIFF;
        Chunk->fccType = mmioFOURCC('W', 'A', 'V', 'E');
        return 0;
    }
    InData = Chunk->ckid == mmioFOURCC('d', 'a', 't', 'a');
    Chunk->cksize = InData ? DATA_SIZE : Current->FormatSize;
    return 0;
}

MMRESULT WINAPI mmioAscend(HMMIO File, LPMMCKINFO Chunk, UINT Flags)
{
    return 0;
}

LONG WINAPI mmioRead(HMMIO File, HPSTR Buffer, LONG Size)
{
    if (!InData)
    {
        memcpy(Buffer, FormatChunk, Size);
        return Size;
    }
    ReadPosition += Size;
    memset(Buffer, 0x80, Size);
    return Size;
}

MMRESULT WINAPI waveOutOpen(LPHWAVEOUT Wave, UINT Device, LPCWAVEFORMATEX Format, DWORD_PTR Callback,
                            DWORD_PTR CallbackInstance, DWORD Flags)
{
    BYTE Extra[2];

    Opened = TRUE;
    Instance = CallbackInstance;
    memcpy(Extra, (const BYTE *)Format + 16, sizeof(Extra));
    ExtraSize = Extra[0] | Extra[1] << 8;
    *Wave = (HWAVEOUT)(ULONG_PTR)1;
    return MMSYSERR_NOERROR;
}

UINT WINAPI waveOutPrepareHeader(HWAVEOUT Wave, LPWAVEHDR Header, UINT Size)
{
    BufferLength = Header->dwBufferLength;
    return MMSYSERR_NOERROR;
}

UINT WINAPI waveOutUnprepareHeader(HWAVEOUT Wave, LPWAVEHDR Header, UINT Size)
{
    return MMSYSERR_NOERROR;
}

UINT WINAPI waveOutWrite(HWAVEOUT Wave, LPWAVEHDR Header, UINT Size)
{
    Written += Header->dwBufferLength;
    PlaySound_Callback(Wave, WOM_DONE, Instance, (DWORD_PTR)Header, 0);
    return MMSYSERR_NOERROR;
}

UINT WINAPI waveOutReset(HWAVEOUT Wave)
{
    return MMSYSERR_NOERROR;
}

UINT WINAPI waveOutClose(HWAVEOUT Wave)
{
    return MMSYSERR_NOERROR;
}

static void OnCrash(int Signal)
{
    siglongjmp(Crash, Signal);
}

static void CheckSound(void)
{
    static const WCHAR Name[] = { 'a', 0 };
    WINE_PLAYSOUND *Sound = calloc(1, sizeof(*Sound));
    int Signal;

    memset(FormatChunk, 0, sizeof(FormatChunk));
    memcpy(FormatChunk, &Current->Format, sizeof(Current->Format));
    Opened = FALSE;
    Written = 0;
    BufferLength = 0;
    Sound->pszSound = Name;
    Sound->fdwSound = SND_FILENAME;
    PlaySoundCurrent = Sound;

    Signal = sigsetjmp(Crash, 1);
    if (Signal == 0)
        proc_PlaySound(Sound);
    HOST_CHECK_MSG(Signal == 0, "%s: signal %d", Current->Name, Signal);
    HOST_CHECK_MSG(Opened == Current->Played, "%s: the sound was %s the device", Current->Name,
                   Opened ? "given to" : "kept from");
    if (!Current->Played || !Opened)
        return;
    HOST_CHECK_MSG(ExtraSize == (Current->FormatSize < 18 ? 0 : Current->Format.cbSize), "%s: the extra size is %u",
                   Current->Name, ExtraSize);
    HOST_CHECK_MSG(BufferLength && BufferLength % Current->Format.nBlockAlign == 0, "%s: buffers of %u bytes",
                   Current->Name, (unsigned int)BufferLength);
    HOST_CHECK_MSG(Written == DATA_SIZE, "%s: %u bytes were played", Current->Name, (unsigned int)Written);
}

int main(void)
{
    ULONG Index;

    signal(SIGFPE, OnCrash);
    signal(SIGSEGV, OnCrash);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Current = &Cases[Index];
        CheckSound();
    }
    return HOST_CHECK_DONE();
}
