/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Available CPU queries and change notifications, and multiple group affinity tokens
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define TAG_PS_AFFINITY 'fAsP'
#define TAG_PS_CPUS_NOTIFY 'nCsP'
#define PSP_AFFINITY_TOKEN_SIGNATURE 0x4E4B5441
#define PSP_CPUS_NOTIFY_SIGNATURE 0x59464E43
#define PSP_AVAILABLE_CPUS_SEQUENCE 1

struct _AFFINITY_TOKEN
{
    ULONG Signature;
    BOOLEAN Applied;
    GROUP_AFFINITY Previous;
};

typedef struct _PSP_CPUS_NOTIFICATION
{
    ULONG Signature;
    PEPROCESS Process;
    PS_AVAILABLE_CPUS_CHANGE_CALLBACK *Callback;
    PVOID Context;
} PSP_CPUS_NOTIFICATION, *PPSP_CPUS_NOTIFICATION;

static
NTSTATUS
PspFillAvailableCpus(
    _Inout_ PKAFFINITY_EX Affinity,
    _Out_ PULONG64 SequenceNumber)
{
    USHORT Groups = KeQueryActiveGroupCount();
    USHORT Group;

    *SequenceNumber = PSP_AVAILABLE_CPUS_SEQUENCE;
    if (Affinity->Size < Groups)
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Affinity->Bitmap, Affinity->Size * sizeof(Affinity->Bitmap[0]));
    for (Group = 0; Group < Groups; Group++)
        Affinity->Bitmap[Group] = KeQueryGroupAffinity(Group);
    Affinity->Count = max(Groups, 1);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PsQuerySystemAvailableCpus(
    _Inout_ PKAFFINITY_EX Affinity,
    _In_opt_ PULONG64 ObservedSequenceNumber,
    _Out_ PULONG64 SequenceNumber)
{
    UNREFERENCED_PARAMETER(ObservedSequenceNumber);

    if (Affinity == NULL || SequenceNumber == NULL)
        return STATUS_INVALID_PARAMETER;
    return PspFillAvailableCpus(Affinity, SequenceNumber);
}

NTSTATUS
NTAPI
PsQuerySystemAvailableCpusCount(
    _Out_ PULONG AvailableCpuCount,
    _Out_ PULONG64 SequenceNumber)
{
    if (AvailableCpuCount == NULL || SequenceNumber == NULL)
        return STATUS_INVALID_PARAMETER;
    *AvailableCpuCount = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    *SequenceNumber = PSP_AVAILABLE_CPUS_SEQUENCE;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PsQueryProcessAvailableCpus(
    _In_ PEPROCESS Process,
    _Inout_ PKAFFINITY_EX Affinity,
    _In_opt_ PULONG64 ObservedSequenceNumber,
    _Out_ PULONG64 SequenceNumber)
{
    UNREFERENCED_PARAMETER(ObservedSequenceNumber);

    if (Process == NULL || Affinity == NULL || SequenceNumber == NULL)
        return STATUS_INVALID_PARAMETER;
    /* TODO: process default CPU sets are not modeled; every process sees the system's available CPUs */
    return PspFillAvailableCpus(Affinity, SequenceNumber);
}

NTSTATUS
NTAPI
PsQueryProcessAvailableCpusCount(
    _In_ PEPROCESS Process,
    _Out_ PULONG AvailableCpuCount,
    _Out_ PULONG64 SequenceNumber)
{
    if (Process == NULL)
        return STATUS_INVALID_PARAMETER;
    return PsQuerySystemAvailableCpusCount(AvailableCpuCount, SequenceNumber);
}

static
NTSTATUS
PspRegisterCpusNotification(
    _In_opt_ PEPROCESS Process,
    _In_ PS_AVAILABLE_CPUS_CHANGE_CALLBACK *Callback,
    _In_opt_ PVOID Context,
    _In_opt_ PULONG64 ObservedSequenceNumber,
    _Out_ PS_AVAILABLE_CPUS_CHANGE_REGISTRATION *RegistrationHandle)
{
    PPSP_CPUS_NOTIFICATION Registration;

    PAGED_CODE();

    if (Callback == NULL || RegistrationHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *RegistrationHandle = NULL;

    Registration = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Registration), TAG_PS_CPUS_NOTIFY);
    if (Registration == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Registration->Signature = PSP_CPUS_NOTIFY_SIGNATURE;
    Registration->Process = Process;
    Registration->Callback = Callback;
    Registration->Context = Context;
    if (Process != NULL)
        ObReferenceObject(Process);
    *RegistrationHandle = Registration;

    if (ObservedSequenceNumber != NULL && *ObservedSequenceNumber != PSP_AVAILABLE_CPUS_SEQUENCE)
        Callback(Context);
    /* TODO: the available CPU set never changes, so registered callbacks are not called again */
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PsRegisterSystemAvailableCpusChangeNotification(
    _In_ PS_AVAILABLE_CPUS_CHANGE_CALLBACK *Callback,
    _In_opt_ PVOID Context,
    _In_opt_ PULONG64 ObservedSequenceNumber,
    _Out_ PS_AVAILABLE_CPUS_CHANGE_REGISTRATION *RegistrationHandle)
{
    return PspRegisterCpusNotification(NULL, Callback, Context, ObservedSequenceNumber, RegistrationHandle);
}

NTSTATUS
NTAPI
PsRegisterProcessAvailableCpusChangeNotification(
    _In_ PEPROCESS Process,
    _In_ PS_AVAILABLE_CPUS_CHANGE_CALLBACK *Callback,
    _In_opt_ PVOID Context,
    _In_opt_ PULONG64 ObservedSequenceNumber,
    _Out_ PS_AVAILABLE_CPUS_CHANGE_REGISTRATION *RegistrationHandle)
{
    if (Process == NULL)
        return STATUS_INVALID_PARAMETER;
    return PspRegisterCpusNotification(Process, Callback, Context, ObservedSequenceNumber, RegistrationHandle);
}

VOID
NTAPI
PsUnregisterAvailableCpusChangeNotification(
    _In_ PS_AVAILABLE_CPUS_CHANGE_REGISTRATION RegistrationHandle)
{
    PPSP_CPUS_NOTIFICATION Registration = RegistrationHandle;

    PAGED_CODE();

    if (Registration == NULL)
        return;
    ASSERT(Registration->Signature == PSP_CPUS_NOTIFY_SIGNATURE);
    Registration->Signature = 0;
    if (Registration->Process != NULL)
        ObDereferenceObject(Registration->Process);
    ExFreePoolWithTag(Registration, TAG_PS_CPUS_NOTIFY);
}

NTSTATUS
NTAPI
PsAllocateAffinityToken(
    _Outptr_ PAFFINITY_TOKEN *AffinityToken)
{
    PAFFINITY_TOKEN Token;

    if (AffinityToken == NULL)
        return STATUS_INVALID_PARAMETER;
    Token = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Token), TAG_PS_AFFINITY);
    *AffinityToken = Token;
    if (Token == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Token->Signature = PSP_AFFINITY_TOKEN_SIGNATURE;
    return STATUS_SUCCESS;
}

VOID
NTAPI
PsFreeAffinityToken(
    _In_ PAFFINITY_TOKEN AffinityToken)
{
    ASSERT(AffinityToken != NULL && AffinityToken->Signature == PSP_AFFINITY_TOKEN_SIGNATURE);
    ASSERT(!AffinityToken->Applied);
    AffinityToken->Signature = 0;
    ExFreePoolWithTag(AffinityToken, TAG_PS_AFFINITY);
}

NTSTATUS
NTAPI
PsSetSystemMultipleGroupAffinityThread(
    _In_reads_(GroupCount) PGROUP_AFFINITY GroupAffinities,
    _In_ USHORT GroupCount,
    _Inout_ PAFFINITY_TOKEN AffinityToken)
{
    PROCESSOR_NUMBER Current;
    PGROUP_AFFINITY Chosen = NULL;
    USHORT Index;

    if (GroupAffinities == NULL || GroupCount == 0 || AffinityToken == NULL ||
        AffinityToken->Signature != PSP_AFFINITY_TOKEN_SIGNATURE)
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; Index < GroupCount; Index++)
    {
        PGROUP_AFFINITY Entry = &GroupAffinities[Index];
        USHORT Other;

        if (Entry->Group >= KeQueryActiveGroupCount() || Entry->Mask == 0 ||
            (Entry->Mask & ~KeQueryGroupAffinity(Entry->Group)) != 0 ||
            Entry->Reserved[0] != 0 || Entry->Reserved[1] != 0 || Entry->Reserved[2] != 0)
            return STATUS_INVALID_PARAMETER;
        for (Other = 0; Other < Index; Other++)
        {
            if (GroupAffinities[Other].Group == Entry->Group)
                return STATUS_INVALID_PARAMETER;
        }
    }

    KeGetCurrentProcessorNumberEx(&Current);
    for (Index = 0; Index < GroupCount && Chosen == NULL; Index++)
    {
        if (GroupAffinities[Index].Group == Current.Group)
            Chosen = &GroupAffinities[Index];
    }
    if (Chosen == NULL)
        Chosen = &GroupAffinities[0];

    /* FIXME: a thread runs in one processor group; only the chosen group's mask is applied when several are given */
    if (AffinityToken->Applied)
        KeSetSystemGroupAffinityThread(Chosen, NULL);
    else
        KeSetSystemGroupAffinityThread(Chosen, &AffinityToken->Previous);
    AffinityToken->Applied = TRUE;
    return STATUS_SUCCESS;
}

VOID
NTAPI
PsRevertToUserMultipleGroupAffinityThread(
    _In_ PAFFINITY_TOKEN AffinityToken)
{
    ASSERT(AffinityToken != NULL && AffinityToken->Signature == PSP_AFFINITY_TOKEN_SIGNATURE);
    if (!AffinityToken->Applied)
        return;
    KeRevertToUserGroupAffinityThread(&AffinityToken->Previous);
    AffinityToken->Applied = FALSE;
}
