/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 primitives used by ws2help context.c, implemented on
 *              pthreads with faithful auto-reset event semantics, FIFO wake
 *              order (a legal Windows scheduling choice, picked adversarially
 *              by the test), and a global operation log for deterministic
 *              interleaving assertions.
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#ifndef WS2HELP_HOSTTEST_WINSHIM_H
#define WS2HELP_HOSTTEST_WINSHIM_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <errno.h>
#include <sched.h>
#include <unistd.h>

/* ---- base Win32 types ---- */
typedef int32_t  LONG;
typedef int32_t  BOOL;
typedef uint32_t DWORD;
typedef uint64_t ULONG_PTR;
typedef void    *PVOID;
typedef void    *HANDLE;
typedef const char *LPCSTR;
typedef uint32_t UINT;
#define WINAPI
#define IN
#define OUT
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void*)0)
#endif
#define ERROR_SUCCESS 0
#define ERROR_INVALID_PARAMETER 87
#define WSA_NOT_ENOUGH_MEMORY 8
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258L
#define INFINITE 0xFFFFFFFF
#define FIELD_OFFSET(t, f) ((DWORD)(uintptr_t)&(((t *)0)->f))

/* ---- operation log ---- */
#define WSH_LOG_CAP 4096
typedef struct _WSH_LOG_ENTRY {
    char thread;        /* test-assigned tag: 'M' main, 'A' writer A, ... */
    const char *op;     /* short operation id */
    long detail;        /* wait result, counter value, ... */
    uint64_t ns;        /* monotonic timestamp */
} WSH_LOG_ENTRY;
extern WSH_LOG_ENTRY WshLog[WSH_LOG_CAP];
extern atomic_uint WshLogLen;
extern _Thread_local char WshThreadTag;

static inline uint64_t wsh_now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}
static inline void wsh_log(const char *op, long detail) {
    unsigned i = atomic_fetch_add_explicit(&WshLogLen, 1, memory_order_relaxed);
    if (i < WSH_LOG_CAP) {
        WshLog[i].thread = WshThreadTag ? WshThreadTag : '?';
        WshLog[i].op = op;
        WshLog[i].detail = detail;
        WshLog[i].ns = wsh_now_ns();
    }
}

/* ---- critical sections ---- */
typedef struct { pthread_mutex_t mtx; } CRITICAL_SECTION, *LPCRITICAL_SECTION;
static inline BOOL InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION cs, DWORD spin) {
    (void)spin; return pthread_mutex_init(&cs->mtx, NULL) == 0;
}
static inline void EnterCriticalSection(LPCRITICAL_SECTION cs) { pthread_mutex_lock(&cs->mtx); }
static inline void LeaveCriticalSection(LPCRITICAL_SECTION cs) { pthread_mutex_unlock(&cs->mtx); }
static inline void DeleteCriticalSection(LPCRITICAL_SECTION cs) { pthread_mutex_destroy(&cs->mtx); }

/* ---- interlocked ---- */
static inline LONG InterlockedIncrement(volatile LONG *v) {
    return __atomic_add_fetch(v, 1, __ATOMIC_SEQ_CST);
}
static inline LONG InterlockedDecrement(volatile LONG *v) {
    return __atomic_sub_fetch(v, 1, __ATOMIC_SEQ_CST);
}
static inline LONG InterlockedCompareExchange(volatile LONG *v, LONG xchg, LONG cmp) {
    LONG expected = cmp;
    __atomic_compare_exchange_n(v, &expected, xchg, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
static inline PVOID InterlockedCompareExchangePointer(PVOID volatile *v, PVOID xchg, PVOID cmp) {
    PVOID expected = cmp;
    __atomic_compare_exchange_n(v, &expected, xchg, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

/* ---- events: faithful manual/auto reset, FIFO waiter order ---- */
typedef struct _WSH_WAITER {
    pthread_cond_t cv;
    struct _WSH_WAITER *next;
    int released;
} WSH_WAITER;
typedef struct _WSH_EVENT {
    pthread_mutex_t mtx;
    int manual_reset;
    int signaled;
    WSH_WAITER *head, *tail;
} WSH_EVENT;

static inline HANDLE CreateEvent(void *sa, int manual, int initial, const char *name) {
    (void)sa; (void)name;
    WSH_EVENT *ev = calloc(1, sizeof(*ev));
    pthread_mutex_init(&ev->mtx, NULL);
    ev->manual_reset = manual;
    ev->signaled = initial;
    wsh_log("CreateEvent", initial);
    return ev;
}
static inline BOOL CloseHandle(HANDLE h) {
    WSH_EVENT *ev = h;
    pthread_mutex_destroy(&ev->mtx);
    free(ev);
    return TRUE;
}
static inline BOOL SetEvent(HANDLE h) {
    WSH_EVENT *ev = h;
    pthread_mutex_lock(&ev->mtx);
    if (ev->head) {
        /* wake exactly the FIFO head: adversarial-but-legal scheduling */
        ev->head->released = 1;
        pthread_cond_signal(&ev->head->cv);
        wsh_log("SetEvent->wake-head", 1);
    } else {
        ev->signaled = 1;
        wsh_log("SetEvent->latch", 1);
    }
    pthread_mutex_unlock(&ev->mtx);
    return TRUE;
}
static inline BOOL PulseEvent(HANDLE h) {
    WSH_EVENT *ev = h;
    pthread_mutex_lock(&ev->mtx);
    while (ev->head) {
        ev->head->released = 1;
        pthread_cond_signal(&ev->head->cv);
        ev->head = ev->head->next;
        if (!ev->head) ev->tail = NULL;
    }
    pthread_mutex_unlock(&ev->mtx);
    return TRUE;
}
static inline BOOL ResetEvent(HANDLE h) {
    WSH_EVENT *ev = h;
    pthread_mutex_lock(&ev->mtx);
    ev->signaled = 0;
    pthread_mutex_unlock(&ev->mtx);
    return TRUE;
}
static inline DWORD WaitForSingleObject(HANDLE h, DWORD ms) {
    WSH_EVENT *ev = h;
    DWORD rc = WAIT_OBJECT_0;
    pthread_mutex_lock(&ev->mtx);
    if (ev->signaled) {
        if (!ev->manual_reset) ev->signaled = 0;
        wsh_log("Wait->latched", WAIT_OBJECT_0);
        pthread_mutex_unlock(&ev->mtx);
        return WAIT_OBJECT_0;
    }
    WSH_WAITER me;
    pthread_cond_init(&me.cv, NULL);
    me.next = NULL; me.released = 0;
    if (ev->tail) ev->tail->next = &me; else ev->head = &me;
    ev->tail = &me;
    wsh_log("Wait->enter", ms);
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += ms / 1000;
    deadline.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) { deadline.tv_sec++; deadline.tv_nsec -= 1000000000L; }
    while (!me.released) {
        if (pthread_cond_timedwait(&me.cv, &ev->mtx, &deadline) == ETIMEDOUT && !me.released) {
            /* unlink self, fixing the tail as well */
            WSH_WAITER **pp = &ev->head;
            while (*pp && *pp != &me) pp = &(*pp)->next;
            if (*pp == &me) {
                *pp = me.next;
                if (ev->tail == &me) {
                    WSH_WAITER *w;
                    ev->tail = NULL;
                    for (w = ev->head; w; w = w->next)
                        if (!w->next) ev->tail = w;
                }
            }
            rc = WAIT_TIMEOUT;
            break;
        }
    }
    if (me.released) {
        /* dequeue head if it is us */
        if (ev->head == &me) {
            ev->head = me.next;
            if (!ev->head) ev->tail = NULL;
        }
        wsh_log("Wait->signaled", WAIT_OBJECT_0);
    } else {
        wsh_log("Wait->timeout", WAIT_TIMEOUT);
    }
    pthread_cond_destroy(&me.cv);
    pthread_mutex_unlock(&ev->mtx);
    return rc;
}

/* ---- threads / misc ---- */
typedef struct { pthread_t t; } WSH_THREAD;
static inline void SwitchToThread(void) { sched_yield(); }
static inline void Sleep(DWORD ms) { usleep(ms * 1000); }
static inline void *HeapAlloc(void *heap, DWORD flags, size_t size) {
    (void)heap; void *p = malloc(size); if (p && (flags & 8)) memset(p, 0, size); return p;
}
static inline BOOL HeapFree(void *heap, DWORD flags, void *p) { (void)heap; (void)flags; free(p); return TRUE; }
#define HEAP_ZERO_MEMORY 8

/* additional types/aliases context.c and ws2help.h rely on */
typedef void VOID;
typedef LONG *PLONG;
typedef DWORD *PDWORD;
typedef unsigned short WCHAR;
typedef WCHAR *PWSTR;
typedef const WCHAR *PCWSTR;
typedef char CHAR;
typedef CHAR *PCHAR;
typedef unsigned char UCHAR;
typedef unsigned char BYTE;
typedef BYTE *PBYTE;
typedef int INT;
typedef unsigned int ULONG;
typedef ULONG *PULONG;
typedef long long LONGLONG;
typedef ULONG_PTR *PULONG_PTR;
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef HANDLE *PHANDLE;
typedef const void *PCVOID;
#define CONST const
typedef struct _WSAOVERLAPPED *LPWSAOVERLAPPED;
typedef void *LPWSAOVERLAPPED_COMPLETION_ROUTINE;
typedef struct _OVERLAPPED *LPOVERLAPPED;

#define RtlFillMemory(p, n, v) memset((p), (v), (n))


#endif /* WS2HELP_HOSTTEST_WINSHIM_H */

/* winsock types pulled in by the real ws2help.h */
typedef uintptr_t SOCKET;
typedef struct _WSATHREADID {
    HANDLE ThreadHandle;
    HANDLE Reserved;
} WSATHREADID, *LPWSATHREADID;
