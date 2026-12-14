# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     AMD64 freeze and thaw watchdog regression
# COPYRIGHT:   Copyright 2026 LiberNT contributors
import argparse
import pathlib
import re
import subprocess
import tempfile

import ke_procset_fixture

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'ntos/ke/amd64/freeze.c').read_text()

def body(name):
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]

fixture = r'''
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <string.h>
typedef unsigned long ULONG;
typedef uint64_t ULONG64, KAFFINITY;
typedef int64_t LONG64;
typedef unsigned char BOOLEAN;
typedef void *PVOID;
typedef void *PKTRAP_FRAME, *PKEXCEPTION_FRAME;
typedef long *PLONG;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
typedef struct { int ContextFrame; } PROCESSOR_STATE;
typedef struct { ULONG Number; KAFFINITY SetMember; volatile long IpiFrozen; PROCESSOR_STATE ProcessorState; } KPRCB, *PKPRCB;
typedef struct { ULONG64 Start, Now, Frequency, Epoch; BOOLEAN Valid; } KI_FREEZE_WAIT;
typedef int KCONTINUE_STATUS;
#define ContinueSuccess 1
#define VOID void
#define TRUE 1
#define FALSE 0
#define MAXIMUM_PROCESSORS 64
#define IPI_FROZEN_STATE_RUNNING 0
#define IPI_FROZEN_STATE_TARGET_FREEZE 1
#define IPI_FROZEN_STATE_SAVING 2
#define IPI_FROZEN_STATE_FROZEN 3
#define IPI_FROZEN_STATE_OWNER 4
#define IPI_FROZEN_FLAG_ACTIVE 8
#define IPI_FROZEN_STATE_THAW 16
#define IPI_FREEZE 1
#define IPI_WATCHDOG_TIMEOUT 0x1db
@DEFINES@
#define ASSERT(x) assert(x)
#define RtlZeroMemory(p,n) memset((p),0,(n))
#define KeMemoryBarrier() __sync_synchronize()
static KPRCB Cpus[3];
static PKPRCB KiProcessorBlock[3] = {&Cpus[0], &Cpus[1], &Cpus[2]}, KiFreezeOwner, KiFreezeActiveSetOwner, KdpPortOwnerPrcb;
static volatile LONG64 KiFreezeEpoch;
@PROCSET@
static ULONG KeProcessorCount = 2;
static BOOLEAN KiRelaxedTiming, KdEnteredDebugger, Failure, CrashOwner, TargetCrashOwner, LaterCrashOwner;
static unsigned Mode, Yields, ExitReason;
static LONG64 Clock;
static jmp_buf Exit;
static PKPRCB KeGetCurrentPrcb(void) { return &Cpus[0]; }
static PVOID InterlockedCompareExchangePointer(PVOID volatile *p, PVOID v, PVOID old) { return __sync_val_compare_and_swap(p,old,v); }
static PVOID InterlockedExchangePointer(PVOID volatile *p, PVOID v) { return __sync_lock_test_and_set(p,v); }
static long InterlockedCompareExchange(PLONG p, long v, long old) { return __sync_val_compare_and_swap(p,old,v); }
static long InterlockedExchange(PLONG p, long v) { return __sync_lock_test_and_set(p,v); }
static LONG64 InterlockedIncrement64(volatile LONG64 *p) { return __sync_add_and_fetch(p, 1); }
static LONG64 InterlockedCompareExchange64(volatile LONG64 *p, LONG64 v, LONG64 old) { return __sync_val_compare_and_swap(p, old, v); }
static BOOLEAN KiHasFreezeFailure(void) { return Failure; }
static void KiSetFreezeFailure(void) { Failure = TRUE; }
static BOOLEAN KiIsBugCheckEntryOwner(PKPRCB p) { return p == &Cpus[0] ? CrashOwner : p == &Cpus[1] ? TargetCrashOwner : LaterCrashOwner; }
static LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *freq) {
    LARGE_INTEGER result; freq->QuadPart = 1; result.QuadPart = Clock++;
    if (result.QuadPart == 10) {
        if (Mode == 6) Cpus[1].IpiFrozen = IPI_FROZEN_STATE_FROZEN;
        if (Mode == 7) Cpus[1].IpiFrozen = IPI_FROZEN_STATE_RUNNING;
        if (Mode == 8) KiFreezeActiveSetOwner = NULL;
        if (Mode == 9) KiFreezeOwner = NULL;
    }
    return result;
}
__attribute__((noreturn)) static void HalHaltSystem(void) { ExitReason = 2; longjmp(Exit,1); }
__attribute__((noreturn)) static void KeBugCheckEx(ULONG code, ULONG64 a, ULONG64 b, ULONG64 c, ULONG64 d) {
    assert(code == IPI_WATCHDOG_TIMEOUT && a == 1 && b - c >= 10 && d == 0);
    assert(Failure); ExitReason = 1; longjmp(Exit,1);
}
static BOOLEAN KiFreezeFailureRequiresReturn(PKPRCB Prcb);
static void YieldProcessor(void);
static KCONTINUE_STATUS KdReportProcessorChange(void) { return ContinueSuccess; }
static void MiAmd64ProcessTlbRequest(ULONG source) { (void)source; }
static BOOLEAN KiFreezeCanMwait(void) { return FALSE; }
static void KiFreezeArmMonitor(volatile long *Address) { (void)Address; assert(0); }
static void KiFreezeMwait(void) { assert(0); }
static void KiFreezeWaitForThaw(PKPRCB CurrentPrcb) { @WAIT@ }
static void KiSaveProcessorState(PKTRAP_FRAME t, PKEXCEPTION_FRAME e) { (void)t; (void)e; assert(0); }
static void KiRestoreProcessorState(PKTRAP_FRAME t, PKEXCEPTION_FRAME e) { (void)t; (void)e; assert(0); }
static BOOLEAN KiProcessorFreezeHandler(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame) { @HANDLER@ }
static void KiFreezeIfRequested(void) { @DEFERRED@ assert(0); }
static KAFFINITY Signalled;
static void KiIpiSendProcessor(ULONG number, int type) {
    assert((number == 1 || (Mode == 12 && number == 2)) && type == IPI_FREEZE && !(Signalled & (1ULL << number)));
    Signalled |= 1ULL << number;
    if (number == 1 && Mode != 10 && Mode != 12) Cpus[1].IpiFrozen = Mode == 9 ? IPI_FROZEN_STATE_FROZEN : IPI_FROZEN_STATE_SAVING;
}
static void YieldProcessor(void) {
    Yields++;
    assert(Yields < 1000);
    if (Mode == 4 && Yields == 25) Cpus[1].IpiFrozen = IPI_FROZEN_STATE_FROZEN;
    if (Mode == 5 && Yields == 3) Failure = TRUE;
    if (Mode == 11 && Yields == 2) Cpus[0].IpiFrozen = IPI_FROZEN_STATE_TARGET_FREEZE;
    if (Mode == 11 && Yields == 5) Failure = TRUE;
}
static void KiNoteFreezeEpoch(void) { @NOTE@ }
static ULONG64 KiQueryFreezeEpoch(void) { @EPOCH@ }
static BOOLEAN KiFreezeFailureRequiresReturn(PKPRCB Prcb) { @FAILURE@ }
static BOOLEAN KiFreezeWaitExpired(KI_FREEZE_WAIT *Wait) { @EXPIRED@ }
static BOOLEAN KiFreezeWaitFailed(PKPRCB Prcb, KI_FREEZE_WAIT *Wait) { @FAILED@ }
static BOOLEAN KiAcquireFreezeActiveSet(PKPRCB Prcb) { @ACQUIRE@ }
static VOID KiReleaseFreezeActiveSet(PKPRCB Prcb, BOOLEAN Acquired) { @RELEASE@ }
static void KiFreezeTargetSet(PKPRCB CurrentPrcb, KAFFINITY *Targets) { @TARGETS@ }
static void KxFreezeExecution(void) { @FREEZE@ }
static void KxThawExecution(void) { @THAW@ }
static void Reset(void) {
    memset(Cpus,0,sizeof(Cpus)); Cpus[0].SetMember=1; Cpus[1].SetMember=2; Cpus[1].Number=1;
    KiFreezeOwner=KiFreezeActiveSetOwner=NULL; KiFreezeEpoch=0; Clock=0; Yields=ExitReason=0;
    KiRelaxedTiming=KdEnteredDebugger=Failure=CrashOwner=TargetCrashOwner=LaterCrashOwner=FALSE; Mode=0;
    KeProcessorCount=2; KeActiveProcessors.Bitmap[0]=3; Signalled=0;
}
int main(void) {
    Reset();
    if (setjmp(Exit)==0) { KxFreezeExecution(); assert(!"freeze returned"); }
    assert(ExitReason==1 && KiFreezeOwner==&Cpus[0] && Cpus[1].IpiFrozen==IPI_FROZEN_STATE_SAVING);
    Reset(); CrashOwner=TRUE;
    KxFreezeExecution();
    assert(Failure && KiFreezeOwner==&Cpus[0] && Cpus[1].IpiFrozen==IPI_FROZEN_STATE_SAVING);
    Reset(); KiFreezeOwner=&Cpus[0]; Cpus[0].IpiFrozen=IPI_FROZEN_STATE_OWNER|IPI_FROZEN_FLAG_ACTIVE; Cpus[1].IpiFrozen=IPI_FROZEN_STATE_FROZEN;
    if (setjmp(Exit)==0) { KxThawExecution(); assert(!"thaw returned"); }
    assert(ExitReason==1 && KiFreezeOwner==&Cpus[0] && Cpus[1].IpiFrozen==IPI_FROZEN_STATE_THAW);
    Reset(); KiFreezeOwner=&Cpus[1];
    if (setjmp(Exit)==0) { KxFreezeExecution(); assert(!"owner wait returned"); }
    assert(ExitReason==1 && KiFreezeOwner==&Cpus[1]);
    Reset(); KiFreezeActiveSetOwner=&Cpus[1];
    if (setjmp(Exit)==0) { KxFreezeExecution(); assert(!"active-set wait returned"); }
    assert(ExitReason==1 && KiFreezeActiveSetOwner==&Cpus[1]);
    Reset(); Mode=4; KiRelaxedTiming=TRUE; KxFreezeExecution();
    assert(!Failure && Yields==25 && Cpus[1].IpiFrozen==IPI_FROZEN_STATE_FROZEN);
    Reset(); Mode=5; CrashOwner=TRUE; KxFreezeExecution();
    assert(Failure && Yields==3 && KiFreezeOwner==&Cpus[0]);
    Reset(); Mode=5;
    if (setjmp(Exit)==0) { KxFreezeExecution(); assert(!"failed freeze returned"); }
    assert(ExitReason==2 && KiFreezeOwner==&Cpus[0]);
    Reset(); Failure=CrashOwner=TRUE; Cpus[0].IpiFrozen=IPI_FROZEN_STATE_FROZEN;
    KiFreezeWaitForThaw(&Cpus[0]);
    assert(Cpus[0].IpiFrozen==IPI_FROZEN_STATE_FROZEN);
    Reset(); Failure=TRUE; Cpus[0].IpiFrozen=IPI_FROZEN_STATE_FROZEN;
    if (setjmp(Exit)==0) { KiFreezeWaitForThaw(&Cpus[0]); assert(!"failed frozen CPU returned"); }
    assert(ExitReason==2);
    Reset(); CrashOwner=TRUE; Cpus[0].IpiFrozen=IPI_FROZEN_STATE_TARGET_FREEZE;
    assert(KiProcessorFreezeHandler((void *)1, (void *)1));
    KiFreezeIfRequested();
    assert(Cpus[0].IpiFrozen==IPI_FROZEN_STATE_TARGET_FREEZE);
    Reset(); Mode=6; KxFreezeExecution();
    assert(!Failure && Cpus[1].IpiFrozen==IPI_FROZEN_STATE_FROZEN);
    Reset(); Mode=7; KiFreezeOwner=&Cpus[0]; Cpus[0].IpiFrozen=IPI_FROZEN_STATE_OWNER|IPI_FROZEN_FLAG_ACTIVE; Cpus[1].IpiFrozen=IPI_FROZEN_STATE_FROZEN;
    KxThawExecution(); assert(!Failure && KiFreezeOwner==NULL);
    Reset(); Mode=8; KiFreezeActiveSetOwner=&Cpus[1]; KiRelaxedTiming=FALSE; Cpus[1].SetMember=0; KeActiveProcessors.Bitmap[0]=1;
    KxFreezeExecution(); assert(!Failure && KiFreezeOwner==&Cpus[0]); KeActiveProcessors.Bitmap[0]=3;
    Reset(); Mode=9; KiFreezeOwner=&Cpus[1]; KxFreezeExecution(); assert(!Failure && KiFreezeOwner==&Cpus[0]);
    Reset(); Mode=10; TargetCrashOwner=TRUE;
    if (setjmp(Exit)==0) { KxFreezeExecution(); assert(!"freeze of the stop owner returned"); }
    assert(ExitReason==2 && Failure && Clock<10 && Cpus[1].IpiFrozen==IPI_FROZEN_STATE_TARGET_FREEZE);
    Reset(); Mode=11; KiFreezeOwner=&Cpus[1]; CrashOwner=TRUE;
    if (setjmp(Exit)==0) KxFreezeExecution();
    assert(ExitReason==0 && Failure && Clock<10 && KiFreezeOwner==&Cpus[1] && Cpus[0].IpiFrozen==IPI_FROZEN_STATE_TARGET_FREEZE);
    Reset(); Mode=11; KiFreezeOwner=&Cpus[1]; CrashOwner=TRUE; KiRelaxedTiming=TRUE;
    if (setjmp(Exit)==0) KxFreezeExecution();
    assert(ExitReason==0 && Failure && Yields==5 && KiFreezeOwner==&Cpus[1] && Cpus[0].IpiFrozen==IPI_FROZEN_STATE_TARGET_FREEZE);
    Reset(); Mode=12; KeProcessorCount=3; KeActiveProcessors.Bitmap[0]=7; Cpus[2].SetMember=4; Cpus[2].Number=2; LaterCrashOwner=TRUE;
    if (setjmp(Exit)==0) { KxFreezeExecution(); assert(!"freeze behind a silent target returned"); }
    assert(ExitReason==2 && Failure && Clock<10 && Cpus[1].IpiFrozen==IPI_FROZEN_STATE_TARGET_FREEZE && Cpus[2].IpiFrozen==IPI_FROZEN_STATE_TARGET_FREEZE);
    return 0;
}
'''
fixture = fixture.replace('@PROCSET@', ke_procset_fixture.SHIM)
fixture = fixture.replace('@DEFINES@', '\n'.join(re.findall(r'^#define KI_FREEZE_WAIT_SECONDS .*$', source, re.M)))
deferred = body('KiFreezeIfRequested').split('    Enable = KeDisableInterrupts();')[0].replace('    BOOLEAN Enable;\n', '')
fixture = fixture.replace('@DEFERRED@', deferred)
for marker, name in [('HANDLER','KiProcessorFreezeHandler'), ('WAIT','KiFreezeWaitForThaw'), ('NOTE','KiNoteFreezeEpoch'), ('EPOCH','KiQueryFreezeEpoch'), ('FAILURE','KiFreezeFailureRequiresReturn'), ('EXPIRED','KiFreezeWaitExpired'), ('FAILED','KiFreezeWaitFailed'), ('ACQUIRE','KiAcquireFreezeActiveSet'), ('RELEASE','KiReleaseFreezeActiveSet'), ('TARGETS','KiFreezeTargetSet'), ('FREEZE','KxFreezeExecution'), ('THAW','KxThawExecution')]:
    fixture = fixture.replace('@' + marker + '@', body(name))
with tempfile.TemporaryDirectory(prefix='ke-freeze-timeout-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True, timeout=10)
