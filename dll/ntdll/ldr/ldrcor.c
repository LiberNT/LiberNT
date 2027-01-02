/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starting a managed image: its headers and the runtime that runs it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

/* What the image names as its entry point, and what a thread that starts there runs */
PVOID LdrpCorImageEntryPoint;
static PVOID LdrpCorExeMain;

static
VOID
LdrpWidenOptionalHeader(
    _In_ const IMAGE_OPTIONAL_HEADER32 *Source,
    _Out_ PIMAGE_OPTIONAL_HEADER64 Target)
{
    RtlZeroMemory(Target, sizeof(*Target));

    /* The fields up to BaseOfCode are the same in both headers */
    RtlCopyMemory(Target, Source, FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, BaseOfData));
    Target->Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    Target->ImageBase = Source->ImageBase;

    /* So are those from SectionAlignment to DllCharacteristics */
    RtlCopyMemory(&Target->SectionAlignment, &Source->SectionAlignment,
                  FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, SizeOfStackReserve) -
                  FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, SectionAlignment));
    Target->SizeOfStackReserve = Source->SizeOfStackReserve;
    Target->SizeOfStackCommit = Source->SizeOfStackCommit;
    Target->SizeOfHeapReserve = Source->SizeOfHeapReserve;
    Target->SizeOfHeapCommit = Source->SizeOfHeapCommit;
    Target->LoaderFlags = Source->LoaderFlags;
    Target->NumberOfRvaAndSizes = min(Source->NumberOfRvaAndSizes, IMAGE_NUMBEROF_DIRECTORY_ENTRIES);
    RtlCopyMemory(Target->DataDirectory, Source->DataDirectory,
                  Target->NumberOfRvaAndSizes * sizeof(IMAGE_DATA_DIRECTORY));
}

C_ASSERT(FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, SectionAlignment) == FIELD_OFFSET(IMAGE_OPTIONAL_HEADER64, SectionAlignment));
C_ASSERT(FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, SizeOfStackReserve) == FIELD_OFFSET(IMAGE_OPTIONAL_HEADER64, SizeOfStackReserve));

/* A 32-bit image without native code runs in a 64-bit process, whose code reads 64-bit headers */
NTSTATUS
LdrpConvertCorImageHeader(
    _In_ PVOID ImageBase)
{
    PIMAGE_NT_HEADERS32 Headers = (PIMAGE_NT_HEADERS32)RtlImageNtHeader(ImageBase);
    IMAGE_OPTIONAL_HEADER32 Narrow;
    IMAGE_OPTIONAL_HEADER64 Wide;
    PIMAGE_SECTION_HEADER Sections;
    ULONG_PTR End, SectionsSize;
    PVOID ProtectBase = ImageBase;
    SIZE_T ProtectSize;
    ULONG Protection;
    USHORT NarrowSize;
    NTSTATUS Status;

    if (Headers == NULL || Headers->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
        return STATUS_INVALID_IMAGE_FORMAT;
    NarrowSize = Headers->FileHeader.SizeOfOptionalHeader;
    if (NarrowSize < FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory))
        return STATUS_INVALID_IMAGE_FORMAT;

    ProtectSize = Headers->OptionalHeader.SizeOfHeaders;
    End = (ULONG_PTR)ImageBase + ProtectSize;
    Sections = IMAGE_FIRST_SECTION(Headers);
    SectionsSize = Headers->FileHeader.NumberOfSections * sizeof(IMAGE_SECTION_HEADER);
    if ((ULONG_PTR)Sections + SectionsSize > End ||
        (ULONG_PTR)&Headers->OptionalHeader + sizeof(Wide) + SectionsSize > End)
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    RtlZeroMemory(&Narrow, sizeof(Narrow));
    RtlCopyMemory(&Narrow, &Headers->OptionalHeader, min(sizeof(Narrow), NarrowSize));
    LdrpWidenOptionalHeader(&Narrow, &Wide);
    if (NarrowSize < sizeof(Narrow))
    {
        Wide.NumberOfRvaAndSizes = min(Wide.NumberOfRvaAndSizes,
                                       (NarrowSize - FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory)) /
                                       sizeof(IMAGE_DATA_DIRECTORY));
    }

    Status = NtProtectVirtualMemory(NtCurrentProcess(), &ProtectBase, &ProtectSize, PAGE_READWRITE, &Protection);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlMoveMemory((PUCHAR)&Headers->OptionalHeader + sizeof(Wide), Sections, SectionsSize);
    RtlCopyMemory(&Headers->OptionalHeader, &Wide, sizeof(Wide));
    Headers->FileHeader.SizeOfOptionalHeader = sizeof(Wide);
    NtProtectVirtualMemory(NtCurrentProcess(), &ProtectBase, &ProtectSize, Protection, &Protection);
    return STATUS_SUCCESS;
}

BOOLEAN
LdrpIsCorImage(
    _In_ PVOID ImageBase,
    _Out_ PBOOLEAN IsILOnly)
{
    PIMAGE_COR20_HEADER Header;
    ULONG Size;

    *IsILOnly = FALSE;
    Header = RtlImageDirectoryEntryToData(ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR, &Size);
    if (Header == NULL)
        return FALSE;
    *IsILOnly = Size >= sizeof(*Header) && Header->cb >= sizeof(*Header) && (Header->Flags & COMIMAGE_FLAGS_ILONLY) != 0;
    return TRUE;
}

/* The runtime reads the image itself, so an image without native code has no imports to load */
NTSTATUS
LdrpLoadCorRuntime(
    _In_ PIMAGE_NT_HEADERS NtHeaders)
{
    UNICODE_STRING Mscoree = RTL_CONSTANT_STRING(L"mscoree.dll");
    ANSI_STRING CorExeMain = RTL_CONSTANT_STRING("_CorExeMain");
    PVOID Module, Routine;
    NTSTATUS Status;

    Status = LdrLoadDll(NULL, NULL, &Mscoree, &Module);
    if (NT_SUCCESS(Status))
        Status = LdrGetProcedureAddress(Module, &CorExeMain, 0, &Routine);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("LDR: No runtime for a managed image, status 0x%08lx\n", Status);
        return Status;
    }

    LdrpCorImageEntryPoint = (PUCHAR)NtCurrentPeb()->ImageBaseAddress + NtHeaders->OptionalHeader.AddressOfEntryPoint;
    LdrpCorExeMain = Routine;
    LdrpImageEntry->EntryPoint = Routine;
    return STATUS_SUCCESS;
}

PVOID
NTAPI
LdrpGetThreadStartAddress(
    _In_ PVOID StartAddress)
{
    return LdrpCorExeMain != NULL && StartAddress == LdrpCorImageEntryPoint ? LdrpCorExeMain : StartAddress;
}
