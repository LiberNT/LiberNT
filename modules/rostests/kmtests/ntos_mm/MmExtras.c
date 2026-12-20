/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test extended contiguous memory, MDL page, cache attribute and mapping routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static LONG MapCalls;
static PVOID MappedVa;

static
VOID
NTAPI
TestMdlRoutine(
    _In_ PVOID DriverContext,
    _In_ PVOID Va)
{
    InterlockedIncrement(&MapCalls);
    MappedVa = Va;
    ok(DriverContext == (PVOID)0x55, "the routine context is %p\n", DriverContext);
    ok(*(volatile UCHAR *)Va == 0, "the mapped page is not zero\n");
}

START_TEST(MmExtras)
{
    PHYSICAL_ADDRESS Low, High, Skip, Boundary;
    SIZE_T Size = PAGE_SIZE * 2;
    PVOID Contiguous = NULL, Mapping;
    PPHYSICAL_MEMORY_RANGE Ranges;
    MEMORY_CACHING_TYPE CacheType = MmMaximumCacheType;
    PMDL Mdl;
    NTSTATUS Status;

    Low.QuadPart = 0;
    High.QuadPart = -1;
    Skip.QuadPart = 0;
    Boundary.QuadPart = 0;

    Status = MmAllocateContiguousMemoryEx(&Size, Low, High, Boundary, MM_ANY_NODE_OK, PAGE_READWRITE, NULL, 'cmTK', 0, &Contiguous);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Contiguous != NULL && Size >= PAGE_SIZE * 2, "contiguous memory %p, %Iu bytes\n", Contiguous, Size);
    if (NT_SUCCESS(Status))
    {
        Status = MmGetCacheAttribute(MmGetPhysicalAddress(Contiguous), &CacheType);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_int(CacheType, MmCached);
        MmFreeContiguousMemory(Contiguous);
    }
    Size = 0;
    Contiguous = (PVOID)1;
    Status = MmAllocateContiguousMemoryEx(&Size, Low, High, Boundary, MM_ANY_NODE_OK, PAGE_READWRITE, NULL, 'cmTK', 0, &Contiguous);
    ok(!NT_SUCCESS(Status) && Contiguous == NULL, "a zero-size request: %lx, %p\n", Status, Contiguous);

    Mapping = MmAllocateMappingAddressEx(PAGE_SIZE * 4, 'amTK', 0);
    ok(Mapping != NULL, "MmAllocateMappingAddressEx failed\n");
    if (Mapping) MmFreeMappingAddress(Mapping, 'amTK');

    Mdl = MmAllocatePartitionNodePagesForMdlEx(Low, High, Skip, PAGE_SIZE * 2, MmCached, 0, 0, NULL);
    ok(Mdl != NULL, "MmAllocatePartitionNodePagesForMdlEx failed\n");
    if (Mdl)
    {
        trace("freshly allocated pages are zero: %d\n", MmMdlPagesAreZero(Mdl));
        ok(!(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA), "MmMdlPagesAreZero left the MDL mapped: flags 0x%x\n", Mdl->MdlFlags);
        ok(MmAreMdlPagesCached(Mdl), "cached pages are not reported cached\n");
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsQuery), MmMdlPageContentsDynamic);
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsInvariant), MmMdlPageContentsInvariant);
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsQuery), MmMdlPageContentsInvariant);
        ok_eq_int(MmMdlPageContentsState(Mdl, MmMdlPageContentsDynamic), MmMdlPageContentsDynamic);

        MapCalls = 0;
        Status = MmMapMdl(Mdl, PAGE_READWRITE, TestMdlRoutine, (PVOID)0x55);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(MapCalls == 1 && MappedVa != NULL, "the routine ran %ld times\n", MapCalls);

        MmFreePagesFromMdlEx(Mdl, 0);
        ExFreePool(Mdl);
    }

    Ranges = MmGetPhysicalMemoryRangesEx2(NULL, 0);
    ok(Ranges != NULL, "MmGetPhysicalMemoryRangesEx2 failed\n");
    if (Ranges)
    {
        ok(Ranges[0].NumberOfBytes.QuadPart != 0, "the first range is empty\n");
        ExFreePool(Ranges);
    }

    Status = MmGetCacheAttributeEx(MmGetPhysicalAddress(&Status), 1, &CacheType);
    trace("MmGetCacheAttributeEx with flag 1: %lx\n", Status);
    trace("MmIsDriverSuspectForVerifier: %d\n", MmIsDriverSuspectForVerifier(KmtDriverObject));
    ok_eq_hex(MmProtectDriverSection((PVOID)TestMdlRoutine, PAGE_SIZE, 0), STATUS_INVALID_DEVICE_STATE);

    {
        SECTION_OBJECT_POINTERS Pointers = { 0 };
        LOGICAL Active = TRUE;

        ok_eq_hex(MmIsFileSectionActive(&Pointers, 0, &Active), STATUS_INVALID_PARAMETER);
        ok_eq_hex(MmIsFileSectionActive(&Pointers, MM_IS_FILE_SECTION_ACTIVE_USER, &Active), STATUS_INVALID_PARAMETER);
        ok_eq_hex(MmIsFileSectionActive(&Pointers, 0x80, &Active), STATUS_INVALID_PARAMETER);
        ok_eq_hex(MmIsFileSectionActive(&Pointers, MM_IS_FILE_SECTION_ACTIVE_IMAGE | MM_IS_FILE_SECTION_ACTIVE_DATA, &Active),
                  STATUS_INVALID_PARAMETER);
        Active = TRUE;
        trace("MmIsFileSectionActive(data): %lx, %d\n", MmIsFileSectionActive(&Pointers, MM_IS_FILE_SECTION_ACTIVE_DATA, &Active), Active);
    }
}

static
NTSTATUS
MapViewEx(
    _In_ HANDLE Section,
    _Inout_ PVOID *Base,
    _In_ ULONG AllocationType,
    _In_ ULONG Protect,
    _In_opt_ PMEM_EXTENDED_PARAMETER Parameters,
    _In_ ULONG Count,
    _Out_opt_ PSIZE_T Size)
{
    LARGE_INTEGER Offset = { 0 };
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    Status = ZwMapViewOfSectionEx(Section, ZwCurrentProcess(), Base, &Offset, &ViewSize, AllocationType, Protect,
                                  Parameters, Count);
    if (Size != NULL)
        *Size = ViewSize;
    if (NT_SUCCESS(Status))
        ZwUnmapViewOfSection(ZwCurrentProcess(), *Base);
    return Status;
}

static
NTSTATUS
MapWithRequirements(
    _In_ HANDLE Section,
    _Inout_ PVOID *Base,
    _In_ ULONG AllocationType,
    _In_ ULONG64 Lowest,
    _In_ ULONG64 Highest,
    _In_ ULONG64 Alignment)
{
    MEM_ADDRESS_REQUIREMENTS Requirements;
    MEM_EXTENDED_PARAMETER Parameter = { 0 };

    Requirements.LowestStartingAddress = (PVOID)(ULONG_PTR)Lowest;
    Requirements.HighestEndingAddress = (PVOID)(ULONG_PTR)Highest;
    Requirements.Alignment = (SIZE_T)Alignment;
    Parameter.Type = MemExtendedParameterAddressRequirements;
    Parameter.Pointer = &Requirements;
    return MapViewEx(Section, Base, AllocationType, PAGE_READWRITE, &Parameter, 1, NULL);
}

static
VOID
TestMapViewExImage(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\drivers\\null.sys");
    static const USHORT Machines[] = { 0, IMAGE_FILE_MACHINE_ARM64, IMAGE_FILE_MACHINE_AMD64,
                                       IMAGE_FILE_MACHINE_ARM64EC, IMAGE_FILE_MACHINE_I386, 0x1234 };
    SECTION_IMAGE_INFORMATION Image;
    MEM_ADDRESS_REQUIREMENTS Requirements;
    MEM_EXTENDED_PARAMETER Parameter = { 0 };
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE File, Section;
    PVOID Base;
    NTSTATUS Status;
    ULONG i;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | FILE_EXECUTE | SYNCHRONIZE, &Attributes, &IoStatus, FILE_SHARE_READ,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ZwCreateSection(&Section, SECTION_MAP_READ | SECTION_MAP_EXECUTE | SECTION_QUERY, NULL, NULL,
                             PAGE_EXECUTE_READ, SEC_IMAGE, File);
    ZwClose(File);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ZwQuerySection(Section, SectionImageInformation, &Image, sizeof(Image), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Parameter.Type = MemExtendedParameterImageMachine;
    for (i = 0; i < RTL_NUMBER_OF(Machines); i++)
    {
        Parameter.ULong = Machines[i];
        Base = NULL;
        Status = MapViewEx(Section, &Base, 0, PAGE_EXECUTE_READ, &Parameter, 1, NULL);
        if (Machines[i] == 0 || Machines[i] == Image.Machine)
            ok(NT_SUCCESS(Status), "machine %x: %lx\n", Machines[i], Status);
        else
            ok(Status == STATUS_NOT_SUPPORTED, "machine %x of a %x image: %lx\n", Machines[i], Image.Machine, Status);
    }

    Requirements.LowestStartingAddress = (PVOID)0x20000000;
    Requirements.HighestEndingAddress = (PVOID)0x2FFFFFFF;
    Requirements.Alignment = 0;
    RtlZeroMemory(&Parameter, sizeof(Parameter));
    Parameter.Type = MemExtendedParameterAddressRequirements;
    Parameter.Pointer = &Requirements;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_EXECUTE_READ, &Parameter, 1, NULL), STATUS_IMAGE_NOT_AT_BASE);
    ok_eq_pointer(Base, (PVOID)0x20000000);
    ZwClose(Section);
}

START_TEST(MmExtrasMapViewEx)
{
    MEM_ADDRESS_REQUIREMENTS Requirements;
    MEM_EXTENDED_PARAMETER P[2];
    LARGE_INTEGER MaxSize, Offset;
    HANDLE Section;
    PVOID Base, Held;
    SIZE_T Size;
    NTSTATUS Status;
    ULONG i;
    static const ULONG64 BadTypes[] = { MemExtendedParameterInvalidType, MemExtendedParameterPartitionHandle,
                                        MemExtendedParameterUserPhysicalHandle, MemExtendedParameterMax, 0xFF };
    static const ULONG64 Flags[] = { 1, 2, 4, 8, 0x10, 0x20, MEM_EXTENDED_PARAMETER_EC_CODE, 0x80000000 };

    MaxSize.QuadPart = 0x100000;
    Status = ZwCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &MaxSize, PAGE_READWRITE, SEC_COMMIT, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, NULL, 0, &Size), STATUS_SUCCESS);
    ok_eq_size(Size, 0x100000);
    RtlZeroMemory(P, sizeof(P));
    P[0].Type = MemExtendedParameterNumaNode;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 0, NULL), STATUS_INVALID_PARAMETER);

    for (i = 0; i < RTL_NUMBER_OF(BadTypes); i++)
    {
        RtlZeroMemory(P, sizeof(P));
        P[0].Type = BadTypes[i];
        Base = NULL;
        Status = MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL);
        ok(Status == STATUS_INVALID_PARAMETER, "type %I64u: %lx\n", BadTypes[i], Status);
    }
    RtlZeroMemory(P, sizeof(P));
    P[0].Type = MemExtendedParameterNumaNode;
    P[0].Reserved = 1;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL), STATUS_INVALID_PARAMETER);

    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20000000, 0x2FFFFFFF, 0), STATUS_SUCCESS);
    ok_eq_pointer(Base, (PVOID)0x20000000);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, MEM_TOP_DOWN, 0x20000000, 0x2FFFFFFF, 0), STATUS_SUCCESS);
    ok_eq_pointer(Base, (PVOID)0x2FF00000);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20000000, 0x2FFFEFFF, 0), STATUS_SUCCESS);
    ok_eq_pointer(Base, (PVOID)0x20000000);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20000000, 0x200FFFFF, 0), STATUS_SUCCESS);
    ok_eq_pointer(Base, (PVOID)0x20000000);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20000000, 0x2007FFFF, 0), STATUS_NO_MEMORY);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, (ULONG64)(ULONG_PTR)MmHighestUserAddress + 1 - 0x20000, 0, 0),
              STATUS_NO_MEMORY);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0, 0, 0x400000), STATUS_INVALID_PARAMETER);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0, 0, 0x10000), STATUS_INVALID_PARAMETER);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0, 0, 0x3000), STATUS_INVALID_PARAMETER);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20001000, 0x2FFFFFFF, 0), STATUS_INVALID_PARAMETER);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20000000, 0x2FFFFFFE, 0), STATUS_INVALID_PARAMETER);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x30000000, 0x2FFFFFFF, 0), STATUS_INVALID_PARAMETER);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0, (ULONG64)MAXLONG_PTR, 0), STATUS_INVALID_PARAMETER);
    Base = NULL;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0, MAXULONG_PTR, 0), STATUS_INVALID_PARAMETER);
    Base = (PVOID)0x30000000;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20000000, 0x2FFFFFFF, 0), STATUS_INVALID_PARAMETER);
    Base = (PVOID)0x20000000;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0x20000000, 0x2FFFFFFF, 0), STATUS_INVALID_PARAMETER);
    Base = (PVOID)0x30000000;
    ok_eq_hex(MapWithRequirements(Section, &Base, 0, 0, 0, 0), STATUS_SUCCESS);
    ok_eq_pointer(Base, (PVOID)0x30000000);

    Requirements.LowestStartingAddress = (PVOID)0x20000000;
    Requirements.HighestEndingAddress = (PVOID)0x2FFFFFFF;
    Requirements.Alignment = 0;
    RtlZeroMemory(P, sizeof(P));
    P[0].Type = MemExtendedParameterAddressRequirements;
    P[0].Pointer = &Requirements;
    P[1] = P[0];
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 2, NULL), STATUS_INVALID_PARAMETER);
    P[1].Type = MemExtendedParameterNumaNode;
    P[1].ULong64 = 0;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 2, NULL), STATUS_SUCCESS);
    ok_eq_pointer(Base, (PVOID)0x20000000);

    Offset.QuadPart = 0x10000;
    Base = NULL;
    Size = 0;
    Status = ZwMapViewOfSectionEx(Section, ZwCurrentProcess(), &Base, &Offset, &Size, 0, PAGE_READWRITE, P, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_pointer(Base, (PVOID)0x20000000);
    ok_eq_size(Size, 0xF0000);
    if (NT_SUCCESS(Status))
        ZwUnmapViewOfSection(ZwCurrentProcess(), Base);

    Requirements.HighestEndingAddress = (PVOID)0x2010FFFF;
    Offset.QuadPart = 0;
    Held = NULL;
    Size = 0;
    Status = ZwMapViewOfSectionEx(Section, ZwCurrentProcess(), &Held, &Offset, &Size, 0, PAGE_READWRITE, P, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_pointer(Held, (PVOID)0x20000000);
    if (NT_SUCCESS(Status))
    {
        Base = NULL;
        ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL), STATUS_NO_MEMORY);
        ZwUnmapViewOfSection(ZwCurrentProcess(), Held);
    }

    RtlZeroMemory(P, sizeof(P));
    P[0].Type = MemExtendedParameterNumaNode;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL), STATUS_SUCCESS);
    P[0].ULong64 = 63;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL), STATUS_INVALID_PARAMETER);

    RtlZeroMemory(P, sizeof(P));
    P[0].Type = MemExtendedParameterAttributeFlags;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL), STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        P[0].ULong64 = Flags[i];
        Base = NULL;
        Status = MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL);
        ok(Status == STATUS_INVALID_PARAMETER, "attribute flags %I64x: %lx\n", Flags[i], Status);
    }

    RtlZeroMemory(P, sizeof(P));
    P[0].Type = MemExtendedParameterImageMachine;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL), STATUS_SUCCESS);
    P[0].ULong = IMAGE_FILE_MACHINE_ARM64;
    Base = NULL;
    ok_eq_hex(MapViewEx(Section, &Base, 0, PAGE_READWRITE, P, 1, NULL), STATUS_INVALID_PARAMETER);

    ZwClose(Section);
    TestMapViewExImage();
}
