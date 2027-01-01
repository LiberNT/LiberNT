/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin which options a TCP, UDP or raw socket has, what they accept and answer, and what the transport is told
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "helper.h"

static const struct { INT Family, Type, Protocol; } Sockets[] =
{
    { AF_INET, SOCK_STREAM, IPPROTO_TCP }, { AF_INET, SOCK_DGRAM, IPPROTO_UDP }, { AF_INET, SOCK_RAW, IPPROTO_ICMP },
    { AF_INET6, SOCK_STREAM, IPPROTO_TCP }, { AF_INET6, SOCK_DGRAM, IPPROTO_UDP }
};

/*
 * Every option by its number, for the sockets above by their index. First the answer with room for 8, 4, 2 and 1 bytes.
 * Then what the option reads after it was set, each time on a new socket, to 1 with 4, 1, 2 and 0 bytes, to 0 with 4 bytes, to 256
 * with 4 and 1 bytes and to -1. The bytes are as they stand in memory; "-" is an answer without any, and the letters are errors:
 * F WSAEFAULT, I WSAEINVAL, N WSAENOPROTOOPT, C WSAENOTCONN, A WSAEADDRNOTAVAIL
 */
static const struct { INT Level; const char *Sockets, *Options, *Answers; } Table[] =
{
    { SOL_SOCKET, "03", "8",
      "00 00 00 00 | 01 01 01 F 00 00 00 01" },
    { SOL_SOCKET, "01234", "16",
      "00 00 00 00 | 01 01 01 F 00 00 00 01" },
    { SOL_SOCKET, "03", "8195",
      "ffffffff ffffffff F F | N N N N N N N N" },
    { SOL_SOCKET, "1", "8195",
      "e3ff0000 e3ff0000 F F | I I I I I I I I" },
    { SOL_SOCKET, "2", "8195",
      "ebff0000 ebff0000 F F | I I I I I I I I" },
    { SOL_SOCKET, "4", "8195",
      "f7ff0000 f7ff0000 F F | I I I I I I I I" },
    { SOL_SOCKET, "124", "30583",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IP, "34", "0,5,6,7,8,20,26,27,34,35,36,37,39,48,49,52,53,54,55,56,57,58,59,61,62,63,64,65,66,67,68,69,72,74,77,78,79",
      "N N N N | I I I I I I I I" },
    { IPPROTO_IP, "34", "1,32",
      "- - - - | I I I I I I I I" },
    { IPPROTO_IP, "0134", "2",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IP, "2", "2",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IP, "012", "3",
      "00000000 00000000 00 00 | 01000000 01000000 01000000 F 00000000 I 00000000 I" },
    { IPPROTO_IP, "34", "3",
      "00000000 00000000 00 00 | I I I I I I I I" },
    { IPPROTO_IP, "012", "4",
      "80000000 80000000 80 80 | 01000000 01000000 01000000 F 00000000 I 00000000 ff000000" },
    { IPPROTO_IP, "34", "4",
      "80000000 80000000 80 80 | I I I I I I I I" },
    { IPPROTO_IP, "03", "9,10,11,19,21,22,24,25,38,40,47,50,51,60,70",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IP, "4", "9,19,21,24,25,38,40,47,50,51,60,70,75",
      "00000000 00000000 F F | I I I I I I I I" },
    { IPPROTO_IP, "12", "10",
      "01000000 01000000 01 01 | 01000000 01000000 01000000 F 00000000 I 00000000 ff000000" },
    { IPPROTO_IP, "4", "10,11",
      "01000000 01000000 01 01 | I I I I I I I I" },
    { IPPROTO_IP, "12", "11",
      "01000000 01000000 01 01 | 01000000 01000000 01000000 F 00000000 01000000 00000000 01000000" },
    { IPPROTO_IP, "034", "12,13,15,16,17,18,41,42,43,44,45,46",
      "N N N N | I I I I I I I I" },
    { IPPROTO_IP, "12", "12,13,15,16,17,18,41,42,43,44,45,46",
      "N N N N | F F F F F F F F" },
    { IPPROTO_IP, "0", "14",
      "01000000 01000000 01 01 | 01000000 01000000 01000000 F 00000000 01000000 00000000 01000000" },
    { IPPROTO_IP, "12", "14",
      "00000000 00000000 00 00 | 01000000 01000000 01000000 F 00000000 01000000 00000000 01000000" },
    { IPPROTO_IP, "3", "14",
      "01000000 01000000 01 01 | I I I I I I I I" },
    { IPPROTO_IP, "4", "14",
      "00000000 00000000 00 00 | I I I I I I I I" },
    { IPPROTO_IP, "12", "19,21,24,25,38,40,47,50,51,60,70",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IP, "12", "22",
      "01000000 01000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IP, "4", "22",
      "01000000 01000000 F F | I I I I I I I I" },
    { IPPROTO_IP, "012", "23",
      "0a000000 0a000000 F F | I I I I I I I 0a000000" },
    { IPPROTO_IP, "34", "23",
      "0a000000 0a000000 F F | I I I I I I I I" },
    { IPPROTO_IP, "012", "28",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IP, "34", "28,31,71",
      "00000000 00000000 F F | I I I I I I I I" },
    { IPPROTO_IP, "01234", "29,30",
      "N N N N | I I I I I I I I" },
    { IPPROTO_IP, "012", "32",
      "- - - - | I I I - I I I I" },
    { IPPROTO_IP, "012", "33",
      "I I I I | N N N N N N N N" },
    { IPPROTO_IP, "34", "33",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IP, "012", "71",
      "00000000 00000000 F F | 01000000 01000000 01000000 F 00000000 00000000 00000000 I" },
    { IPPROTO_IP, "0", "73",
      "C C C C | N N N N N N N N" },
    { IPPROTO_IP, "3", "73",
      "C C C C | I I I I I I I I" },
    { IPPROTO_IP, "023", "75",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IP, "1", "75",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IP, "012", "76",
      "ffffffff ffffffff F F | I F F F I I F ffffffff" },
    { IPPROTO_IP, "34", "76",
      "ffffffff ffffffff F F | I I I I I I I I" },
    { IPPROTO_IPV6, "34", "1",
      "- - - - | I I I - I I I I" },
    { IPPROTO_IPV6, "0134", "2",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IPV6, "2", "2",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IPV6, "01234", "3",
      "00000000 00000000 00 00 | 01000000 01000000 01000000 F 00000000 I 00000000 I" },
    { IPPROTO_IPV6, "01234", "4",
      "80000000 80000000 80 80 | 01000000 01000000 01000000 F 00000000 I 00000000 ff000000" },
    { IPPROTO_IPV6, "03", "9,10,11,19,21,22,24,25,38,40,47,50,51,60,70",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IPV6, "124", "10",
      "01000000 01000000 01 01 | 01000000 01000000 01000000 F 00000000 I 00000000 ff000000" },
    { IPPROTO_IPV6, "124", "11",
      "01000000 01000000 01 01 | 01000000 01000000 01000000 F 00000000 01000000 00000000 01000000" },
    { IPPROTO_IPV6, "03", "12,13,41,42,43,44,45,46",
      "N N N N | I I I I I I I I" },
    { IPPROTO_IPV6, "124", "12,13,41,42,43,44,45,46",
      "N N N N | F F F F F F F F" },
    { IPPROTO_IPV6, "03", "14",
      "01000000 01000000 01 01 | 01000000 01000000 01000000 F 00000000 01000000 00000000 01000000" },
    { IPPROTO_IPV6, "124", "14",
      "00000000 00000000 00 00 | 01000000 01000000 01000000 F 00000000 01000000 00000000 01000000" },
    { IPPROTO_IPV6, "01234", "15,16,17,18,29,30",
      "N N N N | I I I I I I I I" },
    { IPPROTO_IPV6, "124", "19,21,24,25,38,40,47,50,51,60,70",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IPV6, "124", "22",
      "01000000 01000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IPV6, "01234", "23",
      "0a000000 0a000000 F F | I I I I I I I 0a000000" },
    { IPPROTO_IPV6, "03", "27",
      "01000000 01000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IPV6, "14", "27",
      "01 01 01 01 | 01 01 01 F 00 00 00 01" },
    { IPPROTO_IPV6, "2", "27",
      "00 00 00 00 | 01 01 01 F 00 00 00 01" },
    { IPPROTO_IPV6, "01234", "28",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IPV6, "01234", "32",
      "- - - - | I I I - I I I I" },
    { IPPROTO_IPV6, "01234", "33",
      "I I I I | N N N N N N N N" },
    { IPPROTO_IPV6, "01234", "71",
      "00000000 00000000 F F | 01000000 01000000 01000000 F 00000000 00000000 00000000 I" },
    { IPPROTO_IPV6, "03", "72",
      "C C C C | N N N N N N N N" },
    { IPPROTO_IPV6, "023", "75",
      "I I I I | I I I I I I I I" },
    { IPPROTO_IPV6, "14", "75",
      "00000000 00000000 F F | 01000000 F F F 00000000 01000000 F 01000000" },
    { IPPROTO_IPV6, "01234", "76",
      "ffffffff ffffffff F F | I F F F I I F ffffffff" },
    { IPPROTO_TCP, "124", "0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21",
      "I I I I | I I I I I I I I" },
    { IPPROTO_TCP, "03", "1,2,6,7,9,10,13,15,18",
      "00 00 00 00 | 01 01 01 F 00 00 00 01" },
    { IPPROTO_TCP, "03", "3",
      "201c0000 201c0000 F F | 01000000 F F F I 00010000 F 37894100" },
    { IPPROTO_TCP, "03", "5",
      "00000000 00000000 F F | 01000000 F F F 00000000 00010000 F ffffffff" },
    { IPPROTO_TCP, "03", "12",
      "00000000 00000000 F F | 01000000 F F F 00000000 I F I" },
    { IPPROTO_TCP, "03", "14",
      "00000000 00000000 F F | I F F F I 00010000 F ffffffff" },
    { IPPROTO_TCP, "03", "16",
      "0a000000 0a000000 F F | 01000000 F F F 00000000 I F I" },
    { IPPROTO_TCP, "03", "17",
      "01000000 01000000 F F | 01000000 F F F I 00010000 F 37894100" },
    { IPPROTO_UDP, "01234", "0,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21",
      "I I I I | I I I I I I I I" },
    { IPPROTO_UDP, "023", "1,2,3",
      "I I I I | I I I I I I I I" },
    { IPPROTO_UDP, "14", "1",
      "00 00 00 00 | 01 01 01 F 00 00 00 01" },
    { IPPROTO_UDP, "14", "2,3",
      "00000000 00000000 F F | 01000000 F F F 00000000 00010000 F ffffffff" },
};

static char *AddError(char *Text, INT Error)
{
    static const struct { INT Error; char Letter; } Letters[] =
    {
        { WSAEFAULT, 'F' }, { WSAEINVAL, 'I' }, { WSAENOPROTOOPT, 'N' }, { WSAENOTCONN, 'C' }, { WSAEADDRNOTAVAIL, 'A' }
    };
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Letters); i++)
    {
        if (Letters[i].Error == Error)
            return Text + sprintf(Text, "%c ", Letters[i].Letter);
    }
    return Text + sprintf(Text, "%d ", Error);
}

static char *AddAnswer(char *Text, PVOID Context, INT Level, INT Name, INT Room)
{
    UCHAR Value[16];
    INT Length = Room, Error, i;

    memset(Value, 0xcc, sizeof(Value));
    Error = WSHGetSocketInformation(Context, 1, NULL, NULL, Level, Name, (PCHAR)Value, &Length);
    if (Error)
        return AddError(Text, Error);
    HOST_CHECK(Length <= Room && Value[Length] == 0xcc);
    if (!Length)
        *Text++ = '-';
    for (i = 0; i < Length; i++)
        Text += sprintf(Text, "%02x", Value[i]);
    *Text++ = ' ';
    *Text = 0;
    return Text;
}

static void Describe(char *Text, unsigned Socket, INT Level, INT Name)
{
    static const struct { ULONG Value; INT Length; } Changes[] =
    {
        { 1, 4 }, { 1, 1 }, { 1, 2 }, { 1, 0 }, { 0, 4 }, { 0x100, 4 }, { 0x100, 1 }, { MAXULONG, 4 }
    };
    PVOID Context = Open(Sockets[Socket].Family, Sockets[Socket].Type, Sockets[Socket].Protocol);
    INT Rooms[] = { 8, 4, 2, 1 }, Error;
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Rooms); i++)
        Text = AddAnswer(Text, Context, Level, Name, Rooms[i]);
    HOST_CHECK(WSHSetSocketInformation(Context, 1, NULL, NULL, Level, Name, NULL, 4) == WSAEFAULT);
    Close(Context);
    Text += sprintf(Text, "| ");
    for (i = 0; i < ARRAYSIZE(Changes); i++)
    {
        ULONG Value = Changes[i].Value;

        Context = Open(Sockets[Socket].Family, Sockets[Socket].Type, Sockets[Socket].Protocol);
        Error = WSHSetSocketInformation(Context, 1, NULL, NULL, Level, Name, (PCHAR)&Value, Changes[i].Length);
        Text = Error ? AddError(Text, Error) : AddAnswer(Text, Context, Level, Name, sizeof(Value));
        Close(Context);
    }
    Text[-1] = 0;
}

static void CheckTable(void)
{
    const char *Socket, *Option;
    char Text[256];
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Table); i++)
    {
        for (Socket = Table[i].Sockets; *Socket; Socket++)
        {
            for (Option = Table[i].Options; Option; Option = strchr(Option, ',') ? strchr(Option, ',') + 1 : NULL)
            {
                Describe(Text, *Socket - '0', Table[i].Level, atoi(Option));
                HOST_CHECK_MSG(!strcmp(Text, Table[i].Answers), "socket %c level %d option %d: %s", *Socket, Table[i].Level,
                               atoi(Option), Text);
            }
        }
    }
}

#define OF_ADDRESS INFO_TYPE_ADDRESS_OBJECT
#define OF_CONNECTION INFO_TYPE_CONNECTION

/* Which request carries an option. An IPv6 socket has its own for the IPv6 side and the IPv4 ones once it takes both families */
static void CheckRequests(void)
{
    static const struct { UCHAR Socket; INT Level, Name; ULONG Value, Type, Id, Sent; } Rows[] =
    {
        { 0, SOL_SOCKET, SO_KEEPALIVE, 1, OF_CONNECTION, TCP_SET_PROBING, 1 },
        { 0, IPPROTO_TCP, TCP_NODELAY, 5, OF_CONNECTION, TCP_SOCKET_NODELAY, 1 },
        { 0, IPPROTO_TCP, TCP_KEEPCNT, 7, OF_CONNECTION, TCP_SET_PROBE_COUNT, 7 },
        { 1, IPPROTO_UDP, UDP_NOCHECKSUM, 1, OF_ADDRESS, AO_OPTION_XSUM, 0 },
        { 1, IPPROTO_UDP, UDP_NOCHECKSUM, 0, OF_ADDRESS, AO_OPTION_XSUM, 1 },
        { 1, IPPROTO_UDP, UDP_SEND_MSG_SIZE, 1200, OF_ADDRESS, AO_OPTION_UDP_SEND_MSG_SIZE, 1200 },
        { 2, IPPROTO_IP, IP_HDRINCL, 1, OF_ADDRESS, AO_OPTION_IP_HDRINCL, 1 },
        { 1, IPPROTO_IP, IP_TTL, 33, OF_ADDRESS, AO_OPTION_TTL, 33 },
        { 1, IPPROTO_IP, IP_TTL, MAXULONG, OF_ADDRESS, AO_OPTION_TTL, 255 },
        { 1, IPPROTO_IP, IP_MULTICAST_TTL, 9, OF_ADDRESS, AO_OPTION_MCASTTTL, 9 },
        { 1, IPPROTO_IP, IP_MULTICAST_LOOP, 0, OF_ADDRESS, AO_OPTION_MCASTLOOP, 0 },
        { 1, IPPROTO_IP, IP_DONTFRAGMENT, 1, OF_ADDRESS, AO_OPTION_IP_DONTFRAGMENT, 1 },
        { 1, IPPROTO_IP, IP_PKTINFO, 1, OF_ADDRESS, AO_OPTION_IP_PKTINFO, 1 },
        { 1, IPPROTO_IP, IP_RECVTTL, 1, OF_ADDRESS, AO_OPTION_IP_RECVTTL, 1 },
        { 1, IPPROTO_IP, IP_RECVTOS, 1, OF_ADDRESS, AO_OPTION_IP_RECVTOS, 1 },
        { 1, IPPROTO_IP, IP_RECVECN, 1, OF_ADDRESS, AO_OPTION_IP_RECVECN, 1 },
        { 1, IPPROTO_IP, IP_RECVDSTADDR, 1, OF_ADDRESS, AO_OPTION_IP_RECVDSTADDR, 1 },
        { 4, IPPROTO_IPV6, IPV6_DONTFRAG, 1, OF_ADDRESS, AO_OPTION_IP_DONTFRAGMENT, 1 },
        { 4, IPPROTO_IPV6, IPV6_PKTINFO, 1, OF_ADDRESS, AO_OPTION_IPV6_PKTINFO, 1 },
        { 4, IPPROTO_IPV6, IPV6_HOPLIMIT, 1, OF_ADDRESS, AO_OPTION_IPV6_RECVHOPLIMIT, 1 },
        { 4, IPPROTO_IPV6, IPV6_RECVTCLASS, 1, OF_ADDRESS, AO_OPTION_IPV6_RECVTCLASS, 1 },
        { 4, IPPROTO_IPV6, IPV6_RECVECN, 1, OF_ADDRESS, AO_OPTION_IPV6_RECVECN, 1 }
    };
    PVOID Context;
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        Context = Open(Sockets[Rows[i].Socket].Family, Sockets[Rows[i].Socket].Type, Sockets[Rows[i].Socket].Protocol);
        SentCount = 0;
        HOST_CHECK_MSG(Set(Context, Rows[i].Level, Rows[i].Name, Rows[i].Value) == NO_ERROR && !SentCount, "row %u", i);
        Bind(Context);
        HOST_CHECK_MSG(SentCount == 1 && WasSentValue(0, ADDRESS_HANDLE, Rows[i].Type, Rows[i].Id, Rows[i].Sent), "row %u", i);
        HOST_CHECK_MSG(SetBound(Context, NULL, Rows[i].Level, Rows[i].Name, Rows[i].Value) == NO_ERROR && SentCount == 2 &&
                       WasSentValue(1, ADDRESS_HANDLE, Rows[i].Type, Rows[i].Id, Rows[i].Sent), "row %u", i);
        Close(Context);
    }
}

/* Of the values set before bind only the last one goes out. One that the transport refuses does not show */
static void CheckQueue(void)
{
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    SentCount = 0;
    HOST_CHECK(!Set(Context, IPPROTO_IP, IP_TTL, 5) && !Set(Context, IPPROTO_IP, IP_PKTINFO, 1));
    HOST_CHECK(!Set(Context, IPPROTO_IP, IP_TTL, 6) && !Set(Context, IPPROTO_IP, IP_TTL, 7));
    Bind(Context);
    HOST_CHECK(SentCount == 2 && WasSentValue(0, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_TTL, 7) &&
               WasSentValue(1, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_IP_PKTINFO, 1));
    HOST_CHECK(Sent[0].Entity == CL_TL_ENTITY);
    Refuse = TRUE;
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_TTL, 8) == WSAEINVAL && Get(Context, IPPROTO_IP, IP_TTL) == 7);
    Refuse = FALSE;
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_TTL, 8) == NO_ERROR && Get(Context, IPPROTO_IP, IP_TTL) == 8);
    /* The transport takes no hop limit of zero, so it is not asked */
    SentCount = 0;
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_TTL, 0) == NO_ERROR && Get(Context, IPPROTO_IP, IP_TTL) == 0 && !SentCount);
    Close(Context);

    /* What nobody bound is freed with the socket */
    Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    HOST_CHECK(!Set(Context, IPPROTO_IP, IP_TTL, 5) && !Set(Context, IPPROTO_IP, IP_PKTINFO, 1));
    Close(Context);
}

static void CheckConnection(void)
{
    struct tcp_keepalive Values = { 0, 60 * 1000, 1000 };
    PVOID Context = Open(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    /* An accepted socket has a connection but never was bound */
    SentCount = 0;
    HOST_CHECK(SetBound(Context, CONNECTION_HANDLE, IPPROTO_TCP, TCP_NODELAY, 1) == NO_ERROR);
    HOST_CHECK(SentCount == 1 && WasSentValue(0, CONNECTION_HANDLE, OF_CONNECTION, TCP_SOCKET_NODELAY, 1));
    HOST_CHECK(SetBound(Context, CONNECTION_HANDLE, IPPROTO_TCP, TCP_KEEPALIVE, 60) == NO_ERROR);
    HOST_CHECK(WasSent(1, CONNECTION_HANDLE, OF_CONNECTION, TCP_SET_PROBE_TIMES, &Values, sizeof(Values)));
    HOST_CHECK(SetBound(Context, CONNECTION_HANDLE, SOL_SOCKET, SO_KEEPALIVE, 1) == NO_ERROR);
    HOST_CHECK(SetBound(Context, CONNECTION_HANDLE, IPPROTO_TCP, TCP_KEEPINTVL, 5) == NO_ERROR);
    Values.onoff = 1;
    Values.keepaliveinterval = 5000;
    HOST_CHECK(WasSent(3, CONNECTION_HANDLE, OF_CONNECTION, TCP_SET_PROBE_TIMES, &Values, sizeof(Values)));
    HOST_CHECK(Get(Context, IPPROTO_TCP, TCP_KEEPALIVE) == 60 && Get(Context, IPPROTO_TCP, TCP_KEEPINTVL) == 5);
    HOST_CHECK(Get(Context, IPPROTO_TCP, TCP_IS_MPTCP) == 0);
    Close(Context);
}

static void CheckFamilies(void)
{
    PVOID Context = Open(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);

    /* With IPv6 alone the options of both levels are the same ones, and the IPv4 level only reads them */
    HOST_CHECK(Set(Context, IPPROTO_IPV6, IPV6_UNICAST_HOPS, 11) == NO_ERROR && Get(Context, IPPROTO_IP, IP_TTL) == 11);
    HOST_CHECK(Set(Context, IPPROTO_IP, IP_TTL, 12) == WSAEINVAL);
    SentCount = 0;
    HOST_CHECK(Set(Context, IPPROTO_IPV6, IPV6_V6ONLY, 0) == NO_ERROR && Get(Context, IPPROTO_IPV6, IPV6_V6ONLY) == 0);
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_TTL) == 128 && Get(Context, IPPROTO_IPV6, IPV6_UNICAST_HOPS) == 11);
    HOST_CHECK(Set(Context, IPPROTO_IP, IP_TTL, 12) == NO_ERROR && Set(Context, IPPROTO_IP, IP_PKTINFO, 1) == NO_ERROR);
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_TTL) == 12 && Get(Context, IPPROTO_IPV6, IPV6_UNICAST_HOPS) == 11);
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_PKTINFO) == 1 && Get(Context, IPPROTO_IPV6, IPV6_PKTINFO) == 0);
    Bind(Context);
    HOST_CHECK(SentCount == 2 && WasSentValue(0, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_TTL, 12) &&
               WasSentValue(1, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_IP_PKTINFO, 1));
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IPV6, IPV6_V6ONLY, 0) == WSAEINVAL);
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IPV6, IPV6_V6ONLY, 1) == WSAEINVAL);
    Close(Context);

    Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    HOST_CHECK(Set(Context, IPPROTO_IPV6, IPV6_UNICAST_HOPS, 13) == NO_ERROR && Get(Context, IPPROTO_IP, IP_TTL) == 13);
    Close(Context);
}

static void CheckInterfaces(void)
{
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    SentCount = 0;
    Bind(Context);
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_MULTICAST_IF, NET4(192u, 0, 2, 1)) == NO_ERROR);
    HOST_CHECK(WasSentValue(0, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_MCASTIF, NET4(192u, 0, 2, 1)));
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_MULTICAST_IF) == NET4(192u, 0, 2, 1));
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_MULTICAST_IF, htonl(3)) == NO_ERROR);
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_MULTICAST_IF) == htonl(3));
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_MULTICAST_IF, htonl(77)) == WSAEINVAL);
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_MULTICAST_IF, NET4(192u, 0, 2, 9)) == WSAEADDRNOTAVAIL);
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_MULTICAST_IF) == htonl(3));
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_MULTICAST_IF, 0) == NO_ERROR && Get(Context, IPPROTO_IP, IP_MULTICAST_IF) == 0);

    /* The index for unicast is given in network order, or as an address, and read in the order of the host */
    SentCount = 0;
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_UNICAST_IF, htonl(3)) == NO_ERROR);
    HOST_CHECK(WasSentValue(0, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_IP_UCASTIF, htonl(3)));
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_UNICAST_IF) == 3);
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_UNICAST_IF, htonl(4)) == NO_ERROR);
    HOST_CHECK(WasSentValue(1, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_IP_UCASTIF, htonl(4)));
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_UNICAST_IF) == 4);
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_UNICAST_IF, NET4(127u, 0, 0, 1)) == NO_ERROR);
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_UNICAST_IF) == 1);
    HOST_CHECK(SetBound(Context, NULL, IPPROTO_IP, IP_UNICAST_IF, htonl(77)) == WSAEINVAL);
    HOST_CHECK(OpenHandles == 0);
    Close(Context);
}

static void CheckDiscovery(void)
{
    static const UCHAR Rules[] = { 1, 1, 2, 0, 3, 1, 0, 0 };
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Rules); i += 2)
    {
        HOST_CHECK(Set(Context, IPPROTO_IP, IP_MTU_DISCOVER, Rules[i]) == NO_ERROR);
        HOST_CHECK(Get(Context, IPPROTO_IP, IP_DONTFRAGMENT) == Rules[i + 1]);
    }
    HOST_CHECK(Set(Context, IPPROTO_IP, IP_DONTFRAGMENT, 1) == NO_ERROR);
    HOST_CHECK(Set(Context, IPPROTO_IP, IP_MTU_DISCOVER, 2) == WSAEINVAL && Get(Context, IPPROTO_IP, IP_DONTFRAGMENT) == 1);
    Close(Context);
}

/* Before bind a handle of the socket holds the group; the address takes it over */
static void CheckGroups(void)
{
    struct ipv6_mreq Group6 = { {{{ 0xff, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x42 }}}, 3 };
    struct ip_mreq Group = { { { { 0 } } }, { { { 0 } } } }, Other;
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    ForMembership = TRUE;
    Group.imr_multiaddr.s_addr = NET4(239u, 1, 2, 3);
    Other = Group;
    Other.imr_multiaddr.s_addr = NET4(239u, 1, 2, 4);
#define CHANGE(Name, Value) WSHSetSocketInformation(Context, 1, NULL, NULL, IPPROTO_IP, Name, (PCHAR)&(Value), sizeof(Value))
    HOST_CHECK(CHANGE(IP_ADD_MEMBERSHIP, Group) == NO_ERROR && CHANGE(IP_ADD_MEMBERSHIP, Other) == NO_ERROR);
    HOST_CHECK(OpenHandles == 1 && MembershipCount == 2 && Membership.Join && Membership.Family == AF_INET &&
               !memcmp(Membership.Group, &Other.imr_multiaddr, 4));
    HOST_CHECK(CHANGE(IP_DROP_MEMBERSHIP, Other) == NO_ERROR && MembershipCount == 3 && !Membership.Join);
    SentCount = 0;
    Bind(Context);
    HOST_CHECK(SentCount == 1 && WasSent(0, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_ADD_MCAST, &Group, sizeof(Group)));
    HOST_CHECK(OpenHandles == 0);
    HOST_CHECK(WSHSetSocketInformation(Context, 1, ADDRESS_HANDLE, NULL, IPPROTO_IP, IP_DROP_MEMBERSHIP, (PCHAR)&Group,
                                       sizeof(Group)) == NO_ERROR);
    HOST_CHECK(WasSent(1, ADDRESS_HANDLE, OF_ADDRESS, AO_OPTION_DEL_MCAST, &Group, sizeof(Group)) && MembershipCount == 3);
    Close(Context);

    Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Refuse = TRUE;
    HOST_CHECK(CHANGE(IP_ADD_MEMBERSHIP, Group) == WSAEINVAL);
    Refuse = FALSE;
    SentCount = 0;
    Bind(Context);
    HOST_CHECK(SentCount == 0 && OpenHandles == 0);
    Close(Context);

    Context = Open(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    HOST_CHECK(WSHSetSocketInformation(Context, 1, NULL, NULL, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, (PCHAR)&Group6,
                                       sizeof(Group6)) == NO_ERROR);
    HOST_CHECK(Membership.Family == AF_INET6 && Membership.Interface == 3 && !memcmp(Membership.Group, &Group6, 16));
    HOST_CHECK(CHANGE(IP_ADD_MEMBERSHIP, Group) == WSAEINVAL);
    Close(Context);
    HOST_CHECK(OpenHandles == 0);

    Context = Open(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    HOST_CHECK(CHANGE(IP_ADD_MEMBERSHIP, Group) == WSAEINVAL);
    Close(Context);
    ForMembership = FALSE;
}

/* A length below zero is told from one that is only too short. A failed read says that there is nothing */
static void CheckLimits(void)
{
    PVOID Context = Open(AF_INET, SOCK_DGRAM, IPPROTO_UDP), Six = Open(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    ULONG Value = 1;
    INT Length = 2;

    HOST_CHECK(WSHSetSocketInformation(Context, 1, NULL, NULL, IPPROTO_IP, IP_TTL, (PCHAR)&Value, -1) == WSAENOBUFS);
    HOST_CHECK(WSHGetSocketInformation(Context, 1, NULL, NULL, IPPROTO_IP, IP_PKTINFO, (PCHAR)&Value, &Length) == WSAEFAULT);
    HOST_CHECK(Length == 0);

    /* The smallest packet that every link has to carry is another one for each family */
    HOST_CHECK(Set(Context, IPPROTO_IP, 76, 575) == WSAEINVAL && Set(Context, IPPROTO_IP, 76, 576) == NO_ERROR);
    HOST_CHECK(Set(Six, IPPROTO_IPV6, 76, 1279) == WSAEINVAL && Set(Six, IPPROTO_IPV6, 76, 1280) == NO_ERROR);
    Close(Context);
    Close(Six);
}

int main(void)
{
    CheckTable();
    CheckRequests();
    CheckQueue();
    CheckConnection();
    CheckFamilies();
    CheckInterfaces();
    CheckDiscovery();
    CheckGroups();
    CheckLimits();
    return HOST_CHECK_DONE();
}
