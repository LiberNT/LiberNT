# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check stack-driver references and their residency across the device tree lock
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "ntos/io/pnpmgr/pnpstate.c").read_text()
start = source.index("static\nPDRIVER_OBJECT *\nPiReferenceStackDrivers(")
end = source.index("\n}", start) + 2
prefix = r"""
#include <assert.h>
#include <stdio.h>
#include <stddef.h>
typedef unsigned ULONG, *PULONG, KIRQL;
typedef struct { unsigned refs; } DRIVER, *PDRIVER_OBJECT;
typedef struct Device { struct Device *AttachedDevice; DRIVER *DriverObject; } DEVICE, *PDEVICE_OBJECT;
#define _In_
#define _Out_
#define PAGED_CODE() assert(!locked)
#define ASSERT assert
#define TAG_IO 1
enum { PagedPool, NonPagedPool };
static DRIVER *slots[2];
static unsigned IopDeviceTreeLock, locked, pageable, violation;
static void KeAcquireSpinLock(unsigned *l, unsigned *old) { assert(!locked); *old = 0; locked = 1; }
static void KeReleaseSpinLock(unsigned *l, unsigned old) {
    assert(locked);
    if (pageable && (slots[0] || slots[1])) violation = 1;
    locked = old;
}
static void *ExAllocatePoolWithTag(unsigned pool, size_t size, unsigned tag) {
    assert(!locked && size == sizeof(slots)); pageable = pool == PagedPool; return slots;
}
static void ObReferenceObject(DRIVER *driver) { assert(locked); ++driver->refs; }
"""
main = r"""
int main(void) {
    DRIVER a = {0}, b = {0}; DEVICE top = {NULL, &b}, middle = {&top, &a}, pdo = {NULL, NULL};
    ULONG count = 99;
    assert(!PiReferenceStackDrivers(&pdo, &count) && count == 0);
    pdo.AttachedDevice = &middle;
    assert(PiReferenceStackDrivers(&pdo, &count) == slots && count == 2);
    assert(slots[0] == &a && slots[1] == &b && a.refs == 1 && b.refs == 1);
    if (violation) fputs("driver references written to pageable storage under tree lock\n", stderr);
    return violation;
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "pnp-stack"
    subprocess.run([args.cc, "-x", "c", "-", "-o", str(exe)], text=True,
                   input=prefix + source[start:end] + main, check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
