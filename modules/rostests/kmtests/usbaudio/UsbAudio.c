/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the library of the USB audio drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <windef.h>
#include <ks.h>
#include <usbaudio/usbaudio.h>

/* A headset of class 1: speakers with mute and volume, and a microphone */
static const UCHAR Headset[] =
{
    0x09, 0x02, 0x00, 0x00, 0x03, 0x01, 0x00, 0x80, 0x32,
    0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00,
    0x0A, 0x24, 0x01, 0x00, 0x01, 0x47, 0x00, 0x02, 0x01, 0x02,
    0x0C, 0x24, 0x02, 0x01, 0x01, 0x01, 0x00, 0x02, 0x03, 0x00, 0x00, 0x00,
    0x0A, 0x24, 0x06, 0x02, 0x01, 0x01, 0x01, 0x02, 0x02, 0x00,
    0x09, 0x24, 0x03, 0x03, 0x02, 0x03, 0x04, 0x02, 0x00,
    0x0C, 0x24, 0x02, 0x04, 0x02, 0x04, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00,
    0x09, 0x24, 0x06, 0x05, 0x04, 0x01, 0x43, 0x00, 0x00,
    0x09, 0x24, 0x03, 0x06, 0x01, 0x01, 0x00, 0x05, 0x00,
    /* Interface 1: 16 bits, stereo, 44100 and 48000 Hz */
    0x09, 0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00,
    0x09, 0x04, 0x01, 0x01, 0x01, 0x01, 0x02, 0x00, 0x00,
    0x07, 0x24, 0x01, 0x01, 0x01, 0x01, 0x00,
    0x0E, 0x24, 0x02, 0x01, 0x02, 0x02, 0x10, 0x02, 0x44, 0xAC, 0x00, 0x80, 0xBB, 0x00,
    0x09, 0x05, 0x01, 0x09, 0xC8, 0x00, 0x01, 0x00, 0x00,
    0x07, 0x25, 0x01, 0x01, 0x01, 0x01, 0x00,
    /* Interface 2: 16 bits, mono, 8000 to 48000 Hz */
    0x09, 0x04, 0x02, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00,
    0x09, 0x04, 0x02, 0x01, 0x01, 0x01, 0x02, 0x00, 0x00,
    0x07, 0x24, 0x01, 0x06, 0x01, 0x01, 0x00,
    0x0E, 0x24, 0x02, 0x01, 0x01, 0x02, 0x10, 0x00, 0x40, 0x1F, 0x00, 0x80, 0xBB, 0x00,
    0x09, 0x05, 0x82, 0x0D, 0x64, 0x00, 0x01, 0x00, 0x00,
    0x07, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00
};

/* Class 2: a clock behind a selector, 24 bits in four bytes, and an endpoint for feedback */
static const UCHAR Interface2[] =
{
    0x09, 0x02, 0x00, 0x00, 0x02, 0x01, 0x00, 0x80, 0x32,
    0x08, 0x0B, 0x00, 0x02, 0x01, 0x00, 0x20, 0x00,
    0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x20, 0x00,
    0x09, 0x24, 0x01, 0x00, 0x02, 0x08, 0x00, 0x00, 0x00,
    0x08, 0x24, 0x0A, 0x29, 0x01, 0x07, 0x00, 0x00,
    0x08, 0x24, 0x0B, 0x28, 0x01, 0x29, 0x03, 0x00,
    0x11, 0x24, 0x02, 0x01, 0x01, 0x01, 0x00, 0x28, 0x02, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x12, 0x24, 0x06, 0x02, 0x01, 0x03, 0x00, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00,
    0x0C, 0x24, 0x03, 0x03, 0x01, 0x03, 0x00, 0x02, 0x28, 0x00, 0x00, 0x00,
    0x09, 0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x20, 0x00,
    0x09, 0x04, 0x01, 0x01, 0x02, 0x01, 0x02, 0x20, 0x00,
    0x10, 0x24, 0x01, 0x01, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x02, 0x03, 0x00, 0x00, 0x00, 0x00,
    0x06, 0x24, 0x02, 0x01, 0x04, 0x18,
    0x07, 0x05, 0x01, 0x05, 0xC8, 0x00, 0x01,
    0x08, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x07, 0x05, 0x81, 0x11, 0x04, 0x00, 0x04
};

/* Class 1 MIDI with one cable out and two in */
static const UCHAR Midi[] =
{
    0x09, 0x02, 0x00, 0x00, 0x02, 0x01, 0x00, 0x80, 0x32,
    0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00,
    0x09, 0x24, 0x01, 0x00, 0x01, 0x09, 0x00, 0x01, 0x01,
    0x09, 0x04, 0x01, 0x00, 0x02, 0x01, 0x03, 0x00, 0x00,
    0x07, 0x24, 0x01, 0x00, 0x01, 0x41, 0x00,
    0x06, 0x24, 0x02, 0x01, 0x01, 0x00,
    0x09, 0x05, 0x02, 0x02, 0x40, 0x00, 0x00, 0x00, 0x00,
    0x05, 0x25, 0x01, 0x01, 0x01,
    0x09, 0x05, 0x82, 0x02, 0x40, 0x00, 0x00, 0x00, 0x00,
    0x06, 0x25, 0x01, 0x02, 0x03, 0x04
};

static
PUA_FUNCTION
Read(
    _In_reads_bytes_(Length) const UCHAR *Descriptors,
    _In_ ULONG Length)
{
    PUA_FUNCTION Function = NULL;

    ok_eq_hex(UaReadFunction(Descriptors, Length, &Function), STATUS_SUCCESS);
    return Function;
}

static
VOID
TestClass1(VOID)
{
    PUA_FUNCTION Function = Read(Headset, sizeof(Headset));
    PUA_ENTITY Entity;
    PUA_SETTING Setting;

    if (skip(Function != NULL, "The headset cannot be read\n"))
        return;
    ok_eq_uint(Function->Class, 1);
    ok_eq_uint(Function->ControlInterface, 0);
    ok_eq_ulong(Function->EntityCount, 6UL);
    ok_eq_ulong(Function->SettingCount, 2UL);
    ok_eq_ulong(Function->CableCount, 0UL);

    Entity = UaFindEntity(Function, 2);
    ok(Entity != NULL && Entity->Type == UaFeatureUnit, "No feature unit\n");
    if (Entity != NULL)
    {
        ok_eq_uint(Entity->Channels, 2);
        ok_eq_hex(Entity->Controls[0], 1UL << (UA_FEATURE_MUTE - 1));
        ok_eq_hex(Entity->Controls[1], 1UL << (UA_FEATURE_VOLUME - 1));
        ok_eq_hex(Entity->Controls[2], 1UL << (UA_FEATURE_VOLUME - 1));
        ok_eq_uint(Entity->Sources[0], 1);
    }
    Entity = UaFindEntity(Function, 5);
    ok(Entity != NULL && Entity->Controls[0] == ((1UL << (UA_FEATURE_MUTE - 1)) | (1UL << (UA_FEATURE_VOLUME - 1)) | (1UL << (UA_FEATURE_AUTOMATIC_GAIN - 1))),
       "Controls of the microphone\n");
    ok(UaFindEntity(Function, 7) == NULL && UaFindEntity(Function, 0) == NULL, "An entity that is not there\n");

    Entity = UaFindFarTerminal(Function, UaFindEntity(Function, 1));
    ok(Entity != NULL && Entity->Id == 3 && Entity->Kind == 0x0302, "The headphones\n");
    Entity = UaFindFarTerminal(Function, UaFindEntity(Function, 6));
    ok(Entity != NULL && Entity->Id == 4 && Entity->Kind == 0x0402, "The microphone\n");

    Setting = &Function->Settings[0];
    ok_eq_uint(Setting->Interface, 1);
    ok_eq_uint(Setting->Alternate, 1);
    ok_eq_uint(Setting->Terminal, 1);
    ok_eq_bool(Setting->Input, FALSE);
    ok_eq_uint(Setting->Encoding, UaPcm);
    ok_eq_uint(Setting->Channels, 2);
    ok_eq_uint(Setting->ContainerBytes, 2);
    ok_eq_uint(Setting->ValidBits, 16);
    ok_eq_uint(Setting->Synchronization, UaAdaptive);
    ok_eq_ulong(Setting->MaximumPacket, 200UL);
    ok_eq_bool(Setting->RateControl, TRUE);
    ok_eq_bool(UaSettingHasRate(Setting, 44100), TRUE);
    ok_eq_bool(UaSettingHasRate(Setting, 48000), TRUE);
    ok_eq_bool(UaSettingHasRate(Setting, 46000), FALSE);

    Setting = &Function->Settings[1];
    ok_eq_bool(Setting->Input, TRUE);
    ok_eq_uint(Setting->Endpoint, 0x82);
    ok_eq_uint(Setting->Synchronization, UaSynchronous);
    ok_eq_bool(Setting->RateControl, FALSE);
    ok_eq_bool(UaSettingHasRate(Setting, 8000), TRUE);
    ok_eq_bool(UaSettingHasRate(Setting, 11025), TRUE);
    ok_eq_bool(UaSettingHasRate(Setting, 7999), FALSE);
    ok_eq_bool(UaSettingHasRate(Setting, 48001), FALSE);
    UaFreeFunction(Function);
}

static
VOID
TestClass2(VOID)
{
    PUA_FUNCTION Function = Read(Interface2, sizeof(Interface2));
    PUA_ENTITY Entity;
    PUA_SETTING Setting;

    if (skip(Function != NULL, "The interface cannot be read\n"))
        return;
    ok_eq_uint(Function->Class, 2);
    ok_eq_ulong(Function->EntityCount, 5UL);
    ok_eq_ulong(Function->SettingCount, 1UL);
    Entity = UaFindEntity(Function, 0x28);
    ok(Entity != NULL && Entity->Type == UaClockSelector && Entity->SourceCount == 1 && Entity->Sources[0] == 0x29, "The clock selector\n");
    Entity = UaFindEntity(Function, 1);
    ok(Entity != NULL && Entity->Clock == 0x28 && Entity->Channels == 2 && Entity->ChannelMask == 3, "The input terminal\n");

    /* Controls have two bits; one that can only be read is marked */
    Entity = UaFindEntity(Function, 2);
    ok(Entity != NULL && Entity->Channels == 2, "The feature unit\n");
    if (Entity != NULL)
    {
        ok_eq_hex(Entity->Controls[0], 1UL << (UA_FEATURE_MUTE - 1));
        ok_eq_hex(Entity->Controls[1], 1UL << (UA_FEATURE_VOLUME - 1));
        ok_eq_hex(Entity->Controls[2], 1UL << (UA_FEATURE_VOLUME - 1));
        ok_eq_hex(Entity->ReadOnlyControls, 1UL << (UA_FEATURE_VOLUME - 1));
    }
    Setting = &Function->Settings[0];
    ok_eq_uint(Setting->ContainerBytes, 4);
    ok_eq_uint(Setting->ValidBits, 24);
    ok_eq_uint(Setting->Synchronization, UaAsynchronous);
    ok_eq_uint(Setting->FeedbackEndpoint, 0x81);
    ok_eq_uint(Setting->FeedbackPacket, 4);
    ok_eq_uint(Setting->FeedbackInterval, 4);
    UaFreeFunction(Function);
}

static
VOID
TestMidi(VOID)
{
    PUA_FUNCTION Function = Read(Midi, sizeof(Midi));

    if (skip(Function != NULL, "The MIDI device cannot be read\n"))
        return;
    ok_eq_ulong(Function->SettingCount, 0UL);
    ok_eq_ulong(Function->CableCount, 3UL);
    if (Function->CableCount == 3)
    {
        ok(!Function->Cables[0].Input && Function->Cables[0].Number == 0 && Function->Cables[0].Endpoint == 0x02, "The cable out\n");
        ok(Function->Cables[1].Input && Function->Cables[1].Number == 0 && Function->Cables[1].Endpoint == 0x82, "The first cable in\n");
        ok(Function->Cables[2].Input && Function->Cables[2].Number == 1, "The second cable in\n");
    }
    UaFreeFunction(Function);
}

/* Whatever a device sends, nothing outside of it is read and no pointer leads out of it */
static
VOID
TestDamage(
    _In_reads_bytes_(Length) const UCHAR *Descriptors,
    _In_ ULONG Length)
{
    static const UCHAR Values[] = { 0x00, 0x01, 0x02, 0x7F, 0x80, 0xFF };
    ULONG i, j, k, Read = 0, Outside = 0;
    PUA_FUNCTION Function;
    PUCHAR Copy, End;

    for (i = 0; i <= Length; i++)
    {
        /* The copy ends where its pool block ends */
        Copy = ExAllocatePoolWithTag(NonPagedPoolNx, max(i, 1), UA_TAG);
        if (skip(Copy != NULL, "There is no memory\n"))
            return;
        RtlCopyMemory(Copy, Descriptors, i);
        if (NT_SUCCESS(UaReadFunction(Copy, i, &Function)))
        {
            Read++;
            UaFreeFunction(Function);
        }
        ExFreePoolWithTag(Copy, UA_TAG);
    }
    ok(Read != 0, "No part of the descriptors can be read\n");

    Copy = ExAllocatePoolWithTag(NonPagedPoolNx, Length, UA_TAG);
    if (skip(Copy != NULL, "There is no memory\n"))
        return;
    End = Copy + Length;
    for (i = 0; i < Length; i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(Values); j++)
        {
            RtlCopyMemory(Copy, Descriptors, Length);
            Copy[i] = Values[j];
            if (!NT_SUCCESS(UaReadFunction(Copy, Length, &Function)))
                continue;
            for (k = 0; k < Function->EntityCount; k++)
            {
                Outside += Function->Entities[k].SourceCount != 0 && Function->Entities[k].Sources + Function->Entities[k].SourceCount > End;
                UaFindFarTerminal(Function, &Function->Entities[k]);
            }
            for (k = 0; k < Function->SettingCount; k++)
            {
                if (Function->Class == 1)
                    Outside += Function->Settings[k].Rates + 3 * (Function->Settings[k].RateCount != 0 ? Function->Settings[k].RateCount : 2) > End;
            }
            UaFreeFunction(Function);
        }
    }
    ok_eq_ulong(Outside, 0UL);
    ExFreePoolWithTag(Copy, UA_TAG);
}

/* Thirty mixers that take the signal of each other sixteen times: the number of paths has no bound, the search must have one */
static
VOID
TestCrossedPaths(VOID)
{
    static UCHAR Crossed[9 + 9 + 30 * 24 + 12 + 9];
    PUCHAR Next = Crossed;
    PUA_FUNCTION Function;
    UCHAR Unit, i;

    RtlCopyMemory(Next, Headset, 18);
    Next += 18;
    for (Unit = 1; Unit <= 30; Unit++, Next += 24)
    {
        Next[0] = 24;
        Next[1] = 0x24;
        Next[2] = 0x04;
        Next[3] = Unit;
        Next[4] = 14;
        for (i = 0; i < 14; i++)
            Next[5 + i] = (UCHAR)(1 + (Unit + i) % 30);
        Next[19] = 2;
    }
    RtlCopyMemory(Next, Headset + 28, 12);
    Next[3] = 40;
    Next += 12;
    RtlCopyMemory(Next, Headset + 50, 9);
    Next[3] = 41;
    Next[7] = 1;
    Function = Read(Crossed, sizeof(Crossed));
    if (skip(Function != NULL, "The mixers cannot be read\n"))
        return;
    ok_eq_ulong(Function->EntityCount, 32UL);
    ok_eq_pointer(UaFindFarTerminal(Function, UaFindEntity(Function, 40)), NULL);
    UaFreeFunction(Function);
}

/* A chain of 252 selectors must not use up the stack */
static
VOID
TestLongChain(VOID)
{
    static UCHAR Chain[18 + 12 + 252 * 7 + 9];
    PUCHAR Next = Chain;
    PUA_FUNCTION Function;
    PUA_ENTITY Far;
    ULONG Unit;

    RtlCopyMemory(Next, Headset, 18);
    RtlCopyMemory(Next + 18, Headset + 28, 12);
    Next += 30;
    for (Unit = 2; Unit <= 253; Unit++, Next += 7)
    {
        Next[0] = 7;
        Next[1] = 0x24;
        Next[2] = 0x05;
        Next[3] = (UCHAR)Unit;
        Next[4] = 1;
        Next[5] = (UCHAR)(Unit - 1);
    }
    RtlCopyMemory(Next, Headset + 50, 9);
    Next[3] = 254;
    Next[7] = 253;
    Function = Read(Chain, sizeof(Chain));
    if (skip(Function != NULL, "The chain cannot be read\n"))
        return;
    ok_eq_ulong(Function->EntityCount, 254UL);
    Far = UaFindFarTerminal(Function, UaFindEntity(Function, 1));
    ok(Far != NULL && Far->Id == 254, "The end of the chain\n");
    UaFreeFunction(Function);
}

START_TEST(UsbAudioFunction)
{
    PUA_FUNCTION Function;

    TestClass1();
    TestClass2();
    TestMidi();
    TestCrossedPaths();
    TestLongChain();
    TestDamage(Headset, sizeof(Headset));
    TestDamage(Interface2, sizeof(Interface2));
    TestDamage(Midi, sizeof(Midi));
    ok_eq_hex(UaReadFunction(Headset, 0, &Function), STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Function, NULL);
}

/* Adds up the packets of one second */
static
VOID
CheckSecond(
    _Inout_ PUA_PACE Pace,
    _In_ ULONG Expected)
{
    ULONG i, Frames, Smallest = MAXULONG, Largest = 0, Sum = 0;

    for (i = 0; i < Pace->PacketsPerSecond; i++)
    {
        Frames = UaPaceNext(Pace);
        Smallest = min(Smallest, Frames);
        Largest = max(Largest, Frames);
        Sum += Frames;
    }
    ok_eq_ulong(Sum, Expected);
    ok(Largest - Smallest <= 1, "Packets between %lu and %lu frames\n", Smallest, Largest);
    ok(Largest <= Pace->MaximumFrames, "%lu frames in a packet for %lu\n", Largest, Pace->MaximumFrames);
}

START_TEST(UsbAudioPace)
{
    static const ULONG Rates[] = { 8000, 11025, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000 };
    static const UCHAR Full441[] = { 0x66, 0x06, 0x0B };                /* 44.1 frames, 10.14 digits */
    static const UCHAR High48[] = { 0x00, 0x00, 0x06, 0x00 };           /* 6 frames, 16.16 digits */
    static const UCHAR High48Fast[] = { 0x00, 0x20, 0x06, 0x00 };       /* 6.125 frames */
    static const UCHAR Nonsense[] = { 0x00, 0x00, 0x7F, 0x00 }, Nothing[] = { 0, 0, 0, 0 };
    UA_PACE Pace;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Rates); i++)
    {
        ok_eq_hex(UaPaceStart(&Pace, Rates[i], 1000, 4, 1023), STATUS_SUCCESS);
        CheckSecond(&Pace, Rates[i]);
        CheckSecond(&Pace, Rates[i]);
        ok_eq_hex(UaPaceStart(&Pace, Rates[i], 8000, 8, 1024), STATUS_SUCCESS);
        CheckSecond(&Pace, Rates[i]);
    }

    /* The endpoint must hold the largest packet: 45 frames for 44100 Hz */
    ok_eq_hex(UaPaceStart(&Pace, 44100, 1000, 4, 4 * 44), STATUS_NO_MATCH);
    ok_eq_hex(UaPaceStart(&Pace, 44100, 1000, 4, 4 * 45), STATUS_SUCCESS);
    ok_eq_hex(UaPaceStart(&Pace, 48000, 1000, 4, 4 * 48), STATUS_SUCCESS);
    ok_eq_hex(UaPaceStart(&Pace, 0, 1000, 4, 1023), STATUS_INVALID_PARAMETER);
    ok_eq_hex(UaPaceStart(&Pace, 48000, 1000, 0, 1023), STATUS_INVALID_PARAMETER);

    /* The device says how fast it is */
    ok_eq_hex(UaPaceStart(&Pace, 44100, 1000, 4, 1023), STATUS_SUCCESS);
    ok_eq_bool(UaPaceFeedback(&Pace, Full441, sizeof(Full441)), TRUE);
    ok_eq_hex(Pace.Feedback, 0x2C1998UL);
    CheckSecond(&Pace, 44099);
    ok_eq_hex(UaPaceStart(&Pace, 48000, 8000, 8, 1024), STATUS_SUCCESS);
    ok_eq_bool(UaPaceFeedback(&Pace, High48, sizeof(High48)), TRUE);
    CheckSecond(&Pace, 48000);
    ok_eq_bool(UaPaceFeedback(&Pace, High48Fast, sizeof(High48Fast)), TRUE);
    CheckSecond(&Pace, 49000);

    /* A packet for every fourth microframe, and a device that counts for one */
    ok_eq_hex(UaPaceStart(&Pace, 48000, 2000, 8, 1024), STATUS_SUCCESS);
    ok_eq_bool(UaPaceFeedback(&Pace, High48, sizeof(High48)), TRUE);
    CheckSecond(&Pace, 48000);

    /* Values that cannot be right change nothing */
    ok_eq_bool(UaPaceFeedback(&Pace, Nonsense, sizeof(Nonsense)), FALSE);
    ok_eq_bool(UaPaceFeedback(&Pace, Nothing, sizeof(Nothing)), FALSE);
    ok_eq_bool(UaPaceFeedback(&Pace, High48, 2), FALSE);
    CheckSecond(&Pace, 48000);
}

/* Encodes a stream of bytes for cable 2 and compares the events with the expected ones */
static
VOID
CheckEvents(
    _In_ ULONG Line,
    _In_reads_(Length) const UCHAR *Bytes,
    _In_ ULONG Length,
    _In_reads_(Count * UA_EVENT_BYTES) const UCHAR *Expected,
    _In_ ULONG Count)
{
    UA_MIDI_ENCODER Encoder = { 2 };
    ULONG i, Events = 0, Carried = 0;
    UCHAR Event[UA_EVENT_BYTES], Cable;

    for (i = 0; i < Length; i++)
    {
        if (!UaEncodeMidi(&Encoder, Bytes[i], Event))
            continue;
        ok(Events < Count && RtlEqualMemory(Event, Expected + Events * UA_EVENT_BYTES, UA_EVENT_BYTES), "Line %lu: event %lu is %02x %02x %02x %02x\n",
           Line, Events, Event[0], Event[1], Event[2], Event[3]);
        Carried += UaDecodeMidi(Event, &Cable);
        ok(Cable == 2, "Line %lu: event %lu for cable %u\n", Line, Events, Cable);
        Events++;
    }
    ok(Events == Count, "Line %lu: %lu events, expected %lu\n", Line, Events, Count);
    trace("Line %lu: %lu bytes in %lu events\n", Line, Carried, Events);
}

#define CHECK_EVENTS(Bytes, Expected) CheckEvents(__LINE__, Bytes, sizeof(Bytes), Expected, sizeof(Expected) / UA_EVENT_BYTES)

/* USB Device Class Definition for MIDI Devices 1.0, chapter 4 */
START_TEST(UsbAudioMidi)
{
    static const UCHAR Notes[] = { 0x90, 0x3C, 0x40, 0x3E, 0x41, 0x80, 0x3C, 0x00, 0xC1, 0x05, 0x06 };
    static const UCHAR NoteEvents[] = { 0x29, 0x90, 0x3C, 0x40, 0x29, 0x90, 0x3E, 0x41, 0x28, 0x80, 0x3C, 0x00, 0x2C, 0xC1, 0x05, 0x00, 0x2C, 0xC1, 0x06, 0x00 };
    static const UCHAR Exclusive1[] = { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
    static const UCHAR Exclusive1Events[] = { 0x24, 0xF0, 0x7E, 0x7F, 0x27, 0x09, 0x01, 0xF7 };
    static const UCHAR Exclusive2[] = { 0xF0, 0x7E, 0x7F, 0x09, 0xF7, 0xF0, 0x01, 0x02, 0xF7, 0xF0, 0xF7 };
    static const UCHAR Exclusive2Events[] = { 0x24, 0xF0, 0x7E, 0x7F, 0x26, 0x09, 0xF7, 0x00, 0x24, 0xF0, 0x01, 0x02, 0x25, 0xF7, 0x00, 0x00, 0x26, 0xF0, 0xF7, 0x00 };
    static const UCHAR Clock[] = { 0x90, 0xF8, 0x3C, 0xFE, 0x40, 0xF0, 0xFA, 0x01, 0xF7 };
    static const UCHAR ClockEvents[] = { 0x2F, 0xF8, 0x00, 0x00, 0x2F, 0xFE, 0x00, 0x00, 0x29, 0x90, 0x3C, 0x40, 0x2F, 0xFA, 0x00, 0x00, 0x27, 0xF0, 0x01, 0xF7 };
    static const UCHAR Common[] = { 0xF1, 0x23, 0xF2, 0x01, 0x02, 0xF3, 0x04, 0xF6, 0x55, 0xF4, 0x66 };
    static const UCHAR CommonEvents[] = { 0x22, 0xF1, 0x23, 0x00, 0x23, 0xF2, 0x01, 0x02, 0x22, 0xF3, 0x04, 0x00, 0x25, 0xF6, 0x00, 0x00 };
    static const UCHAR Broken[] = { 0x3C, 0x40, 0xF7, 0x90, 0x3C, 0x80, 0x3C, 0x00, 0xF0, 0x01, 0x90, 0x01, 0x02 };
    static const UCHAR BrokenEvents[] = { 0x28, 0x80, 0x3C, 0x00, 0x29, 0x90, 0x01, 0x02 };

    CHECK_EVENTS(Notes, NoteEvents);
    CHECK_EVENTS(Exclusive1, Exclusive1Events);
    CHECK_EVENTS(Exclusive2, Exclusive2Events);
    CHECK_EVENTS(Clock, ClockEvents);
    CHECK_EVENTS(Common, CommonEvents);
    CHECK_EVENTS(Broken, BrokenEvents);
}

static
BOOLEAN
TakeAll(
    _In_ const UA_SETTING *Setting)
{
    UNREFERENCED_PARAMETER(Setting);
    return TRUE;
}

static
BOOLEAN
TakeNone(
    _In_ const UA_SETTING *Setting)
{
    UNREFERENCED_PARAMETER(Setting);
    return FALSE;
}

typedef struct _SHAPE
{
    ULONG PinCount;
    UA_PIN_KIND Pins[6];
    BOOLEAN In[6];
    ULONG NodeCount;
    UA_NODE_KIND Nodes[8];
    ULONG ConnectionCount;
    UA_CONNECTION Connections[10];
} SHAPE;

/* Every connection appears once; their order does not matter */
static
VOID
CompareShape(
    _In_reads_bytes_(Length) const UCHAR *Descriptors,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_ const SHAPE *Shape)
{
    PUA_FUNCTION Function = Read(Descriptors, Length);
    PUA_TOPOLOGY Topology = NULL;
    ULONG i, j, Found;

    if (skip(Function != NULL, "The function cannot be read\n"))
        return;
    ok_eq_hex(UaCreateTopology(Function, Flags, TakeAll, &Topology), STATUS_SUCCESS);
    if (!skip(Topology != NULL, "There is no topology\n"))
    {
        ok_eq_ulong(Topology->PinCount, Shape->PinCount);
        ok_eq_ulong(Topology->NodeCount, Shape->NodeCount);
        ok_eq_ulong(Topology->ConnectionCount, Shape->ConnectionCount);
        for (i = 0; i < min(Topology->PinCount, Shape->PinCount); i++)
        {
            ok(Topology->Pins[i].Kind == Shape->Pins[i], "Pin %lu has the kind %d\n", i, Topology->Pins[i].Kind);
            ok(Topology->Pins[i].In == Shape->In[i], "Pin %lu has the direction %d\n", i, Topology->Pins[i].In);
        }
        for (i = 0; i < min(Topology->NodeCount, Shape->NodeCount); i++)
            ok(Topology->Nodes[i].Kind == Shape->Nodes[i], "Node %lu has the kind %d\n", i, Topology->Nodes[i].Kind);
        for (i = 0; i < Shape->ConnectionCount; i++)
        {
            for (j = 0, Found = 0; j < Topology->ConnectionCount; j++)
                Found += RtlEqualMemory(&Topology->Connections[j], &Shape->Connections[i], sizeof(UA_CONNECTION));
            ok(Found == 1, "Connection %lu appears %lu times\n", i, Found);
        }
        ExFreePoolWithTag(Topology, UA_TAG);
    }
    UaFreeFunction(Function);
}

static
VOID
TestDescription(VOID)
{
    static const UA_RANGE Range = { -0x300000, 0x10000, 0x8000 };
    const ULONG Full = sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) + 2 * sizeof(KSPROPERTY_STEPPING_LONG);
    ULONG Buffer[32] = { 0 }, Returned = 0;
    PKSPROPERTY_DESCRIPTION Description = (PKSPROPERTY_DESCRIPTION)Buffer;
    PKSPROPERTY_MEMBERSHEADER Members = (PKSPROPERTY_MEMBERSHEADER)(Description + 1);
    PKSPROPERTY_STEPPING_LONG Steps = (PKSPROPERTY_STEPPING_LONG)(Members + 1);

    ok_eq_hex(UaDescribeProperty(NULL, 0, VT_I4, 2, &Range, &Returned), STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(Returned, Full);
    ok_eq_hex(UaDescribeProperty(Buffer, sizeof(ULONG) - 1, VT_I4, 2, &Range, &Returned), STATUS_BUFFER_TOO_SMALL);
    ok_eq_hex(UaDescribeProperty(Buffer, sizeof(ULONG), VT_I4, 2, &Range, &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Returned, (ULONG)sizeof(ULONG));
    ok_eq_hex(Buffer[0], (ULONG)(KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT));
    ok_eq_hex(UaDescribeProperty(Buffer, Full - 1, VT_I4, 2, &Range, &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Returned, (ULONG)sizeof(*Description));
    ok_eq_ulong(Description->DescriptionSize, Full);
    ok_eq_ulong(Members->MembersCount, 0UL);
    ok_eq_hex(UaDescribeProperty(Buffer, sizeof(Buffer), VT_I4, 2, &Range, &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Returned, Full);
    ok_eq_ulong(Description->PropTypeSet.Id, (ULONG)VT_I4);
    ok_eq_ulong(Description->MembersListCount, 1UL);
    ok_eq_ulong(Members->MembersCount, 2UL);
    ok_eq_hex(Members->Flags, (ULONG)KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL);
    ok_eq_long(Steps[1].Bounds.SignedMinimum, Range.Minimum);
    ok_eq_long(Steps[1].Bounds.SignedMaximum, Range.Maximum);
    ok_eq_ulong(Steps[1].SteppingDelta, (ULONG)Range.Step);
}

START_TEST(UsbAudioTopology)
{
    static const SHAPE WithConverters =
    {
        4, { UaPinSound, UaPinBridge, UaPinBridge, UaPinSound }, { TRUE, FALSE, TRUE, FALSE },
        7, { UaNodeConverter, UaNodeVolume, UaNodeMute, UaNodeAutomaticGain, UaNodeVolume, UaNodeMute, UaNodeConverter },
        9, { { UA_FILTER, 0, 0, 1 }, { 0, 0, 1, 1 }, { 1, 0, 2, 1 }, { 2, 0, UA_FILTER, 1 },
             { UA_FILTER, 2, 3, 1 }, { 3, 0, 4, 1 }, { 4, 0, 5, 1 }, { 5, 0, 6, 1 }, { 6, 0, UA_FILTER, 3 } }
    };
    static const SHAPE WithoutConverters =
    {
        4, { UaPinSound, UaPinBridge, UaPinBridge, UaPinSound }, { TRUE, FALSE, TRUE, FALSE },
        5, { UaNodeVolume, UaNodeMute, UaNodeAutomaticGain, UaNodeVolume, UaNodeMute },
        7, { { UA_FILTER, 0, 0, 1 }, { 0, 0, 1, 1 }, { 1, 0, UA_FILTER, 1 }, { UA_FILTER, 2, 2, 1 }, { 2, 0, 3, 1 }, { 3, 0, 4, 1 }, { 4, 0, UA_FILTER, 3 } }
    };
    static const SHAPE SecondClass =
    {
        2, { UaPinSound, UaPinBridge }, { TRUE, FALSE }, 2, { UaNodeVolume, UaNodeMute },
        3, { { UA_FILTER, 0, 0, 1 }, { 0, 0, 1, 1 }, { 1, 0, UA_FILTER, 1 } }
    };
    static const SHAPE Cables =
    {
        6, { UaPinMidi, UaPinPlug, UaPinMidi, UaPinPlug, UaPinMidi, UaPinPlug }, { TRUE, FALSE, FALSE, TRUE, FALSE, TRUE }, 0, { 0 },
        3, { { UA_FILTER, 0, UA_FILTER, 1 }, { UA_FILTER, 3, UA_FILTER, 2 }, { UA_FILTER, 5, UA_FILTER, 4 } }
    };
    PUA_TOPOLOGY Topology;
    PUA_FUNCTION Function;

    CompareShape(Headset, sizeof(Headset), UA_TOPOLOGY_CONVERTERS | UA_TOPOLOGY_MIDI, &WithConverters);
    CompareShape(Headset, sizeof(Headset), 0, &WithoutConverters);
    CompareShape(Interface2, sizeof(Interface2), 0, &SecondClass);
    CompareShape(Midi, sizeof(Midi), UA_TOPOLOGY_MIDI, &Cables);

    /* Streams that the driver cannot offer have no pins, and a function without pins has no topology */
    Function = Read(Headset, sizeof(Headset));
    if (!skip(Function != NULL, "The headset cannot be read\n"))
    {
        ok_eq_hex(UaCreateTopology(Function, UA_TOPOLOGY_CONVERTERS, TakeNone, &Topology), STATUS_SUCCESS);
        ok_eq_ulong(Topology->PinCount, 2UL);
        ok_eq_ulong(Topology->NodeCount, 5UL);
        ok_eq_ulong(UaCountChannels(UaFindEntity(Function, 2), UA_FEATURE_VOLUME), 2UL);
        ok_eq_ulong(UaCountChannels(UaFindEntity(Function, 2), UA_FEATURE_MUTE), 1UL);
        ExFreePoolWithTag(Topology, UA_TAG);
        UaFreeFunction(Function);
    }
    Function = Read(Midi, sizeof(Midi));
    if (!skip(Function != NULL, "The MIDI device cannot be read\n"))
    {
        ok_eq_hex(UaCreateTopology(Function, 0, TakeAll, &Topology), STATUS_NOT_SUPPORTED);
        ok_eq_pointer(Topology, NULL);
        UaFreeFunction(Function);
    }
    TestDescription();
}
