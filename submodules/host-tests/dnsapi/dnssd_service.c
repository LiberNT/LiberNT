/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the DNS-SD registration thread of the DNS API against scripted events
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "dll/win32/dnsapi/precomp.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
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
SOCKET WSAAPI socket(int Family, int Type, int Protocol) { return 4; }
int WSAAPI closesocket(SOCKET Socket) { return 0; }
int WSAAPI bind(SOCKET Socket, const struct sockaddr *Address, int Length) { return 0; }
int WSAAPI setsockopt(SOCKET Socket, int Level, int Name, const char *Value, int Length)
{
    if (Level == IPPROTO_IP && Name == IP_ADD_MEMBERSHIP && Joins < 8)
        Joined[Joins++] = ((const struct ip_mreq *)Value)->imr_interface.s_addr;
    return 0;
}
int WSAAPI WSAEventSelect(SOCKET Socket, WSAEVENT Event, LONG Events) { SocketEvent = (EVENT *)Event; return 0; }
u_short WSAAPI htons(u_short Value) { return __builtin_bswap16(Value); }
u_long WSAAPI htonl(u_long Value) { return __builtin_bswap32(Value); }

int WSAAPI sendto(SOCKET Socket, const char *Data, int Length, int Flags, const struct sockaddr *To,
                  int ToLength)
{
    const unsigned char *Message = (const unsigned char *)Data;

    Sends++;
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

int WSAAPI recvfrom(SOCKET Socket, char *Data, int Length, int Flags, struct sockaddr *From, int *FromLength)
{
    struct sockaddr_in *Address = (struct sockaddr_in *)From;

    memset(Address, 0, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_port = htons(InjectPort);
    Address->sin_addr.s_addr = InjectAddress;
    memcpy(Data, Inject, InjectLength);
    return InjectLength;
}

ULONG WINAPI GetAdaptersAddresses(ULONG Family, ULONG Flags, PVOID Reserved, PIP_ADAPTER_ADDRESSES Adapters,
                                  PULONG Size)
{
    static IP_ADAPTER_UNICAST_ADDRESS Unicast[2];
    static struct sockaddr_in Address[2];
    int i, Count = Ethernet ? 2 : 1;

    if (!Armed)
        EnumeratedUnarmed++;

    memset(Adapters, 0, Count * sizeof(*Adapters));
    for (i = 0; i < Count; i++)
    {
        Address[i].sin_addr.s_addr = i ? ETHERNET : LOOPBACK;
        Unicast[i].Address.lpSockaddr = (struct sockaddr *)&Address[i];
        Adapters[i].IfIndex = i + 1;
        Adapters[i].IfType = i ? IF_TYPE_ETHERNET_CSMACD : IF_TYPE_SOFTWARE_LOOPBACK;
        Adapters[i].OperStatus = IfOperStatusUp;
        Adapters[i].FirstUnicastAddress = &Unicast[i];
        Adapters[i].Next = i + 1 < Count ? &Adapters[i + 1] : NULL;
    }
    return NO_ERROR;
}

DWORD WINAPI GetBestInterface(IPAddr Address, PDWORD Index) { *Index = 2; return NO_ERROR; }

DWORD WINAPI GetIpAddrTable(PMIB_IPADDRTABLE Table, PULONG Size, BOOL Order)
{
    Table->dwNumEntries = Ethernet ? 2 : 1;
    memset(Table->table, 0, Table->dwNumEntries * sizeof(Table->table[0]));
    Table->table[0].dwAddr = LOOPBACK;
    Table->table[0].dwMask = ADDRESS(255, 0, 0, 0);
    Table->table[0].dwIndex = 1;
    if (Ethernet)
    {
        Table->table[1].dwAddr = ETHERNET;
        Table->table[1].dwMask = ADDRESS(255, 255, 255, 0);
        Table->table[1].dwIndex = 2;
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
    InjectLength = 0;
    SocketEvent = AddressEvent = NULL;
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

    return HOST_CHECK_DONE();
}
