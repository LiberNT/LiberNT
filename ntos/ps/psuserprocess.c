/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Making a process and its first thread in one call, from the
 *              image the caller names
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "pspriv.h"
#include <internal/alpc.h>
#define NDEBUG
#include <debug.h>


/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Reads one attribute's value out of the caller's memory. An attribute that
 * is longer than a word points at its value rather than carrying it, and
 * that memory is the caller's, so it is copied before it is looked at.
 */
static
NTSTATUS
PspCaptureAttributeValue(
    _In_reads_bytes_(Size) PVOID Value,
    _In_ SIZE_T Size,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_writes_bytes_(Size) PVOID Captured)
{
    PAGED_CODE();

    if (Value == NULL) return STATUS_INVALID_PARAMETER;

    if (PreviousMode == KernelMode)
    {
        RtlCopyMemory(Captured, Value, Size);
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        ProbeForRead(Value, Size, Size == sizeof(UCHAR) ? sizeof(UCHAR) : sizeof(ULONG));
        RtlCopyMemory(Captured, Value, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}

static
NTSTATUS
PspProbeAttributeBuffer(
    _In_ PVOID Buffer,
    _In_ SIZE_T Size,
    _In_ BOOLEAN Write,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PAGED_CODE();

    if (PreviousMode == KernelMode) return STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Write)
            ProbeForWrite(Buffer, Size, 1);
        else
            ProbeForRead(Buffer, Size, 1);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}

static
NTSTATUS
PspCaptureHandleList(
    _In_reads_(HandleCount) const HANDLE *HandleList,
    _In_ SIZE_T HandleCount,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Outptr_ PHANDLE *Captured)
{
    PHANDLE Copy;
    NTSTATUS Status;

    PAGED_CODE();

    *Captured = NULL;
    Copy = ExAllocatePoolWithTag(PagedPool,
                                 max(HandleCount, 1) * sizeof(HANDLE),
                                 TAG_PS_HANDLE_LIST);
    if (Copy == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (HandleCount != 0)
    {
        Status = PspCaptureAttributeValue((PVOID)HandleList,
                                          HandleCount * sizeof(HANDLE),
                                          PreviousMode,
                                          Copy);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Copy, TAG_PS_HANDLE_LIST);
            return Status;
        }
    }

    *Captured = Copy;
    return STATUS_SUCCESS;
}

static
NTSTATUS
PspCaptureBnoIsolation(
    _In_ PPS_ATTRIBUTE Attribute,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Inout_ PPSP_CREATE_ATTRIBUTES Attributes)
{
    PS_BNO_ISOLATION_PARAMETERS Parameters;
    NTSTATUS Status;

    PAGED_CODE();

    if (Attribute->Size != sizeof(Parameters)) return STATUS_INVALID_PARAMETER;

    Status = PspCaptureAttributeValue(Attribute->ValuePtr,
                                      sizeof(Parameters),
                                      PreviousMode,
                                      &Parameters);
    if (!NT_SUCCESS(Status)) return Status;

    if (!Parameters.IsolationEnabled || Parameters.HandleCount == 0 || Parameters.IsolationPrefix.Length == 0)
        return STATUS_INVALID_PARAMETER_MIX;

    if (Parameters.IsolationPrefix.Buffer == NULL ||
        (Parameters.IsolationPrefix.Length % sizeof(WCHAR)) != 0 ||
        Parameters.IsolationPrefix.Length > Parameters.IsolationPrefix.MaximumLength ||
        Parameters.Handles == NULL ||
        Parameters.HandleCount > PSP_MAX_BNO_HANDLES)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Parameters.IsolationPrefix.Length >= PSP_BNO_PREFIX_CHARS * sizeof(WCHAR)) return STATUS_NAME_TOO_LONG;

    Status = PspCaptureAttributeValue(Parameters.Handles,
                                      Parameters.HandleCount * sizeof(HANDLE),
                                      PreviousMode,
                                      Attributes->BnoHandles);
    if (!NT_SUCCESS(Status)) return Status;

    Attributes->BnoPrefix = Parameters.IsolationPrefix;
    Attributes->BnoHandleCount = Parameters.HandleCount;
    Attributes->HasBnoIsolation = TRUE;
    return STATUS_SUCCESS;
}

/*
 * Reads the attribute list the caller passed. Every attribute is read once,
 * into the kernel's own memory where the caller cannot change it, and one
 * that is not understood makes the whole call fail rather than being
 * silently dropped: a caller that asked for something has to be told that it
 * was not done.
 */
NTSTATUS
NTAPI
PspCaptureAttributes(
    _In_opt_ PPS_ATTRIBUTE_LIST AttributeList,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PPSP_CREATE_ATTRIBUTES Attributes)
{
    PS_ATTRIBUTE Safe[PSP_MAX_ATTRIBUTES];
    PS_STD_HANDLE_INFO StandardHandles;
    SIZE_T TotalLength;
    NTSTATUS Status;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();

    RtlZeroMemory(Attributes, sizeof(*Attributes));

    if (AttributeList == NULL) return STATUS_SUCCESS;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForRead(AttributeList,
                         sizeof(SIZE_T),
                         sizeof(SIZE_T));
            TotalLength = AttributeList->TotalLength;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        TotalLength = AttributeList->TotalLength;
    }

    if (TotalLength < sizeof(SIZE_T)) return STATUS_INVALID_PARAMETER;

    TotalLength -= sizeof(SIZE_T);
    if ((TotalLength % sizeof(PS_ATTRIBUTE)) != 0)
        return STATUS_INVALID_PARAMETER;

    Count = (ULONG)(TotalLength / sizeof(PS_ATTRIBUTE));
    if (Count == 0 || Count > PSP_MAX_ATTRIBUTES) return STATUS_INVALID_PARAMETER;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForRead(AttributeList->Attributes,
                         Count * sizeof(PS_ATTRIBUTE),
                         sizeof(ULONG_PTR));
            RtlCopyMemory(Safe,
                          AttributeList->Attributes,
                          Count * sizeof(PS_ATTRIBUTE));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        RtlCopyMemory(Safe,
                      AttributeList->Attributes,
                      Count * sizeof(PS_ATTRIBUTE));
    }

    for (Index = 0; Index < Count; Index++)
    {
        ULONG Number = (ULONG)(Safe[Index].Attribute & PSP_ATTRIBUTE_NUMBER_MASK);

        switch (Number)
        {
            case PsAttributeParentProcess:
                Attributes->ParentProcess = (HANDLE)Safe[Index].Value;
                break;

            case PsAttributeDebugPort:
                Attributes->DebugPort = (HANDLE)Safe[Index].Value;
                break;

            case PsAttributeToken:
                Attributes->Token = (HANDLE)Safe[Index].Value;
                break;

            case PsAttributeClientId:
                if (Safe[Index].Size != sizeof(CLIENT_ID))
                    return STATUS_INVALID_PARAMETER;
                Status = PspProbeAttributeBuffer(Safe[Index].ValuePtr, sizeof(CLIENT_ID), TRUE, PreviousMode);
                if (!NT_SUCCESS(Status)) return Status;
                Attributes->ClientId = Safe[Index].ValuePtr;
                break;

            case PsAttributeTebAddress:
                if (Safe[Index].Size != sizeof(PVOID))
                    return STATUS_INVALID_PARAMETER;
                Status = PspProbeAttributeBuffer(Safe[Index].ValuePtr, sizeof(PVOID), TRUE, PreviousMode);
                if (!NT_SUCCESS(Status)) return Status;
                Attributes->TebAddress = Safe[Index].ValuePtr;
                break;

            case PsAttributeImageName:
                if (Attributes->ImageName != NULL ||
                    Safe[Index].Size == 0 ||
                    Safe[Index].Size > MAXUSHORT ||
                    (Safe[Index].Size % sizeof(WCHAR)) != 0)
                {
                    return STATUS_INVALID_PARAMETER;
                }

                Status = PspProbeAttributeBuffer(Safe[Index].ValuePtr, (USHORT)Safe[Index].Size, FALSE, PreviousMode);
                if (!NT_SUCCESS(Status)) return Status;
                Attributes->CapturedImageName.Buffer = Safe[Index].ValuePtr;
                Attributes->CapturedImageName.Length = (USHORT)Safe[Index].Size;
                Attributes->CapturedImageName.MaximumLength =
                    (USHORT)Safe[Index].Size;
                Attributes->ImageName = &Attributes->CapturedImageName;
                break;

            case PsAttributeImageInfo:
                if (Safe[Index].Size != sizeof(SECTION_IMAGE_INFORMATION))
                    return STATUS_INVALID_PARAMETER;
                Status = PspProbeAttributeBuffer(Safe[Index].ValuePtr, sizeof(SECTION_IMAGE_INFORMATION), TRUE,
                                                 PreviousMode);
                if (!NT_SUCCESS(Status)) return Status;
                Attributes->ImageInfo = Safe[Index].ValuePtr;
                break;

            case PsAttributeMemoryReserve:
                Attributes->MemoryReserve = (SIZE_T)Safe[Index].Value;
                break;

            case PsAttributePriorityClass:
                Attributes->PriorityClass = (ULONG)Safe[Index].Value;
                break;

            case PsAttributeErrorMode:
                Attributes->ErrorMode = (ULONG)Safe[Index].Value;
                break;

            case PsAttributeHandleList:
                if ((Safe[Index].Size % sizeof(HANDLE)) != 0)
                    return STATUS_INVALID_PARAMETER;
                Attributes->HandleList = Safe[Index].ValuePtr;
                Attributes->HandleCount = Safe[Index].Size / sizeof(HANDLE);
                break;

            case PsAttributeMachineType:
                Attributes->MachineType = (USHORT)Safe[Index].Value;
                break;

            case PsAttributeComponentFilter:
                if (Safe[Index].Size != sizeof(ULONG))
                    return STATUS_INVALID_PARAMETER;

                Status = PspCaptureAttributeValue(Safe[Index].ValuePtr,
                                                  sizeof(ULONG),
                                                  PreviousMode,
                                                  &Attributes->ComponentFilter);
                if (!NT_SUCCESS(Status)) return Status;

                if ((Attributes->ComponentFilter &
                     ~PSP_COMPONENT_FILTER_VALID_FLAGS) != 0)
                {
                    return STATUS_INVALID_PARAMETER;
                }
                break;

            case PsAttributeGroupAffinity:
                if (Attributes->HasGroupAffinity) return STATUS_INVALID_PARAMETER;
                if (Safe[Index].Size != sizeof(GROUP_AFFINITY))
                    return STATUS_INVALID_PARAMETER;

                Status = PspCaptureAttributeValue(Safe[Index].ValuePtr,
                                                  sizeof(GROUP_AFFINITY),
                                                  PreviousMode,
                                                  &Attributes->GroupAffinity);
                if (!NT_SUCCESS(Status)) return Status;

                Attributes->HasGroupAffinity = TRUE;
                break;

            case PsAttributeIdealProcessor:
                if (Safe[Index].Size != sizeof(PROCESSOR_NUMBER))
                    return STATUS_INVALID_PARAMETER;

                Status = PspCaptureAttributeValue(Safe[Index].ValuePtr,
                                                  sizeof(PROCESSOR_NUMBER),
                                                  PreviousMode,
                                                  &Attributes->IdealProcessor);
                if (!NT_SUCCESS(Status)) return Status;

                Attributes->HasIdealProcessor = TRUE;
                break;

            case PsAttributePreferredNode:
                if (Safe[Index].Value > KeQueryHighestNodeNumber())
                    return STATUS_INVALID_PARAMETER;
                Attributes->PreferredNode = (USHORT)Safe[Index].Value;
                Attributes->HasPreferredNode = TRUE;
                break;

            case PsAttributeMitigationOptions:
                /*
                 * The mask may be given as one word or as a longer run of
                 * them; the first two words are defined, and a caller that
                 * sets anything beyond them is asking for something this
                 * system does not have.
                 */
                if (Safe[Index].Size < sizeof(ULONG64))
                {
                    Attributes->MitigationOptions[0] =
                        (ULONGLONG)Safe[Index].Value;
                    break;
                }

                Status = PspCaptureAttributeValue(
                             Safe[Index].ValuePtr,
                             min(Safe[Index].Size, sizeof(Attributes->MitigationOptions)),
                             PreviousMode,
                             Attributes->MitigationOptions);
                if (!NT_SUCCESS(Status)) return Status;
                break;

            case PsAttributeMitigationAuditOptions:
                if (Safe[Index].Size < sizeof(ULONG64))
                {
                    Attributes->MitigationAuditOptions =
                        (ULONGLONG)Safe[Index].Value;
                    break;
                }

                Status = PspCaptureAttributeValue(
                             Safe[Index].ValuePtr,
                             sizeof(ULONGLONG),
                             PreviousMode,
                             &Attributes->MitigationAuditOptions);
                if (!NT_SUCCESS(Status)) return Status;
                break;

            case PsAttributeProtectionLevel:
                if (Safe[Index].Size != sizeof(PS_PROTECTION))
                    return STATUS_INVALID_PARAMETER;

                Attributes->Protection.Level = (UCHAR)Safe[Index].Value;
                if (Attributes->Protection.Type >= PsProtectedTypeMax ||
                    Attributes->Protection.Signer >= PsProtectedSignerMax)
                {
                    return STATUS_INVALID_PARAMETER;
                }

                Attributes->HasProtection = TRUE;
                break;

            case PsAttributeJobList:
                if (Safe[Index].Size == 0 ||
                    (Safe[Index].Size % sizeof(HANDLE)) != 0)
                {
                    return STATUS_INVALID_PARAMETER;
                }

                if (Safe[Index].Size / sizeof(HANDLE) > PSP_MAX_CREATE_JOBS)
                    return STATUS_INVALID_PARAMETER;

                Attributes->JobList = Safe[Index].ValuePtr;
                Attributes->JobCount =
                    (ULONG)(Safe[Index].Size / sizeof(HANDLE));
                break;

            case PsAttributeWin32kFilter:
                Attributes->Win32kFilter = (ULONG)Safe[Index].Value;
                break;

            case PsAttributeChildProcessPolicy:
                if (Safe[Index].Size != sizeof(ULONG))
                    return STATUS_INVALID_PARAMETER;

                Status = PspCaptureAttributeValue(Safe[Index].ValuePtr,
                                                  sizeof(ULONG),
                                                  PreviousMode,
                                                  &Attributes->ChildProcessPolicy);
                if (!NT_SUCCESS(Status)) return Status;
                break;

            case PsAttributeAllApplicationPackagesPolicy:
                if (Safe[Index].Size != sizeof(ULONG))
                    return STATUS_INVALID_PARAMETER;

                Status = PspCaptureAttributeValue(Safe[Index].ValuePtr,
                                                  sizeof(ULONG),
                                                  PreviousMode,
                                                  &Attributes->AllApplicationPackagesPolicy);
                if (!NT_SUCCESS(Status)) return Status;
                break;

            case PsAttributeDesktopAppPolicy:
                Attributes->DesktopAppPolicy = (ULONG)Safe[Index].Value;
                break;

            case PsAttributeEnableOptionalXStateFeatures:
                Attributes->OptionalXStateFeatures =
                    (ULONGLONG)Safe[Index].Value;
                break;

            case PsAttributeChpe:
                Attributes->Chpe = (BOOLEAN)(Safe[Index].Value != 0);
                break;

            case PsAttributeBnoIsolation:
                Status = PspCaptureBnoIsolation(&Safe[Index],
                                                PreviousMode,
                                                Attributes);
                if (!NT_SUCCESS(Status)) return Status;
                break;

            case PsAttributeStdHandleInfo:
                if (Safe[Index].Size != sizeof(PS_STD_HANDLE_INFO))
                    return STATUS_INVALID_PARAMETER;

                Status = PspCaptureAttributeValue(Safe[Index].ValuePtr,
                                                  sizeof(PS_STD_HANDLE_INFO),
                                                  PreviousMode,
                                                  &StandardHandles);
                if (!NT_SUCCESS(Status)) return Status;

                if (StandardHandles.Flags & PS_STD_HANDLE_PSEUDO_MASK)
                    return STATUS_NOT_SUPPORTED;
                if ((StandardHandles.Flags & PS_STD_HANDLE_STATE_MASK) == PsMaxStdHandleStates)
                    return STATUS_INVALID_PARAMETER;

                /* TODO: give the new process console handles for PsRequestDuplicate */
                Attributes->DuplicateStandardHandles =
                    (StandardHandles.Flags & PS_STD_HANDLE_STATE_MASK) == PsAlwaysDuplicate;
                break;

            case PsAttributeSafeOpenPromptOriginClaim:
                /*
                 * This one describes where a prompt about an untrusted file
                 * came from. Nothing in the kernel acts on it, and the
                 * subsystem that does reads it for itself, so it is accepted
                 * and passed over here.
                 */
                break;

            case PsAttributeSecureProcess:
            case PsAttributeUmsThread:
                /*
                 * One asks for a process inside a secure enclave and the
                 * other for user-mode scheduling. Neither exists in this
                 * system, and a caller that asked has to be told.
                 */
                return STATUS_NOT_SUPPORTED;

            default:
                return STATUS_INVALID_PARAMETER;
        }
    }

    return STATUS_SUCCESS;
}

/*
 * Works out where a new thread is to run. The mask stays empty when the caller
 * named no processors, and the thread then runs wherever its process runs.
 */
NTSTATUS
NTAPI
PspCheckThreadAttributes(
    _In_ PEPROCESS Process,
    _In_ const PSP_CREATE_ATTRIBUTES *Attributes,
    _Out_ PGROUP_AFFINITY Affinity)
{
    PROCESSOR_NUMBER Ideal = Attributes->IdealProcessor;

    PAGED_CODE();

    RtlZeroMemory(Affinity, sizeof(*Affinity));
    if (!Attributes->HasGroupAffinity && !Attributes->HasIdealProcessor) return STATUS_SUCCESS;

    if (Attributes->HasIdealProcessor)
    {
        if (KeGetProcessorIndexFromNumber(&Ideal) == INVALID_PROCESSOR_INDEX) return STATUS_INVALID_PARAMETER;

        Affinity->Group = Ideal.Group;
        Affinity->Mask = KeQueryGroupAffinity(Ideal.Group);
    }

    if (Attributes->HasGroupAffinity)
    {
        *Affinity = Attributes->GroupAffinity;
        if (Affinity->Group >= KeQueryActiveGroupCount() ||
            (Affinity->Reserved[0] | Affinity->Reserved[1] | Affinity->Reserved[2]) != 0 ||
            (Affinity->Mask & ~KeQueryGroupAffinity(Affinity->Group)) != 0)
        {
            return STATUS_INVALID_PARAMETER;
        }

        if (Attributes->HasIdealProcessor &&
            (Ideal.Group != Affinity->Group ||
             (Affinity->Mask != 0 && (Affinity->Mask & ((KAFFINITY)1 << Ideal.Number)) == 0)))
        {
            return STATUS_INVALID_PARAMETER_MIX;
        }
    }

    if ((Affinity->Mask & ~PspQueryJobGroupAffinity(Process, Affinity->Group)) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}

/*
 * Puts the new thread where the caller asked for it to run. A thread that
 * was given neither a group nor an ideal processor runs wherever its
 * process runs, which is what the scheduler would pick anyway.
 */
VOID
NTAPI
PspApplyThreadAttributes(
    _In_ PETHREAD Thread,
    _In_ const PSP_CREATE_ATTRIBUTES *Attributes)
{
    GROUP_AFFINITY Affinity;

    PAGED_CODE();

    PspAcquireJobLimits();
    if (NT_SUCCESS(PspCheckThreadAttributes(THREAD_TO_PROCESS(Thread), Attributes, &Affinity)) && Affinity.Mask != 0)
        KeSetGroupAffinityThread(&Thread->Tcb, Affinity.Group, Affinity.Mask);
    PspReleaseJobLimits();

    if (Attributes->HasIdealProcessor)
    {
        PROCESSOR_NUMBER Ideal = Attributes->IdealProcessor;
        PROCESSOR_NUMBER Previous;
        NTSTATUS Status;

        Status = KeSetIdealProcessorThreadEx(&Thread->Tcb, &Ideal, &Previous);
        ASSERT(NT_SUCCESS(Status));
        DBG_UNREFERENCED_LOCAL_VARIABLE(Status);
    }

    if (Attributes->HasPreferredNode)
    {
        /* TODO: start the thread's stack and its first pages on the node it
         * named, rather than wherever the memory manager would pick */
        NOTHING;
    }
}

/*
 * Native children in the creator's session can use the same system CSR
 * listener. A creator's private LPC endpoint must never be inherited here.
 */
static
VOID
PspInheritCsrExceptionPort(
    _Inout_ PEPROCESS Process)
{
    PEPROCESS Creator = PsGetCurrentProcess();
    PALPC_PORT Port = Creator->ExceptionPortData;
    PEPROCESS Owner = NULL;
    PACCESS_TOKEN Token;
    PTOKEN_USER User = NULL;
    PS_PROTECTION Protection;
    NTSTATUS Status;

    if (Port == NULL || MmGetSessionId(Process) != MmGetSessionId(Creator))
        return;

    AlpcpAcquirePortLock(Port);
    if (AlpcpPortType(Port) == ALPC_PORT_TYPE_CONNECTION &&
        !(Port->Flags & (ALPC_PORT_FLAG_CLOSED | ALPC_PORT_FLAG_DISCONNECTED)) &&
        Port->OwnerProcess != NULL && ObReferenceObjectSafe(Port->OwnerProcess))
    {
        Owner = Port->OwnerProcess;
    }
    AlpcpReleasePortLock(Port);

    if (Owner == NULL)
        return;

    Protection = Owner->Protection;
    if (Protection.Type == PsProtectedTypeProtectedLight &&
        Protection.Signer == PsProtectedSignerWinTcb &&
        MmGetSessionId(Owner) == MmGetSessionId(Creator))
    {
        Token = PsReferencePrimaryToken(Owner);
        Status = SeQueryInformationToken(Token, TokenUser, (PVOID *)&User);
        PsDereferencePrimaryToken(Token);
        if (NT_SUCCESS(Status))
        {
            if (RtlEqualSid(User->User.Sid, SeLocalSystemSid))
            {
                ObReferenceObject(Port);
                if (InterlockedCompareExchangePointer(&Process->ExceptionPortData,
                                                      Port, NULL) != NULL)
                    ObDereferenceObject(Port);
            }

            ExFreePool(User);
        }
    }

    ObDereferenceObject(Owner);
}

static
NTSTATUS
PspMoveToTokenSession(
    _In_ PEPROCESS Process,
    _In_ HANDLE TokenHandle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PACCESS_TOKEN Token;
    KAPC_STATE ApcState;
    ULONG SessionId;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(TokenHandle,
                                       TOKEN_ASSIGN_PRIMARY,
                                       SeTokenObjectType,
                                       PreviousMode,
                                       (PVOID*)&Token,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Status = SeQuerySessionIdToken(Token, &SessionId);
    ObDereferenceObject(Token);
    if (!NT_SUCCESS(Status) || SessionId == MmGetSessionId(Process)) return Status;

    Status = MmMoveProcessToSession(Process, SessionId);
    if (!NT_SUCCESS(Status)) return Status;
    ASSERT(MmGetSessionId(Process) == SessionId);

    KeStackAttachProcess(&Process->Pcb, &ApcState);
    _SEH2_TRY
    {
        if (Process->Peb != NULL) Process->Peb->SessionId = SessionId;
        if (Process->WoW64Process != NULL && Process->WoW64Process->Peb != NULL)
            ((PEB32 *)Process->WoW64Process->Peb)->SessionId = SessionId;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    KeUnstackDetachProcess(&ApcState);

    return Status;
}

static
NTSTATUS
PspSetTokenBnoIsolation(
    _In_ PEPROCESS Process,
    _In_ PPSP_CREATE_ATTRIBUTES Attributes,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    WCHAR Buffer[PSP_BNO_PREFIX_CHARS];
    UNICODE_STRING Prefix;
    PTOKEN Token;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Attributes->BnoPrefix.Length < sizeof(Buffer));

    Status = PspCaptureAttributeValue(Attributes->BnoPrefix.Buffer, Attributes->BnoPrefix.Length, PreviousMode, Buffer);
    if (!NT_SUCCESS(Status)) return Status;

    Prefix.Buffer = Buffer;
    Prefix.Length = Attributes->BnoPrefix.Length;
    Prefix.MaximumLength = sizeof(Buffer);

    Token = PsReferencePrimaryToken(Process);
    if (Token == NULL) return STATUS_NO_TOKEN;

    Status = SepSetTokenBnoIsolation(Token, &Prefix, Attributes->BnoHandleCount, Attributes->BnoHandles, PreviousMode);
    PsDereferencePrimaryToken(Token);
    return Status;
}

static
NTSTATUS
PspCheckChildProcessPolicy(
    _In_ const PSP_CREATE_ATTRIBUTES *Attributes,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PEPROCESS Parent;
    PACCESS_TOKEN Token;
    NTSTATUS Status;
    ULONG Flags;

    PAGED_CODE();

    if (Attributes->Token != NULL)
    {
        Status = ObReferenceObjectByHandle(Attributes->Token,
                                           TOKEN_ASSIGN_PRIMARY,
                                           SeTokenObjectType,
                                           PreviousMode,
                                           (PVOID *)&Token,
                                           NULL);
        if (!NT_SUCCESS(Status)) return Status;

        Flags = SepQueryTokenFlags(Token);
        ObDereferenceObject(Token);
    }
    else
    {
        Status = ObReferenceObjectByHandle(Attributes->ParentProcess != NULL ? Attributes->ParentProcess
                                                                             : NtCurrentProcess(),
                                           PROCESS_CREATE_PROCESS,
                                           PsProcessType,
                                           PreviousMode,
                                           (PVOID *)&Parent,
                                           NULL);
        if (!NT_SUCCESS(Status)) return Status;

        Token = PsReferencePrimaryToken(Parent);
        Flags = SepQueryTokenFlags(Token);
        PsDereferencePrimaryToken(Token);
        ObDereferenceObject(Parent);
    }

    return (Flags & TOKEN_NO_CHILD_PROCESS) ? STATUS_CHILD_PROCESS_BLOCKED : STATUS_SUCCESS;
}

/*
 * Puts the new process under everything the caller asked for before any of
 * its code runs. Order matters: the mitigations and the protection have to
 * be in force before the first thread exists, and the jobs have to hold the
 * process before it can make a child that would escape them.
 */
static
NTSTATUS
PspApplyCreateAttributes(
    _In_ PEPROCESS Process,
    _In_ PPSP_CREATE_ATTRIBUTES Attributes,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    HANDLE Jobs[PSP_MAX_CREATE_JOBS];
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    if (Attributes->MachineType != 0)
        Process->Machine = Attributes->MachineType;

    if (Attributes->Win32kFilter != 0)
        Process->Win32KFilterSet = Attributes->Win32kFilter;

    if (Attributes->ComponentFilter != 0)
        InterlockedOr((volatile LONG *)&Process->DisabledComponentFlags, (LONG)Attributes->ComponentFilter);

    if (Attributes->MitigationOptions[0] != 0 || Attributes->MitigationOptions[1] != 0)
        PspApplyCreationMitigations(Process, Attributes->MitigationOptions);

    if (Attributes->HasBnoIsolation)
    {
        Status = PspSetTokenBnoIsolation(Process, Attributes, PreviousMode);
        if (!NT_SUCCESS(Status)) return Status;
    }

    if (Attributes->MitigationAuditOptions != 0)
    {
        /* TODO: the audit half of each mitigation, which records what a
         * mitigation would have stopped without stopping it */
        NOTHING;
    }

    if (Attributes->HasProtection)
    {
        ASSERT(Attributes->Protection.Level != 0);
        if (Attributes->Protection.Type == PsProtectedTypeProtectedLight)
            PspStoreMitigationPolicy(Process, PSP_SIGNATURE_POLICY, 0x1);
        Process->Protection = Attributes->Protection;
    }

    if (Attributes->OptionalXStateFeatures != 0)
    {
        /* TODO: let the process use the extra processor state it asked for */
        NOTHING;
    }

    /*
     * A caller may ask for a run of the new process's address space to be
     * kept free of anything the loader might put there, which is how a
     * process that needs a fixed region gets one.
     */
    if (Attributes->MemoryReserve != 0)
    {
        SIZE_T Size = Attributes->MemoryReserve;
        PVOID Base = NULL;
        HANDLE Handle;

        Status = ObOpenObjectByPointer(Process,
                                       OBJ_KERNEL_HANDLE,
                                       NULL,
                                       PROCESS_VM_OPERATION,
                                       PsProcessType,
                                       KernelMode,
                                       &Handle);
        if (!NT_SUCCESS(Status)) return Status;

        Status = ZwAllocateVirtualMemory(Handle,
                                         &Base,
                                         0,
                                         &Size,
                                         MEM_RESERVE,
                                         PAGE_READWRITE);
        ZwClose(Handle);

        if (!NT_SUCCESS(Status)) return Status;
    }

    if (Attributes->Chpe)
    {
        /* TODO: map the hybrid native image for a process that asked for it */
        NOTHING;
    }

    if (Attributes->ChildProcessPolicy & PSP_CHILD_PROCESS_RESTRICTED)
    {
        PspLockMitigationPolicy();
        PspStoreMitigationPolicy(Process,
                                 PSP_CHILD_PROCESS_POLICY,
                                 (Attributes->ChildProcessPolicy & PSP_CHILD_PROCESS_RESTRICTED_UNLESS_SECURE) ? 0x5 : 0x1);
        PspUnlockMitigationPolicy();
    }

    if (Attributes->AllApplicationPackagesPolicy & PSP_ALL_APPLICATION_PACKAGES_OPT_OUT)
    {
        PACCESS_TOKEN Token = PsReferencePrimaryToken(Process);

        Status = SepMarkLessPrivilegedAppContainer(Token);
        PsDereferencePrimaryToken(Token);
        if (!NT_SUCCESS(Status)) return Status;
    }

    if (Attributes->DesktopAppPolicy != 0)
    {
        /* TODO: nothing in the kernel reads the desktop app policy yet */
        NOTHING;
    }

    if (Attributes->JobCount == 0) return STATUS_SUCCESS;
    ASSERT(Attributes->JobCount <= RTL_NUMBER_OF(Jobs));

    /*
     * The jobs are read out of the caller's memory once, because a caller
     * that could change the list while it was being walked could put the
     * process into a job the check was not made against.
     */
    if (PreviousMode == KernelMode)
    {
        RtlCopyMemory(Jobs,
                      Attributes->JobList,
                      Attributes->JobCount * sizeof(HANDLE));
    }
    else
    {
        _SEH2_TRY
        {
            ProbeForRead(Attributes->JobList,
                         Attributes->JobCount * sizeof(HANDLE),
                         sizeof(HANDLE));
            RtlCopyMemory(Jobs,
                          Attributes->JobList,
                          Attributes->JobCount * sizeof(HANDLE));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    /* The jobs are joined in order, each one nested inside the one before */
    for (Index = 0; Index < Attributes->JobCount; Index++)
    {
        PEJOB Job;

        Status = ObReferenceObjectByHandle(Jobs[Index],
                                           JOB_OBJECT_ASSIGN_PROCESS,
                                           PsJobType,
                                           PreviousMode,
                                           (PVOID*)&Job,
                                           NULL);
        if (!NT_SUCCESS(Status)) return Status;

        Status = PspAssignProcessToJob(Process, Job);
        ObDereferenceObject(Job);

        if (!NT_SUCCESS(Status)) return Status;
    }

    return STATUS_SUCCESS;
}

/*
 * The image's file and section were opened by the kernel for itself; the
 * caller gets them back as handles of its own, in its own table unless it
 * runs in kernel mode.
 */
static
NTSTATUS
PspHandOutImageHandles(
    _In_ PVOID Section,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Inout_ PHANDLE FileHandle,
    _Out_ PHANDLE SectionHandle)
{
    ULONG HandleAttributes = (PreviousMode == KernelMode) ? OBJ_KERNEL_HANDLE : 0;
    OBJECT_HANDLE_INFORMATION HandleInformation;
    PFILE_OBJECT FileObject;
    HANDLE File;
    NTSTATUS Status;

    PAGED_CODE();

    *SectionHandle = NULL;

    Status = ObReferenceObjectByHandle(*FileHandle,
                                       0,
                                       IoFileObjectType,
                                       KernelMode,
                                       (PVOID*)&FileObject,
                                       &HandleInformation);
    if (NT_SUCCESS(Status))
    {
        Status = ObOpenObjectByPointer(FileObject,
                                       HandleAttributes,
                                       NULL,
                                       HandleInformation.GrantedAccess,
                                       IoFileObjectType,
                                       KernelMode,
                                       &File);
        ObDereferenceObject(FileObject);
    }

    ZwClose(*FileHandle);
    *FileHandle = NULL;

    if (!NT_SUCCESS(Status)) return Status;

    Status = ObOpenObjectByPointer(Section,
                                   HandleAttributes,
                                   NULL,
                                   SECTION_ALL_ACCESS,
                                   MmSectionObjectType,
                                   KernelMode,
                                   SectionHandle);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(File, KernelMode);
        return Status;
    }

    *FileHandle = File;
    return STATUS_SUCCESS;
}

/*
 * Opens the image and makes a section of it. Which step failed is reported
 * back in the creation state, because a caller tells a missing file from a
 * file that is not an image by that and nothing else.
 */
static
NTSTATUS
PspOpenImageSection(
    _In_ PUNICODE_STRING ImageName,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ ACCESS_MASK AdditionalFileAccess,
    _Out_ PHANDLE FileHandle,
    _Outptr_ PVOID *Section,
    _Out_ PS_CREATE_STATE *FailState)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE SectionHandle;
    HANDLE Handle;
    ULONG Options;
    NTSTATUS Status;

    PAGED_CODE();

    *FileHandle = NULL;
    *Section = NULL;
    *FailState = PsCreateInitialState;

    Options = IO_NO_PARAMETER_CHECKING;
    if (PreviousMode != KernelMode) Options |= IO_FORCE_ACCESS_CHECK;

    InitializeObjectAttributes(&ObjectAttributes,
                               ImageName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = IoCreateFile(&Handle,
                          SYNCHRONIZE | FILE_EXECUTE | AdditionalFileAccess,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_DELETE,
                          FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE,
                          NULL,
                          0,
                          CreateFileTypeNone,
                          NULL,
                          Options);
    if (Status == STATUS_ACCESS_DENIED && AdditionalFileAccess != 0)
    {
        /* The additional access is a request, not a condition of starting the image */
        Status = IoCreateFile(&Handle,
                              SYNCHRONIZE | FILE_EXECUTE,
                              &ObjectAttributes,
                              &IoStatusBlock,
                              NULL,
                              0,
                              FILE_SHARE_READ | FILE_SHARE_DELETE,
                              FILE_OPEN,
                              FILE_NON_DIRECTORY_FILE,
                              NULL,
                              0,
                              CreateFileTypeNone,
                              NULL,
                              Options);
    }
    if (!NT_SUCCESS(Status))
    {
        *FailState = PsCreateFailOnFileOpen;
        return Status;
    }

    /* The file handle is the kernel's own, so the section is made from kernel mode */
    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);

    Status = ZwCreateSection(&SectionHandle,
                             SECTION_ALL_ACCESS,
                             &ObjectAttributes,
                             NULL,
                             PAGE_EXECUTE,
                             SEC_IMAGE,
                             Handle);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(SectionHandle,
                                           SECTION_ALL_ACCESS,
                                           MmSectionObjectType,
                                           KernelMode,
                                           Section,
                                           NULL);
        ZwClose(SectionHandle);
    }

    if (!NT_SUCCESS(Status))
    {
        /*
         * A file that is there but is not an image of this machine is told
         * apart from one that could not be read at all, because the caller
         * acts differently on each.
         */
        *FailState = (Status == STATUS_INVALID_IMAGE_FORMAT ||
                      Status == STATUS_INVALID_IMAGE_NOT_MZ ||
                      Status == STATUS_INVALID_IMAGE_PROTECT)
                         ? PsCreateFailExeFormat
                         : PsCreateFailOnSectionCreate;

        ZwClose(Handle);
        return Status;
    }

    *FileHandle = Handle;
    return STATUS_SUCCESS;
}

/*
 * Turns one string of a normalized block into an offset from the block, which
 * is what a block placed somewhere else has to carry. A string that does not
 * lie inside the block cannot be carried, so the block is refused.
 */
static
BOOLEAN
PspDenormalizeParameterString(
    _Inout_ PUNICODE_STRING String,
    _In_ ULONG_PTR Block,
    _In_ SIZE_T Length)
{
    ULONG_PTR Offset;

    if (String->Buffer == NULL) return TRUE;

    Offset = (ULONG_PTR)String->Buffer - Block;
    if ((ULONG_PTR)String->Buffer < Block ||
        Offset > Length ||
        String->MaximumLength > Length - Offset ||
        String->Length > String->MaximumLength)
    {
        return FALSE;
    }

    String->Buffer = (PWSTR)Offset;
    return TRUE;
}

static
VOID
PspNormalizeParameterString(
    _Inout_ PUNICODE_STRING String,
    _In_ ULONG_PTR Block)
{
    if (String->Buffer != NULL)
        String->Buffer = (PWSTR)(Block + (ULONG_PTR)String->Buffer);
}

#ifdef _WIN64
typedef struct _CURDIR32
{
    UNICODE_STRING32 DosPath;
    ULONG Handle;
} CURDIR32;

typedef struct _RTL_DRIVE_LETTER_CURDIR32
{
    USHORT Flags;
    USHORT Length;
    ULONG TimeStamp;
    STRING32 DosPath;
} RTL_DRIVE_LETTER_CURDIR32;

typedef struct _RTL_USER_PROCESS_PARAMETERS32
{
    ULONG MaximumLength;
    ULONG Length;
    ULONG Flags;
    ULONG DebugFlags;
    ULONG ConsoleHandle;
    ULONG ConsoleFlags;
    ULONG StandardInput;
    ULONG StandardOutput;
    ULONG StandardError;
    CURDIR32 CurrentDirectory;
    UNICODE_STRING32 DllPath;
    UNICODE_STRING32 ImagePathName;
    UNICODE_STRING32 CommandLine;
    ULONG Environment;
    ULONG StartingX;
    ULONG StartingY;
    ULONG CountX;
    ULONG CountY;
    ULONG CountCharsX;
    ULONG CountCharsY;
    ULONG FillAttribute;
    ULONG WindowFlags;
    ULONG ShowWindowFlags;
    UNICODE_STRING32 WindowTitle;
    UNICODE_STRING32 DesktopInfo;
    UNICODE_STRING32 ShellInfo;
    UNICODE_STRING32 RuntimeData;
    RTL_DRIVE_LETTER_CURDIR32 CurrentDirectories[RTL_MAX_DRIVE_LETTERS];
    ULONG EnvironmentSize;
    ULONG EnvironmentVersion;
    ULONG PackageDependencyData;
    ULONG ProcessGroupId;
    ULONG LoaderThreads;
} RTL_USER_PROCESS_PARAMETERS32;

C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS32, CurrentDirectory) == 0x24);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS32, CommandLine) == 0x40);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS32, Environment) == 0x48);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS32, WindowTitle) == 0x70);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS32, CurrentDirectories) == 0x90);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS32, EnvironmentSize) == 0x290);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS32, LoaderThreads) == 0x2A0);

static
ULONG
PspProcessParameters32Size(
    _In_ PRTL_USER_PROCESS_PARAMETERS Captured)
{
    PUNICODE_STRING Strings[] =
    {
        &Captured->CurrentDirectory.DosPath,
        &Captured->DllPath,
        &Captured->ImagePathName,
        &Captured->CommandLine,
        &Captured->WindowTitle,
        &Captured->DesktopInfo,
        &Captured->ShellInfo,
        &Captured->RuntimeData,
    };
    ULONG Size = sizeof(RTL_USER_PROCESS_PARAMETERS32);
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Strings); Index++)
    {
        if (Strings[Index]->Buffer == NULL) continue;
        Size += ALIGN_UP_BY(Strings[Index]->MaximumLength, sizeof(ULONG));
    }

    return Size;
}

static
BOOLEAN
PspCopyParameterString32(
    _Out_ PUNICODE_STRING32 Target,
    _In_ PUNICODE_STRING Source,
    _In_ PRTL_USER_PROCESS_PARAMETERS Captured,
    _In_ SIZE_T Length,
    _Inout_ PUCHAR Block32,
    _In_ ULONG Size32,
    _In_ ULONG Base32,
    _Inout_ PULONG Offset32)
{
    ULONG_PTR Offset = (ULONG_PTR)Source->Buffer;

    RtlZeroMemory(Target, sizeof(*Target));
    if (Source->Buffer == NULL) return TRUE;

    if (Offset > Length ||
        Source->MaximumLength > Length - Offset ||
        Source->Length > Source->MaximumLength ||
        *Offset32 > Size32 ||
        ALIGN_UP_BY(Source->MaximumLength, sizeof(ULONG)) > Size32 - *Offset32)
    {
        return FALSE;
    }

    RtlCopyMemory(Block32 + *Offset32, (PUCHAR)Captured + Offset, Source->MaximumLength);
    Target->Length = Source->Length;
    Target->MaximumLength = Source->MaximumLength;
    Target->Buffer = Base32 + *Offset32;
    *Offset32 += ALIGN_UP_BY(Source->MaximumLength, sizeof(ULONG));
    return TRUE;
}

static
NTSTATUS
PspBuildProcessParameters32(
    _In_ PRTL_USER_PROCESS_PARAMETERS Captured,
    _In_ SIZE_T Length,
    _Out_writes_bytes_(Size32) PUCHAR Block32,
    _In_ ULONG Size32,
    _In_ ULONG Base32,
    _In_ ULONG Environment32)
{
    RTL_USER_PROCESS_PARAMETERS32 *Parameters32 = (RTL_USER_PROCESS_PARAMETERS32 *)Block32;
    ULONG Offset32 = sizeof(RTL_USER_PROCESS_PARAMETERS32);

    RtlZeroMemory(Block32, Size32);

    Parameters32->Flags = Captured->Flags | RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    Parameters32->DebugFlags = Captured->DebugFlags;
    Parameters32->ConsoleHandle = HandleToUlong(Captured->ConsoleHandle);
    Parameters32->ConsoleFlags = Captured->ConsoleFlags;
    Parameters32->StandardInput = HandleToUlong(Captured->StandardInput);
    Parameters32->StandardOutput = HandleToUlong(Captured->StandardOutput);
    Parameters32->StandardError = HandleToUlong(Captured->StandardError);
    Parameters32->CurrentDirectory.Handle = HandleToUlong(Captured->CurrentDirectory.Handle);
    Parameters32->Environment = Environment32;
    Parameters32->StartingX = Captured->StartingX;
    Parameters32->StartingY = Captured->StartingY;
    Parameters32->CountX = Captured->CountX;
    Parameters32->CountY = Captured->CountY;
    Parameters32->CountCharsX = Captured->CountCharsX;
    Parameters32->CountCharsY = Captured->CountCharsY;
    Parameters32->FillAttribute = Captured->FillAttribute;
    Parameters32->WindowFlags = Captured->WindowFlags;
    Parameters32->ShowWindowFlags = Captured->ShowWindowFlags;
    Parameters32->EnvironmentSize = (ULONG)Captured->EnvironmentSize;
    Parameters32->EnvironmentVersion = (ULONG)Captured->EnvironmentVersion;
    Parameters32->ProcessGroupId = Captured->ProcessGroupId;
    Parameters32->LoaderThreads = Captured->LoaderThreads;

    if (!PspCopyParameterString32(&Parameters32->CurrentDirectory.DosPath, &Captured->CurrentDirectory.DosPath,
                                  Captured, Length, Block32, Size32, Base32, &Offset32) ||
        !PspCopyParameterString32(&Parameters32->DllPath, &Captured->DllPath,
                                  Captured, Length, Block32, Size32, Base32, &Offset32) ||
        !PspCopyParameterString32(&Parameters32->ImagePathName, &Captured->ImagePathName,
                                  Captured, Length, Block32, Size32, Base32, &Offset32) ||
        !PspCopyParameterString32(&Parameters32->CommandLine, &Captured->CommandLine,
                                  Captured, Length, Block32, Size32, Base32, &Offset32) ||
        !PspCopyParameterString32(&Parameters32->WindowTitle, &Captured->WindowTitle,
                                  Captured, Length, Block32, Size32, Base32, &Offset32) ||
        !PspCopyParameterString32(&Parameters32->DesktopInfo, &Captured->DesktopInfo,
                                  Captured, Length, Block32, Size32, Base32, &Offset32) ||
        !PspCopyParameterString32(&Parameters32->ShellInfo, &Captured->ShellInfo,
                                  Captured, Length, Block32, Size32, Base32, &Offset32) ||
        !PspCopyParameterString32(&Parameters32->RuntimeData, &Captured->RuntimeData,
                                  Captured, Length, Block32, Size32, Base32, &Offset32))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Parameters32->MaximumLength = Size32;
    Parameters32->Length = Offset32;
    return STATUS_SUCCESS;
}
#endif

#ifdef _WIN64
#define PSP_WOW64_X86_CODE_SELECTOR 0x23
#define PSP_WOW64_X86_DATA_SELECTOR 0x2B
#define PSP_WOW64_X86_TEB_SELECTOR  0x53
#define PSP_WOW64_X86_MXCSR         0x1F80

NTSTATUS
NTAPI
PspCreateWow64CpuArea(
    _In_ HANDLE ProcessHandle,
    _Inout_ PINITIAL_TEB InitialTeb,
    _In_ ULONG Eip,
    _In_ ULONG Eax,
    _In_ ULONG Ebx,
    _In_ ULONG Esp)
{
    WOW64_CPU_INIT CpuInit;
    PXSAVE_FORMAT FxSave = (PXSAVE_FORMAT)CpuInit.Context.ExtendedRegisters;
    ULONG_PTR Area;
    NTSTATUS Status;

    Area = ALIGN_DOWN_BY((ULONG_PTR)InitialTeb->StackBase - sizeof(CpuInit), 16);

    RtlZeroMemory(&CpuInit, sizeof(CpuInit));
    CpuInit.Cpu.Machine = IMAGE_FILE_MACHINE_I386;
    CpuInit.Context.ContextFlags = WOW64_CONTEXT_ALL;
    CpuInit.Context.FloatSave.ControlWord = 0x27F;
    CpuInit.Context.FloatSave.TagWord = 0xFFFF;
    FxSave->ControlWord = 0x27F;
    FxSave->MxCsr = PSP_WOW64_X86_MXCSR;
    CpuInit.Context.Eip = Eip;
    CpuInit.Context.Eax = Eax;
    CpuInit.Context.Ebx = Ebx;
    CpuInit.Context.Esp = Esp;
    CpuInit.Context.EFlags = 0x202;
    CpuInit.Context.SegCs = PSP_WOW64_X86_CODE_SELECTOR;
    CpuInit.Context.SegDs = PSP_WOW64_X86_DATA_SELECTOR;
    CpuInit.Context.SegEs = PSP_WOW64_X86_DATA_SELECTOR;
    CpuInit.Context.SegGs = PSP_WOW64_X86_DATA_SELECTOR;
    CpuInit.Context.SegSs = PSP_WOW64_X86_DATA_SELECTOR;
    CpuInit.Context.SegFs = PSP_WOW64_X86_TEB_SELECTOR;

    Status = ZwWriteVirtualMemory(ProcessHandle, (PVOID)Area, &CpuInit, sizeof(CpuInit), NULL);
    if (NT_SUCCESS(Status)) InitialTeb->StackBase = (PVOID)Area;

    return Status;
}
#endif

static
NTSTATUS
PspDuplicateStandardHandle(
    _In_ PEPROCESS Process,
    _Inout_ PHANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    HANDLE Duplicate = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (*Handle == NULL) return STATUS_SUCCESS;
    if ((LONG_PTR)*Handle < 0) return STATUS_INVALID_HANDLE;

    Status = ObDuplicateObject(PsGetCurrentProcess(),
                               *Handle,
                               Process,
                               &Duplicate,
                               0,
                               0,
                               DUPLICATE_SAME_ACCESS | DUPLICATE_SAME_ATTRIBUTES,
                               PreviousMode);
    if (!NT_SUCCESS(Status)) return Status;

    ASSERT(Duplicate != NULL);
    *Handle = Duplicate;
    return STATUS_SUCCESS;
}

/*
 * Writes the process parameters into the new process, so that the loader
 * finds its command line and environment where the block says they are. The
 * block is taken from the caller first, because once the new process is
 * attached the caller's memory is out of reach; it is written normalized at
 * its address in the new process. The caller frees the copy it gets back, of
 * which only the command line can be read.
 */
static
NTSTATUS
PspWriteProcessParameters(
    _In_ PEPROCESS Process,
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters,
    _In_ BOOLEAN DuplicateStandardHandles,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PVOID *Remote,
    _Out_ PULONG Remote32,
    _Outptr_result_maybenull_ PRTL_USER_PROCESS_PARAMETERS *KernelCopy)
{
    PRTL_USER_PROCESS_PARAMETERS Captured = NULL;
    PWCHAR Environment = NULL;
    SIZE_T EnvironmentSize = 0;
    PVOID EnvironmentBase = NULL;
    KAPC_STATE ApcState;
    SIZE_T AllocationSize;
    SIZE_T Length = 0;
    SIZE_T Allocated = 0;
    PVOID Base = NULL;
    ULONG_PTR ZeroBits = 0;
    PUCHAR Block32 = NULL;
    PVOID Base32 = NULL;
    SIZE_T Size32 = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    DBG_UNREFERENCED_LOCAL_VARIABLE(Size32);

    *Remote = NULL;
    *Remote32 = 0;
    *KernelCopy = NULL;

    if (Parameters == NULL) return STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(Parameters, sizeof(RTL_USER_PROCESS_PARAMETERS), sizeof(ULONG));

        Length = Parameters->Length;
        if (Length < sizeof(RTL_USER_PROCESS_PARAMETERS))
            _SEH2_YIELD(return STATUS_INVALID_PARAMETER);

        if (PreviousMode != KernelMode)
            ProbeForRead(Parameters, Length, sizeof(ULONG));

        Captured = ExAllocatePoolWithTag(PagedPool, Length, TAG_PS_PROCESS_PARAMETERS);
        if (Captured == NULL)
            _SEH2_YIELD(return STATUS_INSUFFICIENT_RESOURCES);

        RtlCopyMemory(Captured, Parameters, Length);

        if (Captured->Environment != NULL)
        {
            PWCHAR Cursor = Captured->Environment;

            if (PreviousMode != KernelMode)
                ProbeForRead(Cursor, sizeof(WCHAR), sizeof(WCHAR));

            /* The block ends at the empty string after the last variable */
            while (*Cursor != UNICODE_NULL)
            {
                Cursor += wcslen(Cursor) + 1;
            }

            EnvironmentSize = ((PUCHAR)(Cursor + 1)) - (PUCHAR)Captured->Environment;

            if (PreviousMode != KernelMode)
                ProbeForRead(Captured->Environment, EnvironmentSize, sizeof(WCHAR));

            Environment = ExAllocatePoolWithTag(PagedPool,
                                                EnvironmentSize,
                                                TAG_PS_PROCESS_PARAMETERS);
            if (Environment == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
            else
            {
                RtlCopyMemory(Environment, Captured->Environment, EnvironmentSize);
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status) && (Captured->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED))
    {
        ULONG_PTR Block = (ULONG_PTR)Parameters;

        if (!PspDenormalizeParameterString(&Captured->CurrentDirectory.DosPath, Block, Length) ||
            !PspDenormalizeParameterString(&Captured->DllPath, Block, Length) ||
            !PspDenormalizeParameterString(&Captured->ImagePathName, Block, Length) ||
            !PspDenormalizeParameterString(&Captured->CommandLine, Block, Length) ||
            !PspDenormalizeParameterString(&Captured->WindowTitle, Block, Length) ||
            !PspDenormalizeParameterString(&Captured->DesktopInfo, Block, Length) ||
            !PspDenormalizeParameterString(&Captured->ShellInfo, Block, Length) ||
            !PspDenormalizeParameterString(&Captured->RuntimeData, Block, Length))
        {
            Status = STATUS_INVALID_PARAMETER;
        }

        Captured->Flags &= ~RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    }

    if (DuplicateStandardHandles)
    {
        if (NT_SUCCESS(Status))
            Status = PspDuplicateStandardHandle(Process, &Captured->StandardInput, PreviousMode);
        if (NT_SUCCESS(Status))
            Status = PspDuplicateStandardHandle(Process, &Captured->StandardOutput, PreviousMode);
        if (NT_SUCCESS(Status))
            Status = PspDuplicateStandardHandle(Process, &Captured->StandardError, PreviousMode);
    }

#ifdef _WIN64
    if (NT_SUCCESS(Status) && Process->WoW64Process != NULL)
    {
        ZeroBits = MAXLONG;
        Size32 = PspProcessParameters32Size(Captured);
        Block32 = ExAllocatePoolWithTag(PagedPool, Size32, TAG_PS_PROCESS_PARAMETERS);
        if (Block32 == NULL) Status = STATUS_INSUFFICIENT_RESOURCES;
    }
#endif

    if (NT_SUCCESS(Status))
    {
        KeStackAttachProcess(&Process->Pcb, &ApcState);

        if (Environment != NULL)
        {
            AllocationSize = EnvironmentSize;
            Status = ZwAllocateVirtualMemory(NtCurrentProcess(),
                                             &EnvironmentBase,
                                             ZeroBits,
                                             &AllocationSize,
                                             MEM_COMMIT | MEM_RESERVE,
                                             PAGE_READWRITE);
        }

        if (NT_SUCCESS(Status))
        {
            AllocationSize = Length;
            Status = ZwAllocateVirtualMemory(NtCurrentProcess(),
                                             &Base,
                                             0,
                                             &AllocationSize,
                                             MEM_COMMIT | MEM_RESERVE,
                                             PAGE_READWRITE);
            Allocated = AllocationSize;
        }

#ifdef _WIN64
        if (NT_SUCCESS(Status) && Block32 != NULL)
        {
            AllocationSize = Size32;
            Status = ZwAllocateVirtualMemory(NtCurrentProcess(),
                                             &Base32,
                                             ZeroBits,
                                             &AllocationSize,
                                             MEM_COMMIT | MEM_RESERVE,
                                             PAGE_READWRITE);
        }
#endif

        if (NT_SUCCESS(Status))
        {
            Captured->MaximumLength = (ULONG)Allocated;
            Captured->Environment = EnvironmentBase;
            Captured->EnvironmentSize = EnvironmentSize;

#ifdef _WIN64
            if (Block32 != NULL)
            {
                Status = PspBuildProcessParameters32(Captured,
                                                     Length,
                                                     Block32,
                                                     (ULONG)Size32,
                                                     PtrToUlong(Base32),
                                                     PtrToUlong(EnvironmentBase));
            }
#endif
        }

        if (NT_SUCCESS(Status))
        {
            PspNormalizeParameterString(&Captured->CurrentDirectory.DosPath, (ULONG_PTR)Base);
            PspNormalizeParameterString(&Captured->DllPath, (ULONG_PTR)Base);
            PspNormalizeParameterString(&Captured->ImagePathName, (ULONG_PTR)Base);
            PspNormalizeParameterString(&Captured->CommandLine, (ULONG_PTR)Base);
            PspNormalizeParameterString(&Captured->WindowTitle, (ULONG_PTR)Base);
            PspNormalizeParameterString(&Captured->DesktopInfo, (ULONG_PTR)Base);
            PspNormalizeParameterString(&Captured->ShellInfo, (ULONG_PTR)Base);
            PspNormalizeParameterString(&Captured->RuntimeData, (ULONG_PTR)Base);
            Captured->Flags |= RTL_USER_PROCESS_PARAMETERS_NORMALIZED;

            _SEH2_TRY
            {
                if (Environment != NULL)
                    RtlCopyMemory(EnvironmentBase, Environment, EnvironmentSize);

                RtlCopyMemory(Base, Captured, Length);

                if (Process->Peb != NULL)
                    Process->Peb->ProcessParameters = Base;

#ifdef _WIN64
                if (Block32 != NULL)
                {
                    RtlCopyMemory(Base32, Block32, Size32);
                    PsGetProcessPeb32(Process)->ProcessParameters = PtrToUlong(Base32);
                }
#endif
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }

        KeUnstackDetachProcess(&ApcState);
    }

    if (Environment != NULL) ExFreePoolWithTag(Environment, TAG_PS_PROCESS_PARAMETERS);
    if (Block32 != NULL) ExFreePoolWithTag(Block32, TAG_PS_PROCESS_PARAMETERS);

    if (!NT_SUCCESS(Status))
    {
        if (Captured != NULL) ExFreePoolWithTag(Captured, TAG_PS_PROCESS_PARAMETERS);
        return Status;
    }

    *Remote = Base;
    *Remote32 = PtrToUlong(Base32);

    /* The strings of the copy name the new process's block; the command line is pointed back into the copy */
    if (PspDenormalizeParameterString(&Captured->CommandLine, (ULONG_PTR)Base, Length))
        PspNormalizeParameterString(&Captured->CommandLine, (ULONG_PTR)Captured);
    else
        RtlZeroMemory(&Captured->CommandLine, sizeof(Captured->CommandLine));
    *KernelCopy = Captured;

    return Status;
}

static
VOID
PspFreeImageName(
    _In_opt_ PWCHAR NameBuffer)
{
    if (NameBuffer != NULL) ExFreePoolWithTag(NameBuffer, TAG_PS_IMAGE_NAME);
}

/* SYSTEM CALLS ***************************************************************/

/*
 * Makes a process and the thread that will run it, from the image the
 * attribute list names. The creation record the caller passes is both the
 * input and the answer: it says what sort of creation this is going in, and
 * on the way out it says how far the creation got and what it produced.
 */
NTSTATUS
NTAPI
NtCreateUserProcess(
    _Out_ PHANDLE ProcessHandle,
    _Out_ PHANDLE ThreadHandle,
    _In_ ACCESS_MASK ProcessDesiredAccess,
    _In_ ACCESS_MASK ThreadDesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ProcessObjectAttributes,
    _In_opt_ POBJECT_ATTRIBUTES ThreadObjectAttributes,
    _In_ ULONG ProcessFlags,
    _In_ ULONG ThreadFlags,
    _In_opt_ PRTL_USER_PROCESS_PARAMETERS ProcessParameters,
    _Inout_ PPS_CREATE_INFO CreateInfo,
    _Inout_opt_ PPS_ATTRIBUTE_LIST AttributeList)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PSP_CREATE_ATTRIBUTES Attributes;
    PS_CREATE_INFO Info;
    PS_CREATE_STATE FailState;
    INITIAL_TEB InitialTeb;
    INITIAL_TEB Wow64InitialTeb;
    PINITIAL_TEB Wow64Teb = NULL;
    CONTEXT Context;
    PSP_CREATOR_ACCESS Access;
    HANDLE TargetHandle = NULL;
    HANDLE NewProcess = NULL;
    HANDLE NewThread = NULL;
    HANDLE FileHandle = NULL;
    HANDLE SectionHandle = NULL;
    PVOID Section = NULL;
    PFILE_OBJECT ImageFile;
    PVOID RemoteParameters = NULL;
    PHANDLE CapturedHandleList = NULL;
    ULONG RemoteParameters32 = 0;
    PEPROCESS Process = NULL;
    SECTION_IMAGE_INFORMATION ImageInformation;
    UNICODE_STRING ImageName;
    PWCHAR NameBuffer = NULL;
    PRTL_USER_PROCESS_PARAMETERS KernelParameters = NULL;
    PSP_PROCESS_SOURCE Source;
    NTSTATUS Status;

    PAGED_CODE();
    DBG_UNREFERENCED_LOCAL_VARIABLE(Wow64InitialTeb);

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(ProcessHandle);
            ProbeForWriteHandle(ThreadHandle);
            ProbeForWrite(CreateInfo, sizeof(PS_CREATE_INFO), sizeof(ULONG));
            Info = *CreateInfo;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        Info = *CreateInfo;
    }

    if (Info.Size != sizeof(PS_CREATE_INFO)) return STATUS_INVALID_PARAMETER;
    if (Info.State != PsCreateInitialState) return STATUS_INVALID_PARAMETER;

    /* The first thread of a process cannot be hidden from its debugger */
    if ((ThreadFlags & THREAD_CREATE_FLAGS_HIDE_FROM_DEBUGGER) != 0)
        return STATUS_INVALID_PARAMETER;

    if ((ProcessFlags & ~(PROCESS_CREATE_FLAGS_LEGAL_MASK |
                          PROCESS_CREATE_FLAGS_PROTECTED_PROCESS)) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = PspCaptureAttributes(AttributeList, PreviousMode, &Attributes);
    if (!NT_SUCCESS(Status)) return Status;

    if (Attributes.ImageName == NULL) return STATUS_INVALID_PARAMETER;
    if (Attributes.HasProtection && !SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
        return STATUS_PRIVILEGE_NOT_HELD;


    if (Attributes.HasProtection)
    {
        if ((ProcessFlags & PROCESS_CREATE_FLAGS_PROTECTED_PROCESS) == 0)
            return STATUS_INVALID_PARAMETER;

        if (Attributes.Protection.Level == 0)
            Attributes.HasProtection = FALSE;
    }
    /* TODO: take the protection level from the image's signature when only the flag is given */

    ImageName = *Attributes.ImageName;
    if (PreviousMode != KernelMode && ImageName.Length != 0)
    {
        NameBuffer = ExAllocatePoolWithTag(PagedPool, ImageName.Length, TAG_PS_IMAGE_NAME);
        if (NameBuffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        _SEH2_TRY
        {
            RtlCopyMemory(NameBuffer, ImageName.Buffer, ImageName.Length);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(NameBuffer, TAG_PS_IMAGE_NAME);
            return Status;
        }
        ImageName.Buffer = NameBuffer;
    }
    ASSERT(PreviousMode == KernelMode || ImageName.Length == 0 || ImageName.Buffer == NameBuffer);

    Status = PspOpenImageSection(&ImageName,
                                 PreviousMode,
                                 Info.InitState.AdditionalFileAccess,
                                 &FileHandle,
                                 &Section,
                                 &FailState);
    if (!NT_SUCCESS(Status))
    {
        PspFreeImageName(NameBuffer);

        /*
         * The caller is told which step failed, which is the only way it can
         * tell a missing image from one it cannot run.
         */
        Info.State = FailState;
        if (FailState == PsCreateFailExeFormat) Info.ExeFormat.DllCharacteristics = 0;

        if (PreviousMode != KernelMode)
        {
            _SEH2_TRY
            {
                *CreateInfo = Info;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                /* The status already says the creation failed */
            }
            _SEH2_END;
        }
        else
        {
            *CreateInfo = Info;
        }

        return Status;
    }

    Status = MmGetSectionImageInformation(Section, &ImageInformation);
    if (!NT_SUCCESS(Status))
    {
        PspFreeImageName(NameBuffer);
        ObDereferenceObject(Section);
        ZwClose(FileHandle);
        return Status;
    }

    if (Attributes.HasProtection && Attributes.Protection.Type == PsProtectedTypeProtectedLight)
    {
        /* The native loader and the executable are both present before the initial thread. */
        Status = MmVerifyProtectedProcessImage(Section);
        if (NT_SUCCESS(Status))
            Status = MmVerifyProtectedProcessImage(PspSystemDllSection);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Section);
            ZwClose(FileHandle);
            return Status;
        }
    }

    if (Attributes.HandleList != NULL)
    {
        Status = PspCaptureHandleList(Attributes.HandleList,
                                      Attributes.HandleCount,
                                      PreviousMode,
                                      &CapturedHandleList);
        if (!NT_SUCCESS(Status))
        {
            PspFreeImageName(NameBuffer);
            ObDereferenceObject(Section);
            ZwClose(FileHandle);
            return Status;
        }
    }

    Status = PspCheckChildProcessPolicy(&Attributes, PreviousMode);
    if (!NT_SUCCESS(Status))
    {
        if (CapturedHandleList != NULL)
            ExFreePoolWithTag(CapturedHandleList, TAG_PS_HANDLE_LIST);
        PspFreeImageName(NameBuffer);
        ObDereferenceObject(Section);
        ZwClose(FileHandle);
        return Status;
    }

    Status = ObReferenceObjectByHandle(FileHandle, 0, IoFileObjectType, KernelMode, (PVOID *)&ImageFile, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = PspCreateImageProcess(&Process,
                                       &Access,
                                       ProcessDesiredAccess,
                                       ProcessObjectAttributes,
                                       (Attributes.ParentProcess != NULL)
                                           ? Attributes.ParentProcess
                                           : NtCurrentProcess(),
                                       ProcessFlags & ~PROCESS_CREATE_FLAGS_PROTECTED_PROCESS,
                                       Section,
                                       ImageFile,
                                       Attributes.DebugPort,
                                       CapturedHandleList,
                                       Attributes.HandleCount,
                                       Attributes.MitigationOptions[0]);
        ObDereferenceObject(ImageFile);
    }
    if (CapturedHandleList != NULL)
        ExFreePoolWithTag(CapturedHandleList, TAG_PS_HANDLE_LIST);
    if (!NT_SUCCESS(Status))
    {
        PspFreeImageName(NameBuffer);
        ObDereferenceObject(Section);
        ZwClose(FileHandle);
        return Status;
    }

    Status = ObOpenObjectByPointer(Process,
                                   OBJ_KERNEL_HANDLE,
                                   NULL,
                                   PROCESS_VM_OPERATION | PROCESS_VM_WRITE,
                                   PsProcessType,
                                   KernelMode,
                                   &TargetHandle);
    if (NT_SUCCESS(Status))
    {
        if (Attributes.Token != NULL)
        {
            Status = PspMoveToTokenSession(Process, Attributes.Token, PreviousMode);
            if (NT_SUCCESS(Status))
            {
                Status = PspSetPrimaryToken(Process,
                                            Attributes.Token,
                                            NULL,
                                            TRUE);
            }
        }

        if (NT_SUCCESS(Status) && Attributes.Token == NULL && Attributes.ParentProcess == NULL &&
            (ImageInformation.SubSystemType == IMAGE_SUBSYSTEM_WINDOWS_CUI ||
             ImageInformation.SubSystemType == IMAGE_SUBSYSTEM_WINDOWS_GUI))
        {
            PspInheritCsrExceptionPort(Process);
        }

        if (NT_SUCCESS(Status) && Attributes.PriorityClass != 0)
        {
            PspSetProcessPriorityClass(Process,
                                       (UCHAR)Attributes.PriorityClass);
        }

        if (NT_SUCCESS(Status) && Attributes.ErrorMode != 0)
        {
            Process->DefaultHardErrorProcessing = Attributes.ErrorMode;
        }

        if (NT_SUCCESS(Status))
            Status = PspApplyCreateAttributes(Process,
                                              &Attributes,
                                              PreviousMode);

        if (NT_SUCCESS(Status))
        {
            Status = PspWriteProcessParameters(Process,
                                               ProcessParameters,
                                               Attributes.DuplicateStandardHandles,
                                               PreviousMode,
                                               &RemoteParameters,
                                               &RemoteParameters32,
                                               &KernelParameters);
        }
    }

    /*
     * The thread is made last, because it is what starts the process
     * running: nothing of the process may still need changing by then.
     */
    if (NT_SUCCESS(Status))
    {
        Status = PspAllocateUserStack(
                     TargetHandle,
                     0,
                     max(ImageInformation.MaximumStackSize, PSP_MINIMUM_INITIAL_STACK_RESERVE),
                     ImageInformation.CommittedStackSize,
                     0,
                     &InitialTeb);
    }

#ifdef _WIN64
    if (NT_SUCCESS(Status) && Process->WoW64Process != NULL)
    {
        ULONG ThreadStart;

        Status = PspMapWow64SystemDll(Process, &ThreadStart);
        if (NT_SUCCESS(Status))
        {
            Status = PspAllocateUserStack(TargetHandle,
                                          MAXLONG,
                                          max(ImageInformation.MaximumStackSize, PSP_MINIMUM_INITIAL_STACK_RESERVE),
                                          ImageInformation.CommittedStackSize,
                                          MM_WOW64_STACK_GUARD_PAGES * PAGE_SIZE,
                                          &Wow64InitialTeb);
        }
        if (NT_SUCCESS(Status))
        {
            Status = PspCreateWow64CpuArea(TargetHandle,
                                           &InitialTeb,
                                           ThreadStart,
                                           PtrToUlong(ImageInformation.TransferAddress),
                                           PtrToUlong(Process->WoW64Process->Peb),
                                           PtrToUlong(Wow64InitialTeb.StackBase) - 3 * sizeof(ULONG));
        }
        if (NT_SUCCESS(Status)) Wow64Teb = &Wow64InitialTeb;
    }
#endif

    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Context, sizeof(Context));
        /* The first thread's entry is given the process environment block */
        PsArchInitializeUserThreadContext(&Context,
                                          PspRtlUserThreadStart,
                                          ImageInformation.TransferAddress,
                                          Process->Peb,
                                          InitialTeb.StackBase);

        Source.ImageFileName = &ImageName;
        Source.CommandLine = (KernelParameters != NULL) ? &KernelParameters->CommandLine : NULL;

        Status = PspCreateThread(&NewThread,
                                 ThreadDesiredAccess,
                                 ThreadObjectAttributes,
                                 NULL,
                                 Process,
                                 Attributes.ClientId,
                                 &Context,
                                 &InitialTeb,
                                 Wow64Teb,
                                 ThreadFlags |
                                     THREAD_CREATE_FLAGS_INITIAL_THREAD,
                                 NULL,
                                 NULL,
                                 ImageInformation.TransferAddress,
                                 &Source,
                                 &Attributes);
    }

    if (KernelParameters != NULL) ExFreePoolWithTag(KernelParameters, TAG_PS_PROCESS_PARAMETERS);
    PspFreeImageName(NameBuffer);
    if (TargetHandle != NULL) ZwClose(TargetHandle);

    if (NT_SUCCESS(Status))
        Status = PspOpenNewObject(Process, PsProcessType, &Access, &NewProcess);
    else
        SeDeleteAccessState(&Access.State);

    if (NT_SUCCESS(Status) && Attributes.ImageInfo != NULL)
    {
        if (PreviousMode != KernelMode)
        {
            _SEH2_TRY
            {
                *Attributes.ImageInfo = ImageInformation;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
        else
        {
            *Attributes.ImageInfo = ImageInformation;
        }
    }

    if (!NT_SUCCESS(Status))
    {
        PspTerminateProcess(Process, Status);
        ObDereferenceObject(Process);

        if (NewThread != NULL) ZwClose(NewThread);
        if (NewProcess != NULL) ZwClose(NewProcess);
        ObDereferenceObject(Section);
        ZwClose(FileHandle);
        return Status;
    }

    /* The image's file and section go back as handles of the caller's own */
    Status = PspHandOutImageHandles(Section, PreviousMode, &FileHandle, &SectionHandle);
    ObDereferenceObject(Section);
    if (!NT_SUCCESS(Status))
    {
        PspTerminateProcess(Process, Status);
        ObDereferenceObject(Process);
        ZwClose(NewThread);
        ZwClose(NewProcess);
        return Status;
    }

    /*
     * The creation worked, so the caller is handed what it needs to go on
     * with: the two handles, and in the record the file and the section it
     * ended up with along with where the process's own blocks landed.
     */
    Info.State = PsCreateSuccess;
    Info.SuccessState.OutputFlags = 0;
    Info.SuccessState.FileHandle = FileHandle;
    Info.SuccessState.SectionHandle = SectionHandle;
    Info.SuccessState.UserProcessParametersNative =
        (ULONGLONG)(ULONG_PTR)RemoteParameters;
    Info.SuccessState.UserProcessParametersWow64 = RemoteParameters32;
    Info.SuccessState.CurrentParameterFlags = 0;
    Info.SuccessState.PebAddressNative =
        (ULONGLONG)(ULONG_PTR)Process->Peb;
    Info.SuccessState.PebAddressWow64 =
        (ULONG)(ULONG_PTR)PsGetProcessPeb32(Process);
    Info.SuccessState.ManifestAddress = 0;
    Info.SuccessState.ManifestSize = 0;

    if (PsIsProtectedProcess(Process))
    {
        Info.SuccessState.ProtectedProcess = 1;
        if (PsIsProtectedProcessLight(Process))
            Info.SuccessState.ProtectedProcessLight = 1;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            if (ProcessParameters != NULL)
            {
                Info.SuccessState.CurrentParameterFlags = ProcessParameters->Flags;
            }

            *CreateInfo = Info;
            *ProcessHandle = NewProcess;
            *ThreadHandle = NewThread;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    else
    {
        if (ProcessParameters != NULL)
        {
            Info.SuccessState.CurrentParameterFlags = ProcessParameters->Flags;
        }

        *CreateInfo = Info;
        *ProcessHandle = NewProcess;
        *ThreadHandle = NewThread;
    }

    if (!NT_SUCCESS(Status))
    {
        PspTerminateProcess(Process, Status);
        ZwClose(SectionHandle);
        ZwClose(FileHandle);
        ZwClose(NewThread);
        ZwClose(NewProcess);
    }

    ObDereferenceObject(Process);
    return Status;
}
