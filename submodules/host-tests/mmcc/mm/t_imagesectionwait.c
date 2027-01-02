/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Image section creation under a transient page shortage
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/mm/nt/ntglobal.c"
#include "ntos/mm/nt/ntsection.c"
#include <hostrt.h>

#define IMAGE_BYTES (2 * PAGE_SIZE)

static SECTION_OBJECT_POINTERS Pointers;
static FILE_OBJECT File;
static MI_SEGMENT Segment;
static UCHAR Header[PAGE_SIZE];
static ULONG Shortage, SegmentCalls, BalanceCalls, Acquired, Released;
static BOOLEAN ExpectedSystemDll;

NTSTATUS FsRtlGetFileSize(PFILE_OBJECT FileObject, PLARGE_INTEGER FileSize)
{
    HOST_CHECK(FileObject == &File);
    FileSize->QuadPart = IMAGE_BYTES;
    return STATUS_SUCCESS;
}

NTSTATUS FsRtlAcquireToCreateMappedSection(PFILE_OBJECT FileObject, ULONG SectionPageProtection)
{
    HOST_CHECK(FileObject == &File && SectionPageProtection == PAGE_EXECUTE_READ);
    HOST_CHECK(Acquired == Released);
    Acquired++;
    return STATUS_FILE_LOCKED_WITH_ONLY_READERS;
}

VOID FsRtlReleaseFile(PFILE_OBJECT FileObject)
{
    HOST_CHECK(FileObject == &File);
    Released++;
}

ULONG64 MiGetPhysicalAddress(PMI_ADDRESS_SPACE Space, ULONG64 VirtualAddress)
{
    HOST_CHECK(Space == &MiSystem.SystemSpace);
    return VirtualAddress;
}

NTSTATUS MiSubmitPagingMdl(PFILE_OBJECT FileObject, PMDL Mdl, ULONG64 Offset, BOOLEAN Write, PULONG Transferred)
{
    HOST_CHECK(FileObject == &File && Offset == 0 && !Write && Mdl->ByteCount == IMAGE_BYTES);
    RtlCopyMemory(Mdl->MappedSystemVa, Header, sizeof(Header));
    *Transferred = Mdl->ByteCount;
    return STATUS_SUCCESS;
}

NTSTATUS MiSegmentCreate(PMI_SYSTEM System, UCHAR Kind, ULONG64 SizeInBytes, ULONG Protection, PMI_FILE_OPS FileOps,
                         PVOID FileContext, PMI_SEGMENT_LAYOUT Layout, ULONG LayoutCount, PMI_SEGMENT *SegmentOut)
{
    PMI_CONTROL_AREA Control = FileContext;

    HOST_CHECK(System == &MiSystem && Kind == MiSegmentImage && Protection == MI_PROT_EXECUTE_READ);
    HOST_CHECK(SizeInBytes == IMAGE_BYTES && LayoutCount == 2 && Layout[1].FirstPage == 1);
    HOST_CHECK(FileOps->Release == NULL && Control->FileObject == &File && Control->CfgScp == ExpectedSystemDll);
    HOST_CHECK(Acquired == Released + 1);
    SegmentCalls++;
    *SegmentOut = NULL;
    if (Shortage > 0)
    {
        Shortage--;
        return STATUS_NO_MEMORY;
    }
    RtlZeroMemory(&Segment, sizeof(Segment));
    Segment.ReferenceCount = 1;
    *SegmentOut = &Segment;
    return STATUS_SUCCESS;
}

ULONG MiSystemPtesRefillTables(PMI_SYSTEM System)
{
    HOST_CHECK(System == &MiSystem);
    return 0;
}

ULONG64 MiPfnAvailablePages(PMI_PFN_DATABASE Db)
{
    HOST_CHECK(Db == &MiSystem.Pfn);
    return 0;
}

ULONG64 MiPfnListCount(PMI_PFN_DATABASE Db, UCHAR State)
{
    HOST_CHECK(Db == &MiSystem.Pfn && State == MiPageStandby);
    return 0;
}

ULONG MiPfnAllocatePage(PMI_PFN_DATABASE Db, ULONG Flags)
{
    HOST_CHECK(Db == &MiSystem.Pfn && Flags == 0);
    return MI_FRAME_INVALID;
}

ULONG MiBalanceMemory(PMI_SYSTEM System, PMI_PROCESS_MANAGER Manager)
{
    HOST_CHECK(System == &MiSystem && Manager == &MiProcessManager);
    HOST_CHECK(Acquired == Released);
    BalanceCalls++;
    return 1;
}

static void BuildImage(void)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Header;
    PIMAGE_NT_HEADERS64 Nt = (PIMAGE_NT_HEADERS64)(Header + sizeof(*Dos));
    PIMAGE_SECTION_HEADER Section;

    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(*Dos);
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    Nt->FileHeader.NumberOfSections = 1;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_RELOCS_STRIPPED;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    Nt->OptionalHeader.ImageBase = 0x140000000ULL;
    Nt->OptionalHeader.SectionAlignment = PAGE_SIZE;
    Nt->OptionalHeader.FileAlignment = 512;
    Nt->OptionalHeader.SizeOfHeaders = 512;
    Nt->OptionalHeader.SizeOfImage = IMAGE_BYTES;
    Section = IMAGE_FIRST_SECTION(Nt);
    Section->VirtualAddress = PAGE_SIZE;
    Section->Misc.VirtualSize = PAGE_SIZE;
    Section->PointerToRawData = PAGE_SIZE;
    Section->SizeOfRawData = PAGE_SIZE;
    Section->Characteristics = IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_CNT_CODE;
}

static NTSTATUS Create(ULONG Failures, BOOLEAN SystemDll, PMI_CONTROL_AREA *Control)
{
    Shortage = Failures;
    ExpectedSystemDll = SystemDll;
    SegmentCalls = BalanceCalls = Acquired = Released = 0;
    *Control = (PMI_CONTROL_AREA)1;
    return MiCreateImageControlAreaWaiting(&File, PAGE_EXECUTE_READ, SystemDll, Control);
}

static void CheckCreated(ULONG Failures, BOOLEAN SystemDll)
{
    PMI_CONTROL_AREA Control;

    HOST_CHECK(Create(Failures, SystemDll, &Control) == STATUS_SUCCESS);
    HOST_CHECK(Control == Pointers.ImageSectionObject && Control->Segment == &Segment);
    HOST_CHECK(Segment.FileOps.Release == MiControlRelease);
    HOST_CHECK(SegmentCalls == Failures + 1 && BalanceCalls == Failures);
    HOST_CHECK(Acquired == Failures + 1 && Released == Acquired);
    MiControlRelease(Control);
    HOST_CHECK(Pointers.ImageSectionObject == NULL && HostPoolAllocations == HostPoolFrees);
}

static void CheckRefused(ULONG Failures, NTSTATUS Expected, ULONG Tries, ULONG Balances)
{
    PMI_CONTROL_AREA Control;
    NTSTATUS Status = Create(Failures, FALSE, &Control);

    HOST_CHECK_MSG(Status == Expected, "status %#x, expected %#x", Status, Expected);
    HOST_CHECK(Control == NULL && Pointers.ImageSectionObject == NULL);
    HOST_CHECK(SegmentCalls == Tries && BalanceCalls == Balances && Released == Acquired);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    ULONG Index;

    File.SectionObjectPointer = &Pointers;
    for (Index = 0; Index < MI_CONTROL_LOCKS; Index++)
    {
        MI_RW_INIT(&MiControlLocks[Index]);
        InitializeListHead(&MiImageBuilds[Index]);
    }
    BuildImage();

    CheckCreated(0, FALSE);
    CheckCreated(3, TRUE);
    CheckRefused(1000, STATUS_NO_MEMORY, 65, 64);
    Header[0] = 0;
    CheckRefused(0, STATUS_INVALID_IMAGE_NOT_MZ, 0, 0);
    HOST_CHECK(Acquired == 1);
    return HOST_CHECK_DONE();
}
