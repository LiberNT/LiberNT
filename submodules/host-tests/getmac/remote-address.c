/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Addresses of every length that a remote computer can report to getmac
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#define u_long HostULong
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
#undef fd_set
#undef htonl
#undef htons
#undef ntohl
#undef ntohs
#undef select
#undef timeval
#undef u_long

/* The C library of the host may declare it with its own wint_t */
#define towupper HostToUpper
static unsigned short HostToUpper(unsigned short Character)
{
    return Character >= 'a' && Character <= 'z' ? Character - 'a' + 'A' : Character;
}

#include "base/applications/cmdutils/getmac/getmac.c"

static int Failures, Rows;
static WCHAR Address[64], Transport[256];

#define CHECK(Condition, ...) \
    do \
    { \
        if (!(Condition)) \
        { \
            printf("%s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            ++Failures; \
        } \
    } while (0)

PCWSTR
CmdLoadString(UINT Id)
{
    return L"";
}

VOID
CmdReportHeader(CMD_FORMAT Format, const CMD_COLUMN *Titles, ULONG Count, BOOL NoHeader)
{
}

VOID
CmdReportRow(CMD_FORMAT Format, const CMD_COLUMN *Titles, ULONG Count, const PCWSTR *Values)
{
    ULONG Index;

    for (Index = 0; (Address[Index] = Values[0][Index]) != 0; ++Index)
        CHECK(Index < ARRAYSIZE(Address) - 1, "address without an end");
    for (Index = 0; (Transport[Index] = Values[1][Index]) != 0; ++Index)
        CHECK(Index < ARRAYSIZE(Transport) - 1, "transport without an end");
    ++Rows;
}

int
main(void)
{
    static const WCHAR Digits[] = L"0123456789abcdef01";
    WCHAR Reported[ARRAYSIZE(Digits)];
    WKSTA_TRANSPORT_INFO_0 Info = { 0 };
    ULONG Bytes, Index;

    Info.wkti0_transport_name = L"\\Device\\NetBT_Tcpip_{1}";
    Info.wkti0_transport_address = Reported;
    for (Bytes = 1; Bytes <= MAX_ADAPTER_ADDRESS_LENGTH + 1; ++Bytes)
    {
        for (Index = 0; Index < 2 * Bytes; ++Index)
            Reported[Index] = Digits[Index];
        Reported[Index] = 0;
        Rows = 0;
        PrintRemoteTransport(&Info);
        if (Bytes > MAX_ADAPTER_ADDRESS_LENGTH)
        {
            CHECK(!Rows, "an address of %u bytes was listed", Bytes);
            continue;
        }
        CHECK(Rows == 1, "%u bytes: %d rows", Bytes, Rows);
        if (!Rows)
            continue;
        for (Index = 0; Index < 3 * Bytes - 1; ++Index)
            CHECK(Address[Index] == (Index % 3 == 2 ? L'-' : towupper(Digits[Index / 3 * 2 + Index % 3])),
                  "%u bytes: character %u is %c", Bytes, Index, Address[Index]);
        CHECK(!Address[3 * Bytes - 1], "%u bytes: the address does not end", Bytes);
        CHECK(Transport[8] == L'T', "%u bytes: transport name", Bytes);
    }
    printf("%d failures\n", Failures);
    return Failures != 0;
}
