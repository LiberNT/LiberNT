/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Processor group, CPU set, node and hetero-policy topology routines
 * COPYRIGHT:   Copyright 2026 ReactOS Portable Systems Group
 */

/* INCLUDES ******************************************************************/

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define TAG_KE_CACHE 'cPeK'

/* PRIVATE TYPES *************************************************************/

/* KeSetTimer2 and friends are internal exports not declared by the DDK. */
NTKERNELAPI PKPRCB NTAPI KeQueryPrcbAddress(_In_ ULONG Number);
NTKERNELAPI ULONG NTAPI KeQueryActiveProcessorAffinity(_Out_ PKAFFINITY_EX Affinity);
NTKERNELAPI NTSTATUS NTAPI KeQueryActiveProcessorAffinity2(_Out_ PGROUP_AFFINITY GroupAffinities, _Inout_ PUSHORT Count);
NTKERNELAPI KHETERO_CPU_POLICY NTAPI KeSetHeteroCpuPolicyThread(_Inout_ PKTHREAD Thread, _In_ KHETERO_CPU_POLICY Policy, _In_ LOGICAL Reset);
#if (NTDDI_VERSION >= NTDDI_WINBLUE)
NTKERNELAPI BOOLEAN NTAPI KeSetTimer2(_Inout_ PKTIMER Timer, _In_ LARGE_INTEGER DueTime, _In_ LONGLONG Period, _In_opt_ PEXT_SET_PARAMETERS Parameters);
#endif
NTKERNELAPI ULONG64 NTAPI KeQueryUnbiasedInterruptTimePrecise(_Out_ PULONG64 QpcTimeStamp);
NTKERNELAPI NTSTATUS NTAPI KeQueryAuxiliaryCounterFrequency(_Out_opt_ PULONG64 AuxiliaryCounterFrequency);

/* FUNCTIONS *****************************************************************/

/*
 * @implemented
 */
USHORT
NTAPI
KeQueryActiveGroupCount(VOID)
{
    ULONG Count = max(KeProcessorCount, 1);

    return (USHORT)((Count + KiMaximumGroupSize - 1) / KiMaximumGroupSize);
}

/*
 * @implemented
 */
USHORT
NTAPI
KeQueryMaximumGroupCount(VOID)
{
    ULONG Maximum = max(min(KeMaximumProcessors, KE_MAXIMUM_PROCESSORS), 1);

    return (USHORT)((Maximum + KiMaximumGroupSize - 1) / KiMaximumGroupSize);
}

/*
 * @implemented
 */
ULONG
NTAPI
KeGetProcessorIndexFromNumber(
    _In_ PPROCESSOR_NUMBER ProcessorNumber)
{
    ULONG Index;

    if ((ProcessorNumber->Reserved != 0) ||
        (ProcessorNumber->Group >= KeQueryActiveGroupCount()) ||
        (ProcessorNumber->Number >= KiMaximumGroupSize))
    {
        return INVALID_PROCESSOR_INDEX;
    }

    Index = (ULONG)ProcessorNumber->Group * KiMaximumGroupSize + ProcessorNumber->Number;
    if (Index >= KeProcessorCount)
        return INVALID_PROCESSOR_INDEX;

    return Index;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KeGetProcessorNumberFromIndex(
    _In_ ULONG ProcessorIndex,
    _Out_ PPROCESSOR_NUMBER ProcessorNumber)
{
    if (ProcessorIndex >= KeProcessorCount)
        return STATUS_INVALID_PARAMETER;

    ProcessorNumber->Group = (USHORT)(ProcessorIndex / KiMaximumGroupSize);
    ProcessorNumber->Number = (UCHAR)(ProcessorIndex % KiMaximumGroupSize);
    ProcessorNumber->Reserved = 0;
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
SIZE_T
NTAPI
KeSizeOfAffinityEx(
    _In_ USHORT Count)
{
    return FIELD_OFFSET(KAFFINITY_EX, Bitmap) + ((SIZE_T)Count * sizeof(KAFFINITY));
}

/*
 * @implemented
 */
VOID
NTAPI
KeInitializeAffinityEx(
    _Out_ PKAFFINITY_EX Affinity)
{
    Affinity->Count = 1;
    Affinity->Size = KAFFINITY_EX_INITIALIZED_GROUPS;
    Affinity->Reserved = 0;
    RtlZeroMemory(Affinity->Bitmap, Affinity->Size * sizeof(Affinity->Bitmap[0]));
}

/*
 * @implemented
 */
VOID
NTAPI
KeInitializeAffinityEx2(
    _Out_ PKAFFINITY_EX Affinity,
    _In_ USHORT Size)
{
    Affinity->Count = 1;
    Affinity->Size = Size;
    Affinity->Reserved = 0;
    RtlZeroMemory(Affinity->Bitmap, Size * sizeof(Affinity->Bitmap[0]));
}

/*
 * @implemented
 */
VOID
NTAPI
KeInitializeEnumerationContext(
    _Out_ PKAFFINITY_ENUMERATION_CONTEXT Context,
    _In_ PKAFFINITY_EX Affinity)
{
    Context->Affinity = Affinity;
    Context->CurrentAffinity = Affinity->Bitmap[0];
    Context->CurrentGroup = 0;
}

/*
 * @implemented
 */
VOID
NTAPI
KeInitializeEnumerationContextFromAffinity(
    _Out_ PKAFFINITY_ENUMERATION_CONTEXT Context,
    _In_ USHORT Group,
    _In_ KAFFINITY Affinity)
{
    Context->Affinity = NULL;
    Context->CurrentAffinity = Affinity;
    Context->CurrentGroup = Group;
}

/*
 * @implemented
 */
VOID
NTAPI
KeInitializeEnumerationContextFromGroup(
    _Out_ PKAFFINITY_ENUMERATION_CONTEXT Context,
    _In_ PGROUP_AFFINITY GroupAffinity)
{
    Context->Affinity = NULL;
    Context->CurrentAffinity = GroupAffinity->Mask;
    Context->CurrentGroup = GroupAffinity->Group;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KeEnumerateNextProcessor(
    _Out_ PULONG ProcessorIndex,
    _Inout_ PKAFFINITY_ENUMERATION_CONTEXT Context)
{
    PROCESSOR_NUMBER ProcessorNumber;
    ULONG BitNumber;
    ULONG GroupLimit;

    GroupLimit = Context->Affinity != NULL ? Context->Affinity->Count : (ULONG)Context->CurrentGroup + 1;

    for (;;)
    {
        if (BitScanForwardAffinity(&BitNumber, Context->CurrentAffinity))
        {
            Context->CurrentAffinity &= ~((KAFFINITY)1 << BitNumber);
            ProcessorNumber.Group = Context->CurrentGroup;
            ProcessorNumber.Number = (UCHAR)BitNumber;
            ProcessorNumber.Reserved = 0;
            *ProcessorIndex = KeGetProcessorIndexFromNumber(&ProcessorNumber);
            if (*ProcessorIndex == INVALID_PROCESSOR_INDEX)
                *ProcessorIndex = 0;
            return STATUS_SUCCESS;
        }

        Context->CurrentGroup++;
        if (Context->CurrentGroup >= GroupLimit)
            return STATUS_NOT_FOUND;

        Context->CurrentAffinity = Context->Affinity->Bitmap[Context->CurrentGroup];
    }
}

/*
 * @implemented
 */
VOID
NTAPI
KeProcessorGroupAffinity(
    _Out_ PGROUP_AFFINITY GroupAffinity,
    _In_ ULONG ProcessorIndex)
{
    PROCESSOR_NUMBER ProcessorNumber;

    if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(ProcessorIndex, &ProcessorNumber)))
        return;

    RtlZeroMemory(GroupAffinity, sizeof(*GroupAffinity));
    GroupAffinity->Mask = (KAFFINITY)1 << ProcessorNumber.Number;
    GroupAffinity->Group = ProcessorNumber.Group;
}

/*
 * @implemented
 */
VOID
NTAPI
KeAddProcessorGroupAffinity(
    _Inout_ PGROUP_AFFINITY GroupAffinity,
    _In_ ULONG ProcessorIndex)
{
    PROCESSOR_NUMBER ProcessorNumber;

    if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(ProcessorIndex, &ProcessorNumber)))
        return;

    GroupAffinity->Mask |= (KAFFINITY)1 << ProcessorNumber.Number;
}

/*
 * @implemented
 */
VOID
NTAPI
KeRemoveProcessorGroupAffinity(
    _Inout_ PGROUP_AFFINITY GroupAffinity,
    _In_ ULONG ProcessorIndex)
{
    PROCESSOR_NUMBER ProcessorNumber;

    if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(ProcessorIndex, &ProcessorNumber)))
        return;

    GroupAffinity->Mask &= ~((KAFFINITY)1 << ProcessorNumber.Number);
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeCheckProcessorGroupAffinity(
    _In_ PGROUP_AFFINITY GroupAffinity,
    _In_ ULONG ProcessorIndex)
{
    PROCESSOR_NUMBER ProcessorNumber;

    if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(ProcessorIndex, &ProcessorNumber)))
        return FALSE;

    return (GroupAffinity->Group == ProcessorNumber.Group) &&
           ((GroupAffinity->Mask & ((KAFFINITY)1 << ProcessorNumber.Number)) != 0);
}

/*
 * @implemented
 */
ULONG
NTAPI
KeCountSetBitsGroupAffinity(
    _In_ PGROUP_AFFINITY GroupAffinity)
{
    return RtlNumberOfSetBitsUlongPtr(GroupAffinity->Mask);
}

/*
 * @implemented
 */
VOID
NTAPI
KeReinitializeAffinityEx(
    _Inout_ PKAFFINITY_EX Affinity)
{
    RtlZeroMemory(Affinity->Bitmap, Affinity->Count * sizeof(Affinity->Bitmap[0]));
    Affinity->Count = 1;
}

/*
 * @implemented
 */
VOID
NTAPI
KeAddGroupAffinityEx(
    _Inout_ PKAFFINITY_EX Affinity,
    _In_ USHORT GroupNumber,
    _In_ KAFFINITY ProcessorMask)
{
    if (GroupNumber >= Affinity->Size)
        return;

    if (GroupNumber >= Affinity->Count)
        Affinity->Count = GroupNumber + 1;

    Affinity->Bitmap[GroupNumber] |= ProcessorMask;
}

/*
 * @implemented
 */
VOID
NTAPI
KeRemoveGroupAffinityEx(
    _Inout_ PKAFFINITY_EX Affinity,
    _In_ USHORT GroupNumber,
    _In_ KAFFINITY ProcessorMask)
{
    if (GroupNumber < Affinity->Count)
        Affinity->Bitmap[GroupNumber] &= ~ProcessorMask;
}

/*
 * @implemented
 */
VOID
NTAPI
KeAddProcessorAffinityEx(
    _Inout_ PKAFFINITY_EX Affinity,
    _In_ ULONG ProcessorIndex)
{
    ULONG GroupNumber = ProcessorIndex / KiMaximumGroupSize;
    ULONG Number = ProcessorIndex % KiMaximumGroupSize;

    if (GroupNumber >= Affinity->Size)
        return;

    KeAddGroupAffinityEx(Affinity, (USHORT)GroupNumber, (KAFFINITY)1 << Number);
}

/*
 * @implemented
 */
VOID
NTAPI
KeRemoveProcessorAffinityEx(
    _Inout_ PKAFFINITY_EX Affinity,
    _In_ ULONG ProcessorIndex)
{
    ULONG GroupNumber = ProcessorIndex / KiMaximumGroupSize;
    ULONG Number = ProcessorIndex % KiMaximumGroupSize;

    if (GroupNumber >= Affinity->Count)
        return;

    KeRemoveGroupAffinityEx(Affinity, (USHORT)GroupNumber, (KAFFINITY)1 << Number);
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeCheckProcessorAffinityEx(
    _In_ PKAFFINITY_EX Affinity,
    _In_ ULONG ProcessorIndex)
{
    ULONG GroupNumber = ProcessorIndex / KiMaximumGroupSize;
    ULONG Number = ProcessorIndex % KiMaximumGroupSize;

    if (GroupNumber >= Affinity->Count)
        return FALSE;

    return (Affinity->Bitmap[GroupNumber] & ((KAFFINITY)1 << Number)) != 0;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeInterlockedSetProcessorAffinityEx(
    _Inout_ PKAFFINITY_EX Affinity,
    _In_ ULONG ProcessorIndex)
{
    PROCESSOR_NUMBER ProcessorNumber;
    KAFFINITY ProcessorMask;
    KAFFINITY PreviousMask;

    if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(ProcessorIndex, &ProcessorNumber)))
        return FALSE;

    if (ProcessorNumber.Group >= Affinity->Size)
        return FALSE;

    ProcessorMask = (KAFFINITY)1 << ProcessorNumber.Number;
    PreviousMask = (KAFFINITY)InterlockedOrAffinity((PVOID)&Affinity->Bitmap[ProcessorNumber.Group], (LONG_PTR)ProcessorMask);
    return ((PreviousMask & ProcessorMask) != 0);
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeInterlockedClearProcessorAffinityEx(
    _Inout_ PKAFFINITY_EX Affinity,
    _In_ ULONG ProcessorIndex)
{
    PROCESSOR_NUMBER ProcessorNumber;
    KAFFINITY ProcessorMask;
    KAFFINITY PreviousMask;

    if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(ProcessorIndex, &ProcessorNumber)))
        return FALSE;

    if (ProcessorNumber.Group >= Affinity->Size)
        return FALSE;

    ProcessorMask = (KAFFINITY)1 << ProcessorNumber.Number;
    PreviousMask = (KAFFINITY)InterlockedAndAffinity((PVOID)&Affinity->Bitmap[ProcessorNumber.Group], (LONG_PTR)~ProcessorMask);
    return ((PreviousMask & ProcessorMask) != 0);
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeIsEmptyAffinityEx(
    _In_ PKAFFINITY_EX Affinity)
{
    USHORT GroupNumber;

    for (GroupNumber = 0; GroupNumber < Affinity->Count; GroupNumber++)
    {
        if (Affinity->Bitmap[GroupNumber] != 0)
            return FALSE;
    }

    return TRUE;
}

/*
 * @implemented
 */
ULONG
NTAPI
KeCountSetBitsAffinityEx(
    _In_ PKAFFINITY_EX Affinity)
{
    KAFFINITY ProcessorMask;
    ULONG BitCount = 0;
    USHORT GroupNumber;

    for (GroupNumber = 0; GroupNumber < Affinity->Count; GroupNumber++)
    {
        ProcessorMask = Affinity->Bitmap[GroupNumber];
        while (ProcessorMask != 0)
        {
            ProcessorMask &= ProcessorMask - 1;
            BitCount++;
        }
    }

    return BitCount;
}

static
ULONG
KiGetProcessorIndexFromAffinityBit(
    _In_ USHORT GroupNumber,
    _In_ ULONG BitNumber)
{
    PROCESSOR_NUMBER ProcessorNumber;
    ULONG ProcessorIndex;

    ProcessorNumber.Group = GroupNumber;
    ProcessorNumber.Number = (UCHAR)BitNumber;
    ProcessorNumber.Reserved = 0;
    ProcessorIndex = KeGetProcessorIndexFromNumber(&ProcessorNumber);

    /* Native affinity scanners use the zero-initialized number-to-index table directly. */
    return (ProcessorIndex == INVALID_PROCESSOR_INDEX) ? 0 : ProcessorIndex;
}

/*
 * @implemented
 */
ULONG
NTAPI
KeFindFirstSetLeftAffinityEx(
    _In_ PKAFFINITY_EX Affinity)
{
    ULONG BitNumber;
    USHORT GroupNumber;

    for (GroupNumber = Affinity->Count; GroupNumber != 0;)
    {
        GroupNumber--;
        if (BitScanReverseAffinity(&BitNumber, Affinity->Bitmap[GroupNumber]))
            return KiGetProcessorIndexFromAffinityBit(GroupNumber, BitNumber);
    }

    return INVALID_PROCESSOR_INDEX;
}

/*
 * @implemented
 */
ULONG
NTAPI
KeFindFirstSetLeftGroupAffinity(
    _In_ PGROUP_AFFINITY GroupAffinity)
{
    ULONG BitNumber;

    if (!BitScanReverseAffinity(&BitNumber, GroupAffinity->Mask))
        return INVALID_PROCESSOR_INDEX;

    return KiGetProcessorIndexFromAffinityBit(GroupAffinity->Group, BitNumber);
}

/*
 * @implemented
 */
ULONG
NTAPI
KeFindFirstSetRightAffinityEx(
    _In_ PKAFFINITY_EX Affinity)
{
    ULONG BitNumber;
    USHORT GroupNumber;

    for (GroupNumber = 0; GroupNumber < Affinity->Count; GroupNumber++)
    {
        if (BitScanForwardAffinity(&BitNumber, Affinity->Bitmap[GroupNumber]))
            return KiGetProcessorIndexFromAffinityBit(GroupNumber, BitNumber);
    }

    return INVALID_PROCESSOR_INDEX;
}

/*
 * @implemented
 */
ULONG
NTAPI
KeFindFirstSetRightGroupAffinity(
    _In_ PGROUP_AFFINITY GroupAffinity)
{
    ULONG BitNumber;

    if (!BitScanForwardAffinity(&BitNumber, GroupAffinity->Mask))
        return INVALID_PROCESSOR_INDEX;

    return KiGetProcessorIndexFromAffinityBit(GroupAffinity->Group, BitNumber);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KeFirstGroupAffinityEx(
    _Out_ PGROUP_AFFINITY GroupAffinity,
    _In_ PKAFFINITY_EX Affinity)
{
    USHORT GroupNumber;

    for (GroupNumber = 0; GroupNumber < Affinity->Count; GroupNumber++)
    {
        if (Affinity->Bitmap[GroupNumber] != 0)
        {
            RtlZeroMemory(GroupAffinity, sizeof(*GroupAffinity));
            GroupAffinity->Mask = Affinity->Bitmap[GroupNumber];
            GroupAffinity->Group = GroupNumber;
            return STATUS_SUCCESS;
        }
    }

    return STATUS_NOT_FOUND;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeAndAffinityEx(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2,
    _Out_opt_ PKAFFINITY_EX Result)
{
    KAFFINITY ProcessorMask;
    LOGICAL NonEmpty = FALSE;
    USHORT Count;
    USHORT GroupNumber;

    Count = min(Affinity1->Count, Affinity2->Count);

    if (Result == NULL)
    {
        for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
        {
            if ((Affinity1->Bitmap[GroupNumber] & Affinity2->Bitmap[GroupNumber]) != 0)
                return TRUE;
        }

        return FALSE;
    }

    if (Count > KAFFINITY_EX_INITIALIZED_GROUPS)
        Count = KAFFINITY_EX_INITIALIZED_GROUPS;

    Result->Count = Count;
    Result->Size = KAFFINITY_EX_INITIALIZED_GROUPS;
    Result->Reserved = 0;

    for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber] & Affinity2->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < KAFFINITY_EX_INITIALIZED_GROUPS; GroupNumber++)
        Result->Bitmap[GroupNumber] = 0;

    return NonEmpty;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeAndAffinityEx2(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2,
    _Inout_opt_ PKAFFINITY_EX Result)
{
    KAFFINITY ProcessorMask;
    LOGICAL NonEmpty = FALSE;
    USHORT Count;
    USHORT Size;
    USHORT GroupNumber;

    Count = min(Affinity1->Count, Affinity2->Count);

    if (Result == NULL)
    {
        for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
        {
            if ((Affinity1->Bitmap[GroupNumber] & Affinity2->Bitmap[GroupNumber]) != 0)
                return TRUE;
        }

        return FALSE;
    }

    Size = Result->Size;
    if (Count > Size)
        Count = Size;

    for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber] & Affinity2->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < Size; GroupNumber++)
        Result->Bitmap[GroupNumber] = 0;

    Result->Reserved = 0;
    Result->Count = Count;
    Result->Size = Size;

    return NonEmpty;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeAndGroupAffinityEx(
    _In_ PKAFFINITY_EX Affinity,
    _In_ PGROUP_AFFINITY GroupAffinity,
    _Out_opt_ PGROUP_AFFINITY Result)
{
    KAFFINITY ProcessorMask = 0;
    USHORT GroupNumber = GroupAffinity->Group;

    if (GroupNumber < Affinity->Count)
        ProcessorMask = Affinity->Bitmap[GroupNumber] & GroupAffinity->Mask;

    if (Result != NULL)
    {
        RtlZeroMemory(Result, sizeof(*Result));
        Result->Mask = ProcessorMask;
        Result->Group = GroupNumber;
    }

    return ProcessorMask != 0;
}

/*
 * @implemented
 */
VOID
NTAPI
KeComplementAffinityEx(
    _Out_ PKAFFINITY_EX Result,
    _In_ PKAFFINITY_EX Affinity)
{
    USHORT Count = Affinity->Count;
    USHORT GroupNumber;

    if (Count > KAFFINITY_EX_INITIALIZED_GROUPS)
        Count = KAFFINITY_EX_INITIALIZED_GROUPS;

    for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
        Result->Bitmap[GroupNumber] = ~Affinity->Bitmap[GroupNumber];

    for (; GroupNumber < KAFFINITY_EX_INITIALIZED_GROUPS; GroupNumber++)
        Result->Bitmap[GroupNumber] = ~(KAFFINITY)0;

    Result->Reserved = 0;
    Result->Count = KAFFINITY_EX_INITIALIZED_GROUPS;
    Result->Size = KAFFINITY_EX_INITIALIZED_GROUPS;
}

/*
 * @implemented
 */
VOID
NTAPI
KeComplementAffinityEx2(
    _Inout_ PKAFFINITY_EX Result,
    _In_ PKAFFINITY_EX Affinity)
{
    USHORT Size = Result->Size;
    USHORT Count = Affinity->Count;
    USHORT GroupNumber;

    if (Count > Size)
        Count = Size;

    for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
        Result->Bitmap[GroupNumber] = ~Affinity->Bitmap[GroupNumber];

    for (; GroupNumber < Size; GroupNumber++)
        Result->Bitmap[GroupNumber] = ~(KAFFINITY)0;

    Result->Reserved = 0;
    Result->Count = Size;
    Result->Size = Size;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeSubtractAffinityEx(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2,
    _Out_opt_ PKAFFINITY_EX Result)
{
    KAFFINITY ProcessorMask;
    LOGICAL NonEmpty = FALSE;
    USHORT CommonCount = min(Affinity1->Count, Affinity2->Count);
    USHORT Count = Affinity1->Count;
    USHORT GroupNumber;

    if (Result == NULL)
    {
        for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
        {
            if ((Affinity1->Bitmap[GroupNumber] & ~Affinity2->Bitmap[GroupNumber]) != 0)
                return TRUE;
        }

        for (; GroupNumber < Count; GroupNumber++)
        {
            if (Affinity1->Bitmap[GroupNumber] != 0)
                return TRUE;
        }

        return FALSE;
    }

    if (Count > KAFFINITY_EX_INITIALIZED_GROUPS)
        Count = KAFFINITY_EX_INITIALIZED_GROUPS;
    if (CommonCount > Count)
        CommonCount = Count;

    for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber] & ~Affinity2->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < Count; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < KAFFINITY_EX_INITIALIZED_GROUPS; GroupNumber++)
        Result->Bitmap[GroupNumber] = 0;

    Result->Reserved = 0;
    Result->Count = Count;
    Result->Size = KAFFINITY_EX_INITIALIZED_GROUPS;

    return NonEmpty;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeSubtractAffinityEx2(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2,
    _Inout_opt_ PKAFFINITY_EX Result)
{
    KAFFINITY ProcessorMask;
    LOGICAL NonEmpty = FALSE;
    USHORT CommonCount = min(Affinity1->Count, Affinity2->Count);
    USHORT Count = Affinity1->Count;
    USHORT Size;
    USHORT GroupNumber;

    if (Result == NULL)
    {
        for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
        {
            if ((Affinity1->Bitmap[GroupNumber] & ~Affinity2->Bitmap[GroupNumber]) != 0)
                return TRUE;
        }

        for (; GroupNumber < Count; GroupNumber++)
        {
            if (Affinity1->Bitmap[GroupNumber] != 0)
                return TRUE;
        }

        return FALSE;
    }

    Size = Result->Size;
    if (Count > Size)
        Count = Size;
    if (CommonCount > Size)
        CommonCount = Size;

    Result->Count = Count;
    Result->Size = Size;

    for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber] & ~Affinity2->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < Count; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    Result->Reserved = 0;

    for (; GroupNumber < Size; GroupNumber++)
        Result->Bitmap[GroupNumber] = 0;

    return NonEmpty;
}

/*
 * @implemented
 */
VOID
NTAPI
KeCopyAffinityEx(
    _Out_ PKAFFINITY_EX Destination,
    _In_ PKAFFINITY_EX Source)
{
    USHORT Count = Source->Count;
    USHORT GroupNumber;

    if (Count > KAFFINITY_EX_INITIALIZED_GROUPS)
        Count = KAFFINITY_EX_INITIALIZED_GROUPS;

    Destination->Reserved = 0;
    Destination->Size = KAFFINITY_EX_INITIALIZED_GROUPS;
    Destination->Count = Count;

    for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
        Destination->Bitmap[GroupNumber] = Source->Bitmap[GroupNumber];

    for (; GroupNumber < KAFFINITY_EX_INITIALIZED_GROUPS; GroupNumber++)
        Destination->Bitmap[GroupNumber] = 0;
}

/*
 * @implemented
 */
VOID
NTAPI
KeCopyAffinityEx2(
    _Inout_ PKAFFINITY_EX Destination,
    _In_ PKAFFINITY_EX Source)
{
    USHORT Count = Source->Count;
    USHORT Size = Destination->Size;
    USHORT GroupNumber;

    if (Count > Size)
        Count = Size;

    for (GroupNumber = 0; GroupNumber < Count; GroupNumber++)
        Destination->Bitmap[GroupNumber] = Source->Bitmap[GroupNumber];

    for (; GroupNumber < Size; GroupNumber++)
        Destination->Bitmap[GroupNumber] = 0;

    Destination->Reserved = 0;
    Destination->Count = Count;
    Destination->Size = Size;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeIsEqualAffinityEx(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2)
{
    PKAFFINITY_EX LargerAffinity;
    USHORT CommonCount;
    USHORT GroupNumber;

    if (Affinity1->Count >= Affinity2->Count)
    {
        CommonCount = Affinity2->Count;
        LargerAffinity = Affinity1;
    }
    else
    {
        CommonCount = Affinity1->Count;
        LargerAffinity = Affinity2;
    }

    for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
    {
        if (Affinity1->Bitmap[GroupNumber] != Affinity2->Bitmap[GroupNumber])
            return FALSE;
    }

    for (; GroupNumber < LargerAffinity->Count; GroupNumber++)
    {
        if (LargerAffinity->Bitmap[GroupNumber] != 0)
            return FALSE;
    }

    return TRUE;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeIsSingleGroupAffinityEx(
    _In_ PKAFFINITY_EX Affinity,
    _Out_opt_ PUSHORT Group)
{
    USHORT LocalGroup;
    USHORT GroupNumber;

    if (Group == NULL)
        Group = &LocalGroup;

    *Group = KAFFINITY_EX_STATIC_GROUPS;

    for (GroupNumber = 0; GroupNumber < Affinity->Count; GroupNumber++)
    {
        if (Affinity->Bitmap[GroupNumber] == 0)
            continue;

        if (*Group != KAFFINITY_EX_STATIC_GROUPS)
            return FALSE;

        *Group = GroupNumber;
    }

    return *Group != KAFFINITY_EX_STATIC_GROUPS;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeIsSubsetAffinityEx(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2)
{
    USHORT CommonCount;
    USHORT GroupNumber;

    CommonCount = min(Affinity1->Count, Affinity2->Count);

    for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
    {
        if ((Affinity1->Bitmap[GroupNumber] & ~Affinity2->Bitmap[GroupNumber]) != 0)
            return FALSE;
    }

    for (; GroupNumber < Affinity1->Count; GroupNumber++)
    {
        if (Affinity1->Bitmap[GroupNumber] != 0)
            return FALSE;
    }

    return TRUE;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeOrAffinityEx(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2,
    _Out_opt_ PKAFFINITY_EX Result)
{
    PKAFFINITY_EX LargerAffinity;
    KAFFINITY ProcessorMask;
    LOGICAL NonEmpty = FALSE;
    USHORT CommonCount;
    USHORT Count;
    USHORT GroupNumber;

    if (Result == NULL)
    {
        for (GroupNumber = 0; GroupNumber < Affinity1->Count; GroupNumber++)
        {
            if (Affinity1->Bitmap[GroupNumber] != 0)
                return TRUE;
        }

        for (GroupNumber = 0; GroupNumber < Affinity2->Count; GroupNumber++)
        {
            if (Affinity2->Bitmap[GroupNumber] != 0)
                return TRUE;
        }

        return FALSE;
    }

    if (Affinity1->Count >= Affinity2->Count)
    {
        Count = Affinity1->Count;
        CommonCount = Affinity2->Count;
        LargerAffinity = Affinity1;
    }
    else
    {
        Count = Affinity2->Count;
        CommonCount = Affinity1->Count;
        LargerAffinity = Affinity2;
    }

    if (Count > KAFFINITY_EX_INITIALIZED_GROUPS)
        Count = KAFFINITY_EX_INITIALIZED_GROUPS;
    if (CommonCount > Count)
        CommonCount = Count;

    Result->Count = Count;
    Result->Size = KAFFINITY_EX_INITIALIZED_GROUPS;
    Result->Reserved = 0;

    for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber] | Affinity2->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < Count; GroupNumber++)
    {
        ProcessorMask = LargerAffinity->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < KAFFINITY_EX_INITIALIZED_GROUPS; GroupNumber++)
        Result->Bitmap[GroupNumber] = 0;

    return NonEmpty;
}

/*
 * @implemented
 */
LOGICAL
NTAPI
KeOrAffinityEx2(
    _In_ PKAFFINITY_EX Affinity1,
    _In_ PKAFFINITY_EX Affinity2,
    _Inout_opt_ PKAFFINITY_EX Result)
{
    PKAFFINITY_EX LargerAffinity;
    KAFFINITY ProcessorMask;
    LOGICAL NonEmpty = FALSE;
    USHORT CommonCount;
    USHORT Count;
    USHORT Size;
    USHORT GroupNumber;

    if (Affinity1->Count >= Affinity2->Count)
    {
        Count = Affinity1->Count;
        CommonCount = Affinity2->Count;
        LargerAffinity = Affinity1;
    }
    else
    {
        Count = Affinity2->Count;
        CommonCount = Affinity1->Count;
        LargerAffinity = Affinity2;
    }

    if (Result == NULL)
    {
        for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
        {
            if ((Affinity1->Bitmap[GroupNumber] | Affinity2->Bitmap[GroupNumber]) != 0)
                return TRUE;
        }

        for (; GroupNumber < Count; GroupNumber++)
        {
            if (LargerAffinity->Bitmap[GroupNumber] != 0)
                return TRUE;
        }

        return FALSE;
    }

    Size = Result->Size;
    if (Count > Size)
        Count = Size;
    if (CommonCount > Size)
        CommonCount = Size;

    Result->Count = Count;
    Result->Size = Size;

    for (GroupNumber = 0; GroupNumber < CommonCount; GroupNumber++)
    {
        ProcessorMask = Affinity1->Bitmap[GroupNumber] | Affinity2->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    for (; GroupNumber < Count; GroupNumber++)
    {
        ProcessorMask = LargerAffinity->Bitmap[GroupNumber];
        Result->Bitmap[GroupNumber] = ProcessorMask;
        if (ProcessorMask != 0)
            NonEmpty = TRUE;
    }

    Result->Reserved = 0;

    for (; GroupNumber < Size; GroupNumber++)
        Result->Bitmap[GroupNumber] = 0;

    return NonEmpty;
}

/*
 * @implemented
 */
KAFFINITY
NTAPI
KeQueryGroupAffinity(
    _In_ USHORT GroupNumber)
{
    return KiQueryGroupOfProcessorSet(KeActiveProcessors.Bitmap, GroupNumber);
}

/*
 * @implemented
 */
ULONG
NTAPI
KeQueryActiveProcessorAffinity(
    _Out_ PKAFFINITY_EX Affinity)
{
    USHORT Groups = KeQueryActiveGroupCount();
    USHORT Group;

    KeInitializeAffinityEx(Affinity);
    ASSERT(Groups <= Affinity->Size);
    for (Group = 0; (Group < Groups) && (Group < Affinity->Size); Group++)
        Affinity->Bitmap[Group] = KeQueryGroupAffinity(Group);
    Affinity->Count = max(Group, 1);

    return KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KeQueryActiveProcessorAffinity2(
    _Out_ PGROUP_AFFINITY GroupAffinities,
    _Inout_ PUSHORT Count)
{
    USHORT Groups = KeQueryActiveGroupCount();
    USHORT Group;

    if (Count == NULL)
        return STATUS_INVALID_PARAMETER;

    if ((GroupAffinities == NULL) || (*Count < Groups))
    {
        *Count = Groups;
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(GroupAffinities, Groups * sizeof(GROUP_AFFINITY));
    for (Group = 0; Group < Groups; Group++)
    {
        GroupAffinities[Group].Mask = KeQueryGroupAffinity(Group);
        GroupAffinities[Group].Group = Group;
    }
    *Count = Groups;

    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
KAFFINITY
NTAPI
KeQueryGroupAffinityEx(
    _In_ PKAFFINITY_EX Affinity,
    _In_ USHORT GroupNumber)
{
    if (GroupNumber >= Affinity->Count)
        return 0;

    return Affinity->Bitmap[GroupNumber];
}

static
KAFFINITY
KiQueryNodeGroupMask(USHORT NodeNumber, USHORT Group)
{
    KAFFINITY Active = KeQueryGroupAffinity(Group);
    KAFFINITY Mask = 0;
    ULONG Base = (ULONG)Group * KiMaximumGroupSize;

    if (KeNumberNodes <= 1)
        return Active;

    while (Active)
    {
        ULONG Bit = RtlFindLeastSignificantBit((ULONGLONG)Active);
        KAFFINITY Member = (KAFFINITY)1 << Bit;
        PKPRCB Prcb = KiProcessorBlock[Base + Bit];
        if (Prcb && Prcb->ParentNode == KeNodeBlock[NodeNumber])
            Mask |= Member;
        Active &= ~Member;
    }
    return Mask;
}

VOID
NTAPI
KeQueryNodeActiveAffinity(
    _In_ USHORT NodeNumber,
    _Out_opt_ PGROUP_AFFINITY Affinity,
    _Out_opt_ PUSHORT Count)
{
    GROUP_AFFINITY Primary = {0};
    USHORT PrimaryCount = 0;
    USHORT Group;

    if (NodeNumber <= KeQueryHighestNodeNumber())
    {
        for (Group = 0; Group < KeQueryActiveGroupCount(); ++Group)
        {
            KAFFINITY Mask = KiQueryNodeGroupMask(NodeNumber, Group);
            USHORT Members = (USHORT)RtlNumberOfSetBitsUlongPtr(Mask);
            if (Members > PrimaryCount)
            {
                PrimaryCount = Members;
                Primary.Group = Group;
                Primary.Mask = Mask;
            }
        }
    }
    if (Affinity) *Affinity = Primary;
    if (Count) *Count = PrimaryCount;
}

NTSTATUS
NTAPI
KeQueryNodeActiveAffinity2(
    _In_ USHORT NodeNumber,
    _Out_writes_to_opt_(GroupAffinitiesCount, *GroupAffinitiesRequired) PGROUP_AFFINITY GroupAffinities,
    _In_ USHORT GroupAffinitiesCount,
    _Out_ PUSHORT GroupAffinitiesRequired)
{
    USHORT Required = 0, Group;
    USHORT Groups = KeQueryActiveGroupCount();

    if (!GroupAffinitiesRequired || NodeNumber > KeQueryHighestNodeNumber())
        return STATUS_INVALID_PARAMETER;

    for (Group = 0; Group < Groups; ++Group)
    {
        KAFFINITY Mask = KiQueryNodeGroupMask(NodeNumber, Group);
        if (Mask)
        {
            if (GroupAffinities && Required < GroupAffinitiesCount)
            {
                RtlZeroMemory(&GroupAffinities[Required], sizeof(GROUP_AFFINITY));
                GroupAffinities[Required].Group = Group;
                GroupAffinities[Required].Mask = Mask;
            }
            ++Required;
        }
    }
    *GroupAffinitiesRequired = Required;
    if (Required && (!GroupAffinities || GroupAffinitiesCount < Required))
        return STATUS_BUFFER_TOO_SMALL;
    return STATUS_SUCCESS;
}

ULONG
NTAPI
KeQueryNodeActiveProcessorCount(
    _In_ USHORT NodeNumber)
{
    USHORT Group;
    ULONG Count = 0;

    if (NodeNumber <= KeQueryHighestNodeNumber())
        for (Group = 0; Group < KeQueryActiveGroupCount(); ++Group)
            Count += RtlNumberOfSetBitsUlongPtr(KiQueryNodeGroupMask(NodeNumber, Group));
    return Count;
}

/*
 * @implemented
 */
USHORT
NTAPI
KeQueryNodeMaximumProcessorCount(
    _In_ USHORT NodeNumber)
{
    if (NodeNumber != 0)
        return 0;

    return (USHORT)KeQueryMaximumProcessorCount();
}

/*
 * @implemented
 */
PKPRCB
NTAPI
KeQueryPrcbAddress(
    _In_ ULONG Number)
{
    if (Number >= KeProcessorCount)
        return NULL;

    return KiProcessorBlock[Number];
}

/* Sampled once at boot: the relationship query runs up to DISPATCH_LEVEL and cannot visit each processor */
static PKI_CACHE_RECORD KiProcessorCaches;
static ULONG KiProcessorCacheCount;
static KI_PROCESSOR_DOMAINS KiProcessorDomains;

CODE_SEG("INIT")
static
VOID
KiAddProcessorDomain(
    _In_ KI_TOPOLOGY_LEVEL Level,
    _In_ KAFFINITY Set)
{
    ULONG Index;

    ASSERT(Set != 0);

    for (Index = 0; Index < KiProcessorDomains.Count[Level]; Index++)
    {
        if (KiProcessorDomains.Sets[Level][Index] == Set)
            return;
    }

    ASSERT(KiProcessorDomains.Count[Level] < MAXIMUM_PROCESSORS);
    if (KiProcessorDomains.Count[Level] < MAXIMUM_PROCESSORS)
        KiProcessorDomains.Sets[Level][KiProcessorDomains.Count[Level]++] = Set;
}

/* A level the architecture does not describe: a core is a processor's SMT set, a module a core, a die a package */
CODE_SEG("INIT")
static
VOID
KiCompleteProcessorDomains(
    _In_reads_opt_(PackageCount) PKAFFINITY Packages,
    _In_ ULONG PackageCount)
{
    /* TODO: the domain records describe only the first word of processors */
    KAFFINITY Active = KeActiveProcessors.Bitmap[0];
    PKPRCB Prcb;
    ULONG Index;

    if (KiProcessorDomains.Count[KiTopologyCore] == 0)
    {
        for (Index = 0; Index < min(KeProcessorCount, MAXIMUM_PROCESSORS); Index++)
        {
            Prcb = KiProcessorBlock[Index];
            if ((Prcb == NULL) || !(Active & Prcb->SetMember))
                continue;

            KiAddProcessorDomain(KiTopologyCore,
                                 ((KAFFINITY)Prcb->MultiThreadProcessorSet & Active) | Prcb->SetMember);
        }
    }

    if (KiProcessorDomains.Count[KiTopologyPackage] == 0)
    {
        for (Index = 0; Index < PackageCount; Index++)
        {
            if (Packages[Index] & Active)
                KiAddProcessorDomain(KiTopologyPackage, Packages[Index] & Active);
        }

        if (KiProcessorDomains.Count[KiTopologyPackage] == 0)
            KiAddProcessorDomain(KiTopologyPackage, Active);
    }

    if (KiProcessorDomains.Count[KiTopologyModule] == 0)
    {
        RtlCopyMemory(KiProcessorDomains.Sets[KiTopologyModule],
                      KiProcessorDomains.Sets[KiTopologyCore],
                      sizeof(KiProcessorDomains.Sets[KiTopologyCore]));
        KiProcessorDomains.Count[KiTopologyModule] = KiProcessorDomains.Count[KiTopologyCore];
    }

    if (KiProcessorDomains.Count[KiTopologyDie] == 0)
    {
        RtlCopyMemory(KiProcessorDomains.Sets[KiTopologyDie],
                      KiProcessorDomains.Sets[KiTopologyPackage],
                      sizeof(KiProcessorDomains.Sets[KiTopologyPackage]));
        KiProcessorDomains.Count[KiTopologyDie] = KiProcessorDomains.Count[KiTopologyPackage];
    }

#if DBG
    {
        KAFFINITY Seen;
        ULONG Level;

        for (Level = 0; Level < KiTopologyLevels; Level++)
        {
            Seen = 0;
            for (Index = 0; Index < KiProcessorDomains.Count[Level]; Index++)
            {
                ASSERT((Seen & KiProcessorDomains.Sets[Level][Index]) == 0);
                Seen |= KiProcessorDomains.Sets[Level][Index];
            }
            ASSERT(Seen == Active);
        }
    }
#endif
}

CODE_SEG("INIT")
VOID
NTAPI
KiCaptureProcessorTopology(VOID)
{
    PKI_CACHE_RECORD Records;
    PKAFFINITY Packages = NULL;
    ULONG Count = 0, Sets = 0;

    PAGED_CODE();

    Records = ExAllocatePoolWithTag(PagedPool,
                                    (KI_MAX_CACHE_RECORDS * sizeof(KI_CACHE_RECORD)) +
                                    (MAXIMUM_PROCESSORS * sizeof(KAFFINITY)),
                                    TAG_KE_CACHE);
    if (Records != NULL)
    {
        Packages = (PKAFFINITY)(Records + KI_MAX_CACHE_RECORDS);
        KiQueryProcessorTopology(Records, KI_MAX_CACHE_RECORDS, &Count, Packages, MAXIMUM_PROCESSORS, &Sets);
    }

    if (Count != 0)
    {
        KiProcessorCaches = ExAllocatePoolWithTag(NonPagedPoolNx,
                                                  Count * sizeof(KI_CACHE_RECORD),
                                                  TAG_KE_CACHE);
        if (KiProcessorCaches != NULL)
        {
            RtlCopyMemory(KiProcessorCaches, Records, Count * sizeof(KI_CACHE_RECORD));
            KiProcessorCacheCount = Count;
        }
    }

    KiQueryProcessorDomains(&KiProcessorDomains);
    KiCompleteProcessorDomains(Packages, Sets);

    if (Records != NULL)
        ExFreePoolWithTag(Records, TAG_KE_CACHE);
}

static
VOID
KiAppendDomainRecords(
    _Out_writes_bytes_opt_(_Inexpressible_("sized by the caller")) PUCHAR Buffer,
    _Inout_ PULONG Offset,
    _In_ LOGICAL_PROCESSOR_RELATIONSHIP Relationship,
    _In_ KI_TOPOLOGY_LEVEL Level,
    _In_ KAFFINITY Filter)
{
    const ULONG Size = FIELD_OFFSET(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor.GroupMask) + sizeof(GROUP_AFFINITY);
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Record;
    KAFFINITY Set;
    ULONG Index;

    for (Index = 0; Index < KiProcessorDomains.Count[Level]; Index++)
    {
        Set = KiProcessorDomains.Sets[Level][Index];
        if (!(Set & Filter))
            continue;

        if (Buffer != NULL)
        {
            Record = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(Buffer + *Offset);
            RtlZeroMemory(Record, Size);
            Record->Relationship = Relationship;
            Record->Size = Size;
            Record->Processor.Flags = ((Level == KiTopologyCore) && ((Set & (Set - 1)) != 0)) ? LTP_PC_SMT : 0;
            Record->Processor.EfficiencyClass =
                (Level == KiTopologyCore) ? KiProcessorBlock[(UCHAR)RtlFindLeastSignificantBit((ULONGLONG)Set)]->PowerState.ArchitecturalEfficiencyClass : 0;
            Record->Processor.GroupCount = 1;
            Record->Processor.GroupMask[0].Mask = Set;
            Record->Processor.GroupMask[0].Group = 0;
        }

        *Offset += Size;
    }
}

static
VOID
KiAppendCacheRecords(
    _Out_writes_bytes_opt_(_Inexpressible_("sized by the caller")) PUCHAR Buffer,
    _Inout_ PULONG Offset,
    _In_ KAFFINITY Filter)
{
    const ULONG Size = FIELD_OFFSET(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Cache) + sizeof(CACHE_RELATIONSHIP);
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Record;
    PKI_CACHE_RECORD Cache;
    ULONG Index;

    for (Index = 0; Index < KiProcessorCacheCount; Index++)
    {
        Cache = &KiProcessorCaches[Index];
        if (!(Cache->ProcessorSet & Filter))
            continue;

        if (Buffer != NULL)
        {
            Record = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(Buffer + *Offset);
            RtlZeroMemory(Record, Size);
            Record->Relationship = RelationCache;
            Record->Size = Size;
            Record->Cache.Level = Cache->Descriptor.Level;
            Record->Cache.Associativity = Cache->Descriptor.Associativity;
            Record->Cache.LineSize = Cache->Descriptor.LineSize;
            Record->Cache.CacheSize = Cache->Descriptor.Size;
            Record->Cache.Type = Cache->Descriptor.Type;
            Record->Cache.GroupCount = 1;
            Record->Cache.GroupMask.Mask = Cache->ProcessorSet & KeActiveProcessors.Bitmap[0];
            Record->Cache.GroupMask.Group = 0;
        }

        *Offset += Size;
    }
}

static
VOID
KiAppendNumaRecords(
    _Out_writes_bytes_opt_(_Inexpressible_("sized by the caller")) PUCHAR Buffer,
    _Inout_ PULONG Offset,
    _In_ KAFFINITY Filter)
{
    const ULONG Size = FIELD_OFFSET(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, NumaNode) + sizeof(NUMA_NODE_RELATIONSHIP);
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Record;
    USHORT HighestNode = KeQueryHighestNodeNumber();
    GROUP_AFFINITY Affinity;
    USHORT Node;

    for (Node = 0; Node <= HighestNode; Node++)
    {
        KeQueryNodeActiveAffinity(Node, &Affinity, NULL);
        if (!(Affinity.Mask & Filter))
            continue;

        if (Buffer != NULL)
        {
            Record = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(Buffer + *Offset);
            RtlZeroMemory(Record, Size);
            Record->Relationship = RelationNumaNode;
            Record->Size = Size;
            Record->NumaNode.NodeNumber = Node;
            Record->NumaNode.GroupCount = 1;
            Record->NumaNode.GroupMask.Mask = Affinity.Mask;
            Record->NumaNode.GroupMask.Group = Affinity.Group;
        }

        *Offset += Size;
    }
}

static
VOID
KiAppendGroupRecord(
    _Out_writes_bytes_opt_(_Inexpressible_("sized by the caller")) PUCHAR Buffer,
    _Inout_ PULONG Offset)
{
    const USHORT Groups = KeQueryActiveGroupCount();
    const ULONG Size = FIELD_OFFSET(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Group.GroupInfo) +
                       Groups * sizeof(PROCESSOR_GROUP_INFO);
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Record;
    USHORT Group;

    if (Buffer != NULL)
    {
        Record = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(Buffer + *Offset);
        RtlZeroMemory(Record, Size);
        Record->Relationship = RelationGroup;
        Record->Size = Size;
        Record->Group.MaximumGroupCount = KeQueryMaximumGroupCount();
        Record->Group.ActiveGroupCount = Groups;
        for (Group = 0; Group < Groups; Group++)
        {
            Record->Group.GroupInfo[Group].MaximumProcessorCount = (UCHAR)KeQueryMaximumProcessorCountEx(Group);
            Record->Group.GroupInfo[Group].ActiveProcessorCount = (UCHAR)KeQueryActiveProcessorCountEx(Group);
            Record->Group.GroupInfo[Group].ActiveProcessorMask = KeQueryGroupAffinity(Group);
        }
    }

    *Offset += Size;
}

/* Every relationship of one kind, or of all of them; RelationAll leaves out the dies, as Windows 11 does */
static
ULONG
KiAppendProcessorRelationships(
    _In_ LOGICAL_PROCESSOR_RELATIONSHIP RelationshipType,
    _In_ KAFFINITY Filter,
    _Out_writes_bytes_opt_(_Inexpressible_("sized by the caller")) PUCHAR Buffer)
{
    BOOLEAN All = (RelationshipType == RelationAll);
    ULONG Offset = 0;

    if (All || (RelationshipType == RelationProcessorCore))
        KiAppendDomainRecords(Buffer, &Offset, RelationProcessorCore, KiTopologyCore, Filter);
    if (All || (RelationshipType == RelationProcessorModule))
        KiAppendDomainRecords(Buffer, &Offset, RelationProcessorModule, KiTopologyModule, Filter);
    if (RelationshipType == RelationProcessorDie)
        KiAppendDomainRecords(Buffer, &Offset, RelationProcessorDie, KiTopologyDie, Filter);
    if (All || (RelationshipType == RelationProcessorPackage))
        KiAppendDomainRecords(Buffer, &Offset, RelationProcessorPackage, KiTopologyPackage, Filter);
    if (All || (RelationshipType == RelationCache))
        KiAppendCacheRecords(Buffer, &Offset, Filter);
    if (All || (RelationshipType == RelationNumaNode) || (RelationshipType == RelationNumaNodeEx))
        KiAppendNumaRecords(Buffer, &Offset, Filter);
    if (All || (RelationshipType == RelationGroup))
        KiAppendGroupRecord(Buffer, &Offset);

    return Offset;
}

/*
 * @implemented
 *
 * Builds the SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX records describing the
 * single-group topology, honoring the length-probe protocol.
 */
NTSTATUS
NTAPI
KeQueryLogicalProcessorRelationship(
    _In_opt_ PPROCESSOR_NUMBER ProcessorNumber,
    _In_ LOGICAL_PROCESSOR_RELATIONSHIP RelationshipType,
    _Out_writes_bytes_opt_(*Length) PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Information,
    _Inout_ PULONG Length)
{
    KAFFINITY ActiveMask = KeActiveProcessors.Bitmap[0];
    KAFFINITY Filter = ActiveMask;
    ULONG RequiredLength;

    if (Length == NULL)
        return STATUS_INVALID_PARAMETER;

    ASSERT(KiProcessorDomains.Count[KiTopologyPackage] != 0);

    /* An explicit processor restricts the records to the ones that include it. */
    if (ProcessorNumber != NULL)
    {
        if ((ProcessorNumber->Group != 0) ||
            (ProcessorNumber->Number >= (8 * sizeof(KAFFINITY))) ||
            !((ActiveMask >> ProcessorNumber->Number) & 1))
        {
            return STATUS_INVALID_PARAMETER;
        }

        Filter = (KAFFINITY)1 << ProcessorNumber->Number;
    }

    RequiredLength = KiAppendProcessorRelationships(RelationshipType, Filter, NULL);
    if ((Information == NULL) || (*Length < RequiredLength))
    {
        *Length = RequiredLength;
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    *Length = KiAppendProcessorRelationships(RelationshipType, Filter, (PUCHAR)Information);
    ASSERT(*Length == RequiredLength);
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
VOID
NTAPI
KeSetSystemGroupAffinityThread(
    _In_ PGROUP_AFFINITY Affinity,
    _Out_opt_ PGROUP_AFFINITY PreviousAffinity)
{
    GROUP_AFFINITY Previous;

    RtlZeroMemory(&Previous, sizeof(Previous));

    /* FIXME: the documentation does not say what a mask naming a processor that is not active does; here it changes nothing */
    if ((Affinity->Group < KeQueryActiveGroupCount()) &&
        (Affinity->Mask != 0) &&
        ((Affinity->Mask & ~KeQueryGroupAffinity(Affinity->Group)) == 0))
    {
        KiSetSystemGroupAffinityThread(Affinity->Group, Affinity->Mask, &Previous);
    }

    if (PreviousAffinity != NULL)
        *PreviousAffinity = Previous;
}

/*
 * @implemented
 */
VOID
NTAPI
KeRevertToUserGroupAffinityThread(
    _In_ PGROUP_AFFINITY PreviousAffinity)
{
    KAFFINITY Mask = PreviousAffinity->Mask;

    /* A region that names no active processor is not restored: the thread goes back to its own affinity */
    if ((PreviousAffinity->Group >= KeQueryActiveGroupCount()) ||
        ((Mask & KeQueryGroupAffinity(PreviousAffinity->Group)) == 0))
    {
        Mask = 0;
    }

    KiRevertToUserGroupAffinityThread(PreviousAffinity->Group, Mask);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KeSetSelectedCpuSetsThread(
    _Inout_ PKTHREAD Thread,
    _In_ ULONG CpuSetCount,
    _In_reads_(CpuSetCount) PULONG64 CpuSetMasks)
{
    KI_PROCESSOR_SET Affinity;
    KAFFINITY Selected;
    KIRQL OldIrql;
    ULONG i;

    if (Thread == NULL)
        return STATUS_INVALID_PARAMETER;

    if ((CpuSetCount != 0) && (CpuSetMasks == NULL))
        return STATUS_INVALID_PARAMETER;

    /* TODO: a selection can only name processors of group 0 */
    for (i = 1; i < CpuSetCount; i++)
    {
        if (CpuSetMasks[i] != 0)
            return STATUS_NOT_SUPPORTED;
    }

    Selected = (CpuSetCount != 0) ? (KAFFINITY)CpuSetMasks[0] : 0;
    if ((Selected & ~KeQueryGroupAffinity(0)) != 0)
        return STATUS_INVALID_PARAMETER;

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    KiCopyProcessorSet(Affinity, KiThreadUserAffinity(Thread));
    if ((KiQueryGroupOfProcessorSet(Affinity, 0) & Selected) != 0)
    {
        Selected &= KiQueryGroupOfProcessorSet(Affinity, 0);
        KiClearProcessorSet(Affinity);
        KiAssignGroupOfProcessorSet(Affinity, 0, Selected);
    }

    if (!Thread->SystemAffinityActive)
        KiSetAffinityThread(Thread, Affinity);

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
KHETERO_CPU_POLICY
NTAPI
KeQueryHeteroCpuPolicyThread(
    _In_ PKTHREAD Thread,
    _In_ LOGICAL UserPolicy)
{
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(UserPolicy);

    return KHeteroCpuPolicyDynamic;
}

/*
 * @implemented
 */
KHETERO_CPU_POLICY
NTAPI
KeSetHeteroCpuPolicyThread(
    _Inout_ PKTHREAD Thread,
    _In_ KHETERO_CPU_POLICY Policy,
    _In_ LOGICAL Reset)
{
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Policy);
    UNREFERENCED_PARAMETER(Reset);

    return KHeteroCpuPolicyDynamic;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KeSetTargetProcessorDpcEx(
    _Inout_ PKDPC Dpc,
    _In_ PPROCESSOR_NUMBER ProcNumber)
{
    ULONG Index = KeGetProcessorIndexFromNumber(ProcNumber);

    if (Index == INVALID_PROCESSOR_INDEX)
        return STATUS_INVALID_PARAMETER;

    /* A DPC already queued keeps the target it has, as with KeSetTargetProcessorDpc */
    if (Dpc->DpcData == NULL)
        KiSetTargetProcessorDpc(Dpc, Index);
    return STATUS_SUCCESS;
}

#if (NTDDI_VERSION >= NTDDI_WINBLUE)

/*
 * @implemented
 */
BOOLEAN
NTAPI
KeSetTimer2(
    _Inout_ PKTIMER Timer,
    _In_ LARGE_INTEGER DueTime,
    _In_ LONGLONG Period,
    _In_opt_ PEXT_SET_PARAMETERS Parameters)
{
    /* Coalescing tolerance / no-wake hints are advisory and ignored here. */
    UNREFERENCED_PARAMETER(Parameters);

    return KeSetTimerEx(Timer, DueTime, KiExtTimerPeriodToMilliseconds(Period), NULL);
}

#endif /* NTDDI_VERSION >= NTDDI_WINBLUE */

/*
 * @implemented
 */
ULONG64
NTAPI
KeQueryTotalCycleTimeProcess(
    _Inout_ PKPROCESS Process,
    _Out_ PULONG64 CycleTimeStamp)
{
    if (CycleTimeStamp != NULL)
        *CycleTimeStamp = (ULONG64)KeQueryPerformanceCounter(NULL).QuadPart;

    return (ULONG64)InterlockedCompareExchange64((PLONG64)&Process->CycleTime, 0, 0);
}

static
VOID
NTAPI
KiChargeRunningThreadDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKTHREAD Thread = SystemArgument1;
    PKPRCB Prcb;
    BOOLEAN Enabled;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument2);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(DeferredContext != NULL);
    ASSERT(Thread != NULL);

    Enabled = KeDisableInterrupts();
    Prcb = KeGetCurrentPrcb();
    if (Prcb->CurrentThread == Thread)
        KiChargeThreadCycleTime(Prcb, Thread);
    KeRestoreInterrupts(Enabled);

    KeSetEvent(DeferredContext, IO_NO_INCREMENT, FALSE);
}

/*
 * @implemented
 */
ULONG64
NTAPI
KeQueryTotalCycleTimeThread(
    _Inout_ PKTHREAD Thread,
    _Out_ PULONG64 CycleTimeStamp)
{
    KEVENT Done;
    KDPC Dpc;
    BOOLEAN Enabled;
    ULONG Processor;

    ASSERT(CycleTimeStamp != NULL);

    /* FIXME: above APC_LEVEL the turn another processor is running is not counted */
    if (Thread == KeGetCurrentThread())
    {
        Enabled = KeDisableInterrupts();
        KiChargeThreadCycleTime(KeGetCurrentPrcb(), Thread);
        KeRestoreInterrupts(Enabled);
    }
    else if (KeGetCurrentIrql() <= APC_LEVEL &&
             ReadUCharAcquire(&Thread->State) == Running)
    {
        /* The turn in progress is only charged on the thread's own processor */
        Processor = Thread->NextProcessor;
        ASSERT(Processor < (ULONG)KeNumberProcessors);
        KeInitializeEvent(&Done, NotificationEvent, FALSE);
        KeInitializeDpc(&Dpc, KiChargeRunningThreadDpc, &Done);
        KeSetTargetProcessorDpc(&Dpc, (CCHAR)Processor);
        KeSetImportanceDpc(&Dpc, HighImportance);
        KeInsertQueueDpc(&Dpc, Thread, NULL);
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
    }

    *CycleTimeStamp = KiReadCycleCounter();

    return (ULONG64)InterlockedCompareExchange64((PLONG64)&Thread->CycleTime, 0, 0);
}

/*
 * @implemented
 */
ULONGLONG
NTAPI
KeQueryUnbiasedInterruptTime(VOID)
{
    /* Without connected-standby bias tracking, unbiased == interrupt time. */
    return KeQueryInterruptTime() - SharedUserData->InterruptTimeBias;
}

/*
 * @implemented
 */
ULONG64
NTAPI
KeQueryUnbiasedInterruptTimePrecise(
    _Out_ PULONG64 QpcTimeStamp)
{
    return KiQueryInterruptTimePrecise(QpcTimeStamp, TRUE);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KeQueryAuxiliaryCounterFrequency(
    _Out_opt_ PULONG64 AuxiliaryCounterFrequency)
{
    /* No dedicated auxiliary counter for cross-timestamping is exposed. */
    if (AuxiliaryCounterFrequency != NULL)
        *AuxiliaryCounterFrequency = 0;

    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
KeConvertAuxiliaryCounterToPerformanceCounter(
    _In_ ULONG64 AuxiliaryCounterValue,
    _Out_ PULONG64 PerformanceCounterValue,
    _Out_opt_ PULONG64 ConversionError)
{
    UNREFERENCED_PARAMETER(AuxiliaryCounterValue);

    if (PerformanceCounterValue != NULL)
        *PerformanceCounterValue = 0;
    if (ConversionError != NULL)
        *ConversionError = 0;

    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
KeConvertPerformanceCounterToAuxiliaryCounter(
    _In_ ULONG64 PerformanceCounterValue,
    _Out_ PULONG64 AuxiliaryCounterValue,
    _Out_opt_ PULONG64 ConversionError)
{
    UNREFERENCED_PARAMETER(PerformanceCounterValue);

    if (AuxiliaryCounterValue != NULL)
        *AuxiliaryCounterValue = 0;
    if (ConversionError != NULL)
        *ConversionError = 0;

    return STATUS_NOT_SUPPORTED;
}
