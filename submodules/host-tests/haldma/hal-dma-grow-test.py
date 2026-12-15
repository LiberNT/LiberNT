#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Growing the master adapter's map buffers never writes past its map register array
# COPYRIGHT:   Copyright 2026 LiberNT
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
source = (pathlib.Path(args.root) / 'hal/halx86/generic/dma.c').read_text()

helpers = re.findall(r'(?ms)^static\n(?:FORCEINLINE\n)?\w+\nHalpMapRegister\w*\(.*?^\}\n', source)
function = re.search(r'(?ms)^BOOLEAN\nNTAPI\nHalpGrowMapBuffers\(.*?^\}\n', source)
if not function:
    print('FAIL: HalpGrowMapBuffers not found in dma.c')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef unsigned char UCHAR, BOOLEAN, KIRQL;
typedef unsigned int ULONG;
typedef int LONG;
typedef uint64_t ULONG64, ULONGLONG, ULONG_PTR, SIZE_T, KSPIN_LOCK;
typedef void VOID, *PVOID;
typedef union { struct { ULONG LowPart; LONG HighPart; }; long long QuadPart; } PHYSICAL_ADDRESS;
typedef enum { MmNonCached } MEMORY_CACHING_TYPE;
typedef struct { ULONG SizeOfBitMap; ULONG *Buffer; } RTL_BITMAP, *PRTL_BITMAP;
typedef struct { PVOID VirtualAddress; PHYSICAL_ADDRESS PhysicalAddress; ULONG Counter; } ROS_MAP_REGISTER_ENTRY, *PROS_MAP_REGISTER_ENTRY;
typedef struct
{
    KSPIN_LOCK SpinLock;
    BOOLEAN MasterDevice, Dma32BitAddresses, Dma64BitAddresses;
    ULONG NumberOfMapRegisters;
    PROS_MAP_REGISTER_ENTRY MapRegisterBase;
    PRTL_BITMAP MapRegisters;
} ADAPTER_OBJECT, *PADAPTER_OBJECT;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define IN
#define OUT
#define NULL ((void *)0)
#define PAGE_SIZE 0x1000
#define PAGE_SHIFT 12
#define BYTES_TO_PAGES(Size) (((Size) >> PAGE_SHIFT) + (((Size) & (PAGE_SIZE - 1)) != 0))
#define MAX_MAP_REGISTERS 64
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
static int Failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL: %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)
#define ASSERT(x) CHECK(x)
#define VA_BASE 0x100000000000ULL
static BOOLEAN HalpEisaDma;
static PHYSICAL_ADDRESS HalpMapBufferPhysicalAddress;
static ULONG HalpMapBufferSize;
static uint64_t NextPhysical;
static int Allocations, Frees;
static PHYSICAL_ADDRESS HalpGetAdapterMaximumPhysicalAddress(PADAPTER_OBJECT Adapter)
{ PHYSICAL_ADDRESS Address; (void)Adapter; Address.QuadPart = 0xFFFFFFFF; return Address; }
static PVOID MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE Type)
{ (void)Bytes; (void)Low; (void)High; (void)Boundary; (void)Type; Allocations++; return (PVOID)(uintptr_t)(VA_BASE + NextPhysical); }
static VOID MmFreeContiguousMemorySpecifyCache(PVOID Base, SIZE_T Bytes, MEMORY_CACHING_TYPE Type)
{ (void)Bytes; (void)Type; CHECK((uintptr_t)Base == VA_BASE + NextPhysical); Frees++; }
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Bytes, MEMORY_CACHING_TYPE Type) { (void)Address; (void)Bytes; (void)Type; return NULL; }
static VOID MmUnmapIoSpace(PVOID Base, SIZE_T Bytes) { (void)Base; (void)Bytes; CHECK(!"no map buffer was mapped"); }
static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Base) { PHYSICAL_ADDRESS Address; Address.QuadPart = (long long)((uintptr_t)Base - VA_BASE); return Address; }
static VOID KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Old) { CHECK(*Lock == 0); *Lock = 1; *Old = 0; }
static VOID KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old) { (void)Old; CHECK(*Lock == 1); *Lock = 0; }
static VOID RtlClearBit(PRTL_BITMAP Bitmap, ULONG Bit)
{ CHECK(Bit < Bitmap->SizeOfBitMap); if (Bit < Bitmap->SizeOfBitMap) Bitmap->Buffer[Bit / 32] &= ~(1u << (Bit % 32)); }
''' + ''.join(helpers) + function.group(0) + r'''
#define GUARD 4
static ROS_MAP_REGISTER_ENTRY Storage[MAX_MAP_REGISTERS + GUARD];
static ULONG Bits[2 + 1];
static RTL_BITMAP Bitmap;
static ADAPTER_OBJECT Adapter;

/* the array holds Used entries, one contiguous run ending at Last */
static void Prepare(ULONG Used, uint64_t Last, BOOLEAN Dma32)
{
    ULONG Index;
    memset(Storage, 0xA5, sizeof(Storage));
    memset(Storage, 0, MAX_MAP_REGISTERS * sizeof(ROS_MAP_REGISTER_ENTRY));
    Bits[0] = Bits[1] = 0xFFFFFFFF;
    Bits[2] = 0x5A5A5A5A;
    Bitmap.SizeOfBitMap = MAX_MAP_REGISTERS;
    Bitmap.Buffer = Bits;
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.MasterDevice = TRUE;
    Adapter.Dma32BitAddresses = Dma32;
    Adapter.MapRegisterBase = Storage;
    Adapter.MapRegisters = &Bitmap;
    for (Index = 0; Index < Used; Index++)
    {
        Storage[Index].PhysicalAddress.QuadPart = (long long)(Last - (uint64_t)(Used - 1 - Index) * PAGE_SIZE);
        Storage[Index].VirtualAddress = (PVOID)(uintptr_t)(VA_BASE + Storage[Index].PhysicalAddress.QuadPart);
        RtlClearBit(&Bitmap, Index);
    }
    Adapter.NumberOfMapRegisters = Used;
    Allocations = Frees = 0;
}

static int GuardIntact(void)
{
    ROS_MAP_REGISTER_ENTRY Pattern[GUARD];
    memset(Pattern, 0xA5, sizeof(Pattern));
    return !memcmp(&Storage[MAX_MAP_REGISTERS], Pattern, sizeof(Pattern)) && Bits[2] == 0x5A5A5A5A;
}

int main(void)
{
    BOOLEAN Grown;

    /* 63 entries used; one more page that does not follow the last one needs a free entry before it */
    Prepare(63, 0x01c4c000, TRUE);
    NextPhysical = 0x11e92000;
    Grown = HalpGrowMapBuffers(&Adapter, PAGE_SIZE);
    CHECK(GuardIntact());
    CHECK(Adapter.NumberOfMapRegisters <= MAX_MAP_REGISTERS);
    CHECK(!Grown);
    CHECK(Adapter.NumberOfMapRegisters == 63);
    CHECK(Frees == Allocations);

    /* the same page following the last one fills the array exactly */
    Prepare(63, 0x01c4c000, TRUE);
    NextPhysical = 0x01c4d000;
    Grown = HalpGrowMapBuffers(&Adapter, PAGE_SIZE);
    CHECK(GuardIntact());
    CHECK(Grown);
    CHECK(Adapter.NumberOfMapRegisters == MAX_MAP_REGISTERS);
    CHECK(Storage[63].PhysicalAddress.QuadPart == 0x01c4d000);
    CHECK(Frees == 0);

    /* a run that crosses 64 KB on an ISA-limited adapter needs a free entry inside it */
    Prepare(60, 0x0100c000, FALSE);
    NextPhysical = 0x0100d000;
    Grown = HalpGrowMapBuffers(&Adapter, 4 * PAGE_SIZE);
    CHECK(GuardIntact());
    CHECK(Adapter.NumberOfMapRegisters <= MAX_MAP_REGISTERS);
    CHECK(!Grown);
    CHECK(Adapter.NumberOfMapRegisters == 60);
    CHECK(Frees == Allocations);

    /* with one entry less in use the same run fits, its free entry included */
    Prepare(59, 0x0100c000, FALSE);
    NextPhysical = 0x0100d000;
    Grown = HalpGrowMapBuffers(&Adapter, 4 * PAGE_SIZE);
    CHECK(GuardIntact());
    CHECK(Grown);
    CHECK(Adapter.NumberOfMapRegisters == MAX_MAP_REGISTERS);
    CHECK(Storage[63].PhysicalAddress.QuadPart == 0x01010000);
    CHECK(Frees == 0);

    if (Failures)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if build.returncode:
        print(build.stdout + build.stderr)
        print('FAIL: the fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(path / 'test')], capture_output=True, text=True)
    print(run.stdout, end='')
    sys.exit(run.returncode)
