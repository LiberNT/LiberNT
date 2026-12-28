/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The relay is joined without holding the boot, and a crashed machine finds an adapter that reaches it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/kdnet/kdip.c"
#include "drivers/base/kdnet/kdsession.c"
#include "drivers/base/kdnet/kdnet.c"

#undef printf
int printf(const char *, ...);

#define GATEWAY KDNET_IP(10, 77, 0, 1)
#define CLIENT  KDNET_IP(10, 77, 0, 100)
#define RELAY   KDNET_IP(192, 0, 2, 7)

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

UCHAR KdNicAddress[MAC_ADDRESS_SIZE] = { 2, 1, 2, 3, 4, 5 };
UCHAR KdNicLinkState = 1;
static const UCHAR RouterAddress[MAC_ADDRESS_SIZE] = { 2, 9, 9, 9, 9, 9 };
static UCHAR Buffer[2048], Reply[2048];
static ULONG ReplyLength, Cable, Dhcp, Dns, Hello, HelloFlags, Other, KeysShown;
static CHAR DnsName[64], ShownKey[KDNET_KEY_TEXT_SIZE];
static BOOLEAN Crashed, RouterAnswers, HaveAdapter;
static BOOLEAN HaveNone, NewAdapter, NoInternet;
static ULONG Taken, Asked;
static LONGLONG Counter;

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER Frequency)
{
    LARGE_INTEGER Value;

    if (Frequency)
        Frequency->QuadPart = 1000000;
    Value.QuadPart = Counter += 10;
    return Value;
}

/* The library the ciphers come from is not built for the host, and what they compute does not matter here */
NTSTATUS KdCryptoInitialize(VOID) { return STATUS_SUCCESS; }
VOID KdCryptoAddEntropy(const VOID *Data, ULONG Length) { }
VOID KdCryptoWipe(PVOID Data, ULONG Length) { RtlZeroMemory(Data, Length); }
BOOLEAN KdCryptoExchange(const UCHAR *PeerPublic, PUCHAR Public, PUCHAR Secret) { return FALSE; }
BOOLEAN KdCryptoEqual(const UCHAR *Left, const UCHAR *Right, ULONG Length) { return RtlCompareMemory(Left, Right, Length) == Length; }

VOID KdCryptoRandom(PUCHAR Data, ULONG Length)
{
    static UCHAR Next;

    while (Length--)
        *Data++ = Next += 37;
}

VOID KdCryptoHash(const UCHAR *Data1, ULONG Length1, const UCHAR *Data2, ULONG Length2, PUCHAR Hash)
{
    RtlFillMemory(Hash, KDNET_HASH_SIZE, 0x5A);
}

VOID KdCryptoHmac(const UCHAR *Key, ULONG KeyLength, const UCHAR *Data1, ULONG Length1, const UCHAR *Data2, ULONG Length2,
                  PUCHAR Mac)
{
    RtlFillMemory(Mac, KDNET_HASH_SIZE, 0xA5);
}

VOID KdCryptoHkdf(const UCHAR *ChainingKey, const UCHAR *Input, ULONG Length, PUCHAR Output1, PUCHAR Output2,
                  PUCHAR Output3)
{
}

VOID KdCryptoSeal(const UCHAR *Key, ULONG64 Number, const UCHAR *Associated, ULONG AssociatedLength, const UCHAR *Plain,
                  ULONG Length, PUCHAR Cipher)
{
}

BOOLEAN KdCryptoOpen(const UCHAR *Key, ULONG64 Number, const UCHAR *Associated, ULONG AssociatedLength,
                     const UCHAR *Cipher, ULONG Length, PUCHAR Plain)
{
    return FALSE;
}

BOOLEAN KdNetArchRandom(PULONG Value) { return FALSE; }
NTSTATUS KdNicInitialize(PLOADER_PARAMETER_BLOCK LoaderBlock) { return STATUS_SUCCESS; }
VOID KdShareInitialize(VOID) { CHECK(HaveAdapter); }
BOOLEAN KdNicStarted(VOID) { return HaveAdapter; }
BOOLEAN KdNicMayAppear(VOID) { return FALSE; }
BOOLEAN KdNicService(VOID) { BOOLEAN New = NewAdapter; NewAdapter = FALSE; return New; }

/* The second adapter taken is the one on the network */
BOOLEAN KdNicTakeNext(VOID)
{
    CHECK(Crashed);
    Taken++;
    HaveAdapter = TRUE;
    KdNicLinkState = Taken >= 2;
    RouterAnswers = Taken >= 2;
    return TRUE;
}

VOID KdShareReceive(const UCHAR *Frame, ULONG Length) { }
VOID KdShareService(VOID) { }
NTSTATUS KdNativeConfigure(VOID) { return STATUS_SUCCESS; }
VOID KdNativeStart(VOID) { }
VOID KdNativeTimer(ULONG64 Now) { }
VOID KdNativeInput(PUCHAR Packet, ULONG Length) { }
PUCHAR KdNicGetTxBuffer(PULONG Handle) { *Handle = 0; return Buffer; }
PUCHAR KdNicGetTxBufferAddress(ULONG Handle) { return Buffer; }
VOID KdNicRelease(ULONG Handle) { }

BOOLEAN KdNicReceive(PUCHAR *Frame, PULONG Length, PULONG Handle)
{
    *Frame = Reply;
    *Length = ReplyLength;
    *Handle = 0;
    ReplyLength = 0;
    return RouterAnswers && *Length != 0;
}

static void ReplyUdp(ULONG Source, ULONG Destination, USHORT SourcePort, USHORT DestinationPort, ULONG Length)
{
    PUCHAR Ip = Reply + 14, Udp = Ip + 20;

    RtlCopyMemory(Reply, KdNicAddress, MAC_ADDRESS_SIZE);
    RtlCopyMemory(Reply + 6, RouterAddress, MAC_ADDRESS_SIZE);
    KdNetPut16(Reply + 12, ETH_TYPE_IPV4);
    RtlZeroMemory(Ip, 20);
    Ip[0] = 0x45;
    KdNetPut16(Ip + 2, (USHORT)(28 + Length));
    Ip[8] = 64;
    Ip[9] = IP_PROTOCOL_UDP;
    KdNetPut32(Ip + 12, Source);
    KdNetPut32(Ip + 16, Destination);
    KdNetPut16(Ip + 10, KdpChecksum(0, Ip, 20));
    KdNetPut16(Udp, SourcePort);
    KdNetPut16(Udp + 2, DestinationPort);
    KdNetPut16(Udp + 4, (USHORT)(8 + Length));
    KdNetPut16(Udp + 6, 0);
    ReplyLength = 42 + Length;
}

static void AnswerDhcp(const UCHAR *Request)
{
    PUCHAR Body = Reply + 42, Cursor = Body + DHCP_FIXED_SIZE;
    UCHAR Type = Request[DHCP_FIXED_SIZE + 6] == DHCP_DISCOVER ? DHCP_OFFER : DHCP_ACK, Value[4];

    Dhcp++;
    RtlZeroMemory(Body, DHCP_FIXED_SIZE);
    Body[0] = 2;
    RtlCopyMemory(Body + 4, Request + 4, 4);
    KdNetPut32(Body + 16, CLIENT);
    RtlCopyMemory(Body + 28, Request + 28, MAC_ADDRESS_SIZE);
    KdNetPut32(Cursor, DHCP_MAGIC);
    Cursor = KdpDhcpOption(Cursor + 4, DHCP_OPTION_TYPE, &Type, 1);
    KdNetPut32(Value, GATEWAY);
    Cursor = KdpDhcpOption(Cursor, DHCP_OPTION_SERVER, Value, 4);
    Cursor = KdpDhcpOption(Cursor, DHCP_OPTION_ROUTER, Value, 4);
    Cursor = KdpDhcpOption(Cursor, DHCP_OPTION_DNS, Value, 4);
    KdNetPut32(Value, KDNET_IP(255, 255, 255, 0));
    Cursor = KdpDhcpOption(Cursor, DHCP_OPTION_MASK, Value, 4);
    *Cursor++ = DHCP_OPTION_END;
    ReplyUdp(GATEWAY, KDNET_IP_BROADCAST, DHCP_SERVER_PORT, DHCP_CLIENT_PORT, (ULONG)(Cursor - Body));
}

static void AnswerDns(const UCHAR *Request, ULONG Length, USHORT Port)
{
    static const UCHAR Answer[] = { 0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4 };
    PUCHAR Body = Reply + 42;
    ULONG In = 12, Out = 0, Label;

    Dns++;
    if (NoInternet)
        return;

    for (; Request[In]; In += Label + 1)
    {
        Label = Request[In];
        if (Out)
            DnsName[Out++] = '.';
        RtlCopyMemory(DnsName + Out, Request + In + 1, Label);
        Out += Label;
    }
    DnsName[Out] = 0;
    RtlCopyMemory(Body, Request, Length);
    KdNetPut16(Body + 2, 0x8180);
    KdNetPut16(Body + 6, 1);
    RtlCopyMemory(Body + Length, Answer, sizeof(Answer));
    KdNetPut32(Body + Length + sizeof(Answer), RELAY);
    ReplyUdp(GATEWAY, CLIENT, DNS_PORT, Port, Length + sizeof(Answer) + 4);
}

BOOLEAN KdNicSend(ULONG Handle, ULONG Length)
{
    PUCHAR Ip = Buffer + 14, Udp = Ip + 20, Arp;
    USHORT Port = KdNetGet16(Udp + 2);

    if (KdNetGet16(Buffer + 12) == ETH_TYPE_ARP)
    {
        CHECK(KdNetGet32(Ip + 24) == GATEWAY);
        RtlCopyMemory(Reply, Buffer, 14);
        Arp = Reply + 14;
        RtlCopyMemory(Arp, Ip, ARP_SIZE);
        KdNetPut16(Arp + 6, ARP_REPLY);
        RtlCopyMemory(Arp + 8, RouterAddress, MAC_ADDRESS_SIZE);
        KdNetPut32(Arp + 14, GATEWAY);
        RtlCopyMemory(Arp + 18, KdNicAddress, MAC_ADDRESS_SIZE);
        KdNetPut32(Arp + 24, CLIENT);
        ReplyLength = 14 + ARP_SIZE;
    }
    else if (Port == KDNET_BROADCAST_OUTPUT_PORT)
        Cable += Length - KDNET_UDP_HEADERS;
    else if (Port == DHCP_SERVER_PORT)
        AnswerDhcp(Udp + 8);
    else if (Port == DNS_PORT)
        AnswerDns(Udp + 8, Length - KDNET_UDP_HEADERS, KdNetGet16(Udp));
    else if (Port == KDNET_DEFAULT_PORT && KdNetGet32(Ip + 16) == RELAY && Udp[8 + 5] == KDS_TYPE_HELLO)
    {
        Hello++;
        HelloFlags = KdNetGetLe16(Udp + 8 + 42);
    }
    else if (Port != KDNET_DEFAULT_PORT || KdNetGet32(Ip + 16) != KDNET_IP_BROADCAST)
        Other++;
    return TRUE;
}

static ULONG NTAPI QueryState(VOID) { return Crashed ? KD_TERMINAL_STATE_CRASHED : 0; }

static KD_TERMINAL_INTERFACE Terminal;

static VOID NTAPI ShowPrompt(PCSTR Prompt)
{
    if (Prompt)
        Asked++;
    if (!Prompt && Terminal.QueryKey(ShownKey, sizeof(ShownKey)))
        KeysShown++;
}

static void Wait(ULONG Seconds)
{
    ULONG i;
    UCHAR Byte;

    for (i = 0; i < Seconds * 100; i++)
    {
        Counter += 10000;
        Terminal.Read(&Byte);
    }
}

static void Start(PCSTR Text)
{
    static const KD_TERMINAL_HOST Host = { NULL, QueryState, ShowPrompt };
    static LOADER_PARAMETER_BLOCK LoaderBlock;
    static CHAR Options[256];

    KdNetReady = FALSE;
    KdpHostShown = FALSE;
    KdIpAddress = 0;
    KdpDnsServer = 0;
    KdpDnsNext = 0;
    KdpHelloNext = 0;
    KdpOutputHead = KdpBroadcastNext = 0;
    RtlZeroMemory(KdpArp, sizeof(KdpArp));
    RtlZeroMemory(ShownKey, sizeof(ShownKey));
    DnsName[0] = 0;
    Crashed = FALSE;
    Taken = Asked = 0;
    KdpAdapterStart = 0;
    KdpNetworkAsked = FALSE;
    RouterAnswers = TRUE;
    KdNicLinkState = HaveAdapter = !HaveNone;
    Cable = Dhcp = Dns = Hello = HelloFlags = Other = KeysShown = ReplyLength = 0;
    strcpy(Options, Text);
    KdQueryTerminalInterface(&Terminal);
    Terminal.Configure(Options);
    Terminal.SetHost(&Host);
    CHECK(Terminal.Initialize(&LoaderBlock) == STATUS_SUCCESS);
}

static void Run(ULONG Seconds)
{
    ULONG i;

    for (i = 0; i < Seconds * 100; i++)
    {
        Counter += 10000;
        Terminal.Poll();
    }
}

int main(void)
{
    CHAR Text[160];
    LONGLONG Before;

    Start("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1 CRASH_RELAY=1");
    Terminal.Write("boot\n", 5);
    /* Stopping in the debugger is not a crash, and the cable stays the only way out */
    Wait(20);
    CHECK(Cable == 5 && !Dhcp && !Dns && !Hello && !Other && !KeysShown);
    CHECK(!Terminal.QueryKey(Text, sizeof(Text)));

    Crashed = TRUE;
    Wait(20);
    CHECK(Dhcp == 2 && KdIpAddress == CLIENT);
    CHECK(Dns >= 1 && !strcmp(DnsName, "libernt.com"));
    CHECK(Hello >= 5 && (HelloFlags & (KDS_HELLO_CRASHED | KDS_HELLO_STOPPED)) == (KDS_HELLO_CRASHED | KDS_HELLO_STOPPED));
    CHECK(KeysShown == 1 && ShownKey[0] && !strcmp(ShownKey, KdSessionKeyText));
    CHECK(Terminal.QueryStatus(Text, sizeof(Text)) && strstr(Text, "10.77.0.100 to 192.0.2.7"));
    /* The cable still gets the log, and still types */
    Terminal.Write("crash\n", 6);
    Wait(1);
    CHECK(Cable == 11);
    KdSessionBroadcastInput((const UCHAR *)"k", 1);
    CHECK(Terminal.Read((PUCHAR)Text) && Text[0] == 'k');
    CHECK(!Other);

    Start("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1 CRASH_RELAY=1 HOST_NAME=kd.example.org");
    Crashed = TRUE;
    Wait(20);
    CHECK(Hello >= 5 && !strcmp(DnsName, "kd.example.org"));

    /* The isolated entry and a plain cable never leave the cable */
    Start("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1 SANPOLICY=OFFLINEALL");
    Crashed = TRUE;
    Terminal.Write("crash\n", 6);
    Wait(20);
    CHECK(Cable == 6 && !Dhcp && !Dns && !Hello && !Other && !KeysShown);
    Start("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1 CRASH_RELAY=0");
    Crashed = TRUE;
    Wait(20);
    CHECK(!Dhcp && !Hello && !KeysShown);

    /* Remote assistance starts without waiting for the network, and joins when the network is there */
    Before = Counter;
    Start("DEBUG DEBUGPORT=NET");
    CHECK(Counter - Before < 100000);
    CHECK(!Dhcp && !KeysShown && !Terminal.QueryKey(Text, sizeof(Text)));
    RouterAnswers = FALSE;
    Run(60);
    CHECK(!KeysShown && !Taken);
    RouterAnswers = TRUE;
    Run(20);
    CHECK(KdIpAddress == CLIENT && Hello && KeysShown == 1 && !Cable);
    CHECK(!(HelloFlags & KDS_HELLO_CRASHED));

    /* A cable plugged in later, and then moved to another network */
    Start("DEBUG DEBUGPORT=NET");
    KdNicLinkState = 0;
    Run(60);
    CHECK(!Dhcp && !Taken);
    KdNicLinkState = 1;
    Run(5);
    CHECK(Dhcp == 2 && KeysShown == 1);
    KdNicLinkState = 0;
    Run(1);
    CHECK(KdIpAddress == CLIENT);
    KdNicLinkState = 1;
    Run(5);
    CHECK(Dhcp == 4 && KeysShown == 1);

    /* Crashed without a network: it tries the other adapters until one reaches the relay, then stays */
    Start("DEBUG DEBUGPORT=NET");
    RouterAnswers = FALSE;
    Crashed = TRUE;
    Wait(10);
    CHECK(!Taken);
    Wait(40);
    CHECK(Taken == 2 && Asked == 1 && Hello && KeysShown == 1);
    Wait(60);
    CHECK(Taken == 2);
    Start("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1 CRASH_RELAY=1");
    KdNicLinkState = 0;
    Crashed = TRUE;
    Wait(40);
    CHECK(Taken == 2 && Hello && KeysShown == 1);

    /* No adapter at boot: there is nothing to share with the system, and the crash finds one */
    HaveNone = TRUE;
    Start("DEBUG DEBUGPORT=NET");
    CHECK(Terminal.QueryStatus(Text, sizeof(Text)) && strstr(Text, "no usable network card"));
    Run(5);
    CHECK(!Taken);
    Crashed = TRUE;
    Wait(30);
    CHECK(Taken == 2 && Hello && KeysShown == 1);
    HaveNone = FALSE;

    /* The debugger moves to another adapter while the system runs: the address of the old one is worth nothing there */
    Start("DEBUG DEBUGPORT=NET");
    Run(5);
    CHECK(Dhcp == 2 && KdIpAddress == CLIENT && !KdNetWantsAdapter());
    NewAdapter = TRUE;
    RouterAnswers = FALSE;
    Run(1);
    CHECK(!KdIpAddress && KdNetWantsAdapter());
    RouterAnswers = TRUE;
    Run(20);
    CHECK(KdIpAddress == CLIENT && KeysShown == 1 && !KdNetWantsAdapter());

    /* A network that gives an address and does not reach the host */
    NoInternet = TRUE;
    Start("DEBUG DEBUGPORT=NET");
    Run(3);
    CHECK(KdIpAddress == CLIENT && Dns && !KdNetWantsAdapter());
    Run(5);
    CHECK(KdNetWantsAdapter() && !Hello && !KeysShown);
    Crashed = TRUE;
    Wait(30);
    CHECK(Taken >= 2 && !Hello);
    NoInternet = FALSE;
    Wait(30);
    CHECK(Hello && KeysShown == 1);

    /* A cable that has a link and no address may carry a cable debugger */
    Start("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1 CRASH_RELAY=1");
    RouterAnswers = FALSE;
    Crashed = TRUE;
    Wait(60);
    CHECK(!Taken && !KeysShown);
    Start("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1");
    KdNicLinkState = 0;
    Crashed = TRUE;
    Wait(60);
    CHECK(!Taken && !Asked && !Dhcp);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
