/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Btrfs opens files by 64-bit FileId and 128-bit FILE_ID_128
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/filesystems/btrfs/btrfsp.h"
#include "drivers/filesystems/btrfs/create.c"
#include <hostrt.h>

static BTRFS_VCB Vcb;
static BTRFS_FCB StubFcb;
static ULONGLONG LastRootId;
static ULONGLONG LastInode;
static BOOLEAN LastNameWasNull;
static ULONG FindRootCalls;

BOOLEAN BtrfsIsFsDevice(PDEVICE_OBJECT DeviceObject)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return FALSE;
}

PBTRFS_VCB BtrfsDeviceVcb(PDEVICE_OBJECT DeviceObject)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return &Vcb;
}

NTSTATUS BtrfsCompleteRequest(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    return Status;
}

NTSTATUS BtrfsFindRoot(PBTRFS_VCB Volume, ULONGLONG Id, PBTRFS_ROOT Root)
{
    UNREFERENCED_PARAMETER(Volume);
    FindRootCalls++;
    if (Id != 257) return STATUS_OBJECT_NAME_NOT_FOUND;
    RtlZeroMemory(Root, sizeof(*Root));
    Root->Id = 257;
    Root->RootDirId = 256;
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsGetFcb(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Inode, PCUNICODE_STRING Name, PBTRFS_FCB *Fcb)
{
    LastRootId = Root->Id;
    LastInode = Inode;
    LastNameWasNull = (Name == NULL);
    if (Inode != 300) return STATUS_OBJECT_NAME_NOT_FOUND;
    RtlZeroMemory(&StubFcb, sizeof(StubFcb));
    StubFcb.Signature = BTRFS_FCB_SIGNATURE;
    StubFcb.Vcb = Volume;
    StubFcb.Root = *Root;
    StubFcb.Inode = Inode;
    StubFcb.References = 1;
    ExInitializeResourceLite(&StubFcb.MainResource);
    *Fcb = &StubFcb;
    return STATUS_SUCCESS;
}

VOID BtrfsDereferenceFcb(PBTRFS_FCB Fcb)
{
    if (Fcb->References > 0) Fcb->References--;
}

VOID NTAPI IoSetShareAccess(ACCESS_MASK DesiredAccess, ULONG DesiredShareAccess, PFILE_OBJECT FileObject, PSHARE_ACCESS ShareAccess)
{
    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(DesiredShareAccess);
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(ShareAccess);
}

NTSTATUS NTAPI IoCheckShareAccess(ACCESS_MASK DesiredAccess, ULONG DesiredShareAccess, PFILE_OBJECT FileObject, PSHARE_ACCESS ShareAccess, BOOLEAN Update)
{
    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(DesiredShareAccess);
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(ShareAccess);
    UNREFERENCED_PARAMETER(Update);
    return STATUS_SUCCESS;
}

VOID NTAPI IoUpdateShareAccess(PFILE_OBJECT FileObject, PSHARE_ACCESS ShareAccess)
{
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(ShareAccess);
}

static NTSTATUS RunOpenById(
    PFILE_OBJECT Related,
    const void *IdBytes,
    USHORT IdLen,
    ULONG Disposition,
    ULONG ExtraOptions,
    UCHAR StackFlags,
    PFILE_OBJECT FileOut,
    PULONG_PTR InfoOut)
{
    static DEVICE_OBJECT Device;
    static IO_SECURITY_CONTEXT SecCtx;
    static ACCESS_STATE AccessState;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;
    NTSTATUS Status;

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    ExInitializeResourceLite(&Vcb.Resource);
    Vcb.Writable = TRUE;
    Vcb.DefaultRoot.Id = BTRFS_FS_TREE_OBJECTID;
    Vcb.DefaultRoot.RootDirId = 256;
    LastRootId = 0;
    LastInode = 0;
    LastNameWasNull = FALSE;
    FindRootCalls = 0;

    RtlZeroMemory(FileOut, sizeof(*FileOut));
    FileOut->RelatedFileObject = Related;
    FileOut->FileName.Buffer = (PWCHAR)IdBytes;
    FileOut->FileName.Length = IdLen;
    FileOut->FileName.MaximumLength = IdLen;

    RtlZeroMemory(&SecCtx, sizeof(SecCtx));
    RtlZeroMemory(&AccessState, sizeof(AccessState));
    SecCtx.AccessState = &AccessState;
    SecCtx.DesiredAccess = FILE_READ_DATA;

    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = FileOut;
    Stack->Flags = StackFlags;
    Stack->Parameters.Create.SecurityContext = &SecCtx;
    Stack->Parameters.Create.Options = (Disposition << 24) | FILE_OPEN_BY_FILE_ID | ExtraOptions;
    Stack->Parameters.Create.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE;

    Status = BtrfsDispatchCreate(&Device, Irp);
    if (InfoOut != NULL) *InfoOut = Irp->IoStatus.Information;
    IoFreeIrp(Irp);
    return Status;
}

static VOID FreeCcb(PFILE_OBJECT File)
{
    PBTRFS_CCB Ccb = File->FsContext2;
    if (Ccb != NULL)
    {
        ExFreePoolWithTag(Ccb, 0);
        File->FsContext2 = NULL;
    }
}

int main(void)
{
    FILE_OBJECT File, Related;
    BTRFS_FCB RelatedFcb;
    BTRFS_CCB RelatedCcb;
    ULONG_PTR Info = 0;
    ULONGLONG Id64;
    ULONGLONG Id128[2];
    ULONG BadId = 300;
    NTSTATUS Status;

    Id64 = 300;
    Status = RunOpenById(NULL, &Id64, sizeof(Id64), FILE_OPEN, 0, 0, &File, &Info);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "64-bit default root open returned 0x%08X", (unsigned)Status);
    HOST_CHECK(Info == FILE_OPENED);
    HOST_CHECK(LastRootId == BTRFS_FS_TREE_OBJECTID && LastInode == 300 && LastNameWasNull);
    if (NT_SUCCESS(Status))
    {
        PBTRFS_CCB Ccb = File.FsContext2;
        HOST_CHECK(Ccb != NULL && Ccb->ParentInode == 0 && Ccb->ParentRootId == 0);
        HOST_CHECK(Ccb != NULL && Ccb->FullName.Length == sizeof(WCHAR) && Ccb->FullName.Buffer[0] == L'\\');
        FreeCcb(&File);
    }

    RtlZeroMemory(&Related, sizeof(Related));
    RtlZeroMemory(&RelatedFcb, sizeof(RelatedFcb));
    RtlZeroMemory(&RelatedCcb, sizeof(RelatedCcb));
    RelatedFcb.Signature = BTRFS_FCB_SIGNATURE;
    RelatedFcb.Volume = TRUE;
    RelatedFcb.Root.Id = 257;
    Related.FsContext = &RelatedFcb;
    Related.FsContext2 = &RelatedCcb;
    Id64 = 300;
    Status = RunOpenById(&Related, &Id64, sizeof(Id64), FILE_OPEN, 0, 0, &File, &Info);
    HOST_CHECK(Status == STATUS_SUCCESS && LastRootId == BTRFS_FS_TREE_OBJECTID && LastInode == 300);
    FreeCcb(&File);

    RelatedFcb.Volume = FALSE;
    RelatedFcb.Root.Id = 257;
    RelatedFcb.Root.RootDirId = 256;
    Id64 = (257ULL << 48) ^ 300ULL;
    Status = RunOpenById(&Related, &Id64, sizeof(Id64), FILE_OPEN, 0, 0, &File, &Info);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "64-bit subvol open returned 0x%08X", (unsigned)Status);
    HOST_CHECK(LastRootId == 257 && LastInode == 300);
    FreeCcb(&File);

    Id64 = (257ULL << 48);
    Status = RunOpenById(&Related, &Id64, sizeof(Id64), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND);

    RelatedFcb.Signature = 0xDEADBEEF;
    Id64 = 300;
    Status = RunOpenById(&Related, &Id64, sizeof(Id64), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);

    Id128[0] = 300;
    Id128[1] = BTRFS_FS_TREE_OBJECTID;
    Status = RunOpenById(NULL, Id128, sizeof(Id128), FILE_OPEN, 0, 0, &File, &Info);
    HOST_CHECK(Status == STATUS_SUCCESS && FindRootCalls == 0 && LastRootId == BTRFS_FS_TREE_OBJECTID && LastInode == 300);
    FreeCcb(&File);

    Id128[0] = 300;
    Id128[1] = 257;
    Status = RunOpenById(NULL, Id128, sizeof(Id128), FILE_OPEN, 0, 0, &File, &Info);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "128-bit open returned 0x%08X", (unsigned)Status);
    HOST_CHECK(FindRootCalls == 1 && LastRootId == 257 && LastInode == 300);
    FreeCcb(&File);

    Id128[0] = 300;
    Id128[1] = 999;
    Status = RunOpenById(NULL, Id128, sizeof(Id128), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND && FindRootCalls == 1);

    Id128[0] = 0;
    Id128[1] = 257;
    Status = RunOpenById(NULL, Id128, sizeof(Id128), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND && FindRootCalls == 0);
    Id128[0] = 300;
    Id128[1] = 0;
    Status = RunOpenById(NULL, Id128, sizeof(Id128), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND && FindRootCalls == 0);

    Status = RunOpenById(NULL, &Id64, 0, FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);

    Status = RunOpenById(NULL, NULL, sizeof(Id64), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);

    Status = RunOpenById(NULL, &BadId, sizeof(BadId), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);

    Id64 = 300;
    Status = RunOpenById(NULL, &Id64, sizeof(Id64), FILE_CREATE, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);

    Status = RunOpenById(NULL, &Id64, sizeof(Id64), FILE_OPEN, 0, SL_OPEN_TARGET_DIRECTORY, &File, NULL);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);

    Id64 = 0;
    Status = RunOpenById(NULL, &Id64, sizeof(Id64), FILE_OPEN, 0, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND);

    Id64 = 300;
    Status = RunOpenById(NULL, &Id64, sizeof(Id64), FILE_OPEN, FILE_DELETE_ON_CLOSE, 0, &File, NULL);
    HOST_CHECK(Status == STATUS_CANNOT_DELETE);

    HostPoolFailAfter = 1;
    Id64 = 300;
    Status = RunOpenById(NULL, &Id64, sizeof(Id64), FILE_OPEN, 0, 0, &File, NULL);
    HostPoolFailAfter = 0;
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && StubFcb.References == 0);

    return HOST_CHECK_DONE();
}

