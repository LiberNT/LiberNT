/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Making a process, opening one, and the priority and quantum a
 *              process is given
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "pspriv.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

volatile LONG64 PspProcessSequenceNumber = 1;

ULONG PsRawPrioritySeparation;
ULONG PsPrioritySeparation;
UCHAR PspForegroundQuantum[3];

/*
 * How long a thread runs before the scheduler looks for another one, in
 * thirds of a clock tick. The short tables are what a workstation uses and
 * the long ones what a server uses; with variable quanta a foreground thread
 * is given more than a background one, and with fixed quanta all three are
 * the same. (Russinovich, Solomon, Ionescu, "Windows Internals", quanta.)
 */
const UCHAR PspVariableQuantums[6] = { 6, 12, 18, 12, 24, 36 };
const UCHAR PspFixedQuantums[6] = { 18, 18, 18, 36, 36, 36 };

/* The base priority each priority class runs at */
const KPRIORITY PspPriorityTable[PROCESS_PRIORITY_CLASS_ABOVE_NORMAL + 1] =
{
    8,  /* PROCESS_PRIORITY_CLASS_INVALID, which is treated as normal */
    4,  /* PROCESS_PRIORITY_CLASS_IDLE */
    8,  /* PROCESS_PRIORITY_CLASS_NORMAL */
    13, /* PROCESS_PRIORITY_CLASS_HIGH */
    24, /* PROCESS_PRIORITY_CLASS_REALTIME */
    6,  /* PROCESS_PRIORITY_CLASS_BELOW_NORMAL */
    10  /* PROCESS_PRIORITY_CLASS_ABOVE_NORMAL */
};

/* What a caller named when it asked for a process to be made */
typedef struct _PSP_CREATE_OPERANDS
{
    PEPROCESS Parent;
    PVOID Section;
    PFILE_OBJECT ImageFile;
    ULONGLONG MitigationOptions;
    PVOID DebugObject;
    PVOID ExceptionPort;
} PSP_CREATE_OPERANDS, *PPSP_CREATE_OPERANDS;

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * The priority and the quantum a process runs at follow from its class and,
 * for a process of the normal class, from whether it is in the foreground.
 */
KPRIORITY
NTAPI
PspComputeQuantumAndPriority(
    _In_ PEPROCESS Process,
    _In_ PSPROCESSPRIORITYMODE Mode,
    _Out_ PUCHAR Quantum)
{
    KPRIORITY Priority;
    UCHAR Length;

    PAGED_CODE();

    Priority = PspPriorityTable[Process->PriorityClass];
    Length = PspForegroundQuantum[0];

    /*
     * Only a normal process is affected by being in the foreground: a class
     * the caller chose explicitly stays where the caller put it.
     */
    if (Process->PriorityClass == PROCESS_PRIORITY_CLASS_NORMAL)
    {
        if (Mode == PsProcessPriorityForeground)
        {
            Length = PspForegroundQuantum[PsPrioritySeparation];
            Priority = PROCESS_PRIORITY_NORMAL_FOREGROUND;
        }
        else
        {
            Priority = PROCESS_PRIORITY_NORMAL;
        }
    }

    if (Mode == PsProcessPrioritySpinning) Length = 0;

    *Quantum = Length;
    return Priority;
}

/*
 * Takes a process out of everything that can find it. A creation that failed
 * before the process had a thread undoes itself this way.
 */
static
VOID
PspUnlinkProcess(
    _In_ PEPROCESS Process)
{
    PAGED_CODE();

    if (Process->ProcessInserted)
    {
        KeEnterCriticalRegion();
        ExAcquirePushLockExclusive(&PspActiveProcessLock);
        RemoveEntryList(&Process->ActiveProcessLinks);
        ExReleasePushLockExclusive(&PspActiveProcessLock);
        KeLeaveCriticalRegion();
        PspClearProcessFlag(Process, PSF_PROCESS_INSERTED_BIT);
    }

    if (Process->UniqueProcessId != NULL)
    {
        PspRemoveCid(Process->UniqueProcessId);
        Process->UniqueProcessId = NULL;
    }
}

/*
 * Builds a process object that nothing can find yet. It has an address space
 * and a token, so a section can be mapped into it and a thread given to it,
 * but until it is inserted no identifier names it.
 */
NTSTATUS
NTAPI
PspAllocateProcess(
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_opt_ PEPROCESS Parent,
    _In_opt_ PVOID Section,
    _In_opt_ PFILE_OBJECT ImageFile,
    _In_opt_ PACCESS_TOKEN Token,
    _In_ ULONG Flags,
    _In_ ULONGLONG MitigationOptions,
    _Outptr_ PEPROCESS *NewProcess)
{
    ULONG_PTR DirectoryTableBase[2] = { 0, 0 };
    POBJECT_NAME_INFORMATION AuditName = NULL;
    PEPROCESS Clone = NULL;
    ULONG AddressSpaceFlags = 0;
    KI_PROCESSOR_SET Affinity;
    PEPROCESS Process;
    NTSTATUS Status;
    UCHAR Quantum;

    PAGED_CODE();

    *NewProcess = NULL;

    /* The caller's attributes carry the handle's attributes and any descriptor it asked for */
    Status = ObCreateObject(PreviousMode,
                            PsProcessType,
                            ObjectAttributes,
                            PreviousMode,
                            NULL,
                            sizeof(EPROCESS) + KI_PROCESS_AFFINITY_EXTENSION,
                            0,
                            0,
                            (PVOID*)&Process);
    if (!NT_SUCCESS(Status)) return Status;

    RtlZeroMemory(Process, sizeof(EPROCESS) + KI_PROCESS_AFFINITY_EXTENSION);
    KiAttachProcessAffinity(&Process->Pcb, (PKI_PROCESS_AFFINITY)(Process + 1));

    InitializeListHead(&Process->ThreadListHead);
    InitializeListHead(&Process->JobLinks);
    InitializeListHead(&Process->SessionProcessLinks);
    InitializeListHead(&Process->MmProcessLinks);
    InitializeListHead(&Process->TimerResolutionLink);
    ExInitializePushLock(&Process->ProcessLock);
    ExInitializePushLock(&Process->ThreadListLock);
    ExInitializePushLock(&Process->AddressCreationLock);
    ExInitializeRundownProtection(&Process->RundownProtect);
    KeQuerySystemTime(&Process->CreateTime);
    Process->SequenceNumber =
        (ULONGLONG)InterlockedIncrement64(&PspProcessSequenceNumber);
    Process->ExitStatus = STATUS_PENDING;
    Process->Machine = IMAGE_FILE_MACHINE_NATIVE;
    PspSetProcessPriorityField(&Process->Flags2, PSF2_DEFAULT_PAGE_PRIORITY_BIT, PSP_PAGE_PRIORITY_NORMAL);
    PspSetProcessPriorityField(&Process->Flags, PSF_DEFAULT_IO_PRIORITY_BIT, IoPriorityNormal);

    if (Parent != NULL)
    {
        Process->InheritedFromUniqueProcessId = Parent->UniqueProcessId;
        Process->DefaultHardErrorProcessing = Parent->DefaultHardErrorProcessing;
        Process->PriorityClass = Parent->PriorityClass;
        Process->Machine = Parent->Machine;

        /* Real time is never inherited: it has to be asked for again */
        if (Process->PriorityClass == PROCESS_PRIORITY_CLASS_REALTIME)
            Process->PriorityClass = PROCESS_PRIORITY_CLASS_HIGH;

        if ((Flags & PROCESS_CREATE_FLAGS_NO_DEBUG_INHERIT) != 0)
            PspSetProcessFlag(Process, PSF_NO_DEBUG_INHERIT_BIT);
    }
    else
    {
        Process->PriorityClass = PROCESS_PRIORITY_CLASS_NORMAL;
        Process->DefaultHardErrorProcessing = SEM_FAILCRITICALERRORS;
    }

    if (Section != NULL)
    {
        SECTION_IMAGE_INFORMATION ImageInformation;

        Status = MmGetSectionImageInformation(Section, &ImageInformation);
        if (NT_SUCCESS(Status))
        {
            Process->Machine = (KI_EMULATED_USER_MACHINE != 0 &&
                                ImageInformation.Machine == KI_EMULATED_USER_MACHINE) ?
                               KI_EMULATED_USER_MACHINE : IMAGE_FILE_MACHINE_NATIVE;
        }
    }

    PspInheritQuota(Process, Parent);
    ObInheritDeviceMap(Parent, Process);

    Status = PspInitializeProcessSecurity(Process, Parent);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Process);
        return Status;
    }

    if (Token != NULL)
    {
        Status = PspAssignPrimaryToken(Process, NULL, Token);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Process);
            return Status;
        }
    }

    if ((Flags & PSP_PROCESS_CREATE_PICO_MASK) != 0) PspSetProcessFlag3(Process, PSF3_MINIMAL_BIT);

    if (!MmCreateProcessAddressSpace(0, Process, DirectoryTableBase))
    {
        ObDereferenceObject(Process);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    PspSetProcessFlag(Process, PSF_HAS_ADDRESS_SPACE_BIT);

    if (Parent != NULL)
        KiAndProcessorSets(Affinity, KiProcessAffinity(&Parent->Pcb), KeActiveProcessors.Bitmap);
    else
        KiCopyProcessorSet(Affinity, KeActiveProcessors.Bitmap);

    KeInitializeProcess(&Process->Pcb,
                        PspPriorityTable[Process->PriorityClass],
                        Affinity,
                        DirectoryTableBase,
                        (BOOLEAN)((Process->DefaultHardErrorProcessing &
                                   SEM_NOALIGNMENTFAULTEXCEPT) != 0));

    PspComputeQuantumAndPriority(Process, PsProcessPriorityBackground, &Quantum);
    KeSetQuantumProcess(&Process->Pcb, Quantum);

    if ((Flags & PROCESS_CREATE_FLAGS_OVERRIDE_ADDRESS_SPACE) != 0)
        PspSetProcessFlag(Process, PSF_OVERRIDE_ADDRESS_SPACE_BIT);

    /*
     * With an image, the address space is laid out from it. With no image the
     * caller is forking, and the parent's space is copied instead; a child of
     * the system process is the one exception, because that process has no
     * user address space to copy and the child is only there to hold threads.
     */
    if ((Flags & PSP_PROCESS_CREATE_PICO_MASK) != 0)
    {
        PspSetProcessFlag2(Process, PSF2_PICO_CREATED_BIT);
        if ((Flags & PSP_PROCESS_CREATE_PICO_CLONE) != 0) Clone = Parent;
    }
    else if (Section == NULL && Parent != NULL && Parent != PsInitialSystemProcess)
    {
        Clone = Parent;
    }

    /* The section can belong to another file object, one that names the same image differently */
    if (Section != NULL && ImageFile == NULL)
    {
        ImageFile = MmGetFileObjectForSection(Section);
        if (ImageFile == NULL)
        {
            ObDereferenceObject(Process);
            return STATUS_SECTION_NOT_IMAGE;
        }
    }
    if (ImageFile != NULL)
    {
        ObReferenceObject(ImageFile);
        Process->ImageFilePointer = ImageFile;
    }
    else if (Clone != NULL && ExAcquireRundownProtection(&Clone->RundownProtect))
    {
        /* The section goes away when the last thread of the process ends, which waits for this protection */
        if (Clone->SectionObject != NULL)
        {
            Process->ImageFilePointer = MmGetFileObjectForSection(Clone->SectionObject);
            ObReferenceObject(Process->ImageFilePointer);
        }
        ExReleaseRundownProtection(&Clone->RundownProtect);
    }

    if (Section != NULL)
    {
        Status = MmCreateProcessCfgBitmap(Process, Section, MitigationOptions);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Process);
            return Status;
        }
    }
    Status = MmInitializeProcessAddressSpace(Process,
                                             Clone,
                                             Section,
                                             &AddressSpaceFlags,
                                             &AuditName);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Process);
        return Status;
    }

    Process->SeAuditProcessCreationInfo.ImageFileName = AuditName;
#ifdef _M_AMD64
    if (Clone != NULL)
        PspStoreMitigationPolicy(Process, PSP_CONTROL_FLOW_GUARD_POLICY,
                                 PsGetProcessMitigationPolicyFlags(Clone, PSP_CONTROL_FLOW_GUARD_POLICY));
#endif

    /* Every process with an image of its own gets the native DLL its threads start in */
    if (Section != NULL)
    {
        Status = PspMapSystemDll(Process, NULL, FALSE);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Process);
            return Status;
        }
    }

    *NewProcess = Process;
    return STATUS_SUCCESS;
}

/*
 * Gives the process an identifier and a place on the active list, in that
 * order, so that by the time it can be found by walking the list it can also
 * be found by its identifier.
 */
NTSTATUS
NTAPI
PspInsertProcess(
    _In_ PEPROCESS Process)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = PspInsertCid(Process, &Process->UniqueProcessId);
    if (!NT_SUCCESS(Status)) return Status;

    /* The handle table was made before the process had an identifier */
    if (Process->ObjectTable != NULL)
        Process->ObjectTable->UniqueProcessId = HandleToUlong(Process->UniqueProcessId);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&PspActiveProcessLock);
    InsertTailList(&PsActiveProcessHead, &Process->ActiveProcessLinks);
    PspSetProcessFlag(Process, PSF_PROCESS_INSERTED_BIT);
    ExReleasePushLockExclusive(&PspActiveProcessLock);
    KeLeaveCriticalRegion();

    return STATUS_SUCCESS;
}

static
VOID
PspReleaseCreateOperands(
    _Inout_ PPSP_CREATE_OPERANDS Operands)
{
    if (Operands->ExceptionPort != NULL)
    {
        ObDereferenceObject(Operands->ExceptionPort);
        Operands->ExceptionPort = NULL;
    }

    if (Operands->DebugObject != NULL)
    {
        ObDereferenceObject(Operands->DebugObject);
        Operands->DebugObject = NULL;
    }

    if (Operands->ImageFile != NULL)
    {
        ObDereferenceObject(Operands->ImageFile);
        Operands->ImageFile = NULL;
    }

    if (Operands->Section != NULL)
    {
        ObDereferenceObject(Operands->Section);
        Operands->Section = NULL;
    }

    if (Operands->Parent != NULL)
    {
        ObDereferenceObject(Operands->Parent);
        Operands->Parent = NULL;
    }
}

/*
 * Takes hold of everything the caller named by handle. Nothing else happens
 * until all of it is held, so a bad handle costs nothing.
 */
static
NTSTATUS
PspCaptureCreateOperands(
    _In_opt_ HANDLE ParentProcess,
    _In_opt_ HANDLE SectionHandle,
    _In_opt_ HANDLE DebugPort,
    _In_opt_ HANDLE ExceptionPort,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PPSP_CREATE_OPERANDS Operands)
{
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(Operands, sizeof(*Operands));

    if (ParentProcess != NULL)
    {
        Status = ObReferenceObjectByHandle(ParentProcess,
                                           PROCESS_CREATE_PROCESS,
                                           PsProcessType,
                                           PreviousMode,
                                           (PVOID*)&Operands->Parent,
                                           NULL);
        if (!NT_SUCCESS(Status)) return Status;
    }

    if (SectionHandle != NULL)
    {
        Status = ObReferenceObjectByHandle(SectionHandle,
                                           SECTION_MAP_EXECUTE,
                                           MmSectionObjectType,
                                           PreviousMode,
                                           &Operands->Section,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            PspReleaseCreateOperands(Operands);
            return Status;
        }
    }

    if (DebugPort != NULL)
    {
        Status = ObReferenceObjectByHandle(DebugPort,
                                           DEBUG_OBJECT_ADD_REMOVE_PROCESS,
                                           DbgkDebugObjectType,
                                           PreviousMode,
                                           &Operands->DebugObject,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            PspReleaseCreateOperands(Operands);
            return Status;
        }
    }

    if (ExceptionPort != NULL)
    {
        Status = ObReferenceObjectByHandle(ExceptionPort,
                                           0,
                                           LpcPortObjectType,
                                           PreviousMode,
                                           &Operands->ExceptionPort,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            PspReleaseCreateOperands(Operands);
            return Status;
        }
    }

    return STATUS_SUCCESS;
}

/*
 * Attaches what the caller named to the new process, keeping a reference of
 * its own for each, and gives the process the handle table it starts with.
 */
static
NTSTATUS
PspAttachCreateOperands(
    _In_ PEPROCESS Process,
    _In_ PPSP_CREATE_OPERANDS Operands,
    _In_ ULONG Flags,
    _In_opt_ const HANDLE *HandleList,
    _In_ SIZE_T HandleCount)
{
    PEPROCESS HandleSource;

    PAGED_CODE();

    /* TODO: a cloned process does not take the section of its parent */
    if (Operands->Section != NULL)
    {
        ObReferenceObject(Operands->Section);
        Process->SectionObject = Operands->Section;
    }

    if (Operands->DebugObject != NULL)
    {
        ObReferenceObject(Operands->DebugObject);
        Process->DebugPort = Operands->DebugObject;
    }
    else if (Operands->Parent != NULL && !Process->NoDebugInherit)
    {
        DbgkCopyProcessDebugPort(Process, Operands->Parent);
    }

    if (Operands->ExceptionPort != NULL)
    {
        ObReferenceObject(Operands->ExceptionPort);
        Process->ExceptionPortData = Operands->ExceptionPort;
    }

    /*
     * Without inheritance the child gets an empty handle table; with a handle
     * list only the handles on it cross over.
     */
    HandleSource = NULL;
    if ((Flags & PROCESS_CREATE_FLAGS_INHERIT_HANDLES) != 0 ||
        HandleList != NULL)
    {
        HandleSource = Operands->Parent;
    }

    return ObInitProcess(HandleSource, Process, HandleList, HandleCount);
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Rebuilds the foreground quantum table from the mask the registry holds, and
 * when asked, applies the new quantum to every process already running.
 */
VOID
NTAPI
PsChangeQuantumTable(
    _In_ BOOLEAN Immediate,
    _In_ ULONG PrioritySeparation)
{
    const UCHAR *Table;
    PEPROCESS Process;
    BOOLEAN Server;
    ULONG Length;
    ULONG Type;

    PAGED_CODE();

    Server = MmIsThisAnNtAsSystem();

    PsRawPrioritySeparation = PrioritySeparation;

    /* Three separations are defined; the fourth value means the third */
    PsPrioritySeparation = PspPrioritySeparationFromMask(PrioritySeparation);
    if (PsPrioritySeparation == 3) PsPrioritySeparation = 2;

    Type = PspQuantumTypeFromMask(PrioritySeparation);
    if (Type == PSP_FIXED_QUANTUMS) Table = PspFixedQuantums;
    else if (Type == PSP_VARIABLE_QUANTUMS) Table = PspVariableQuantums;
    else Table = Server ? PspFixedQuantums : PspVariableQuantums;

    Length = PspQuantumLengthFromMask(PrioritySeparation);
    if (Length == PSP_LONG_QUANTUMS) Table += 3;
    else if (Length != PSP_SHORT_QUANTUMS && Server) Table += 3;

    RtlCopyMemory(PspForegroundQuantum, Table, sizeof(PspForegroundQuantum));

    if (!Immediate) return;

    Process = PsGetNextProcess(NULL);
    while (Process != NULL)
    {
        UCHAR Quantum;

        PspComputeQuantumAndPriority(Process,
                                     PsProcessPriorityBackground,
                                     &Quantum);
        KeSetQuantumProcess(&Process->Pcb, Quantum);

        Process = PsGetNextProcess(Process);
    }
}

/*
 * Moves a process to another priority class. Going to real time needs the
 * privilege for it, because a real-time process can starve everything else.
 */
NTSTATUS
NTAPI
PspSetProcessPriorityClass(
    _In_ PEPROCESS Process,
    _In_ UCHAR PriorityClass)
{
    KPRIORITY Priority;
    UCHAR Quantum;

    PAGED_CODE();

    if (PriorityClass > PROCESS_PRIORITY_CLASS_ABOVE_NORMAL)
        return STATUS_INVALID_PARAMETER;

    if (PriorityClass == PROCESS_PRIORITY_CLASS_REALTIME &&
        !SeSinglePrivilegeCheck(SeIncreaseBasePriorityPrivilege,
                                ExGetPreviousMode()))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    Process->PriorityClass = PriorityClass;

    Priority = PspComputeQuantumAndPriority(Process,
                                            PsProcessPriorityBackground,
                                            &Quantum);
    KeSetPriorityAndQuantumProcess(&Process->Pcb, Priority, Quantum);

    return STATUS_SUCCESS;
}

VOID
NTAPI
PsSetProcessPriorityClass(
    _In_ PEPROCESS Process,
    _In_ ULONG PriorityClass)
{
    PspSetProcessPriorityClass(Process, (UCHAR)PriorityClass);
}

/*
 * Tells a process that it moved into or out of the foreground, which changes
 * how long its threads run but never which class it is in.
 */
VOID
NTAPI
PsSetProcessPriorityByClass(
    _In_ PEPROCESS Process,
    _In_ PSPROCESSPRIORITYMODE Type)
{
    KPRIORITY Priority;
    UCHAR Quantum;

    PAGED_CODE();

    Priority = PspComputeQuantumAndPriority(Process, Type, &Quantum);
    KeSetPriorityAndQuantumProcess(&Process->Pcb, Priority, Quantum);
    MmSetProcessForegroundMemory(Process, (BOOLEAN)(Type == PsProcessPriorityForeground));
}

NTSTATUS
PspReserveUserStack(
    _In_ PEPROCESS Process,
    _In_ HANDLE ProcessHandle,
    _In_ ULONG_PTR ZeroBits,
    _Inout_ PVOID *Base,
    _Inout_ PSIZE_T Size)
{
    MEM_ADDRESS_REQUIREMENTS Requirements = { 0 };
    MEM_EXTENDED_PARAMETER Parameter = { 0 };
    ULONG64 Lowest, Highest;
    SIZE_T Reserve = *Size;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(*Base == NULL);
    ASSERT(Reserve != 0);

    if (ZeroBits == 0 && MmGetUserStackRange(Process, &Lowest, &Highest))
    {
        Requirements.LowestStartingAddress = (PVOID)(ULONG_PTR)Lowest;
        Requirements.HighestEndingAddress = (PVOID)(ULONG_PTR)Highest;
        Parameter.Type = MemExtendedParameterAddressRequirements;
        Parameter.Pointer = &Requirements;
        Status = ZwAllocateVirtualMemoryEx(ProcessHandle, Base, Size, MEM_RESERVE, PAGE_READWRITE, &Parameter, 1);
        if (NT_SUCCESS(Status)) return Status;
        *Base = NULL;
        *Size = Reserve;
    }

    return ZwAllocateVirtualMemory(ProcessHandle, Base, ZeroBits, Size, MEM_RESERVE, PAGE_READWRITE);
}

/* A size left at zero is the one the image of the process asks for */
static
VOID
PspQueryDefaultStackSizes(
    _In_ PEPROCESS Process,
    _Inout_ PSIZE_T Reserve,
    _Inout_ PSIZE_T Commit)
{
    SECTION_IMAGE_INFORMATION ImageInformation = { 0 };

    PAGED_CODE();

    if (*Reserve != 0 && *Commit != 0) return;

    if (ExAcquireRundownProtection(&Process->RundownProtect))
    {
        if (Process->SectionObject != NULL &&
            !NT_SUCCESS(MmGetSectionImageInformation(Process->SectionObject, &ImageInformation)))
        {
            RtlZeroMemory(&ImageInformation, sizeof(ImageInformation));
        }
        ExReleaseRundownProtection(&Process->RundownProtect);
    }

    if (*Reserve == 0) *Reserve = ImageInformation.MaximumStackSize;
    if (*Reserve == 0) *Reserve = PSP_DEFAULT_STACK_RESERVE;
    if (*Commit == 0) *Commit = ImageInformation.CommittedStackSize;
    if (*Commit == 0) *Commit = PSP_DEFAULT_STACK_COMMIT;
}

/*
 * Reserves a user stack in another process. The guard region sits inside the
 * reservation, below what is committed, so a stack that still has room grows
 * instead of overflowing. A stack without that room gets no guard.
 */
NTSTATUS
PspAllocateUserStack(
    _In_ HANDLE ProcessHandle,
    _In_ ULONG_PTR ZeroBits,
    _In_ SIZE_T StackReserve,
    _In_ SIZE_T StackCommit,
    _In_ SIZE_T GuardSize,
    _Out_ PINITIAL_TEB InitialTeb)
{
    PVOID GuardBase;
    SIZE_T GuardLength;
    PVOID Base = NULL;
    SIZE_T Reserve;
    SIZE_T Commit;
    SIZE_T Guard;
    PEPROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(InitialTeb, sizeof(*InitialTeb));

    Status = ObReferenceObjectByHandle(ProcessHandle, PROCESS_VM_OPERATION, PsProcessType, KernelMode,
                                       (PVOID *)&Process, NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Reserve = StackReserve;
    Commit = StackCommit;
    PspQueryDefaultStackSizes(Process, &Reserve, &Commit);

    if (Commit >= Reserve) Reserve = ROUND_UP(Commit, PSP_DEFAULT_STACK_RESERVE);
    Reserve = ROUND_UP(Reserve, MM_ALLOCATION_GRANULARITY);
    Commit = ROUND_TO_PAGES(Commit);
    if (Reserve == 0 || Commit == 0)
    {
        ObDereferenceObject(Process);
        return STATUS_INVALID_PARAMETER;
    }

    ASSERT(Commit <= Reserve);
    Guard = (GuardSize != 0) ? ROUND_TO_PAGES(GuardSize) : MM_USER_STACK_GUARD_PAGES * PAGE_SIZE;
    if (Reserve - Commit < Guard) Guard = 0;

    Status = PspReserveUserStack(Process, ProcessHandle, ZeroBits, &Base, &Reserve);
    ObDereferenceObject(Process);
    if (!NT_SUCCESS(Status)) return Status;

    InitialTeb->AllocatedStackBase = Base;
    InitialTeb->StackBase = (PVOID)((ULONG_PTR)Base + Reserve);
    InitialTeb->StackLimit = (PVOID)((ULONG_PTR)InitialTeb->StackBase - Commit);

    /* A stack grows down, so what is committed sits at its top */
    Status = ZwAllocateVirtualMemory(ProcessHandle,
                                     &InitialTeb->StackLimit,
                                     0,
                                     &Commit,
                                     MEM_COMMIT,
                                     PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        ZwFreeVirtualMemory(ProcessHandle, &Base, &Reserve, MEM_RELEASE);
        RtlZeroMemory(InitialTeb, sizeof(*InitialTeb));
        return Status;
    }

    if (Guard == 0) return STATUS_SUCCESS;

    GuardBase = (PVOID)((ULONG_PTR)InitialTeb->StackLimit - Guard);
    GuardLength = Guard;

    Status = ZwAllocateVirtualMemory(ProcessHandle,
                                     &GuardBase,
                                     0,
                                     &GuardLength,
                                     MEM_COMMIT,
                                     PAGE_READWRITE | PAGE_GUARD);
    if (!NT_SUCCESS(Status))
    {
        ZwFreeVirtualMemory(ProcessHandle, &Base, &Reserve, MEM_RELEASE);
        RtlZeroMemory(InitialTeb, sizeof(*InitialTeb));
        return Status;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
PspCreateWow64Process(
    _In_ PEPROCESS Process,
    _In_ PVOID Section,
    _In_ PINITIAL_PEB InitialPeb)
{
#ifdef _WIN64
    SECTION_IMAGE_INFORMATION ImageInformation;
    PEWOW64PROCESS Wow64Process;
    struct _PEB32 *Peb32;
    NTSTATUS Status;

    Status = MmGetSectionImageInformation(Section, &ImageInformation);
    if (!NT_SUCCESS(Status)) return Status;

    if (ImageInformation.Machine != IMAGE_FILE_MACHINE_I386
#ifdef _M_ALPHA64
        && ImageInformation.Machine != IMAGE_FILE_MACHINE_ALPHA
#endif
        ) return STATUS_SUCCESS;
    if (ImageInformation.ComPlusNativeReady) return STATUS_SUCCESS;

    Wow64Process = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Wow64Process), TAG_WOW64_PROCESS);
    if (Wow64Process == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = MmCreatePeb32(Process, InitialPeb, &ImageInformation, &Peb32);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Wow64Process, TAG_WOW64_PROCESS);
        return Status;
    }

    Wow64Process->Peb = Peb32;
    Wow64Process->NtdllType = PsWowX86SystemDll;
    Process->WoW64Process = Wow64Process;
#else
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Section);
    UNREFERENCED_PARAMETER(InitialPeb);
#endif
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PspInsertNewObject(
    _In_ PVOID Object,
    _In_ POBJECT_TYPE ObjectType,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PPSP_CREATOR_ACCESS Access)
{
    NTSTATUS Status;

    PAGED_CODE();

    Access->HandleAttributes = OBJECT_TO_OBJECT_HEADER(Object)->ObjectCreateInfo->Attributes;
    Access->AccessMode = AccessMode;

    Status = SeCreateAccessState(&Access->State,
                                 &Access->AuxData,
                                 DesiredAccess,
                                 &ObjectType->TypeInfo.GenericMapping);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Object);
        return Status;
    }

    Status = ObInsertObject(Object, &Access->State, DesiredAccess, 0, NULL, NULL);
    if (!NT_SUCCESS(Status)) SeDeleteAccessState(&Access->State);

    return Status;
}

NTSTATUS
NTAPI
PspOpenNewObject(
    _In_ PVOID Object,
    _In_ POBJECT_TYPE ObjectType,
    _Inout_ PPSP_CREATOR_ACCESS Access,
    _Out_ PHANDLE Handle)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Access->State.RemainingDesiredAccess == 0);

    Status = ObOpenObjectByPointer(Object,
                                   Access->HandleAttributes,
                                   &Access->State,
                                   0,
                                   ObjectType,
                                   Access->AccessMode,
                                   Handle);
    SeDeleteAccessState(&Access->State);

    return Status;
}

/*
 * The whole of making a process from what is already held. Up to the point
 * the process is inserted a failure drops it; after that a caller can already
 * see it, so a failure has to terminate it the way a running process is
 * terminated. The references in the operands are consumed either way.
 */
static
NTSTATUS
PspCreateProcessFromOperands(
    _Outptr_ PEPROCESS *NewProcess,
    _Out_ PPSP_CREATOR_ACCESS Access,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ULONG Flags,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Inout_ PPSP_CREATE_OPERANDS Operands,
    _In_opt_ const HANDLE *HandleList,
    _In_ SIZE_T HandleCount)
{
    INITIAL_PEB InitialPeb;
    KAFFINITY ImageAffinity;
    PEPROCESS Process;
    NTSTATUS Status;
    PPEB Peb;

    PAGED_CODE();

    Status = PspAllocateProcess(ObjectAttributes,
                                PreviousMode,
                                Operands->Parent,
                                Operands->Section,
                                Operands->ImageFile,
                                NULL,
                                Flags,
                                Operands->MitigationOptions,
                                &Process);
    if (!NT_SUCCESS(Status))
    {
        PspReleaseCreateOperands(Operands);
        return Status;
    }

    Status = PspAttachCreateOperands(Process,
                                     Operands,
                                     Flags,
                                     HandleList,
                                     HandleCount);
    if (!NT_SUCCESS(Status))
    {
        PspUnlinkProcess(Process);
        ObDereferenceObject(Process);
        PspReleaseCreateOperands(Operands);
        return Status;
    }

    Status = PspInsertProcess(Process);
    if (NT_SUCCESS(Status)) Status = PspInheritParentJob(Process, Operands->Parent, Flags);
    if (!NT_SUCCESS(Status))
    {
        PspUnlinkProcess(Process);
        ObDereferenceObject(Process);
        PspReleaseCreateOperands(Operands);
        return Status;
    }

    /* A process without an image has no user-mode state to describe */
    if (Operands->Section != NULL)
    {
        RtlZeroMemory(&InitialPeb, sizeof(InitialPeb));
        InitialPeb.Mutant = (HANDLE)-1;
        InitialPeb.ImageUsesLargePages =
            ((Flags & PROCESS_CREATE_FLAGS_LARGE_PAGES) != 0);

        Status = MmCreatePeb(Process, &InitialPeb, &Peb, &ImageAffinity);
        if (NT_SUCCESS(Status)) Process->Peb = Peb;
        if (NT_SUCCESS(Status)) Status = PspCreateWow64Process(Process, Operands->Section, &InitialPeb);
        if (NT_SUCCESS(Status) && ImageAffinity != 0) PspSetProcessAffinity(Process, ImageAffinity);
        if (NT_SUCCESS(Status)) PspUpdatePebAffinity(Process);
        if (NT_SUCCESS(Status)) Status = PspMapApiSetSchema(Process);
    }

    /*
     * Inserting the object gives it the descriptor it is created with. A
     * failure takes the creation reference, so one is taken here for the
     * termination that follows.
     */
    if (NT_SUCCESS(Status))
    {
        ObReferenceObject(Process);
        Status = PspInsertNewObject(Process, PsProcessType, DesiredAccess, PreviousMode, Access);
        if (NT_SUCCESS(Status)) ObDereferenceObject(Process);
    }

    PspReleaseCreateOperands(Operands);

    if (!NT_SUCCESS(Status))
    {
        PspTerminateProcess(Process, Status);
        ObDereferenceObject(Process);
        return Status;
    }

    PspLabelWithPrimaryToken(Process, Process);

    *NewProcess = Process;
    return STATUS_SUCCESS;
}

/*
 * The whole of making a process from the handles a caller names.
 */
NTSTATUS
NTAPI
PspCreateProcess(
    _Out_ PHANDLE ProcessHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ HANDLE ParentProcess,
    _In_ ULONG Flags,
    _In_opt_ HANDLE SectionHandle,
    _In_opt_ HANDLE DebugPort,
    _In_opt_ HANDLE ExceptionPort,
    _In_ BOOLEAN InJob,
    _In_opt_ const HANDLE *HandleList,
    _In_ SIZE_T HandleCount)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PSP_CREATE_OPERANDS Operands;
    PSP_CREATOR_ACCESS Access;
    PEPROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(InJob);

    if ((Flags & ~(PROCESS_CREATE_FLAGS_LEGAL_MASK |
                   ((PreviousMode == KernelMode) ? PSP_PROCESS_CREATE_PICO_MASK : 0))) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if ((Flags & PSP_PROCESS_CREATE_PICO_MASK) != 0 &&
        ((SectionHandle != NULL) ||
         ((Flags & PSP_PROCESS_CREATE_PICO_MASK) == PSP_PROCESS_CREATE_PICO_MASK) ||
         ((Flags & PSP_PROCESS_CREATE_PICO_CLONE) != 0 && ParentProcess == NULL)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    /*
     * A process with no parent gets no address space of its own and exists
     * only to carry kernel threads, which is not something a caller outside
     * the kernel may ask for.
     */
    if (ParentProcess == NULL && PreviousMode != KernelMode)
        return STATUS_INVALID_PARAMETER;

    Status = PspCaptureCreateOperands(ParentProcess,
                                      SectionHandle,
                                      DebugPort,
                                      ExceptionPort,
                                      PreviousMode,
                                      &Operands);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PspCreateProcessFromOperands(&Process,
                                          &Access,
                                          DesiredAccess,
                                          ObjectAttributes,
                                          Flags,
                                          PreviousMode,
                                          &Operands,
                                          HandleList,
                                          HandleCount);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PspOpenNewObject(Process, PsProcessType, &Access, ProcessHandle);
    if (!NT_SUCCESS(Status)) PspTerminateProcess(Process, Status);

    ObDereferenceObject(Process);
    return Status;
}

/*
 * As above, for an image section the kernel opened itself. The caller's
 * handles are taken in its own mode; the section is not one of them.
 */
NTSTATUS
NTAPI
PspCreateImageProcess(
    _Outptr_ PEPROCESS *NewProcess,
    _Out_ PPSP_CREATOR_ACCESS Access,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ HANDLE ParentProcess,
    _In_ ULONG Flags,
    _In_ PVOID Section,
    _In_ PFILE_OBJECT ImageFile,
    _In_opt_ HANDLE DebugPort,
    _In_opt_ const HANDLE *HandleList,
    _In_ SIZE_T HandleCount,
    _In_ ULONGLONG MitigationOptions)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PSP_CREATE_OPERANDS Operands;
    NTSTATUS Status;

    PAGED_CODE();

    if ((Flags & ~PROCESS_CREATE_FLAGS_LEGAL_MASK) != 0)
        return STATUS_INVALID_PARAMETER;

    Status = PspCaptureCreateOperands(ParentProcess,
                                      NULL,
                                      DebugPort,
                                      NULL,
                                      PreviousMode,
                                      &Operands);
    if (!NT_SUCCESS(Status)) return Status;

    ObReferenceObject(Section);
    Operands.Section = Section;
    ObReferenceObject(ImageFile);
    Operands.ImageFile = ImageFile;
    Operands.MitigationOptions = MitigationOptions;

    return PspCreateProcessFromOperands(NewProcess,
                                        Access,
                                        DesiredAccess,
                                        ObjectAttributes,
                                        Flags,
                                        PreviousMode,
                                        &Operands,
                                        HandleList,
                                        HandleCount);
}

/*
 * Makes a process that carries kernel threads only. It has no image and no
 * user address space, so nothing of a user process applies to it.
 */
NTSTATUS
NTAPI
PsCreateSystemProcess(
    _Out_ PHANDLE ProcessHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes)
{
    PAGED_CODE();

    return PspCreateProcess(ProcessHandle,
                            DesiredAccess,
                            ObjectAttributes,
                            PspInitialSystemProcessHandle,
                            0,
                            NULL,
                            NULL,
                            NULL,
                            FALSE,
                            NULL,
                            0);
}

/*
 * The process that asked for a new one is told where the new one's environment
 * block landed through a pointer its own thread block keeps for whatever the
 * system wants to put there, because the call has no output of its own for it.
 */
static
VOID
PspReportNewProcessPeb(
    _In_ HANDLE ProcessHandle)
{
    PTEB Teb = PsGetCurrentThread()->Tcb.Teb;
    PEPROCESS Process;

    if (Teb == NULL) return;

    if (!NT_SUCCESS(ObReferenceObjectByHandle(ProcessHandle,
                                              0,
                                              PsProcessType,
                                              KernelMode,
                                              (PVOID*)&Process,
                                              NULL)))
    {
        return;
    }

    _SEH2_TRY
    {
        Teb->NtTib.ArbitraryUserPointer = Process->Peb;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;

    ObDereferenceObject(Process);
}

/* SYSTEM CALLS ***************************************************************/

NTSTATUS
NTAPI
NtCreateProcessEx(
    _Out_ PHANDLE ProcessHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ HANDLE ParentProcess,
    _In_ ULONG Flags,
    _In_opt_ HANDLE SectionHandle,
    _In_opt_ HANDLE DebugPort,
    _In_opt_ HANDLE ExceptionPort,
    _In_ BOOLEAN InJob)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    HANDLE Handle = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(ProcessHandle);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = PspCreateProcess(&Handle,
                              DesiredAccess,
                              ObjectAttributes,
                              ParentProcess,
                              Flags,
                              SectionHandle,
                              DebugPort,
                              ExceptionPort,
                              InJob,
                              NULL,
                              0);
    if (!NT_SUCCESS(Status)) return Status;

    if (PreviousMode != KernelMode)
    {
        PspReportNewProcessPeb(Handle);

        _SEH2_TRY
        {
            *ProcessHandle = Handle;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            NOTHING;
        }
        _SEH2_END;
    }
    else
    {
        *ProcessHandle = Handle;
    }

    return Status;
}

/*
 * The older form, which says whether handles are inherited with a flag of its
 * own instead of in a flags word.
 */
NTSTATUS
NTAPI
NtCreateProcess(
    _Out_ PHANDLE ProcessHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ HANDLE ParentProcess,
    _In_ BOOLEAN InheritObjectTable,
    _In_opt_ HANDLE SectionHandle,
    _In_opt_ HANDLE DebugPort,
    _In_opt_ HANDLE ExceptionPort)
{
    ULONG Flags = 0;

    PAGED_CODE();

    if (ParentProcess == NULL) return STATUS_INVALID_PARAMETER;
    if (InheritObjectTable) Flags |= PROCESS_CREATE_FLAGS_INHERIT_HANDLES;

    return NtCreateProcessEx(ProcessHandle,
                             DesiredAccess,
                             ObjectAttributes,
                             ParentProcess,
                             Flags,
                             SectionHandle,
                             DebugPort,
                             ExceptionPort,
                             0);
}

static
NTSTATUS
NTAPI
PspLookupProcessToOpen(
    _In_ PCLIENT_ID ClientId,
    _Out_ PVOID *Object)
{
    PEPROCESS Process;
    PETHREAD Thread;
    NTSTATUS Status;

    if (ClientId->UniqueThread != NULL)
    {
        Status = PsLookupProcessThreadByCid(ClientId, &Process, &Thread);
        if (NT_SUCCESS(Status)) ObDereferenceObject(Thread);
    }
    else
    {
        Status = PsLookupProcessByProcessId(ClientId->UniqueProcess, &Process);
    }

    if (NT_SUCCESS(Status)) *Object = Process;
    return Status;
}

/*
 * Opens a process by identifier or by name, never by both. A thread
 * identifier may be given with the process it belongs to, and the two have
 * to agree.
 */
NTSTATUS
NTAPI
NtOpenProcess(
    _Out_ PHANDLE ProcessHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PCLIENT_ID ClientId)
{
    PAGED_CODE();

    return PspOpenObjectByIdOrName(ProcessHandle,
                                   DesiredAccess,
                                   ObjectAttributes,
                                   ClientId,
                                   PsProcessType,
                                   PROCESS_ALL_ACCESS,
                                   PspLookupProcessToOpen);
}
