/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     See COPYING in the top level directory
 * PURPOSE:     Loading and freeing libraries
 * COPYRIGHT:   Aleksey Bragin <aleksey@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loader.h"

#define NDEBUG
#include <debug.h>

#define BASEP_LOAD_AS_RESOURCE (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)
#define BASEP_LOAD_SEARCH_FLAGS (LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_APPLICATION_DIR | \
                                 LOAD_LIBRARY_SEARCH_USER_DIRS | LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)
#define BASEP_LOAD_VALID_FLAGS 0x0000FFFF

#define BASEP_LOAD_PACKAGED_LIBRARY 0x00000004

#define BASEP_MODULE_EXCLUSIVE_FLAGS (GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT)

static BOOL
BasepModuleResult(
    _In_ NTSTATUS Status)
{
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

/* The name functions follow the code page SetFileApisToOEM chose */
static NTSTATUS
BasepModuleNameToUnicode(
    _In_ PCSTR Name,
    _Out_ PUNICODE_STRING Wide)
{
    ANSI_STRING String;
    NTSTATUS Status;

    Status = RtlInitAnsiStringEx(&String, Name);
    if (!NT_SUCCESS(Status))
        return Status;
    if (AreFileApisANSI())
        return RtlAnsiStringToUnicodeString(Wide, &String, TRUE);
    return RtlOemStringToUnicodeString(Wide, &String, TRUE);
}

typedef struct _BASEP_EXCLUSIVE_DATAFILE
{
    LIST_ENTRY Entry;
    HMODULE Module;
    HANDLE File;
} BASEP_EXCLUSIVE_DATAFILE, *PBASEP_EXCLUSIVE_DATAFILE;

static LIST_ENTRY BasepExclusiveDatafileList = { &BasepExclusiveDatafileList, &BasepExclusiveDatafileList };

static VOID
BasepCloseExclusiveDatafile(_In_ HMODULE Module)
{
    PLIST_ENTRY Entry;
    PBASEP_EXCLUSIVE_DATAFILE Datafile = NULL;

    RtlAcquirePebLock();
    for (Entry = BasepExclusiveDatafileList.Flink; Entry != &BasepExclusiveDatafileList; Entry = Entry->Flink)
    {
        PBASEP_EXCLUSIVE_DATAFILE Current = CONTAINING_RECORD(Entry, BASEP_EXCLUSIVE_DATAFILE, Entry);

        if (Current->Module == Module)
        {
            RemoveEntryList(&Current->Entry);
            Datafile = Current;
            break;
        }
    }
    RtlReleasePebLock();

    if (Datafile)
    {
        NtClose(Datafile->File);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Datafile);
    }
}

/* Maps a file for its resources only; the low bits of the handle tell how it was mapped */
static NTSTATUS
BasepMapDatafile(
    _In_ PCWSTR FileName,
    _In_ ULONG Flags,
    _Out_ HMODULE *Module)
{
    BOOLEAN ImageMapping = (Flags & LOAD_LIBRARY_AS_IMAGE_RESOURCE) != 0;
    BOOLEAN Exclusive = !ImageMapping && (Flags & LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    PBASEP_EXCLUSIVE_DATAFILE Datafile = NULL;
    PVOID Base = NULL, Previous;
    HANDLE File, Section;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    *Module = NULL;
    File = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NtCurrentTeb()->LastStatusValue;

    Section = CreateFileMappingW(File, NULL, ImageMapping ? PAGE_READONLY | SEC_IMAGE_NO_EXECUTE : PAGE_READONLY, 0, 0, NULL);
    if (Section)
    {
        /* A debugger reads the name of the file from here while the view is mapped */
        Previous = NtCurrentTeb()->NtTib.ArbitraryUserPointer;
        NtCurrentTeb()->NtTib.ArbitraryUserPointer = (PVOID)FileName;
        Status = NtMapViewOfSection(Section, NtCurrentProcess(), &Base, 0, 0, NULL, &ViewSize, ViewShare, 0, PAGE_READONLY);
        NtCurrentTeb()->NtTib.ArbitraryUserPointer = Previous;
        NtClose(Section);
    }
    else
    {
        Status = NtCurrentTeb()->LastStatusValue;
    }

    if (NT_SUCCESS(Status) && !RtlImageNtHeader(Base))
        Status = STATUS_INVALID_IMAGE_FORMAT;
    if (NT_SUCCESS(Status) && Exclusive)
    {
        Datafile = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Datafile));
        if (!Datafile)
            Status = STATUS_NO_MEMORY;
    }
    if (!NT_SUCCESS(Status))
    {
        if (Base)
            NtUnmapViewOfSection(NtCurrentProcess(), Base);
        NtClose(File);
        return Status;
    }

    ASSERT(((ULONG_PTR)Base & 3) == 0);
    *Module = (HMODULE)((ULONG_PTR)Base | (ImageMapping ? 2 : 1));
    if (!Exclusive)
    {
        NtClose(File);
        return STATUS_SUCCESS;
    }

    /* The open file keeps writers out until the module is freed */
    Datafile->Module = *Module;
    Datafile->File = File;
    RtlAcquirePebLock();
    InsertHeadList(&BasepExclusiveDatafileList, &Datafile->Entry);
    RtlReleasePebLock();
    return STATUS_SUCCESS;
}

static NTSTATUS
BasepLoadLibraryAsDatafile(
    _In_ PCWSTR Path,
    _In_ PCWSTR Name,
    _In_ ULONG Flags,
    _Out_ HMODULE *Module)
{
    PWSTR FileName;
    DWORD Length, Copied;
    NTSTATUS Status;

    *Module = NULL;
    Length = SearchPathW(Path, Name, L".DLL", 0, NULL, NULL);
    if (!Length)
        return NtCurrentTeb()->LastStatusValue;
    FileName = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!FileName)
        return STATUS_NO_MEMORY;

    Copied = SearchPathW(Path, Name, L".DLL", Length, FileName, NULL);
    if (Copied && Copied < Length)
        Status = BasepMapDatafile(FileName, Flags, Module);
    else
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    RtlFreeHeap(RtlGetProcessHeap(), 0, FileName);
    return Status;
}

static BOOLEAN
BasepIsMissingPrivateDll(_In_ PCWSTR Name,
                         _In_ NTSTATUS Status)
{
    static const PCWSTR SystemDirectories[] = { L"\\System32\\", L"\\SysWOW64\\" };
    UNICODE_STRING FileName, Prefix;
    WCHAR Buffer[MAX_PATH];
    RTL_PATH_TYPE PathType;
    ULONG Index;

    if (Status != STATUS_DLL_NOT_FOUND)
        return FALSE;

    PathType = RtlDetermineDosPathNameType_U(Name);
    if (PathType != RtlPathTypeDriveAbsolute && PathType != RtlPathTypeUncAbsolute)
        return FALSE;

    if (RtlDoesFileExists_U(Name))
        return FALSE;

    RtlInitUnicodeString(&FileName, Name);
    RtlInitEmptyUnicodeString(&Prefix, Buffer, sizeof(Buffer));
    if (NT_SUCCESS(RtlAppendUnicodeToString(&Prefix, SharedUserData->NtSystemRoot)) &&
        NT_SUCCESS(RtlAppendUnicodeToString(&Prefix, L"\\System32\\DriverStore\\")) &&
        RtlPrefixUnicodeString(&Prefix, &FileName, TRUE))
    {
        return TRUE;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(SystemDirectories); Index++)
    {
        RtlInitEmptyUnicodeString(&Prefix, Buffer, sizeof(Buffer));
        if (!NT_SUCCESS(RtlAppendUnicodeToString(&Prefix, SharedUserData->NtSystemRoot)) ||
            !NT_SUCCESS(RtlAppendUnicodeToString(&Prefix, SystemDirectories[Index])) ||
            RtlPrefixUnicodeString(&Prefix, &FileName, TRUE))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static BOOLEAN
BasepIsKnownDll(_In_ PUNICODE_STRING DllName)
{
    UNICODE_STRING SectionName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    WCHAR Buffer[MAX_PATH + 32];
    HANDLE Section;
    NTSTATUS Status;
    USHORT Index;
    BOOLEAN GotExtension = FALSE;

    ASSERT(DllName->Length >= sizeof(WCHAR));

    for (Index = 0; Index < DllName->Length / sizeof(WCHAR); Index++)
    {
        ASSERT(DllName->Buffer[Index] != L'\\' && DllName->Buffer[Index] != L'/');
        if (DllName->Buffer[Index] == L'.')
            GotExtension = TRUE;
    }

    RtlInitEmptyUnicodeString(&SectionName, Buffer, sizeof(Buffer));
    Status = RtlAppendUnicodeToString(&SectionName, NtCurrentTeb()->WowTebOffset ? L"\\KnownDlls32\\" : L"\\KnownDlls\\");
    if (NT_SUCCESS(Status))
        Status = RtlAppendUnicodeStringToString(&SectionName, DllName);
    if (NT_SUCCESS(Status) && !GotExtension)
        Status = RtlAppendUnicodeToString(&SectionName, L".dll");
    if (!NT_SUCCESS(Status))
        return FALSE;

    InitializeObjectAttributes(&ObjectAttributes, &SectionName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenSection(&Section, SECTION_QUERY, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return FALSE;

    NtClose(Section);
    return TRUE;
}

static NTSTATUS
BasepLoadDllWithoutSearch(_In_ PULONG DllCharacteristics,
                          _In_ PUNICODE_STRING DllName,
                          _Out_ PVOID *BaseAddress)
{
    NTSTATUS Status;

    *BaseAddress = NULL;

    Status = LdrGetDllHandleEx(0, NULL, NULL, DllName, BaseAddress);
    if (NT_SUCCESS(Status))
    {
        ASSERT(*BaseAddress != NULL);
        return Status;
    }

    if (!BasepIsKnownDll(DllName))
        return STATUS_INVALID_PARAMETER;

    return LdrLoadDll(NULL, DllCharacteristics, DllName, BaseAddress);
}

static VOID
BasepLogFailedLoad(
    _In_ PCWSTR Name,
    _In_ ULONG Flags,
    _In_ NTSTATUS Status)
{
    PVOID Callers[4] = { NULL };
    ULONG Count, i;

    if (BasepIsMissingPrivateDll(Name, Status))
        DPRINT("LoadLibraryExW(%ls, 0x%lx) failing with status %lx\n", Name, Flags, Status);
    else
        DPRINT1("LoadLibraryExW(%ls, 0x%lx) failing with status %lx\n", Name, Flags, Status);

    Count = RtlWalkFrameChain(Callers, RTL_NUMBER_OF(Callers), 0);
    for (i = 0; i < Count; i++)
    {
        PLDR_DATA_TABLE_ENTRY Entry;

        if (NT_SUCCESS(LdrFindEntryForAddress(Callers[i], &Entry)))
            DPRINT("    frame %lu: %p ('%wZ' + 0x%Ix)\n", i, Callers[i], &Entry->BaseDllName, (ULONG_PTR)Callers[i] - (ULONG_PTR)Entry->DllBase);
        else
            DPRINT("    frame %lu: %p\n", i, Callers[i]);
    }
}

static NTSTATUS
BasepLoadLibrary(
    _In_ PUNICODE_STRING Name,
    _In_ ULONG Flags,
    _Out_ HMODULE *Module)
{
    ULONG SearchFlags = Flags & (BASEP_LOAD_SEARCH_FLAGS | LOAD_WITH_ALTERED_SEARCH_PATH);
    ULONG Characteristics = (Flags & DONT_RESOLVE_DLL_REFERENCES) ? IMAGE_FILE_EXECUTABLE_IMAGE : 0;
    BOOLEAN AsResource = (Flags & BASEP_LOAD_AS_RESOURCE) != 0;
    PWSTR Path, Unused;
    NTSTATUS Status;

    *Module = NULL;

    /* With a search flag the altered search path means the directory of the DLL */
    if ((SearchFlags & LOAD_WITH_ALTERED_SEARCH_PATH) && (SearchFlags & BASEP_LOAD_SEARCH_FLAGS))
        SearchFlags = (SearchFlags & ~LOAD_WITH_ALTERED_SEARCH_PATH) | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR;

    Status = LdrGetDllPath(Name->Buffer, SearchFlags, &Path, &Unused);
    if (Status == STATUS_INVALID_PARAMETER)
    {
        /* A bare name still finds a loaded module or a known DLL */
        if (!AsResource && !wcspbrk(Name->Buffer, L"\\/") &&
            RtlDetermineDosPathNameType_U(Name->Buffer) == RtlPathTypeRelative)
        {
            Status = BasepLoadDllWithoutSearch(&Characteristics, Name, (PVOID *)Module);
        }
        return Status;
    }
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Path != NULL);

    if (AsResource)
    {
        _SEH2_TRY
        {
            Status = LdrGetDllHandleEx(0, Path, NULL, Name, (PVOID *)Module);
            if (!NT_SUCCESS(Status))
                Status = BasepLoadLibraryAsDatafile(Path, Name->Buffer, Flags, Module);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    else
    {
        Status = LdrLoadDll(Path, &Characteristics, Name, (PVOID *)Module);
    }
    RtlReleasePath(Path);

    if (!NT_SUCCESS(Status))
        BasepLogFailedLoad(Name->Buffer, Flags, Status);
    return Status;
}

HMODULE
WINAPI
DECLSPEC_HOTPATCH
LoadLibraryExW(LPCWSTR lpLibFileName, HANDLE hFile, DWORD dwFlags)
{
    UNICODE_STRING Name, Trimmed = { 0 };
    HMODULE Module = NULL;
    NTSTATUS Status;
    ULONG Length;

    Status = RtlInitUnicodeStringEx(&Name, lpLibFileName);
    if (NT_SUCCESS(Status))
    {
        for (Length = Name.Length / sizeof(WCHAR); Length && Name.Buffer[Length - 1] == L' '; Length--);
        if (!Length || hFile || (dwFlags & ~BASEP_LOAD_VALID_FLAGS) ||
            (dwFlags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE)) ==
             (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE))
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else if (Length != Name.Length / sizeof(WCHAR))
        {
            Name.Length = (USHORT)(Length * sizeof(WCHAR));
            Status = RtlDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE, &Name, &Trimmed);
            Name = Trimmed;
        }
    }
    /* TODO: search the package graph for LOAD_PACKAGED_LIBRARY; every process counts as unpackaged here */
    if (NT_SUCCESS(Status) && (dwFlags & BASEP_LOAD_PACKAGED_LIBRARY))
    {
        SetLastError(APPMODEL_ERROR_NO_PACKAGE);
        RtlFreeUnicodeString(&Trimmed);
        return NULL;
    }
    if (NT_SUCCESS(Status))
        Status = BasepLoadLibrary(&Name, dwFlags, &Module);
    RtlFreeUnicodeString(&Trimmed);
    return BasepModuleResult(Status) ? Module : NULL;
}

HMODULE
WINAPI
DECLSPEC_HOTPATCH
LoadLibraryExA(LPCSTR lpLibFileName, HANDLE hFile, DWORD dwFlags)
{
    UNICODE_STRING Name;
    HMODULE Module;

    if (!lpLibFileName)
        return LoadLibraryExW(NULL, hFile, dwFlags);
    if (!BasepModuleResult(BasepModuleNameToUnicode(lpLibFileName, &Name)))
        return NULL;
    Module = LoadLibraryExW(Name.Buffer, hFile, dwFlags);
    RtlFreeUnicodeString(&Name);
    return Module;
}

HMODULE
WINAPI
DECLSPEC_HOTPATCH
LoadLibraryW(LPCWSTR lpLibFileName)
{
    return LoadLibraryExW(lpLibFileName, NULL, 0);
}

HMODULE
WINAPI
DECLSPEC_HOTPATCH
LoadLibraryA(LPCSTR lpLibFileName)
{
    return LoadLibraryExA(lpLibFileName, NULL, 0);
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
FreeLibrary(HMODULE hLibModule)
{
    PVOID Base = (PVOID)((ULONG_PTR)hLibModule & ~(ULONG_PTR)3);
    NTSTATUS Status;

    if (!LDR_IS_RESOURCE(hLibModule))
        return BasepModuleResult(LdrUnloadDll(hLibModule));

    if (!RtlImageNtHeader(Base))
        return BasepModuleResult(STATUS_INVALID_IMAGE_FORMAT);
    Status = NtUnmapViewOfSection(NtCurrentProcess(), Base);
    BasepCloseExclusiveDatafile(hLibModule);
    LdrUnloadAlternateResourceModule(hLibModule);
    return BasepModuleResult(Status);
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
DisableThreadLibraryCalls(HMODULE hLibModule)
{
    return BasepModuleResult(LdrDisableThreadCalloutsForDll(hLibModule));
}

FARPROC
WINAPI
DECLSPEC_HOTPATCH
GetProcAddress(HMODULE hModule, LPCSTR lpProcName)
{
    ANSI_STRING Name, *NamePointer = NULL;
    PVOID Address = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!hModule)
        hModule = NtCurrentPeb()->ImageBaseAddress;
    if (!IS_INTRESOURCE(lpProcName))
    {
        Status = RtlInitAnsiStringEx(&Name, lpProcName);
        NamePointer = &Name;
    }
    if (NT_SUCCESS(Status))
        Status = LdrGetProcedureAddress(hModule, NamePointer, NamePointer ? 0 : LOWORD(lpProcName), &Address);
    /* An ordinal without an export gives the address of the module */
    if (NT_SUCCESS(Status) && Address == (PVOID)hModule)
        Status = STATUS_ORDINAL_NOT_FOUND;
    return BasepModuleResult(Status) ? Address : NULL;
}

static
DWORD
BasepGetModuleFileName(
    _In_opt_ HMODULE hModule,
    _Out_writes_(nSize) LPWSTR lpFilename,
    _In_ DWORD nSize)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    if (!hModule)
        hModule = NtCurrentPeb()->ImageBaseAddress;
    if (LDR_IS_RESOURCE(hModule))
    {
        SetLastError(ERROR_MOD_NOT_FOUND);
        return 0;
    }

    Name.Buffer = lpFilename;
    Name.Length = 0;
    Name.MaximumLength = (USHORT)(min(nSize, UNICODE_STRING_MAX_CHARS) * sizeof(WCHAR));
    Status = LdrGetDllFullName(hModule, &Name);
    if (Status == STATUS_BUFFER_TOO_SMALL)
        Name.Length = Name.MaximumLength;
    else if (!NT_SUCCESS(Status))
        Name.Length = 0;

    if (Status != STATUS_SUCCESS && nSize)
        lpFilename[Name.Length ? Name.Length / sizeof(WCHAR) - 1 : 0] = UNICODE_NULL;
    SetLastError(RtlNtStatusToDosError(Status));
    return Name.Length / sizeof(WCHAR);
}

DWORD
WINAPI
DECLSPEC_HOTPATCH
GetModuleFileNameW(HMODULE hModule, LPWSTR lpFilename, DWORD nSize)
{
    return BasepGetModuleFileName(hModule, lpFilename, nSize);
}

DWORD
WINAPI
DECLSPEC_HOTPATCH
GetModuleFileNameA(HMODULE hModule, LPSTR lpFilename, DWORD nSize)
{
    ULONG Size = min(nSize, UNICODE_STRING_MAX_CHARS), Length, Bytes = 0;
    NTSTATUS Status;
    PWSTR Name;

    Name = RtlAllocateHeap(RtlGetProcessHeap(), 0, max(Size, 1) * sizeof(WCHAR));
    if (!Name)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    Length = BasepGetModuleFileName(hModule, Name, Size);
    if (Length)
    {
        /* A truncated name fills the buffer with its NUL in the last place */
        if (AreFileApisANSI())
            Status = RtlUnicodeToMultiByteN(lpFilename, nSize, &Bytes, Name, Length * sizeof(WCHAR));
        else
            Status = RtlUnicodeToOemN(lpFilename, nSize, &Bytes, Name, Length * sizeof(WCHAR));
        if (Status != STATUS_SUCCESS || Bytes >= nSize)
        {
            Bytes = nSize;
            lpFilename[nSize - 1] = ANSI_NULL;
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
        }
        else
        {
            lpFilename[Bytes] = ANSI_NULL;
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Bytes;
}

static NTSTATUS
BasepFindModule(
    _In_ ULONG Flags,
    _In_opt_ PCWSTR Name,
    _In_ PVOID Caller,
    _Out_ HMODULE *Module)
{
    BOOLEAN Pin = (Flags & GET_MODULE_HANDLE_EX_FLAG_PIN) != 0;
    BOOLEAN Unchanged = (Flags & GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT) != 0;
    UNICODE_STRING String;
    NTSTATUS Status;
    PVOID Base = NULL;

    ASSERT(!Pin || !Unchanged);
    *Module = NULL;

    if (Name && !(Flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS))
    {
        Status = RtlInitUnicodeStringEx(&String, BasepResolveModuleAlias(Name, Caller));
        if (NT_SUCCESS(Status))
        {
            Status = LdrGetDllHandleEx((Pin ? LDR_GET_DLL_HANDLE_EX_PIN : 0) | (Unchanged ? LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT : 0),
                                       NULL, NULL, &String, &Base);
        }
        if (NT_SUCCESS(Status))
            *Module = Base;
        return Status;
    }

    if (Name)
        RtlPcToFileHeader((PVOID)Name, &Base);
    else
        Base = NtCurrentPeb()->ImageBaseAddress;
    if (!Base)
        return STATUS_DLL_NOT_FOUND;

    Status = Unchanged ? STATUS_SUCCESS : LdrAddRefDll(Pin ? LDR_ADDREF_DLL_PIN : 0, Base);
    if (NT_SUCCESS(Status))
        *Module = Base;
    return Status;
}

static BOOL
BasepGetModuleHandleEx(
    _In_ ULONG Flags,
    _In_opt_ PCWSTR Name,
    _In_ PVOID Caller,
    _Out_opt_ HMODULE *Module)
{
    if (Module)
        *Module = NULL;
    if (!Module ||
        (Flags & ~(BASEP_MODULE_EXCLUSIVE_FLAGS | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS)) ||
        (Flags & BASEP_MODULE_EXCLUSIVE_FLAGS) == BASEP_MODULE_EXCLUSIVE_FLAGS ||
        ((Flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) && !Name))
    {
        return BasepModuleResult(STATUS_INVALID_PARAMETER);
    }
    return BasepModuleResult(BasepFindModule(Flags, Name, Caller, Module));
}

static BOOL
BasepGetModuleHandleExFromAnsi(
    _In_ ULONG Flags,
    _In_opt_ PCSTR Name,
    _In_ PVOID Caller,
    _Out_opt_ HMODULE *Module)
{
    UNICODE_STRING Wide;
    NTSTATUS Status;
    BOOL Result;

    if (!Module || !Name || (Flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS))
        return BasepGetModuleHandleEx(Flags, (PCWSTR)Name, Caller, Module);

    Status = BasepModuleNameToUnicode(Name, &Wide);
    if (!NT_SUCCESS(Status))
    {
        *Module = NULL;
        return BasepModuleResult(Status);
    }
    Result = BasepGetModuleHandleEx(Flags, Wide.Buffer, Caller, Module);
    RtlFreeUnicodeString(&Wide);
    return Result;
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
GetModuleHandleExW(DWORD dwFlags, LPCWSTR lpModuleName, HMODULE *phModule)
{
    return BasepGetModuleHandleEx(dwFlags, lpModuleName, _ReturnAddress(), phModule);
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
GetModuleHandleExA(DWORD dwFlags, LPCSTR lpModuleName, HMODULE *phModule)
{
    return BasepGetModuleHandleExFromAnsi(dwFlags, lpModuleName, _ReturnAddress(), phModule);
}

HMODULE
WINAPI
DECLSPEC_HOTPATCH
GetModuleHandleW(LPCWSTR lpModuleName)
{
    HMODULE Module;

    BasepGetModuleHandleEx(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, lpModuleName, _ReturnAddress(), &Module);
    return Module;
}

HMODULE
WINAPI
DECLSPEC_HOTPATCH
GetModuleHandleA(LPCSTR lpModuleName)
{
    HMODULE Module;

    BasepGetModuleHandleExFromAnsi(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, lpModuleName, _ReturnAddress(), &Module);
    return Module;
}

/* EOF */
