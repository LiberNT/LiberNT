#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     The loader records the PCI location of the controller that owns the console GOP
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
source = (pathlib.Path(args.root) / 'bootloader/uefi/platform.c').read_text()

match = re.search(r'(?ms)^static\nVOID\nFwGetGopPciLocation\(.*?^\}\n', source)
if not match:
    raise RuntimeError('FwGetGopPciLocation not found in bootloader/uefi/platform.c')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char UINT8;
typedef unsigned int ULONG, UINT32;
typedef size_t UINTN;
typedef intptr_t INTN;
typedef UINTN EFI_STATUS;
typedef void* EFI_HANDLE;
#define VOID void
#define TRUE 1
#define FALSE 0
#define EFIAPI
#define _In_
#define _Inout_
#define EFI_SUCCESS 0
#define EFI_NOT_FOUND (((UINTN)1 << (sizeof(UINTN) * 8 - 1)) | 14)
#define EFI_ERROR(Status) ((INTN)(Status) < 0)
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); abort(); } } while (0)
typedef struct { UINT32 Data1; unsigned short Data2, Data3; UINT8 Data4[8]; } EFI_GUID;
typedef enum { AllHandles, ByRegisterNotify, ByProtocol } EFI_LOCATE_SEARCH_TYPE;
typedef struct { UINT8 Type, SubType, Length[2]; } EFI_DEVICE_PATH_PROTOCOL;
typedef struct { int Unused; } EFI_GRAPHICS_OUTPUT_PROTOCOL;
typedef struct _EFI_PCI_IO_PROTOCOL EFI_PCI_IO_PROTOCOL;
struct _EFI_PCI_IO_PROTOCOL
{
    EFI_STATUS (EFIAPI* GetLocation)(EFI_PCI_IO_PROTOCOL*, UINTN*, UINTN*, UINTN*, UINTN*);
};
typedef struct
{
    EFI_STATUS (EFIAPI* HandleProtocol)(EFI_HANDLE, EFI_GUID*, VOID**);
    EFI_STATUS (EFIAPI* LocateHandleBuffer)(EFI_LOCATE_SEARCH_TYPE, EFI_GUID*, VOID*, UINTN*, EFI_HANDLE**);
    EFI_STATUS (EFIAPI* LocateDevicePath)(EFI_GUID*, EFI_DEVICE_PATH_PROTOCOL**, EFI_HANDLE*);
    EFI_STATUS (EFIAPI* FreePool)(VOID*);
} EFI_BOOT_SERVICES;
typedef struct { EFI_BOOT_SERVICES* BootServices; } EFI_SYSTEM_TABLE;
typedef struct { ULONG PciLocationValid, PciSegment, PciBus, PciDevice, PciFunction; } CM_FRAMEBUF_DEVICE_DATA, *PCM_FRAMEBUF_DEVICE_DATA;
static EFI_SYSTEM_TABLE* GlobalSystemTable;
static EFI_GUID FwGraphicsOutputGuid = { 1 };
static EFI_GUID FwDevicePathGuid = { 2 };
static EFI_GUID FwPciIoGuid = { 3 };
'''

harness = r'''
#define MAX_HANDLES 4

typedef struct
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop;
    EFI_DEVICE_PATH_PROTOCOL* Path;
} FAKE_HANDLE;

static FAKE_HANDLE Handles[MAX_HANDLES];
static UINTN HandleCount;
static EFI_STATUS LocateHandleStatus;
static EFI_DEVICE_PATH_PROTOCOL GpuPath[2];
static EFI_DEVICE_PATH_PROTOCOL VirtualPath[1];
static EFI_PCI_IO_PROTOCOL PciIo;
static UINTN Location[4];
static int PciIoLookups;
static int Allocations;
static int Frees;

static EFI_STATUS EFIAPI FakeLocateHandleBuffer(EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID* Guid, VOID* Key, UINTN* Count,
                                                EFI_HANDLE** Buffer)
{
    EFI_HANDLE* List;
    UINTN i;

    (void)Key;
    if (Type != ByProtocol || Guid != &FwGraphicsOutputGuid)
        abort();
    if (EFI_ERROR(LocateHandleStatus))
        return LocateHandleStatus;

    List = malloc(sizeof(EFI_HANDLE) * (HandleCount ? HandleCount : 1));
    for (i = 0; i < HandleCount; i++)
        List[i] = &Handles[i];
    Allocations++;
    *Count = HandleCount;
    *Buffer = List;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeFreePool(VOID* Buffer)
{
    Frees++;
    free(Buffer);
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeHandleProtocol(EFI_HANDLE Handle, EFI_GUID* Guid, VOID** Interface)
{
    FAKE_HANDLE* Fake = Handle;

    if (Handle == (EFI_HANDLE)&PciIo)
    {
        if (Guid != &FwPciIoGuid)
            return EFI_NOT_FOUND;
        PciIoLookups++;
        *Interface = &PciIo;
        return EFI_SUCCESS;
    }
    if (Guid == &FwGraphicsOutputGuid && Fake->Gop)
    {
        *Interface = Fake->Gop;
        return EFI_SUCCESS;
    }
    if (Guid == &FwDevicePathGuid && Fake->Path)
    {
        *Interface = Fake->Path;
        return EFI_SUCCESS;
    }
    return EFI_NOT_FOUND;
}

static EFI_STATUS EFIAPI FakeLocateDevicePath(EFI_GUID* Guid, EFI_DEVICE_PATH_PROTOCOL** Path, EFI_HANDLE* Device)
{
    if (Guid != &FwPciIoGuid)
        abort();
    if (*Path != GpuPath)
        return EFI_NOT_FOUND;
    *Path = &GpuPath[1];
    *Device = (EFI_HANDLE)&PciIo;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeGetLocation(EFI_PCI_IO_PROTOCOL* This, UINTN* Segment, UINTN* Bus, UINTN* Device, UINTN* Function)
{
    if (This != &PciIo)
        abort();
    *Segment = Location[0];
    *Bus = Location[1];
    *Device = Location[2];
    *Function = Location[3];
    return EFI_SUCCESS;
}

static int Failures;

static void Check(int Condition, const char* Case, const char* What)
{
    if (!Condition)
    {
        printf("FAIL %s: %s\n", Case, What);
        Failures++;
    }
}

static void Reset(UINTN Segment, UINTN Bus, UINTN Device, UINTN Function)
{
    memset(Handles, 0, sizeof(Handles));
    HandleCount = 0;
    LocateHandleStatus = EFI_SUCCESS;
    Location[0] = Segment;
    Location[1] = Bus;
    Location[2] = Device;
    Location[3] = Function;
    PciIoLookups = 0;
    Allocations = 0;
    Frees = 0;
}

static void Expect(const char* Case, EFI_GRAPHICS_OUTPUT_PROTOCOL* Console, int Valid, ULONG Segment, ULONG Bus, ULONG Device,
                   ULONG Function)
{
    CM_FRAMEBUF_DEVICE_DATA Data;

    memset(&Data, 0, sizeof(Data));
    FwGetGopPciLocation(Console, &Data);
    Check(Allocations == Frees, Case, "the handle buffer is freed");
    Check((Data.PciLocationValid != 0) == Valid, Case, Valid ? "the location is recorded" : "no location is recorded");
    if (Valid)
    {
        Check(Data.PciSegment == Segment && Data.PciBus == Bus && Data.PciDevice == Device && Data.PciFunction == Function,
              Case, "the location is the PCI I/O protocol's");
    }
    else
    {
        Check(Data.PciSegment == 0 && Data.PciBus == 0 && Data.PciDevice == 0 && Data.PciFunction == 0,
              Case, "a rejected location leaves the fields zero");
    }
}

int main(void)
{
    EFI_BOOT_SERVICES BootServices = { FakeHandleProtocol, FakeLocateHandleBuffer, FakeLocateDevicePath, FakeFreePool };
    EFI_SYSTEM_TABLE SystemTable = { &BootServices };
    EFI_GRAPHICS_OUTPUT_PROTOCOL IntelGop, NvidiaGop, VirtualGop;

    GlobalSystemTable = &SystemTable;
    PciIo.GetLocation = FakeGetLocation;

    /* Meteor Lake mini PC: console on the iGPU at 00:02.0, a second GOP on the OCuLink GPU. */
    Reset(0, 0, 2, 0);
    Handles[0].Gop = &NvidiaGop;
    Handles[0].Path = VirtualPath;
    Handles[1].Gop = &IntelGop;
    Handles[1].Path = GpuPath;
    HandleCount = 2;
    Expect("console GOP on the iGPU", &IntelGop, 1, 0, 0, 2, 0);
    Check(PciIoLookups == 1, "console GOP on the iGPU", "only the console GOP's controller is queried");

    Reset(0, 0x55, 0, 0);
    Handles[0].Gop = &NvidiaGop;
    Handles[0].Path = GpuPath;
    HandleCount = 1;
    Expect("console GOP behind a root port", &NvidiaGop, 1, 0, 0x55, 0, 0);

    Reset(0, 0, 2, 0);
    Handles[0].Gop = &NvidiaGop;
    Handles[0].Path = GpuPath;
    HandleCount = 1;
    Expect("console GOP not published on a handle", &IntelGop, 0, 0, 0, 0, 0);

    Reset(0, 0, 2, 0);
    Handles[0].Gop = &VirtualGop;
    Handles[0].Path = VirtualPath;
    HandleCount = 1;
    Expect("console GOP without a PCI controller", &VirtualGop, 0, 0, 0, 0, 0);

    Reset(0, 0, 2, 0);
    Handles[0].Gop = &IntelGop;
    HandleCount = 1;
    Expect("console GOP without a device path", &IntelGop, 0, 0, 0, 0, 0);

    Reset(0, 0, 32, 0);
    Handles[0].Gop = &IntelGop;
    Handles[0].Path = GpuPath;
    HandleCount = 1;
    Expect("device number out of range", &IntelGop, 0, 0, 0, 0, 0);

    Reset(0, 0, 2, 8);
    Handles[0].Gop = &IntelGop;
    Handles[0].Path = GpuPath;
    HandleCount = 1;
    Expect("function number out of range", &IntelGop, 0, 0, 0, 0, 0);

    Reset(0, 0x100, 0, 0);
    Handles[0].Gop = &IntelGop;
    Handles[0].Path = GpuPath;
    HandleCount = 1;
    Expect("bus number out of range", &IntelGop, 0, 0, 0, 0, 0);

    Reset(0x10000, 0, 2, 0);
    Handles[0].Gop = &IntelGop;
    Handles[0].Path = GpuPath;
    HandleCount = 1;
    Expect("segment out of range", &IntelGop, 0, 0, 0, 0, 0);

    Reset(1, 0, 2, 0);
    Handles[0].Gop = &IntelGop;
    Handles[0].Path = GpuPath;
    HandleCount = 1;
    Expect("second segment", &IntelGop, 1, 1, 0, 2, 0);

    Reset(0, 0, 2, 0);
    LocateHandleStatus = EFI_NOT_FOUND;
    Expect("no GOP handles", &IntelGop, 0, 0, 0, 0, 0);
    Check(Allocations == 0 && Frees == 0, "no GOP handles", "nothing is freed when nothing was allocated");

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as work:
    program = pathlib.Path(work) / 'gop-pci-location'
    unit = pathlib.Path(work) / 'gop-pci-location.c'
    unit.write_text(fixture + match.group(0) + harness)
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-g', '-O1', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', str(unit), '-o', str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
