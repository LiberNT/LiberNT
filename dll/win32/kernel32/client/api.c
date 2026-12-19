/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * PURPOSE:         Vista functions
 * PROGRAMMER:      Thomas Weidenmueller <w3seek@reactos.com>
 */

/* INCLUDES *******************************************************************/

#include "k32_api.h"
#include <ndk/cmfuncs.h>
#ifndef REG_DWORD
#define REG_DWORD 4
#endif

// This is defined only in ntifs.h
#define REPARSE_DATA_BUFFER_HEADER_SIZE   FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer)

#define NDEBUG
#include <debug.h>

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * @implemented
 */
BOOL
WINAPI
QueryFullProcessImageNameW(
    _In_ HANDLE hProcess,
    _In_ DWORD dwFlags,
    _Out_writes_to_(*lpdwSize, *lpdwSize) LPWSTR lpExeName,
    _Inout_ PDWORD lpdwSize)
{
    BOOL bRet = FALSE;
    DWORD dwBufferSize;
    PUNICODE_STRING pBuffer;
    NTSTATUS Status;

    if (dwFlags & ~PROCESS_NAME_NATIVE)
    {
        BaseSetLastNTError(STATUS_INVALID_PARAMETER_2);
        return FALSE;
    }

    dwBufferSize = sizeof(UNICODE_STRING) + *lpdwSize * sizeof(WCHAR);
    pBuffer = (PUNICODE_STRING)RtlAllocateHeap(RtlGetProcessHeap(), 0, dwBufferSize);
    if (!pBuffer)
    {
        BaseSetLastNTError(STATUS_NO_MEMORY);
        return FALSE;
    }

    Status = NtQueryInformationProcess(hProcess,
                                       (dwFlags & PROCESS_NAME_NATIVE) ? ProcessImageFileName : ProcessImageFileNameWin32,
                                       pBuffer,
                                       dwBufferSize,
                                       NULL);
    if (NT_SUCCESS(Status))
    {
        DWORD dwCch = pBuffer->Length / sizeof(WCHAR);
        if (dwCch >= *lpdwSize)
        {
            BaseSetLastNTError(STATUS_BUFFER_TOO_SMALL);
        }
        else
        {
            RtlCopyMemory(lpExeName, pBuffer->Buffer, pBuffer->Length);
            lpExeName[dwCch] = UNICODE_NULL;
            *lpdwSize = dwCch;
            bRet = TRUE;
        }
    }
    else
    {
        if (Status == STATUS_INFO_LENGTH_MISMATCH)
            Status = STATUS_BUFFER_TOO_SMALL;
        BaseSetLastNTError(Status);
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, pBuffer);
    return bRet;
}


/*
 * @implemented
 */
BOOL
WINAPI
QueryFullProcessImageNameA(
    _In_ HANDLE hProcess,
    _In_ DWORD dwFlags,
    _Out_writes_to_(*lpdwSize, *lpdwSize) LPSTR lpExeName,
    _Inout_ PDWORD lpdwSize)
{
    BOOL bRet = FALSE;
    DWORD dwSize;
    PWSTR pszFullName;

    dwSize = *lpdwSize;
    pszFullName = (PWSTR)RtlAllocateHeap(RtlGetProcessHeap(), 0, dwSize * sizeof(WCHAR));
    if (!pszFullName)
    {
        BaseSetLastNTError(STATUS_NO_MEMORY);
        return FALSE;
    }

    if (QueryFullProcessImageNameW(hProcess, dwFlags, pszFullName, &dwSize))
    {
        INT iCch;
        iCch = WideCharToMultiByte(CP_ACP,
                                   WC_NO_BEST_FIT_CHARS,
                                   pszFullName,
                                   dwSize + 1,
                                   lpExeName,
                                   *lpdwSize,
                                   NULL,
                                   NULL);
        if (iCch)
        {
            *lpdwSize = iCch - 1;
            bRet = TRUE;
        }
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, pszFullName);
    return bRet;
}


/*
 * @unimplemented
 */
HRESULT
WINAPI
GetApplicationRestart(IN HANDLE hProcess,
                      OUT PWSTR pwzCommandline  OPTIONAL,
                      IN OUT PDWORD pcchSize,
                      OUT PDWORD pdwFlags  OPTIONAL)
{
    UNIMPLEMENTED;
    return E_FAIL;
}


static
BOOLEAN
BasepIsDeveloperModeEnabled(VOID)
{
    static const UNICODE_STRING PolicyKeyPath =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Policies\\Microsoft\\Windows\\Appx");
    static const UNICODE_STRING UnlockKeyPath =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock");
    static const UNICODE_STRING ValueName =
        RTL_CONSTANT_STRING(L"AllowDevelopmentWithoutDevLicense");
    const UNICODE_STRING *Paths[2] = { &PolicyKeyPath, &UnlockKeyPath };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Paths); Index++)
    {
        OBJECT_ATTRIBUTES ObjectAttributes;
        HANDLE KeyHandle;
        UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
        PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
        ULONG ResultLength;
        NTSTATUS Status;

        InitializeObjectAttributes(&ObjectAttributes,
                                   (PUNICODE_STRING)Paths[Index],
                                   OBJ_CASE_INSENSITIVE,
                                   NULL,
                                   NULL);
        Status = NtOpenKey(&KeyHandle, KEY_QUERY_VALUE, &ObjectAttributes);
        if (!NT_SUCCESS(Status))
            continue;

        Status = NtQueryValueKey(KeyHandle,
                                 (PUNICODE_STRING)&ValueName,
                                 KeyValuePartialInformation,
                                 Info,
                                 sizeof(Buffer),
                                 &ResultLength);
        NtClose(KeyHandle);
        if (NT_SUCCESS(Status) && Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
        {
            ULONG Value;
            RtlCopyMemory(&Value, Info->Data, sizeof(Value));
            if (Index == 0 && Value <= 1)
                return Value == 1;
            if (Index == 1)
                return Value == 1;
        }
    }

    return FALSE;
}

/*
 * @implemented
 */
BOOLEAN
WINAPI
CreateSymbolicLinkW(IN LPCWSTR lpSymlinkFileName,
                    IN LPCWSTR lpTargetFileName,
                    IN DWORD dwFlags)
{
    IO_STATUS_BLOCK IoStatusBlock;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE hSymlink = NULL;
    UNICODE_STRING SymlinkFileName = { 0, 0, NULL };
    UNICODE_STRING TargetFileName = { 0, 0, NULL };
    BOOLEAN bAllocatedTarget = FALSE, bRelativePath = FALSE;
    LPWSTR lpTargetFullFileName = NULL;
    SIZE_T cbPrintName;
    SIZE_T cbReparseData;
    PREPARSE_DATA_BUFFER pReparseData = NULL;
    PBYTE pBufTail;
    NTSTATUS Status;
    ULONG dwCreateOptions;
    DWORD dwErr;
    ULONG Privilege = SE_CREATE_SYMBOLIC_LINK_PRIVILEGE;
    PVOID PrivilegeState = NULL;

    if (!lpSymlinkFileName || !lpTargetFileName ||
        (dwFlags & ~(SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Status = RtlAcquirePrivilege(&Privilege, 1, 0, &PrivilegeState);
    if (!NT_SUCCESS(Status))
    {
        if (!(dwFlags & SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) ||
            !BasepIsDeveloperModeEnabled())
        {
            BaseSetLastNTError(Status);
            return FALSE;
        }
        PrivilegeState = NULL;
    }

    if(dwFlags & SYMBOLIC_LINK_FLAG_DIRECTORY)
        dwCreateOptions = FILE_DIRECTORY_FILE;
    else
        dwCreateOptions = FILE_NON_DIRECTORY_FILE;

    switch(RtlDetermineDosPathNameType_U(lpTargetFileName))
    {
    case RtlPathTypeUnknown:
    case RtlPathTypeRooted:
    case RtlPathTypeRelative:
        bRelativePath = TRUE;
        RtlInitUnicodeString(&TargetFileName, lpTargetFileName);
        break;

    case RtlPathTypeDriveRelative:
        {
            LPWSTR FilePart;
            SIZE_T cchTargetFullFileName;

            cchTargetFullFileName = GetFullPathNameW(lpTargetFileName, 0, NULL, &FilePart);

            if(cchTargetFullFileName == 0)
            {
                dwErr = GetLastError();
                goto Cleanup;
            }

            lpTargetFullFileName = RtlAllocateHeap(RtlGetProcessHeap(), 0, cchTargetFullFileName * sizeof(WCHAR));

            if(lpTargetFullFileName == NULL)
            {
                dwErr = ERROR_NOT_ENOUGH_MEMORY;
                goto Cleanup;
            }

            if(GetFullPathNameW(lpTargetFileName, cchTargetFullFileName, lpTargetFullFileName, &FilePart) == 0)
            {
                dwErr = GetLastError();
                goto Cleanup;
            }
        }

        lpTargetFileName = lpTargetFullFileName;

        // fallthrough

    case RtlPathTypeUncAbsolute:
    case RtlPathTypeDriveAbsolute:
    case RtlPathTypeLocalDevice:
    case RtlPathTypeRootLocalDevice:
    default:
        if(!RtlDosPathNameToNtPathName_U(lpTargetFileName, &TargetFileName, NULL, NULL))
        {
            bAllocatedTarget = TRUE;
            dwErr = ERROR_INVALID_PARAMETER;
            goto Cleanup;
        }
    }

    cbPrintName = wcslen(lpTargetFileName) * sizeof(WCHAR);
    cbReparseData = FIELD_OFFSET(REPARSE_DATA_BUFFER, SymbolicLinkReparseBuffer.PathBuffer) + TargetFileName.Length + cbPrintName;
    pReparseData = RtlAllocateHeap(RtlGetProcessHeap(), 0, cbReparseData);

    if(pReparseData == NULL)
    {
        dwErr = ERROR_NOT_ENOUGH_MEMORY;
        goto Cleanup;
    }

    pBufTail = (PBYTE)(pReparseData->SymbolicLinkReparseBuffer.PathBuffer);

    pReparseData->ReparseTag = (ULONG)IO_REPARSE_TAG_SYMLINK;
    pReparseData->ReparseDataLength = (USHORT)cbReparseData - REPARSE_DATA_BUFFER_HEADER_SIZE;
    pReparseData->Reserved = 0;

    pReparseData->SymbolicLinkReparseBuffer.SubstituteNameOffset = 0;
    pReparseData->SymbolicLinkReparseBuffer.SubstituteNameLength = TargetFileName.Length;
    pBufTail += pReparseData->SymbolicLinkReparseBuffer.SubstituteNameOffset;
    RtlCopyMemory(pBufTail, TargetFileName.Buffer, TargetFileName.Length);

    pReparseData->SymbolicLinkReparseBuffer.PrintNameOffset = pReparseData->SymbolicLinkReparseBuffer.SubstituteNameLength;
    pReparseData->SymbolicLinkReparseBuffer.PrintNameLength = (USHORT)cbPrintName;
    pBufTail += pReparseData->SymbolicLinkReparseBuffer.PrintNameOffset;
    RtlCopyMemory(pBufTail, lpTargetFileName, cbPrintName);

    pReparseData->SymbolicLinkReparseBuffer.Flags = 0;

    if(bRelativePath)
        pReparseData->SymbolicLinkReparseBuffer.Flags |= 1; // TODO! give this lone flag a name

    if(!RtlDosPathNameToNtPathName_U(lpSymlinkFileName, &SymlinkFileName, NULL, NULL))
    {
        dwErr = ERROR_PATH_NOT_FOUND;
        goto Cleanup;
    }

    InitializeObjectAttributes(&ObjectAttributes, &SymlinkFileName, OBJ_CASE_INSENSITIVE, NULL, NULL);

    Status = NtCreateFile
    (
        &hSymlink,
        FILE_WRITE_ATTRIBUTES | DELETE | SYNCHRONIZE,
        &ObjectAttributes,
        &IoStatusBlock,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        0,
        FILE_CREATE,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_REPARSE_POINT | dwCreateOptions,
        NULL,
        0
    );

    if(!NT_SUCCESS(Status))
    {
        dwErr = RtlNtStatusToDosError(Status);
        goto Cleanup;
    }

    Status = NtFsControlFile
    (
        hSymlink,
        NULL,
        NULL,
        NULL,
        &IoStatusBlock,
        FSCTL_SET_REPARSE_POINT,
        pReparseData,
        cbReparseData,
        NULL,
        0
    );

    if(!NT_SUCCESS(Status))
    {
        FILE_DISPOSITION_INFORMATION DispInfo;
        DispInfo.DeleteFile = TRUE;
        NtSetInformationFile(hSymlink, &IoStatusBlock, &DispInfo, sizeof(DispInfo), FileDispositionInformation);

        dwErr = RtlNtStatusToDosError(Status);
        goto Cleanup;
    }

    dwErr = NO_ERROR;

Cleanup:
    if(hSymlink)
        NtClose(hSymlink);

    if (PrivilegeState)
        RtlReleasePrivilege(PrivilegeState);
    RtlFreeUnicodeString(&SymlinkFileName);
    if (bAllocatedTarget)
    {
        RtlFreeHeap(RtlGetProcessHeap(),
                    0,
                    TargetFileName.Buffer);
    }

    if(lpTargetFullFileName)
        RtlFreeHeap(RtlGetProcessHeap(), 0, lpTargetFullFileName);

    if(pReparseData)
        RtlFreeHeap(RtlGetProcessHeap(), 0, pReparseData);

    if(dwErr)
    {
        SetLastError(dwErr);
        return FALSE;
    }

    return TRUE;
}


/*
 * @implemented
 */
BOOLEAN
NTAPI
CreateSymbolicLinkA(IN LPCSTR lpSymlinkFileName,
                    IN LPCSTR lpTargetFileName,
                    IN DWORD dwFlags)
{
    PWCHAR SymlinkW, TargetW;
    BOOLEAN Ret;

    if(!lpSymlinkFileName || !lpTargetFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!(SymlinkW = FilenameA2W(lpSymlinkFileName, TRUE)))
        return FALSE;

    if (!(TargetW = FilenameA2W(lpTargetFileName, TRUE)))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, SymlinkW);
        return FALSE;
    }

    Ret = CreateSymbolicLinkW(SymlinkW,
                              TargetW,
                              dwFlags);

    RtlFreeHeap(RtlGetProcessHeap(), 0, SymlinkW);
    RtlFreeHeap(RtlGetProcessHeap(), 0, TargetW);

    return Ret;
}


/*
 * @implemented
 */
DWORD
WINAPI
GetFinalPathNameByHandleA(IN HANDLE hFile,
                          OUT LPSTR lpszFilePath,
                          IN DWORD cchFilePath,
                          IN DWORD dwFlags)
{
    UNICODE_STRING FilePathU;
    ANSI_STRING FilePathA;
    DWORD Length, Result;
    NTSTATUS Status;

    Length = GetFinalPathNameByHandleW(hFile, NULL, 0, dwFlags);
    if (Length == 0)
        return 0;

    FilePathU.Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (FilePathU.Buffer == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    Result = GetFinalPathNameByHandleW(hFile, FilePathU.Buffer, Length, dwFlags);
    if (Result != Length - 1)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, FilePathU.Buffer);
        return 0;
    }

    FilePathU.Length = (USHORT)(Result * sizeof(WCHAR));
    FilePathU.MaximumLength = (USHORT)(Length * sizeof(WCHAR));

    Length = AreFileApisANSI() ? RtlUnicodeStringToAnsiSize(&FilePathU) : RtlUnicodeStringToOemSize(&FilePathU);
    if (cchFilePath < Length)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, FilePathU.Buffer);
        return Length - 1;
    }

    FilePathA.Buffer = lpszFilePath;
    FilePathA.Length = 0;
    FilePathA.MaximumLength = (USHORT)min(cchFilePath, MAXUSHORT);
    if (AreFileApisANSI())
        Status = RtlUnicodeStringToAnsiString(&FilePathA, &FilePathU, FALSE);
    else
        Status = RtlUnicodeStringToOemString(&FilePathA, &FilePathU, FALSE);

    RtlFreeHeap(RtlGetProcessHeap(), 0, FilePathU.Buffer);

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }

    return Length - 1;
}

/*
 * @unimplemented
 */
BOOL
WINAPI
SetFileBandwidthReservation(IN HANDLE hFile,
                            IN DWORD nPeriodMilliseconds,
                            IN DWORD nBytesPerPeriod,
                            IN BOOL bDiscardable,
                            OUT LPDWORD lpTransferSize,
                            OUT LPDWORD lpNumOutstandingRequests)
{
    UNIMPLEMENTED;
    return FALSE;
}


/*
 * @unimplemented
 */
BOOL
WINAPI
GetFileBandwidthReservation(IN HANDLE hFile,
                            OUT LPDWORD lpPeriodMilliseconds,
                            OUT LPDWORD lpBytesPerPeriod,
                            OUT LPBOOL pDiscardable,
                            OUT LPDWORD lpTransferSize,
                            OUT LPDWORD lpNumOutstandingRequests)
{
    UNIMPLEMENTED;
    return FALSE;
}


/*
 * @implemented
 */
HANDLE
WINAPI
OpenFileById(IN HANDLE hFile,
             IN LPFILE_ID_DESCRIPTOR lpFileID,
             IN DWORD dwDesiredAccess,
             IN DWORD dwShareMode,
             IN LPSECURITY_ATTRIBUTES lpSecurityAttributes  OPTIONAL,
             IN DWORD dwFlags)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING FileId;
    HANDLE FileHandle;
    ULONG Options;
    NTSTATUS Status;

    if (!lpFileID || lpFileID->dwSize < sizeof(*lpFileID))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    if (lpFileID->Type == FileIdType)
    {
        FileId.Length = sizeof(lpFileID->FileId);
    }
    else if (lpFileID->Type == ObjectIdType || lpFileID->Type == ExtendedFileIdType)
    {
        FileId.Length = sizeof(lpFileID->ObjectId);
    }
    else
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    FileId.MaximumLength = FileId.Length;
    FileId.Buffer = (PWSTR)&lpFileID->FileId;

    Options = FILE_OPEN_BY_FILE_ID;
    if (dwFlags & FILE_FLAG_BACKUP_SEMANTICS)
        Options |= FILE_OPEN_FOR_BACKUP_INTENT;
    if (dwFlags & FILE_FLAG_NO_BUFFERING)
        Options |= FILE_NO_INTERMEDIATE_BUFFERING;
    if (!(dwFlags & FILE_FLAG_OVERLAPPED))
        Options |= FILE_SYNCHRONOUS_IO_NONALERT;
    if (dwFlags & FILE_FLAG_RANDOM_ACCESS)
        Options |= FILE_RANDOM_ACCESS;
    if (dwFlags & FILE_FLAG_SEQUENTIAL_SCAN)
        Options |= FILE_SEQUENTIAL_ONLY;

    InitializeObjectAttributes(&ObjectAttributes,
                               &FileId,
                               (lpSecurityAttributes && lpSecurityAttributes->bInheritHandle) ? OBJ_INHERIT : 0,
                               hFile,
                               lpSecurityAttributes ? lpSecurityAttributes->lpSecurityDescriptor : NULL);

    Status = NtCreateFile(&FileHandle,
                          dwDesiredAccess | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          dwFlags & FILE_ATTRIBUTE_VALID_FLAGS,
                          dwShareMode,
                          FILE_OPEN,
                          Options,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    return FileHandle;
}



/*
  Vista+ MUI support functions

  References:
   Evolution of MUI Support across Windows Versions: https://learn.microsoft.com/en-us/windows/win32/intl/evolution-of-mui-support-across-windows-versions
   Comparing Windows XP Professional Multilingual Options: https://learn.microsoft.com/en-us/previous-versions/windows/it-pro/windows-xp/bb457045(v=technet.10)?redirectedfrom=MSDN

  More info:
   https://web.archive.org/web/20170930153551/http://msdn.microsoft.com/en-us/goglobal/bb978454.aspx
   https://learn.microsoft.com/en-us/windows/win32/intl/multilingual-user-interface-functions
*/

/* FUNCTIONS *****************************************************************/

BOOL
WINAPI
GetFileMUIInfo(
    DWORD dwFlags,
    PCWSTR pcwszFilePath,
    PFILEMUIINFO pFileMUIInfo,
    DWORD *pcbFileMUIInfo)
{
    DPRINT1("%x %p %p %p\n", dwFlags, pcwszFilePath, pFileMUIInfo, pcbFileMUIInfo);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
GetProcessPreferredUILanguages(
    DWORD dwFlags,
    PULONG pulNumLanguages,
    PZZWSTR pwszLanguagesBuffer,
    PULONG pcchLanguagesBuffer)
{
    NTSTATUS Status = RtlGetProcessPreferredUILanguages(dwFlags,
                                                        pulNumLanguages,
                                                        pwszLanguagesBuffer,
                                                        pcchLanguagesBuffer);

    if (NT_SUCCESS(Status)) return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * The preferred-UI-language APIs all return the same shape: a double-null
 * terminated list plus its element count, queried first with a NULL buffer to
 * learn the required size. Callers treat a failure here as fatal (Chromium
 * aborts outright), so report the one language this system actually has rather
 * than failing the call.
 */
static
BOOL
K32GetPreferredUILanguages(
    _In_ DWORD dwFlags,
    _In_ DWORD AllowedFlags,
    _In_ LCID Locale,
    _Out_ PULONG pulNumLanguages,
    _Out_writes_opt_(*pcchLanguagesBuffer) PZZWSTR pwszLanguagesBuffer,
    _Inout_ PULONG pcchLanguagesBuffer)
{
    WCHAR Language[LOCALE_NAME_MAX_LENGTH];
    LCTYPE LocaleType;
    ULONG Length;

    if (!pulNumLanguages || !pcchLanguagesBuffer)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if ((dwFlags & ~AllowedFlags) || ((dwFlags & MUI_LANGUAGE_ID) && (dwFlags & MUI_LANGUAGE_NAME)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    LocaleType = (dwFlags & MUI_LANGUAGE_ID) ? LOCALE_ILANGUAGE : LOCALE_SNAME;

    if (!GetLocaleInfoW(Locale, LocaleType, Language, RTL_NUMBER_OF(Language))) return FALSE;

    Length = (ULONG)wcslen(Language) + 2;
    *pulNumLanguages = 1;

    if (!pwszLanguagesBuffer)
    {
        if (*pcchLanguagesBuffer != 0)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }

        *pcchLanguagesBuffer = Length;
        return TRUE;
    }

    if (*pcchLanguagesBuffer < Length)
    {
        *pcchLanguagesBuffer = Length;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    RtlCopyMemory(pwszLanguagesBuffer, Language, (Length - 1) * sizeof(WCHAR));
    pwszLanguagesBuffer[Length - 1] = UNICODE_NULL;
    *pcchLanguagesBuffer = Length;
    return TRUE;
}

/*
 * @implemented
 */
BOOL
WINAPI
GetSystemPreferredUILanguages(
    DWORD dwFlags,
    PULONG pulNumLanguages,
    PZZWSTR pwszLanguagesBuffer,
    PULONG pcchLanguagesBuffer)
{
    return K32GetPreferredUILanguages(dwFlags, MUI_LANGUAGE_ID | MUI_LANGUAGE_NAME | MUI_MACHINE_LANGUAGE_SETTINGS, LOCALE_SYSTEM_DEFAULT, pulNumLanguages, pwszLanguagesBuffer, pcchLanguagesBuffer);
}

/*
 * @implemented
 */
BOOL
WINAPI
GetThreadPreferredUILanguages(
    DWORD dwFlags,
    PULONG pulNumLanguages,
    PZZWSTR pwszLanguagesBuffer,
    PULONG pcchLanguagesBuffer)
{
    return K32GetPreferredUILanguages(dwFlags, MUI_LANGUAGE_ID | MUI_LANGUAGE_NAME | MUI_UI_FALLBACK, LOCALE_USER_DEFAULT, pulNumLanguages, pwszLanguagesBuffer, pcchLanguagesBuffer);
}

/*
 * @implemented
 */
LANGID
WINAPI
GetThreadUILanguage(VOID)
{
    static const DWORD Flags = MUI_MERGE_SYSTEM_FALLBACK | MUI_MERGE_USER_FALLBACK | MUI_LANGUAGE_ID;
    UNICODE_STRING String;
    PWSTR Languages;
    ULONG Count, Size = 0, Value;
    LANGID LanguageId = 0;

    if (NT_SUCCESS(RtlGetThreadPreferredUILanguages(Flags, &Count, NULL, &Size)) && Size)
    {
        Languages = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size * sizeof(WCHAR));
        if (Languages)
        {
            if (NT_SUCCESS(RtlGetThreadPreferredUILanguages(Flags, &Count, Languages, &Size)) && Languages[0])
            {
                RtlInitUnicodeString(&String, Languages);
                if (NT_SUCCESS(RtlUnicodeStringToInteger(&String, 16, &Value)))
                    LanguageId = (LANGID)Value;
            }
            RtlFreeHeap(RtlGetProcessHeap(), 0, Languages);
        }
    }

    return LanguageId ? LanguageId : GetUserDefaultUILanguage();
}

typedef struct _K32_UI_LANGUAGE_SEARCH
{
    LANGID LanguageId;
    BOOL Found;
} K32_UI_LANGUAGE_SEARCH, *PK32_UI_LANGUAGE_SEARCH;

static
BOOL
CALLBACK
K32FindUILanguage(
    _In_ LPWSTR Language,
    _In_ LONG_PTR Param)
{
    PK32_UI_LANGUAGE_SEARCH Search = (PK32_UI_LANGUAGE_SEARCH)Param;

    if ((LANGID)wcstoul(Language, NULL, 16) != Search->LanguageId)
        return TRUE;

    Search->Found = TRUE;
    return FALSE;
}

static
BOOL
K32IsInstalledUILanguage(
    _In_ LANGID LanguageId)
{
    K32_UI_LANGUAGE_SEARCH Search = { LanguageId, FALSE };
    DWORD Error = GetLastError();

    EnumUILanguagesW(K32FindUILanguage, 0, (LONG_PTR)&Search);
    SetLastError(Error);
    return Search.Found;
}

static
BOOL
K32ParseUILanguageId(
    _In_ PCWSTR Language,
    _Out_ PULONG Value)
{
    ULONG Index;

    *Value = 0;
    if (wcslen(Language) != 4)
        return FALSE;

    for (Index = 0; Index < 4; Index++)
    {
        WCHAR Character = Language[Index];

        if (Character >= L'0' && Character <= L'9')
            *Value = (*Value << 4) | (Character - L'0');
        else if (Character >= L'A' && Character <= L'F')
            *Value = (*Value << 4) | (Character - L'A' + 10);
        else if (Character >= L'a' && Character <= L'f')
            *Value = (*Value << 4) | (Character - L'a' + 10);
        else
            return FALSE;
    }

    return *Value != LANGIDFROMLCID(LOCALE_CUSTOM_UNSPECIFIED);
}

static
BOOL
K32GetUILanguageId(
    _In_ DWORD Flags,
    _In_ PCWSTR Language,
    _Out_ LANGID *LanguageId)
{
    WCHAR NameBuffer[LOCALE_NAME_MAX_LENGTH];
    UNICODE_STRING Name;
    ULONG Value;
    LCID Lcid;

    if (Flags & MUI_LANGUAGE_ID)
    {
        Name.Buffer = NameBuffer;
        Name.Length = 0;
        Name.MaximumLength = sizeof(NameBuffer);
        if (!K32ParseUILanguageId(Language, &Value) ||
            !NT_SUCCESS(RtlLcidToLocaleName(MAKELCID(Value, SORT_DEFAULT), &Name, RTL_LOCALE_ALLOW_NEUTRAL_NAMES, FALSE)))
        {
            return FALSE;
        }
        *LanguageId = (LANGID)Value;
        return TRUE;
    }

    if (!NT_SUCCESS(RtlLocaleNameToLcid(Language, &Lcid, RTL_LOCALE_ALLOW_NEUTRAL_NAMES)))
        return FALSE;

    *LanguageId = LANGIDFROMLCID(Lcid);
    return TRUE;
}

/*
 * @implemented
 */
BOOL
WINAPI
GetUILanguageInfo(
    DWORD dwFlags,
    PCZZWSTR pwmszLanguage,
    PZZWSTR pwszFallbackLanguages,
    PDWORD pcchFallbackLanguages,
    PDWORD pdwAttributes)
{
    PCWSTR Language;
    LANGID LanguageId;
    ULONG Count = 0, Value;

    if ((dwFlags & ~(MUI_LANGUAGE_ID | MUI_LANGUAGE_NAME)) ||
        ((dwFlags & MUI_LANGUAGE_ID) && (dwFlags & MUI_LANGUAGE_NAME)) ||
        !pwmszLanguage || !pwmszLanguage[0] || !pdwAttributes ||
        (pcchFallbackLanguages && *pcchFallbackLanguages && !pwszFallbackLanguages))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    for (Language = pwmszLanguage; *Language; Language += wcslen(Language) + 1)
    {
        if ((dwFlags & MUI_LANGUAGE_ID) ? !K32ParseUILanguageId(Language, &Value)
                                        : wcslen(Language) >= LOCALE_NAME_MAX_LENGTH)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        Count++;
    }

    for (Language = pwmszLanguage; *Language; Language += wcslen(Language) + 1)
    {
        if (!K32GetUILanguageId(dwFlags, Language, &LanguageId) ||
            (Language == pwmszLanguage && !K32IsInstalledUILanguage(LanguageId)))
        {
            /* FIXME: the documented ERROR_OBJECT_NAME_NOT_FOUND is not defined by the SDK; reported through STATUS_OBJECT_NAME_NOT_FOUND */
            BaseSetLastNTError(STATUS_OBJECT_NAME_NOT_FOUND);
            return FALSE;
        }
    }

    /* TODO: partially localized and LIP languages, their fallback languages and the relation lists that name them */
    if (Count > 1)
    {
        BaseSetLastNTError(STATUS_OBJECT_NAME_NOT_FOUND);
        return FALSE;
    }

    *pdwAttributes = MUI_FULL_LANGUAGE | MUI_LANGUAGE_INSTALLED | MUI_LANGUAGE_LICENSED;
    if (!pcchFallbackLanguages)
        return TRUE;

    if (pwszFallbackLanguages && *pcchFallbackLanguages < 2)
    {
        *pcchFallbackLanguages = 2;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    if (pwszFallbackLanguages)
    {
        pwszFallbackLanguages[0] = UNICODE_NULL;
        pwszFallbackLanguages[1] = UNICODE_NULL;
    }
    *pcchFallbackLanguages = 2;
    return TRUE;
}


/*
 * @unimplemented
 */
BOOL
WINAPI
GetUserPreferredUILanguages(
    DWORD dwFlags,
    PULONG pulNumLanguages,
    PZZWSTR pwszLanguagesBuffer,
    PULONG pcchLanguagesBuffer)
{
    NTSTATUS Status = RtlGetUserPreferredUILanguages(dwFlags, 0, pulNumLanguages, pwszLanguagesBuffer, pcchLanguagesBuffer);

    if (NT_SUCCESS(Status)) return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
SetProcessPreferredUILanguages(
    DWORD dwFlags,
    PCZZWSTR pwszLanguagesBuffer,
    PULONG pulNumLanguages)
{
    NTSTATUS Status = RtlSetProcessPreferredUILanguages(dwFlags,
                                                        pwszLanguagesBuffer,
                                                        pulNumLanguages);

    if (NT_SUCCESS(Status)) return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @unimplemented
 */
BOOL
WINAPI
SetThreadPreferredUILanguages(
    DWORD dwFlags,
    PCZZWSTR pwszLanguagesBuffer,
    PULONG pulNumLanguages
    )
{
    DPRINT1("%x %p %p\n", dwFlags, pwszLanguagesBuffer, pulNumLanguages);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/******************************************************************************
 *           CompareStringOrdinal    (KERNEL32.@)
 */
INT WINAPI CompareStringOrdinal(const WCHAR *str1, INT len1, const WCHAR *str2, INT len2, BOOL ignore_case)
{
    int ret;

    if (!str1 || !str2)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (len1 < 0) len1 = strlenW(str1);
    if (len2 < 0) len2 = strlenW(str2);
    ret = RtlCompareUnicodeStrings( str1, len1, str2, len2, ignore_case );
    if (ret < 0) return CSTR_LESS_THAN;
    if (ret > 0) return CSTR_GREATER_THAN;
    return CSTR_EQUAL;
}
