/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test where an echo reply says its data is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>

static UCHAR Data[1400];
static union
{
    ICMP_ECHO_REPLY Reply;
    UCHAR Bytes[4096];
} Buffer;

static void
CheckReply(WORD Size, DWORD Length, BOOL Async)
{
    PICMP_ECHO_REPLY Reply = &Buffer.Reply;

    ok(Reply->Status == IP_SUCCESS, "Size %u, %lu bytes, async %d: status %lu\n", Size, Length, Async, (ULONG)Reply->Status);
    ok(Reply->Address == htonl(INADDR_LOOPBACK), "Size %u, %lu bytes, async %d: address %lx\n", Size, Length, Async, (ULONG)Reply->Address);
    ok(Reply->DataSize == Size, "Size %u, %lu bytes, async %d: %u bytes\n", Size, Length, Async, Reply->DataSize);
    ok((PUCHAR)Reply->Data == (PUCHAR)(Reply + 1), "Size %u, %lu bytes, async %d: data at %p, reply at %p\n", Size, Length, Async, Reply->Data, Reply);
    ok(Reply->Options.Ttl == 128, "Size %u, %lu bytes, async %d: ttl %u\n", Size, Length, Async, Reply->Options.Ttl);
    ok(Reply->Options.OptionsSize == 0, "Size %u, %lu bytes, async %d: %u bytes of options\n", Size, Length, Async, Reply->Options.OptionsSize);
    ok(Reply->Options.OptionsData == (PUCHAR)(Reply + 1) + Size, "Size %u, %lu bytes, async %d: options at %p, reply at %p\n", Size, Length, Async, Reply->Options.OptionsData, Reply);
    if (Reply->Data != NULL && Reply->DataSize == Size)
        ok(!memcmp(Reply->Data, Data, Size), "Size %u, %lu bytes, async %d: wrong data\n", Size, Length, Async);
}

static void
TestSize(HANDLE Icmp, HANDLE Event, WORD Size, DWORD Length)
{
    IP_OPTION_INFORMATION Options = { 128, 0, 0, 0, NULL };
    DWORD Count, Wait;

    FillMemory(&Buffer, sizeof(Buffer), 0xcc);
    Count = IcmpSendEcho(Icmp, htonl(INADDR_LOOPBACK), Data, Size, &Options, &Buffer, Length, 4000);
    ok(Count == 1, "Size %u, %lu bytes: %lu replies, error %lu\n", Size, Length, Count, GetLastError());
    if (Count == 1)
        CheckReply(Size, Length, FALSE);

    FillMemory(&Buffer, sizeof(Buffer), 0xcc);
    ResetEvent(Event);
    SetLastError(0xdeadbeef);
    Count = IcmpSendEcho2(Icmp, Event, NULL, NULL, htonl(INADDR_LOOPBACK), Data, Size, &Options, &Buffer, Length, 4000);
    ok(Count == 0 && GetLastError() == ERROR_IO_PENDING, "Size %u, %lu bytes: %lu replies, error %lu\n", Size, Length, Count, GetLastError());
    if (GetLastError() != ERROR_IO_PENDING)
        return;
    Wait = WaitForSingleObject(Event, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "Size %u, %lu bytes: wait returned %lu\n", Size, Length, Wait);
    CheckReply(Size, Length, TRUE);
}

START_TEST(IcmpReplyData)
{
    static const WORD Sizes[] = { 0, 1, 32, 1400 };
    HANDLE Icmp, Event;
    ULONG i;

    for (i = 0; i < sizeof(Data); i++)
        Data[i] = (UCHAR)(i * 7 + 1);
    Icmp = IcmpCreateFile();
    ok(Icmp != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    if (Icmp == INVALID_HANDLE_VALUE)
        return;
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "Error %lu\n", GetLastError());
    if (Event != NULL)
    {
        for (i = 0; i < _countof(Sizes); i++)
        {
            TestSize(Icmp, Event, Sizes[i], sizeof(Buffer));
            TestSize(Icmp, Event, Sizes[i], sizeof(ICMP_ECHO_REPLY) + Sizes[i] + 2 * sizeof(PVOID));
        }
        CloseHandle(Event);
    }
    IcmpCloseHandle(Icmp);
}
