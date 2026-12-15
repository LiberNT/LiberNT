# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a FAT read posted to the stack overflow thread reports its own result
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stdio.h>
#include <string.h>
#define VOID void
#define NTAPI
#define IN
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define BooleanFlagOn(f, b) (((f) & (b)) != 0)
#define SetFlag(f, b) ((f) |= (b))
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_END_OF_FILE ((NTSTATUS)0xC0000011)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define IRPCONTEXT_CANWAIT 0x0001
#define IRPCONTEXT_COMPLETE 0x0002
#define IRP_NOCACHE 0x1
#define IRP_PAGING_IO 0x2
#define FO_SYNCHRONOUS_IO 0x2
#define FCB_IS_VOLUME 0x20
#define FCB_IS_PAGE_FILE 0x40
#define IO_DISK_INCREMENT 1
#define OVERFLOW_READ_THRESHHOLD 0xE00
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define IoWriteAccess 1
typedef int NTSTATUS, BOOLEAN;
typedef unsigned int ULONG;
typedef unsigned long ULONG_PTR;
typedef void *PVOID;
typedef union { struct { ULONG LowPart; int HighPart; } u; long long QuadPart; } LARGE_INTEGER;
typedef struct { int Signaled; } KEVENT, *PKEVENT;
typedef struct { int Unused; } ERESOURCE, *PERESOURCE;
typedef struct { unsigned short Length, MaximumLength; void *Buffer; } UNICODE_STRING;
typedef struct { ULONG BytesPerSector, dataStart; } FATINFO, *PFATINFO;
typedef struct { ERESOURCE DirResource; FATINFO FatInfo; PVOID StorageDevice; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct { ULONG Flags; ERESOURCE MainResource, PagingIoResource; UNICODE_STRING PathNameU; struct { LARGE_INTEGER FileSize; } RFCB; } VFATFCB, *PVFATFCB;
typedef struct { ULONG Flags; PVOID FsContext; LARGE_INTEGER CurrentByteOffset; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; ULONG Flags; } IRP, *PIRP;
typedef struct { struct { struct { ULONG Length; LARGE_INTEGER ByteOffset; } Read; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { PIRP Irp; PVOID DeviceObject; PDEVICE_EXTENSION DeviceExt; PFILE_OBJECT FileObject; PIO_STACK_LOCATION Stack; ULONG Flags; int PriorityBoost; } VFAT_IRP_CONTEXT, *PVFAT_IRP_CONTEXT;
typedef void (*POST_ROUTINE)(PVOID, PKEVENT);
static struct { PVOID DeviceObject; } VfatGlobalDataStorage, *VfatGlobalData = &VfatGlobalDataStorage;

static NTSTATUS ReadResult;
static ULONG ReadBytes;
static NTSTATUS VfatCommonRead(PVFAT_IRP_CONTEXT IrpContext)
{
    if (NT_SUCCESS(ReadResult))
        IrpContext->Irp->IoStatus.Information = ReadBytes;
    return ReadResult;
}
static void KeInitializeEvent(PKEVENT e, int t, BOOLEAN s) { e->Signaled = s; }
static void KeSetEvent(PKEVENT e, int b, BOOLEAN w) { e->Signaled = 1; }
static NTSTATUS KeWaitForSingleObject(PVOID o, int r, int m, BOOLEAN a, PVOID t) { return STATUS_SUCCESS; }
static BOOLEAN ExAcquireResourceSharedLite(PERESOURCE r, BOOLEAN w) { return TRUE; }
static void ExReleaseResourceLite(PERESOURCE r) { }
static void FsRtlPostStackOverflow(PVOID Context, PKEVENT Event, POST_ROUTINE Routine) { Routine(Context, Event); }
static void FsRtlPostPagingFileStackOverflow(PVOID Context, PKEVENT Event, POST_ROUTINE Routine) { Routine(Context, Event); }
static ULONG_PTR IoGetRemainingStackSize(void) { return 0x100; }
static NTSTATUS VfatLockUserBuffer(PIRP Irp, ULONG Length, int Access) { return STATUS_SUCCESS; }
static NTSTATUS VfatMarkIrpContextForQueue(PVFAT_IRP_CONTEXT c) { return STATUS_PENDING; }
static BOOLEAN vfatFCBIsDirectory(PVFATFCB Fcb) { return FALSE; }
static void IoSkipCurrentIrpStackLocation(PIRP Irp) { }
static NTSTATUS IoCallDriver(PVOID d, PIRP Irp) { return STATUS_SUCCESS; }
'''

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

static NTSTATUS PostedRead(NTSTATUS Result, FILE_OBJECT *File)
{
    static DEVICE_EXTENSION Volume = { { 0 }, { 512 } };
    static VFATFCB Fcb;
    static IO_STACK_LOCATION Stack;
    static IRP Irp;
    VFAT_IRP_CONTEXT Context;

    memset(&Irp, 0, sizeof(Irp));
    Fcb.RFCB.FileSize.QuadPart = 8192;
    File->FsContext = &Fcb;
    Stack.Parameters.Read.Length = 1024;
    Stack.Parameters.Read.ByteOffset.QuadPart = 1024;
    memset(&Context, 0, sizeof(Context));
    Context.Irp = &Irp;
    Context.DeviceObject = (PVOID)1;
    Context.DeviceExt = &Volume;
    Context.FileObject = File;
    Context.Stack = &Stack;
    ReadResult = Result;
    ReadBytes = 1024;
    return VfatRead(&Context);
}

int main(void)
{
    FILE_OBJECT File = { 0 };

    Check(PostedRead(STATUS_DEVICE_DATA_ERROR, &File) == STATUS_DEVICE_DATA_ERROR,
          "a posted read that failed was reported with another status");
    File.Flags = FO_SYNCHRONOUS_IO;
    File.CurrentByteOffset.QuadPart = 0;
    Check(PostedRead(STATUS_SUCCESS, &File) == STATUS_SUCCESS && File.CurrentByteOffset.QuadPart == 2048,
          "a posted read on a synchronous file did not move the file position past the bytes it read");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?ms)^' + re.escape(name) + r'\([^;{]*?\)\n(?:/\*.*?\*/\n)?\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w ]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/filesystems/vfatfs/rw.c').read_text(errors='replace').replace('\r\n', '\n')
code = (PREFIX + function(source, 'VfatStackOverflowRead') + function(source, 'VfatPostRead') +
        function(source, 'VfatRead') + MAIN)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
