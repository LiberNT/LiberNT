# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A read posted to the stack overflow thread gives its resource back
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def function(source: str, name: str) -> str:
    match = re.search(r"\nVOID\n(NTAPI\n)?" + name + r"\(", source)
    return source[match.start() + 1:source.index("\n}\n", match.start()) + 3]


parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
rw = (args.root / "drivers/filesystems/vfatfs/rw.c").read_text()

fixture = r"""
#include <stdint.h>
#include <stdio.h>

#define NTAPI
#define IN
typedef void VOID, *PVOID;
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS;
typedef struct { int Signaled; } KEVENT, *PKEVENT;
typedef struct { int SharedOwners; } ERESOURCE, *PERESOURCE;
typedef struct { struct { NTSTATUS Status; } IoStatus; } IRP, *PIRP;
typedef struct { ULONG Flags; PIRP Irp; } VFAT_IRP_CONTEXT, *PVFAT_IRP_CONTEXT;
typedef VOID (*PFSRTL_STACK_OVERFLOW_ROUTINE)(PVOID, PKEVENT);
#define TRUE 1
#define FALSE 0
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define IRPCONTEXT_CANWAIT 0x1
#define SetFlag(f, b) ((f) |= (b))
#define DPRINT1(...) ((void)0)

static int Checks, Failures;
static const char *Case;
#define CHECK(x) do { Checks++; if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)

static ERESOURCE FcbResource;
static int HeldDuringRead, Posted, PagingPosted;
static VOID KeInitializeEvent(PKEVENT Event, int Type, BOOLEAN State) { (void)Type; Event->Signaled = State; }
static VOID KeSetEvent(PKEVENT Event, int Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; Event->Signaled = 1; }
static NTSTATUS KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    CHECK(((PKEVENT)Object)->Signaled);
    return 0;
}
static BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { (void)Wait; Resource->SharedOwners++; return TRUE; }
static VOID ExReleaseResourceLite(PERESOURCE Resource) { Resource->SharedOwners--; }
static NTSTATUS VfatCommonRead(PVFAT_IRP_CONTEXT IrpContext)
{
    (void)IrpContext;
    HeldDuringRead = FcbResource.SharedOwners;
    return 0;
}
static VOID FsRtlPostStackOverflow(PVOID Context, PKEVENT Event, PFSRTL_STACK_OVERFLOW_ROUTINE Routine) { Posted++; Routine(Context, Event); }
static VOID FsRtlPostPagingFileStackOverflow(PVOID Context, PKEVENT Event, PFSRTL_STACK_OVERFLOW_ROUTINE Routine) { PagingPosted++; Routine(Context, Event); }
"""

fixture += function(rw, "VfatStackOverflowRead") + function(rw, "VfatPostRead")
fixture += r"""
int main(void)
{
    IRP Irp = { { 0 } };
    VFAT_IRP_CONTEXT Context = { 0, &Irp };

    Case = "posted read";
    VfatPostRead(&Context, &FcbResource, FALSE);
    CHECK(Posted == 1 && HeldDuringRead == 1);
    CHECK(FcbResource.SharedOwners == 0);

    Case = "posted paging read";
    FcbResource.SharedOwners = 0;
    VfatPostRead(&Context, &FcbResource, TRUE);
    CHECK(PagingPosted == 1 && HeldDuringRead == 1);
    CHECK(FcbResource.SharedOwners == 0);

    printf("vfatfs posted read: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "test.c"
    program = Path(directory) / "test"
    source.write_text(fixture)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wno-unused-function", "-o", str(program), str(source)], check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
