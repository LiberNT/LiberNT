# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A system shutdown and the last cleanup or close of a dismounted VFAT volume finish without waiting for each other
# COPYRIGHT:   Copyright 2026 LiberNT
#
# VfatShutdown takes the volume list lock and then each volume's DirResource. The cleanup or close of a
# volume handle takes DirResource, and the dismount check it ends in takes the volume list lock to remove
# the volume. The test builds VfatShutdown, VfatCleanup, VfatClose and VfatCheckForDismount from the
# driver, with resources that a thread can own recursively, lets the shutdown start while the cleanup or
# close holds what it takes first, and gives both 5 seconds.
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define VOID void
#define IN
#define OUT
#define NTAPI
#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(x) ((void)0)
#define ENABLE_SWAPOUT
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define BooleanFlagOn(F, SF) ((BOOLEAN)(((F) & (SF)) != 0))
#define ClearFlag(F, SF) ((F) &= ~(SF))
#define SetFlag(F, SF) ((F) |= (SF))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define IO_NO_INCREMENT 0
#define IO_TYPE_VPB 10
#define VPB_MOUNTED 1
#define VPB_LOCKED 2
#define VPB_PERSISTENT 4
#define VPB_REMOVE_PENDING 8
#define TAG_STATS 0
#define VCB_DISMOUNT_PENDING 0x0002
#define VCB_GOOD 0x0010
#define VCB_IS_DIRTY 0x4000
#define VCB_CLEAR_DIRTY 0x8000
#define FCB_IS_VOLUME 0x0010
#define IRPCONTEXT_CANWAIT 0x0001
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef int NTSTATUS, BOOLEAN;
typedef unsigned int ULONG;
typedef unsigned char KIRQL;
typedef void *PVOID;
typedef struct { long long QuadPart; } LARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }

/* An ERESOURCE a thread can own recursively */
typedef struct { pthread_mutex_t Lock; pthread_cond_t Free; pthread_t Owner; int Count, Deleted; } ERESOURCE;
static int ReleasedAfterDelete;
static ERESOURCE *SignalResource;
static pthread_t SignalThread;
static void ShutdownTookList(void);
static BOOLEAN ExAcquireResourceExclusiveLite(ERESOURCE *R, BOOLEAN Wait)
{
    pthread_mutex_lock(&R->Lock);
    while (R->Count && !pthread_equal(R->Owner, pthread_self()))
    {
        if (!Wait)
        {
            pthread_mutex_unlock(&R->Lock);
            return FALSE;
        }
        pthread_cond_wait(&R->Free, &R->Lock);
    }
    R->Owner = pthread_self();
    R->Count++;
    pthread_mutex_unlock(&R->Lock);
    if (R == SignalResource && pthread_equal(pthread_self(), SignalThread))
        ShutdownTookList();
    return TRUE;
}
static VOID ExReleaseResourceLite(ERESOURCE *R)
{
    pthread_mutex_lock(&R->Lock);
    if (R->Deleted)
    {
        ReleasedAfterDelete++;
        pthread_mutex_unlock(&R->Lock);
        return;
    }
    if (--R->Count == 0)
        pthread_cond_broadcast(&R->Free);
    pthread_mutex_unlock(&R->Lock);
}
static VOID ExDeleteResourceLite(ERESOURCE *R)
{
    pthread_mutex_lock(&R->Lock);
    R->Count = 0;
    R->Deleted = 1;
    pthread_cond_broadcast(&R->Free);
    pthread_mutex_unlock(&R->Lock);
}

typedef struct _DEVICE_OBJECT { struct _VPB *Vpb; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _VPB { int Type, Size; PDEVICE_OBJECT RealDevice, DeviceObject; ULONG Flags, ReferenceCount; } VPB, *PVPB;
typedef struct { ULONG Flags; PVOID FileObject; } VFATFCB, *PVFATFCB;
typedef struct { int Unused; } VFATCCB, *PVFATCCB;
typedef struct { PVOID FsContext; PVOID FsContext2; PVOID SectionObjectPointer; } FILE_OBJECT, *PFILE_OBJECT;
#define FCB_DELAYED_CLOSE 0x0800
typedef struct {
    ERESOURCE DirResource, FatResource;
    LIST_ENTRY VolumeListEntry;
    ULONG Flags, OpenHandleCount, OverflowQueueCount, PostedRequestCount;
    PVPB IoVPB, SpareVPB;
    PVFATFCB RootFcb, VolumeFcb;
    PFILE_OBJECT FATFileObject;
    LIST_ENTRY OverflowQueue;
    PVOID NotifySync, Statistics;
    PDEVICE_OBJECT StorageDevice, VolumeDevice;
} DEVICE_EXTENSION, *PDEVICE_EXTENSION, VCB, *PVCB;
typedef struct { struct { NTSTATUS Status; ULONG Information; } IoStatus; } IRP, *PIRP;
typedef struct { PDEVICE_OBJECT DeviceObject; PDEVICE_EXTENSION DeviceExt; PIRP Irp; PFILE_OBJECT FileObject; ULONG Flags; } VFAT_IRP_CONTEXT, *PVFAT_IRP_CONTEXT;
typedef struct { PDEVICE_OBJECT DeviceObject; ERESOURCE VolumeListLock; LIST_ENTRY VolumeListHead; BOOLEAN ShutdownStarted; } VFAT_GLOBAL_DATA;
static VFAT_GLOBAL_DATA Global;
static VFAT_GLOBAL_DATA *VfatGlobalData = &Global;

static pthread_mutex_t VpbLock = PTHREAD_MUTEX_INITIALIZER;
#define IoAcquireVpbSpinLock(o) (pthread_mutex_lock(&VpbLock), *(o) = 0)
#define IoReleaseVpbSpinLock(o) pthread_mutex_unlock(&VpbLock)
#define FsRtlEnterFileSystem() ((void)0)
#define FsRtlExitFileSystem() ((void)0)
#define FsRtlNotifyUninitializeSync(s) ((void)(s))
#define CcUninitializeCacheMap(f, s, e) ((void)(f))
#define ObDereferenceObject(o) ((void)(o))
#define IoCompleteRequest(i, b) ((void)(i))
static int Deleted;
static VOID IoDeleteDevice(PDEVICE_OBJECT D) { (void)D; Deleted = 1; }
static VOID ExFreePool(PVOID P) { (void)P; }
static VOID ExFreePoolWithTag(PVOID P, ULONG T) { (void)P; (void)T; }
static VOID vfatDestroyFCB(PVFATFCB F) { (void)F; }
static NTSTATUS VfatMarkIrpContextForQueue(PVFAT_IRP_CONTEXT I) { (void)I; return STATUS_PENDING; }
static NTSTATUS SetDirtyStatus(PDEVICE_EXTENSION D, BOOLEAN B) { (void)D; (void)B; return STATUS_SUCCESS; }
static NTSTATUS VfatDiskShutDown(PDEVICE_EXTENSION D) { (void)D; return STATUS_SUCCESS; }
static NTSTATUS VfatFlushVolume(PDEVICE_EXTENSION D, PVFATFCB F) { (void)D; (void)F; return STATUS_SUCCESS; }

/* The cleanup or close holds what it takes first; the shutdown is let in before it goes on */
static pthread_mutex_t StepLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Step = PTHREAD_COND_INITIALIZER;
static int FirstTaken, ShutdownHasList;
static void ShutdownTookList(void)
{
    pthread_mutex_lock(&StepLock);
    ShutdownHasList = 1;
    pthread_cond_broadcast(&Step);
    pthread_mutex_unlock(&StepLock);
}
static void LetShutdownIn(void)
{
    struct timespec Until;
    pthread_mutex_lock(&StepLock);
    FirstTaken = 1;
    pthread_cond_broadcast(&Step);
    clock_gettime(CLOCK_REALTIME, &Until);
    Until.tv_nsec += 200000000;
    if (Until.tv_nsec >= 1000000000)
        Until.tv_sec++, Until.tv_nsec -= 1000000000;
    while (!ShutdownHasList && pthread_cond_timedwait(&Step, &StepLock, &Until) != ETIMEDOUT)
        ;
    pthread_mutex_unlock(&StepLock);
}
BOOLEAN VfatCheckForDismount(PDEVICE_EXTENSION DeviceExt, BOOLEAN Force);
/* The part of VfatCleanupFile that ends a dismount (cleanup.c) */
static VOID vfatDestroyCCB(PVFATCCB C) { (void)C; }
static NTSTATUS VfatPostCloseFile(PDEVICE_EXTENSION D, PFILE_OBJECT F) { (void)D; (void)F; return STATUS_SUCCESS; }
/* Called by VfatCloseFile while VfatClose holds its locks */
static VOID VfatCommonCloseFile(PDEVICE_EXTENSION D, PVFATFCB F) { (void)D; (void)F; LetShutdownIn(); }
static BOOLEAN VfatCleanupFile(PVFAT_IRP_CONTEXT IrpContext)
{
    PVFATFCB Fcb = IrpContext->FileObject->FsContext;
    LetShutdownIn();
    if ((Fcb->Flags & FCB_IS_VOLUME) && (IrpContext->DeviceExt->Flags & VCB_DISMOUNT_PENDING))
        return VfatCheckForDismount(IrpContext->DeviceExt, TRUE);
    return FALSE;
}
'''

MAIN = r'''
static DEVICE_OBJECT Fs, Volume, Storage, Real;
static VPB IoVpb;
static VCB Vcb;
static VFATFCB VolumeFcb = { FCB_IS_VOLUME, NULL };
static FILE_OBJECT VolumeFile = { &VolumeFcb, NULL };
static IRP CleanupIrp, ShutdownIrp;
static VFAT_IRP_CONTEXT Context;
static int Close, Alone, LastDone, ShutdownDone;

static void InitResource(ERESOURCE *R) { pthread_mutex_init(&R->Lock, NULL); pthread_cond_init(&R->Free, NULL); R->Count = 0; }

static void *Last(void *Unused)
{
    (void)Unused;
    if (Close)
        VfatClose(&Context);
    else
        VfatCleanup(&Context);
    __atomic_store_n(&LastDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void *Shutdown(void *Unused)
{
    (void)Unused;
    pthread_mutex_lock(&StepLock);
    while (!FirstTaken)
        pthread_cond_wait(&Step, &StepLock);
    pthread_mutex_unlock(&StepLock);
    SignalThread = pthread_self();
    VfatShutdown(&Fs, &ShutdownIrp);
    __atomic_store_n(&ShutdownDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

int main(int argc, char **argv)
{
    pthread_t A, B;
    struct timespec Start, Now;

    Close = argc > 1 && strcmp(argv[1], "cleanup");
    Alone = argc > 1 && !strcmp(argv[1], "alone");
    if (Alone)
        FirstTaken = ShutdownHasList = 1;
    InitResource(&Global.VolumeListLock);
    InitResource(&Vcb.DirResource);
    InitResource(&Vcb.FatResource);
    SignalResource = &Global.VolumeListLock;
    Global.DeviceObject = &Fs;
    Global.VolumeListHead.Flink = Global.VolumeListHead.Blink = &Vcb.VolumeListEntry;
    Vcb.VolumeListEntry.Flink = Vcb.VolumeListEntry.Blink = &Global.VolumeListHead;
    Vcb.OverflowQueue.Flink = Vcb.OverflowQueue.Blink = &Vcb.OverflowQueue;
    /* Dismounted by FSCTL_DISMOUNT_VOLUME: not good, dismount pending, only the internal references left */
    Vcb.Flags = VCB_DISMOUNT_PENDING;
    Vcb.IoVPB = &IoVpb;
    IoVpb.ReferenceCount = 2;
    IoVpb.RealDevice = &Real;
    Real.Vpb = &IoVpb;
    Vcb.VolumeDevice = &Volume;
    Vcb.StorageDevice = &Storage;
    Context.DeviceObject = &Volume;
    Context.DeviceExt = &Vcb;
    Context.Irp = &CleanupIrp;
    Context.FileObject = &VolumeFile;
    Context.Flags = IRPCONTEXT_CANWAIT;

    pthread_create(&A, NULL, Last, NULL);
    if (Alone)
        ShutdownDone = 1;
    else
        pthread_create(&B, NULL, Shutdown, NULL);
    clock_gettime(CLOCK_MONOTONIC, &Start);
    for (;;)
    {
        usleep(10000);
        if (__atomic_load_n(&LastDone, __ATOMIC_SEQ_CST) && __atomic_load_n(&ShutdownDone, __ATOMIC_SEQ_CST))
            break;
        clock_gettime(CLOCK_MONOTONIC, &Now);
        if (Now.tv_sec - Start.tv_sec >= 5)
        {
            printf("deadlock\n");
            fflush(stdout);
            _exit(2);
        }
    }
    pthread_join(A, NULL);
    if (!Alone)
        pthread_join(B, NULL);
    if (!Deleted || !IsListEmpty(&Global.VolumeListHead))
        printf("not deleted\n");
    else if (ReleasedAfterDelete)
        printf("released the deleted volume's DirResource\n");
    else
        printf("done\n");
    return 0;
}
'''


def function(text, returns, name):
    match = re.search(r'(?ms)^%s\n%s\(.*?^\}\n' % (returns, name), text)
    if not match:
        raise RuntimeError('%s not found' % name)
    return match.group(0)


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=Path)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

vfat = options.root / 'drivers/filesystems/vfatfs'
read = lambda name: (vfat / name).read_text(encoding='latin-1')
source = '\n'.join([PREFIX,
                    function(read('misc.c'), 'BOOLEAN', 'VfatCheckForDismount'),
                    function(read('cleanup.c'), 'NTSTATUS', 'VfatCleanup'),
                    function(read('close.c'), 'NTSTATUS', 'VfatCloseFile'),
                    function(read('close.c'), 'NTSTATUS', 'VfatClose'),
                    function(read('shutdown.c'), 'NTSTATUS\nNTAPI', 'VfatShutdown'),
                    MAIN])

checks = failures = 0
with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / 'shutdown.c').write_text(source)
    subprocess.run([options.cc, '-O1', '-pthread', '-w', str(work / 'shutdown.c'), '-o', str(work / 'shutdown')], check=True)
    for case, text in (('cleanup', 'a shutdown during the last cleanup of a dismounted volume finishes and the volume is deleted'),
                       ('close', 'a shutdown during the last close of a dismounted volume finishes and the volume is deleted'),
                       ('alone', 'the last close of a dismounted volume deletes it and does not release its deleted DirResource')):
        result = subprocess.run([str(work / 'shutdown'), case], capture_output=True, text=True)
        checks += 1
        outcome = result.stdout.strip()
        if result.returncode == 0 and outcome == 'done':
            print('ok   ' + text)
        else:
            failures += 1
            print('fail %s: %s' % (text, outcome or 'exit %d' % result.returncode))
print('checks: %d failures: %d' % (checks, failures))
raise SystemExit(1 if failures else 0)
