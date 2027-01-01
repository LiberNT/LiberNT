/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lookups of hosts and services, their errors and what they leave behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval HostTimeval
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef fd_set
#undef select
#undef timeval

#include <ws2_32.h>
#include "dll/win32/ws2_32/src/getxbyxx.c"
#include <hostcheck.h>

#define NO_LIMIT   (-1)
#define UNTOUCHED  0xCC
#define WINDOW     ((HWND)(ULONG_PTR)0x77)
#define MESSAGE    0x405
#define TASK       ((HANDLE)(ULONG_PTR)0x1234)
#define LOOKUP     ((HANDLE)(ULONG_PTR)0x4C)
#define OLD_ERROR  4242
#define LONG_NAME  3000

/* What the name service is asked and what it answers */
static struct
{
    LONG Begins, Open;
    BOOL Unicode;
    DWORD Flags, NameSpace, ProtocolCount;
    GUID Class;
    char Name[LONG_NAME * 2 + 16];
    BOOL HasName;
} Asked;
static struct
{
    DWORD BeginError, NextError;
    const void *Blob;
    ULONG BlobSize;
    const char *Name;
    /* The answer grows by this much, this many times, while it is read; or never says how large it is */
    ULONG Extra, Growths;
    BOOL NoSize;
    LONG FailedBegins;
} Answer;

static LONG Blocks, AllocationsLeft = NO_LIMIT, RequestsLeft = NO_LIMIT;
static DWORD LastError;
static BOOL Started = TRUE, ThreadStarts = TRUE;
static const char *ClusterName, *ComputerName;
static WSTHREAD CallingThread;
static WSPROCESS CallingProcess;
static PVOID ThreadCopy;
static BOOL NoThreadCopy;
static ULONG DialedAddress;
static LONG Dialed;
static const char *DialedName;
static PWSASYNCBLOCK Request;
static HANDLE CancelledTask;
static INT CancelError;

HANDLE WsSockHeap;

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Memory;

    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft > 0)
        AllocationsLeft--;

    Memory = malloc(Size);
    memset(Memory, UNTOUCHED, Size);
    Blocks++;
    return Memory;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    Blocks--;
    free(Memory);
    return TRUE;
}

DWORD WINAPI GetEnvironmentVariableA(LPCSTR Name, LPSTR Buffer, DWORD Size)
{
    HOST_CHECK(!strcmp(Name, "_CLUSTER_NETWORK_NAME_"));
    if (!ClusterName)
        return 0;
    if (strlen(ClusterName) >= Size)
        return strlen(ClusterName) + 1;

    strcpy(Buffer, ClusterName);
    return strlen(Buffer);
}

static void
Widen(WCHAR *To, const char *From)
{
    do
        *To++ = (UCHAR)*From;
    while (*From++);
}

static void
Narrow(char *To, const WCHAR *From)
{
    do
        *To++ = (char)*From;
    while (*From++);
}

DWORD WINAPI GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Buffer, DWORD Size)
{
    char Text[64];

    Narrow(Text, Name);
    HOST_CHECK(!strcmp(Text, "_CLUSTER_NETWORK_NAME_"));
    if (!ClusterName)
        return 0;
    if (strlen(ClusterName) >= Size)
        return strlen(ClusterName) + 1;

    Widen(Buffer, ClusterName);
    return strlen(ClusterName);
}

static BOOL
TellComputerName(LPDWORD Size)
{
    if (!ComputerName)
    {
        *Size = 0;
        LastError = ERROR_GEN_FAILURE;
        return FALSE;
    }

    if (strlen(ComputerName) >= *Size)
    {
        *Size = strlen(ComputerName) + 1;
        LastError = ERROR_MORE_DATA;
        return FALSE;
    }

    *Size = strlen(ComputerName);
    return TRUE;
}

BOOL WINAPI GetComputerNameExA(COMPUTER_NAME_FORMAT Format, LPSTR Buffer, LPDWORD Size)
{
    HOST_CHECK(Format == ComputerNameNetBIOS);
    if (!TellComputerName(Size))
        return FALSE;

    strcpy(Buffer, ComputerName);
    return TRUE;
}

BOOL WINAPI GetComputerNameExW(COMPUTER_NAME_FORMAT Format, LPWSTR Buffer, LPDWORD Size)
{
    HOST_CHECK(Format == ComputerNameNetBIOS);
    if (!TellComputerName(Size))
        return FALSE;

    Widen(Buffer, ComputerName);
    return TRUE;
}

int WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR From, int Length, LPWSTR To, int Size)
{
    if (Size)
        Widen(To, From);

    return strlen(From) + 1;
}

PSTR NTAPI RtlIpv4AddressToStringA(const struct in_addr *Address, PSTR Text)
{
    const UCHAR *Bytes = (const UCHAR *)Address;

    return Text + sprintf(Text, "%u.%u.%u.%u", Bytes[0], Bytes[1], Bytes[2], Bytes[3]);
}

PSTR NTAPI RtlIpv6AddressToStringA(const struct in6_addr *Address, PSTR Text)
{
    const UCHAR *Bytes = (const UCHAR *)Address;

    return Text + sprintf(Text, "%x:%x::%x", Bytes[0] << 8 | Bytes[1], Bytes[2] << 8 | Bytes[3], Bytes[14] << 8 | Bytes[15]);
}

static INT
BeginLookup(LPWSAQUERYSETA Set, DWORD Flags, LPHANDLE Handle, BOOL Unicode)
{
    Asked.Begins++;
    Asked.Unicode = Unicode;
    Asked.Flags = Flags;
    Asked.NameSpace = Set->dwNameSpace;
    Asked.ProtocolCount = Set->dwNumberOfProtocols;
    Asked.Class = *Set->lpServiceClassId;
    Asked.HasName = Set->lpszServiceInstanceName != NULL;
    HOST_CHECK(Set->dwSize == sizeof(*Set) && !Set->lpBlob && !Set->lpszContext && !Set->lpNSProviderId);
    HOST_CHECK(Set->lpafpProtocols[0].iAddressFamily == AF_INET && Set->lpafpProtocols[1].iAddressFamily == AF_INET);
    if (Asked.HasName)
        strcpy(Asked.Name, Set->lpszServiceInstanceName);

    if (Answer.BeginError || Asked.Begins <= Answer.FailedBegins)
    {
        LastError = Answer.BeginError ? Answer.BeginError : WSASERVICE_NOT_FOUND;
        return SOCKET_ERROR;
    }

    Asked.Open++;
    *Handle = LOOKUP;
    return ERROR_SUCCESS;
}

INT WSAAPI WSALookupServiceBeginA(LPWSAQUERYSETA Set, DWORD Flags, LPHANDLE Handle)
{
    return BeginLookup(Set, Flags, Handle, FALSE);
}

INT WSAAPI WSALookupServiceBeginW(LPWSAQUERYSETW Set, DWORD Flags, LPHANDLE Handle)
{
    return BeginLookup((LPWSAQUERYSETA)Set, Flags, Handle, TRUE);
}

static INT
ReadLookup(HANDLE Handle, LPDWORD Size, LPWSAQUERYSETA Set, BOOL Unicode)
{
    ULONG NameSize = Answer.Name ? (strlen(Answer.Name) + 1) * (Unicode ? sizeof(WCHAR) : 1) : 0;
    ULONG Needed = sizeof(*Set) + sizeof(BLOB) + Answer.BlobSize + NameSize + Answer.Extra;
    PUCHAR Next = (PUCHAR)(Set + 1);

    HOST_CHECK(Handle == LOOKUP && Asked.Open == 1 && Unicode == Asked.Unicode);
    if (Answer.NextError)
    {
        LastError = Answer.NextError;
        return SOCKET_ERROR;
    }

    if (*Size < Needed)
    {
        if (!Answer.NoSize)
            *Size = Needed;
        if (Answer.Growths)
        {
            Answer.Growths--;
            Answer.Extra += 1000;
        }

        LastError = WSAEFAULT;
        return SOCKET_ERROR;
    }

    /* All of the buffer belongs to the name service */
    memset(Set, UNTOUCHED, *Size);
    memset(Set, 0, sizeof(*Set));
    Set->dwSize = sizeof(*Set);
    if (Answer.Blob)
    {
        Set->lpBlob = (LPBLOB)Next;
        Set->lpBlob->cbSize = Answer.BlobSize;
        Set->lpBlob->pBlobData = Next + sizeof(BLOB);
        memcpy(Next + sizeof(BLOB), Answer.Blob, Answer.BlobSize);
        Next += sizeof(BLOB) + Answer.BlobSize;
    }

    if (Answer.Name)
    {
        Set->lpszServiceInstanceName = (PCHAR)Next;
        if (Unicode)
            Widen((WCHAR *)Next, Answer.Name);
        else
            strcpy((PCHAR)Next, Answer.Name);
    }

    return ERROR_SUCCESS;
}

INT WSAAPI WSALookupServiceNextA(HANDLE Handle, DWORD Flags, LPDWORD Size, LPWSAQUERYSETA Set)
{
    return ReadLookup(Handle, Size, Set, FALSE);
}

INT WSAAPI WSALookupServiceNextW(HANDLE Handle, DWORD Flags, LPDWORD Size, LPWSAQUERYSETW Set)
{
    return ReadLookup(Handle, Size, (LPWSAQUERYSETA)Set, TRUE);
}

INT WSAAPI WSALookupServiceEnd(HANDLE Handle)
{
    HOST_CHECK(Handle == LOOKUP);
    Asked.Open--;
    LastError = OLD_ERROR;
    return ERROR_SUCCESS;
}

INT WSAAPI WsApiProlog(PWSPROCESS *Process, PWSTHREAD *Thread)
{
    if (!Started)
        return WSANOTINITIALISED;

    *Process = &CallingProcess;
    *Thread = &CallingThread;
    return ERROR_SUCCESS;
}

static PVOID
CopyForThread(PWSTHREAD Thread, LPBLOB Blob)
{
    HOST_CHECK(Thread == &CallingThread);
    free(ThreadCopy);
    ThreadCopy = NULL;
    if (NoThreadCopy)
    {
        LastError = WSA_NOT_ENOUGH_MEMORY;
        return NULL;
    }

    ThreadCopy = malloc(Blob->cbSize);
    return memcpy(ThreadCopy, Blob->pBlobData, Blob->cbSize);
}

PHOSTENT WSAAPI WsThreadBlobToHostent(PWSTHREAD Thread, LPBLOB Blob) { return CopyForThread(Thread, Blob); }
PSERVENT WSAAPI WsThreadBlobToServent(PWSTHREAD Thread, LPBLOB Blob) { return CopyForThread(Thread, Blob); }

VOID WSAAPI WSNoteSuccessfulHostentLookup(CONST CHAR *Name, CONST ULONG Address)
{
    Dialed++;
    DialedName = Name;
    DialedAddress = Address;
}

BOOL WSAAPI WsAsyncCheckAndInitThread(VOID) { return ThreadStarts; }

PWSASYNCBLOCK WSAAPI WsAsyncAllocateBlock(SIZE_T ExtraLength)
{
    PWSASYNCBLOCK Block;

    if (ExtraLength > MAXLONG || RequestsLeft == 0)
        return NULL;

    Block = malloc(sizeof(*Block) + ExtraLength);
    memset(Block, UNTOUCHED, sizeof(*Block) + ExtraLength);
    Block->TaskHandle = TASK;
    Blocks++;
    return Block;
}

/* The thread may be done with the block before the caller goes on */
VOID WSAAPI WsAsyncQueueRequest(PWSASYNCBLOCK Block)
{
    ULONG Length = 0;

    HOST_CHECK(!Request);
    if (Block->Operation != WsAsyncGetProtoByNumber && Block->Operation != WsAsyncGetServByPort)
    {
        Length = Block->Operation == WsAsyncGetHostByAddr ? Block->GetHost.Length : strlen((PCHAR)(Block + 1)) + 1;
        HOST_CHECK(Block->Operation == WsAsyncGetServByName ? Block->GetServ.ByWhat == (PCHAR)(Block + 1) :
                   Block->Operation == WsAsyncGetProtoByName ? Block->GetProto.ByWhat == (PCHAR)(Block + 1) :
                   Block->GetHost.ByWhat == (PCHAR)(Block + 1));
    }

    Request = malloc(sizeof(*Block) + Length);
    memcpy(Request, Block, sizeof(*Block) + Length);
    memset(Block, 0xDD, sizeof(*Block) + Length);
    free(Block);
    Blocks--;
}

INT WSAAPI WsAsyncCancelRequest(HANDLE Task)
{
    CancelledTask = Task;
    return CancelError;
}

/* In a blob the pointers are offsets */
static struct
{
    HOSTENT Host;
    ULONG_PTR Aliases[3], Addresses[3];
    UCHAR Address[2][4];
    char Name[8], Alias[2][8];
} HostBlob =
{
    { (PCHAR)FIELD_OFFSET(__typeof__(HostBlob), Name), (PCHAR *)FIELD_OFFSET(__typeof__(HostBlob), Aliases), AF_INET, 4,
      (PCHAR *)FIELD_OFFSET(__typeof__(HostBlob), Addresses) },
    { FIELD_OFFSET(__typeof__(HostBlob), Alias[0]), FIELD_OFFSET(__typeof__(HostBlob), Alias[1]), 0 },
    { FIELD_OFFSET(__typeof__(HostBlob), Address[0]), FIELD_OFFSET(__typeof__(HostBlob), Address[1]), 0 },
    { { 0xFE, 1, 2, 3 }, { 10, 0, 0, 1 } }, "host", { "one", "two" }
};

static struct
{
    SERVENT Service;
    ULONG_PTR Aliases[2];
    char Name[8], Protocol[8], Alias[8];
} ServiceBlob =
{
    { .s_name = (PCHAR)FIELD_OFFSET(__typeof__(ServiceBlob), Name), .s_aliases = (PCHAR *)FIELD_OFFSET(__typeof__(ServiceBlob), Aliases),
      .s_port = 0x5000, .s_proto = (PCHAR)FIELD_OFFSET(__typeof__(ServiceBlob), Protocol) },
    { FIELD_OFFSET(__typeof__(ServiceBlob), Alias), 0 }, "http", "tcp", "www"
};

static void
Begin(const void *Blob, ULONG BlobSize, const char *Name)
{
    memset(&Asked, 0, sizeof(Asked));
    memset(&Answer, 0, sizeof(Answer));
    Answer.Blob = Blob;
    Answer.BlobSize = BlobSize;
    Answer.Name = Name;
    AllocationsLeft = RequestsLeft = NO_LIMIT;
    LastError = 0;
    Started = ThreadStarts = TRUE;
    ClusterName = ComputerName = NULL;
    NoThreadCopy = FALSE;
    Dialed = 0;
    DialedAddress = 0;
    DialedName = NULL;
    CancelError = 0;
}

static void
BeginHost(void)
{
    Begin(&HostBlob, sizeof(HostBlob), "host");
}

static void
BeginService(void)
{
    Begin(&ServiceBlob, sizeof(ServiceBlob), "http");
}

static void
End(const char *What)
{
    HOST_CHECK_MSG(!Asked.Open, "%s: %d lookups stay open", What, (int)Asked.Open);
    HOST_CHECK_MSG(!Blocks, "%s: %d blocks stay", What, (int)Blocks);
    Blocks = 0;
    AllocationsLeft = NO_LIMIT;
    free(Request);
    Request = NULL;
}

static void
CheckHost(const char *What, const HOSTENT *Host)
{
    HOST_CHECK_MSG(Host != NULL, "%s: error %u", What, (unsigned)LastError);
    if (!Host)
        return;

    HOST_CHECK((PVOID)Host == ThreadCopy && Host->h_addrtype == AF_INET && Host->h_length == 4);
    HOST_CHECK(!strcmp(Host->h_name, "host"));
    HOST_CHECK(!strcmp(Host->h_aliases[0], "one") && !strcmp(Host->h_aliases[1], "two") && !Host->h_aliases[2]);
    HOST_CHECK(!memcmp(Host->h_addr_list[0], HostBlob.Address[0], 4) && !memcmp(Host->h_addr_list[1], HostBlob.Address[1], 4));
    HOST_CHECK(!Host->h_addr_list[2]);
}

static void
CheckService(const char *What, const SERVENT *Service)
{
    HOST_CHECK_MSG(Service != NULL, "%s: error %u", What, (unsigned)LastError);
    if (!Service)
        return;

    HOST_CHECK((PVOID)Service == ThreadCopy && Service->s_port == 0x5000);
    HOST_CHECK(!strcmp(Service->s_name, "http") && !strcmp(Service->s_proto, "tcp"));
    HOST_CHECK(!strcmp(Service->s_aliases[0], "www") && !Service->s_aliases[1]);
}

static void
CheckQuestion(const char *What, const GUID *Class, const char *Name)
{
    DWORD Flags = IsEqualGUID(Class, &HostnameGuid) ? LUP_RETURN_NAME : LUP_RETURN_NAME | LUP_RETURN_BLOB;

    HOST_CHECK_MSG(IsEqualGUID(&Asked.Class, Class), "%s: another class", What);
    HOST_CHECK_MSG(Asked.Flags == Flags, "%s: flags %x", What, (unsigned)Asked.Flags);
    HOST_CHECK(Asked.NameSpace == NS_ALL && Asked.ProtocolCount == 2);
    HOST_CHECK_MSG(Asked.HasName == (Name != NULL) && (!Name || !strcmp(Asked.Name, Name)), "%s: asked for '%.60s'", What,
                   Asked.HasName ? Asked.Name : "(null)");
}

static void
TestHostByName(void)
{
    static char Long[300];
    ULONG Address;

    BeginHost();
    CheckHost("by name", gethostbyname("some.host"));
    CheckQuestion("by name", &HostAddrByNameGuid, "some.host");
    memcpy(&Address, HostBlob.Address[0], 4);
    HOST_CHECK_MSG(Dialed == 1 && DialedAddress == Address, "the dialer hears of %08x, not %08x", (unsigned)DialedAddress, (unsigned)Address);
    HOST_CHECK(DialedName && !strcmp(DialedName, "some.host"));
    End("by name");

    /* The name of this computer first, and if nobody knows it no name */
    BeginHost();
    ClusterName = "cluster";
    CheckHost("no name", gethostbyname(NULL));
    CheckQuestion("no name", &HostAddrByNameGuid, "cluster");
    HOST_CHECK(Asked.Begins == 1 && Dialed == 1 && !DialedName);
    End("no name");

    BeginHost();
    ClusterName = "cluster";
    Answer.FailedBegins = 1;
    CheckHost("empty name", gethostbyname(""));
    CheckQuestion("empty name", &HostAddrByNameGuid, NULL);
    HOST_CHECK(Asked.Begins == 2);
    End("empty name");

    BeginHost();
    Answer.BeginError = WSASERVICE_NOT_FOUND;
    HOST_CHECK(!gethostbyname("some.host") && LastError == WSAHOST_NOT_FOUND && Asked.Begins == 1 && !Dialed);
    Answer.BeginError = WSATRY_AGAIN;
    HOST_CHECK(!gethostbyname("some.host") && LastError == WSATRY_AGAIN);
    Answer.BeginError = 0;
    Answer.NextError = WSANO_RECOVERY;
    HOST_CHECK(!gethostbyname("some.host") && LastError == WSANO_RECOVERY);
    Answer.NextError = 0;
    Answer.Blob = NULL;
    Answer.BlobSize = 0;
    HOST_CHECK_MSG(!gethostbyname("some.host") && LastError == WSANO_DATA, "no blob: error %u", (unsigned)LastError);
    Started = FALSE;
    HOST_CHECK(!gethostbyname("some.host") && LastError == WSANOTINITIALISED);
    End("host errors");

    BeginHost();
    NoThreadCopy = TRUE;
    HOST_CHECK(!gethostbyname("some.host") && LastError == WSA_NOT_ENOUGH_MEMORY && !Dialed);
    End("no copy");

    memset(Long, 'n', sizeof(Long) - 1);
    Begin(NULL, 0, Long);
    HOST_CHECK(!gethostbyname(NULL) && LastError == WSAEFAULT && Asked.Begins == 1);
    End("a long name of this computer");
}

static void
TestBareHosts(void)
{
    static HOSTENT Bare = { NULL, NULL, AF_INET, 4, NULL };
    static struct { HOSTENT Host; PCHAR End; } Empty = { { NULL, NULL, AF_INET, 4, (PCHAR *)sizeof(HOSTENT) }, NULL };
    const HOSTENT *Host;

    Begin(&Bare, sizeof(Bare), NULL);
    Host = gethostbyname("some.host");
    HOST_CHECK(Host && !Host->h_name && !Host->h_aliases && !Host->h_addr_list && !Dialed);
    End("no lists");

    Begin(&Empty, sizeof(Empty), NULL);
    Host = gethostbyname("some.host");
    HOST_CHECK(Host && Host->h_addr_list && !Host->h_addr_list[0] && !Dialed);
    End("no address");
}

static void
TestHostByAddress(void)
{
    static const UCHAR Address4[4] = { 203, 0, 113, 254 };
    static const UCHAR Address6[16] = { 0x20, 0x01, 0x0D, 0xB8, [15] = 0x42 };
    static const int Types[] = { AF_INET, AF_UNSPEC, AF_UNIX, 99 };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
    {
        BeginHost();
        CheckHost("by address", gethostbyaddr((const char *)Address4, Index ? -1 : 4, Types[Index]));
        CheckQuestion("by address", &AddressGuid, "203.0.113.254");
        HOST_CHECK(!Dialed);
        End("by address");
    }

    BeginHost();
    CheckHost("by address 6", gethostbyaddr((const char *)Address6, 16, AF_INET6));
    CheckQuestion("by address 6", &AddressGuid, "2001:db8::42");
    End("by address 6");

    BeginHost();
    HOST_CHECK_MSG(!gethostbyaddr((const char *)Address6, 4, AF_INET6) && LastError == WSAEINVAL && !Asked.Begins, "a short IPv6 address");
    HOST_CHECK(!gethostbyaddr(NULL, 4, AF_INET) && LastError == WSAEINVAL);
    Answer.BeginError = WSASERVICE_NOT_FOUND;
    HOST_CHECK_MSG(!gethostbyaddr((const char *)Address4, 4, AF_INET) && LastError == WSANO_DATA, "unknown address: %u", (unsigned)LastError);
    Answer.BeginError = WSAHOST_NOT_FOUND;
    HOST_CHECK(!gethostbyaddr((const char *)Address4, 4, AF_INET) && LastError == WSAHOST_NOT_FOUND);
    Started = FALSE;
    HOST_CHECK(!gethostbyaddr(NULL, 4, AF_INET) && LastError == WSANOTINITIALISED);
    End("address errors");
}

static void
TestServices(void)
{
    static char Long[LONG_NAME + 1];
    static char Expected[LONG_NAME * 2 + 2];
    static const struct { const char *Name, *Protocol, *Question; } Names[] =
    {
        { "http", "tcp", "http/tcp" }, { "http", NULL, "http/" }, { "http", "", "http/" }, { "", "udp", "/udp" }, { "", NULL, "/" }
    };
    static const struct { int Port; const char *Protocol, *Question; } Ports[] =
    {
        { 0x5000, "tcp", "80/tcp" }, { 0x5000, NULL, "80/" }, { 0x75000, "udp", "80/udp" }, { 0, "tcp", "0/tcp" }, { -1, "tcp", "65535/tcp" }
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Names); Index++)
    {
        BeginService();
        CheckService("service by name", getservbyname(Names[Index].Name, Names[Index].Protocol));
        CheckQuestion("service by name", &IANAGuid, Names[Index].Question);
        End("service by name");
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Ports); Index++)
    {
        BeginService();
        CheckService("service by port", getservbyport(Ports[Index].Port, Ports[Index].Protocol));
        CheckQuestion("service by port", &IANAGuid, Ports[Index].Question);
        End("service by port");
    }

    memset(Long, 'x', LONG_NAME);
    BeginService();
    CheckService("long names", getservbyname(Long, Long));
    sprintf(Expected, "%s/%s", Long, Long);
    CheckQuestion("long names", &IANAGuid, Expected);
    CheckService("long protocol", getservbyport(-1, Long));
    sprintf(Expected, "65535/%s", Long);
    CheckQuestion("long protocol", &IANAGuid, Expected);
    End("long names");

    BeginService();
    Answer.BeginError = WSATYPE_NOT_FOUND;
    HOST_CHECK_MSG(!getservbyname("http", "tcp") && LastError == WSANO_DATA, "unknown type: %u", (unsigned)LastError);
    HOST_CHECK(!getservbyport(80, "tcp") && LastError == WSANO_DATA);
    Answer.BeginError = WSASERVICE_NOT_FOUND;
    HOST_CHECK(!getservbyname("http", "tcp") && LastError == WSASERVICE_NOT_FOUND);
    AllocationsLeft = 0;
    HOST_CHECK(!getservbyname("http", "tcp") && LastError == WSA_NOT_ENOUGH_MEMORY);
    HOST_CHECK(!getservbyport(80, "tcp") && LastError == WSA_NOT_ENOUGH_MEMORY);
    Started = FALSE;
    HOST_CHECK(!getservbyname("http", "tcp") && LastError == WSANOTINITIALISED);
    HOST_CHECK(!getservbyport(80, "tcp") && LastError == WSANOTINITIALISED);
    End("service errors");

    BeginService();
    NoThreadCopy = TRUE;
    HOST_CHECK(!getservbyname("http", "tcp") && LastError == WSA_NOT_ENOUGH_MEMORY);
    End("no copy of a service");
}

static void
TestNoServiceName(void)
{
    BeginService();
    HOST_CHECK(!getservbyname(NULL, "tcp") && LastError == WSAEINVAL && !Asked.Begins);
    HOST_CHECK(!getservbyname(NULL, NULL) && LastError == WSAEINVAL);
    End("no service name");
}

/* Calls gethostname or GetHostNameW, returns its error and the name as text */
static DWORD
TellName(BOOL Unicode, char *Name, INT Length)
{
    WCHAR Wide[LONG_NAME + 1];
    INT Result;

    LastError = OLD_ERROR;
    memset(Wide, 0, sizeof(Wide));
    Result = Unicode ? GetHostNameW(Name ? Wide : NULL, Length) : gethostname(Name, Length);
    if (Unicode && Name && Result == ERROR_SUCCESS)
        Narrow(Name, Wide);

    HOST_CHECK(Result == ERROR_SUCCESS || Result == SOCKET_ERROR);
    return Result == ERROR_SUCCESS ? ERROR_SUCCESS : LastError;
}

static void
CheckName(const char *What, BOOL Unicode, INT Length, const char *Expected, DWORD ExpectedError)
{
    char Name[LONG_NAME + 1] = "?";
    DWORD Error = TellName(Unicode, Name, Length);

    HOST_CHECK_MSG(Error == ExpectedError, "%s, unicode %d, %d characters: error %u, expected %u", What, Unicode, Length, (unsigned)Error,
                   (unsigned)ExpectedError);
    if (!ExpectedError && !Error)
        HOST_CHECK_MSG(!strcmp(Name, Expected), "%s, unicode %d: '%.60s'", What, Unicode, Name);
}

static void
TestOwnName(void)
{
    static char Long[LONG_NAME];
    BOOL Unicode;

    for (Unicode = FALSE; Unicode <= TRUE; Unicode++)
    {
        Begin(NULL, 0, "computer");
        CheckName("name", Unicode, 100, "computer", 0);
        HOST_CHECK(Asked.Unicode == Unicode);
        CheckQuestion("name", &HostnameGuid, NULL);
        CheckName("name", Unicode, 9, "computer", 0);
        CheckName("name", Unicode, 8, NULL, WSAEFAULT);
        CheckName("name", Unicode, 1, NULL, WSAEFAULT);
        CheckName("name", Unicode, 0, NULL, WSAEFAULT);
        CheckName("name", Unicode, -1, NULL, WSAEFAULT);
        HOST_CHECK(TellName(Unicode, NULL, 100) == WSAEFAULT);

        ClusterName = "cluster";
        CheckName("cluster", Unicode, 8, "cluster", 0);
        CheckName("cluster", Unicode, 7, NULL, WSAEFAULT);
        End("name");

        Begin(NULL, 0, "computer");
        Answer.BeginError = WSASERVICE_NOT_FOUND;
        ComputerName = "NETBIOS";
        CheckName("no answer", Unicode, 8, "NETBIOS", 0);
        CheckName("no answer", Unicode, 7, NULL, WSAEFAULT);
        ComputerName = NULL;
        CheckName("no answer at all", Unicode, 8, NULL, WSAENETDOWN);
        Answer.BeginError = 0;
        Answer.Name = NULL;
        CheckName("no name in the answer", Unicode, 8, NULL, WSAENETDOWN);
        Started = FALSE;
        CheckName("not started", Unicode, 8, NULL, WSANOTINITIALISED);
        HOST_CHECK(TellName(Unicode, NULL, 8) == WSANOTINITIALISED);
        End("name errors");

        memset(Long, 'n', LONG_NAME - 1);
        Begin(NULL, 0, Long);
        CheckName("long name", Unicode, LONG_NAME, Long, 0);
        CheckName("long name", Unicode, LONG_NAME - 1, NULL, WSAEFAULT);
        End("long name");
    }
}

/* An answer that is too large for the space the call has at hand */
static void
TestLargeAnswers(void)
{
    ULONG Growths;

    for (Growths = 0; Growths < 4; Growths++)
    {
        BeginHost();
        Answer.Extra = 1000;
        Answer.Growths = Growths;
        CheckHost("large host", gethostbyname("some.host"));
        End("large host");

        BeginService();
        Answer.Extra = 1000;
        Answer.Growths = Growths;
        CheckService("large service", getservbyname("http", "tcp"));
        End("large service");
    }

    BeginHost();
    Answer.Extra = 1000;
    AllocationsLeft = 0;
    HOST_CHECK_MSG(!gethostbyname("some.host") && LastError == WSA_NOT_ENOUGH_MEMORY, "no memory: error %u", (unsigned)LastError);
    AllocationsLeft = 1;
    Answer.Growths = 2;
    HOST_CHECK(!gethostbyname("some.host") && LastError == WSA_NOT_ENOUGH_MEMORY);
    End("large, no memory");

    BeginHost();
    Answer.Extra = 1000;
    Answer.NoSize = TRUE;
    HOST_CHECK(!gethostbyname("some.host") && LastError == WSAEFAULT);
    End("large, no size");
}

static void
CheckRequest(const char *What, HANDLE Task, WSASYNCOPS Operation, const void *Copy, ULONG Length)
{
    HOST_CHECK_MSG(Task == TASK && Request, "%s: task %p, error %u", What, Task, (unsigned)LastError);
    if (!Request)
        return;

    HOST_CHECK_MSG(Request->Operation == Operation, "%s: operation %d, not %d", What, Request->Operation, Operation);
    HOST_CHECK_MSG(!memcmp(Request + 1, Copy, Length), "%s: another name or address", What);
}

static HANDLE
AskFor(WSASYNCOPS Operation, const char *Name, PCHAR Buffer)
{
    switch (Operation)
    {
        case WsAsyncGetHostByAddr:
            return WSAAsyncGetHostByAddr(WINDOW, MESSAGE, "\1\0\2\3", 4, AF_INET, Buffer, 11);
        case WsAsyncGetHostByName:
            return WSAAsyncGetHostByName(WINDOW, MESSAGE, Name, Buffer, 12);
        case WsAsyncGetProtoByName:
            return WSAAsyncGetProtoByName(WINDOW, MESSAGE, Name, Buffer, 13);
        case WsAsyncGetProtoByNumber:
            return WSAAsyncGetProtoByNumber(WINDOW, MESSAGE, 17, Buffer, 14);
        case WsAsyncGetServByName:
            return WSAAsyncGetServByName(WINDOW, MESSAGE, Name, "tcp", Buffer, 15);
        default:
            return WSAAsyncGetServByPort(WINDOW, MESSAGE, 0x5000, "tcp", Buffer, 16);
    }
}

static void
TestRequests(void)
{
    static const WSASYNCOPS Operations[] =
    {
        WsAsyncGetHostByAddr, WsAsyncGetHostByName, WsAsyncGetProtoByName, WsAsyncGetProtoByNumber, WsAsyncGetServByName, WsAsyncGetServByPort
    };
    char Buffer[16];
    ULONG Index;

    BeginHost();
    CheckRequest("host by address", AskFor(WsAsyncGetHostByAddr, NULL, Buffer), WsAsyncGetHostByAddr, "\1\0\2\3", 4);
    HOST_CHECK(Request->GetHost.hWnd == WINDOW && Request->GetHost.wMsg == MESSAGE && Request->GetHost.Length == 4);
    HOST_CHECK(Request->GetHost.Type == AF_INET && Request->GetHost.Buffer == Buffer && Request->GetHost.BufferLength == 11);
    End("host by address");

    CheckRequest("host by name", AskFor(WsAsyncGetHostByName, "host", Buffer), WsAsyncGetHostByName, "host", 5);
    HOST_CHECK(Request->GetHost.hWnd == WINDOW && Request->GetHost.wMsg == MESSAGE);
    HOST_CHECK(Request->GetHost.Buffer == Buffer && Request->GetHost.BufferLength == 12);
    End("host by name");

    CheckRequest("protocol by name", AskFor(WsAsyncGetProtoByName, "udp", Buffer), WsAsyncGetProtoByName, "udp", 4);
    HOST_CHECK(Request->GetProto.hWnd == WINDOW && Request->GetProto.wMsg == MESSAGE);
    HOST_CHECK(Request->GetProto.Buffer == Buffer && Request->GetProto.BufferLength == 13);
    End("protocol by name");

    CheckRequest("protocol by number", AskFor(WsAsyncGetProtoByNumber, NULL, Buffer), WsAsyncGetProtoByNumber, NULL, 0);
    HOST_CHECK(Request->GetProto.hWnd == WINDOW && Request->GetProto.wMsg == MESSAGE && Request->GetProto.ByWhat == UlongToPtr(17));
    HOST_CHECK(Request->GetProto.Buffer == Buffer && Request->GetProto.BufferLength == 14);
    End("protocol by number");

    CheckRequest("service by name", AskFor(WsAsyncGetServByName, "http", Buffer), WsAsyncGetServByName, "http", 5);
    HOST_CHECK(Request->GetServ.hWnd == WINDOW && Request->GetServ.wMsg == MESSAGE && !strcmp(Request->GetServ.Protocol, "tcp"));
    HOST_CHECK(Request->GetServ.Buffer == Buffer && Request->GetServ.BufferLength == 15);
    End("service by name");

    CheckRequest("service by port", AskFor(WsAsyncGetServByPort, NULL, Buffer), WsAsyncGetServByPort, NULL, 0);
    HOST_CHECK(Request->GetServ.hWnd == WINDOW && Request->GetServ.wMsg == MESSAGE && Request->GetServ.ByWhat == UlongToPtr(0x5000));
    HOST_CHECK(!strcmp(Request->GetServ.Protocol, "tcp") && Request->GetServ.Buffer == Buffer && Request->GetServ.BufferLength == 16);
    End("service by port");

    for (Index = 0; Index < RTL_NUMBER_OF(Operations); Index++)
    {
        BeginHost();
        RequestsLeft = 0;
        HOST_CHECK(!AskFor(Operations[Index], "name", Buffer) && LastError == WSAENOBUFS && !Request);
        ThreadStarts = FALSE;
        RequestsLeft = NO_LIMIT;
        LastError = 0;
        HOST_CHECK(!AskFor(Operations[Index], "name", Buffer) && LastError == WSAENOBUFS && !Request);
        Started = FALSE;
        HOST_CHECK(!AskFor(Operations[Index], "name", Buffer) && LastError == WSANOTINITIALISED && !Request);
        End("no request");
    }

    BeginHost();
    HOST_CHECK(!WSAAsyncGetHostByAddr(WINDOW, MESSAGE, "", -1, AF_INET, Buffer, 16) && LastError == WSAENOBUFS && !Request);
    HOST_CHECK(WSAAsyncGetHostByAddr(WINDOW, MESSAGE, NULL, 0, AF_INET, Buffer, 16) == TASK);
    End("length of an address");
}

static void
TestCancel(void)
{
    BeginHost();
    HOST_CHECK(WSACancelAsyncRequest(TASK) == 0 && CancelledTask == TASK);
    CancelError = WSAEINVAL;
    HOST_CHECK(WSACancelAsyncRequest(NULL) == SOCKET_ERROR && LastError == WSAEINVAL && !CancelledTask);
    Started = FALSE;
    CancelledTask = TASK;
    HOST_CHECK(WSACancelAsyncRequest(NULL) == SOCKET_ERROR && LastError == WSANOTINITIALISED && CancelledTask == TASK);
    End("cancel");
}

int
main(void)
{
    TestHostByName();
    TestBareHosts();
    TestHostByAddress();
    TestServices();
    TestNoServiceName();
    TestOwnName();
    TestLargeAnswers();
    TestRequests();
    TestCancel();
    free(ThreadCopy);
    return HOST_CHECK_DONE();
}
