/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a call gives a user-defined binding handle back to its unbind routine
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <rpc.h>

#include "generichandle_s.h"

#define ENDPOINT_SERVER 1
#define ENDPOINT_NOBODY 2

static handle_t Bound, Unbound;
static LONG BindCount, UnbindCount, BindObject, UnbindObject;

long s_Increment(TEST_HANDLE Handle, long Value)
{
    ok(Handle == ENDPOINT_SERVER, "server handle: %ld\n", Handle);
    return Value + 1;
}

handle_t __RPC_USER TEST_HANDLE_bind(TEST_HANDLE Handle)
{
    RPC_STATUS Status;

    BindCount++;
    BindObject = Handle;
    Bound = NULL;
    Status = RpcBindingFromStringBindingW(Handle == ENDPOINT_SERVER ? (RPC_WSTR)L"ncalrpc:[LiberNTGenericHandle]"
                                                                    : (RPC_WSTR)L"ncalrpc:[LiberNTGenericNobody]",
                                          &Bound);
    ok(Status == RPC_S_OK, "RpcBindingFromStringBindingW returned %lu\n", Status);
    return Bound;
}

void __RPC_USER TEST_HANDLE_unbind(TEST_HANDLE Handle, handle_t Binding)
{
    UnbindCount++;
    UnbindObject = Handle;
    Unbound = Binding;
    if (Binding)
        RpcBindingFree(&Binding);
}

static
VOID
CallThrough(
    _In_ TEST_HANDLE Handle,
    _In_ RPC_STATUS Expected)
{
    RPC_STATUS Status = RPC_S_OK;
    long Result = 0;

    Bound = Unbound = NULL;
    BindCount = UnbindCount = BindObject = UnbindObject = 0;
    RpcTryExcept
    {
        Result = Increment(Handle, 41);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = RpcExceptionCode();
    }
    RpcEndExcept;

    ok(Status == Expected, "handle %ld: status %lu, expected %lu\n", Handle, Status, Expected);
    if (Expected == RPC_S_OK)
        ok(Result == 42, "handle %ld: result %ld\n", Handle, Result);
    ok(BindCount == 1, "handle %ld: %ld binds\n", Handle, BindCount);
    ok(BindObject == Handle, "handle %ld: bound object %ld\n", Handle, BindObject);
    ok(UnbindCount == 1, "handle %ld: %ld unbinds\n", Handle, UnbindCount);
    ok(UnbindObject == Handle, "handle %ld: unbound object %ld\n", Handle, UnbindObject);
    ok(Unbound != NULL && Unbound == Bound, "handle %ld: unbound %p, bound %p\n", Handle, Unbound, Bound);
}

START_TEST(GenericHandle)
{
    RPC_STATUS Status;

    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncalrpc", RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                    (RPC_WSTR)L"LiberNTGenericHandle", NULL);
    ok(Status == RPC_S_OK, "RpcServerUseProtseqEpW returned %lu\n", Status);
    Status = RpcServerRegisterIfEx(s_GenericHandle_v1_0_s_ifspec, NULL, NULL, RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
                                   RPC_C_LISTEN_MAX_CALLS_DEFAULT, NULL);
    ok(Status == RPC_S_OK, "RpcServerRegisterIfEx returned %lu\n", Status);
    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    ok(Status == RPC_S_OK, "RpcServerListen returned %lu\n", Status);

    CallThrough(ENDPOINT_SERVER, RPC_S_OK);
    CallThrough(ENDPOINT_SERVER, RPC_S_OK);
    CallThrough(ENDPOINT_NOBODY, RPC_S_SERVER_UNAVAILABLE);

    Status = RpcMgmtStopServerListening(NULL);
    ok(Status == RPC_S_OK, "RpcMgmtStopServerListening returned %lu\n", Status);
    Status = RpcMgmtWaitServerListen();
    ok(Status == RPC_S_OK, "RpcMgmtWaitServerListen returned %lu\n", Status);
    Status = RpcServerUnregisterIf(s_GenericHandle_v1_0_s_ifspec, NULL, TRUE);
    ok(Status == RPC_S_OK, "RpcServerUnregisterIf returned %lu\n", Status);
}
