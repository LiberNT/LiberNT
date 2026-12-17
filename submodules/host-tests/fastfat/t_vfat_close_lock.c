/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deleting a FAT file holds the directory resource while an unused image of the file is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/vfatfs/vfat.h"
#include "drivers/filesystems/vfatfs/finfo.c"
#include <hostrt.h>

static DEVICE_EXTENSION Vcb;
static ULONG Closes;

/* Closing the last reference of an unused image sends IRP_MJ_CLOSE, which takes the directory resource exclusively */
BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionPointer, MMFLUSH_TYPE FlushType)
{
    Closes++;
    HOST_CHECK_MSG(ExIsResourceAcquiredExclusiveLite(&Vcb.DirResource), "the image is closed without the directory resource");
    return TRUE;
}

BOOLEAN vfatFCBIsRoot(PVFATFCB FCB)
{
    return FALSE;
}

BOOLEAN IsDotOrDotDot(PCUNICODE_STRING Name)
{
    return FALSE;
}

int main(void)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    static IO_STACK_LOCATION Stack;
    static VFAT_IRP_CONTEXT Context;
    static VFATFCB Fcb;
    static UCHAR Attributes = FILE_ATTRIBUTE_ARCHIVE;
    static IRP Irp;
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    NTSTATUS Status;

    ExInitializeResourceLite(&Vcb.DirResource);
    ExInitializeResourceLite(&Fcb.MainResource);
    Fcb.Attributes = &Attributes;
    Vcb.FatInfo.BytesPerCluster = 4096;
    Device.DeviceExtension = &Vcb;
    FileObject.FsContext = &Fcb;
    FileObject.SectionObjectPointer = &Fcb.SectionObjectPointers;
    Stack.Parameters.SetFile.FileInformationClass = FileDispositionInformation;
    Stack.Parameters.SetFile.Length = sizeof(Disposition);
    Irp.AssociatedIrp.SystemBuffer = &Disposition;
    Context.Irp = &Irp;
    Context.DeviceObject = &Device;
    Context.DeviceExt = &Vcb;
    Context.Flags = IRPCONTEXT_CANWAIT;
    Context.Stack = &Stack;
    Context.FileObject = &FileObject;

    Status = VfatSetInformation(&Context);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && FileObject.DeletePending && Closes == 1, "the delete returned 0x%08X",
                   (unsigned)Status);
    HOST_CHECK(!Vcb.DirResource.ActiveCount && !Fcb.MainResource.ActiveCount);
    return HOST_CHECK_DONE();
}
