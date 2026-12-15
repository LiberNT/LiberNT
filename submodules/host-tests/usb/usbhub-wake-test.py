# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A USB hub that cannot be powered up after a wake
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r"""
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define NTAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define IRP_MN_SET_POWER 2
#define EVENT_INCREMENT 1
#define KeSetEvent(e, i, w) (*(e) = 1)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define PoStartNextPowerIrp(i) ((void)(i))
#define IoAcquireCancelSpinLock(i) do { if (CancelLock++) Fail("a lock is taken twice"); *(i) = 0; } while (0)
#define IoReleaseCancelSpinLock(i) ((void)(i), CancelLock--)
enum { PowerDeviceD0 = 1 };
enum { USBHUB_FDO_FLAG_DEVICE_STARTED = 1, USBHUB_FDO_FLAG_PENDING_WAKE_IRP = 2, USBHUB_FDO_FLAG_WAKEUP_START = 4 };
typedef void *PVOID;
typedef uint8_t UCHAR, BOOLEAN, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef int KEVENT;
typedef struct { NTSTATUS Status; uintptr_t Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct _IRP { IO_STATUS_BLOCK IoStatus; } IRP, *PIRP;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef union { int SystemState, DeviceState; } POWER_STATE;
typedef void REQUEST_POWER_COMPLETE(PDEVICE_OBJECT, UCHAR, POWER_STATE, PVOID, PIO_STATUS_BLOCK);
static void Fail(const char *What) { printf("  %s\n", What); fflush(stdout); _exit(1); }
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
static LONG InterlockedIncrement(volatile LONG *p) { return ++*p; }
static LONG InterlockedDecrement(volatile LONG *p) { return --*p; }
static PVOID InterlockedExchangePointer(PVOID volatile *p, PVOID v) { PVOID o = *p; *p = v; return o; }

typedef struct {
    PDEVICE_OBJECT LowerPDO; ULONG HubFlags; PIRP PendingWakeIrp; LONG PendingRequestCount, FdoWaitWakeLock; KEVENT PendingRequestEvent;
} USBHUB_FDO_EXTENSION, *PUSBHUB_FDO_EXTENSION;
static USBHUB_FDO_EXTENSION Hub;
static IRP Wake;
static int CancelLock, Refuse, Requests, Told;
static NTSTATUS ToldStatus;
static REQUEST_POWER_COMPLETE *Callback;

static NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, REQUEST_POWER_COMPLETE *Function, PVOID Context, PIRP *Irp)
{
    if (CancelLock) Fail("a request is sent with the cancel lock held");
    if (Minor != IRP_MN_SET_POWER || State.DeviceState != PowerDeviceD0 || Context != &Hub || Irp) Fail("a wrong request");
    if (Refuse) return STATUS_INSUFFICIENT_RESOURCES;
    Requests++;
    Callback = Function;
    return STATUS_PENDING;
}
/* The requests of the ports, which wait for a wake */
static void USBH_HubCompletePortWakeIrps(PUSBHUB_FDO_EXTENSION HubExtension, NTSTATUS Status)
{
    if (!(HubExtension->HubFlags & USBHUB_FDO_FLAG_DEVICE_STARTED)) return;
    Told++;
    ToldStatus = Status;
}
"""

MAIN = r"""
static void Start(void)
{
    Hub.HubFlags = USBHUB_FDO_FLAG_DEVICE_STARTED | USBHUB_FDO_FLAG_PENDING_WAKE_IRP;
    Hub.PendingWakeIrp = &Wake;
    Hub.PendingRequestCount = 1;
}
static NTSTATUS Woken(NTSTATUS Status)
{
    Wake.IoStatus.Status = Status;
    return USBH_FdoWWIrpIoCompletion(NULL, &Wake, &Hub);
}
static void Finish(NTSTATUS Status)
{
    IO_STATUS_BLOCK IoStatus = {Status, 0};
    if (!(Hub.HubFlags & USBHUB_FDO_FLAG_WAKEUP_START)) Fail("nobody knows that the hub is being powered up");
    if (Hub.PendingRequestCount != 1) Fail("the request is not counted");
    Callback(NULL, IRP_MN_SET_POWER, (POWER_STATE){0}, &Hub, &IoStatus);
}
static void Over(int Open, int Sent, int Ports, NTSTATUS Status)
{
    if (Hub.HubFlags & USBHUB_FDO_FLAG_WAKEUP_START) Fail("the hub is being powered up for ever");
    if (Hub.HubFlags & USBHUB_FDO_FLAG_PENDING_WAKE_IRP || Hub.PendingWakeIrp) Fail("the wake request is still there");
    if (Hub.PendingRequestCount != Open) Fail("the number of open requests is wrong");
    if (!Open && !Hub.PendingRequestEvent) Fail("nobody tells that no request is open");
    if (Requests != Sent) Fail("the number of requests is wrong");
    if (Told != Ports || (Ports && ToldStatus != Status)) Fail("the ports are told something wrong");
}
static void PoweredUp(void) { if (Woken(0) != STATUS_SUCCESS) Fail("a wrong status"); Finish(STATUS_SUCCESS); Over(0, 1, 1, STATUS_SUCCESS); }
static void PowerFails(void) { Woken(0); Finish(STATUS_CANCELLED); Over(0, 1, 1, STATUS_CANCELLED); }
static void NoWake(void) { if (Woken(STATUS_CANCELLED) != STATUS_CANCELLED) Fail("a wrong status"); Over(0, 0, 1, STATUS_CANCELLED); }
static void Refused(void)
{
    Refuse = 1;
    /* The wake request itself has ended well */
    if (Woken(0) != STATUS_SUCCESS) Fail("a wrong status");
    Over(0, 0, 1, STATUS_INSUFFICIENT_RESOURCES);
}
static void RefusedOther(void) { Hub.PendingRequestCount = 2; Refuse = 1; Woken(0); Over(1, 0, 1, STATUS_INSUFFICIENT_RESOURCES); if (Hub.PendingRequestEvent) Fail("the event comes too early"); }
static void RefusedAgain(void) { Refuse = 1; Woken(0); Refuse = 0; Start(); Woken(0); Finish(STATUS_SUCCESS); Over(0, 1, 2, STATUS_SUCCESS); }
static void RefusedTaken(void) { Refuse = 1; Hub.PendingWakeIrp = NULL; if (Woken(0) != STATUS_MORE_PROCESSING_REQUIRED) Fail("a wrong status"); Over(0, 0, 1, STATUS_INSUFFICIENT_RESOURCES); }
static void RefusedStopped(void) { Refuse = 1; Hub.HubFlags &= ~USBHUB_FDO_FLAG_DEVICE_STARTED; Woken(0); Over(0, 0, 0, 0); }
static void Taken(void) { Hub.PendingWakeIrp = NULL; if (Woken(0) != STATUS_MORE_PROCESSING_REQUIRED) Fail("a wrong status"); Finish(STATUS_SUCCESS); Over(0, 1, 1, STATUS_SUCCESS); }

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
static void Case(const char *What, void (*Test)(void))
{
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        Start();
        Test();
        _exit(0);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    Case("sent, the hub is powered up", PoweredUp);
    Case("sent, the hub cannot be powered up", PowerFails);
    Case("refused", Refused);
    Case("refused, another request is open", RefusedOther);
    Case("refused, then a second wake", RefusedAgain);
    Case("refused, the wake request was taken back", RefusedTaken);
    Case("refused, the hub is stopped", RefusedStopped);
    Case("ends without a wake", NoWake);
    Case("sent, the wake request was taken back", Taken);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
"""

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/usb/usbhub/power.c').read_text(encoding='latin-1').replace('\r\n', '\n')


def function(name):
    return re.search(r'(?m)^(?:static\s+)?(?:VOID|NTSTATUS)\s+(?:NTAPI\s+)?' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


code = [PREFIX] + [function(name) for name in ('USBH_FdoPoRequestD0Completion', 'USBH_FdoWWIrpIoCompletion')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
