/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The codec layer the PortCls side drives: endpoints, streams, levels and jacks of one audio function group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HDACODEC_MAX_PINS 16
#define HDACODEC_MAX_RATES 16
#define HDACODEC_INVALID 0xffffffffU

#define HDACODEC_DIGITAL_SPDIF 0x1
#define HDACODEC_DIGITAL_HDMI 0x2
#define HDACODEC_DIGITAL_DP 0x4

typedef struct hdacodec HDACODEC;
struct callout;

typedef struct _HDACODEC_HOST
{
    void *Context;
    /* Sends one verb to the codec and returns its response, HDACODEC_INVALID when it did not answer */
    uint32_t (*Command)(void *Context, uint32_t Verb);
    /* Returns the unsolicited response tag routed to this function group, or a negative value */
    int (*UnsolAlloc)(void *Context);
    void (*UnsolFree)(void *Context, int Tag);
    /* Calls HdaCodecRunCallout for Callout after Milliseconds, replacing an earlier request for it */
    void (*ScheduleCallout)(void *Context, struct callout *Callout, unsigned Milliseconds);
    void (*CancelCallout)(void *Context, struct callout *Callout);
} HDACODEC_HOST;

typedef struct _HDACODEC_IDENTITY
{
    uint8_t CodecAddress;
    uint8_t FunctionGroupNode;
    uint16_t VendorId;
    uint16_t DeviceId;
    uint8_t RevisionId;
    uint8_t SteppingId;
    uint32_t SubsystemId;
    uint8_t StripesMask;
} HDACODEC_IDENTITY;

typedef struct _HDACODEC_PIN
{
    uint8_t Node;
    uint32_t Config;
    uint32_t Capabilities;
} HDACODEC_PIN;

typedef struct _HDACODEC_ENDPOINT
{
    unsigned Device;
    int Render;
    unsigned Digital;
    unsigned MaxChannels;
    uint32_t ChannelMask;
    int Supports16Bit;
    unsigned ContainerBits32ValidBits;
    unsigned RateCount;
    uint32_t Rates[HDACODEC_MAX_RATES];
    unsigned PinCount;
    HDACODEC_PIN Pins[HDACODEC_MAX_PINS];
    /* The range the level covers, in quarter decibels; equal bounds mean the codec has no amplifier for it */
    int MinimumQuarterDb;
    int MaximumQuarterDb;
    int StepQuarterDb;
    /* The level and mute the left and right channels start with */
    int InitialQuarterDb[2];
    int InitialMute[2];
    /* An analog endpoint without an amplifier mutes through the enable bits of its pins */
    int MutesPins;
} HDACODEC_ENDPOINT;

int HdaCodecAttach(const HDACODEC_HOST *Host, const HDACODEC_IDENTITY *Identity, HDACODEC **Codec);
void HdaCodecDetach(HDACODEC *Codec);
unsigned HdaCodecEndpointCount(HDACODEC *Codec);
int HdaCodecGetEndpoint(HDACODEC *Codec, unsigned Index, HDACODEC_ENDPOINT *Endpoint);
int HdaCodecStreamStart(HDACODEC *Codec, unsigned Index, unsigned StreamId, uint32_t Rate, unsigned ContainerBits, unsigned Channels, int LowFrequency);
void HdaCodecStreamStop(HDACODEC *Codec, unsigned Index);
/* Level is 0 to 100 across the endpoint's range; 0 mutes the channel */
int HdaCodecSetLevel(HDACODEC *Codec, unsigned Index, unsigned Left, unsigned Right);
/* Level of each channel in quarter decibels inside the endpoint's range, and its mute */
int HdaCodecSetQuarterDb(HDACODEC *Codec, unsigned Index, const int QuarterDb[2], const int Mute[2]);
/* Mutes an endpoint whose MutesPins is set; on failure all its pins keep the state they had */
int HdaCodecSetPinMute(HDACODEC *Codec, unsigned Index, int Mute);
/* Writes the pins again when a failure left them in another state than the mute; fails while the codec does not take them */
int HdaCodecRestorePins(HDACODEC *Codec, unsigned Index);
int HdaCodecPinPresent(HDACODEC *Codec, uint8_t Node);
void HdaCodecUnsolicited(HDACODEC *Codec, uint32_t Response);
void HdaCodecRunCallout(HDACODEC *Codec, struct callout *Callout);
void HdaCodecSuspend(HDACODEC *Codec);
void HdaCodecResume(HDACODEC *Codec);

/* Provided by the host side for the FreeBSD code */
void *HdaHostAllocate(size_t Size);
void HdaHostFree(void *Address);
void HdaHostStall(unsigned Microseconds);
int HdaHostVPrint(const char *Format, va_list Arguments);
int HdaHostVFormat(char *Buffer, size_t Size, const char *Format, va_list Arguments);
void HdaHostPanic(const char *Message);

#ifdef __cplusplus
}
#endif
