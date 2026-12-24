/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Software synthesizer that plays MIDI through the wave output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdmaud.h"
#include <fluidsynth.h>

#define SYNTH_RATE 44100
#define SYNTH_FRAMES 441
#define SYNTH_BUFFERS 5
#define FULL_VOLUME 0x10000

struct _SYNTH
{
    fluid_settings_t *Settings;
    fluid_synth_t *Synth;
    CRITICAL_SECTION Lock;
    UINT MasterVolume;
    BYTE Running;

    HWAVEOUT Wave;
    HANDLE Thread;
    HANDLE Stop;
    HANDLE Ready;
    WAVEHDR Headers[SYNTH_BUFFERS];
    SHORT Samples[SYNTH_BUFFERS][SYNTH_FRAMES * 2];
};

static LONG Volume = -1;
static LONG OpenCount;

static
BOOL
GetBankPath(
    _Out_writes_(Size) PSTR Path,
    _In_ UINT Size)
{
    UINT Length = GetSystemDirectoryA(Path, Size);

    if (Length == 0 || Length + sizeof("\\drivers\\gm.dls") > Size)
        return FALSE;
    lstrcatA(Path, "\\drivers\\gm.dls");
    return TRUE;
}

BOOL
SynthPresent(VOID)
{
    CHAR Path[MAX_PATH];

    return waveOutGetNumDevs() != 0 && GetBankPath(Path, _countof(Path)) &&
           GetFileAttributesA(Path) != INVALID_FILE_ATTRIBUTES;
}

VOID
SynthGetCaps(
    _Out_ LPMIDIOUTCAPSW Caps)
{
    ZeroMemory(Caps, sizeof(*Caps));
    Caps->wMid = MM_MICROSOFT;
    Caps->wPid = MM_MSFT_GENERIC_MIDISYNTH;
    Caps->vDriverVersion = 0x0100;
    Caps->wTechnology = MOD_SWSYNTH;
    Caps->wVoices = Caps->wNotes = 32;
    Caps->wChannelMask = 0xFFFF;
    Caps->dwSupport = MIDICAPS_VOLUME;
    lstrcpynW(Caps->szPname, L"Microsoft GS Wavetable Synth", _countof(Caps->szPname));
}

static
VOID
Render(
    _In_ PSYNTH Synth,
    _Inout_ LPWAVEHDR Header)
{
    PSHORT Samples = (PSHORT)Header->lpData;
    DWORD Current = (DWORD)ReadAcquire(&Volume);
    LONG Level[2];
    UINT i;

    EnterCriticalSection(&Synth->Lock);
    fluid_synth_write_s16(Synth->Synth, SYNTH_FRAMES, Samples, 0, 2, Samples, 1, 2);
    for (i = 0; i < 2; i++)
        Level[i] = MulDiv((i ? HIWORD(Current) : LOWORD(Current)) + 1, Synth->MasterVolume, FULL_VOLUME);
    LeaveCriticalSection(&Synth->Lock);

    for (i = 0; i < SYNTH_FRAMES * 2; i++)
        Samples[i] = (SHORT)(Samples[i] * (LONGLONG)Level[i & 1] / FULL_VOLUME);
}

static
DWORD
WINAPI
RenderThread(
    _In_ PVOID Parameter)
{
    PSYNTH Synth = Parameter;
    HANDLE Handles[2] = { Synth->Stop, Synth->Ready };
    UINT i;

    do
    {
        for (i = 0; i < SYNTH_BUFFERS; i++)
        {
            if (Synth->Headers[i].dwFlags & WHDR_INQUEUE)
                continue;
            Render(Synth, &Synth->Headers[i]);
            waveOutWrite(Synth->Wave, &Synth->Headers[i], sizeof(Synth->Headers[i]));
        }
    } while (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) != WAIT_OBJECT_0);
    return 0;
}

static
BOOL
CreateInstruments(
    _In_ PSYNTH Synth)
{
    CHAR Path[MAX_PATH];

    if (!GetBankPath(Path, _countof(Path)))
        return FALSE;
    Synth->Settings = new_fluid_settings();
    if (Synth->Settings == NULL)
        return FALSE;
    fluid_settings_setnum(Synth->Settings, "synth.sample-rate", SYNTH_RATE);
    fluid_settings_setnum(Synth->Settings, "synth.gain", 0.6);
    fluid_settings_setint(Synth->Settings, "synth.polyphony", 96);
    Synth->Synth = new_fluid_synth(Synth->Settings);
    return Synth->Synth != NULL && fluid_synth_sfload(Synth->Synth, Path, 1) != FLUID_FAILED;
}

static
MMRESULT
OpenWave(
    _In_ PSYNTH Synth)
{
    WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 2, SYNTH_RATE, SYNTH_RATE * 4, 4, 16, 0 };
    MMRESULT Result;
    UINT i;

    Result = waveOutOpen(&Synth->Wave, WAVE_MAPPER, &Format, (DWORD_PTR)Synth->Ready, 0, CALLBACK_EVENT);
    if (Result != MMSYSERR_NOERROR)
    {
        Synth->Wave = NULL;
        return Result;
    }
    for (i = 0; i < SYNTH_BUFFERS; i++)
    {
        Synth->Headers[i].lpData = (LPSTR)Synth->Samples[i];
        Synth->Headers[i].dwBufferLength = sizeof(Synth->Samples[i]);
        Result = waveOutPrepareHeader(Synth->Wave, &Synth->Headers[i], sizeof(Synth->Headers[i]));
        if (Result != MMSYSERR_NOERROR)
            return Result;
    }
    return MMSYSERR_NOERROR;
}

static
VOID
FreeSynth(
    _In_ PSYNTH Synth)
{
    UINT i;

    if (Synth->Thread != NULL)
    {
        SetEvent(Synth->Stop);
        WaitForSingleObject(Synth->Thread, INFINITE);
        CloseHandle(Synth->Thread);
    }
    if (Synth->Wave != NULL)
    {
        waveOutReset(Synth->Wave);
        for (i = 0; i < SYNTH_BUFFERS; i++)
        {
            if (Synth->Headers[i].dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(Synth->Wave, &Synth->Headers[i], sizeof(Synth->Headers[i]));
        }
        waveOutClose(Synth->Wave);
    }
    if (Synth->Synth != NULL)
        delete_fluid_synth(Synth->Synth);
    if (Synth->Settings != NULL)
        delete_fluid_settings(Synth->Settings);
    if (Synth->Ready != NULL)
        CloseHandle(Synth->Ready);
    if (Synth->Stop != NULL)
        CloseHandle(Synth->Stop);
    DeleteCriticalSection(&Synth->Lock);
    HeapFree(GetProcessHeap(), 0, Synth);
}

MMRESULT
SynthOpen(
    _Outptr_ PSYNTH *NewSynth)
{
    MMRESULT Result = MMSYSERR_NOMEM;
    PSYNTH Synth;

    *NewSynth = NULL;
    Synth = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Synth));
    if (Synth == NULL)
        return MMSYSERR_NOMEM;
    InitializeCriticalSection(&Synth->Lock);
    Synth->MasterVolume = FULL_VOLUME;
    Synth->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    Synth->Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (Synth->Stop != NULL && Synth->Ready != NULL)
        Result = CreateInstruments(Synth) ? OpenWave(Synth) : MMSYSERR_ERROR;
    if (Result == MMSYSERR_NOERROR)
    {
        Synth->Thread = CreateThread(NULL, 0, RenderThread, Synth, 0, NULL);
        if (Synth->Thread == NULL)
            Result = MMSYSERR_NOMEM;
    }
    if (Result != MMSYSERR_NOERROR)
    {
        FreeSynth(Synth);
        return Result;
    }
    SetThreadPriority(Synth->Thread, THREAD_PRIORITY_TIME_CRITICAL);
    InterlockedIncrement(&OpenCount);
    *NewSynth = Synth;
    return MMSYSERR_NOERROR;
}

VOID
SynthClose(
    _In_ PSYNTH Synth)
{
    LONG Count = InterlockedDecrement(&OpenCount);

    ASSERT(Count >= 0);
    UNREFERENCED_PARAMETER(Count);
    FreeSynth(Synth);
}

/* Called with the lock */
static
VOID
PlayExclusive(
    _In_ PSYNTH Synth,
    _In_reads_bytes_(Length) const BYTE *Data,
    _In_ DWORD Length)
{
    static const BYTE GsReset[] = { 0x42, 0x12, 0x40, 0x00, 0x7F, 0x00, 0x41, 0xF7 };

    if (Length == 6 && Data[1] == 0x7E && Data[3] == 0x09)
    {
        fluid_synth_system_reset(Synth->Synth);
        Synth->MasterVolume = FULL_VOLUME;
    }
    else if (Length == 11 && Data[1] == 0x41 && RtlEqualMemory(Data + 3, GsReset, sizeof(GsReset)))
    {
        fluid_synth_system_reset(Synth->Synth);
        Synth->MasterVolume = FULL_VOLUME;
    }
    else if (Length == 8 && Data[1] == 0x7F && Data[3] == 0x04 && Data[4] == 0x01)
    {
        Synth->MasterVolume = MulDiv((Data[5] & 0x7F) | (Data[6] & 0x7F) << 7, FULL_VOLUME, 0x3F80);
        Synth->MasterVolume = min(Synth->MasterVolume, FULL_VOLUME);
    }
}

/* Called with the lock */
static
VOID
PlayMessage(
    _In_ PSYNTH Synth,
    _In_ BYTE Status,
    _In_ BYTE Data1,
    _In_ BYTE Data2)
{
    INT Channel = Status & 0x0F;

    switch (Status & 0xF0)
    {
        case 0x80:
            fluid_synth_noteoff(Synth->Synth, Channel, Data1);
            break;
        case 0x90:
            if (Data2 != 0)
                fluid_synth_noteon(Synth->Synth, Channel, Data1, Data2);
            else
                fluid_synth_noteoff(Synth->Synth, Channel, Data1);
            break;
        case 0xA0:
            fluid_synth_key_pressure(Synth->Synth, Channel, Data1, Data2);
            break;
        case 0xB0:
            fluid_synth_cc(Synth->Synth, Channel, Data1, Data2);
            break;
        case 0xC0:
            fluid_synth_program_change(Synth->Synth, Channel, Data1);
            break;
        case 0xD0:
            fluid_synth_channel_pressure(Synth->Synth, Channel, Data1);
            break;
        case 0xE0:
            fluid_synth_pitch_bend(Synth->Synth, Channel, Data1 | Data2 << 7);
            break;
    }
}

VOID
SynthSend(
    _In_ PSYNTH Synth,
    _In_reads_bytes_(Length) const BYTE *Data,
    _In_ DWORD Length)
{
    DWORD i = 0, End, Size;
    BYTE Status;

    EnterCriticalSection(&Synth->Lock);
    while (i < Length)
    {
        if (Data[i] == 0xF0)
        {
            for (End = i + 1; End < Length && !(Data[End] & 0x80); End++)
                ;
            if (End < Length && Data[End] == 0xF7)
                PlayExclusive(Synth, Data + i, ++End - i);
            i = End;
            Synth->Running = 0;
            continue;
        }
        if (Data[i] >= 0xF8)
        {
            i++;
            continue;
        }
        if (Data[i] & 0x80)
            Synth->Running = Data[i++];
        Status = Synth->Running;
        if (Status < 0x80)
        {
            i++;
            continue;
        }
        Size = MidiMessageLength(Status) - 1;
        if (Size > Length - i)
            break;
        PlayMessage(Synth, Status, Size > 0 ? Data[i] & 0x7F : 0, Size > 1 ? Data[i + 1] & 0x7F : 0);
        i += Size;
        if (Status >= 0xF0)
            Synth->Running = 0;
    }
    LeaveCriticalSection(&Synth->Lock);
}

MMRESULT
SynthGetVolume(
    _Out_ PDWORD Current)
{
    if (ReadAcquire(&OpenCount) == 0)
        return MMSYSERR_NODRIVER;
    *Current = (DWORD)ReadAcquire(&Volume);
    return MMSYSERR_NOERROR;
}

MMRESULT
SynthSetVolume(
    _In_ DWORD NewVolume)
{
    if (ReadAcquire(&OpenCount) == 0)
        return MMSYSERR_NODRIVER;
    InterlockedExchange(&Volume, (LONG)NewVolume);
    return MMSYSERR_NOERROR;
}
