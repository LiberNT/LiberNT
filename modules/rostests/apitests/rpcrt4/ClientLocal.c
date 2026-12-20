/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for I_RpcBindingIsClientLocal
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <rpc.h>
#include <rpcdcep.h>

#include "clientlocal_s.h"


long s_Query(handle_t Binding, long *StatusCurrent, unsigned long *LocalCurrent, long *StatusHandle,
             unsigned long *LocalHandle)
{
    unsigned int Local;

    Local = 0x5555;
    *StatusCurrent = I_RpcBindingIsClientLocal(NULL, &Local);
    *LocalCurrent = Local;
    Local = 0x5555;
    *StatusHandle = I_RpcBindingIsClientLocal(Binding, &Local);
    *LocalHandle = Local;
    return 0;
}

static
VOID
QueryOver(
    _In_ PCWSTR Protseq,
    _In_ PCWSTR Address,
    _In_ PCWSTR Endpoint,
    _In_ BOOL ExpectLocal)
{
    RPC_WSTR StringBinding = NULL;
    RPC_BINDING_HANDLE Binding = NULL;
    long StatusCurrent = 0x5555, StatusHandle = 0x5555;
    unsigned long LocalCurrent = 0x5555, LocalHandle = 0x5555;
    unsigned int Local;
    RPC_STATUS Status;

    Status = RpcStringBindingComposeW(NULL, (RPC_WSTR)Protseq, (RPC_WSTR)Address, (RPC_WSTR)Endpoint, NULL,
                                      &StringBinding);
    ok(Status == RPC_S_OK, "RpcStringBindingComposeW returned %lu\n", Status);
    Status = RpcBindingFromStringBindingW(StringBinding, &Binding);
    ok(Status == RPC_S_OK, "RpcBindingFromStringBindingW returned %lu\n", Status);
    RpcStringFreeW(&StringBinding);
    if (Status != RPC_S_OK)
        return;

    Local = 0x5555;
    Status = I_RpcBindingIsClientLocal(Binding, &Local);
    ok(Status == RPC_S_INVALID_BINDING, "%ls client binding: %lu\n", Protseq, Status);
    ok(Local == 0x5555, "%ls client binding: flag %u\n", Protseq, Local);

    RpcTryExcept
    {
        Status = Query(Binding, &StatusCurrent, &LocalCurrent, &StatusHandle, &LocalHandle);
        ok(Status == 0, "%ls call: %lu\n", Protseq, Status);
        ok(StatusCurrent == RPC_S_OK, "%ls current call: %ld\n", Protseq, StatusCurrent);
        ok(StatusHandle == RPC_S_OK, "%ls call handle: %ld\n", Protseq, StatusHandle);
        if (ExpectLocal)
        {
            ok(LocalCurrent != 0, "%ls current call: flag %lu\n", Protseq, LocalCurrent);
            ok(LocalHandle != 0, "%ls call handle: flag %lu\n", Protseq, LocalHandle);
        }
        else
        {
            ok(LocalCurrent == 0, "%ls current call: flag %lu\n", Protseq, LocalCurrent);
            ok(LocalHandle == 0, "%ls call handle: flag %lu\n", Protseq, LocalHandle);
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        ok(0, "the call over %ls raised %lx\n", Protseq, RpcExceptionCode());
    }
    RpcEndExcept;
    RpcBindingFree(&Binding);
}

START_TEST(ClientLocal)
{
    unsigned int Local;
    RPC_STATUS Status;

    Local = 0x5555;
    Status = I_RpcBindingIsClientLocal(NULL, &Local);
    ok(Status == RPC_S_NO_CALL_ACTIVE, "no call: %lu\n", Status);
    ok(Local == 0x5555, "no call: flag %u\n", Local);

    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncalrpc", RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                    (RPC_WSTR)L"LiberNTClientLocal", NULL);
    ok(Status == RPC_S_OK, "ncalrpc: %lu\n", Status);
    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncacn_ip_tcp", RPC_C_PROTSEQ_MAX_REQS_DEFAULT, (RPC_WSTR)L"53151",
                                    NULL);
    ok(Status == RPC_S_OK, "ncacn_ip_tcp: %lu\n", Status);
    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncacn_np", RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                    (RPC_WSTR)L"\\pipe\\LiberNTClientLocal", NULL);
    ok(Status == RPC_S_OK, "ncacn_np: %lu\n", Status);
    Status = RpcServerRegisterIfEx(s_ClientLocal_v1_0_s_ifspec, NULL, NULL, RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
                                  RPC_C_LISTEN_MAX_CALLS_DEFAULT, NULL);
    ok(Status == RPC_S_OK, "RpcServerRegisterIfEx returned %lu\n", Status);
    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    ok(Status == RPC_S_OK, "RpcServerListen returned %lu\n", Status);
    QueryOver(L"ncalrpc", NULL, L"LiberNTClientLocal", TRUE);
    QueryOver(L"ncacn_ip_tcp", L"127.0.0.1", L"53151", FALSE);
    QueryOver(L"ncacn_np", NULL, L"\\pipe\\LiberNTClientLocal", TRUE);
    QueryOver(L"ncacn_np", NULL, L"\\pipe\\LiberNTClientLocal", TRUE);
    Status = RpcMgmtStopServerListening(NULL);
    ok(Status == RPC_S_OK, "RpcMgmtStopServerListening returned %lu\n", Status);
    Status = RpcMgmtWaitServerListen();
    ok(Status == RPC_S_OK, "RpcMgmtWaitServerListen returned %lu\n", Status);
}
