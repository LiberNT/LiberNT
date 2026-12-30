/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create regions from too little data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

START_TEST(NtGdiExtCreateRegion)
{
    static const ULONG Short[] = { 0, 1, sizeof(RGNDATAHEADER) - 1 };
    union
    {
        RGNDATA Data;
        BYTE Bytes[sizeof(RGNDATAHEADER) + sizeof(RECT)];
    } Region = { { { sizeof(RGNDATAHEADER), RDH_RECTANGLES, 1, sizeof(RECT), { 0, 0, 5, 5 } } } };
    PVOID Reserved = VirtualAlloc(NULL, 0x1000, MEM_RESERVE, PAGE_NOACCESS);
    PVOID Pointers[] = { &Region, Reserved, NULL };
    RECT Rect = { 0, 0, 5, 5 };
    HRGN Handle;
    UINT i, j;

    memcpy(Region.Data.Buffer, &Rect, sizeof(Rect));
    for (i = 0; i < _countof(Pointers); i++)
    {
        for (j = 0; j < _countof(Short); j++)
        {
            SetLastError(0xdeadbeef);
            Handle = NtGdiExtCreateRegion(NULL, Short[j], Pointers[i]);
            ok(Handle == NULL, "pointer %u, %lu bytes: got a region\n", i, Short[j]);
            ok(GetLastError() == 0xdeadbeef, "pointer %u, %lu bytes: error %lu\n", i, Short[j], GetLastError());
        }
        SetLastError(0xdeadbeef);
        Handle = NtGdiExtCreateRegion(NULL, sizeof(Region), Pointers[i]);
        ok((Handle != NULL) == (i == 0), "pointer %u: region %p\n", i, Handle);
        ok(GetLastError() == 0xdeadbeef, "pointer %u: error %lu\n", i, GetLastError());
        if (Handle)
            DeleteObject(Handle);
    }
    VirtualFree(Reserved, 0, MEM_RELEASE);
}
