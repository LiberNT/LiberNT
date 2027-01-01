/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mapping the image of a DLL and entering it in the lists of the loaded modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>
#if defined(_M_ARM64)
#include <libernt/chpe.h>
#endif

#define NDEBUG
#include <debug.h>

#ifdef _WIN64
#define LDRP_NATIVE_IMAGE_MAGIC IMAGE_NT_OPTIONAL_HDR64_MAGIC
#else
#define LDRP_NATIVE_IMAGE_MAGIC IMAGE_NT_OPTIONAL_HDR32_MAGIC
#endif

/* An image on its way into the process */
typedef struct _LDRP_IMAGE
{
    LDRP_NAME_BUFFER FullName;
    HANDLE Section;
    PVOID Base;
    PIMAGE_NT_HEADERS Headers;
    BOOLEAN DataOnly;
    BOOLEAN Moved;
} LDRP_IMAGE, *PLDRP_IMAGE;

/* SECTIONS ******************************************************************/

NTSTATUS
NTAPI
LdrpCreateDllSection(
    _In_ PUNICODE_STRING FullName,
    _In_opt_ HANDLE DllHandle,
    _In_opt_ PULONG DllCharacteristics,
    _Out_ PHANDLE SectionHandle)
{
    static const ACCESS_MASK Accesses[] = { SYNCHRONIZE | FILE_EXECUTE | FILE_READ_DATA, SYNCHRONIZE | FILE_EXECUTE };
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG_PTR Parameters[1];
    IO_STATUS_BLOCK IoStatus;
    HANDLE File = DllHandle;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Response, i;

    /* TODO: software restriction policies are not checked, for which DllCharacteristics can ask */
    UNREFERENCED_PARAMETER(DllCharacteristics);

    *SectionHandle = NULL;
    if (File == NULL)
    {
        InitializeObjectAttributes(&ObjectAttributes, FullName, OBJ_CASE_INSENSITIVE, NULL, NULL);
        for (i = 0; i == 0 || (i < RTL_NUMBER_OF(Accesses) && !NT_SUCCESS(Status)); i++)
        {
            Status = NtOpenFile(&File, Accesses[i], &ObjectAttributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
        }
        if (!NT_SUCCESS(Status))
        {
            if (ShowSnaps)
                DPRINT1("LDR: %s - NtOpenFile failed; status = %x\n", __FUNCTION__, Status);
            return Status == STATUS_OBJECT_NAME_NOT_FOUND ? STATUS_DLL_NOT_FOUND : Status;
        }
    }

    Status = NtCreateSection(SectionHandle, SECTION_MAP_READ | SECTION_MAP_EXECUTE | SECTION_MAP_WRITE | SECTION_QUERY, NULL,
                             NULL, PAGE_EXECUTE, SEC_IMAGE, File);
    NtClose(File);
    if (NT_SUCCESS(Status))
        return Status;

    *SectionHandle = NULL;
    if (LdrpInLdrInit)
    {
        Parameters[0] = (ULONG_PTR)FullName;
        ZwRaiseHardError(STATUS_INVALID_IMAGE_FORMAT, 1, 1, Parameters, OptionOk, &Response);
        LdrpFatalHardErrorCount++;
    }
    return Status;
}

/* Makes the sections of an image writable for its relocation, and gives them back what they were mapped with */
NTSTATUS
NTAPI
LdrpSetProtection(
    _In_ PVOID ViewBase,
    _In_ BOOLEAN Restore)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(ViewBase);
    PIMAGE_SECTION_HEADER Section;
    ULONG Protection, OldProtection, i;
    NTSTATUS Status;
    PVOID Base;
    SIZE_T Size;

    if (Headers == NULL)
        return STATUS_INVALID_IMAGE_FORMAT;

    Section = IMAGE_FIRST_SECTION(Headers);
    for (i = 0; i < Headers->FileHeader.NumberOfSections; i++, Section++)
    {
        if (Section->SizeOfRawData == 0 || (Section->Characteristics & IMAGE_SCN_MEM_WRITE))
            continue;

        Protection = PAGE_READWRITE;
        if (Restore)
        {
            if (!(Section->Characteristics & IMAGE_SCN_MEM_EXECUTE))
                Protection = PAGE_READONLY;
            else
                Protection = Section->Characteristics & IMAGE_SCN_MEM_READ ? PAGE_EXECUTE_READ : PAGE_EXECUTE;
            if (Section->Characteristics & IMAGE_SCN_MEM_NOT_CACHED)
                Protection |= PAGE_NOCACHE;
        }

        Base = (PUCHAR)ViewBase + Section->VirtualAddress;
        Size = Section->SizeOfRawData;
        Status = ZwProtectVirtualMemory(NtCurrentProcess(), &Base, &Size, Protection, &OldProtection);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (Restore)
        ZwFlushInstructionCache(NtCurrentProcess(), NULL, 0);
    return STATUS_SUCCESS;
}

/* IMAGES ********************************************************************/

#if defined(_M_ARM64)
/* The kernel can have mapped the bridge at its base already: that mapping takes the place of the new one */
static
BOOLEAN
LdrpUsePreMappedChpeBridge(
    _Inout_ PVOID *BaseAddress)
{
    static const UNICODE_STRING Bridge = RTL_CONSTANT_STRING(L"\\System32\\ntdll_chpe.dll");
    struct
    {
        MEMORY_SECTION_NAME Name;
        WCHAR Path[512];
    } SectionName;
    MEMORY_BASIC_INFORMATION Basic = { 0 };
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(*BaseAddress);
    UNICODE_STRING Path;
    PVOID Base;

    if (Headers == NULL || (Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_ARM64EC &&
                            Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64))
    {
        return FALSE;
    }
    Base = (PVOID)(ULONG_PTR)Headers->OptionalHeader.ImageBase;
    if (Base == *BaseAddress ||
        !NT_SUCCESS(NtQueryVirtualMemory(NtCurrentProcess(), Base, MemoryBasicInformation, &Basic, sizeof(Basic), NULL)) ||
        Basic.AllocationBase != Base || Basic.Type != MEM_IMAGE ||
        !NT_SUCCESS(NtQueryVirtualMemory(NtCurrentProcess(), Base, MemorySectionName, &SectionName, sizeof(SectionName), NULL)))
    {
        return FALSE;
    }

    Path = SectionName.Name.SectionFileName;
    if (Path.Length < Bridge.Length)
        return FALSE;
    Path.Buffer += (Path.Length - Bridge.Length) / sizeof(WCHAR);
    Path.Length = Bridge.Length;
    if (!RtlEqualUnicodeString(&Path, &Bridge, TRUE))
        return FALSE;

    NtUnmapViewOfSection(NtCurrentProcess(), *BaseAddress);
    *BaseAddress = Base;
    return TRUE;
}
#endif

static
VOID
LdrpGetBaseName(
    _In_ PCUNICODE_STRING FullName,
    _Out_ PUNICODE_STRING BaseName)
{
    ULONG Start = FullName->Length / sizeof(WCHAR);

    while (Start > 0 && FullName->Buffer[Start - 1] != L'\\')
        Start--;
    BaseName->Buffer = FullName->Buffer + Start;
    BaseName->Length = FullName->Length - (USHORT)(Start * sizeof(WCHAR));
    BaseName->MaximumLength = BaseName->Length + sizeof(UNICODE_NULL);
}

static
VOID
LdrpCloseImage(
    _Inout_ PLDRP_IMAGE Image)
{
    if (Image->Base != NULL)
        NtUnmapViewOfSection(NtCurrentProcess(), Image->Base);
    if (Image->Section != NULL)
        NtClose(Image->Section);
    Image->Base = NULL;
    Image->Section = NULL;
}

static
NTSTATUS
LdrpOpenDllFile(
    _In_opt_ PULONG DllCharacteristics,
    _Inout_ PLDRP_IMAGE Image)
{
    LDRP_NAME_BUFFER NativeName;
    NTSTATUS Status;

    LdrpInitializeNameBuffer(&NativeName);
    Status = LdrpGetNativeName(&Image->FullName.Name, &NativeName);
    if (NT_SUCCESS(Status))
        Status = LdrpCreateDllSection(&NativeName.Name, NULL, DllCharacteristics, &Image->Section);
    LdrpFreeNameBuffer(&NativeName);
    return Status;
}

static
PIMAGE_COR20_HEADER
LdrpGetCorHeader(
    _In_ PVOID Base)
{
    PIMAGE_COR20_HEADER Header;
    ULONG Size;

    Header = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR, &Size);
    return Header != NULL && Size >= sizeof(*Header) && Header->cb >= sizeof(*Header) ? Header : NULL;
}

/* A 32-bit image that has no code of its own can be in a 64-bit process, for its resources or its IL */
static
BOOLEAN
LdrpIsForeignImageUsable(
    _In_ PLDRP_IMAGE Image)
{
#ifdef _WIN64
    const ULONG Mask = COMIMAGE_FLAGS_ILONLY | COMIMAGE_FLAGS_32BITREQUIRED | COMIMAGE_FLAGS_NATIVE_ENTRYPOINT;
    SECTION_IMAGE_INFORMATION Information;
    PIMAGE_COR20_HEADER CorHeader;

    if (Image->Headers->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
        return FALSE;
    if (NT_SUCCESS(NtQuerySection(Image->Section, SectionImageInformation, &Information, sizeof(Information), NULL)) &&
        (!Information.ImageContainsCode || Information.ComPlusNativeReady))
    {
        return TRUE;
    }
    CorHeader = LdrpGetCorHeader(Image->Base);
    return CorHeader != NULL && (CorHeader->Flags & Mask) == COMIMAGE_FLAGS_ILONLY;
#else
    UNREFERENCED_PARAMETER(Image);
    return FALSE;
#endif
}

/* STATUS_IMAGE_MACHINE_TYPE_MISMATCH: the image is one for another kind of process */
static
NTSTATUS
LdrpMapImage(
    _Inout_ PLDRP_IMAGE Image)
{
    PTEB Teb = NtCurrentTeb();
    PVOID ArbitraryUserPointer = Teb->NtTib.ArbitraryUserPointer;
    SIZE_T ViewSize = 0;
    NTSTATUS Status, ViewStatus;
#if defined(_M_ARM64)
    static const UNICODE_STRING BridgeName = RTL_CONSTANT_STRING(L"ntdll_chpe.dll");
    UNICODE_STRING BaseName;
#endif

    /* A debugger finds the name of the image there */
    Teb->NtTib.ArbitraryUserPointer = Image->FullName.Name.Buffer;
    Status = NtMapViewOfSection(Image->Section, NtCurrentProcess(), &Image->Base, 0, 0, NULL, &ViewSize, ViewShare, 0,
                                PAGE_EXECUTE_WRITECOPY);
    Teb->NtTib.ArbitraryUserPointer = ArbitraryUserPointer;
    if (!NT_SUCCESS(Status))
    {
        Image->Base = NULL;
        return Status;
    }

#if defined(_M_ARM64)
    LdrpGetBaseName(&Image->FullName.Name, &BaseName);
    if (Status == STATUS_IMAGE_NOT_AT_BASE && RtlEqualUnicodeString(&BaseName, &BridgeName, TRUE) &&
        LdrpUsePreMappedChpeBridge(&Image->Base))
    {
        Status = STATUS_SUCCESS;
    }
#endif

    ViewStatus = LdrpArchApplyImageView(Image->Base);
    if (!NT_SUCCESS(ViewStatus))
        return ViewStatus;
    Image->Headers = RtlImageNtHeader(Image->Base);
    if (Image->Headers == NULL)
        return STATUS_INVALID_IMAGE_FORMAT;

    Image->DataOnly = LdrpIsForeignImageUsable(Image);
    Image->Moved = !Image->DataOnly && Status == STATUS_IMAGE_NOT_AT_BASE;
    if (Image->DataOnly)
        return STATUS_SUCCESS;
    return Image->Headers->OptionalHeader.Magic != LDRP_NATIVE_IMAGE_MAGIC || Status == STATUS_IMAGE_MACHINE_TYPE_MISMATCH ?
           STATUS_IMAGE_MACHINE_TYPE_MISMATCH : STATUS_SUCCESS;
}

static
VOID
LdrpReportMissingImport(
    _In_z_ PWSTR DllName,
    _In_opt_z_ PWSTR DllPath)
{
    UNICODE_STRING Name, Path;
    ULONG_PTR Parameters[2] = { (ULONG_PTR)&Name, (ULONG_PTR)&Path };
    ULONG Response;

    RtlInitUnicodeString(&Name, DllName);
    RtlInitUnicodeString(&Path, DllPath != NULL ? DllPath : LdrpDefaultPath.Buffer);
    NtRaiseHardError(STATUS_DLL_NOT_FOUND, 2, 3, Parameters, OptionOk, &Response);
    if (LdrpInLdrInit)
        LdrpFatalHardErrorCount++;
}

/* The file of a name is the first one of the search path that this process can use */
static
NTSTATUS
LdrpMapDllFile(
    _In_opt_ PCWSTR SearchPath,
    _In_ PCUNICODE_STRING DllName,
    _In_opt_ PULONG DllCharacteristics,
    _Inout_ PLDRP_IMAGE Image)
{
    const BOOLEAN Searched = RtlDetermineDosPathNameType_U(DllName->Buffer) == RtlPathTypeRelative;
    PCWSTR Position = SearchPath != NULL ? SearchPath : LdrpDefaultPath.Buffer;
    BOOLEAN FoundForeign = FALSE, Redirected, SearchOn;
    PVOID OldRedirection;
    NTSTATUS Status;

    do
    {
        SearchOn = FALSE;
        Redirected = NT_SUCCESS(RtlWow64EnableFsRedirectionEx(NULL, &OldRedirection));
        if (Searched)
            Status = LdrpSearchDll(&Position, DllName, &Image->FullName);
        else
            Status = LdrpResolveDllPath(DllName->Buffer, &Image->FullName);
        if (Status == STATUS_DLL_NOT_FOUND && FoundForeign)
            Status = STATUS_INVALID_IMAGE_FORMAT;
        else if (NT_SUCCESS(Status))
            Status = LdrpOpenDllFile(DllCharacteristics, Image);
        if (Redirected)
            RtlWow64EnableFsRedirectionEx(OldRedirection, &OldRedirection);

        if (NT_SUCCESS(Status))
        {
            Status = LdrpMapImage(Image);
            if (Status == STATUS_IMAGE_MACHINE_TYPE_MISMATCH)
            {
                FoundForeign = TRUE;
                SearchOn = Searched;
                LdrpCloseImage(Image);
            }
        }
    } while (SearchOn);
    return Status;
}

static
NTSTATUS
LdrpFindAndMapDll(
    _In_opt_z_ PWSTR SearchPath,
    _In_opt_z_ PWSTR ReportedPath,
    _In_z_ PWSTR DllName,
    _In_opt_ PULONG DllCharacteristics,
    _In_ LDR_DLL_LOAD_REASON LoadReason,
    _In_ BOOLEAN Redirected,
    _Inout_ PLDRP_IMAGE Image)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    Status = RtlInitUnicodeStringEx(&Name, DllName);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_DLL_NOT_FOUND;
    if (LdrpKnownDllObjectDirectory != NULL && !Redirected && !LdrpHasSeparator(&Name))
    {
        Status = LdrpOpenKnownDll(&Name, &Image->FullName, &Image->Section);
        if (NT_SUCCESS(Status))
            Status = LdrpMapImage(Image);
    }
    if (Status == STATUS_DLL_NOT_FOUND)
        Status = LdrpMapDllFile(SearchPath, &Name, DllCharacteristics, Image);
    if (Status == STATUS_DLL_NOT_FOUND && LoadReason == LoadReasonStaticDependency)
        LdrpReportMissingImport(DllName, ReportedPath);

    if (Status == STATUS_IMAGE_MACHINE_TYPE_MISMATCH)
    {
        DPRINT1("LDR: %wZ is not for the machine of process %wZ\n", &Image->FullName.Name,
                &NtCurrentPeb()->ProcessParameters->ImagePathName);
        Status = STATUS_INVALID_IMAGE_FORMAT;
    }
    return Status;
}

/* An image without relocation data can be anywhere, unless its header says that the data was taken out */
static
NTSTATUS
LdrpRelocateImage(
    _In_ PLDRP_IMAGE Image)
{
    PVOID ArbitraryUserPointer;
    PTEB Teb = NtCurrentTeb();
    NTSTATUS Status;
    ULONG Size = 0;

    if (!(Image->Headers->FileHeader.Characteristics & IMAGE_FILE_RELOCS_STRIPPED) &&
        RtlImageDirectoryEntryToData(Image->Base, TRUE, IMAGE_DIRECTORY_ENTRY_BASERELOC, &Size) == NULL && Size == 0)
    {
        return STATUS_SUCCESS;
    }

    Status = LdrpSetProtection(Image->Base, FALSE);
    if (NT_SUCCESS(Status))
    {
        Status = LdrRelocateImageWithBias(Image->Base, 0, NULL, STATUS_SUCCESS, STATUS_CONFLICTING_ADDRESSES,
                                          STATUS_INVALID_IMAGE_FORMAT);
    }
    if (NT_SUCCESS(Status))
    {
        ArbitraryUserPointer = Teb->NtTib.ArbitraryUserPointer;
        Teb->NtTib.ArbitraryUserPointer = Image->FullName.Name.Buffer;
        Status = LdrpSetProtection(Image->Base, TRUE);
        Teb->NtTib.ArbitraryUserPointer = ArbitraryUserPointer;
    }
    if (ShowSnaps)
        DPRINT1("LDR: %wZ relocated to %p: %x\n", &Image->FullName.Name, Image->Base, Status);
    return Status;
}

/* The entry gets the names, with the base name as the end of the full name */
static
NTSTATUS
LdrpSetEntryNames(
    _In_ PCUNICODE_STRING FullName,
    _Inout_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    const SIZE_T Size = FullName->Length + sizeof(UNICODE_NULL);
    UNICODE_STRING Suffix;

    LdrEntry->FullDllName.Buffer = RtlAllocateHeap(LdrpHeap, 0, Size);
    if (LdrEntry->FullDllName.Buffer == NULL)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(LdrEntry->FullDllName.Buffer, FullName->Buffer, Size);
    LdrEntry->FullDllName.Length = FullName->Length;
    LdrEntry->FullDllName.MaximumLength = (USHORT)Size;

    /* A 32-bit process knows its system directory by the name that all processes use */
    if (LdrpGetWow64SystemDllSuffix(&LdrEntry->FullDllName, &LdrpWow64Directory, &Suffix))
    {
        RtlCopyMemory(Suffix.Buffer - LdrpWow64Directory.Length / sizeof(WCHAR), LdrpLogicalDirectory.Buffer,
                      LdrpLogicalDirectory.Length);
    }
    LdrpGetBaseName(&LdrEntry->FullDllName, &LdrEntry->BaseDllName);
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpCreateEntry(
    _In_ PLDRP_IMAGE Image,
    _In_opt_ PLDR_DATA_TABLE_ENTRY Importer,
    _In_ LDR_DLL_LOAD_REASON LoadReason,
    _In_ BOOLEAN Redirected,
    _Out_ PLDR_DATA_TABLE_ENTRY *DataTableEntry)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PIMAGE_COR20_HEADER CorHeader;
    NTSTATUS Status;

    LdrEntry = LdrpAllocateDataTableEntry(Image->Base);
    if (LdrEntry == NULL)
        return STATUS_NO_MEMORY;
    Status = LdrpSetEntryNames(&Image->FullName.Name, LdrEntry);
    if (!NT_SUCCESS(Status))
    {
        LdrpFinalizeAndDeallocateDataTableEntry(LdrEntry);
        return Status;
    }

    LdrEntry->LoadReason = LoadReason;
    LdrEntry->ProcessStaticImport = Importer != NULL && (Importer->DllBase == NtCurrentPeb()->ImageBaseAddress ||
                                                         Importer->ProcessStaticImport);
    if (Redirected)
        LdrEntry->Flags |= LDRP_REDIRECTED;

    CorHeader = LdrpGetCorHeader(Image->Base);
    if (CorHeader != NULL && (CorHeader->Flags & COMIMAGE_FLAGS_ILONLY))
        LdrEntry->Flags |= LDRP_COR_IMAGE;
    if ((Image->Headers->FileHeader.Characteristics & IMAGE_FILE_DLL) && !Image->DataOnly)
    {
        LdrEntry->Flags |= LDRP_IMAGE_DLL;
        if (!(LdrEntry->Flags & LDRP_COR_IMAGE))
            LdrEntry->EntryPoint = LdrpFetchAddressOfEntryPoint(Image->Base);
    }

    *DataTableEntry = LdrEntry;
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpPrepareImage(
    _In_ PLDRP_IMAGE Image,
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Image->Moved)
        Status = LdrpRelocateImage(Image);
    if (NT_SUCCESS(Status))
        Status = LdrpProcessLoadConfig(LdrEntry);
#if defined(_M_ARM64)
    if (NT_SUCCESS(Status) && ChpeIsChpeProcess() && !ChpeRegisterImageCodeRanges(LdrEntry->DllBase))
        Status = STATUS_INVALID_IMAGE_FORMAT;
#endif
    if (!NT_SUCCESS(Status))
        DPRINT1("LDR: %wZ cannot be prepared, Status = 0x%08lx\n", &LdrEntry->BaseDllName, Status);
    return Status;
}

NTSTATUS
NTAPI
LdrpMapDll(
    _In_opt_ PWSTR SearchPath,
    _In_opt_ PWSTR DllPath2,
    _In_ PWSTR DllName,
    _In_opt_ PULONG DllCharacteristics,
    _In_opt_ PLDR_DATA_TABLE_ENTRY Importer,
    _In_ LDR_DLL_LOAD_REASON LoadReason,
    _In_ BOOLEAN Redirect,
    _Out_ PLDR_DATA_TABLE_ENTRY *DataTableEntry)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry = NULL;
    LDRP_IMAGE Image = { 0 };
    NTSTATUS Status;

    *DataTableEntry = NULL;
    if (ShowSnaps)
        DPRINT1("LDR: LdrpMapDll: Image Name %ws, Search Path %ws\n", DllName, SearchPath != NULL ? SearchPath : L"");

    LdrpInitializeNameBuffer(&Image.FullName);
    Status = LdrpFindAndMapDll(SearchPath, DllPath2, DllName, DllCharacteristics, LoadReason, Redirect, &Image);
    if (NT_SUCCESS(Status))
        Status = LdrpCreateEntry(&Image, Importer, LoadReason, Redirect, &LdrEntry);
    if (NT_SUCCESS(Status))
    {
        LdrpInsertMemoryTableEntry(LdrEntry);
        Status = LdrpPrepareImage(&Image, LdrEntry);
        if (!NT_SUCCESS(Status))
        {
            LdrpRemoveMemoryTableEntry(LdrEntry);
            LdrpFinalizeAndDeallocateDataTableEntry(LdrEntry);
        }
    }
    if (NT_SUCCESS(Status))
    {
        /* The view belongs to the entry now */
        Image.Base = NULL;
        *DataTableEntry = LdrEntry;
        if (SearchPath != NULL && SearchPath != LdrpDefaultPath.Buffer)
            LdrpSaveModuleLoadPath(LdrEntry, SearchPath);
        if (LdrpNumberOfProcessors > 1 && (LdrEntry->Flags & LDRP_IMAGE_DLL))
            LdrpValidateImageForMp(LdrEntry);
    }

    LdrpCloseImage(&Image);
    LdrpFreeNameBuffer(&Image.FullName);
    return Status;
}
