/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The mute of HD Audio endpoints without an amplifier, on an emulated codec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hdacodec.h"

#define NID_DAC 2
#define NID_ADC 3
#define NID_SPEAKER 4
#define NID_HP 5
#define NID_MIC 6
#define NODES 7
#define SPEAKER_CONFIG 0x90170110
#define HP_CONFIG 0x0221101F
#define MIC_CONFIG 0x01A19020
#define OUT_ENABLE 0x40
#define IN_ENABLE 0x20

static unsigned Failures;
static int HeadphonePresent;
static uint8_t Control[NODES];
static uint8_t Tag[NODES];
static unsigned ControlWrites;
static unsigned FailWrite;
static unsigned FailMask;
static struct callout *Retry;
static int NextTag = 7;

#define CHECK(x) do { if (!(x)) { Failures++; printf("FAIL %s:%d %s\n", __func__, __LINE__, #x); } } while (0)

void *HdaHostAllocate(size_t Size) { return malloc(Size); }
void HdaHostFree(void *Address) { free(Address); }
void HdaHostStall(unsigned Microseconds) { (void)Microseconds; }
int HdaHostVPrint(const char *Format, va_list Arguments) { (void)Format; (void)Arguments; return 0; }
int HdaHostVFormat(char *Buffer, size_t Size, const char *Format, va_list Arguments) { return vsnprintf(Buffer, Size, Format, Arguments); }
void HdaHostPanic(const char *Message) { Failures++; printf("FAIL codec invariant: %s\n", Message); }

static uint32_t Parameter(unsigned Nid, unsigned Id)
{
    switch (Id)
    {
    case 0x00: return Nid == 0 ? 0x1af40021 : 0;
    case 0x02: return Nid == 0 ? 0x00100101 : 0;
    case 0x04: return Nid == 0 ? 0x00010001 : Nid == 1 ? 0x00020005 : 0;
    case 0x05: return Nid == 1 ? 0x00000101 : 0;
    case 0x09:
        switch (Nid)
        {
        case NID_DAC: return 0x00000011;
        case NID_ADC: return 0x00100111;
        case NID_SPEAKER:
        case NID_HP: return 0x00400181;
        case NID_MIC: return 0x00400081;
        default: return 0;
        }
    case 0x0A: return (Nid == 1 || Nid == NID_DAC || Nid == NID_ADC) ? 0x000E0560 : 0;
    case 0x0B: return (Nid == 1 || Nid == NID_DAC || Nid == NID_ADC) ? 1 : 0;
    case 0x0C: return Nid == NID_SPEAKER ? 0x00000010 : Nid == NID_HP ? 0x0000001C : Nid == NID_MIC ? 0x00000024 : 0;
    case 0x0E: return (Nid == NID_ADC || Nid == NID_SPEAKER || Nid == NID_HP) ? 1 : 0;
    case 0x0F: return 0x0000000F;
    default: return 0;
    }
}

static uint32_t Command(void *Context, uint32_t Verb)
{
    unsigned Nid = (Verb >> 20) & 0xff;
    unsigned Long = (Verb >> 8) & 0xfff;
    unsigned Payload = Verb & 0xff;

    (void)Context;
    if (Long == 0xF00)
        return Parameter(Nid, Payload);
    if (Nid >= NODES)
        return 0;
    switch (Long)
    {
    case 0xF02: return Nid == NID_ADC ? NID_MIC : (Nid == NID_SPEAKER || Nid == NID_HP) ? NID_DAC : 0;
    case 0xF1C: return Nid == NID_SPEAKER ? SPEAKER_CONFIG : Nid == NID_HP ? HP_CONFIG : Nid == NID_MIC ? MIC_CONFIG : 0;
    case 0xF09: return (Nid == NID_HP && HeadphonePresent) ? 0x80000000u : 0;
    case 0xF07: return Control[Nid];
    case 0x707:
        if (++ControlWrites == FailWrite || (ControlWrites <= 32 && (FailMask >> (ControlWrites - 1) & 1)))
            return HDACODEC_INVALID;
        Control[Nid] = (uint8_t)Payload;
        return 0;
    case 0x708:
        Tag[Nid] = Payload & 0x3f;
        return 0;
    default: return 0;
    }
}

static int UnsolAlloc(void *Context) { (void)Context; return NextTag++; }
static void UnsolFree(void *Context, int Value) { (void)Context; (void)Value; }

static void Schedule(void *Context, struct callout *Callout, unsigned Milliseconds) { (void)Context; (void)Milliseconds; Retry = Callout; }
static void Cancel(void *Context, struct callout *Callout) { (void)Context; if (Retry == Callout) Retry = NULL; }

static int PinsFollow(int Mute)
{
    return !!(Control[NID_SPEAKER] & OUT_ENABLE) == (!Mute && !HeadphonePresent) &&
           !!(Control[NID_HP] & OUT_ENABLE) == (!Mute && HeadphonePresent);
}

/* Every mix of failed writes of a change of the mute and of its undo; the pins end up with the mute the codec reports */
static void FailedUndo(HDACODEC *Codec, unsigned Render, int Mute, unsigned Mask, int Recovery)
{
    int Error, Undone;

    CHECK(HdaCodecSetPinMute(Codec, Render, !Mute) == 0);
    CHECK(PinsFollow(!Mute) && Retry == NULL);
    ControlWrites = 0;
    FailMask = Mask | ~0xfu;
    Error = HdaCodecSetPinMute(Codec, Render, Mute);
    CHECK(Error == ((Mask & 3) ? ENXIO : 0));
    if (Error == 0)
    {
        CHECK(PinsFollow(Mute) && Retry == NULL);
        FailMask = 0;
        return;
    }
    Undone = !(Mask & 0xc);
    CHECK(!Undone || PinsFollow(!Mute));
    CHECK((Retry == NULL) == Undone);
    CHECK((HdaCodecRestorePins(Codec, Render) == 0) == Undone);
    if (!Undone && !Mute)
        CHECK(HdaCodecStreamStart(Codec, Render, 1, 48000, 16, 2, 0) == ENXIO);
    if (Retry != NULL && Recovery == 0)
    {
        HdaCodecRunCallout(Codec, Retry);
        CHECK(Retry != NULL);
    }
    FailMask = 0;
    switch (Recovery)
    {
    case 0:
        if (Retry != NULL)
        {
            struct callout *Due = Retry;

            Retry = NULL;
            HdaCodecRunCallout(Codec, Due);
        }
        CHECK(Retry == NULL);
        break;
    case 1:
        CHECK(HdaCodecRestorePins(Codec, Render) == 0);
        break;
    case 2:
        CHECK(HdaCodecStreamStart(Codec, Render, 1, 48000, 16, 2, 0) == 0);
        HdaCodecStreamStop(Codec, Render);
        break;
    default:
        HdaCodecSuspend(Codec);
        CHECK(Retry == NULL);
        HdaCodecResume(Codec);
        break;
    }
    CHECK(PinsFollow(!Mute));
    if (Retry != NULL)
    {
        struct callout *Due = Retry;

        Retry = NULL;
        HdaCodecRunCallout(Codec, Due);
    }
    CHECK(PinsFollow(!Mute) && Retry == NULL);
}

static void PlugHeadphone(HDACODEC *Codec, int Present)
{
    HeadphonePresent = Present;
    CHECK(Tag[NID_HP] != 0);
    HdaCodecUnsolicited(Codec, (uint32_t)Tag[NID_HP] << 26);
}

int main(void)
{
    HDACODEC_HOST Host = { NULL, Command, UnsolAlloc, UnsolFree, Schedule, Cancel };
    HDACODEC_IDENTITY Identity = { 0, 1, 0x1af4, 0x0021, 0x01, 0x01, 0x1af40021, 1 };
    HDACODEC_ENDPOINT Endpoint;
    HDACODEC *Codec = NULL;
    unsigned Index, Render = 99, Capture = 99, Fail, Case;
    int QuarterDb[2] = { 0, 0 }, Mute[2] = { 1, 1 };

    CHECK(HdaCodecAttach(&Host, &Identity, &Codec) == 0);
    if (Codec == NULL)
        return 1;
    for (Index = 0; Index < HdaCodecEndpointCount(Codec); Index++)
    {
        CHECK(HdaCodecGetEndpoint(Codec, Index, &Endpoint) == 0);
        CHECK(Endpoint.MinimumQuarterDb == Endpoint.MaximumQuarterDb);
        CHECK(Endpoint.MutesPins);
        CHECK(Endpoint.PinCount == (Endpoint.Render ? 2 : 1));
        if (Endpoint.Render)
            Render = Index;
        else
            Capture = Index;
    }
    CHECK(HdaCodecEndpointCount(Codec) == 2 && Render != 99 && Capture != 99);
    if (Render == 99 || Capture == 99)
        return 1;
    CHECK(HdaCodecSetQuarterDb(Codec, Render, QuarterDb, Mute) == ENOENT);
    CHECK(HdaCodecSetPinMute(Codec, HdaCodecEndpointCount(Codec), 1) == EINVAL);

    CHECK(Control[NID_SPEAKER] == OUT_ENABLE);
    CHECK(!(Control[NID_HP] & OUT_ENABLE));
    CHECK(Control[NID_MIC] & IN_ENABLE);

    CHECK(HdaCodecSetPinMute(Codec, Render, 1) == 0);
    CHECK(Control[NID_SPEAKER] == 0);
    CHECK(Control[NID_MIC] & IN_ENABLE);
    CHECK(HdaCodecSetPinMute(Codec, Render, 0) == 0);
    CHECK(Control[NID_SPEAKER] == OUT_ENABLE);
    CHECK(!(Control[NID_HP] & OUT_ENABLE));

    CHECK(HdaCodecSetPinMute(Codec, Capture, 1) == 0);
    CHECK(!(Control[NID_MIC] & IN_ENABLE));
    CHECK(Control[NID_SPEAKER] == OUT_ENABLE);
    CHECK(HdaCodecSetPinMute(Codec, Capture, 0) == 0);
    CHECK(Control[NID_MIC] & IN_ENABLE);

    /* Plugging a headphone in moves the sound to it, but ends no mute */
    CHECK(HdaCodecSetPinMute(Codec, Render, 1) == 0);
    PlugHeadphone(Codec, 1);
    CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && !(Control[NID_HP] & OUT_ENABLE));
    CHECK(HdaCodecSetPinMute(Codec, Render, 0) == 0);
    CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && (Control[NID_HP] & OUT_ENABLE));
    CHECK(HdaCodecSetPinMute(Codec, Render, 1) == 0);
    PlugHeadphone(Codec, 0);
    CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && !(Control[NID_HP] & OUT_ENABLE));

    /* Sleep ends no mute either */
    HdaCodecSuspend(Codec);
    memset(Control, 0xff, sizeof(Control));
    HdaCodecResume(Codec);
    CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && !(Control[NID_HP] & OUT_ENABLE));
    CHECK(Control[NID_MIC] & IN_ENABLE);
    CHECK(HdaCodecSetPinMute(Codec, Render, 0) == 0);
    CHECK(Control[NID_SPEAKER] == OUT_ENABLE);

    /* When the codec does not take one of the writes, the old state stays on all pins */
    PlugHeadphone(Codec, 1);
    for (Fail = 1; Fail <= 2; Fail++)
    {
        ControlWrites = 0;
        FailWrite = Fail;
        CHECK(HdaCodecSetPinMute(Codec, Render, 1) == ENXIO);
        FailWrite = 0;
        CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && (Control[NID_HP] & OUT_ENABLE));
        CHECK(HdaCodecSetPinMute(Codec, Render, 1) == 0);
        CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && !(Control[NID_HP] & OUT_ENABLE));
        ControlWrites = 0;
        FailWrite = Fail;
        CHECK(HdaCodecSetPinMute(Codec, Render, 0) == ENXIO);
        FailWrite = 0;
        CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && !(Control[NID_HP] & OUT_ENABLE));
        CHECK(HdaCodecSetPinMute(Codec, Render, 0) == 0);
        CHECK(!(Control[NID_SPEAKER] & OUT_ENABLE) && (Control[NID_HP] & OUT_ENABLE));
    }

    for (Case = 0; Case < 2 * 2 * 4 * 16; Case++)
    {
        if (HeadphonePresent != (int)(Case >> 7))
            PlugHeadphone(Codec, (int)(Case >> 7));
        FailedUndo(Codec, Render, Case >> 6 & 1, Case & 0xf, (int)(Case >> 4 & 3));
    }

    HdaCodecDetach(Codec);
    printf("%s: %u failures\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
