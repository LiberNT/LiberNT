/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MIDI messages in the events of USB devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <usbaudio/usbaudio.h>

/* Kinds of events: USB Device Class Definition for MIDI Devices 1.0, table 4-1 */
#define EVENT_COMMON_2 0x2
#define EVENT_COMMON_3 0x3
#define EVENT_EXCLUSIVE 0x4
#define EVENT_COMMON_1 0x5
#define EVENT_SINGLE_BYTE 0xF

static
BOOLEAN
Emit(
    _Inout_ PUA_MIDI_ENCODER Encoder,
    _In_ UCHAR Kind,
    _Out_writes_(UA_EVENT_BYTES) PUCHAR Event)
{
    ULONG i;

    ASSERT(Encoder->Count >= 1 && Encoder->Count <= RTL_NUMBER_OF(Encoder->Data));
    Event[0] = (UCHAR)((Encoder->Cable << 4) | Kind);
    for (i = 0; i < RTL_NUMBER_OF(Encoder->Data); i++)
        Event[1 + i] = i < Encoder->Count ? Encoder->Data[i] : 0;
    Encoder->Count = 0;
    return TRUE;
}

/* The length of a message with this status, or zero for one that does not exist */
static
UCHAR
MessageLength(
    _In_ UCHAR Status)
{
    if (Status < 0xF0)
        return (Status & 0xE0) == 0xC0 ? 2 : 3;
    switch (Status)
    {
        case 0xF1:
        case 0xF3: return 2;
        case 0xF2: return 3;
        case 0xF6: return 1;
        default: return 0;
    }
}

BOOLEAN
UaEncodeMidi(
    _Inout_ PUA_MIDI_ENCODER Encoder,
    _In_ UCHAR Byte,
    _Out_writes_(UA_EVENT_BYTES) PUCHAR Event)
{
    /* Messages of the clock may stand in the middle of any other */
    if (Byte >= 0xF8)
    {
        Event[0] = (UCHAR)((Encoder->Cable << 4) | EVENT_SINGLE_BYTE);
        Event[1] = Byte;
        Event[2] = Event[3] = 0;
        return TRUE;
    }
    if (Byte == 0xF7)
    {
        if (!Encoder->Exclusive)
            return FALSE;
        Encoder->Exclusive = FALSE;
        Encoder->Data[Encoder->Count++] = Byte;
        return Emit(Encoder, (UCHAR)(EVENT_EXCLUSIVE + Encoder->Count), Event);
    }
    if (Byte >= 0x80)
    {
        /* What came before and is not complete is dropped, as a synthesizer does it */
        Encoder->Exclusive = Byte == 0xF0;
        Encoder->Status = Byte < 0xF0 ? Byte : 0;
        Encoder->Needed = MessageLength(Byte);
        Encoder->Count = 0;
        if (Encoder->Needed == 0 && !Encoder->Exclusive)
            return FALSE;
        Encoder->Data[Encoder->Count++] = Byte;
        return Encoder->Needed == 1 && Emit(Encoder, EVENT_COMMON_1, Event);
    }
    if (Encoder->Exclusive)
    {
        Encoder->Data[Encoder->Count++] = Byte;
        return Encoder->Count == RTL_NUMBER_OF(Encoder->Data) && Emit(Encoder, EVENT_EXCLUSIVE, Event);
    }

    /* The status of a channel message holds until another one comes */
    if (Encoder->Count == 0)
    {
        if (Encoder->Status == 0)
            return FALSE;
        Encoder->Data[Encoder->Count++] = Encoder->Status;
        Encoder->Needed = MessageLength(Encoder->Status);
    }
    Encoder->Data[Encoder->Count++] = Byte;
    if (Encoder->Count < Encoder->Needed)
        return FALSE;
    return Emit(Encoder, Encoder->Data[0] < 0xF0 ? Encoder->Data[0] >> 4 : Encoder->Needed == 2 ? EVENT_COMMON_2 : EVENT_COMMON_3, Event);
}

ULONG
UaDecodeMidi(
    _In_reads_(UA_EVENT_BYTES) const UCHAR *Event,
    _Out_ PUCHAR Cable)
{
    static const UCHAR Lengths[16] = { 0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1 };

    *Cable = Event[0] >> 4;
    return Lengths[Event[0] & 0xF];
}
