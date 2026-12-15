# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     A clock interrupt that ends no full period charges nothing and leaves the service load as it was
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
clock = (root / 'ntos/ke/clockint.c').read_text()
schedule = (root / 'ntos/ke/schedule.c').read_text()


def body(source, name):
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define MAXIMUM_PROCESSORS 64
#define KI_SERVICE_LOAD_SCALE 4096
#define DISPATCH_LEVEL 2
#define CLOCK_LEVEL 13
#define DPC_NORMAL 0
#define CLOCK_QUANTUM_DECREMENT 3
#define _In_
#define _In_opt_
#define _Inout_
typedef unsigned char BOOLEAN, KIRQL;
typedef unsigned int ULONG;
typedef int LONG, *PLONG;
typedef struct _KTRAP_FRAME { int Unused; } KTRAP_FRAME, *PKTRAP_FRAME;
typedef struct _KPROCESS { ULONG KernelTime, UserTime; } KPROCESS, *PKPROCESS;
typedef struct _KAPC_STATE { PKPROCESS Process; } KAPC_STATE;
typedef struct _KTHREAD { KAPC_STATE ApcState; PKPROCESS Process; ULONG KernelTime, UserTime; LONG Quantum; } KTHREAD, *PKTHREAD;
typedef struct _KDPC_DATA { ULONG DpcQueueDepth; } KDPC_DATA;
typedef struct _KPRCB
{
    PKTHREAD CurrentThread, IdleThread;
    ULONG Number, InterruptTime, DpcTime, KernelTime, UserTime;
    BOOLEAN DpcRoutineActive, QuantumEnd;
    KDPC_DATA DpcData[2];
} KPRCB, *PKPRCB;
static const char *Scenario;
static LONG InterlockedExchangeAdd(PLONG Addend, LONG Value) { LONG Old = *Addend; *Addend += Value; return Old; }
static ULONG KeMaximumIncrement = 100000;
static BOOLEAN SmpDbgEnabled;
static KPRCB Prcb;
static KTHREAD Thread;
static KPROCESS Process;
volatile ULONG KiProcessorServiceLoad[MAXIMUM_PROCESSORS];
static PKPRCB KeGetCurrentPrcb(void) { return &Prcb; }
static BOOLEAN KiWasInUserMode(PKTRAP_FRAME TrapFrame) { (void)TrapFrame; return FALSE; }
static VOID KiChargeDpcWatchdog(PKPRCB P, ULONG Ticks) { (void)P; (void)Ticks; }
static BOOLEAN KiIsDpcInterruptRequested(PKPRCB P) { (void)P; return FALSE; }
static VOID KiSetDpcInterruptRequested(PKPRCB P) { (void)P; }
static VOID HalRequestSoftwareInterrupt(KIRQL Irql) { (void)Irql; }
static ULONG KiGetQuantumUnitCycles(void) { return 0; }
static BOOLEAN KiDecrementThreadQuantum(PKTHREAD T, LONG Amount) { T->Quantum -= Amount; return T->Quantum <= 0; }
static VOID KiChargeThreadCycleTime(PKPRCB P, PKTHREAD T) { (void)P; (void)T; }
static BOOLEAN KiIsThreadQuantumExpired(PKTHREAD T) { (void)T; return FALSE; }
static VOID KiRequestDispatchInterrupt(PKPRCB P) { (void)P; }
static VOID SmpDbgQuantumRequest(ULONG Number) { (void)Number; }

static VOID KiAccountServiceLoad(PKPRCB Prcb, BOOLEAN Service, ULONG Ticks)
{
@ACCOUNT@
}

static ULONG KiTakeElapsedTicks(LONG *Offset, ULONG Increment)
{
@TAKE@
}

static VOID KiChargeRunTime(PKPRCB Prcb, PKTRAP_FRAME TrapFrame, KIRQL Irql, ULONG Ticks)
{
@CHARGE@
}

int main(void)
{
    LONG Offset = (LONG)KeMaximumIncrement;
    ULONG Interrupt, Ticks, Total = 0;

    Scenario = "a clock four times faster than its period, every interrupt in service";
    Thread.ApcState.Process = &Process;
    Thread.Quantum = 36;
    Prcb.CurrentThread = &Thread;
    for (Interrupt = 0; Interrupt < 8; Interrupt++)
    {
        Ticks = KiTakeElapsedTicks(&Offset, KeMaximumIncrement / 4);
        Total += Ticks;
        KiChargeRunTime(&Prcb, NULL, CLOCK_LEVEL, Ticks);
        CHECK(Prcb.InterruptTime == Total);
        CHECK(KiProcessorServiceLoad[0] == (Total == 0 ? 0 : Total == 1 ? 256 : 256 - 256 / 16 + 256));
    }
    CHECK(Total == 2);
    CHECK(Thread.Quantum == 36 - 2 * CLOCK_QUANTUM_DECREMENT);
    printf("short clock interrupts: ok\n");
    return 0;
}
'''
fixture = (fixture.replace('@ACCOUNT@', body(schedule, 'KiAccountServiceLoad'))
                  .replace('@TAKE@', body(clock, 'KiTakeElapsedTicks'))
                  .replace('@CHARGE@', body(clock, 'KiChargeRunTime')))

with tempfile.TemporaryDirectory() as work:
    source = pathlib.Path(work) / 'charge.c'
    binary = pathlib.Path(work) / 'charge'
    source.write_text(fixture)
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-Wno-unused-function', str(source), '-o', str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    print(result.stdout, end='')
    raise SystemExit(result.returncode)
