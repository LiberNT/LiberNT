/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the lines that the firewall writes for dropped connections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <windows.h>
#include <fwpmu.h>
#include <fwpmk.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <stdio.h>

#include "mpssvc_policy.h"

static void
BuildEvent(FWPM_NET_EVENT0 *Event, FWPM_NET_EVENT_CLASSIFY_DROP0 *Drop, UINT16 Layer, UINT8 Protocol)
{
    SYSTEMTIME Time = { 2026, 3, 0, 7, 9, 5, 4, 0 };
    FILETIME Local;

    ZeroMemory(Event, sizeof(*Event));
    ZeroMemory(Drop, sizeof(*Drop));
    SystemTimeToFileTime(&Time, &Local);
    LocalFileTimeToFileTime(&Local, &Event->header.timeStamp);
    Event->header.ipVersion = FWP_IP_VERSION_V4;
    Event->header.ipProtocol = Protocol;
    Event->header.localAddrV4 = 0xC0A8010A;
    Event->header.remoteAddrV4 = 0x0A000001;
    Event->header.localPort = 445;
    Event->header.remotePort = 50000;
    Event->type = FWPM_NET_EVENT_TYPE_CLASSIFY_DROP;
    Drop->layerId = Layer;
    Event->classifyDrop = Drop;
}

static void
CheckLine(const FWPM_NET_EVENT0 *Event, const char *Expected)
{
    char Line[256] = "";

    ok(MpsFormatEvent(Event, 0, Line, sizeof(Line)), "no line\n");
    ok(!strcmp(Line, Expected), "line '%s', expected '%s'\n", Line, Expected);
}

static DWORD
ReadLog(PCWSTR Path, char *Buffer, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Read = 0;

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    ReadFile(File, Buffer, Size - 1, &Read, NULL);
    Buffer[Read] = 0;
    CloseHandle(File);
    return Read;
}

static void
TestDroppedProgram(void)
{
    FWPM_NET_EVENT_CLASSIFY_DROP0 Drop;
    FWPM_NET_EVENT0 Event;
    FWP_BYTE_BLOB *AppId = NULL;
    WCHAR Module[MAX_PATH], Path[MAX_PATH];
    DWORD Error;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    Error = FwpmGetAppIdFromFileName0(Module, &AppId);
    ok(Error == ERROR_SUCCESS, "FwpmGetAppIdFromFileName0 returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    BuildEvent(&Event, &Drop, 44, IPPROTO_UDP);
    Event.header.appId = *AppId;
    Event.header.flags |= FWPM_NET_EVENT_FLAG_APP_ID_SET;
    ok(MpsGetDroppedProgram(&Event, Path, ARRAYSIZE(Path)), "no program\n");
    ok(!lstrcmpiW(Path, Module), "path %ls, expected %ls\n", Path, Module);
    Drop.layerId = 46;
    ok(MpsGetDroppedProgram(&Event, Path, ARRAYSIZE(Path)), "no program over IPv6\n");
    ok(!MpsGetDroppedProgram(&Event, Path, 4), "a path in a short buffer\n");
    Drop.layerId = 48;
    ok(!MpsGetDroppedProgram(&Event, Path, ARRAYSIZE(Path)), "a program for an outbound drop\n");
    Drop.layerId = 44;
    Event.header.ipProtocol = IPPROTO_TCP;
    ok(!MpsGetDroppedProgram(&Event, Path, ARRAYSIZE(Path)), "a program for a TCP drop\n");
    Event.header.ipProtocol = IPPROTO_UDP;
    Event.header.flags &= ~FWPM_NET_EVENT_FLAG_APP_ID_SET;
    ok(!MpsGetDroppedProgram(&Event, Path, ARRAYSIZE(Path)), "a program without an application\n");
    FwpmFreeMemory0((void **)&AppId);
}

static void
SetLog(HKEY Key, PCWSTR Profile, PCWSTR Path)
{
    DWORD Enabled = 1;

    RegSetKeyValueW(Key, Profile, L"LogDroppedPackets", REG_DWORD, &Enabled, sizeof(Enabled));
    RegSetKeyValueW(Key, Profile, L"LogFilePath", REG_SZ, Path, (DWORD)(wcslen(Path) + 1) * sizeof(WCHAR));
}

static void
TestInterfaceProfile(void)
{
    static const MPS_INTERFACES Two = { 2, { { MPS_PROFILE_PRIVATE, 5 }, { MPS_PROFILE_PUBLIC, 7 } } };
    ULONG Both = MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC;
    FWPM_NET_EVENT_CLASSIFY_DROP0 Drop;
    FWPM_NET_EVENT0 Event;
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    DWORD Loopback = 0, Session = 0, Best;
    SOCKET Socket;
    WSADATA Data;

    ok(MpsGetEventProfiles(&Two, 5, Both) == MPS_PROFILE_PRIVATE, "private interface\n");
    ok(MpsGetEventProfiles(&Two, 7, Both) == MPS_PROFILE_PUBLIC, "public interface\n");
    ok(MpsGetEventProfiles(&Two, 9, Both) == Both, "unknown interface\n");
    ok(MpsGetEventProfiles(NULL, 5, Both) == Both, "no interfaces\n");

    BuildEvent(&Event, &Drop, 44, IPPROTO_UDP);
    Event.header.localAddrV4 = INADDR_LOOPBACK;
    ok(GetBestInterface(htonl(INADDR_LOOPBACK), &Best) == NO_ERROR, "GetBestInterface failed\n");
    Loopback = MpsFindEventInterface(&Event);
    ok(Loopback == Best, "interface %lu, expected %lu\n", Loopback, Best);
    Event.header.localAddrV4 = 0xCB007109;
    ok(MpsFindEventInterface(&Event) == 0, "an interface for a foreign address\n");

    WSAStartup(MAKEWORD(2, 2), &Data);
    Socket = socket(AF_INET, SOCK_DGRAM, 0);
    bind(Socket, (struct sockaddr *)&Address, sizeof(Address));
    getsockname(Socket, (struct sockaddr *)&Address, &Length);
    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    Event.header.localPort = ntohs(Address.sin_port);
    ok(MpsGetEndpointSession(&Event) == Session, "session %lu, expected %lu\n",
       MpsGetEndpointSession(&Event), Session);
    closesocket(Socket);
    ok(MpsGetEndpointSession(&Event) == 0xFFFFFFFF, "a session for a closed port\n");
    WSACleanup();
}

static void
TestLogByInterface(void)
{
    MPS_INTERFACES Interfaces = { 1 };
    MPS_LOG_POSITION Position = { 0 };
    WCHAR Directory[MAX_PATH], Private[MAX_PATH], Public[MAX_PATH];
    FWPM_FILTER_CONDITION0 Condition;
    FWPM_SESSION0 Session = { 0 };
    FWPM_FILTER0 Filter = { 0 };
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    FILETIME Now;
    HANDLE Engine;
    SOCKET Server, Client;
    WSADATA Data;
    UINT64 Id;
    HKEY Key;
    DWORD Error;

    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    ok(Error == ERROR_SUCCESS, "FwpmEngineOpen0 returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    WSAStartup(MAKEWORD(2, 2), &Data);
    Server = socket(AF_INET, SOCK_STREAM, 0);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(Server, (struct sockaddr *)&Address, sizeof(Address));
    listen(Server, 1);
    getsockname(Server, (struct sockaddr *)&Address, &Length);

    ZeroMemory(&Condition, sizeof(Condition));
    Condition.fieldKey = FWPM_CONDITION_IP_REMOTE_PORT;
    Condition.matchType = FWP_MATCH_EQUAL;
    Condition.conditionValue.type = FWP_UINT16;
    Condition.conditionValue.uint16 = ntohs(Address.sin_port);
    Filter.displayData.name = L"log by interface test";
    Filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V4;
    Filter.action.type = FWP_ACTION_BLOCK;
    Filter.numFilterConditions = 1;
    Filter.filterCondition = &Condition;
    if (FwpmFilterAdd0(Engine, &Filter, NULL, &Id) != ERROR_SUCCESS)
    {
        skip("Adding a filter needs an elevated run\n");
        goto Exit;
    }

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetTempFileNameW(Directory, L"fwp", 0, Private);
    GetTempFileNameW(Directory, L"fwq", 0, Public);
    DeleteFileW(Private);
    DeleteFileW(Public);
    RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LiberNT\\MpsLogTest", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    SetLog(Key, L"StandardProfile\\Logging", Private);
    SetLog(Key, L"PublicProfile\\Logging", Public);

    Interfaces.Entries[0].Profile = MPS_PROFILE_PUBLIC;
    GetBestInterface(htonl(INADDR_LOOPBACK), &Interfaces.Entries[0].Index);
    GetSystemTimeAsFileTime(&Now);
    Position.Drops.Time = ((UINT64)Now.dwHighDateTime << 32) | Now.dwLowDateTime;
    Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == SOCKET_ERROR, "the connection went out\n");
    closesocket(Client);
    MpsLogEvents(Engine, Key, MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC, &Interfaces, &Position);

    ok(GetFileAttributesW(Public) != INVALID_FILE_ATTRIBUTES, "the public log is missing\n");
    ok(GetFileAttributesW(Private) == INVALID_FILE_ATTRIBUTES, "the private log got a public drop\n");
    DeleteFileW(Private);
    DeleteFileW(Public);
    RegCloseKey(Key);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\LiberNT\\MpsLogTest");
Exit:
    closesocket(Server);
    WSACleanup();
    FwpmEngineClose0(Engine);
}

START_TEST(mpssvc_log)
{
    static const char Header[] =
        "#Version: 1.5\r\n"
        "#Software: Microsoft Windows Firewall\r\n"
        "#Time Format: Local\r\n"
        "#Fields: date time action protocol src-ip dst-ip src-port dst-port size tcpflags tcpsyn tcpack tcpwin "
        "icmptype icmpcode info path pid\r\n\r\n";
    FWPM_NET_EVENT_CLASSIFY_DROP0 Drop;
    FWPM_NET_EVENT0 Event;
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    char Buffer[4096], Line[64], Long[256];
    DWORD Size, Index;

    TestDroppedProgram();
    TestInterfaceProfile();
    TestLogByInterface();

    BuildEvent(&Event, &Drop, 44, IPPROTO_TCP);
    CheckLine(&Event, "2026-03-07 09:05:04 DROP TCP 10.0.0.1 192.168.1.10 50000 445 - - - - - - - - RECEIVE -");
    BuildEvent(&Event, &Drop, 48, IPPROTO_UDP);
    CheckLine(&Event, "2026-03-07 09:05:04 DROP UDP 192.168.1.10 10.0.0.1 445 50000 - - - - - - - - SEND -");
    BuildEvent(&Event, &Drop, 48, IPPROTO_ICMP);
    CheckLine(&Event, "2026-03-07 09:05:04 DROP ICMP 192.168.1.10 10.0.0.1 - - - - - - - - - - SEND -");
    BuildEvent(&Event, &Drop, 46, 47);
    Event.header.ipVersion = FWP_IP_VERSION_V6;
    ZeroMemory(&Event.header.localAddrV6, sizeof(Event.header.localAddrV6));
    ZeroMemory(&Event.header.remoteAddrV6, sizeof(Event.header.remoteAddrV6));
    Event.header.localAddrV6.byteArray16[15] = 1;
    Event.header.remoteAddrV6.byteArray16[0] = 0xfe;
    Event.header.remoteAddrV6.byteArray16[1] = 0x80;
    Event.header.remoteAddrV6.byteArray16[15] = 2;
    CheckLine(&Event, "2026-03-07 09:05:04 DROP 47 fe80::2 ::1 - - - - - - - - - - RECEIVE -");
    BuildEvent(&Event, &Drop, 48, IPPROTO_TCP);
    Event.type = FWPM_NET_EVENT_TYPE_CLASSIFY_ALLOW;
    ok(MpsFormatEvent(&Event, 23796, Long, sizeof(Long)), "no line\n");
    ok(!strcmp(Long, "2026-03-07 09:05:04 ALLOW TCP 192.168.1.10 10.0.0.1 445 50000 0 - 0 0 0 - - - SEND 23796"),
       "line '%s'\n", Long);
    BuildEvent(&Event, &Drop, 44, IPPROTO_UDP);
    Event.type = FWPM_NET_EVENT_TYPE_CLASSIFY_ALLOW;
    ok(MpsFormatEvent(&Event, 4, Long, sizeof(Long)), "no line\n");
    ok(!strcmp(Long, "2026-03-07 09:05:04 ALLOW UDP 10.0.0.1 192.168.1.10 50000 445 0 - - - - - - - RECEIVE 4"),
       "line '%s'\n", Long);
    BuildEvent(&Event, &Drop, 1, IPPROTO_TCP);
    ok(!MpsFormatEvent(&Event, 0, Line, sizeof(Line)), "a line for an unknown layer\n");
    BuildEvent(&Event, &Drop, 44, IPPROTO_TCP);
    ok(!MpsFormatEvent(&Event, 0, Line, 20), "a line in a short buffer\n");

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetTempFileNameW(Directory, L"fwl", 0, Path);
    DeleteFileW(Path);

    ok(MpsAppendLog(Path, "first", 1), "append failed: %lu\n", GetLastError());
    ok(MpsAppendLog(Path, "second", 1), "append failed: %lu\n", GetLastError());
    ReadLog(Path, Buffer, sizeof(Buffer));
    ok(!strncmp(Buffer, Header, sizeof(Header) - 1), "header '%s'\n", Buffer);
    ok(!strcmp(Buffer + sizeof(Header) - 1, "first\r\nsecond\r\n"), "body '%s'\n", Buffer + sizeof(Header) - 1);

    for (Index = 0; Index < 200; Index++)
    {
        snprintf(Line, sizeof(Line), "line %03lu", Index);
        MpsAppendLog(Path, Line, 1);
    }
    Size = ReadLog(Path, Buffer, sizeof(Buffer));
    ok(Size <= 1024, "size %lu\n", Size);
    ok(!strncmp(Buffer, Header, sizeof(Header) - 1), "header '%s'\n", Buffer);
    ok(strstr(Buffer, "line 199\r\n") != NULL, "the newest line is gone\n");
    ok(strstr(Buffer, "first") == NULL, "the oldest line stayed\n");
    ok(!strncmp(Buffer + sizeof(Header) - 1, "line ", 5), "a partial line: '%.20s'\n", Buffer + sizeof(Header) - 1);
    DeleteFileW(Path);
}
