#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The crash-dump context never keeps an endpoint or device handle its device gave up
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
ioctl = (root / 'ioctl.c').read_text()
endpoint = (root / 'endpoint.c').read_text()
device = (root / 'device.c').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


def function(source, name):
    match = re.search(r'(?ms)^(?:static\s+)?(?:VOID|NTSTATUS)\s+(?:NTAPI\s+)?' + name + r'\(.*?^\}\n', source)
    if not match:
        print('FAIL ' + name + ' not found')
        sys.exit(1)
    return match.group(0)


close = function(endpoint, 'USBPORT_ClosePipe')
check(re.search(r'KeAcquireSpinLock\(&FdoExtension->EndpointListSpinLock, &OldIrql\);(?:(?!KeReleaseSpinLock).)*'
                r'USBPORT_DetachDumpEndpoint\(FdoExtension->Aux\.DumpContext, Endpoint\);\s*'
                r'USBPORT_DetachDumpEndpoint\(FdoExtension->Aux\.KeyboardContext, Endpoint\);', close, re.S) is not None,
      'a closing pipe detaches its endpoint from both contexts under the endpoint list lock')

restore = function(device, 'USBPORT_RestoreDevice')
retarget = restore.find('USBPORT_RetargetDumpContext(FdoExtension->Aux.DumpContext, OldDeviceHandle, NT_SUCCESS(Status) ? NewDeviceHandle : NULL);')
closeold = restore.find('USBPORT_ClosePipe(OldDeviceHandle, FdoDevice, &OldDeviceHandle->PipeHandle);')
freeold = restore.find('ExFreePoolWithTag(OldDeviceHandle')
check(0 <= closeold < retarget < freeold, 'a reset device hands the context its new handle after the old default pipe closes and before the old handle is freed')
check('USBPORT_RetargetDumpContext(FdoExtension->Aux.KeyboardContext, OldDeviceHandle' in restore, 'the keyboard context follows a reset device too')

remove = function(device, 'USBPORT_RemoveDevice')
gone = remove.find('USBPORT_RetargetDumpContext(FdoExtension->Aux.DumpContext, DeviceHandle, NULL);')
freedev = remove.find('ExFreePoolWithTag(DeviceHandle')
check(0 <= gone < freedev, 'a removed device leaves the context before its handle is freed')

prepare = re.search(r'(?ms)^static NTSTATUS NTAPI USBPORT_DumpPrepare\(.*?^\}\n', ioctl)
check(prepare is not None and re.search(r'if \(\(DumpContext->ControlEndpoint == NULL\) \|\| \(DumpContext->BulkInEndpoint == NULL\) \|\| '
                                        r'\(DumpContext->BulkOutEndpoint == NULL\)\)\s*return STATUS_DEVICE_NOT_CONNECTED;', prepare.group(0)) is not None,
      'a detached context refuses to prepare a dump')
poll = re.search(r'(?ms)^static NTSTATUS NTAPI USBPORT_KeyboardPoll\(.*?^\}\n', ioctl)
check(poll is not None and poll.group(0).find('KeyboardContext->BulkInEndpoint == NULL') < poll.group(0).find('PollEndpoint'),
      'a detached keyboard context is refused before its endpoint is polled')

helpers = ''
for name in ('USBPORT_DetachDumpEndpoint', 'USBPORT_RetargetDumpContext'):
    found = re.search(r'(?ms)^VOID ' + name + r'\(.*?^\}\n', ioctl)
    if not found:
        print('FAIL ' + name + ' not found')
        sys.exit(1)
    helpers += found.group(0)

fixture = r'''
#include <stdio.h>
#include <assert.h>
#define VOID void
#define NULL ((void *)0)
#define _In_
#define _In_opt_
#define _Inout_opt_
#define DISPATCH_LEVEL 2
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s\n", #x); Failures++; } } while (0)
static int Failures;
static int KeGetCurrentIrql(void) { return DISPATCH_LEVEL; }
typedef struct _USBPORT_ENDPOINT { int Id; } USBPORT_ENDPOINT, *PUSBPORT_ENDPOINT;
typedef struct _USBPORT_PIPE_HANDLE { PUSBPORT_ENDPOINT Endpoint; } USBPORT_PIPE_HANDLE;
typedef struct _USBPORT_DEVICE_HANDLE { USBPORT_PIPE_HANDLE PipeHandle; } USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct _USBPORT_DUMP_CONTEXT
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    PUSBPORT_ENDPOINT ControlEndpoint;
    PUSBPORT_ENDPOINT BulkInEndpoint;
    PUSBPORT_ENDPOINT BulkOutEndpoint;
} USBPORT_DUMP_CONTEXT, *PUSBPORT_DUMP_CONTEXT;
''' + helpers + r'''
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
int main(void)
{
    USBPORT_ENDPOINT OldControl = {1}, NewControl = {2}, BulkIn = {3}, BulkOut = {4};
    USBPORT_DEVICE_HANDLE Old = {{&OldControl}}, New = {{&NewControl}};
    USBPORT_DUMP_CONTEXT Context = {&Old, &OldControl, &BulkIn, &BulkOut};

    /* A reset: the old default pipe closes, the bulk endpoints move to the new handle. */
    USBPORT_DetachDumpEndpoint(&Context, &OldControl);
    Check(Context.ControlEndpoint == NULL, "the closed default pipe leaves the context");
    Check(Context.BulkInEndpoint == &BulkIn && Context.BulkOutEndpoint == &BulkOut, "the moving bulk endpoints stay");
    USBPORT_RetargetDumpContext(&Context, &Old, &New);
    Check(Context.DeviceHandle == &New && Context.ControlEndpoint == &NewControl, "the context follows the new handle and its default pipe");
    Check(Context.BulkInEndpoint == &BulkIn && Context.BulkOutEndpoint == &BulkOut, "a reset keeps the bulk endpoints");

    /* Another device's reset leaves the context alone. */
    USBPORT_RetargetDumpContext(&Context, &Old, NULL);
    Check(Context.DeviceHandle == &New && Context.ControlEndpoint == &NewControl, "an unrelated handle does not touch the context");

    /* The device goes away. */
    USBPORT_DetachDumpEndpoint(&Context, &BulkIn);
    USBPORT_DetachDumpEndpoint(&Context, &BulkOut);
    USBPORT_RetargetDumpContext(&Context, &New, NULL);
    Check(Context.DeviceHandle == NULL && Context.ControlEndpoint == NULL && Context.BulkInEndpoint == NULL && Context.BulkOutEndpoint == NULL,
          "a removed device leaves nothing behind");

    /* A reset whose device did not come back keeps nothing either. */
    Context.DeviceHandle = &Old; Context.ControlEndpoint = &OldControl; Context.BulkInEndpoint = &BulkIn; Context.BulkOutEndpoint = &BulkOut;
    USBPORT_RetargetDumpContext(&Context, &Old, NULL);
    Check(Context.BulkInEndpoint == NULL && Context.BulkOutEndpoint == NULL && Context.ControlEndpoint == NULL, "a failed reset drops every endpoint");

    USBPORT_DetachDumpEndpoint(NULL, &BulkIn);
    USBPORT_RetargetDumpContext(NULL, &Old, &New);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    source = pathlib.Path(temp) / 'dump_context.c'
    binary = pathlib.Path(temp) / 'dump_context'
    source.write_text(fixture)
    build = subprocess.run([args.cc, '-std=c99', '-Wall', '-o', str(binary), str(source)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    if run.returncode != 0:
        failures += 1

print('usbport dump context: %s' % ('FAIL' if failures else 'PASS'))
sys.exit(1 if failures else 0)
