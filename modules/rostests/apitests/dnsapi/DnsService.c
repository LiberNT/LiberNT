/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the DNS-SD service registration functions
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windns.h>

static PDNS_SERVICE_INSTANCE (WINAPI *pDnsServiceConstructInstance)(PCWSTR, PCWSTR, PIP4_ADDRESS,
    PIP6_ADDRESS, WORD, WORD, WORD, DWORD, PCWSTR *, PCWSTR *);
static VOID (WINAPI *pDnsServiceFreeInstance)(PDNS_SERVICE_INSTANCE);
static DWORD (WINAPI *pDnsServiceRegister)(PDNS_SERVICE_REGISTER_REQUEST, PDNS_SERVICE_CANCEL);
static DWORD (WINAPI *pDnsServiceDeRegister)(PDNS_SERVICE_REGISTER_REQUEST, PDNS_SERVICE_CANCEL);
static DWORD (WINAPI *pDnsServiceRegisterCancel)(PDNS_SERVICE_CANCEL);

#define INSTANCE_NAME L"LiberNT Test._libernt-test._tcp.local"

typedef struct _COMPLETION
{
    HANDLE Event;
    LONG Calls;
    DWORD Status;
    BOOL HasInstance;
    WCHAR Name[128];
    WORD Port;
} COMPLETION;

static VOID WINAPI
Complete(DWORD Status, PVOID Context, PDNS_SERVICE_INSTANCE Instance)
{
    COMPLETION *Completion = Context;

    Completion->Status = Status;
    Completion->HasInstance = Instance != NULL;
    if (Instance)
    {
        lstrcpynW(Completion->Name, Instance->pszInstanceName, ARRAYSIZE(Completion->Name));
        Completion->Port = Instance->wPort;
        pDnsServiceFreeInstance(Instance);
    }
    InterlockedIncrement(&Completion->Calls);
    SetEvent(Completion->Event);
}

static PDNS_SERVICE_INSTANCE
TestInstance(void)
{
    PCWSTR Keys[] = { L"path", L"empty" };
    PCWSTR Values[] = { L"/x", L"" };
    IP4_ADDRESS Address = htonl(INADDR_LOOPBACK);
    IP6_ADDRESS Address6 = { { 0 } };
    PDNS_SERVICE_INSTANCE Instance;

    ((BYTE *)&Address6)[15] = 1;
    Instance = pDnsServiceConstructInstance(INSTANCE_NAME, L"libernt-test-host.local", &Address,
                                            &Address6, 50123, 7, 9, 2, Keys, Values);
    ok(Instance != NULL, "DnsServiceConstructInstance failed: %lu\n", GetLastError());
    if (!Instance)
        return NULL;

    ok(!lstrcmpW(Instance->pszInstanceName, INSTANCE_NAME), "name %ls\n", Instance->pszInstanceName);
    ok(!lstrcmpW(Instance->pszHostName, L"libernt-test-host.local"), "host %ls\n", Instance->pszHostName);
    ok(Instance->ip4Address && Instance->ip4Address != &Address && *Instance->ip4Address == Address,
       "wrong IPv4 address\n");
    ok(Instance->ip6Address && Instance->ip6Address != &Address6 &&
       !memcmp(Instance->ip6Address, &Address6, sizeof(Address6)), "wrong IPv6 address\n");
    ok_int(Instance->wPort, 50123);
    ok_int(Instance->wPriority, 7);
    ok_int(Instance->wWeight, 9);
    ok_int(Instance->dwPropertyCount, 2);
    ok_int(Instance->dwInterfaceIndex, 0);
    ok(!lstrcmpW(Instance->keys[0], L"path") && !lstrcmpW(Instance->values[0], L"/x"), "wrong property 0\n");
    ok(!lstrcmpW(Instance->keys[1], L"empty") && !lstrcmpW(Instance->values[1], L""), "wrong property 1\n");
    return Instance;
}

static void
Test_ConstructInstance(void)
{
    PDNS_SERVICE_INSTANCE Instance;

    pDnsServiceFreeInstance(NULL);

    Instance = pDnsServiceConstructInstance(INSTANCE_NAME, L"h.local", NULL, NULL, 1, 0, 0, 0, NULL, NULL);
    ok(Instance != NULL, "DnsServiceConstructInstance failed: %lu\n", GetLastError());
    if (Instance)
    {
        ok(!Instance->ip4Address && !Instance->ip6Address, "unexpected addresses\n");
        ok_int(Instance->dwPropertyCount, 0);
        pDnsServiceFreeInstance(Instance);
    }

    pDnsServiceFreeInstance(TestInstance());
}

static USHORT
Read16(const BYTE *Data)
{
    return (Data[0] << 8) | Data[1];
}

static int
SkipName(const BYTE *Packet, int Length, int Offset)
{
    while (Offset < Length)
    {
        if ((Packet[Offset] & 0xc0) == 0xc0)
            return Offset + 2;
        if (!Packet[Offset])
            return Offset + 1;
        Offset += Packet[Offset] + 1;
    }
    return Length;
}

static BOOL
Contains(const BYTE *Packet, int Length, const char *Text)
{
    int Size = strlen(Text), i;

    for (i = 0; i + Size <= Length; i++)
    {
        if (!memcmp(Packet + i, Text, Size))
            return TRUE;
    }
    return FALSE;
}

static void
Test_Answers(void)
{
    static const BYTE Query[] =
        "\0\0\0\0\0\1\0\0\0\0\0\0"
        "\x0d_libernt-test\x04_tcp\x05local\0\0\x0c\0\1";
    BYTE Packet[1500];
    struct sockaddr_in To = { 0 }, Local = { 0 };
    struct ip_mreq Group;
    BOOL Enable = TRUE;
    SOCKET Socket;
    BOOL Srv = FALSE, Ptr = FALSE, Txt = FALSE;
    int Length, Offset, Records, Type, Size, i;

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Socket != INVALID_SOCKET, "socket failed: %d\n", WSAGetLastError());

    ok_int(setsockopt(Socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&Enable, sizeof(Enable)), 0);
    Local.sin_family = AF_INET;
    Local.sin_port = htons(5353);
    ok_int(bind(Socket, (struct sockaddr *)&Local, sizeof(Local)), 0);
    Group.imr_multiaddr.s_addr = inet_addr("224.0.0.251");
    Group.imr_interface.s_addr = htonl(INADDR_ANY);
    ok_int(setsockopt(Socket, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&Group, sizeof(Group)), 0);

    To.sin_family = AF_INET;
    To.sin_port = htons(5353);
    To.sin_addr.s_addr = inet_addr("224.0.0.251");
    Length = sendto(Socket, (const char *)Query, sizeof(Query) - 1, 0, (struct sockaddr *)&To, sizeof(To));
    ok_int(Length, (int)sizeof(Query) - 1);

    /* The socket also receives its own query, and other traffic of the group */
    while (Length > 0)
    {
        Length = recv(Socket, (char *)Packet, sizeof(Packet), 0);
        if (Length > 12 && (Packet[2] & 0x80) && Contains(Packet, Length, "\x07path=/x"))
            break;
    }
    ok(Length > 12, "no answer: %d, error %d\n", Length, WSAGetLastError());
    if (Length > 12)
    {
        Records = Read16(Packet + 6) + Read16(Packet + 8) + Read16(Packet + 10);
        Offset = 12;
        for (i = 0; i < Read16(Packet + 4); i++)
            Offset = SkipName(Packet, Length, Offset) + 4;
        for (i = 0; i < Records; i++)
        {
            Offset = SkipName(Packet, Length, Offset);
            if (Offset + 10 > Length)
                break;
            Type = Read16(Packet + Offset);
            Size = Read16(Packet + Offset + 8);
            Offset += 10;
            if (Offset + Size > Length)
                break;
            if (Type == DNS_TYPE_PTR)
                Ptr = TRUE;
            if (Type == DNS_TYPE_SRV && Size > 6)
                Srv = Read16(Packet + Offset) == 7 && Read16(Packet + Offset + 2) == 9 &&
                      Read16(Packet + Offset + 4) == 50123;
            if (Type == DNS_TYPE_TEXT)
                Txt = Size >= 8 && !memcmp(Packet + Offset, "\x07path=/x", 8);
            Offset += Size;
        }
        ok(Ptr, "no PTR record\n");
        ok(Srv, "no matching SRV record\n");
        ok(Txt, "no matching TXT record\n");
    }
    closesocket(Socket);
}

static void
Test_Register(void)
{
    DNS_SERVICE_REGISTER_REQUEST Request = { 0 }, Other;
    DNS_SERVICE_INSTANCE Duplicate;
    DNS_SERVICE_CANCEL Cancel = { 0 };
    COMPLETION Completion = { 0 };
    DWORD Status;

    Completion.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Request.Version = DNS_QUERY_REQUEST_VERSION1;
    Request.pServiceInstance = TestInstance();
    Request.pRegisterCompletionCallback = Complete;
    Request.pQueryContext = &Completion;
    if (!Request.pServiceInstance)
        return;

    ok_int(pDnsServiceRegister(NULL, NULL), ERROR_INVALID_PARAMETER);
    ok_int(pDnsServiceDeRegister(NULL, NULL), ERROR_INVALID_PARAMETER);
    ok_int(pDnsServiceRegisterCancel(NULL), ERROR_INVALID_PARAMETER);

    Request.pRegisterCompletionCallback = NULL;
    ok_int(pDnsServiceRegister(&Request, NULL), ERROR_INVALID_PARAMETER);
    Request.pRegisterCompletionCallback = Complete;

    Status = pDnsServiceRegister(&Request, &Cancel);
    ok_int(Status, DNS_REQUEST_PENDING);
    if (Status == DNS_REQUEST_PENDING)
    {
        WaitForSingleObject(Completion.Event, INFINITE);
        ok_int(Completion.Calls, 1);
        ok_int(Completion.Status, ERROR_SUCCESS);
        ok(Completion.HasInstance, "no instance\n");
        ok(!lstrcmpiW(Completion.Name, INSTANCE_NAME), "name %ls\n", Completion.Name);
        ok_int(Completion.Port, 50123);

        Test_Answers();

        Status = pDnsServiceRegister(&Request, NULL);
        ok_int(Status, DNS_REQUEST_PENDING);
        if (Status == DNS_REQUEST_PENDING)
        {
            WaitForSingleObject(Completion.Event, INFINITE);
            ok_int(Completion.Status, ERROR_SUCCESS);
            ok(!lstrcmpiW(Completion.Name, L"LiberNT Test(1)._libernt-test._tcp.local"),
               "name %ls\n", Completion.Name);
            Duplicate = *Request.pServiceInstance;
            Duplicate.pszInstanceName = Completion.Name;
            Other = Request;
            Other.pServiceInstance = &Duplicate;
            ok_int(pDnsServiceDeRegister(&Other, NULL), DNS_REQUEST_PENDING);
            WaitForSingleObject(Completion.Event, INFINITE);
            ok_int(Completion.Status, ERROR_SUCCESS);
        }
        ok_int(pDnsServiceRegisterCancel(&Cancel), ERROR_SUCCESS);

        Status = pDnsServiceDeRegister(&Request, NULL);
        ok_int(Status, DNS_REQUEST_PENDING);
        if (Status == DNS_REQUEST_PENDING)
        {
            WaitForSingleObject(Completion.Event, INFINITE);
            ok_int(Completion.Calls, 4);
            ok_int(Completion.Status, ERROR_SUCCESS);
        }

        Status = pDnsServiceDeRegister(&Request, NULL);
        ok_int(Status, DNS_REQUEST_PENDING);
        if (Status == DNS_REQUEST_PENDING)
        {
            WaitForSingleObject(Completion.Event, INFINITE);
            ok_int(Completion.Status, DNS_ERROR_RECORD_DOES_NOT_EXIST);
            ok(!Completion.HasInstance, "unexpected instance\n");
        }
    }

    Status = pDnsServiceRegister(&Request, &Cancel);
    ok_int(Status, DNS_REQUEST_PENDING);
    if (Status == DNS_REQUEST_PENDING)
    {
        ok_int(pDnsServiceRegisterCancel(&Cancel), ERROR_SUCCESS);
        WaitForSingleObject(Completion.Event, INFINITE);
        ok_int(Completion.Status, ERROR_CANCELLED);
    }

    /* A DeRegister of a name that is still being probed does not find it */
    Status = pDnsServiceRegister(&Request, NULL);
    ok_int(Status, DNS_REQUEST_PENDING);
    if (Status == DNS_REQUEST_PENDING)
    {
        ok_int(pDnsServiceDeRegister(&Request, NULL), DNS_REQUEST_PENDING);
        WaitForSingleObject(Completion.Event, INFINITE);
        ok_int(Completion.Status, DNS_ERROR_RECORD_DOES_NOT_EXIST);
        WaitForSingleObject(Completion.Event, INFINITE);
        ok_int(Completion.Status, ERROR_SUCCESS);
        ok_int(pDnsServiceDeRegister(&Request, NULL), DNS_REQUEST_PENDING);
        WaitForSingleObject(Completion.Event, INFINITE);
        ok_int(Completion.Status, ERROR_SUCCESS);
    }

    Duplicate = *Request.pServiceInstance;
    Duplicate.pszInstanceName = L"LiberNT Test._libernt-test._TCP.local";
    Other = Request;
    Other.pServiceInstance = &Duplicate;
    Status = pDnsServiceRegister(&Other, NULL);
    ok_int(Status, DNS_REQUEST_PENDING);
    if (Status == DNS_REQUEST_PENDING)
    {
        WaitForSingleObject(Completion.Event, INFINITE);
        ok_int(Completion.Status, ERROR_SUCCESS);
        ok_int(pDnsServiceDeRegister(&Other, NULL), DNS_REQUEST_PENDING);
        WaitForSingleObject(Completion.Event, INFINITE);
        ok_int(Completion.Status, ERROR_SUCCESS);
    }

    pDnsServiceFreeInstance(Request.pServiceInstance);
    CloseHandle(Completion.Event);
}

START_TEST(DnsService)
{
    HMODULE DnsApi = GetModuleHandleW(L"dnsapi.dll");
    WSADATA WsaData;

    if (!DnsApi)
        DnsApi = LoadLibraryW(L"dnsapi.dll");
    pDnsServiceConstructInstance = (void *)GetProcAddress(DnsApi, "DnsServiceConstructInstance");
    pDnsServiceFreeInstance = (void *)GetProcAddress(DnsApi, "DnsServiceFreeInstance");
    pDnsServiceRegister = (void *)GetProcAddress(DnsApi, "DnsServiceRegister");
    pDnsServiceDeRegister = (void *)GetProcAddress(DnsApi, "DnsServiceDeRegister");
    pDnsServiceRegisterCancel = (void *)GetProcAddress(DnsApi, "DnsServiceRegisterCancel");

    ok(pDnsServiceConstructInstance != NULL, "DnsServiceConstructInstance is missing\n");
    ok(pDnsServiceFreeInstance != NULL, "DnsServiceFreeInstance is missing\n");
    ok(pDnsServiceRegister != NULL, "DnsServiceRegister is missing\n");
    ok(pDnsServiceDeRegister != NULL, "DnsServiceDeRegister is missing\n");
    ok(pDnsServiceRegisterCancel != NULL, "DnsServiceRegisterCancel is missing\n");
    if (!pDnsServiceConstructInstance || !pDnsServiceFreeInstance || !pDnsServiceRegister ||
        !pDnsServiceDeRegister || !pDnsServiceRegisterCancel)
        return;

    ok_int(WSAStartup(MAKEWORD(2, 2), &WsaData), 0);
    Test_ConstructInstance();
    Test_Register();
    WSACleanup();
}
