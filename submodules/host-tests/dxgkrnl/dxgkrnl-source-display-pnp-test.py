#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A PnP request to a further VidPN source's display device returns the status it was completed with
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/display.c').read_text(encoding='latin-1')


def function(name, returns):
    match = re.search(r'(?ms)^%s\n%s\(.*?^\}\n' % (returns, name), source)
    if not match:
        raise RuntimeError('%s not found in display.c' % name)
    return match.group(0)


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
typedef unsigned char BOOLEAN, UCHAR;
typedef uint32_t ULONG, D3DDDI_VIDEO_PRESENT_SOURCE_ID;
typedef int32_t NTSTATUS, *PNTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef void VOID, *PVOID;
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define PAGED_CODE() ((void)0)
#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_CONNECTED ((NTSTATUS)0xC000009D)
#define IRP_MN_QUERY_DEVICE_RELATIONS 0x07
#define IRP_MN_QUERY_CAPABILITIES 0x09
#define IO_NO_INCREMENT 0
#define PagedPool 1
#define TAG_DXGK_DISPLAY 0
#define Executive 0
#define KernelMode 0
typedef enum { BusRelations, EjectionRelations, PowerRelations, RemovalRelations, TargetDeviceRelation } DEVICE_RELATION_TYPE;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;
typedef struct { UCHAR MinorFunction; union { struct { DEVICE_RELATION_TYPE Type; } QueryDeviceRelations; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; IO_STACK_LOCATION Stack; int Completed; } IRP, *PIRP;
typedef int KMUTEX;
typedef struct { PDEVICE_OBJECT PhysicalDeviceObject; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { KMUTEX Mutex; PDXGKRNL_ADAPTER Adapter; } DXGKP_SOURCE_DISPLAY, *PDXGKP_SOURCE_DISPLAY;
typedef struct { int Unused; } DXGKP_DISPLAY_BRIDGE, *PDXGKP_DISPLAY_BRIDGE;
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoCompleteRequest(i, b) ((i)->Completed++)
#define KeWaitForSingleObject(o, r, m, a, t) ((void)(o), STATUS_SUCCESS)
#define KeReleaseMutex(m, w) ((void)(m))
#define ExAllocatePoolWithTag(p, n, t) malloc(n)
#define ObReferenceObject(o) ((void)(o))

static DEVICE_OBJECT SourceDevice, BridgeDevice, OtherDevice, AdapterPdo;
static DXGKRNL_ADAPTER Adapter = { &AdapterPdo };
static DXGKP_SOURCE_DISPLAY Display;
static DXGKP_DISPLAY_BRIDGE Bridge;
#define BRIDGE_STATUS ((NTSTATUS)0x40001234)
static PDXGKP_SOURCE_DISPLAY DxgkpSourceDisplayFromDevice(PDEVICE_OBJECT DeviceObject)
{
    return DeviceObject == &SourceDevice ? &Display : NULL;
}
static PDXGKP_DISPLAY_BRIDGE DxgkpDisplayBridgeFromDevice(PDEVICE_OBJECT DeviceObject)
{
    return DeviceObject == &BridgeDevice ? &Bridge : NULL;
}
static NTSTATUS DxgkpDisplayPnpDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    Irp->IoStatus.Status = BRIDGE_STATUS;
    Irp->Completed++;
    return BRIDGE_STATUS;
}
'''

harness = r'''
#define UNSET ((NTSTATUS)0x7EADBEEF)
static int Checks, Failures;
static void Check(int Condition, const char *What)
{
    Checks++;
    if (!Condition)
        Failures++;
    printf("%s %s\n", Condition ? "ok  " : "fail", What);
}

static NTSTATUS Send(PDEVICE_OBJECT Device, UCHAR Minor, DEVICE_RELATION_TYPE Type, NTSTATUS Initial, PIRP Irp, BOOLEAN *Handled)
{
    NTSTATUS Status = UNSET;
    Irp->IoStatus.Status = Initial;
    Irp->IoStatus.Information = 0;
    Irp->Stack.MinorFunction = Minor;
    Irp->Stack.Parameters.QueryDeviceRelations.Type = Type;
    Irp->Completed = 0;
    *Handled = DxgkDisplayDispatchPnp(Device, Irp, &Status);
    return Status;
}

int main(void)
{
    IRP Irp;
    BOOLEAN Handled;
    NTSTATUS Status;

    Display.Adapter = &Adapter;
    Status = Send(&SourceDevice, IRP_MN_QUERY_DEVICE_RELATIONS, TargetDeviceRelation, STATUS_NOT_SUPPORTED, &Irp, &Handled);
    Check(Handled && Irp.Completed == 1 && Irp.IoStatus.Status == STATUS_SUCCESS && Irp.IoStatus.Information != 0 &&
          Status == STATUS_SUCCESS,
          "a target relation query to a source display device returns the success it was completed with");

    Display.Adapter = NULL;
    Status = Send(&SourceDevice, IRP_MN_QUERY_DEVICE_RELATIONS, TargetDeviceRelation, STATUS_NOT_SUPPORTED, &Irp, &Handled);
    Check(Handled && Irp.Completed == 1 && Irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED &&
          Status == STATUS_DEVICE_NOT_CONNECTED,
          "a target relation query to a source display device without an adapter returns STATUS_DEVICE_NOT_CONNECTED");

    Display.Adapter = &Adapter;
    Status = Send(&SourceDevice, IRP_MN_QUERY_DEVICE_RELATIONS, BusRelations, STATUS_NOT_SUPPORTED, &Irp, &Handled);
    Check(Handled && Irp.Completed == 1 && Irp.IoStatus.Status == STATUS_NOT_SUPPORTED && Status == STATUS_NOT_SUPPORTED,
          "a bus relation query to a source display device returns the status it was completed with");

    Status = Send(&SourceDevice, IRP_MN_QUERY_CAPABILITIES, BusRelations, STATUS_NOT_SUPPORTED, &Irp, &Handled);
    Check(Handled && Irp.Completed == 1 && Status == Irp.IoStatus.Status,
          "any other PnP request to a source display device returns the status it was completed with");

    Status = Send(&BridgeDevice, IRP_MN_QUERY_CAPABILITIES, BusRelations, STATUS_NOT_SUPPORTED, &Irp, &Handled);
    Check(Handled && Irp.Completed == 1 && Status == BRIDGE_STATUS,
          "a PnP request to the display bridge still returns the bridge's status");

    Status = Send(&OtherDevice, IRP_MN_QUERY_CAPABILITIES, BusRelations, STATUS_NOT_SUPPORTED, &Irp, &Handled);
    Check(!Handled && Irp.Completed == 0 && Status == UNSET,
          "a PnP request to another device is left to the caller");

    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''

code = '\n'.join([fixture,
                  function('DxgkpSourceDisplayPnp', 'static NTSTATUS'),
                  function('DxgkDisplayDispatchPnp', 'BOOLEAN'),
                  harness])
with tempfile.TemporaryDirectory() as work:
    work = pathlib.Path(work)
    (work / 'test.c').write_text(code)
    subprocess.run([args.cc, '-O1', '-w', str(work / 'test.c'), '-o', str(work / 'test')], check=True)
    result = subprocess.run([str(work / 'test')])
raise SystemExit(result.returncode)
