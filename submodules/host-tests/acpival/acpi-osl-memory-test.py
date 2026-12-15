# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the ACPI OS layer reaches a register in system memory through a mapping of its physical address
# COPYRIGHT:   Copyright 2026 LiberNT
#
# ACPICA calls AcpiOsReadMemory and AcpiOsWriteMemory for a FADT or GPE register in system memory, with its
# physical address. The device's registers live in a host buffer that only the MmMapIoSpace stand-in hands
# out; the physical addresses are not mapped in the test process. Each case runs in its own process.
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define PAGE_SIZE 4096
#define PAGE_ALIGN(Va) ((PVOID)((uintptr_t)(Va) & ~(uintptr_t)(PAGE_SIZE - 1)))
#define DISPATCH_LEVEL 2
#define AE_OK 0
#define AE_BAD_PARAMETER 0x1001
#define AE_BAD_ADDRESS 0x0009
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR, *PBOOLEAN;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, UINT32, ACPI_STATUS, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef int LONG;
typedef unsigned long long ULONGLONG, UINT64, ACPI_PHYSICAL_ADDRESS, *PULONGLONG;
typedef long long LONGLONG;
typedef void *PVOID;
typedef union { LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef enum { MmNonCached, MmCached } MEMORY_CACHING_TYPE;

#define DEVICE_BASE 0xFED40000ULL
#define DEVICE_PAGES 20
static UCHAR Device[DEVICE_PAGES][PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static KIRQL Irql;
static int Maps, Unmaps, MapsAboveDispatch;

static KIRQL KeGetCurrentIrql(void) { return Irql; }
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Address, size_t Length, MEMORY_CACHING_TYPE Type)
{
    ULONGLONG Offset = (ULONGLONG)Address.QuadPart - DEVICE_BASE;

    if (Irql > DISPATCH_LEVEL)
        MapsAboveDispatch++;
    if ((ULONGLONG)Address.QuadPart < DEVICE_BASE || Offset + Length > sizeof(Device))
        return NULL;
    Maps++;
    return (PUCHAR)Device + Offset;
}
static void MmUnmapIoSpace(PVOID Base, size_t Length) { Unmaps++; }
static PVOID ReadPointerAcquire(PVOID const volatile *Source) { return __atomic_load_n((PVOID *)Source, __ATOMIC_ACQUIRE); }
static void WritePointerRelease(PVOID volatile *Destination, PVOID Value) { __atomic_store_n((PVOID *)Destination, Value, __ATOMIC_RELEASE); }
static LONG ReadAcquire(LONG const volatile *Source) { return __atomic_load_n((LONG *)Source, __ATOMIC_ACQUIRE); }
static LONG InterlockedCompareExchange(LONG volatile *Destination, LONG Exchange, LONG Comparand)
{
    __atomic_compare_exchange_n((LONG *)Destination, &Comparand, Exchange, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Comparand;
}
'''

MAIN = r'''
/* Exit 0: as expected, 1: wrong value or status, 2: a mapping made above DISPATCH_LEVEL, 3: wrong number of mappings */
static int Child(int Case)
{
    UINT64 Value;
    int Page;

    memset(Device, 0, sizeof(Device));
    memcpy(&Device[0][0x10], "\x11\x22\x33\x44\x55\x66\x77\x88", 8);
    switch (Case)
    {
    case 0:
        return AcpiOsReadMemory(DEVICE_BASE + 0x10, &Value, 12) == AE_BAD_PARAMETER ? 0 : 1;
    case 1:
        if (AcpiOsReadMemory(DEVICE_BASE + 0x10, &Value, 8) != AE_OK || Value != 0x11)
            return 1;
        if (AcpiOsReadMemory(DEVICE_BASE + 0x10, &Value, 16) != AE_OK || Value != 0x2211)
            return 1;
        if (AcpiOsReadMemory(DEVICE_BASE + 0x10, &Value, 32) != AE_OK || Value != 0x44332211)
            return 1;
        if (AcpiOsReadMemory(DEVICE_BASE + 0x10, &Value, 64) != AE_OK || Value != 0x8877665544332211ULL)
            return 1;
        return 0;
    case 2:
        if (AcpiOsWriteMemory(DEVICE_BASE + PAGE_SIZE + 0x20, 0xA5A55A5A, 32) != AE_OK)
            return 1;
        return memcmp(&Device[1][0x20], "\x5A\x5A\xA5\xA5", 4) ? 1 : 0;
    case 3:
        if (AcpiOsReadMemory(DEVICE_BASE + 0x10, &Value, 32) != AE_OK)
            return 1;
        Irql = 10;
        Device[0][0x14] = 0x99;
        if (AcpiOsReadMemory(DEVICE_BASE + 0x14, &Value, 8) != AE_OK || Value != 0x99)
            return 1;
        if (MapsAboveDispatch)
            return 2;
        return Maps == 1 ? 0 : 3;
    case 4:
        Irql = 10;
        if (AcpiOsReadMemory(DEVICE_BASE + 0x10, &Value, 32) != AE_BAD_ADDRESS)
            return 1;
        return MapsAboveDispatch ? 2 : 0;
    default:
        for (Page = 0; Page < 16; Page++)
            if (AcpiOsReadMemory(DEVICE_BASE + Page * PAGE_SIZE, &Value, 8) != AE_OK)
                return 1;
        Device[16][8] = 0x5C;
        if (AcpiOsReadMemory(DEVICE_BASE + 16 * PAGE_SIZE + 8, &Value, 8) != AE_OK || Value != 0x5C)
            return 1;
        return Maps == 17 && Unmaps == 1 ? 0 : 3;
    }
}

static int Run(int Case)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child(Case));
    waitpid(Pid, &Status, 0);
    return WIFEXITED(Status) ? WEXITSTATUS(Status) : -1;
}

int main(void)
{
    int Checks = 0, Failures = 0;

#define CHECK(Ok, What) do { Checks++; if (!(Ok)) { Failures++; printf("FAIL %s\n", What); } } while (0)
    CHECK(Run(0) == 0, "an access width ACPI does not define was not refused");
    CHECK(Run(1) == 0, "a read of a register in system memory did not return the device's value at each width");
    CHECK(Run(2) == 0, "a write to a register in system memory did not reach the device");
    CHECK(Run(3) == 0, "a register read at interrupt level, after its page was mapped, did not reuse that mapping");
    CHECK(Run(4) == 0, "a register at interrupt level whose page was never mapped was not refused without mapping");
    CHECK(Run(5) == 0, "with every register mapping taken, an access did not map its page for itself and unmap it");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    signature = source.index('\n' + name + ' (' if '\n' + name + ' (' in source else '\n' + name + '(')
    start = source.rfind('\n\n', 0, signature) + 2
    return source[start:source.index('\n}\n', signature) + 3]


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (Path(options.root) / 'drivers/bus/acpi/osl.c').read_text(errors='replace').replace('\r\n', '\n')
helper = re.search(r'(?ms)^#define ACPI_OS_REGISTER_PAGES .*?\n}\n', source)
code = (PREFIX + (helper.group(0) if helper else '') + function(source, 'AcpiOsReadMemory') +
        function(source, 'AcpiOsWriteMemory') + MAIN)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
