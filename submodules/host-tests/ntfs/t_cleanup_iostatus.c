/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NtfsFsdCleanup must complete the IRP with IoStatus.Status written
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Contract basis: MS Learn, IRP_MJ_CLEANUP (FS and FS Filters): "Irp->IoStatus
 * ... receives the final completion status and information about the requested
 * operation"; DispatchCleanup routines: "Call IoCompleteRequest to complete
 * the IRP, and return STATUS_SUCCESS". The completion status lives in
 * IoStatus.Status - IoStatus.Information is a separate field - so a cleanup
 * handler that never writes Status completes the IRP with whatever the field
 * happened to hold. The defect is latent while every sender uses a zeroed IRP,
 * but IoReuseIrp seeds IoStatus.Status explicitly, and the FSD is not entitled
 * to rely on the sender zeroing the block. The paired NtfsFsdClose handler in
 * the same driver writes IoStatus.Status correctly.
 *
 * NtfsFsdCleanup is extracted verbatim from the production ntfsinit.c at build
 * time by extract_cleanup.py; this file supplies only the shim types and never
 * -executed mocks around it. Both completion points are driven: the control
 * device path, and the final completion reached when the file object carries
 * no context. The test seeds IoStatus with a poison pattern and inspects the
 * values captured at IoCompleteRequest: on the unfixed source the poison in
 * Status survives, so the test fails behaviorally.
 */

#include <stdio.h>
#include <string.h>

typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG;
typedef long LONG;
typedef unsigned short USHORT;
typedef char KIRQL;
typedef void VOID;

#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define NTAPI
#define _In_
#define _Inout_
#define IO_NO_INCREMENT 0
#define VPB_LOCKED 0x1u
#define VPB_DIRECT_WRITES_ALLOWED 0x2u
#define FSRTL_VOLUME_UNLOCK 2
#define FO_CLEANUP_COMPLETE 0x1
#define FILE_DELETE_ON_CLOSE 0x1000u
#define FILE_NOTIFY_CHANGE_SIZE 0x8u
#define FILE_ACTION_MODIFIED 3
#define TypeData 0x80u
#define ASSERT(x) ((void)0)

/* ---- shim types mirroring the driver shapes the function reads ---- */
typedef struct UNICODE_STRING_SHIM { USHORT Length; USHORT MaximumLength; void *Buffer; } UNICODE_STRING_SHIM;
typedef struct FAST_MUTEX_SHIM { int Unused; } FAST_MUTEX_SHIM;
typedef struct SHARE_ACCESS_SHIM { int Unused; } SHARE_ACCESS_SHIM;
typedef struct FILE_LOCK_SHIM { int Unused; } FILE_LOCK_SHIM;
typedef struct OPLOCK_SHIM { int Unused; } OPLOCK_SHIM;
typedef struct ERESOURCE_SHIM { int Unused; } ERESOURCE_SHIM;

typedef struct VPB_SHIM { ULONG Flags; } VPB_SHIM;
typedef struct DEVICE_OBJECT_SHIM
{
    void *DeviceExtension;
    VPB_SHIM *Vpb;
} DEVICE_OBJECT_SHIM;
typedef DEVICE_OBJECT_SHIM *PDEVICE_OBJECT;

typedef struct FILE_OBJECT_SHIM
{
    ULONG Flags;
    void *FsContext;
    void *FsContext2;
    void *PrivateCacheMap;
} FILE_OBJECT_SHIM;
typedef FILE_OBJECT_SHIM *PFILE_OBJECT;

typedef struct IO_STACK_LOCATION_SHIM { PFILE_OBJECT FileObject; } IO_STACK_LOCATION_SHIM;
typedef IO_STACK_LOCATION_SHIM *PIO_STACK_LOCATION;

typedef struct IO_STATUS_BLOCK_SHIM { NTSTATUS Status; unsigned long long Information; } IO_STATUS_BLOCK_SHIM;
typedef struct IRP_SHIM
{
    IO_STATUS_BLOCK_SHIM IoStatus;
    IO_STACK_LOCATION_SHIM Current;
} IRP_SHIM;
typedef IRP_SHIM *PIRP;

typedef struct LcbShim { ULONG CleanupCount; } LcbShim;
typedef struct NativeCcbShim { LcbShim *Lcb; } NativeCcbShim;
typedef struct StreamContextBlockShim
{
    BOOLEAN Deleted;
    BOOLEAN DeletePending;
    FILE_LOCK_SHIM FileLock;
    unsigned long long FileReference;
    OPLOCK_SHIM Oplock;
    SHARE_ACCESS_SHIM ShareAccess;
    BOOLEAN SizePending;
    LONG TrimOnClose;
    LONG UncleanCount;
} StreamContextBlockShim;
typedef struct FileContextBlockShim
{
    BOOLEAN CleanupComplete;
    ULONG CreateOptions;
    BOOLEAN DeletePending;
    void *FileDir;
    UNICODE_STRING_SHIM FileName;
    BOOLEAN IsVolumeOpen;
    NativeCcbShim NativeCcb;
    ULONG NotifyFilter;
    BOOLEAN PosixDelete;
    const unsigned short *RequestedStream;
    ULONG RequestedType;
    BOOLEAN ShareAccessSet;
    StreamContextBlockShim *StreamCB;
} FileContextBlockShim;
typedef FileContextBlockShim *PFileContextBlock;
typedef struct VolumeContextBlockShim
{
    void *DiskVolume;
    BOOLEAN Dismounted;
    void *NotifyList;
    void *NotifySync;
    ULONG VolumeHandleCount;
    PFILE_OBJECT VolumeLockOwner;
    SHARE_ACCESS_SHIM VolumeShareAccess;
    FAST_MUTEX_SHIM VolumeStateMutex;
} VolumeContextBlockShim;
typedef VolumeContextBlockShim *PVolumeContextBlock;

/* ---- never-executed mocks: the driven paths skip every complex body ---- */
static PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;

static NTSTATUS IoCompletionStatus;
static unsigned long long IoCompletionInformation;
static int IoCompletionCalls;
static void IoCompleteRequest(PIRP Irp, int Boost)
{
    (void)Boost;
    ++IoCompletionCalls;
    IoCompletionStatus = Irp->IoStatus.Status;
    IoCompletionInformation = Irp->IoStatus.Information;
}

static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Current; }

static PFileContextBlock NtfsGetFileContext(PFILE_OBJECT FileObject)
{
    (void)FileObject;
    return NULL;
}

static int ReleasedDismounted;
static void NtfsReleaseDismountedVolume(PDEVICE_OBJECT DeviceObject)
{
    (void)DeviceObject;
    ++ReleasedDismounted;
}

static void ExAcquireFastMutex(FAST_MUTEX_SHIM *Mutex) { (void)Mutex; }
static void ExReleaseFastMutex(FAST_MUTEX_SHIM *Mutex) { (void)Mutex; }
static void IoRemoveShareAccess(PFILE_OBJECT FileObject, SHARE_ACCESS_SHIM *ShareAccess)
{
    (void)FileObject; (void)ShareAccess;
}
static void NtfsDropVolumeLock(PVolumeContextBlock VolCB) { (void)VolCB; }
static void IoAcquireVpbSpinLock(KIRQL *OldIrql) { *OldIrql = 0; }
static void IoReleaseVpbSpinLock(KIRQL OldIrql) { (void)OldIrql; }
static void NtfsRemoveOpenHandle(PVolumeContextBlock VolCB) { (void)VolCB; }
static void NtfsCancelShrink(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject)
{
    (void)VolCB; (void)FileObject;
}
static void FsRtlNotifyVolumeEvent(PFILE_OBJECT FileObject, int EventType)
{
    (void)FileObject; (void)EventType;
}
static void InterlockedOr(volatile LONG *Target, LONG Value) { *Target |= Value; }
static LONG InterlockedDecrement(volatile LONG *Target) { return --*Target; }
static LONG ReadAcquire(volatile LONG *Value) { return *Value; }
static void KeEnterCriticalRegion(void) {}
static void KeLeaveCriticalRegion(void) {}
static void FsRtlNotifyCleanup(void *NotifySync, void *NotifyList, void *FsContext2)
{
    (void)NotifySync; (void)NotifyList; (void)FsContext2;
}
static void NtfsTxfCleanup(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB; (void)FileCB;
}
static NTSTATUS FsRtlCheckOplock(OPLOCK_SHIM *Oplock, PIRP Irp, void *A, void *B, void *C)
{
    (void)Oplock; (void)Irp; (void)A; (void)B; (void)C;
    return STATUS_SUCCESS;
}
static NTSTATUS FsRtlFastUnlockAll(FILE_LOCK_SHIM *FileLock, PFILE_OBJECT FileObject, void *Process, void *Context)
{
    (void)FileLock; (void)FileObject; (void)Process; (void)Context;
    return STATUS_SUCCESS;
}
static void *IoGetRequestorProcess(PIRP Irp) { (void)Irp; return NULL; }
static void NtfsLockStreamBucket(PVolumeContextBlock VolCB, unsigned long long FileReference)
{
    (void)VolCB; (void)FileReference;
}
static void NtfsUnlockStreamBucket(PVolumeContextBlock VolCB, unsigned long long FileReference)
{
    (void)VolCB; (void)FileReference;
}
static void NtfsAcquireMetadata(PVolumeContextBlock VolCB) { (void)VolCB; }
static BOOLEAN NtfsAcquireMetadataSharedUnlessHeld(PVolumeContextBlock VolCB) { (void)VolCB; return FALSE; }
static BOOLEAN NtfsLockOpenLinks(PVolumeContextBlock VolCB) { (void)VolCB; return FALSE; }
static void NtfsUnlockOpenLinks(PVolumeContextBlock VolCB, BOOLEAN Locked) { (void)VolCB; (void)Locked; }
static void NtfsReleaseMetadata(PVolumeContextBlock VolCB) { (void)VolCB; }
static void NtfsReleaseMetadataShared(PVolumeContextBlock VolCB) { (void)VolCB; }
static void NtfsSetLinkDeletePending(PFileContextBlock FileCB, BOOLEAN Value)
{
    (void)FileCB; (void)Value;
}
static BOOLEAN NtfsIsLinkDetached(LcbShim *Lcb) { (void)Lcb; return FALSE; }
static void FsRtlNotifyFullChangeDirectory(void *NotifySync, void *NotifyList, void *FsContext, void *FileName,
                                           int Action, int Filter, ULONG Length, void *A, void *B, void *C)
{
    (void)NotifySync; (void)NotifyList; (void)FsContext; (void)FileName;
    (void)Action; (void)Filter; (void)Length; (void)A; (void)B; (void)C;
}
static ERESOURCE_SHIM *NtfsGetMainResource(PFileContextBlock FileCB)
{
    static ERESOURCE_SHIM Resource;
    (void)FileCB;
    return &Resource;
}
static BOOLEAN ExAcquireResourceExclusiveLite(ERESOURCE_SHIM *Resource, BOOLEAN Wait)
{
    (void)Resource; (void)Wait;
    return TRUE;
}
static void ExReleaseResourceLite(ERESOURCE_SHIM *Resource) { (void)Resource; }
static NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock FileCB, BOOLEAN LastHandle)
{
    (void)VolCB; (void)FileCB; (void)LastHandle;
    return STATUS_SUCCESS;
}
static BOOLEAN NtfsVolumeIsReadOnly(void *DiskVolume) { (void)DiskVolume; return FALSE; }
static void NtfsFinalizePendingDelete(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PFILE_OBJECT FileObject, BOOLEAN DeleteLink)
{
    (void)VolCB; (void)FileCB; (void)FileObject; (void)DeleteLink;
}
static void NtfsReportFileChange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Filter, int Action)
{
    (void)VolCB; (void)FileCB; (void)Filter; (void)Action;
}
static void CcUninitializeCacheMap(PFILE_OBJECT FileObject, void *A, void *B)
{
    (void)FileObject; (void)A; (void)B;
}

#include "cleanup_extracted.inc"

#define POISON_STATUS ((NTSTATUS)0xDEADBEEFu)
#define POISON_INFORMATION 0xFEEDFACEull

static int Failures;
static void Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        ++Failures;
    }
}

static void SeedIrp(IRP_SHIM *Irp, FILE_OBJECT_SHIM *FileObject)
{
    memset(Irp, 0, sizeof(*Irp));
    Irp->IoStatus.Status = POISON_STATUS;
    Irp->IoStatus.Information = POISON_INFORMATION;
    Irp->Current.FileObject = FileObject;
    IoCompletionCalls = 0;
}

int main(void)
{
    static DEVICE_OBJECT_SHIM ControlDevice;
    static DEVICE_OBJECT_SHIM VolumeDevice;
    static VolumeContextBlockShim VolCB;
    static FILE_OBJECT_SHIM FileObject;
    IRP_SHIM Irp;
    NTSTATUS Status;

    /* Path 1: the control device completes the IRP immediately. */
    memset(&ControlDevice, 0, sizeof ControlDevice);
    memset(&VolumeDevice, 0, sizeof VolumeDevice);
    memset(&VolCB, 0, sizeof VolCB);
    memset(&FileObject, 0, sizeof FileObject);
    VolumeDevice.DeviceExtension = &VolCB;
    NtfsDiskFileSystemDeviceObject = &ControlDevice;

    SeedIrp(&Irp, &FileObject);
    Status = NtfsFsdCleanup(&ControlDevice, &Irp);
    Check(Status == STATUS_SUCCESS, "control-device cleanup returns success");
    Check(IoCompletionCalls == 1, "control-device cleanup completes the IRP exactly once");
    Check(IoCompletionStatus == STATUS_SUCCESS,
          "control-device completion must write the final status into IoStatus.Status");

    /* Path 2: a file object without context reaches the final completion. */
    SeedIrp(&Irp, &FileObject);
    Status = NtfsFsdCleanup(&VolumeDevice, &Irp);
    Check(Status == STATUS_SUCCESS, "volume cleanup returns success");
    Check(IoCompletionCalls == 1, "volume cleanup completes the IRP exactly once");
    Check(IoCompletionStatus == STATUS_SUCCESS,
          "final completion must write the final status into IoStatus.Status");

    if (Failures)
    {
        fprintf(stderr, "ntfs_cleanup_iostatus: %d failure(s)\n", Failures);
        return 1;
    }
    printf("PASS: cleanup completion writes IoStatus.Status at both completion points\n");
    return 0;
}
