#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the display devices refuse the requests of a program that only the kernel may send
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/display.c').read_text()

def function(result, name):
    match = re.search(r'(?ms)^' + result + r'\n' + name + r'\(\n.*?^\}\n', source)
    return match.group(0) if match else ''


gate = function('static BOOLEAN', r'DxgkpDisplayRefuses\w+')
entry = function('BOOLEAN', 'DxgkDisplayDispatchIoctl')
if not entry:
    raise RuntimeError('DxgkDisplayDispatchIoctl was not found in display.c')

fixture = r"""
#include <stdio.h>
#include <string.h>
typedef unsigned int ULONG;
typedef unsigned long long ULONG_PTR;
typedef int NTSTATUS, *PNTSTATUS;
typedef unsigned char UCHAR, BOOLEAN;
typedef char KPROCESSOR_MODE;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK;
typedef struct { UCHAR MajorFunction; struct { struct { ULONG IoControlCode; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { IO_STATUS_BLOCK IoStatus; KPROCESSOR_MODE RequestorMode; PIO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef struct { int Kind; } DEVICE_OBJECT, *PDEVICE_OBJECT, *PDXGKP_SOURCE_DISPLAY, *PDXGKP_DISPLAY_BRIDGE;
#define _In_
#define _Out_
#define TRUE 1
#define FALSE 0
#define KernelMode 0
#define UserMode 1
#define IO_NO_INCREMENT 0
#define IRP_MJ_DEVICE_CONTROL 0x0E
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0F
#define STATUS_SUCCESS 0
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define IOCTL_VIDEO_QUERY_CURRENT_MODE 0x230408
#define IOCTL_VIDEO_ENUM_MONITOR_PDO 0x230018
#define IOCTL_VIDEO_INIT_WIN32K_CALLBACKS 0x23001C
#define IOCTL_VIDEO_MAP_VIDEO_MEMORY 0x230458
#define IOCTL_VIDEO_UNMAP_VIDEO_MEMORY 0x23045C
#define IoGetCurrentIrpStackLocation(i) ((i)->Stack)
static int Completed, Dispatched;
#define IoCompleteRequest(i, b) ((void)(i), Completed++)
#define DxgkpSourceDisplayFromDevice(d) ((d)->Kind == 1 ? (d) : NULL)
#define DxgkpDisplayBridgeFromDevice(d) ((d)->Kind == 2 ? (d) : NULL)
static NTSTATUS Serve(PIRP Irp)
{
    Dispatched++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 8;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}
#define DxgkpSourceDisplayDispatch(d, i) Serve(i)
#define DxgkpDisplayDispatch(b, i) Serve(i)
"""

harness = r"""
static int Failures;
static void Case(const char *What, int Kind, ULONG Code, UCHAR Major, KPROCESSOR_MODE Mode, int Served)
{
    DEVICE_OBJECT Device = { Kind };
    IO_STACK_LOCATION Stack;
    IRP Irp = { { 1, 0x55 }, Mode, &Stack };
    NTSTATUS Status = 1, Expected = Served ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
    BOOLEAN Handled;

    memset(&Stack, 0, sizeof(Stack));
    Stack.MajorFunction = Major;
    Stack.Parameters.DeviceIoControl.IoControlCode = Code;
    Completed = Dispatched = 0;
    Handled = DxgkDisplayDispatchIoctl(&Device, &Irp, &Status);
    if (!Handled || Status != Expected || Irp.IoStatus.Status != Expected || Dispatched != Served ||
        Completed != 1 || Irp.IoStatus.Information != (Served ? 8 : 0))
    {
        printf("FAIL %s on device kind %d: status 0x%08x, served %d, completed %d\n", What, Kind, Status, Dispatched, Completed);
        Failures++;
    }
}

int main(void)
{
    DEVICE_OBJECT Control = { 3 };
    IRP Irp = { { 1, 0x55 }, UserMode, NULL };
    IO_STACK_LOCATION Stack = { IRP_MJ_DEVICE_CONTROL, { { 0x230414 } } };
    NTSTATUS Status = 1;

    Irp.Stack = &Stack;
    for (int Kind = 1; Kind <= 2; Kind++)
    {
        Case("a program maps the framebuffer", Kind, IOCTL_VIDEO_MAP_VIDEO_MEMORY, IRP_MJ_DEVICE_CONTROL, UserMode, 0);
        Case("a program unmaps the framebuffer", Kind, IOCTL_VIDEO_UNMAP_VIDEO_MEMORY, IRP_MJ_DEVICE_CONTROL, UserMode, 0);
        Case("a program asks for the monitor devices", Kind, IOCTL_VIDEO_ENUM_MONITOR_PDO, IRP_MJ_DEVICE_CONTROL, UserMode, 0);
        Case("a program registers as win32k", Kind, IOCTL_VIDEO_INIT_WIN32K_CALLBACKS, IRP_MJ_DEVICE_CONTROL, UserMode, 0);
        Case("win32k asks for the monitor devices", Kind, IOCTL_VIDEO_ENUM_MONITOR_PDO, IRP_MJ_DEVICE_CONTROL, KernelMode, 1);
        Case("win32k registers", Kind, IOCTL_VIDEO_INIT_WIN32K_CALLBACKS, IRP_MJ_DEVICE_CONTROL, KernelMode, 1);
        Case("a program reads the display mode", Kind, IOCTL_VIDEO_QUERY_CURRENT_MODE, IRP_MJ_DEVICE_CONTROL, UserMode, 1);
        Case("the display driver unmaps the framebuffer", Kind, IOCTL_VIDEO_UNMAP_VIDEO_MEMORY, IRP_MJ_DEVICE_CONTROL, KernelMode, 1);
        Case("the display driver maps the framebuffer", Kind, IOCTL_VIDEO_MAP_VIDEO_MEMORY, IRP_MJ_DEVICE_CONTROL, KernelMode, 1);
        Case("win32k maps the framebuffer", Kind, IOCTL_VIDEO_MAP_VIDEO_MEMORY, IRP_MJ_INTERNAL_DEVICE_CONTROL, UserMode, 1);
    }
    Completed = Dispatched = 0;
    if (DxgkDisplayDispatchIoctl(&Control, &Irp, &Status) || Completed || Dispatched)
    {
        printf("FAIL a device that is no display is left alone\n");
        Failures++;
    }
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
"""

program = fixture + gate + '\n' + entry + harness
start = source.index('\nDxgkpDisplayDispatch(\n')
body = source[source.index('\n{\n', start):source.index('\n}\n', start)]
match = re.search(r'(?ms)^        default:\n        \{\n.*?^        \}\n', body)
tail = re.search(r'(?ms)^    ExReleaseRundownProtection\(&Bridge->Rundown\);\n.*\Z', body)
if not match or not tail:
    raise RuntimeError('the fallback case of DxgkpDisplayDispatch was not found in display.c')

fallback_fixture = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned int ULONG;
typedef unsigned long long ULONG_PTR;
typedef int NTSTATUS;
typedef unsigned char UCHAR;
typedef char KPROCESSOR_MODE;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK;
typedef struct { IO_STATUS_BLOCK IoStatus; KPROCESSOR_MODE RequestorMode; } IRP, *PIRP;
typedef struct { UCHAR MajorFunction; struct { struct { ULONG IoControlCode; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { int Rundown; } BRIDGE;
#define KernelMode 0
#define UserMode 1
#define IO_NO_INCREMENT 0
#define IRP_MJ_DEVICE_CONTROL 0x0E
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0F
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define DXGKRNL_WARN(...) ((void)0)
static int Released, Completed, Dispatched;
#define ExReleaseRundownProtection(r) ((void)(r), Released++)
#define IoCompleteRequest(i, b) ((void)(i), Completed++)
static NTSTATUS DxgkpDispatchBufferedIoctl(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    (void)Stack;
    Dispatched++;
    Irp->IoStatus.Information = 8;
    return STATUS_SUCCESS;
}
static NTSTATUS Send(BRIDGE *Bridge, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    ULONG BytesReturned = 0;

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
'''

fallback_harness = r'''
static int Failures;
static void Case(const char *What, ULONG Code, UCHAR Major, KPROCESSOR_MODE Mode, NTSTATUS Status, int Reached, ULONG_PTR Information)
{
    BRIDGE Bridge = { 0 };
    IRP Irp = { { 1, 0x55 }, Mode };
    IO_STACK_LOCATION Stack;
    NTSTATUS Result;

    memset(&Stack, 0, sizeof(Stack));
    Stack.MajorFunction = Major;
    Stack.Parameters.DeviceIoControl.IoControlCode = Code;
    Released = Completed = Dispatched = 0;
    Result = Send(&Bridge, &Irp, &Stack);
    if (Result != Status || Irp.IoStatus.Status != Status || Irp.IoStatus.Information != Information ||
        Dispatched != Reached || Released != 1 || Completed != 1)
    {
        printf("FAIL %s: status 0x%08x, dispatched %d, released %d, completed %d\n", What, Result, Dispatched, Released, Completed);
        Failures++;
    }
}

int main(void)
{
    Case("a program asks for the mode list", 0x230414, IRP_MJ_DEVICE_CONTROL, UserMode, STATUS_ACCESS_DENIED, 0, 0);
    Case("a program opens a resource", 0x2304D4, IRP_MJ_DEVICE_CONTROL, UserMode, STATUS_ACCESS_DENIED, 0, 0);
    Case("the display driver asks for the mode list", 0x230414, IRP_MJ_DEVICE_CONTROL, KernelMode, STATUS_SUCCESS, 1, 8);
    Case("win32k asks on behalf of a program", 0x230414, IRP_MJ_INTERNAL_DEVICE_CONTROL, UserMode, STATUS_SUCCESS, 1, 8);
    Case("a program sends an unknown display request", 0x23FFFC + 0x10000, IRP_MJ_DEVICE_CONTROL, UserMode, STATUS_NOT_SUPPORTED, 0, 0);
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

fallback = fallback_fixture + match.group(0) + '    }\n' + tail.group(0) + '\n}\n' + fallback_harness
failed = False
for text in (program, fallback):
    with tempfile.TemporaryDirectory() as temp:
        path = pathlib.Path(temp) / 'test.c'
        binary = pathlib.Path(temp) / 'test'
        path.write_text(text)
        subprocess.run([args.cc, '-std=gnu11', '-Wall', '-o', str(binary), str(path)], check=True)
        failed |= subprocess.run([str(binary)]).returncode != 0
raise SystemExit(failed)
