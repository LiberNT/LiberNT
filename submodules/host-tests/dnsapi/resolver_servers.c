/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the server configuration the DNS resolver keeps between queries
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/dnsapi/precomp.h"
#undef RtlGetProcessHeap
#define RtlGetProcessHeap() NULL
#include <pthread.h>
static PWSTR wcstok_s(PWSTR text, PCWSTR delimiters, PWSTR *context);
#include "dll/win32/dnsapi/resolver.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <string.h>

static pthread_mutex_t Mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;

static int NotifyKey, ReadKey, Signaled;
static unsigned OpenEvents, OpenKeys;
static pthread_rwlock_t Lock = PTHREAD_RWLOCK_INITIALIZER;
static unsigned GaaCalls, Registrations, RegistryReads, SharedRequests, InRead;
static DWORD RegisterError, OpenNotifyError, GaaError;
static HANDLE RegisteredEvent;
static UCHAR ServerByte = 1;
static const WCHAR *SearchListValue = L"", *DomainValue = L"";
static int GaaGate, GaaReleased;
static int Outstanding;

void *NTAPI RtlAllocateHeap(void *heap, DWORD flags, SIZE_T size)
{
    (void)heap; (void)flags;
    Outstanding++;
    return malloc(size);
}

LOGICAL NTAPI RtlFreeHeap(void *heap, DWORD flags, void *p)
{
    (void)heap; (void)flags;
    if (p)
        Outstanding--;
    free(p);
    return TRUE;
}

int WINAPI WSAStartup(WORD version, WSADATA *data)
{
    (void)version; (void)data;
    return 0;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL initial, PCWSTR name)
{
    HANDLE event = &Signaled;

    (void)attributes; (void)name;
    assert(manual);
    assert(OpenEvents == 0);
    OpenEvents++;
    Signaled = initial;
    return event;
}

BOOL WINAPI CloseHandle(HANDLE event)
{
    assert(event == &Signaled && OpenEvents == 1 && !OpenKeys);
    OpenEvents--;
    return TRUE;
}

BOOL WINAPI DisableThreadLibraryCalls(HMODULE module)
{
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE event, DWORD timeout)
{
    int signaled;

    assert(timeout == 0);
    pthread_mutex_lock(&Mutex);
    signaled = Signaled;
    pthread_mutex_unlock(&Mutex);
    return signaled ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

BOOL WINAPI SetEvent(HANDLE event)
{
    pthread_mutex_lock(&Mutex);
    Signaled = 1;
    pthread_mutex_unlock(&Mutex);
    return TRUE;
}

BOOL WINAPI ResetEvent(HANDLE event)
{
    pthread_mutex_lock(&Mutex);
    Signaled = 0;
    pthread_mutex_unlock(&Mutex);
    return TRUE;
}

LONG WINAPI RegOpenKeyExW(HKEY root, PCWSTR path, DWORD options, DWORD access, HKEY *key)
{
    assert(root == HKEY_LOCAL_MACHINE);
    assert(!wcscmp(path, L"SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters"));
    assert(options == 0);
    if (access == KEY_NOTIFY)
    {
        if (OpenNotifyError)
            return OpenNotifyError;
        assert(OpenKeys == 0);
        OpenKeys++;
        *key = (HKEY)&NotifyKey;
        return ERROR_SUCCESS;
    }
    assert(access == KEY_READ);
    *key = (HKEY)&ReadKey;
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY key, PCWSTR value, LPDWORD reserved, LPDWORD type, PBYTE data, LPDWORD size)
{
    const WCHAR *text = !wcscmp(value, L"SearchList") ? SearchListValue : DomainValue;
    DWORD bytes = (DWORD)(wcslen(text) * sizeof(WCHAR));

    assert(key == (HKEY)&ReadKey);
    assert(!reserved);
    RegistryReads++;
    if (!text[0])
        return ERROR_FILE_NOT_FOUND;
    if (bytes > *size)
        return ERROR_MORE_DATA;
    memcpy(data, text, bytes);
    *size = bytes;
    *type = REG_SZ;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY key)
{
    if (key == (HKEY)&NotifyKey)
    {
        assert(OpenKeys == 1);
        OpenKeys--;
    }
    else
        assert(key == (HKEY)&ReadKey);
    return ERROR_SUCCESS;
}

LONG WINAPI RegNotifyChangeKeyValue(HKEY key, BOOL subtree, DWORD filter, HANDLE event, BOOL async)
{
    assert(key == (HKEY)&NotifyKey);
    assert(subtree && async);
    assert(filter == (REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET));
    assert(WaitForSingleObject(event, 0) == WAIT_TIMEOUT);
    if (RegisterError)
        return RegisterError;
    Registrations++;
    RegisteredEvent = event;
    return ERROR_SUCCESS;
}

typedef struct
{
    IP_ADAPTER_ADDRESSES Adapter;
    IP_ADAPTER_DNS_SERVER_ADDRESS Server;
    SOCKADDR_IN Address;
    IP_ADAPTER_DNS_SUFFIX Suffix;
    WCHAR DnsSuffix[8];
} FAKE_ADAPTER;

DWORD WINAPI GetAdaptersAddresses(ULONG family, ULONG flags, void *reserved, PIP_ADAPTER_ADDRESSES list, ULONG *size)
{
    FAKE_ADAPTER *fake = (FAKE_ADAPTER *)list;

    assert(family == AF_UNSPEC);
    assert(flags == (GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_FRIENDLY_NAME));
    assert(!reserved);
    assert(*size >= sizeof(*fake));
    pthread_mutex_lock(&Mutex);
    GaaCalls++;
    if (GaaGate)
    {
        InRead = 1;
        pthread_cond_broadcast(&Changed);
        while (!GaaReleased)
            pthread_cond_wait(&Changed, &Mutex);
    }
    pthread_mutex_unlock(&Mutex);
    if (GaaError)
        return GaaError;
    memset(fake, 0, sizeof(*fake));
    fake->Adapter.OperStatus = IfOperStatusUp;
    fake->Adapter.IfType = IF_TYPE_ETHERNET_CSMACD;
    fake->Adapter.Ipv4Metric = 25;
    fake->Adapter.FirstDnsServerAddress = &fake->Server;
    fake->Server.Address.lpSockaddr = (SOCKADDR *)&fake->Address;
    fake->Server.Address.iSockaddrLength = sizeof(fake->Address);
    fake->Address.sin_family = AF_INET;
    fake->Address.sin_addr.S_un.S_un_b.s_b1 = 192;
    fake->Address.sin_addr.S_un.S_un_b.s_b2 = 168;
    fake->Address.sin_addr.S_un.S_un_b.s_b4 = ServerByte;
    wcscpy(fake->DnsSuffix, L"lan");
    fake->Adapter.DnsSuffix = fake->DnsSuffix;
    return ERROR_SUCCESS;
}

void NTAPI RtlAcquireSRWLockShared(RTL_SRWLOCK *lock)
{
    pthread_mutex_lock(&Mutex);
    SharedRequests++;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);
    pthread_rwlock_rdlock(&Lock);
}

void NTAPI RtlReleaseSRWLockShared(RTL_SRWLOCK *lock)
{
    pthread_rwlock_unlock(&Lock);
}

void NTAPI RtlAcquireSRWLockExclusive(RTL_SRWLOCK *lock)
{
    pthread_rwlock_wrlock(&Lock);
}

void NTAPI RtlReleaseSRWLockExclusive(RTL_SRWLOCK *lock)
{
    pthread_rwlock_unlock(&Lock);
}

static PWSTR wcstok_s(PWSTR text, PCWSTR delimiters, PWSTR *context)
{
    PWSTR first = text ? text : *context;

    if (!first)
        return NULL;
    while (*first && wcschr(delimiters, *first))
        first++;
    if (!*first)
        return NULL;
    text = first;
    while (*text && !wcschr(delimiters, *text))
        text++;
    if (*text)
        *text++ = 0;
    *context = text;
    return first;
}

USHORT WINAPI htons(USHORT port)
{
    return __builtin_bswap16(port);
}

static RESOLVER_CONFIG Config;

static void Reset(void)
{
    HOST_CHECK(DllMain(NULL, DLL_PROCESS_DETACH, NULL));
    HOST_CHECK(!OpenKeys && !OpenEvents);
    if (OpenKeys || OpenEvents)
        exit(HOST_CHECK_DONE());
    HOST_CHECK(DllMain(NULL, DLL_PROCESS_ATTACH, NULL));
    memset(&ResolverServers, 0, sizeof(ResolverServers));
    GaaCalls = Registrations = RegistryReads = SharedRequests = InRead = 0;
    RegisterError = OpenNotifyError = GaaError = 0;
    RegisteredEvent = NULL;
    ServerByte = 1;
    SearchListValue = DomainValue = L"";
    GaaGate = GaaReleased = 0;
}

static void Load(PCWSTR name, DNS_STATUS expected)
{
    HOST_CHECK(ResolverLoadConfig(&Config, name) == expected);
    HOST_CHECK(Outstanding == 0);
}

static void TestServersAreKept(void)
{
    unsigned index;

    Reset();
    for (index = 0; index < 20; ++index)
    {
        Load(L"www.example.com", ERROR_SUCCESS);
        HOST_CHECK(Config.AdapterCount == 1);
        HOST_CHECK(Config.ServerCount == 1);
        HOST_CHECK(Config.Servers[0].Address.Ipv4.sin_addr.S_un.S_un_b.s_b4 == 1);
        HOST_CHECK(Config.Servers[0].Address.Ipv4.sin_port == htons(DNS_PORT));
        HOST_CHECK(Config.CandidateCount == 2);
        HOST_CHECK(!wcscmp(Config.Candidates[0], L"www.example.com"));
        HOST_CHECK(!wcscmp(Config.Candidates[1], L"www.example.com.lan"));
    }
    HOST_CHECK(GaaCalls == 1);
    HOST_CHECK(Registrations == 1);
    HOST_CHECK(RegistryReads == 2);
}

static void TestQueryStateDoesNotLeak(void)
{
    Reset();
    Load(L"www.example.com", ERROR_SUCCESS);
    Config.Servers[0].Sent = TRUE;
    Config.Servers[0].Failed = TRUE;
    Config.Servers[0].Rank = 9;
    Config.Adapters[0].Negative = TRUE;
    Load(L"www.example.com", ERROR_SUCCESS);
    HOST_CHECK(!Config.Servers[0].Sent && !Config.Servers[0].Failed && !Config.Servers[0].Rank);
    HOST_CHECK(!Config.Adapters[0].Negative);
    HOST_CHECK(GaaCalls == 1);
}

static void TestRegistryChangeReloads(void)
{
    Reset();
    SearchListValue = L"a.example, b.example";
    Load(L"host", ERROR_SUCCESS);
    HOST_CHECK(Config.CandidateCount == 2);
    HOST_CHECK(!wcscmp(Config.Candidates[0], L"host.a.example"));
    HOST_CHECK(!wcscmp(Config.Candidates[1], L"host.b.example"));
    Load(L"host", ERROR_SUCCESS);
    HOST_CHECK(!wcscmp(Config.Candidates[1], L"host.b.example"));

    ServerByte = 2;
    SearchListValue = L"";
    DomainValue = L"corp.example";
    SetEvent(RegisteredEvent);
    Load(L"host", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 2);
    HOST_CHECK(Registrations == 2);
    HOST_CHECK(Config.Servers[0].Address.Ipv4.sin_addr.S_un.S_un_b.s_b4 == 2);
    HOST_CHECK(Config.CandidateCount == 2);
    HOST_CHECK(!wcscmp(Config.Candidates[0], L"host.corp.example"));
    HOST_CHECK(!wcscmp(Config.Candidates[1], L"host.lan"));
    Load(L"host", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 2);
}

static void TestInvalidateReloads(void)
{
    Reset();
    Load(L"www.example.com", ERROR_SUCCESS);
    ServerByte = 3;
    ResolverInvalidateServers();
    Load(L"www.example.com", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 2);
    HOST_CHECK(Registrations == 1);
    HOST_CHECK(Config.Servers[0].Address.Ipv4.sin_addr.S_un.S_un_b.s_b4 == 3);
    Load(L"www.example.com", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 2);
}

static void TestUnwatchedConfigIsNotKept(void)
{
    Reset();
    RegisterError = ERROR_ACCESS_DENIED;
    Load(L"www.example.com", ERROR_SUCCESS);
    Load(L"www.example.com", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 2);
    HOST_CHECK(Config.ServerCount == 1);
    RegisterError = 0;
    Load(L"www.example.com", ERROR_SUCCESS);
    Load(L"www.example.com", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 3);
    HOST_CHECK(Registrations == 1);

    Reset();
    OpenNotifyError = ERROR_ACCESS_DENIED;
    Load(L"www.example.com", ERROR_SUCCESS);
    Load(L"www.example.com", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 2);
    HOST_CHECK(Registrations == 0);
}

static void TestNoServersIsNotKept(void)
{
    Reset();
    GaaError = ERROR_NO_DATA;
    Load(L"www.example.com", DNS_ERROR_NO_DNS_SERVERS);
    Load(L"www.example.com", DNS_ERROR_NO_DNS_SERVERS);
    HOST_CHECK(GaaCalls == 2);
    GaaError = 0;
    Load(L"www.example.com", ERROR_SUCCESS);
    Load(L"www.example.com", ERROR_SUCCESS);
    HOST_CHECK(GaaCalls == 3);
    HOST_CHECK(Registrations == 1);
}

static RESOLVER_CONFIG Concurrent[2];

static void *ConcurrentLoad(void *context)
{
    DNS_STATUS status = ResolverLoadConfig(context, L"www.example.com");
    assert(status == ERROR_SUCCESS);
    return NULL;
}

static void TestReloadIsShared(void)
{
    pthread_t first, second;
    unsigned requests;

    Reset();
    GaaGate = 1;
    if (pthread_create(&first, NULL, ConcurrentLoad, &Concurrent[0]) != 0)
        abort();
    pthread_mutex_lock(&Mutex);
    while (!InRead)
        pthread_cond_wait(&Changed, &Mutex);
    requests = SharedRequests;
    pthread_mutex_unlock(&Mutex);

    if (pthread_create(&second, NULL, ConcurrentLoad, &Concurrent[1]) != 0)
        abort();
    pthread_mutex_lock(&Mutex);
    while (SharedRequests == requests)
        pthread_cond_wait(&Changed, &Mutex);
    GaaReleased = 1;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Mutex);

    if (pthread_join(first, NULL) != 0)
        abort();
    if (pthread_join(second, NULL) != 0)
        abort();
    HOST_CHECK(GaaCalls == 1);
    HOST_CHECK(Concurrent[0].ServerCount == 1 && Concurrent[1].ServerCount == 1);
    HOST_CHECK(Concurrent[0].Servers[0].Address.Ipv4.sin_addr.S_un.S_un_b.s_b4 == 1);
    HOST_CHECK(Concurrent[1].Servers[0].Address.Ipv4.sin_addr.S_un.S_un_b.s_b4 == 1);
    HOST_CHECK(Concurrent[1].CandidateCount == 2);
}

int main(void)
{
    TestServersAreKept();
    TestQueryStateDoesNotLeak();
    TestRegistryChangeReloads();
    TestInvalidateReloads();
    TestUnwatchedConfigIsNotKept();
    TestNoServersIsNotKept();
    TestReloadIsShared();
    HOST_CHECK(DllMain(NULL, DLL_PROCESS_DETACH, NULL));
    HOST_CHECK(!OpenKeys && !OpenEvents);
    return HOST_CHECK_DONE();
}
