/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NtfsFsdDeviceControl must fail requests that are not volume opens
 *              instead of dereferencing the NULL device extension of the file
 *              system control device
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Contract basis: MS Learn "IRP_MJ_DEVICE_CONTROL" (file system and filter
 * drivers): the driver determines whether the request was issued on a handle
 * that is a volume open; if so it passes the IRP to the storage device, and
 * "if not, the driver should fail the IRP".
 *
 * The function under test is extracted verbatim from the real
 * drivers/filesystems/ntfs_new/ntfsinit.c by extract_devctl.py at build time;
 * this file supplies only the shim types and the kernel-service mocks around
 * it. The control-device case runs in a forked child because the unfixed
 * implementation dereferences the NULL device extension and dies with SIGSEGV,
 * while the fixed one completes the IRP and exits cleanly.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned char UCHAR;
typedef unsigned long ULONG;
typedef void VOID;

#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS 0L
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010L)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES 0x53C018u
#define IO_NO_INCREMENT 0
#define NTAPI
#define _Function_class_(x)
#define _In_
#define _Inout_

typedef struct _IO_STATUS_BLOCK
{
    NTSTATUS Status;
    unsigned long long Information;
} IO_STATUS_BLOCK;

typedef struct _FILE_OBJECT { int Unused; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct _DEVICE_OBJECT
{
    void *DeviceExtension;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct _IO_STACK_LOCATION
{
    UCHAR MajorFunction;
    PFILE_OBJECT FileObject;
    union
    {
        struct { ULONG IoControlCode; } DeviceIoControl;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

typedef struct _IRP
{
    IO_STATUS_BLOCK IoStatus;
    IO_STACK_LOCATION Current;
} IRP, *PIRP;

/* Layout mirror of the production ctxblks.h prefix the function uses:
 * the only field it reads is StorageDevice, the second pointer. */
typedef struct _VolumeContextBlock
{
    void *DiskVolume;
    PDEVICE_OBJECT StorageDevice;
    char Rest[4096];
} VolumeContextBlock, *PVolumeContextBlock;

typedef struct _FileContextBlock
{
    BOOLEAN IsVolumeOpen;
    char Rest[512];
} FileContextBlock, *PFileContextBlock;

static PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;

/* ---- kernel-service mocks ---- */
static IO_STACK_LOCATION *IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Current; }
static int CompletedCount;
static void IoCompleteRequest(PIRP Irp, int Boost) { (void)Boost; ++CompletedCount; }
static int SkipCount;
static void IoSkipCurrentIrpStackLocation(PIRP Irp) { (void)Irp; ++SkipCount; }
static NTSTATUS LowerStatus = STATUS_UNSUCCESSFUL;
static int LowerCalls;
static PDEVICE_OBJECT LowerTarget;
static NTSTATUS IoCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    (void)Irp;
    ++LowerCalls;
    LowerTarget = Device;
    return LowerStatus;
}
static BOOLEAN ForwardSyncResult = TRUE;
static int ForwardSyncCalls;
static BOOLEAN IoForwardIrpSynchronously(PDEVICE_OBJECT Device, PIRP Irp)
{
    (void)Device; (void)Irp;
    ++ForwardSyncCalls;
    return ForwardSyncResult;
}
static FileContextBlock *NextFileContext;
static FileContextBlock *NtfsGetFileContext(PFILE_OBJECT FileObject)
{
    (void)FileObject;
    return NextFileContext;
}
static void NtfsAcquireMetadata(PVolumeContextBlock Block) { (void)Block; }
static void NtfsReleaseMetadata(PVolumeContextBlock Block) { (void)Block; }
static int FlushCalls;
static void NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Device) { (void)Device; ++FlushCalls; }
static void KeEnterCriticalRegion(void) {}
static void KeLeaveCriticalRegion(void) {}

#include "devctl_extracted.inc"

static int Failures;
static void Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        ++Failures;
    }
}

/* The control-device case runs in a child: unfixed code dereferences the NULL
 * device extension and dies with SIGSEGV; fixed code completes the IRP. */
static void CheckControlDevice(void)
{
    pid_t Pid = fork();
    if (Pid == 0)
    {
        DEVICE_OBJECT ControlDevice;
        FILE_OBJECT FileObject;
        IRP Irp;

        memset(&ControlDevice, 0, sizeof(ControlDevice));
        memset(&FileObject, 0, sizeof(FileObject));
        memset(&Irp, 0, sizeof(Irp));
        NtfsDiskFileSystemDeviceObject = &ControlDevice;
        ControlDevice.DeviceExtension = NULL; /* control device is created with extension size 0 */
        Irp.Current.FileObject = &FileObject;
        Irp.Current.Parameters.DeviceIoControl.IoControlCode = 0x90000;
        CompletedCount = LowerCalls = 0;

        {
            NTSTATUS Status = NtfsFsdDeviceControl(&ControlDevice, &Irp);
            /* Correct behavior: the IRP is failed, never forwarded. */
            if (CompletedCount == 1 &&
                !NT_SUCCESS(Status) &&
                Irp.IoStatus.Status == Status &&
                LowerCalls == 0)
                _exit(0);
        }
        _exit(2);
    }
    if (Pid < 0)
    {
        fprintf(stderr, "FAIL: the control-device child could not be started: %s\n", strerror(errno));
        ++Failures;
        return;
    }
    {
        int Status = 0;
        if (waitpid(Pid, &Status, 0) != Pid)
        {
            fprintf(stderr, "FAIL: the control-device child was not waited for: %s\n", strerror(errno));
            ++Failures;
            return;
        }
        if (WIFSIGNALED(Status))
        {
            fprintf(stderr, "FAIL: device control on the control device crashed on the NULL device extension (signal %d)\n",
                    WTERMSIG(Status));
            ++Failures;
        }
        else if (!WIFEXITED(Status) || WEXITSTATUS(Status) != 0)
        {
            fprintf(stderr, "FAIL: control-device request was not failed as required (child status 0x%x)\n", Status);
            ++Failures;
        }
    }
}

static void ResetDispatchState(void)
{
    CompletedCount = LowerCalls = SkipCount = 0;
}

int main(void)
{
    /* 1. Control device: must fail the IRP, not crash. */
    CheckControlDevice();

    /* 2. Volume device, file object that is not a volume open: fail. */
    {
        DEVICE_OBJECT VolumeDevice = { 0 };
        DEVICE_OBJECT StorageDevice = { 0 };
        VolumeContextBlock VolCB;
        FileContextBlock FileCB;
        FILE_OBJECT FileObject = { 0 };
        IRP Irp;
        NTSTATUS Status;

        memset(&VolCB, 0, sizeof(VolCB));
        memset(&FileCB, 0, sizeof(FileCB));
        memset(&Irp, 0, sizeof(Irp));
        VolCB.StorageDevice = &StorageDevice;
        VolumeDevice.DeviceExtension = &VolCB;
        FileCB.IsVolumeOpen = FALSE;
        NextFileContext = &FileCB;
        Irp.Current.FileObject = &FileObject;
        Irp.Current.Parameters.DeviceIoControl.IoControlCode = 0x90000;
        ResetDispatchState();

        Status = NtfsFsdDeviceControl(&VolumeDevice, &Irp);
        Check(Status == STATUS_INVALID_PARAMETER && CompletedCount == 1 && LowerCalls == 0,
              "non-volume-open file object on the volume device must fail without forwarding");
    }

    /* 3. Volume device, volume open, ordinary IOCTL: forwarded to storage. */
    {
        DEVICE_OBJECT VolumeDevice = { 0 };
        DEVICE_OBJECT StorageDevice = { 0 };
        VolumeContextBlock VolCB;
        FileContextBlock FileCB;
        FILE_OBJECT FileObject = { 0 };
        IRP Irp;
        NTSTATUS Status;

        memset(&VolCB, 0, sizeof(VolCB));
        memset(&FileCB, 0, sizeof(FileCB));
        memset(&Irp, 0, sizeof(Irp));
        VolCB.StorageDevice = &StorageDevice;
        VolumeDevice.DeviceExtension = &VolCB;
        FileCB.IsVolumeOpen = TRUE;
        NextFileContext = &FileCB;
        Irp.Current.FileObject = &FileObject;
        Irp.Current.Parameters.DeviceIoControl.IoControlCode = 0x90000;
        ResetDispatchState();
        LowerStatus = STATUS_SUCCESS;

        Status = NtfsFsdDeviceControl(&VolumeDevice, &Irp);
        Check(LowerCalls == 1 && LowerTarget == &StorageDevice && SkipCount == 1 &&
              CompletedCount == 0 && Status == STATUS_SUCCESS,
              "volume-open device control must be forwarded to the storage device");
    }

    /* 4. Volume device, volume open, flush-and-hold: synchronous handling. */
    {
        DEVICE_OBJECT VolumeDevice = { 0 };
        DEVICE_OBJECT StorageDevice = { 0 };
        VolumeContextBlock VolCB;
        FileContextBlock FileCB;
        FILE_OBJECT FileObject = { 0 };
        IRP Irp;
        NTSTATUS Status;

        memset(&VolCB, 0, sizeof(VolCB));
        memset(&FileCB, 0, sizeof(FileCB));
        memset(&Irp, 0, sizeof(Irp));
        VolCB.StorageDevice = &StorageDevice;
        VolumeDevice.DeviceExtension = &VolCB;
        FileCB.IsVolumeOpen = TRUE;
        NextFileContext = &FileCB;
        Irp.Current.FileObject = &FileObject;
        Irp.Current.Parameters.DeviceIoControl.IoControlCode = IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES;
        ResetDispatchState();
        FlushCalls = ForwardSyncCalls = 0;
        ForwardSyncResult = TRUE;
        Irp.IoStatus.Status = STATUS_SUCCESS;

        Status = NtfsFsdDeviceControl(&VolumeDevice, &Irp);
        Check(FlushCalls == 1 && ForwardSyncCalls == 1 && CompletedCount == 1 &&
              Status == STATUS_SUCCESS,
              "flush-and-hold must flush, forward synchronously and complete");
    }

    if (Failures)
    {
        fprintf(stderr, "ntfs_device_control: %d failure(s)\n", Failures);
        return 1;
    }
    printf("PASS: device control fails non-volume requests and forwards volume ones\n");
    return 0;
}
