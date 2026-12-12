# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a FAT volume flush takes the directory lock before the FAT lock, as opening a file does
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdio.h>
#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(x) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_VOLUME_DISMOUNTED ((NTSTATUS)0xC000026E)
#define BooleanFlagOn(f, b) (((f) & (b)) != 0)
#define ClearFlag(f, b) ((f) &= ~(b))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define FCB_IS_DIRTY 1
#define FCB_IS_DIRECTORY 2
#define FCB_IS_VOLUME 4
#define VCB_IS_DIRTY 8
#define VCB_CLEAR_DIRTY 16
#define VCB_VOLUME_LOCKED 1
#define VCB_IS_SYS_OR_HAS_PAGE 2
#define VCB_DISMOUNT_PENDING 4
#define VCB_GOOD 8
#define VPB_MOUNTED 1
#define IRP_MJ_FLUSH_BUFFERS 9
#define FSRTL_VOLUME_DISMOUNT 1
typedef unsigned int ULONG;
typedef int NTSTATUS;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { NTSTATUS Status; ULONG Information; } IO_STATUS_BLOCK;
typedef struct { int Held; } ERESOURCE, KEVENT;
typedef struct { IO_STATUS_BLOCK IoStatus; } IRP, *PIRP;
typedef struct { void *FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { ULONG Flags; } VPB;
typedef struct { VPB *Vpb; } DEVICE_OBJECT;
typedef struct { LIST_ENTRY FcbListEntry; ULONG Flags; int SectionObjectPointers, PathNameU; ERESOURCE MainResource; } VFATFCB, *PVFATFCB;
typedef struct { ERESOURCE DirResource, FatResource; LIST_ENTRY FcbListHead; ULONG Flags; PVFATFCB VolumeFcb, RootFcb; PFILE_OBJECT FATFileObject; void *StorageDevice; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct { PFILE_OBJECT FileObject; } IO_STACK_LOCATION;
typedef struct { DEVICE_OBJECT *DeviceObject; PDEVICE_EXTENSION DeviceExt; PFILE_OBJECT FileObject; IO_STACK_LOCATION *Stack; PIRP Irp; } VFAT_IRP_CONTEXT, *PVFAT_IRP_CONTEXT;
static struct { DEVICE_OBJECT *DeviceObject; } Global, *VfatGlobalData = &Global;
static DEVICE_EXTENSION Volume;
static int Checks, Failures, Reversed, Flushed, Updated, Destroyed;
static void Check(int Good, const char *Path, const char *What)
{
    Checks++;
    if (!Good) { printf("FAIL %s: %s\n", Path, What); Failures++; }
}
static int ExAcquireResourceExclusiveLite(ERESOURCE *r, int w)
{
    if (r == &Volume.DirResource && r->Held == 0 && Volume.FatResource.Held != 0) Reversed++;
    r->Held++;
    return TRUE;
}
static void ExReleaseResourceLite(ERESOURCE *r) { r->Held--; }
static void CcFlushCache(int *s, void *o, int l, IO_STATUS_BLOCK *i) { Flushed++; i->Status = STATUS_SUCCESS; }
static NTSTATUS VfatUpdateEntry(PDEVICE_EXTENSION e, PVFATFCB f) { Updated++; f->Flags &= ~FCB_IS_DIRTY; return STATUS_SUCCESS; }
static PIRP IoBuildSynchronousFsdRequest(int m, void *d, void *b, int l, void *o, KEVENT *e, IO_STATUS_BLOCK *i) { static IRP Lower; return &Lower; }
#define KeInitializeEvent(...) ((void)0)
#define KeWaitForSingleObject(...) ((void)0)
#define IoCallDriver(d, i) STATUS_SUCCESS
#define FsRtlNotifyVolumeEvent(o, e) ((void)0)
#define SetDirtyStatus(e, d) STATUS_SUCCESS
#define vfatFCBIsDirectory(f) BooleanFlagOn((f)->Flags, FCB_IS_DIRECTORY)
#define vfatDestroyFCB(f) (Destroyed++)
#define IsListEmpty(h) ((h)->Flink == (h))
static PLIST_ENTRY RemoveTailList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Blink; h->Blink = e->Blink; e->Blink->Flink = h; return e; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
'''

MAIN = r'''
static VFATFCB Fcbs[4];
static VPB Vpb;
static DEVICE_OBJECT Device = {&Vpb};
static FILE_OBJECT FatFile, Handle;
static IO_STACK_LOCATION Stack = {&Handle};
static IRP Irp;
static VFAT_IRP_CONTEXT Context = {&Device, &Volume, &Handle, &Stack, &Irp};

static void Mount(void)
{
    static const ULONG Flags[] = {FCB_IS_VOLUME, FCB_IS_DIRECTORY | FCB_IS_DIRTY, FCB_IS_DIRTY, 0};
    static VFATFCB Fat;
    int i;
    Volume = (DEVICE_EXTENSION){{0}};
    Volume.FcbListHead.Flink = Volume.FcbListHead.Blink = &Volume.FcbListHead;
    for (i = 0; i < 4; i++)
    {
        Fcbs[i] = (VFATFCB){{0}};
        Fcbs[i].Flags = Flags[i];
        InsertTailList(&Volume.FcbListHead, &Fcbs[i].FcbListEntry);
    }
    Volume.VolumeFcb = &Fcbs[0];
    Volume.RootFcb = &Fcbs[1];
    Volume.FATFileObject = &FatFile;
    FatFile.FsContext = &Fat;
    Handle.FsContext = &Fcbs[0];
    Reversed = Flushed = Updated = Destroyed = 0;
}

static void Result(const char *Path)
{
    int i, Files = TRUE;
    for (i = 0; i < 4; i++) Files &= Fcbs[i].MainResource.Held == 0;
    Check(Reversed == 0, Path, "the directory lock is never taken while only the FAT lock is held");
    Check(Volume.DirResource.Held == 0, Path, "the directory lock is released as often as it is taken");
    Check(Volume.FatResource.Held == 0, Path, "the FAT lock is released as often as it is taken");
    Check(Files, Path, "the lock of every file is released as often as it is taken");
    Check(Flushed == 5 && Updated == 2, Path, "every file and the FAT are flushed");
}

int main(void)
{
    Mount();
    VfatFlushVolume(&Volume, Volume.VolumeFcb);
    Result("locking the volume");

    Mount();
    Check(VfatFlush(&Context) == STATUS_SUCCESS, "flushing the volume", "the request succeeds");
    Result("flushing the volume");

    Mount();
    Volume.Flags = VCB_VOLUME_LOCKED | VCB_GOOD;
    Check(VfatDismountVolume(&Context) == STATUS_SUCCESS, "dismounting the volume", "the request succeeds");
    Result("dismounting the volume");
    Check(Destroyed == 4 && Volume.Flags == (VCB_VOLUME_LOCKED | VCB_DISMOUNT_PENDING), "dismounting the volume", "every file is let go");

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\s*\{', source, re.S)
    return 'static NTSTATUS\n' + source[match.start():source.index('\n}', match.end()) + 2] + '\n\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=Path)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
driver = args.root / 'drivers/filesystems/vfatfs'
flush = (driver / 'flush.c').read_text(encoding='latin-1').replace('\r\n', '\n')
fsctl = (driver / 'fsctl.c').read_text(encoding='latin-1').replace('\r\n', '\n')

with tempfile.TemporaryDirectory() as temporary:
    source = Path(temporary) / 'order.c'
    program = source.with_suffix('')
    source.write_text(PREFIX + ''.join(function(flush, name) for name in ('VfatFlushFile', 'VfatFlushVolume', 'VfatFlush')) +
                      function(fsctl, 'VfatDismountVolume') + MAIN, encoding='latin-1')
    subprocess.run([args.cc, '-std=gnu11', '-w', str(source), '-o', str(program)], check=True)
    raise SystemExit(subprocess.run([str(program)], timeout=60).returncode)
