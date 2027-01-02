/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the DNS-SD registration thread of the DNS API against scripted events
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "dll/win32/dnsapi/precomp.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <iphlpapi.h>
#include <netioapi.h>
#undef CreateEvent
#include "dll/win32/dnsapi/dnssd.c"
#include "dll/win32/dnsapi/mdns.c"
#include <hostcheck.h>
#include <setjmp.h>
#include <string.h>

#define ADDRESS(a, b, c, d) ((ULONG)(a) | ((ULONG)(b) << 8) | ((ULONG)(c) << 16) | ((ULONG)(d) << 24))
#define LOOPBACK ADDRESS(127, 0, 0, 1)
#define ETHERNET ADDRESS(192, 0, 2, 10)
#define PEER     ADDRESS(192, 0, 2, 20)
#define OFFLINK  ADDRESS(203, 0, 113, 5)
#define SECOND   ADDRESS(198, 51, 100, 10)
#define ALIAS    ADDRESS(10, 0, 0, 10)
#define ALIASPEER ADDRESS(10, 0, 0, 20)
#define GROUP4   ADDRESS(224, 0, 0, 251)
#define SOCKET4  4
#define SOCKET6  6

typedef struct { int Signaled; } EVENT;

static jmp_buf ThreadExit;
static LPTHREAD_START_ROUTINE Starts[8];
static PVOID Parameters[8];
static int Threads;
static EVENT *SocketEvent, *AddressEvent;
static ULONGLONG Clock;
static int Waits, Sends, Probes, Goodbyes, Answers, Joins, Pins;
static ULONG Joined[8];
static int Ethernet = 1;
static int Armed, EnumeratedUnarmed;

static unsigned char Inject[MDNS_MAX_MESSAGE];
static int InjectLength;
static USHORT InjectPort;
static ULONG InjectAddress;

static ULONG InjectDestination, InjectIndex;
static int InjectPending, Pending6;
static int Tunnel, TwoPrefixes;
static UCHAR Source6[16];
static ULONG LastTo;
static PUNICAST_IPADDRESS_CHANGE_CALLBACK ChangeCallback;
static ADDRESS_FAMILY ChangeFamily;
static int TwoCards, Ipv6, Sends6, Joins6, Answers6;
static ULONG MulticastIf, AnswerIf;
static EVENT *Socket6Event;

static void (*IdleHook)(void);
static void (*WaitHook)(void);
static void (*SendHook)(void);
static void (*ReleaseSharedHook)(void);

static struct
{
    int Calls;
    DWORD Status;
    WCHAR Name[200];
} Results[4];

void *NTAPI RtlAllocateHeap(void *Heap, DWORD Flags, SIZE_T Size)
{
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Size) : malloc(Size);
}
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return RtlAllocateHeap(Heap, Flags, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Data) { free(Data); return TRUE; }
HANDLE WINAPI GetProcessHeap(void) { return NULL; }
void WINAPI SetLastError(DWORD Error) { }
DWORD WINAPI GetLastError(void) { return ERROR_GEN_FAILURE; }

int WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWCH In, int InLength, LPSTR Out, int Size,
                               LPCCH Default, LPBOOL Used)
{
    int i;

    for (i = 0; InLength < 0 || i < InLength; i++)
    {
        if (Out)
            Out[i] = (char)In[i];
        if (InLength < 0 && !In[i])
            return i + 1;
    }
    return i;
}

int WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCCH In, int InLength, LPWSTR Out, int Size)
{
    int i = 0;

    do
    {
        if (Out)
            Out[i] = (unsigned char)In[i];
    } while (In[i++]);
    return i;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL Initial, LPCWSTR Name)
{
    return calloc(1, sizeof(EVENT));
}
BOOL WINAPI SetEvent(HANDLE Event) { ((EVENT *)Event)->Signaled = 1; return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
ULONGLONG WINAPI GetTickCount64(void) { return Clock; }

DWORD WINAPI WaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout)
{
    DWORD i;

    if (++Waits > 5000)
        ((EVENT *)Handles[0])->Signaled = 1;
    if (WaitHook)
        WaitHook();
    for (i = 0; i < Count; i++)
    {
        EVENT *Event = Handles[i];

        if (Event->Signaled)
        {
            if (i)
                Event->Signaled = 0;
            Clock += 1;
            return WAIT_OBJECT_0 + i;
        }
    }
    if (Timeout != INFINITE)
    {
        Clock += Timeout;
        return WAIT_TIMEOUT;
    }
    if (IdleHook)
        IdleHook();
    else
        ((EVENT *)Handles[0])->Signaled = 1;
    for (i = 0; i < Count; i++)
    {
        EVENT *Event = Handles[i];

        if (Event->Signaled)
        {
            if (i)
                Event->Signaled = 0;
            return WAIT_OBJECT_0 + i;
        }
    }
    ((EVENT *)Handles[0])->Signaled = 1;
    return WAIT_OBJECT_0;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Attributes, SIZE_T Stack, LPTHREAD_START_ROUTINE Start,
                           LPVOID Parameter, DWORD Flags, LPDWORD Id)
{
    Starts[Threads] = Start;
    Parameters[Threads] = Parameter;
    Threads++;
    return (HANDLE)1;
}
BOOL WINAPI QueueUserWorkItem(LPTHREAD_START_ROUTINE Start, PVOID Parameter, ULONG Flags)
{
    return CreateThread(NULL, 0, Start, Parameter, 0, NULL) != NULL;
}
BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module)
{
    Pins++;
    *Module = (HMODULE)1;
    return TRUE;
}
BOOL WINAPI FreeLibrary(HMODULE Module) { Pins--; return TRUE; }
void WINAPI FreeLibraryAndExitThread(HMODULE Module, DWORD Code)
{
    Pins--;
    longjmp(ThreadExit, 1);
}

void WINAPI InitializeSRWLock(PSRWLOCK Lock) { }
void WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
void WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { }

static void Release(void (**Hook)(void))
{
    void (*Run)(void) = *Hook;

    *Hook = NULL;
    if (Run)
        Run();
}
void WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
void WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { Release(&ReleaseSharedHook); }

int WSAAPI WSAStartup(WORD Version, LPWSADATA Data) { return 0; }
int WSAAPI WSACleanup(void) { return 0; }
SOCKET WSAAPI socket(int Family, int Type, int Protocol)
{
    if (Family == AF_INET6)
        return Ipv6 ? SOCKET6 : INVALID_SOCKET;
    return SOCKET4;
}
int WSAAPI closesocket(SOCKET Socket) { return 0; }
int WSAAPI bind(SOCKET Socket, const struct sockaddr *Address, int Length) { return 0; }
int WSAAPI setsockopt(SOCKET Socket, int Level, int Name, const char *Value, int Length)
{
    if (Socket == SOCKET4 && Level == IPPROTO_IP && Name == IP_ADD_MEMBERSHIP && Joins < 8)
        Joined[Joins++] = ((const struct ip_mreq *)Value)->imr_interface.s_addr;
    if (Socket == SOCKET4 && Level == IPPROTO_IP && Name == IP_MULTICAST_IF)
        MulticastIf = ((const struct in_addr *)Value)->s_addr;
    if (Socket == SOCKET6 && Level == IPPROTO_IPV6 && Name == IPV6_ADD_MEMBERSHIP)
        Joins6++;
    return 0;
}
int WSAAPI WSAEventSelect(SOCKET Socket, WSAEVENT Event, LONG Events)
{
    if (Socket == SOCKET6)
        Socket6Event = (EVENT *)Event;
    else
        SocketEvent = (EVENT *)Event;
    return 0;
}
u_short WSAAPI htons(u_short Value) { return __builtin_bswap16(Value); }
u_long WSAAPI htonl(u_long Value) { return __builtin_bswap32(Value); }

int WSAAPI sendto(SOCKET Socket, const char *Data, int Length, int Flags, const struct sockaddr *To,
                  int ToLength)
{
    const unsigned char *Message = (const unsigned char *)Data;

    if (Socket == SOCKET6)
    {
        Sends6++;
        if ((Message[2] & 0x80) && (Read16(Message + 6) != 3 || Read16(Message + 10)))
            Answers6++;
        return Length;
    }
    Sends++;
    if ((Message[2] & 0x80) && (Read16(Message + 6) != 3 || Read16(Message + 10)))
    {
        AnswerIf = MulticastIf;
        LastTo = ((const struct sockaddr_in *)To)->sin_addr.s_addr;
    }
    if (!(Message[2] & 0x80))
        Probes++;
    else if (Read16(Message + 6) == 3 && !Read16(Message + 10))
        Goodbyes++;
    else
        Answers++;
    if (SendHook)
        SendHook();
    return Length;
}

static int
Take(char *Data, struct sockaddr *From)
{
    struct sockaddr_in *Address = (struct sockaddr_in *)From;

    if (!InjectPending)
        return SOCKET_ERROR;
    InjectPending = 0;
    memset(Address, 0, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_port = htons(InjectPort);
    Address->sin_addr.s_addr = InjectAddress;
    memcpy(Data, Inject, InjectLength);
    return InjectLength;
}

int WSAAPI recvfrom(SOCKET Socket, char *Data, int Length, int Flags, struct sockaddr *From, int *FromLength)
{
    return Socket == SOCKET4 ? Take(Data, From) : SOCKET_ERROR;
}

static int PASCAL
ReceiveMessage(SOCKET Socket, LPWSAMSG Message, LPDWORD Received, LPWSAOVERLAPPED Overlapped,
               LPWSAOVERLAPPED_COMPLETION_ROUTINE Completion)
{
    WSACMSGHDR *Header = (WSACMSGHDR *)Message->Control.buf;
    IN_PKTINFO *Packet = (IN_PKTINFO *)WSA_CMSG_DATA(Header);
    int Length;

    if (Socket == SOCKET6 && Pending6)
    {
        struct sockaddr_in6 *From6 = (struct sockaddr_in6 *)Message->name;
        IN6_PKTINFO *Packet6 = (IN6_PKTINFO *)WSA_CMSG_DATA(Header);

        Pending6 = 0;
        memset(From6, 0, sizeof(*From6));
        From6->sin6_family = AF_INET6;
        From6->sin6_port = htons(InjectPort);
        memcpy(From6->sin6_addr.s6_addr, Source6, sizeof(Source6));
        memcpy(Message->lpBuffers[0].buf, Inject, InjectLength);
        *Received = InjectLength;
        memset(Packet6, 0, sizeof(*Packet6));
        Packet6->ipi6_addr.s6_addr[0] = 0xff;
        Packet6->ipi6_addr.s6_addr[1] = 0x02;
        Packet6->ipi6_addr.s6_addr[15] = 0xfb;
        Packet6->ipi6_ifindex = InjectIndex;
        Header->cmsg_len = WSA_CMSG_LEN(sizeof(*Packet6));
        Header->cmsg_level = IPPROTO_IPV6;
        Header->cmsg_type = IPV6_PKTINFO;
        Message->Control.len = WSA_CMSG_SPACE(sizeof(*Packet6));
        return 0;
    }
    if (Socket != SOCKET4)
        return SOCKET_ERROR;
    Length = Take(Message->lpBuffers[0].buf, Message->name);
    if (Length == SOCKET_ERROR)
        return SOCKET_ERROR;
    *Received = Length;
    Header->cmsg_len = WSA_CMSG_LEN(sizeof(*Packet));
    Header->cmsg_level = IPPROTO_IP;
    Header->cmsg_type = IP_PKTINFO;
    Packet->ipi_addr.s_addr = InjectDestination;
    Packet->ipi_ifindex = InjectIndex;
    Message->Control.len = WSA_CMSG_SPACE(sizeof(*Packet));
    return 0;
}

int WSAAPI WSAIoctl(SOCKET Socket, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize,
                    LPDWORD Bytes, LPWSAOVERLAPPED Overlapped,
                    LPWSAOVERLAPPED_COMPLETION_ROUTINE Completion)
{
    *(LPFN_WSARECVMSG *)Out = ReceiveMessage;
    *Bytes = sizeof(LPFN_WSARECVMSG);
    return 0;
}

ULONG WINAPI GetAdaptersAddresses(ULONG Family, ULONG Flags, PVOID Reserved, PIP_ADAPTER_ADDRESSES Adapters,
                                  PULONG Size)
{
    static IP_ADAPTER_UNICAST_ADDRESS Unicast[3], Extra, Alias;
    static struct sockaddr_in Address[3], AliasAddress;
    static struct sockaddr_in6 Link;
    int i, Count = Ethernet ? (TwoCards ? 3 : 2) : 1;
    const ULONG Values[3] = { LOOPBACK, ETHERNET, SECOND };

    if (!Armed)
        EnumeratedUnarmed++;

    memset(Adapters, 0, Count * sizeof(*Adapters));
    for (i = 0; i < Count; i++)
    {
        Address[i].sin_family = AF_INET;
        Address[i].sin_addr.s_addr = Values[i];
        memset(&Unicast[i], 0, sizeof(Unicast[i]));
        Unicast[i].Address.lpSockaddr = (struct sockaddr *)&Address[i];
        Unicast[i].OnLinkPrefixLength = i ? 24 : 8;
        Adapters[i].IfIndex = i + 1;
        Adapters[i].Ipv6IfIndex = i + 1;
        Adapters[i].IfType = i ? IF_TYPE_ETHERNET_CSMACD : IF_TYPE_SOFTWARE_LOOPBACK;
        Adapters[i].OperStatus = IfOperStatusUp;
        Adapters[i].FirstUnicastAddress = &Unicast[i];
        Adapters[i].Next = i + 1 < Count ? &Adapters[i + 1] : NULL;
    }
    if (Ipv6 && Count > 1)
    {
        Link.sin6_family = AF_INET6;
        Link.sin6_addr.s6_addr[0] = 0xfe;
        Link.sin6_addr.s6_addr[1] = 0x80;
        Link.sin6_addr.s6_addr[15] = 1;
        memset(&Extra, 0, sizeof(Extra));
        Extra.Address.lpSockaddr = (struct sockaddr *)&Link;
        Extra.OnLinkPrefixLength = 64;
        Unicast[1].Next = &Extra;
    }
    if (TwoPrefixes && Count > 1)
    {
        static IP_ADAPTER_UNICAST_ADDRESS Prefix[2];
        static struct sockaddr_in6 Address6[2];

        for (i = 0; i < 2; i++)
        {
            memset(&Address6[i], 0, sizeof(Address6[i]));
            memset(&Prefix[i], 0, sizeof(Prefix[i]));
            Address6[i].sin6_family = AF_INET6;
            Address6[i].sin6_addr.s6_addr[0] = 0xfd;
            Address6[i].sin6_addr.s6_addr[3] = (UCHAR)(i + 1);
            Address6[i].sin6_addr.s6_addr[15] = 1;
            Prefix[i].Address.lpSockaddr = (struct sockaddr *)&Address6[i];
            Prefix[i].OnLinkPrefixLength = 64;
        }
        Prefix[0].Next = &Prefix[1];
        Extra.Next = &Prefix[0];
    }
    if (Tunnel && Count > 1)
    {
        static struct sockaddr_in6 Global;

        memset(&Global, 0, sizeof(Global));
        Global.sin6_family = AF_INET6;
        Global.sin6_addr.s6_addr[0] = 0xfd;
        Unicast[1].Address.lpSockaddr = (struct sockaddr *)&Global;
        Unicast[1].Next = NULL;
    }
    if (TwoCards && Count > 2)
    {
        AliasAddress.sin_family = AF_INET;
        AliasAddress.sin_addr.s_addr = ALIAS;
        memset(&Alias, 0, sizeof(Alias));
        Alias.Address.lpSockaddr = (struct sockaddr *)&AliasAddress;
        Alias.OnLinkPrefixLength = 24;
        Unicast[2].Next = &Alias;
    }
    return NO_ERROR;
}

DWORD WINAPI GetBestInterface(IPAddr Address, PDWORD Index) { *Index = 2; return NO_ERROR; }

DWORD WINAPI GetIpAddrTable(PMIB_IPADDRTABLE Table, PULONG Size, BOOL Order)
{
    const ULONG Values[4] = { LOOPBACK, ETHERNET, SECOND, ALIAS };
    const ULONG Indexes[4] = { 1, 2, 3, 3 };
    int i;

    Table->dwNumEntries = Ethernet ? (TwoCards ? 4 : 2) : 1;
    memset(Table->table, 0, Table->dwNumEntries * sizeof(Table->table[0]));
    for (i = 0; i < (int)Table->dwNumEntries; i++)
    {
        Table->table[i].dwAddr = Values[i];
        Table->table[i].dwMask = i ? ADDRESS(255, 255, 255, 0) : ADDRESS(255, 0, 0, 0);
        Table->table[i].dwIndex = Indexes[i];
    }
    return NO_ERROR;
}

DWORD WINAPI NotifyAddrChange(PHANDLE Handle, LPOVERLAPPED Overlapped)
{
    AddressEvent = (EVENT *)Overlapped->hEvent;
    Armed = 1;
    return ERROR_IO_PENDING;
}
BOOL WINAPI CancelIPChangeNotify(LPOVERLAPPED Overlapped) { return TRUE; }

DWORD WINAPI NotifyUnicastIpAddressChange(ADDRESS_FAMILY Family, PUNICAST_IPADDRESS_CHANGE_CALLBACK Callback,
                                          PVOID Context, BOOLEAN Initial, HANDLE *Handle)
{
    AddressEvent = (EVENT *)Context;
    ChangeCallback = Callback;
    ChangeFamily = Family;
    Armed = 1;
    *Handle = (HANDLE)1;
    return NO_ERROR;
}
DWORD WINAPI CancelMibChangeNotify2(HANDLE Handle) { ChangeCallback = NULL; return NO_ERROR; }

static VOID WINAPI
Completed(DWORD Status, PVOID Context, PDNS_SERVICE_INSTANCE Instance)
{
    int Slot = (int)(ULONG_PTR)Context, i = 0;

    Results[Slot].Calls++;
    Results[Slot].Status = Status;
    Results[Slot].Name[0] = 0;
    if (Instance)
    {
        do
            Results[Slot].Name[i] = Instance->pszInstanceName[i];
        while (Instance->pszInstanceName[i++]);
    }
    DnsServiceFreeInstance(Instance);
}

static DNS_SERVICE_REGISTER_REQUEST Requests[4];
static DNS_SERVICE_CANCEL Cancel;

static void
Reset(const char *Name)
{
    static WCHAR Wide[200];
    static PCWSTR Keys[] = { L"k" }, Values[] = { L"v" };
    int i = 0;

    while (Registrations.Flink != &Registrations)
        RemoveEntryList(Registrations.Flink);
    do
        Wide[i] = (unsigned char)Name[i];
    while (Name[i++]);

    memset(Results, 0, sizeof(Results));
    Threads = Waits = Sends = Probes = Goodbyes = Answers = Joins = Pins = 0;
    Clock = 0;
    Armed = EnumeratedUnarmed = 0;
    Ethernet = 1;
    InjectLength = InjectPending = Pending6 = 0;
    Tunnel = TwoPrefixes = 0;
    LastTo = 0;
    ChangeCallback = NULL;
    memset(Source6, 0, sizeof(Source6));
    Source6[0] = 0xfe;
    Source6[1] = 0x80;
    Source6[15] = 2;
    InjectDestination = GROUP4;
    InjectIndex = 2;
    TwoCards = Ipv6 = Sends6 = Joins6 = Answers6 = 0;
    MulticastIf = AnswerIf = 0;
    SocketEvent = Socket6Event = AddressEvent = NULL;
    IdleHook = WaitHook = SendHook = ReleaseSharedHook = NULL;
    for (i = 0; i < 4; i++)
    {
        DnsServiceFreeInstance(Requests[i].pServiceInstance);
        Requests[i].Version = 1;
        Requests[i].pServiceInstance =
            DnsServiceConstructInstance(Wide, L"h.local", NULL, NULL, 1000, 0, 0, 1, Keys, Values);
        Requests[i].pRegisterCompletionCallback = Completed;
        Requests[i].pQueryContext = (PVOID)(ULONG_PTR)i;
    }
}

static void
Run(int Thread)
{
    if (!setjmp(ThreadExit))
        Starts[Thread](Parameters[Thread]);
}

static void
Deliver(const void *Message, int Length, ULONG Address, USHORT Port)
{
    memcpy(Inject, Message, Length);
    InjectLength = Length;
    InjectAddress = Address;
    InjectPort = Port;
    InjectPending = 1;
    if (SocketEvent)
        SocketEvent->Signaled = 1;
}

/* The socket stays readable: every wait finds it signaled */
static void
Flood(void)
{
    static const unsigned char Nothing[12];

    Deliver(Nothing, sizeof(Nothing), PEER, MDNS_PORT);
}

static const unsigned char Query[] =
    "\0\0\0\0\0\1\0\0\0\0\0\0\2_t\4_tcp\5local\0\0\x0c\0\1";

static ULONG QueryFrom;
static int AnswersBefore, Idles;
static USHORT AskPort = MDNS_PORT;

static void
AskOnce(void)
{
    if (!Idles++)
    {
        AnswersBefore = Answers;
        Clock += 2000;
        Deliver(Query, sizeof(Query) - 1, QueryFrom, AskPort);
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static void
Peer(BOOL Goodbye, USHORT Port)
{
    static unsigned char Message[MDNS_MAX_MESSAGE];
    MDNS_SERVICE Other = { "Dev._t._tcp.local", "h.local", NULL, NULL, 999, 0, 0, 0, NULL, NULL };
    int Length = MdnsBuildAnnouncement(&Other, Goodbye, Message, sizeof(Message));

    Deliver(Message, Length, PEER, Port);
}

static int PeerWaits;
static BOOL PeerGoodbye;
static USHORT PeerPort;

static void
PeerOnce(void)
{
    if (++PeerWaits == 2)
        Peer(PeerGoodbye, PeerPort);
}

static void
PlugEthernet(void)
{
    if (!Idles++)
    {
        Ethernet = 1;
        Joins = 0;
        AnswersBefore = Answers;
        if (AddressEvent)
            AddressEvent->Signaled = 1;
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static int JoinsAfterChange;

static void
FloodAndChange(void)
{
    static const unsigned char Nothing[12];

    Deliver(Nothing, sizeof(Nothing), PEER, MDNS_PORT);
    if (Waits == 1 && AddressEvent)
    {
        Joins = 0;
        AddressEvent->Signaled = 1;
    }
    if (Waits == 10)
        JoinsAfterChange = Joins;
}

static void
Ask(ULONG From, USHORT Port)
{
    Reset("Dev._t._tcp.local");
    DnsServiceRegister(&Requests[0], NULL);
    Idles = 0;
    QueryFrom = From;
    AskPort = Port;
    IdleHook = AskOnce;
    Run(0);
}

/* Registers with one more property whose value has Length bytes */
static DWORD
RegisterText(int Thread, int Length)
{
    static WCHAR Big[256], Value[256];
    static PCWSTR Keys[40], Values[40];
    DWORD Status;
    int i;

    for (i = 0; i < 255; i++)
        Big[i] = 'v';
    Big[253] = 0;
    for (i = 0; i < Length; i++)
        Value[i] = 'w';
    Value[Length] = 0;
    for (i = 0; i < 40; i++)
    {
        Keys[i] = L"k";
        Values[i] = Big;
    }
    Values[34] = Value;

    DnsServiceFreeInstance(Requests[Thread].pServiceInstance);
    Requests[Thread].pServiceInstance = DnsServiceConstructInstance(L"Dev._t._tcp.local", L"h.local", NULL,
                                                                    NULL, 1000, 0, 0, 35, Keys, Values);
    Status = DnsServiceRegister(&Requests[Thread], NULL);
    return Status;
}

static void
CancelAtAnnouncement(void)
{
    if (Probes == 3 && Answers == 1)
    {
        SendHook = NULL;
        DnsServiceRegisterCancel(&Cancel);
    }
}

static void
RegisterAgain(void)
{
    DnsServiceRegister(&Requests[1], NULL);
}

static int ProbesBefore;

static void
ConflictOnce(void)
{
    if (!Idles++)
    {
        ProbesBefore = Probes;
        Clock += 2000;
        Peer(FALSE, MDNS_PORT);
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static void
RunIdle(void (*Hook)(void))
{
    Idles = 0;
    IdleHook = Hook;
    DnsServiceRegister(&Requests[0], NULL);
    Run(0);
}

static ULONGLONG ContestedAt, ProbedAt;
static int Contested;

static void
NextProbe(void)
{
    SendHook = NULL;
    ProbedAt = Clock;
}

/* A rival probes the same name with SRV data that sorts after ours */
static void
ContestOnce(void)
{
    static unsigned char Message[MDNS_MAX_MESSAGE];
    MDNS_SERVICE Rival = { "Dev._t._tcp.local", "z.local", NULL, NULL, 2000, 0, 0, 0, NULL, NULL };

    if (Probes == 1 && !Contested++)
    {
        ContestedAt = Clock;
        Deliver(Message, MdnsBuildProbe(&Rival, Message, sizeof(Message)), PEER, MDNS_PORT);
        SendHook = NextProbe;
    }
}

static unsigned char Known[MDNS_MAX_MESSAGE];
static int KnownLength;

static void
AskKnown(void)
{
    if (!Idles++)
    {
        AnswersBefore = Answers;
        Clock += 2000;
        Deliver(Known, KnownLength, PEER, MDNS_PORT);
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static void
AskAtOnce(void)
{
    if (!Idles++)
    {
        AnswersBefore = Answers;
        Deliver(Query, sizeof(Query) - 1, PEER, MDNS_PORT);
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static void
PendingOnce(void)
{
    if (InjectPending && SocketEvent)
    {
        SocketEvent->Signaled = 1;
        WaitHook = NULL;
    }
}

static WCHAR Seen[200];

static void
StopAndNote(void)
{
    wcscpy(Seen, ((PREGISTRATION)Parameters[0])->Instance->pszInstanceName);
    SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
}

/* One announcement of a dual-stack peer arrives once per family */
static void
DualConflict(void)
{
    if (!Idles++)
    {
        Clock += 2000;
        Peer(FALSE, MDNS_PORT);
        Pending6 = 1;
    }
    else
    {
        StopAndNote();
    }
}

static int GoodbyesBefore;

static void
StopWhileProbing(void)
{
    SendHook = NULL;
    GoodbyesBefore = Goodbyes;
    SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
}

static void
ConflictThenStop(void)
{
    if (!Idles++)
    {
        Clock += 2000;
        Peer(FALSE, MDNS_PORT);
        SendHook = StopWhileProbing;
    }
}

static const unsigned char UnicastQuery[] =
    "\0\0\0\0\0\1\0\0\0\0\0\0\2_t\4_tcp\5local\0\0\x0c\x80\1";

static void
AskUnicast(void)
{
    if (!Idles++)
    {
        AnswersBefore = Answers;
        Deliver(UnicastQuery, sizeof(UnicastQuery) - 1, QueryFrom, MDNS_PORT);
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static void
AskUnicastLate(void)
{
    if (!Idles++)
    {
        AnswersBefore = Answers;
        Clock += 40000;
        Deliver(UnicastQuery, sizeof(UnicastQuery) - 1, PEER, MDNS_PORT);
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static int Answers6Before;

static void
AskFromSecondPrefix(void)
{
    if (!Idles++)
    {
        Answers6Before = Answers6;
        Source6[0] = 0xfd;
        Source6[1] = 0;
        Source6[3] = 2;
        Source6[15] = 5;
        Deliver(Query, sizeof(Query) - 1, PEER, 40000);
        InjectPending = 0;
        Pending6 = 1;
        if (Socket6Event)
            Socket6Event->Signaled = 1;
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

/* An IPv6 address appears, which the IPv4 table notification does not report */
static void
AddAddress6(void)
{
    if (!Idles++)
    {
        Joins6 = 0;
        if (ChangeCallback)
            ChangeCallback(AddressEvent, NULL, MibAddInstance);
    }
    else
    {
        SetEvent(((PREGISTRATION)Parameters[0])->StopEvent);
    }
}

static int
LabelLength(const WCHAR *Name)
{
    int i;

    for (i = 0; Name[i] && !(Name[i] == '.' && Name[i + 1] == '_'); i++)
        ;
    return i;
}

int main(void)
{
    static const char Long[] =
        "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij12._t._tcp.local";

    Reset("Dev._t._tcp.local");
    HOST_CHECK(DnsServiceRegister(&Requests[0], NULL) == DNS_REQUEST_PENDING);
    WaitHook = Flood;
    Run(0);
    HOST_CHECK(Probes > 0);
    HOST_CHECK(Results[0].Calls == 1);
    HOST_CHECK(Results[0].Status == ERROR_SUCCESS);

    Reset(Long);
    DnsServiceRegister(&Requests[0], NULL);
    DnsServiceRegister(&Requests[1], NULL);
    Sends = 0;
    Run(1);
    HOST_CHECK(Results[1].Status == ERROR_SUCCESS);
    HOST_CHECK(LabelLength(Results[1].Name) <= 63);
    HOST_CHECK(Sends > 0);

    Reset("Dev._t._tcp.local");
    Ethernet = 0;
    DnsServiceRegister(&Requests[0], NULL);
    Idles = 0;
    IdleHook = PlugEthernet;
    Run(0);
    HOST_CHECK(Joins > 0 && Joined[0] == ETHERNET);
    HOST_CHECK(Answers > AnswersBefore);

    Reset("Dev._t._tcp.local");
    ReleaseSharedHook = RegisterAgain;
    DnsServiceRegister(&Requests[0], NULL);
    if (Threads < 2)
    {
        ReleaseSharedHook = NULL;
        DnsServiceRegister(&Requests[1], NULL);
    }
    Run(0);
    Run(1);
    HOST_CHECK(wcscmp(Results[0].Name, Results[1].Name) != 0);

    Reset("Dev._t._tcp.local");
    DnsServiceRegister(&Requests[0], NULL);
    PeerWaits = 0;
    PeerGoodbye = TRUE;
    PeerPort = MDNS_PORT;
    WaitHook = PeerOnce;
    Run(0);
    HOST_CHECK(wcscmp(Results[0].Name, L"Dev._t._tcp.local") == 0);

    Reset("Dev._t._tcp.local");
    DnsServiceRegister(&Requests[0], NULL);
    PeerWaits = 0;
    PeerGoodbye = FALSE;
    PeerPort = 40000;
    WaitHook = PeerOnce;
    Run(0);
    HOST_CHECK(wcscmp(Results[0].Name, L"Dev._t._tcp.local") == 0);

    /* A unicast query from another network gets no answer, a multicast one does */
    Ask(OFFLINK, 40000);
    HOST_CHECK(Answers == AnswersBefore);
    Ask(PEER, 40000);
    HOST_CHECK(Answers == AnswersBefore + 1);
    Ask(PEER, MDNS_PORT);
    HOST_CHECK(Answers == AnswersBefore + 1);
    Ask(OFFLINK, MDNS_PORT);
    HOST_CHECK(Answers == AnswersBefore + 1);

    Reset("Dev._t._tcp.local");
    DnsServiceRegister(&Requests[0], NULL);
    HOST_CHECK(Starts[0] != NULL);
    Run(0);
    HOST_CHECK(EnumeratedUnarmed == 0);

    Reset("Dev._t._tcp.local");
    DnsServiceRegister(&Requests[0], NULL);
    JoinsAfterChange = 0;
    WaitHook = FloodAndChange;
    Run(0);
    HOST_CHECK(JoinsAfterChange > 0);

    /* The longest accepted record set still fits after the instance is renamed */
    {
        int Length;

        for (Length = 253; Length >= 0; Length--)
        {
            Reset("Dev._t._tcp.local");
            if (RegisterText(0, Length) == DNS_REQUEST_PENDING)
                break;
        }
        HOST_CHECK(Length >= 0);
        HOST_CHECK(RegisterText(1, Length) == DNS_REQUEST_PENDING);
        Run(1);
        HOST_CHECK(Answers > 0);
    }

    Reset("Dev._t._tcp.local");
    DnsServiceRegister(&Requests[0], &Cancel);
    SendHook = CancelAtAnnouncement;
    Run(0);
    HOST_CHECK(Results[0].Status == ERROR_CANCELLED);
    HOST_CHECK(Goodbyes > 0);

    Reset("Dev._t._tcp.local");
    HOST_CHECK(DnsServiceDeRegister(&Requests[0], NULL) == DNS_REQUEST_PENDING);
    HOST_CHECK(Pins == 1);
    Run(0);
    HOST_CHECK(Pins == 0);
    HOST_CHECK(Results[0].Status == DNS_ERROR_RECORD_DOES_NOT_EXIST);

    /* The answer leaves by the adapter that received the query, on any of its addresses */
    Reset("Dev._t._tcp.local");
    TwoCards = 1;
    QueryFrom = ALIASPEER;
    AskPort = MDNS_PORT;
    InjectIndex = 3;
    RunIdle(AskOnce);
    HOST_CHECK(Answers == AnswersBefore + 1);
    HOST_CHECK(AnswerIf == SECOND);

    /* A unicast response from another network does not contest the name */
    Reset("Dev._t._tcp.local");
    {
        static unsigned char Message[MDNS_MAX_MESSAGE];
        MDNS_SERVICE Other = { "Dev._t._tcp.local", "h.local", NULL, NULL, 999, 0, 0, 0, NULL, NULL };

        DnsServiceRegister(&Requests[0], NULL);
        InjectDestination = ETHERNET;
        Deliver(Message, MdnsBuildAnnouncement(&Other, FALSE, Message, sizeof(Message)), OFFLINK, MDNS_PORT);
        WaitHook = PendingOnce;
        Run(0);
        HOST_CHECK(wcscmp(Results[0].Name, L"Dev._t._tcp.local") == 0);
    }

    /* A conflict after the announcement puts the name back to probing, RFC 6762 section 9 */
    Reset("Dev._t._tcp.local");
    RunIdle(ConflictOnce);
    HOST_CHECK(Probes > ProbesBefore);

    /* The host that loses a simultaneous probe waits one second, RFC 6762 section 8.2 */
    Reset("Dev._t._tcp.local");
    Contested = 0;
    ContestedAt = ProbedAt = 0;
    WaitHook = ContestOnce;
    DnsServiceRegister(&Requests[0], NULL);
    Run(0);
    HOST_CHECK(Contested && ProbedAt >= ContestedAt + 1000);

    /* No answer for a record the querier already holds, RFC 6762 section 7.1 */
    Reset("Dev._t._tcp.local");
    {
        static const unsigned char Held[] =
            "\0\0\0\0\0\1\0\1\0\0\0\0\2_t\4_tcp\5local\0\0\x0c\0\1"
            "\xc0\x0c\0\x0c\0\1\0\0\x11\x94\0\6\3Dev\xc0\x0c";

        memcpy(Known, Held, sizeof(Held) - 1);
        KnownLength = sizeof(Held) - 1;
    }
    RunIdle(AskKnown);
    HOST_CHECK(Answers == AnswersBefore);

    /* A record just multicast is not multicast again within a second, RFC 6762 section 6 */
    Reset("Dev._t._tcp.local");
    RunIdle(AskAtOnce);
    HOST_CHECK(Answers == AnswersBefore);

    Reset("Dev._t._tcp.local");
    Ipv6 = 1;
    DnsServiceRegister(&Requests[0], NULL);
    Run(0);
    HOST_CHECK(Joins6 > 0);
    HOST_CHECK(Sends6 > 0);
    HOST_CHECK(Answers6 > 0);

    Reset("Dev._t._tcp.local");
    Ipv6 = 1;
    RunIdle(DualConflict);
    HOST_CHECK(wcscmp(Seen, L"Dev._t._tcp.local") == 0);

    /* No goodbye for a name that is being probed again */
    Reset("Dev._t._tcp.local");
    GoodbyesBefore = -1;
    RunIdle(ConflictThenStop);
    HOST_CHECK(Goodbyes == GoodbyesBefore);

    /* Deregistering a name takes the registration that holds it now */
    Reset("Dev._t._tcp.local");
    DnsServiceRegister(&Requests[0], NULL);
    DnsServiceRegister(&Requests[1], NULL);
    {
        PREGISTRATION First = Parameters[0], Second = Parameters[1];
        static WCHAR Dev[] = L"Dev._t._tcp.local";

        First->Announced = Second->Announced = TRUE;
        First->Reported = CopyString(Dev);
        HeapFree(GetProcessHeap(), 0, Second->Instance->pszInstanceName);
        Second->Instance->pszInstanceName = CopyString(Dev);
        HeapFree(GetProcessHeap(), 0, First->Instance->pszInstanceName);
        First->Instance->pszInstanceName = CopyString(L"Dev(1)._t._tcp.local");
        DnsServiceDeRegister(&Requests[0], NULL);
        HOST_CHECK(((EVENT *)Second->StopEvent)->Signaled && !((EVENT *)First->StopEvent)->Signaled);
    }

    /* A question for a unicast reply is answered right after the announcement too, RFC 6762 section 5.4 */
    Reset("Dev._t._tcp.local");
    QueryFrom = PEER;
    RunIdle(AskUnicast);
    HOST_CHECK(Answers == AnswersBefore + 1);
    HOST_CHECK(LastTo == PEER);

    Reset("Dev._t._tcp.local");
    QueryFrom = OFFLINK;
    RunIdle(AskUnicast);
    HOST_CHECK(LastTo != OFFLINK);

    /* Records not multicast for a while go to the group, even for a unicast question */
    Reset("Dev._t._tcp.local");
    RunIdle(AskUnicastLate);
    HOST_CHECK(Answers == AnswersBefore + 1);
    HOST_CHECK(LastTo == GROUP4);

    Reset("Dev._t._tcp.local");
    Ipv6 = 1;
    RunIdle(AddAddress6);
    HOST_CHECK(ChangeFamily == AF_UNSPEC);
    HOST_CHECK(Joins6 > 0);

    /* Every prefix of an adapter is on its link */
    Reset("Dev._t._tcp.local");
    Ipv6 = TwoPrefixes = 1;
    RunIdle(AskFromSecondPrefix);
    HOST_CHECK(Answers6 == Answers6Before + 1);

    /* An adapter with no usable address leaves the loopback in use */
    Reset("Dev._t._tcp.local");
    Tunnel = 1;
    DnsServiceRegister(&Requests[0], NULL);
    Run(0);
    HOST_CHECK(Joins > 0 && Joined[0] == LOOPBACK);
    HOST_CHECK(Results[0].Status == ERROR_SUCCESS);

    return HOST_CHECK_DONE();
}
