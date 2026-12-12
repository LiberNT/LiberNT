#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A PnP request to a display beside the first one returns the status it was completed with
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/display.c').read_text()


def extract(prefix, name):
    match = re.search(r'(?ms)^' + prefix + r'\n' + name + r'\(.*?^\}\n', source)
    if not match:
        raise RuntimeError(name + ' not found in display.c')
    return match.group(0) + '\n'


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG;
typedef int NTSTATUS, *PNTSTATUS;
typedef void VOID, *PVOID;
typedef unsigned long ULONG_PTR;
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define PAGED_CODE()
#define Executive 0
#define KernelMode 0
#define PagedPool 0
#define TAG_DXGK_DISPLAY 0
#define IO_NO_INCREMENT 0
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_CONNECTED ((NTSTATUS)0xC000009D)
#define IRP_MN_START_DEVICE 0x00
#define IRP_MN_QUERY_DEVICE_RELATIONS 0x07
#define POISON ((NTSTATUS)0xFFFF8180)
typedef enum { BusRelations, EjectionRelations, PowerRelations, RemovalRelations, TargetDeviceRelation } DEVICE_RELATION_TYPE;
typedef struct { int References; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;
typedef struct { unsigned char MinorFunction; struct { struct { DEVICE_RELATION_TYPE Type; } QueryDeviceRelations; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; IO_STACK_LOCATION Stack; int Completions; } IRP, *PIRP;
typedef struct { PDEVICE_OBJECT PhysicalDeviceObject; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { int Mutex; PDXGKRNL_ADAPTER Adapter; } DXGKP_SOURCE_DISPLAY, *PDXGKP_SOURCE_DISPLAY;
static int Failures, MutexDepth, BridgeCalls;
static BOOLEAN FailAllocation;
static DEVICE_OBJECT SourceDevice, BridgeDevice, OtherDevice, AdapterDevice;
static DXGKRNL_ADAPTER TheAdapter = { &AdapterDevice };
static DXGKP_SOURCE_DISPLAY TheDisplay;
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Stack; }
static void IoCompleteRequest(PIRP Irp, int Boost) { (void)Boost; Irp->Completions++; }
static void ObReferenceObject(PDEVICE_OBJECT Object) { Object->References++; }
static PVOID ExAllocatePoolWithTag(int Type, size_t Size, ULONG Tag) { (void)Type; (void)Tag; return FailAllocation ? NULL : malloc(Size); }
static NTSTATUS KeWaitForSingleObject(int *m, int r, int mode, BOOLEAN a, PVOID t) { (void)m; (void)r; (void)mode; (void)a; (void)t; MutexDepth++; return 0; }
static int KeReleaseMutex(int *m, BOOLEAN w) { (void)m; (void)w; MutexDepth--; return 0; }
static PDXGKP_SOURCE_DISPLAY DxgkpSourceDisplayFromDevice(PDEVICE_OBJECT Device) { return Device == &SourceDevice ? &TheDisplay : NULL; }
static PVOID DxgkpDisplayBridgeFromDevice(PDEVICE_OBJECT Device) { return Device == &BridgeDevice ? Device : NULL; }
static NTSTATUS DxgkpDisplayPnpDispatch(PDEVICE_OBJECT Device, PIRP Irp) { (void)Device; (void)Irp; BridgeCalls++; return STATUS_PENDING; }
'''

harness = r'''
static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

static PDEVICE_RELATIONS Send(unsigned char Minor, DEVICE_RELATION_TYPE Type, NTSTATUS Expected, const char *What)
{
    IRP Irp = { { STATUS_NOT_SUPPORTED, 0 }, { Minor, { { Type } } }, 0 };
    NTSTATUS Status = POISON;

    Check(DxgkDisplayDispatchPnp(&SourceDevice, &Irp, &Status) == TRUE, "the display takes the request");
    if (Status != Expected)
    {
        printf("FAIL %s: returned 0x%08x, expected 0x%08x\n", What, (ULONG)Status, (ULONG)Expected);
        Failures++;
    }
    Check(Irp.IoStatus.Status == Expected, "the request is completed with the expected status");
    Check(Irp.Completions == 1, "the request is completed once");
    Check(MutexDepth == 0, "the display's mutex is released");
    return (PDEVICE_RELATIONS)Irp.IoStatus.Information;
}

int main(void)
{
    PDEVICE_RELATIONS Relations;
    NTSTATUS Status = POISON;
    IRP Irp = { 0 };

    TheDisplay.Adapter = &TheAdapter;
    Relations = Send(IRP_MN_QUERY_DEVICE_RELATIONS, TargetDeviceRelation, STATUS_SUCCESS, "target relation");
    Check(Relations != NULL && Relations->Count == 1 && Relations->Objects[0] == &AdapterDevice &&
          AdapterDevice.References == 1, "the target is the adapter, referenced once");
    free(Relations);
    Check(Send(IRP_MN_QUERY_DEVICE_RELATIONS, BusRelations, STATUS_NOT_SUPPORTED, "other relation") == NULL,
          "another relation returns nothing");
    Check(Send(IRP_MN_START_DEVICE, BusRelations, STATUS_SUCCESS, "other request") == NULL, "another request returns nothing");

    FailAllocation = TRUE;
    Check(Send(IRP_MN_QUERY_DEVICE_RELATIONS, TargetDeviceRelation, STATUS_INSUFFICIENT_RESOURCES, "no memory") == NULL,
          "a failed allocation returns nothing");
    FailAllocation = FALSE;
    TheDisplay.Adapter = NULL;
    Check(Send(IRP_MN_QUERY_DEVICE_RELATIONS, TargetDeviceRelation, STATUS_DEVICE_NOT_CONNECTED, "withdrawn display") == NULL,
          "a withdrawn display returns nothing");
    Check(AdapterDevice.References == 1, "a failed request takes no reference");

    Check(DxgkDisplayDispatchPnp(&BridgeDevice, &Irp, &Status) == TRUE && Status == STATUS_PENDING && BridgeCalls == 1,
          "the first display returns the status of its own handler");
    Check(DxgkDisplayDispatchPnp(&OtherDevice, &Irp, &Status) == FALSE && BridgeCalls == 1, "another device is not taken");

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

program = fixture
program += extract('static NTSTATUS', 'DxgkpSourceDisplayPnp')
program += extract('BOOLEAN', 'DxgkDisplayDispatchPnp')
program += harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.c'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(program)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(binary), str(path)], check=True)
    sys.exit(subprocess.run([str(binary)]).returncode)
