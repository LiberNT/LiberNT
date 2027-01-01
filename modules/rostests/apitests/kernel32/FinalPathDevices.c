/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for GetFinalPathNameByHandleW with handles that have no path on a volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

typedef struct _EXPECTED_NAME
{
    DWORD Flags;
    DWORD Error;
    PCWSTR Name;
} EXPECTED_NAME;

static void
CheckNames(PCSTR What, HANDLE Handle, const EXPECTED_NAME *Expected, ULONG Count)
{
    WCHAR Buffer[MAX_PATH];
    DWORD Length;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        SetLastError(KEPT);
        Buffer[0] = UNICODE_NULL;
        Length = GetFinalPathNameByHandleW(Handle, Buffer, MAX_PATH, Expected[i].Flags);
        ok(GetLastError() == Expected[i].Error, "%s, flags %lx: error %lu\n", What, Expected[i].Flags, GetLastError());
        ok(Length == (Expected[i].Name ? wcslen(Expected[i].Name) : 0), "%s, flags %lx: length %lu\n", What, Expected[i].Flags, Length);
        ok(!_wcsicmp(Buffer, Expected[i].Name ? Expected[i].Name : L""), "%s, flags %lx: name %S\n", What, Expected[i].Flags, Buffer);
    }
}

/* A name of a pipe or mailslot is only known as it was opened and is on no volume */
static void
TestNamedPipe(void)
{
    static const EXPECTED_NAME Expected[] =
    {
        { VOLUME_NAME_DOS, ERROR_INVALID_FUNCTION },
        { VOLUME_NAME_NT, ERROR_INVALID_FUNCTION },
        { VOLUME_NAME_NONE, ERROR_INVALID_FUNCTION },
        { FILE_NAME_OPENED | VOLUME_NAME_DOS, ERROR_INVALID_FUNCTION },
        { FILE_NAME_OPENED | VOLUME_NAME_GUID, ERROR_PATH_NOT_FOUND },
        { FILE_NAME_OPENED | VOLUME_NAME_NT, KEPT, L"\\Device\\NamedPipe\\k32final" },
        { FILE_NAME_OPENED | VOLUME_NAME_NONE, KEPT, L"\\k32final" },
    };
    HANDLE Pipe = CreateNamedPipeW(L"\\\\.\\pipe\\k32final", PIPE_ACCESS_DUPLEX, 0, 1, 16, 16, 0, NULL);

    ok(Pipe != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    CheckNames("pipe", Pipe, Expected, RTL_NUMBER_OF(Expected));
    CloseHandle(Pipe);
}

static void
TestMailslot(void)
{
    static const EXPECTED_NAME Expected[] =
    {
        { VOLUME_NAME_NT, ERROR_INVALID_FUNCTION },
        { VOLUME_NAME_NONE, ERROR_INVALID_FUNCTION },
        { FILE_NAME_OPENED | VOLUME_NAME_GUID, ERROR_PATH_NOT_FOUND },
        { FILE_NAME_OPENED | VOLUME_NAME_NT, KEPT, L"\\Device\\Mailslot\\k32final" },
        { FILE_NAME_OPENED | VOLUME_NAME_NONE, KEPT, L"\\k32final" },
    };
    HANDLE Slot = CreateMailslotW(L"\\\\.\\mailslot\\k32final", 0, 0, NULL);

    ok(Slot != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    CheckNames("mailslot", Slot, Expected, RTL_NUMBER_OF(Expected));
    CloseHandle(Slot);
}

static void
TestNoName(void)
{
    static const EXPECTED_NAME Anonymous[] =
    {
        { VOLUME_NAME_DOS, ERROR_BAD_PATHNAME },
        { VOLUME_NAME_GUID, ERROR_BAD_PATHNAME },
        { VOLUME_NAME_NT, ERROR_BAD_PATHNAME },
        { VOLUME_NAME_NONE, ERROR_BAD_PATHNAME },
        { FILE_NAME_OPENED | VOLUME_NAME_NT, ERROR_BAD_PATHNAME },
        { FILE_NAME_OPENED | VOLUME_NAME_NONE, ERROR_BAD_PATHNAME },
    };
    static const EXPECTED_NAME Null[] =
    {
        { VOLUME_NAME_DOS, ERROR_INVALID_PARAMETER },
        { FILE_NAME_OPENED | VOLUME_NAME_NONE, ERROR_INVALID_PARAMETER },
    };
    static const EXPECTED_NAME NoFile[] =
    {
        { VOLUME_NAME_DOS, ERROR_INVALID_HANDLE },
        { VOLUME_NAME_GUID | VOLUME_NAME_NT, ERROR_INVALID_PARAMETER },
        { VOLUME_NAME_NONE | VOLUME_NAME_NT, ERROR_INVALID_PARAMETER },
        { FILE_NAME_OPENED | VOLUME_NAME_NONE, ERROR_INVALID_HANDLE },
        { 0x80000010 | VOLUME_NAME_NONE, ERROR_INVALID_HANDLE },
    };
    HANDLE Read, Write, Device, Event;

    ok(CreatePipe(&Read, &Write, NULL, 0), "error %lu\n", GetLastError());
    CheckNames("anonymous pipe", Read, Anonymous, RTL_NUMBER_OF(Anonymous));
    CloseHandle(Read);
    CloseHandle(Write);

    Device = CreateFileW(L"NUL", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    CheckNames("null device", Device, Null, RTL_NUMBER_OF(Null));
    CloseHandle(Device);

    Event = CreateEventW(NULL, FALSE, FALSE, L"k32final");
    CheckNames("event", Event, NoFile, RTL_NUMBER_OF(NoFile));
    CloseHandle(Event);
    CheckNames("no handle", NULL, NoFile, RTL_NUMBER_OF(NoFile));
}

START_TEST(FinalPathDevices)
{
    TestNamedPipe();
    TestMailslot();
    TestNoName();
}
