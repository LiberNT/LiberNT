/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A codec gets the pin corrections of the board its subsystem identifier names
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hdacodec.h"
#include "hda_reg.h"

#define SUBSYSTEM_FRAMEWORK_16 0xf111000dU
#define AFG 1
#define DAC_A 0x02
#define DAC_B 0x03
#define PIN_BASS 0x14
#define PIN_SPEAKER 0x17
#define PIN_HEADPHONE 0x21

static unsigned Checks, Failures;

#define CHECK(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

void *HdaHostAllocate(size_t Size) { return malloc(Size); }
void HdaHostFree(void *Address) { free(Address); }
void HdaHostStall(unsigned Microseconds) { (void)Microseconds; }
int HdaHostVPrint(const char *Format, va_list Arguments) { return vprintf(Format, Arguments); }
int HdaHostVFormat(char *Buffer, size_t Size, const char *Format, va_list Arguments) { return vsnprintf(Buffer, Size, Format, Arguments); }
void HdaHostPanic(const char *Message) { printf("panic: %s\n", Message); exit(1); }

static uint32_t Parameter(unsigned Node, unsigned Id)
{
    int Dac = Node == DAC_A || Node == DAC_B;
    int Pin = Node == PIN_BASS || Node == PIN_SPEAKER || Node == PIN_HEADPHONE;

    if (Node == AFG)
    {
        switch (Id)
        {
            case HDA_PARAM_SUB_NODE_COUNT: return (0x02 << 16) | 0x20;
            case HDA_PARAM_FCT_GRP_TYPE: return HDA_PARAM_FCT_GRP_TYPE_NODE_TYPE_AUDIO;
            case HDA_PARAM_SUPP_PCM_SIZE_RATE: return 0x000e0560;
            case HDA_PARAM_SUPP_STREAM_FORMATS: return 1;
        }
        return 0;
    }
    switch (Id)
    {
        case HDA_PARAM_AUDIO_WIDGET_CAP:
            return Dac ? 0x0000001d : Pin ? 0x0040058d : 0x00f00000;
        case HDA_PARAM_SUPP_PCM_SIZE_RATE: return Dac ? 0x000e0560 : 0;
        case HDA_PARAM_SUPP_STREAM_FORMATS: return Dac ? 1 : 0;
        case HDA_PARAM_OUTPUT_AMP_CAP: return Dac ? 0x00025757 : Pin ? 0x80000000 : 0;
        case HDA_PARAM_PIN_CAP: return Node == PIN_HEADPHONE ? 0x0001001c : Pin ? 0x00010014 : 0;
        case HDA_PARAM_CONN_LIST_LENGTH: return Pin ? 1 : 0;
    }
    return 0;
}

/* The codec of the board: both speaker pins are sequence 0 of association 1, the headphone jack is its sequence 15 */
static uint32_t Command(void *Context, uint32_t Verb)
{
    unsigned Node = (Verb >> 20) & 0xff, Id = (Verb >> 8) & 0xfff, Value = Verb & 0xff;

    (void)Context;
    switch (Id)
    {
        case 0xf00: return Parameter(Node, Value);
        case 0xf02: return Node == PIN_BASS ? DAC_A : Node == PIN_SPEAKER || Node == PIN_HEADPHONE ? DAC_B : 0;
        case 0xf1c: return Node == PIN_HEADPHONE ? 0x0321101f : Node == PIN_BASS || Node == PIN_SPEAKER ? 0x90170110 : 0;
    }
    return 0;
}

static int HasPin(const HDACODEC_ENDPOINT *Endpoint, uint8_t Node)
{
    unsigned Index;

    for (Index = 0; Index < Endpoint->PinCount; Index++)
    {
        if (Endpoint->Pins[Index].Node == Node)
            return 1;
    }
    return 0;
}

static unsigned Attach(uint32_t Subsystem, HDACODEC_ENDPOINT *Endpoint)
{
    HDACODEC_HOST Host = { .Command = Command };
    HDACODEC_IDENTITY Identity = { .FunctionGroupNode = AFG, .VendorId = 0x10ec, .DeviceId = 0x0285,
                                   .SubsystemId = Subsystem, .StripesMask = 1 };
    HDACODEC *Codec = NULL;
    unsigned Count;

    memset(Endpoint, 0, sizeof(*Endpoint));
    CHECK(HdaCodecAttach(&Host, &Identity, &Codec) == 0, "subsystem %08x: codec not attached", (unsigned)Subsystem);
    if (Codec == NULL)
        return 0;
    Count = HdaCodecEndpointCount(Codec);
    if (Count != 0)
        CHECK(HdaCodecGetEndpoint(Codec, 0, Endpoint) == 0, "endpoint 0 not described");
    HdaCodecDetach(Codec);
    return Count;
}

int main(void)
{
    HDACODEC_ENDPOINT Endpoint;
    unsigned Count;

    Count = Attach(SUBSYSTEM_FRAMEWORK_16, &Endpoint);
    CHECK(Count == 1, "%u endpoints for the speakers, expected 1", Count);
    CHECK(Endpoint.Render, "the speakers do not render");
    CHECK(HasPin(&Endpoint, PIN_BASS), "pin 0x14 is not part of the speakers");
    CHECK(HasPin(&Endpoint, PIN_SPEAKER), "pin 0x17 is not part of the speakers");

    /* A board without a correction keeps the configuration of its firmware */
    Count = Attach(0xf1110fffU, &Endpoint);
    CHECK(Count == 0, "%u endpoints for an unknown board whose pins collide", Count);

    printf("%u checks, %u failed\n", Checks, Failures);
    return Failures != 0;
}
