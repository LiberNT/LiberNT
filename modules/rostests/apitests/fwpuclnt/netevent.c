/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the net events of dropped connections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <windows.h>
#include <initguid.h>
#include <fwpmu.h>
#include <fwpmk.h>
#include <stdio.h>
#include <stdlib.h>

#define RUNTIME_LAYER_ALE_AUTH_RECV_ACCEPT_V4 44
#define RUNTIME_LAYER_ALE_AUTH_CONNECT_V4 48

static UINT64
AddBlockFilter(HANDLE Engine, const GUID *Layer, UINT8 Protocol, const GUID *PortField, UINT16 Port)
{
    FWPM_FILTER_CONDITION0 Conditions[2];
    FWPM_FILTER0 Filter;
    UINT64 Id = 0;
    DWORD Error;

    ZeroMemory(Conditions, sizeof(Conditions));
    Conditions[0].fieldKey = FWPM_CONDITION_IP_PROTOCOL;
    Conditions[0].matchType = FWP_MATCH_EQUAL;
    Conditions[0].conditionValue.type = FWP_UINT8;
    Conditions[0].conditionValue.uint8 = Protocol;
    Conditions[1].fieldKey = *PortField;
    Conditions[1].matchType = FWP_MATCH_EQUAL;
    Conditions[1].conditionValue.type = FWP_UINT16;
    Conditions[1].conditionValue.uint16 = Port;

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.displayData.name = L"net event test";
    Filter.layerKey = *Layer;
    Filter.action.type = FWP_ACTION_BLOCK;
    Filter.numFilterConditions = ARRAYSIZE(Conditions);
    Filter.filterCondition = Conditions;
    Error = FwpmFilterAdd0(Engine, &Filter, NULL, &Id);
    ok(Error == ERROR_SUCCESS, "FwpmFilterAdd0 returned %lu\n", Error);
    return Id;
}

static SOCKET
BindLoopback(int Type, struct sockaddr_in *Address)
{
    SOCKET Socket = socket(AF_INET, Type, 0);
    int Length = sizeof(*Address);

    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Socket, (struct sockaddr *)Address, sizeof(*Address)) == 0, "bind: %d\n", WSAGetLastError());
    ok(getsockname(Socket, (struct sockaddr *)Address, &Length) == 0, "getsockname: %d\n", WSAGetLastError());
    return Socket;
}

static void
CheckUser(const FWPM_NET_EVENT_HEADER0 *Header)
{
    union
    {
        TOKEN_USER User;
        BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } Info;
    HANDLE Token;
    DWORD Size;

    ok(Header->flags & FWPM_NET_EVENT_FLAG_USER_ID_SET, "no user, flags %#x\n", Header->flags);
    if (!(Header->flags & FWPM_NET_EVENT_FLAG_USER_ID_SET))
        return;
    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token), "OpenProcessToken: %lu\n", GetLastError());
    ok(GetTokenInformation(Token, TokenUser, &Info, sizeof(Info), &Size), "TokenUser: %lu\n", GetLastError());
    ok(EqualSid(Header->userId, Info.User.User.Sid), "another user\n");
    CloseHandle(Token);
}

static void
TestLongPath(HANDLE Engine, UINT16 Port, UINT64 Filter)
{
    FWPM_NET_EVENT0 **Events = NULL;
    FWP_BYTE_BLOB *AppId = NULL;
    WCHAR Module[MAX_PATH], Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Enum = NULL;
    UINT32 Count = 0, Index;
    BOOL Found = FALSE;
    DWORD Error, Length;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    Length = GetTempPathW(ARRAYSIZE(Path), Path);
    if (!Length || Length >= ARRAYSIZE(Path))
    {
        ok(0, "GetTempPathW returned %lu\n", Length);
        return;
    }
    /* The event names the image with short directory aliases expanded. */
    Length = GetLongPathNameW(Path, Path, ARRAYSIZE(Path));
    if (!Length || Length > MAX_PATH - 10)
    {
        skip("Cannot construct the test path (expanded directory length %lu)\n", Length);
        return;
    }
    while (Length < MAX_PATH - 10)
        Path[Length++] = L'n';
    lstrcpyW(Path + Length, L".exe");
    ok(CopyFileW(Module, Path, FALSE), "CopyFileW: %lu\n", GetLastError());

    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\" netevent connect %u", Path, Port);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcessW: %lu\n", GetLastError());
        DeleteFileW(Path);
        return;
    }
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    Error = FwpmGetAppIdFromFileName0(Path, &AppId);
    ok(Error == ERROR_SUCCESS, "FwpmGetAppIdFromFileName0 returned %lu\n", Error);
    ok(AppId != NULL && AppId->size > 520, "the path is too short for this test\n");
    Error = FwpmNetEventCreateEnumHandle0(Engine, NULL, &Enum);
    ok(Error == ERROR_SUCCESS, "FwpmNetEventCreateEnumHandle0 returned %lu\n", Error);
    if (Error == ERROR_SUCCESS && AppId != NULL)
    {
        Error = FwpmNetEventEnum0(Engine, Enum, 0xffffffff, &Events, &Count);
        ok(Error == ERROR_SUCCESS, "FwpmNetEventEnum0 returned %lu\n", Error);
        for (Index = 0; Error == ERROR_SUCCESS && Index < Count; Index++)
        {
            if (Events[Index]->type == FWPM_NET_EVENT_TYPE_CLASSIFY_DROP &&
                Events[Index]->classifyDrop->filterId == Filter &&
                Events[Index]->header.appId.size == AppId->size &&
                !memcmp(Events[Index]->header.appId.data, AppId->data, AppId->size))
            {
                Found = TRUE;
            }
        }
        ok(Found, "no drop event names the program with the long path\n");
        for (Index = 0; !Found && Index < Count; Index++)
        {
            if (Events[Index]->type != FWPM_NET_EVENT_TYPE_CLASSIFY_DROP ||
                Events[Index]->classifyDrop->filterId != Filter)
                continue;
            trace("flags %#x appId %u bytes (expected %u) %.*ls\n", Events[Index]->header.flags,
                  Events[Index]->header.appId.size, AppId->size,
                  (int)(Events[Index]->header.appId.size / sizeof(WCHAR)),
                  Events[Index]->header.appId.data ? (PCWSTR)Events[Index]->header.appId.data : L"");
        }
        if (!Found)
            trace("%u events, long path %ls\n", Count, Path);
    }
    if (Events != NULL)
        FwpmFreeMemory0((void **)&Events);
    if (Enum != NULL)
        FwpmNetEventDestroyEnumHandle0(Engine, Enum);
    if (AppId != NULL)
        FwpmFreeMemory0((void **)&AppId);
    DeleteFileW(Path);
}

typedef DWORD (WINAPI *PCREATE_ALLOWED)(HANDLE, HANDLE *);
typedef DWORD (WINAPI *PCOLLECT_ALLOWED)(HANDLE, BOOL);
typedef UINT32 (WINAPI *PEVENT_PROCESS)(const FWPM_NET_EVENT0 *);

static void
CountAllowed(HANDLE Engine, UINT16 Port, UINT32 *Sent, UINT32 *Received)
{
    HMODULE Module = GetModuleHandleW(L"fwpuclnt.dll");
    PCREATE_ALLOWED Create = (PCREATE_ALLOWED)GetProcAddress(Module, "FwpmLiberNtNetEventCreateAllowedEnumHandle0");
    PEVENT_PROCESS GetProcess = (PEVENT_PROCESS)GetProcAddress(Module, "FwpmLiberNtNetEventGetProcessId0");
    FWPM_NET_EVENT0 **Events = NULL;
    HANDLE Enum = NULL;
    UINT32 Count = 0, Index;

    *Sent = *Received = 0;
    ok(Create(Engine, &Enum) == ERROR_SUCCESS, "no allowed events\n");
    ok(FwpmNetEventEnum0(Engine, Enum, 0xffffffff, &Events, &Count) == ERROR_SUCCESS, "no enumeration\n");
    for (Index = 0; Index < Count; Index++)
    {
        const FWPM_NET_EVENT0 *Event = Events[Index];
        BOOL Outbound = Event->classifyDrop->layerId == RUNTIME_LAYER_ALE_AUTH_CONNECT_V4;

        if ((Outbound ? Event->header.remotePort : Event->header.localPort) != Port)
            continue;
        ok(Event->type == FWPM_NET_EVENT_TYPE_CLASSIFY_ALLOW, "type %d\n", Event->type);
        ok(GetProcess(Event) == GetCurrentProcessId(), "process %u\n", GetProcess(Event));
        if (Outbound)
            (*Sent)++;
        else
            (*Received)++;
    }
    if (Events != NULL)
        FwpmFreeMemory0((void **)&Events);
    FwpmNetEventDestroyEnumHandle0(Engine, Enum);
}

static void
Connect(SOCKET Server, const struct sockaddr_in *Address)
{
    SOCKET Client = socket(AF_INET, SOCK_STREAM, 0), Accepted;

    ok(connect(Client, (const struct sockaddr *)Address, sizeof(*Address)) == 0, "connect: %d\n", WSAGetLastError());
    Accepted = accept(Server, NULL, NULL);
    closesocket(Accepted);
    closesocket(Client);
}

static void
TestAllowed(HANDLE Engine)
{
    HMODULE Module = GetModuleHandleW(L"fwpuclnt.dll");
    PCOLLECT_ALLOWED Collect = (PCOLLECT_ALLOWED)GetProcAddress(Module, "FwpmLiberNtNetEventCollectAllowed0");
    struct sockaddr_in Address;
    UINT32 Sent, Received;
    UINT64 Outbound, Inbound;
    SOCKET Server;

    if (Collect == NULL)
    {
        skip("Reading allowed connections is private to LiberNT\n");
        return;
    }
    Outbound = AddBlockFilter(Engine, &FWPM_LAYER_ALE_AUTH_CONNECT_V4, IPPROTO_TCP, &FWPM_CONDITION_IP_REMOTE_PORT, 1);
    Inbound = AddBlockFilter(Engine, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4, IPPROTO_TCP,
                             &FWPM_CONDITION_IP_LOCAL_PORT, 1);
    Server = BindLoopback(SOCK_STREAM, &Address);
    ok(listen(Server, 1) == 0, "listen: %d\n", WSAGetLastError());

    Connect(Server, &Address);
    CountAllowed(Engine, ntohs(Address.sin_port), &Sent, &Received);
    ok(!Sent && !Received, "recorded while nobody asked: %u %u\n", Sent, Received);

    ok(Collect(Engine, TRUE) == ERROR_SUCCESS, "collect failed\n");
    Connect(Server, &Address);
    CountAllowed(Engine, ntohs(Address.sin_port), &Sent, &Received);
    ok(Sent == 1 && Received == 1, "one connection: sent %u, received %u\n", Sent, Received);
    ok(Collect(Engine, FALSE) == ERROR_SUCCESS, "collect failed\n");

    closesocket(Server);
    FwpmFilterDeleteById0(Engine, Outbound);
    FwpmFilterDeleteById0(Engine, Inbound);
}

static void
ConnectChild(UINT16 Port)
{
    struct sockaddr_in Address = { AF_INET };
    SOCKET Client;
    WSADATA Data;

    WSAStartup(MAKEWORD(2, 2), &Data);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(Port);
    Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == SOCKET_ERROR, "the connection went out\n");
    closesocket(Client);
    WSACleanup();
}

static void
CheckEvent(HANDLE Engine, UINT8 Protocol, UINT16 Port, BOOL Local, UINT64 FilterId, UINT16 LayerId)
{
    FWPM_NET_EVENT0 **Events = NULL;
    FWPM_NET_EVENT0 *Found = NULL;
    FWP_BYTE_BLOB *AppId = NULL;
    WCHAR Path[MAX_PATH];
    HANDLE Enum = NULL;
    UINT32 Count = 0, Index;
    DWORD Error;

    Error = FwpmNetEventCreateEnumHandle0(Engine, NULL, &Enum);
    ok(Error == ERROR_SUCCESS, "FwpmNetEventCreateEnumHandle0 returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = FwpmNetEventEnum0(Engine, Enum, 0xffffffff, &Events, &Count);
    ok(Error == ERROR_SUCCESS, "FwpmNetEventEnum0 returned %lu\n", Error);
    for (Index = 0; Error == ERROR_SUCCESS && Index < Count; Index++)
    {
        if (Events[Index]->type == FWPM_NET_EVENT_TYPE_CLASSIFY_DROP &&
            Events[Index]->classifyDrop->filterId == FilterId)
        {
            Found = Events[Index];
        }
    }

    ok(Found != NULL, "no drop event for protocol %u among %u events\n", Protocol, Count);
    if (Found != NULL)
    {
        UINT32 Needed = FWPM_NET_EVENT_FLAG_IP_PROTOCOL_SET | FWPM_NET_EVENT_FLAG_LOCAL_ADDR_SET |
                        FWPM_NET_EVENT_FLAG_REMOTE_ADDR_SET | FWPM_NET_EVENT_FLAG_LOCAL_PORT_SET |
                        FWPM_NET_EVENT_FLAG_REMOTE_PORT_SET | FWPM_NET_EVENT_FLAG_APP_ID_SET |
                        FWPM_NET_EVENT_FLAG_IP_VERSION_SET;

        ok((Found->header.flags & Needed) == Needed, "flags %#x\n", Found->header.flags);
        ok(Found->header.ipVersion == FWP_IP_VERSION_V4, "version %d\n", Found->header.ipVersion);
        ok(Found->header.ipProtocol == Protocol, "protocol %u\n", Found->header.ipProtocol);
        ok(Found->header.localAddrV4 == INADDR_LOOPBACK, "local %#x\n", Found->header.localAddrV4);
        ok(Found->header.remoteAddrV4 == INADDR_LOOPBACK, "remote %#x\n", Found->header.remoteAddrV4);
        ok((Local ? Found->header.localPort : Found->header.remotePort) == Port, "ports %u %u, expected %u\n",
           Found->header.localPort, Found->header.remotePort, Port);
        ok(Found->classifyDrop->layerId == LayerId, "layer %u\n", Found->classifyDrop->layerId);

        GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
        Error = FwpmGetAppIdFromFileName0(Path, &AppId);
        ok(Error == ERROR_SUCCESS, "FwpmGetAppIdFromFileName0 returned %lu\n", Error);
        if (Error == ERROR_SUCCESS)
        {
            ok(Found->header.appId.size == AppId->size &&
               !memcmp(Found->header.appId.data, AppId->data, AppId->size),
               "app %ls\n", (PCWSTR)Found->header.appId.data);
            FwpmFreeMemory0((void **)&AppId);
        }
        CheckUser(&Found->header);
    }

    if (Events != NULL)
        FwpmFreeMemory0((void **)&Events);
    Error = FwpmNetEventDestroyEnumHandle0(Engine, Enum);
    ok(Error == ERROR_SUCCESS, "FwpmNetEventDestroyEnumHandle0 returned %lu\n", Error);
}

START_TEST(netevent)
{
    FWPM_SESSION0 Session;
    struct sockaddr_in Listener, Receiver;
    SOCKET Server, Client, Datagram, Sender;
    HANDLE Engine = NULL;
    WSADATA Data;
    UINT64 Filter;
    DWORD Error, Timeout = 1000;
    char Byte = 0;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) == 4 && !strcmp(Arguments[2], "connect"))
    {
        ConnectChild((UINT16)atoi(Arguments[3]));
        return;
    }
    ZeroMemory(&Session, sizeof(Session));
    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    ok(Error == ERROR_SUCCESS, "FwpmEngineOpen0 returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    WSAStartup(MAKEWORD(2, 2), &Data);

    Server = BindLoopback(SOCK_STREAM, &Listener);
    ok(listen(Server, 1) == 0, "listen: %d\n", WSAGetLastError());
    Filter = AddBlockFilter(Engine, &FWPM_LAYER_ALE_AUTH_CONNECT_V4, IPPROTO_TCP,
                            &FWPM_CONDITION_IP_REMOTE_PORT, ntohs(Listener.sin_port));
    if (Filter == 0)
    {
        skip("Adding a filter needs an elevated run\n");
        goto Exit;
    }

    Client = socket(AF_INET, SOCK_STREAM, 0);
    Error = connect(Client, (struct sockaddr *)&Listener, sizeof(Listener)) ? WSAGetLastError() : 0;
    ok(Error == WSAEACCES, "connect returned %lu\n", Error);
    closesocket(Client);
    CheckEvent(Engine, IPPROTO_TCP, ntohs(Listener.sin_port), FALSE, Filter, RUNTIME_LAYER_ALE_AUTH_CONNECT_V4);
    TestLongPath(Engine, ntohs(Listener.sin_port), Filter);

    Datagram = BindLoopback(SOCK_DGRAM, &Receiver);
    setsockopt(Datagram, SOL_SOCKET, SO_RCVTIMEO, (char *)&Timeout, sizeof(Timeout));
    Filter = AddBlockFilter(Engine, &FWPM_LAYER_ALE_AUTH_RECV_ACCEPT_V4, IPPROTO_UDP,
                            &FWPM_CONDITION_IP_LOCAL_PORT, ntohs(Receiver.sin_port));
    Sender = socket(AF_INET, SOCK_DGRAM, 0);
    ok(sendto(Sender, &Byte, 1, 0, (struct sockaddr *)&Receiver, sizeof(Receiver)) == 1,
       "sendto: %d\n", WSAGetLastError());
    ok(recv(Datagram, &Byte, 1, 0) == SOCKET_ERROR, "a blocked datagram arrived\n");
    CheckEvent(Engine, IPPROTO_UDP, ntohs(Receiver.sin_port), TRUE, Filter, RUNTIME_LAYER_ALE_AUTH_RECV_ACCEPT_V4);
    closesocket(Sender);
    closesocket(Datagram);
    TestAllowed(Engine);

Exit:
    closesocket(Server);
    WSACleanup();
    FwpmEngineClose0(Engine);
}
