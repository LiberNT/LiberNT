/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the alignment CreateAcceleratorTable and CopyAcceleratorTable accept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const ACCEL Expected[2] = { { FVIRTKEY | FCONTROL, 'A', 100 }, { FVIRTKEY | FSHIFT, VK_F5, 200 } };

static void
TestCopy(HACCEL Table, ULONG Offset)
{
    ULONGLONG Buffer[4];
    PBYTE Out = (PBYTE)Buffer + Offset;
    BOOL Aligned = (Offset % sizeof(WORD) == 0);
    ULONG Entry;
    ACCEL Copied;
    INT Count;

    FillMemory(Buffer, sizeof(Buffer), 0xCC);
    SetLastError(0xdeadbeef);
    Count = CopyAcceleratorTableW(Table, (LPACCEL)Out, _countof(Expected));
    if (!Aligned)
    {
        ok(Count == 0, "Offset %lu: %d entries were copied\n", Offset, Count);
        ok(GetLastError() == ERROR_NOACCESS, "Offset %lu: copying gave error %lu\n", Offset, GetLastError());
        return;
    }

    ok(Count == _countof(Expected), "Offset %lu: %d entries were copied, error %lu\n", Offset, Count, GetLastError());
    for (Entry = 0; Entry < _countof(Expected); Entry++)
    {
        memcpy(&Copied, Out + Entry * sizeof(ACCEL), sizeof(Copied));
        ok(Copied.fVirt == Expected[Entry].fVirt, "Offset %lu, entry %lu: fVirt is 0x%x\n", Offset, Entry, Copied.fVirt);
        ok(Copied.key == Expected[Entry].key, "Offset %lu, entry %lu: key is 0x%x\n", Offset, Entry, Copied.key);
        ok(Copied.cmd == Expected[Entry].cmd, "Offset %lu, entry %lu: cmd is %u\n", Offset, Entry, Copied.cmd);
    }
}

static HACCEL
CreateAt(ULONG Offset)
{
    ULONGLONG Buffer[4];
    PBYTE In = (PBYTE)Buffer + Offset;

    memcpy(In, Expected, sizeof(Expected));
    SetLastError(0xdeadbeef);
    return CreateAcceleratorTableW((LPACCEL)In, _countof(Expected));
}

START_TEST(AcceleratorAlignment)
{
    HACCEL Reference = CreateAt(0);
    HACCEL Table;
    ULONG Offset;

    C_ASSERT(sizeof(Expected) + sizeof(ULONGLONG) <= 4 * sizeof(ULONGLONG));
    C_ASSERT(__alignof(ACCEL) == sizeof(WORD));

    ok(Reference != NULL, "No table was created, error %lu\n", GetLastError());
    if (!Reference)
        return;

    for (Offset = 0; Offset < sizeof(ULONGLONG); Offset++)
    {
        TestCopy(Reference, Offset);

        Table = CreateAt(Offset);
        if (Offset % sizeof(WORD))
        {
            ok(Table == NULL, "Offset %lu: a table was created\n", Offset);
            ok(GetLastError() == ERROR_NOACCESS, "Offset %lu: creating gave error %lu\n", Offset, GetLastError());
        }
        else
        {
            ok(Table != NULL, "Offset %lu: no table was created, error %lu\n", Offset, GetLastError());
            TestCopy(Table, 0);
        }

        if (Table)
            ok(DestroyAcceleratorTable(Table), "Offset %lu: the table was not destroyed, error %lu\n", Offset, GetLastError());
    }

    ok(DestroyAcceleratorTable(Reference), "The table was not destroyed, error %lu\n", GetLastError());
}
