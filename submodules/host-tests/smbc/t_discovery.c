/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB engine finds the servers that announce themselves
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "base/services/smbc/discovery.c"
#include <hostcheck.h>

#define CHECK HOST_CHECK
#define PROBE_SOCKET 5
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

/* the network: what waits to be read, and a clock that only a wait moves */
static ULONGLONG Clock;
static int OpenSockets, Datagrams, Unreachable, Deaf;
static char Datagram[2][4096], Request[8192], Response[8192];
static size_t ResponseLength, ResponseRead, Piece;
static BOOL Connecting, Mute;

static BOOL CallOver;
static ULONGLONG OverAt;
BOOL SmbcCallOver(VOID) { return CallOver; }
VOID SmbcLog(const char *Format, ...) { UNREFERENCED_PARAMETER(Format); }
ULONG WINAPI GetTickCount(VOID) { return (ULONG)Clock; }
ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }
int WSAAPI WSAGetLastError(VOID) { return WSAEWOULDBLOCK; }
int WSAAPI __WSAFDIsSet(SOCKET Socket, fd_set *Set) { return Set->fd_count != 0 && Set->fd_array[0] == Socket; }
int WSAAPI ioctlsocket(SOCKET Socket, LONG Command, u_long *Argument)
{
    UNREFERENCED_PARAMETER(Socket);
    UNREFERENCED_PARAMETER(Command);
    UNREFERENCED_PARAMETER(Argument);
    return 0;
}

int WSAAPI setsockopt(SOCKET Socket, int Level, int Name, const char *Value, int Length)
{
    UNREFERENCED_PARAMETER(Socket);
    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(Value);
    UNREFERENCED_PARAMETER(Length);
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
    UNREFERENCED_PARAMETER(Family);
    UNREFERENCED_PARAMETER(Protocol);
    OpenSockets++;
    return Type == SOCK_DGRAM ? PROBE_SOCKET : HTTP_SOCKET;
}

int WSAAPI closesocket(SOCKET Socket)
{
    UNREFERENCED_PARAMETER(Socket);
    OpenSockets--;
    return 0;
}

INT WSAAPI getaddrinfo(PCSTR Name, PCSTR Service, const ADDRINFOA *Hints, PADDRINFOA *Result)
{
    static SOCKADDR_IN Address;
    static ADDRINFOA Info;

    UNREFERENCED_PARAMETER(Service);
    UNREFERENCED_PARAMETER(Hints);
    Unreachable = strcmp(Name, "192.0.2.7") != 0;
    Info.ai_family = AF_INET;
    Info.ai_socktype = SOCK_STREAM;
    Info.ai_addr = (struct sockaddr *)&Address;
    Info.ai_addrlen = sizeof(Address);
    *Result = &Info;
    return 0;
}

INT WSAAPI getnameinfo(const SOCKADDR *Address, socklen_t Length, PCHAR Host, DWORD HostSize, PCHAR Service, DWORD ServiceSize, INT Flags)
{
    HOST_CHECK(Address->sa_family == AF_INET && Flags == NI_NUMERICHOST && Service == NULL);
    return snprintf(Host, HostSize, "192.0.2.7") >= (int)HostSize;
}

VOID WSAAPI freeaddrinfo(PADDRINFOA Info) { UNREFERENCED_PARAMETER(Info); }

int WSAAPI connect(SOCKET Socket, const struct sockaddr *Address, int Length)
{
    UNREFERENCED_PARAMETER(Address);
    UNREFERENCED_PARAMETER(Length);
    HOST_CHECK(Socket == HTTP_SOCKET);
    Connecting = TRUE;
    Request[0] = 0;
    return SOCKET_ERROR;
}

int WSAAPI select(int Count, fd_set *Read, fd_set *Write, fd_set *Except, const struct timeval *Timeout)
{
    BOOL Ready;

    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Except);
    if (Write != NULL)
        Ready = !Unreachable && !Deaf;
    else if (Read->fd_array[0] == PROBE_SOCKET)
        Ready = Datagrams != 0;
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

int WSAAPI sendto(SOCKET Socket, const char *Buffer, int Length, int Flags, const struct sockaddr *To, int ToLength)
{
    char Probe[SMBC_WSD_ENVELOPE_SIZE + 1], Id[SMBC_WSD_MESSAGE_ID_SIZE];

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(ToLength);
    HOST_CHECK(Socket == PROBE_SOCKET);
    HOST_CHECK(((const struct sockaddr_in *)To)->sin_port == htons(SMBC_WSD_PORT_WIRE));
    memcpy(Probe, Buffer, Length);
    Probe[Length] = 0;
    MessageIdOf(Probe, Id);
    snprintf(Datagram[0], sizeof(Datagram[0]), ANSWER, "urn:uuid:00000000-0000-0000-0000-000000000001", "other", "nas-other");
    /* one names this computer, and the other a name that is somebody else */
    snprintf(Datagram[1], sizeof(Datagram[1]), ANSWER, Id, "127.0.0.1", "nas-two");
    Datagrams = Mute ? 0 : 2;
    Probes++;
    return Length;
}

int WSAAPI recvfrom(SOCKET Socket, char *Buffer, int Length, int Flags, struct sockaddr *From, int *FromLength)
{
    const char *Text = Datagram[2 - Datagrams];

    UNREFERENCED_PARAMETER(Flags);
    if (From != NULL)
    {
        HOST_CHECK(*FromLength >= (int)sizeof(struct sockaddr_in));
        From->sa_family = AF_INET;
        *FromLength = sizeof(struct sockaddr_in);
    }
    HOST_CHECK(Socket == PROBE_SOCKET);
    HOST_CHECK(Datagrams != 0);
    HOST_CHECK((int)strlen(Text) <= Length);
    Datagrams--;
    memcpy(Buffer, Text, strlen(Text));
    return (int)strlen(Text);
}

int WSAAPI send(SOCKET Socket, const char *Buffer, int Length, int Flags)
{
    int Sent = min(Length, (int)Piece);
    char Id[SMBC_WSD_MESSAGE_ID_SIZE], Body[4096];
    const char *Name;

    UNREFERENCED_PARAMETER(Flags);
    HOST_CHECK(Socket == HTTP_SOCKET);
    strncat(Request, Buffer, Sent);
    if (Sent != Length)
        return Sent;
    Name = strstr(Request, "/1 HTTP") != NULL ? "NAS-ONE" : "NAS-TWO";
    MessageIdOf(Request, Id);
    snprintf(Body, sizeof(Body), DEVICE, Id, Name);
    ResponseRead = 0;
    if (strstr(Request, "<a:To>urn:uuid:") == NULL)
    {
        ResponseLength = snprintf(Response, sizeof(Response), "HTTP/1.1 500 \r\nContent-Length: 0\r\n\r\n");
        return Sent;
    }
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
#define WINDOWS_RESPONSE(Computer) \
    "<?xml version=\"1.0\" encoding=\"utf-8\"?><soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\"" \
    " xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\" xmlns:wsx=\"http://schemas.xmlsoap.org/ws/2004/09/mex\"" \
    " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\" xmlns:pub=\"http://schemas.microsoft.com/windows/pub/2005/07\">" \
    "<soap:Header><wsa:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/GetResponse</wsa:Action>" \
    "<wsa:RelatesTo>" EXAMPLE_ID "</wsa:RelatesTo></soap:Header><soap:Body><wsx:Metadata>" \
    "<wsx:MetadataSection Dialect=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/ThisDevice\"><wsdp:ThisDevice>" \
    "<wsdp:FriendlyName>Microsoft Publication Service Device Host</wsdp:FriendlyName></wsdp:ThisDevice></wsx:MetadataSection>" \
    "<wsx:MetadataSection Dialect=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/Relationship\">" \
    "<wsdp:Relationship Type=\"http://schemas.xmlsoap.org/ws/2006/02/devprof/host\"><wsdp:Host><wsdp:Types>pub:Computer</wsdp:Types>" \
    "<pub:Computer>" Computer "</pub:Computer></wsdp:Host></wsdp:Relationship></wsx:MetadataSection></wsx:Metadata></soap:Body></soap:Envelope>"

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
    const SMBC_WSD_MATCH *Match;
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

    /* an answer to another probe joins nothing; a cut document is refused */
    SmbcWsdProbeStart(&Probe, "urn:uuid:00000000-0000-0000-0000-000000000001");
    CHECK(SmbcWsdProbeFeed(&Probe, ExampleProbeMatches, Len) == 0 && Probe.Count == 0);
    CHECK(SmbcWsdProbeFeed(&Probe, ExampleProbeMatches, Len / 2) == -1);
    /* ours: both devices, once each; the same datagram again adds nothing */
    SmbcWsdProbeStart(&Probe, EXAMPLE_ID);
    CHECK(Probe.State == SMBC_WSD_PROBING);
    CHECK(SmbcWsdProbeFeed(&Probe, ExampleProbeMatches, Len) == 1 && Probe.Count == 2);
    CHECK(SmbcWsdProbeFeed(&Probe, ExampleProbeMatches, Len) == 0 && Probe.Count == 2);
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
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, &BodyStart, &BodyLength, &Needed) == 200);
    CHECK(BodyLength == strlen(Body) && memcmp(Reply + BodyStart, Body, BodyLength) == 0);
    /* every prefix of the reply: more needed or malformed, never a body it does not have */
    for (i = 0; i < (size_t)n; i++)
        CHECK(SmbcWsdParseHttpReply(Reply, i, &BodyStart, &BodyLength, &Needed) <= 0);
    n = snprintf(Reply, sizeof(Reply), "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n%x\r\n", 10);
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, &BodyStart, &BodyLength, &Needed) == -1);
    CHECK(SmbcWsdParseHttpReply("garbage\r\n\r\n", 11, &BodyStart, &BodyLength, &Needed) == -1);
    n = snprintf(Reply, sizeof(Reply), "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
    CHECK(SmbcWsdParseHttpReply(Reply, (size_t)n, &BodyStart, &BodyLength, &Needed) == 404);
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
        Fed = SmbcWsdProbeFeed(&Probe, ExampleProbeMatches, i);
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
        CHECK(SmbcWsdProbeFeed(&Probe, ExampleProbeMatches, Len) == 0);
        /* ours longer than the RelatesTo (no probe carries such an ID, the compare still must not match) */
        CHECK(SmbcWsdRelatesTo(ExampleProbeMatches, Len, EXAMPLE_ID "0") == 0);
        CHECK(SmbcWsdParseGetResponse(ExampleGetResponse, strlen(ExampleGetResponse), EXAMPLE_ID "0", &Device) == 1);
    }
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
    SMBC_WSD_TARGET Target;
    int Result;

    memset(&Target, 0, sizeof(Target));
    Target.Address.ss_family = AF_INET;
    ((struct sockaddr_in *)&Target.Address)->sin_port = htons(SMBC_WSD_PORT_WIRE);
    Target.Length = sizeof(struct sockaddr_in);
    Piece = Bytes;
    Mute = Silent;
    Clock = Now;
    Datagrams = 0;
    Found[0] = 0;
    Result = SmbcDiscoveryCycle(&Target, 1, 2000, Clock + 7000, FALSE, Collect, Found);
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
    HOST_CHECK(Cycle(8192, TRUE, 1000) == 0);
    HOST_CHECK(Clock == 3000);
    /* the tick count starts again at zero after 49.7 days */
    HOST_CHECK(Cycle(8192, FALSE, (ULONG)-3000) == 2);
    HOST_CHECK(Cycle(8192, FALSE, (ULONG)-1000) == 2);
}

static BOOL NoNetwork, Disabled, Locked, OtherAsks;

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
    static struct sockaddr_in Own;
    static IP_ADAPTER_UNICAST_ADDRESS Unicast;

    HOST_CHECK(*Size >= sizeof(*List));
    Own.sin_family = AF_INET;
    Own.sin_addr.s_addr = htonl(0xC0000202);
    Unicast.Address.lpSockaddr = (LPSOCKADDR)&Own;
    Unicast.Address.iSockaddrLength = sizeof(Own);
    memset(List, 0, sizeof(*List));
    List->OperStatus = NoNetwork ? IfOperStatusDown : IfOperStatusUp;
    List->IfType = IF_TYPE_ETHERNET_CSMACD;
    List->FirstUnicastAddress = &Unicast;
    return ERROR_SUCCESS;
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
    /* the network is there now, and nothing was found out before */
    NoNetwork = FALSE;
    HOST_CHECK(Search(100001, TRUE) == 1);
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
    TestCycle();
    TestRemember();
    TestSearch();
    return HOST_CHECK_DONE();
}
