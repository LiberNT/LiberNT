/*
 * PROJECT:     LiberNT Session Manager tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Verify the ACLs and live allocations from Session Manager initialization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <smss.h>

extern PISECURITY_DESCRIPTOR SmpApiPortSecurityDescriptor, SmpKnownDllsSecurityDescriptor;
extern PISECURITY_DESCRIPTOR SmpPrimarySecurityDescriptor, SmpLiberalSecurityDescriptor;
NTSTATUS NTAPI SmpSaveRegistryValue(PLIST_ENTRY List, PWSTR Name, PWSTR Value, BOOLEAN CheckDuplicates);

typedef struct _SMP_ALLOCATION_SET
{
    PVOID Blocks[32];
    ULONG Count;
} SMP_ALLOCATION_SET;

static BOOLEAN
SmpSnapshotHeap(SMP_ALLOCATION_SET *Set)
{
    RTL_HEAP_WALK_ENTRY Entry = {0};
    NTSTATUS Status;

    Set->Count = 0;
    while ((Status = RtlWalkHeap(SmpHeap, &Entry)) == STATUS_SUCCESS)
    {
        if (!(Entry.Flags & RTL_HEAP_ENTRY_BUSY))
            continue;
        if (Set->Count == RTL_NUMBER_OF(Set->Blocks))
            return FALSE;
        Set->Blocks[Set->Count++] = Entry.DataAddress;
    }
    return Status == STATUS_NO_MORE_ENTRIES;
}

static BOOLEAN
SmpContainsBlock(const SMP_ALLOCATION_SET *Set, PVOID Block)
{
    ULONG Index;

    for (Index = 0; Index < Set->Count; ++Index)
    {
        if (Set->Blocks[Index] == Block)
            return TRUE;
    }
    return FALSE;
}

static NTSTATUS
SmpCheckValueReplacement(VOID)
{
    SMP_ALLOCATION_SET Before, After;
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"new");
    RTL_HEAP_PARAMETERS Parameters = {0};
    LIST_ENTRY List;
    PSMP_REGISTRY_VALUE Entry;
    HANDLE Limited;
    PPEB Peb = NtCurrentPeb();
    NTSTATUS Status;

    InitializeListHead(&List);
    if (SmpSaveRegistryValue(&List, L"Windows", L"old", TRUE) != STATUS_SUCCESS ||
        IsListEmpty(&List) || !SmpSnapshotHeap(&Before))
    {
        return STATUS_UNSUCCESSFUL;
    }
    Entry = CONTAINING_RECORD(List.Flink, SMP_REGISTRY_VALUE, Entry);
    if (SmpSaveRegistryValue(&List, L"WINDOWS", L"old", TRUE) != STATUS_OBJECT_NAME_EXISTS ||
        SmpSaveRegistryValue(&List, L"Windows", L"new", TRUE) != STATUS_SUCCESS ||
        List.Flink != &Entry->Entry || List.Blink != List.Flink ||
        !RtlEqualUnicodeString(&Entry->Value, &Expected, FALSE) ||
        !SmpSnapshotHeap(&After))
    {
        return STATUS_REGISTRY_CORRUPT;
    }
    if (After.Count != Before.Count)
        return STATUS_HEAP_CORRUPTION;

    Parameters.Length = sizeof(Parameters);
    Parameters.MaximumAllocationSize = sizeof(WCHAR);
    Limited = RtlCreateHeap(HEAP_GROWABLE, NULL, 0, 0, NULL, &Parameters);
    if (!Limited)
        return STATUS_NO_MEMORY;
    Peb->ProcessHeap = Limited;
    Status = SmpSaveRegistryValue(&List, L"Windows", L"replacement", TRUE);
    Peb->ProcessHeap = SmpHeap;
    if (RtlDestroyHeap(Limited) || Status != STATUS_NO_MEMORY || List.Flink != &Entry->Entry ||
        List.Blink != List.Flink || !RtlEqualUnicodeString(&Entry->Value, &Expected, FALSE))
    {
        return STATUS_REGISTRY_CORRUPT;
    }

    if (SmpSaveRegistryValue(&List, L"Windows", NULL, TRUE) != STATUS_SUCCESS ||
        Entry->Value.Length || Entry->Value.MaximumLength || Entry->Value.Buffer)
    {
        return STATUS_INVALID_PARAMETER;
    }
    RemoveEntryList(&Entry->Entry);
    if (!RtlFreeHeap(SmpHeap, 0, Entry))
        return STATUS_UNSUCCESSFUL;
    return STATUS_SUCCESS;
}

static BOOLEAN
SmpCheckSaclAllocationFailure(VOID)
{
    RTL_HEAP_PARAMETERS Parameters = {0};
    HANDLE Limited;
    NTSTATUS Status;
    BOOLEAN Passed;

    /* Reject even the smallest ACL without exhausting the process heap. */
    Parameters.Length = sizeof(Parameters);
    Parameters.MaximumAllocationSize = sizeof(ACL) - 1;
    Limited = RtlCreateHeap(HEAP_GROWABLE, NULL, 0, 0, NULL, &Parameters);
    if (!Limited)
        return FALSE;
    SmpHeap = Limited;
    Status = SmpCreateSecurityDescriptors(TRUE);
    SmpHeap = RtlGetProcessHeap();
    Passed = Status == STATUS_NO_MEMORY && SmpApiPortSecurityDescriptor &&
             !(SmpApiPortSecurityDescriptor->Control & SE_SACL_PRESENT) && !SmpApiPortSecurityDescriptor->Sacl;
    return !RtlDestroyHeap(Limited) && Passed;
}

NTSTATUS
CheckSessionSecurity(VOID)
{
    SMP_ALLOCATION_SET Before, After;
    PACL Lists[5];
    const ULONG Counts[] = {2, 1, 10, 11, 7};
    PSYSTEM_MANDATORY_LABEL_ACE Label;
    PSID Sid;
    ULONG Index;
    NTSTATUS Status;

    SmpHeap = RtlGetProcessHeap();
    if (!SmpSnapshotHeap(&Before))
        return STATUS_INVALID_HANDLE;
    Status = SmpCheckValueReplacement();
    if (!NT_SUCCESS(Status))
        return Status;
    if (!SmpCheckSaclAllocationFailure())
        return STATUS_INVALID_SECURITY_DESCR;
    Status = SmpCreateSecurityDescriptors(TRUE);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!SmpApiPortSecurityDescriptor || !SmpKnownDllsSecurityDescriptor ||
        !SmpPrimarySecurityDescriptor || !SmpLiberalSecurityDescriptor || !SmpSnapshotHeap(&After))
    {
        return STATUS_INVALID_SECURITY_DESCR;
    }

    Lists[0] = SmpApiPortSecurityDescriptor->Dacl;
    Lists[1] = SmpApiPortSecurityDescriptor->Sacl;
    Lists[2] = SmpKnownDllsSecurityDescriptor->Dacl;
    Lists[3] = SmpPrimarySecurityDescriptor->Dacl;
    Lists[4] = SmpLiberalSecurityDescriptor->Dacl;
    C_ASSERT(RTL_NUMBER_OF(Lists) == RTL_NUMBER_OF(Counts));
    for (Index = 0; Index < RTL_NUMBER_OF(Lists); ++Index)
    {
        if (!SmpContainsBlock(&After, Lists[Index]) || SmpContainsBlock(&Before, Lists[Index]) ||
            !RtlValidAcl(Lists[Index]) || Lists[Index]->AceCount != Counts[Index])
        {
            return STATUS_INVALID_ACL;
        }
    }
    if (!NT_SUCCESS(RtlGetAce(Lists[1], 0, (PVOID *)&Label)) ||
        Label->Header.AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE ||
        Label->Mask != SYSTEM_MANDATORY_LABEL_NO_WRITE_UP)
    {
        return STATUS_INVALID_SECURITY_DESCR;
    }
    Sid = &Label->SidStart;
    if (!RtlValidSid(Sid) || RtlLengthSid(Sid) != sizeof(SID))
        return STATUS_INVALID_SECURITY_DESCR;
    for (Index = 0; Index < Before.Count; ++Index)
    {
        if (!SmpContainsBlock(&After, Before.Blocks[Index]))
            return STATUS_HEAP_CORRUPTION;
    }
    /* The ACE contains a copy. No new standalone label SID should survive. */
    for (Index = 0; Index < After.Count; ++Index)
    {
        PVOID Block = After.Blocks[Index];

        if (!SmpContainsBlock(&Before, Block) && RtlSizeHeap(SmpHeap, 0, Block) == sizeof(SID) &&
            !memcmp(Block, Sid, sizeof(SID)))
        {
            return STATUS_INVALID_SID;
        }
    }
    return After.Count == Before.Count + RTL_NUMBER_OF(Lists) ? STATUS_SUCCESS : STATUS_INTERNAL_ERROR;
}
