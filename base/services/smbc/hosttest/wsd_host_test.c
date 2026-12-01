/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top level directory
 * PURPOSE:     Host test of the WS-Discovery client: the codec, the probe record, a cycle
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Compiled natively (the engine's host build of discovery.c) and run by hosttest/run.sh:
 *      cc -g -fsanitize=address -Wall -Wextra -DSMBC_DISCOVERY_HOST -I.. wsd_host_test.c -o wsd_host_test
 *      python3 wsd_responder.py &            # the responder on 127.0.0.1 (UDP 3702, HTTP 5357)
 *      ./wsd_host_test --responder           # the codec tests, then one cycle against it
 * The documents below are shaped after the WS-Discovery specification's ProbeMatches and
 * GetResponse examples with other prefixes than the client's own; every prefix of each is fed
 * to the parsers too (a datagram cut anywhere must be refused, never read past).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../discovery.c"

#ifndef UNREFERENCED_PARAMETER
#define UNREFERENCED_PARAMETER(X) (void)(X)
#endif

static int g_Failures, g_Checks;

#define CHECK(cond) \
    do { g_Checks++; if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_Failures++; } } while (0)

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
    Length = SmbcWsdBuildGet(Envelope, sizeof(Envelope), MessageId, "http://host-one:5357/id");
    CHECK(Length > 0 && strstr(Envelope, "/transfer/Get</") != NULL && strstr(Envelope, "<a:To>http://host-one:5357/id</a:To>") != NULL);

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

    CHECK(SmbcWsdParseGetResponse(ExampleGetResponse, Len, "urn:uuid:other", &Device) == 0);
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
        CHECK(SmbcWsdParseGetResponse(ExampleGetResponse, strlen(ExampleGetResponse), EXAMPLE_ID "0", &Device) == 0);
    }
}

static int g_Found;

static void
CountFound(const SMBC_WSD_DEVICE *Device, void *Context)
{
    UNREFERENCED_PARAMETER(Context);
    g_Found++;
    printf("found: computer='%s' friendly='%s' domain='%s' address='%s' xaddrs='%s'\n",
           Device->Computer, Device->FriendlyName, Device->Domain, Device->Address, Device->XAddrs);
    CHECK(strcmp(Device->Computer, g_Found == 1 ? "winpc" : "nas-box") == 0);
    CHECK(strcmp(Device->Address, "127.0.0.1:5357") == 0);
}

/* one cycle against the responder on the loopback: the Probe to 127.0.0.1:3702, two devices
 * resolved through their GetResponse within the window */
static void
TestCycle(void)
{
    SMBC_WSD_TARGET Target;
    struct sockaddr_in *Sin = (struct sockaddr_in *)&Target.Address;

    memset(&Target, 0, sizeof(Target));
    Sin->sin_family = AF_INET;
    Sin->sin_port = htons(3702);
    Sin->sin_addr.s_addr = htonl(0x7f000001);
    Target.Length = sizeof(*Sin);
    g_Found = 0;
    CHECK(SmbcDiscoveryCycle(&Target, 1, 1500, CountFound, NULL) == 2);
    CHECK(g_Found == 2);
}

int
main(int argc, char **argv)
{
    TestProbeRecord();
    TestGetResponse();
    TestHttp();
    TestEveryPrefix();
    if (argc > 1 && strcmp(argv[1], "--responder") == 0)
        TestCycle();
    printf("%s: %d checks, %d failed\n", argv[0], g_Checks, g_Failures);
    return g_Failures != 0;
}
