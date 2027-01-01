/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/getxbyxx.c
 * PURPOSE:     Get X by Y Functions for Name Resolution.
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ws2_32.h>

#define CLUSTER_NAME       "_CLUSTER_NETWORK_NAME_"
#define LOCAL_NAME_LENGTH  256
#define ADDRESS_LENGTH     64
#define PORT_DIGITS        5

/* A query set, followed by all it points to. The answers rarely need more than the space in here */
typedef struct _LOOKUP
{
    LPWSAQUERYSETA Set;
    union
    {
        WSAQUERYSETA Set;
        CHAR Space[RNR_BUFFER_SIZE];
    } Local;
} LOOKUP, *PLOOKUP;

static AFPROTOCOLS Protocols[] = { { AF_INET, IPPROTO_UDP }, { AF_INET, IPPROTO_TCP } };

static VOID
EndLookup(PLOOKUP Lookup)
{
    if (Lookup->Set != &Lookup->Local.Set)
        HeapFree(WsSockHeap, 0, Lookup->Set);

    Lookup->Set = &Lookup->Local.Set;
}

static INT
GetNextSet(BOOL Unicode, HANDLE Handle, LPDWORD Size, LPWSAQUERYSETA Set)
{
    if (Unicode)
        return WSALookupServiceNextW(Handle, 0, Size, (LPWSAQUERYSETW)Set);

    return WSALookupServiceNextA(Handle, 0, Size, Set);
}

/* Sets the last error on failure. The caller ends the lookup in any case */
static BOOL
FindFirst(PLOOKUP Lookup, LPCGUID Class, PVOID Name, BOOL Unicode)
{
    BOOL IsHostName = IsEqualGUID(Class, &HostnameGuid), Found;
    /* The name service has no blob for the name of this computer and fails when asked for one */
    DWORD Flags = IsHostName ? LUP_RETURN_NAME : LUP_RETURN_NAME | LUP_RETURN_BLOB;
    DWORD Size = sizeof(Lookup->Local), Needed = Size, Error = ERROR_SUCCESS;
    LPWSAQUERYSETA Set = &Lookup->Local.Set;
    HANDLE Handle;
    INT Result;

    Lookup->Set = Set;
    ZeroMemory(Set, sizeof(*Set));
    Set->dwSize = sizeof(*Set);
    Set->lpszServiceInstanceName = Name;
    Set->lpServiceClassId = (LPGUID)Class;
    Set->dwNameSpace = NS_ALL;
    Set->dwNumberOfProtocols = RTL_NUMBER_OF(Protocols);
    Set->lpafpProtocols = Protocols;

    if (Unicode)
        Result = WSALookupServiceBeginW((LPWSAQUERYSETW)Set, Flags, &Handle);
    else
        Result = WSALookupServiceBeginA(Set, Flags, &Handle);

    if (Result != ERROR_SUCCESS)
        return FALSE;

    while (!(Found = GetNextSet(Unicode, Handle, &Needed, Lookup->Set) == ERROR_SUCCESS))
    {
        Error = GetLastError();
        if (Error != WSAEFAULT || Needed <= Size)
            break;

        EndLookup(Lookup);
        Size = Needed;
        Set = HeapAlloc(WsSockHeap, 0, Size);
        if (!Set)
        {
            Error = WSA_NOT_ENOUGH_MEMORY;
            break;
        }

        Lookup->Set = Set;
    }

    if (Found && !IsHostName && !Lookup->Set->lpBlob)
    {
        Error = WSANO_DATA;
        Found = FALSE;
    }

    WSALookupServiceEnd(Handle);
    if (!Found)
        SetLastError(Error);

    return Found;
}

/* In a blob all pointers count from its start */
static VOID
FixList(PCHAR **List, ULONG_PTR Base)
{
    PCHAR *Entry;

    if (!*List)
        return;

    *List = (PCHAR *)((ULONG_PTR)*List + Base);
    for (Entry = *List; *Entry; Entry++)
        *Entry = (PCHAR)((ULONG_PTR)*Entry + Base);
}

static PHOSTENT
FindHost(PWSTHREAD Caller, LPCGUID Class, PCHAR Name, DWORD NotFoundError)
{
    PHOSTENT Host = NULL;
    LOOKUP Lookup;

    if (FindFirst(&Lookup, Class, Name, FALSE))
    {
        Host = WsThreadBlobToHostent(Caller, Lookup.Set->lpBlob);
        if (Host)
        {
            if (Host->h_name)
                Host->h_name = (PCHAR)((ULONG_PTR)Host->h_name + (ULONG_PTR)Host);

            FixList(&Host->h_aliases, (ULONG_PTR)Host);
            FixList(&Host->h_addr_list, (ULONG_PTR)Host);
        }
    }
    else if (GetLastError() == WSASERVICE_NOT_FOUND)
    {
        SetLastError(NotFoundError);
    }

    EndLookup(&Lookup);
    return Host;
}

static PSERVENT
FindService(PWSTHREAD Caller, PCHAR Name)
{
    PSERVENT Service = NULL;
    LOOKUP Lookup;

    if (FindFirst(&Lookup, &IANAGuid, Name, FALSE))
    {
        Service = WsThreadBlobToServent(Caller, Lookup.Set->lpBlob);
        if (Service)
        {
            Service->s_name = (PCHAR)((ULONG_PTR)Service->s_name + (ULONG_PTR)Service);
            Service->s_proto = (PCHAR)((ULONG_PTR)Service->s_proto + (ULONG_PTR)Service);
            FixList(&Service->s_aliases, (ULONG_PTR)Service);
        }
    }
    else if (GetLastError() == WSATYPE_NOT_FOUND)
    {
        SetLastError(WSANO_DATA);
    }

    EndLookup(&Lookup);
    return Service;
}

static BOOL
EnterCall(PWSTHREAD *Caller)
{
    PWSPROCESS Process;
    INT Error = WsApiProlog(&Process, Caller);

    if (Error == ERROR_SUCCESS)
        return TRUE;

    SetLastError(Error);
    return FALSE;
}

PHOSTENT
WSAAPI
gethostbyname(IN const char FAR *name)
{
    CHAR LocalName[LOCAL_NAME_LENGTH];
    PWSTHREAD Caller;
    PHOSTENT Host;
    ULONG Address;

    if (!EnterCall(&Caller))
        return NULL;

    if (name && *name)
    {
        Host = FindHost(Caller, &HostAddrByNameGuid, (PCHAR)name, WSAHOST_NOT_FOUND);
    }
    else
    {
        if (gethostname(LocalName, sizeof(LocalName)) != ERROR_SUCCESS)
            return NULL;

        Host = FindHost(Caller, &HostAddrByNameGuid, LocalName, WSAHOST_NOT_FOUND);
        if (!Host)
            Host = FindHost(Caller, &HostAddrByNameGuid, NULL, WSAHOST_NOT_FOUND);
    }

    /* Tell the dialer which address was found */
    if (Host && Host->h_addr_list && Host->h_addr_list[0])
    {
        CopyMemory(&Address, Host->h_addr_list[0], sizeof(Address));
        WSNoteSuccessfulHostentLookup(name, Address);
    }

    return Host;
}

/* Every type but AF_INET6 is taken for IPv4, and only for AF_INET6 the length counts */
PHOSTENT
WSAAPI
gethostbyaddr(IN const char FAR *addr, IN int len, IN int type)
{
    CHAR Text[ADDRESS_LENGTH];
    IN6_ADDR Address6;
    IN_ADDR Address4;
    PWSTHREAD Caller;

    if (!EnterCall(&Caller))
        return NULL;

    if (!addr || (type == AF_INET6 && len != sizeof(Address6)))
    {
        SetLastError(WSAEINVAL);
        return NULL;
    }

    if (type == AF_INET6)
    {
        CopyMemory(&Address6, addr, sizeof(Address6));
        RtlIpv6AddressToStringA(&Address6, Text);
    }
    else
    {
        CopyMemory(&Address4, addr, sizeof(Address4));
        RtlIpv4AddressToStringA(&Address4, Text);
    }

    return FindHost(Caller, &AddressGuid, Text, WSANO_DATA);
}

INT
WSAAPI
gethostname(OUT char FAR *name, IN INT namelen)
{
    DWORD Error = ERROR_SUCCESS, Length;
    PWSTHREAD Caller;
    LOOKUP Lookup;

    if (!EnterCall(&Caller))
        return SOCKET_ERROR;

    if (namelen < 1 || !name)
    {
        SetLastError(WSAEFAULT);
        return SOCKET_ERROR;
    }

    /* A service of a cluster gets the name of the cluster */
    Length = GetEnvironmentVariableA(CLUSTER_NAME, name, namelen);
    if (Length)
    {
        if (Length >= (DWORD)namelen)
            Error = WSAEFAULT;
    }
    else
    {
        if (FindFirst(&Lookup, &HostnameGuid, NULL, FALSE) && Lookup.Set->lpszServiceInstanceName)
        {
            if (strlen(Lookup.Set->lpszServiceInstanceName) < (SIZE_T)namelen)
                strcpy(name, Lookup.Set->lpszServiceInstanceName);
            else
                Error = WSAEFAULT;
        }
        else
        {
            Length = namelen;
            if (!GetComputerNameExA(ComputerNameNetBIOS, name, &Length))
                Error = Length >= (DWORD)namelen ? WSAEFAULT : WSAENETDOWN;
        }

        EndLookup(&Lookup);
    }

    if (Error == ERROR_SUCCESS)
        return ERROR_SUCCESS;

    SetLastError(Error);
    return SOCKET_ERROR;
}

INT
WSAAPI
GetHostNameW(OUT PWSTR name, IN INT namelen)
{
    DWORD Error = ERROR_SUCCESS, Length;
    PWSTHREAD Caller;
    LOOKUP Lookup;
    PCWSTR Found;

    if (!EnterCall(&Caller))
        return SOCKET_ERROR;

    if (namelen < 1 || !name)
    {
        SetLastError(WSAEFAULT);
        return SOCKET_ERROR;
    }

    Length = GetEnvironmentVariableW(L"" CLUSTER_NAME, name, namelen);
    if (Length)
    {
        if (Length >= (DWORD)namelen)
            Error = WSAEFAULT;
    }
    else
    {
        if (FindFirst(&Lookup, &HostnameGuid, NULL, TRUE) && Lookup.Set->lpszServiceInstanceName)
        {
            Found = ((LPWSAQUERYSETW)Lookup.Set)->lpszServiceInstanceName;
            if (wcslen(Found) < (SIZE_T)namelen)
                wcscpy(name, Found);
            else
                Error = WSAEFAULT;
        }
        else
        {
            Length = namelen;
            if (!GetComputerNameExW(ComputerNameNetBIOS, name, &Length))
                Error = Length >= (DWORD)namelen ? WSAEFAULT : WSAENETDOWN;
        }

        EndLookup(&Lookup);
    }

    if (Error == ERROR_SUCCESS)
        return ERROR_SUCCESS;

    SetLastError(Error);
    return SOCKET_ERROR;
}

/* The name service takes "name/protocol" and "port/protocol", with nothing behind the slash for any protocol */
PSERVENT
WSAAPI
getservbyport(IN int port, IN const char FAR *proto)
{
    PWSTHREAD Caller;
    PSERVENT Service;
    PCHAR Name;

    if (!EnterCall(&Caller))
        return NULL;

    if (!proto)
        proto = "";

    Name = HeapAlloc(WsSockHeap, 0, PORT_DIGITS + strlen(proto) + sizeof("/"));
    if (!Name)
    {
        SetLastError(WSA_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    sprintf(Name, "%u/%s", ntohs((USHORT)port), proto);
    Service = FindService(Caller, Name);
    HeapFree(WsSockHeap, 0, Name);
    return Service;
}

PSERVENT
WSAAPI
getservbyname(IN const char FAR *name, IN const char FAR *proto)
{
    PWSTHREAD Caller;
    PSERVENT Service;
    PCHAR Name;

    if (!EnterCall(&Caller))
        return NULL;

    if (!name)
    {
        SetLastError(WSAEINVAL);
        return NULL;
    }

    if (!proto)
        proto = "";

    Name = HeapAlloc(WsSockHeap, 0, strlen(name) + strlen(proto) + sizeof("/"));
    if (!Name)
    {
        SetLastError(WSA_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    sprintf(Name, "%s/%s", name, proto);
    Service = FindService(Caller, Name);
    HeapFree(WsSockHeap, 0, Name);
    return Service;
}

static BOOL
EnterAsyncCall(VOID)
{
    PWSTHREAD Caller;

    if (!EnterCall(&Caller))
        return FALSE;

    if (WsAsyncCheckAndInitThread())
        return TRUE;

    SetLastError(WSAENOBUFS);
    return FALSE;
}

/* The caller may reuse the name or address after the call, so the request takes a copy, which follows the block */
static PWSASYNCBLOCK
CreateRequest(WSASYNCOPS Operation, LPCVOID What, SIZE_T Length)
{
    PWSASYNCBLOCK Block = WsAsyncAllocateBlock(Length);

    if (!Block)
    {
        SetLastError(WSAENOBUFS);
        return NULL;
    }

    Block->Operation = Operation;
    if (Length)
        CopyMemory(Block + 1, What, Length);

    return Block;
}

/* The block belongs to the thread as soon as it is queued */
static HANDLE
QueueRequest(PWSASYNCBLOCK Block)
{
    HANDLE Task = Block->TaskHandle;

    WsAsyncQueueRequest(Block);
    return Task;
}

static HANDLE
QueueHostRequest(PWSASYNCBLOCK Block, HWND Window, UINT Message, INT Length, INT Type, PVOID Buffer, INT BufferLength)
{
    if (!Block)
        return NULL;

    Block->GetHost.hWnd = Window;
    Block->GetHost.wMsg = Message;
    Block->GetHost.ByWhat = (PCHAR)(Block + 1);
    Block->GetHost.Length = Length;
    Block->GetHost.Type = Type;
    Block->GetHost.Buffer = Buffer;
    Block->GetHost.BufferLength = BufferLength;
    return QueueRequest(Block);
}

static HANDLE
QueueProtocolRequest(PWSASYNCBLOCK Block, HWND Window, UINT Message, PVOID What, PVOID Buffer, INT BufferLength)
{
    if (!Block)
        return NULL;

    Block->GetProto.hWnd = Window;
    Block->GetProto.wMsg = Message;
    Block->GetProto.ByWhat = What;
    Block->GetProto.Buffer = Buffer;
    Block->GetProto.BufferLength = BufferLength;
    return QueueRequest(Block);
}

/* The protocol is not copied: the caller keeps it until the answer comes */
static HANDLE
QueueServiceRequest(PWSASYNCBLOCK Block, HWND Window, UINT Message, PVOID What, LPCSTR Protocol, PVOID Buffer, INT BufferLength)
{
    if (!Block)
        return NULL;

    Block->GetServ.hWnd = Window;
    Block->GetServ.wMsg = Message;
    Block->GetServ.ByWhat = What;
    Block->GetServ.Protocol = (PCHAR)Protocol;
    Block->GetServ.Buffer = Buffer;
    Block->GetServ.BufferLength = BufferLength;
    return QueueRequest(Block);
}

HANDLE
WSAAPI
WSAAsyncGetHostByAddr(IN HWND hWnd, IN UINT wMsg, IN CONST CHAR FAR *Address, IN INT Length, IN INT Type, OUT CHAR FAR *Buffer,
                      IN INT BufferLength)
{
    if (!EnterAsyncCall())
        return NULL;

    return QueueHostRequest(CreateRequest(WsAsyncGetHostByAddr, Address, Length), hWnd, wMsg, Length, Type, Buffer, BufferLength);
}

HANDLE
WSAAPI
WSAAsyncGetHostByName(IN HWND hWnd, IN UINT wMsg, IN CONST CHAR FAR *Name, OUT CHAR FAR *Buffer, IN INT BufferLength)
{
    if (!EnterAsyncCall())
        return NULL;

    return QueueHostRequest(CreateRequest(WsAsyncGetHostByName, Name, strlen(Name) + 1), hWnd, wMsg, 0, 0, Buffer, BufferLength);
}

HANDLE
WSAAPI
WSAAsyncGetProtoByName(IN HWND hWnd, IN UINT wMsg, IN CONST CHAR FAR *Name, OUT CHAR FAR *Buffer, IN INT BufferLength)
{
    PWSASYNCBLOCK Block;

    if (!EnterAsyncCall())
        return NULL;

    Block = CreateRequest(WsAsyncGetProtoByName, Name, strlen(Name) + 1);
    return QueueProtocolRequest(Block, hWnd, wMsg, Block ? Block + 1 : NULL, Buffer, BufferLength);
}

HANDLE
WSAAPI
WSAAsyncGetProtoByNumber(IN HWND hWnd, IN UINT wMsg, IN INT Number, OUT CHAR FAR *Buffer, IN INT BufferLength)
{
    if (!EnterAsyncCall())
        return NULL;

    return QueueProtocolRequest(CreateRequest(WsAsyncGetProtoByNumber, NULL, 0), hWnd, wMsg, UlongToPtr(Number), Buffer, BufferLength);
}

HANDLE
WSAAPI
WSAAsyncGetServByName(IN HWND hWnd, IN UINT wMsg, IN CONST CHAR FAR *Name, IN CONST CHAR FAR *Protocol, OUT CHAR FAR *Buffer,
                      IN INT BufferLength)
{
    PWSASYNCBLOCK Block;

    if (!EnterAsyncCall())
        return NULL;

    Block = CreateRequest(WsAsyncGetServByName, Name, strlen(Name) + 1);
    return QueueServiceRequest(Block, hWnd, wMsg, Block ? Block + 1 : NULL, Protocol, Buffer, BufferLength);
}

HANDLE
WSAAPI
WSAAsyncGetServByPort(IN HWND hWnd, IN UINT wMsg, IN INT Port, IN CONST CHAR FAR *Protocol, OUT CHAR FAR *Buffer, IN INT BufferLength)
{
    if (!EnterAsyncCall())
        return NULL;

    return QueueServiceRequest(CreateRequest(WsAsyncGetServByPort, NULL, 0), hWnd, wMsg, UlongToPtr(Port), Protocol, Buffer,
                               BufferLength);
}

INT
WSAAPI
WSACancelAsyncRequest(IN HANDLE hAsyncTaskHandle)
{
    PWSTHREAD Caller;
    INT Error;

    if (!EnterCall(&Caller))
        return SOCKET_ERROR;

    Error = WsAsyncCancelRequest(hAsyncTaskHandle);
    if (Error == ERROR_SUCCESS)
        return ERROR_SUCCESS;

    SetLastError(Error);
    return SOCKET_ERROR;
}
