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
#include <semaphore.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>

#define FIRST       ((HANDLE)(ULONG_PTR)0x10)
#define SECOND      ((HANDLE)(ULONG_PTR)0x20)
#define SERVICE(Handle) (&Services[(ULONG_PTR)(Handle) / 0x10 - 1])
#define CHANGES     100000
#define ROUNDS      3000
#define ENDLESS     MAXLONG
#define IN_CALLBACK MAXLONG
#define NOT_AT_ALL  (-1)
#define PAGE        4096
#define TRAP_FLAG   0x100
#define FLAGS_REGISTER 17

/* What the service keeps for a handle. The thread that asks waits in it until there is a notification or no source is left */
typedef struct _SERVICE_STATE
{
    DWORD Source;
    LONG Waiting, Given;
} SERVICE_STATE;

static pthread_mutex_t ServiceLock = PTHREAD_MUTEX_INITIALIZER, StateLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ServiceChange = PTHREAD_COND_INITIALIZER, StateChange = PTHREAD_COND_INITIALIZER;
static SERVICE_STATE Services[2];
static LONG Readers, Writers;
static __thread LONG Held;
static LONG Delivered, Mixed, OfOther, Running, UnderLock, Threads, Registrations;
static VOID (*DuringInitialization)(VOID);
static BOOL Initialized;

/* The thread of the notifications stops after the access to its registration with this number, and the other one goes on */
static sem_t WorkerStopped, WorkerGoes;
static LONG StopAt = NOT_AT_ALL, Accesses;
static BOOL Reached, Holding, Watching;
static PUCHAR Watched;

static LONG Read(LONG *Counter) { return __atomic_load_n(Counter, __ATOMIC_SEQ_CST); }
static LONG Add(LONG *Counter, LONG Value) { return __atomic_add_fetch(Counter, Value, __ATOMIC_SEQ_CST); }

static VOID StopWorker(VOID)
{
    Reached = TRUE;
    sem_post(&WorkerStopped);
    sem_wait(&WorkerGoes);
}

/* The other thread has done its part, or it waits for something that only the worker can give */
static VOID LetWorkerGo(VOID)
{
    if (!Holding)
        return;
    Holding = FALSE;
    sem_post(&WorkerGoes);
}

static VOID Watch(BOOL Enable)
{
    Watching = Enable;
    mprotect(Watched, PAGE, Enable ? PROT_NONE : PROT_READ | PROT_WRITE);
}

static void OnAccess(int Signal, siginfo_t *Information, void *Context)
{
    ucontext_t *Thread = Context;
    PUCHAR Address = Information->si_addr;

    if (!Watching || Address < Watched || Address >= Watched + PAGE)
    {
        signal(SIGSEGV, SIG_DFL);
        return;
    }
    mprotect(Watched, PAGE, PROT_READ | PROT_WRITE);
    Thread->uc_mcontext.gregs[FLAGS_REGISTER] |= TRAP_FLAG;
}

static void AfterAccess(int Signal, siginfo_t *Information, void *Context)
{
    ucontext_t *Thread = Context;

    Thread->uc_mcontext.gregs[FLAGS_REGISTER] &= ~TRAP_FLAG;
    if (++Accesses != StopAt)
    {
        mprotect(Watched, PAGE, PROT_NONE);
        return;
    }
    Watching = FALSE;
    StopWorker();
}

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
DWORD WINAPI GetLastError(VOID) { return ERROR_NOT_ENOUGH_MEMORY; }
VOID WINAPI WlanFreeMemory(PVOID Memory) { free(Memory); }

/* A registration has a page of its own, and nobody can touch it any more after it is freed */
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    HOST_CHECK(Size <= PAGE);
    Watched = mmap(NULL, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    Add(&Registrations, 1);
    return Watched;
}
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    HOST_CHECK_MSG(((PWLAN_NOTIF_REG)Memory)->hThread == NULL || Read(&Threads) == Read(&Registrations) - 1, "a registration is freed before its thread has ended");
    Add(&Registrations, -1);
    return munmap(Memory, PAGE) == 0;
}

static VOID Acquire(BOOL Exclusive)
{
    pthread_mutex_lock(&StateLock);
    if (Writers || (Exclusive && Readers))
        LetWorkerGo();
    while (Writers || (Exclusive && Readers))
        pthread_cond_wait(&StateChange, &StateLock);
    *(Exclusive ? &Writers : &Readers) += 1;
    Held++;
    pthread_mutex_unlock(&StateLock);
}
static VOID Release(BOOL Exclusive)
{
    pthread_mutex_lock(&StateLock);
    *(Exclusive ? &Writers : &Readers) -= 1;
    Held--;
    pthread_cond_broadcast(&StateChange);
    pthread_mutex_unlock(&StateLock);
}
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section)
{
    if (DuringInitialization)
        DuringInitialization();
    Initialized = TRUE;
}
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    HOST_CHECK_MSG(Initialized, "the lock is taken before it is initialized");
    Acquire(TRUE);
}
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { Release(TRUE); }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Section) { Acquire(TRUE); }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Section) { Release(TRUE); }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Section) { Acquire(FALSE); }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Section) { Release(FALSE); }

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
    Add(&Threads, 1);
    return Thread;
}
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout)
{
    HOST_CHECK(Timeout == INFINITE && Held == 0);
    LetWorkerGo();
    pthread_join(((PTEST_THREAD)Handle)->Thread, NULL);
    Add(&Threads, -1);
    return WAIT_OBJECT_0;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { free(Handle); return TRUE; }

DWORD _RpcRegisterNotification(WLANSVC_RPC_HANDLE Handle, DWORD Source, LPDWORD Previous)
{
    pthread_mutex_lock(&ServiceLock);
    *Previous = SERVICE(Handle)->Source;
    SERVICE(Handle)->Source = Source;
    pthread_cond_broadcast(&ServiceChange);
    pthread_mutex_unlock(&ServiceLock);
    return ERROR_SUCCESS;
}
DWORD _RpcAsyncGetNotification(WLANSVC_RPC_HANDLE Handle, PWLAN_NOTIFICATION_DATA *Data)
{
    SERVICE_STATE *Service = SERVICE(Handle);
    BOOL Open;

    if (Watching)
        Watch(FALSE);
    pthread_mutex_lock(&ServiceLock);
    /* The thread has done everything that belongs to the last notification */
    if (Service->Given)
        sem_post(&WorkerStopped);
    Service->Given = 0;
    while (!Service->Waiting && Service->Source != WLAN_NOTIFICATION_SOURCE_NONE)
        pthread_cond_wait(&ServiceChange, &ServiceLock);
    Open = Service->Source != WLAN_NOTIFICATION_SOURCE_NONE;
    if (Open && Service->Waiting != ENDLESS)
    {
        Service->Waiting--;
        Service->Given = 1;
    }
    pthread_mutex_unlock(&ServiceLock);
    if (!Open)
        return ERROR_INVALID_HANDLE;
    *Data = calloc(1, sizeof(**Data));
    if (StopAt == 0)
        StopWorker();
    else if (StopAt > 0)
        Watch(TRUE);
    return ERROR_SUCCESS;
}

static VOID Deliver(PVOID Context, BOOL Expected)
{
    Add(&UnderLock, Held);
    Add(&Running, 1);
    if (StopAt == IN_CALLBACK)
    {
        Watch(FALSE);
        StopWorker();
    }
    if (!Expected)
        Add(&Mixed, 1);
    Add(&Delivered, 1);
    Add(&Running, -1);
}
static VOID WINAPI One(PWLAN_NOTIFICATION_DATA Data, PVOID Context) { Deliver(Context, Context == (PVOID)One); }
static VOID WINAPI Other(PWLAN_NOTIFICATION_DATA Data, PVOID Context)
{
    Add(&OfOther, 1);
    Deliver(Context, Context == (PVOID)Other);
}

static DWORD Register(HANDLE Handle, WLAN_NOTIFICATION_CALLBACK Callback)
{
    return WlanRegisterNotificationImpl(Handle, WLAN_NOTIFICATION_SOURCE_ALL, FALSE, Callback, (PVOID)Callback, NULL);
}

static VOID Notify(HANDLE Handle, LONG Count)
{
    pthread_mutex_lock(&ServiceLock);
    SERVICE(Handle)->Waiting = Count;
    pthread_cond_broadcast(&ServiceChange);
    pthread_mutex_unlock(&ServiceLock);
}

/* One notification, and the thread is through with it */
static VOID NotifyOnce(HANDLE Handle)
{
    Notify(Handle, 1);
    sem_wait(&WorkerStopped);
}

static VOID RegisterOther(VOID) { HOST_CHECK(Register(SECOND, Other) == ERROR_SUCCESS); }

/* Two threads register for the first time */
static VOID FirstUse(LONG Unused)
{
    DuringInitialization = RegisterOther;
    HOST_CHECK(Register(FIRST, One) == ERROR_SUCCESS);
    if (!Initialized)
        RegisterOther();
    NotifyOnce(FIRST);
    HOST_CHECK(Delivered == 1 && OfOther == 0);
    WlanStopNotificationThread(FIRST);
    NotifyOnce(SECOND);
    HOST_CHECK(Delivered == 2 && OfOther == 1);
    WlanStopNotificationThread(SECOND);
    HOST_CHECK_MSG(NotifListHead == NULL && Mixed == 0 && Threads == 0 && Registrations == 0, "%d threads and %d registrations are left", Threads, Registrations);
}

static VOID RegisterAndRemove(LONG Unused)
{
    DWORD Previous = 7;

    WlanStopNotificationThread(FIRST);
    HOST_CHECK(WlanRegisterNotificationImpl(FIRST, WLAN_NOTIFICATION_SOURCE_ALL, FALSE, One, (PVOID)One, &Previous) == ERROR_SUCCESS);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_NONE);
    NotifyOnce(FIRST);
    HOST_CHECK(Delivered == 1);
    HOST_CHECK(WlanRegisterNotificationImpl(FIRST, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, &Previous) == ERROR_SUCCESS);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_ALL && NotifListHead == NULL);
    HOST_CHECK(Threads == 0 && Registrations == 0 && Delivered == 1 && Mixed == 0);
    HOST_CHECK(WlanRegisterNotificationImpl(FIRST, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, &Previous) == ERROR_SUCCESS);
    HOST_CHECK(Previous == WLAN_NOTIFICATION_SOURCE_NONE);
}

/* The worker gets one notification and stops at the given place */
static VOID StopAtPlace(LONG Place)
{
    HOST_CHECK(Register(FIRST, One) == ERROR_SUCCESS);
    StopAt = Place;
    Notify(FIRST, 1);
    sem_wait(&WorkerStopped);
    Holding = Reached;
}

/* A program registers another callback while a notification is on its way */
static VOID ChangeAt(LONG Place)
{
    StopAtPlace(Place);
    HOST_CHECK(Register(FIRST, Other) == ERROR_SUCCESS);
    LetWorkerGo();
    if (Reached)
        sem_wait(&WorkerStopped);
    HOST_CHECK_MSG(Read(&Delivered) == 1 && Read(&Mixed) == 0, "%d notifications, %d with the context of the other callback", Read(&Delivered), Read(&Mixed));
    StopAt = NOT_AT_ALL;
    NotifyOnce(FIRST);
    HOST_CHECK(Read(&Delivered) == 2 && Read(&Mixed) == 0 && Read(&OfOther) >= 1);
    WlanStopNotificationThread(FIRST);
    HOST_CHECK(NotifListHead == NULL && Threads == 0 && Registrations == 0);
}

/* A program closes its handle, or wants no notifications any more, while one is on its way */
static VOID EndAt(LONG Place, BOOL Close)
{
    DWORD Previous = 7;

    StopAtPlace(Place);
    if (Close)
        WlanStopNotificationThread(FIRST);
    else
        HOST_CHECK(WlanRegisterNotificationImpl(FIRST, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, &Previous) == ERROR_SUCCESS &&
                   Previous == WLAN_NOTIFICATION_SOURCE_ALL);
    HOST_CHECK_MSG(!Holding && Threads == 0 && Registrations == 0 && Running == 0, "%d threads, %d registrations and %d callbacks are left",
                   Threads, Registrations, Running);
    HOST_CHECK(NotifListHead == NULL && Mixed == 0 && Delivered <= 1);
    HOST_CHECK(Place != 0 || Delivered == 0);
    HOST_CHECK(Place != IN_CALLBACK || Delivered == 1);
}
static VOID CloseAt(LONG Place) { EndAt(Place, TRUE); }
static VOID RemoveAt(LONG Place) { EndAt(Place, FALSE); }

/* The same without fixed places, as fast as it goes */
static VOID ChangeOften(LONG Unused)
{
    ULONG i;

    HOST_CHECK(Register(FIRST, One) == ERROR_SUCCESS);
    Notify(FIRST, ENDLESS);
    for (i = 0; i < CHANGES; i++)
        Register(FIRST, i & 1 ? One : Other);
    WlanStopNotificationThread(FIRST);
    HOST_CHECK_MSG(Mixed == 0, "%d of %d notifications had the context of the other callback", Mixed, Delivered);
}
static VOID CloseOften(LONG Unused)
{
    ULONG i;

    Notify(FIRST, ENDLESS);
    for (i = 0; i < ROUNDS; i++)
    {
        Register(FIRST, One);
        WlanStopNotificationThread(FIRST);
    }
    HOST_CHECK(NotifListHead == NULL && Mixed == 0 && Threads == 0 && Registrations == 0);
}

/* TRUE: the worker came to the place */
static BOOL Run(PCSTR Name, VOID (*Case)(LONG), LONG Place)
{
    int Status = 0;
    pid_t Child;

    fflush(NULL);
    Child = fork();
    if (Child == 0)
    {
        struct sigaction Action = { 0 };

        HostCheckFailures = 0;
        Action.sa_flags = SA_SIGINFO;
        Action.sa_sigaction = OnAccess;
        sigaction(SIGSEGV, &Action, NULL);
        Action.sa_sigaction = AfterAccess;
        sigaction(SIGTRAP, &Action, NULL);
        sem_init(&WorkerStopped, 0, 0);
        sem_init(&WorkerGoes, 0, 0);
        alarm(60);
        Case(Place);
        HOST_CHECK_MSG(UnderLock == 0, "a callback runs with the lock held");
        _exit((HostCheckFailures != 0) + (Reached ? 2 : 0));
    }
    HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
    HOST_CHECK_MSG(WIFEXITED(Status) && !(WEXITSTATUS(Status) & 1), "%s, place %d: ends with status %#x", Name, Place, Status);
    return !WIFEXITED(Status) || (WEXITSTATUS(Status) & 2);
}

static VOID RunEverywhere(PCSTR Name, VOID (*Case)(LONG))
{
    LONG Place;

    for (Place = 0; Place < 20 && Run(Name, Case, Place); Place++);
    HOST_CHECK_MSG(Place > 3 && Place < 20, "%s: %d places to stop", Name, Place);
    HOST_CHECK(Run(Name, Case, IN_CALLBACK));
}

int main(void)
{
    Run("first use", FirstUse, 0);
    Run("register and remove", RegisterAndRemove, 0);
    RunEverywhere("change of the callback", ChangeAt);
    RunEverywhere("close of the handle", CloseAt);
    RunEverywhere("end of the notifications", RemoveAt);
    Run("many changes", ChangeOften, 0);
    Run("many closes", CloseOften, 0);
    return HOST_CHECK_DONE();
}
