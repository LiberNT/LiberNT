# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The precise times are measured from the counter the clock tick moved the time to, however late the tick writes them
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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


def function(result, name):
    match = re.search(r'^' + name + r'\(.*?^}\n', source, re.M | re.S)
    return 'static ' + result + ' ' + match.group(0)


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define MAXULONG 0xFFFFFFFFU
#define CLOCK_LEVEL 13
#define IPI_LEVEL 14
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define KeMemoryBarrier()
#define InterlockedIncrement(p) (++*(p))
#define InterlockedIncrement64(p) (++*(p))
#define KxAcquireSpinLock(l) ((void)(l))
#define KxReleaseSpinLock(l) ((void)(l))
#define KeLowerIrql(i) ((void)(i))
#define KfRaiseIrql(i) (i)
#define KeGetCurrentIrql() CLOCK_LEVEL
#define KeGetCurrentPrcb() KiClockOwnerPrcb
#define KiPublishSharedTime(o, v) ((void)(v))
#define FIELD_OFFSET(t, f) 0
typedef unsigned char BOOLEAN, KIRQL, UCHAR;
typedef int LONG;
typedef unsigned int ULONG;
typedef long long LONGLONG, *PLONGLONG, LONG64;
typedef unsigned long long ULONGLONG, *PULONGLONG, ULONG64, *PULONG64;
typedef ULONG KSPIN_LOCK;
typedef union _LARGE_INTEGER { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER, KSYSTEM_TIME;
typedef struct _KPRCB { ULONG Number; } KPRCB, *PKPRCB;
typedef struct _KUSER_SHARED_DATA {
    ULONGLONG TimeUpdateLock, BaselineSystemTimeQpc, BaselineInterruptTimeQpc, QpcSystemTimeIncrement, QpcInterruptTimeIncrement;
    UCHAR QpcSystemTimeIncrementShift, QpcInterruptTimeIncrementShift;
    KSYSTEM_TIME SystemTime, InterruptTime;
    ULONG TickCountLowDeprecated;
} KUSER_SHARED_DATA, *PKUSER_SHARED_DATA;

static const char *Scenario;
static KUSER_SHARED_DATA SharedData;
static PKUSER_SHARED_DATA MmWriteableSharedUserData = &SharedData;
static KPRCB Owner;
static PKPRCB KiClockOwnerPrcb = &Owner;
static KSPIN_LOCK KiSystemTimeLock;
static KSYSTEM_TIME KiInterruptTimeValue, KiSystemTimeValue, KeTickCount;
static ULONG KeMaximumIncrement = 0, KeTimeIncrement = 10000;
static BOOLEAN KiInterruptTimeFrozen;
static ULONGLONG KiInterruptTimeBias;
static LONG KiTickOffset, KiTickSnapshotSequence;
static ULONGLONG KiTickSnapshotTime, KiTickSnapshotRemainder;
static LONGLONG KiTickSnapshotCounter, KiTickSnapshotStopped, KiTickSnapshotOwed;
static ULONG KiTickSnapshotIncrement, KiTickPhase;
static LONGLONG KiQpcScaleFrequency = 10000000;
static ULONGLONG KiQpcSystemTimeIncrement = 1;
static UCHAR KiQpcSystemTimeIncrementShift;
static LARGE_INTEGER KdTimerDifference;
static ULONGLONG KiClockCatchUpCounter, KiClockCatchUpRemainder;
static LONGLONG KiClockCatchUpStopped, KiClockCatchUpOwed;

/* Each read of the counter takes ReadCost, in counter units of a hundred nanoseconds */
static LONGLONG CounterNow, ReadCost;
static LARGE_INTEGER KeQueryPerformanceCounter(PLARGE_INTEGER Frequency) {
    LARGE_INTEGER Value;

    Value.QuadPart = CounterNow;
    CounterNow += ReadCost;
    if (Frequency != NULL) Frequency->QuadPart = 10000000;
    return Value;
}
#define KiQueryClockTickBaseline KiQueryClockCatchUpBaseline
#define KiQueryClockStoppedTicks() (KdTimerDifference.QuadPart)
static ULONGLONG KiGetInterruptTime(void) { return (ULONGLONG)KiInterruptTimeValue.QuadPart; }
static ULONGLONG KiGetSystemTime(void) { return (ULONGLONG)KiSystemTimeValue.QuadPart; }
static void KiWriteSystemTime(KSYSTEM_TIME *Where, LARGE_INTEGER Value) { *Where = Value; }
static LARGE_INTEGER KiReadSystemTime(KSYSTEM_TIME *Where) { return *Where; }
static ULONGLONG KiAdjustedIncrement(ULONG Increment) { return Increment; }
static void KiComputeQpcScale(LONGLONG Frequency) { (void)Frequency; }
static ULONG KiTakeElapsedTicks(LONG *Offset, ULONG Increment) { (void)Offset; (void)Increment; return 0; }

@FUNCTIONS@

static void Tick(LONGLONG At, LONGLONG Cost)
{
    CounterNow = At;
    ReadCost = Cost;
@TICK@
    ReadCost = 0;
}

static ULONGLONG InterruptAt(LONGLONG At)
{
    CounterNow = At;
    return KiQueryInterruptTimePrecise(NULL, FALSE);
}

static LONGLONG SystemAt(LONGLONG At)
{
    LARGE_INTEGER Time;

    CounterNow = At;
    KeQuerySystemTimePrecise(&Time);
    return Time.QuadPart;
}

static LONGLONG UserSystemAt(LONGLONG At)
{
    return SharedData.SystemTime.QuadPart + At - (LONGLONG)SharedData.BaselineSystemTimeQpc;
}

static LONGLONG UserInterruptAt(LONGLONG At)
{
    return SharedData.InterruptTime.QuadPart + At - (LONGLONG)SharedData.BaselineInterruptTimeQpc;
}

int main(void)
{
    ULONGLONG Interrupt;
    LONGLONG System, UserSystem, UserInterrupt;

    Scenario = "a tick that takes longer to write the time than the one before it";
    Tick(1000000, 5);
    Tick(1010000, 5);
    Interrupt = InterruptAt(1019990);
    System = SystemAt(1019990);
    UserSystem = UserSystemAt(1019990);
    UserInterrupt = UserInterruptAt(1019990);
    Tick(1020000, 25);
    CHECK(InterruptAt(1020100) == Interrupt + 110);
    CHECK(SystemAt(1020100) == System + 110);
    CHECK(UserSystemAt(1020100) == UserSystem + 110);
    CHECK(UserInterruptAt(1020100) == UserInterrupt + 110);

    Scenario = "a tick that takes less time than the one before it";
    Interrupt = InterruptAt(1029990);
    System = SystemAt(1029990);
    UserSystem = UserSystemAt(1029990);
    Tick(1030000, 1);
    CHECK(InterruptAt(1030050) == Interrupt + 60);
    CHECK(SystemAt(1030050) == System + 60);
    CHECK(UserSystemAt(1030050) == UserSystem + 60);

    printf("clock tick baseline: ok\n");
    return 0;
}
'''
tick = re.search(r'^KeUpdateSystemTime\(.*?^    if \(ClockOwner\)\n(.*?)\n\n    InterruptTime = (.*?);\n', source, re.M | re.S)
counter = '    LARGE_INTEGER Counter;\n' if 'LARGE_INTEGER Counter;' in tick.group(0) else ''
step = ('    ULONG Increment = KeTimeIncrement;\n    BOOLEAN ClockOwner = TRUE;\n' + counter +
        '    ' + tick.group(1).strip() + '\n    (void)' + tick.group(2) + ';')
functions = '\n'.join([
    function('ULONGLONG', 'KiCounterOffsetInPeriod'),
    function('VOID', 'KiQueryClockCatchUpBaseline'),
    function('VOID', 'KiWriteInterruptTime'),
    function('VOID', 'KiPublishSystemTimeWithBaseline'),
    function('VOID', 'KeQuerySystemTimePrecise'),
    function('ULONGLONG', 'KiQueryInterruptTimePrecise'),
    function('ULONGLONG', 'KiUpdateSharedTime'),
    function('ULONG', 'KiClockCatchUp')]).replace('(volatile LONG64 *)&Shared->TimeUpdateLock', '&Shared->TimeUpdateLock')
fixture = fixture.replace('@FUNCTIONS@', functions).replace('@TICK@', step)
with tempfile.TemporaryDirectory(prefix='ke-clock-baseline-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-but-set-variable',
                    '-Wno-unused-variable', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True, timeout=10)
