/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NtfsFsdDeviceControl fails a request that is not a volume open instead of dereferencing the NULL device extension of the file system control device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfsinit.c"
#include <hostrt.h>

#include <errno.h>
#include <signal.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }

static int FlushCalls;
static PDEVICE_OBJECT FlushedDevice;
NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT DeviceObject) { ++FlushCalls; FlushedDevice = DeviceObject; return STATUS_SUCCESS; }

/* The lower stack holds a forwarded packet for its caller, which completes it itself */
static BOOLEAN ForwardResult;
static int ForwardCalls;
static PDEVICE_OBJECT ForwardTarget;
BOOLEAN IoForwardIrpSynchronously(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    ++ForwardCalls;
    ForwardTarget = DeviceObject;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    return ForwardResult;
}

static NTSTATUS LowerStatus;
static int LowerCalls;
static PDEVICE_OBJECT LowerTarget;
static PIO_STACK_LOCATION LowerStack;
static NTSTATUS LowerDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    ++LowerCalls;
    LowerTarget = DeviceObject;
    LowerStack = IoGetCurrentIrpStackLocation(Irp);
    Irp->IoStatus.Status = LowerStatus;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return LowerStatus;
}

/* A request as the I/O manager hands it to the file system: one location, positioned at the top */
static PIRP NewRequest(PDEVICE_OBJECT Device, PFILE_OBJECT File, ULONG IoControlCode)
{
    PIO_STACK_LOCATION Stack;
    PIRP Irp = IoAllocateIrp(1, FALSE);
    if (!Irp)
        return NULL;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->DeviceObject = Device;
    Stack->FileObject = File;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    return Irp;
}

/* The control-device case runs in a child: the unfixed code dereferences the NULL device extension and dies with SIGSEGV */
static void CheckControlDevice(void)
{
    pid_t Pid = fork();
    if (Pid == 0)
    {
        static DEVICE_OBJECT ControlDevice;
        NTSTATUS Status;
        PIRP Irp = NewRequest(&ControlDevice, NULL, 0x90000);
        if (!Irp)
            _exit(3);
        NtfsDiskFileSystemDeviceObject = &ControlDevice;
        ControlDevice.DeviceExtension = NULL;
        Status = NtfsFsdDeviceControl(&ControlDevice, Irp);
        _exit(Status == STATUS_INVALID_DEVICE_REQUEST && Irp->IoStatus.Status == Status &&
              Irp->IoStatus.Information == 0 && HostCompletedIrps == 1 &&
              LowerCalls == 0 && FlushCalls == 0 && ForwardCalls == 0 ? 0 : 2);
    }
    HOST_CHECK(Pid >= 0);
    if (Pid < 0)
    {
        fprintf(stderr, "the control-device child could not be started: %s\n", strerror(errno));
        return;
    }
    {
        int Status = 0;
        BOOLEAN Waited = waitpid(Pid, &Status, 0) == Pid;
        HOST_CHECK(Waited);
        if (!Waited)
        {
            fprintf(stderr, "the control-device child was not waited for: %s\n", strerror(errno));
            return;
        }
        if (WIFSIGNALED(Status))
        {
            HOST_CHECK_MSG(!WIFSIGNALED(Status), "device control on the control device died with signal %d", WTERMSIG(Status));
        }
        else
        {
            HOST_CHECK(WIFEXITED(Status) && WEXITSTATUS(Status) == 0);
        }
    }
}

int main(void)
{
    static DRIVER_OBJECT LowerDriver;
    static DEVICE_OBJECT VolumeDevice, StorageDevice;
    static FILE_OBJECT FileObject;
    static VolumeContextBlock Volume;
    static FileContextBlock File;
    ULONG Completed;

    /* 1. Control device: the request is failed, not forwarded, and nothing crashes. */
    CheckControlDevice();

    StorageDevice.DriverObject = &LowerDriver;
    LowerDriver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = LowerDispatch;
    ExInitializeResourceLite(&Volume.MetadataResource);
    Volume.StorageDevice = &StorageDevice;
    VolumeDevice.DeviceExtension = &Volume;
    FileObject.FsContext2 = &File;

    /* 2. Volume device, a file object that is not a volume open: failed. */
    {
        PIRP Irp = NewRequest(&VolumeDevice, &FileObject, 0x90000);
        NTSTATUS Status;
        HOST_CHECK(Irp != NULL);
        if (!Irp)
            return HOST_CHECK_DONE();
        Completed = HostCompletedIrps;
        Status = NtfsFsdDeviceControl(&VolumeDevice, Irp);
        HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
        HOST_CHECK(Irp->IoStatus.Status == STATUS_INVALID_PARAMETER && Irp->IoStatus.Information == 0);
        HOST_CHECK(HostCompletedIrps == Completed + 1);
        HOST_CHECK(LowerCalls == 0 && ForwardCalls == 0 && FlushCalls == 0);
        IoFreeIrp(Irp);
    }

    /* 3. Volume device, volume open, an ordinary request: passed down with its parameters. */
    File.IsVolumeOpen = TRUE;
    LowerStatus = STATUS_SUCCESS;
    {
        PIO_STACK_LOCATION Stack;
        PIRP Irp = NewRequest(&VolumeDevice, &FileObject, 0x90000);
        NTSTATUS Status;
        HOST_CHECK(Irp != NULL);
        if (!Irp)
            return HOST_CHECK_DONE();
        Stack = IoGetCurrentIrpStackLocation(Irp);
        Completed = HostCompletedIrps;
        Status = NtfsFsdDeviceControl(&VolumeDevice, Irp);
        HOST_CHECK(LowerCalls == 1 && LowerTarget == &StorageDevice);
        HOST_CHECK(LowerStack == Stack && Stack->FileObject == &FileObject &&
                   Stack->Parameters.DeviceIoControl.IoControlCode == 0x90000);
        HOST_CHECK(HostCompletedIrps == Completed + 1);
        HOST_CHECK(Status == STATUS_SUCCESS && Irp->IoStatus.Status == STATUS_SUCCESS);
        HOST_CHECK(ForwardCalls == 0 && FlushCalls == 0);
        IoFreeIrp(Irp);
    }

    /* 4. Volume device, volume open, flush and hold: the volume is flushed and the request forwarded before completion. */
    {
        PIRP Irp = NewRequest(&VolumeDevice, &FileObject, IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES);
        NTSTATUS Status;
        HOST_CHECK(Irp != NULL);
        if (!Irp)
            return HOST_CHECK_DONE();
        ForwardResult = TRUE;
        Completed = HostCompletedIrps;
        Status = NtfsFsdDeviceControl(&VolumeDevice, Irp);
        HOST_CHECK(FlushCalls == 1 && FlushedDevice == &StorageDevice);
        HOST_CHECK(ForwardCalls == 1 && ForwardTarget == &StorageDevice);
        HOST_CHECK(HostCompletedIrps == Completed + 1);
        HOST_CHECK(Status == STATUS_SUCCESS && Irp->IoStatus.Status == STATUS_SUCCESS);
        HOST_CHECK(!ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource) && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
        IoFreeIrp(Irp);
    }

    /* 5. The same request when the storage device does not take it: failed, completed once. */
    {
        PIRP Irp = NewRequest(&VolumeDevice, &FileObject, IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES);
        NTSTATUS Status;
        HOST_CHECK(Irp != NULL);
        if (!Irp)
            return HOST_CHECK_DONE();
        ForwardResult = FALSE;
        Completed = HostCompletedIrps;
        Status = NtfsFsdDeviceControl(&VolumeDevice, Irp);
        HOST_CHECK(Status == STATUS_UNSUCCESSFUL && Irp->IoStatus.Status == STATUS_UNSUCCESSFUL);
        HOST_CHECK(HostCompletedIrps == Completed + 1);
        IoFreeIrp(Irp);
    }

    HOST_CHECK(LowerCalls == 1);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
