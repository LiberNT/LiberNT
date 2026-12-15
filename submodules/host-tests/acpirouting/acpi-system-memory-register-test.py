# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that ACPI reads and writes of system memory registers go through a mapping
# COPYRIGHT:   Copyright 2026 LiberNT
#
# ACPICA's AcpiHwRead and AcpiHwWrite pass a GAS register in system memory to AcpiOsReadMemory and
# AcpiOsWriteMemory with its physical address. The test builds both from osl.c. The register page has a
# physical address the test process cannot read (0xFED00000), and MmMapIoSpace maps it to a buffer, only at
# IRQL <= DISPATCH_LEVEL. Each case runs in its own process, so that a dereference of the physical address
# counts as a failure.
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
osl = (pathlib.Path(args.root) / 'drivers/bus/acpi/osl.c').read_text(encoding='latin-1')


def function(name, required=True):
    match = re.search(r'(?ms)^(?:static\n|static )?[A-Z_][A-Za-z0-9_ *]*\n' + name + r' ?\(.*?^\}\n', osl)
    if not match:
        if required:
            raise SystemExit('missing ' + name)
        return ''
    return match.group(0)


def block(pattern):
    match = re.search(pattern, osl)
    return match.group(0) if match else ''


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define PAGE_SIZE 4096
#define PAGE_ALIGN(p) ((PVOID)((uintptr_t)(p) & ~(uintptr_t)(PAGE_SIZE - 1)))
#define DISPATCH_LEVEL 2
#define HIGH_LEVEL 15
#define MmNonCached 0
#define AE_OK 0
#define AE_NO_MEMORY 4
#define AE_BAD_PARAMETER 0x1001
#define _WIN64 1
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN, KIRQL;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG, UINT32, ACPI_STATUS;
typedef int32_t LONG;
typedef uint64_t ULONGLONG, *PULONGLONG, ULONG64, *PULONG64, UINT64, ACPI_PHYSICAL_ADDRESS;
typedef uintptr_t ULONG_PTR, KSPIN_LOCK;
typedef void *PVOID;
typedef union { ULONGLONG QuadPart; } PHYSICAL_ADDRESS;
#define InterlockedCompareExchange(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define READ_REGISTER_UCHAR(r) (*(volatile UCHAR *)(r))
#define READ_REGISTER_USHORT(r) (*(volatile USHORT *)(r))
#define READ_REGISTER_ULONG(r) (*(volatile ULONG *)(r))
#define READ_REGISTER_ULONG64(r) (*(volatile ULONG64 *)(r))
#define WRITE_REGISTER_UCHAR(r, v) (*(volatile UCHAR *)(r) = (v))
#define WRITE_REGISTER_USHORT(r, v) (*(volatile USHORT *)(r) = (v))
#define WRITE_REGISTER_ULONG(r, v) (*(volatile ULONG *)(r) = (v))
#define WRITE_REGISTER_ULONG64(r, v) (*(volatile ULONG64 *)(r) = (v))

/* Two register pages: 0xFED00000 and 0xFED01000 */
#define REGISTERS 0xFED00000ULL
static UCHAR Device[2][PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static KIRQL Irql;
static int Maps, Unmaps, MapsAboveDispatch;
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Old) { *Old = Irql; Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old) { Irql = Old; }
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Address, size_t Length, int Cache)
{
    if (Irql > DISPATCH_LEVEL)
        MapsAboveDispatch++;
    if (Address.QuadPart < REGISTERS || Address.QuadPart + Length > REGISTERS + sizeof(Device))
        return NULL;
    Maps++;
    return &Device[0][0] + (Address.QuadPart - REGISTERS);
}
static void MmUnmapIoSpace(PVOID Base, size_t Length) { Unmaps++; }
'''

harness = r'''
static int Case(int Which)
{
    UINT64 Value = 0;
    ULONG64 Pattern = 0x8877665544332211ULL;

    memcpy(&Device[0][0x40], &Pattern, sizeof(Pattern));
    switch (Which)
    {
    case 0: return AcpiOsReadMemory(REGISTERS + 0x40, &Value, 8) == AE_OK && Value == 0x11;
    case 1: return AcpiOsReadMemory(REGISTERS + 0x40, &Value, 16) == AE_OK && Value == 0x2211;
    case 2: return AcpiOsReadMemory(REGISTERS + 0x40, &Value, 32) == AE_OK && Value == 0x44332211;
    case 3: return AcpiOsReadMemory(REGISTERS + 0x40, &Value, 64) == AE_OK && Value == Pattern;
    case 4: return AcpiOsWriteMemory(REGISTERS + 0x80, 0xA5, 8) == AE_OK && Device[0][0x80] == 0xA5;
    case 5: return AcpiOsWriteMemory(REGISTERS + 0x80, 0xBEEF, 16) == AE_OK && *(USHORT *)&Device[0][0x80] == 0xBEEF;
    case 6: return AcpiOsWriteMemory(REGISTERS + 0x80, 0xDEADBEEF, 32) == AE_OK && *(ULONG *)&Device[0][0x80] == 0xDEADBEEF;
    case 7: return AcpiOsWriteMemory(REGISTERS + 0x80, Pattern, 64) == AE_OK && !memcmp(&Device[0][0x80], &Pattern, 8);
    case 8:
        /* The SCI handler reads a register of a page used at PASSIVE_LEVEL */
        if (AcpiOsWriteMemory(REGISTERS + 0x10, 0, 32) != AE_OK)
            return 0;
        Maps = 0;
        Irql = HIGH_LEVEL;
        return AcpiOsReadMemory(REGISTERS + 0x40, &Value, 32) == AE_OK && Value == 0x44332211 &&
               Maps == 0 && MapsAboveDispatch == 0;
    case 9:
        /* A page nobody used before cannot be mapped above DISPATCH_LEVEL */
        Irql = HIGH_LEVEL;
        return AcpiOsReadMemory(REGISTERS + PAGE_SIZE, &Value, 32) != AE_OK && MapsAboveDispatch == 0;
    case 10:
        return AcpiOsReadMemory(REGISTERS + 0x40, &Value, 24) == AE_BAD_PARAMETER &&
               AcpiOsWriteMemory(REGISTERS + 0x40, 0, 24) == AE_BAD_PARAMETER;
    }
    return 0;
}

int main(void)
{
    static const char *What[] = {
        "an 8-bit read returns the register",
        "a 16-bit read returns the register",
        "a 32-bit read returns the register",
        "a 64-bit read returns the register",
        "an 8-bit write reaches the register",
        "a 16-bit write reaches the register",
        "a 32-bit write reaches the register",
        "a 64-bit write reaches the register",
        "a read above DISPATCH_LEVEL uses the mapping made at PASSIVE_LEVEL",
        "a read above DISPATCH_LEVEL of a page never used fails without mapping it",
        "a bad width fails",
    };
    int Which, Status, Failures = 0;
    pid_t Pid;

    for (Which = 0; Which < 11; Which++)
    {
        fflush(stdout);
        Pid = fork();
        if (!Pid)
            _exit(Case(Which) ? 0 : 1);
        waitpid(Pid, &Status, 0);
        if (WIFEXITED(Status) && WEXITSTATUS(Status) == 0)
            printf("ok   %s\n", What[Which]);
        else
        {
            Failures++;
            printf("FAIL %s%s\n", What[Which], WIFSIGNALED(Status) ? ": the physical address was dereferenced" : "");
        }
    }
    printf("checks: %d failures: %d\n", Which, Failures);
    return Failures != 0;
}
'''

code = '\n'.join([fixture,
                  block(r'(?m)^#define ACPI_OSL_REGISTER_PAGES .*$'),
                  block(r'(?ms)^typedef struct _ACPI_OSL_REGISTER_PAGE\n\{.*?^\} .*?;\n'),
                  block(r'(?ms)^static ACPI_OSL_REGISTER_PAGE .*?^static KSPIN_LOCK AcpiOslRegisterPageLock;\n'),
                  function('AcpiOslFindRegisterPage', False),
                  function('AcpiOslMapRegister', False),
                  function('AcpiOslUnmapRegister', False),
                  function('AcpiOsReadMemory'),
                  function('AcpiOsWriteMemory'),
                  harness])
with tempfile.TemporaryDirectory() as work:
    work = pathlib.Path(work)
    (work / 'test.c').write_text(code)
    subprocess.run([args.cc, '-O1', '-w', '-Werror=implicit-function-declaration', str(work / 'test.c'), '-o', str(work / 'test')],
                   check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
