/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Errors and results of gethostname, gethostbyaddr, getservbyname and their relatives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#define CLUSTER_VARIABLE L"_CLUSTER_NETWORK_NAME_"
#define NAME_LENGTH      256
#define HTTP_PORT        80
#define UNTOUCHED        'x'

static void
CheckHostName(const char *What, char *Name, int Length, int Error)
{
    int Result;

    WSASetLastError(0);
    Result = gethostname(Name, Length);
    ok(Result == (Error ? SOCKET_ERROR : 0), "gethostname, %s: %d\n", What, Result);
    ok(WSAGetLastError() == Error || (!Error && !Result), "gethostname, %s: error %d, expected %d\n", What, WSAGetLastError(), Error);
}

static void
CheckHostNameW(const char *What, WCHAR *Name, int Length, int Error)
{
    int Result;

    WSASetLastError(0);
    Result = GetHostNameW(Name, Length);
    ok(Result == (Error ? SOCKET_ERROR : 0), "GetHostNameW, %s: %d\n", What, Result);
    ok(WSAGetLastError() == Error || (!Error && !Result), "GetHostNameW, %s: error %d, expected %d\n", What, WSAGetLastError(), Error);
}

static void
CheckNoService(const char *What, struct servent *Service, int Error)
{
    ok(!Service, "%s: found\n", What);
    ok(WSAGetLastError() == Error, "%s: error %d, expected %d\n", What, WSAGetLastError(), Error);
    WSASetLastError(0);
}

static void
TestNotStarted(void)
{
    WCHAR Wide[NAME_LENGTH];
    char Name[NAME_LENGTH];

    CheckHostName("not started", Name, sizeof(Name), WSANOTINITIALISED);
    CheckHostName("not started, no buffer", NULL, sizeof(Name), WSANOTINITIALISED);
    CheckHostNameW("not started", Wide, _countof(Wide), WSANOTINITIALISED);
    CheckNoService("not started", getservbyname("http", "tcp"), WSANOTINITIALISED);
    CheckNoService("not started, no name", getservbyname(NULL, NULL), WSANOTINITIALISED);
}

static void
TestHostName(void)
{
    char Name[NAME_LENGTH], Again[NAME_LENGTH];
    WCHAR Wide[NAME_LENGTH], WideAgain[NAME_LENGTH];
    int Length;

    CheckHostName("large buffer", Name, sizeof(Name), 0);
    Length = (int)strlen(Name);
    ok(Length > 0, "An empty name\n");
    CheckHostName("exact buffer", Again, Length + 1, 0);
    ok_str(Again, Name);

    memset(Again, UNTOUCHED, sizeof(Again));
    CheckHostName("small buffer", Again, Length, WSAEFAULT);
    ok(Again[Length] == UNTOUCHED, "Written behind the buffer\n");
    CheckHostName("empty buffer", Again, 0, WSAEFAULT);
    CheckHostName("negative length", Again, -1, WSAEFAULT);
    CheckHostName("no buffer", NULL, sizeof(Again), WSAEFAULT);

    CheckHostNameW("large buffer", Wide, _countof(Wide), 0);
    Length = (int)wcslen(Wide);
    CheckHostNameW("exact buffer", WideAgain, Length + 1, 0);
    ok_wstr(WideAgain, Wide);
    CheckHostNameW("small buffer", WideAgain, Length, WSAEFAULT);
    CheckHostNameW("empty buffer", WideAgain, 0, WSAEFAULT);
    CheckHostNameW("negative length", WideAgain, -1, WSAEFAULT);
    CheckHostNameW("no buffer", NULL, _countof(WideAgain), WSAEFAULT);

    SetEnvironmentVariableW(CLUSTER_VARIABLE, L"Cluster");
    CheckHostName("cluster", Name, sizeof("Cluster"), 0);
    ok_str(Name, "Cluster");
    CheckHostName("cluster, small buffer", Name, sizeof("Cluster") - 1, WSAEFAULT);
    CheckHostNameW("cluster", Wide, sizeof("Cluster"), 0);
    ok_wstr(Wide, L"Cluster");
    CheckHostNameW("cluster, small buffer", Wide, sizeof("Cluster") - 1, WSAEFAULT);
    SetEnvironmentVariableW(CLUSTER_VARIABLE, NULL);
}

static void
TestHostByAddress(void)
{
    static const char LocalAddress[4] = { 127, 0, 0, 1 };
    static const int Types[] = { AF_UNSPEC, AF_UNIX, 99 };
    struct hostent *Host;
    ULONG Index;

    WSASetLastError(0);
    ok(!gethostbyaddr(NULL, sizeof(LocalAddress), AF_INET), "Found without an address\n");
    ok_int(WSAGetLastError(), WSAEINVAL);
    WSASetLastError(0);
    ok(!gethostbyaddr(LocalAddress, sizeof(LocalAddress), AF_INET6), "Found with a short address\n");
    ok_int(WSAGetLastError(), WSAEINVAL);

    if (!gethostbyaddr(LocalAddress, sizeof(LocalAddress), AF_INET))
    {
        skip("The local address has no name, error %d\n", WSAGetLastError());
        return;
    }

    /* Every other type is taken for IPv4 */
    for (Index = 0; Index < _countof(Types); Index++)
    {
        Host = gethostbyaddr(LocalAddress, 0, Types[Index]);
        ok(Host != NULL, "Type %d: error %d\n", Types[Index], WSAGetLastError());
        if (Host)
            ok(Host->h_addrtype == AF_INET && Host->h_length == 4, "Type %d gives %d, length %d\n", Types[Index], Host->h_addrtype, Host->h_length);
    }
}

static void
CheckHttp(const char *What, struct servent *Service)
{
    ok(Service != NULL, "%s: error %d\n", What, WSAGetLastError());
    if (Service)
    {
        ok_int(Service->s_port, htons(HTTP_PORT));
        ok_str(Service->s_name, "http");
        ok_str(Service->s_proto, "tcp");
    }
}

static void
TestServices(void)
{
    static char Long[1200];

    WSASetLastError(0);
    CheckNoService("no name", getservbyname(NULL, "tcp"), WSAEINVAL);
    CheckNoService("no name, no protocol", getservbyname(NULL, NULL), WSAEINVAL);

    if (!getservbyname("http", "tcp") && WSAGetLastError() == WSANO_RECOVERY)
    {
        skip("No file of services\n");
        return;
    }

    CheckHttp("http/tcp", getservbyname("http", "tcp"));
    CheckHttp("http", getservbyname("http", NULL));
    CheckHttp("80/tcp", getservbyport(htons(HTTP_PORT), "tcp"));
    CheckHttp("80", getservbyport(htons(HTTP_PORT), NULL));
    CheckHttp("80 and more bits", getservbyport(htons(HTTP_PORT) | 0x70000, "tcp"));

    WSASetLastError(0);
    CheckNoService("empty name", getservbyname("", "tcp"), WSANO_DATA);
    CheckNoService("unknown name", getservbyname("nosuchservice", "tcp"), WSANO_DATA);
    CheckNoService("unknown protocol", getservbyname("http", "xyz"), WSANO_DATA);
    CheckNoService("unknown port", getservbyport(0xFFFF, "tcp"), WSANO_DATA);
    memset(Long, 'b', sizeof(Long) - 1);
    CheckNoService("long name", getservbyname(Long, "tcp"), WSANO_DATA);
    CheckNoService("long protocol", getservbyport(htons(HTTP_PORT), Long), WSANO_DATA);
}

START_TEST(NameLookups)
{
    WSADATA Data;

    TestNotStarted();
    ok_int(WSAStartup(MAKEWORD(2, 2), &Data), 0);
    TestHostName();
    TestHostByAddress();
    TestServices();
    WSACleanup();
}
