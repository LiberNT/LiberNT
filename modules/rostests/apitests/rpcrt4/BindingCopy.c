/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests copying one binding from several threads
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <rpc.h>

#define COPY_THREADS 8
#define COPY_COUNT 20000
#define ROUNDS 10

static
DWORD
WINAPI
CopyThread(
    _In_ PVOID Parameter)
{
    handle_t Copy;
    ULONG i;

    for (i = 0; i < COPY_COUNT; i++)
    {
        if (RpcBindingCopy(Parameter, &Copy) != RPC_S_OK || RpcBindingFree(&Copy) != RPC_S_OK)
            return 1;
    }
    return 0;
}

static
VOID
TestConcurrentCopies(VOID)
{
    HANDLE Threads[COPY_THREADS];
    handle_t Binding = NULL;
    RPC_STATUS Status;
    DWORD ExitCode, i;

    Status = RpcBindingFromStringBindingW((RPC_WSTR)L"ncalrpc:[LiberNTBindingCopy]", &Binding);
    ok(Status == RPC_S_OK, "RpcBindingFromStringBindingW returned %lu\n", Status);
    if (Status != RPC_S_OK)
        return;

    for (i = 0; i < COPY_THREADS; i++)
    {
        Threads[i] = CreateThread(NULL, 0, CopyThread, Binding, 0, NULL);
        ok(Threads[i] != NULL, "CreateThread failed: %lu\n", GetLastError());
    }
    for (i = 0; i < COPY_THREADS; i++)
    {
        ok(WaitForSingleObject(Threads[i], INFINITE) == WAIT_OBJECT_0, "thread %lu\n", i);
        ExitCode = 1;
        GetExitCodeThread(Threads[i], &ExitCode);
        ok(ExitCode == 0, "thread %lu exited with %lu\n", i, ExitCode);
        CloseHandle(Threads[i]);
    }

    Status = RpcBindingFree(&Binding);
    ok(Status == RPC_S_OK, "RpcBindingFree returned %lu\n", Status);
}

START_TEST(BindingCopy)
{
    ULONG i;

    for (i = 0; i < ROUNDS; i++)
        TestConcurrentCopies();
}
