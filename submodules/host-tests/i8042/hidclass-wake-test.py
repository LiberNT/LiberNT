# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Wake requests of the HID class driver that the power manager refuses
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
#define IRP_MN_WAIT_WAKE 0
#define IO_NO_INCREMENT 0
#define KeSetEvent(e, i, w) (*(e) = 1)
#define KeClearEvent(e) (*(e) = 0)
enum { PowerSystemWorking = 1, PowerSystemSleeping3 = 4, PowerDeviceUnspecified = 0, PowerDeviceD2 = 3, Executive = 0, KernelMode = 0 };
typedef void *PVOID;
typedef uint8_t UCHAR, BOOLEAN, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef int KEVENT, KSPIN_LOCK, SYSTEM_POWER_STATE;
typedef struct { NTSTATUS Status; uintptr_t Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct _IRP { IO_STATUS_BLOCK IoStatus; PVOID CancelRoutine; } IRP, *PIRP;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef union { int SystemState, DeviceState; } POWER_STATE;
typedef void REQUEST_POWER_COMPLETE(PDEVICE_OBJECT, UCHAR, POWER_STATE, PVOID, PIO_STATUS_BLOCK);
static void Fail(const char *What) { printf("  %s\n", What); fflush(stdout); _exit(1); }
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { LONG o = *p; if (o == c) *p = v; return o; }

/* The power manager: one request at a time, which is gone once it is completed */
static IRP Wake;
static PIRP Pending;
static REQUEST_POWER_COMPLETE *Callback;
static PVOID CallbackContext;
static int Refuse, Requests;
static void (*Meanwhile)(void);
static NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, REQUEST_POWER_COMPLETE *Function, PVOID Context, PIRP *Irp)
{
    if (Pending) Fail("a second request is sent");
    if (Meanwhile) Meanwhile();
    if (Refuse) return STATUS_INSUFFICIENT_RESOURCES;
    Requests++;
    Callback = Function;
    CallbackContext = Context;
    *Irp = Pending = &Wake;
    return STATUS_PENDING;
}
static void Finish(NTSTATUS Status)
{
    IO_STATUS_BLOCK IoStatus = {Status, 0};
    if (!Pending) Fail("nothing was requested");
    Pending = NULL;
    Callback(NULL, IRP_MN_WAIT_WAKE, (POWER_STATE){0}, CallbackContext, &IoStatus);
}
static BOOLEAN IoCancelIrp(PIRP Irp)
{
    if (!Irp || Irp != Pending) Fail("a request is cancelled that does not exist");
    Finish(STATUS_CANCELLED);
    return TRUE;
}
static NTSTATUS KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    if (!*Event) Fail("it waits for ever");
    return STATUS_SUCCESS;
}
"""

DRIVER = r"""
enum { HIDCLASS_WAKE_IDLE, HIDCLASS_WAKE_ARMED, HIDCLASS_WAKE_CANCELLING };
#define KeAcquireSpinLock(l, i) do { if ((*(l))++) Fail("a lock is taken twice"); *(i) = 0; } while (0)
#define KeReleaseSpinLock(l, i) ((void)(i), (*(l))--)
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[2]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;
typedef struct {
    struct { struct { PDEVICE_OBJECT PhysicalDeviceObject; } HidDeviceExtension; } Common; struct { SYSTEM_POWER_STATE SystemWake; } Capabilities;
    KSPIN_LOCK WakeLock; volatile LONG WakeState; PIRP WakeIrp; KEVENT WakeDone; PDEVICE_RELATIONS DeviceRelations;
} HIDCLASS_FDO_EXTENSION, *PHIDCLASS_FDO_EXTENSION;
typedef struct { PHIDCLASS_FDO_EXTENSION FDODeviceExtension; PIRP WaitWakeIrp; } HIDCLASS_PDO_DEVICE_EXTENSION, *PHIDCLASS_PDO_DEVICE_EXTENSION;
static HIDCLASS_FDO_EXTENSION Fdo;
static HIDCLASS_PDO_DEVICE_EXTENSION Pdo[2] = {{&Fdo}, {&Fdo}};
static DEVICE_OBJECT Device[2] = {{&Pdo[0]}, {&Pdo[1]}};
static DEVICE_RELATIONS Relations = {2, {&Device[0], &Device[1]}};
static IRP Waiting;
static int Completed;
static PVOID IoSetCancelRoutine(PIRP Irp, PVOID Routine) { PVOID Old = Irp->CancelRoutine; Irp->CancelRoutine = Routine; return Old; }
static void IoCompleteRequest(PIRP Irp, int Boost) { if (Irp != &Waiting || Fdo.WakeLock) Fail("a wrong completion"); Completed++; }
static REQUEST_POWER_COMPLETE HidClassFDO_WakeComplete;
static void HidClassFDO_ArmWake(PHIDCLASS_FDO_EXTENSION), HidClassFDO_DisarmWake(PHIDCLASS_FDO_EXTENSION);
#define WAKE_STATE Fdo.WakeState
#define DONE Fdo.WakeDone
#define AGAIN 0
/* The second collection waits for a wake */
static void Start(void)
{
    Fdo.Capabilities.SystemWake = PowerSystemSleeping3;
    Fdo.DeviceRelations = &Relations;
    Waiting.CancelRoutine = &Waiting;
    Pdo[1].WaitWakeIrp = &Waiting;
}
static void Arm(void) { HidClassFDO_ArmWake(&Fdo); }
static void Disarm(void) { HidClassFDO_DisarmWake(&Fdo); }
"""

MAIN = r"""
static void Expect(LONG State, int Sent)
{
    if (WAKE_STATE != State) Fail("the state is wrong");
    if (Requests != Sent) Fail("the number of requests is wrong");
    if ((State != 0) != (Pending != NULL)) Fail("the state and the request do not match");
}
static void Wakes(void) { Arm(); Expect(1, 1); Finish(STATUS_SUCCESS); Expect(AGAIN, 1 + AGAIN); }
static void Ends(void) { Arm(); Finish(STATUS_CANCELLED); Expect(0, 1); }
static void Removed(void) { Arm(); Disarm(); Expect(0, 1); }
static void Twice(void) { Arm(); Arm(); Expect(1, 1); }
static void NotArmed(void) { Disarm(); Expect(0, 0); }
static void Refused(void) { Refuse = 1; Arm(); Expect(0, 0); }
static void RefusedRemoved(void) { Refuse = 1; Arm(); Disarm(); Expect(0, 0); }
static void RefusedAgain(void) { Refuse = 1; Arm(); Refuse = 0; Arm(); Expect(1, 1); Disarm(); Expect(0, 1); }
static void RefusedLater(void) { Arm(); Finish(STATUS_CANCELLED); Refuse = 1; Arm(); Expect(0, 1); Disarm(); Expect(0, 1); }
/* Another processor has begun to disarm it, and waits */
static void Disarming(void) { DONE = 0; WAKE_STATE = 2; }
static void RefusedMeanwhile(void) { Refuse = 1; Meanwhile = Disarming; Arm(); if (!DONE) Fail("nobody tells the one who waits"); Expect(0, 0); }
static void Told(int Times, NTSTATUS Status)
{
    if (Completed != Times || (Times != 0) != (Pdo[1].WaitWakeIrp == NULL)) Fail("the request of the collection is wrong");
    if (Times && Waiting.IoStatus.Status != Status) Fail("the collection gets a wrong status");
}
static void WaitsForWake(void) { Arm(); Told(0, 0); Finish(STATUS_SUCCESS); Told(1, STATUS_SUCCESS); }
static void ToldRefused(void) { Refuse = 1; Arm(); Told(1, STATUS_INSUFFICIENT_RESOURCES); }
static void NoCollections(void) { Fdo.DeviceRelations = NULL; Refuse = 1; Arm(); Expect(0, 0); Told(0, 0); }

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
    Case("sent, the system wakes", Wakes);
    Case("sent, ends without a wake", Ends);
    Case("sent, the device is removed", Removed);
    Case("sent only once", Twice);
    Case("never sent, the device is removed", NotArmed);
    Case("refused", Refused);
    Case("refused, the device is removed", RefusedRemoved);
    Case("refused, and sent again", RefusedAgain);
    Case("refused after an earlier one", RefusedLater);
    Case("refused while the device is removed", RefusedMeanwhile);
    Case("sent, a collection waits for the wake", WaitsForWake);
    Case("refused, a collection waits for the wake", ToldRefused);
    Case("refused, no collections", NoCollections);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
"""

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/hid/hidclass/hidclass.c').read_text(encoding='latin-1').replace('\r\n', '\n')


def function(name):
    return re.search(r'(?m)^(?:static\s+)?VOID\s+(?:NTAPI\s+)?' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


code = [PREFIX, DRIVER] + [function(name) for name in ('HidClassPDO_CompleteWake', 'HidClassFDO_WakeComplete', 'HidClassFDO_ArmWake', 'HidClassFDO_DisarmWake')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
