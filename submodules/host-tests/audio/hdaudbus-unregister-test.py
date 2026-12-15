#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Unregistering an unsolicited response callback waits for a call that is still running
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cxx', required=True)
parser.add_argument('--case', required=True, choices=('running', 'tag', 'again'))
args = parser.parse_args()
bus = pathlib.Path(args.root) / 'drivers/wdm/audio/hdaudbus'


def extract(file, pattern, name):
    source = (bus / file).read_text().replace('\r\n', '\n')
    match = re.search(pattern, source)
    if not match:
        raise RuntimeError(name + ' not found in ' + file)
    return match.group(0) + '\n'


structures = extract('buspdo.h', r'(?ms)^typedef struct _CODEC_UNSOLICITED_CALLBACK \{.*?^\}[^\n]*;\n', 'callback')
structures += extract('buspdo.h', r'(?m)^#define MAX_UNSOLICIT_CALLBACKS \d+', 'MAX_UNSOLICIT_CALLBACKS')
structures += extract('buspdo.h', r'(?ms)^typedef struct _PDO_DEVICE_DATA\n\{.*?^\}[^\n]*;\n', 'PDO_DEVICE_DATA')
functions = ''
for name in ('HDA_RegisterEventCallback', 'HDA_UnregisterEventCallback'):
    functions += extract('hdaudio.cpp', r'(?ms)^NTSTATUS\nNTAPI\n' + name + r'\(.*?^\}\n', name)
functions += extract('hdac_controller.cpp', r'(?ms)^static void HDAFlushRIRB\(.*?^\}\n', 'HDAFlushRIRB')

types = r'''
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char UCHAR, UINT8, BOOLEAN, *PUCHAR, KIRQL;
typedef unsigned short UINT16, USHORT;
typedef unsigned int UINT, ULONG, UINT32;
typedef int LONG, NTSTATUS;
typedef void VOID, *PVOID;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _In_opt_
#define _Out_
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define NT_SUCCESS(s) ((s) >= 0)
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define HDA_MAX_CODECS 16
#define HDA_MAX_RIRB_ENTRIES 256
#define HDA_MAX_CORB_ENTRIES 256
#define HDA_RIRB_EX_UNSOL_EV (1 << 4)
#define DEBUG_LEVEL_ERROR 0
#define DEBUG_LEVEL_VERBOSE 0
#define DBG_IOCTL 0
#define IO_NO_INCREMENT 0
#define SklHdAudBusPrint(...) ((void)0)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlMoveMemory memmove
#define InterlockedAdd(p, v) __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST)
#define InterlockedIncrement(p) __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap(p, c, v)
#define KeSetEvent(...) ((void)0)
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define ASSERT CHECK
#define NT_VERIFY CHECK

typedef union
{
    struct
    {
        union
        {
            struct { UINT SubTag : 21, Reserved : 5, Tag : 6; } Unsolicited;
            UINT Response;
        };
        UINT SDataIn, IsUnsolicitedResponse, IsValid;
    };
} HDAUDIO_CODEC_RESPONSE;
typedef struct { struct { UINT Command; } Output; HDAUDIO_CODEC_RESPONSE Input; } HDAUDIO_CODEC_TRANSFER, *PHDAUDIO_CODEC_TRANSFER;
typedef VOID (*PHDAUDIO_UNSOLICITED_RESPONSE_CALLBACK)(HDAUDIO_CODEC_RESPONSE, PVOID);
typedef struct { UINT response, response_ex; } HDAC_RIRB;
typedef struct { PHDAUDIO_CODEC_TRANSFER xfer[HDA_MAX_CORB_ENTRIES]; } HDAC_CODEC_XFER, *PHDAC_CODEC_XFER;
typedef struct _FDO_CONTEXT
{
    pthread_mutex_t *Interrupt;
    UINT16 WritePointer;
    struct
    {
        HDAC_RIRB rirbbuf[HDA_MAX_RIRB_ENTRIES];
        UINT16 rp, wp;
        LONG cmds[HDA_MAX_CODECS];
        int xferEvent[HDA_MAX_CODECS];
        HDAC_CODEC_XFER xfer[HDA_MAX_CODECS];
    } rirb;
    struct _PDO_DEVICE_DATA *codecs[HDA_MAX_CODECS];
} FDO_CONTEXT, *PFDO_CONTEXT;
typedef int CODEC_IDS;

static int Failures;
static thread_local KIRQL Irql = PASSIVE_LEVEL;
static pthread_mutex_t InterruptLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t StateLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t StateChanged = PTHREAD_COND_INITIALIZER;
static bool Waiting, Returned, Inside;

static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void WdfInterruptAcquireLock(pthread_mutex_t *Lock) { pthread_mutex_lock(Lock); }
static void WdfInterruptReleaseLock(pthread_mutex_t *Lock) { pthread_mutex_unlock(Lock); }
#define RIRBWP 0
#define hda_read16(Context, Register) ((Context)->WritePointer)

static void YieldProcessor(void)
{
    pthread_mutex_lock(&StateLock);
    Waiting = true;
    pthread_cond_broadcast(&StateChanged);
    pthread_mutex_unlock(&StateLock);
    sched_yield();
}
'''

tests = r'''
typedef struct { PDO_DEVICE_DATA Device; CODEC_UNSOLICITED_CALLBACK Beyond; } GUARDED_DEVICE;
static FDO_CONTEXT Fdo;
static GUARDED_DEVICE Guarded;
static UCHAR Tag;
static int Calls;

static void SendResponse(void)
{
    UINT Entry = (Fdo.rirb.rp + 1) % HDA_MAX_RIRB_ENTRIES;

    Fdo.rirb.rirbbuf[Entry].response = (UINT)Tag << 26;
    Fdo.rirb.rirbbuf[Entry].response_ex = HDA_RIRB_EX_UNSOL_EV;
    Fdo.WritePointer = Entry;
    Irql = DISPATCH_LEVEL;
    HDAFlushRIRB(&Fdo);
    Irql = PASSIVE_LEVEL;
}

static void *Unregister(void *)
{
    NTSTATUS Status = HDA_UnregisterEventCallback(&Guarded.Device, Tag);

    CHECK(Status == STATUS_SUCCESS);
    pthread_mutex_lock(&StateLock);
    CHECK(!Inside);
    Returned = true;
    pthread_cond_broadcast(&StateChanged);
    pthread_mutex_unlock(&StateLock);
    return NULL;
}

static VOID CountCall(HDAUDIO_CODEC_RESPONSE, PVOID)
{
    Calls++;
}

static VOID CallDuringUnregister(HDAUDIO_CODEC_RESPONSE, PVOID Context)
{
    Calls++;
    pthread_mutex_lock(&StateLock);
    Inside = true;
    pthread_mutex_unlock(&StateLock);
    CHECK(pthread_create((pthread_t *)Context, NULL, Unregister, NULL) == 0);
    pthread_mutex_lock(&StateLock);
    while (!Waiting && !Returned)
        pthread_cond_wait(&StateChanged, &StateLock);
    CHECK(!Returned);
    Inside = false;
    pthread_mutex_unlock(&StateLock);
}

static void TestRunning(void)
{
    pthread_t Thread;

    CHECK(HDA_RegisterEventCallback(&Guarded.Device, CallDuringUnregister, &Thread, &Tag) == STATUS_SUCCESS);
    SendResponse();
    CHECK(Calls == 1);
    CHECK(pthread_join(Thread, NULL) == 0);
    CHECK(Returned);
    SendResponse();
    CHECK(Calls == 1);
}

static void TestTag(void)
{
    CODEC_UNSOLICITED_CALLBACK Expected;

    Guarded.Beyond.inUse = TRUE;
    Guarded.Beyond.Context = &Guarded;
    Guarded.Beyond.Routine = CountCall;
    Expected = Guarded.Beyond;
    CHECK((UCHAR *)&Guarded.Device.unsolitCallbacks[MAX_UNSOLICIT_CALLBACKS] <= (UCHAR *)&Guarded.Beyond);
    CHECK(!NT_SUCCESS(HDA_UnregisterEventCallback(&Guarded.Device, MAX_UNSOLICIT_CALLBACKS)));
    CHECK(Guarded.Beyond.inUse == Expected.inUse);
    CHECK(Guarded.Beyond.Context == Expected.Context);
    CHECK(Guarded.Beyond.Routine == Expected.Routine);
}

static void TestAgain(void)
{
    CHECK(HDA_RegisterEventCallback(&Guarded.Device, CountCall, NULL, &Tag) == STATUS_SUCCESS);
    SendResponse();
    CHECK(Calls == 1);
    CHECK(HDA_UnregisterEventCallback(&Guarded.Device, Tag) == STATUS_SUCCESS);
    SendResponse();
    CHECK(Calls == 1);
    CHECK(HDA_UnregisterEventCallback(&Guarded.Device, Tag) == STATUS_NOT_FOUND);
    CHECK(HDA_RegisterEventCallback(&Guarded.Device, CountCall, NULL, &Tag) == STATUS_SUCCESS);
    SendResponse();
    CHECK(Calls == 2);
}

int main(int, char **Arguments)
{
    Fdo.Interrupt = &InterruptLock;
    Guarded.Device.FdoContext = &Fdo;
    Fdo.codecs[0] = &Guarded.Device;
    if (!strcmp(Arguments[1], "running"))
        TestRunning();
    else if (!strcmp(Arguments[1], "tag"))
        TestTag();
    else
        TestAgain();
    printf("%s: %s\n", Arguments[1], Failures ? "FAILED" : "ok");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    source = pathlib.Path(directory) / 'test.cpp'
    program = pathlib.Path(directory) / 'test'
    source.write_text(types + structures + functions + tests)
    subprocess.run([args.cxx, '-std=c++17', '-g', '-O1', '-pthread', '-Wall', '-Werror', '-Wno-unused-function',
                    '-Wno-sign-compare', str(source), '-o', str(program)], check=True)
    sys.exit(subprocess.run([str(program), args.case]).returncode)
