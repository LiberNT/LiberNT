/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB engine finds the servers that announce themselves
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "base/services/smbc/discovery.c"
#include <hostcheck.h>

#define CHECK HOST_CHECK
#define PROBE_SOCKET 100
#define HTTP_SOCKET 7

#define ANSWER \
    "<e:Envelope xmlns:e=\"http://www.w3.org/2003/05/soap-envelope\" xmlns:w=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\"" \
    " xmlns:x=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\"><e:Header>" \
    "<w:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/ProbeMatches</w:Action><w:RelatesTo>%s</w:RelatesTo></e:Header>" \
    "<e:Body><x:ProbeMatches>" \
    "<x:ProbeMatch><w:EndpointReference><w:Address>urn:uuid:1</w:Address></w:EndpointReference>" \
    "<x:XAddrs>http://%s:5357/1</x:XAddrs><x:MetadataVersion>1</x:MetadataVersion></x:ProbeMatch>" \
    "<x:ProbeMatch><w:EndpointReference><w:Address>urn:uuid:2</w:Address></w:EndpointReference>" \
    "<x:XAddrs>http://%s:5357/2</x:XAddrs><x:MetadataVersion>1</x:MetadataVersion></x:ProbeMatch>" \
    "</x:ProbeMatches></e:Body></e:Envelope>"
#define DEVICE \
    "<e:Envelope xmlns:e=\"http://www.w3.org/2003/05/soap-envelope\" xmlns:w=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\"" \
    " xmlns:p=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\"><e:Header>" \
    "<w:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/GetResponse</w:Action><w:RelatesTo>%s</w:RelatesTo></e:Header>" \
    "<e:Body><p:ThisDevice><p:FriendlyName>Storage</p:FriendlyName></p:ThisDevice><p:Relationship><p:Host>" \
    "<p:Computer><p:Name>%s</p:Name><p:Domain>WORKGROUP</p:Domain></p:Computer></p:Host></p:Relationship></e:Body></e:Envelope>"

/* a device that keeps to itself where it is until it is asked for by name, as wsdd does */
#define ANSWER_HEADER \
    "<?xml version='1.0' encoding='utf-8'?><soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\"" \
    " xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" xmlns:wsd=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\"" \
    " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\"><soap:Header>" \
    "<wsa:To>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous</wsa:To>" \
    "<wsa:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/%sMatches</wsa:Action>" \
    "<wsa:RelatesTo>%s</wsa:RelatesTo></soap:Header><soap:Body>"
#define ONE_ANSWER ANSWER_HEADER \
    "<wsd:%sMatches><wsd:%sMatch><wsa:EndpointReference><wsa:Address>%s</wsa:Address></wsa:EndpointReference>" \
    "<wsd:Types>wsdp:Device pub:Computer</wsd:Types>%s%s%s<wsd:MetadataVersion>1</wsd:MetadataVersion>" \
    "</wsd:%sMatch></wsd:%sMatches></soap:Body></soap:Envelope>"

typedef struct _NETWORK_DEVICE {
    PCSTR Endpoint, Sender;
    int Family;
    BOOL AnyPrefix;    /* reads the type as XML says, and not as a text */
    PCSTR Announced;   /* the addresses in its answer to a Probe, NULL when it says none there */
    PCSTR Resolved;    /* and in the one to a Resolve, NULL when it does not answer that */
} NETWORK_DEVICE;

#define UUID_OF(Number) "00000000-0000-4000-8000-0000000000" Number
#define WSDD(Number) { "urn:uuid:" UUID_OF(Number), "192.0.2." Number, AF_INET, FALSE, NULL, \
                       "http://192.0.2." Number ":5357/" UUID_OF(Number) }

/* the network: what waits to be read, and a clock that only a wait moves */
static ULONGLONG Clock;
static int OpenSockets, Unreachable, Deaf;
static PCSTR Dead;    /* no computer of this network can be connected to */
static BOOL NoSend, NoSelect;
static ULONGLONG SendAt;     /* nothing goes out before */
/* the questions by their MessageID; everybody answers one once, when it was not among the first Lost ones */
static struct { char Id[SMBC_WSD_MESSAGE_ID_SIZE]; ULONG Times, Host; ULONGLONG At; } Heard[160];
static ULONG HeardCount, Lost;
static BOOL Prompt;          /* nothing else holds the search up */
static ULONGLONG AwakeAt;    /* nobody can be connected to before */
static char Logged[4096];
static struct { char Text[4096], Sender[64]; int Family; ULONGLONG At; SOCKET To; } Datagram[96];
/* the sockets of a search, each with the address it is bound to; the one that asks gets the answers */
static struct { int Family; ULONG Bound, Interface; BOOL Open; } Probing[16];
static ULONG ProbingCount;
static SOCKET Asking;
static BOOL NoBind;
static ULONG Late;    /* how long after a question its answer comes */
static ULONG FirstDatagram, LastDatagram;
static const NETWORK_DEVICE *Devices;
static ULONG DeviceCount, Resolves, Connects;
static BOOL Hostile;
/* each device answers a question once, by its MessageID, and only on its own network, as wsdd does */
static BOOL Apart;
static ULONG Source4;
static char Asked[64][SMBC_WSD_MESSAGE_ID_SIZE];
static ULONG AskedCount;
static char Request[8192], Response[8192];
static size_t ResponseLength, ResponseRead, Piece;
static BOOL Connecting, Mute, NoLength;

/* two addresses of one network card, and those that it has with IPv6 */
static const struct { PCSTR Own; ULONG Prefix, Interface; } Links[] =
{
    { "192.0.2.2", 24, 0 }, { "198.51.100.2", 25, 0 }, { "fe80::2", 64, 4 }, { "2001:db8:4::2", 64, 4 }, { "2001:db8:5::2", 128, 4 },
};

int HostInetPton(int Family, const char *Text, void *Address) __asm__("inet_pton");

static int AddressOf(PCSTR Text, SOCKADDR_STORAGE *Address)
{
    int Family = strchr(Text, ':') != NULL ? AF_INET6 : AF_INET;
    char Plain[64];

    memset(Address, 0, sizeof(*Address));
    snprintf(Plain, sizeof(Plain), "%.*s", (int)strcspn(Text, "%"), Text);
    Address->ss_family = Family;
    HOST_CHECK(HostInetPton(Family == AF_INET ? 2 : 10, Plain, Family == AF_INET ? (void *)&((struct sockaddr_in *)Address)->sin_addr
                                                                 : (void *)&((struct sockaddr_in6 *)Address)->sin6_addr) == 1);
    if (Family == AF_INET)
        return sizeof(struct sockaddr_in);
    if (strchr(Text, '%') != NULL)
        ((struct sockaddr_in6 *)Address)->sin6_scope_id = atoi(strchr(Text, '%') + 1);
    return sizeof(struct sockaddr_in6);
}

static void Connect(PSMBC_WSD_NETWORK Network)
{
    memset(Network, 0, sizeof(*Network));
    for (; Network->LinkCount < ARRAYSIZE(Links); Network->LinkCount++)
    {
        AddressOf(Links[Network->LinkCount].Own, &Network->Links[Network->LinkCount].Own);
        if (strchr(Links[Network->LinkCount].Own, ':') != NULL)
            ((struct sockaddr_in6 *)&Network->Links[Network->LinkCount].Own)->sin6_scope_id = Links[Network->LinkCount].Interface;
        Network->Links[Network->LinkCount].Prefix = Links[Network->LinkCount].Prefix;
    }
}

static void Arrive(int Family, PCSTR Sender, PCSTR Format, ...)
{
    va_list Arguments;

    HOST_CHECK(LastDatagram < ARRAYSIZE(Datagram));
    va_start(Arguments, Format);
    HOST_CHECK(vsnprintf(Datagram[LastDatagram].Text, sizeof(Datagram[0].Text), Format, Arguments) < (int)sizeof(Datagram[0].Text));
    va_end(Arguments);
    strcpy(Datagram[LastDatagram].Sender, Sender);
    Datagram[LastDatagram].At = Clock + Late;
    Datagram[LastDatagram].To = Asking;
    Datagram[LastDatagram++].Family = Family;
}

static SOCKET ReadySocket(void)
{
    if (FirstDatagram == LastDatagram || Datagram[FirstDatagram].At > Clock) return INVALID_SOCKET;
    return Datagram[FirstDatagram].To;
}

static BOOL CallOver;
static ULONGLONG OverAt;
BOOL SmbcCallOver(VOID) { return CallOver; }
VOID SmbcLog(const char *Format, ...)
{
    size_t Used = strlen(Logged);
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(Logged + Used, sizeof(Logged) - Used, Format, Arguments);
    va_end(Arguments);
}
ULONG WINAPI GetTickCount(VOID) { return (ULONG)Clock; }
ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }
int WSAAPI WSAGetLastError(VOID) { return WSAEWOULDBLOCK; }
int WSAAPI __WSAFDIsSet(SOCKET Socket, fd_set *Set)
{
    u_int i;

    for (i = 0; i < Set->fd_count; i++)
        if (Set->fd_array[i] == Socket) return TRUE;
    return FALSE;
}

int WSAAPI ioctlsocket(SOCKET Socket, LONG Command, u_long *Argument)
{
    UNREFERENCED_PARAMETER(Socket);
    UNREFERENCED_PARAMETER(Command);
    UNREFERENCED_PARAMETER(Argument);
    return 0;
}

int WSAAPI setsockopt(SOCKET Socket, int Level, int Name, const char *Value, int Length)
{
    UNREFERENCED_PARAMETER(Length);
    if (Level == IPPROTO_IP && Name == IP_MULTICAST_IF)
        Probing[Socket - PROBE_SOCKET].Interface = ntohl(((const struct in_addr *)Value)->s_addr);
    return 0;
}

int WSAAPI bind(SOCKET Socket, const struct sockaddr *Address, int Length)
{
    const struct sockaddr_in *Own = (const struct sockaddr_in *)Address;

    HOST_CHECK(Length == sizeof(*Own) && Own->sin_family == AF_INET && Own->sin_port == 0);
    HOST_CHECK(Probing[Socket - PROBE_SOCKET].Family == AF_INET && Probing[Socket - PROBE_SOCKET].Open);
    if (NoBind) return SOCKET_ERROR;
    Probing[Socket - PROBE_SOCKET].Bound = ntohl(Own->sin_addr.s_addr);
    return 0;
}

int WSAAPI getsockopt(SOCKET Socket, int Level, int Name, char *Value, int *Length)
{
    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(Name);
    HOST_CHECK(Socket == HTTP_SOCKET);
    memset(Value, 0, *Length);
    return 0;
}

RPC_STATUS WINAPI UuidCreate(UUID *Uuid)
{
    static BYTE Next;

    memset(Uuid, ++Next, sizeof(*Uuid));
    return RPC_S_OK;
}

SOCKET WSAAPI socket(int Family, int Type, int Protocol)
{
    UNREFERENCED_PARAMETER(Protocol);
    OpenSockets++;
    if (Type != SOCK_DGRAM) return HTTP_SOCKET;
    if (OpenSockets == 1) ProbingCount = HeardCount = 0;
    HOST_CHECK(ProbingCount < ARRAYSIZE(Probing));
    memset(&Probing[ProbingCount], 0, sizeof(Probing[0]));
    Probing[ProbingCount].Family = Family;
    Probing[ProbingCount].Open = TRUE;
    return PROBE_SOCKET + ProbingCount++;
}

int WSAAPI closesocket(SOCKET Socket)
{
    if (Socket != HTTP_SOCKET)
    {
        HOST_CHECK(Probing[Socket - PROBE_SOCKET].Open);
        Probing[Socket - PROBE_SOCKET].Open = FALSE;
    }
    OpenSockets--;
    return 0;
}

INT WSAAPI getaddrinfo(PCSTR Name, PCSTR Service, const ADDRINFOA *Hints, PADDRINFOA *Result)
{
    static SOCKADDR_IN Address;
    static ADDRINFOA Info;

    UNREFERENCED_PARAMETER(Service);
    UNREFERENCED_PARAMETER(Hints);
    for (Unreachable = 0; Unreachable < (int)FirstDatagram && strcmp(Name, Datagram[Unreachable].Sender) != 0; Unreachable++)
        ;
    Unreachable = Unreachable == (int)FirstDatagram || (Dead != NULL && strncmp(Name, Dead, strlen(Dead)) == 0);
    Info.ai_family = AF_INET;
    Info.ai_socktype = SOCK_STREAM;
    Info.ai_addr = (struct sockaddr *)&Address;
    Info.ai_addrlen = sizeof(Address);
    *Result = &Info;
    return 0;
}

INT WSAAPI getnameinfo(const SOCKADDR *Address, socklen_t Length, PCHAR Host, DWORD HostSize, PCHAR Service, DWORD ServiceSize, INT Flags)
{
    HOST_CHECK(Flags == NI_NUMERICHOST && Service == NULL);
    return snprintf(Host, HostSize, "%s", Datagram[((const struct sockaddr_in *)Address)->sin_port].Sender) >= (int)HostSize;
}

VOID WSAAPI freeaddrinfo(PADDRINFOA Info) { UNREFERENCED_PARAMETER(Info); }

int WSAAPI connect(SOCKET Socket, const struct sockaddr *Address, int Length)
{
    UNREFERENCED_PARAMETER(Address);
    UNREFERENCED_PARAMETER(Length);
    HOST_CHECK(Socket == HTTP_SOCKET);
    Connecting = TRUE;
    Connects++;
    Request[0] = 0;
    return SOCKET_ERROR;
}

int WSAAPI select(int Count, fd_set *Read, fd_set *Write, fd_set *Except, const struct timeval *Timeout)
{
    BOOL Ready;

    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Except);
    if (NoSelect && Write == NULL && Read->fd_array[0] != HTTP_SOCKET) return SOCKET_ERROR;
    if (Write != NULL)
        Ready = !Unreachable && !Deaf && Clock >= AwakeAt;
    else if (Read->fd_array[0] != HTTP_SOCKET)
    {
        Ready = ReadySocket() != INVALID_SOCKET;
        HOST_CHECK(!Ready || FD_ISSET(ReadySocket(), Read));
        Read->fd_count = Ready;
        Read->fd_array[0] = ReadySocket();
    }
    else
        Ready = !Mute;
    if (!Ready)
        Clock += Timeout->tv_sec * 1000 + Timeout->tv_usec / 1000;
    if (OverAt != 0 && Clock >= OverAt)
        CallOver = TRUE;
    return Ready;
}

static void MessageIdOf(const char *Envelope, char *Id)
{
    const char *Start = strstr(Envelope, "urn:uuid:");

    HOST_CHECK(Start != NULL);
    memcpy(Id, Start, SMBC_WSD_MESSAGE_ID_SIZE - 1);
    Id[SMBC_WSD_MESSAGE_ID_SIZE - 1] = 0;
}

static ULONG Probes;

/* how often this one was sent. A question goes out again after 50 to 250 ms and then after twice that, up to 500 ms */
static ULONG Hear(PCSTR Id, ULONG Host)
{
    ULONG i, Late;

    for (i = 0; i < HeardCount && strcmp(Heard[i].Id, Id) != 0; i++)
        ;
    if (i == HeardCount)
    {
        HOST_CHECK(HeardCount < ARRAYSIZE(Heard));
        strcpy(Heard[HeardCount].Id, Id);
        Heard[HeardCount].Times = 0;
        Heard[HeardCount++].Host = Host;
    }
    else
    {
        Late = (ULONG)(Clock - Heard[i].At);
        HOST_CHECK_MSG(Late >= 50 * Heard[i].Times && (!Prompt || Late <= 250 * Heard[i].Times + SMBC_WSD_SLICE_MS),
                       "sent again after %u ms", Late);
    }
    Heard[i].At = Clock;
    return ++Heard[i].Times;
}

static void TypeOf(const char *Envelope, char Type[64])
{
    const char *Start = strstr(Envelope, "Types>");

    HOST_CHECK(Start != NULL);
    snprintf(Type, 64, "%.*s", (int)strcspn(Start + 6, "<"), Start + 6);
}

static void AnswerFrom(const NETWORK_DEVICE *Device, PCSTR Kind, PCSTR Id, PCSTR Addresses)
{
    Arrive(Device->Family, Device->Sender, ONE_ANSWER, Kind, Id, Kind, Kind, Device->Endpoint, Addresses != NULL ? "<wsd:XAddrs>" : "",
           Addresses != NULL ? Addresses : "", Addresses != NULL ? "</wsd:XAddrs>" : "", Kind, Kind);
}

/* none of these says where the device is */
static void AnswerBadly(const NETWORK_DEVICE *Device, PCSTR Id)
{
    static const char Wrong[] = "http://192.0.2.66:5357/66";
    NETWORK_DEVICE Other = *Device;
    char Long[2100];

    AnswerFrom(Device, "Resolve", "urn:uuid:00000000-0000-0000-0000-000000000001", Wrong);
    AnswerFrom(Device, "Probe", Id, Wrong);
    AnswerFrom(Device, "Resolve", Id, NULL);
    AnswerFrom(Device, "Resolve", Id, "");
    AnswerFrom(Device, "Resolve", Id, "https://192.0.2.66/66 ftp://192.0.2.66/66");
    memset(Long, 'x', sizeof(Long));
    memcpy(Long, Wrong, strlen(Wrong));
    Long[sizeof(Long) - 1] = 0;
    AnswerFrom(Device, "Resolve", Id, Long);
    Other.Endpoint = "urn:uuid:" UUID_OF("66");
    AnswerFrom(&Other, "Resolve", Id, Wrong);
    Other = *Device;
    Other.Sender = "192.0.2.66";
    AnswerFrom(&Other, "Resolve", Id, Wrong);
    Arrive(Device->Family, Device->Sender, ANSWER_HEADER "<wsd:ResolveMatches/></soap:Body></soap:Envelope>", "Resolve", Id);
    AnswerFrom(Device, "Resolve", Id, Wrong);
    Datagram[LastDatagram - 1].Text[strlen(Datagram[LastDatagram - 1].Text) - 9] = 0;
}

static void AskDevices(const char *Message, PCSTR Id, int Family)
{
    static char ProbeId[SMBC_WSD_MESSAGE_ID_SIZE];
    BOOL Resolve = strstr(Message, "/discovery/Resolve<") != NULL;
    char Type[64], Named[128];
    SOCKADDR_STORAGE Address;
    ULONG i;

    if (Apart)
    {
        for (i = 0; i < AskedCount; i++)
            if (strcmp(Asked[i], Id) == 0) return;
        HOST_CHECK(AskedCount < ARRAYSIZE(Asked));
        strcpy(Asked[AskedCount++], Id);
    }
    if (Resolve)
    {
        Resolves++;
        HOST_CHECK(strcmp(Id, ProbeId) != 0);
    }
    else
    {
        strcpy(ProbeId, Id);
        TypeOf(Message, Type);
    }
    for (i = 0; i < DeviceCount; i++)
    {
        if (Devices[i].Family != Family) continue;
        AddressOf(Devices[i].Sender, &Address);
        if (Apart && Family == AF_INET && (ntohl(((struct sockaddr_in *)&Address)->sin_addr.s_addr) ^ Source4) >> 8 != 0) continue;
        if (!Resolve)
        {
            if (strcmp(Type, "wsdp:Device") == 0 || (Devices[i].AnyPrefix && strstr(Type, ":Device") != NULL))
                AnswerFrom(&Devices[i], "Probe", Id, Devices[i].Announced);
            continue;
        }
        snprintf(Named, sizeof(Named), "<a:Address>%s</a:Address>", Devices[i].Endpoint);
        if (strstr(Message, Named) == NULL) continue;
        if (Hostile) AnswerBadly(&Devices[i], Id);
        if (Devices[i].Resolved != NULL) AnswerFrom(&Devices[i], "Resolve", Id, Devices[i].Resolved);
    }
}

int WSAAPI sendto(SOCKET Socket, const char *Buffer, int Length, int Flags, const struct sockaddr *To, int ToLength)
{
    char Probe[SMBC_WSD_ENVELOPE_SIZE + 1], Id[SMBC_WSD_MESSAGE_ID_SIZE];

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(ToLength);
    HOST_CHECK(Socket - PROBE_SOCKET < ProbingCount && Probing[Socket - PROBE_SOCKET].Family == To->sa_family);
    Asking = Socket;
    /* the interface does not choose among its own addresses: that is always the first one */
    Source4 = Probing[Socket - PROBE_SOCKET].Bound != 0 ? Probing[Socket - PROBE_SOCKET].Bound : 0xC0000202;
    HOST_CHECK(Probing[Socket - PROBE_SOCKET].Bound == 0 || Probing[Socket - PROBE_SOCKET].Bound == Probing[Socket - PROBE_SOCKET].Interface);
    HOST_CHECK(((const struct sockaddr_in *)To)->sin_port == htons(SMBC_WSD_PORT_WIRE));
    if ((NoSend && To->sa_family == AF_INET6) || Clock < SendAt) return SOCKET_ERROR;
    memcpy(Probe, Buffer, Length);
    Probe[Length] = 0;
    MessageIdOf(Probe, Id);
    if (Hear(Id, To->sa_family == AF_INET ? ((const struct sockaddr_in *)To)->sin_addr.s_addr : 0) != Lost + 1) return Length;
    if (Devices != NULL)
    {
        AskDevices(Probe, Id, To->sa_family);
        return Length;
    }
    FirstDatagram = LastDatagram = 0;
    Probes++;
    if (Mute) return Length;
    Arrive(AF_INET, "192.0.2.7", ANSWER, "urn:uuid:00000000-0000-0000-0000-000000000001", "other", "nas-other");
    /* one names this computer, and the other a name that is somebody else */
    Arrive(AF_INET, "192.0.2.7", ANSWER, Id, "127.0.0.1", "nas-two");
    return Length;
}

int WSAAPI recvfrom(SOCKET Socket, char *Buffer, int Length, int Flags, struct sockaddr *From, int *FromLength)
{
    const char *Text = Datagram[FirstDatagram].Text;

    UNREFERENCED_PARAMETER(Flags);
    if (From != NULL)
    {
        HOST_CHECK(*FromLength >= (int)sizeof(SOCKADDR_STORAGE));
        *FromLength = AddressOf(Datagram[FirstDatagram].Sender, (SOCKADDR_STORAGE *)From);
        HOST_CHECK(From->sa_family == Datagram[FirstDatagram].Family);
        ((struct sockaddr_in *)From)->sin_port = (USHORT)FirstDatagram;
    }
    HOST_CHECK(Socket == ReadySocket());
    HOST_CHECK((int)strlen(Text) <= Length);
    FirstDatagram++;
    memcpy(Buffer, Text, strlen(Text));
    return (int)strlen(Text);
}

int WSAAPI send(SOCKET Socket, const char *Buffer, int Length, int Flags)
{
    int Sent = min(Length, (int)Piece);
    char Id[SMBC_WSD_MESSAGE_ID_SIZE], Body[4096];
    const char *Name, *Path;
    char Own[16];

    UNREFERENCED_PARAMETER(Flags);
    HOST_CHECK(Socket == HTTP_SOCKET);
    strncat(Request, Buffer, Sent);
    if (Sent != Length)
        return Sent;
    Name = strstr(Request, "/1 HTTP") != NULL ? "NAS-ONE" : "NAS-TWO";
    Path = strstr(Request, " HTTP");
    if (Path - Request > 36)
    {
        snprintf(Own, sizeof(Own), "WSDD-%.2s", Path - 2);
        Name = Own;
    }
    MessageIdOf(Request, Id);
    snprintf(Body, sizeof(Body), DEVICE, Id, Name);
    ResponseRead = 0;
    if (strstr(Request, "<a:To>urn:uuid:") == NULL)
    {
        ResponseLength = snprintf(Response, sizeof(Response), "HTTP/1.1 500 \r\nContent-Length: 0\r\n\r\n");
        return Sent;
    }
    if (NoLength)
        ResponseLength = snprintf(Response, sizeof(Response), "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n%s", Body);
    else
        ResponseLength = snprintf(Response, sizeof(Response), "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s", strlen(Body), Body);
    return Sent;
}

int WSAAPI recv(SOCKET Socket, char *Buffer, int Length, int Flags)
{
    int Received = (int)min(min((size_t)Length, Piece), ResponseLength - ResponseRead);

    UNREFERENCED_PARAMETER(Flags);
    HOST_CHECK(Socket == HTTP_SOCKET);
    memcpy(Buffer, Response + ResponseRead, Received);
    ResponseRead += Received;
    return Received;
}
#define EXAMPLE_ID "urn:uuid:0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f9"

/* the ProbeMatches of the spec's shape: two devices, the client's own prefixes */
static const char ExampleProbeMatches[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
    "<s:Envelope xmlns:s=\"http://www.w3.org/2003/05/soap-envelope\""
    " xmlns:a=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\""
    " xmlns:d=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\""
    " xmlns:dp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\">"
    "<s:Header><a:Action>http://schemas.xmlsoap.org/ws/2005/04/discovery/ProbeMatches</a:Action>"
    "<a:RelatesTo>" EXAMPLE_ID "</a:RelatesTo>"
    "<a:To>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous</a:To></s:Header>"
    "<s:Body><d:ProbeMatches>"
    "<d:ProbeMatch><a:EndpointReference><a:Address>urn:uuid:f0e1d2c3-b4a5-9678-8901-23456789abcd</a:Address>"
    "</a:EndpointReference><d:Types>dp:Device</d:Types>"
    "<d:XAddrs>http://host-one:5357/f0e1d2c3-b4a5-9678-8901-23456789abcd</d:XAddrs>"
    "<d:MetadataVersion>1</d:MetadataVersion></d:ProbeMatch>"
    "<d:ProbeMatch><a:EndpointReference><a:Address>urn:uuid:01234567-89ab-cdef-0123-456789abcdef</a:Address>"
    "</a:EndpointReference><d:Types>dp:Device</d:Types>"
    "<d:XAddrs>http://host-two/01234567-89ab-cdef-0123-456789abcdef</d:XAddrs>"
    "<d:MetadataVersion>7</d:MetadataVersion></d:ProbeMatch>"
    "</d:ProbeMatches></s:Body></s:Envelope>";

/* the GetResponse of the spec's shape, a Windows computer's publication with the newer
 * prefixes (wsa10:, wsc:), the computer as wsc:Computer of a child wsc:Name, an entity in
 * the friendly name */
static const char ExampleGetResponse[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
    "<s12:Envelope xmlns:s12=\"http://www.w3.org/2003/05/soap-envelope\""
    " xmlns:wsa10=\"http://www.w3.org/2005/08/addressing\""
    " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\""
    " xmlns:wsc=\"http://schemas.microsoft.com/windows/2006/08/wsdapi/device\""
    " xmlns:wsx=\"http://schemas.xmlsoap.org/ws/2004/09/mex\">"
    "<s12:Header><wsa10:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/GetResponse</wsa10:Action>"
    "<wsa10:RelatesTo>" EXAMPLE_ID "</wsa10:RelatesTo></s12:Header>"
    "<s12:Body><wsx:Metadata>"
    "<wsdp:ThisDevice><wsdp:FriendlyName>Ben &amp; Jerry&#39;s NAS</wsdp:FriendlyName></wsdp:ThisDevice>"
    "<wsdp:Relationship Type=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/host\">"
    "<wsdp:Host><wsa10:EndpointReference><wsa10:Address>urn:uuid:f0e1d2c3-b4a5-9678-8901-23456789abcd</wsa10:Address>"
    "</wsa10:EndpointReference><wsdp:Types>pub:Computer</wsdp:Types>"
    "<wsc:Computer><wsc:Name>NAS-BOX</wsc:Name><wsc:Domain>WORKGROUP</wsc:Domain></wsc:Computer>"
    "</wsdp:Host><wsdp:Hosted><wsa10:EndpointReference><wsa10:Address>urn:uuid:1</wsa10:Address>"
    "</wsa10:EndpointReference></wsdp:Hosted>"
    "</wsdp:Relationship></wsx:Metadata></s12:Body></s12:Envelope>";

/* what a Windows 11 computer answers to the Get when its own address is in it */
#define WINDOWS_RESPONSE(Computer) COMPUTER_RESPONSE("", Computer)
#define COMPUTER_RESPONSE(Attributes, Computer) \
    "<?xml version=\"1.0\" encoding=\"utf-8\"?><soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\"" \
    " xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" xmlns:wsx=\"http://schemas.xmlsoap.org/ws/2004/09/mex\"" \
    " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\" xmlns:pub=\"http://schemas.microsoft.com/windows/pub/2005/07\">" \
    "<soap:Header><wsa:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/GetResponse</wsa:Action>" \
    "<wsa:RelatesTo>" EXAMPLE_ID "</wsa:RelatesTo></soap:Header><soap:Body><wsx:Metadata>" \
    "<wsx:MetadataSection Dialect=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/ThisDevice\"><wsdp:ThisDevice>" \
    "<wsdp:FriendlyName>Microsoft Publication Service Device Host</wsdp:FriendlyName></wsdp:ThisDevice></wsx:MetadataSection>" \
    "<wsx:MetadataSection Dialect=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/Relationship\">" \
    "<wsdp:Relationship Type=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/host\"><wsdp:Host><wsdp:Types>pub:Computer</wsdp:Types>" \
    "<pub:Computer" Attributes ">" Computer "</pub:Computer></wsdp:Host></wsdp:Relationship></wsx:MetadataSection></wsx:Metadata></soap:Body></soap:Envelope>"

static void
TestWindowsNames(void)
{
    static const struct { const char *Reply, *Computer, *Domain; } Cases[] =
    {
        { WINDOWS_RESPONSE("OFFICE-PC/Workgroup:WORKGROUP"), "OFFICE-PC", "WORKGROUP" },
        { WINDOWS_RESPONSE("OFFICE-PC\\Domain:EXAMPLE"), "OFFICE-PC", "EXAMPLE" },
        { WINDOWS_RESPONSE("OFFICE-PC/Domain:EXAMPLE"), "OFFICE-PC", "EXAMPLE" },
        { WINDOWS_RESPONSE("OFFICE-PC/Workgroup:"), "OFFICE-PC", "" },
        { WINDOWS_RESPONSE("OFFICE-PC\\NotJoined"), "OFFICE-PC", "" },
        { WINDOWS_RESPONSE("OFFICE-PC"), "OFFICE-PC", "" },
        { WINDOWS_RESPONSE("<pub:Name>NAS</pub:Name><pub:Domain>EXAMPLE</pub:Domain>"), "NAS", "EXAMPLE" },
        { WINDOWS_RESPONSE("<pub:Name Domain=\"EXAMPLE\">NAS</pub:Name>"), "NAS", "EXAMPLE" },
        { COMPUTER_RESPONSE(" Domain=\"EXAMPLE\"", "<pub:Name>NAS</pub:Name>"), "NAS", "EXAMPLE" },
        { COMPUTER_RESPONSE(" NameDomain=\"EXAMPLE\"", "<pub:Name>NAS</pub:Name>"), "NAS", "EXAMPLE" },
        { COMPUTER_RESPONSE(" Domain=\"EXAMPLE\"", "NAS"), "NAS", "EXAMPLE" },
    };
    SMBC_WSD_DEVICE Device;
    size_t i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        CHECK(SmbcWsdParseGetResponse(Cases[i].Reply, strlen(Cases[i].Reply), EXAMPLE_ID, &Device) == 0);
        CHECK(strcmp(Device.Computer, Cases[i].Computer) == 0);
        CHECK(strcmp(Device.Domain, Cases[i].Domain) == 0);
    }
}

static void
TestProbeRecord(void)
{
    SMBC_WSD_PROBE Probe;
    SMBC_WSD_MATCH *Match;
    char Envelope[SMBC_WSD_ENVELOPE_SIZE], MessageId[SMBC_WSD_MESSAGE_ID_SIZE], Action[256];
    unsigned char Uuid[16];
    size_t Len = strlen(ExampleProbeMatches);
    int Length;

    memset(Uuid, 0x5a, sizeof(Uuid));
    SmbcWsdMessageId(Uuid, MessageId);
    CHECK(strlen(MessageId) == SMBC_WSD_MESSAGE_ID_SIZE - 1 && strncmp(MessageId, "urn:uuid:", 9) == 0);
    Length = SmbcWsdBuildProbe(Envelope, sizeof(Envelope), MessageId);
    CHECK(Length > 0 && strstr(Envelope, "/discovery/Probe</") != NULL && strstr(Envelope, MessageId) != NULL);
    CHECK(SmbcWsdAction(Envelope, (size_t)Length, Action, sizeof(Action)) == 5 &&
          strcmp(Action, "Probe") == 0);
    CHECK(SmbcWsdBuildProbe(Envelope, 64, MessageId) == -1);        /* does not fit */
    Length = SmbcWsdBuildGet(Envelope, sizeof(Envelope), MessageId, "urn:uuid:f0e1d2c3-b4a5-9678-8901-23456789abcd");
    CHECK(Length > 0 && strstr(Envelope, "/transfer/Get</") != NULL && strstr(Envelope, "<a:To>urn:uuid:f0e1d2c3-b4a5-9678-8901-23456789abcd</a:To>") != NULL);
    /* the body of a Get is empty (WS-Transfer 3.1): Windows 11 answers any other one with an empty 202, and one without
     * a reply address with an error */
    CHECK(Length > 0 && (strstr(Envelope, "<s:Body/>") != NULL || strstr(Envelope, "<s:Body></s:Body>") != NULL));
    CHECK(Length > 0 && strstr(Envelope, "<a:ReplyTo><a:Address>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous<") != NULL);

    Length = SmbcWsdBuildResolve(Envelope, sizeof(Envelope), MessageId, "urn:uuid:f0e1d2c3-b4a5-9678-8901-23456789abcd");
    CHECK(Length > 0 && (size_t)Length == strlen(Envelope) && strstr(Envelope, "/discovery/Resolve</") != NULL);
    CHECK(strstr(Envelope, "<d:Resolve><a:EndpointReference><a:Address>urn:uuid:f0e1d2c3-b4a5-9678-8901-23456789abcd</a:Address>") != NULL);
    memset(Action, 'x', SMBC_WSD_ENDPOINT_SIZE - 1);
    Action[SMBC_WSD_ENDPOINT_SIZE - 1] = 0;
    CHECK(SmbcWsdBuildResolve(Envelope, sizeof(Envelope), MessageId, Action) > 0);
    CHECK(SmbcWsdBuildGet(Envelope, sizeof(Envelope), MessageId, Action) > 0);
    CHECK(SmbcWsdBuildResolve(Envelope, 64, MessageId, Action) == -1);

    /* an answer to another probe joins nothing; a cut document is refused */
    SmbcWsdProbeStart(&Probe, "urn:uuid:00000000-0000-0000-0000-000000000001");
    CHECK(SmbcWsdProbeFeed(&Probe, "192.0.2.7", ExampleProbeMatches, Len) == 0 && Probe.Count == 0);
    CHECK(SmbcWsdProbeFeed(&Probe, "192.0.2.7", ExampleProbeMatches, Len / 2) == -1);
    /* ours: both devices, once each; the same datagram again adds nothing */
    SmbcWsdProbeStart(&Probe, EXAMPLE_ID);
    CHECK(Probe.State == SMBC_WSD_PROBING);
    CHECK(SmbcWsdProbeFeed(&Probe, "192.0.2.7", ExampleProbeMatches, Len) == 1 && Probe.Count == 2);
    CHECK(SmbcWsdProbeFeed(&Probe, "192.0.2.7", ExampleProbeMatches, Len) == 0 && Probe.Count == 2);
    SmbcWsdProbeEnd(&Probe);
    CHECK(Probe.State == SMBC_WSD_RESOLVING);
    CHECK(SmbcWsdProbeNext(&Probe, &Match) == 1 &&
          strcmp(Match->XAddrs, "http://host-one:5357/f0e1d2c3-b4a5-9678-8901-23456789abcd") == 0 &&
          Match->MetadataVersion == 1);
    CHECK(SmbcWsdProbeNext(&Probe, &Match) == 1 &&
          strcmp(Match->Endpoint, "urn:uuid:01234567-89ab-cdef-0123-456789abcdef") == 0 && Match->MetadataVersion == 7);
    CHECK(SmbcWsdProbeNext(&Probe, &Match) == 0 && Probe.State == SMBC_WSD_DONE);
    /* a cycle with no answer is over at once */
    SmbcWsdProbeStart(&Probe, EXAMPLE_ID);
    SmbcWsdProbeEnd(&Probe);
    CHECK(Probe.State == SMBC_WSD_DONE && SmbcWsdProbeNext(&Probe, &Match) == 0);
}

static void
TestGetResponse(void)
{
    SMBC_WSD_DEVICE Device;
    size_t Len = strlen(ExampleGetResponse);

    CHECK(SmbcWsdParseGetResponse(ExampleGetResponse, Len, "urn:uuid:other", &Device) == 1);
    CHECK(SmbcWsdParseGetResponse(ExampleGetResponse, Len, EXAMPLE_ID, &Device) == 0);
    CHECK(strcmp(Device.FriendlyName, "Ben & Jerry's NAS") == 0);
    CHECK(strcmp(Device.Computer, "NAS-BOX") == 0 && strcmp(Device.Domain, "WORKGROUP") == 0);
}

static void
TestHttp(void)
{
    char Reply[4096], Request[4096], Path[64], Host[64];
    const char *Body = ExampleGetResponse;
    size_t BodyStart = 0, BodyLength = 0, Needed = 0, i;
    unsigned short Port;
    int n;

    n = snprintf(Reply, sizeof(Reply), "HTTP/1.1 200 OK\r\nContent-Type: application/soap+xml\r\n"
                 "Content-Length: %zu\r\nConnection: close\r\n\r\n%s", strlen(Body), Body);
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, FALSE, &BodyStart, &BodyLength, &Needed) == 200);
    CHECK(BodyLength == strlen(Body) && memcmp(Reply + BodyStart, Body, BodyLength) == 0);
    /* every prefix of the reply: more needed or malformed, never a body it does not have */
    for (i = 0; i < (size_t)n; i++)
        CHECK(SmbcWsdParseHttpReply(Reply, i, FALSE, &BodyStart, &BodyLength, &Needed) <= 0);
    n = snprintf(Reply, sizeof(Reply), "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n%x\r\n", 10);
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, FALSE, &BodyStart, &BodyLength, &Needed) == -1);
    CHECK(SmbcWsdParseHttpReply("garbage\r\n\r\n", 11, FALSE, &BodyStart, &BodyLength, &Needed) == -1);
    n = snprintf(Reply, sizeof(Reply), "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, FALSE, &BodyStart, &BodyLength, &Needed) == 404);
    /* without its length a reply is whole when the server closes, and not before */
    n = snprintf(Reply, sizeof(Reply), "HTTP/1.0 200 OK\r\nConnection: close\r\n\r\n%s", Body);
    for (i = 0; i <= (size_t)n; i++)
        CHECK(SmbcWsdParseHttpReply(Reply, i, FALSE, &BodyStart, &BodyLength, &Needed) <= 0);
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, TRUE, &BodyStart, &BodyLength, &Needed) == 200);
    CHECK(BodyLength == strlen(Body) && memcmp(Reply + BodyStart, Body, BodyLength) == 0);
    /* and one that says its length is not when the server closes too early */
    n = snprintf(Reply, sizeof(Reply), "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s", strlen(Body) + 1, Body);
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, TRUE, &BodyStart, &BodyLength, &Needed) == 0);
    /* the request */
    n = SmbcWsdBuildHttpPost(Request, sizeof(Request), "host-one:5357", "/id-1", Body);
    CHECK(n > 0 && strncmp(Request, "POST /id-1 HTTP/1.1\r\n", 21) == 0);
    CHECK(strstr(Request, "\r\nHost: host-one:5357\r\n") != NULL && strstr(Request, "\r\nContent-Length: ") != NULL);
    CHECK((size_t)n == strlen(Request) && strcmp(Request + strlen(Request) - strlen(Body), Body) == 0);
    /* transport addresses */
    CHECK(SmbcWsdSplitXAddr("http://host-one/id", Host, sizeof(Host), &Port, Path, sizeof(Path)) == 0 &&
          strcmp(Host, "host-one") == 0 && Port == 5357 && strcmp(Path, "/id") == 0);
    CHECK(SmbcWsdSplitXAddr("http://host-one:8080", Host, sizeof(Host), &Port, Path, sizeof(Path)) == 0 &&
          Port == 8080 && strcmp(Path, "/") == 0);
    CHECK(SmbcWsdSplitXAddr("http://[::1]:5357/x", Host, sizeof(Host), &Port, Path, sizeof(Path)) == 0 &&
          strcmp(Host, "::1") == 0 && Port == 5357);
    CHECK(SmbcWsdSplitXAddr("https://host-one/", Host, sizeof(Host), &Port, Path, sizeof(Path)) == -1);
    CHECK(SmbcWsdSplitXAddr("http://", Host, sizeof(Host), &Port, Path, sizeof(Path)) == -1);
    CHECK(SmbcWsdSplitXAddr("http://host-one:99999/", Host, sizeof(Host), &Port, Path, sizeof(Path)) == -1);
}

/* every prefix of both documents through both parsers and the logger: refused or short, never
 * past the end (the sanitizer proves the second part) */
static void
TestEveryPrefix(void)
{
    SMBC_WSD_PROBE Probe;
    SMBC_WSD_DEVICE Device;
    size_t i, Len = strlen(ExampleProbeMatches);
    size_t ActionEnd = (size_t)(strstr(ExampleProbeMatches, "Action>") - ExampleProbeMatches) + 7;
    int Fed;

    for (i = 0; i <= Len; i++)
    {
        SmbcWsdProbeStart(&Probe, EXAMPLE_ID);
        Fed = SmbcWsdProbeFeed(&Probe, "192.0.2.7", ExampleProbeMatches, i);
        CHECK(Fed == -1 || Fed == 0 || (Fed == 1 && i == Len));
        SmbcWsdLogNamespaces(ExampleProbeMatches, i);
        /* the Action is read from the header alone: it is known once its tag has closed */
        CHECK(SmbcWsdAction(ExampleProbeMatches, i, (char[256]){0}, 256) <= 0 || i > ActionEnd);
    }
    Len = strlen(ExampleGetResponse);
    for (i = 0; i <= Len; i++)
    {
        int Read = SmbcWsdParseGetResponse(ExampleGetResponse, i, EXAMPLE_ID, &Device);

        CHECK(Read == -1 || Read == 0 || (Read == 1 && i == Len));
        SmbcWsdLogNamespaces(ExampleGetResponse, i);
    }
    /* a RelatesTo that is a prefix of ours, or ours a prefix of it, is not ours */
    {
        char Shorter[SMBC_WSD_MESSAGE_ID_SIZE];

        strcpy(Shorter, EXAMPLE_ID);
        Shorter[strlen(EXAMPLE_ID) - 1] = 0;          /* ours shorter than the RelatesTo */
        SmbcWsdProbeStart(&Probe, Shorter);
        CHECK(SmbcWsdProbeFeed(&Probe, "192.0.2.7", ExampleProbeMatches, Len) == 0);
        /* ours longer than the RelatesTo (no probe carries such an ID, the compare still must not match) */
        CHECK(SmbcWsdRelatesTo(ExampleProbeMatches, Len, EXAMPLE_ID "0") == 0);
        CHECK(SmbcWsdParseGetResponse(ExampleGetResponse, strlen(ExampleGetResponse), EXAMPLE_ID "0", &Device) == 1);
    }
}

/* the names a device can have, and every part of the answer to a Resolve */
static void
TestResolveAnswer(void)
{
    static const NETWORK_DEVICE Device = { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, NULL, NULL };
    static const char Address[] = "http://192.0.2.21:5357/" UUID_OF("21");
    NETWORK_DEVICE Named = Device;
    char Name[SMBC_WSD_ENDPOINT_SIZE + 1];
    SMBC_WSD_PROBE Probe;
    size_t i, Length;
    ULONG Size;

    for (Size = SMBC_WSD_ENDPOINT_SIZE - 3; Size <= SMBC_WSD_ENDPOINT_SIZE; Size++)
    {
        memset(Name, 'n', Size);
        Name[Size] = 0;
        Named.Endpoint = Name;
        FirstDatagram = LastDatagram = 0;
        AnswerFrom(&Named, "Probe", EXAMPLE_ID, Address);
        SmbcWsdProbeStart(&Probe, EXAMPLE_ID);
        CHECK(SmbcWsdProbeFeed(&Probe, "192.0.2.21", Datagram[0].Text, strlen(Datagram[0].Text)) == (Size < SMBC_WSD_ENDPOINT_SIZE - 1 ? 1 : -1));
        CHECK(Probe.Count == (Size < SMBC_WSD_ENDPOINT_SIZE - 1) && (Probe.Count == 0 || strcmp(Probe.Matches[0].Endpoint, Name) == 0));
    }
    FirstDatagram = LastDatagram = 0;
    AnswerFrom(&Device, "Probe", EXAMPLE_ID, NULL);
    AnswerFrom(&Device, "Resolve", EXAMPLE_ID "0", Address);
    Length = strlen(Datagram[1].Text);
    for (i = 0; i <= Length; i++)
    {
        SMBC_WSD_MATCH *Match;
        int Fed;

        SmbcWsdProbeStart(&Probe, EXAMPLE_ID);
        CHECK(SmbcWsdProbeFeed(&Probe, "192.0.2.21", Datagram[0].Text, strlen(Datagram[0].Text)) == 1);
        CHECK(SmbcWsdProbeUnresolved(&Probe) == &Probe.Matches[0] && SmbcWsdProbeNext(&Probe, &Match) == 0);
        /* nothing was asked yet */
        CHECK(SmbcWsdResolveFeed(&Probe, "192.0.2.21", Datagram[1].Text, Length) == 0);
        strcpy(Probe.Matches[0].ResolveId, "urn:uuid:0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f8");
        memcpy(strstr(Datagram[1].Text, EXAMPLE_ID "0"), "urn:uuid:0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f8 ", sizeof(EXAMPLE_ID));
        CHECK(SmbcWsdProbeUnresolved(&Probe) == NULL);
        Fed = SmbcWsdResolveFeed(&Probe, "192.0.2.21", Datagram[1].Text, i);
        CHECK(Fed == (i == Length ? 1 : -1));
        CHECK(SmbcWsdProbeNext(&Probe, &Match) == (i == Length));
        memcpy(strstr(Datagram[1].Text, "urn:uuid:0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f8 "), EXAMPLE_ID "0", sizeof(EXAMPLE_ID));
    }
    CHECK(strcmp(Probe.Matches[0].XAddrs, Address) == 0);
}

static char Found[256];
static WCHAR Remembered[256];

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR Text, int TextLength, LPWSTR Wide, int WideChars)
{
    int i, Length = (int)strlen(Text) + 1;

    HOST_CHECK(CodePage == CP_UTF8 && Flags == 0 && TextLength == -1);
    if (Length > WideChars)
        return 0;
    for (i = 0; i < Length; i++)
        Wide[i] = (UCHAR)Text[i];
    return Length;
}

static ULONG Begun, Ended;
static BOOL Asked4, Asked6;
static char Answered[4096];

VOID SmbcServersSearchBegin(VOID) { HOST_CHECK(Probes == 0); Begun++; }
VOID SmbcServersSearchEnd(BOOL Four, BOOL Six) { Ended++; Asked4 = Four; Asked6 = Six; }
VOID SmbcServersAnswered(const WCHAR *Address)
{
    size_t Used = strlen(Answered);

    HOST_CHECK(Used + wcslen(Address) + 2 <= sizeof(Answered));
    while (*Address != 0)
        Answered[Used++] = (char)*Address++;
    strcpy(Answered + Used, ";");
}

BOOL SmbcServersRemember(const WCHAR *Name, const WCHAR *Address, const WCHAR *Learned, const WCHAR *Comment)
{
    HOST_CHECK(wcscmp(Learned, L"wsd") == 0);
    _snwprintf(Remembered, ARRAYSIZE(Remembered), L"%ls|%ls|%ls", Name, Address ? Address : L"-", Comment ? Comment : L"-");
    return TRUE;
}

/* the address is the one that answered, and the label every Windows computer has is no comment */
static void TestRemember(void)
{
    static const struct { const char *Reply, *Address; const WCHAR *Remembered; } Cases[] =
    {
        { WINDOWS_RESPONSE("OFFICE-PC/Workgroup:WORKGROUP"), "192.0.2.7:5357", L"OFFICE-PC|192.0.2.7|-" },
        { WINDOWS_RESPONSE("OFFICE-PC/Workgroup:WORKGROUP"), "[2001:db8::7]:5357", L"OFFICE-PC|2001:db8::7|-" },
        { WINDOWS_RESPONSE("OFFICE-PC/Workgroup:WORKGROUP"), "[fe80::7]:5357", L"OFFICE-PC|-|-" },
        { WINDOWS_RESPONSE("OFFICE-PC/Workgroup:WORKGROUP"), "[fe80::7%12]:5357", L"OFFICE-PC|fe80::7%12|-" },
        { ExampleGetResponse, "192.0.2.8:5357", L"NAS-BOX|192.0.2.8|-" },
        { WINDOWS_RESPONSE(""), "192.0.2.9:5357", L"" },
        /* such a name is asked of DNS, and is nothing that a device of the network can claim */
        { WINDOWS_RESPONSE("files.example.com/Domain:EXAMPLE"), "192.0.2.9:5357", L"" },
        { WINDOWS_RESPONSE("192.0.2.1/Workgroup:WORKGROUP"), "192.0.2.9:5357", L"" },
    };
    SMBC_WSD_SEARCH Search = { NULL, FALSE };
    SMBC_WSD_DEVICE Device;
    size_t i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Remembered[0] = 0;
        HOST_CHECK(SmbcWsdParseGetResponse(Cases[i].Reply, strlen(Cases[i].Reply), EXAMPLE_ID, &Device) == 0);
        strcpy(Device.Address, Cases[i].Address);
        HOST_CHECK(!SmbcWsdFeed(&Device, &Search));
        HOST_CHECK(wcscmp(Remembered, Cases[i].Remembered) == 0);
    }
}

static BOOL Collect(const SMBC_WSD_DEVICE *Device, void *Context)
{
    HOST_CHECK(Context == Found);
    snprintf(Found + strlen(Found), sizeof(Found) - strlen(Found), "%s=%s;", Device->Computer, Device->Address);
    return FALSE;
}

static int Cycle(size_t Bytes, BOOL Silent, ULONG Now)
{
    SMBC_WSD_NETWORK Network;
    int Result;

    Connect(&Network);
    Network.Count = 1;
    Network.Targets[0].Address.ss_family = AF_INET;
    ((struct sockaddr_in *)&Network.Targets[0].Address)->sin_port = htons(SMBC_WSD_PORT_WIRE);
    Network.Targets[0].Length = sizeof(struct sockaddr_in);
    Piece = Bytes;
    Mute = Silent;
    Clock = Now;
    FirstDatagram = LastDatagram = 0;
    Found[0] = 0;
    Result = SmbcDiscoveryCycle(&Network, 2000, Clock + 7000, FALSE, Collect, Found);
    HOST_CHECK(OpenSockets == 0);
    return Result;
}

static void TestCycle(void)
{
    HOST_CHECK(Cycle(8192, FALSE, 1000) == 2);
    HOST_CHECK(strcmp(Found, "NAS-ONE=192.0.2.7:5357;NAS-TWO=192.0.2.7:5357;") == 0);
    HOST_CHECK(Clock == 3000);
    /* the network cuts what it carries where it likes */
    HOST_CHECK(Cycle(1, FALSE, 1000) == 2);
    HOST_CHECK(strcmp(Found, "NAS-ONE=192.0.2.7:5357;NAS-TWO=192.0.2.7:5357;") == 0);
    NoLength = TRUE;
    HOST_CHECK(Cycle(8192, FALSE, 1000) == 2);
    HOST_CHECK(Cycle(100, FALSE, 1000) == 2);
    HOST_CHECK(strcmp(Found, "NAS-ONE=192.0.2.7:5357;NAS-TWO=192.0.2.7:5357;") == 0);
    NoLength = FALSE;
    HOST_CHECK(Cycle(8192, TRUE, 1000) == 0);
    HOST_CHECK(Clock == 3000);
    /* the tick count starts again at zero after 49.7 days */
    HOST_CHECK(Cycle(8192, FALSE, (ULONG)-3000) == 2);
    HOST_CHECK(Cycle(8192, FALSE, (ULONG)-1000) == 2);
}

static BOOL CollectFirst(const SMBC_WSD_DEVICE *Device, void *Context)
{
    Collect(Device, Context);
    return TRUE;
}

static PCSTR Configured;

/* the devices on two IPv4 networks and an IPv6 one, which all hear every question on their protocol */
static int CycleOf(const NETWORK_DEVICE *List, ULONG Count, BOOL First)
{
    SMBC_WSD_NETWORK Network;
    int Result;
    ULONG i;

    Connect(&Network);
    for (i = 0; i < 3; i++)
    {
        SMBC_WSD_TARGET *Target = &Network.Targets[i];

        Target->Address.ss_family = i < 2 ? AF_INET : AF_INET6;
        Target->Length = i < 2 ? sizeof(struct sockaddr_in) : sizeof(struct sockaddr_in6);
        if (i < 2)
            Target->IfAddress4 = ((struct sockaddr_in *)&Network.Links[i].Own)->sin_addr;
        if (i == 1 && Configured != NULL)
        {
            Target->Length = AddressOf(Configured, &Target->Address);
            Target->Configured = TRUE;
        }
        ((struct sockaddr_in *)&Target->Address)->sin_port = htons(SMBC_WSD_PORT_WIRE);
    }
    Network.Count = 3;
    Devices = List;
    DeviceCount = Count;
    Resolves = Connects = AskedCount = 0;
    Piece = 8192;
    Mute = FALSE;
    Clock = 1000;
    FirstDatagram = LastDatagram = 0;
    Found[0] = Answered[0] = 0;
    Result = SmbcDiscoveryCycle(&Network, 2000, Clock + 7000, First, First ? CollectFirst : Collect, Found);
    HOST_CHECK(OpenSockets == 0);
    Devices = NULL;
    return Result;
}

static void TestDevices(void)
{
    static const NETWORK_DEVICE Wsdd[] = { WSDD("21") };
    static const NETWORK_DEVICE Lenient[] = { { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, NULL, "http://192.0.2.21:5357/" UUID_OF("21") } };
    static const NETWORK_DEVICE Strict[] = { { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, FALSE, "http://192.0.2.21:5357/" UUID_OF("21"), NULL } };
    static const NETWORK_DEVICE Windows[] = { { "urn:uuid:" UUID_OF("30"), "192.0.2.30", AF_INET, TRUE, "http://192.0.2.30:5357/" UUID_OF("30") "/", NULL } };
    static const NETWORK_DEVICE Elsewhere[] = { { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, NULL, "http://127.0.0.1:5357/" UUID_OF("21") } };
    static const NETWORK_DEVICE Six[] = { { "urn:uuid:" UUID_OF("26"), "fe80::26%4", AF_INET6, FALSE, NULL, "http://[fe80::26]:5357/" UUID_OF("26") } };
    static const NETWORK_DEVICE Secure[] = { { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, "https://192.0.2.21:5358/x http://192.0.2.21:5357/" UUID_OF("21"), NULL } };
    static const NETWORK_DEVICE Silent[] =
    {
        { "urn:uuid:" UUID_OF("20"), "192.0.2.20", AF_INET, TRUE, NULL, NULL },
        { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, "http://192.0.2.21:5357/" UUID_OF("21"), NULL },
    };
    static const NETWORK_DEVICE Many[] =
    {
        WSDD("21"),
        { "urn:uuid:" UUID_OF("30"), "192.0.2.30", AF_INET, TRUE, "http://192.0.2.30:5357/" UUID_OF("30") "/", NULL },
        WSDD("22"),
        { "urn:uuid:" UUID_OF("21"), "fe80::21%4", AF_INET6, FALSE, NULL, "http://[fe80::21]:5357/" UUID_OF("21") },
    };
    /* the first answer of a device says nothing and the next one does */
    static const NETWORK_DEVICE Later[] =
    {
        { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, NULL, NULL },
        { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, "http://192.0.2.21:5357/" UUID_OF("21"), NULL },
    };
    static const NETWORK_DEVICE Markup[] = { { "urn:x&lt;/a:Address&gt;", "192.0.2.21", AF_INET, TRUE, NULL, NULL }, WSDD("22") };
    static const struct { PCSTR What; const NETWORK_DEVICE *List; ULONG Count; BOOL Hostile; PCSTR Found; int Devices; ULONG Resolves; } Cases[] =
    {
        { "a Windows computer", Windows, 1, FALSE, "WSDD-0=192.0.2.30:5357;", 1, 0 },
        { "a type read as a text", Strict, 1, FALSE, "WSDD-21=192.0.2.21:5357;", 1, 0 },
        { "an address only on request", Lenient, 1, FALSE, "WSDD-21=192.0.2.21:5357;", 1, 2 },
        { "wsdd", Wsdd, 1, FALSE, "WSDD-21=192.0.2.21:5357;", 1, 2 },
        { "wsdd over IPv6", Six, 1, FALSE, "WSDD-26=[fe80::26%4]:5357;", 1, 1 },
        { "the address of somebody else", Elsewhere, 1, FALSE, "WSDD-21=192.0.2.21:5357;", 1, 2 },
        { "a secure address first", Secure, 1, FALSE, "WSDD-21=192.0.2.21:5357;", 1, 0 },
        { "no answer to a Resolve", Silent, 2, FALSE, "WSDD-21=192.0.2.21:5357;", 1, 2 },
        { "several devices", Many, 4, FALSE, NULL, 3, 5 },
        { "the address in a later answer", Later, 2, FALSE, "WSDD-21=192.0.2.21:5357;", 1, 2 },
        { "wrong answers and the right one", Wsdd, 1, TRUE, "WSDD-21=192.0.2.21:5357;", 1, 2 },
        { "wrong answers alone", Silent, 1, TRUE, "", 0, 2 },
        { "markup in a name", Markup, 2, FALSE, "WSDD-22=192.0.2.22:5357;", 1, 2 },
    };
    ULONG i;
    int Result;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Hostile = Cases[i].Hostile;
        Result = CycleOf(Cases[i].List, Cases[i].Count, FALSE);
        HOST_CHECK_MSG(Result == Cases[i].Devices && Connects == (ULONG)Cases[i].Devices, "%s: %d devices, %u connections", Cases[i].What, Result, Connects);
        HOST_CHECK_MSG(Cases[i].Found == NULL || strcmp(Found, Cases[i].Found) == 0, "%s: %s", Cases[i].What, Found);
        HOST_CHECK_MSG(Resolves == Cases[i].Resolves, "%s: %u Resolves", Cases[i].What, Resolves);
        /* nobody waits longer than for a computer that says everything at once */
        HOST_CHECK_MSG(Clock == 3000, "%s: %u ms", Cases[i].What, (ULONG)Clock - 1000);
        Hostile = FALSE;
        if (Cases[i].Found == NULL)
            HOST_CHECK(strstr(Found, "WSDD-21=") != NULL && strstr(Found, "WSDD-22=192.0.2.22:5357;") != NULL && strstr(Found, "WSDD-0=192.0.2.30:5357;") != NULL);
        if (Cases[i].Devices == 0) continue;
        /* who looks for one device has it at once */
        HOST_CHECK_MSG(CycleOf(Cases[i].List, Cases[i].Count, TRUE) == 1 && Clock == 1000, "%s: one alone after %u ms", Cases[i].What, (ULONG)Clock - 1000);
    }
}

/* the sender of an answer can be made up, and this service would ask it */
static void TestSenders(void)
{
    static const struct { PCSTR Sender; BOOL Asked; } Cases[] =
    {
        { "192.0.2.7", TRUE }, { "192.0.2.254", TRUE }, { "198.51.100.21", TRUE }, { "fe80::21%4", TRUE },
        { "2001:db8:4::21", TRUE },
        { "127.0.0.1", FALSE }, { "127.255.0.9", FALSE }, { "0.0.0.0", FALSE }, { "0.0.0.7", FALSE },
        { "192.0.2.2", FALSE }, { "198.51.100.2", FALSE }, { "192.0.2.0", FALSE }, { "192.0.2.255", FALSE },
        { "198.51.100.127", FALSE }, { "198.51.100.200", FALSE }, { "203.0.113.9", FALSE }, { "224.0.0.1", FALSE },
        { "239.255.255.250", FALSE }, { "255.255.255.255", FALSE },
        { "::1", FALSE }, { "::", FALSE }, { "ff02::c%4", FALSE }, { "fe80::21%9", FALSE }, { "fe80::2%4", FALSE },
        { "2001:db8:4::2", FALSE }, { "2001:db8:5::2", FALSE }, { "2001:db8:5::3", FALSE }, { "2001:db8:9::1", FALSE },
        { "::ffff:192.0.2.7", FALSE }, { "::ffff:127.0.0.1", FALSE },
    };
    static const PCSTR Hosts[] = { "203.0.113.9", "2001:db8:9::1", "127.0.0.1", "::1", "192.0.2.2" };
    NETWORK_DEVICE Device = { "urn:uuid:" UUID_OF("21"), NULL, AF_INET, TRUE, "http://nas:5357/" UUID_OF("21"), NULL };
    ULONG i, Expected;
    int Result;

    for (i = 0; i < ARRAYSIZE(Cases) + ARRAYSIZE(Hosts); i++)
    {
        Configured = i < ARRAYSIZE(Cases) ? NULL : Hosts[i - ARRAYSIZE(Cases)];
        Device.Sender = Configured != NULL ? Configured : Cases[i].Sender;
        Device.Family = strchr(Device.Sender, ':') != NULL ? AF_INET6 : AF_INET;
        /* a host that somebody wrote down may be behind a router, but it is no way back into this computer */
        Expected = Configured != NULL ? i - ARRAYSIZE(Cases) < 2 : Cases[i].Asked;
        Result = CycleOf(&Device, 1, FALSE);
        HOST_CHECK_MSG(Result == (int)Expected && Connects == Expected, "%s%s: %d devices, %u connections", Device.Sender,
                       Configured != NULL ? " by configuration" : "", Result, Connects);
    }
    Configured = NULL;
}

/* a device on the second network of a card, beside one that is on both */
static void TestNetworks(void)
{
    static const NETWORK_DEVICE Both[] =
    {
        WSDD("21"),
        { "urn:uuid:" UUID_OF("22"), "198.51.100.22", AF_INET, FALSE, NULL, "http://198.51.100.22:5357/" UUID_OF("22") },
        { "urn:uuid:" UUID_OF("23"), "192.0.2.23", AF_INET, FALSE, "http://192.0.2.23:5357/" UUID_OF("23"), NULL },
        { "urn:uuid:" UUID_OF("23"), "198.51.100.23", AF_INET, FALSE, "http://198.51.100.23:5357/" UUID_OF("23"), NULL },
    };
    int Result;

    Apart = TRUE;
    Result = CycleOf(Both, ARRAYSIZE(Both), FALSE);
    HOST_CHECK_MSG(Result == 3 && Connects == 3, "%d devices, %u connections: %s", Result, Connects, Found);
    HOST_CHECK(strstr(Found, "WSDD-21=192.0.2.21:5357;") != NULL && strstr(Found, "WSDD-23=192.0.2.23:5357;") != NULL);
    HOST_CHECK_MSG(strstr(Found, "WSDD-22=198.51.100.22:5357;") != NULL, "the second network is not asked: %s", Found);
    /* an address that has just gone is no reason to stop */
    NoBind = TRUE;
    Result = CycleOf(Both, ARRAYSIZE(Both), FALSE);
    HOST_CHECK_MSG(Result == 2 && strstr(Found, "WSDD-21=192.0.2.21:5357;") != NULL, "%d devices: %s", Result, Found);
    NoBind = FALSE;
    Apart = FALSE;
}

/* devices that answer over IPv4 and IPv6, as wsdd does without an option, and one of the two leads nowhere */
static void TestAddresses(void)
{
#define WSDD6(Number) { "urn:uuid:" UUID_OF(Number), "fe80::" Number "%4", AF_INET6, FALSE, NULL, "http://[fe80::" Number "]:5357/" UUID_OF(Number) }
    static const NETWORK_DEVICE Both[] = { WSDD("21"), WSDD6("21"), WSDD("22"), WSDD6("22") };
    static const struct { PCSTR Dead, First, Second; ULONG Connects; } Cases[] =
    {
        { NULL, "WSDD-21=192.0.2.21:5357;", "WSDD-22=192.0.2.22:5357;", 2 },
        { "fe80:", "WSDD-21=192.0.2.21:5357;", "WSDD-22=192.0.2.22:5357;", 2 },
        { "192.0.2.", "WSDD-21=[fe80::21%4]:5357;", "WSDD-22=[fe80::22%4]:5357;", 4 },
    };
    ULONG i;
    int Result;

    Apart = TRUE;
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Dead = Cases[i].Dead;
        Result = CycleOf(Both, ARRAYSIZE(Both), FALSE);
        HOST_CHECK_MSG(Result == 2 && Connects == Cases[i].Connects, "without %s: %d devices, %u connections: %s",
                       Dead != NULL ? Dead : "nothing", Result, Connects, Found);
        HOST_CHECK_MSG(strstr(Found, Cases[i].First) != NULL && strstr(Found, Cases[i].Second) != NULL, "without %s: %s",
                       Dead != NULL ? Dead : "nothing", Found);
        /* and who looks for one waits for it, not for the whole search */
        Result = CycleOf(Both, 2, TRUE);
        HOST_CHECK_MSG(Result == 1 && Clock - 1000 <= 1000, "without %s: %d devices after %u ms", Dead != NULL ? Dead : "nothing",
                       Result, (ULONG)Clock - 1000);
    }
    Dead = "";
    HOST_CHECK(CycleOf(Both, ARRAYSIZE(Both), FALSE) == 0 && Clock <= 8000);
    Dead = NULL;
    Apart = FALSE;
}

/* a search that finds nothing says where it ended */
static void TestReport(void)
{
    static const NETWORK_DEVICE Wsdd[] = { WSDD("21") };
    static const NETWORK_DEVICE Stranger[] = { { "urn:uuid:" UUID_OF("21"), "203.0.113.9", AF_INET, TRUE, "http://203.0.113.9:5357/" UUID_OF("21"), NULL } };
    static const NETWORK_DEVICE Markup[] = { { "urn:x&lt;/a:Address&gt;", "192.0.2.21", AF_INET, TRUE, NULL, NULL } };
    static const struct { const NETWORK_DEVICE *List; PCSTR Dead; BOOL NoSend; SMBC_DISCOVERY_REPORT Report; PCSTR Logged; } Cases[] =
    {
        { Wsdd, NULL, FALSE, { 3, 0, 2, 0, 1, 0 }, "an answer from 192.0.2.21\n" },
        { Wsdd, "192.0.2.", FALSE, { 3, 0, 2, 0, 0, 1 }, "cannot connect to 192.0.2.21:5357\n" },
        { Wsdd, NULL, TRUE, { 2, 1, 2, 0, 1, 0 }, "question 2 did not go out over IPv6: " },
        { Stranger, NULL, FALSE, { 3, 0, 0, 2, 0, 0 }, "from outside of the network was ignored: 203.0.113.9\n" },
        { Markup, NULL, FALSE, { 3, 0, 0, 2, 0, 0 }, "a malformed answer was ignored: 192.0.2.21\n" },
    };
    SMBC_DISCOVERY_REPORT Got;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Dead = Cases[i].Dead;
        NoSend = Cases[i].NoSend;
        Logged[0] = 0;
        CycleOf(Cases[i].List, 1, FALSE);
        Got = g_WsdReport;
        HOST_CHECK_MSG(memcmp(&Got, &Cases[i].Report, sizeof(Got)) == 0, "case %u: %u sent, %u not, %u taken, %u refused, %u found, %u nameless", i,
                       Got.Questions, Got.Unsent, Got.Answers, Got.Refused, Got.Devices, Got.Nameless);
        HOST_CHECK_MSG(strstr(Logged, Cases[i].Logged) != NULL, "case %u: %s", i, Logged);
    }
    Dead = NULL;
    NoSend = FALSE;
}

/* a device that needs longer than its first turn is found all the same */
static void TestSlow(void)
{
    static const NETWORK_DEVICE Slow[] = { WSDD("21") };

    AwakeAt = 1000 + 2500;
    HOST_CHECK_MSG(CycleOf(Slow, 1, TRUE) == 1 && Clock <= 1000 + SMBC_WSD_FIND_MS, "nothing after %u ms", (ULONG)Clock - 1000);
    AwakeAt = 0;
}

/* a datagram that is lost, or a card that is not ready at once, hides nobody */
static void TestLost(void)
{
    static const NETWORK_DEVICE Wsdd[] = { WSDD("21") };
    static const NETWORK_DEVICE Silent[] = { { "urn:uuid:" UUID_OF("21"), "192.0.2.21", AF_INET, TRUE, NULL, NULL } };
    ULONG i;

    Prompt = TRUE;
    for (Lost = 0; Lost < 4; Lost++)
        HOST_CHECK_MSG(CycleOf(Wsdd, 1, FALSE) == (Lost < 3), "%u datagrams of each question were lost: %s", Lost, Found);
    Lost = 1;
    HOST_CHECK(CycleOf(Wsdd, 1, TRUE) == 1 && Clock <= 1000 + SMBC_WSD_FIND_WINDOW_MS);
    Lost = 0;
    CycleOf(Silent, 1, FALSE);
    HOST_CHECK(HeardCount > 3);
    for (i = 0; i < HeardCount; i++)
        HOST_CHECK_MSG(Heard[i].Times == 3, "question %u was sent %u times", i, Heard[i].Times);
    HOST_CHECK(strcmp(Answered, "192.0.2.21;") == 0);
    Configured = "203.0.113.5";
    CycleOf(Silent, 1, FALSE);
    for (i = 0; i < HeardCount; i++)
        HOST_CHECK(Heard[i].Times == (Heard[i].Host == htonl(0xCB007105) ? 2 : 3));
    Configured = NULL;
    Prompt = FALSE;
    SendAt = 1000 + 50;
    HOST_CHECK(CycleOf(Wsdd, 1, FALSE) == 1 && g_WsdReport.Unsent == 0 && g_WsdAsked4 && g_WsdAsked6);
    SendAt = 1000 + 7000;
    HOST_CHECK(CycleOf(Wsdd, 1, FALSE) == -1 && !g_WsdAsked4 && !g_WsdAsked6);
    SendAt = 0;
}

/* what a search can say about those that it did not find */
static void TestWhole(void)
{
    static const NETWORK_DEVICE Wsdd[] = { WSDD("21") };
    static char Names[40][64], Senders[40][16], Places[40][80];
    NETWORK_DEVICE Many[40];
    ULONG i;

    HOST_CHECK(CycleOf(Wsdd, 1, FALSE) == 1 && g_WsdAsked4 && g_WsdAsked6 && Answered[0] == 0);
    NoSend = TRUE;
    HOST_CHECK(CycleOf(Wsdd, 1, FALSE) == 1 && g_WsdAsked4 && !g_WsdAsked6);
    NoSend = FALSE;
    NoSelect = TRUE;
    HOST_CHECK(CycleOf(Wsdd, 1, FALSE) == 0 && !g_WsdAsked4 && !g_WsdAsked6);
    NoSelect = FALSE;
    /* it is there, and does not say its name */
    Dead = "192.0.2.";
    HOST_CHECK(CycleOf(Wsdd, 1, FALSE) == 0 && g_WsdAsked4 && strcmp(Answered, "192.0.2.21;") == 0);
    Dead = NULL;
    for (i = 0; i < 40; i++)
    {
        snprintf(Names[i], sizeof(Names[i]), "urn:uuid:00000000-0000-4000-8000-0000000002%02u", i);
        snprintf(Senders[i], sizeof(Senders[i]), "192.0.2.%u", 100 + i);
        snprintf(Places[i], sizeof(Places[i]), "http://%s:5357/00000000-0000-4000-8000-0000000002%02u", Senders[i], i);
        Many[i] = (NETWORK_DEVICE){ Names[i], Senders[i], AF_INET, TRUE, Places[i], NULL };
    }
    HOST_CHECK(CycleOf(Many, SMBC_WSD_MATCHES_MAX, FALSE) == SMBC_WSD_MATCHES_MAX && g_WsdAsked4 && g_WsdAsked6);
    HOST_CHECK(CycleOf(Many, SMBC_WSD_MATCHES_MAX + 1, FALSE) == SMBC_WSD_MATCHES_MAX && !g_WsdAsked4 && !g_WsdAsked6);
}

/* one address cannot take the places of all the others */
static void TestCrowd(void)
{
    static char Names[40][64], Places[40][64];
    NETWORK_DEVICE Crowd[41];
    ULONG i;

    for (i = 0; i < 40; i++)
    {
        snprintf(Names[i], sizeof(Names[i]), "urn:uuid:00000000-0000-4000-8000-0000000001%02u", i);
        snprintf(Places[i], sizeof(Places[i]), "http://192.0.2.66:5357/00000000-0000-4000-8000-0000000001%02u", i);
        Crowd[i] = (NETWORK_DEVICE){ Names[i], "192.0.2.66", AF_INET, TRUE, Places[i], NULL };
    }
    Crowd[40] = (NETWORK_DEVICE){ "urn:uuid:" UUID_OF("30"), "192.0.2.30", AF_INET, TRUE, "http://192.0.2.30:5357/" UUID_OF("30"), NULL };
    HOST_CHECK(CycleOf(Crowd, 41, FALSE) == SMBC_WSD_SENDER_MAX + 1);
    HOST_CHECK_MSG(strstr(Found, "WSDD-30=192.0.2.30:5357;") != NULL, "the other one is not among %s", Found);
}

static ULONG SixIndex;
static BOOL OneAddress = TRUE, NoNetwork, Disabled, Locked, OtherAsks;

LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    HOST_CHECK(Key == HKEY_LOCAL_MACHINE && wcscmp(SubKey, SMBC_DISCOVERY_KEY) == 0);
    return Disabled ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

LSTATUS WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    if (wcscmp(Name, L"Enabled"))
        return ERROR_FILE_NOT_FOUND;
    *(DWORD *)Data = 0;
    *Size = sizeof(DWORD);
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

/* the other one that asks at the same time is the first to get the lock */
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    if (OtherAsks)
    {
        OtherAsks = FALSE;
        SmbcDiscoverySearch();
    }
    HOST_CHECK(!Locked);
    Locked = TRUE;
}

VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Locked); Locked = FALSE; }

ULONG WINAPI GetAdaptersAddresses(ULONG Family, ULONG Flags, PVOID Reserved, PIP_ADAPTER_ADDRESSES List, PULONG Size)
{
    static struct sockaddr_in Own, Second;
    static struct sockaddr_in6 Six;
    static IP_ADAPTER_UNICAST_ADDRESS Unicast, Next, Last;

    HOST_CHECK(*Size >= sizeof(*List));
    Own.sin_family = AF_INET;
    Own.sin_addr.s_addr = htonl(0xC0000202);
    Unicast.Address.lpSockaddr = (LPSOCKADDR)&Own;
    Unicast.Address.iSockaddrLength = sizeof(Own);
    Unicast.OnLinkPrefixLength = 24;
    Unicast.Next = OneAddress ? &Last : &Next;
    Second = Own;
    Second.sin_addr.s_addr = htonl(0xC6336402);
    Next.Address.lpSockaddr = (LPSOCKADDR)&Second;
    Next.OnLinkPrefixLength = 25;
    Next.Next = &Last;
    Six.sin6_family = AF_INET6;
    Six.sin6_addr.s6_addr[0] = 0xFE;
    Six.sin6_addr.s6_addr[1] = 0x80;
    Six.sin6_addr.s6_addr[15] = 2;
    Last.Address.lpSockaddr = (LPSOCKADDR)&Six;
    Last.OnLinkPrefixLength = 64;
    memset(List, 0, sizeof(*List));
    List->OperStatus = NoNetwork ? IfOperStatusDown : IfOperStatusUp;
    List->IfType = IF_TYPE_ETHERNET_CSMACD;
    List->Ipv6IfIndex = SixIndex;
    List->FirstUnicastAddress = &Unicast;
    return ERROR_SUCCESS;
}

static void TestNetwork(void)
{
    SMBC_WSD_NETWORK Network;
    SOCKADDR_STORAGE From;

    /* a card with two addresses is on two networks, and both are asked */
    OneAddress = FALSE;
    memset(&Network, 0xcc, sizeof(Network));
    SmbcWsdNetwork(&Network);
    HOST_CHECK_MSG(Network.Count == 2, "%u networks are asked", (unsigned)Network.Count);
    HOST_CHECK(Network.Targets[0].IfAddress4.s_addr == htonl(0xC0000202) && !Network.Targets[0].Configured);
    HOST_CHECK(Network.Targets[1].IfAddress4.s_addr == htonl(0xC6336402) && !Network.Targets[1].Configured);
    HOST_CHECK(Network.LinkCount == 3);
    HOST_CHECK(Network.Links[0].Prefix == 24 && Network.Links[1].Prefix == 25 && Network.Links[2].Prefix == 64);
    AddressOf("198.51.100.21", &From);
    HOST_CHECK(SmbcWsdNeighbour(&From, &Network));
    AddressOf("198.51.100.2", &From);
    HOST_CHECK(!SmbcWsdNeighbour(&From, &Network));
    AddressOf("203.0.113.9", &From);
    HOST_CHECK(!SmbcWsdNeighbour(&From, &Network));
    /* the protocol's group on the link of the card, FF02::C (WS-Discovery, 2.4) */
    SixIndex = 4;
    SmbcWsdNetwork(&Network);
    AddressOf("ff02::c%4", &From);
    HOST_CHECK(Network.Count == 3 && Network.Targets[2].IfIndex6 == 4 && Network.Targets[2].Length == sizeof(struct sockaddr_in6));
    HOST_CHECK_MSG(memcmp(&((struct sockaddr_in6 *)&Network.Targets[2].Address)->sin6_addr, &((struct sockaddr_in6 *)&From)->sin6_addr, 16) == 0 &&
                   ((struct sockaddr_in6 *)&Network.Targets[2].Address)->sin6_scope_id == 4, "another group is asked over IPv6");
    SixIndex = 0;
    NoNetwork = TRUE;
    SmbcWsdNetwork(&Network);
    HOST_CHECK(Network.Count == 0 && Network.LinkCount == 0);
    NoNetwork = FALSE;
    OneAddress = TRUE;
}

static ULONG Search(ULONG Now, BOOL Twice)
{
    Clock = Now;
    Probes = 0;
    OtherAsks = Twice;
    SmbcDiscoverySearch();
    HOST_CHECK(OpenSockets == 0 && !Locked && !OtherAsks);
    return Probes;
}

static ULONG Find(PCWSTR Name, ULONGLONG Now, ULONG Most)
{
    Clock = Now;
    Probes = 0;
    Remembered[0] = 0;
    SmbcDiscoveryFind(Name);
    HOST_CHECK(OpenSockets == 0 && !Locked);
    HOST_CHECK_MSG(Clock - Now <= Most, "%u ms", (ULONG)(Clock - Now));
    return Probes;
}

/* a server that nothing else knows: found at once, and a name that is nowhere holds nobody up for long */
static void TestFind(void)
{
    ULONGLONG Start = Clock + SMBC_WSD_FRESH_MS;

    HOST_CHECK(Find(L"nas-one", Start, 0) == 1);
    HOST_CHECK(wcscmp(Remembered, L"NAS-ONE|192.0.2.7|-") == 0);
    HOST_CHECK(Find(L"NAS-one", Clock, 0) == 0);
    /* that was not the whole list */
    HOST_CHECK(Search(Clock, FALSE) == 1);
    HOST_CHECK(Find(L"nas-two", Clock, 0) == 0);
    /* such names are asked of DNS */
    Start = Clock + SMBC_WSD_FRESH_MS;
    HOST_CHECK(Find(L"files.example.com", Start, 0) == 0 && Find(L"fd77::10", Start, 0) == 0);
    HOST_CHECK(Find(L"nowhere", Start, 1000) == 1);
    HOST_CHECK(Find(L"nowhere", Clock, 0) == 0);
    /* a device that answers later is still for the list */
    HOST_CHECK(Search(Clock, FALSE) == 1 && Search(Clock, FALSE) == 0);
    /* Windows takes up to 2500 ms for its answer (the WS-Discovery compliance page of WSDAPI) */
    Late = 2500;
    Remembered[0] = 0;
    HOST_CHECK(Search(Clock + SMBC_WSD_FRESH_MS, FALSE) == 1);
    HOST_CHECK_MSG(wcscmp(Remembered, L"NAS-TWO|192.0.2.7|-") == 0, "a server that answers late is not in the list");
    Late = 0;
    /* devices that say nothing more */
    Deaf = TRUE;
    HOST_CHECK(Find(L"nas-one", Clock + SMBC_WSD_FRESH_MS, SMBC_WSD_FIND_MS) == 1);
    HOST_CHECK(Find(L"nas-one", Clock, 0) == 0);
    Deaf = FALSE;
    /* nobody waits any more: the next one gets a search of their own */
    Mute = TRUE;
    CallOver = TRUE;
    HOST_CHECK(Find(L"nas-one", Clock + SMBC_WSD_FRESH_MS, 0) == 0);
    CallOver = FALSE;
    OverAt = Clock + 300;
    HOST_CHECK(Find(L"nas-one", Clock, 300 + SMBC_WSD_SLICE_MS) == 1);
    CallOver = FALSE;
    OverAt = 0;
    Mute = FALSE;
    HOST_CHECK(Find(L"nas-one", Clock, 0) == 1 && Remembered[0] != 0);
}

/* the network is asked when somebody wants the list, and once for all who want it */
static void TestSearch(void)
{
    Piece = 8192;
    Mute = TRUE;
    NoNetwork = TRUE;
    HOST_CHECK(Search(100000, FALSE) == 0);
    /* the list stays as it is when nobody was asked */
    HOST_CHECK(Begun == 1 && Ended == 0);
    /* the network is there now, and nothing was found out before */
    NoNetwork = FALSE;
    HOST_CHECK(Search(100001, TRUE) == 1);
    HOST_CHECK(Begun == 2 && Ended == 1 && Asked4 && !Asked6);
    SendAt = Clock + SMBC_WSD_FRESH_MS + 600000;
    HOST_CHECK(Search(Clock + SMBC_WSD_FRESH_MS, FALSE) == 0 && Begun == 3 && Ended == 1);
    SendAt = 0;
    HOST_CHECK(Search(Clock, FALSE) == 1);
    HOST_CHECK(Search(Clock, FALSE) == 0);
    HOST_CHECK(Search(Clock + SMBC_WSD_FRESH_MS - 1, TRUE) == 0);
    HOST_CHECK(Search(Clock + 1, TRUE) == 1);
    Disabled = TRUE;
    HOST_CHECK(Search(Clock + SMBC_WSD_FRESH_MS, FALSE) == 0);
    Disabled = FALSE;
    Mute = FALSE;
    Remembered[0] = 0;
    HOST_CHECK(Search(Clock, FALSE) == 1);
    HOST_CHECK(wcscmp(Remembered, L"NAS-TWO|192.0.2.7|-") == 0);
    /* the list stays as it is when a search is given up */
    Mute = TRUE;
    Begun = Ended = 0;
    OverAt = Clock + SMBC_WSD_FRESH_MS + 300;
    HOST_CHECK(Search(Clock + SMBC_WSD_FRESH_MS, FALSE) == 1 && Begun == 1 && Ended == 0);
    CallOver = FALSE;
    OverAt = 0;
    Mute = FALSE;
    HOST_CHECK(Search(Clock, FALSE) == 1 && Begun == 2 && Ended == 1);
    Begun = Ended = 0;
    TestFind();
    SmbcDiscoveryStop();
    HOST_CHECK(Search(Clock + SMBC_WSD_FRESH_MS, FALSE) == 0);
}

int main(void)
{
    TestProbeRecord();
    TestGetResponse();
    TestWindowsNames();
    TestHttp();
    TestEveryPrefix();
    TestResolveAnswer();
    TestCycle();
    TestDevices();
    TestSenders();
    TestCrowd();
    TestNetworks();
    TestAddresses();
    TestReport();
    TestSlow();
    TestLost();
    TestWhole();
    TestNetwork();
    TestRemember();
    TestSearch();
    return HOST_CHECK_DONE();
}
