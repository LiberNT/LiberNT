/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a profile whose header gives another size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <icm.h>

#define REAL_SIZE 1024

static DWORD Swap(DWORD Value)
{
    return Value >> 24 | (Value >> 8 & 0xff00) | (Value << 8 & 0xff0000) | Value << 24;
}

START_TEST(ProfileSize)
{
    static BYTE Data[REAL_SIZE];
    PROFILE Profile = { PROFILE_MEMBUFFER, Data, sizeof(Data) };
    PROFILEHEADER *Header = (PROFILEHEADER *)Data;
    DWORD Size, Index, HeaderSize;
    BYTE Buffer[2 * REAL_SIZE];
    HPROFILE Handle;
    BOOL Result;

    FillMemory(Data, sizeof(Data), 0x55);
    ZeroMemory(Data, sizeof(*Header) + sizeof(DWORD));
    HeaderSize = sizeof(*Header) + sizeof(DWORD);
    Header->phSize = Swap(HeaderSize);
    Header->phVersion = Swap(0x02000000);
    Header->phClass = Swap(CLASS_MONITOR);
    Header->phDataColorSpace = Swap(SPACE_RGB);
    Header->phConnectionSpace = Swap(SPACE_XYZ);
    Header->phSignature = Swap(0x61637370);
    Handle = OpenColorProfileW(&Profile, PROFILE_READ, 0, OPEN_EXISTING);
    trace("OpenColorProfileW returned %p, error %lu\n", Handle, GetLastError());
    if (!Handle)
    {
        skip("The profile was refused\n");
        return;
    }
    Size = 0;
    Result = GetColorProfileFromHandle(Handle, NULL, &Size);
    ok(!Result, "The query for the size succeeded\n");
    trace("size %lu\n", Size);
    ok(Size == HeaderSize || Size == REAL_SIZE, "size %lu\n", Size);

    FillMemory(Buffer, sizeof(Buffer), 0xcc);
    Size = HeaderSize;
    Result = GetColorProfileFromHandle(Handle, Buffer, &Size);
    trace("Result %d, size %lu\n", Result, Size);
    for (Index = HeaderSize; Index < sizeof(Buffer) && Buffer[Index] == 0xcc; Index++)
        ;
    ok(Index == sizeof(Buffer), "Byte %lu after a buffer of %lu bytes was written\n", Index, HeaderSize);
    CloseColorProfile(Handle);
}
