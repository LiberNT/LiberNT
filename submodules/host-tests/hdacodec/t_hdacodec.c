/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HD Audio codec layer on an emulated codec: endpoints, converters, levels and jacks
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
#define NID_HP 4
#define NID_MIC 5
#define HP_CONFIG 0x02214010
#define MIC_CONFIG 0x01A19020
#define SPEAKER_CONFIG 0x90170110
#define AMP_CAP 0x80053F3Fu
#define DAC_POWER_ON_GAIN 0x39

static unsigned Failures;
static int HeadphonePresent = 1;
static int Amplifiers = 1;
static uint32_t OutputConfig = HP_CONFIG;
static uint32_t Log[4096];
static unsigned LogCount;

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
    case 0x00: return Nid == 0 ? 0x10ec0269 : 0;
    case 0x02: return Nid == 0 ? 0x00100004 : 0;
    case 0x04: return Nid == 0 ? 0x00010001 : Nid == 1 ? 0x00020004 : 0;
    case 0x05: return Nid == 1 ? 0x00000101 : 0;
    case 0x08: return 0;
    case 0x09:
        switch (Nid)
        {
        case NID_DAC: return Amplifiers ? 0x0000001D : 0x00000011;
        case NID_ADC: return Amplifiers ? 0x0010011B : 0x00100111;
        case NID_HP: return 0x00400181;
        case NID_MIC: return 0x00400081;
        default: return 0;
        }
    case 0x0A: return (Nid == 1 || Nid == NID_DAC || Nid == NID_ADC) ? 0x000E0560 : 0;
    case 0x0B: return (Nid == 1 || Nid == NID_DAC || Nid == NID_ADC) ? 1 : 0;
    case 0x0C: return Nid == NID_HP ? 0x0001001C : Nid == NID_MIC ? 0x00000024 : 0;
    case 0x0D: return Amplifiers && Nid == NID_ADC ? AMP_CAP : 0;
    case 0x0E: return (Nid == NID_ADC || Nid == NID_HP) ? 1 : 0;
    case 0x0F: return 0x0000000F;
    case 0x12: return Amplifiers && Nid == NID_DAC ? AMP_CAP : 0;
    default: return 0;
    }
}

static uint32_t Command(void *Context, uint32_t Verb)
{
    unsigned Nid = (Verb >> 20) & 0xff;
    unsigned Payload = Verb & 0xfffff;
    unsigned Long = Payload >> 8;

    (void)Context;
    if (LogCount < sizeof(Log) / sizeof(Log[0]))
        Log[LogCount++] = Verb;
    if (Long == 0xF00)
        return Parameter(Nid, Payload & 0xff);
    if (Long == 0xF02)
        return Nid == NID_ADC ? NID_MIC : Nid == NID_HP ? NID_DAC : 0;
    if (Long == 0xF1C)
        return Nid == NID_HP ? OutputConfig : Nid == NID_MIC ? MIC_CONFIG : 0;
    if (Long == 0xF09)
        return (Nid == NID_HP && HeadphonePresent) ? 0x80000000u : 0;
    if (Long == 0xF20)
        return 0x17aa3801;
    if ((Payload >> 16) == 0xB)
        return Nid == NID_DAC ? DAC_POWER_ON_GAIN : 0;
    return 0;
}

static int UnsolAlloc(void *Context) { (void)Context; return 7; }
static void UnsolFree(void *Context, int Tag) { (void)Context; (void)Tag; }

static int Logged(unsigned Nid, uint32_t Payload)
{
    unsigned i;

    for (i = 0; i < LogCount; i++)
    {
        if (((Log[i] >> 20) & 0xff) == Nid && (Log[i] & 0xfffff) == Payload)
            return 1;
    }
    return 0;
}

static int LoggedAmp(unsigned Nid, unsigned Mask, unsigned Value)
{
    unsigned i;

    for (i = 0; i < LogCount; i++)
    {
        if (((Log[i] >> 20) & 0xff) == Nid && ((Log[i] >> 16) & 0xf) == 0x3 && (Log[i] & Mask) == Value)
            return 1;
    }
    return 0;
}

/* The last command of a kind that a node got */
static uint32_t Last(unsigned Nid, unsigned Verb)
{
    unsigned i;

    for (i = LogCount; i != 0; i--)
    {
        if (((Log[i - 1] >> 20) & 0xff) == Nid && ((Log[i - 1] >> 8) & 0xfff) == Verb)
            return Log[i - 1] & 0xff;
    }
    return ~0u;
}

/* A codec without amplifiers mutes by its pins, and the mute of one channel is the mute of both */
static void TestNoAmplifier(const HDACODEC_HOST *Host, const HDACODEC_IDENTITY *Identity)
{
    static const int Level[2] = { 0, 0 }, Off[2] = { 1, 1 }, Left[2] = { 1, 0 }, On[2] = { 0, 0 };
    HDACODEC_ENDPOINT Endpoint;
    HDACODEC *Codec = NULL;
    unsigned Index, Render, Capture;
    uint32_t Out;

    Amplifiers = 0;
    CHECK(HdaCodecAttach(Host, Identity, &Codec) == 0);
    if (Codec == NULL)
        return;
    CHECK(HdaCodecEndpointCount(Codec) == 2);
    for (Index = Render = Capture = 0; Index < HdaCodecEndpointCount(Codec); Index++)
    {
        CHECK(HdaCodecGetEndpoint(Codec, Index, &Endpoint) == 0);
        CHECK(Endpoint.MinimumQuarterDb == Endpoint.MaximumQuarterDb);
        if (Endpoint.Render)
            Render = Index;
        else
            Capture = Index;
    }

    CHECK(HdaCodecStreamStart(Codec, Render, 5, 48000, 16, 2, 0) == 0);
    Out = Last(NID_HP, 0x707);
    CHECK((Out & 0x40) != 0);
    CHECK(HdaCodecSetQuarterDb(Codec, Render, Level, Left) == 0);
    CHECK(Last(NID_HP, 0x707) == (Out & ~0x40u));
    CHECK(HdaCodecSetQuarterDb(Codec, Render, Level, Off) == 0);
    CHECK(Last(NID_HP, 0x707) == (Out & ~0x40u));
    CHECK(Last(NID_DAC, 0x706) == 0x50);
    CHECK(HdaCodecSetQuarterDb(Codec, Render, Level, On) == 0);
    CHECK(Last(NID_HP, 0x707) == Out);
    HdaCodecStreamStop(Codec, Render);

    /* A stream that starts and a jack that changes do not end the mute */
    CHECK(HdaCodecSetQuarterDb(Codec, Render, Level, Off) == 0);
    CHECK(HdaCodecStreamStart(Codec, Render, 6, 48000, 16, 2, 0) == 0);
    CHECK(Last(NID_DAC, 0x706) == 0x60);
    CHECK((Last(NID_HP, 0x707) & 0x40) == 0);
    HeadphonePresent = 0;
    HdaCodecUnsolicited(Codec, 7u << 26);
    CHECK((Last(NID_HP, 0x707) & 0x40) == 0);
    HeadphonePresent = 1;
    HdaCodecUnsolicited(Codec, 7u << 26);
    CHECK((Last(NID_HP, 0x707) & 0x40) == 0);
    HdaCodecStreamStop(Codec, Render);

    CHECK(Last(NID_MIC, 0x707) == 0x20);
    CHECK(HdaCodecSetQuarterDb(Codec, Capture, Level, Off) == 0);
    CHECK(Last(NID_MIC, 0x707) == 0);
    HdaCodecSuspend(Codec);
    HdaCodecResume(Codec);
    CHECK(Last(NID_MIC, 0x707) == 0);
    CHECK((Last(NID_HP, 0x707) & 0x40) == 0);
    CHECK(HdaCodecSetQuarterDb(Codec, Capture, Level, On) == 0);
    CHECK(Last(NID_MIC, 0x707) == 0x20);
    HdaCodecDetach(Codec);
    Amplifiers = 1;
    LogCount = 0;
}

/* The built-in speaker of a laptop: a fixed connection, value 2 in the top two bits of the pin configuration */
static void TestFixedSpeaker(const HDACODEC_HOST *Host, const HDACODEC_IDENTITY *Identity)
{
    HDACODEC_ENDPOINT Endpoint;
    HDACODEC *Codec = NULL;
    unsigned Index, Speakers = 0;

    OutputConfig = SPEAKER_CONFIG;
    CHECK(HdaCodecAttach(Host, Identity, &Codec) == 0);
    if (Codec != NULL)
    {
        for (Index = 0; Index < HdaCodecEndpointCount(Codec); Index++)
        {
            CHECK(HdaCodecGetEndpoint(Codec, Index, &Endpoint) == 0);
            if (Endpoint.Render && Endpoint.PinCount == 1 && Endpoint.Pins[0].Node == NID_HP && Endpoint.Pins[0].Config == SPEAKER_CONFIG)
                Speakers++;
        }
        CHECK(Speakers == 1);
        HdaCodecDetach(Codec);
    }
    OutputConfig = HP_CONFIG;
    LogCount = 0;
}

int main(void)
{
    HDACODEC_HOST Host = { NULL, Command, UnsolAlloc, UnsolFree, NULL, NULL };
    HDACODEC_IDENTITY Identity = { 0, 1, 0x10ec, 0x0269, 0x00, 0x04, 0x17aa3801, 1 };
    HDACODEC_ENDPOINT Render = { 0 }, Capture = { 0 }, Endpoint;
    HDACODEC *Codec = NULL;
    unsigned Index, RenderIndex = 99, CaptureIndex = 99;

    TestFixedSpeaker(&Host, &Identity);
    TestNoAmplifier(&Host, &Identity);
    CHECK(HdaCodecAttach(&Host, &Identity, &Codec) == 0);
    if (Codec == NULL)
        return 1;

    CHECK(HdaCodecEndpointCount(Codec) == 2);
    for (Index = 0; Index < HdaCodecEndpointCount(Codec); Index++)
    {
        CHECK(HdaCodecGetEndpoint(Codec, Index, &Endpoint) == 0);
        if (Endpoint.Render)
        {
            Render = Endpoint;
            RenderIndex = Index;
        }
        else
        {
            Capture = Endpoint;
            CaptureIndex = Index;
        }
    }
    CHECK(RenderIndex != 99 && CaptureIndex != 99);
    if (RenderIndex == 99 || CaptureIndex == 99)
        return 1;

    CHECK(Render.MaxChannels == 2);
    CHECK(Render.ChannelMask == 0x3);
    CHECK(Render.Supports16Bit);
    CHECK(Render.ContainerBits32ValidBits == 24);
    CHECK(Render.PinCount == 1 && Render.Pins[0].Node == NID_HP && Render.Pins[0].Config == HP_CONFIG);
    CHECK(Render.MinimumQuarterDb == -63 * 6 && Render.MaximumQuarterDb == 0);
    CHECK(Capture.PinCount == 1 && Capture.Pins[0].Node == NID_MIC);
    for (Index = 0; Index < Render.RateCount && Render.Rates[Index] != 48000; Index++)
        ;
    CHECK(Index < Render.RateCount);

    CHECK(Logged(NID_HP, 0x707C0) || Logged(NID_HP, 0x707E0) || Logged(NID_HP, 0x70740));

    LogCount = 0;
    CHECK(HdaCodecStreamStart(Codec, RenderIndex, 5, 48000, 16, 2, 0) == 0);
    CHECK(Logged(NID_DAC, 0x20011));
    CHECK(Logged(NID_DAC, 0x70650));
    CHECK(HdaCodecStreamStart(Codec, RenderIndex, 5, 48000, 16, 2, 0) != 0);
    LogCount = 0;
    HdaCodecStreamStop(Codec, RenderIndex);
    CHECK(Logged(NID_DAC, 0x70600));
    CHECK(HdaCodecStreamStart(Codec, RenderIndex, 6, 44100, 32, 2, 0) == 0);
    CHECK(Logged(NID_DAC, 0x24031));
    HdaCodecStreamStop(Codec, RenderIndex);
    CHECK(HdaCodecStreamStart(Codec, RenderIndex, 6, 12345, 16, 2, 0) != 0);
    CHECK(HdaCodecStreamStart(Codec, RenderIndex, 6, 48000, 16, 8, 0) != 0);

    CHECK(Render.StepQuarterDb == 6);
    CHECK(Render.InitialQuarterDb[0] == -24 && Render.InitialQuarterDb[1] == -24);
    CHECK(!Render.InitialMute[0] && !Render.InitialMute[1]);

    {
        int QuarterDb[2] = { -60, -120 }, Mute[2] = { 0, 1 }, Outside[2] = { -400, 0 };

        LogCount = 0;
        CHECK(HdaCodecSetQuarterDb(Codec, RenderIndex, QuarterDb, Mute) == 0);
        CHECK(HdaCodecSetQuarterDb(Codec, CaptureIndex, QuarterDb, Mute) == 0);
        CHECK(LoggedAmp(NID_DAC, 0xa0ff, 0xa035));
        CHECK(LoggedAmp(NID_DAC, 0x90ff, 0x9080));
        HdaCodecSuspend(Codec);
        LogCount = 0;
        HdaCodecResume(Codec);
        CHECK(LoggedAmp(NID_DAC, 0xa0ff, 0xa035));
        CHECK(LoggedAmp(NID_DAC, 0x90ff, 0x9080));
        CHECK(LoggedAmp(NID_ADC, 0x60ff, 0x6035));
        CHECK(LoggedAmp(NID_ADC, 0x50ff, 0x5080));
        LogCount = 0;
        CHECK(HdaCodecSetQuarterDb(Codec, RenderIndex, Outside, Mute) == EINVAL);
        CHECK(LogCount == 0);
    }

    LogCount = 0;
    CHECK(HdaCodecSetLevel(Codec, RenderIndex, 100, 100) == 0);
    CHECK(LoggedAmp(NID_DAC, 0x80ff, 0x803f));
    LogCount = 0;
    CHECK(HdaCodecSetLevel(Codec, RenderIndex, 0, 0) == 0);
    CHECK(LoggedAmp(NID_DAC, 0x8080, 0x8080));
    CHECK(HdaCodecSetLevel(Codec, RenderIndex, 101, 0) != 0);

    HeadphonePresent = 1;
    CHECK(HdaCodecPinPresent(Codec, NID_HP) == 1);
    HeadphonePresent = 0;
    CHECK(HdaCodecPinPresent(Codec, NID_HP) == 0);
    CHECK(HdaCodecPinPresent(Codec, NID_DAC) == -1);
    HdaCodecUnsolicited(Codec, 7u << 26);

    HdaCodecDetach(Codec);
    printf("%s: %u failures\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
