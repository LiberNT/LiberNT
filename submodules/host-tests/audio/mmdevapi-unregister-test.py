#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Unregistering an endpoint notification client keeps its wrapper until the call has ended
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', required=True, choices=('delivered', 'self', 'idle'))
args = parser.parse_args()
root = pathlib.Path(args.root)
devenum = (root / 'dll/win32/mmdevapi/devenum.c').read_text().replace('\r\n', '\n')


def extract(pattern, name):
    match = re.search(pattern, devenum)
    if not match:
        raise RuntimeError(name + ' not found in devenum.c')
    return match.group(0) + '\n'


code = extract(r'(?ms)^struct NotificationClientWrapper \{.*?^\};\n', 'NotificationClientWrapper')
code += extract(r'(?m)^static struct list g_notif_clients = .*;$', 'g_notif_clients')
for name in ('enum notif_kind', 'struct notif_event', 'struct notif_queue'):
    code += extract(r'(?ms)^' + name + r'\n\{.*?^\};\n', name)
for name in ('static BOOL is_notif_thread', 'static void notif_deliver',
             'static HRESULT WINAPI MMDevEnum_UnregisterEndpointNotificationCallback'):
    code += extract(r'(?ms)^' + name + r'\(.*?^\}\n', name)

types = r'''
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdk/include/wine/list.h"
#define __REACTOS__
#define WINAPI
#define TRUE 1
#define FALSE 0
#define INFINITE 0xFFFFFFFFu
#define S_OK 0
#define E_POINTER ((HRESULT)0x80004003)
#define E_NOTFOUND ((HRESULT)0x80070490)
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
typedef int BOOL, LONG, HRESULT, EDataFlow, ERole;
typedef unsigned int DWORD, UINT;
typedef unsigned short WCHAR;
typedef struct { int unused; } IMMDeviceEnumerator, MMDevEnumImpl, IMMNotificationClient;
typedef pthread_mutex_t CRITICAL_SECTION;
typedef int CONDITION_VARIABLE;
#define impl_from_IMMDeviceEnumerator(iface) (iface)

static int Failures, WrapperFrees, Calls;
static void *Wrapper;
static CRITICAL_SECTION g_notif_lock = PTHREAD_MUTEX_INITIALIZER;
static CONDITION_VARIABLE g_notif_idle;
static DWORD g_notif_thread_id = 1, g_jack_thread_id = 2;
static __thread DWORD ThreadId = 3;
static pthread_mutex_t StateLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t StateChanged = PTHREAD_COND_INITIALIZER;
static BOOL Sleeping, Delivered, Returned;

static void TRACE(const char *Format, ...) { (void)Format; }
static DWORD GetCurrentThreadId(void) { return ThreadId; }
static void EnterCriticalSection(CRITICAL_SECTION *Lock) { pthread_mutex_lock(Lock); }
static void LeaveCriticalSection(CRITICAL_SECTION *Lock) { pthread_mutex_unlock(Lock); }
static void WakeAllConditionVariable(CONDITION_VARIABLE *Variable) { (void)Variable; }

static void Announce(BOOL *State)
{
    pthread_mutex_lock(&StateLock);
    *State = TRUE;
    pthread_cond_broadcast(&StateChanged);
    pthread_mutex_unlock(&StateLock);
}

/* The sleeper gets the lock back only after the whole delivery, which is the order that needs its own reference */
static BOOL SleepConditionVariableCS(CONDITION_VARIABLE *Variable, CRITICAL_SECTION *Lock, DWORD Timeout)
{
    (void)Variable;
    (void)Timeout;
    LeaveCriticalSection(Lock);
    Announce(&Sleeping);
    pthread_mutex_lock(&StateLock);
    while (!Delivered)
        pthread_cond_wait(&StateChanged, &StateLock);
    pthread_mutex_unlock(&StateLock);
    EnterCriticalSection(Lock);
    if (WrapperFrees)
    {
        printf("the wrapper is freed while its client is still being unregistered\n");
        exit(1);
    }
    return TRUE;
}

static void CountedFree(void *Memory)
{
    if (Memory && Memory == Wrapper)
        WrapperFrees++;
    else
        free(Memory);
}

static void ClientCalled(void);
#define IMMNotificationClient_OnDeviceStateChanged(client, id, state) ClientCalled()
#define IMMNotificationClient_OnDeviceAdded(client, id) ClientCalled()
#define IMMNotificationClient_OnDefaultDeviceChanged(client, flow, role, id) ((void)(id), ClientCalled())
#define free CountedFree
'''

tests = r'''
#undef free
static IMMDeviceEnumerator Enumerator;
static IMMNotificationClient Client;
static const char *Case;
static pthread_t Thread;

static void *Unregister(void *Parameter)
{
    (void)Parameter;
    CHECK(MMDevEnum_UnregisterEndpointNotificationCallback(&Enumerator, &Client) == S_OK);
    Announce(&Returned);
    return NULL;
}

static void ClientCalled(void)
{
    Calls++;
    if (!strcmp(Case, "self"))
    {
        Unregister(NULL);
        CHECK(WrapperFrees == 0);
        return;
    }
    CHECK(pthread_create(&Thread, NULL, Unregister, NULL) == 0);
    pthread_mutex_lock(&StateLock);
    while (!Sleeping && !Returned)
        pthread_cond_wait(&StateChanged, &StateLock);
    CHECK(!Returned);
    pthread_mutex_unlock(&StateLock);
}

int main(int Count, char **Arguments)
{
    static struct notif_queue Queue;
    struct NotificationClientWrapper *Registered = calloc(1, sizeof(*Registered));

    (void)Count;
    Case = Arguments[1];
    Registered->client = &Client;
    Wrapper = Registered;
    list_add_tail(&g_notif_clients, &Registered->entry);
    Queue.count = 2;
    ThreadId = g_jack_thread_id;
    if (strcmp(Case, "idle"))
    {
        notif_deliver(&Queue);
        Announce(&Delivered);
        if (!strcmp(Case, "delivered"))
            CHECK(pthread_join(Thread, NULL) == 0);
        CHECK(Calls == 1);
    }
    else
    {
        ThreadId = 3;
        Unregister(NULL);
        notif_deliver(&Queue);
        CHECK(Calls == 0);
    }
    CHECK(Returned);
    CHECK(WrapperFrees == 1);
    CHECK(list_empty(&g_notif_clients));
    CHECK(MMDevEnum_UnregisterEndpointNotificationCallback(&Enumerator, &Client) == E_NOTFOUND);
    free(Wrapper);
    printf("%s: %s\n", Case, Failures ? "FAILED" : "ok");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    source = pathlib.Path(directory) / 'test.c'
    program = pathlib.Path(directory) / 'test'
    source.write_text(types + code + tests)
    subprocess.run([args.cc, '-std=gnu11', '-g', '-O1', '-pthread', '-Wall', '-Werror', '-Wno-unused-function',
                    '-I', str(root), str(source), '-o', str(program)], check=True)
    sys.exit(subprocess.run([str(program), args.case]).returncode)
