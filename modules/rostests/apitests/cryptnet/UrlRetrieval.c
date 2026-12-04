/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the lifetime of cryptnet and of URL retrievals abandoned at their timeout
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#include <winsock2.h>
#include <wincrypt.h>
#include <wininet.h>
#include <strsafe.h>

#define URL_TIMEOUT 300
#define LATE_COMPLETION_WAIT 500

typedef BOOL (WINAPI *PFN_RETRIEVE_OBJECT_BY_URL)(LPCWSTR, LPCSTR, DWORD, DWORD, LPVOID *, HCRYPTASYNC,
                                                  PCRYPT_CREDENTIALS, LPVOID, PCRYPT_RETRIEVE_AUX_INFO);

static SOCKET Listener = INVALID_SOCKET;
static SOCKET Accepted = INVALID_SOCKET;
static HANDLE AcceptedEvent;
static HANDLE FaultEvent;
static volatile LONG ExecuteFaults;

static
LONG
CALLBACK
CountExecuteFault(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    PEXCEPTION_RECORD Record = Pointers->ExceptionRecord;

    if (Record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        Record->NumberParameters >= 2 &&
        Record->ExceptionInformation[0] == EXCEPTION_EXECUTE_FAULT)
    {
        InterlockedIncrement(&ExecuteFaults);
        SetEvent(FaultEvent);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static
DWORD
WINAPI
AcceptConnection(
    _In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);

    Accepted = accept(Listener, NULL, NULL);
    SetEvent(AcceptedEvent);
    return 0;
}

static
USHORT
ListenWithoutAnswer(VOID)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Listener == INVALID_SOCKET)
        return 0;
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) || listen(Listener, 4) ||
        getsockname(Listener, (struct sockaddr *)&Address, &Length))
    {
        closesocket(Listener);
        Listener = INVALID_SOCKET;
        return 0;
    }
    return ntohs(Address.sin_port);
}

static
VOID
CheckModuleStaysLoaded(VOID)
{
    HMODULE Module;

    if (GetModuleHandleW(L"cryptnet.dll"))
    {
        skip("cryptnet is already loaded\n");
        return;
    }
    Module = LoadLibraryW(L"cryptnet.dll");
    ok(Module != NULL, "LoadLibraryW failed with %lu\n", GetLastError());
    if (!Module)
        return;
    ok(FreeLibrary(Module), "FreeLibrary failed with %lu\n", GetLastError());
    ok(GetModuleHandleW(L"cryptnet.dll") == Module, "cryptnet was unloaded\n");
}

static
VOID
CheckAbandonedRequest(VOID)
{
    PFN_RETRIEVE_OBJECT_BY_URL Retrieve;
    HANDLE Thread = NULL;
    PVOID Vectored = NULL;
    PVOID Object = NULL;
    HMODULE Module;
    WCHAR Url[64];
    USHORT Port;
    DWORD Start, Elapsed, Error, Wait;
    BOOL Ret;

    Port = ListenWithoutAnswer();
    if (!Port)
    {
        skip("Cannot listen on 127.0.0.1 (%d)\n", WSAGetLastError());
        return;
    }
    AcceptedEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FaultEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Module = LoadLibraryW(L"cryptnet.dll");
    Retrieve = Module ? (PFN_RETRIEVE_OBJECT_BY_URL)GetProcAddress(Module, "CryptRetrieveObjectByUrlW") : NULL;
    ok(Retrieve != NULL, "CryptRetrieveObjectByUrlW not found (%lu)\n", GetLastError());
    if (AcceptedEvent && FaultEvent && Retrieve)
    {
        Thread = CreateThread(NULL, 0, AcceptConnection, NULL, 0, NULL);
        Vectored = AddVectoredExceptionHandler(1, CountExecuteFault);
    }
    if (Thread && Vectored)
    {
        StringCchPrintfW(Url, ARRAYSIZE(Url), L"http://127.0.0.1:%u/object.crl", Port);
        Start = GetTickCount();
        SetLastError(0xdeadbeef);
        Ret = Retrieve(Url, CONTEXT_OID_CRL, CRYPT_WIRE_ONLY_RETRIEVAL, URL_TIMEOUT, &Object, NULL, NULL, NULL,
                       NULL);
        Error = GetLastError();
        Elapsed = GetTickCount() - Start;

        ok(!Ret, "CryptRetrieveObjectByUrlW succeeded\n");
        ok(Error == ERROR_TIMEOUT, "error %lu\n", Error);
        ok(Elapsed + 100 >= URL_TIMEOUT && Elapsed <= URL_TIMEOUT + 1000, "elapsed %lu ms\n", Elapsed);
        ok(WaitForSingleObject(AcceptedEvent, 0) == WAIT_OBJECT_0, "the request did not connect\n");

        FreeLibrary(Module);
        Module = NULL;
        ok(GetModuleHandleW(L"cryptnet.dll") != NULL, "cryptnet was unloaded with a request pending\n");

        if (Accepted != INVALID_SOCKET)
        {
            closesocket(Accepted);
            Accepted = INVALID_SOCKET;
        }
        Wait = WaitForSingleObject(FaultEvent, LATE_COMPLETION_WAIT);
        ok(Wait == WAIT_TIMEOUT, "wait returned %lu\n", Wait);
        ok(ExecuteFaults == 0, "%ld execute faults when the abandoned request completed\n", ExecuteFaults);
    }

    if (Vectored)
        RemoveVectoredExceptionHandler(Vectored);
    if (Module)
        FreeLibrary(Module);
    closesocket(Listener);
    Listener = INVALID_SOCKET;
    if (Thread)
    {
        WaitForSingleObject(Thread, 1000);
        CloseHandle(Thread);
    }
    if (Accepted != INVALID_SOCKET)
        closesocket(Accepted);
    if (FaultEvent)
        CloseHandle(FaultEvent);
    if (AcceptedEvent)
        CloseHandle(AcceptedEvent);
}

static
VOID
CheckNameNotResolved(VOID)
{
    PFN_RETRIEVE_OBJECT_BY_URL Retrieve;
    PVOID Object = NULL;
    HMODULE Module;
    DWORD Error;
    BOOL Ret;

    Module = LoadLibraryW(L"cryptnet.dll");
    Retrieve = Module ? (PFN_RETRIEVE_OBJECT_BY_URL)GetProcAddress(Module, "CryptRetrieveObjectByUrlW") : NULL;
    ok(Retrieve != NULL, "CryptRetrieveObjectByUrlW not found (%lu)\n", GetLastError());
    if (!Retrieve)
        return;

    SetLastError(0xdeadbeef);
    Ret = Retrieve(L"http://libernt-test.invalid/object.crl", CONTEXT_OID_CRL, CRYPT_WIRE_ONLY_RETRIEVAL, 1000,
                   &Object, NULL, NULL, NULL, NULL);
    Error = GetLastError();
    ok(!Ret, "CryptRetrieveObjectByUrlW succeeded\n");
    if (Error == ERROR_NOT_CONNECTED)
        skip("No network connection\n");
    else
        ok(Error == ERROR_INTERNET_NAME_NOT_RESOLVED, "error %lu (0x%lx)\n", Error, Error);
    FreeLibrary(Module);
}

START_TEST(UrlRetrieval)
{
    WSADATA Wsa;

    ok(WSAStartup(MAKEWORD(2, 2), &Wsa) == 0, "WSAStartup failed\n");
    CheckModuleStaysLoaded();
    CheckAbandonedRequest();
    CheckNameNotResolved();
    WSACleanup();
}
