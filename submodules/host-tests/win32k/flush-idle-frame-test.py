#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A flush ends once the compositor fetches a frame with nothing to draw after presenting the caller's update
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
source = (pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser/composition.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('flush idle frame: FAIL')
    sys.exit(1)


def function(name):
    m = re.search(r'(?ms)^(?:static\s+)?(?:VOID|NTSTATUS)\n' + name + r'\(.*?^\}\n', source)
    return m.group(0) if m else ''


issued = re.search(r'(?ms)    if \(!NT_SUCCESS\(Status\)\)\n        IntCompositionMarkDamage\(TRUE\);\n'
                   r'    else\n    \{\n(.*?)\n    \}\n    return Status;\n\}\n\n/\* Create a synchronization event', source)
if issued is None:
    fail('the frame count of the frame builder found')
presented = function('IntCompositionDwmPresented')
if not presented:
    fail('IntCompositionDwmPresented found')
entry = re.search(r'(?m)^        Frame = g_DwmFrameIssued \+ 1;$', source)
complete = re.search(r'(?m)^        BOOLEAN Complete = g_DwmFramePresented >= Frame;$', source)
if entry is None or complete is None:
    fail('the frame a flush waits for found')
helpers = function('IntCompositionWakeFlushWaiters') + function('IntCompositionFramePresented') + \
    function('IntCompositionFrameIssued')

fixture = r'''
#include <stdio.h>
#include <stddef.h>
typedef void VOID;
typedef int LONG, BOOL, NTSTATUS;
typedef unsigned long long ULONGLONG, DWORD_PTR;
typedef long long LONGLONG;
typedef unsigned char BOOLEAN;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Signaled; } KEVENT;
typedef struct { LIST_ENTRY Entry; KEVENT Event; } DWM_FLUSH_WAITER;
typedef struct { unsigned Dirty; } DWM_FRAME_HEADER;
#define TRUE 1
#define FALSE 0
#define _In_
#define STATUS_SUCCESS 0
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define DWM_PRESENTED_FRAME 1
#define DWM_PRESENTED_OCCLUDED 2
#define IO_NO_INCREMENT 0
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
static int Failures;
#define ASSERT(e) do { if (!(e)) { printf("FAIL assertion %s\n", #e); Failures++; } } while (0)
static BOOL UserIsEnteredExclusive(void) { return TRUE; }
static void KeSetEvent(KEVENT *Event, int Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; Event->Signaled = 1; }
static ULONGLONG KeQueryInterruptTime(void) { return 0; }
static int g_DwmAttached = 1;
static int Compositor, g_DwmProcessStorage;
static void *g_DwmProcess = &g_DwmProcessStorage;
static void *PsGetCurrentProcess(void) { return &g_DwmProcessStorage; }
static LONGLONG g_DwmLastFrameTime;
static LIST_ENTRY g_DwmFlushWaiters = { &g_DwmFlushWaiters, &g_DwmFlushWaiters };
static ULONGLONG g_DwmFrameIssued;
static ULONGLONG g_DwmFramePresented;
static BOOLEAN g_DwmOutputOccluded;
static unsigned g_DwmClosedCount;
static LONG InterlockedExchange(volatile LONG *Target, LONG Value) { return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST); }
static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Value, LONG Expected)
{
    __atomic_compare_exchange_n(Target, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}
#include "screencopy.h"
static DWM_SCREEN_COPY g_ScreenCopy;
static void InsertTailList(PLIST_ENTRY H, PLIST_ENTRY E) { E->Flink = H; E->Blink = H->Blink; H->Blink->Flink = E; H->Blink = E; }
static void RemoveEntryList(PLIST_ENTRY E) { E->Blink->Flink = E->Flink; E->Flink->Blink = E->Blink; }
static void IntCompositionMarkDamage(BOOLEAN Full) { (void)Full; }
'''

checks = r'''
/* The frame builder's count after a fetched frame, as compiled from the source. */
static void FetchFrame(unsigned Dirty)
{
    DWM_FRAME_HEADER Frame = { Dirty };
    NTSTATUS Status = STATUS_SUCCESS;
    (void)Status;
    (void)Frame;
    ISSUED_BLOCK
}

static ULONGLONG FlushEnter(void)
{
    ULONGLONG Frame;
    ENTRY_LINE
    return Frame;
}

static int FlushComplete(ULONGLONG Frame)
{
    COMPLETE_LINE
    return Complete;
}

static int Checks;
#define CHECK(e, what) do { ++Checks; if (!(e)) { printf("FAIL %s\n", what); Failures++; } } while (0)

int main(void)
{
    DWM_FLUSH_WAITER Waiter = { { 0, 0 }, { 0 } };
    ULONGLONG Frame;

    /* Settled desktop: frame 1 drawn and presented. */
    FetchFrame(1);
    IntCompositionDwmPresented(DWM_PRESENTED_FRAME);
    CHECK(g_DwmFramePresented == g_DwmFrameIssued, "a presented frame is counted");

    /* The compositor fetched frame 2 with the caller's publication; the caller flushes while it is composed. */
    FetchFrame(1);
    Frame = FlushEnter();
    InsertTailList(&g_DwmFlushWaiters, &Waiter.Entry);
    CHECK(!FlushComplete(Frame), "a flush does not end before the frame in flight is presented");
    IntCompositionDwmPresented(DWM_PRESENTED_FRAME);

    /* The next fetch has nothing to draw: the compositor goes idle without presenting. */
    Waiter.Event.Signaled = 0;
    FetchFrame(0);
    CHECK(FlushComplete(Frame), "a frame with nothing to draw after the last present ends the flush");
    CHECK(Waiter.Event.Signaled, "the waiter is woken by the frame with nothing to draw");

    /* Frame 4 is still composed: a later idle fetch must not claim it presented. */
    FetchFrame(1);
    Frame = FlushEnter();
    FetchFrame(0);
    CHECK(!FlushComplete(Frame), "an idle fetch after an unpresented frame does not end the flush");
    CHECK(g_DwmFramePresented < g_DwmFrameIssued, "an unpresented frame stays unpresented");
    FetchFrame(1);
    IntCompositionDwmPresented(DWM_PRESENTED_FRAME);
    CHECK(FlushComplete(Frame), "the next present ends the flush");
    CHECK(g_DwmFramePresented <= g_DwmFrameIssued, "no frame is presented before it is fetched");

    /* An occluded output presents nothing: its fetched frames end the flush, and it stays occluded until a present. */
    Frame = FlushEnter();
    FetchFrame(1);
    CHECK(!FlushComplete(Frame), "a fetch alone does not end the flush");
    IntCompositionDwmPresented(DWM_PRESENTED_OCCLUDED);
    CHECK(FlushComplete(Frame) && g_DwmOutputOccluded, "an occluded present ends the flush");
    FetchFrame(1);
    IntCompositionDwmPresented(DWM_PRESENTED_FRAME);
    CHECK(!g_DwmOutputOccluded, "a present ends the occlusion");

    RemoveEntryList(&Waiter.Entry);
    printf("flush idle frame: %d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
'''
checks = checks.replace('ISSUED_BLOCK', issued.group(1)).replace('ENTRY_LINE', entry.group(0)) \
    .replace('COMPLETE_LINE', complete.group(0).replace('BOOLEAN ', 'int '))

with tempfile.TemporaryDirectory() as tmp:
    c = pathlib.Path(tmp) / 'test.c'
    exe = pathlib.Path(tmp) / 'test'
    c.write_text(fixture + helpers + presented + checks)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                            '-I', str(pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser'),
                            '-o', str(exe), str(c)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stderr)
        fail('the extracted code compiled')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    if run.returncode != 0:
        print('flush idle frame: FAIL')
        sys.exit(1)
print('flush idle frame: PASS')
