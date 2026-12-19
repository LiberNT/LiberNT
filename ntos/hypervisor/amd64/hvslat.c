/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intel extended page tables and AMD nested page tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "hvslat.h"
#include "intel/vmx_cpufunc.h"
#include "intel/ept.h"
#include "amd/npt.h"

#define HV_SLAT_LEVELS 4
#define HV_SLAT_ENTRIES 512
#define HV_SLAT_ADDRESS_MASK 0x000FFFFFFFFFF000ULL
#define HV_SLAT_LARGE (1ULL << 7)

#define HV_EPT_READ 1ULL
#define HV_EPT_WRITE 2ULL
#define HV_EPT_EXECUTE 4ULL
/* Write back whatever the guest asks for, which is right for memory that only processors use */
#define HV_EPT_WRITE_BACK ((6ULL << 3) | (1ULL << 6))
#define HV_EPT_TABLE (HV_EPT_READ | HV_EPT_WRITE | HV_EPT_EXECUTE)

#define HV_NPT_PRESENT 1ULL
#define HV_NPT_WRITE 2ULL
#define HV_NPT_USER 4ULL
#define HV_NPT_WRITE_THROUGH 8ULL
#define HV_NPT_CACHE_DISABLE 16ULL
#define HV_NPT_NO_EXECUTE (1ULL << 63)
#define HV_NPT_TABLE (HV_NPT_PRESENT | HV_NPT_WRITE | HV_NPT_USER)

C_ASSERT(HV_SLAT_ENTRIES * sizeof(ULONG64) == PAGE_SIZE);

static BOOLEAN HvpEptAccessedDirty;

FORCEINLINE
ULONG64
HvpSlatLeaf(
    _In_ ULONG Access,
    _In_ BOOLEAN Device)
{
    ULONG64 Entry;

    if (vmm_is_intel())
    {
        Entry = HV_EPT_READ;
        if (Access & HV_ACCESS_WRITE)
            Entry |= HV_EPT_WRITE;
        if (Access & HV_ACCESS_EXECUTE)
            Entry |= HV_EPT_EXECUTE;
        if (!Device)
            Entry |= HV_EPT_WRITE_BACK;
        return Entry;
    }

    Entry = HV_NPT_PRESENT | HV_NPT_USER;
    if (Access & HV_ACCESS_WRITE)
        Entry |= HV_NPT_WRITE;
    if ((Access & HV_ACCESS_EXECUTE) == 0)
        Entry |= HV_NPT_NO_EXECUTE;
    if (Device)
        Entry |= HV_NPT_CACHE_DISABLE | HV_NPT_WRITE_THROUGH;
    return Entry;
}

FORCEINLINE
ULONG
HvpSlatIndex(
    _In_ ULONG64 Gpa,
    _In_ ULONG Level)
{
    return (ULONG)(Gpa >> (PAGE_SHIFT + 9 * Level)) & (HV_SLAT_ENTRIES - 1);
}

FORCEINLINE
PULONG64
HvpSlatTable(
    _In_ ULONG64 Entry)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = Entry & HV_SLAT_ADDRESS_MASK;
    return MmGetVirtualForPhysical(Address);
}

ULONG64
HvpSlatAddressLimit(void)
{
    return 1ULL << (PAGE_SHIFT + 9 * HV_SLAT_LEVELS);
}

/* Returns the entry of the given level that maps the address, building the tables above it */
static
PULONG64
HvpSlatWalk(
    _In_ struct pmap *Map,
    _In_ ULONG64 Gpa,
    _In_ ULONG Level,
    _In_ BOOLEAN Create)
{
    PULONG64 Table = Map->pm_pmltop;
    ULONG Current;

    for (Current = HV_SLAT_LEVELS - 1; Current > Level; Current--)
    {
        PULONG64 Entry = &Table[HvpSlatIndex(Gpa, Current)];

        if (*Entry == 0)
        {
            PULONG64 NewTable;

            if (!Create)
                return NULL;
            NewTable = ExAllocatePoolWithTag(NonPagedPoolNx, PAGE_SIZE, HV_SLAT_TAG);
            if (NewTable == NULL)
                return NULL;
            ASSERT(BYTE_OFFSET(NewTable) == 0);
            RtlZeroMemory(NewTable, PAGE_SIZE);
            WriteRelease64((volatile LONG64 *)Entry,
                           (LONG64)(vtophys(NewTable) | (vmm_is_intel() ? HV_EPT_TABLE : HV_NPT_TABLE)));
        }
        else if (*Entry & HV_SLAT_LARGE)
        {
            ASSERT(!Create);
            return Entry;
        }
        Table = HvpSlatTable(*Entry);
    }
    return &Table[HvpSlatIndex(Gpa, Level)];
}

NTSTATUS
HvpSlatMapPages(
    struct pmap *Map,
    ULONG64 Gpa,
    const PFN_NUMBER *Pages,
    ULONG Count,
    ULONG Access)
{
    ULONG64 Leaf = HvpSlatLeaf(Access, FALSE);
    PULONG64 Entry = NULL;
    ULONG Index;

    ASSERT(Count != 0 && Count <= HV_SLAT_ENTRIES);

    if (Count == HV_SLAT_ENTRIES && (Pages[0] & (HV_SLAT_ENTRIES - 1)) == 0)
    {
        for (Index = 1; Index < Count && Pages[Index] == Pages[0] + Index; Index++)
            ;
        if (Index == Count)
        {
            Entry = HvpSlatWalk(Map, Gpa, 1, TRUE);
            if (Entry == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;
            /* A table left by an earlier mapping keeps its place; the pages then go in one by one */
            if (*Entry == 0)
            {
                WriteRelease64((volatile LONG64 *)Entry,
                               (LONG64)(((ULONG64)Pages[0] << PAGE_SHIFT) | Leaf | HV_SLAT_LARGE));
                return STATUS_SUCCESS;
            }
        }
    }

    for (Index = 0; Index < Count; Index++, Gpa += PAGE_SIZE)
    {
        if (Index == 0 || HvpSlatIndex(Gpa, 0) == 0)
            Entry = HvpSlatWalk(Map, Gpa, 0, TRUE);
        else
            Entry++;
        if (Entry == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        ASSERT(*Entry == 0);
        WriteRelease64((volatile LONG64 *)Entry, (LONG64)(((ULONG64)Pages[Index] << PAGE_SHIFT) | Leaf));
    }
    return STATUS_SUCCESS;
}

NTSTATUS
HvpSlatMapDevice(
    struct pmap *Map,
    ULONG64 Gpa,
    ULONG64 Address,
    ULONG64 Size,
    ULONG Access)
{
    ULONG64 Leaf = HvpSlatLeaf(Access, TRUE);

    while (Size != 0)
    {
        BOOLEAN Large = ((Gpa | Address) & (HV_LARGE_PAGE_SIZE - 1)) == 0 && Size >= HV_LARGE_PAGE_SIZE;
        PULONG64 Entry = HvpSlatWalk(Map, Gpa, Large ? 1 : 0, TRUE);
        ULONG64 Step;

        if (Entry == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        if (Large && *Entry != 0)
        {
            Large = FALSE;
            Entry = HvpSlatWalk(Map, Gpa, 0, TRUE);
            if (Entry == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;
        }
        ASSERT(*Entry == 0);
        WriteRelease64((volatile LONG64 *)Entry, (LONG64)(Address | Leaf | (Large ? HV_SLAT_LARGE : 0)));
        Step = Large ? HV_LARGE_PAGE_SIZE : PAGE_SIZE;
        Gpa += Step;
        Address += Step;
        Size -= Step;
    }
    return STATUS_SUCCESS;
}

/* Emptied tables stay in place until the virtual machine goes; a processor may still walk them */
void
HvpSlatUnmap(
    struct pmap *Map,
    ULONG64 Gpa,
    ULONG64 Size)
{
    ULONG64 End = Gpa + Size;

    while (Gpa < End)
    {
        PULONG64 Entry = HvpSlatWalk(Map, Gpa, 1, FALSE);

        if (Entry == NULL || *Entry == 0)
        {
            Gpa = (Gpa | (HV_LARGE_PAGE_SIZE - 1)) + 1;
            continue;
        }
        if (*Entry & HV_SLAT_LARGE)
        {
            ASSERT((Gpa & (HV_LARGE_PAGE_SIZE - 1)) == 0 && End - Gpa >= HV_LARGE_PAGE_SIZE);
            InterlockedExchange64((volatile LONG64 *)Entry, 0);
            Gpa += HV_LARGE_PAGE_SIZE;
            continue;
        }
        InterlockedExchange64((volatile LONG64 *)&HvpSlatTable(*Entry)[HvpSlatIndex(Gpa, 0)], 0);
        Gpa += PAGE_SIZE;
    }
}

static
void
HvpSlatFreeTable(
    _In_ PULONG64 Table,
    _In_ ULONG Level)
{
    ULONG Index;

    for (Index = 0; Level != 0 && Index < HV_SLAT_ENTRIES; Index++)
    {
        if (Table[Index] != 0 && (Table[Index] & HV_SLAT_LARGE) == 0)
            HvpSlatFreeTable(HvpSlatTable(Table[Index]), Level - 1);
    }
    ExFreePoolWithTag(Table, HV_SLAT_TAG);
}

void
HvpSlatFree(
    struct pmap *Map)
{
    HvpSlatFreeTable(Map->pm_pmltop, HV_SLAT_LEVELS - 1);
    Map->pm_pmltop = NULL;
}

#define HV_EPT_CAP_WALK_4 (1ULL << 6)
#define HV_EPT_CAP_WRITE_BACK (1ULL << 14)
#define HV_EPT_CAP_LARGE (1ULL << 16)
#define HV_EPT_CAP_INVEPT (1ULL << 20)
#define HV_EPT_CAP_ACCESSED_DIRTY (1ULL << 21)
#define HV_EPT_CAP_INVEPT_TYPES (3ULL << 25)
#define HV_EPT_CAP_INVVPID (1ULL << 32)
#define HV_EPT_CAP_REQUIRED (HV_EPT_CAP_WALK_4 | HV_EPT_CAP_WRITE_BACK | HV_EPT_CAP_LARGE | \
                             HV_EPT_CAP_INVEPT | HV_EPT_CAP_INVEPT_TYPES | HV_EPT_CAP_INVVPID)

int
ept_init(
    int ipinum)
{
    ULONG64 Capabilities = __readmsr(MSR_VMX_EPT_VPID_CAP);

    UNREFERENCED_PARAMETER(ipinum);
    if ((Capabilities & HV_EPT_CAP_REQUIRED) != HV_EPT_CAP_REQUIRED)
        return EINVAL;
    HvpEptAccessedDirty = (Capabilities & HV_EPT_CAP_ACCESSED_DIRTY) != 0;
    return 0;
}

uint64_t
eptp(
    uint64_t pml4)
{
    uint64_t Pointer = pml4 | ((HV_SLAT_LEVELS - 1) << 3) | 6;

    if (HvpEptAccessedDirty)
        Pointer |= 1ULL << 6;
    return Pointer;
}

static
void
HvpInveptWorker(
    void *Argument)
{
    struct invept_desc Descriptor = { .eptp = *(uint64_t *)Argument };

    invept(INVEPT_TYPE_SINGLE_CONTEXT, Descriptor);
}

void
ept_invalidate_mappings(
    u_long eptp)
{
    smp_rendezvous(NULL, HvpInveptWorker, NULL, &eptp);
}

int
svm_npt_init(
    int ipinum)
{
    UNREFERENCED_PARAMETER(ipinum);
    return 0;
}
