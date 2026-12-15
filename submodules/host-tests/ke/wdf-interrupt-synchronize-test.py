# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check WdfInterruptSynchronize on an interrupt that is not connected
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <cstdio>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>
#define __in
#define NTAPI
#define FX_CORE_KERNEL_MODE 1
#define FX_CORE_MODE FX_CORE_KERNEL_MODE
#define TRACE_LEVEL_WARNING 3
#define TRACINGPNP 0
#define ASSERT(x) ((void)0)
#define PASSIVE_LEVEL 0
#define DoTraceLevelMessage(...) ((void)0)
typedef unsigned char BOOLEAN;
typedef void *PVOID, *WDFCONTEXT, *WDFINTERRUPT;
typedef BOOLEAN (*PFN_WDF_INTERRUPT_SYNCHRONIZE)(WDFINTERRUPT, WDFCONTEXT);
typedef BOOLEAN (*MdInterruptSynchronizeRoutine)(PVOID);
struct _KINTERRUPT { int Irql; };

namespace Mx { static int MxGetCurrentIrql() { return PASSIVE_LEVEL; } }

static int Locks, Synchronized;
static BOOLEAN _SynchronizeExecution(struct _KINTERRUPT *Interrupt, MdInterruptSynchronizeRoutine Routine, PVOID Context)
{
    volatile int Irql = Interrupt->Irql;
    (void)Irql;
    Synchronized++;
    return Routine(Context);
}

class FxInterrupt;
struct FxInterruptSyncParameters { FxInterrupt *Interrupt; PFN_WDF_INTERRUPT_SYNCHRONIZE Callback; WDFCONTEXT Context; };

class FxInterrupt
{
public:
    BOOLEAN m_PassiveHandling;
    struct _KINTERRUPT *m_Interrupt;
    struct _KINTERRUPT *GetInterruptPtr() { return m_Interrupt; }
    PVOID GetDriverGlobals() { return NULL; }
    WDFINTERRUPT GetHandle() { return (WDFINTERRUPT)this; }
    void AcquireLock() { Locks++; }
    void ReleaseLock() { Locks--; }
    static BOOLEAN _InterruptSynchronizeThunk(PVOID SyncContext);
    BOOLEAN Synchronize(PFN_WDF_INTERRUPT_SYNCHRONIZE Callback, WDFCONTEXT Context);
};
'''

MAIN = r'''
static int Checks, Failures;
static void Check(bool Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

static int Calls, LockedCalls;
static BOOLEAN Callback(WDFINTERRUPT Interrupt, WDFCONTEXT Context)
{
    Calls++;
    if (Locks)
        LockedCalls++;
    return 7;
}

static int Child(bool Passive)
{
    FxInterrupt Interrupt = {};

    Calls = LockedCalls = 0;
    Interrupt.m_PassiveHandling = Passive;
    if (Interrupt.Synchronize(Callback, NULL) != 7 || Calls != 1)
        return 2;
    if (Passive && LockedCalls != 1)
        return 3;
    return 0;
}

static void Run(bool Passive, const char *What)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child(Passive));
    waitpid(Pid, &Status, 0);
    Check(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, What);
}

int main()
{
    struct _KINTERRUPT Connected = { 5 };
    FxInterrupt Interrupt = {};

    Interrupt.m_Interrupt = &Connected;
    Check(Interrupt.Synchronize(Callback, NULL) == 7 && Synchronized == 1, "a connected interrupt was not synchronized by the kernel");
    Run(false, "synchronizing an interrupt that is not connected used a null interrupt object");
    Run(true, "synchronizing a passive interrupt that is not connected did not run the callback under its lock");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_]\w*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'sdk/lib/drivers/wdf/shared/irphandlers/pnp/interruptobject.cpp').read_text(errors='replace').replace('\r\n', '\n')
code = PREFIX + function(source, 'FxInterrupt::_InterruptSynchronizeThunk') + function(source, 'FxInterrupt::Synchronize') + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.cpp', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-x', 'c++', '-std=gnu++17', '-w', '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
