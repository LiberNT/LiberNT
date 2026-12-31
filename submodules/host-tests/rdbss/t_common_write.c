/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An RDBSS write past the cache, a new size and an overwrite keep what programs have mapped of the file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The source casts to volatile long *, 64 bits wide here, for routines that take 32 bits */
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

static int FcbHeld, PagingHeld;
static BOOLEAN FcbShared;
static ERESOURCE Resource, PagingResource;
static FCB Fcb;

/* f and p: flush and purge, t: asked for a cut, s and w: size and data to the server; capitals without the paging lock */
static char Steps[32];
static ULONG KeptByPurge;
static NTSTATUS FlushStatus;
static BOOLEAN MayCut;
static LONGLONG CutTo, PurgedAt;
static ULONG MoreFlags;
static NTSTATUS Reply;
static ULONG Missing, Taken;

static VOID Step(char Letter)
{
    size_t Count = strlen(Steps);

    if (Count < sizeof(Steps) - 1)
        Steps[Count] = PagingHeld == 1 ? Letter : (char)(Letter - 'a' + 'A');
}

NTSTATUS __RxAcquireFcb(PFCB Fcb, PRX_CONTEXT RxContext, ULONG Mode, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    FcbHeld++;
    FcbShared = Mode != FCB_MODE_EXCLUSIVE;
    return STATUS_SUCCESS;
}

VOID __RxReleaseFcb(PRX_CONTEXT RxContext, PMRX_FCB MrxFcb, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    FcbHeld--;
}

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Lock, BOOLEAN Wait)
{
    HOST_CHECK(Lock == &PagingResource && PagingHeld == 0);
    PagingHeld++;
    return TRUE;
}

VOID NTAPI ExReleaseResourceLite(PERESOURCE Lock)
{
    HOST_CHECK(Lock == &PagingResource && PagingHeld == 1);
    PagingHeld--;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Lock)
{
    return Lock == &PagingResource ? PagingHeld != 0 : FcbHeld != 0 && !FcbShared;
}

VOID NTAPI ExConvertExclusiveToSharedLite(PERESOURCE Lock)
{
    HOST_CHECK(Lock == &Resource && FcbHeld == 1);
    FcbShared = TRUE;
}

VOID RxTrackPagingIoResource(PVOID Instance, ULONG Type, ULONG Line, PCSTR File)
{
}

PIRP NTAPI IoGetTopLevelIrp(VOID)
{
    return NULL;
}

ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Lock)
{
    return Lock == &PagingResource ? PagingHeld : FcbHeld;
}

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK IoStatus)
{
    Step('f');
    IoStatus->Status = FlushStatus;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    Step('p');
    PurgedAt = Offset->QuadPart;
    if (KeptByPurge == 0)
        return TRUE;
    KeptByPurge--;
    return FALSE;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER NewSize)
{
    Step('t');
    CutTo = NewSize->QuadPart;
    return MayCut;
}

NTSTATUS RxFlushFcbInSystemCache(PFCB Fcb, BOOLEAN SynchronizeWithLazyWriter)
{
    Step('f');
    return FlushStatus;
}

PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext)
{
    return NULL;
}

VOID NTAPI RxDereferenceAndDeleteRxContext_Real(PRX_CONTEXT RxContext)
{
}

BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp)
{
    return TRUE;
}

VOID RxGetFileSizeWithLock(PFCB Fcb, PLONGLONG FileSize)
{
    *FileSize = Fcb->Header.FileSize.QuadPart;
}

VOID RxSetFileSizeWithLock(PFCB Fcb, PLONGLONG FileSize)
{
    Fcb->Header.FileSize.QuadPart = *FileSize;
}

/* A lock that a worker took belongs to the request from then on, so that whoever ends it can give it back */
static ERESOURCE_THREAD Owner;

VOID NTAPI ExSetResourceOwnerPointer(PERESOURCE Lock, PVOID Pointer)
{
    Owner = (ERESOURCE_THREAD)Pointer;
}

VOID __RxReleaseFcbForThread(PRX_CONTEXT RxContext, PMRX_FCB MrxFcb, ERESOURCE_THREAD Thread, ULONG LineNumber, PCSTR FileName,
                             ULONG SerialNumber)
{
    HOST_CHECK_MSG(Thread == Owner, "the FCB of a queued request is released for another owner");
    FcbHeld--;
}

VOID NTAPI ExReleaseResourceForThreadLite(PERESOURCE Lock, ERESOURCE_THREAD Thread)
{
    HOST_CHECK(Lock == &PagingResource && PagingHeld == 1);
    HOST_CHECK_MSG(Thread == Owner, "the paging lock of a queued request is released for another owner");
    PagingHeld--;
}

VOID NTAPI RxInitializeLowIoContext(PRX_CONTEXT RxContext, ULONG Operation, PLOWIO_CONTEXT LowIoContext)
{
}

VOID __RxItsTheSameContext(PRX_CONTEXT RxContext, ULONG CapturedRxContextSerialNumber, ULONG Line, PCSTR File)
{
}

NTSTATUS NTAPI RxLowIoSubmit(PRX_CONTEXT RxContext, PIRP Irp, PFCB Fcb, PLOWIO_COMPLETION_ROUTINE CompletionRoutine)
{
    HOST_CHECK(FcbHeld == 1);
    Step('w');
    HOST_CHECK(!PagingHeld || Fcb->NonPaged->SectionObjectPointers.DataSectionObject != NULL);
    Irp->IoStatus.Information = NT_SUCCESS(Reply) ? RxContext->LowIoContext.ParamsFor.ReadWrite.ByteCount - Missing : Taken;
    return Reply;
}

static NTSTATUS NTAPI Extend(PRX_CONTEXT RxContext, PLARGE_INTEGER NewFileSize, PLARGE_INTEGER NewAllocationSize)
{
    NewAllocationSize->QuadPart = NewFileSize->QuadPart;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SetSize(PRX_CONTEXT RxContext)
{
    Step('s');
    return STATUS_SUCCESS;
}

static NET_ROOT NetRoot;
static MINIRDR_DISPATCH Dispatch;
static SRV_OPEN SrvOpen;
static FOBX Fobx;
static NON_PAGED_FCB NonPaged;
static RDBSS_DEVICE_OBJECT Device;
static FILE_OBJECT FileObject;
static IO_STACK_LOCATION Stack;
static IRP Irp;
static RX_CONTEXT Context;

static VOID Prepare(BOOLEAN Mapped)
{
    RtlZeroMemory(&Fcb, sizeof(Fcb));
    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(&Stack, sizeof(Stack));
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&NonPaged, sizeof(NonPaged));
    RtlZeroMemory(Steps, sizeof(Steps));
    ZeroAndInitializeNodeType(&Dispatch, RDBSS_NTC_MINIRDR_DISPATCH, sizeof(Dispatch));
    Dispatch.MRxExtendForNonCache = (PMRX_EXTENDFILE_CALLDOWN)Extend;
    Dispatch.MRxExtendForCache = (PMRX_EXTENDFILE_CALLDOWN)Extend;
    Dispatch.MRxSetFileInfo = SetSize;
    NetRoot.Type = NET_ROOT_DISK;
    Fcb.Header.NodeTypeCode = RDBSS_NTC_STORAGE_TYPE_FILE;
    Fcb.Header.FileSize.QuadPart = 10000;
    Fcb.Header.ValidDataLength.QuadPart = 10000;
    Fcb.Header.AllocationSize.QuadPart = 12288;
    Fcb.Header.Resource = &Resource;
    Fcb.Header.PagingIoResource = &PagingResource;
    Fcb.NonPaged = &NonPaged;
    Fcb.CachedNetRootType = NET_ROOT_DISK;
    Fcb.MRxDispatch = &Dispatch;
    Fcb.NetRoot = &NetRoot;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    if (Mapped)
        NonPaged.SectionObjectPointers.DataSectionObject = &NonPaged;
    FileObject.SectionObjectPointer = &NonPaged.SectionObjectPointers;
    Fobx.pSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Stack.FileObject = &FileObject;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    RxFileSystemDeviceObject = &Device;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.Flags = RX_CONTEXT_FLAG_WAIT | MoreFlags;
    Context.RxDeviceObject = &Device;
    Context.pFcb = (PMRX_FCB)&Fcb;
    Context.pFobx = (PMRX_FOBX)&Fobx;
    FcbHeld = PagingHeld = 0;
    FcbShared = FALSE;
}

static VOID Write(BOOLEAN Mapped, LONGLONG Offset, ULONG Length, NTSTATUS Expected, PCSTR ExpectedSteps)
{
    static char Data[8192];
    NTSTATUS Status;

    Prepare(Mapped);
    Context.MajorFunction = IRP_MJ_WRITE;
    Irp.UserBuffer = Data;
    Stack.Parameters.Write.Length = Length;
    Stack.Parameters.Write.ByteOffset.QuadPart = Offset;
    Status = RxCommonWrite(&Context, &Irp);
    HOST_CHECK_MSG(Status == Expected, "a write of %u bytes at %d returned 0x%08X", (unsigned)Length, (int)Offset,
                   (unsigned)Status);
    HOST_CHECK_MSG(!strcmp(Steps, ExpectedSteps), "a write of %u bytes at %d: %s and not %s", (unsigned)Length, (int)Offset, Steps,
                   ExpectedSteps);
    HOST_CHECK_MSG(!FcbHeld && !PagingHeld, "a write of %u bytes at %d kept %d and %d locks", (unsigned)Length, (int)Offset, FcbHeld,
                   PagingHeld);
}

/* The next write to the end goes where the server ended the file */
static VOID Append(BOOLEAN Mapped, LONGLONG Offset, ULONG Lost, NTSTATUS Answer, LONGLONG ExpectedSize)
{
    Reply = Answer;
    Missing = Lost;
    Write(Mapped, Offset, 512, Answer, Mapped ? "fpw" : "W");
    HOST_CHECK_MSG(Fcb.Header.FileSize.QuadPart == ExpectedSize && Fcb.Header.ValidDataLength.QuadPart == ExpectedSize,
                   "a write at %d that lost %u bytes, 0x%08X: the file ends at %d, its data at %d", (int)Offset, (unsigned)Lost,
                   (unsigned)Answer, (int)Fcb.Header.FileSize.QuadPart, (int)Fcb.Header.ValidDataLength.QuadPart);
    HOST_CHECK_MSG(NT_SUCCESS(Answer) || Irp.IoStatus.Information == 0, "a failed write reports %u bytes",
                   (unsigned)Irp.IoStatus.Information);
    Reply = STATUS_SUCCESS;
    Missing = 0;
}

static VOID Size(BOOLEAN Allocation, LONGLONG NewSize, NTSTATUS Expected, PCSTR ExpectedSteps, LONGLONG ExpectedPurge)
{
    LARGE_INTEGER Value;
    NTSTATUS Status;

    Prepare(TRUE);
    Value.QuadPart = NewSize;
    PurgedAt = -1;
    FcbHeld = 1;
    Context.MajorFunction = IRP_MJ_SET_INFORMATION;
    Irp.AssociatedIrp.SystemBuffer = &Value;
    Stack.Parameters.SetFile.Length = sizeof(Value);
    Status = Allocation ? RxSetAllocationInfo(&Context) : RxSetEndOfFileInfo(&Context);
    HOST_CHECK_MSG(Status == Expected, "the size %d returned 0x%08X", (int)NewSize, (unsigned)Status);
    HOST_CHECK_MSG(!strcmp(Steps, ExpectedSteps), "the size %d: %s and not %s", (int)NewSize, Steps, ExpectedSteps);
    HOST_CHECK_MSG(PurgedAt == ExpectedPurge, "the size %d purged at %d", (int)NewSize, (int)PurgedAt);
    HOST_CHECK(!PagingHeld);
}

static VOID Overwrite(ULONG Disposition, NTSTATUS Expected)
{
    static IO_SECURITY_CONTEXT Security;
    NTSTATUS Status;

    Prepare(TRUE);
    FcbHeld = 1;
    CutTo = -1;
    Fcb.UncleanCount = 1;
    Stack.Parameters.Create.SecurityContext = &Security;
    Context.Create.NtCreateParameters.Disposition = Disposition;
    Status = RxCollapseOrCreateSrvOpen(&Context);
    HOST_CHECK_MSG(Status == Expected, "the disposition %u returned 0x%08X", (unsigned)Disposition, (unsigned)Status);
    HOST_CHECK(CutTo == 0 && Fcb.UncleanCount == 1);
    HOST_CHECK_MSG(!strcmp(Steps, "FT"), "the disposition %u: %s", (unsigned)Disposition, Steps);
}

int main(void)
{
    Write(FALSE, 0, 512, STATUS_SUCCESS, "W");
    Write(FALSE, 9800, 512, STATUS_SUCCESS, "W");
    Write(TRUE, 0, 512, STATUS_SUCCESS, "fpw");
    Write(TRUE, 9800, 512, STATUS_SUCCESS, "fpw");
    Write(TRUE, 20000, 512, STATUS_SUCCESS, "fpw");
    KeptByPurge = 2;
    Write(TRUE, 4096, 4096, STATUS_SUCCESS, "fpfpfpw");
    HOST_CHECK(KeptByPurge == 0);
    KeptByPurge = 1000;
    Write(TRUE, 4096, 4096, STATUS_SUCCESS, "fpfpfpfpfpfpfpfpw");
    KeptByPurge = 0;
    FlushStatus = STATUS_CONNECTION_DISCONNECTED;
    Write(TRUE, 4096, 4096, STATUS_CONNECTION_DISCONNECTED, "f");
    Size(FALSE, 100, STATUS_CONNECTION_DISCONNECTED, "f", -1);
    FlushStatus = STATUS_SUCCESS;

    Append(FALSE, 9800, 0, STATUS_SUCCESS, 10312);
    Append(FALSE, -1, 0, STATUS_SUCCESS, 10512);
    Append(FALSE, 9800, 0, STATUS_DISK_FULL, 10000);
    Append(FALSE, -1, 0, STATUS_DISK_FULL, 10000);
    Append(TRUE, 9800, 0, STATUS_CONNECTION_DISCONNECTED, 10000);
    Append(FALSE, 9800, 212, STATUS_SUCCESS, 10100);
    Append(FALSE, 9800, 412, STATUS_SUCCESS, 10000);
    Append(FALSE, -1, 500, STATUS_SUCCESS, 10012);
    Append(TRUE, 9800, 212, STATUS_SUCCESS, 10100);
    Taken = 300;
    Append(FALSE, 9800, 0, STATUS_DISK_FULL, 10100);
    Append(FALSE, -1, 0, STATUS_DISK_FULL, 10300);
    Append(TRUE, 9800, 0, STATUS_DISK_FULL, 10100);
    Taken = 100;
    Append(FALSE, 9800, 0, STATUS_DISK_FULL, 10000);
    Taken = 0;

    /* A worker writes: it takes the file as the caller would have done */
    MoreFlags = RX_CONTEXT_FLAG_IN_FSP | RX_CONTEXT_FLAG_NO_PREPOSTING_NEEDED;
    Write(FALSE, 0, 512, STATUS_SUCCESS, "W");
    Write(FALSE, 9800, 512, STATUS_SUCCESS, "W");
    Write(TRUE, 0, 512, STATUS_SUCCESS, "fpw");
    Write(TRUE, 20000, 512, STATUS_SUCCESS, "fpw");
    MoreFlags = 0;

    Size(FALSE, 100, STATUS_USER_MAPPED_FILE, "ft", -1);
    Size(TRUE, 0, STATUS_USER_MAPPED_FILE, "ft", -1);
    Size(FALSE, 10000, STATUS_SUCCESS, "fs", -1);
    Size(FALSE, 20000, STATUS_SUCCESS, "fsp", 8192);
    MayCut = TRUE;
    Size(FALSE, 5000, STATUS_SUCCESS, "ftsp", 4096);
    HOST_CHECK(CutTo == 5000);
    MayCut = FALSE;

    Overwrite(FILE_OVERWRITE, STATUS_USER_MAPPED_FILE);
    Overwrite(FILE_OVERWRITE_IF, STATUS_USER_MAPPED_FILE);
    Overwrite(FILE_SUPERSEDE, STATUS_USER_MAPPED_FILE);
    return HOST_CHECK_DONE();
}
