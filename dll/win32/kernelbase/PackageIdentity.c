/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The package and application a process belongs to, as its token says it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <appmodel.h>
#include <winternl.h>
#include <strsafe.h>
#include <appxindex.h>

#if DBG
NTSYSAPI VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message);
#define ASSERT(x) if (!(x)) { RtlAssert((PVOID)#x, (PVOID)__FILE__, __LINE__, (PCHAR)""); }
#else
#define ASSERT(x) ((VOID)0)
#endif

NTSTATUS
NTAPI
NtQuerySecurityAttributesToken(
    _In_ HANDLE TokenHandle,
    _In_reads_opt_(NumberOfAttributes) PUNICODE_STRING Attributes,
    _In_ ULONG NumberOfAttributes,
    _Out_writes_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength);

/* TOKEN_SECURITY_ATTRIBUTES_INFORMATION and what it points at, from phnt ntseapi.h (System Informer) */
typedef struct _IDENTITY_ATTRIBUTE
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PUNICODE_STRING Values;
} IDENTITY_ATTRIBUTE;

typedef struct _IDENTITY_ATTRIBUTES
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    IDENTITY_ATTRIBUTE *Attributes;
} IDENTITY_ATTRIBUTES;

typedef struct _PACKAGE_IDENTITY
{
    WCHAR FullName[APPX_FULL_NAME_SIZE];
    WCHAR ApplicationId[APPX_FAMILY_NAME_SIZE];
    WCHAR Family[APPX_FAMILY_NAME_SIZE];
} PACKAGE_IDENTITY, *PPACKAGE_IDENTITY;

static
LONG
ReadTokenIdentity(
    _In_ HANDLE Token,
    _Out_ PPACKAGE_IDENTITY Identity)
{
    ULONGLONG Buffer[(sizeof(PACKAGE_IDENTITY) + 256) / sizeof(ULONGLONG)];
    IDENTITY_ATTRIBUTES *Answer = (IDENTITY_ATTRIBUTES *)Buffer;
    UNICODE_STRING Name;
    PUNICODE_STRING Texts;
    NTSTATUS Status;
    ULONG Size;

    RtlInitUnicodeString(&Name, L"WIN://SYSAPPID");
    Status = NtQuerySecurityAttributesToken(Token, &Name, 1, Buffer, sizeof(Buffer), &Size);
    if (Status == STATUS_NOT_FOUND)
        return APPMODEL_ERROR_NO_PACKAGE;
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    ASSERT(Answer->AttributeCount == 1);
    if (Answer->Attributes->ValueType != CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING || Answer->Attributes->ValueCount < 3)
        return APPMODEL_ERROR_NO_PACKAGE;

    Texts = Answer->Attributes->Values;
    if (FAILED(StringCchCopyNW(Identity->FullName, ARRAYSIZE(Identity->FullName), Texts[0].Buffer,
                               Texts[0].Length / sizeof(WCHAR))) ||
        FAILED(StringCchCopyNW(Identity->ApplicationId, ARRAYSIZE(Identity->ApplicationId), Texts[1].Buffer,
                               Texts[1].Length / sizeof(WCHAR))) ||
        FAILED(StringCchCopyNW(Identity->Family, ARRAYSIZE(Identity->Family), Texts[2].Buffer,
                               Texts[2].Length / sizeof(WCHAR))))
    {
        return ERROR_INVALID_DATA;
    }
    return ERROR_SUCCESS;
}

static
LONG
ReadProcessIdentity(
    _In_ HANDLE Process,
    _Out_ PPACKAGE_IDENTITY Identity)
{
    NTSTATUS Status;
    HANDLE Token;
    LONG Error;

    Status = NtOpenProcessToken(Process, TOKEN_QUERY, &Token);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    Error = ReadTokenIdentity(Token, Identity);
    NtClose(Token);
    return Error;
}

static
LONG
ReturnText(
    _In_ PCWSTR Text,
    _Inout_ UINT32 *Length,
    _Out_writes_opt_(*Length) PWSTR Buffer)
{
    UINT32 Given = *Length;

    *Length = lstrlenW(Text) + 1;
    if (Given < *Length)
        return ERROR_INSUFFICIENT_BUFFER;
    CopyMemory(Buffer, Text, *Length * sizeof(WCHAR));
    return ERROR_SUCCESS;
}

static
BOOL
IsTextBufferValid(
    _In_opt_ const UINT32 *Length,
    _In_opt_ const VOID *Buffer)
{
    return Length && (Buffer || !*Length);
}

static
LONG
ReturnApplication(
    _In_ LONG Error,
    _In_ const PACKAGE_IDENTITY *Identity,
    _Inout_ UINT32 *Length,
    _Out_writes_opt_(*Length) PWSTR Buffer)
{
    WCHAR Text[ARRAYSIZE(Identity->Family) + ARRAYSIZE(Identity->ApplicationId)];

    if (Error == APPMODEL_ERROR_NO_PACKAGE)
        return APPMODEL_ERROR_NO_APPLICATION;
    if (Error != ERROR_SUCCESS)
        return Error;
    if (FAILED(StringCchPrintfW(Text, ARRAYSIZE(Text), L"%s!%s", Identity->Family, Identity->ApplicationId)))
        return ERROR_INVALID_DATA;
    return ReturnText(Text, Length, Buffer);
}

static
VOID
PlaceText(
    _In_ PCWSTR Text,
    _Inout_ PWSTR *Place,
    _Out_ PWSTR *Field)
{
    SIZE_T Length = lstrlenW(Text) + 1;

    CopyMemory(*Place, Text, Length * sizeof(WCHAR));
    *Field = *Place;
    *Place += Length;
}

static
LONG
BuildPackageInfo(
    _In_ const PACKAGE_IDENTITY *Identity,
    _In_ BOOL IdOnly,
    _Inout_ UINT32 *Length,
    _Out_writes_bytes_opt_(*Length) BYTE *Buffer)
{
    ULONGLONG Parts[(sizeof(PACKAGE_ID) + APPX_FULL_NAME_SIZE * sizeof(WCHAR)) / sizeof(ULONGLONG) + 1];
    const PACKAGE_ID *Named = (const PACKAGE_ID *)Parts;
    UINT32 Header = IdOnly ? sizeof(PACKAGE_ID) : sizeof(PACKAGE_INFO), Given = *Length, Size = sizeof(Parts);
    PWSTR Publisher = NULL, Path = NULL, Place;
    BYTE Hash[APPX_BLOCK_MAP_HASH_SIZE];
    PACKAGE_INFO *Info = (PACKAGE_INFO *)Buffer;
    PACKAGE_ID *Id;
    LONG Error;

    Error = PackageIdFromFullName(Identity->FullName, 0, &Size, (BYTE *)Parts);
    if (Error == ERROR_SUCCESS)
        Error = AppxIndexReadString(Identity->FullName, APPX_VALUE_PUBLISHER, &Publisher);
    if (Error == ERROR_SUCCESS && !IdOnly)
        Error = AppxIndexReadString(Identity->FullName, APPX_VALUE_PATH, &Path);
    if (Error != ERROR_SUCCESS)
        goto Done;

    Size = lstrlenW(Named->name) + 1 + lstrlenW(Named->publisherId) + 1 + lstrlenW(Publisher) + 1;
    if (*Named->resourceId)
        Size += lstrlenW(Named->resourceId) + 1;
    if (!IdOnly)
        Size += lstrlenW(Path) + 1 + lstrlenW(Identity->FullName) + 1 + lstrlenW(Identity->Family) + 1;
    *Length = Header + Size * sizeof(WCHAR);
    if (Given < *Length)
    {
        Error = ERROR_INSUFFICIENT_BUFFER;
        goto Done;
    }

    ZeroMemory(Buffer, *Length);
    Place = (PWSTR)(Buffer + Header);
    Id = IdOnly ? (PACKAGE_ID *)Buffer : &Info->packageId;
    if (!IdOnly)
    {
        Info->flags = PACKAGE_FILTER_HEAD;
        if (AppxIndexReadBlockMapHash(Identity->FullName, Hash) == ERROR_FILE_NOT_FOUND)
            Info->flags |= PACKAGE_PROPERTY_DEVELOPMENT_MODE;
        PlaceText(Path, &Place, &Info->path);
        PlaceText(Identity->FullName, &Place, &Info->packageFullName);
        PlaceText(Identity->Family, &Place, &Info->packageFamilyName);
    }
    Id->processorArchitecture = Named->processorArchitecture;
    Id->version = Named->version;
    PlaceText(Named->name, &Place, &Id->name);
    if (*Named->resourceId)
        PlaceText(Named->resourceId, &Place, &Id->resourceId);
    PlaceText(Named->publisherId, &Place, &Id->publisherId);
    PlaceText(Publisher, &Place, &Id->publisher);
    ASSERT((BYTE *)Place == Buffer + *Length);

Done:
    AppxIndexFree(Publisher);
    AppxIndexFree(Path);
    return Error;
}

LONG
WINAPI
GetPackageFullNameFromToken(
    _In_ HANDLE token,
    _Inout_ UINT32 *packageFullNameLength,
    _Out_writes_opt_(*packageFullNameLength) PWSTR packageFullName)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    if (!IsTextBufferValid(packageFullNameLength, packageFullName))
        return ERROR_INVALID_PARAMETER;
    Error = ReadTokenIdentity(token, &Identity);
    return Error == ERROR_SUCCESS ? ReturnText(Identity.FullName, packageFullNameLength, packageFullName) : Error;
}

LONG
WINAPI
GetPackageFamilyNameFromToken(
    _In_ HANDLE token,
    _Inout_ UINT32 *packageFamilyNameLength,
    _Out_writes_opt_(*packageFamilyNameLength) PWSTR packageFamilyName)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    if (!IsTextBufferValid(packageFamilyNameLength, packageFamilyName))
        return ERROR_INVALID_PARAMETER;
    Error = ReadTokenIdentity(token, &Identity);
    return Error == ERROR_SUCCESS ? ReturnText(Identity.Family, packageFamilyNameLength, packageFamilyName) : Error;
}

LONG
WINAPI
GetApplicationUserModelIdFromToken(
    _In_ HANDLE token,
    _Inout_ UINT32 *applicationUserModelIdLength,
    _Out_writes_opt_(*applicationUserModelIdLength) PWSTR applicationUserModelId)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    if (!IsTextBufferValid(applicationUserModelIdLength, applicationUserModelId))
        return ERROR_INVALID_PARAMETER;
    Error = ReadTokenIdentity(token, &Identity);
    return ReturnApplication(Error, &Identity, applicationUserModelIdLength, applicationUserModelId);
}

LONG
WINAPI
GetPackageFullName(
    _In_ HANDLE hProcess,
    _Inout_ UINT32 *packageFullNameLength,
    _Out_writes_opt_(*packageFullNameLength) PWSTR packageFullName)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    if (!hProcess || !IsTextBufferValid(packageFullNameLength, packageFullName))
        return ERROR_INVALID_PARAMETER;
    Error = ReadProcessIdentity(hProcess, &Identity);
    return Error == ERROR_SUCCESS ? ReturnText(Identity.FullName, packageFullNameLength, packageFullName) : Error;
}

LONG
WINAPI
GetPackageFamilyName(
    _In_ HANDLE hProcess,
    _Inout_ UINT32 *packageFamilyNameLength,
    _Out_writes_opt_(*packageFamilyNameLength) PWSTR packageFamilyName)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    if (!hProcess || !IsTextBufferValid(packageFamilyNameLength, packageFamilyName))
        return ERROR_INVALID_PARAMETER;
    Error = ReadProcessIdentity(hProcess, &Identity);
    return Error == ERROR_SUCCESS ? ReturnText(Identity.Family, packageFamilyNameLength, packageFamilyName) : Error;
}

LONG
WINAPI
GetApplicationUserModelId(
    _In_ HANDLE hProcess,
    _Inout_ UINT32 *applicationUserModelIdLength,
    _Out_writes_opt_(*applicationUserModelIdLength) PWSTR applicationUserModelId)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    if (!hProcess || !IsTextBufferValid(applicationUserModelIdLength, applicationUserModelId))
        return ERROR_INVALID_PARAMETER;
    Error = ReadProcessIdentity(hProcess, &Identity);
    return ReturnApplication(Error, &Identity, applicationUserModelIdLength, applicationUserModelId);
}

LONG
WINAPI
GetPackageId(
    _In_ HANDLE hProcess,
    _Inout_ UINT32 *bufferLength,
    _Out_writes_bytes_opt_(*bufferLength) BYTE *buffer)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    if (!hProcess || !IsTextBufferValid(bufferLength, buffer))
        return ERROR_INVALID_PARAMETER;
    Error = ReadProcessIdentity(hProcess, &Identity);
    return Error == ERROR_SUCCESS ? BuildPackageInfo(&Identity, TRUE, bufferLength, buffer) : Error;
}

LONG
WINAPI
GetCurrentPackageFullName(
    _Inout_ UINT32 *packageFullNameLength,
    _Out_writes_opt_(*packageFullNameLength) PWSTR packageFullName)
{
    return GetPackageFullName(GetCurrentProcess(), packageFullNameLength, packageFullName);
}

LONG
WINAPI
GetCurrentPackageFamilyName(
    _Inout_ UINT32 *packageFamilyNameLength,
    _Out_writes_opt_(*packageFamilyNameLength) PWSTR packageFamilyName)
{
    return GetPackageFamilyName(GetCurrentProcess(), packageFamilyNameLength, packageFamilyName);
}

LONG
WINAPI
GetCurrentApplicationUserModelId(
    _Inout_ UINT32 *applicationUserModelIdLength,
    _Out_writes_opt_(*applicationUserModelIdLength) PWSTR applicationUserModelId)
{
    return GetApplicationUserModelId(GetCurrentProcess(), applicationUserModelIdLength, applicationUserModelId);
}

LONG
WINAPI
GetCurrentPackageId(
    _Inout_ UINT32 *bufferLength,
    _Out_writes_bytes_opt_(*bufferLength) BYTE *buffer)
{
    return GetPackageId(GetCurrentProcess(), bufferLength, buffer);
}

LONG
WINAPI
GetCurrentPackagePath(
    _Inout_ UINT32 *pathLength,
    _Out_writes_opt_(*pathLength) PWSTR path)
{
    PACKAGE_IDENTITY Identity;
    PWSTR Folder;
    LONG Error;

    if (!IsTextBufferValid(pathLength, path))
        return ERROR_INVALID_PARAMETER;
    Error = ReadProcessIdentity(GetCurrentProcess(), &Identity);
    if (Error == ERROR_SUCCESS)
        Error = AppxIndexReadString(Identity.FullName, APPX_VALUE_PATH, &Folder);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = ReturnText(Folder, pathLength, path);
    AppxIndexFree(Folder);
    return Error;
}

LONG
WINAPI
GetCurrentPackageInfo(
    _In_ const UINT32 flags,
    _Inout_ UINT32 *bufferLength,
    _Out_writes_bytes_opt_(*bufferLength) BYTE *buffer,
    _Out_opt_ UINT32 *count)
{
    PACKAGE_IDENTITY Identity;
    LONG Error;

    /* Windows 11 wants the count, optional as it is, from who gives a buffer */
    if (!IsTextBufferValid(bufferLength, buffer) || (*bufferLength && !count))
        return ERROR_INVALID_PARAMETER;
    Error = ReadProcessIdentity(GetCurrentProcess(), &Identity);
    if (Error != ERROR_SUCCESS)
        return Error;

    /* TODO: the packages this one depends on are not listed; what asks for them alone gets none */
    if ((flags & PACKAGE_FILTER_DIRECT) && !(flags & (PACKAGE_FILTER_HEAD | PACKAGE_PROPERTY_DEVELOPMENT_MODE)))
    {
        if (count)
            *count = 0;
        *bufferLength = 0;
        return ERROR_SUCCESS;
    }

    Error = BuildPackageInfo(&Identity, FALSE, bufferLength, buffer);
    if (count && (Error == ERROR_SUCCESS || Error == ERROR_INSUFFICIENT_BUFFER))
        *count = 1;
    return Error;
}
