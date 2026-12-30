/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for RpcSsGetContextBinding
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <rpc.h>
#include <rpcndr.h>

typedef RPC_STATUS (RPC_ENTRY *GET_CONTEXT_BINDING)(void *, RPC_BINDING_HANDLE *);

START_TEST(ContextBinding)
{
    GET_CONTEXT_BINDING pGetContextBinding;
    RPC_BINDING_HANDLE Binding = NULL, Out;
    NDR_CCONTEXT Context = NULL;
    BYTE Wire[20] = { 0 };
    int Garbage[8] = { 0 };
    RPC_STATUS Status;

    pGetContextBinding = (GET_CONTEXT_BINDING)GetProcAddress(GetModuleHandleW(L"rpcrt4.dll"),
                                                             "RpcSsGetContextBinding");
    ok(pGetContextBinding != NULL, "RpcSsGetContextBinding is missing\n");
    if (!pGetContextBinding)
        return;
    Status = RpcBindingFromStringBindingA((RPC_CSTR)"ncalrpc:[ContextBindingTest]", &Binding);
    ok(Status == RPC_S_OK, "binding: %lu\n", Status);
    Wire[4] = 0x11;
    Wire[19] = 0x22;
    NDRCContextUnmarshall(&Context, Binding, Wire, NDR_LOCAL_DATA_REPRESENTATION);
    ok(Context != NULL, "no context\n");

    Out = (RPC_BINDING_HANDLE)(ULONG_PTR)0x5555;
    Status = pGetContextBinding(Context, &Out);
    ok(Status == RPC_S_OK, "context: %lu\n", Status);
    ok(Out == NDRCContextBinding(Context), "context binding %p\n", Out);
    ok(Out != Binding, "the context uses the caller's binding\n");

    Out = (RPC_BINDING_HANDLE)(ULONG_PTR)0x5555;
    Status = pGetContextBinding(NULL, &Out);
    ok(Status == ERROR_INVALID_PARAMETER, "no context: %lu\n", Status);
    ok(Out == (RPC_BINDING_HANDLE)(ULONG_PTR)0x5555, "no context: %p\n", Out);
    Status = pGetContextBinding(Garbage, &Out);
    ok(Status == ERROR_INVALID_PARAMETER, "not a context: %lu\n", Status);
    ok(Out == (RPC_BINDING_HANDLE)(ULONG_PTR)0x5555, "not a context: %p\n", Out);
    Status = pGetContextBinding(Context, NULL);
    ok(Status == ERROR_INVALID_PARAMETER, "no result: %lu\n", Status);

    RpcSsDestroyClientContext(&Context);
    RpcBindingFree(&Binding);
}
