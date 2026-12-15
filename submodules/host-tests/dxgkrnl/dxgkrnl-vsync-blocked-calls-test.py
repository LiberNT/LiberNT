#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A wait for a vertical blank that begins while miniport calls are blocked gets its vsync interrupt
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
args = parser.parse_args()
dxgkrnl = pathlib.Path(args.root) / 'drivers/directx/dxgkrnl'
adapter = (dxgkrnl / 'adapter.c').read_text()


def extract(name, required=True):
    match = re.search(r'(?ms)^(?:static )?[A-Z]+\n' + name + r'\([^;{]*?\)\n\{\n.*?^\}\n', adapter)
    if match is None and not required:
        return ''
    if match is None:
        sys.exit('FAIL %s not found in adapter.c' % name)
    return match.group(0) + '\n'


core = re.sub(r'#include <ntddk.h>\n', '', (dxgkrnl / 'vsync_power_core.h').read_text())

fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char BOOLEAN;
typedef int LONG, NTSTATUS, KMUTEX;
typedef unsigned int ULONG;
typedef unsigned long long ULONGLONG;
typedef void *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define FORCEINLINE static inline
#define ASSERT(e) assert(e)
#define PAGED_CODE() ((void)0)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_DELETE_PENDING (-1)
#define KeMemoryBarrier() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define PsGetCurrentThread() ((PVOID)&Thread)
#define STATUS_NOT_SUPPORTED (-2)
#define STATUS_INVALID_PARAMETER (-3)
#define DXGKRNL_TRACE(...) ((void)0)
#define DXGKRNL_ERR(...) ((void)0)
#define KeWaitForSingleObject(m, a, b, c, d) (assert(*(m) == 0), *(m) = 1)
#define KeReleaseMutex(m, w) (assert(*(m) == 1), *(m) = 0)
#define KeReadStateMutex(m) (1 - *(m))

static int Thread;
static LONG InterlockedIncrement(volatile LONG *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static LONG InterlockedExchange(volatile LONG *p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c)
{
    __atomic_compare_exchange_n(p, &c, v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return c;
}
''' + core + r'''
typedef enum { DXGK_VSYNC_ENABLE, DXGK_VSYNC_DISABLE_KEEP_PHASE } DXGK_CRTC_VSYNC_STATE;
typedef struct
{
    PVOID MiniportContext, KmdExclusiveOwnerThread;
    KMUTEX VsyncControlMutex, KmdExclusiveMutex;
    DXGK_VSYNC_POWER_CORE VsyncPower;
    volatile LONG VsyncInterruptEnabled, VsyncEnableDeferred, VsyncEnableBlocked, KmdCallsBlocked;
    struct { ULONG VSyncPowerSaveAware; } SchedulingCaps;
    BOOLEAN TimerActive, TimerParked, VsyncOn, BlockAgain;
    int Enables;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;

static int Failures, Checks;
#define CHECK(c, ...) do { ++Checks; if (!(c)) { ++Failures; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static NTSTATUS DxgkpCallVsyncControl(PDXGKRNL_ADAPTER Adapter, DXGK_CRTC_VSYNC_STATE State)
{
    if (Adapter->KmdCallsBlocked)
    {
        if (State == DXGK_VSYNC_ENABLE)
            CHECK(Adapter->VsyncEnableBlocked, "a refused request is not recorded before the call");
        return STATUS_DELETE_PENDING;
    }
    Adapter->VsyncOn = State == DXGK_VSYNC_ENABLE;
    Adapter->Enables += Adapter->VsyncOn;
    return STATUS_SUCCESS;
}
static BOOLEAN DxgkpParkPresentTimer(PDXGKRNL_ADAPTER Adapter)
{
    if (!Adapter->TimerActive || Adapter->TimerParked)
        return FALSE;
    Adapter->TimerParked = TRUE;
    return TRUE;
}
static BOOLEAN DxgkpResumePresentTimer(PDXGKRNL_ADAPTER Adapter)
{
    BOOLEAN Parked = Adapter->TimerParked;

    Adapter->TimerParked = FALSE;
    return Parked;
}
/* Runs between the reopening of the calls and the repeated request */
static void DxgkVidMmKickDeferredDestroyBatches(PDXGKRNL_ADAPTER Adapter)
{
    if (!Adapter->BlockAgain)
        return;
    Adapter->BlockAgain = FALSE;
    InterlockedExchange(&Adapter->KmdCallsBlocked, 1);
}
''' + extract('DxgkpEnableVsyncLocked', False) + extract('DxgkpSetVsyncInterruptState') + extract('DxgkVsyncPowerDemand') + extract('DxgkVsyncPowerIdle') + extract('DxgkRearmVsyncInterrupt') + extract('DxgkEndKmdExclusive') + r'''
static void Block(PDXGKRNL_ADAPTER Adapter)
{
    KeWaitForSingleObject(&Adapter->KmdExclusiveMutex, Executive, KernelMode, FALSE, NULL);
    InterlockedExchange(&Adapter->KmdCallsBlocked, 1);
    Adapter->KmdExclusiveOwnerThread = PsGetCurrentThread();
}

static void GoIdle(PDXGKRNL_ADAPTER Adapter)
{
    int Pulse;

    for (Pulse = 0; Pulse < DXGK_VSYNC_POWER_IDLE_PULSES; ++Pulse)
    {
        if (DxgkVsyncPowerCorePulse(&Adapter->VsyncPower, TRUE, TRUE))
            DxgkVsyncPowerIdle(Adapter);
    }
}

static void Start(PDXGKRNL_ADAPTER Adapter)
{
    memset(Adapter, 0, sizeof(*Adapter));
    Adapter->MiniportContext = Adapter;
    Adapter->SchedulingCaps.VSyncPowerSaveAware = 1;
    CHECK(DxgkpSetVsyncInterruptState(Adapter, DXGK_VSYNC_ENABLE) == STATUS_SUCCESS, "the start did not enable vsync");
    CHECK(Adapter->VsyncOn, "vsync is off after the start");
}

int main(void)
{
    DXGKRNL_ADAPTER Adapter;

    Start(&Adapter);
    GoIdle(&Adapter);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncPower.Saved, "an idle display kept its vsync");
    DxgkVsyncPowerDemand(&Adapter);
    CHECK(Adapter.VsyncOn && !Adapter.VsyncPower.Saved, "a wait did not turn vsync back on");

    GoIdle(&Adapter);
    CHECK(!Adapter.VsyncOn, "vsync stayed on");
    Block(&Adapter);
    DxgkVsyncPowerDemand(&Adapter);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncPower.Saved, "the miniport was called while its calls were blocked");
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.KmdCallsBlocked == 0 && Adapter.KmdExclusiveMutex == 0, "the calls are still blocked");
    CHECK(Adapter.VsyncOn, "the wait that began while calls were blocked never gets a vsync");
    CHECK(!Adapter.VsyncPower.Saved, "vsync still counts as saved");
    GoIdle(&Adapter);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncPower.Saved, "the display cannot go idle again");

    Block(&Adapter);
    DxgkVsyncPowerDemand(&Adapter);
    DxgkEndKmdExclusive(&Adapter, FALSE);
    CHECK(Adapter.KmdCallsBlocked != 0 && !Adapter.VsyncOn && Adapter.VsyncPower.Saved, "the miniport was called with its calls still blocked");
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.VsyncOn && !Adapter.VsyncPower.Saved, "the refused request was forgotten when the calls stayed blocked");

    GoIdle(&Adapter);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncPower.Saved, "the display did not go idle");
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncPower.Saved, "vsync came on for an idle display that nobody waits for");

    Start(&Adapter);
    Adapter.VsyncOn = FALSE;
    Adapter.VsyncInterruptEnabled = 0;
    Adapter.VsyncEnableDeferred = 1;
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncEnableDeferred, "the deferred enable ran without a request");
    Block(&Adapter);
    DxgkVsyncPowerDemand(&Adapter);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncEnableDeferred, "the deferred enable ran while calls were blocked");
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.VsyncOn && !Adapter.VsyncEnableDeferred, "the deferred enable was not repeated");

    Start(&Adapter);
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.VsyncOn && !Adapter.VsyncPower.Saved, "a running vsync was turned off");
    CHECK(Adapter.VsyncControlMutex == 0, "the vsync mutex is still held");

    Adapter.VsyncOn = FALSE;
    Adapter.Enables = 0;
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.Enables == 0, "vsync was turned on again without a request");
    Block(&Adapter);
    CHECK(DxgkRearmVsyncInterrupt(&Adapter) == STATUS_DELETE_PENDING, "the rearm after link training was not refused");
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.VsyncOn && Adapter.Enables == 1, "the refused rearm of an enabled vsync was not repeated once");
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.Enables == 1, "the rearm was repeated twice");

    Adapter.VsyncOn = FALSE;
    Block(&Adapter);
    DxgkRearmVsyncInterrupt(&Adapter);
    Adapter.BlockAgain = TRUE;
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(!Adapter.VsyncOn, "the rearm ran while another owner blocked the calls");
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.VsyncOn && Adapter.Enables == 2, "the rearm was forgotten when another owner blocked the calls");

    GoIdle(&Adapter);
    Block(&Adapter);
    DxgkVsyncPowerDemand(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.VsyncOn && Adapter.Enables == 3, "a wait on a saved vsync did not turn it on once");

    Start(&Adapter);
    Adapter.VsyncOn = FALSE;
    Adapter.VsyncInterruptEnabled = 0;
    Adapter.VsyncEnableDeferred = 1;
    Block(&Adapter);
    DxgkVsyncPowerDemand(&Adapter);
    Adapter.BlockAgain = TRUE;
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(!Adapter.VsyncOn && Adapter.VsyncEnableDeferred, "the deferred enable ran while another owner blocked the calls");
    Block(&Adapter);
    DxgkEndKmdExclusive(&Adapter, TRUE);
    CHECK(Adapter.VsyncOn && !Adapter.VsyncEnableDeferred, "the deferred enable was forgotten when another owner blocked the calls");
    CHECK(Adapter.VsyncControlMutex == 0, "the vsync mutex is still held");

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-o', str(path / 'test'),
                    str(path / 'test.c')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
