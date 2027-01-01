/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starting, stopping and waiting for an RPC server take the server and listen locks in one order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <rpc.h>
#include <rpcndr.h>
#include <ole2.h>
#include <secext.h>
#include <wine/debug.h>
#include <wine/exception.h>
#include <wine/list.h>
#include <wine/rpcfc.h>

/* The target's long has 32 bits */
#define long int
#include "dll/win32/rpcrt4/rpc_server.c"
#undef long
#include <hostcheck.h>

#define MAX_HANDLES 64

static ULONG ServerHeld, ListenHeld, WrongOrder, WaitsWithListenLock, ThreadWaitsWithLock, BothTaken;
static ULONG_PTR LastHandle;
static ULONG Waits[MAX_HANDLES], Closes[MAX_HANDLES];
static BOOLEAN IsThread[MAX_HANDLES];
static HANDLE RestartOnWait;

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    if (Section == &server_cs)
    {
        if (ListenHeld && !ServerHeld)
            WrongOrder++;
        ServerHeld++;
    }
    else if (Section == &listen_cs)
    {
        ListenHeld++;
    }
    if (ServerHeld && ListenHeld)
        BothTaken++;
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
    if (Section == &server_cs)
    {
        HOST_CHECK(ServerHeld != 0);
        ServerHeld--;
    }
    else if (Section == &listen_cs)
    {
        HOST_CHECK(ListenHeld != 0);
        ListenHeld--;
    }
}

static HANDLE NewHandle(VOID)
{
    HOST_CHECK(LastHandle + 1 < MAX_HANDLES);
    return (HANDLE)++LastHandle;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL Initial, LPCWSTR Name)
{
    (void)Security; (void)Manual; (void)Initial; (void)Name;
    return NewHandle();
}

HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES Security, BOOL Owned, LPCWSTR Name)
{
    (void)Security; (void)Owned; (void)Name;
    return NewHandle();
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Argument, DWORD Flags,
                           LPDWORD Id)
{
    HANDLE Thread = NewHandle();

    (void)Security; (void)Stack; (void)Start; (void)Argument; (void)Flags; (void)Id;
    IsThread[(ULONG_PTR)Thread] = TRUE;
    return Thread;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout)
{
    (void)Timeout;
    if (ListenHeld)
        WaitsWithListenLock++;
    if (IsThread[(ULONG_PTR)Handle] && (ServerHeld || ListenHeld))
        ThreadWaitsWithLock++;
    Waits[(ULONG_PTR)Handle]++;
    if (Handle == RestartOnWait)
    {
        RestartOnWait = NULL;
        listen_count = 1;
        listen_done_event = NewHandle();
    }
    return WAIT_OBJECT_0;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    Closes[(ULONG_PTR)Handle]++;
    return TRUE;
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    (void)Event;
    return TRUE;
}

BOOL WINAPI ReleaseMutex(HANDLE Mutex)
{
    (void)Mutex;
    return TRUE;
}

static void StateChanged(RpcServerProtseq *Protseq)
{
    (void)Protseq;
}

static const struct protseq_ops Ops = { .name = "test", .signal_state_changed = StateChanged };
static RpcServerProtseq First = { .ops = &Ops }, Second = { .ops = &Ops };

static VOID CheckLocks(const char *What)
{
    HOST_CHECK_MSG(!WrongOrder, "%s: the server lock was asked for with the listen lock held, %u times", What, WrongOrder);
    HOST_CHECK_MSG(!WaitsWithListenLock, "%s: %u waits with the listen lock held", What, WaitsWithListenLock);
    HOST_CHECK_MSG(!ThreadWaitsWithLock, "%s: %u waits for a server thread with a lock held", What, ThreadWaitsWithLock);
    HOST_CHECK_MSG(!ServerHeld && !ListenHeld, "%s: a lock is still held", What);
    WrongOrder = WaitsWithListenLock = ThreadWaitsWithLock = 0;
}

int main(void)
{
    HANDLE Event, FirstThread, SecondThread;

    list_add_tail(&protseqs, &First.entry);
    list_add_tail(&protseqs, &Second.entry);

    HOST_CHECK(RpcMgmtWaitServerListen() == RPC_S_NOT_LISTENING);

    HOST_CHECK(RpcServerListen(1, 1, TRUE) == RPC_S_OK);
    CheckLocks("start");
    HOST_CHECK(BothTaken != 0);
    Event = listen_done_event;
    FirstThread = First.server_thread;
    SecondThread = Second.server_thread;
    HOST_CHECK(Event && FirstThread && SecondThread);

    HOST_CHECK(RpcMgmtStopServerListening(NULL) == RPC_S_OK);
    CheckLocks("stop");

    HOST_CHECK(RpcMgmtWaitServerListen() == RPC_S_OK);
    CheckLocks("wait");
    HOST_CHECK(!First.server_thread && !Second.server_thread);
    HOST_CHECK(Waits[(ULONG_PTR)FirstThread] == 1 && Closes[(ULONG_PTR)FirstThread] == 1);
    HOST_CHECK(Waits[(ULONG_PTR)SecondThread] == 1 && Closes[(ULONG_PTR)SecondThread] == 1);
    HOST_CHECK(!listen_done_event && Closes[(ULONG_PTR)Event] == 1);

    /* A thread that ends on its own is collected by the next start */
    HOST_CHECK(RpcServerListen(1, 1, TRUE) == RPC_S_OK);
    FirstThread = First.server_thread;
    First.server_exiting = TRUE;
    RPCRT4_reap_server_threads();
    CheckLocks("reap");
    HOST_CHECK(!First.server_thread && Closes[(ULONG_PTR)FirstThread] == 1);

    /* The server starts again while the wait is on its last thread */
    Event = listen_done_event;
    HOST_CHECK(RpcMgmtStopServerListening(NULL) == RPC_S_OK);
    SecondThread = RestartOnWait = Second.server_thread;
    HOST_CHECK(RpcMgmtWaitServerListen() == RPC_S_OK);
    CheckLocks("restart");
    HOST_CHECK(Closes[(ULONG_PTR)SecondThread] == 1);
    HOST_CHECK(listen_done_event && listen_done_event != Event && !Closes[(ULONG_PTR)listen_done_event]);

    /* The server is still listening for another caller */
    Second.server_thread = SecondThread = NewHandle();
    Event = listen_done_event;
    HOST_CHECK(RpcMgmtWaitServerListen() == RPC_S_OK);
    CheckLocks("still listening");
    HOST_CHECK(Second.server_thread == SecondThread && !Closes[(ULONG_PTR)SecondThread]);
    HOST_CHECK(!listen_done_event && Closes[(ULONG_PTR)Event] == 1);
    return HOST_CHECK_DONE();
}
