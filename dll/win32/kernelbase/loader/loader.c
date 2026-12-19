/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     See COPYING in the top level directory
 * PURPOSE:     Loading and freeing libraries
 * COPYRIGHT:   Aleksey Bragin <aleksey@reactos.org>
 */

#define WIN32_NO_STATUS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#define NTOS_MODE_USER
#include <ndk/cmfuncs.h>
#include <ndk/exfuncs.h>
#include <ndk/iofuncs.h>
#include <ndk/kefuncs.h>
#include <ndk/ldrfuncs.h>
#include <ndk/mmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/umfuncs.h>
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

DWORD WINAPI BaseSetLastNTError(IN NTSTATUS Status);

static PLDR_DATA_TABLE_ENTRY BasepExeLdrEntry;

static
VOID
NTAPI
BasepLocateExeLdrEntry(IN PLDR_DATA_TABLE_ENTRY Entry,
                       IN PVOID Context,
                       OUT BOOLEAN *StopEnumeration)
{
    ASSERT(Entry);
    ASSERT(Context);
    ASSERT(StopEnumeration);

    if (!BasepExeLdrEntry && Entry->DllBase == Context)
        BasepExeLdrEntry = Entry;
    *StopEnumeration = BasepExeLdrEntry != NULL;
}

typedef struct _BASEP_EXCLUSIVE_DATAFILE
{
    LIST_ENTRY Entry;
    HMODULE Module;
    HANDLE File;
} BASEP_EXCLUSIVE_DATAFILE, *PBASEP_EXCLUSIVE_DATAFILE;

static LIST_ENTRY BasepExclusiveDatafileList = { &BasepExclusiveDatafileList, &BasepExclusiveDatafileList };

static
VOID
BasepCloseExclusiveDatafile(HMODULE Module)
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

static
NTSTATUS
BasepLoadLibraryAsDatafile(PWSTR Path, LPCWSTR Name, DWORD Flags, HMODULE *hModule)
{
    WCHAR FilenameW[MAX_PATH];
    HANDLE hFile = INVALID_HANDLE_VALUE;
    HANDLE hMapping;
    NTSTATUS Status;
    PVOID lpBaseAddress = NULL;
    SIZE_T ViewSize = 0;
    DWORD Protect = PAGE_READONLY;
    PVOID ArbitraryUserPointer;
    //PUNICODE_STRING OriginalName;
    //UNICODE_STRING dotDLL = RTL_CONSTANT_STRING(L".DLL");

    /* Zero out handle value */
    *hModule = 0;

    DPRINT("BasepLoadLibraryAsDatafile(%S %S %p)\n", Path, Name, hModule);

    /*Status = RtlDosApplyFileIsolationRedirection_Ustr(TRUE,
                                                      Name,
                                                      &dotDLL,
                                                      RedirName,
                                                      RedirName2,
                                                      &OriginalName2,
                                                      NULL,
                                                      NULL,
                                                      NULL);*/

    /* Try to search for it */
    if (!SearchPathW(Path,
                     Name,
                     L".DLL",
                     sizeof(FilenameW) / sizeof(FilenameW[0]),
                     FilenameW,
                     NULL))
    {
        /* Return last status value directly */
        return NtCurrentTeb()->LastStatusValue;
    }

    /* Open this file we found */
    hFile = CreateFileW(FilenameW,
                        GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_DELETE,
                        NULL,
                        OPEN_EXISTING,
                        0,
                        0);

    /* If opening failed - return last status value */
    if (hFile == INVALID_HANDLE_VALUE) return NtCurrentTeb()->LastStatusValue;

    if (Flags & LOAD_LIBRARY_AS_IMAGE_RESOURCE)
        Protect |= SEC_IMAGE_NO_EXECUTE;

    /* Create file mapping */
    hMapping = CreateFileMappingW(hFile, NULL, Protect, 0, 0, NULL);

    if (!(Flags & LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE) || (Flags & LOAD_LIBRARY_AS_IMAGE_RESOURCE))
    {
        CloseHandle(hFile);
        hFile = INVALID_HANDLE_VALUE;
    }

    /* If creating file mapping failed - return last status value */
    if (!hMapping)
    {
        if (hFile != INVALID_HANDLE_VALUE) CloseHandle(hFile);
        return NtCurrentTeb()->LastStatusValue;
    }

    /* Map view of section */
    ArbitraryUserPointer = NtCurrentTeb()->NtTib.ArbitraryUserPointer;
    NtCurrentTeb()->NtTib.ArbitraryUserPointer = FilenameW;
    Status = NtMapViewOfSection(hMapping,
                                NtCurrentProcess(),
                                &lpBaseAddress,
                                0,
                                0,
                                0,
                                &ViewSize,
                                ViewShare,
                                0,
                                PAGE_READONLY);
    NtCurrentTeb()->NtTib.ArbitraryUserPointer = ArbitraryUserPointer;

    /* Close handle to the section */
    CloseHandle(hMapping);

    /* If mapping view of section failed - return last status value */
    if (!NT_SUCCESS(Status))
    {
        if (hFile != INVALID_HANDLE_VALUE) CloseHandle(hFile);
        return Status;
    }

    /* Make sure it's a valid PE file */
    if (!RtlImageNtHeader(lpBaseAddress))
    {
        /* Unmap the view and return failure status */
        UnmapViewOfFile(lpBaseAddress);
        if (hFile != INVALID_HANDLE_VALUE) CloseHandle(hFile);
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    /* Tag the handle according to the resource mapping type. */
    if (Flags & LOAD_LIBRARY_AS_IMAGE_RESOURCE)
        *hModule = (HMODULE)((ULONG_PTR)lpBaseAddress | 2);
    else
        *hModule = (HMODULE)((ULONG_PTR)lpBaseAddress | 1);

    if (hFile != INVALID_HANDLE_VALUE)
    {
        PBASEP_EXCLUSIVE_DATAFILE Datafile = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Datafile));

        if (!Datafile)
        {
            UnmapViewOfFile(lpBaseAddress);
            CloseHandle(hFile);
            *hModule = 0;
            return STATUS_NO_MEMORY;
        }

        Datafile->Module = *hModule;
        Datafile->File = hFile;
        RtlAcquirePebLock();
        InsertHeadList(&BasepExclusiveDatafileList, &Datafile->Entry);
        RtlReleasePebLock();
    }

    /* Load alternate resource module */
    //LdrLoadAlternateResourceModule(*hModule, FilenameW);

    return STATUS_SUCCESS;
}

static
BOOLEAN
BasepIsMissingPrivateDll(IN LPCWSTR lpLibFileName,
                         IN NTSTATUS Status)
{
    static const PCWSTR SystemDirectories[] = { L"\\System32\\", L"\\SysWOW64\\" };
    UNICODE_STRING FileName, Prefix;
    WCHAR Buffer[MAX_PATH];
    RTL_PATH_TYPE PathType;
    ULONG Index;

    if (Status != STATUS_DLL_NOT_FOUND || !lpLibFileName)
        return FALSE;

    PathType = RtlDetermineDosPathNameType_U(lpLibFileName);
    if (PathType != RtlPathTypeDriveAbsolute && PathType != RtlPathTypeUncAbsolute)
        return FALSE;

    if (RtlDoesFileExists_U(lpLibFileName))
        return FALSE;

    RtlInitUnicodeString(&FileName, lpLibFileName);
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

static
BOOLEAN
BasepIsKnownDll(IN PUNICODE_STRING DllName)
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

static
NTSTATUS
BasepLoadDllWithoutSearch(IN PULONG DllCharacteristics,
                          IN PUNICODE_STRING DllName,
                          OUT PVOID *BaseAddress)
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

/*
 * @implemented
 */
HINSTANCE
WINAPI
DECLSPEC_HOTPATCH
LoadLibraryExW(LPCWSTR lpLibFileName,
               HANDLE hFile,
               DWORD dwFlags)
{
    UNICODE_STRING DllName;
    HINSTANCE hInst;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    PWSTR SearchPath;
    ULONG DllCharacteristics = 0;
    PWSTR UnknownPath;
    BOOL FreeString = FALSE;
    ULONG SearchFlags = dwFlags & (LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                                   LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
                                   LOAD_LIBRARY_SEARCH_USER_DIRS |
                                   LOAD_LIBRARY_SEARCH_SYSTEM32 |
                                   LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
                                   LOAD_WITH_ALTERED_SEARCH_PATH);

    /* Windows 11 reads the altered search path as the DLL load directory once a search flag is given */
    if ((SearchFlags & LOAD_WITH_ALTERED_SEARCH_PATH) && (SearchFlags & ~LOAD_WITH_ALTERED_SEARCH_PATH))
        SearchFlags = (SearchFlags & ~LOAD_WITH_ALTERED_SEARCH_PATH) | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR;

    /* Check for any flags LdrLoadDll might be interested in */
    if (dwFlags & DONT_RESOLVE_DLL_REFERENCES)
    {
        /* Tell LDR to treat it as an EXE */
        DllCharacteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    }

    /* Build up a unicode dll name from null-terminated string */
    if (!lpLibFileName || !*lpLibFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    RtlInitUnicodeString(&DllName, (LPWSTR)lpLibFileName);

    /* Lazy-initialize BasepExeLdrEntry */
    if (!BasepExeLdrEntry)
        LdrEnumerateLoadedModules(0, BasepLocateExeLdrEntry, NtCurrentPeb()->ImageBaseAddress);

    /* Check if that module is our exe*/
    if (BasepExeLdrEntry && !(dwFlags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) &&
        DllName.Length == BasepExeLdrEntry->FullDllName.Length)
    {
        /* Lengths match and it's not a datafile, so perform name comparison */
        if (RtlEqualUnicodeString(&DllName, &BasepExeLdrEntry->FullDllName, TRUE))
        {
            /* That's us! */
            return BasepExeLdrEntry->DllBase;
        }
    }

    /* Check for trailing spaces and remove them if necessary */
    if (DllName.Buffer[DllName.Length/sizeof(WCHAR) - 1] == L' ')
    {
        RtlCreateUnicodeString(&DllName, (LPWSTR)lpLibFileName);
        while (DllName.Length > sizeof(WCHAR) &&
            DllName.Buffer[DllName.Length/sizeof(WCHAR) - 1] == L' ')
        {
            DllName.Length -= sizeof(WCHAR);
        }
        DllName.Buffer[DllName.Length/sizeof(WCHAR)] = UNICODE_NULL;
        FreeString = TRUE;
    }

    Status = LdrGetDllPath(DllName.Buffer, SearchFlags, &SearchPath, &UnknownPath);
    if (Status == STATUS_INVALID_PARAMETER)
    {
        /* Windows still returns a loaded module or a KnownDLL for a bare name */
        if (RtlDetermineDosPathNameType_U(DllName.Buffer) == RtlPathTypeRelative &&
            !wcschr(DllName.Buffer, L'\\') && !wcschr(DllName.Buffer, L'/') &&
            !(dwFlags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)))
        {
            Status = BasepLoadDllWithoutSearch(&DllCharacteristics, &DllName, (PVOID*)&hInst);
        }

        if (FreeString) RtlFreeUnicodeString(&DllName);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            return NULL;
        }
        return hInst;
    }
    if (!NT_SUCCESS(Status))
        SearchPath = NULL;
    if (!SearchPath)
    {
        /* Getting DLL path failed, so set last error, free mem and return */
        BaseSetLastNTError(STATUS_NO_MEMORY);
        if (FreeString) RtlFreeUnicodeString(&DllName);
        return NULL;
    }

    if (dwFlags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))
    {
        _SEH2_TRY
        {
            /* If the image is loaded as a datafile, try to get its handle */
            Status = LdrGetDllHandleEx(0, SearchPath, NULL, &DllName, (PVOID*)&hInst);
            if (!NT_SUCCESS(Status))
            {
                /* It's not loaded yet - so load it up */
                Status = BasepLoadLibraryAsDatafile(SearchPath, DllName.Buffer, dwFlags, &hInst);
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        } _SEH2_END;
        goto done;
    }

    /* Call the API Properly */
    Status = LdrLoadDll(SearchPath,
                        &DllCharacteristics,
                        &DllName,
                        (PVOID*)&hInst);


done:
    /* Free SearchPath buffer */
    RtlFreeHeap(RtlGetProcessHeap(), 0, SearchPath);

    /* Free DllName string if it was dynamically allocated */
    if (FreeString) RtlFreeUnicodeString(&DllName);

    /* Set last error in failure case */
    if (!NT_SUCCESS(Status))
    {
        PVOID Callers[4] = { NULL };
        ULONG CallerCount, Frame;

        if (BasepIsMissingPrivateDll(lpLibFileName, Status))
            DPRINT("LoadLibraryExW(%ls, dwFlags 0x%lx) failing with status %lx\n",
                   lpLibFileName, dwFlags, Status);
        else
            DPRINT1("LoadLibraryExW(%ls, dwFlags 0x%lx) failing with status %lx\n",
                    lpLibFileName, dwFlags, Status);

        /* Log the caller chain, so the log identifies who issued the load */
        CallerCount = RtlWalkFrameChain(Callers, RTL_NUMBER_OF(Callers), 0);
        for (Frame = 0; Frame < CallerCount; Frame++)
        {
            PLDR_DATA_TABLE_ENTRY LdrEntry;
            UNICODE_STRING ModuleName = RTL_CONSTANT_STRING(L"<unknown>");
            ULONG_PTR Offset = 0;

            if (NT_SUCCESS(LdrFindEntryForAddress(Callers[Frame], &LdrEntry)))
            {
                ModuleName = LdrEntry->BaseDllName;
                Offset = (ULONG_PTR)Callers[Frame] - (ULONG_PTR)LdrEntry->DllBase;
            }
            DPRINT("    frame %lu: %p ('%wZ' + 0x%Ix)\n",
                   Frame, Callers[Frame], &ModuleName, Offset);
        }

        BaseSetLastNTError(Status);
        return NULL;
    }

    /* Return loaded module handle */
    return hInst;
}

/*
 * @implemented
 */
BOOL
WINAPI
DECLSPEC_HOTPATCH
FreeLibrary(HINSTANCE hLibModule)
{
    NTSTATUS Status;
    PIMAGE_NT_HEADERS NtHeaders;

    if (LDR_IS_RESOURCE(hLibModule))
    {
        /* This is a datafile or image-resource module, check if it's valid. */
        NtHeaders = RtlImageNtHeader((PVOID)((ULONG_PTR)hLibModule & ~(ULONG_PTR)3));

        if (NtHeaders)
        {
            /* Unmap view */
            Status = NtUnmapViewOfSection(NtCurrentProcess(), (PVOID)((ULONG_PTR)hLibModule & ~(ULONG_PTR)3));
            BasepCloseExclusiveDatafile(hLibModule);

            /* Unload alternate resource module */
            LdrUnloadAlternateResourceModule(hLibModule);
        }
        else
            Status = STATUS_INVALID_IMAGE_FORMAT;
    }
    else
    {
        /* Just unload it */
        Status = LdrUnloadDll((PVOID)hLibModule);
    }

    /* Check what kind of status we got */
    if (!NT_SUCCESS(Status))
    {
        /* Set last error */
        BaseSetLastNTError(Status);

        /* Return failure */
        return FALSE;
    }

    /* Return success */
    return TRUE;
}
