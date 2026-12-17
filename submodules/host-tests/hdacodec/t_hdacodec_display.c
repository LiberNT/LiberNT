/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HD Audio codec layer on an emulated display codec whose ports share four converters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hdacodec.h"

/* The codec is 8086:281c as a machine reports it: nodes 3 and 4 alone until the vendor node 2 shows the others */
#define VENDOR_NODE 2
#define FIRST_NODE 3
#define LAST_NODE 15
#define UNSOL_TAG 9
#define PORT_CONFIG 0x18560010u
#define SENSE_MONITOR 0xc0000000u

static unsigned Failures;
static unsigned Features;
static uint32_t Sense[16];
static unsigned Select[16], Control[16], Unsolicited[16], Stream[16], Infoframe[16], Muted[16];
static unsigned StrayWrites;

#define CHECK(x) do { if (!(x)) { Failures++; printf("FAIL %s:%d %s\n", __func__, __LINE__, #x); } } while (0)

void *HdaHostAllocate(size_t Size) { return malloc(Size); }
void HdaHostFree(void *Address) { free(Address); }
void HdaHostStall(unsigned Microseconds) { (void)Microseconds; }
int HdaHostVPrint(const char *Format, va_list Arguments) { (void)Format; (void)Arguments; return 0; }
int HdaHostVFormat(char *Buffer, size_t Size, const char *Format, va_list Arguments) { return vsnprintf(Buffer, Size, Format, Arguments); }
void HdaHostPanic(const char *Message) { Failures++; printf("FAIL codec invariant: %s\n", Message); }

static int IsConverter(unsigned Nid) { return Nid == 3 || Nid == 5 || Nid == 7 || Nid == 9; }
static int IsPort(unsigned Nid) { return Nid >= FIRST_NODE && Nid <= LAST_NODE && !IsConverter(Nid); }

static uint32_t Parameter(unsigned Nid, unsigned Id)
{
    switch (Id)
    {
    case 0x00: return Nid == 0 ? 0x8086281c : 0;
    case 0x02: return Nid == 0 ? 0x00100000 : 0;
    case 0x04: return Nid == 0 ? 0x00010001 : Nid == 1 ? ((Features & 1) ? 0x0003000d : 0x00030002) : 0;
    case 0x05: return Nid == 1 ? 0x00000101 : 0;
    case 0x09: return IsConverter(Nid) ? 0x00006611 : IsPort(Nid) ? 0x0040778d : 0;
    case 0x0A: return IsConverter(Nid) ? 0x000e07ff : 0;
    case 0x0B: return IsConverter(Nid) ? 5 : 0;
    case 0x0C: return IsPort(Nid) ? 0x09000094 : 0;
    case 0x0E: return IsPort(Nid) ? ((Features & 1) ? 4 : 1) : 0;
    case 0x0F: return 0x0000000F;
    case 0x12: return IsPort(Nid) ? 0x80000000u : 0;
    default: return 0;
    }
}

static uint32_t Command(void *Context, uint32_t Verb)
{
    unsigned Nid = (Verb >> 20) & 0xff, Long = (Verb >> 8) & 0xfff, Payload = Verb & 0xff;

    (void)Context;
    if (Nid == VENDOR_NODE)
    {
        if (Long == 0x781)
            Features = Payload;
        return Long == 0xF81 ? Features : Long == 0xF00 ? Parameter(Nid, Payload) : 0;
    }
    if (Long == 0xF00)
        return Parameter(Nid, Payload);
    if (Nid >= 16)
        return 0;
    if (IsConverter(Nid))
    {
        if (Long == 0x706)
            Stream[Nid] = Payload;
        return 0;
    }
    if (!IsPort(Nid))
        return 0;
    switch (Long)
    {
    case 0xF02: return !(Features & 1) ? 3 : Sense[Nid] ? 0x09070503 : 0;
    case 0xF1C: return PORT_CONFIG;
    case 0xF09: return Sense[Nid];
    case 0xF2E: return 0;
    case 0x708: Unsolicited[Nid] = Payload; return 0;
    }
    if (((Verb >> 16) & 0xf) < 0xa && !Sense[Nid])
        StrayWrites++;
    if (Long == 0x701)
        Select[Nid] = Payload;
    else if (Long == 0x707)
        Control[Nid] = Payload;
    else if (Long == 0x732)
        Infoframe[Nid] = Payload;
    else if (((Verb >> 16) & 0xf) == 0x3)
        Muted[Nid] = (Verb & 0x80) != 0;
    return 0;
}

static int UnsolAllocated;
static int UnsolAlloc(void *Context) { (void)Context; UnsolAllocated++; return UNSOL_TAG; }
static void UnsolFree(void *Context, int Tag) { (void)Context; UnsolAllocated--; CHECK(Tag == UNSOL_TAG); }

static int Present(HDACODEC *Codec, unsigned Index)
{
    HDACODEC_ENDPOINT Endpoint;

    CHECK(HdaCodecGetEndpoint(Codec, Index, &Endpoint) == 0);
    CHECK(Endpoint.Render && Endpoint.PinCount == 1);
    return HdaCodecPinPresent(Codec, Endpoint.Pins[0].Node);
}

static void Plug(HDACODEC *Codec, unsigned Port, uint32_t State)
{
    Sense[Port] = State;
    Select[Port] = 99;
    Control[Port] = 0;
    Infoframe[Port] = 0;
    Muted[Port] = 1;
    if (Codec != NULL)
        HdaCodecUnsolicited(Codec, ((uint32_t)UNSOL_TAG << 26) | 3);
}

int main(void)
{
    HDACODEC_HOST Host = { NULL, Command, UnsolAlloc, UnsolFree, NULL, NULL };
    HDACODEC_IDENTITY Identity = { 2, 1, 0x8086, 0x281c, 0x00, 0x00, 0x80860101, 1 };
    HDACODEC *Codec = NULL;
    unsigned Index, Port;

    Plug(NULL, 6, SENSE_MONITOR);
    CHECK(HdaCodecAttach(&Host, &Identity, &Codec) == 0);
    if (Codec == NULL)
        return 1;

    CHECK(Features & 1);
    CHECK(HdaCodecEndpointCount(Codec) == 4);
    if (HdaCodecEndpointCount(Codec) != 4)
    {
        printf("FAIL: %u endpoints, %u failures\n", HdaCodecEndpointCount(Codec), Failures);
        HdaCodecDetach(Codec);
        return 1;
    }
    CHECK(Present(Codec, 0) == 1);
    for (Index = 1; Index < 4; Index++)
        CHECK(Present(Codec, Index) == 0);
    for (Port = FIRST_NODE; Port <= LAST_NODE; Port++)
        CHECK(!IsPort(Port) || Unsolicited[Port] == (0x80 | UNSOL_TAG));

    CHECK(HdaCodecStreamStart(Codec, 0, 5, 48000, 16, 2, 0) == 0);
    CHECK(Stream[3] == 0x50);
    CHECK(Select[6] == 0);
    CHECK(Control[6] & 0x40);
    CHECK(Infoframe[6] == 0xc0);
    CHECK(!Muted[6]);

    Plug(Codec, 6, 0);
    CHECK(Present(Codec, 0) == 0);
    Plug(Codec, 12, SENSE_MONITOR);
    CHECK(Present(Codec, 0) == 1);
    CHECK(Select[12] == 0);
    CHECK(Control[12] & 0x40);
    CHECK(Infoframe[12] == 0xc0);
    CHECK(!Muted[12]);

    Plug(Codec, 4, SENSE_MONITOR);
    CHECK(Present(Codec, 0) == 1 && Present(Codec, 1) == 1 && Present(Codec, 2) == 0);
    CHECK(Select[12] == 0 && Select[4] == 1);
    CHECK(HdaCodecStreamStart(Codec, 1, 6, 48000, 16, 2, 0) == 0);
    CHECK(Stream[3] == 0x50 && Stream[5] == 0x60);
    HdaCodecStreamStop(Codec, 1);

    HdaCodecSuspend(Codec);
    Features = 0;
    Plug(NULL, 4, 0);
    Plug(NULL, 12, SENSE_MONITOR);
    HdaCodecResume(Codec);
    CHECK(Features & 1);
    CHECK(Present(Codec, 0) == 1 && Present(Codec, 1) == 0);
    CHECK(Select[12] == 0 && (Control[12] & 0x40) && Infoframe[12] == 0xc0 && !Muted[12]);
    HdaCodecStreamStop(Codec, 0);
    CHECK(Stream[3] == 0);

    for (Port = FIRST_NODE; Port <= LAST_NODE; Port++)
    {
        if (IsPort(Port))
            Plug(Codec, Port, SENSE_MONITOR);
    }
    for (Index = 0; Index < 4; Index++)
        CHECK(Present(Codec, Index) == 1);

    CHECK(StrayWrites == 0);
    HdaCodecDetach(Codec);
    CHECK(UnsolAllocated == 0);
    printf("%s: %u failures\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
