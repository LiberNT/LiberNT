/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that an association outlives its last binding unless RPC_C_OPT_DONT_LINGER is set
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <rpc.h>
#include <rpcndr.h>

#include "linger_s.h"

#define CLOSE_TIMEOUT 30000

#define SERVER_PIPE L"\\pipe\\LiberNTLinger"
#define RELAY_PIPE L"\\pipe\\LiberNTLingerRelay"

static HANDLE Rundown;
static HANDLE RelayClosed;
static LONG RelayConnections;

void s_Ping(handle_t Binding)
{
}

void s_CloseContext(LINGER_CONTEXT *Context)
{
    *Context = NULL;
}

void s_OpenContext(handle_t Binding, LINGER_CONTEXT *Context)
{
    *Context = (LINGER_CONTEXT)&Rundown;
}

void __RPC_USER LINGER_CONTEXT_rundown(LINGER_CONTEXT Context)
{
    SetEvent(Rundown);
}

static
handle_t
Bind(
    _In_ PCWSTR StringBinding)
{
    handle_t Binding = NULL;
    RPC_STATUS Status;

    Status = RpcBindingFromStringBindingW((RPC_WSTR)StringBinding, &Binding);
    ok(Status == RPC_S_OK, "%ls: RpcBindingFromStringBindingW returned %lu\n", StringBinding, Status);
    return Binding;
}

static
RPC_STATUS
Open(
    _In_ handle_t Binding,
    _Out_ LINGER_CONTEXT *Context)
{
    RPC_STATUS Status = RPC_S_OK;

    *Context = NULL;
    RpcTryExcept
    {
        OpenContext(Binding, Context);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = RpcExceptionCode();
    }
    RpcEndExcept;
    return Status;
}

static
RPC_STATUS
CallPing(
    _In_ handle_t Binding)
{
    RPC_STATUS Status = RPC_S_OK;

    RpcTryExcept
    {
        Ping(Binding);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = RpcExceptionCode();
    }
    RpcEndExcept;
    return Status;
}

static
RPC_STATUS
Close(
    _Inout_ LINGER_CONTEXT *Context)
{
    RPC_STATUS Status = RPC_S_OK;

    RpcTryExcept
    {
        CloseContext(Context);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = RpcExceptionCode();
    }
    RpcEndExcept;
    return Status;
}

/* Passes each request and its answer on, and counts the connections of the client */
static
DWORD
WINAPI
RelayThread(
    _In_ PVOID Parameter)
{
    static BYTE Buffer[8192];
    HANDLE Client = Parameter, Server;
    DWORD Mode = PIPE_READMODE_MESSAGE, Size;

    for (;;)
    {
        if (!ConnectNamedPipe(Client, NULL) && GetLastError() != ERROR_PIPE_CONNECTED)
            return GetLastError();
        InterlockedIncrement(&RelayConnections);
        Server = CreateFileW(L"\\\\." SERVER_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        SetNamedPipeHandleState(Server, &Mode, NULL, NULL);
        while (ReadFile(Client, Buffer, sizeof(Buffer), &Size, NULL) &&
               WriteFile(Server, Buffer, Size, &Size, NULL) &&
               ReadFile(Server, Buffer, sizeof(Buffer), &Size, NULL) &&
               WriteFile(Client, Buffer, Size, &Size, NULL));
        CloseHandle(Server);
        DisconnectNamedPipe(Client);
        SetEvent(RelayClosed);
    }
}

static
VOID
TestConnections(VOID)
{
    static const WCHAR Relay[] = L"ncacn_np:[\\\\pipe\\\\LiberNTLingerRelay]";
    LINGER_CONTEXT Context;
    HANDLE Pipe, Thread;
    handle_t Binding, Copy;
    RPC_STATUS Status;

    ResetEvent(Rundown);
    RelayClosed = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(RelayClosed != NULL, "CreateEventW failed: %lu\n", GetLastError());
    Pipe = CreateNamedPipeW(L"\\\\." RELAY_PIPE, PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE,
                            1, 8192, 8192, 0, NULL);
    ok(Pipe != INVALID_HANDLE_VALUE, "CreateNamedPipeW failed: %lu\n", GetLastError());
    Thread = CreateThread(NULL, 0, RelayThread, Pipe, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());

    Binding = Bind(Relay);
    Status = CallPing(Binding);
    ok(Status == RPC_S_OK, "Ping returned %lu\n", Status);
    ok(RelayConnections == 1, "first binding: %ld connections\n", RelayConnections);
    RpcBindingFree(&Binding);

    Binding = Bind(Relay);
    Status = CallPing(Binding);
    ok(Status == RPC_S_OK, "Ping returned %lu\n", Status);
    ok(RelayConnections == 1, "second binding: %ld connections\n", RelayConnections);
    RpcBindingFree(&Binding);

    Binding = Bind(Relay);
    Status = RpcBindingSetOption(Binding, RPC_C_OPT_DONT_LINGER, TRUE);
    ok(Status == RPC_S_WRONG_KIND_OF_BINDING, "RpcBindingSetOption before a call returned %lu\n", Status);
    RpcBindingFree(&Binding);

    /* A context the server has closed leaves nothing to run down */
    ResetEvent(RelayClosed);
    RelayConnections = 1;
    Binding = Bind(Relay);
    Status = Open(Binding, &Context);
    ok(Status == RPC_S_OK, "OpenContext returned %lu\n", Status);
    Status = Close(&Context);
    ok(Status == RPC_S_OK, "CloseContext returned %lu\n", Status);
    RpcBindingFree(&Binding);
    Binding = Bind(Relay);
    Status = CallPing(Binding);
    ok(Status == RPC_S_OK, "Ping returned %lu\n", Status);
    ok(RelayConnections == 1, "closed context: %ld connections\n", RelayConnections);

    Status = RpcBindingCopy(Binding, &Copy);
    ok(Status == RPC_S_OK, "RpcBindingCopy returned %lu\n", Status);
    Status = RpcBindingSetOption(Copy, RPC_C_OPT_DONT_LINGER, TRUE);
    ok(Status == RPC_S_OK, "RpcBindingSetOption on a copy returned %lu\n", Status);
    RpcBindingFree(&Copy);
    Status = RpcBindingSetOption(Binding, RPC_C_OPT_DONT_LINGER, TRUE);
    ok(Status == RPC_S_OK, "RpcBindingSetOption returned %lu\n", Status);
    Status = CallPing(Binding);
    ok(Status == RPC_S_OK, "Ping returned %lu\n", Status);
    ok(RelayConnections == 1, "option: %ld connections\n", RelayConnections);
    RpcBindingFree(&Binding);
    ok(WaitForSingleObject(RelayClosed, CLOSE_TIMEOUT) == WAIT_OBJECT_0, "option: the connection is still open\n");

    /* A context the client has dropped is run down, which closes the association */
    RelayConnections = 0;
    Binding = Bind(Relay);
    Status = Open(Binding, &Context);
    ok(Status == RPC_S_OK, "OpenContext returned %lu\n", Status);
    RpcSsDestroyClientContext(&Context);
    Status = CallPing(Binding);
    ok(Status == RPC_S_OK, "Ping returned %lu\n", Status);
    ok(RelayConnections == 1, "dropped context: %ld connections\n", RelayConnections);
    RpcBindingFree(&Binding);
    ok(WaitForSingleObject(RelayClosed, CLOSE_TIMEOUT) == WAIT_OBJECT_0,
       "dropped context: the connection is still open\n");
    ok(WaitForSingleObject(Rundown, CLOSE_TIMEOUT) == WAIT_OBJECT_0, "the context is not run down\n");
}

static
VOID
TestRundown(
    _In_ PCWSTR StringBinding,
    _In_ RPC_STATUS EarlyStatus)
{
    LINGER_CONTEXT Context;
    handle_t Binding;
    RPC_STATUS Status;

    winetest_push_context("%ls", StringBinding);

    ResetEvent(Rundown);
    Binding = Bind(StringBinding);
    Status = Open(Binding, &Context);
    ok(Status == RPC_S_OK, "OpenContext returned %lu\n", Status);
    RpcSsDestroyClientContext(&Context);
    Status = CallPing(Binding);
    ok(Status == RPC_S_OK, "Ping returned %lu\n", Status);
    ok(WaitForSingleObject(Rundown, 0) == WAIT_TIMEOUT, "run down before the binding is freed\n");
    RpcBindingFree(&Binding);
    ok(WaitForSingleObject(Rundown, CLOSE_TIMEOUT) == WAIT_OBJECT_0, "the context is not run down\n");

    Binding = Bind(StringBinding);
    Status = RpcBindingSetOption(Binding, RPC_C_OPT_DONT_LINGER, TRUE);
    ok(Status == EarlyStatus, "RpcBindingSetOption before a call returned %lu\n", Status);
    Status = CallPing(Binding);
    ok(Status == RPC_S_OK, "Ping returned %lu\n", Status);
    Status = RpcBindingSetOption(Binding, RPC_C_OPT_DONT_LINGER, TRUE);
    ok(Status == RPC_S_OK, "RpcBindingSetOption returned %lu\n", Status);
    Status = RpcBindingSetOption(Binding, RPC_C_OPT_DONT_LINGER, FALSE);
    ok(Status == RPC_S_INVALID_ARG, "RpcBindingSetOption(FALSE) returned %lu\n", Status);
    RpcBindingFree(&Binding);

    winetest_pop_context();
}

START_TEST(Linger)
{
    static const WCHAR Local[] = L"ncalrpc:[LiberNTLinger]";
    static const WCHAR Pipe[] = L"ncacn_np:[\\\\pipe\\\\LiberNTLinger]";
    RPC_STATUS Status;

    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncalrpc", RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                    (RPC_WSTR)L"LiberNTLinger", NULL);
    ok(Status == RPC_S_OK, "ncalrpc: RpcServerUseProtseqEpW returned %lu\n", Status);
    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncacn_np", RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                    (RPC_WSTR)SERVER_PIPE, NULL);
    ok(Status == RPC_S_OK, "ncacn_np: RpcServerUseProtseqEpW returned %lu\n", Status);
    Status = RpcServerRegisterIfEx(s_Linger_v1_0_s_ifspec, NULL, NULL, RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
                                   RPC_C_LISTEN_MAX_CALLS_DEFAULT, NULL);
    ok(Status == RPC_S_OK, "RpcServerRegisterIfEx returned %lu\n", Status);
    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    ok(Status == RPC_S_OK, "RpcServerListen returned %lu\n", Status);

    Rundown = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Rundown != NULL, "CreateEventW failed: %lu\n", GetLastError());

    TestConnections();
    TestRundown(Local, RPC_S_OK);
    TestRundown(Pipe, RPC_S_WRONG_KIND_OF_BINDING);

    Status = RpcMgmtStopServerListening(NULL);
    ok(Status == RPC_S_OK, "RpcMgmtStopServerListening returned %lu\n", Status);
    Status = RpcMgmtWaitServerListen();
    ok(Status == RPC_S_OK, "RpcMgmtWaitServerListen returned %lu\n", Status);
    Status = RpcServerUnregisterIf(s_Linger_v1_0_s_ifspec, NULL, TRUE);
    ok(Status == RPC_S_OK, "RpcServerUnregisterIf returned %lu\n", Status);
}
