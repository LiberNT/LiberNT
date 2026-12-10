#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A timed send gives up after its time-out even while the sender keeps receiving messages
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
msgqueue = (pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser/msgqueue.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('send timeout: FAIL')
    sys.exit(1)


setup = re.search(r'(?ms)^   Timeout\.QuadPart = Int32x32To64\(-10000,uTimeout\);.*?(?=^   TRACE\("Timeout val)', msgqueue)
if setup is None:
    fail('the time-out set-up of co_MsqSendMessage found')
loop = re.search(r'(?ms)^      WaitObjects\[0\] = Message->pkCompletionEvent; // Wait 0\n'
                 r'      WaitObjects\[1\] = pti->pEventQueueServer;.*?'
                 r'\} while \(WaitStatus == STATUS_WAIT_1 \|\| WaitStatus == STATUS_TIMEOUT\);\n', msgqueue)
if loop is None:
    fail('the non-blocking wait loop of co_MsqSendMessage found')

fixture = r'''
#include <stdio.h>
#include <stddef.h>
typedef void VOID, *PVOID;
typedef int LONG, BOOL, NTSTATUS;
typedef unsigned int UINT;
typedef unsigned long long ULONGLONG;
typedef long long LONGLONG;
typedef unsigned char BOOLEAN;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define TRUE 1
#define FALSE 0
#define STATUS_WAIT_0 0x0
#define STATUS_WAIT_1 0x1
#define STATUS_WAIT_2 0x2
#define STATUS_USER_APC 0xC0
#define STATUS_TIMEOUT 0x102
#define SMTO_NOTIMEOUTIFNOTHUNG 0x8
#define MSQ_HUNG 5000
#define DLT_QUEUE 0
#define WaitAny 1
#define UserRequest 13
#define UserMode 1
#define WARN(...)
#define Int32x32To64(a, b) ((LONGLONG)(LONG)(a) * (LONGLONG)(LONG)(b))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
static void RemoveEntryList(PLIST_ENTRY E) { E->Blink->Flink = E->Flink; E->Flink->Blink = E->Blink; }
static void InsertTailList(PLIST_ENTRY H, PLIST_ENTRY E) { E->Flink = H; E->Blink = H->Blink; H->Blink->Flink = E; H->Blink = E; }
#define SMF_RECEIVERDIED 0x2
typedef struct { LIST_ENTRY ListEntry; PVOID pkCompletionEvent; UINT QS_Flags; UINT flags; } USER_SENT_MESSAGE;
typedef struct { PVOID pEventQueueServer; PVOID pEThread; LIST_ENTRY SentMessagesListHead; } THREADINFO, *PTHREADINFO;
static LIST_ENTRY usmList;
static BOOLEAN UserDomainLockExclusive(int Type) { (void)Type; return TRUE; }
static void UserDomainUnlockExclusive(int Type, BOOLEAN Held) { (void)Type; (void)Held; }
static void ClearMsgBitsMask(PTHREADINFO Pti, UINT Bits) { (void)Pti; (void)Bits; }
static void UserLeaveCo(void) {}
static void UserEnterCo(void) {}
static BOOL co_MsqDispatchOneSentMessage(PTHREADINFO Pti) { (void)Pti; return FALSE; }

/* Simulated clock in 100 ns units: the sender's queue is woken every WakeEvery, the reply comes at CompleteAt. */
static ULONGLONG Clock, WakeEvery, CompleteAt;
static int Waits, HungAfter, HungCalls;
static ULONGLONG KeQueryInterruptTime(void) { return Clock; }
static BOOL MsqIsHung(PTHREADINFO Pti, UINT Ms) { (void)Pti; (void)Ms; return ++HungCalls > HungAfter; }
static NTSTATUS KeWaitForMultipleObjects(UINT Count, PVOID *Objects, int Type, int Reason, int Mode, BOOLEAN Alertable,
                                         PLARGE_INTEGER Timeout, PVOID Blocks)
{
    ULONGLONG Next = WakeEvery ? (Clock / WakeEvery + 1) * WakeEvery : ~0ULL;
    ULONGLONG Event = Next < CompleteAt ? Next : CompleteAt;
    (void)Count; (void)Objects; (void)Type; (void)Reason; (void)Mode; (void)Alertable; (void)Blocks;
    if (++Waits > 100000)
        return STATUS_WAIT_2;
    if (Timeout && Timeout->QuadPart >= 0)
        return Clock >= CompleteAt ? STATUS_WAIT_0 : STATUS_TIMEOUT;
    if (Timeout && Clock + (ULONGLONG)-Timeout->QuadPart < Event)
    {
        Clock += (ULONGLONG)-Timeout->QuadPart;
        return STATUS_TIMEOUT;
    }
    Clock = Event;
    return Event == CompleteAt ? STATUS_WAIT_0 : STATUS_WAIT_1;
}

static NTSTATUS Send(UINT uTimeout, UINT Flags)
{
    THREADINFO Sender = { 0 }, Receiver = { 0 };
    PTHREADINFO pti = &Sender, ptirec = &Receiver;
    USER_SENT_MESSAGE Pending = { { 0 } }, *Message = &Pending;
    PVOID WaitObjects[3];
    NTSTATUS WaitStatus;
    LARGE_INTEGER Timeout;
    ULONGLONG Deadline = 0;
    PLIST_ENTRY Entry;
    int Event;

    (void)Deadline;
    Message->pkCompletionEvent = &Event;
    usmList.Flink = usmList.Blink = &usmList;
    Receiver.SentMessagesListHead.Flink = Receiver.SentMessagesListHead.Blink = &Receiver.SentMessagesListHead;
    InsertTailList(&Receiver.SentMessagesListHead, &Message->ListEntry);
''' + setup.group(0) + loop.group(0) + r'''
    return WaitStatus;
}

#define MS 10000ULL
static int Failures;
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
static void Reset(ULONGLONG Wake, ULONGLONG Complete, int Hung) { Clock = 0; Waits = 0; HungCalls = 0; WakeEvery = Wake; CompleteAt = Complete; HungAfter = Hung; }
int main(void)
{
    NTSTATUS Status;

    /* The receiver never answers; something wakes the sender's queue every 60 ms. */
    Reset(60 * MS, ~0ULL, 0);
    Status = Send(100, 0);
    Check(Status == STATUS_TIMEOUT && Clock == 100 * MS, "a 100 ms send to a silent window gives up after 100 ms while the sender keeps being woken");

    Reset(0, ~0ULL, 0);
    Status = Send(100, 0);
    Check(Status == STATUS_TIMEOUT && Clock == 100 * MS, "a 100 ms send to a silent window gives up after 100 ms");

    Reset(60 * MS, 250 * MS, 0);
    Status = Send(300, 0);
    Check(Status == STATUS_WAIT_0 && Clock == 250 * MS, "a reply inside the time-out is taken");

    /* SMTO_NOTIMEOUTIFNOTHUNG: each period that ends with the receiver not hung starts a new one. */
    Reset(60 * MS, ~0ULL, 2);
    Status = Send(100, SMTO_NOTIMEOUTIFNOTHUNG);
    Check(Status == STATUS_TIMEOUT && Clock == 300 * MS, "SMTO_NOTIMEOUTIFNOTHUNG waits one more full period while the receiver is not hung");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    source = pathlib.Path(temp) / 'send_timeout.c'
    binary = pathlib.Path(temp) / 'send_timeout'
    source.write_text(fixture)
    build = subprocess.run([args.cc, '-std=c99', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-o', str(binary),
                            str(source)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        fail('fixture builds')
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    print('send timeout: %s' % ('FAIL' if run.returncode else 'PASS'))
    sys.exit(1 if run.returncode else 0)
