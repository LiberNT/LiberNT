/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MIDI output and input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdmaud.h"

#define CAPTURE_SIZE 0x400

typedef struct _MIDI_STREAM
{
    HANDLE Pin;
    PSYNTH Synth;
    MIDIOPENDESC Open;
    DWORD Flags;
    CRITICAL_SECTION Lock;

    /* The rest is for input */
    HANDLE Thread;
    HANDLE Stop;
    BOOL Started;
    DWORD StartTime;
    LPMIDIHDR First;
    LPMIDIHDR Last;
    BYTE Message[3];
    UINT MessageLength;
} MIDI_STREAM, *PMIDI_STREAM;

static
VOID
Notify(
    _In_ PMIDI_STREAM Stream,
    _In_ UINT Message,
    _In_ DWORD_PTR Param1,
    _In_ DWORD_PTR Param2)
{
    DriverCallback(Stream->Open.dwCallback, HIWORD(Stream->Flags), (HDRVR)Stream->Open.hMidi, Message, Stream->Open.dwInstance, Param1, Param2);
}

static
MMRESULT
OpenSynthStream(
    _In_ const MIDIOPENDESC *Open,
    _In_ DWORD Flags,
    _Outptr_ PMIDI_STREAM *NewStream)
{
    PMIDI_STREAM Stream;
    MMRESULT Result;

    Stream = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Stream));
    if (Stream == NULL)
        return MMSYSERR_NOMEM;
    Result = SynthOpen(&Stream->Synth);
    if (Result != MMSYSERR_NOERROR)
    {
        HeapFree(GetProcessHeap(), 0, Stream);
        return Result;
    }
    Stream->Open = *Open;
    Stream->Flags = Flags;
    InitializeCriticalSection(&Stream->Lock);
    *NewStream = Stream;
    return MMSYSERR_NOERROR;
}

static
MMRESULT
OpenStream(
    _In_ UINT Index,
    _In_ BOOL Capture,
    _In_ const MIDIOPENDESC *Open,
    _In_ DWORD Flags,
    _Outptr_ PMIDI_STREAM *NewStream)
{
    PMIDI_STREAM Stream;
    MIDI_DEVICE Device;
    MMRESULT Result;

    *NewStream = NULL;
    if (!Capture && SynthPresent() && Index-- == 0)
        return OpenSynthStream(Open, Flags, NewStream);
    if (!DeviceGet(Capture, Index, &Device))
        return MMSYSERR_BADDEVICEID;
    Stream = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Stream));
    if (Stream == NULL)
        return MMSYSERR_NOMEM;
    Result = DeviceOpen(&Device, Capture, &Stream->Pin);
    if (Result == MMSYSERR_NOERROR && !DeviceSetState(Stream->Pin, Capture ? KSSTATE_PAUSE : KSSTATE_RUN))
    {
        CloseHandle(Stream->Pin);
        Result = MMSYSERR_ERROR;
    }
    if (Result != MMSYSERR_NOERROR)
    {
        HeapFree(GetProcessHeap(), 0, Stream);
        return Result;
    }
    Stream->Open = *Open;
    Stream->Flags = Flags;
    InitializeCriticalSection(&Stream->Lock);
    *NewStream = Stream;
    return MMSYSERR_NOERROR;
}

static
VOID
CloseStream(
    _In_ PMIDI_STREAM Stream)
{
    if (Stream->Synth != NULL)
    {
        SynthClose(Stream->Synth);
    }
    else
    {
        DeviceSetState(Stream->Pin, KSSTATE_STOP);
        CloseHandle(Stream->Pin);
    }
    DeleteCriticalSection(&Stream->Lock);
    HeapFree(GetProcessHeap(), 0, Stream);
}

/* Returns when the device has taken the bytes, which are one packet that is due at once */
static
BOOL
SendBytes(
    _In_ PMIDI_STREAM Stream,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ DWORD Length)
{
    DWORD Size = sizeof(KSMUSICFORMAT) + ((Length + 3) & ~3), Returned;
    KSSTREAM_HEADER Header;
    PKSMUSICFORMAT Packet;
    OVERLAPPED Overlapped;
    BOOL Sent = FALSE;

    if (Stream->Synth != NULL)
    {
        SynthSend(Stream->Synth, Data, Length);
        return TRUE;
    }

    Packet = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Packet != NULL && Overlapped.hEvent != NULL)
    {
        Packet->ByteCount = Length;
        CopyMemory(Packet + 1, Data, Length);
        ZeroMemory(&Header, sizeof(Header));
        Header.Size = sizeof(Header);
        Header.PresentationTime.Numerator = Header.PresentationTime.Denominator = 1;
        Header.Data = Packet;
        Header.FrameExtent = Header.DataUsed = Size;
        Sent = DeviceIoControl(Stream->Pin, IOCTL_KS_WRITE_STREAM, NULL, 0, &Header, sizeof(Header), &Returned, &Overlapped);
        if (!Sent && GetLastError() == ERROR_IO_PENDING)
            Sent = GetOverlappedResult(Stream->Pin, &Overlapped, &Returned, TRUE);
    }
    if (Overlapped.hEvent != NULL)
        CloseHandle(Overlapped.hEvent);
    if (Packet != NULL)
        HeapFree(GetProcessHeap(), 0, Packet);
    return Sent;
}

UINT
MidiMessageLength(
    _In_ BYTE Status)
{
    if (Status >= 0xF0)
        return Status == 0xF2 ? 3 : (Status == 0xF1 || Status == 0xF3) ? 2 : 1;
    return (Status & 0xE0) == 0xC0 ? 2 : 3;
}

static
MMRESULT
SendLong(
    _In_ PMIDI_STREAM Stream,
    _Inout_ LPMIDIHDR Header)
{
    if (!(Header->dwFlags & MHDR_PREPARED))
        return MIDIERR_UNPREPARED;
    if (!SendBytes(Stream, Header->lpData, Header->dwBufferLength))
        return MIDIERR_NOTREADY;
    Header->dwFlags &= ~MHDR_INQUEUE;
    Header->dwFlags |= MHDR_DONE;
    Notify(Stream, MOM_DONE, (DWORD_PTR)Header, 0);
    return MMSYSERR_NOERROR;
}

/* Lets go of the pedal and of all notes on every channel */
static
MMRESULT
ResetOutput(
    _In_ PMIDI_STREAM Stream)
{
    BYTE Messages[16][6];
    UINT i;

    for (i = 0; i < 16; i++)
    {
        Messages[i][0] = Messages[i][3] = (BYTE)(0xB0 | i);
        Messages[i][1] = 64;
        Messages[i][2] = Messages[i][5] = 0;
        Messages[i][4] = 123;
    }
    return SendBytes(Stream, Messages, sizeof(Messages)) ? MMSYSERR_NOERROR : MIDIERR_NOTREADY;
}

static
MMRESULT
GetOutputCaps(
    _In_ UINT Index,
    _Out_writes_bytes_(Size) LPMIDIOUTCAPSW Caps,
    _In_ DWORD Size)
{
    MIDI_DEVICE Device;
    MIDIOUTCAPSW Full;

    if (SynthPresent() && Index-- == 0)
    {
        SynthGetCaps(&Full);
        CopyMemory(Caps, &Full, min(Size, sizeof(Full)));
        return MMSYSERR_NOERROR;
    }
    if (!DeviceGet(FALSE, Index, &Device))
        return MMSYSERR_BADDEVICEID;
    ZeroMemory(&Full, sizeof(Full));
    Full.wMid = MM_MICROSOFT;
    Full.wPid = MM_MSFT_WDMAUDIO_MIDIOUT;
    Full.vDriverVersion = 0x0A00;
    Full.wTechnology = MOD_MIDIPORT;
    Full.wChannelMask = 0xFFFF;
    lstrcpynW(Full.szPname, Device.Name, _countof(Full.szPname));
    CopyMemory(Caps, &Full, min(Size, sizeof(Full)));
    return MMSYSERR_NOERROR;
}

DWORD
WINAPI
modMessage(
    _In_ UINT Id,
    _In_ UINT Message,
    _In_ DWORD_PTR User,
    _In_ DWORD_PTR Param1,
    _In_ DWORD_PTR Param2)
{
    PMIDI_STREAM Stream = (PMIDI_STREAM)User;
    MMRESULT Result;
    BYTE Status;

    switch (Message)
    {
        case DRVM_INIT:
        case DRVM_EXIT:
        case DRVM_ENABLE:
        case DRVM_DISABLE:
            return MMSYSERR_NOERROR;
        case MODM_GETNUMDEVS:
            return DeviceCount(FALSE) + (SynthPresent() ? 1 : 0);
        case MODM_GETDEVCAPS:
            return GetOutputCaps(Id, (LPMIDIOUTCAPSW)Param1, (DWORD)Param2);
        case MODM_OPEN:
            Result = OpenStream(Id, FALSE, (const MIDIOPENDESC *)Param1, (DWORD)Param2, &Stream);
            if (Result != MMSYSERR_NOERROR)
                return Result;
            *(PMIDI_STREAM *)User = Stream;
            Notify(Stream, MOM_OPEN, 0, 0);
            return MMSYSERR_NOERROR;
        case MODM_CLOSE:
            ResetOutput(Stream);
            Notify(Stream, MOM_CLOSE, 0, 0);
            CloseStream(Stream);
            return MMSYSERR_NOERROR;
        case MODM_DATA:
            Status = LOBYTE(Param1);
            return SendBytes(Stream, &Param1, (Status & 0x80) ? MidiMessageLength(Status) : 2) ? MMSYSERR_NOERROR : MIDIERR_NOTREADY;
        case MODM_LONGDATA:
            return SendLong(Stream, (LPMIDIHDR)Param1);
        case MODM_RESET:
            return ResetOutput(Stream);
        case MODM_GETVOLUME:
            if (Id != 0 || !SynthPresent())
                return MMSYSERR_NOTSUPPORTED;
            return SynthGetVolume((PDWORD)Param1);
        case MODM_SETVOLUME:
            if (Id != 0 || !SynthPresent())
                return MMSYSERR_NOTSUPPORTED;
            return SynthSetVolume((DWORD)Param1);

        /* winmm prepares the headers itself when the driver does not */
        default:
            return MMSYSERR_NOTSUPPORTED;
    }
}

/* Called with the lock */
static
VOID
ReturnBuffer(
    _In_ PMIDI_STREAM Stream,
    _In_ UINT Message,
    _In_ DWORD Time)
{
    LPMIDIHDR Header = Stream->First;

    Stream->First = Header->lpNext;
    if (Stream->First == NULL)
        Stream->Last = NULL;
    Header->lpNext = NULL;
    Header->dwFlags &= ~MHDR_INQUEUE;
    Header->dwFlags |= MHDR_DONE;
    Notify(Stream, Message, (DWORD_PTR)Header, Time);
}

/* Called with the lock. System exclusive data fills the buffers of the client, everything else is told at once. */
static
VOID
ReceiveByte(
    _In_ PMIDI_STREAM Stream,
    _In_ BYTE Byte,
    _In_ DWORD Time)
{
    LPMIDIHDR Header = Stream->First;

    if (Byte >= 0xF8)
    {
        Notify(Stream, MIM_DATA, Byte, Time);
        return;
    }
    if (Byte & 0x80)
        Stream->MessageLength = 0;
    if (Byte == 0xF0 || Byte == 0xF7 || (Stream->MessageLength == 1 && Stream->Message[0] == 0xF0))
    {
        Stream->Message[0] = Byte == 0xF7 ? 0 : 0xF0;
        Stream->MessageLength = Byte == 0xF7 ? 0 : 1;
        if (Header == NULL)
            return;
        Header->lpData[Header->dwBytesRecorded++] = Byte;
        if (Byte == 0xF7 || Header->dwBytesRecorded == Header->dwBufferLength)
            ReturnBuffer(Stream, MIM_LONGDATA, Time);
        return;
    }
    if (Stream->MessageLength == 0 && !(Byte & 0x80))
    {
        if (!(Stream->Message[0] & 0x80))
            return;
        Stream->MessageLength = 1;
    }
    Stream->Message[Stream->MessageLength++] = Byte;
    if (Stream->MessageLength < MidiMessageLength(Stream->Message[0]))
        return;
    Notify(Stream, MIM_DATA, Stream->Message[0] | ((DWORD)(Stream->MessageLength > 1 ? Stream->Message[1] : 0) << 8) |
                             ((DWORD)(Stream->MessageLength > 2 ? Stream->Message[2] : 0) << 16), Time);
    Stream->MessageLength = 0;
}

static
VOID
ReceivePackets(
    _In_ PMIDI_STREAM Stream,
    _In_reads_bytes_(Length) const BYTE *Data,
    _In_ DWORD Length)
{
    KSMUSICFORMAT Packet;
    DWORD i, Time;

    EnterCriticalSection(&Stream->Lock);
    Time = timeGetTime() - Stream->StartTime;
    while (Stream->Started && Length >= sizeof(Packet))
    {
        CopyMemory(&Packet, Data, sizeof(Packet));
        Data += sizeof(Packet);
        Length -= sizeof(Packet);
        if (Packet.ByteCount > Length)
            break;
        for (i = 0; i < Packet.ByteCount; i++)
            ReceiveByte(Stream, Data[i], Time);
        Packet.ByteCount = min((Packet.ByteCount + 3) & ~3, Length);
        Data += Packet.ByteCount;
        Length -= Packet.ByteCount;
    }
    LeaveCriticalSection(&Stream->Lock);
}

static
DWORD
WINAPI
CaptureThread(
    _In_ PVOID Parameter)
{
    PMIDI_STREAM Stream = Parameter;
    DWORD Data[CAPTURE_SIZE / sizeof(DWORD)], Returned;
    KSSTREAM_HEADER Header;
    OVERLAPPED Overlapped;
    HANDLE Handles[2];
    BOOL Read = TRUE;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Overlapped.hEvent == NULL)
        return 0;
    Handles[0] = Stream->Stop;
    Handles[1] = Overlapped.hEvent;
    while (Read)
    {
        ZeroMemory(&Header, sizeof(Header));
        Header.Size = sizeof(Header);
        Header.PresentationTime.Numerator = Header.PresentationTime.Denominator = 1;
        Header.Data = Data;
        Header.FrameExtent = sizeof(Data);
        Read = DeviceIoControl(Stream->Pin, IOCTL_KS_READ_STREAM, NULL, 0, &Header, sizeof(Header), &Returned, &Overlapped);
        if (!Read && GetLastError() == ERROR_IO_PENDING)
        {
            if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0)
                CancelIoEx(Stream->Pin, &Overlapped);
            Read = GetOverlappedResult(Stream->Pin, &Overlapped, &Returned, TRUE);
        }
        if (Read)
            ReceivePackets(Stream, (const BYTE *)Data, min(Header.DataUsed, sizeof(Data)));
        if (WaitForSingleObject(Stream->Stop, 0) == WAIT_OBJECT_0)
            break;
    }
    CloseHandle(Overlapped.hEvent);
    return 0;
}

static
MMRESULT
OpenInput(
    _In_ PMIDI_STREAM Stream)
{
    Stream->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Stream->Stop != NULL)
        Stream->Thread = CreateThread(NULL, 0, CaptureThread, Stream, 0, NULL);
    if (Stream->Thread != NULL)
        return MMSYSERR_NOERROR;
    if (Stream->Stop != NULL)
        CloseHandle(Stream->Stop);
    CloseStream(Stream);
    return MMSYSERR_NOMEM;
}

static
MMRESULT
CloseInput(
    _In_ PMIDI_STREAM Stream)
{
    if (Stream->First != NULL)
        return MIDIERR_STILLPLAYING;
    SetEvent(Stream->Stop);
    WaitForSingleObject(Stream->Thread, INFINITE);
    CloseHandle(Stream->Thread);
    CloseHandle(Stream->Stop);
    Notify(Stream, MIM_CLOSE, 0, 0);
    CloseStream(Stream);
    return MMSYSERR_NOERROR;
}

static
MMRESULT
AddBuffer(
    _In_ PMIDI_STREAM Stream,
    _Inout_ LPMIDIHDR Header)
{
    if (!(Header->dwFlags & MHDR_PREPARED))
        return MIDIERR_UNPREPARED;
    if (Header->dwFlags & MHDR_INQUEUE)
        return MIDIERR_STILLPLAYING;
    if (Header->dwBufferLength == 0)
        return MMSYSERR_INVALPARAM;
    EnterCriticalSection(&Stream->Lock);
    Header->dwFlags &= ~MHDR_DONE;
    Header->dwFlags |= MHDR_INQUEUE;
    Header->dwBytesRecorded = 0;
    Header->lpNext = NULL;
    if (Stream->Last != NULL)
        Stream->Last->lpNext = Header;
    else
        Stream->First = Header;
    Stream->Last = Header;
    LeaveCriticalSection(&Stream->Lock);
    return MMSYSERR_NOERROR;
}

static
MMRESULT
SwitchInput(
    _In_ PMIDI_STREAM Stream,
    _In_ BOOL Start,
    _In_ BOOL Reset)
{
    BOOL Changed;

    Changed = DeviceSetState(Stream->Pin, Start ? KSSTATE_RUN : KSSTATE_PAUSE);
    EnterCriticalSection(&Stream->Lock);
    if (Start && !Stream->Started)
        Stream->StartTime = timeGetTime();
    Stream->Started = Start && Changed;
    Stream->MessageLength = 0;
    Stream->Message[0] = 0;
    while (Reset && Stream->First != NULL)
        ReturnBuffer(Stream, MIM_LONGDATA, timeGetTime() - Stream->StartTime);
    LeaveCriticalSection(&Stream->Lock);
    return Changed ? MMSYSERR_NOERROR : MMSYSERR_ERROR;
}

static
MMRESULT
GetInputCaps(
    _In_ UINT Index,
    _Out_writes_bytes_(Size) LPMIDIINCAPSW Caps,
    _In_ DWORD Size)
{
    MIDI_DEVICE Device;
    MIDIINCAPSW Full;

    if (!DeviceGet(TRUE, Index, &Device))
        return MMSYSERR_BADDEVICEID;
    ZeroMemory(&Full, sizeof(Full));
    Full.wMid = MM_MICROSOFT;
    Full.wPid = MM_MSFT_WDMAUDIO_MIDIIN;
    Full.vDriverVersion = 0x0A00;
    lstrcpynW(Full.szPname, Device.Name, _countof(Full.szPname));
    CopyMemory(Caps, &Full, min(Size, sizeof(Full)));
    return MMSYSERR_NOERROR;
}

DWORD
WINAPI
midMessage(
    _In_ UINT Id,
    _In_ UINT Message,
    _In_ DWORD_PTR User,
    _In_ DWORD_PTR Param1,
    _In_ DWORD_PTR Param2)
{
    PMIDI_STREAM Stream = (PMIDI_STREAM)User;
    MMRESULT Result;

    switch (Message)
    {
        case DRVM_INIT:
        case DRVM_EXIT:
        case DRVM_ENABLE:
        case DRVM_DISABLE:
            return MMSYSERR_NOERROR;
        case MIDM_GETNUMDEVS:
            return DeviceCount(TRUE);
        case MIDM_GETDEVCAPS:
            return GetInputCaps(Id, (LPMIDIINCAPSW)Param1, (DWORD)Param2);
        case MIDM_OPEN:
            Result = OpenStream(Id, TRUE, (const MIDIOPENDESC *)Param1, (DWORD)Param2, &Stream);
            if (Result == MMSYSERR_NOERROR)
                Result = OpenInput(Stream);
            if (Result != MMSYSERR_NOERROR)
                return Result;
            *(PMIDI_STREAM *)User = Stream;
            Notify(Stream, MIM_OPEN, 0, 0);
            return MMSYSERR_NOERROR;
        case MIDM_CLOSE:
            return CloseInput(Stream);
        case MIDM_ADDBUFFER:
            return AddBuffer(Stream, (LPMIDIHDR)Param1);
        case MIDM_START:
            return SwitchInput(Stream, TRUE, FALSE);
        case MIDM_STOP:
            return SwitchInput(Stream, FALSE, FALSE);
        case MIDM_RESET:
            return SwitchInput(Stream, FALSE, TRUE);
        default:
            return MMSYSERR_NOTSUPPORTED;
    }
}
