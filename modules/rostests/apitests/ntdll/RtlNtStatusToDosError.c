/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Win32 errors of the statuses an SMB client returns
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"

static const struct
{
    ULONG Status;
    ULONG Error;
} Errors[] =
{
    { 0xC0000062, 1315 }, { 0xC000006A, 86 }, { 0xC000006D, 1326 }, { 0xC00000BE, 53 }, { 0xC00000CC, 67 },
    { 0xC0000193, 1793 }, { 0xC0000195, 1219 }, { 0xC000020C, 64 }, { 0xC0000224, 1907 }, { 0xC0000234, 1909 },
    { 0xC0000280, 1921 }, { 0xC0000513, 384 }, { 0xC0000715, 1463 },
    { 0xC05D0000, 0xC05D0000 }, { 0xC05D0001, 0xC05D0001 }, { 0xC05D0002, 1272 }, { 0xC05D0003, 0xC05D0002 },
    { 0xC05D0004, 3024 }, { 0xC05D0005, 3025 }, { 0xC05D0006, 0xC05D0003 }, { 0xC05D0007, 0xC05D0004 },
    { 0xC05D0008, 0xC05D0005 }, { 0xC05D0009, 0xC05D0007 }, { 0xC05D000A, 317 },
};

START_TEST(RtlNtStatusToDosError)
{
    WCHAR Text[512];
    ULONG i, Error;

    for (i = 0; i < _countof(Errors); i++)
    {
        Error = RtlNtStatusToDosError((NTSTATUS)Errors[i].Status);
        ok(Error == Errors[i].Error, "0x%08lx is %lu, expected %lu\n", Errors[i].Status, Error, Errors[i].Error);
        if (!(Error & 0x80000000))
            ok(FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0, Text,
                              _countof(Text), NULL) != 0, "error %lu has no text\n", Error);
    }
}
