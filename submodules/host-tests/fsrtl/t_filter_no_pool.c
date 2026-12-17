/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The file system under many filters still locks its own file when the pool is empty
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/fsrtl/fsfilterctrl.c"
#include <hostrt.h>

#define DEVICES 12

static DEVICE_OBJECT Devices[DEVICES];
static EXTENDED_DEVOBJ_EXTENSION Extensions[DEVICES];
static DRIVER_OBJECT Filter, FileSystem;
static EXTENDED_DRIVER_EXTENSION FilterExtension, FileSystemExtension;
static FS_FILTER_CALLBACKS FilterCallbacks, FileSystemCallbacks;
static FAST_IO_DISPATCH FastIo;
static FSRTL_ADVANCED_FCB_HEADER Header;
static ERESOURCE Resource;
static ULONG Filtered, Acquired, Released;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return NULL;
}

PDEVICE_OBJECT NTAPI IoGetBaseFileSystemDeviceObject(PFILE_OBJECT FileObject)
{
    return &Devices[DEVICES - 1];
}

PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT FileObject)
{
    return &Devices[0];
}

static NTSTATUS NTAPI FilterAcquire(PFS_FILTER_CALLBACK_DATA Data, PVOID *CompletionContext)
{
    Filtered++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FileSystemAcquire(PFS_FILTER_CALLBACK_DATA Data, PVOID *CompletionContext)
{
    HOST_CHECK(Data->DeviceObject == &Devices[DEVICES - 1]);
    Acquired++;
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Resource, TRUE);
    return STATUS_FILE_LOCKED_WITH_WRITERS;
}

static VOID NTAPI FileSystemRelease(PFILE_OBJECT FileObject)
{
    Released++;
    ExReleaseResourceLite(&Resource);
    KeLeaveCriticalRegion();
}

int main(void)
{
    static FILE_OBJECT FileObject;
    NTSTATUS Status;
    ULONG i;

    ExInitializeResourceLite(&Resource);
    Header.Resource = &Resource;
    FileObject.FsContext = &Header;
    FilterCallbacks.SizeOfFsFilterCallbacks = sizeof(FilterCallbacks);
    FilterCallbacks.PreAcquireForSectionSynchronization = FilterAcquire;
    FilterExtension.FsFilterCallbacks = &FilterCallbacks;
    Filter.DriverExtension = (PDRIVER_EXTENSION)&FilterExtension;
    FileSystemCallbacks.SizeOfFsFilterCallbacks = sizeof(FileSystemCallbacks);
    FileSystemCallbacks.PreAcquireForSectionSynchronization = FileSystemAcquire;
    FileSystemExtension.FsFilterCallbacks = &FileSystemCallbacks;
    FileSystem.DriverExtension = (PDRIVER_EXTENSION)&FileSystemExtension;
    FastIo.SizeOfFastIoDispatch = sizeof(FastIo);
    FastIo.ReleaseFileForNtCreateSection = FileSystemRelease;
    FileSystem.FastIoDispatch = &FastIo;
    for (i = 0; i < DEVICES; i++)
    {
        Devices[i].DriverObject = i == DEVICES - 1 ? &FileSystem : &Filter;
        Devices[i].DeviceObjectExtension = (PDEVOBJ_EXTENSION)&Extensions[i];
        Extensions[i].AttachedTo = i == DEVICES - 1 ? NULL : &Devices[i + 1];
    }

    Status = FsRtlAcquireToCreateMappedSection(&FileObject, PAGE_EXECUTE);
    HOST_CHECK_MSG(Status == STATUS_FILE_LOCKED_WITH_WRITERS && Acquired == 1, "the lock returned 0x%08X after %u calls",
                   (unsigned)Status, (unsigned)Acquired);
    HOST_CHECK(Filtered == FSRTL_FILTER_INLINE_DEVICES - 1);
    HOST_CHECK(Resource.ActiveCount == 1);
    FsRtlReleaseFile(&FileObject);
    HOST_CHECK(Released == 1 && !Resource.ActiveCount);
    HOST_CHECK_MSG(KeGetCurrentThread()->KernelApcDisable == 0, "the thread is left with an APC disable count of %d",
                   (int)KeGetCurrentThread()->KernelApcDisable);
    return HOST_CHECK_DONE();
}
