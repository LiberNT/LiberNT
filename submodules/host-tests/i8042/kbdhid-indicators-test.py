# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the completion and return status of a keyboard indicator query
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'drivers/hid/kbdhid/kbdhid.c').read_text(encoding='latin-1')
start = source.index('KbdHid_InternalDeviceControl(')
query = re.search(r'(?ms)^        case IOCTL_KEYBOARD_QUERY_INDICATORS:.*?(?=^        case |^    \})',
                  source[start:])
if not query:
    raise RuntimeError('Keyboard indicator query not found')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RtlCopyMemory memcpy
enum { IOCTL_KEYBOARD_QUERY_INDICATORS, IO_NO_INCREMENT };
enum { STATUS_SUCCESS, STATUS_BUFFER_TOO_SMALL, STATUS_NOT_IMPLEMENTED };
typedef struct { uint16_t UnitId, LedFlags; } KEYBOARD_INDICATOR_PARAMETERS;
typedef struct { KEYBOARD_INDICATOR_PARAMETERS KeyboardIndicator; } DEVICE;
typedef struct { struct { struct { size_t OutputBufferLength; } DeviceIoControl; } Parameters; } STACK;
typedef struct {
    struct { void *SystemBuffer; } AssociatedIrp;
    struct { int Status; size_t Information; } IoStatus;
} IRP;
static unsigned completions;
static int completedStatus;
static size_t completedBytes;

static void IoCompleteRequest(IRP *irp, int boost)
{
    (void)boost;
    ++completions;
    completedStatus = irp->IoStatus.Status;
    completedBytes = irp->IoStatus.Information;
}

static int query(DEVICE *DeviceExtension, IRP *Irp, STACK *IoStack)
{
    switch (IOCTL_KEYBOARD_QUERY_INDICATORS)
    {
''' + query.group(0) + r'''
    }
    return -1;
}

static int check(size_t length, int expectedStatus)
{
    DEVICE device = {{7, 3}};
    KEYBOARD_INDICATOR_PARAMETERS output = {0};
    IRP irp = {{&output}, {-1, 0}};
    STACK stack = {0};
    int status;

    stack.Parameters.DeviceIoControl.OutputBufferLength = length;
    completions = 0;
    status = query(&device, &irp, &stack);
    if (completions != 1 || status != completedStatus || status != expectedStatus)
    {
        fprintf(stderr, "length %zu: returned %d, completed %d (%u times), expected %d\n",
                length, status, completedStatus, completions, expectedStatus);
        return 1;
    }
    if (expectedStatus != STATUS_SUCCESS)
        return completedBytes || output.UnitId || output.LedFlags;
    return completedBytes != sizeof(output) || output.UnitId != 7 || output.LedFlags != 3;
}

int main(void)
{
    size_t size = sizeof(KEYBOARD_INDICATOR_PARAMETERS);
    int failed = check(size - 1, STATUS_BUFFER_TOO_SMALL);
    failed |= check(size, STATUS_SUCCESS);
    failed |= check(size + 1, STATUS_SUCCESS);
    return failed;
}
'''
with tempfile.TemporaryDirectory(prefix='kbdhid-indicators-') as directory:
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-x', 'c', '-', '-o', binary],
                   input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
