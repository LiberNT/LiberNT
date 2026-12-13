# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The clock watchdog stops a processor that misses its ticks, but not one whose clock owner did not tick (a stopped virtual machine)
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'ntos/ke/clockint.c').read_text()


def body(name):
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]


interval = re.search(r'#define KI_CLOCK_WATCHDOG_INTERVAL ([0-9A-Fa-fxULL]+)', source).group(1)

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define KE_MAXIMUM_PROCESSORS 64
#define CLOCK_WATCHDOG_TIMEOUT 0x101
#define KI_CLOCK_WATCHDOG_INTERVAL @INTERVAL@
#define _In_
#define _Inout_
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG;
typedef int LONG;
typedef unsigned long long ULONG_PTR;
typedef struct _KPRCB { LONG ClockKeepAlive; ULONG Number; BOOLEAN TickSuspended; } KPRCB, *PKPRCB;
static const char *Scenario;
static ULONG KeMaximumIncrement = 156250, KeProcessorCount = 4;
static BOOLEAN KdEnteredDebugger, KeBugCheckActive, KiInterruptTimeFrozen;
static volatile LONG KiClockStopCount;
static LONG KiClockStopSeen[KE_MAXIMUM_PROCESSORS];
static KPRCB Prcbs[4];
static PKPRCB KiProcessorBlock[KE_MAXIMUM_PROCESSORS];
static PKPRCB KiClockOwnerPrcb;
static struct { ULONG Bitmap; } KeActiveProcessors = { 0xF };
static int BugChecks;
static ULONG_PTR BugCheckData[5];
static LONG InterlockedExchange(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }
static LONG InterlockedExchangeAdd(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target += Value; return Old; }
static LONG ReadAcquire(volatile LONG *Source) { return *Source; }
static BOOLEAN KiIsProcessorInSet(ULONG Bitmap, ULONG Number) { return (Bitmap >> Number) & 1; }
static BOOLEAN KiFindProcessorInSet(ULONG Bitmap, ULONG Start, ULONG *Number)
{
    for (ULONG Index = Start; Index < 32; Index++)
        if ((Bitmap >> Index) & 1) { *Number = Index; return TRUE; }
    return FALSE;
}
static BOOLEAN KiClockTickSuspended(PKPRCB Prcb) { return Prcb->TickSuspended; }
static void KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    if (BugChecks++ == 0)
    {
        BugCheckData[0] = Code; BugCheckData[1] = P1; BugCheckData[2] = P2; BugCheckData[3] = P3; BugCheckData[4] = P4;
    }
}

static VOID KiCountClockKeepAlive(PKPRCB TargetPrcb, ULONG Ticks)
{
@COUNT@
}

static VOID KiCheckClockWatchdog(PKPRCB Prcb, ULONG Ticks)
{
@CHECK@
}

static void Reset(const char *Name)
{
    Scenario = Name;
    memset(Prcbs, 0, sizeof(Prcbs));
    for (ULONG Index = 0; Index < 4; Index++)
    {
        Prcbs[Index].Number = Index;
        KiProcessorBlock[Index] = &Prcbs[Index];
        KiClockStopSeen[Index] = KiClockStopCount;
    }
    Prcbs[2].TickSuspended = Prcbs[3].TickSuspended = TRUE;
    KiClockOwnerPrcb = &Prcbs[0];
    BugChecks = 0;
    memset(BugCheckData, 0, sizeof(BugCheckData));
}

static void Steady(int Periods)
{
    for (int Index = 0; Index < Periods; Index++)
    {
        KiCheckClockWatchdog(&Prcbs[0], 1);
        KiCheckClockWatchdog(&Prcbs[1], 1);
    }
}

int main(void)
{
    ULONG Timeout = (ULONG)(KI_CLOCK_WATCHDOG_INTERVAL / KeMaximumIncrement);

    CHECK(Timeout == 640);

    Reset("a busy processor across a 15.9 s stop of the virtual machine");
    Steady(200);
    KiCheckClockWatchdog(&Prcbs[0], 1018);
    CHECK(BugChecks == 0);
    KiCheckClockWatchdog(&Prcbs[1], 1);
    Steady(200);
    CHECK(BugChecks == 0);

    Reset("a stop as long as the whole interval, with the processor ticking just before it");
    Steady(10);
    KiCheckClockWatchdog(&Prcbs[0], Timeout);
    KiCheckClockWatchdog(&Prcbs[0], 1);
    CHECK(BugChecks == 0);

    Reset("an owner whose clock interrupt is held off again and again");
    for (int Index = 0; Index < 50; Index++)
    {
        KiCheckClockWatchdog(&Prcbs[0], 300);
        KiCheckClockWatchdog(&Prcbs[1], 1);
    }
    CHECK(BugChecks == 0);

    Reset("a processor that stopped ticking");
    Steady(5);
    for (ULONG Index = 0; Index < Timeout; Index++)
        KiCheckClockWatchdog(&Prcbs[0], 1);
    CHECK(BugChecks == 0);
    KiCheckClockWatchdog(&Prcbs[0], 1);
    CHECK(BugChecks == 1);
    CHECK(BugCheckData[0] == CLOCK_WATCHDOG_TIMEOUT && BugCheckData[1] == Timeout && BugCheckData[2] == 0);
    CHECK(BugCheckData[3] == (ULONG_PTR)&Prcbs[1] && BugCheckData[4] == 1);

    Reset("a stopped processor charged through owner interrupts that were held off");
    for (ULONG Index = 0; Index < Timeout; Index++)
        KiCheckClockWatchdog(&Prcbs[0], 5);
    CHECK(BugChecks == 0);
    KiCheckClockWatchdog(&Prcbs[0], 5);
    CHECK(BugChecks == 1 && BugCheckData[3] == (ULONG_PTR)&Prcbs[1]);

    Reset("idle processors with their tick stopped are not watched");
    for (ULONG Index = 0; Index <= 2 * Timeout; Index++)
    {
        KiCheckClockWatchdog(&Prcbs[0], 1);
        KiCheckClockWatchdog(&Prcbs[1], 1);
    }
    CHECK(BugChecks == 0 && Prcbs[2].ClockKeepAlive == 0 && Prcbs[3].ClockKeepAlive == 0);

    Reset("the watcher of the owner across a stop");
    Steady(10);
    KiCheckClockWatchdog(&Prcbs[1], 1018);
    CHECK(BugChecks == 0);
    KiCheckClockWatchdog(&Prcbs[0], 1);
    Steady(10);
    CHECK(BugChecks == 0);

    Reset("an owner that stopped ticking");
    for (ULONG Index = 0; Index <= Timeout; Index++)
        KiCheckClockWatchdog(&Prcbs[1], 1);
    CHECK(BugChecks == 1 && BugCheckData[3] == (ULONG_PTR)&Prcbs[0] && BugCheckData[4] == 0);

    Reset("the first tick after the debugger let the machine go");
    Steady(10);
    KiClockStopCount++;
    KiCheckClockWatchdog(&Prcbs[0], 5000);
    KiCheckClockWatchdog(&Prcbs[1], 5000);
    CHECK(BugChecks == 0 && Prcbs[1].ClockKeepAlive == 0);
    Steady(10);
    CHECK(BugChecks == 0);
    return 0;
}
'''
fixture = fixture.replace('@INTERVAL@', interval)
fixture = fixture.replace('@COUNT@', body('KiCountClockKeepAlive'))
fixture = fixture.replace('@CHECK@', body('KiCheckClockWatchdog'))
with tempfile.TemporaryDirectory(prefix='ke-clock-watchdog-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', str(path / 'test.c'),
                    '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True, timeout=10)
