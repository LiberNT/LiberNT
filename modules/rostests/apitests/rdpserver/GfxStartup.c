/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test when the RDP server's graphics pipeline counts as still being negotiated
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdlib.h>
#include <winpr/wtsapi.h>
#include <freerdp/channels/rdpgfx.h>
#include "gfx.h"

#define CAPS_ADVERTISE_BYTES 22

static BYTE ChannelObject[4096];
static HANDLE ChannelEvent;
static BYTE Incoming[64];
static UINT32 IncomingSize;
static ULONG Writes;

static BOOL WINAPI FakeQuerySessionInformationA(HANDLE server, DWORD session, WTS_INFO_CLASS infoClass, LPSTR *buffer,
                                                DWORD *returned)
{
    ULONG *id = malloc(sizeof(*id));
    if (!id) return FALSE;
    *id = 1;
    *buffer = (LPSTR)id;
    *returned = sizeof(*id);
    return TRUE;
}

static HANDLE WINAPI FakeVirtualChannelOpenEx(DWORD session, LPSTR name, DWORD flags)
{
    return ChannelObject;
}

static BOOL WINAPI FakeVirtualChannelClose(HANDLE channel)
{
    return channel == ChannelObject;
}

static BOOL WINAPI FakeVirtualChannelQuery(HANDLE channel, WTS_VIRTUAL_CLASS virtualClass, PVOID *buffer, DWORD *returned)
{
    if (channel != ChannelObject) return FALSE;
    if (virtualClass == WTSVirtualEventHandle)
    {
        HANDLE *event = malloc(sizeof(*event));
        if (!event) return FALSE;
        *event = ChannelEvent;
        *buffer = event;
        *returned = sizeof(*event);
        return TRUE;
    }
    if (virtualClass == WTSVirtualChannelReady)
    {
        BOOL *ready = malloc(sizeof(*ready));
        if (!ready) return FALSE;
        *ready = TRUE;
        *buffer = ready;
        *returned = sizeof(*ready);
        return TRUE;
    }
    return FALSE;
}

static BOOL WINAPI FakeVirtualChannelRead(HANDLE channel, ULONG timeout, PCHAR buffer, ULONG length, PULONG read)
{
    if (channel != ChannelObject) return FALSE;
    if (!buffer)
    {
        *read = IncomingSize;
        return TRUE;
    }
    if (length < IncomingSize) return FALSE;
    memcpy(buffer, Incoming, IncomingSize);
    *read = IncomingSize;
    IncomingSize = 0;
    return TRUE;
}

static BOOL WINAPI FakeVirtualChannelWrite(HANDLE channel, PCHAR buffer, ULONG length, PULONG written)
{
    if (channel != ChannelObject) return FALSE;
    ++Writes;
    *written = length;
    return TRUE;
}

static VOID WINAPI FakeFreeMemory(PVOID memory)
{
    free(memory);
}

static void Log(const char *format, ...)
{
}

static void PutUInt16(BYTE *p, UINT16 value)
{
    p[0] = (BYTE)value;
    p[1] = (BYTE)(value >> 8);
}

static void PutUInt32(BYTE *p, UINT32 value)
{
    PutUInt16(p, (UINT16)value);
    PutUInt16(p + 2, (UINT16)(value >> 16));
}

static void QueueCapsAdvertise(UINT32 version)
{
    PutUInt16(Incoming, RDPGFX_CMDID_CAPSADVERTISE);
    PutUInt16(Incoming + 2, 0);
    PutUInt32(Incoming + 4, CAPS_ADVERTISE_BYTES);
    PutUInt16(Incoming + 8, 1);
    PutUInt32(Incoming + 10, version);
    PutUInt32(Incoming + 14, 4);
    PutUInt32(Incoming + 18, 0);
    IncomingSize = CAPS_ADVERTISE_BYTES;
}

static RDP_GFX *OpenGfx(void)
{
    RDP_GFX *gfx = GfxCreate((HANDLE)ChannelObject, NULL, Log, FALSE);
    ok(gfx != NULL, "GfxCreate failed\n");
    if (!gfx) return NULL;
    ok(!GfxNegotiating(gfx), "negotiating before the channel is opened\n");
    ok(GfxOpen(gfx), "GfxOpen failed\n");
    ok(GfxNegotiating(gfx), "not negotiating once the channel is opened\n");
    ok(!GfxActive(gfx), "active before the client advertised its capabilities\n");
    return gfx;
}

START_TEST(GfxStartup)
{
    static WtsApiFunctionTable table;
    RDP_GFX *gfx;

    table.pQuerySessionInformationA = FakeQuerySessionInformationA;
    table.pVirtualChannelOpenEx = FakeVirtualChannelOpenEx;
    table.pVirtualChannelClose = FakeVirtualChannelClose;
    table.pVirtualChannelQuery = FakeVirtualChannelQuery;
    table.pVirtualChannelRead = FakeVirtualChannelRead;
    table.pVirtualChannelWrite = FakeVirtualChannelWrite;
    table.pFreeMemory = FakeFreeMemory;
    ChannelEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(ChannelEvent != NULL, "CreateEventW failed %lu\n", GetLastError());
    ok(WTSRegisterWtsApiFunctionTable(&table), "WTSRegisterWtsApiFunctionTable failed\n");

    ok(!GfxNegotiating(NULL), "negotiating without a graphics pipeline\n");

    gfx = OpenGfx();
    if (gfx)
    {
        Writes = 0;
        QueueCapsAdvertise(RDPGFX_CAPVERSION_107);
        ok(GfxHandleMessages(gfx), "GfxHandleMessages failed\n");
        ok(Writes == 1, "%lu writes for the capabilities confirm\n", Writes);
        ok(GfxActive(gfx), "not active after a known version\n");
        ok(!GfxNegotiating(gfx), "still negotiating after a known version\n");
        GfxFree(gfx);
    }

    gfx = OpenGfx();
    if (gfx)
    {
        ok(GfxChannelCreated(gfx, 0), "GfxChannelCreated failed for an accepted channel\n");
        ok(GfxNegotiating(gfx), "not negotiating after the client accepted the channel\n");
        ok(GfxChannelCreated(gfx, -1), "GfxChannelCreated failed for a declined channel\n");
        ok(!GfxNegotiating(gfx), "still negotiating after the client declined the channel\n");
        ok(!GfxActive(gfx), "active after the client declined the channel\n");
        GfxFree(gfx);
    }

    gfx = OpenGfx();
    if (gfx)
    {
        Writes = 0;
        QueueCapsAdvertise(0x00090000);
        ok(!GfxHandleMessages(gfx), "GfxHandleMessages accepted an unknown version\n");
        ok(Writes == 0, "%lu writes for an unknown version\n", Writes);
        ok(!GfxNegotiating(gfx), "still negotiating after an unknown version\n");
        ok(!GfxActive(gfx), "active after an unknown version\n");
        GfxFree(gfx);
    }

    CloseHandle(ChannelEvent);
}
