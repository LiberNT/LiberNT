# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that every internal request to the PS/2 port driver is completed, with the status that is returned
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define IN
#define NTAPI
#define FALSE 0
#define TRACE_(...) ((void)0)
#define ERR_(...) ((void)0)
static int Asserted;
#define ASSERT(x) ((void)((x) ? 0 : Asserted++))
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_INTERNAL_ERROR ((NTSTATUS)0xC00000E5)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define IO_NO_INCREMENT 0
#define IOCTL_INTERNAL_KEYBOARD_CONNECT 0x0B0203
#define IOCTL_INTERNAL_MOUSE_CONNECT 0x0F0203
typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef enum { Unknown, Keyboard, Mouse, PhysicalDeviceObject } I8042_DEVICE_TYPE;
typedef struct { struct { struct { ULONG IoControlCode; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; uintptr_t Information; } IoStatus; IO_STACK_LOCATION Stack; int Done; NTSTATUS Final; uintptr_t Length; } IRP, *PIRP;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { I8042_DEVICE_TYPE Type; } FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;
static int ToKeyboard, ToMouse;
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
static void IoCompleteRequest(PIRP i, int b) { (void)b; i->Done++; i->Final = i->IoStatus.Status; i->Length = i->IoStatus.Information; }
static NTSTATUS Serve(PIRP i) { i->IoStatus.Status = STATUS_SUCCESS; i->IoStatus.Information = 0; IoCompleteRequest(i, 0); return STATUS_SUCCESS; }
static NTSTATUS i8042KbdInternalDeviceControl(PDEVICE_OBJECT d, PIRP i) { (void)d; ToKeyboard++; return Serve(i); }
static NTSTATUS i8042MouInternalDeviceControl(PDEVICE_OBJECT d, PIRP i) { (void)d; ToMouse++; return Serve(i); }
'''

HARNESS = r'''
static int Cases, Failures;
static void Case(const char *What, int Type, ULONG Code, NTSTATUS Expected, int Keys, int Mice)
{
    FDO_DEVICE_EXTENSION Extension = { Type };
    DEVICE_OBJECT Device = { &Extension };
    IRP Irp;
    NTSTATUS Status;

    memset(&Irp, 0, sizeof(Irp));
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp.Stack.Parameters.DeviceIoControl.IoControlCode = Code;
    Irp.IoStatus.Information = 0x1234;
    ToKeyboard = ToMouse = Asserted = 0;
    Status = i8042InternalDeviceControl(&Device, &Irp);
    Cases++;
    /* Only a device of an impossible type is a mistake of this driver */
    if (Irp.Done != 1 || Status != Expected || Irp.Final != Expected || Irp.Length || Asserted != (Type == PhysicalDeviceObject) || ToKeyboard != Keys || ToMouse != Mice)
    {
        Failures++;
        printf("FAIL %s: completed %d time(s) with 0x%08x and length 0x%x, returned 0x%08x, %d assertions\n", What, Irp.Done, (unsigned)Irp.Final, (unsigned)Irp.Length, (unsigned)Status, Asserted);
    }
}
int main(void)
{
    Case("a keyboard is connected", Unknown, IOCTL_INTERNAL_KEYBOARD_CONNECT, STATUS_SUCCESS, 1, 0);
    Case("a mouse is connected", Unknown, IOCTL_INTERNAL_MOUSE_CONNECT, STATUS_SUCCESS, 0, 1);
    Case("another request before a connection", Unknown, 0x0B0FFF, STATUS_INVALID_DEVICE_REQUEST, 0, 0);
    Case("a request without a code before a connection", Unknown, 0, STATUS_INVALID_DEVICE_REQUEST, 0, 0);
    Case("a request to the keyboard", Keyboard, 0x0B0FFF, STATUS_SUCCESS, 1, 0);
    Case("a request to the mouse", Mouse, 0x0F0FFF, STATUS_SUCCESS, 0, 1);
    Case("a request to a device of another type", PhysicalDeviceObject, IOCTL_INTERNAL_KEYBOARD_CONNECT, STATUS_INTERNAL_ERROR, 0, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', required=True)
    parser.add_argument('--cc', required=True)
    args = parser.parse_args()
    source = (Path(args.root) / 'drivers/input/i8042prt/i8042prt.c').read_text(encoding='latin-1')
    match = re.search(r'(?ms)^static NTSTATUS NTAPI\ni8042InternalDeviceControl\(\n\tIN .*?^\}\n', source)
    if not match:
        raise SystemExit('i8042InternalDeviceControl was not found in i8042prt.c')
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / 'test.c'
        binary = Path(temp) / 'test'
        path.write_text(PREFIX + match.group(0) + HARNESS, encoding='latin-1')
        subprocess.run([args.cc, '-std=gnu11', '-w', '-o', str(binary), str(path)], check=True)
        raise SystemExit(subprocess.run([str(binary)]).returncode)


main()
