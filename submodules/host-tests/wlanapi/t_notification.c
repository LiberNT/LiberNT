/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wireless notifications reach the callback they were registered with, whatever other threads do
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wlansvc_c.h>
#undef RpcTryExcept
#undef RpcExcept
#undef RpcEndExcept
#undef RpcExceptionCode
#define RpcTryExcept        if (TRUE)
#define RpcExcept(Filter)   else
#define RpcEndExcept
#define RpcExceptionCode()  RPC_S_CALL_FAILED
#include "dll/win32/wlanapi/notification.c"
#include <hostcheck.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define FIRST       ((HANDLE)(ULONG_PTR)0x10)
#define SECOND      ((HANDLE)(ULONG_PTR)0x20)
#define CHANGES     1000000
#define ROUNDS      30000

static pthread_rwlock_t Lock = PTHREAD_RWLOCK_INITIALIZER;
static volatile LONG Sources[3], Delivered, Mixed;
static VOID (*DuringInitialization)(VOID);
static BOOL Initialized;

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }
DWORD WINAPI GetLastError(VOID) { return ERROR_NOT_ENOUGH_MEMORY; }
VOID WINAPI WlanFreeMemory(PVOID Memory) { free(Memory); }

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section)
{
    if (DuringInitialization)
        DuringInitialization();
    Initialized = TRUE;
}
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    HOST_CHECK_MSG(Initialized, "the lock is taken before it is initialized");
    pthread_rwlock_wrlock(&Lock);
}
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { pthread_rwlock_unlock(&Lock); }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Section) { pthread_rwlock_wrlock(&Lock); }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Section) { pthread_rwlock_unlock(&Lock); }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Section) { pthread_rwlock_rdlock(&Lock); }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Section) { pthread_rwlock_unlock(&Lock); }

typedef struct _TEST_THREAD
{
    pthread_t Thread;
    LPTHREAD_START_ROUTINE Routine;
    LPVOID Parameter;
} TEST_THREAD, *PTEST_THREAD;

static void *RunThread(void *Context)
{
    PTEST_THREAD Thread = Context;

    Thread->Routine(Thread->Parameter);
    return NULL;
}
HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Routine, LPVOID Parameter, DWORD Flags, LPDWORD Id)
{
    PTEST_THREAD Thread = calloc(1, sizeof(*Thread));

    Thread->Routine = Routine;
    Thread->Parameter = Parameter;
    if (pthread_create(&Thread->Thread, NULL, RunThread, Thread))
        abort();
    return Thread;
}
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout)
{
    pthread_join(((PTEST_THREAD)Handle)->Thread, NULL);
    return WAIT_OBJECT_0;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { free(Handle); return TRUE; }

/* The service: it has a notification whenever it is asked, as long as a source is set */
DWORD _RpcRegisterNotification(WLANSVC_RPC_HANDLE Handle, DWORD Source, LPDWORD Previous)
{
    *Previous = __atomic_exchange_n(&Sources[(ULONG_PTR)Handle / 0x10], Source, __ATOMIC_SEQ_CST);
    return ERROR_SUCCESS;
}
DWORD _RpcAsyncGetNotification(WLANSVC_RPC_HANDLE Handle, PWLAN_NOTIFICATION_DATA *Data)
{
    if (Sources[(ULONG_PTR)Handle / 0x10] == WLAN_NOTIFICATION_SOURCE_NONE)
        return ERROR_INVALID_HANDLE;
    *Data = calloc(1, sizeof(**Data));
    return ERROR_SUCCESS;
}

static VOID WINAPI One(PWLAN_NOTIFICATION_DATA Data, PVOID Context)
{
    Mixed += Context != (PVOID)One;
    __atomic_add_fetch(&Delivered, 1, __ATOMIC_SEQ_CST);
}
static VOID WINAPI Other(PWLAN_NOTIFICATION_DATA Data, PVOID Context)
{
    Mixed += Context != (PVOID)Other;
    __atomic_add_fetch(&Delivered, 1, __ATOMIC_SEQ_CST);
}

static DWORD Register(HANDLE Handle, WLAN_NOTIFICATION_CALLBACK Callback)
{
    return WlanRegisterNotificationImpl(Handle, WLAN_NOTIFICATION_SOURCE_ALL, FALSE, Callback, (PVOID)Callback, NULL);
}
static VOID WaitForDelivery(VOID)
{
    LONG Before = Delivered;

    while (Delivered == Before)
        sched_yield();
}

static VOID RegisterOther(VOID) { HOST_CHECK(Register(SECOND, Other) == ERROR_SUCCESS); }

/* Two threads register for the first time */
static VOID FirstUse(VOID)
{
    DuringInitialization = RegisterOther;
    HOST_CHECK(Register(FIRST, One) == ERROR_SUCCESS);
    if (!Initialized)
        RegisterOther();
    WaitForDelivery();
    WlanStopNotificationThread(FIRST);
    WaitForDelivery();
    WlanStopNotificationThread(SECOND);
    HOST_CHECK(NotifListHead == NULL && Mixed == 0);
}

static VOID RegisterAndRemove(VOID)
{
    DWORD Previous = 7;
    LONG Count;

    WlanStopNotificationThread(FIRST);
    HOST_CHECK(WlanRegisterNotificationImpl(FIRST, WLAN_NOTIFICATION_SOURCE_ALL, FALSE, One, (PVOID)One, &Previous) == ERROR_SUCCESS);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_NONE);
    WaitForDelivery();
    HOST_CHECK(WlanRegisterNotificationImpl(FIRST, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, &Previous) == ERROR_SUCCESS);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_ALL && NotifListHead == NULL);
    Count = Delivered;
    usleep(1000);
    HOST_CHECK(Delivered == Count && Mixed == 0);
    HOST_CHECK(WlanRegisterNotificationImpl(FIRST, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, &Previous) == ERROR_SUCCESS);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_NONE);
}

/* A program registers another callback while notifications arrive */
static VOID ChangeCallback(VOID)
{
    ULONG i;

    HOST_CHECK(Register(FIRST, One) == ERROR_SUCCESS);
    WaitForDelivery();
    for (i = 0; i < CHANGES; i++)
        Register(FIRST, i & 1 ? One : Other);
    WlanStopNotificationThread(FIRST);
    HOST_CHECK_MSG(Mixed == 0, "%d of %d notifications had the context of the other callback", (int)Mixed, (int)Delivered);
}

/* A program closes its handle while notifications arrive */
static VOID CloseWhileDelivering(VOID)
{
    ULONG i;

    for (i = 0; i < ROUNDS; i++)
    {
        Register(FIRST, One);
        WaitForDelivery();
        WlanStopNotificationThread(FIRST);
    }
    HOST_CHECK(NotifListHead == NULL && Mixed == 0);
}

static VOID Run(PCSTR Name, VOID (*Case)(VOID))
{
    int Status = 0;
    pid_t Child;

    fflush(NULL);
    Child = fork();
    if (Child == 0)
    {
        HostCheckFailures = 0;
        alarm(60);
        Case();
        _exit(HostCheckFailures != 0);
    }
    HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s ends with status %#x", Name, Status);
}

int main(void)
{
    Run("first use", FirstUse);
    Run("register and remove", RegisterAndRemove);
    Run("change of the callback", ChangeCallback);
    Run("close while notifications arrive", CloseWhileDelivering);
    return HOST_CHECK_DONE();
}
