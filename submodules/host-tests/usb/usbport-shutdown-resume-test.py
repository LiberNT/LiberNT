#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A host controller suspended by its root hub stays suspended until a D0 request resumes it
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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
root = pathlib.Path(args.root) / 'drivers/usb/usbport'
sources = {name: (root / name).read_text() for name in ('power.c', 'usbport.c', 'queue.c', 'endpoint.c', 'pnp.c',
                                                        'roothub.c', 'urb.c', 'iface.c', 'ioctl.c', 'device.c')}
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


def functions(source):
    return re.finditer(r'(?ms)^(?:static\s+)?(?:VOID|NTSTATUS|BOOLEAN|ULONG|MPSTATUS)\s*\n?(?:NTAPI\s*\n?)?(\w+)\(.*?^\}\n',
                       source)


callers = {}
for name, source in sources.items():
    for match in functions(source):
        body = match.group(0)
        if match.group(1) != 'USBPORT_ResumeController' and 'USBPORT_ResumeController(FdoDevice)' in body:
            callers[match.group(1)] = body

check(set(callers) <= {'USBPORT_PdoDevicePowerState', 'USBPORT_DevicePowerState'},
      'only a D0 request resumes the controller (resumed from: %s)' % ', '.join(sorted(callers)))

for name, body in callers.items():
    if name not in ('USBPORT_PdoDevicePowerState', 'USBPORT_DevicePowerState'):
        continue
    for call in re.finditer(r'USBPORT_ResumeController\(FdoDevice\)', body):
        branch = body.rfind('PowerDeviceD0', 0, call.start())
        other = max(body.rfind('PowerDeviceD1', 0, call.start()), body.rfind('PowerDeviceD3', 0, call.start()))
        check(branch > other, name + ' resumes the controller only for PowerDeviceD0')

worker = re.search(r'(?ms)^USBPORT_WorkerThread\(.*?^\}\n', sources['usbport.c'])
check(worker is not None, 'USBPORT_WorkerThread found')

setpower = re.search(r'(?ms)^USBPORT_DoSetPowerD0\(.*?^\}\n', sources['power.c'])
if worker is not None and setpower is not None and 'USBPORT_DoSetPowerD0(FdoDevice)' in worker.group(0):
    fixture = r'''
#include <stdio.h>
typedef int LONG;
typedef unsigned long ULONG;
typedef int NTSTATUS;
#define NTAPI
#define IN
#define DPRINT(...)
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
#define USBPORT_FLAG_HC_SUSPEND 0x00000100
static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{
    LONG Old = *Target;
    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}
static LONG InterlockedExchange(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }
typedef struct { DEVICE_POWER_STATE DevicePowerState; } COMMON;
typedef struct { COMMON CommonExtension; ULONG Flags; volatile LONG SetPowerLockCounter; } USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
static int Resumed;
static NTSTATUS USBPORT_ResumeController(PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    Resumed++;
    FdoExtension->Flags &= ~USBPORT_FLAG_HC_SUSPEND;
    return 0;
}
static void
''' + setpower.group(0) + r'''
int main(void)
{
    /* The root hub went to D3 on the way to S5: the controller is suspended while its own D3 is still to come. */
    USBPORT_DEVICE_EXTENSION Fdo = { { PowerDeviceD0 }, USBPORT_FLAG_HC_SUSPEND, 0 };
    DEVICE_OBJECT Device = { &Fdo };

    USBPORT_DoSetPowerD0(&Device);
    if (Resumed != 0 || !(Fdo.Flags & USBPORT_FLAG_HC_SUSPEND))
    {
        printf("FAIL the worker thread resumes a controller its root hub suspended\n");
        return 1;
    }
    return 0;
}
'''
    with tempfile.TemporaryDirectory() as temp:
        source = pathlib.Path(temp) / 'shutdown_resume.c'
        binary = pathlib.Path(temp) / 'shutdown_resume'
        source.write_text(fixture)
        build = subprocess.run([args.cc, '-std=c99', '-Wall', '-Wno-unused-function', '-o', str(binary), str(source)],
                               capture_output=True, text=True)
        if build.returncode != 0:
            print(build.stdout + build.stderr)
            print('FAIL fixture does not build')
            sys.exit(1)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        sys.stdout.write(run.stdout)
        if run.returncode != 0:
            failures += 1

print('usbport shutdown resume: %s' % ('FAIL' if failures else 'PASS'))
sys.exit(1 if failures else 0)
