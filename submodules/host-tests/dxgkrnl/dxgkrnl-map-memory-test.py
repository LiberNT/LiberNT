#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Kernel-mode MapMemory accepts ranges outside adapter resources while user-mode mappings still require an assigned range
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
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/adapter_map_core.c').read_text()

match = re.search(r'(?ms)^BOOLEAN\nDxgkAdapterMapRangeAssigned\(.*?^\}\n', source)
if not match:
    raise RuntimeError('DxgkAdapterMapRangeAssigned not found in adapter_map_core.c')

fixture = r'''
#include <stdio.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef unsigned long long ULONGLONG;
typedef long long LONGLONG;
typedef struct { LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef struct {
    UCHAR Type, Flags;
    union {
        struct { PHYSICAL_ADDRESS Start; ULONG Length; } Port;
        struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory;
        struct { ULONG Data[3]; } DevicePrivate;
        struct { ULONG DataSize; } DeviceSpecificData;
        struct { ULONG Length40; } Memory40;
        struct { ULONG Length48; } Memory48;
        struct { ULONG Length64; } Memory64;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { USHORT Version, Revision; ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[4]; } CM_PARTIAL_RESOURCE_LIST;
typedef struct { CM_PARTIAL_RESOURCE_LIST PartialResourceList; } CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;
typedef struct { ULONG Count; CM_FULL_RESOURCE_DESCRIPTOR List[2]; } CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;
#define TRUE 1
#define FALSE 0
#define NULL ((void *)0)
#define _In_
#define _In_opt_
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define CmResourceTypePort 1
#define CmResourceTypeMemory 2
#define CmResourceTypeMemoryLarge 3
#define CmResourceTypeDevicePrivate 7
#define CmResourceTypeDeviceSpecific 5
#define CM_RESOURCE_PORT_IO 1
#define CM_RESOURCE_MEMORY_LARGE 0x0E00
#define CM_RESOURCE_MEMORY_LARGE_40 0x0200
#define CM_RESOURCE_MEMORY_LARGE_48 0x0400
#define CM_RESOURCE_MEMORY_LARGE_64 0x0800
static PCM_PARTIAL_RESOURCE_DESCRIPTOR
CmiGetNextPartialDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR D)
{
    if (D->Type == CmResourceTypeDeviceSpecific)
        return (PCM_PARTIAL_RESOURCE_DESCRIPTOR)((unsigned char *)(D + 1) + D->u.DeviceSpecificData.DataSize);
    return D + 1;
}
static PCM_FULL_RESOURCE_DESCRIPTOR
CmiGetNextResourceDescriptor(PCM_FULL_RESOURCE_DESCRIPTOR D)
{
    return (PCM_FULL_RESOURCE_DESCRIPTOR)CmiGetNextPartialDescriptor(
        &D->PartialResourceList.PartialDescriptors[D->PartialResourceList.Count - 1]);
}
'''

harness = r'''
static int Failures;
static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

int main(void)
{
    CM_RESOURCE_LIST Resources = { 0 };
    PHYSICAL_ADDRESS Vbios, Assigned, Negative, Overflow;
    CM_PARTIAL_RESOURCE_DESCRIPTOR *Memory;

    Resources.Count = 1;
    Resources.List[0].PartialResourceList.Count = 1;
    Memory = &Resources.List[0].PartialResourceList.PartialDescriptors[0];
    Memory->Type = CmResourceTypeMemory;
    Memory->u.Memory.Start.QuadPart = 0xC0000000ULL;
    Memory->u.Memory.Length = 0x10000000;

    Vbios.QuadPart = 0xC0000;
    Assigned.QuadPart = 0xC0000000ULL;
    Negative.QuadPart = -1;
    Overflow.QuadPart = MAXULONGLONG;

    Check(DxgkAdapterMapRangeAssigned(&Resources, Vbios, 0x40, FALSE, FALSE),
          "kernel-mode mapping of the VBIOS range is allowed");
    Check(!DxgkAdapterMapRangeAssigned(NULL, Vbios, 0x40, FALSE, FALSE),
          "a kernel-mode mapping with no resources still needs a valid adapter");
    Check(!DxgkAdapterMapRangeAssigned(&Resources, Negative, 0x40, FALSE, FALSE),
          "a negative physical address is rejected");
    Check(!DxgkAdapterMapRangeAssigned(&Resources, Overflow, 0x40, FALSE, FALSE),
          "an overflowing range is rejected");
    Check(!DxgkAdapterMapRangeAssigned(&Resources, Vbios, 0x40, FALSE, TRUE),
          "user-mode mapping outside the assigned resources is rejected");
    Check(DxgkAdapterMapRangeAssigned(&Resources, Assigned, 0x40, FALSE, TRUE),
          "user-mode mapping inside the assigned resources is allowed");

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

program = fixture + match.group(0) + '\n'
program += harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.c'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(program)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(binary), str(path)], check=True)
    result = subprocess.run([str(binary)])
    raise SystemExit(result.returncode)
