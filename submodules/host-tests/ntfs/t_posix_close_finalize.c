/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     POSIX-unlinked files must be finalized when their backing file objects close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/close.c"
#include <hostrt.h>

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static DEVICE_OBJECT Device = { .DeviceExtension = &Volume };
static FILE_OBJECT Object;
static PFileContextBlock File;
static int Record;
static char Order[16];
static ULONG Events;

static VOID Note(char Event) { HOST_CHECK(Events < sizeof(Order) - 1); Order[Events++] = Event; }

VOID NtfsRemoveOpenLink(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    HOST_CHECK(VolCB == &Volume && FileCB == File && KeAreApcsDisabled());
    Note('L');
}

VOID NtfsFinalizePendingDelete(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PFILE_OBJECT FileObject,
                               BOOLEAN DeleteLink)
{
    HOST_CHECK(VolCB == &Volume && FileCB == File && FileObject == &Object);
    HOST_CHECK_MSG(!DeleteLink, "the name is already gone");
    HOST_CHECK(!KeAreApcsDisabled() && Object.FsContext == File);
    Note('F');
}

VOID NtfsFileRecordDestroy(PNtfsFileRecord Rec) { HOST_CHECK(Rec == (PVOID)&Record); Note('R'); }
VOID NtfsReleaseCachedRecord(PVolumeContextBlock VolCB, struct _NtfsCachedRecord *Cached) { HOST_CHECK(Cached == (PVOID)&Record); Note('C'); }
VOID NtfsTxfReleaseFileContext(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { HOST_CHECK(FileCB == File); }
VOID NtfsPagingFileClose(PFileContextBlock FileCB) { HOST_CHECK(FileCB == File); }
VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, PStreamContextBlock StreamCB) { HOST_CHECK(StreamCB == &Stream); Note('S'); }

static VOID Close(BOOLEAN Unlinked, BOOLEAN Cached, const char *Expected)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;

    File = ExAllocatePoolZero(NonPagedPool, sizeof(*File), TAG_NTFS);
    ExInitializeResourceLite(&File->MainResource);
    ExInitializeResourceLite(&File->PagingIoResource);
    Stream.Unlinked = Unlinked;
    File->StreamCB = &Stream;
    File->FileRec = (PVOID)&Record;
    File->CachedRecord = Cached ? (PVOID)&Record : NULL;
    File->FileName.Buffer = File->InlineFileName;
    File->FileName.Length = sizeof(WCHAR);
    File->FileName.MaximumLength = sizeof(File->InlineFileName);
    Object.FsContext = Object.FsContext2 = File;
    RtlZeroMemory(Order, sizeof(Order));
    Events = 0;
    Stack->MajorFunction = IRP_MJ_CLOSE;
    Stack->FileObject = &Object;
    HOST_CHECK(NtfsFsdClose(&Device, Irp) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 1 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strcmp(Order, Expected), "order %s, expected %s", Order, Expected);
    HOST_CHECK(Object.FsContext == NULL && Object.FsContext2 == NULL && !KeAreApcsDisabled());
    HOST_CHECK(ExQueryDepthSList(&Volume.IdleFcbList) == 1);
    HOST_CHECK(InterlockedPopEntrySList(&Volume.IdleFcbList) == &File->IdleLink);
    ExFreePoolWithTag(File, TAG_NTFS);
    IoFreeIrp(Irp);
}

int main(void)
{
    InitializeSListHead(&Volume.IdleFcbList);
    /* The record and the stream are needed to delete the file, and no other open may be counted by then */
    Close(TRUE, FALSE, "LFRS");
    Close(TRUE, TRUE, "LFCS");
    Close(FALSE, FALSE, "LRS");
    return HOST_CHECK_DONE();
}
