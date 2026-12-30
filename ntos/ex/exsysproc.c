/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Telling a caller what is running: the processes and their threads
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

#define EXP_SYSPROC_TAG 'corP'

/*
 * The idle process has no image file of its own, so the name every other
 * caller expects to see for it is given here instead.
 */
static const WCHAR ExpIdleProcessName[] = L"Idle";

/* PRIVATE FUNCTIONS **********************************************************/

static
VOID
ExpWriteProcessExtension(
    _In_ PEPROCESS Process,
    _Out_ PSYSTEM_PROCESS_INFORMATION_EXTENSION Extension)
{
    PETHREAD Thread;

    RtlZeroMemory(Extension, sizeof(*Extension));

    if (Process->DiskCounters != NULL)
        Extension->DiskCounters = *Process->DiskCounters;

    if (Process == PsIdleProcess)
    {
        ULONG Index;

        for (Index = 0; Index < (ULONG)KeNumberProcessors; Index++)
        {
            ASSERT((KiProcessorBlock[Index] != NULL) && (KiProcessorBlock[Index]->IdleThread != NULL));
            Extension->ContextSwitches += KiProcessorBlock[Index]->IdleThread->ContextSwitches;
        }
    }
    else
    {
        /* FIXME: switches of threads that already ended are not counted */
        for (Thread = PsGetNextProcessThread(Process, NULL);
             Thread != NULL;
             Thread = PsGetNextProcessThread(Process, Thread))
        {
            Extension->ContextSwitches += Thread->Tcb.ContextSwitches;
        }
    }

    /* TODO: only the system process is classified; secure system, memory compression and registry processes are not */
    Extension->Classification = (Process == PsInitialSystemProcess) ?
                                SystemProcessClassificationSystem :
                                SystemProcessClassificationNormal;
    /* TODO: energy values are not kept */
    Extension->SharedCommitCharge = Process->SharedCommitCharge;
    Extension->JobObjectId = (Process->Job != NULL) ? Process->Job->JobId : 0;
    Extension->ProcessSequenceNumber = Process->SequenceNumber;
}

static
VOID
ExpGetImageBaseName(
    _In_ PEPROCESS Process,
    _Out_ PUNICODE_STRING BaseName)
{
    POBJECT_NAME_INFORMATION Audit = Process->SeAuditProcessCreationInfo.ImageFileName;
    USHORT Index;

    RtlInitEmptyUnicodeString(BaseName, NULL, 0);

    if ((Audit == NULL) || (Audit->Name.Buffer == NULL))
    {
        return;
    }

    Index = Audit->Name.Length / sizeof(WCHAR);
    while ((Index != 0) && (Audit->Name.Buffer[Index - 1] != OBJ_NAME_PATH_SEPARATOR))
    {
        Index--;
    }

    BaseName->Buffer = &Audit->Name.Buffer[Index];
    BaseName->Length = Audit->Name.Length - Index * sizeof(WCHAR);
    BaseName->MaximumLength = BaseName->Length;
}

static
ULONG
ExpProcessNameLength(
    _In_ PEPROCESS Process)
{
    ULONG Index;
    UNICODE_STRING BaseName;

    if (Process == PsIdleProcess)
    {
        return sizeof(ExpIdleProcessName) - sizeof(WCHAR);
    }

    ExpGetImageBaseName(Process, &BaseName);
    if (BaseName.Length != 0)
    {
        return BaseName.Length;
    }

    for (Index = 0; Index < sizeof(Process->ImageFileName); Index++)
    {
        if (Process->ImageFileName[Index] == ANSI_NULL)
        {
            break;
        }
    }

    return Index * sizeof(WCHAR);
}

/*
 * The name is kept as bytes in the process but handed out as characters, and
 * the string that is handed out points into the caller's own buffer, just past
 * the record it belongs to.
 */
static
VOID
ExpWriteProcessName(
    _In_ PEPROCESS Process,
    _Out_ PUNICODE_STRING Name,
    _Out_writes_bytes_(MaximumLength) PWCHAR Buffer,
    _In_ ULONG Length,
    _In_ ULONG MaximumLength)
{
    ULONG Count = Length / sizeof(WCHAR);
    ULONG Index;
    UNICODE_STRING BaseName;

    ASSERT((Length % sizeof(WCHAR)) == 0);
    ASSERT(MaximumLength >= Length + sizeof(WCHAR));

    Name->Length = (USHORT)Length;
    Name->MaximumLength = (Length != 0) ? (USHORT)min(MaximumLength, MAXUSHORT - 1) : 0;
    Name->Buffer = (Length != 0) ? Buffer : NULL;
    Buffer[Count] = UNICODE_NULL;

    if (Process == PsIdleProcess)
    {
        RtlCopyMemory(Buffer, ExpIdleProcessName, Length);
        return;
    }

    ExpGetImageBaseName(Process, &BaseName);
    if (BaseName.Length != 0)
    {
        RtlCopyMemory(Buffer, BaseName.Buffer, Length);
        return;
    }

    for (Index = 0; Index < Count; Index++)
    {
        Buffer[Index] = (WCHAR)Process->ImageFileName[Index];
    }
}

static
ULONG
ExpCountProcessThreads(
    _In_ PEPROCESS Process)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Count++;
    }

    return Count;
}

static
VOID
ExpWriteThreadInformation(
    _In_ PETHREAD Thread,
    _Out_ PSYSTEM_THREAD_INFORMATION Info)
{
    RtlZeroMemory(Info, sizeof(*Info));

    Info->KernelTime.QuadPart =
        (LONGLONG)Thread->Tcb.KernelTime * KeMaximumIncrement;
    Info->UserTime.QuadPart =
        (LONGLONG)Thread->Tcb.UserTime * KeMaximumIncrement;
    Info->CreateTime = Thread->CreateTime;
    Info->WaitTime = Thread->Tcb.WaitTime;
    Info->StartAddress = Thread->StartAddress;
    Info->ClientId = Thread->Cid;
    Info->Priority = Thread->Tcb.Priority;
    Info->BasePriority = Thread->Tcb.BasePriority;
    Info->ContextSwitches = Thread->Tcb.ContextSwitches;
    Info->ThreadState = Thread->Tcb.State;
    Info->WaitReason = Thread->Tcb.WaitReason;
    Info->PadPadAlignment = 0;
}

static
VOID
ExpWriteThreadRecord(
    _In_ PETHREAD Thread,
    _Out_ PUCHAR ThreadRecord,
    _In_ BOOLEAN Extended,
    _Inout_ PSYSTEM_PROCESS_INFORMATION Info)
{
    ExpWriteThreadInformation(Thread, (PSYSTEM_THREAD_INFORMATION)ThreadRecord);

    if (Extended)
    {
        PSYSTEM_EXTENDED_THREAD_INFORMATION Ext =
            (PSYSTEM_EXTENDED_THREAD_INFORMATION)ThreadRecord;

        Ext->StackBase = (PVOID)Thread->Tcb.StackBase;
        Ext->StackLimit = (PVOID)Thread->Tcb.StackLimit;
        Ext->Win32StartAddress = (Thread->Win32StartAddress != NULL) ?
                                 Thread->Win32StartAddress :
                                 Thread->StartAddress;
        Ext->TebBase = Thread->Tcb.Teb;
        Ext->Reserved2 = 0;
        Ext->Reserved3 = 0;
        Ext->Reserved4 = 0;
    }

    Info->CycleTime += Thread->Tcb.CycleTime;
}

static
VOID
ExpWriteProcessInformation(
    _In_ PEPROCESS Process,
    _Out_ PSYSTEM_PROCESS_INFORMATION Info,
    _In_ ULONG NameLength,
    _In_ ULONG NameMaximumLength,
    _Out_writes_bytes_(NameMaximumLength) PWCHAR NameBuffer,
    _In_ ULONG ThreadCount)
{
    PMMSUPPORT_INSTANCE Vm = &Process->Vm.Instance;
    SIZE_T VirtualSize, PeakVirtualSize;

    MmUpdateProcessCounters(Process);
    MmQueryProcessVirtualSize(Process, &VirtualSize, &PeakVirtualSize);
    RtlZeroMemory(Info, sizeof(*Info));

    Info->NumberOfThreads = ThreadCount;
    Info->CreateTime = Process->CreateTime;
    Info->UniqueProcessId = Process->UniqueProcessId;
    Info->InheritedFromUniqueProcessId =
        Process->InheritedFromUniqueProcessId;
    Info->HandleCount = ObGetProcessHandleCount(Process);
    Info->SessionId = PsGetProcessSessionId(Process);
    Info->BasePriority = Process->Pcb.BasePriority;
    Info->PageDirectoryBase = Process->Pcb.DirectoryTableBase;
    Info->NumberOfThreadsHighWatermark = ThreadCount;
    Info->HardFaultCount = Vm->HardFaultCount;
    Info->WorkingSetPrivateSize.QuadPart =
        (LONGLONG)((ULONGLONG)Vm->WorkingSetPrivateSize << PAGE_SHIFT);

    Info->PeakVirtualSize = PeakVirtualSize;
    Info->VirtualSize = VirtualSize;
    Info->PageFaultCount = Vm->PageFaultCount;
    Info->PeakWorkingSetSize = (SIZE_T)Vm->PeakWorkingSetSize << PAGE_SHIFT;
    Info->WorkingSetSize = (SIZE_T)Vm->WorkingSetSize << PAGE_SHIFT;
    Info->QuotaPagedPoolUsage = ReadULongPtrAcquire(&Process->ProcessQuotaUsage[1]);
    Info->QuotaPeakPagedPoolUsage =
        max(Info->QuotaPagedPoolUsage, ReadULongPtrAcquire(&Process->ProcessQuotaPeak[1]));
    Info->QuotaNonPagedPoolUsage = ReadULongPtrAcquire(&Process->ProcessQuotaUsage[0]);
    Info->QuotaPeakNonPagedPoolUsage =
        max(Info->QuotaNonPagedPoolUsage, ReadULongPtrAcquire(&Process->ProcessQuotaPeak[0]));
    Info->PagefileUsage = Process->CommitCharge << PAGE_SHIFT;
    Info->PeakPagefileUsage = max(Process->CommitCharge, Process->CommitChargePeak) << PAGE_SHIFT;
    Info->PrivatePageCount = Process->CommitCharge << PAGE_SHIFT;

    Info->ReadOperationCount = Process->ReadOperationCount;
    Info->WriteOperationCount = Process->WriteOperationCount;
    Info->OtherOperationCount = Process->OtherOperationCount;
    Info->ReadTransferCount = Process->ReadTransferCount;
    Info->WriteTransferCount = Process->WriteTransferCount;
    Info->OtherTransferCount = Process->OtherTransferCount;

    /*
     * The time a process has spent is the sum of what its threads have spent,
     * which is what the kernel's own process block has been keeping.
     */
    Info->KernelTime.QuadPart =
        (LONGLONG)Process->Pcb.KernelTime * KeMaximumIncrement;
    Info->UserTime.QuadPart =
        (LONGLONG)Process->Pcb.UserTime * KeMaximumIncrement;

    ExpWriteProcessName(Process, &Info->ImageName, NameBuffer, NameLength, NameMaximumLength);
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Walks every process and, within each, every thread, writing one record for
 * the process followed by one for each of its threads. The records are chained
 * by the offset from one to the next, so a caller reads them in order without
 * knowing their size.
 *
 * The walk takes a reference on each process in turn, so a process that goes
 * away while its threads are being written cannot be freed underneath us.
 */
NTSTATUS
NTAPI
ExpQueryProcessInformation(
    _Out_opt_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength,
    _In_ BOOLEAN Extended,
    _In_ BOOLEAN WithExtension,
    _In_ ULONG SessionId,
    _In_ BOOLEAN OneSessionOnly)
{
    PEPROCESS Process = NULL;
    PETHREAD Thread;
    PSYSTEM_PROCESS_INFORMATION Info;
    PSYSTEM_PROCESS_INFORMATION Previous = NULL;
    PUCHAR Current = Buffer;
    ULONG ThreadSize = Extended ?
        (ULONG)sizeof(SYSTEM_EXTENDED_THREAD_INFORMATION) :
        (ULONG)sizeof(SYSTEM_THREAD_INFORMATION);
    ULONG ExtensionSize = WithExtension ?
        (ULONG)sizeof(SYSTEM_PROCESS_INFORMATION_EXTENSION) : 0;
    ULONG Used = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    for (Process = PsIdleProcess;
         Process != NULL;
         Process = PsGetNextProcess((Process == PsIdleProcess) ? NULL : Process))
    {
        BOOLEAN Idle = (Process == PsIdleProcess);
        ULONG ThreadCount;
        ULONG NameLength;
        ULONG NameOffset;
        ULONG Needed;

        if (OneSessionOnly && (PsGetProcessSessionId(Process) != SessionId))
        {
            continue;
        }

        ThreadCount = Idle ? (ULONG)KeNumberProcessors : ExpCountProcessThreads(Process);
        NameLength = Idle ? 0 : ExpProcessNameLength(Process);

        /*
         * A record is followed by its threads and then by its name, and the
         * next record starts on a pointer boundary.
         */
        NameOffset = (ULONG)sizeof(SYSTEM_PROCESS_INFORMATION) +
                     ThreadCount * ThreadSize + ExtensionSize;
        Needed = ALIGN_UP_BY(NameOffset + NameLength + (ULONG)sizeof(WCHAR),
                             sizeof(ULONG_PTR));

        if ((Buffer == NULL) || (Used + Needed > Length))
        {
            Used += Needed;
            Status = STATUS_INFO_LENGTH_MISMATCH;
            continue;
        }

        Info = (PSYSTEM_PROCESS_INFORMATION)Current;

        ExpWriteProcessInformation(Process,
                                   Info,
                                   NameLength,
                                   Needed - NameOffset,
                                   (PWCHAR)(Current + NameOffset),
                                   ThreadCount);

        if (Idle)
        {
            PUCHAR ThreadRecord = Current +
                                  sizeof(SYSTEM_PROCESS_INFORMATION);
            ULONG Index;

            for (Index = 0; Index < ThreadCount; Index++)
            {
                PKPRCB Prcb = KiProcessorBlock[Index];

                ASSERT((Prcb != NULL) && (Prcb->IdleThread != NULL));
                ASSERT(Prcb->IdleThread->Process == &PsIdleProcess->Pcb);
                ExpWriteThreadRecord(CONTAINING_RECORD(Prcb->IdleThread, ETHREAD, Tcb),
                                     ThreadRecord,
                                     Extended,
                                     Info);
                ThreadRecord += ThreadSize;
            }
        }
        else if (ThreadCount != 0)
        {
            PUCHAR ThreadRecord = Current +
                                  sizeof(SYSTEM_PROCESS_INFORMATION);
            ULONG Written = 0;

            for (Thread = PsGetNextProcessThread(Process, NULL);
                 (Thread != NULL) && (Written < ThreadCount);
                 Thread = PsGetNextProcessThread(Process, Thread))
            {
                ExpWriteThreadRecord(Thread, ThreadRecord, Extended, Info);

                ThreadRecord += ThreadSize;
                Written++;
            }

            /* A thread that went away leaves one record fewer to read. */
            Info->NumberOfThreads = Written;
        }
        ASSERT(Info->NumberOfThreads <= ThreadCount);

        /* The extension follows the threads that were written, wherever the name was put */
        if (WithExtension)
        {
            ExpWriteProcessExtension(Process,
                                     (PSYSTEM_PROCESS_INFORMATION_EXTENSION)(Current +
                                         sizeof(SYSTEM_PROCESS_INFORMATION) +
                                         Info->NumberOfThreads * ThreadSize));
        }

        if (Previous != NULL)
        {
            Previous->NextEntryOffset =
                (ULONG)((PUCHAR)Info - (PUCHAR)Previous);
        }

        Previous = Info;
        Current += Needed;
        Used += Needed;
    }

    if (Previous != NULL)
    {
        Previous->NextEntryOffset = 0;
    }

    *ReturnLength = Used;

    return Status;
}

/*
 * Names one process the caller already knows the identifier of. The name is
 * written into room the caller set aside, so the length it offered has to hold.
 */
NTSTATUS
NTAPI
ExpQueryProcessIdInformation(
    _Inout_ PSYSTEM_PROCESS_ID_INFORMATION Information)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PUNICODE_STRING ImageName;
    NTSTATUS Status = STATUS_SUCCESS;
    PEPROCESS Process;
    PWCHAR Buffer;
    ULONG Needed;

    PAGED_CODE();

    if (Information->ImageName.Length != 0) return STATUS_INVALID_PARAMETER;

    Status = PsLookupProcessByProcessId(Information->ProcessId, &Process);
    if (!NT_SUCCESS(Status)) return STATUS_INVALID_CID;

    Status = SeLocateProcessImageName(Process, &ImageName);
    ObDereferenceObject(Process);

    /* A process made from no image file, such as the system process, has an empty name */
    if (Status == STATUS_UNSUCCESSFUL)
    {
        Information->ImageName.Buffer = NULL;
        Information->ImageName.MaximumLength = 0;
        return STATUS_SUCCESS;
    }

    if (!NT_SUCCESS(Status)) return Status;

    Needed = ImageName->Length + sizeof(UNICODE_NULL);
    if (Needed > MAXUSHORT)
    {
        ExFreePool(ImageName);
        return STATUS_NAME_TOO_LONG;
    }

    if (Information->ImageName.MaximumLength < Needed)
    {
        Information->ImageName.MaximumLength = (USHORT)Needed;
        ExFreePool(ImageName);
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    Buffer = Information->ImageName.Buffer;
    Information->ImageName.Length = ImageName->Length;
    Information->ImageName.MaximumLength = (USHORT)Needed;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWrite(Buffer, Needed, sizeof(WCHAR));
        }

        RtlCopyMemory(Buffer, ImageName->Buffer, ImageName->Length);
        Buffer[ImageName->Length / sizeof(WCHAR)] = UNICODE_NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ExFreePool(ImageName);
    return Status;
}

/*
 * The same list as the whole-system one, but only the processes of one session,
 * written into a buffer the caller named separately from the record itself.
 */
NTSTATUS
NTAPI
ExpQuerySessionProcessInformation(
    _Inout_ PSYSTEM_SESSION_PROCESS_INFORMATION Information,
    _Out_ PULONG ReturnLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    SYSTEM_SESSION_PROCESS_INFORMATION Captured;
    NTSTATUS Status;
    ULONG Used = 0;

    PAGED_CODE();

    _SEH2_TRY
    {
        Captured = *Information;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Captured.Buffer == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForRead(Captured.Buffer, Captured.SizeOfBuf, sizeof(ULONG));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    /* TODO: whether the session form carries the per-process extension is not known */
    Status = ExpQueryProcessInformation(Captured.Buffer,
                                        Captured.SizeOfBuf,
                                        &Used,
                                        FALSE,
                                        FALSE,
                                        Captured.SessionId,
                                        TRUE);

    Information->SizeOfBuf = Used;
    *ReturnLength = (ULONG)sizeof(SYSTEM_SESSION_PROCESS_INFORMATION);

    return Status;
}

/* EOF */
