/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A new process is told which processors its image asks for, and only processors there are
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntprocess.c"
#include <hostrt.h>

PVOID ExpNlsSectionPointer;
ULONG ExpAnsiCodePageDataOffset, ExpOemCodePageDataOffset, ExpUnicodeCaseTableDataOffset, CmNtCSDVersion, NtGlobalFlag;
ULONG NtMajorVersion = 10, NtMinorVersion, NtBuildNumber = 26100;

static EPROCESS Process;
static MI_PROCESS Native;
static UCHAR PebPages[2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static union { IMAGE_NT_HEADERS32 Small; IMAGE_NT_HEADERS64 Large; } Headers;
static union { IMAGE_LOAD_CONFIG_DIRECTORY32 Small; IMAGE_LOAD_CONFIG_DIRECTORY64 Large; } Config;
static KAFFINITY Active;
static ULONG ConfigSize;
static BOOLEAN HasHeaders;
static LONG Attached;
static NTSTATUS MapStatus, AllocateStatus;

VOID NTAPI KeAttachProcess(PKPROCESS Target) { HOST_CHECK(Target == &Process.Pcb && Attached++ == 0); }
VOID NTAPI KeDetachProcess(VOID) { HOST_CHECK(--Attached == 0); }
USHORT NTAPI KeQueryPrimaryGroupProcess(PKPROCESS Target) { HOST_CHECK(Target == &Process.Pcb); return 0; }
KAFFINITY NTAPI KeQueryGroupAffinity(USHORT Group) { return Group == 0 ? Active : 0; }

NTSTATUS NTAPI
MmMapViewOfSection(PVOID Section, PEPROCESS Target, PVOID *Base, ULONG_PTR ZeroBits, SIZE_T Commit, PLARGE_INTEGER Offset,
                   PSIZE_T Size, SECTION_INHERIT Inherit, ULONG Type, ULONG Protect)
{
    HOST_CHECK(Target == &Process && Attached == 1);
    *Base = (PVOID)(ULONG_PTR)0x10000;
    return MapStatus;
}

NTSTATUS
MiAllocateVirtualMemoryEx(PMI_ADDRESS_SPACE Space, PULONG64 Address, PULONG64 Size, ULONG Type, ULONG Protect, ULONG64 Highest)
{
    HOST_CHECK(*Size <= sizeof(PebPages));
    *Address = (ULONG_PTR)PebPages;
    return AllocateStatus;
}

VOID MiSetVadNoChange(PMI_ADDRESS_SPACE Space, ULONG64 Address, BOOLEAN NoChange) { }
NTSTATUS MiWaitForMemory(NTSTATUS Status, PULONG Attempts) { return STATUS_UNSUCCESSFUL; }
PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(PVOID Base) { return HasHeaders ? (PIMAGE_NT_HEADERS)&Headers : NULL; }

PVOID NTAPI
RtlImageDirectoryEntryToData(PVOID Base, BOOLEAN Mapped, USHORT Directory, PULONG Size)
{
    HOST_CHECK(Mapped && Directory == IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG);
    *Size = ConfigSize;
    return ConfigSize != 0 ? &Config : NULL;
}

/* The processors a process gets whose image says this */
static KAFFINITY
Create(BOOLEAN Large, KAFFINITY Wanted, ULONG Size, USHORT Characteristics)
{
    INITIAL_PEB Initial = { 0 };
    KAFFINITY Affinity = 0x5555;
    PPEB Peb = NULL;

    memset(&Process, 0, sizeof(Process));
    memset(&Native, 0, sizeof(Native));
    memset(&Headers, 0, sizeof(Headers));
    memset(&Config, 0, sizeof(Config));
    Process.Vm.Instance.VmWorkingSetList = (PVOID)&Native;
    Headers.Small.FileHeader.Characteristics = Characteristics;
    Headers.Small.OptionalHeader.Magic = Large ? IMAGE_NT_OPTIONAL_HDR64_MAGIC : IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    if (Large)
        Config.Large.ProcessAffinityMask = Wanted;
    else
        Config.Small.ProcessAffinityMask = (ULONG)Wanted;
    ConfigSize = Size;
    HOST_CHECK(MmCreatePeb(&Process, &Initial, &Peb, &Affinity) == STATUS_SUCCESS);
    HOST_CHECK(Peb == (PPEB)PebPages && Attached == 0 && Peb->ActiveProcessAffinityMask == 0);
    return Affinity;
}

static void
CheckMasks(void)
{
    static const KAFFINITY Machines[] = { 1, 3, 0xF, 0x6, 0x80000001, 0x8000000000000001, MAXULONG_PTR };
    static const KAFFINITY Masks[] = { 0, 1, 2, 3, 4, 0xF, 0x10, 0x80000000, 0x100000000, 0x8000000000000000, MAXULONG_PTR };
    const ULONG Sizes[2] = { RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY32, CSDVersion),
                             RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY64, CSDVersion) };
    ULONG Machine, Mask, Large;

    for (Machine = 0; Machine < RTL_NUMBER_OF(Machines); Machine++)
    {
        for (Mask = 0; Mask < RTL_NUMBER_OF(Masks); Mask++)
        {
            for (Large = 0; Large < 2; Large++)
            {
                const KAFFINITY Wanted = Large ? Masks[Mask] : (ULONG)Masks[Mask];
                const KAFFINITY Expected = (Wanted & ~Machines[Machine]) == 0 ? Wanted : 0;
                KAFFINITY Given;

                Active = Machines[Machine];
                Given = Create(Large, Wanted, Sizes[Large], 0);
                HOST_CHECK_MSG(Given == Expected, "machine %#zx, %u-bit image wants %#zx: %#zx, not %#zx", (size_t)Active,
                               Large ? 64u : 32u, (size_t)Wanted, (size_t)Given, (size_t)Expected);
                HOST_CHECK(Create(Large, Wanted, Sizes[Large] - 1, 0) == 0 && Create(Large, Wanted, 0, 0) == 0);
            }
        }
    }
}

/* An image that cannot run on several processors gets one, and the next such image the next one */
static void
CheckUniprocessor(void)
{
    static const KAFFINITY Machines[] = { 1, 3, 0xF, 0x6, 0x8000000000000001, MAXULONG_PTR };
    ULONG Machine, i, Count;

    for (Machine = 0; Machine < RTL_NUMBER_OF(Machines); Machine++)
    {
        KAFFINITY Seen = 0;

        Active = Machines[Machine];
        Count = (ULONG)__builtin_popcountll(Active);
        for (i = 0; i < 3 * Count; i++)
        {
            const KAFFINITY Given = Create(i & 1, i & 2 ? Active : 0, i & 4 ? sizeof(Config) : 0, IMAGE_FILE_UP_SYSTEM_ONLY);

            if (i % Count == 0)
                Seen = 0;
            HOST_CHECK_MSG(Given != 0 && (Given & (Given - 1)) == 0 && (Given & Active) != 0 && (Given & Seen) == 0,
                           "machine %#zx, image %u: %#zx after %#zx", (size_t)Active, (unsigned)i, (size_t)Given, (size_t)Seen);
            Seen |= Given;
        }
    }

    /* The count of images goes over the end of its range */
    Active = 0x5;
    MiRotatingUniprocessorNumber = MAXLONG - 1;
    for (i = 0; i < 8; i++)
        HOST_CHECK((Create(TRUE, 0, 0, IMAGE_FILE_UP_SYSTEM_ONLY) & ~Active) == 0);
}

static void
CheckFailures(void)
{
    INITIAL_PEB Initial = { 0 };
    KAFFINITY Affinity = 0x5555;
    PPEB Peb = &(PEB){ 0 };

    MapStatus = STATUS_NO_MEMORY;
    HOST_CHECK(MmCreatePeb(&Process, &Initial, &Peb, &Affinity) == STATUS_NO_MEMORY);
    HOST_CHECK(Peb == NULL && Affinity == 0 && Attached == 0);
    MapStatus = STATUS_SUCCESS;

    AllocateStatus = STATUS_COMMITMENT_LIMIT;
    Affinity = 0x5555;
    HOST_CHECK(MmCreatePeb(&Process, &Initial, &Peb, &Affinity) == STATUS_COMMITMENT_LIMIT);
    HOST_CHECK(Peb == NULL && Affinity == 0 && Attached == 0);
    AllocateStatus = STATUS_SUCCESS;

    /* No image at all */
    HasHeaders = FALSE;
    Affinity = 0x5555;
    HOST_CHECK(MmCreatePeb(&Process, &Initial, &Peb, &Affinity) == STATUS_SUCCESS && Affinity == 0);
    HasHeaders = TRUE;
}

int
main(void)
{
    HasHeaders = TRUE;
    CheckMasks();
    CheckUniprocessor();
    CheckFailures();
    return HOST_CHECK_DONE();
}
