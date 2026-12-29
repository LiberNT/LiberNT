/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the source address of IcmpSendEcho2Ex
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>

#define ECHO_SIZE 32

static HANDLE Icmp;

static DWORD Echo(HANDLE Event, IPAddr Source, IPAddr Destination, IP_OPTION_INFORMATION *Options, PVOID Buffer, DWORD Size)
{
    static UCHAR Data[ECHO_SIZE];
    ULONG Index;

    for (Index = 0; Index < sizeof(Data); Index++)
        Data[Index] = (UCHAR)(Index * 7 + 1);
    ZeroMemory(Buffer, Size);
    SetLastError(0xdeadbeef);
    return IcmpSendEcho2Ex(Icmp, Event, NULL, NULL, Source, Destination, Data, sizeof(Data), Options, Buffer, Size, 2000);
}

static VOID CheckReply(PCSTR Name, IPAddr Destination, ICMP_ECHO_REPLY *Reply)
{
    ULONG Index, Wrong = 0;

    ok(Reply->Status == IP_SUCCESS, "%s: got status %lu\n", Name, (ULONG)Reply->Status);
    ok(Reply->Address == Destination, "%s: got a reply from %08lx\n", Name, ntohl(Reply->Address));
    ok(Reply->DataSize == ECHO_SIZE, "%s: got %u bytes\n", Name, Reply->DataSize);
    if (Reply->DataSize != ECHO_SIZE)
        return;
    for (Index = 0; Index < ECHO_SIZE; Index++)
        Wrong += ((UCHAR *)Reply->Data)[Index] != (UCHAR)(Index * 7 + 1);
    ok(!Wrong, "%s: %lu bytes of the data are wrong\n", Name, Wrong);
}

/* A request can get lost on a real network, so a request that timed out is sent again. */
static DWORD EchoRetry(HANDLE Event, IPAddr Source, IPAddr Destination, IP_OPTION_INFORMATION *Options, PVOID Buffer, DWORD Size)
{
    DWORD Count = 0;
    ULONG Attempt;

    for (Attempt = 0; Attempt < 4; Attempt++)
    {
        Count = Echo(Event, Source, Destination, Options, Buffer, Size);
        if (Event)
        {
            ok(!Count && GetLastError() == ERROR_IO_PENDING, "Got %lu, error %lu\n", Count, GetLastError());
            if (Count || GetLastError() != ERROR_IO_PENDING)
                return 0;
            ok(WaitForSingleObject(Event, 5000) == WAIT_OBJECT_0, "The event was not set\n");
            Count = IcmpParseReplies(Buffer, Size);
        }
        if (Count || GetLastError() != IP_REQ_TIMED_OUT)
            break;
    }
    return Count;
}

static VOID TestSource(PCSTR Name, IPAddr Source, IPAddr Destination)
{
    IP_OPTION_INFORMATION Options = { 64, 0, 0, 0, NULL };
    union
    {
        ICMP_ECHO_REPLY Reply;
        UCHAR Bytes[1024];
    } Buffer;
    HANDLE Event;
    DWORD Count;

    Count = EchoRetry(NULL, Source, Destination, NULL, &Buffer, sizeof(Buffer));
    ok(Count == 1, "%s: got %lu replies, error %lu\n", Name, Count, GetLastError());
    if (Count == 1)
        CheckReply(Name, Destination, &Buffer.Reply);

    Count = EchoRetry(NULL, Source, Destination, &Options, &Buffer, sizeof(Buffer));
    ok(Count == 1, "%s, options: got %lu replies, error %lu\n", Name, Count, GetLastError());
    if (Count == 1)
        CheckReply(Name, Destination, &Buffer.Reply);

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Count = EchoRetry(Event, Source, Destination, NULL, &Buffer, sizeof(Buffer));
    ok(Count == 1, "%s, event: got %lu replies, error %lu\n", Name, Count, GetLastError());
    if (Count == 1)
        CheckReply(Name, Destination, &Buffer.Reply);
    CloseHandle(Event);
}

static VOID TestForeignSource(IPAddr Source, IPAddr Destination)
{
    UCHAR Buffer[1024];
    DWORD Count = Echo(NULL, Source, Destination, NULL, Buffer, sizeof(Buffer));

    ok(!Count, "Source %08lx: got %lu replies\n", ntohl(Source), Count);
    ok(GetLastError() == ERROR_INVALID_NETNAME, "Source %08lx: got error %lu\n", ntohl(Source), GetLastError());
}

START_TEST(IcmpSourceAddress)
{
    static IP_ADAPTER_ADDRESSES Adapters[256];
    IP_ADAPTER_ADDRESSES *Adapter;
    IP_ADAPTER_UNICAST_ADDRESS *Unicast;
    ULONG Size = sizeof(Adapters), Error, Tested = 0;
    IPAddr Loopback = htonl(INADDR_LOOPBACK), Address, Gateway;
    CHAR Name[80];

    Icmp = IcmpCreateFile();
    ok(Icmp != INVALID_HANDLE_VALUE, "IcmpCreateFile failed: %lu\n", GetLastError());
    if (Icmp == INVALID_HANDLE_VALUE)
        return;

    TestSource("no source", INADDR_ANY, Loopback);
    TestSource("loopback", Loopback, Loopback);
    TestForeignSource(inet_addr("192.0.2.1"), Loopback);
    TestForeignSource(INADDR_BROADCAST, Loopback);

    Error = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, NULL, Adapters, &Size);
    ok(Error == ERROR_SUCCESS || Error == ERROR_NO_DATA, "GetAdaptersAddresses failed: %lu\n", Error);
    for (Adapter = Error ? NULL : Adapters; Adapter; Adapter = Adapter->Next)
    {
        if (Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK || Adapter->OperStatus != IfOperStatusUp)
            continue;
        for (Unicast = Adapter->FirstUnicastAddress; Unicast; Unicast = Unicast->Next)
        {
            Address = ((SOCKADDR_IN *)Unicast->Address.lpSockaddr)->sin_addr.s_addr;
            sprintf(Name, "interface %lu to itself", Adapter->IfIndex);
            TestSource(Name, Address, Address);
            if (!Adapter->FirstGatewayAddress)
                continue;

            /* A gateway may ignore echo requests. It is only used if it answers when no source is given. */
            Gateway = ((SOCKADDR_IN *)Adapter->FirstGatewayAddress->Address.lpSockaddr)->sin_addr.s_addr;
            {
                UCHAR Buffer[1024];

                if (EchoRetry(NULL, INADDR_ANY, Gateway, NULL, Buffer, sizeof(Buffer)) != 1 ||
                    ((ICMP_ECHO_REPLY *)Buffer)->Status != IP_SUCCESS)
                    continue;
            }
            sprintf(Name, "interface %lu to its gateway", Adapter->IfIndex);
            TestSource(Name, Address, Gateway);
            TestForeignSource(inet_addr("192.0.2.1"), Gateway);
            Tested++;
        }
    }
    if (!Tested)
        skip("No gateway answers echo requests\n");
    IcmpCloseHandle(Icmp);
}

