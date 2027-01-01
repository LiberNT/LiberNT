/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntpagefile.c
 * PURPOSE:     NT paging file management interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>

#define MI_MINIMUM_PAGEFILE_SIZE (256ULL * PAGE_SIZE)
#define MI_MAXIMUM_PAGEFILE_SIZE (16ULL * 1024 * 1024 * 1024 * 1024)
#define MI_PAGEFILE_GROWTH_PAGES ((64ULL * 1024 * 1024) >> PAGE_SHIFT)
#define MI_PAGEFILE_EXTEND_WAIT (30ULL * 1000 * 1000 * 10)
#define MI_PAGEFILE_EXTEND_BACKOFF (10ULL * 1000 * 1000 * 10)

typedef struct _MI_NT_PAGEFILE
{
    MI_PAGEFILE Core;
    PFILE_OBJECT FileObject;
    HANDLE FileHandle;
    UNICODE_STRING Name;
    ULONG64 MaximumSlots;
} MI_NT_PAGEFILE, *PMI_NT_PAGEFILE;

ULONG MmNumberOfPagingFiles;
PFN_COUNT MiFreeSwapPages;
PFN_COUNT MiUsedSwapPages;
UCHAR MmDisablePagingExecutive = 1;

static PMI_NT_PAGEFILE MiPagingFile;
static KGUARDED_MUTEX MiPagingFileCreationLock;
static BOOLEAN MiPagingFileLockReady;
static WORK_QUEUE_ITEM MiPagingFileExtendItem;
static KEVENT MiPagingFileExtendEvent;
static volatile LONG MiPagingFileExtendQueued;
static volatile LONG64 MiPagingFileExtendPages;
static volatile LONG64 MiPagingFileExtendFailTime;
static PKTHREAD MiPagingFileExtendThread;
static WORK_QUEUE_ITEM MiCommitReportItem;
static volatile LONG MiCommitReportQueued;

PVOID
MiKmPagingFile(
    _In_ PMI_PAGEFILE PageFile)
{
    PMI_NT_PAGEFILE PagingFile = CONTAINING_RECORD(PageFile, MI_NT_PAGEFILE, Core);
    ASSERT(PagingFile == PageFile->Context);
    return PagingFile->FileObject;
}

CODE_SEG("INIT")
VOID
MiPageFileCreationInitialize(VOID)
{
    ASSERT(!MiPagingFileLockReady);
    KeInitializeGuardedMutex(&MiPagingFileCreationLock);
    MiPagingFileLockReady = TRUE;
}

static
NTSTATUS
MiPageFileRead(
    _In_opt_ PVOID Context,
    _In_ ULONG64 Slot,
    _Out_ PVOID PageBuffer)
{
    PMI_NT_PAGEFILE PagingFile = Context;
    ULONG Transferred;
    NTSTATUS Status;

    Status = MiPagingIo(PagingFile->FileObject, Slot << PAGE_SHIFT, PAGE_SIZE, PageBuffer, FALSE, &Transferred);
    if (NT_SUCCESS(Status) && Transferred != PAGE_SIZE)
        Status = STATUS_IN_PAGE_ERROR;

    return Status;
}

static
NTSTATUS
MiPageFileWrite(
    _In_opt_ PVOID Context,
    _In_ ULONG64 Slot,
    _In_ PVOID PageBuffer)
{
    PMI_NT_PAGEFILE PagingFile = Context;
    ULONG Transferred;

    return MiPagingIo(PagingFile->FileObject, Slot << PAGE_SHIFT, PAGE_SIZE, PageBuffer, TRUE, &Transferred);
}

static
NTSTATUS
MiPageFileWriteFrames(
    _In_opt_ PVOID Context,
    _In_ ULONG64 Slot,
    _In_ const ULONG *Frames,
    _In_ ULONG PageCount)
{
    PMI_NT_PAGEFILE PagingFile = Context;
    ULONG Transferred;

    return MiPagingIoFrames(PagingFile->FileObject, Slot << PAGE_SHIFT, Frames, PageCount, TRUE, &Transferred);
}

static
NTSTATUS
MiPageFileReadFrames(
    _In_opt_ PVOID Context,
    _In_ ULONG64 Slot,
    _In_ const ULONG *Frames,
    _In_ ULONG PageCount)
{
    PMI_NT_PAGEFILE PagingFile = Context;
    ULONG Transferred;
    NTSTATUS Status;

    Status = MiPagingIoFrames(PagingFile->FileObject, Slot << PAGE_SHIFT, Frames, PageCount, FALSE, &Transferred);
    if (NT_SUCCESS(Status) && Transferred != PageCount * PAGE_SIZE)
        Status = STATUS_IN_PAGE_ERROR;

    return Status;
}

static
NTSTATUS
MiZeroPagingFileFirstPage(
    _In_ PMI_NT_PAGEFILE PagingFile)
{
    PVOID Page;
    NTSTATUS Status;

    ASSERT(PagingFile->FileObject != NULL);

    Page = ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, 'zPmM');
    if (Page == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    ASSERT(BYTE_OFFSET(Page) == 0);
    RtlZeroMemory(Page, PAGE_SIZE);
    Status = MiPageFileWrite(PagingFile, 0, Page);
    ExFreePoolWithTag(Page, 'zPmM');
    return Status;
}

BOOLEAN
NTAPI
MmIsFileObjectAPagingFile(
    _In_ PFILE_OBJECT FileObject)
{
    PMI_NT_PAGEFILE PagingFile = MI_ATOMIC_READ_POINTER(&MiPagingFile);

    return (BOOLEAN)(PagingFile != NULL && PagingFile->FileObject != NULL &&
                     PagingFile->FileObject->SectionObjectPointer == FileObject->SectionObjectPointer);
}

BOOLEAN
NTAPI
MmQueryPagingFileUsage(
    _Out_ PULONG64 TotalPages,
    _Out_ PULONG64 PagesInUse,
    _Out_ PULONG64 PeakPagesInUse,
    _Out_ PUNICODE_STRING Name)
{
    PMI_NT_PAGEFILE PagingFile = MI_ATOMIC_READ_POINTER(&MiPagingFile);
    KIRQL OldIrql;

    if (PagingFile == NULL)
        return FALSE;

    MI_SPIN_ACQUIRE(&PagingFile->Core.Lock, &OldIrql);
    *TotalPages = PagingFile->Core.SlotCount;
    *PagesInUse = PagingFile->Core.SlotsInUse;
    *PeakPagesInUse = PagingFile->Core.PeakSlotsInUse;
    MI_SPIN_RELEASE(&PagingFile->Core.Lock, OldIrql);
    *Name = PagingFile->Name;
    return TRUE;
}

static
BOOLEAN
MiExtendPagingFileTo(
    _Inout_ PMI_NT_PAGEFILE PagingFile,
    _In_ ULONG64 Target)
{
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    IO_STATUS_BLOCK IoStatus;
    ULONG64 Current = MiPageFileSlotCount(&PagingFile->Core);

    ASSERT(InterlockedCompareExchangePointer((PVOID volatile *)&MiPagingFileExtendThread, NULL, NULL) ==
           KeGetCurrentThread());
    ASSERT(Current < Target && Target <= PagingFile->MaximumSlots);
    EndOfFile.EndOfFile.QuadPart = (LONGLONG)(Target << PAGE_SHIFT);
    if (!NT_SUCCESS(ZwSetInformationFile(PagingFile->FileHandle, &IoStatus, &EndOfFile, sizeof(EndOfFile),
                                         FileEndOfFileInformation)))
    {
        return FALSE;
    }

    if (!NT_SUCCESS(MiPageFileExtend(&PagingFile->Core, Target)))
        return FALSE;

    ASSERT(MiPageFileSlotCount(&PagingFile->Core) == Target);
    MI_ATOMIC_ADD64(&MiSystem.CommitLimit, (LONG64)(Target - Current));
    MmTotalCommitLimit = (SIZE_T)MI_ATOMIC_READ64(&MiSystem.CommitLimit);
    MiFreeSwapPages += (PFN_COUNT)(Target - Current);
    DbgPrint("Paging file %wZ extended to %I64u MB, commit limit %I64d pages\n", &PagingFile->Name,
             Target >> (20 - PAGE_SHIFT), MI_ATOMIC_READ64(&MiSystem.CommitLimit));
    return TRUE;
}

static
VOID
NTAPI
MiExtendPagingFileWorker(
    _In_ PVOID Context)
{
    PMI_NT_PAGEFILE PagingFile = Context;
    ULONG64 Current;
    LONG64 Committed;
    LONG64 Request;
    LONG64 Wanted;
    ULONG64 Target;
    LONG WasQueued;

    for (;;)
    {
        ASSERT(MI_ATOMIC_READ32(&MiPagingFileExtendQueued) == 1);
        ASSERT(InterlockedCompareExchangePointer((PVOID volatile *)&MiPagingFileExtendThread, NULL, NULL) == NULL);
        InterlockedExchangePointer((PVOID volatile *)&MiPagingFileExtendThread, KeGetCurrentThread());
        Current = MiPageFileSlotCount(&PagingFile->Core);
        ASSERT(Current <= PagingFile->MaximumSlots);

        Request = InterlockedExchange64(&MiPagingFileExtendPages, 0);
        ASSERT(Request >= 0);
        Committed = MI_ATOMIC_READ64(&MiSystem.CommittedPages) + Request;
        Wanted = Committed + Committed / 9 - MI_ATOMIC_READ64(&MiSystem.CommitLimit);
        if (Wanted < (LONG64)MI_PAGEFILE_GROWTH_PAGES)
            Wanted = (LONG64)MI_PAGEFILE_GROWTH_PAGES;

        Target = Current + (ULONG64)Wanted;
        if (Target > PagingFile->MaximumSlots)
            Target = PagingFile->MaximumSlots;
        ASSERT(Target >= Current && Target <= PagingFile->MaximumSlots);

        if (Target > Current && !MiExtendPagingFileTo(PagingFile, Target))
        {
            if (Request <= 0 || Current + (ULONG64)Request >= Target ||
                !MiExtendPagingFileTo(PagingFile, Current + (ULONG64)Request))
            {
                MI_ATOMIC_WRITE64(&MiPagingFileExtendFailTime, (LONG64)KeQueryInterruptTime());
            }
        }

        ASSERT(InterlockedCompareExchangePointer((PVOID volatile *)&MiPagingFileExtendThread, NULL, NULL) ==
               KeGetCurrentThread());
        InterlockedExchangePointer((PVOID volatile *)&MiPagingFileExtendThread, NULL);
        WasQueued = InterlockedExchange(&MiPagingFileExtendQueued, 0);
        ASSERT(WasQueued == 1);
        UNREFERENCED_PARAMETER(WasQueued);
        if (MI_ATOMIC_READ64(&MiPagingFileExtendPages) == 0 ||
            InterlockedCompareExchange(&MiPagingFileExtendQueued, 1, 0) != 0)
        {
            break;
        }
    }
    KeSetEvent(&MiPagingFileExtendEvent, IO_NO_INCREMENT, FALSE);
}

static
VOID
MiCommitReportRegions(
    _In_ HANDLE ProcessId)
{
    struct
    {
        ULONG64 Start;
        ULONG64 End;
        LONG64 Charge;
        ULONG Protection;
        UCHAR Type;
    } Regions[8];
    PEPROCESS Process;
    PMI_PROCESS Native;
    PMI_VAD_NODE Node;
    ULONG Count = 0, i;

    for (Process = PsGetNextProcess(NULL); Process != NULL; Process = PsGetNextProcess(Process))
    {
        if (PsGetProcessId(Process) != ProcessId)
            continue;

        Native = MI_PROCESS_OF(Process);
        if (Native != NULL)
        {
            MI_RW_ACQUIRE_SHARED(&Native->Space.Lock);
            for (Node = MiVadFirst(&Native->Space.VadRoot); Node != NULL; Node = MiVadNext(Node))
            {
                PMI_VAD Vad = CONTAINING_RECORD(Node, MI_VAD, Node);
                LONG64 Charge = MI_ATOMIC_READ64(&Vad->CommitCharge);

                for (i = Count; i > 0 && Regions[i - 1].Charge < Charge; i--)
                {
                    if (i < RTL_NUMBER_OF(Regions))
                        Regions[i] = Regions[i - 1];
                }
                if (i < RTL_NUMBER_OF(Regions))
                {
                    Regions[i].Start = Node->StartingVpn << PAGE_SHIFT;
                    Regions[i].End = (Node->EndingVpn + 1) << PAGE_SHIFT;
                    Regions[i].Charge = Charge;
                    Regions[i].Protection = Vad->Protection;
                    Regions[i].Type = Vad->Type;
                    if (Count < RTL_NUMBER_OF(Regions))
                        Count++;
                }
            }
            MI_RW_RELEASE_SHARED(&Native->Space.Lock);
        }
        ObDereferenceObject(Process);
        break;
    }

    for (i = 0; i < Count; i++)
    {
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "        %I64x-%I64x: %I64d pages, protection %lx, type %u\n",
                 Regions[i].Start, Regions[i].End, Regions[i].Charge, Regions[i].Protection, Regions[i].Type);
    }
}

static
VOID
NTAPI
MiCommitReportWorker(
    _In_ PVOID Context)
{
    CHAR Names[8][16];
    HANDLE Ids[8];
    SIZE_T Pages[8];
    ULONG Count = 0;
    SIZE_T Total = 0;
    PEPROCESS Process;
    ULONG i;

    UNREFERENCED_PARAMETER(Context);

    for (Process = PsGetNextProcess(NULL); Process != NULL; Process = PsGetNextProcess(Process))
    {
        SIZE_T Charge = MmQueryProcessCommitCharge(Process);

        Total += Charge;
        for (i = Count; i > 0 && Pages[i - 1] < Charge; i--)
        {
            if (i < RTL_NUMBER_OF(Pages))
            {
                Pages[i] = Pages[i - 1];
                Ids[i] = Ids[i - 1];
                RtlCopyMemory(Names[i], Names[i - 1], sizeof(Names[i]));
            }
        }
        if (i < RTL_NUMBER_OF(Pages))
        {
            Pages[i] = Charge;
            Ids[i] = PsGetProcessId(Process);
            RtlCopyMemory(Names[i], PsGetProcessImageFileName(Process), sizeof(Names[i]) - 1);
            Names[i][sizeof(Names[i]) - 1] = ANSI_NULL;
            if (Count < RTL_NUMBER_OF(Pages))
                Count++;
        }
    }

    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "Commit limit reached: %I64d of %I64d pages committed, %I64d by the system, %Iu by processes\n",
             MI_ATOMIC_READ64(&MiSystem.CommittedPages), MI_ATOMIC_READ64(&MiSystem.CommitLimit),
             MI_ATOMIC_READ64(&MiSystem.SystemSpace.CommittedPages), Total);
    for (i = 0; i < Count; i++)
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "    %s (%Iu): %Iu pages\n", Names[i], (ULONG_PTR)Ids[i], Pages[i]);
    if (Count != 0)
        MiCommitReportRegions(Ids[0]);
}

static
BOOLEAN
MiExpandCommit(
    _Inout_ PMI_SYSTEM System,
    _In_ LONG64 Pages,
    _In_ LONG64 Limit,
    _In_ BOOLEAN Wait)
{
    PMI_NT_PAGEFILE PagingFile = MI_ATOMIC_READ_POINTER(&MiPagingFile);
    LARGE_INTEGER Timeout;
    ULONG64 Deadline;
    LONG64 Pending;
    LONG64 Seen;
    LONG WasQueued;

    ASSERT(Pages >= 0);
    if (MI_ATOMIC_READ64(&System->CommitLimit) > Limit)
        return TRUE;

    if (PagingFile == NULL || MiPageFileSlotCount(&PagingFile->Core) >= PagingFile->MaximumSlots)
    {
        if (PagingFile != NULL && Pages > 0 && InterlockedCompareExchange(&MiCommitReportQueued, 1, 0) == 0)
        {
            ExInitializeWorkItem(&MiCommitReportItem, MiCommitReportWorker, NULL);
            ExQueueWorkItem(&MiCommitReportItem, DelayedWorkQueue);
        }
        return FALSE;
    }

    if (Pages == 0)
    {
        ULONG64 LastFailure = (ULONG64)MI_ATOMIC_READ64(&MiPagingFileExtendFailTime);

        if (LastFailure != 0 && KeQueryInterruptTime() - LastFailure < MI_PAGEFILE_EXTEND_BACKOFF)
            return FALSE;
    }

    Pending = MI_ATOMIC_READ64(&MiPagingFileExtendPages);
    while (Pages > Pending)
    {
        Seen = InterlockedCompareExchange64(&MiPagingFileExtendPages, Pages, Pending);
        if (Seen == Pending)
            break;

        Pending = Seen;
    }

    WasQueued = InterlockedCompareExchange(&MiPagingFileExtendQueued, 1, 0);
    ASSERT(WasQueued == 0 || WasQueued == 1);
    if (WasQueued == 0)
    {
        KeClearEvent(&MiPagingFileExtendEvent);
        ExQueueWorkItem(&MiPagingFileExtendItem, CriticalWorkQueue);
    }

    if (!Wait || KeGetCurrentIrql() > APC_LEVEL ||
        InterlockedCompareExchangePointer((PVOID volatile *)&MiPagingFileExtendThread, NULL, NULL) ==
        KeGetCurrentThread())
    {
        return FALSE;
    }

    Timeout.QuadPart = -10 * 1000 * 1000;
    Deadline = KeQueryInterruptTime() + MI_PAGEFILE_EXTEND_WAIT;

    do
    {
        KeClearEvent(&MiPagingFileExtendEvent);
        if (MI_ATOMIC_READ64(&System->CommitLimit) > Limit)
            return TRUE;
        if (MI_ATOMIC_READ32(&MiPagingFileExtendQueued) == 0)
            break;
        KeWaitForSingleObject(&MiPagingFileExtendEvent, Executive, KernelMode, FALSE, &Timeout);
    } while (KeQueryInterruptTime() < Deadline);

    return (BOOLEAN)(MI_ATOMIC_READ64(&System->CommitLimit) > Limit);
}

NTSTATUS
NTAPI
NtCreatePagingFile(
    _In_ PUNICODE_STRING FileName,
    _In_ PLARGE_INTEGER MinimumSize,
    _In_ PLARGE_INTEGER MaximumSize,
    _In_ ULONG Reserved)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    MI_PAGEFILE_OPS Ops = { MiPageFileRead, MiPageFileWrite, MiPageFileWriteFrames, MiPageFileReadFrames };
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    LARGE_INTEGER SafeMinimum = {0}, SafeMaximum = {0}, AllocationSize;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING CapturedName;
    PMI_NT_PAGEFILE PagingFile;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    PWSTR Buffer = NULL;

    UNREFERENCED_PARAMETER(Reserved);
    PAGED_CODE();

    ASSERT(MiPagingFileLockReady);

    if (PreviousMode != KernelMode && !SeSinglePrivilegeCheck(SeCreatePagefilePrivilege, PreviousMode))
        return STATUS_PRIVILEGE_NOT_HELD;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(MinimumSize, sizeof(LARGE_INTEGER), sizeof(ULONG));
            ProbeForRead(MaximumSize, sizeof(LARGE_INTEGER), sizeof(ULONG));
            ProbeForRead(FileName, sizeof(UNICODE_STRING), sizeof(ULONG));
        }

        SafeMinimum = *MinimumSize;
        SafeMaximum = *MaximumSize;
        CapturedName = *FileName;

        if (CapturedName.Length == 0 || CapturedName.Length > 1024 || (CapturedName.Length & 1))
            _SEH2_YIELD(return STATUS_OBJECT_NAME_INVALID);

        if (PreviousMode != KernelMode)
            ProbeForRead(CapturedName.Buffer, CapturedName.Length, sizeof(WCHAR));

        Buffer = ExAllocatePoolWithTag(PagedPool, CapturedName.Length + sizeof(WCHAR), 'nPmM');
        if (Buffer == NULL)
            _SEH2_YIELD(return STATUS_INSUFFICIENT_RESOURCES);

        RtlCopyMemory(Buffer, CapturedName.Buffer, CapturedName.Length);
        Buffer[CapturedName.Length / sizeof(WCHAR)] = UNICODE_NULL;
        CapturedName.Buffer = Buffer;
        CapturedName.MaximumLength = CapturedName.Length + sizeof(WCHAR);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        if (Buffer != NULL)
            ExFreePoolWithTag(Buffer, 'nPmM');
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if ((ULONG64)SafeMinimum.QuadPart < MI_MINIMUM_PAGEFILE_SIZE ||
        (ULONG64)SafeMinimum.QuadPart > MI_MAXIMUM_PAGEFILE_SIZE ||
        SafeMaximum.QuadPart < SafeMinimum.QuadPart)
    {
        ExFreePoolWithTag(Buffer, 'nPmM');
        return STATUS_INVALID_PARAMETER_2;
    }

    KeAcquireGuardedMutex(&MiPagingFileCreationLock);

    if (MI_ATOMIC_READ_POINTER(&MiPagingFile) != NULL)
    {
        KeReleaseGuardedMutex(&MiPagingFileCreationLock);
        ExFreePoolWithTag(Buffer, 'nPmM');
        return STATUS_TOO_MANY_PAGING_FILES;
    }

    PagingFile = ExAllocatePoolWithTag(NonPagedPool, sizeof(*PagingFile), 'fPmM');
    if (PagingFile == NULL)
    {
        KeReleaseGuardedMutex(&MiPagingFileCreationLock);
        ExFreePoolWithTag(Buffer, 'nPmM');
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(PagingFile, sizeof(*PagingFile));
    PagingFile->Name = CapturedName;

    InitializeObjectAttributes(&ObjectAttributes, &CapturedName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL,
                               NULL);
    AllocationSize = SafeMinimum;

    for (;;)
    {
        Status = IoCreateFile(&PagingFile->FileHandle, SYNCHRONIZE | FILE_READ_DATA | FILE_WRITE_DATA,
                              &ObjectAttributes, &IoStatus, &AllocationSize,
                              FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN, 0, FILE_SUPERSEDE,
                              FILE_NO_COMPRESSION | FILE_NO_INTERMEDIATE_BUFFERING, NULL, 0, CreateFileTypeNone, NULL,
                              IO_OPEN_PAGING_FILE | IO_NO_PARAMETER_CHECKING);
        if (Status != STATUS_SHARING_VIOLATION || !IoReleaseCrashDumpFile())
            break;
    }

    if (NT_SUCCESS(Status))
    {
        EndOfFile.EndOfFile = SafeMinimum;
        Status = ZwSetInformationFile(PagingFile->FileHandle, &IoStatus, &EndOfFile, sizeof(EndOfFile),
                                      FileEndOfFileInformation);
    }

    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(PagingFile->FileHandle, FILE_READ_DATA | FILE_WRITE_DATA,
                                           IoFileObjectType, KernelMode, (PVOID *)&PagingFile->FileObject, NULL);
    }

    if (NT_SUCCESS(Status))
        Status = MiZeroPagingFileFirstPage(PagingFile);

    if (NT_SUCCESS(Status))
    {
        Status = MiPageFileInitialize(&PagingFile->Core, &Ops, PagingFile,
                                      (ULONG64)SafeMinimum.QuadPart >> PAGE_SHIFT);
    }

    if (!NT_SUCCESS(Status))
    {
        if (PagingFile->FileObject != NULL)
            ObDereferenceObject(PagingFile->FileObject);

        if (PagingFile->FileHandle != NULL)
            ZwClose(PagingFile->FileHandle);

        ExFreePoolWithTag(PagingFile, 'fPmM');
        ExFreePoolWithTag(Buffer, 'nPmM');
        KeReleaseGuardedMutex(&MiPagingFileCreationLock);
        return Status;
    }

    PagingFile->MaximumSlots = (ULONG64)SafeMaximum.QuadPart >> PAGE_SHIFT;
    if (PagingFile->MaximumSlots > (MI_MAXIMUM_PAGEFILE_SIZE >> PAGE_SHIFT))
        PagingFile->MaximumSlots = MI_MAXIMUM_PAGEFILE_SIZE >> PAGE_SHIFT;
    if (PagingFile->MaximumSlots > MI_PAGEFILE_SLOT_LIMIT)
        PagingFile->MaximumSlots = MI_PAGEFILE_SLOT_LIMIT;
    if (PagingFile->MaximumSlots < PagingFile->Core.SlotCount)
        PagingFile->MaximumSlots = PagingFile->Core.SlotCount;

    KeInitializeEvent(&MiPagingFileExtendEvent, NotificationEvent, FALSE);
    ExInitializeWorkItem(&MiPagingFileExtendItem, MiExtendPagingFileWorker, PagingFile);

    MmTotalCommitLimit = (SIZE_T)(MI_ATOMIC_ADD64(&MiSystem.CommitLimit, (LONG64)PagingFile->Core.SlotCount) +
                                     (LONG64)PagingFile->Core.SlotCount);
    MmTotalCommitLimitMaximum = MmTotalCommitLimit + (SIZE_T)(PagingFile->MaximumSlots - PagingFile->Core.SlotCount);
    MmtotalCommitLimitMaximum = MmTotalCommitLimitMaximum;
    MiFreeSwapPages = (PFN_COUNT)PagingFile->Core.SlotCount;
    MmNumberOfPagingFiles = 1;
    MI_ATOMIC_WRITE_POINTER(&MiSystem.PageFile, &PagingFile->Core);
    MI_ATOMIC_WRITE_POINTER(&MiPagingFile, PagingFile);
    MI_ATOMIC_WRITE_POINTER(&MiSystem.ExpandCommit, (PVOID)MiExpandCommit);
    DbgPrint("Paging file %wZ created, %I64u MB, maximum %I64u MB\n", &PagingFile->Name,
             MiPageFileSlotCount(&PagingFile->Core) >> (20 - PAGE_SHIFT), PagingFile->MaximumSlots >> (20 - PAGE_SHIFT));

    KeReleaseGuardedMutex(&MiPagingFileCreationLock);

    if (PagingFile->FileObject->DeviceObject->Flags & DO_SYSTEM_BOOT_PARTITION)
        IoInitializeCrashDump(PagingFile->FileHandle);

    PopHiberPagingFileCreated();

    return STATUS_SUCCESS;
}

VOID
MmShutdownSystem(
    _In_ ULONG Phase)
{
    ULONG Rounds;

    if (Phase != 0)
        return;

    MiSystem.UnusedSegmentLimit = 0;
    MiSegmentPurgeUnused(&MiSystem, MAXULONG);

    for (Rounds = 0; Rounds < 64; Rounds++)
    {
        if (MiWriteModifiedFilePages(&MiSystem, 1024) == 0)
            break;
    }
}

BOOLEAN MmZeroPageFile;

PFN_NUMBER
NTAPI
MmHibernationFrameLimit(VOID)
{
    return MiSystem.Pfn.FrameCount;
}

UCHAR
NTAPI
MmQueryHibernationFrame(
    _In_ PFN_NUMBER Frame)
{
    C_ASSERT(MM_HIBERNATE_SKIP == MI_HIBERNATE_SKIP);
    C_ASSERT(MM_HIBERNATE_ZERO == MI_HIBERNATE_ZERO);
    C_ASSERT(MM_HIBERNATE_SAVE == MI_HIBERNATE_SAVE);

    if (!MiPfnTracked(&MiSystem.Pfn, Frame))
        return MI_HIBERNATE_SKIP;
    return MiPfnHibernationClass(&MiSystem.Pfn, (ULONG)Frame);
}

VOID
NTAPI
MmPrepareHibernation(VOID)
{
    MiPfnPauseZeroing(&MiSystem.Pfn, TRUE);
    MiPfnPurgeStandby(&MiSystem.Pfn);
    MiPfnDemoteZeroed(&MiSystem.Pfn);
}

VOID
NTAPI
MmCompleteHibernation(VOID)
{
    MiPfnPauseZeroing(&MiSystem.Pfn, FALSE);
}

PVOID
NTAPI
MmMapHibernationFrame(
    _In_ PFN_NUMBER Frame)
{
    return MiArchDebugMapFrame(Frame);
}

typedef enum _MI_DUMP_CLASS
{
    MiDumpPageTable,
    MiDumpActive,
    MiDumpListed,
    MiDumpClassCount
} MI_DUMP_CLASS;

static
MI_DUMP_CLASS
MiDumpFrameClass(
    _In_ ULONG Frame,
    _In_ BOOLEAN IncludeUserPages)
{
    UCHAR State = MiSystem.Pfn.Pfn[Frame].State;

    if (State != MiPageActive && State != MiPageTransition && State != MiPageModified)
        return MiDumpClassCount;
    if (MI_PFN_FLAGS(&MiSystem.Pfn.Pfn[Frame]) & MI_PFN_FLAG_PAGE_TABLE)
        return MiDumpPageTable;
    if (!IncludeUserPages && MiPtIsUserFrame(&MiSystem, Frame))
        return MiDumpClassCount;
    return (State == MiPageActive) ? MiDumpActive : MiDumpListed;
}

PFN_NUMBER
NTAPI
MmBuildDumpPageBitmap(
    _Inout_ PRTL_BITMAP Bitmap,
    _In_ BOOLEAN IncludeUserPages,
    _In_ PFN_NUMBER MaximumPages,
    _Out_opt_ PPFN_NUMBER CandidatePages)
{
    PFN_NUMBER Found[MiDumpClassCount] = { 0 };
    PFN_NUMBER Budget[MiDumpClassCount];
    PFN_NUMBER Taken[MiDumpClassCount] = { 0 };
    PFN_NUMBER Preset;
    PFN_NUMBER Remaining;
    PFN_NUMBER Selected;
    PFN_NUMBER Candidates;
    MI_DUMP_CLASS Class;
    ULONG Limit;
    ULONG Frame;

    ASSERT(Bitmap != NULL);

    Preset = RtlNumberOfSetBits(Bitmap);
    ASSERT(Preset <= MaximumPages);
    Remaining = MaximumPages - Preset;
    Selected = Preset;
    Candidates = Preset;

    Limit = (ULONG)min((ULONG64)MiSystem.Pfn.FrameCount, (ULONG64)Bitmap->SizeOfBitMap);

    for (Frame = MiSystem.Pfn.FirstFrame; Frame < Limit; Frame++)
    {
        if (RtlCheckBit(Bitmap, Frame))
            continue;
        Class = MiDumpFrameClass(Frame, IncludeUserPages);
        if (Class != MiDumpClassCount)
            Found[Class]++;
    }

    for (Class = MiDumpPageTable; Class < MiDumpClassCount; Class++)
    {
        Budget[Class] = min(Found[Class], Remaining);
        Remaining -= Budget[Class];
        Candidates += Found[Class];
    }

    for (Frame = MiSystem.Pfn.FirstFrame; Frame < Limit; Frame++)
    {
        if (RtlCheckBit(Bitmap, Frame))
            continue;
        Class = MiDumpFrameClass(Frame, IncludeUserPages);
        if (Class == MiDumpClassCount || Taken[Class] >= Budget[Class])
            continue;

        RtlSetBit(Bitmap, Frame);
        Taken[Class]++;
        Selected++;
    }

    ASSERT(Selected <= MaximumPages);

    if (CandidatePages != NULL)
        *CandidatePages = Candidates;
    return Selected;
}
