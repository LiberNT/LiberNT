/*
 * PROJECT:     LiberNT Advanced API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RegDeleteKeyTransactedA/W
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <advapi32.h>

#include <ndk/cmfuncs.h>

typedef LONG (WINAPI *FN_RegOpenKeyExW)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *FN_RegCreateKeyExW)(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);

typedef struct _VIEW_REGISTRY
{
    FN_RegOpenKeyExW OpenKey;
    FN_RegCreateKeyExW CreateKey;
} VIEW_REGISTRY, *PVIEW_REGISTRY;

static BOOL
GetViewRegistry(
    _Out_ PVIEW_REGISTRY Registry)
{
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");

    Registry->OpenKey = (FN_RegOpenKeyExW)GetProcAddress(KernelBase, "RegOpenKeyExW");
    Registry->CreateKey = (FN_RegCreateKeyExW)GetProcAddress(KernelBase, "RegCreateKeyExW");

    return Registry->OpenKey != NULL && Registry->CreateKey != NULL;
}

static LONG
OpenPredefinedKeyHandle(
    _In_ const VIEW_REGISTRY *Registry,
    _In_ HKEY PredefinedKey,
    _Out_ PHKEY KeyHandle)
{
    if (PredefinedKey == HKEY_CLASSES_ROOT)
    {
        return Registry->OpenKey(HKEY_LOCAL_MACHINE,
                                 L"Software\\Classes",
                                 0,
                                 MAXIMUM_ALLOWED | KEY_WOW64_64KEY,
                                 KeyHandle);
    }

    return Registry->CreateKey(PredefinedKey,
                               L"",
                               0,
                               NULL,
                               REG_OPTION_NON_VOLATILE,
                               MAXIMUM_ALLOWED | KEY_WOW64_64KEY,
                               NULL,
                               KeyHandle,
                               NULL);
}

static NTSTATUS
OpenKeyInTransaction(
    _Out_ PHANDLE TransactedKey,
    _In_opt_ HANDLE RootKey,
    _In_ PUNICODE_STRING KeyName,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ HANDLE hTransaction)
{
    OBJECT_ATTRIBUTES ObjectAttributes;

    InitializeObjectAttributes(&ObjectAttributes, KeyName, OBJ_CASE_INSENSITIVE, RootKey, NULL);
    return NtOpenKeyTransactedEx(TransactedKey, DesiredAccess | KEY_WOW64_64KEY, &ObjectAttributes, 0, hTransaction);
}

static NTSTATUS
QueryKeyName(
    _In_ HANDLE KeyHandle,
    _Outptr_ PKEY_NAME_INFORMATION *NameInfo)
{
    PKEY_NAME_INFORMATION Buffer = NULL;
    ULONG Size = 0;
    NTSTATUS Status;

    *NameInfo = NULL;

    Status = NtQueryKey(KeyHandle, KeyNameInformation, NULL, 0, &Size);
    while (Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_BUFFER_OVERFLOW)
    {
        if (Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!Buffer)
            return STATUS_NO_MEMORY;
        Status = NtQueryKey(KeyHandle, KeyNameInformation, Buffer, Size, &Size);
    }

    if (!NT_SUCCESS(Status))
    {
        if (Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        return Status;
    }

    ASSERT(Buffer != NULL);
    ASSERT(Buffer->NameLength % sizeof(WCHAR) == 0);
    ASSERT(Buffer->NameLength <= UNICODE_STRING_MAX_BYTES);

    *NameInfo = Buffer;
    return STATUS_SUCCESS;
}

static NTSTATUS
SplitHivePath(
    _In_ PUNICODE_STRING KeyName,
    _In_ LPCWSTR SubKey,
    _Out_ PUNICODE_STRING HiveRoot,
    _Outptr_ PWSTR *Path)
{
    static const UNICODE_STRING HiveRoots[] =
    {
        RTL_CONSTANT_STRING(L"\\Registry\\Machine"),
        RTL_CONSTANT_STRING(L"\\Registry\\User")
    };
    SIZE_T SubKeyLength = wcslen(SubKey);
    ULONG RootLength, Rest, i;

    *Path = NULL;

    for (i = 0; i < RTL_NUMBER_OF(HiveRoots); i++)
    {
        RootLength = HiveRoots[i].Length / sizeof(WCHAR);
        if (!RtlPrefixUnicodeString(&HiveRoots[i], KeyName, TRUE))
            continue;
        Rest = KeyName->Length / sizeof(WCHAR) - RootLength;
        if (Rest && KeyName->Buffer[RootLength] != L'\\')
            continue;
        if (Rest)
            Rest--;

        *Path = RtlAllocateHeap(RtlGetProcessHeap(), 0, (Rest + 1 + SubKeyLength + 1) * sizeof(WCHAR));
        if (!*Path)
            return STATUS_NO_MEMORY;
        RtlCopyMemory(*Path, &KeyName->Buffer[RootLength + 1], Rest * sizeof(WCHAR));
        if (Rest && SubKeyLength)
            (*Path)[Rest++] = L'\\';
        RtlCopyMemory(*Path + Rest, SubKey, (SubKeyLength + 1) * sizeof(WCHAR));
        *HiveRoot = HiveRoots[i];
        return STATUS_SUCCESS;
    }

    return STATUS_OBJECT_PATH_SYNTAX_BAD;
}

static NTSTATUS
GetPathFromHiveRoot(
    _In_ HANDLE KeyHandle,
    _In_ LPCWSTR SubKey,
    _Out_ PUNICODE_STRING HiveRoot,
    _Outptr_ PWSTR *Path)
{
    PKEY_NAME_INFORMATION NameInfo;
    UNICODE_STRING KeyName;
    NTSTATUS Status;

    *Path = NULL;

    Status = QueryKeyName(KeyHandle, &NameInfo);
    if (!NT_SUCCESS(Status))
        return Status;

    KeyName.Buffer = NameInfo->Name;
    KeyName.Length = KeyName.MaximumLength = (USHORT)NameInfo->NameLength;
    Status = SplitHivePath(&KeyName, SubKey, HiveRoot, Path);
    RtlFreeHeap(RtlGetProcessHeap(), 0, NameInfo);

    return Status;
}

static LONG
OpenViewOfRoot(
    _In_ const VIEW_REGISTRY *Registry,
    _In_opt_ HANDLE RootKey,
    _In_ PUNICODE_STRING RootName,
    _In_ LPCWSTR SubKey,
    _In_ REGSAM View,
    _In_ HANDLE hTransaction,
    _Out_ PHKEY ViewKey)
{
    HANDLE TransactedRoot;
    NTSTATUS Status;
    LONG ErrorCode;

    Status = OpenKeyInTransaction(&TransactedRoot, RootKey, RootName, MAXIMUM_ALLOWED, hTransaction);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    ErrorCode = Registry->OpenKey((HKEY)TransactedRoot, SubKey, 0, MAXIMUM_ALLOWED | View, ViewKey);
    NtClose(TransactedRoot);

    return ErrorCode;
}

static LONG
OpenViewKey(
    _In_ const VIEW_REGISTRY *Registry,
    _In_ HANDLE ParentKey,
    _In_ LPCWSTR SubKey,
    _In_ REGSAM View,
    _In_ HANDLE hTransaction,
    _Out_ PHKEY ViewKey)
{
    UNICODE_STRING EmptyString = RTL_CONSTANT_STRING(L"");
    UNICODE_STRING HiveRoot;
    PWSTR HivePath;
    NTSTATUS Status;
    LONG ErrorCode;

    if (!(View & KEY_WOW64_32KEY))
        return OpenViewOfRoot(Registry, ParentKey, &EmptyString, SubKey, View, hTransaction, ViewKey);

    Status = GetPathFromHiveRoot(ParentKey, SubKey, &HiveRoot, &HivePath);
    if (Status == STATUS_OBJECT_PATH_SYNTAX_BAD)
        return OpenViewOfRoot(Registry, ParentKey, &EmptyString, SubKey, View, hTransaction, ViewKey);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    ASSERT(HivePath != NULL);
    ErrorCode = OpenViewOfRoot(Registry, NULL, &HiveRoot, HivePath, View, hTransaction, ViewKey);
    RtlFreeHeap(RtlGetProcessHeap(), 0, HivePath);

    return ErrorCode;
}

static LONG
DeleteKeyInTransaction(
    _In_ HKEY hKey,
    _In_ HANDLE hTransaction)
{
    UNICODE_STRING EmptyString = RTL_CONSTANT_STRING(L"");
    HANDLE TransactedKey;
    NTSTATUS Status;

    Status = OpenKeyInTransaction(&TransactedKey, hKey, &EmptyString, DELETE, hTransaction);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    Status = NtDeleteKey(TransactedKey);
    NtClose(TransactedKey);

    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

LONG WINAPI
RegDeleteKeyTransactedW(
    _In_ HKEY hKey,
    _In_ LPCWSTR lpSubKey,
    _In_ REGSAM samDesired,
    _Reserved_ DWORD Reserved,
    _In_ HANDLE hTransaction,
    _Reserved_ PVOID pExtendedParameter)
{
    VIEW_REGISTRY Registry;
    HKEY PredefinedKey = NULL;
    HKEY ViewKey;
    LONG ErrorCode;

    UNREFERENCED_PARAMETER(Reserved);

    if (!lpSubKey || pExtendedParameter)
        return ERROR_INVALID_PARAMETER;

    if (!hTransaction || hTransaction == INVALID_HANDLE_VALUE)
        return ERROR_INVALID_TRANSACTION;

    if (!GetViewRegistry(&Registry))
        return ERROR_PROC_NOT_FOUND;

    if (((ULONG_PTR)hKey & 0xF0000000) == 0x80000000)
    {
        ErrorCode = OpenPredefinedKeyHandle(&Registry, hKey, &PredefinedKey);
        if (ErrorCode != ERROR_SUCCESS)
            return ErrorCode;
        hKey = PredefinedKey;
    }

    ErrorCode = OpenViewKey(&Registry,
                            (HANDLE)((ULONG_PTR)hKey & ~(ULONG_PTR)0x3),
                            lpSubKey,
                            samDesired & KEY_WOW64_RES,
                            hTransaction,
                            &ViewKey);
    if (PredefinedKey)
        RegCloseKey(PredefinedKey);
    if (ErrorCode != ERROR_SUCCESS)
        return ErrorCode;

    ErrorCode = DeleteKeyInTransaction(ViewKey, hTransaction);
    RegCloseKey(ViewKey);

    return ErrorCode;
}

LONG WINAPI
RegDeleteKeyTransactedA(
    _In_ HKEY hKey,
    _In_ LPCSTR lpSubKey,
    _In_ REGSAM samDesired,
    _Reserved_ DWORD Reserved,
    _In_ HANDLE hTransaction,
    _Reserved_ PVOID pExtendedParameter)
{
    UNICODE_STRING SubKeyString;
    LONG ErrorCode;

    if (!lpSubKey)
        return ERROR_INVALID_PARAMETER;

    if (!RtlCreateUnicodeStringFromAsciiz(&SubKeyString, lpSubKey))
        return ERROR_NOT_ENOUGH_MEMORY;

    ErrorCode = RegDeleteKeyTransactedW(hKey,
                                        SubKeyString.Buffer,
                                        samDesired,
                                        Reserved,
                                        hTransaction,
                                        pExtendedParameter);

    RtlFreeUnicodeString(&SubKeyString);

    return ErrorCode;
}
