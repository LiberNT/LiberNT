/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test TdhGetEventMapInformation parameter checks and an event without a schema
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <evntcons.h>

/* The tree has no tdh.h; prototype from the Windows SDK 10.0.16299 tdh.h */
typedef struct _EVENT_MAP_INFO *PEVENT_MAP_INFO;

ULONG WINAPI TdhGetEventMapInformation(PEVENT_RECORD, PWSTR, PEVENT_MAP_INFO, ULONG *);

static const GUID UnregisteredProvider = {0x6b0c4fa3, 0x2a31, 0x4b6e, {0x9d, 0x55, 0x1f, 0x7e, 0x30, 0x84, 0x2c, 0x61}};

START_TEST(TdhEventMap)
{
    EVENT_RECORD Event;
    BYTE Buffer[64];
    ULONG Size;
    ULONG i;

    ZeroMemory(&Event, sizeof(Event));
    Event.EventHeader.Size = sizeof(Event.EventHeader);
    Event.EventHeader.ProviderId = UnregisteredProvider;
    Event.EventHeader.EventDescriptor.Id = 1;

    Size = sizeof(Buffer);
    FillMemory(Buffer, sizeof(Buffer), 0xA5);
    ok_long(TdhGetEventMapInformation(&Event, L"NoSuchMap", (PEVENT_MAP_INFO)Buffer, &Size), ERROR_NOT_FOUND);
    ok_long(Size, sizeof(Buffer));
    for (i = 0; i < sizeof(Buffer); i++)
        ok_hex(Buffer[i], 0xA5);

    Size = 0;
    ok_long(TdhGetEventMapInformation(&Event, L"NoSuchMap", NULL, &Size), ERROR_NOT_FOUND);
    ok_long(Size, 0);

    Size = 0;
    FillMemory(Buffer, sizeof(Buffer), 0xA5);
    ok_long(TdhGetEventMapInformation(&Event, L"NoSuchMap", (PEVENT_MAP_INFO)Buffer, &Size), ERROR_INVALID_PARAMETER);
    ok_long(Size, 0);
    ok_hex(Buffer[0], 0xA5);

    Size = 1;
    ok_long(TdhGetEventMapInformation(&Event, L"NoSuchMap", NULL, &Size), ERROR_INVALID_PARAMETER);
    ok_long(Size, 1);

    Size = sizeof(Buffer);
    ok_long(TdhGetEventMapInformation(NULL, L"NoSuchMap", (PEVENT_MAP_INFO)Buffer, &Size), ERROR_INVALID_PARAMETER);
    ok_long(TdhGetEventMapInformation(&Event, NULL, (PEVENT_MAP_INFO)Buffer, &Size), ERROR_INVALID_PARAMETER);
    ok_long(TdhGetEventMapInformation(&Event, L"NoSuchMap", (PEVENT_MAP_INFO)Buffer, NULL), ERROR_INVALID_PARAMETER);
    ok_long(TdhGetEventMapInformation(&Event, L"", (PEVENT_MAP_INFO)Buffer, &Size), ERROR_NOT_FOUND);
    ok_long(Size, sizeof(Buffer));
}
