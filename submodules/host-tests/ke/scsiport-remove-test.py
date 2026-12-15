# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that removing a SCSI port adapter leaves no timer and no DPC behind
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define _In_
#define _In_opt_
#define _Inout_
#define IN
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) Fail("assertion"); } while (0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define DISPATCH_LEVEL 2
#define PASSIVE_LEVEL 0
#define TAG_SCSIPORT 1
#define Int32x32To64(a, b) ((int64_t)(int32_t)(a) * (int32_t)(b))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef void *PVOID;
typedef uint8_t UCHAR, BOOLEAN, *PBOOLEAN, KIRQL, UINT8;
typedef uint16_t WCHAR;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS, LONG;
typedef union { int64_t QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
typedef struct { WCHAR *Buffer; } UNICODE_STRING;
typedef int KSPIN_LOCK;
typedef struct { int Connected; } KINTERRUPT, *PKINTERRUPT;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; PVOID CurrentIrp; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _KDPC { int Queued; void (*Routine)(struct _KDPC *, PVOID, PVOID, PVOID); PVOID Context; } KDPC, *PKDPC;
typedef struct { int Armed; PKDPC Dpc; } KTIMER;
typedef struct { ULONG ScsiPortCount; } CONFIGURATION_INFORMATION, *PCONFIGURATION_INFORMATION;
typedef void *PIRP;
typedef struct _LUN { struct _LUN *ReadyLun, *CompletedAbortRequests; } SCSI_PORT_LUN_EXTENSION, *PSCSI_PORT_LUN_EXTENSION;
typedef struct _SRB { struct _SRB *CompletedRequests; } SCSI_REQUEST_BLOCK_INFO, *PSCSI_REQUEST_BLOCK_INFO;
typedef struct { PVOID RegistryMapKey; } SCSI_BUS_INFO, *PSCSI_BUS_INFO;
typedef struct _MAPPED_ADDRESS { struct _MAPPED_ADDRESS *NextMappedAddress; PVOID MappedAddress; ULONG NumberOfBytes; } MAPPED_ADDRESS;
typedef void (*PHW_TIMER)(PVOID);
typedef struct { ULONG Flags, MiniportTimerValue; PHW_TIMER HwScsiTimer; PSCSI_PORT_LUN_EXTENSION ReadyLun, CompletedAbort; PSCSI_REQUEST_BLOCK_INFO CompletedRequests; } SCSI_PORT_INTERRUPT_DATA;
typedef struct
{
    struct { PDEVICE_OBJECT DeviceObject, LowerDevice; } Common;
    PVOID PortConfig, SrbExtensionBuffer, SrbInfo, AdapterObject;
    PSCSI_BUS_INFO Buses;
    UCHAR NumberOfBuses;
    ULONG PortNumber, Flags, CommonBufferLength, InterruptCount;
    KSPIN_LOCK SpinLock;
    PKINTERRUPT Interrupt[2];
    LONG TimerCount;
    KTIMER MiniportTimer;
    KDPC MiniportTimerDpc;
    MAPPED_ADDRESS *MappedAddressList;
    SCSI_PORT_INTERRUPT_DATA InterruptData;
    UCHAR (*HwInterrupt)(PVOID);
    PHW_TIMER HwScsiTimer;
    PHYSICAL_ADDRESS PhysicalAddress;
    UNICODE_STRING InterfaceName;
    BOOLEAN DeviceStarted, Removing;
    PVOID MiniPortDeviceExtension;
} SCSI_PORT_DEVICE_EXTENSION, *PSCSI_PORT_DEVICE_EXTENSION;
typedef struct { SCSI_PORT_INTERRUPT_DATA *InterruptData; PSCSI_PORT_DEVICE_EXTENSION DeviceExtension; } SCSI_PORT_SAVE_INTERRUPT;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static PSCSI_PORT_DEVICE_EXTENSION Extension;
static PDEVICE_OBJECT Device;
static KDPC DeviceDpc;
static int Deleted, Detached, Freed, TimerCalls, InterruptAtDisconnect, RunAfterCancel, Again;
static KIRQL Irql;
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeAcquireSpinLockAtDpcLevel(KSPIN_LOCK *l) { if (Irql != DISPATCH_LEVEL || *l) Fail("spin lock"); *l = 1; }
static void KeReleaseSpinLockFromDpcLevel(KSPIN_LOCK *l) { if (!*l) Fail("spin lock"); *l = 0; }
#define KeAcquireSpinLock(l, o) (*(o) = Irql, Irql = DISPATCH_LEVEL, KeAcquireSpinLockAtDpcLevel(l))
#define KeReleaseSpinLock(l, o) (KeReleaseSpinLockFromDpcLevel(l), Irql = (o))
static BOOLEAN KeSynchronizeExecution(PKINTERRUPT i, BOOLEAN (*Routine)(PVOID), PVOID Context)
{
    if (!i || !i->Connected) Fail("a DPC uses an interrupt that is disconnected");
    return Routine(Context);
}
static BOOLEAN KeSetTimer(KTIMER *t, LARGE_INTEGER Due, PKDPC Dpc) { t->Armed = 1; t->Dpc = Dpc; return FALSE; }
static void Run(PKDPC d)
{
    if (!d->Queued) return;
    d->Queued = 0;
    if (Deleted || Freed) Fail("a DPC runs after the memory was freed");
    Irql = DISPATCH_LEVEL;
    d->Routine(d, d->Context, NULL, NULL);
    if (Extension->SpinLock) Fail("a DPC keeps the spin lock");
    Irql = PASSIVE_LEVEL;
}
static void RunAll(void) { for (int i = 0; i < 4; i++) { Run(&DeviceDpc); Run(&Extension->MiniportTimerDpc); } }
static BOOLEAN KeCancelTimer(KTIMER *t)
{
    t->Armed = 0;
    /* a DPC that another processor had already taken from its queue */
    if (RunAfterCancel && Irql == PASSIVE_LEVEL) { RunAfterCancel = 0; RunAll(); }
    return FALSE;
}
static void KeFlushQueuedDpcs(void) { if (Irql != PASSIVE_LEVEL) Fail("waits at a raised IRQL"); RunAll(); }
static void IoStopTimer(PDEVICE_OBJECT d) { }
static void IoDisconnectInterrupt(PKINTERRUPT i)
{
    if (InterruptAtDisconnect)
    {
        InterruptAtDisconnect = 0;
        Extension->InterruptData.Flags |= 0x4 | 0x10000;
        Extension->InterruptData.MiniportTimerValue = 100;
        DeviceDpc.Queued = 1;
    }
    i->Connected = 0;
}
static CONFIGURATION_INFORMATION Configuration;
#define IoGetConfigurationInformation() (&Configuration)
#define IoSetDeviceInterfaceState(n, e) STATUS_SUCCESS
#define RtlFreeUnicodeString(s) ((void)0)
#define RtlInitUnicodeString(s, b) ((s)->Buffer = (WCHAR *)(b))
#define _swprintf(...) ((void)0)
#define IoDeleteSymbolicLink(n) ((void)0)
#define ZwDeleteKey(k) ((void)0)
#define ZwClose(k) ((void)0)
#define HalFreeCommonBuffer(...) (Freed = 1)
#define MmUnmapIoSpace(a, n) (Freed = 1)
static void ExFreePoolWithTag(PVOID p, ULONG t) { Freed = 1; free(p); }
static void IoDetachDevice(PDEVICE_OBJECT d)
{
    if (Deleted || Detached || d != Extension->Common.LowerDevice) Fail("detaches from the wrong device");
    Detached = 1;
}
static void IoDeleteDevice(PDEVICE_OBJECT d) { Deleted = 1; }
static BOOLEAN SpiSaveInterruptData(PVOID c)
{
    SCSI_PORT_SAVE_INTERRUPT *s = c;
    if (!(s->DeviceExtension->InterruptData.Flags & 0x4)) return FALSE;
    *s->InterruptData = s->DeviceExtension->InterruptData;
    memset(&s->DeviceExtension->InterruptData, 0, sizeof(*s->InterruptData));
    return TRUE;
}
static void SpiGetNextRequestFromLun(PSCSI_PORT_DEVICE_EXTENSION e, PSCSI_PORT_LUN_EXTENSION l, PVOID s) { Fail("request"); }
static void SpiProcessCompletedRequest(PSCSI_PORT_DEVICE_EXTENSION e, PSCSI_REQUEST_BLOCK_INFO i, PBOOLEAN n) { Fail("request"); }
static void IoStartNextPacket(PDEVICE_OBJECT d, BOOLEAN c) { Fail("request"); }
static void ScsiPortStartIo(PDEVICE_OBJECT d, PIRP i) { Fail("request"); }
'''

MAIN = r'''
static void MiniportTimer(PVOID Context)
{
    TimerCalls++;
    if (!Again) return;
    /* what ScsiPortNotification(RequestTimerCall) leaves */
    Extension->InterruptData.Flags |= SCSI_PORT_NOTIFICATION_NEEDED | SCSI_PORT_TIMER_NEEDED;
    Extension->InterruptData.HwScsiTimer = MiniportTimer;
    Extension->InterruptData.MiniportTimerValue = 100;
}
static KINTERRUPT First = {1}, Second = {1};
static DEVICE_OBJECT Lower;
static void DeviceRoutine(PKDPC d, PVOID c, PVOID a, PVOID b) { ScsiPortDpcForIsr(d, c, a, b); }
static void Setup(void)
{
    Extension = calloc(1, sizeof(*Extension));
    Device = calloc(1, sizeof(*Device));
    Device->DeviceExtension = Extension;
    Extension->Common.DeviceObject = Device;
    Extension->Common.LowerDevice = &Lower;
    Extension->PortConfig = malloc(1);
    Extension->SrbInfo = malloc(1);
    Extension->Interrupt[0] = &First;
    Extension->Interrupt[1] = &Second;
    Extension->InterruptCount = 2;
    Extension->HwScsiTimer = MiniportTimer;
    Extension->MiniportTimerDpc.Routine = SpiMiniportTimerDpc;
    Extension->MiniportTimerDpc.Context = Device;
    DeviceDpc.Routine = DeviceRoutine;
    DeviceDpc.Context = Device;
}
static void Interrupt(void)
{
    Extension->InterruptData.Flags = SCSI_PORT_NOTIFICATION_NEEDED | SCSI_PORT_TIMER_NEEDED;
    Extension->InterruptData.HwScsiTimer = MiniportTimer;
    Extension->InterruptData.MiniportTimerValue = 100;
    DeviceDpc.Queued = 1;
}
static void Expire(void)
{
    if (!Extension->MiniportTimer.Armed) return;
    Extension->MiniportTimer.Armed = 0;
    Extension->MiniportTimer.Dpc->Queued = 1;
}
static int Remove(void)
{
    if (FdoRemoveAdapter(Extension) != STATUS_SUCCESS || !Deleted || !Detached || First.Connected || Second.Connected) return 0;
    if (Extension->MiniportTimer.Armed) Fail("the miniport timer is still set");
    if (Extension->MiniportTimerDpc.Queued || DeviceDpc.Queued) Fail("a DPC is still queued");
    return Irql == PASSIVE_LEVEL && !Extension->SpinLock;
}
static int Works(void)
{
    Again = 1;
    Interrupt(); RunAll();
    if (!Extension->MiniportTimer.Armed || TimerCalls) return 0;
    Expire(); RunAll();
    return TimerCalls == 1 && Extension->MiniportTimer.Armed;
}
static int Stops(void)
{
    Interrupt(); RunAll();
    Extension->InterruptData.Flags = SCSI_PORT_NOTIFICATION_NEEDED | SCSI_PORT_TIMER_NEEDED;
    DeviceDpc.Queued = 1; RunAll();
    return !Extension->MiniportTimer.Armed && !TimerCalls;
}
static int Idle(void) { return Remove() && !TimerCalls; }
static int Armed(void) { KeSetTimer(&Extension->MiniportTimer, (LARGE_INTEGER){0}, &Extension->MiniportTimerDpc); return Remove(); }
static int Expired(void) { KeSetTimer(&Extension->MiniportTimer, (LARGE_INTEGER){0}, &Extension->MiniportTimerDpc); Expire(); return Remove(); }
static int SetsAgain(void) { Again = 1; return Expired(); }
static int SetsAgainLate(void) { Again = RunAfterCancel = 1; return Expired(); }
static int Queued(void) { Interrupt(); return Remove(); }
static int QueuedLate(void) { RunAfterCancel = 1; Interrupt(); return Remove(); }
static int Disconnecting(void) { InterruptAtDisconnect = 1; return Remove(); }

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
    if (!Child) { Setup(); _exit(Test() ? 0 : 1); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s\n", What);
}
int main(void)
{
    Case("timer of a running adapter", Works);
    Case("timer stopped by the miniport", Stops);
    Case("remove an idle adapter", Idle);
    Case("remove while the miniport timer is set", Armed);
    Case("remove after the miniport timer expired", Expired);
    Case("remove while the miniport sets its timer again", SetsAgain);
    Case("remove while another processor sets the timer again", SetsAgainLate);
    Case("remove after an interrupt", Queued);
    Case("remove while another processor handles an interrupt", QueuedLate);
    Case("interrupt while the interrupts are disconnected", Disconnecting);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()


def read(name):
    return (options.root / 'drivers/storage/port/scsiport' / name).read_text(errors='replace').replace('\r\n', '\n')


def function(source, result, name):
    return 'static ' + result + ' ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


flags = '\n'.join(re.findall(r'(?m)^#define SCSI_PORT_\w+\s+0x\w+', read('scsiport.h'))) + '\n'
code = [PREFIX, flags, function(read('scsi.c'), 'void', 'ScsiPortDpcForIsr'), function(read('scsiport.c'), 'void', 'SpiMiniportTimerDpc'),
        function(read('fdo.c'), 'NTSTATUS', 'FdoRemoveAdapter'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-fshort-wchar', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
