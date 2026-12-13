/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the RpcSs/RpcSm memory management environments
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <rpc.h>
#include <rpcndr.h>
#include <pseh/pseh2.h>

static LONG ClientAllocs, ClientFrees;

static void * __RPC_USER CountingAlloc(size_t Size)
{
    InterlockedIncrement(&ClientAllocs);
    return HeapAlloc(GetProcessHeap(), 0, Size);
}

static void __RPC_USER CountingFree(void *Node)
{
    InterlockedIncrement(&ClientFrees);
    HeapFree(GetProcessHeap(), 0, Node);
}

static DWORD
CatchSsAllocate(size_t Size, void **Result)
{
    DWORD Code = 0;

    *Result = NULL;
    _SEH2_TRY
    {
        *Result = RpcSsAllocate(Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Code;
}

static void
TestNoEnvironment(void)
{
    RPC_STATUS Status = 0xdeadbeef;
    void *Node;
    DWORD Code;

    ok(RpcSsGetThreadHandle() == NULL, "a fresh thread has an environment\n");
    ok(RpcSmGetThreadHandle(&Status) == NULL && Status == RPC_S_OK, "RpcSmGetThreadHandle: status %ld\n", Status);
    Status = 0xdeadbeef;
    Node = RpcSmAllocate(16, &Status);
    ok(Node == NULL && Status != RPC_S_OK, "RpcSmAllocate without an environment: %p, %ld\n", Node, Status);
    trace("RpcSmAllocate without an environment returns %ld\n", Status);
    Code = CatchSsAllocate(16, &Node);
    ok(Code != 0 && Node == NULL, "RpcSsAllocate without an environment: exception %#lx, %p\n", Code, Node);
    trace("RpcSsAllocate without an environment raises %#lx\n", Code);
    ok(RpcSmDisableAllocate() == RPC_S_OK, "disabling a missing environment failed\n");
    trace("RpcSmFree(NULL) without an environment returns %ld\n", RpcSmFree(NULL));
}

static void
TestEnvironment(void)
{
    RPC_SS_THREAD_HANDLE Handle;
    RPC_STATUS Status;
    BYTE *Node, *Empty, *Big;
    DWORD Code;
    ULONG i;

    ok(RpcSmEnableAllocate() == RPC_S_OK, "RpcSmEnableAllocate failed\n");
    Handle = RpcSsGetThreadHandle();
    ok(Handle != NULL, "no environment after enabling one\n");
    ok(RpcSmEnableAllocate() == RPC_S_OK, "enabling twice failed\n");
    ok(RpcSsGetThreadHandle() == Handle, "enabling twice replaced the environment\n");

    Node = RpcSmAllocate(64, &Status);
    ok(Node != NULL && Status == RPC_S_OK, "RpcSmAllocate: %p, %ld\n", Node, Status);
    for (i = 0; Node && i < 64; i++) Node[i] = (BYTE)i;
    ok(((ULONG_PTR)Node & (sizeof(void *) - 1)) == 0, "the node %p is not pointer aligned\n", Node);
    Empty = RpcSmAllocate(0, &Status);
    ok(Status == RPC_S_OK, "RpcSmAllocate(0): %p, %ld\n", Empty, Status);
    Code = CatchSsAllocate(4096, (void **)&Big);
    ok(Code == 0 && Big != NULL, "RpcSsAllocate: exception %#lx, %p\n", Code, Big);
    for (i = 0; Node && i < 64; i++)
        if (Node[i] != (BYTE)i) break;
    ok(i == 64, "the first node was overwritten at %lu\n", i);

    ok(RpcSmFree(Node) == RPC_S_OK, "RpcSmFree failed\n");
    RpcSsFree(Big);
    ok(RpcSmFree(Node) == RPC_S_OK, "freeing a node twice failed\n");

    ok(RpcSmDisableAllocate() == RPC_S_OK, "RpcSmDisableAllocate failed\n");
    ok(RpcSsGetThreadHandle() == Handle, "one of two enables was undone by the first disable\n");
    ok(RpcSmDisableAllocate() == RPC_S_OK, "the second RpcSmDisableAllocate failed\n");
    ok(RpcSsGetThreadHandle() == NULL, "the environment survived both disables\n");
    ok(RpcSmDisableAllocate() == RPC_S_OK, "disabling a third time failed\n");

    RpcSsEnableAllocate();
    ok(RpcSsGetThreadHandle() != NULL, "RpcSsEnableAllocate created no environment\n");
    for (i = 0; i < 100; i++)
        ok(RpcSsAllocate(i * 8 + 1) != NULL, "allocation %lu failed\n", i);
    RpcSsDisableAllocate();
    ok(RpcSsGetThreadHandle() == NULL, "RpcSsDisableAllocate left the environment\n");
}

static DWORD WINAPI
SharedEnvironmentThread(void *Parameter)
{
    RPC_SS_THREAD_HANDLE Handle = Parameter;
    RPC_STATUS Status;
    void *Node;
    DWORD Result = 0;

    if (RpcSmSetThreadHandle(Handle) != RPC_S_OK) Result |= 1;
    if (RpcSsGetThreadHandle() != Handle) Result |= 2;
    Node = RpcSmAllocate(32, &Status);
    if (!Node || Status != RPC_S_OK) Result |= 4;
    if (RpcSmFree(Node) != RPC_S_OK) Result |= 8;
    Node = RpcSmAllocate(32, &Status);
    if (!Node) Result |= 16;
    if (RpcSmSetThreadHandle(NULL) != RPC_S_OK) Result |= 32;
    if (RpcSsGetThreadHandle() != NULL) Result |= 64;
    return Result;
}

static void
TestSharedEnvironment(void)
{
    RPC_SS_THREAD_HANDLE Handle;
    HANDLE Thread;
    DWORD Result = 0xdeadbeef;

    ok(RpcSmEnableAllocate() == RPC_S_OK, "RpcSmEnableAllocate failed\n");
    Handle = RpcSsGetThreadHandle();
    Thread = CreateThread(NULL, 0, SharedEnvironmentThread, Handle, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Result);
        CloseHandle(Thread);
    }
    ok(Result == 0, "the thread sharing the environment failed with %#lx\n", Result);
    ok(RpcSsGetThreadHandle() == Handle, "the thread changed the owner's environment\n");
    ok(RpcSmDisableAllocate() == RPC_S_OK, "RpcSmDisableAllocate failed\n");
}

static void
TestClientAllocators(void)
{
    RPC_CLIENT_ALLOC *OldAlloc = NULL;
    RPC_CLIENT_FREE *OldFree = NULL, *OldFree2 = NULL;
    RPC_CLIENT_ALLOC *OldAlloc2 = NULL;
    void *Node;

    ok(RpcSmSwapClientAllocFree(CountingAlloc, CountingFree, &OldAlloc, &OldFree) == RPC_S_OK, "swap failed\n");
    ok(OldAlloc != NULL && OldFree != NULL, "the previous allocators are %p %p\n", OldAlloc, OldFree);
    ClientAllocs = ClientFrees = 0;
    Node = NdrRpcSmClientAllocate(24);
    ok(Node != NULL && ClientAllocs == 1, "NdrRpcSmClientAllocate: %p, %ld calls\n", Node, ClientAllocs);
    NdrRpcSmClientFree(Node);
    ok(ClientFrees == 1, "NdrRpcSmClientFree made %ld calls\n", ClientFrees);
    Node = NdrRpcSmClientAllocate(8);
    ok(RpcSmClientFree(Node) == RPC_S_OK && ClientFrees == 2, "RpcSmClientFree: %ld calls\n", ClientFrees);

    ok(RpcSmSwapClientAllocFree(OldAlloc, OldFree, &OldAlloc2, &OldFree2) == RPC_S_OK, "restoring failed\n");
    ok(OldAlloc2 == CountingAlloc && OldFree2 == CountingFree, "the swapped allocators are %p %p\n", OldAlloc2, OldFree2);

    ok(RpcSmSetClientAllocFree(CountingAlloc, CountingFree) == RPC_S_OK, "RpcSmSetClientAllocFree failed\n");
    ClientAllocs = 0;
    Node = NdrRpcSmClientAllocate(8);
    ok(ClientAllocs == 1, "RpcSmSetClientAllocFree was not applied\n");
    NdrRpcSmClientFree(Node);
    RpcSsSetClientAllocFree(OldAlloc, OldFree);

    Node = NdrRpcSsDefaultAllocate(40);
    ok(Node != NULL, "NdrRpcSsDefaultAllocate failed\n");
    if (Node) memset(Node, 0x5a, 40);
    NdrRpcSsDefaultFree(Node);
}

static void * __RPC_USER StubAlloc(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), 0, Size);
}

static void __RPC_USER StubFree(void *Node)
{
    HeapFree(GetProcessHeap(), 0, Node);
}

static void
TestStubEnvironment(void)
{
    MIDL_STUB_DESC Desc = { 0 };
    MIDL_STUB_MESSAGE Message = { 0 };
    void *Node;

    Desc.pfnAllocate = StubAlloc;
    Desc.pfnFree = StubFree;
    Message.StubDesc = &Desc;
    Message.pfnAllocate = StubAlloc;
    Message.pfnFree = StubFree;

    NdrRpcSsEnableAllocate(&Message);
    ok(RpcSsGetThreadHandle() != NULL, "NdrRpcSsEnableAllocate created no environment\n");
    ok(Message.pfnAllocate != StubAlloc && Message.pfnFree != StubFree, "the stub allocators were not switched\n");
    Node = Message.pfnAllocate(48);
    ok(Node != NULL, "the environment allocator failed\n");
    Message.pfnFree(Node);
    Node = Message.pfnAllocate(48);
    NdrRpcSsDisableAllocate(&Message);
    ok(RpcSsGetThreadHandle() == NULL, "NdrRpcSsDisableAllocate left the environment\n");
    trace("allocators after NdrRpcSsDisableAllocate: %p %p (stub %p %p)\n", Message.pfnAllocate, Message.pfnFree, StubAlloc, StubFree);

    ok(RpcSmEnableAllocate() == RPC_S_OK, "RpcSmEnableAllocate failed\n");
    NdrRpcSsEnableAllocate(&Message);
    NdrRpcSsDisableAllocate(&Message);
    ok(RpcSsGetThreadHandle() != NULL, "the stub freed the application's environment\n");
    ok(RpcSmDisableAllocate() == RPC_S_OK, "RpcSmDisableAllocate failed\n");
}

START_TEST(RpcSsAllocate)
{
    TestNoEnvironment();
    TestEnvironment();
    TestSharedEnvironment();
    TestClientAllocators();
    TestStubEnvironment();
}
