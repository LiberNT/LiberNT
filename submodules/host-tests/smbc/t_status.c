/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed connection of the SMB engine is never a success or an invented NT status
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <stdio.h>
#include "base/services/smbc/status.c"
#include <hostcheck.h>

static const struct
{
    int Status;
    unsigned int NtError, Expected;
} Cases[] =
{
    { 0, 0, 0 },
    { 0, 0xC000006D, 0 },
    { 0x10C, 0, 0x10C },
    { (int)0xC000006D, 0, 0xC000006D },
    { (int)0x80000006, 0xC0000034, 0x80000006 },
    { -ETIMEDOUT, 0, 0xC00000B5 },
    { -WSAETIMEDOUT, 0, 0xC00000B5 },
    { -ECONNREFUSED, 0, 0xC0000236 },
    { -WSAECONNREFUSED, 0, 0xC0000236 },
    { -EHOSTUNREACH, 0, 0xC000023C },
    { -WSAEHOSTUNREACH, 0, 0xC000023C },
    { -WSAENETUNREACH, 0, 0xC000023C },
    { -WSAENETDOWN, 0, 0xC000023C },
    { -EIO, 0, 0xC000020C },
    { -WSAECONNRESET, 0, 0xC000020C },
    { -WSAENOTCONN, 0, 0xC000020C },
    { -EACCES, 0, 0xC0000022 },
    { -EACCES, 0xC000006D, 0xC000006D },
    { -ECONNREFUSED, 0xC000006D, 0xC000006D },
    { -ENOMEM, 0, 0xC000009A },
    { -EINVAL, 0, 0xC000000D },
    { -9999, 0, 0xC0000001 },
    { -1, 0x80000005, 0xC0000022 },
};

int main(void)
{
    unsigned int Index;

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        unsigned int Actual = (unsigned int)SmbcStatusFromLibrary(Cases[Index].Status, Cases[Index].NtError);

        HOST_CHECK_MSG(Actual == Cases[Index].Expected, "status %d, NT %08X: %08X, expected %08X",
                       Cases[Index].Status, Cases[Index].NtError, Actual, Cases[Index].Expected);
    }
    return HOST_CHECK_DONE();
}
