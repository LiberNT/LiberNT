# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The PCI driver opens and closes the ACPI interface at PASSIVE_LEVEL
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def function(source: str, name: str) -> str:
    signature = source.index("\n" + name + "(VOID)\n{")
    start = source.rfind("\nstatic\n", 0, signature) + 1
    return source[start:source.index("\n}\n", signature) + 3]


parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
pci = (args.root / "drivers/bus/pci/pci.c").read_text()
state = re.search(r"\nstatic PFILE_OBJECT AcpiInterfaceFileObject.*?\nstatic FAST_MUTEX AcpiInterfaceMutex;\n", pci, re.S).group(0)

fixture = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef void VOID, *PVOID;
typedef unsigned char UCHAR, BOOLEAN, KIRQL;
typedef uint16_t USHORT;
typedef uint32_t ULONG, ACCESS_MASK;
typedef int32_t NTSTATUS;
typedef wchar_t WCHAR, *PWSTR;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { int Dummy; } FILE_OBJECT, *PFILE_OBJECT, DEVICE_OBJECT, *PDEVICE_OBJECT, GUID;
typedef struct { int Owned; KIRQL OldIrql; } FAST_MUTEX, *PFAST_MUTEX;
#define TRUE 1
#define FALSE 0
#define UNICODE_NULL L'\0'
#define FILE_READ_ATTRIBUTES 0x80
#define DPRINT(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1

static int Failures;
static const char *Case;
#define CHECK(x) do { if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)
#define ASSERT(x) CHECK(x)

static KIRQL Irql;
static int CriticalRegion;
static int PassiveCalls;
static GUID GUID_ACPI_PCI_INTERFACE;
static FILE_OBJECT TheFile;
static DEVICE_OBJECT TheDevice;
static WCHAR List[] = L"\\??\\ACPI#PNP0A03#0#{guid}\0";
static int Dereferences;
static int Lists;
static NTSTATUS EnumerateStatus = STATUS_SUCCESS;
static NTSTATUS OpenStatus = STATUS_SUCCESS;
static int EmptyList;

#define KeGetCurrentIrql() (Irql)
static void KeEnterCriticalRegion(void) { CriticalRegion++; }
static void KeLeaveCriticalRegion(void) { CHECK(CriticalRegion > 0); CriticalRegion--; }
static void ExAcquireFastMutex(PFAST_MUTEX Mutex) { CHECK(Irql <= APC_LEVEL); CHECK(!Mutex->Owned); Mutex->OldIrql = Irql; Irql = APC_LEVEL; Mutex->Owned = 1; }
static void ExReleaseFastMutex(PFAST_MUTEX Mutex) { CHECK(Mutex->Owned); Mutex->Owned = 0; Irql = Mutex->OldIrql; }
static void ExAcquireFastMutexUnsafe(PFAST_MUTEX Mutex) { CHECK(Irql == APC_LEVEL || CriticalRegion > 0); CHECK(!Mutex->Owned); Mutex->Owned = 1; }
static void ExReleaseFastMutexUnsafe(PFAST_MUTEX Mutex) { CHECK(Mutex->Owned); CHECK(Irql == APC_LEVEL || CriticalRegion > 0); Mutex->Owned = 0; }
static NTSTATUS IoGetDeviceInterfaces(GUID *Guid, PDEVICE_OBJECT Pdo, ULONG Flags, PWSTR *Links)
{
    (void)Guid; (void)Pdo; (void)Flags;
    CHECK(Irql == PASSIVE_LEVEL);
    PassiveCalls++;
    if (!NT_SUCCESS(EnumerateStatus))
        return EnumerateStatus;
    *Links = malloc(sizeof(List));
    memcpy(*Links, EmptyList ? L"\0" : List, EmptyList ? sizeof(WCHAR) : sizeof(List));
    Lists++;
    return STATUS_SUCCESS;
}
static NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING Name, ACCESS_MASK Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    (void)Name; (void)Access;
    CHECK(Irql == PASSIVE_LEVEL);
    PassiveCalls++;
    if (!NT_SUCCESS(OpenStatus))
        return OpenStatus;
    *File = &TheFile;
    *Device = &TheDevice;
    return STATUS_SUCCESS;
}
static void RtlInitUnicodeString(PUNICODE_STRING String, PWSTR Source)
{
    String->Buffer = Source;
    String->Length = String->MaximumLength = (USHORT)(wcslen(Source) * sizeof(WCHAR));
}
static void ExFreePool(PVOID p) { CHECK(Lists > 0); Lists--; free(p); }
static void ObDereferenceObject(PVOID Object) { CHECK(Object == &TheFile); CHECK(Irql <= APC_LEVEL); Dereferences++; }
"""

fixture += state + function(pci, "PciOpenAcpiInterface") + function(pci, "PciCloseAcpiInterface")
fixture += r"""
static void CheckClean(void)
{
    CHECK(Irql == PASSIVE_LEVEL);
    CHECK(CriticalRegion == 0);
    CHECK(!AcpiInterfaceMutex.Owned);
    CHECK(Lists == 0);
}

static void CheckFailure(const char *Name, NTSTATUS Expected, int Calls)
{
    Case = Name;
    PassiveCalls = 0;
    CHECK(PciOpenAcpiInterface() == Expected);
    CHECK(PassiveCalls == Calls);
    CHECK(!AcpiInterfaceInitialized);
    CHECK(AcpiInterfaceFileObject == NULL);
    CHECK(AcpiInterfaceDeviceObject == NULL);
    CheckClean();
}

int main(void)
{
    EnumerateStatus = (NTSTATUS)0xC0000001;
    CheckFailure("failed enumeration", EnumerateStatus, 1);
    EnumerateStatus = STATUS_SUCCESS;

    EmptyList = 1;
    CheckFailure("empty list", STATUS_NOT_FOUND, 1);
    EmptyList = 0;

    OpenStatus = (NTSTATUS)0xC0000022;
    CheckFailure("failed open", OpenStatus, 2);
    OpenStatus = STATUS_SUCCESS;

    PassiveCalls = 0;
    Case = "open";
    CHECK(PciOpenAcpiInterface() == STATUS_SUCCESS);
    CHECK(PassiveCalls == 2);
    CheckClean();
    CHECK(AcpiInterfaceInitialized);
    CHECK(AcpiInterfaceFileObject == &TheFile);
    CHECK(AcpiInterfaceDeviceObject == &TheDevice);

    Case = "open again";
    CHECK(PciOpenAcpiInterface() == STATUS_SUCCESS);
    CHECK(PassiveCalls == 2);

    Case = "close";
    PciCloseAcpiInterface();
    CHECK(Dereferences == 1);
    CHECK(Irql == PASSIVE_LEVEL);
    CHECK(CriticalRegion == 0);
    CHECK(!AcpiInterfaceMutex.Owned);
    CHECK(!AcpiInterfaceInitialized);
    CHECK(AcpiInterfaceFileObject == NULL);

    Case = "close again";
    PciCloseAcpiInterface();
    CHECK(Dereferences == 1);
    CHECK(CriticalRegion == 0);

    if (Failures)
        return 1;
    puts("pci acpi interface irql: ok");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "test.c"
    program = Path(directory) / "test"
    source.write_text(fixture)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wno-unused-function", "-o", str(program), str(source)], check=True)
    subprocess.run([str(program)], check=True)
