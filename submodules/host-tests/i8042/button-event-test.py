# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a request for a power button event is completed once, whoever completes it
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# A request that is completed belongs to nobody here any more: its page cannot be touched
PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define TRACE_(...) ((void)0)
#define WARN_(...) ((void)0)
#define ERR_(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define __analysis_assume(x) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define IO_NO_INCREMENT 0
#define IOCTL_GET_SYS_BUTTON_CAPS 1
#define IOCTL_GET_SYS_BUTTON_EVENT 2
#define SYS_BUTTON_POWER 1
#define SYS_BUTTON_SLEEP 2
typedef void *PVOID;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS, LONG, *PLONG;
typedef struct { struct { struct { ULONG IoControlCode, OutputBufferLength; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { PVOID SystemBuffer; } AssociatedIrp; struct { NTSTATUS Status; uintptr_t Information; } IoStatus; IO_STACK_LOCATION Stack; int Pending; ULONG Buffer; } IRP, *PIRP;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { USHORT_ Length, MaximumLength; } UNICODE_STRING;
typedef struct { struct { PVOID Pdo; } Common; ULONG NewCaps, ReportedCaps, LastPowerKey; PIRP PowerIrp; UNICODE_STRING PowerInterfaceName; } I8042_KEYBOARD_EXTENSION, *PI8042_KEYBOARD_EXTENSION;
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoMarkIrpPending(i) ((i)->Pending = 1)
#define IoRegisterDeviceInterface(...) STATUS_SUCCESS
#define IoSetDeviceInterfaceState(...) STATUS_SUCCESS
#define ForwardIrpAndForget(d, i) STATUS_UNSUCCESSFUL
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static struct { PIRP Irp; int Done, Pending; NTSTATUS Status; uintptr_t Information; ULONG Event; } Log[2];
static PIRP NewIrp(int n)
{
    PIRP i = mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    i->AssociatedIrp.SystemBuffer = &i->Buffer;
    i->Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_GET_SYS_BUTTON_EVENT;
    i->Stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(ULONG);
    return Log[n].Irp = i;
}
static void IoCompleteRequest(PIRP i, int Boost)
{
    int n = i == Log[1].Irp;
    if (Log[n].Done++) Fail("the request is completed twice");
    Log[n].Pending = i->Pending; Log[n].Status = i->IoStatus.Status; Log[n].Information = i->IoStatus.Information; Log[n].Event = i->Buffer;
    mprotect(i, getpagesize(), PROT_NONE);
}
/* The work item runs on another processor after the interlocked operation RunAt */
static int Step, RunAt = -1, Press;
static void Others(void);
#define InterlockedExchangePointer(p, v) __sync_lock_test_and_set((PVOID *)(p), (PVOID)(v))
static PVOID InterlockedCompareExchangePointer(PVOID p, PVOID v, PVOID c) { PVOID r = __sync_val_compare_and_swap((PVOID *)p, c, v); Others(); return r; }
static LONG InterlockedExchange(PLONG p, LONG v) { LONG r = __sync_lock_test_and_set(p, v); Others(); return r; }
static LONG InterlockedCompareExchange(PLONG p, LONG v, LONG c) { LONG r = __sync_val_compare_and_swap(p, c, v); Others(); return r; }
static int GUID_DEVICE_SYS_BUTTON;
'''.replace('USHORT_', 'uint16_t')

MAIN = r'''
static I8042_KEYBOARD_EXTENSION Extension;
static DEVICE_OBJECT Device = {&Extension};
static void Others(void)
{
    if (RunAt < 0 || Step++ != RunAt) return;
    RunAt = -1;
    if (Press) Extension.LastPowerKey = Press;
    i8042PowerWorkItem(&Device, &Extension);
}
/* What the driver returns has to match what was done to the request */
static NTSTATUS Ask(int n)
{
    NTSTATUS s = i8042KbdDeviceControl(&Device, NewIrp(n));
    if (s != STATUS_PENDING && !Log[n].Done) Fail("the request is neither pending nor completed");
    if (Log[n].Done && Log[n].Pending != (s == STATUS_PENDING)) Fail("the request is completed before it is marked pending");
    if (!Log[n].Done && (!Log[n].Irp->Pending || Extension.PowerIrp != Log[n].Irp)) Fail("the request is lost");
    return s;
}
static void PressNow(ULONG Key) { Extension.LastPowerKey = Key; i8042PowerWorkItem(&Device, &Extension); }
static int Got(int n, ULONG Key) { return Log[n].Done == 1 && Log[n].Status == STATUS_SUCCESS && Log[n].Information == 4 && Log[n].Event == Key; }
static int KeyAfter(void) { Ask(0); if (Log[0].Done) return 0; PressNow(SYS_BUTTON_POWER); return Got(0, SYS_BUTTON_POWER) && !Extension.PowerIrp; }
static int KeyBefore(void) { Extension.LastPowerKey = SYS_BUTTON_SLEEP; Ask(0); return Got(0, SYS_BUTTON_SLEEP) && !Extension.PowerIrp && !Extension.LastPowerKey; }
static int Second(void)
{
    Ask(0); Ask(1);
    if (Log[0].Done || Log[1].Done != 1 || Log[1].Status != STATUS_INVALID_PARAMETER) return 0;
    PressNow(SYS_BUTTON_POWER);
    return Got(0, SYS_BUTTON_POWER);
}
static int TwoInTurn(void) { return KeyAfter() && (Ask(1), !Log[1].Done) && (PressNow(SYS_BUTTON_SLEEP), Got(1, SYS_BUTTON_SLEEP)); }
static int Meanwhile(int At, ULONG Key) { RunAt = At; Press = Key; Ask(0); return RunAt == -1 && Got(0, SYS_BUTTON_POWER) && !Extension.PowerIrp && !Extension.LastPowerKey; }
static int PressAtOnce(void) { return Meanwhile(0, SYS_BUTTON_POWER); }
static int PressLater(void) { return Meanwhile(1, SYS_BUTTON_POWER); }
static int WorkAtOnce(void) { Extension.LastPowerKey = SYS_BUTTON_POWER; return Meanwhile(0, 0); }
static int WorkLater(void) { Extension.LastPowerKey = SYS_BUTTON_POWER; return Meanwhile(1, 0); }
static int CapsChange(void)
{
    Extension.NewCaps = SYS_BUTTON_POWER;
    RunAt = 0; Ask(0);
    return Log[0].Done == 1 && Log[0].Status == STATUS_UNSUCCESSFUL && !Extension.PowerIrp;
}

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) _exit(Test() ? 0 : 1);
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) || WEXITSTATUS(Result) > 1 ? " (uses the request after it was completed)" : "");
}
int main(void)
{
    Case("key after the request", KeyAfter);
    Case("key before the request", KeyBefore);
    Case("two requests, one after the other", TwoInTurn);
    Case("second request while one waits", Second);
    Case("key as soon as the request waits", PressAtOnce);
    Case("key right after the last key was looked up", PressLater);
    Case("key before the request, work item as soon as it waits", WorkAtOnce);
    Case("key before the request, work item once the key was looked up", WorkLater);
    Case("new button as soon as the request waits", CapsChange);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

source = (options.root / 'drivers/input/i8042prt/keyboard.c').read_text(errors='replace').replace('\r\n', '\n')


def function(result, name):
    return 'static ' + result + ' ' + re.search(r'(?m)^(?:NTSTATUS NTAPI\n|static VOID NTAPI\n)(' + name + r'\([^;{]*?\)\s*\{.*?^\}\n)', source, re.S).group(1)


code = [PREFIX, function('void', 'i8042PowerWorkItem'), function('NTSTATUS', 'i8042KbdDeviceControl'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
