/*
 * PROJECT:     ReactOS NT User Mode Library
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Verifier support routines
 * COPYRIGHT:   Copyright 2011 Aleksey Bragin (aleksey@reactos.org)
 *              Copyright 2018-2025 Mark Jansen (mark.jansen@reactos.org)
 */


#include <ntdll.h>
#include <libernt/verifier.h>

#define NDEBUG
#include <debug.h>

extern PLDR_DATA_TABLE_ENTRY LdrpImageEntry;
extern RTL_VERIFIER_HEAP_TABLE RtlpVerifierHeapTable;
extern IMAGE_DOS_HEADER __ImageBase;

VOID NTAPI AVrfInternalHeapFreeNotification(PVOID AllocationBase, SIZE_T AllocationSize);

ULONG AVrfpVerifierFlags = 0;
WCHAR AVrfpVerifierDllsString[256] = { 0 };
ULONG AVrfpDebug = 0;
BOOL AVrfpInitialized = FALSE;
RTL_CRITICAL_SECTION AVrfpVerifierLock;
LIST_ENTRY AVrfpVerifierProvidersList;

#define VERIFIER_DLL_FLAGS_RESOLVED  1

/* Verifier engine mini-load state. The engine is mapped before the process
   heap exists, so everything involved in loading it is static storage. */
static PVOID AVrfpEngineBase;
static BOOLEAN AVrfpEngineLoaded;
static BOOLEAN AVrfpEngineModuleRegistered;
static const WCHAR AVrfpEngineFileName[] = L"\\SystemRoot\\System32\\verifier.dll";
static const WCHAR AVrfpEngineFileNameWow64[] = L"\\SystemRoot\\SysWOW64\\verifier.dll";
static const WCHAR AVrfpEngineSystem32Tail[] = L"\\System32\\verifier.dll";
static const WCHAR AVrfpEngineSysWow64Tail[] = L"\\SysWOW64\\verifier.dll";
PULONG RtlpVerifierPageHeapFlags;
PRTL_VERIFIER_PROVIDER_DESCRIPTOR AVrfpEngineProviderDescriptor;

typedef
VOID
(NTAPI *RTLP_APPLICATION_VERIFIER_STOP_ROUTINE)(
    ULONG_PTR Code,
    PCSTR Message,
    PVOID Value1,
    PCSTR Description1,
    PVOID Value2,
    PCSTR Description2,
    PVOID Value3,
    PCSTR Description3,
    PVOID Value4,
    PCSTR Description4);

extern RTLP_APPLICATION_VERIFIER_STOP_ROUTINE RtlpApplicationVerifierStopRoutine;

/* Case-sensitive byte compare for export names, CRT-free */
static
LONG
AVrfpCompareExportName(PCSTR String1, PCSTR String2)
{
    while (*String1 && (*String1 == *String2))
    {
        String1++;
        String2++;
    }
    return (LONG)*(const UCHAR*)String1 - (LONG)*(const UCHAR*)String2;
}

/* Case-insensitive compare for module names, CRT-free */
static
BOOLEAN
AVrfpMatchModuleName(PCSTR String1, PCSTR String2)
{
    CHAR c1, c2;
    do
    {
        c1 = *String1++;
        c2 = *String2++;
        if (c1 >= 'A' && c1 <= 'Z') c1 += 'a' - 'A';
        if (c2 >= 'A' && c2 <= 'Z') c2 += 'a' - 'A';
        if (c1 != c2) return FALSE;
    } while (c1);
    return TRUE;
}

/* Find an export in an image by name or ordinal without involving the loader */
static
PVOID
AVrfpFindExport(PVOID ImageBase, PCSTR Name, ULONG Ordinal)
{
    PIMAGE_EXPORT_DIRECTORY ExportDir;
    PULONG Functions, Names;
    PUSHORT Ordinals;
    ULONG ExportSize;

    if (!RtlImageNtHeader(ImageBase))
        return NULL;

    ExportDir = RtlImageDirectoryEntryToData(ImageBase,
                                             TRUE,
                                             IMAGE_DIRECTORY_ENTRY_EXPORT,
                                             &ExportSize);
    if (!ExportDir)
        return NULL;

    Functions = (PULONG)((PBYTE)ImageBase + ExportDir->AddressOfFunctions);
    Ordinals = (PUSHORT)((PBYTE)ImageBase + ExportDir->AddressOfNameOrdinals);
    Names = (PULONG)((PBYTE)ImageBase + ExportDir->AddressOfNames);

    if (Name)
    {
        LONG Low = 0, High = (LONG)ExportDir->NumberOfNames - 1;

        while (Low <= High)
        {
            LONG Middle = (Low + High) / 2;
            PCSTR ExportName = (PCSTR)ImageBase + Names[Middle];
            LONG Comparison = AVrfpCompareExportName(Name, ExportName);

            if (Comparison == 0)
            {
                ULONG Index = Ordinals[Middle];
                if (Index >= ExportDir->NumberOfFunctions)
                    return NULL;
                return (PBYTE)ImageBase + Functions[Index];
            }
            if (Comparison < 0)
                High = Middle - 1;
            else
                Low = Middle + 1;
        }
        return NULL;
    }

    /* Ordinal lookup */
    if (Ordinal < ExportDir->Base ||
        Ordinal - ExportDir->Base >= ExportDir->NumberOfFunctions)
    {
        return NULL;
    }

    return (PBYTE)ImageBase + Functions[Ordinal - ExportDir->Base];
}

/* Resolve the engine imports against ntdll, the only module the engine may
   import. The IAT pages are read-only image pages and are unprotected for
   the duration of the write. */
static
NTSTATUS
AVrfpSnapEngineImports(PVOID EngineBase, PVOID NtdllBase)
{
    PIMAGE_IMPORT_DESCRIPTOR ImportDescriptor;
    ULONG ImportSize;

    ImportDescriptor = RtlImageDirectoryEntryToData(EngineBase,
                                                    TRUE,
                                                    IMAGE_DIRECTORY_ENTRY_IMPORT,
                                                    &ImportSize);
    if (!ImportDescriptor)
        return STATUS_SUCCESS;

    for (; ImportDescriptor->Name && ImportDescriptor->FirstThunk; ImportDescriptor++)
    {
        PCSTR ModuleName = (PCSTR)EngineBase + ImportDescriptor->Name;
        PIMAGE_THUNK_DATA OriginalThunk, FirstThunk;
        NTSTATUS Status;

        if (!AVrfpMatchModuleName(ModuleName, "ntdll.dll"))
        {
            DPRINT1("AVRF: engine imports unexpected module %s\n", ModuleName);
            return STATUS_INVALID_IMAGE_FORMAT;
        }

        OriginalThunk = (PIMAGE_THUNK_DATA)((PBYTE)EngineBase +
            (ImportDescriptor->OriginalFirstThunk ?
             ImportDescriptor->OriginalFirstThunk : ImportDescriptor->FirstThunk));
        FirstThunk = (PIMAGE_THUNK_DATA)((PBYTE)EngineBase + ImportDescriptor->FirstThunk);

        /* Unprotect the IAT pages of this descriptor */
        {
            SIZE_T Count = 0;
            ULONG OldProtection;
            PVOID ProtectBase;
            SIZE_T ProtectSize;

            while (OriginalThunk[Count].u1.AddressOfData)
                Count++;

            ProtectBase = (PVOID)((ULONG_PTR)FirstThunk & ~(ULONG_PTR)(PAGE_SIZE - 1));
            ProtectSize = (((ULONG_PTR)FirstThunk + (Count + 1) * sizeof(IMAGE_THUNK_DATA) -
                            (ULONG_PTR)ProtectBase) + PAGE_SIZE - 1) & ~(SIZE_T)(PAGE_SIZE - 1);

            Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                            &ProtectBase,
                                            &ProtectSize,
                                            PAGE_READWRITE,
                                            &OldProtection);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("AVRF: unable to unprotect engine IAT, status 0x%lx\n", Status);
                return Status;
            }
        }

        for (; OriginalThunk->u1.AddressOfData; OriginalThunk++, FirstThunk++)
        {
            PVOID Target = NULL;

            if (IMAGE_SNAP_BY_ORDINAL(OriginalThunk->u1.Ordinal))
            {
                Target = AVrfpFindExport(NtdllBase, NULL, (ULONG)IMAGE_ORDINAL(OriginalThunk->u1.Ordinal));
            }
            else
            {
                PIMAGE_IMPORT_BY_NAME ImportName =
                    (PIMAGE_IMPORT_BY_NAME)((PBYTE)EngineBase + OriginalThunk->u1.AddressOfData);
                Target = AVrfpFindExport(NtdllBase, (PCSTR)ImportName->Name, 0);
            }

            if (!Target)
            {
                DPRINT1("AVRF: unable to resolve engine import\n");
                return STATUS_ENTRYPOINT_NOT_FOUND;
            }

            FirstThunk->u1.Function = (ULONG_PTR)Target;
        }

        /* The IAT stays writable, as with any image mapped by the loader */
    }

    return STATUS_SUCCESS;
}

/*
 * Mini-load the verifier engine before the process heap exists. The engine
 * is not part of the loader lists and no heap memory is used anywhere on
 * this path. On success the engine heap table is copied into this ntdll
 * and page heap arbitration is armed.
 *
 * The mini-load architecture and the helper-table/heap-table exchange are
 * documented in open publications: Alex Ionescu, "Hooking Nirvana",
 * RECON 2015 (see sdk/include/libernt/verifier.h for full references).
 * Mechanism details were confirmed by black-box Windows 11 observation.
 */
NTSTATUS
NTAPI
AvrfMiniLoadDll(PUNICODE_STRING ImagePathName, HANDLE KeyHandle)
{
    UNICODE_STRING EnginePath;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle, SectionHandle;
    NTSTATUS Status;
    PVOID ViewBase = NULL;
    SIZE_T ViewSize = 0;
    PIMAGE_NT_HEADERS NtHeaders, NtDllHeaders;
    RTL_VERIFIER_HELPER_TABLE HelperTable;
    PRTL_VERIFIER_HELPER_TABLE HelperTablePointer;
    PDLL_INIT_ROUTINE EntryPoint;
    PCWSTR EngineFileName;
    BOOLEAN Initialized = FALSE;

    if (AVrfpEngineLoaded)
        return STATUS_SUCCESS;

    /* Open, create the section and map the engine manually */
    EngineFileName = (sizeof(PVOID) == sizeof(ULONG) && NtCurrentTeb()->WowTebOffset) ?
                     AVrfpEngineFileNameWow64 : AVrfpEngineFileName;
    RtlInitUnicodeString(&EnginePath, EngineFileName);
    InitializeObjectAttributes(&ObjectAttributes,
                               &EnginePath,
                               OBJ_CASE_INSENSITIVE,
                               NULL,
                               NULL);

    Status = NtOpenFile(&FileHandle,
                        SYNCHRONIZE | FILE_EXECUTE | FILE_READ_DATA,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_DELETE,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("AVRF: unable to open verifier.dll, status 0x%lx\n", Status);
        return Status;
    }

    Status = NtCreateSection(&SectionHandle,
                             SECTION_MAP_READ | SECTION_MAP_EXECUTE | SECTION_MAP_WRITE,
                             NULL,
                             NULL,
                             PAGE_EXECUTE,
                             SEC_IMAGE,
                             FileHandle);
    NtClose(FileHandle);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("AVRF: unable to create section for verifier.dll, status 0x%lx\n", Status);
        return Status;
    }

    Status = NtMapViewOfSection(SectionHandle,
                                NtCurrentProcess(),
                                &ViewBase,
                                0,
                                0,
                                NULL,
                                &ViewSize,
                                ViewShare,
                                0,
                                PAGE_READWRITE);
    NtClose(SectionHandle);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("AVRF: unable to map verifier.dll, status 0x%lx\n", Status);
        return Status;
    }

    NtHeaders = RtlImageNtHeader(ViewBase);
    NtDllHeaders = RtlImageNtHeader((PVOID)&__ImageBase);
    if (!NtHeaders || !NtDllHeaders ||
        NtHeaders->FileHeader.Machine != NtDllHeaders->FileHeader.Machine ||
        NtHeaders->OptionalHeader.Magic != NtDllHeaders->OptionalHeader.Magic)
    {
        DPRINT1("AVRF: %wZ has the wrong image type for this process (machine %04x/%04x, magic %04x/%04x)\n",
                &EnginePath,
                NtHeaders ? NtHeaders->FileHeader.Machine : 0,
                NtDllHeaders ? NtDllHeaders->FileHeader.Machine : 0,
                NtHeaders ? NtHeaders->OptionalHeader.Magic : 0,
                NtDllHeaders ? NtDllHeaders->OptionalHeader.Magic : 0);
        Status = STATUS_INVALID_IMAGE_FORMAT;
        goto Failure;
    }

    /* Relocate the image when it did not land at its preferred base */
    if ((ULONG_PTR)ViewBase != NtHeaders->OptionalHeader.ImageBase)
    {
        ULONG RelocateStatus;

        Status = LdrpSetProtection(ViewBase, FALSE);
        if (!NT_SUCCESS(Status))
            goto Failure;

        RelocateStatus = LdrRelocateImageWithBias(ViewBase,
                                                  0,
                                                  NULL,
                                                  STATUS_SUCCESS,
                                                  STATUS_IMAGE_NOT_AT_BASE,
                                                  STATUS_INVALID_IMAGE_FORMAT);
        Status = LdrpSetProtection(ViewBase, TRUE);
        if (NT_SUCCESS(Status) && RelocateStatus != STATUS_SUCCESS)
        {
            DPRINT1("AVRF: unable to relocate verifier.dll, status 0x%lx\n", RelocateStatus);
            Status = STATUS_INVALID_IMAGE_FORMAT;
        }
        if (!NT_SUCCESS(Status))
            goto Failure;
    }

    /* Resolve its imports against this ntdll instance only */
    Status = AVrfpSnapEngineImports(ViewBase, &__ImageBase);
    if (!NT_SUCCESS(Status))
        goto Failure;

    /* Build the helper table. Entries the engine consumes are mandatory;
       stack tracing helpers this ntdll does not implement stay NULL. */
    RtlZeroMemory(&HelperTable, sizeof(HelperTable));
    HelperTable.Length = sizeof(HelperTable);
    HelperTable.AvrfInternalHeapFreeNotification = AVrfInternalHeapFreeNotification;
    HelperTable.ImagePathName = ImagePathName;
    HelperTable.RtlQueryImageFileExecutionOptions = (PVOID)LdrQueryImageFileExecutionOptionsEx;
    HelperTable.ImageFileOptionsKey = KeyHandle;
    HelperTable.NtdllBase = &__ImageBase;
    HelperTablePointer = &HelperTable;

    /* Initialize the engine */
    EntryPoint = (PDLL_INIT_ROUTINE)((PBYTE)ViewBase + NtHeaders->OptionalHeader.AddressOfEntryPoint);

    _SEH2_TRY
    {
        Initialized = LdrpCallInitRoutine(EntryPoint,
                                          ViewBase,
                                          DLL_PROCESS_VERIFIER_TABLE,
                                          &HelperTablePointer);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Initialized = FALSE;
    }
    _SEH2_END;

    if (!Initialized)
    {
        DPRINT1("AVRF: verifier engine initialization failed\n");
        Status = STATUS_DLL_INIT_FAILED;
        goto Failure;
    }

    /* Validate what the engine published */
    if (!HelperTable.ProviderDescriptor ||
        HelperTable.ProviderDescriptor->Length != sizeof(RTL_VERIFIER_PROVIDER_DESCRIPTOR) ||
        !HelperTable.HeapTable ||
        HelperTable.HeapTable->Length != sizeof(RTL_VERIFIER_HEAP_TABLE) ||
        !HelperTable.PageHeapFlags)
    {
        DPRINT1("AVRF: verifier engine published invalid objects\n");
        Status = STATUS_DLL_INIT_FAILED;
        goto Failure;
    }

    RtlpApplicationVerifierStopRoutine =
        (RTLP_APPLICATION_VERIFIER_STOP_ROUTINE)AVrfpFindExport(ViewBase, "VerifierStopMessage", 0);

    /* Copy the heap table into this ntdll and remember the engine objects */
    RtlCopyMemory(&RtlpVerifierHeapTable, HelperTable.HeapTable, sizeof(RTL_VERIFIER_HEAP_TABLE));
    RtlpVerifierPageHeapFlags = HelperTable.PageHeapFlags;
    AVrfpEngineProviderDescriptor = HelperTable.ProviderDescriptor;
    AVrfpEngineBase = ViewBase;
    AVrfpEngineLoaded = TRUE;
    RtlpPageHeapEnabled = TRUE;

    DPRINT("AVRF: verifier engine loaded at %p\n", ViewBase);
    return STATUS_SUCCESS;

Failure:
    if (ViewBase)
        NtUnmapViewOfSection(NtCurrentProcess(), ViewBase);
    return Status;
}


typedef struct _VERIFIER_PROVIDER
{
    LIST_ENTRY ListEntry;
    UNICODE_STRING DllName;
    PVOID BaseAddress;
    PVOID EntryPoint;
    PLDR_DATA_TABLE_ENTRY LdrEntry;

    // Provider data
    PRTL_VERIFIER_DLL_DESCRIPTOR ProviderDlls;
    RTL_VERIFIER_DLL_LOAD_CALLBACK ProviderDllLoadCallback;
    RTL_VERIFIER_DLL_UNLOAD_CALLBACK ProviderDllUnloadCallback;
    RTL_VERIFIER_NTDLLHEAPFREE_CALLBACK ProviderNtdllHeapFreeCallback;
} VERIFIER_PROVIDER, *PVERIFIER_PROVIDER;




VOID
NTAPI
AVrfReadIFEO(HANDLE KeyHandle)
{
    NTSTATUS Status;

    Status = LdrQueryImageFileKeyOption(KeyHandle,
                                        L"VerifierDlls",
                                        REG_SZ,
                                        AVrfpVerifierDllsString,
                                        sizeof(AVrfpVerifierDllsString) - sizeof(WCHAR),
                                        NULL);

    if (!NT_SUCCESS(Status))
        AVrfpVerifierDllsString[0] = UNICODE_NULL;

    Status = LdrQueryImageFileKeyOption(KeyHandle,
                                        L"VerifierFlags",
                                        REG_DWORD,
                                        &AVrfpVerifierFlags,
                                        sizeof(AVrfpVerifierFlags),
                                        NULL);
    if (!NT_SUCCESS(Status) || !AVrfpVerifierFlags)
        AVrfpVerifierFlags = RTL_VRF_FLG_HANDLE_CHECKS | RTL_VRF_FLG_FAST_FILL_HEAP | RTL_VRF_FLG_LOCK_CHECKS;

    Status = LdrQueryImageFileKeyOption(KeyHandle,
                                        L"VerifierDebug",
                                        REG_DWORD,
                                        &AVrfpDebug,
                                        sizeof(AVrfpDebug),
                                        NULL);
    if (!NT_SUCCESS(Status))
        AVrfpDebug = 0;
}


NTSTATUS
NTAPI
LdrpInitializeApplicationVerifierPackage(HANDLE KeyHandle, PPEB Peb, BOOLEAN SystemWide, BOOLEAN ReadAdvancedOptions)
{
    PUNICODE_STRING ImagePathName = NULL;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(SystemWide);

    /* The verifier options decide later which checks the providers enable */
    AVrfReadIFEO(KeyHandle);

    /* Mini-load the verifier engine. This happens before the process heap
       exists, so no memory allocation is possible on this path: the engine
       brings its own page heap implementation and ntdll only exchanges
       static objects with it through the helper table. */
    if (Peb->ProcessParameters)
        ImagePathName = &Peb->ProcessParameters->ImagePathName;

    Status = AvrfMiniLoadDll(ImagePathName, KeyHandle);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("AVRF: unable to load the verifier engine, status 0x%lx\n", Status);
        return Status;
    }

    /* Publish the image verifier options through the engine descriptor,
       mirroring what ntdll does after engine initialization on Windows */
    if (AVrfpEngineProviderDescriptor)
    {
        AVrfpEngineProviderDescriptor->VerifierFlags = AVrfpVerifierFlags;
        AVrfpEngineProviderDescriptor->VerifierDebug = AVrfpDebug;
    }

    /* If global flags request DPH, perform some additional actions */
    if (Peb->NtGlobalFlag & FLG_HEAP_PAGE_ALLOCS)
    {
        // TODO: Read advanced DPH flags from the registry if requested
        if (ReadAdvancedOptions)
        {
            UNIMPLEMENTED;
        }
    }

    return STATUS_SUCCESS;
}

BOOLEAN
AVrfpIsVerifierProviderDll(PVOID BaseAddress)
{
    PLIST_ENTRY Entry;
    PVERIFIER_PROVIDER Provider;

    for (Entry = AVrfpVerifierProvidersList.Flink; Entry != &AVrfpVerifierProvidersList; Entry = Entry->Flink)
    {
        Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);

        if (BaseAddress == Provider->BaseAddress)
            return TRUE;
    }

    return FALSE;
}

SIZE_T
AVrfpCountThunks(PIMAGE_THUNK_DATA Thunk)
{
    SIZE_T Count = 0;
    while (Thunk[Count].u1.Function)
        Count++;
    return Count;
}

VOID
AVrfpSnapDllImports(IN PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    ULONG Size;
    PIMAGE_IMPORT_DESCRIPTOR ImportDescriptor;
    PBYTE DllBase = LdrEntry->DllBase;

    ImportDescriptor = RtlImageDirectoryEntryToData(DllBase, TRUE, IMAGE_DIRECTORY_ENTRY_IMPORT, &Size);
    if (!ImportDescriptor)
    {
        //SHIMENG_INFO("Skipping module 0x%p \"%wZ\" due to no iat found\n", LdrEntry->DllBase, &LdrEntry->BaseDllName);
        return;
    }

    for (; ImportDescriptor->Name && ImportDescriptor->OriginalFirstThunk; ImportDescriptor++)
    {
        PIMAGE_THUNK_DATA FirstThunk;
        PVOID UnprotectedPtr = NULL;
        SIZE_T UnprotectedSize = 0;
        ULONG OldProtection = 0;
        FirstThunk = (PIMAGE_THUNK_DATA)(DllBase + ImportDescriptor->FirstThunk);

        /* Walk all imports */
        for (;FirstThunk->u1.Function; FirstThunk++)
        {
            PLIST_ENTRY Entry;
            PVERIFIER_PROVIDER Provider;

            for (Entry = AVrfpVerifierProvidersList.Flink; Entry != &AVrfpVerifierProvidersList; Entry = Entry->Flink)
            {
                PRTL_VERIFIER_DLL_DESCRIPTOR DllDescriptor;

                Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);
                for (DllDescriptor = Provider->ProviderDlls; DllDescriptor && DllDescriptor->DllName; ++DllDescriptor)
                {
                    PRTL_VERIFIER_THUNK_DESCRIPTOR ThunkDescriptor;

                    for (ThunkDescriptor = DllDescriptor->DllThunks; ThunkDescriptor && ThunkDescriptor->ThunkName; ++ThunkDescriptor)
                    {
                        /* Just compare function addresses, the loader will have handled forwarders and ordinals for us */
                        if ((PVOID)FirstThunk->u1.Function != ThunkDescriptor->ThunkOldAddress)
                            continue;

                        if (!UnprotectedPtr)
                        {
                            PVOID Ptr = &FirstThunk->u1.Function;
                            SIZE_T Size = sizeof(FirstThunk->u1.Function) * AVrfpCountThunks(FirstThunk);
                            NTSTATUS Status;

                            UnprotectedPtr = Ptr;
                            UnprotectedSize = Size;

                            Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                                            &Ptr,
                                                            &Size,
                                                            PAGE_EXECUTE_READWRITE,
                                                            &OldProtection);

                            if (!NT_SUCCESS(Status))
                            {
                                DbgPrint("AVRF: Unable to unprotect IAT to modify thunks (status %08X).\n", Status);
                                UnprotectedPtr = NULL;
                                continue;
                            }
                        }

                        if (ThunkDescriptor->ThunkNewAddress == NULL)
                        {
                            DbgPrint("AVRF: internal error: New thunk for %s is null.\n", ThunkDescriptor->ThunkName);
                            continue;
                        }
                        FirstThunk->u1.Function = (SIZE_T)ThunkDescriptor->ThunkNewAddress;
                        if (AVrfpDebug & RTL_VRF_DBG_SHOWSNAPS)
                            DbgPrint("AVRF: Snapped (%wZ: %s) with (%wZ: %p).\n",
                                        &LdrEntry->BaseDllName,
                                        ThunkDescriptor->ThunkName,
                                        &Provider->DllName,
                                        ThunkDescriptor->ThunkNewAddress);
                    }
                }
            }
        }

        if (UnprotectedPtr)
        {
            PVOID Ptr = UnprotectedPtr;
            SIZE_T Size = UnprotectedSize;
            NTSTATUS Status;

            UnprotectedPtr = Ptr;
            UnprotectedSize = Size;

            Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                            &Ptr,
                                            &Size,
                                            OldProtection,
                                            &OldProtection);
            if (!NT_SUCCESS(Status))
            {
                DbgPrint("AVRF: Unable to reprotect IAT to modify thunks (status %08X).\n", Status);
            }
        }
    }
}


static
BOOLEAN
AVrfpImageBitnessMatches(PVOID DllBase)
{
    PIMAGE_NT_HEADERS NtHeaders = RtlImageNtHeader(DllBase);

    if (!NtHeaders)
        return FALSE;

    if (sizeof(PVOID) == sizeof(ULONG))
        return NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC;

    return NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
}

VOID
AvrfpResolveThunks(IN PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PLIST_ENTRY Entry;
    PVERIFIER_PROVIDER Provider;

    if (!AVrfpInitialized || !AVrfpImageBitnessMatches(LdrEntry->DllBase))
        return;

    for (Entry = AVrfpVerifierProvidersList.Flink; Entry != &AVrfpVerifierProvidersList; Entry = Entry->Flink)
    {
        PRTL_VERIFIER_DLL_DESCRIPTOR DllDescriptor;

        Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);

        for (DllDescriptor = Provider->ProviderDlls; DllDescriptor && DllDescriptor->DllName; ++DllDescriptor)
        {
            PRTL_VERIFIER_THUNK_DESCRIPTOR ThunkDescriptor;

            if ((DllDescriptor->DllFlags & VERIFIER_DLL_FLAGS_RESOLVED) ||
                _wcsicmp(DllDescriptor->DllName, LdrEntry->BaseDllName.Buffer))
                continue;

            if (AVrfpDebug & RTL_VRF_DBG_SHOWVERIFIEDEXPORTS)
                DbgPrint("AVRF: pid 0x%X: found dll descriptor for `%wZ' with verified exports\n",
                            NtCurrentTeb()->ClientId.UniqueProcess,
                            &LdrEntry->BaseDllName);

            for (ThunkDescriptor = DllDescriptor->DllThunks; ThunkDescriptor && ThunkDescriptor->ThunkName; ++ThunkDescriptor)
            {
                if (!ThunkDescriptor->ThunkOldAddress)
                {
                    ANSI_STRING ThunkName;

                    RtlInitAnsiString(&ThunkName, ThunkDescriptor->ThunkName);
                    /* We cannot call the public api, because that would run init routines! */
                    if (NT_SUCCESS(LdrpGetProcedureAddress(LdrEntry->DllBase, &ThunkName, 0, &ThunkDescriptor->ThunkOldAddress, FALSE, NULL, NULL, LdrEntry->DllBase)))
                    {
                        if (AVrfpDebug & RTL_VRF_DBG_SHOWFOUNDEXPORTS)
                            DbgPrint("AVRF: (%wZ) %Z export found.\n", &LdrEntry->BaseDllName, &ThunkName);
                    }
                    else
                    {
                        if (AVrfpDebug & RTL_VRF_DBG_SHOWFOUNDEXPORTS)
                            DbgPrint("AVRF: warning: did not find `%Z' export in %wZ.\n", &ThunkName, &LdrEntry->BaseDllName);
                    }
                }
            }

            DllDescriptor->DllFlags |= VERIFIER_DLL_FLAGS_RESOLVED;
        }
    }

    AVrfpSnapDllImports(LdrEntry);
}



VOID
NTAPI
AVrfDllLoadNotification(IN PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PLIST_ENTRY Entry;

    if (!(NtCurrentPeb()->NtGlobalFlag & FLG_APPLICATION_VERIFIER))
        return;

    RtlEnterCriticalSection(&AVrfpVerifierLock);
    if (!AVrfpIsVerifierProviderDll(LdrEntry->DllBase))
    {
        AvrfpResolveThunks(LdrEntry);

        for (Entry = AVrfpVerifierProvidersList.Flink; Entry != &AVrfpVerifierProvidersList; Entry = Entry->Flink)
        {
            PVERIFIER_PROVIDER Provider;
            RTL_VERIFIER_DLL_LOAD_CALLBACK ProviderDllLoadCallback;

            Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);

            ProviderDllLoadCallback = Provider->ProviderDllLoadCallback;
            if (ProviderDllLoadCallback)
            {
                ProviderDllLoadCallback(LdrEntry->BaseDllName.Buffer,
                                        LdrEntry->DllBase,
                                        LdrEntry->SizeOfImage,
                                        LdrEntry);
            }
        }
    }
    RtlLeaveCriticalSection(&AVrfpVerifierLock);
}

VOID
NTAPI
AVrfDllUnloadNotification(IN PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PLIST_ENTRY Entry;

    if (!(NtCurrentPeb()->NtGlobalFlag & FLG_APPLICATION_VERIFIER) || !AVrfpInitialized)
        return;

    RtlEnterCriticalSection(&AVrfpVerifierLock);
    if (!AVrfpIsVerifierProviderDll(LdrEntry->DllBase))
    {
        for (Entry = AVrfpVerifierProvidersList.Flink; Entry != &AVrfpVerifierProvidersList; Entry = Entry->Flink)
        {
            PVERIFIER_PROVIDER Provider;
            RTL_VERIFIER_DLL_UNLOAD_CALLBACK ProviderDllUnloadCallback;

            Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);

            ProviderDllUnloadCallback = Provider->ProviderDllUnloadCallback;
            if (ProviderDllUnloadCallback)
            {
                ProviderDllUnloadCallback(LdrEntry->BaseDllName.Buffer,
                                          LdrEntry->DllBase,
                                          LdrEntry->SizeOfImage,
                                          LdrEntry);
            }
        }
    }
    RtlLeaveCriticalSection(&AVrfpVerifierLock);
}

VOID
NTAPI
AVrfInternalHeapFreeNotification(PVOID AllocationBase, SIZE_T AllocationSize)
{
    PLIST_ENTRY Entry;

    if (!(NtCurrentPeb()->NtGlobalFlag & FLG_APPLICATION_VERIFIER) || !AVrfpInitialized)
        return;

    RtlEnterCriticalSection(&AVrfpVerifierLock);
    for (Entry = AVrfpVerifierProvidersList.Flink; Entry != &AVrfpVerifierProvidersList; Entry = Entry->Flink)
    {
        PVERIFIER_PROVIDER Provider;
        RTL_VERIFIER_NTDLLHEAPFREE_CALLBACK ProviderHeapFreeCallback;

        Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);

        ProviderHeapFreeCallback = Provider->ProviderNtdllHeapFreeCallback;
        if (ProviderHeapFreeCallback)
        {
            ProviderHeapFreeCallback(AllocationBase, AllocationSize);
        }
    }
    RtlLeaveCriticalSection(&AVrfpVerifierLock);
}

VOID
NTAPI
AVrfPageHeapDllNotification(IN PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    /* Check if page heap dll notification is turned on */
    if (!RtlpVerifierPageHeapFlags || !(*RtlpVerifierPageHeapFlags & DPH_FLAG_DLL_NOTIFY))
        return;

    /* We don't support this flag currently */
    UNIMPLEMENTED;
}


VOID
NTAPI
AVrfpResnapInitialModules(VOID)
{
    PLIST_ENTRY ListHead, ListEntry;

    ListHead = &NtCurrentPeb()->Ldr->InLoadOrderModuleList;
    for (ListEntry = ListHead->Flink; ListHead != ListEntry; ListEntry = ListEntry->Flink)
    {
        PLDR_DATA_TABLE_ENTRY LdrEntry;

        LdrEntry = CONTAINING_RECORD(ListEntry, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);

        if (AVrfpIsVerifierProviderDll(LdrEntry->DllBase))
        {
            if (AVrfpDebug & RTL_VRF_DBG_SHOWSNAPS)
                DbgPrint("AVRF: skipped resnapping provider %wZ ...\n", &LdrEntry->BaseDllName);
        }
        else
        {
            if (AVrfpDebug & RTL_VRF_DBG_SHOWSNAPS)
                DbgPrint("AVRF: resnapping %wZ ...\n", &LdrEntry->BaseDllName);

            AvrfpResolveThunks(LdrEntry);
        }
    }
}

PVOID
NTAPI
AvrfpFindDuplicateThunk(PLIST_ENTRY EndEntry, PWCHAR DllName, PCHAR ThunkName)
{
    PLIST_ENTRY Entry;

    for (Entry = AVrfpVerifierProvidersList.Flink; Entry != EndEntry; Entry = Entry->Flink)
    {
        PVERIFIER_PROVIDER Provider;
        PRTL_VERIFIER_DLL_DESCRIPTOR DllDescriptor;

        Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);

        if (AVrfpDebug & RTL_VRF_DBG_SHOWCHAINING_DEBUG)
            DbgPrint("AVRF: chain: searching in %wZ\n", &Provider->DllName);

        for (DllDescriptor = Provider->ProviderDlls; DllDescriptor && DllDescriptor->DllName; ++DllDescriptor)
        {
            PRTL_VERIFIER_THUNK_DESCRIPTOR ThunkDescriptor;

            if (AVrfpDebug & RTL_VRF_DBG_SHOWCHAINING_DEBUG)
                DbgPrint("AVRF: chain: dll: %ws\n", DllDescriptor->DllName);

            if (_wcsicmp(DllDescriptor->DllName, DllName))
                continue;

            for (ThunkDescriptor = DllDescriptor->DllThunks; ThunkDescriptor && ThunkDescriptor->ThunkName; ++ThunkDescriptor)
            {
                if (AVrfpDebug & RTL_VRF_DBG_SHOWCHAINING_DEBUG)
                    DbgPrint("AVRF: chain: thunk: %s == %s ?\n", ThunkDescriptor->ThunkName, ThunkName);

                if (!_stricmp(ThunkDescriptor->ThunkName, ThunkName))
                {
                    if (AVrfpDebug & RTL_VRF_DBG_SHOWCHAINING_DEBUG)
                        DbgPrint("AVRF: Found duplicate for (%ws: %s) in %wZ\n",
                                    DllDescriptor->DllName, ThunkDescriptor->ThunkName, &Provider->DllName);

                    return ThunkDescriptor->ThunkNewAddress;
                }
            }
        }
    }
    return NULL;
}


VOID
NTAPI
AVrfpChainDuplicateThunks(VOID)
{
    PLIST_ENTRY Entry;
    PVERIFIER_PROVIDER Provider;

    for (Entry = AVrfpVerifierProvidersList.Flink; Entry != &AVrfpVerifierProvidersList; Entry = Entry->Flink)
    {
        PRTL_VERIFIER_DLL_DESCRIPTOR DllDescriptor;
        PRTL_VERIFIER_THUNK_DESCRIPTOR ThunkDescriptor;

        Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);

        for (DllDescriptor = Provider->ProviderDlls; DllDescriptor && DllDescriptor->DllName; ++DllDescriptor)
        {
            for (ThunkDescriptor = DllDescriptor->DllThunks; ThunkDescriptor && ThunkDescriptor->ThunkName; ++ThunkDescriptor)
            {
                PVOID Ptr;

                if (AVrfpDebug & RTL_VRF_DBG_SHOWCHAINING_DEBUG)
                    DbgPrint("AVRF: Checking %wZ for duplicate (%ws: %s)\n",
                             &Provider->DllName, DllDescriptor->DllName, ThunkDescriptor->ThunkName);

                Ptr = AvrfpFindDuplicateThunk(Entry, DllDescriptor->DllName, ThunkDescriptor->ThunkName);
                if (Ptr)
                {
                    if (AVrfpDebug & RTL_VRF_DBG_SHOWCHAINING)
                        DbgPrint("AVRF: Chaining (%ws: %s) to %wZ\n", DllDescriptor->DllName, ThunkDescriptor->ThunkName, &Provider->DllName);

                    ThunkDescriptor->ThunkOldAddress = Ptr;
                }
            }
        }
    }
}

static
PVOID
NTAPI
AVrfpGetStackTraceAddress(ULONG Arg0)
{
    UNIMPLEMENTED;
    DbgBreakPoint();
    return NULL;
}

static
HANDLE
NTAPI
AVrfpDebugPageHeapCreate(ULONG Flags,
                         PVOID Addr,
                         SIZE_T TotalSize,
                         SIZE_T CommitSize,
                         PVOID Lock,
                         PRTL_HEAP_PARAMETERS Parameters)
{
    HANDLE hHeap;
    hHeap = RtlpVerifierHeapTable.CreateHeap(Flags, Addr, TotalSize, CommitSize, Lock, Parameters);
    DbgPrint("AVRF: DebugPageHeapCreate(Flags=%x, Addr=%p, TotalSize=%u, CommitSize=%u, Lock=%p, Parameters=%p) = %p\n",
             Flags, Addr, TotalSize, CommitSize, Lock, Parameters, hHeap);
    return hHeap;
}

static
PVOID
AVrfpDebugPageHeapDestroy(HANDLE HeapPtr)
{
    DbgPrint("AVRF: DebugPageHeapDestroy(HeapPtr=%p)\n", HeapPtr);
    return RtlpVerifierHeapTable.DestroyHeap(HeapPtr);
}

NTSTATUS
NTAPI
AVrfpLoadAndInitializeProvider(PVERIFIER_PROVIDER Provider)
{
    WCHAR StringBuffer[MAX_PATH + 11];
    UNICODE_STRING DllPath;
    PRTL_VERIFIER_PROVIDER_DESCRIPTOR Descriptor = NULL;
    PIMAGE_NT_HEADERS ImageNtHeader;
    NTSTATUS Status;
    ULONG Index;

    /* VerifierDlls accepts simple system-directory provider names only. */
    for (Index = 0; Index < Provider->DllName.Length / sizeof(WCHAR); Index++)
    {
        WCHAR Ch = Provider->DllName.Buffer[Index];

        if (Ch == L'\\' || Ch == L'/' || Ch == L':')
        {
            DbgPrint("AVRF: provider %wZ is not a simple file name\n", &Provider->DllName);
            return STATUS_DLL_INIT_FAILED;
        }
    }

    RtlInitEmptyUnicodeString(&DllPath, StringBuffer, sizeof(StringBuffer));
    RtlAppendUnicodeToString(&DllPath, SharedUserData->NtSystemRoot);
    RtlAppendUnicodeToString(&DllPath, L"\\System32\\");

    if (AVrfpDebug & RTL_VRF_DBG_SHOWSNAPS)
        DbgPrint("AVRF: verifier dll `%wZ'\n", &Provider->DllName);

    /* Provider process attach is deferred until every provider finishes reason 4. */
    Status = LdrpLoadDll(FALSE,
                         DllPath.Buffer,
                         NULL,
                         &Provider->DllName,
                         &Provider->BaseAddress,
                         FALSE,
                         LoadReasonDynamicLoad,
                         NULL);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("AVRF: %wZ: failed to load provider `%wZ' (status %08X) from %wZ\n",
                 &LdrpImageEntry->BaseDllName,
                 &Provider->DllName,
                 Status,
                 &DllPath);
        return STATUS_DLL_INIT_FAILED;
    }

    /* Prevent someone funny from specifying his own application as provider */
    ImageNtHeader = RtlImageNtHeader(Provider->BaseAddress);
    if (!ImageNtHeader ||
        !(ImageNtHeader->FileHeader.Characteristics & IMAGE_FILE_DLL))
    {
        DbgPrint("AVRF: provider %wZ is not a DLL image\n", &Provider->DllName);
        return STATUS_DLL_INIT_FAILED;
    }

    Provider->EntryPoint = LdrpFetchAddressOfEntryPoint(Provider->BaseAddress);
    if (!Provider->EntryPoint)
    {
        DbgPrint("AVRF: cannot find an entry point for provider %wZ\n", &Provider->DllName);
        return STATUS_DLL_INIT_FAILED;
    }

    if (!LdrpCheckForLoadedDllHandle(Provider->BaseAddress, &Provider->LdrEntry))
    {
        DbgPrint("AVRF: cannot find the loader entry for provider %wZ\n", &Provider->DllName);
        return STATUS_DLL_INIT_FAILED;
    }

    _SEH2_TRY
    {
        if (LdrpCallInitRoutine(Provider->EntryPoint,
                                Provider->BaseAddress,
                                DLL_PROCESS_VERIFIER,
                                &Descriptor))
        {
            if (Descriptor && Descriptor->Length == sizeof(RTL_VERIFIER_PROVIDER_DESCRIPTOR))
            {
                /* Copy the data */
                Provider->ProviderDlls = Descriptor->ProviderDlls;
                Provider->ProviderDllLoadCallback = Descriptor->ProviderDllLoadCallback;
                Provider->ProviderDllUnloadCallback = Descriptor->ProviderDllUnloadCallback;
                Provider->ProviderNtdllHeapFreeCallback = Descriptor->ProviderNtdllHeapFreeCallback;

                /* Update some info for the provider */
                Descriptor->VerifierImage = LdrpImageEntry->BaseDllName.Buffer;
                Descriptor->VerifierFlags = AVrfpVerifierFlags;
                Descriptor->VerifierDebug = AVrfpDebug;

                Descriptor->RtlpGetStackTraceAddress = AVrfpGetStackTraceAddress;
                Descriptor->RtlpDebugPageHeapCreate = AVrfpDebugPageHeapCreate;
                Descriptor->RtlpDebugPageHeapDestroy = AVrfpDebugPageHeapDestroy;
                Status = STATUS_SUCCESS;
            }
            else
            {
                DbgPrint("AVRF: provider %wZ passed an invalid descriptor @ %p\n", &Provider->DllName, Descriptor);
                Status = STATUS_DLL_INIT_FAILED;
            }
        }
        else
        {
            DbgPrint("AVRF: provider %wZ did not initialize correctly\n", &Provider->DllName);
            Status = STATUS_DLL_INIT_FAILED;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = LdrpArchVerifierExceptionStatus(_SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        return Status;


    if (AVrfpDebug & RTL_VRF_DBG_LISTPROVIDERS)
        DbgPrint("AVRF: initialized provider %wZ (descriptor @ %p)\n", &Provider->DllName, Descriptor);

    return Status;
}

typedef struct _AVRF_DEPENDENCY_VISIT
{
    struct _AVRF_DEPENDENCY_VISIT *Next;
    PLDR_DDAG_NODE Node;
} AVRF_DEPENDENCY_VISIT, *PAVRF_DEPENDENCY_VISIT;

static
BOOLEAN
AVrfpDependencyNodeVisited(PAVRF_DEPENDENCY_VISIT VisitList, PLDR_DDAG_NODE Node)
{
    while (VisitList)
    {
        if (VisitList->Node == Node)
            return TRUE;
        VisitList = VisitList->Next;
    }

    return FALSE;
}

static
NTSTATUS
AVrfpInvokeDependencyAttach(PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    NTSTATUS Status;

    if (LdrEntry == LdrpNtDllDataTableEntry ||
        !(LdrEntry->Flags & LDRP_IMAGE_DLL) ||
        AVrfpIsVerifierProviderDll(LdrEntry->DllBase))
    {
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        Status = LdrpInvokeProcessAttach(LdrEntry);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = LdrpArchVerifierExceptionStatus(_SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return Status;
}

static
NTSTATUS
AVrfpInitializeDependencyNode(PLDR_DDAG_NODE Node,
                              PLDR_DDAG_NODE ProviderNode,
                              PAVRF_DEPENDENCY_VISIT *VisitList)
{
    PAVRF_DEPENDENCY_VISIT Visit;
    PSINGLE_LIST_ENTRY Tail, Link;
    PLIST_ENTRY ModuleLink;
    NTSTATUS Status;

    if (Node == ProviderNode || Node->State == LdrModulesReadyToRun)
        return STATUS_SUCCESS;

    if (AVrfpDependencyNodeVisited(*VisitList, Node))
        return STATUS_SUCCESS;

    Visit = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Visit));
    if (!Visit)
        return STATUS_NO_MEMORY;

    Visit->Node = Node;
    Visit->Next = *VisitList;
    *VisitList = Visit;

    Tail = Node->Dependencies.Tail;
    if (Tail)
    {
        Link = Tail;
        do
        {
            PLDR_DEPENDENCY_RECORD Edge;

            Link = Link->Next;
            Edge = CONTAINING_RECORD(Link, LDR_DEPENDENCY_RECORD, DependencyLink);
            Status = AVrfpInitializeDependencyNode(Edge->DependencyNode,
                                                   ProviderNode,
                                                   VisitList);
            if (!NT_SUCCESS(Status))
                return Status;
        } while (Link != Tail);
    }

    for (ModuleLink = Node->Modules.Flink;
         ModuleLink != &Node->Modules;
         ModuleLink = ModuleLink->Flink)
    {
        PLDR_DATA_TABLE_ENTRY LdrEntry;

        LdrEntry = CONTAINING_RECORD(ModuleLink, LDR_DATA_TABLE_ENTRY, NodeModuleLink);
        Status = AVrfpInvokeDependencyAttach(LdrEntry);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
AVrfpInitializeProviderDependencies(PVERIFIER_PROVIDER Provider)
{
    PAVRF_DEPENDENCY_VISIT VisitList = NULL;
    PAVRF_DEPENDENCY_VISIT Visit;
    PSINGLE_LIST_ENTRY Tail, Link;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Provider->LdrEntry || !Provider->LdrEntry->DdagNode)
        return STATUS_DLL_INIT_FAILED;

    Tail = Provider->LdrEntry->DdagNode->Dependencies.Tail;
    if (Tail)
    {
        Link = Tail;
        do
        {
            PLDR_DEPENDENCY_RECORD Edge;

            Link = Link->Next;
            Edge = CONTAINING_RECORD(Link, LDR_DEPENDENCY_RECORD, DependencyLink);
            Status = AVrfpInitializeDependencyNode(Edge->DependencyNode,
                                                   Provider->LdrEntry->DdagNode,
                                                   &VisitList);
            if (!NT_SUCCESS(Status))
                break;
        } while (Link != Tail);
    }

    if (NT_SUCCESS(Status))
    {
        PLIST_ENTRY ModuleLink;

        for (ModuleLink = Provider->LdrEntry->DdagNode->Modules.Flink;
             ModuleLink != &Provider->LdrEntry->DdagNode->Modules;
             ModuleLink = ModuleLink->Flink)
        {
            PLDR_DATA_TABLE_ENTRY LdrEntry;

            LdrEntry = CONTAINING_RECORD(ModuleLink, LDR_DATA_TABLE_ENTRY, NodeModuleLink);
            Status = AVrfpInvokeDependencyAttach(LdrEntry);
            if (!NT_SUCCESS(Status))
                break;
        }
    }

    while (VisitList)
    {
        Visit = VisitList;
        VisitList = VisitList->Next;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Visit);
    }

    return Status;
}

static
NTSTATUS
AVrfpAttachProvider(PVERIFIER_PROVIDER Provider)
{
    NTSTATUS Status;

    Status = AVrfpInitializeProviderDependencies(Provider);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("AVRF: dependencies of provider %wZ did not initialize correctly\n", &Provider->DllName);
        return Status;
    }

    _SEH2_TRY
    {
        Status = LdrpInvokeProcessAttach(Provider->LdrEntry);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = LdrpArchVerifierExceptionStatus(_SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        DbgPrint("AVRF: provider %wZ did not initialize correctly\n", &Provider->DllName);

    return Status;
}


/*
 * Insert a loader entry for the mini-loaded engine. The engine is mapped
 * outside the loader, but applications expect to find it through
 * GetModuleHandle and module enumeration once application verification is
 * active. The entry is pinned so the engine is never unloaded.
 */
static
NTSTATUS
AVrfpRegisterEngineModule(VOID)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PIMAGE_NT_HEADERS NtHeaders;
    UNICODE_STRING FullName, SystemRoot;
    PCWSTR SystemDirectoryTail;
    ULONG SystemDirectoryTailBytes, FullNameBytes;
    PWCHAR NameBuffer;

    if (!AVrfpEngineLoaded)
        return STATUS_DLL_NOT_FOUND;

    if (AVrfpEngineModuleRegistered)
        return STATUS_SUCCESS;

    RtlInitUnicodeString(&SystemRoot, SharedUserData->NtSystemRoot);
    if (sizeof(PVOID) == sizeof(ULONG) && NtCurrentTeb()->WowTebOffset)
    {
        SystemDirectoryTail = AVrfpEngineSysWow64Tail;
        SystemDirectoryTailBytes = sizeof(AVrfpEngineSysWow64Tail) - sizeof(WCHAR);
    }
    else
    {
        SystemDirectoryTail = AVrfpEngineSystem32Tail;
        SystemDirectoryTailBytes = sizeof(AVrfpEngineSystem32Tail) - sizeof(WCHAR);
    }
    FullNameBytes = SystemRoot.Length + SystemDirectoryTailBytes + sizeof(WCHAR);
    ASSERT(SystemRoot.Length != 0);
    ASSERT(FullNameBytes <= UNICODE_STRING_MAX_CHARS * sizeof(WCHAR));

    /* Copy the full name into the loader heap */
    NameBuffer = RtlAllocateHeap(LdrpHeap,
                                 HEAP_ZERO_MEMORY,
                                 FullNameBytes);
    if (!NameBuffer)
        return STATUS_NO_MEMORY;

    LdrEntry = LdrpAllocateDataTableEntry(AVrfpEngineBase);
    if (!LdrEntry)
    {
        RtlFreeHeap(LdrpHeap, 0, NameBuffer);
        return STATUS_NO_MEMORY;
    }

    RtlCopyMemory(NameBuffer, SystemRoot.Buffer, SystemRoot.Length);
    RtlCopyMemory((PBYTE)NameBuffer + SystemRoot.Length,
                  SystemDirectoryTail,
                  SystemDirectoryTailBytes);
    FullName.Buffer = NameBuffer;
    FullName.Length = (USHORT)(FullNameBytes - sizeof(WCHAR));
    FullName.MaximumLength = (USHORT)FullNameBytes;

    LdrEntry->FullDllName = FullName;
    LdrEntry->BaseDllName.Buffer = NameBuffer + (FullNameBytes / sizeof(WCHAR)) -
                                   (sizeof(L"verifier.dll") / sizeof(WCHAR));
    LdrEntry->BaseDllName.Length = sizeof(L"verifier.dll") - sizeof(WCHAR);
    LdrEntry->BaseDllName.MaximumLength = sizeof(L"verifier.dll");

    NtHeaders = RtlImageNtHeader(AVrfpEngineBase);
    LdrEntry->EntryPoint = NtHeaders ?
        (PVOID)((PBYTE)AVrfpEngineBase + NtHeaders->OptionalHeader.AddressOfEntryPoint) : NULL;
    LdrEntry->ObsoleteLoadCount = MAXUSHORT;
    LdrEntry->LoadReason = LoadReasonDynamicLoad;

    LdrpMarkInitializationScheduled(LdrEntry);

    LdrpInsertMemoryTableEntry(LdrEntry);
    AVrfpEngineModuleRegistered = TRUE;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
AVrfInitializeVerifier(BOOLEAN InitializeProviders)
{
    NTSTATUS Status;
    PVERIFIER_PROVIDER Provider;
    PLIST_ENTRY Entry;
    WCHAR* Ptr, *Next;

    Status = RtlInitializeCriticalSection(&AVrfpVerifierLock);
    InitializeListHead(&AVrfpVerifierProvidersList);

    if (!NT_SUCCESS(Status))
        return Status;

    DbgPrint("AVRF: %wZ: pid 0x%X: flags 0x%X: application verifier enabled\n",
             &LdrpImageEntry->BaseDllName, NtCurrentTeb()->ClientId.UniqueProcess, AVrfpVerifierFlags);

    /* Make the engine visible to module enumeration */
    AVrfpRegisterEngineModule();

    if (!AVrfpEngineLoaded)
    {
        DbgPrint("AVRF: the verifier engine is not loaded, application verifier unavailable\n");
        return STATUS_DLL_NOT_FOUND;
    }

    if (!InitializeProviders)
        return STATUS_SUCCESS;


    if (NtCurrentPeb()->NtGlobalFlag & FLG_APPLICATION_VERIFIER)
        NtCurrentPeb()->NtGlobalFlag |= FLG_HEAP_PAGE_ALLOCS;

    /* The first provider is the verifier engine itself. It was mini-loaded
       before the process heap existed and is not part of the loader lists,
       so it is registered from the objects it published through the helper
       table instead of being loaded and initialized as a normal provider. */
    if (!AVrfpEngineProviderDescriptor)
    {
        DbgPrint("AVRF: the verifier engine did not publish a provider descriptor\n");
        return STATUS_DLL_NOT_FOUND;
    }

    Provider = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(VERIFIER_PROVIDER));
    if (!Provider)
        return STATUS_NO_MEMORY;

    RtlInitUnicodeString(&Provider->DllName, L"verifier.dll");
    Provider->BaseAddress = AVrfpEngineBase;
    Provider->ProviderDlls = AVrfpEngineProviderDescriptor->ProviderDlls;
    Provider->ProviderDllLoadCallback = AVrfpEngineProviderDescriptor->ProviderDllLoadCallback;
    Provider->ProviderDllUnloadCallback = AVrfpEngineProviderDescriptor->ProviderDllUnloadCallback;
    Provider->ProviderNtdllHeapFreeCallback = AVrfpEngineProviderDescriptor->ProviderNtdllHeapFreeCallback;
    AVrfpEngineProviderDescriptor->VerifierImage = LdrpImageEntry->BaseDllName.Buffer;
    AVrfpEngineProviderDescriptor->VerifierFlags = AVrfpVerifierFlags;
    AVrfpEngineProviderDescriptor->VerifierDebug = AVrfpDebug;
    AVrfpEngineProviderDescriptor->RtlpDebugPageHeapCreate = AVrfpDebugPageHeapCreate;
    AVrfpEngineProviderDescriptor->RtlpDebugPageHeapDestroy = AVrfpDebugPageHeapDestroy;
    InsertTailList(&AVrfpVerifierProvidersList, &Provider->ListEntry);

    Next = AVrfpVerifierDllsString;

    do
    {
        while (*Next == L' ' || *Next == L'\t')
            Next++;

        Ptr = Next;

        while (*Next != ' ' && *Next != '\t' && *Next)
            Next++;

        if (*Next)
            *(Next++) = '\0';
        else
            Next = NULL;

        if (*Ptr)
        {
            Provider = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(VERIFIER_PROVIDER));
            if (!Provider)
                return STATUS_NO_MEMORY;
            RtlInitUnicodeString(&Provider->DllName, Ptr);
            InsertTailList(&AVrfpVerifierProvidersList, &Provider->ListEntry);
        }
    } while (Next);

    Status = STATUS_SUCCESS;
    Entry = AVrfpVerifierProvidersList.Flink;
    while (Entry != &AVrfpVerifierProvidersList)
    {
        Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);
        Entry = Entry->Flink;

        /* The engine is already initialized through the helper table */
        if (Provider->BaseAddress == AVrfpEngineBase)
            continue;

        Status = AVrfpLoadAndInitializeProvider(Provider);
        if (!NT_SUCCESS(Status))
        {
            RemoveEntryList(&Provider->ListEntry);
            RtlFreeHeap(RtlGetProcessHeap(), 0, Provider);
            break;
        }
    }

    if (NT_SUCCESS(Status))
    {
        AVrfpInitialized = TRUE;
        AVrfpChainDuplicateThunks();
        AVrfpResnapInitialModules();

        Entry = AVrfpVerifierProvidersList.Flink;
        while (Entry != &AVrfpVerifierProvidersList)
        {
            Provider = CONTAINING_RECORD(Entry, VERIFIER_PROVIDER, ListEntry);
            Entry = Entry->Flink;

            if (Provider->BaseAddress == AVrfpEngineBase)
                continue;

            Status = AVrfpAttachProvider(Provider);
            if (!NT_SUCCESS(Status))
                break;
        }
    }

    if (!NT_SUCCESS(Status))
    {
        DbgPrint("AVRF: %wZ: pid 0x%X: application verifier will be disabled due to an initialization error.\n",
                 &LdrpImageEntry->BaseDllName, NtCurrentTeb()->ClientId.UniqueProcess);
        NtCurrentPeb()->NtGlobalFlag &= ~FLG_APPLICATION_VERIFIER;
    }

    return Status;
}

